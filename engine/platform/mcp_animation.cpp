#include "mcp_animation.hpp"

#include "foundation/project_format.hpp"
#include "foundation/skeleton.hpp"

#include <algorithm>
#include <array>
#include <cmath>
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
AnimationTick tick_of(const AnimationDefinition& clip, double frame) {
    if (!std::isfinite(frame) || frame < 0 || frame > 1e6) throw Refusal{"A frame is out of range."};
    const auto tick = static_cast<AnimationTick>(
        std::round(frame * static_cast<double>(animation_ticks_per_second) / clip.frames_per_second));
    if (tick > clip.duration)
        throw Refusal{"The clip ends on frame " + std::to_string(static_cast<long long>(frame_of(clip, clip.duration))) + "."};
    return tick;
}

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
    auto parts = Json::array(), clips = Json::array();
    std::size_t points = 0;
    for (const auto id : project.traversal()) {
        const auto record = project.object(id);
        if (!record) continue;
        if (const auto* clip = std::get_if<AnimationDefinition>(&record->rig); clip && clip->rig == rig) {
            clips.push_back({{"id", id_string(id)}, {"name", record->name}, {"frames", frame_of(*clip, clip->duration)},
                             {"fps", clip->frames_per_second}});
            continue;
        }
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
        if (!std::ranges::contains((*rig)->bones(), part, &CompiledRig::Bone::id)) throw Refusal{"A pose lists bones only."};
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

} // namespace foundation::mcp
