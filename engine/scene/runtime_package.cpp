#include "foundation/runtime_package.hpp"
#include "foundation/animation.hpp"
#include "foundation/skeleton.hpp"
#include "project_json.hpp"
#include "runtime_package_v1.hpp"

#include <set>

namespace foundation {
namespace {
using namespace project_json;
constexpr std::string_view magic = "DYNRT1\n";
constexpr std::size_t byte_limit = 64 * 1024 * 1024;

std::unexpected<ProjectError> invalid(std::string detail) {
    return std::unexpected(ProjectError{ProjectErrorCode::malformed, std::move(detail)});
}

// Runtime v1 embeds the rig records interpreted by the v6 compatibility reader.
constexpr std::uint64_t runtime_v1_record_version = 6;

std::string ascii_fold(std::string_view text) {
    std::string result(text);
    for (auto& c : result)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return result;
}

bool reserved_device(std::string_view part) {
    auto stem = part.substr(0, part.find('.'));
    while (stem.ends_with(' ')) stem.remove_suffix(1);
    const auto name = ascii_fold(stem);
    if (name == "con" || name == "prn" || name == "aux" || name == "nul" ||
        name == "conin$" || name == "conout$") return true;
    if (!name.starts_with("com") && !name.starts_with("lpt")) return false;
    const auto suffix = std::string_view(name).substr(3);
    return (suffix.size() == 1 && suffix.front() >= '1' && suffix.front() <= '9') ||
           suffix == "\xc2\xb9" || suffix == "\xc2\xb2" || suffix == "\xc2\xb3";
}

bool relative_path(std::string_view path) {
    if (path.empty() || path.find_first_of("\\:<>|\"?*") != path.npos) return false;
    while (true) {
        const auto separator = path.find('/');
        const auto part = path.substr(0, separator);
        if (part.empty() || part == "." || part == ".." || part.back() == '.' || part.back() == ' ' || reserved_device(part) ||
            std::ranges::any_of(part, [](char c) { return static_cast<unsigned char>(c) < 32; })) return false;
        if (separator == path.npos) return true;
        path.remove_prefix(separator + 1);
    }
}

struct CborLimits : nlohmann::json_sax<Json> {
    bool null() override { return true; }
    bool boolean(bool) override { return true; }
    bool number_integer(number_integer_t) override { return true; }
    bool number_unsigned(number_unsigned_t) override { return true; }
    bool number_float(number_float_t, const string_t&) override { return true; }
    bool string(string_t&) override { return true; }
    bool binary(binary_t&) override { return false; }
    bool start_object(std::size_t count) override {
        if (count > 1000000 || ++depth > 64) return false;
        keys.emplace_back();
        return true;
    }
    bool key(string_t& value) override { return keys.back().insert(value).second; }
    bool end_object() override { keys.pop_back(); --depth; return true; }
    bool start_array(std::size_t count) override { return count <= 1000000 && ++depth <= 64; }
    bool end_array() override { --depth; return true; }
    bool parse_error(std::size_t, const std::string&, const nlohmann::detail::exception&) override { return false; }
    unsigned depth{};
    std::vector<std::set<std::string>> keys;
};

ProjectResult<RuntimePackage> decoded(const Json& data) {
    fields(data, {"format", "version", "document", "rig", "atlas", "objects", "assets"});
    if (data.at("format") != "dynamo-runtime") return invalid("Unrecognized runtime package");
    if (unsigned_number(data.at("version")) != RuntimePackage::version)
        return std::unexpected(ProjectError{ProjectErrorCode::unsupported_version, "Unsupported runtime package version"});
    const auto rig = identifier<ObjectId>(data.at("rig"), parse_object_id);
    const auto atlas = data.at("atlas").get<std::string>();
    if ((!atlas.empty() && !relative_path(atlas)) || (!data.at("assets").empty() && atlas.empty()))
        return invalid("Expected a package-relative atlas reference");
    Json project{{"format", "foundation-project"}, {"version", runtime_v1_record_version}, {"document", data.at("document")},
                 {"revision", 0}, {"metadata", {{"name", "Runtime package"}, {"fields", Json::object()}}},
                 {"settings", Json::object()}, {"assets", data.at("assets")}, {"objects", data.at("objects")},
                 {"issued_scopes", Json::array()}};
    std::set<std::string> paths;
    if (!atlas.empty()) paths.insert(ascii_fold(atlas));
    for (const auto& asset : data.at("assets")) {
        const auto& path = asset.at("path").get_ref<const std::string&>();
        if (!relative_path(path) || asset.contains("linked") || !paths.insert(ascii_fold(path)).second)
            return invalid("Runtime texture paths must be distinct and package-relative");
    }
    for (const auto& path : paths) {
        const auto prefix = path + '/';
        const auto child = paths.lower_bound(prefix);
        if (child != paths.end() && child->starts_with(prefix))
            return invalid("Runtime package path is both a file and a directory");
    }
    std::set<std::string> scopes;
    for (const auto* records : {&data.at("objects"), &data.at("assets")})
        for (const auto& record : *records)
            scopes.insert(record.at("id").get_ref<const std::string&>().substr(0, 16));
    project["issued_scopes"] = scopes;
    auto loaded = ProjectFormat::decode(project.dump());
    if (!loaded) return std::unexpected(loaded.error());
    RuntimePackage package{std::move(*loaded), rig, {}, atlas};
    const auto compiled = compile_rig(*package.project, rig);
    if (!compiled) return std::unexpected(compiled.error());
    for (const auto id : package.project->children()) {
        if (id == rig) continue;
        const auto object = package.project->object(id);
        const auto* clip = std::get_if<AnimationDefinition>(&object->rig);
        if (!clip || clip->rig != rig || object->asset || clip->audio_offset != 0)
            return invalid("Unsupported runtime package root");
        const auto animation = compile_animation(*package.project, id);
        if (!animation) return std::unexpected(animation.error());
        package.clips.push_back(id);
    }
    for (const auto id : package.project->traversal()) {
        const auto record = package.project->object(id);
        if (!record->rig.index() || std::holds_alternative<CharacterDefinition>(record->rig) ||
            std::holds_alternative<ReferenceImageDefinition>(record->rig))
            return invalid("Unsupported object in runtime package");
    }
    return package;
}
}

ProjectResult<std::string> RuntimePackage::encode(const Project& source, ObjectId rig,
                                                  std::string_view atlas, RuntimeEncoding encoding, RuntimeAudio audio) {
    const auto root = source.object(rig);
    if (!root || root->parent || !std::holds_alternative<SkeletonDefinition>(root->rig))
        return invalid("Select a root skeleton");
    std::set<ObjectId> selected{rig};
    std::vector<ObjectId> pending{rig};
    for (std::size_t i = 0; i < pending.size(); ++i)
        for (const auto child : source.children(pending[i])) {
            selected.insert(child);
            pending.push_back(child);
        }
    for (const auto id : source.children()) {
        const auto record = source.object(id);
        if (const auto* clip = std::get_if<AnimationDefinition>(&record->rig); clip && clip->rig == rig)
            selected.insert(id);
    }
    std::set<AssetId> referenced;
    Json objects = Json::array(), assets = Json::array();
    for (const auto id : selected) {
        auto record = source.object(id);
        if (!record->rig.index() || std::holds_alternative<CharacterDefinition>(record->rig) ||
            std::holds_alternative<ReferenceImageDefinition>(record->rig))
            return invalid("Unsupported object in runtime skeleton: " + record->name);
        if (auto* clip = std::get_if<AnimationDefinition>(&record->rig); clip && (record->asset || clip->audio_offset != 0)) {
            if (audio == RuntimeAudio::refuse) return invalid("Clip audio is outside the runtime v1 package contract");
            record->asset = {};
            clip->audio_offset = 0;
        }
        if (record->asset) referenced.insert(record->asset);
        if (const auto* sequence = image_sequence(record->rig))
            referenced.insert(sequence->frames.begin(), sequence->frames.end());
        objects.push_back({{"id", id_string(id)}, {"name", record->name},
            {"parent", record->parent ? Json(id_string(record->parent)) : Json(nullptr)},
            {"transform", runtime_v1::transform(record->local)}, {"asset", record->asset ? Json(id_string(record->asset)) : Json(nullptr)},
            {"rig", runtime_v1::rig_definition(record->rig)}});
        if (record->sibling_order) objects.back()["sibling_order"] = *record->sibling_order;
    }
    for (const auto id : referenced) {
        const auto asset = source.asset(id);
        if (!asset || asset->linked || !relative_path(asset->path)) return invalid("Runtime texture is not portable");
        assets.push_back({{"id", id_string(id)}, {"path", asset->path}, {"metadata", Json::object()}});
    }
    const Json data{{"format", "dynamo-runtime"}, {"version", version}, {"document", id_string(source.id())},
                    {"rig", id_string(rig)}, {"atlas", atlas}, {"objects", objects}, {"assets", assets}};
    const auto checked = decoded(data);
    if (!checked) return std::unexpected(checked.error());
    auto bytes = data.dump();
    if (encoding == RuntimeEncoding::binary) {
        const auto cbor = Json::to_cbor(data);
        bytes = std::string(magic);
        bytes.append(reinterpret_cast<const char*>(cbor.data()), cbor.size());
    }
    if (bytes.size() > byte_limit) return invalid("Runtime package exceeds size limit");
    return bytes;
}

ProjectResult<std::map<AssetId, RuntimeAtlasRegion>> RuntimePackage::resolve_atlas(std::string_view manifest, const AtlasPageSize& page_size) const {
    if (!project || atlas.empty() || !relative_path(atlas) || manifest.empty() || manifest.size() > byte_limit)
        return invalid("Expected a bounded runtime atlas manifest");
    try {
        const auto data = parse(manifest);
        fields(data, {"version", "pages", "regions"});
        if (unsigned_number(data.at("version")) != 1 || !data.at("pages").is_array() ||
            !data.at("regions").is_array()) return invalid("Unsupported runtime atlas manifest");
        std::vector<std::string> pages;
        std::set<std::string> paths;
        for (const auto& entry : data.at("pages")) {
            const auto name = entry.get<std::string>();
            if (!relative_path(name) || name.find('/') != name.npos || !paths.insert(ascii_fold(name)).second)
                return invalid("Invalid or duplicate atlas page");
            pages.push_back(name);
        }
        std::map<AssetId, RuntimeAtlasRegion> regions;
        for (const auto& entry : data.at("regions")) {
            const auto page = unsigned_number(entry.at("page"));
            if (page >= pages.size()) return invalid("Atlas region page is missing");
            const auto read = [&](const char* field) {
                const auto value = unsigned_number(entry.at(field));
                if (value > 8192) throw BadInput{"Atlas region coordinate exceeds bounds"};
                return static_cast<std::uint32_t>(value);
            };
            const auto key = entry.at("asset").get<std::string>();
            if (key.find(':') == key.npos) return invalid("Invalid atlas asset identity");
            const auto separator = key.find(':');
            const auto scope = key.substr(0, separator), sequence = key.substr(separator + 1);
            if (scope.empty() || sequence.empty() || scope.size() > 16 || sequence.size() > 16)
                return invalid("Invalid atlas asset identity");
            const auto id = parse_asset_id(std::string(16 - scope.size(), '0') + scope +
                                           std::string(16 - sequence.size(), '0') + sequence);
            RuntimeAtlasRegion region{pages[static_cast<std::size_t>(page)], read("x"), read("y"),
                read("width"), read("height"), read("sourceWidth"), read("sourceHeight"),
                read("trimX"), read("trimY"), read("trimWidth"), read("trimHeight"),
                entry.at("rotatedClockwise").get<bool>()};
            if (!id || !region.width || !region.height ||
                region.x + region.width > 4096 || region.y + region.height > 4096 ||
                region.trim_x + region.trim_width > region.source_width ||
                region.trim_y + region.trim_height > region.source_height ||
                region.width != (region.rotated_clockwise ? region.trim_height : region.trim_width) ||
                region.height != (region.rotated_clockwise ? region.trim_width : region.trim_height))
                return invalid("Invalid atlas region bounds");
            if (!regions.emplace(id, std::move(region)).second) return invalid("Duplicate atlas asset identity");
        }
        for (const auto id : project->asset_ids())
            if (!regions.contains(id)) return invalid("Atlas is missing a package texture");
        std::erase_if(regions, [&](const auto& entry) { return !project->asset(entry.first); });
        if (page_size) {
            std::map<std::string, std::pair<std::uint32_t, std::uint32_t>> dimensions;
            for (const auto& [id, region] : regions) {
                static_cast<void>(id);
                auto found = dimensions.find(region.page);
                if (found == dimensions.end()) {
                    const auto size = page_size(region.page);
                    if (!size || !size->first || !size->second || size->first > 4096 || size->second > 4096)
                        return invalid("Missing or invalid atlas PNG page");
                    found = dimensions.emplace(region.page, *size).first;
                }
                if (region.x + region.width > found->second.first ||
                    region.y + region.height > found->second.second)
                    return invalid("Atlas region exceeds PNG page dimensions");
            }
        }
        return regions;
    } catch (const BadInput& error) {
        return invalid(error.detail);
    } catch (const Json::exception&) {
        return invalid("Malformed runtime atlas manifest");
    }
}

ProjectResult<RuntimePackage> RuntimePackage::decode(std::string_view bytes, RuntimeEncoding encoding) {
    if (bytes.empty() || bytes.size() > byte_limit) return invalid("Invalid runtime package size");
    try {
        if (encoding == RuntimeEncoding::json) return decoded(parse(bytes));
        if (!bytes.starts_with(magic)) return invalid("Unrecognized binary runtime package");
        bytes.remove_prefix(magic.size());
        CborLimits limits;
        if (!Json::sax_parse(bytes.begin(), bytes.end(), &limits, Json::input_format_t::cbor))
            return invalid("Invalid binary runtime package");
        return decoded(Json::from_cbor(bytes.begin(), bytes.end()));
    } catch (const BadInput& error) {
        return invalid(error.detail);
    } catch (const Json::exception&) {
        return invalid("Malformed runtime package");
    }
}

} // namespace foundation
