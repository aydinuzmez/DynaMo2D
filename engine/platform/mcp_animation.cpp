#include "mcp_animation.hpp"

#include "foundation/deformation.hpp"
#include "foundation/project_format.hpp"
#include "foundation/skeleton.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <optional>

namespace foundation::mcp {
namespace {
constexpr double degrees = 180 / std::numbers::pi;
constexpr std::size_t max_keys = 2000;

constexpr std::array<const char*, 40> channel_names{
    "move_x", "move_y", "rotation", "scale_x", "scale_y", "shear_x", "shear_y", "red", "green", "blue", "alpha", "image",
    "draw_order", "mix", "ik_bend", "target_x", "target_y", "constraint_translation", "constraint_rotation",
    "constraint_scale", "constraint_shear", "ffd_x", "ffd_y", "warp_strength", "warp_x", "warp_y", "control",
    "stack_strength", "sequence_index", "sequence_rate", "sequence_mode", "path_position", "path_spacing",
    "path_rotation_mix", "physics_inertia", "physics_damping", "physics_strength", "physics_force_x", "physics_force_y",
    "physics_reset"};
static_assert(channel_names.size() == static_cast<unsigned>(AnimationChannel::physics_reset) + 1);

const char* channel_name(AnimationChannel channel) { return channel_names[static_cast<unsigned>(channel)]; }

bool angle(AnimationChannel channel) {
    return channel == AnimationChannel::rotation || channel == AnimationChannel::shear_x || channel == AnimationChannel::shear_y;
}
/// Channels that switch from one value to the next.
bool switches(AnimationChannel channel) {
    using enum AnimationChannel;
    return channel == attachment || channel == draw_order || channel == ik_bend || channel == physics_reset ||
           (channel >= sequence_index && channel <= sequence_mode);
}

double rounded(double value) {
    const auto result = std::round(value * 10000) / 10000;
    return result == 0 ? 0 : result;
}

double frame_of(const AnimationDefinition& clip, AnimationTick tick) {
    return rounded(static_cast<double>(tick) * clip.frames_per_second / static_cast<double>(animation_ticks_per_second));
}
} // namespace
AnimationTick tick_of(const AnimationDefinition& clip, double frame) {
    if (!std::isfinite(frame) || frame < 0 || frame > 1e6) throw Refusal{"A frame is out of range."};
    const auto tick = static_cast<AnimationTick>(
        std::round(frame * static_cast<double>(animation_ticks_per_second) / clip.frames_per_second));
    if (tick > clip.duration)
        throw Refusal{"The clip ends on frame " + std::to_string(static_cast<long long>(frame_of(clip, clip.duration))) + "."};
    return tick;
}
namespace {
const Json& member(const Json& object, const char* name) {
    if (!object.is_object() || !object.contains(name)) throw Refusal{std::string("Missing \"") + name + "\"."};
    return object.at(name);
}
double number(const Json& object, const char* name) {
    const auto& value = member(object, name);
    if (!value.is_number()) throw Refusal{std::string("Expected a number for \"") + name + "\"."};
    const auto result = value.get<double>();
    if (!std::isfinite(result)) throw Refusal{std::string("Expected a finite number for \"") + name + "\"."};
    return result;
}
double whole_frame(const Json& object, const char* name) {
    const auto frame = number(object, name);
    if (frame != std::trunc(frame)) throw Refusal{"Use whole frames."};
    return frame;
}
std::string text(const Json& object, const char* name) {
    const auto& value = member(object, name);
    if (!value.is_string()) throw Refusal{std::string("Expected text for \"") + name + "\"."};
    return value.get<std::string>();
}
void only(const Json& object, std::initializer_list<std::string_view> allowed) {
    if (!object.is_object()) throw Refusal{"Expected an object."};
    for (const auto& [name, value] : object.items())
        if (!std::ranges::contains(allowed, name)) throw Refusal{"Unknown field \"" + name + "\"."};
}

bool within(const Project& project, ObjectId id, ObjectId root) {
    for (auto record = project.object(id); record; record = project.object(record->parent)) {
        if (record->id == root) return true;
        if (!record->parent) break;
    }
    return false;
}

const char* kind_of(const RigDefinition& rig) {
    if (std::holds_alternative<BoneDefinition>(rig)) return "bone";
    if (std::holds_alternative<SlotDefinition>(rig)) return "slot";
    if (std::holds_alternative<RegionDefinition>(rig)) return "image";
    if (std::holds_alternative<MeshAttachmentDefinition>(rig)) return "mesh image";
    if (std::holds_alternative<ControlDefinition>(rig)) return "control";
    if (std::holds_alternative<SkinDefinition>(rig)) return "skin";
    if (std::holds_alternative<WarpDefinition>(rig)) return "warp";
    if (std::holds_alternative<WarpPointDefinition>(rig)) return "warp point";
    if (std::holds_alternative<StackStrengthDefinition>(rig)) return "deformer strength";
    if (const auto* constraint = std::get_if<ConstraintDefinition>(&rig)) {
        switch (constraint->kind) {
        case ConstraintKind::aim: return "aim constraint";
        case ConstraintKind::two_bone: return "IK constraint";
        case ConstraintKind::path: return "path constraint";
        case ConstraintKind::physics: return "physics constraint";
        default: return "transform constraint";
        }
    }
    return nullptr;
}

} // namespace

AnimationDefinition find_clip(const Project& project, ObjectId clip) {
    const auto record = project.object(clip);
    const auto* found = record ? std::get_if<AnimationDefinition>(&record->rig) : nullptr;
    if (!found) throw Refusal{"The clip does not exist. Give the identity of a clip, or only the plan to see its result."};
    return *found;
}

namespace {
double heading(const Transform2D& world) { return std::atan2(world.linear.m10, world.linear.m00) * degrees; }

const char* curve_name(Interpolation curve) {
    return curve == Interpolation::stepped ? "stepped" : curve == Interpolation::linear ? "linear" : "bezier";
}
} // namespace

Json describe_rig(const Project& project, ObjectId rig) {
    auto rigs = Json::array();
    ObjectId only_rig;
    for (const auto id : project.traversal()) {
        const auto record = project.object(id);
        if (!record || !std::holds_alternative<SkeletonDefinition>(record->rig)) continue;
        only_rig = id;
        rigs.push_back({{"id", id_string(id)}, {"name", record->name}});
    }
    if (!rig) {
        if (rigs.size() != 1) return {{"rigs", std::move(rigs)}, {"note", "Name one of these rigs."}};
        rig = only_rig;
    }
    const auto root = project.object(rig);
    if (!root || !std::holds_alternative<SkeletonDefinition>(root->rig)) throw Refusal{"The rig does not exist."};
    auto parts = Json::array(), clips = Json::array(), characters = Json::array();
    std::size_t points = 0;
    for (const auto id : project.traversal()) {
        const auto record = project.object(id);
        if (!record) continue;
        if (const auto* clip = std::get_if<AnimationDefinition>(&record->rig); clip && clip->rig == rig) {
            clips.push_back({{"id", id_string(id)}, {"name", record->name}, {"frames", frame_of(*clip, clip->duration)},
                             {"fps", clip->frames_per_second}});
            continue;
        }
        if (const auto* character = std::get_if<CharacterDefinition>(&record->rig);
            character && !character->external && character->skeleton == rig)
            characters.push_back({{"id", id_string(id)}, {"name", record->name}});
        if (id == rig || !within(project, id, rig)) continue;
        if (std::holds_alternative<FfdVertexDefinition>(record->rig)) {
            ++points;
            continue;
        }
        const auto* kind = kind_of(record->rig);
        if (!kind) continue;
        Json part{{"id", id_string(id)}, {"name", record->name}, {"kind", kind}, {"parent", id_string(record->parent)}};
        if (const auto* bone = std::get_if<BoneDefinition>(&record->rig)) {
            part["length"] = rounded(bone->length);
            if (const auto world = project.world_transform(id)) {
                const auto tip = world->local_to_world({bone->length, 0});
                part["start"] = {rounded(world->translation.x), rounded(world->translation.y)};
                part["end"] = {rounded(tip.x), rounded(tip.y)};
                part["world_rotation"] = rounded(heading(*world));
            }
            // Bones move along the axes of their parent, which often lies along a limb.
            const auto parent = project.world_transform(record->parent);
            part["move_x_direction"] = parent ? rounded(heading(*parent)) : 0.0;
            parts.push_back(std::move(part));
            continue;
        }
        if (const auto* slot = std::get_if<SlotDefinition>(&record->rig)) {
            part["image"] = slot->key;
            part["draw_order"] = slot->order;
        } else if (const auto* control = std::get_if<ControlDefinition>(&record->rig)) {
            part["value"] = control->value;
            part["minimum"] = control->minimum;
            part["maximum"] = control->maximum;
            if (!control->description.empty()) part["description"] = control->description;
        } else if (const auto* constraint = std::get_if<ConstraintDefinition>(&record->rig)) {
            part["bone"] = id_string(constraint->bone);
            if (constraint->child) part["child"] = id_string(constraint->child);
            if (constraint->target) part["target"] = id_string(constraint->target);
            else part["position"] = {rounded(constraint->position.x), rounded(constraint->position.y)};
            part["enabled"] = constraint->enabled;
        } else if (const auto* skin = std::get_if<SkinDefinition>(&record->rig)) {
            auto images = Json::array();
            for (const auto& entry : skin->entries)
                images.push_back({{"slot", id_string(entry.slot)}, {"value", entry.key}, {"image", id_string(entry.region)}});
            part["images"] = std::move(images);
        }
        auto channels = Json::array();
        for (unsigned i = 0; i < channel_names.size(); ++i)
            if (animation_target_matches(static_cast<AnimationChannel>(i), record->rig)) channels.push_back(channel_names[i]);
        if (!channels.empty()) part["channels"] = std::move(channels);
        parts.push_back(std::move(part));
    }
    Json result{{"rig", id_string(rig)}, {"name", root->name}, {"parts", std::move(parts)}, {"clips", std::move(clips)},
                {"bone_channels", Json(std::vector<std::string>(channel_names.begin(), channel_names.begin() + 7))},
                {"units", "Positions have X right and Y up. Angles are in degrees, counterclockwise. Bone keys are relative to the setup. move_x goes "
                          "in the move_x_direction of the bone, 0 is right and 90 is up, and move_y goes 90 degrees further. IK target "
                          "positions are absolute"}};
    if (!characters.empty()) result["characters"] = std::move(characters);
    if (points) result["deform_points"] = points;
    return result;
}

Json describe_clip(const Project& project, ObjectId id, const std::set<ObjectId>& parts) {
    const auto clip = find_clip(project, id);
    auto tracks = Json::array();
    for (const auto& track : clip.tracks) {
        if (track.keys.empty() || (!parts.empty() && !parts.contains(track.target))) continue;
        auto keys = Json::array();
        for (const auto& key : track.keys) {
            Json value;
            if (const auto* amount = std::get_if<double>(&key.value))
                value = rounded(angle(track.channel) ? *amount * degrees : *amount);
            else value = std::get<std::string>(key.value);
            keys.push_back({frame_of(clip, key.time), std::move(value), curve_name(key.interpolation)});
        }
        const auto part = project.object(track.target);
        tracks.push_back({{"part", id_string(track.target)}, {"name", part ? part->name : ""},
                          {"channel", channel_name(track.channel)}, {"keys", std::move(keys)}});
    }
    auto events = Json::array();
    for (const auto& event : clip.events) events.push_back({{"frame", frame_of(clip, event.time)}, {"name", event.name}});
    Json result{{"clip", id_string(id)}, {"name", project.object(id)->name}, {"rig", id_string(clip.rig)},
                {"frames", frame_of(clip, clip.duration)}, {"fps", clip.frames_per_second}, {"tracks", std::move(tracks)},
                {"key_format", {"frame", "value", "curve to the next key"}}};
    if (clip.loop) result["loop"] = {frame_of(clip, clip.loop->first), frame_of(clip, clip.loop->second)};
    if (!events.empty()) result["events"] = std::move(events);
    return result;
}

Json describe_poses(const Project& project, ObjectId id, const std::vector<double>& frames, const std::set<ObjectId>& parts) {
    if (frames.empty() || frames.size() > 120) throw Refusal{"Ask for 1 to 120 frames."};
    const auto clip = compile_animation(project, id);
    if (!clip) throw Refusal{clip.error().detail};
    const auto rig = compile_rig(project, (*clip)->clip().rig);
    if (!rig) throw Refusal{rig.error().detail};
    for (const auto part : parts)
        if (const auto record = project.object(part); !std::ranges::contains((*rig)->bones(), part, &CompiledRig::Bone::id) &&
            !(record && std::holds_alternative<MeshAttachmentDefinition>(record->rig)))
            throw Refusal{"A pose lists bones and mesh images only."};
    RigPose pose(*rig);
    AnimationMixer mixer;
    auto result = Json::array();
    for (const auto frame : frames) {
        const AnimationLayer layer{clip->get(), tick_of((*clip)->clip(), frame)};
        if (const auto sampled = mixer.sample(pose, std::span{&layer, std::size_t{1}}); !sampled)
            throw Refusal{sampled.error().detail};
        auto bones = Json::array();
        for (std::size_t i = 0; i < pose.world().size(); ++i) {
            const auto& bone = (*rig)->bones()[i];
            if (!parts.empty() && !parts.contains(bone.id)) continue;
            const auto& world = pose.world()[i];
            const auto tip = world.local_to_world({bone.definition.length, 0});
            bones.push_back({{"part", id_string(bone.id)}, {"name", bone.name},
                             {"start", {rounded(world.translation.x), rounded(world.translation.y)}},
                             {"end", {rounded(tip.x), rounded(tip.y)}}, {"world_rotation", rounded(heading(world))}});
        }
        result.push_back({{"frame", frame}, {"bones", std::move(bones)}});
        auto images = Json::array();
        for (const auto part : parts) {
            const auto points = pose.mesh_positions(part);
            if (points.empty()) continue;
            BoundingBox2D bounds;
            for (const auto point : points) bounds.expand(point);
            images.push_back({{"part", id_string(part)}, {"left", rounded(bounds.minimum.x)}, {"right", rounded(bounds.maximum.x)},
                              {"bottom", rounded(bounds.minimum.y)}, {"top", rounded(bounds.maximum.y)}});
        }
        if (!images.empty()) result.back()["images"] = std::move(images);
    }
    return {{"poses", std::move(result)}};
}

AnimationDefinition new_clip(const Project& project, const Json& request) {
    only(request, {"name", "rig", "frames", "fps", "loop"});
    AnimationDefinition clip;
    clip.rig = parse_object_id(text(request, "rig"));
    const auto rig = project.object(clip.rig);
    if (!rig || !std::holds_alternative<SkeletonDefinition>(rig->rig)) throw Refusal{"The rig does not exist."};
    const auto rate = request.contains("fps") ? whole_frame(request, "fps") : 24;
    if (rate < 1 || rate > 1000) throw Refusal{"The frame rate goes from 1 to 1000."};
    clip.frames_per_second = static_cast<unsigned>(rate);
    const auto frames = whole_frame(request, "frames");
    if (frames < 1 || frames > 100000) throw Refusal{"A clip has 1 to 100000 frames."};
    clip.duration = static_cast<AnimationTick>(std::round(frames * static_cast<double>(animation_ticks_per_second) / rate));
    if (request.contains("loop")) {
        if (!request.at("loop").is_boolean()) throw Refusal{"Expected true or false for \"loop\"."};
        if (request.at("loop").get<bool>()) clip.loop = std::pair{AnimationTick{}, clip.duration};
    }
    return clip;
}

namespace {
AnimationTrack& track_for(const Project& project, AnimationDefinition& clip, const Json& entry, bool create) {
    const auto target = parse_object_id(text(entry, "part"));
    const auto record = project.object(target);
    if (!record || !within(project, target, clip.rig)) throw Refusal{"A part does not belong to the rig of this clip."};
    const auto wanted = text(entry, "channel");
    const auto name = std::ranges::find(channel_names, wanted, [](const char* item) { return std::string_view(item); });
    const auto channel = static_cast<AnimationChannel>(name - channel_names.begin());
    if (name == channel_names.end() || !animation_target_matches(channel, record->rig))
        throw Refusal{"\"" + record->name + "\" has no channel \"" + wanted + "\"."};
    const auto found = std::ranges::find_if(clip.tracks, [&](const AnimationTrack& track) {
        return track.target == target && track.channel == channel;
    });
    if (found != clip.tracks.end()) return *found;
    if (!create) throw Refusal{"\"" + record->name + "\" has no keys on \"" + wanted + "\"."};
    return clip.tracks.emplace_back(AnimationTrack{target, channel, {}});
}

void write_keys(const Project& project, ClipDraft& draft, const Json& request) {
    only(request, {"keys", "remove"});
    auto& clip = draft.clip;
    const auto list = [&](const char* name) {
        const auto value = request.value(name, Json::array());
        if (!value.is_array() || value.size() > max_keys) throw Refusal{"Send up to 2000 keys at once."};
        return value;
    };
    const auto keys = list("keys"), removed = list("remove");
    if (keys.empty() && removed.empty()) throw Refusal{"Send keys to write or to remove."};
    for (const auto& entry : removed) {
        only(entry, {"part", "channel", "frame"});
        auto& track = track_for(project, clip, entry, false);
        const auto time = tick_of(clip, number(entry, "frame"));
        if (!std::erase_if(track.keys, [&](const AnimationKey& key) { return key.time == time; }))
            throw Refusal{"There is no key to remove on frame " + std::to_string(static_cast<long long>(number(entry, "frame"))) + "."};
    }
    std::set<std::tuple<ObjectId, AnimationChannel, AnimationTick>> written;
    for (const auto& entry : keys) {
        only(entry, {"part", "channel", "frame", "value", "curve"});
        auto& track = track_for(project, clip, entry, true);
        AnimationKey key;
        key.time = tick_of(clip, whole_frame(entry, "frame"));
        if (!written.emplace(track.target, track.channel, key.time).second)
            throw Refusal{"Two keys of one channel share a frame."};
        if (track.channel == AnimationChannel::attachment) key.value = text(entry, "value");
        else key.value = angle(track.channel) ? number(entry, "value") / degrees : number(entry, "value");
        const auto curve = entry.contains("curve") ? text(entry, "curve") : std::string{"smooth"};
        if (switches(track.channel) || curve == "stepped") key.interpolation = Interpolation::stepped;
        else if (curve == "linear") key.interpolation = Interpolation::linear;
        else if (curve == "smooth") key.interpolation = Interpolation::bezier;
        else throw Refusal{"A curve is smooth, linear or stepped."};
        const auto place = std::ranges::lower_bound(track.keys, key.time, {}, &AnimationKey::time);
        const bool occupied = place != track.keys.end() && place->time == key.time;
        key.id = occupied ? place->id : ++draft.watermark;
        if (key.interpolation == Interpolation::bezier) draft.smooth.insert(key.id);
        else draft.smooth.erase(key.id);
        if (occupied) *place = key;
        else track.keys.insert(place, key);
    }
}

Json copy_keys(const Project& project, ClipDraft& draft, const Json& request) {
    only(request, {"from", "until", "to", "sides", "parts"});
    auto& clip = draft.clip;
    const auto from = tick_of(clip, whole_frame(request, "from"));
    const auto until = request.contains("until") ? tick_of(clip, whole_frame(request, "until")) : from;
    const auto to = tick_of(clip, whole_frame(request, "to"));
    const auto sides = request.contains("sides") ? text(request, "sides") : std::string{"same"};
    if (until < from) throw Refusal{"\"until\" lies before \"from\"."};
    if (sides != "same" && sides != "opposite" && sides != "mirrored")
        throw Refusal{"\"sides\" is same, opposite or mirrored."};
    std::set<ObjectId> parts;
    const auto wanted = request.value("parts", Json::array());
    if (!wanted.is_array()) throw Refusal{"Expected a list for \"parts\"."};
    for (const auto& part : wanted) {
        const auto id = part.is_string() ? parse_object_id(part.get<std::string>()) : ObjectId{};
        if (!within(project, id, clip.rig)) throw Refusal{"A part does not belong to the rig of this clip."};
        parts.insert(id);
    }
    std::vector<AnimationKeyEdit> keys;
    for (const auto& track : clip.tracks)
        for (const auto& key : track.keys)
            if (key.time >= from && key.time <= until && (parts.empty() || parts.contains(track.target)))
                keys.push_back({track.target, track.channel, key.id, key});
    if (keys.empty()) throw Refusal{"There are no keys to copy on these frames."};
    if (keys.size() > max_keys) throw Refusal{"Copy up to 2000 keys at once."};
    if (std::ranges::any_of(keys, [&](const auto& key) { return key.value->time + to - from > clip.duration; }))
        throw Refusal{"The copied keys do not fit before the end of the clip."};
    // Authored curves are copied as they are. New keys of this draft get their curve at their new place.
    const bool smooth = std::ranges::all_of(keys, [&](const auto& key) {
        return key.value->interpolation != Interpolation::bezier || draft.smooth.contains(key.id);
    });
    Json notes = Json::object();
    if (sides != "same") {
        auto swapped = swap_sides(project, clip.rig, keys, sides == "mirrored" ? SideValues::mirror : SideValues::keep);
        auto unmatched = Json::array();
        for (const auto part : swapped.unmatched)
            if (const auto record = project.object(part)) unmatched.push_back(record->name);
        if (!unmatched.empty()) notes["no_opposite_part"] = std::move(unmatched);
        if (swapped.skipped) notes["left_out"] = std::to_string(swapped.skipped) + " image, draw order or mesh keys";
        keys = std::move(swapped.keys);
    }
    const auto plan = plan_key_paste(clip, keys, to - from, draft.watermark);
    for (const auto& edit : plan.edits) {
        if (!edit.value) continue;
        auto track = std::ranges::find_if(clip.tracks, [&](const AnimationTrack& item) {
            return item.target == edit.target && item.channel == edit.channel;
        });
        if (track == clip.tracks.end()) {
            clip.tracks.push_back({edit.target, edit.channel, {}});
            track = std::prev(clip.tracks.end());
        }
        const auto place = std::ranges::find(track->keys, edit.id, &AnimationKey::id);
        if (place == track->keys.end()) track->keys.push_back(*edit.value);
        else *place = *edit.value;
        std::ranges::sort(track->keys, {}, &AnimationKey::time);
        draft.watermark = std::max(draft.watermark, edit.id);
    }
    for (const auto& track : clip.tracks)
        for (const auto& key : track.keys) {
            if (!plan.keys.contains(key.id)) continue;
            if (smooth && key.interpolation == Interpolation::bezier) draft.smooth.insert(key.id);
            else draft.smooth.erase(key.id);
        }
    return notes;
}
} // namespace

Json run_step(const Project& project, ClipDraft& draft, const Json& step) {
    if (step.is_object() && step.contains("copy")) {
        only(step, {"copy"});
        return copy_keys(project, draft, step.at("copy"));
    }
    write_keys(project, draft, step);
    return Json::object();
}

void finish(ClipDraft& draft, bool join_loop) {
    auto& clip = draft.clip;
    std::erase_if(clip.tracks, [](const AnimationTrack& track) { return track.keys.empty(); });
    for (auto& track : clip.tracks)
        for (std::size_t i = 0; i < track.keys.size(); ++i)
            if (draft.smooth.contains(track.keys[i].id)) track.keys[i].handles = smooth_handles(track, i, clip.loop);
    if (join_loop)
        for (const auto& edit : smooth_loop(clip).edits)
            for (auto& track : clip.tracks)
                for (auto& key : track.keys)
                    if (key.id == edit.id && edit.value) key = *edit.value;
    clip.last_identity = std::max(clip.last_identity, draft.watermark);
}

namespace {
/// Every bone end and mesh point on every frame of a clip. The clip is added to `project`, which is a private copy.
std::vector<std::vector<Vector2>> movement(Project& project, const AnimationDefinition& clip) {
    const auto added = project.execute(CreateObject{"Movement", {}, {}, {}, clip}, {project.id(), project.revision()});
    if (!added) throw Refusal{added.error().detail};
    const auto compiled = compile_animation(project, added->created_objects.front());
    if (!compiled) throw Refusal{compiled.error().detail};
    const auto rig = compile_rig(project, clip.rig);
    if (!rig) throw Refusal{rig.error().detail};
    RigPose pose(*rig);
    AnimationMixer mixer;
    std::vector<std::vector<Vector2>> frames;
    const auto step = animation_ticks_per_second / static_cast<AnimationTick>(clip.frames_per_second);
    for (AnimationTick time = 0; time <= clip.duration; time += std::max<AnimationTick>(1, step)) {
        const AnimationLayer layer{compiled->get(), time};
        if (const auto sampled = mixer.sample(pose, std::span{&layer, std::size_t{1}}); !sampled) throw Refusal{sampled.error().detail};
        auto& points = frames.emplace_back();
        for (std::size_t i = 0; i < pose.world().size(); ++i) {
            points.push_back(pose.world()[i].translation);
            points.push_back(pose.world()[i].local_to_world({pose.bone_length(i), 0}));
        }
        for (const auto& mesh : pose.meshes()) {
            const auto positions = pose.mesh_positions(mesh.id);
            points.insert(points.end(), positions.begin(), positions.end());
        }
    }
    return frames;
}
double distance(const std::vector<std::vector<Vector2>>& left, const std::vector<std::vector<Vector2>>& right) {
    double furthest = 0;
    for (std::size_t frame = 0; frame < left.size(); ++frame) {
        // Another mesh on the same frame is never the same movement.
        if (left[frame].size() != right[frame].size()) return std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i < left[frame].size(); ++i)
            furthest = std::max(furthest, std::hypot(left[frame][i].x - right[frame][i].x, left[frame][i].y - right[frame][i].y));
    }
    return furthest;
}
std::size_t count_keys(const AnimationDefinition& clip) {
    std::size_t count = 0;
    for (const auto& track : clip.tracks) count += track.keys.size();
    return count;
}
} // namespace

