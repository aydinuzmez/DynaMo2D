#include <foundation/animation.hpp>
#include <foundation/deformation.hpp>
#include <foundation/runtime_package.hpp>
#include <foundation/project_format.hpp>
#include <foundation/skeleton.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#if defined(_WIN32)
#define DYNAMO_UNITY_API __declspec(dllexport)
#else
#define DYNAMO_UNITY_API __attribute__((visibility("default")))
#endif

namespace {
using namespace foundation;

struct TextureBinding {
    const char* page;
    std::uint32_t x, y, width, height;
    std::uint32_t source_width, source_height, trim_x, trim_y, trim_width, trim_height;
    std::uint32_t rotated;
};

struct DrawVertex { float x, y, u, v; };

struct DrawInfo {
    std::uint32_t texture, vertices, indices;
    float r, g, b, a;
    float sr{}, sg{}, sb{};
    std::uint32_t blend{}, mask{};
};

struct DrawMesh {
    int order;
    ObjectId slot;
    DrawInfo info;
    std::vector<DrawVertex> vertices;
    std::vector<std::uint32_t> indices;
};

struct LocalTransform {
    float m00, m01, m10, m11, x, y;
};

struct EventView {
    std::uint64_t id;
    std::int64_t tick;
    double number;
    const char* name;
    const char* text;
    std::uint32_t name_size, text_size, kind, boolean;
};

struct LayerInput {
    std::int64_t tick;
    double weight;
    std::int32_t clip, additive;
};

struct UnityDefinition {
    RuntimePackage package;
    std::shared_ptr<const CompiledRig> rig;
    std::vector<std::shared_ptr<const CompiledAnimation>> clips;
    std::vector<std::string> clip_names;
    std::vector<std::string> bone_ids;

    UnityDefinition(RuntimePackage input, std::shared_ptr<const CompiledRig> compiled)
        : package(std::move(input)), rig(std::move(compiled)) {
        for (const auto& bone : rig->bones()) bone_ids.push_back(id_string(bone.id));
    }
};

struct UnityAtlas {
    std::map<AssetId, std::uint32_t> texture_indices;
    std::vector<RuntimeAtlasRegion> textures;
};

struct UnityRig {
    std::shared_ptr<const UnityDefinition> definition;
    std::shared_ptr<const UnityAtlas> atlas;
    RigPose pose;
    AnimationMixer mixer;
    std::vector<DrawMesh> frame;
    std::vector<AnimationLayer> layers;
    std::vector<AnimationEvent> events;
    ObjectId skin;
    std::map<ObjectId, std::string> slots;
    std::map<ObjectId, AssetId> sequence_frames;

    explicit UnityRig(std::shared_ptr<const UnityDefinition> assets,
                      std::shared_ptr<const UnityAtlas> textures = {})
        : definition(std::move(assets)), atlas(std::move(textures)), pose(definition->rig) {}
};

void diagnostic(char* output, std::size_t capacity, std::string_view message) noexcept {
    if (!output || !capacity) return;
    const auto size = std::min(capacity - 1, message.size());
    std::memcpy(output, message.data(), size);
    output[size] = '\0';
}

constexpr std::size_t input_limit = 64 * 1024 * 1024;

} // namespace

