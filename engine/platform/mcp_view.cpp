#include "mcp_view.hpp"

#include "foundation/deformation.hpp"
#include "foundation/project_format.hpp"
#include "renderer/png.hpp"
#include "renderer/software.hpp"

#include <algorithm>
#include <cmath>
#include <deque>
#include <fstream>
#include <iterator>

namespace foundation::mcp {
namespace {
constexpr std::size_t most_frames = 12;
/// Pixels of the whole picture. Larger ones are scaled down before an agent sees them.
constexpr double sheet_width = 1500, sheet_height = 1100;
constexpr double largest_cell = 720;
constexpr double gap = 4;
constexpr render::Color paper{0.6f, 0.6f, 0.62f, 1}, axis_color{0.36f, 0.36f, 0.4f, 1}, bone_color{0.9f, 0.05f, 0.35f, 1};

/// One evaluated frame as painter-ordered items. The items borrow the meshes and masks.
struct Drawing {
    std::deque<render::Mesh> meshes;
    std::deque<render::ClipMask> masks;
    std::vector<render::Item> items;
    std::vector<std::pair<Vector2, Vector2>> bones;
    BoundingBox2D bounds;
};
/// Textures by image file. Zero stays free for plain colors.
struct Artwork {
    std::map<AssetId, render::TextureKey> keys;
    render::Images images;
    std::vector<std::string> missing;