Json simplify(const Project& project, const AnimationDefinition& before, ClipDraft& draft, const Json& request) {
    only(request, {"movement", "keep", "existing"});
    const auto rig = compile_rig(project, draft.clip.rig);
    if (!rig) throw Refusal{rig.error().detail};
    RigPose setup(*rig);
    const auto bones = (*rig)->bones();
    BoundingBox2D bounds;
    for (std::size_t i = 0; i < bones.size(); ++i) {
        bounds.expand(setup.world()[i].translation);
        bounds.expand(setup.world()[i].local_to_world({bones[i].definition.length, 0}));
    }
    const auto size = bounds.empty() ? 0.0 : std::max(bounds.maximum.x - bounds.minimum.x, bounds.maximum.y - bounds.minimum.y);
    const auto limit = request.contains("movement") ? number(request, "movement") : size * 0.005;
    if (!(limit > 0)) throw Refusal{"\"movement\" is the largest distance that a point may change, above 0."};
    const auto existing = request.value("existing", Json(false)), frames = request.value("keep", Json::array());
    if (!existing.is_boolean()) throw Refusal{"Expected true or false for \"existing\"."};
    if (!frames.is_array()) throw Refusal{"Expected a list of frames for \"keep\"."};
    std::set<AnimationTick> kept;
    for (const auto& frame : frames) {
        if (!frame.is_number()) throw Refusal{"Expected frame numbers."};
        kept.insert(tick_of(draft.clip, frame.get<double>()));
    }
    if (draft.clip.loop) kept.insert({draft.clip.loop->first, draft.clip.loop->second});
    std::map<std::uint64_t, const AnimationKey*> old;
    for (const auto& track : before.tracks)
        for (const auto& key : track.keys) old.emplace(key.id, &key);
    const auto may_change = [&](const AnimationKey& key) {
        const auto found = old.find(key.id);
        return existing.get<bool>() || found == old.end() || *found->second != key;
    };
    const auto keep = [&](const AnimationKey& key) { return kept.contains(key.time); };

    /// How far the value of a channel may be off so that the parts which it moves stay near the limit.
    const auto tolerance = [&](const AnimationTrack& track) {
        using enum AnimationChannel;
        double reach = size;
        if (const auto bone = std::ranges::find(bones, track.target, &CompiledRig::Bone::id); bone != bones.end()) {
            const auto from = setup.world()[static_cast<std::size_t>(bone - bones.begin())].translation;
            reach = bone->definition.length;
            for (std::size_t i = 0; i < bones.size(); ++i)
                if (bones[i].id == track.target || within(project, bones[i].id, track.target)) {
                    const auto end = setup.world()[i].local_to_world({bones[i].definition.length, 0});
                    reach = std::max(reach, std::hypot(end.x - from.x, end.y - from.y));
                }
        }
        const auto turn = limit / std::max(reach, limit * 10);
        switch (track.channel) {
        case translation_x: case translation_y: case constraint_x: case constraint_y: case ffd_x: case ffd_y:
        case warp_point_x: case warp_point_y: return limit;
        case rotation: case shear_x: case shear_y: case scale_x: case scale_y: return turn;
        case control_value: {
            const auto record = project.object(track.target);
            const auto* control = record ? std::get_if<ControlDefinition>(&record->rig) : nullptr;
            return control ? std::abs(control->maximum - control->minimum) * 0.03 : 0.01;
        }
        default: return 0.01;
        }
    };
    const auto encoded = ProjectFormat::encode(project);
    if (!encoded) throw Refusal{encoded.error().detail};
    auto copy = ProjectFormat::decode(*encoded);
    if (!copy) throw Refusal{copy.error().detail};
    const auto original = movement(**copy, draft.clip);
    const auto frame = std::max<AnimationTick>(1, animation_ticks_per_second / static_cast<AnimationTick>(draft.clip.frames_per_second));
    const auto count = count_keys(draft.clip);
    double furthest = 0;
    // Small errors of several channels add up along a limb, so the values get less room until the movement fits.
    auto result = draft.clip;
    double share = 1;
    for (int attempt = 0; attempt < 12; ++attempt, share *= 0.7) {
        for (std::size_t i = 0; i < result.tracks.size(); ++i)
            result.tracks[i] = reduce_keys(draft.clip.tracks[i], tolerance(draft.clip.tracks[i]) * share, frame, may_change, keep);
        furthest = distance(original, movement(**copy, result));
        if (furthest <= limit) break;
        if (attempt == 11) {
            result = draft.clip;
            furthest = 0;
        }
    }
    // One sensitive part must not cost the others their room.
    if (share < 1)
        for (std::size_t i = 0; i < result.tracks.size(); ++i) {
            auto fewer = reduce_keys(draft.clip.tracks[i], tolerance(draft.clip.tracks[i]), frame, may_change, keep);
            if (fewer.keys.size() >= result.tracks[i].keys.size()) continue;
            std::swap(fewer, result.tracks[i]);
            if (const auto now = distance(original, movement(**copy, result)); now <= limit) furthest = now;
            else std::swap(fewer, result.tracks[i]);
        }
    draft.clip = std::move(result);
    return {{"before", count}, {"after", count_keys(draft.clip)}, {"largest_change", rounded(furthest)}, {"allowed", rounded(limit)}};
}