extern "C" {

DYNAMO_UNITY_API UnityRig* dynamo_unity_create(const char* data, std::size_t length,
                                             char* error, std::size_t capacity) noexcept {
    const auto reject = [&](std::string_view message) -> UnityRig* {
        diagnostic(error, capacity, message);
        return nullptr;
    };
    if (!data || !length || length > input_limit) return reject("Invalid runtime payload size.");
    try {
        const std::string_view bytes(data, length);
        auto package = RuntimePackage::decode(bytes,
            bytes.starts_with("DYNRT") ? RuntimeEncoding::binary : RuntimeEncoding::json);
        if (!package) return reject(package.error().detail);
        auto compiled = compile_rig(*package->project, package->rig);
        if (!compiled) return reject(compiled.error().detail);
        auto assets = std::make_shared<UnityDefinition>(std::move(*package), *compiled);
        for (const auto id : assets->package.clips) {
            const auto clip = compile_animation(*assets->package.project, id);
            if (!clip) return reject(clip.error().detail);
            assets->clip_names.push_back(assets->package.project->object(id)->name);
            assets->clips.push_back(*clip);
        }
        return new UnityRig(std::move(assets));
    } catch (...) {
        return reject("Cannot initialize the Unity runtime package.");
    }
}

DYNAMO_UNITY_API UnityRig* dynamo_unity_instantiate(const UnityRig* source) noexcept {
    if (!source) return nullptr;
    try {
        return new UnityRig(source->definition, source->atlas);
    } catch (...) {
        return nullptr;
    }
}

DYNAMO_UNITY_API void dynamo_unity_destroy(UnityRig* state) noexcept { delete state; }

DYNAMO_UNITY_API const char* dynamo_unity_atlas(const UnityRig* state) noexcept {
    return state ? state->definition->package.atlas.c_str() : nullptr;
}

DYNAMO_UNITY_API int dynamo_unity_bind_atlas(UnityRig* state, const char* data, std::size_t length,
                                           char* error, std::size_t capacity) noexcept {
    const auto reject = [&](std::string_view message) {
        diagnostic(error, capacity, message);
        return -1;
    };
    if (!state || length > input_limit || (!data && length)) return reject("Invalid atlas payload size.");
    try {
        const auto assets = state->definition->package.project->asset_ids();
        if (assets.size() > 1024) return reject("The Unity package exceeds the texture limit.");
        if (!data || !length) {
            if (assets.empty() && state->definition->package.atlas.empty()) return 0;
            return reject("A textured Unity package requires its declared atlas manifest.");
        }
        if (state->definition->package.atlas.empty()) return reject("The runtime package does not declare an atlas.");
        auto atlas = state->definition->package.resolve_atlas({data, length});
        if (!atlas) return reject(atlas.error().detail);
        auto binding = std::make_shared<UnityAtlas>();
        for (const auto& [id, region] : *atlas) {
            binding->texture_indices.emplace(id, static_cast<std::uint32_t>(binding->textures.size()));
            binding->textures.push_back(region);
        }
        state->atlas = std::move(binding);
        return static_cast<int>(state->atlas->textures.size());
    } catch (...) {
        return reject("Cannot resolve the Unity package atlas.");
    }
}

DYNAMO_UNITY_API int dynamo_unity_texture(const UnityRig* state, unsigned index, TextureBinding* output) noexcept {
    if (!state || !output || !state->atlas || index >= state->atlas->textures.size()) return 0;
    const auto& region = state->atlas->textures[index];
    *output = {region.page.c_str(), region.x, region.y, region.width, region.height,
        region.source_width, region.source_height, region.trim_x, region.trim_y,
        region.trim_width, region.trim_height, region.rotated_clockwise ? 1U : 0U};
    return 1;
}

DYNAMO_UNITY_API int dynamo_unity_clip_count(const UnityRig* state) noexcept {
    return state ? static_cast<int>(state->definition->clips.size()) : 0;
}

DYNAMO_UNITY_API const char* dynamo_unity_clip(const UnityRig* state, unsigned index, std::int64_t* duration) noexcept {
    if (!state || !duration || index >= state->definition->clips.size()) return nullptr;
    *duration = state->definition->clips[index]->clip().duration;
    return state->definition->clip_names[index].c_str();
}

DYNAMO_UNITY_API int dynamo_unity_clip_loop(const UnityRig* state, unsigned index,
                                         std::int64_t* start, std::int64_t* end) noexcept {
    if (!state || !start || !end || index >= state->definition->clips.size()) return 0;
    const auto& clip = state->definition->clips[index]->clip();
    const auto range = clip.loop.value_or(std::pair{AnimationTick{0}, clip.duration});
    *start = range.first;
    *end = range.second;
    return 1;
}

DYNAMO_UNITY_API int dynamo_unity_bone_count(const UnityRig* state) noexcept {
    return state ? static_cast<int>(state->definition->bone_ids.size()) : 0;
}

DYNAMO_UNITY_API const char* dynamo_unity_bone(const UnityRig* state, unsigned index,
                                            const char** name) noexcept {
    if (!state || !name || index >= state->definition->bone_ids.size()) return nullptr;
    *name = state->definition->rig->bones()[index].name.c_str();
    return state->definition->bone_ids[index].c_str();
}

DYNAMO_UNITY_API int dynamo_unity_bone_world(const UnityRig* state, unsigned index,
                                           double* matrix) noexcept {
    if (!state || !matrix || index >= state->pose.world().size()) return 0;
    const auto& world = state->pose.world()[index];
    const std::array values{world.linear.m00, world.linear.m01, world.linear.m10,
        world.linear.m11, world.translation.x, world.translation.y};
    std::ranges::copy(values, matrix);
    return 1;
}

static int render_layers(UnityRig* state, std::span<const AnimationLayer> layers) noexcept {
    try {
        if (!state->mixer.sample(state->pose, layers)) return -1;
        std::vector<DrawMesh> frame;
        const auto texture = [&](ObjectId id, AssetId fallback) -> std::optional<std::uint32_t> {
            const auto override = state->sequence_frames.find(id);
            if (!state->atlas) return {};
            const auto binding = state->atlas->texture_indices.find(
                override == state->sequence_frames.end() ? fallback : override->second);
            if (binding == state->atlas->texture_indices.end()) return {};
            return binding->second;
        };
        const auto vertex = [](Vector2 position, Vector2 uv) -> std::optional<DrawVertex> {
            constexpr double limit = std::numeric_limits<float>::max();
            const auto fits = [=](double value) { return std::isfinite(value) && std::abs(value) <= limit; };
            if (!fits(position.x) || !fits(position.y) || !fits(uv.x) || !fits(1 - uv.y)) return {};
            return DrawVertex{static_cast<float>(position.x), static_cast<float>(position.y),
                static_cast<float>(uv.x), static_cast<float>(1 - uv.y)};
        };
        for (const auto& region : state->pose.regions()) {
            const auto binding = texture(region.id, region.asset);
            if (!binding) return -1;
            const auto w = region.image.dimensions.x, h = region.image.dimensions.y;
            const auto left = -w * region.image.pivot.x, bottom = -h * region.image.pivot.y;
            const auto& uv = region.image.uv;
            const auto tint = [&](std::size_t channel) {
                return static_cast<float>(region.image.tint[channel] * region.material.tint[channel]);
            };
            DrawMesh draw{region.order, region.slot, {*binding, 4, 6, tint(0), tint(1), tint(2), tint(3)},
                {}, {0, 1, 2, 0, 2, 3}};
            draw.info.blend = static_cast<std::uint32_t>(region.material.blend);
            draw.info.sr = static_cast<float>(region.material.secondary_tint[0]);
            draw.info.sg = static_cast<float>(region.material.secondary_tint[1]);
            draw.info.sb = static_cast<float>(region.material.secondary_tint[2]);
            const std::array points{Vector2{left, bottom}, Vector2{left + w, bottom},
                Vector2{left + w, bottom + h}, Vector2{left, bottom + h}};
            const std::array coordinates{Vector2{uv[0], uv[3]}, Vector2{uv[2], uv[3]},
                Vector2{uv[2], uv[1]}, Vector2{uv[0], uv[1]}};
            for (std::size_t i = 0; i < points.size(); ++i) {
                const auto v = vertex(region.world.local_to_world(points[i]), coordinates[i]);
                if (!v) return -1;
                draw.vertices.push_back(*v);
            }
            frame.push_back(std::move(draw));
        }
        for (const auto& mesh : state->pose.meshes()) {
            const auto binding = texture(mesh.id, mesh.asset);
            const auto positions = state->pose.mesh_positions(mesh.id);
            const auto rest = mesh.definition->vertices();
            const auto indices = mesh.definition->indices();
            if (!binding || positions.size() != rest.size() || positions.empty() ||
                positions.size() > std::numeric_limits<int>::max() ||
                indices.size() > std::numeric_limits<int>::max()) return -1;
            DrawMesh draw{mesh.order, mesh.slot, {*binding, static_cast<std::uint32_t>(positions.size()),
                static_cast<std::uint32_t>(indices.size()), static_cast<float>(mesh.tint[0]),
                static_cast<float>(mesh.tint[1]), static_cast<float>(mesh.tint[2]), static_cast<float>(mesh.tint[3])},
                {}, {indices.begin(), indices.end()}};
            draw.info.blend = static_cast<std::uint32_t>(mesh.blend);
            draw.info.sr = static_cast<float>(mesh.secondary_tint[0]);
            draw.info.sg = static_cast<float>(mesh.secondary_tint[1]);
            draw.info.sb = static_cast<float>(mesh.secondary_tint[2]);
            draw.vertices.reserve(positions.size());
            for (std::size_t i = 0; i < positions.size(); ++i) {
                const auto v = vertex(positions[i], mesh.uv_transform.local_to_world(rest[i].uv));
                if (!v) return -1;
                draw.vertices.push_back(*v);
            }
            frame.push_back(std::move(draw));
        }
        std::ranges::sort(frame, {}, [](const DrawMesh& draw) { return std::pair{draw.order, draw.slot}; });
        if (!state->pose.clipping_masks().empty()) {
            const auto slots = state->pose.painter_slots();
            std::vector<DrawMesh> masked;
            auto next = frame.begin();
            const EvaluatedClippingMask* active = nullptr;
            const auto write_mask = [&](const EvaluatedClippingMask& mask, std::uint32_t operation) {
                DrawMesh draw{0, mask.slot, {0, static_cast<std::uint32_t>(mask.vertices.size()),
                    static_cast<std::uint32_t>(mask.indices.size()), 1, 1, 1, 1},
                    {}, {mask.indices.begin(), mask.indices.end()}};
                draw.info.mask = operation;
                for (const auto point : mask.vertices) {
                    const auto v = vertex(point, {});
                    if (!v) return false;
                    draw.vertices.push_back(*v);
                }
                masked.push_back(std::move(draw));
                return true;
            };
            for (const auto slot : slots) {
                while (next != frame.end() && next->slot == slot) {
                    if (active) next->info.mask = active->inverse ? 2U : 1U;
                    masked.push_back(std::move(*next++));
                }
                if (active && slot == active->end_slot) {
                    if (!write_mask(*active, 4)) return -1;
                    active = nullptr;
                }
                const auto mask = std::ranges::find(state->pose.clipping_masks(), slot, &EvaluatedClippingMask::slot);
                if (!active && mask != state->pose.clipping_masks().end()) {
                    if (!write_mask(*mask, 3)) return -1;
                    active = &*mask;
                }
            }
            if (next != frame.end() || active) return -1;
            frame.swap(masked);
        }
        if (frame.size() > 32768) return -1;
        state->frame.swap(frame);
        return static_cast<int>(state->frame.size());
    } catch (...) {
        return -1;
    }
}

DYNAMO_UNITY_API int dynamo_unity_mix(UnityRig* state, const LayerInput* input, unsigned count) noexcept {
    if (!state || count > 18 || (count && !input)) return -1;
    try {
        std::vector<AnimationLayer> layers;
        layers.reserve(count);
        for (unsigned index = 0; index < count; ++index) {
            const auto& layer = input[index];
            if (layer.clip < 0 || static_cast<std::size_t>(layer.clip) >= state->definition->clips.size() ||
                !std::isfinite(layer.weight) || layer.weight < 0 || layer.weight > 1 ||
                (layer.additive != 0 && layer.additive != 1)) return -1;
            const auto& clip = state->definition->clips[static_cast<std::size_t>(layer.clip)];
            if (layer.tick < 0 || layer.tick > clip->clip().duration) return -1;
            layers.push_back({clip.get(), layer.tick, layer.weight,
                layer.additive ? AnimationBlend::additive : AnimationBlend::override_value});
        }
        const auto result = render_layers(state, layers);
        if (result >= 0) state->layers.swap(layers);
        else static_cast<void>(render_layers(state, state->layers));
        return result;
    } catch (...) {
        return -1;
    }
}

DYNAMO_UNITY_API int dynamo_unity_sample(UnityRig* state, int clip_index, std::int64_t tick) noexcept {
    const LayerInput layer{tick, 1.0, clip_index, 0};
    if (clip_index == -1) return tick == 0 ? dynamo_unity_mix(state, nullptr, 0) : -1;
    return dynamo_unity_mix(state, &layer, 1);
}

DYNAMO_UNITY_API int dynamo_unity_bone_override(UnityRig* state, unsigned index,
                                             const LocalTransform* local, int, std::int64_t) noexcept {
    if (!state || index >= state->definition->bone_ids.size()) return -1;
    const auto bone = state->definition->rig->bones()[index].id;
    const auto previous = state->pose.bone_override(bone);
    if (local) {
        const Transform2D value{{local->m00, local->m01, local->m10, local->m11}, {local->x, local->y}};
        if (!state->pose.override_bone(bone, value)) return -1;
    } else {
        state->pose.clear_override(bone);
    }
    const auto count = render_layers(state, state->layers);
    if (count >= 0) return count;
    if (previous) static_cast<void>(state->pose.override_bone(bone, *previous));
    else state->pose.clear_override(bone);
    static_cast<void>(render_layers(state, state->layers));
    return -1;
}

DYNAMO_UNITY_API int dynamo_unity_appearance(UnityRig* state, int kind, const char* identity,
                                          const char* key, int frame, int, std::int64_t) noexcept {
    if (!state || !identity) return -1;
    try {
        const auto id = parse_object_id(identity);
        if (kind == 0) {
            if ((!id && *identity) || !state->pose.select_skin(id)) return -1;
            const auto result = render_layers(state, state->layers);
            if (result >= 0) state->skin = id;
            else {
                static_cast<void>(state->pose.select_skin(state->skin));
                static_cast<void>(render_layers(state, state->layers));
            }
            return result;
        }
        if (kind == 1) {
            if (!id || std::ranges::find(state->definition->rig->slots(), id, &CompiledRig::Slot::id)
                    == state->definition->rig->slots().end()) return -1;
            if (key && *key) {
                const auto valid = std::ranges::any_of(state->definition->rig->skins(), [&](const auto& record) {
                    const auto& skin = std::get<SkinDefinition>(record.rig);
                    return (record.id == state->skin || skin.fallback) &&
                        std::ranges::any_of(skin.entries, [&](const auto& entry) {
                            return entry.slot == id && entry.key == key;
                        });
                });
                if (!valid) return -1;
            }
            if (key) {
                if (!state->pose.override_slot(id, key)) return -1;
            } else state->pose.clear_slot_override(id);
            const auto result = render_layers(state, state->layers);
            if (result >= 0) {
                if (key) state->slots.insert_or_assign(id, key);
                else state->slots.erase(id);
            } else {
                if (const auto previous = state->slots.find(id); previous != state->slots.end())
                    static_cast<void>(state->pose.override_slot(id, previous->second));
                else state->pose.clear_slot_override(id);
                static_cast<void>(render_layers(state, state->layers));
            }
            return result;
        }
        if (kind != 2 || !id || frame < -1) return -1;
        const auto object = state->definition->package.project->object(id);
        const auto* region = object ? std::get_if<RegionDefinition>(&object->rig) : nullptr;
        if (!region || region->sequence.frames.empty() ||
            (frame >= 0 && static_cast<std::size_t>(frame) >= region->sequence.frames.size())) return -1;
        auto previous = state->sequence_frames.extract(id);
        if (frame >= 0) state->sequence_frames.emplace(id, region->sequence.frames[static_cast<std::size_t>(frame)]);
        const auto result = render_layers(state, state->layers);
        if (result < 0) {
            state->sequence_frames.erase(id);
            if (!previous.empty()) state->sequence_frames.insert(std::move(previous));
            static_cast<void>(render_layers(state, state->layers));
        }
        return result;
    } catch (...) {
        return -1;
    }
}

DYNAMO_UNITY_API int dynamo_unity_events(UnityRig* state, int clip, std::int64_t from,
                                           std::int64_t elapsed, int repeat) noexcept {
    if (!state || clip < 0 || elapsed < 0 || from < 0 ||
        static_cast<std::size_t>(clip) >= state->definition->clips.size()) return -1;
    try {
        state->events.clear();
        const auto& compiled = state->definition->clips[static_cast<std::size_t>(clip)];
        if (from > compiled->clip().duration) return -1;
        if (compiled->clip().events.empty() || elapsed == 0) return 0;
        AnimationPlayback clock;
        clock.bind(compiled);
        clock.seek(from);
        clock.repeat(repeat != 0);
        clock.play();
        if (!clock.advance(elapsed, state->events)) {
            state->events.clear();
            return -1;
        }
        return static_cast<int>(state->events.size());
    } catch (...) {
        state->events.clear();
        return -1;
    }
}

DYNAMO_UNITY_API int dynamo_unity_event(const UnityRig* state, unsigned index, EventView* output) noexcept {
    if (!state || !output || index >= state->events.size()) return 0;
    const auto& event = state->events[index];
    *output = {event.id, event.time, 0, event.name.data(), nullptr,
        static_cast<std::uint32_t>(event.name.size()), 0,
        static_cast<std::uint32_t>(event.payload.index()), 0};
    if (const auto* value = std::get_if<bool>(&event.payload)) output->boolean = *value ? 1U : 0U;
    if (const auto* value = std::get_if<double>(&event.payload)) output->number = *value;
    if (const auto* value = std::get_if<std::string>(&event.payload)) {
        output->text = value->data();
        output->text_size = static_cast<std::uint32_t>(value->size());
    }
    return 1;
}

DYNAMO_UNITY_API int dynamo_unity_draw(const UnityRig* state, unsigned index, DrawInfo* output) noexcept {
    if (!state || !output || index >= state->frame.size()) return 0;
    *output = state->frame[index].info;
    return 1;
}

DYNAMO_UNITY_API int dynamo_unity_geometry(const UnityRig* state, unsigned index, DrawVertex* vertices,
                                          unsigned vertex_count, std::uint32_t* indices, unsigned index_count) noexcept {
    if (!state || !vertices || !indices || index >= state->frame.size()) return 0;
    const auto& draw = state->frame[index];
    if (vertex_count != draw.vertices.size() || index_count != draw.indices.size()) return 0;
    std::ranges::copy(draw.vertices, vertices);
    std::ranges::copy(draw.indices, indices);
    return 1;
}

} // extern "C"