    render::TextureKey load(const Project& project, const std::filesystem::path& folder, AssetId id) {
        const auto [entry, added] = keys.emplace(id, keys.size() + 1);
        if (!added) return entry->second;
        const auto asset = project.asset(id);
        std::shared_ptr<const render::Image> image;
        if (asset) {
            const std::u8string path(asset->path.begin(), asset->path.end());
            std::error_code error;
            if (std::filesystem::is_regular_file(folder / path, error)) {
                std::ifstream input(folder / path, std::ios::binary);
                const std::vector<char> bytes{std::istreambuf_iterator<char>(input), {}};
                image = render::decode_png({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
            }
        }
        if (image) images.emplace(entry->second, std::move(image));
        else missing.push_back(asset ? asset->path : "an image without a file");
        return entry->second;
    }
};

template <std::size_t size>
std::array<float, size> narrow(const std::array<double, size>& values) {
    std::array<float, size> result{};
    for (std::size_t i = 0; i < size; ++i) result[i] = static_cast<float>(values[i]);
    return result;
}

Drawing draw(const Project& project, const CompiledRig& rig, const RigPose& pose, const std::set<ObjectId>& focus,
             const std::filesystem::path& folder, Artwork& artwork) {
    Drawing result;
    struct Entry {
        int order;
        ObjectId slot;
        render::Item item;
    };
    std::vector<Entry> entries;
    const auto add = [&](int order, ObjectId slot, const render::Item& item) {
        if (focus.empty() || focus.contains(item.id))
            for (const auto& vertex : item.mesh->vertices) result.bounds.expand(item.transform.local_to_world({vertex.x, vertex.y}));
        entries.push_back({order, slot, item});
    };
    for (const auto& region : pose.regions()) {
        auto& mesh = result.meshes.emplace_back(
            render::quad(static_cast<float>(region.image.dimensions.x), static_cast<float>(region.image.dimensions.y)));
        for (auto& vertex : mesh.vertices) {
            vertex.x += static_cast<float>(region.image.dimensions.x * (0.5 - region.image.pivot.x));
            vertex.y += static_cast<float>(region.image.dimensions.y * (0.5 - region.image.pivot.y));
            vertex.u = static_cast<float>(std::lerp(region.image.uv[0], region.image.uv[2], double{vertex.u}));
            vertex.v = static_cast<float>(std::lerp(region.image.uv[1], region.image.uv[3], double{vertex.v}));
        }
        auto tint = region.material.tint;
        for (std::size_t i = 0; i < tint.size(); ++i) tint[i] *= region.image.tint[i];
        add(region.order, region.slot, {.id = region.id, .transform = region.world, .mesh = &mesh,
            .texture = artwork.load(project, folder, region.asset), .blend = static_cast<render::Blend>(region.material.blend),
            .tint = narrow(tint), .secondary_tint = narrow(region.material.secondary_tint)});
    }
    for (const auto& attachment : pose.meshes()) {
        auto& mesh = result.meshes.emplace_back();
        const auto indices = attachment.definition->indices();
        mesh.indices.assign(indices.begin(), indices.end());
        const auto positions = pose.mesh_positions(attachment.id);
        for (std::size_t i = 0; i < positions.size(); ++i) {
            const auto uv = attachment.uv_transform.local_to_world(attachment.definition->vertices()[i].uv);
            mesh.vertices.push_back({static_cast<float>(positions[i].x), static_cast<float>(positions[i].y),
                                     static_cast<float>(uv.x), static_cast<float>(uv.y), render::white});
        }
        add(attachment.order, attachment.slot, {.id = attachment.id, .transform = {}, .mesh = &mesh,
            .texture = artwork.load(project, folder, attachment.asset), .blend = static_cast<render::Blend>(attachment.blend),
            .tint = narrow(attachment.tint), .secondary_tint = narrow(attachment.secondary_tint)});
    }
    std::ranges::stable_sort(entries, {}, [](const Entry& entry) { return std::pair{entry.order, entry.slot}; });

    // Masks cover the slots after their own up to their end slot. As in the viewport, one that starts inside another is
    // inactive.
    const auto slots = pose.painter_slots();
    auto valid_until = slots.begin();
    for (auto slot = slots.begin(); slot != slots.end(); ++slot) {
        const auto masks = pose.clipping_masks();
        const auto mask = std::ranges::find(masks, *slot, &EvaluatedClippingMask::slot);
        if (mask == masks.end() || slot < valid_until) continue;
        const auto end = std::ranges::find(slots, mask->end_slot);
        if (end == slots.end() || end <= slot) continue;
        render::ClipMask clip{mask->id, {}, mask->inverse};
        clip.mesh.indices.assign(mask->indices.begin(), mask->indices.end());
        for (const auto vertex : mask->vertices)
            clip.mesh.vertices.push_back({static_cast<float>(vertex.x), static_cast<float>(vertex.y), 0, 0, render::white});
        if (!clip.mesh.valid()) continue;
        valid_until = std::next(end);
        result.masks.push_back(std::move(clip));
        for (auto& entry : entries) {
            const auto at = std::ranges::find(slots, entry.slot);
            if (at > slot && at < valid_until) entry.item.clip = &result.masks.back();
        }
    }
    for (const auto& entry : entries) result.items.push_back(entry.item);
    for (std::size_t i = 0; i < pose.world().size(); ++i) {
        const auto& bone = rig.bones()[i];
        const auto from = pose.world()[i].translation, to = pose.world()[i].local_to_world({pose.bone_length(i), 0});
        result.bones.emplace_back(from, to);
        if (focus.contains(bone.id)) {
            // A bone is thin. Its surroundings show the joint and the images on it.
            const auto around = std::max(pose.bone_length(i) / 2, 10.0);
            for (const auto point : {from, to}) {
                result.bounds.expand({point.x - around, point.y - around});
                result.bounds.expand({point.x + around, point.y + around});
            }
        }
    }
    return result;
}

/// Line of a width in world units.
render::Mesh line(Vector2 from, Vector2 to, double thickness, render::Color color) {
    const auto length = std::hypot(to.x - from.x, to.y - from.y);
    if (!(length > 0)) return {};
    const Vector2 side{-(to.y - from.y) / length * thickness / 2, (to.x - from.x) / length * thickness / 2};
    render::Mesh mesh;
    const auto corner = [&](double x, double y) {
        mesh.vertices.push_back({static_cast<float>(x), static_cast<float>(y), 0, 0, color});
    };
    corner(from.x + side.x, from.y + side.y);
    corner(to.x + side.x, to.y + side.y);
    corner(to.x - side.x, to.y - side.y);
    corner(from.x - side.x, from.y - side.y);
    mesh.indices = {0, 1, 2, 0, 2, 3};
    return mesh;
}

/// Writes a frame number into the top left corner of a cell.
void write_number(render::Image& sheet, std::size_t left, std::size_t top, double value) {
    // Three columns by five rows per sign, the top left dot first.
    static const std::map<char, std::string_view> signs{
        {'0', "####.##.##.####"}, {'1', ".#.##..#..#.###"}, {'2', "###..#####..###"}, {'3', "###..####..####"},
        {'4', "#.##.####..#..#"}, {'5', "####..###..####"}, {'6', "####..####.####"}, {'7', "###..#..#..#..#"},
        {'8', "####.#####.####"}, {'9', "####.####..####"}, {'.', ".............#."}};
    constexpr std::size_t dot = 3;
    std::array<char, 16> text{};
    const auto rounded_value = std::round(value * 100) / 100;
    static_cast<void>(std::snprintf(text.data(), text.size(), "%g", rounded_value));
    for (std::size_t i = 0; text[i]; ++i) {
        const auto sign = signs.find(text[i]);
        if (sign == signs.end()) continue;
        for (std::size_t at = 0; at < sign->second.size() * dot * dot; ++at) {
            const auto x = at % (3 * dot), y = at / (3 * dot);
            if (sign->second[y / dot * 3 + x / dot] != '#') continue;
            const auto column = left + dot * 2 + i * 4 * dot + x, row = top + dot * 2 + y;
            if (column >= sheet.width || row >= sheet.height) continue;
            for (std::size_t channel = 0; channel < 3; ++channel) sheet.rgba[(row * sheet.width + column) * 4 + channel] = 20;
        }
    }
}
} // namespace

View view_frames(const Project& project, const std::filesystem::path& file, ObjectId rig_id, ObjectId clip_id, const Json& request) {
    std::vector<double> frames;
    std::shared_ptr<const CompiledAnimation> clip;
    if (clip_id) {
        const auto list = request.value("frames", Json{});
        if (!list.is_array() || list.empty() || list.size() > most_frames) throw Refusal{"Ask for 1 to 12 frames."};
        for (const auto& frame : list) {
            if (!frame.is_number()) throw Refusal{"Expected frame numbers."};
            frames.push_back(frame.get<double>());
        }
        const auto compiled = compile_animation(project, clip_id);
        if (!compiled) throw Refusal{compiled.error().detail};
        clip = *compiled;
        rig_id = clip->clip().rig;
    } else {
        if (request.contains("frames")) throw Refusal{"Frames belong to a clip. Without a clip you see the setup."};
        frames.push_back(0);
    }

    std::unique_ptr<RigPose> pose;
    std::shared_ptr<const CompiledRig> rig;
    if (request.contains("character")) {
        const auto& name = request.at("character");
        const auto id = name.is_string() ? parse_object_id(name.get<std::string>()) : ObjectId{};
        const auto record = project.object(id);
        const auto* character = record ? std::get_if<CharacterDefinition>(&record->rig) : nullptr;
        if (!character || character->external || character->skeleton != rig_id)
            throw Refusal{"Name a character of this rig from read_rig."};
        CharacterRigCache cache;
        const auto resolved = cache.resolve(project, id);
        if (!resolved) throw Refusal{resolved.error().detail};
        rig = resolved->definition;
        pose = std::make_unique<RigPose>(rig, resolved->skin, resolved->regions, resolved->controls, resolved->mesh_weights);
    } else {
        const auto compiled = compile_rig(project, rig_id);
        if (!compiled) throw Refusal{compiled.error().detail};
        rig = *compiled;
        pose = std::make_unique<RigPose>(rig);
    }

    std::set<ObjectId> focus;
    const auto focused = request.value("focus", Json::array());
    if (!focused.is_array()) throw Refusal{"Expected a list for \"focus\"."};
    for (const auto& part : focused) {
        const auto id = part.is_string() ? parse_object_id(part.get<std::string>()) : ObjectId{};
        const auto record = project.object(id);
        if (!record || (!std::holds_alternative<BoneDefinition>(record->rig) && !std::holds_alternative<RegionDefinition>(record->rig) &&
                        !std::holds_alternative<MeshAttachmentDefinition>(record->rig)))
            throw Refusal{"Focus on bones, images and mesh images only."};
        focus.insert(id);
    }
    const auto with_bones = request.value("bones", Json(false));
    if (!with_bones.is_boolean()) throw Refusal{"Expected true or false for \"bones\"."};

    Artwork artwork;
    std::vector<Drawing> drawings;
    AnimationMixer mixer;
    BoundingBox2D bounds;
    for (const auto frame : frames) {
        if (clip) {
            const AnimationLayer layer{clip.get(), tick_of(clip->clip(), frame)};
            if (const auto sampled = mixer.sample(*pose, std::span{&layer, std::size_t{1}}); !sampled)
                throw Refusal{sampled.error().detail};
        }
        drawings.push_back(draw(project, *rig, *pose, focus, file.parent_path(), artwork));
        if (!drawings.back().bounds.empty()) {
            bounds.expand(drawings.back().bounds.minimum);
            bounds.expand(drawings.back().bounds.maximum);
        }
    }
    if (bounds.empty()) throw Refusal{"Nothing is visible on these frames."};
    const auto extent = std::max({bounds.maximum.x - bounds.minimum.x, bounds.maximum.y - bounds.minimum.y, 1e-3});
    const auto margin = extent * 0.04;
    const auto world_width = bounds.maximum.x - bounds.minimum.x + 2 * margin;
    const auto world_height = bounds.maximum.y - bounds.minimum.y + 2 * margin;

    // The number of columns that shows the character largest.
    double scale = 0;
    std::size_t columns = 1;
    for (std::size_t count = 1; count <= frames.size(); ++count) {
        const auto rows = (frames.size() + count - 1) / count;
        const auto fitting = std::min({(sheet_width / static_cast<double>(count) - gap) / world_width,
                                       (sheet_height / static_cast<double>(rows) - gap) / world_height,
                                       largest_cell / std::max(world_width, world_height)});
        if (fitting <= scale) continue;
        scale = fitting;
        columns = count;
    }
    const auto rows = (frames.size() + columns - 1) / columns;
    const render::Camera camera{{(bounds.minimum.x + bounds.maximum.x) / 2, (bounds.minimum.y + bounds.maximum.y) / 2},
        {std::max(24.0, std::floor(world_width * scale)), std::max(24.0, std::floor(world_height * scale))}, scale, false};
    const auto cell_width = static_cast<std::size_t>(camera.viewport.x), cell_height = static_cast<std::size_t>(camera.viewport.y);
    constexpr auto between = static_cast<std::size_t>(gap);
    render::Image sheet{static_cast<std::uint32_t>(columns * (cell_width + between) - between),
                        static_cast<std::uint32_t>(rows * (cell_height + between) - between), {}};
    sheet.rgba.assign(std::size_t{sheet.width} * sheet.height * 4, 255);

    const auto pixel = 1 / scale;
    const std::array axes{line({bounds.minimum.x - 2 * margin, 0}, {bounds.maximum.x + 2 * margin, 0}, pixel, axis_color),
                          line({0, bounds.minimum.y - 2 * margin}, {0, bounds.maximum.y + 2 * margin}, pixel, axis_color)};
    for (std::size_t i = 0; i < drawings.size(); ++i) {
        auto& drawing = drawings[i];
        std::vector<render::Item> items;
        for (const auto& axis : axes) items.push_back({.id = {}, .transform = {}, .mesh = &axis});
        items.insert(items.end(), drawing.items.begin(), drawing.items.end());
        if (with_bones.get<bool>())
            for (const auto& [from, to] : drawing.bones)
                items.push_back({.id = {}, .transform = {}, .mesh = &drawing.meshes.emplace_back(line(from, to, 2 * pixel, bone_color))});
        const auto cell = render::draw_software(items, artwork.images, camera, paper);
        const auto left = i % columns * (cell_width + between), top = i / columns * (cell_height + between);
        for (std::size_t y = 0; y < cell_height; ++y)
            std::copy_n(cell.rgba.begin() + static_cast<std::ptrdiff_t>(y * cell_width * 4), cell_width * 4,
                        sheet.rgba.begin() + static_cast<std::ptrdiff_t>(((top + y) * sheet.width + left) * 4));
        if (clip) write_number(sheet, left, top, frames[i]);
    }
    View view{render::encode_png(sheet), {{"width", sheet.width}, {"height", sheet.height}, {"columns", columns}, {"rows", rows}}};
    if (view.png.empty()) throw Refusal{"The picture could not be written."};
    if (clip) view.report["frames"] = frames;
    else view.report["shows"] = "setup";
    view.report["area"] = {{"left", std::round(bounds.minimum.x - margin)}, {"right", std::round(bounds.maximum.x + margin)},
                           {"bottom", std::round(bounds.minimum.y - margin)}, {"top", std::round(bounds.maximum.y + margin)}};
    if (!artwork.missing.empty()) view.report["missing_images"] = artwork.missing;
    return view;
}

} // namespace foundation::mcp