std::vector<AnimationKeyEdit> key_changes(const AnimationDefinition& before, const AnimationDefinition& after) {
    std::map<std::uint64_t, const AnimationKey*> old, now;
    for (const auto& track : before.tracks)
        for (const auto& key : track.keys) old.emplace(key.id, &key);
    std::vector<AnimationKeyEdit> edits;
    for (const auto& track : after.tracks)
        for (const auto& key : track.keys) {
            now.emplace(key.id, &key);
            if (const auto found = old.find(key.id); found == old.end() || *found->second != key)
                edits.push_back({track.target, track.channel, key.id, key});
        }
    for (const auto& track : before.tracks)
        for (const auto& key : track.keys)
            if (!now.contains(key.id)) edits.push_back({track.target, track.channel, key.id, std::nullopt});
    return edits;
}

Json summarize(const Project& project, const AnimationDefinition& before, std::span<const AnimationKeyEdit> edits) {
    std::set<std::uint64_t> old;
    for (const auto& track : before.tracks)
        for (const auto& key : track.keys) old.insert(key.id);
    std::size_t added = 0, changed = 0, removed = 0;
    std::set<ObjectId> parts;
    for (const auto& edit : edits) {
        parts.insert(edit.target);
        ++(!edit.value ? removed : old.contains(edit.id) ? changed : added);
    }
    auto names = Json::array();
    for (const auto part : parts)
        if (const auto record = project.object(part)) names.push_back(record->name);
    return {{"added", added}, {"changed", changed}, {"removed", removed}, {"parts", std::move(names)}};
}

namespace {
/// The outer points of a lattice of three by three, in order around its center.
constexpr std::array<std::array<std::uint32_t, 2>, 8> ring{{{0, 0}, {1, 0}, {2, 0}, {2, 1}, {2, 2}, {1, 2}, {0, 2}, {0, 1}}};
struct ScreenPlace { const char* name; Vector2 direction; };
constexpr std::array<ScreenPlace, 8> places{{{"bottom left", {-1, -1}}, {"bottom", {0, -1}}, {"bottom right", {1, -1}},
    {"right", {1, 0}}, {"top right", {1, 1}}, {"top", {0, 1}}, {"top left", {-1, 1}}, {"left", {-1, 0}}}};

/// Lattice point of every place on the screen. The image can lie in any direction and can be mirrored, so the ring of
/// points is turned until it fits best.
std::map<std::string, std::array<std::uint32_t, 2>> screen_points(const WarpGrid& grid, const Transform2D& to_screen) {
    std::array<Vector2, ring.size()> at;
    BoundingBox2D bounds;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        at[i] = to_screen.local_to_world({std::lerp(grid.minimum.x, grid.maximum.x, ring[i][0] / 2.0),
                                          std::lerp(grid.minimum.y, grid.maximum.y, ring[i][1] / 2.0)});
        bounds.expand(at[i]);
    }
    const auto width = bounds.maximum.x - bounds.minimum.x, height = bounds.maximum.y - bounds.minimum.y;
    if (!(width > 0) || !(height > 0)) throw Refusal{"The image has no area."};
    const auto index = [](std::size_t place, std::size_t turn, bool mirror) {
        return (mirror ? 2 * ring.size() - place - 1 + turn : place + turn) % ring.size();
    };
    auto best = std::numeric_limits<double>::max();
    std::size_t best_turn = 0;
    bool best_mirror = false;
    for (const bool mirror : {false, true})
        for (std::size_t turn = 0; turn < ring.size(); ++turn) {
            double distance = 0;
            for (std::size_t i = 0; i < places.size(); ++i) {
                const auto point = at[index(i, turn, mirror)];
                const auto x = 2 * (point.x - bounds.minimum.x) / width - 1 - places[i].direction.x;
                const auto y = 2 * (point.y - bounds.minimum.y) / height - 1 - places[i].direction.y;
                distance += x * x + y * y;
            }
            // Small differences by rounding must not decide.
            if (distance < best - 1e-9) {
                best = distance;
                best_turn = turn;
                best_mirror = mirror;
            }
        }
    std::map<std::string, std::array<std::uint32_t, 2>> result{{"middle", {1, 1}}};
    for (std::size_t i = 0; i < places.size(); ++i) result.emplace(places[i].name, ring[index(i, best_turn, best_mirror)]);
    return result;
}

/// Even grid over a whole image, fine enough for a smooth bend.
MeshGeometry image_grid() {
    constexpr std::uint64_t cells = 6;
    MeshGeometry grid;
    const auto vertex = [](std::uint64_t x, std::uint64_t y) { return MeshVertexId{1, y * (cells + 1) + x + 1}; };
    for (std::uint64_t y = 0; y <= cells; ++y)
        for (std::uint64_t x = 0; x <= cells; ++x) {
            const Vector2 uv{static_cast<double>(x) / cells, 1 - static_cast<double>(y) / cells};
            grid.vertices.push_back({vertex(x, y), {}, uv, {}});
        }
    std::uint64_t face = 0;
    for (std::uint64_t y = 0; y < cells; ++y)
        for (std::uint64_t x = 0; x < cells; ++x) {
            grid.triangles.push_back({{1, ++face}, {{vertex(x, y), vertex(x + 1, y), vertex(x + 1, y + 1)}}});
            grid.triangles.push_back({{1, ++face}, {{vertex(x, y), vertex(x + 1, y + 1), vertex(x, y + 1)}}});
        }
    return grid;
}
} // namespace

WarpPlan plan_warp(const Project& project, const Json& request) {
    only(request, {"image", "controls"});
    const auto image_id = parse_object_id(text(request, "image"));
    const auto image = project.object(image_id);
    const auto* attachment = image ? std::get_if<MeshAttachmentDefinition>(&image->rig) : nullptr;
    const auto* region = image ? std::get_if<RegionDefinition>(&image->rig) : nullptr;
    if (!attachment && !region) throw Refusal{"Name an image or a mesh image from read_rig."};
    if (region && !region->sequence.frames.empty()) throw Refusal{"An image sequence cannot become a mesh here."};
    auto root = project.object(image->parent);
    while (root && !std::holds_alternative<SkeletonDefinition>(root->rig)) root = project.object(root->parent);
    if (!root) throw Refusal{"The image does not belong to a rig."};

    WarpPlan plan;
    const auto add = [&](CreateObject command) {
        plan.commands.emplace_back(std::move(command));
        return rig_transaction_ref(plan.commands.size() - 1);
    };
    ObjectId mesh_id;
    MeshDefinition mesh;
    Transform2D local;
    if (region) {
        const auto geometry = image_grid();
        auto converted = mesh_from_region(project, image_id, &geometry);
        if (!converted) throw Refusal{converted.error().detail};
        plan.commands = std::move(*converted);
        mesh_id = rig_transaction_ref(0);
        mesh = std::get<MeshDefinition>(std::get<CreateObject>(plan.commands.front()).rig);
    } else {
        mesh_id = attachment->mesh;
        local = image->local;
        const auto record = project.object(mesh_id);
        const auto* found = record ? std::get_if<MeshDefinition>(&record->rig) : nullptr;
        if (!found) throw Refusal{"The mesh of this image is missing."};
        mesh = *found;
    }

    ObjectId warp_id;
    WarpGrid grid{{}, {}, 3, 3, WarpInterpolation::cubic_bspline};
    std::map<std::array<std::uint32_t, 2>, ObjectId> points;
    if (!region)
        for (const auto child : project.children(mesh_id)) {
            const auto record = project.object(child);
            const auto* warp = record ? std::get_if<WarpDefinition>(&record->rig) : nullptr;
            if (!warp || !warp->enabled || warp->grid.columns != 3 || warp->grid.rows != 3) continue;
            warp_id = child;
            grid = warp->grid;
            for (const auto id : project.children(child))
                if (const auto point = project.object(id))
                    if (const auto* placed = std::get_if<WarpPointDefinition>(&point->rig))
                        points.emplace(std::array{placed->column, placed->row}, id);
            break;
        }
    const bool new_warp = !warp_id;
    if (new_warp) {
        BoundingBox2D bounds;
        for (const auto& vertex : mesh.vertices) bounds.expand(vertex.position);
        grid.minimum = bounds.minimum;
        grid.maximum = bounds.maximum;
        warp_id = add({image->name + " Warp", mesh_id, {}, {}, WarpDefinition{grid}});
    }
    const auto to_screen = mesh.mesh_to_bind * local;
    const auto& axes = to_screen.linear;
    const auto determinant = axes.m00 * axes.m11 - axes.m01 * axes.m10;
    if (!(std::abs(determinant) > 1e-9)) throw Refusal{"The image has no area."};
    const auto named = screen_points(grid, to_screen);

    const auto& controls = member(request, "controls");
    if (!controls.is_array() || controls.empty() || controls.size() > 8) throw Refusal{"Send 1 to 8 controls."};
    std::set<std::string> names;
    int order = 0;
    for (const auto id : project.traversal()) {
        const auto record = project.object(id);
        if (!record || !std::holds_alternative<ControlDefinition>(record->rig) || !within(project, id, root->id)) continue;
        names.insert(record->name);
        order = std::max(order, std::get<ControlDefinition>(record->rig).order + 1);
    }
    auto report = Json::array();
    for (const auto& entry : controls) {
        only(entry, {"name", "description", "points"});
        const auto name = text(entry, "name");
        if (!names.insert(name).second) throw Refusal{"This rig already has a control \"" + name + "\"."};
        ControlDefinition definition;
        definition.description = entry.contains("description") ? text(entry, "description") : name;
        definition.unit = "normalized";
        definition.group = image->name;
        definition.order = order++;
        const auto control = add({name, root->id, {}, {}, definition});
        const auto& moves = member(entry, "points");
        if (!moves.is_array() || moves.empty() || moves.size() > named.size()) throw Refusal{"A control moves 1 to 9 points."};
        std::set<std::string> used;
        for (const auto& move : moves) {
            only(move, {"at", "x", "y"});
            const auto at = text(move, "at");
            const auto found = named.find(at);
            if (found == named.end())
                throw Refusal{"A point is top left, top, top right, left, middle, right, bottom left, bottom or bottom right."};
            if (!used.insert(at).second) throw Refusal{"The control \"" + name + "\" names a point twice."};
            const auto x = move.contains("x") ? number(move, "x") : 0.0, y = move.contains("y") ? number(move, "y") : 0.0;
            if (x == 0 && y == 0) throw Refusal{"The point \"" + at + "\" does not move."};
            auto [point, missing] = points.try_emplace(found->second);
            if (missing)
                point->second = add({image->name + " Warp " + at, warp_id, {}, {},
                                     WarpPointDefinition{found->second[0], found->second[1], {}}});
            const Vector2 offset{(axes.m11 * x - axes.m01 * y) / determinant, (axes.m00 * y - axes.m10 * x) / determinant};
            const auto drive = [&](AnimationChannel property, const char* axis, double amount) {
                if (std::abs(amount) < 1e-9) return;
                static_cast<void>(add({name + " " + at + " " + axis, root->id, {}, {},
                    DriveDefinition{control, point->second, property, {{-1, -amount}, {0, 0}, {1, amount}}}}));
            };
            drive(AnimationChannel::warp_point_x, "X", offset.x);
            drive(AnimationChannel::warp_point_y, "Y", offset.y);
        }
        report.push_back({{"name", name}, {"points", moves.size()}});
    }
    plan.report = {{"rig", id_string(root->id)}, {"image", image->name}, {"new_mesh", region != nullptr}, {"new_warp", new_warp},
                   {"controls", std::move(report)}};
    return plan;
}

void refer_to_created(AnimationDefinition& clip, std::span<const ProjectCommand> commands, std::span<const ObjectId> created) {
    std::map<ObjectId, ObjectId> references;
    std::size_t next = 0;
    for (std::size_t i = 0; i < commands.size() && next < created.size(); ++i)
        if (std::holds_alternative<CreateObject>(commands[i])) references.emplace(created[next++], rig_transaction_ref(i));
    for (auto& track : clip.tracks)
        if (const auto found = references.find(track.target); found != references.end()) track.target = found->second;
}

} // namespace foundation::mcp
