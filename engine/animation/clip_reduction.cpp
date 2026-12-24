#include "foundation/animation.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace foundation {
namespace {
using Movement = std::vector<std::vector<Vector2>>;

bool within(const Project& project, ObjectId id, ObjectId root) {
    for (auto record = project.object(id); record; record = project.object(record->parent)) {
        if (record->id == root) return true;
        if (!record->parent) break;
    }
    return false;
}

std::size_t count_keys(const AnimationDefinition& clip) {
    std::size_t count = 0;
    for (const auto& track : clip.tracks) count += track.keys.size();
    return count;
}

/// Every bone end and mesh point on every frame of a clip.
ProjectResult<Movement> movement(const Project& project, const std::shared_ptr<const CompiledRig>& rig, const AnimationDefinition& clip) {
    const auto compiled = compile_animation(project, {}, clip);
    if (!compiled) return std::unexpected(compiled.error());
    RigPose pose(rig);
    AnimationMixer mixer;
    Movement frames;
    const auto step = std::max<AnimationTick>(1, animation_ticks_per_second / static_cast<AnimationTick>(clip.frames_per_second));
    for (AnimationTick time = 0; time <= clip.duration; time += step) {
        const AnimationLayer layer{compiled->get(), time};
        if (const auto sampled = mixer.sample(pose, std::span{&layer, std::size_t{1}}); !sampled) return std::unexpected(sampled.error());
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

double distance(const Movement& left, const Movement& right) {
    double furthest = 0;
    for (std::size_t frame = 0; frame < left.size(); ++frame) {
        // Another mesh on the same frame is never the same movement.
        if (left[frame].size() != right[frame].size()) return std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i < left[frame].size(); ++i)
            furthest = std::max(furthest, std::hypot(left[frame][i].x - right[frame][i].x, left[frame][i].y - right[frame][i].y));
    }
    return furthest;
}

double setup_size(const CompiledRig& rig, const RigPose& setup) {
    BoundingBox2D bounds;
    for (std::size_t i = 0; i < rig.bones().size(); ++i) {
        bounds.expand(setup.world()[i].translation);
        bounds.expand(setup.world()[i].local_to_world({rig.bones()[i].definition.length, 0}));
    }
    return bounds.empty() ? 0.0 : std::max(bounds.maximum.x - bounds.minimum.x, bounds.maximum.y - bounds.minimum.y);
}
} // namespace

ProjectResult<double> suggested_key_movement(const Project& project, ObjectId rig) {
    const auto compiled = compile_rig(project, rig);
    if (!compiled) return std::unexpected(compiled.error());
    return setup_size(**compiled, RigPose(*compiled)) * 0.005;
}

ProjectResult<ClipReduction> reduce_clip_keys(const Project& project, const AnimationDefinition& clip, double limit,
                                              const std::function<bool(const AnimationKey&)>& may_change,
                                              const std::function<bool(const AnimationKey&)>& keep_key,
                                              const std::function<bool()>& cancelled) {
    const auto stopped = [&] { return cancelled && cancelled(); };
    const auto cancellation = std::unexpected(ProjectError{ProjectErrorCode::stale_revision, "The key reduction was cancelled"});
    if (!(limit > 0) || !std::isfinite(limit))
        return std::unexpected(ProjectError{ProjectErrorCode::invalid_transform, "The allowed movement must be above 0"});
    const auto rig = compile_rig(project, clip.rig);
    if (!rig) return std::unexpected(rig.error());
    const RigPose setup(*rig);
    const auto bones = (*rig)->bones();
    const auto size = setup_size(**rig, setup);
    const auto keep = [&](const AnimationKey& key) {
        return keep_key(key) || (clip.loop && (key.time == clip.loop->first || key.time == clip.loop->second));
    };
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
    std::vector<double> room;
    for (const auto& track : clip.tracks) room.push_back(tolerance(track));
    const auto original = movement(project, *rig, clip);
    if (!original) return std::unexpected(original.error());
    const auto frame = std::max<AnimationTick>(1, animation_ticks_per_second / static_cast<AnimationTick>(clip.frames_per_second));
    ClipReduction result{clip, count_keys(clip), 0, 0};
    // Small errors of several channels add up along a limb, so the values get less room until the movement fits.
    double share = 1;
    std::vector<AnimationTrack> fewest;
    for (int attempt = 0; attempt < 12; ++attempt, share *= 0.7) {
        for (std::size_t i = 0; i < clip.tracks.size(); ++i) {
            if (stopped()) return cancellation;
            result.clip.tracks[i] = reduce_keys(clip.tracks[i], room[i] * share, frame, may_change, keep);
        }
        if (attempt == 0) fewest = result.clip.tracks;
        const auto now = movement(project, *rig, result.clip);
        if (!now) return std::unexpected(now.error());
        result.largest_change = distance(*original, *now);
        if (result.largest_change <= limit) break;
        if (attempt == 11) {
            result.clip = clip;
            result.largest_change = 0;
        }
    }
    // One sensitive part must not cost the others their room.
    if (share < 1)
        for (std::size_t i = 0; i < clip.tracks.size(); ++i) {
            if (stopped()) return cancellation;
            auto& fewer = fewest[i];
            if (fewer.keys.size() >= result.clip.tracks[i].keys.size()) continue;
            std::swap(fewer, result.clip.tracks[i]);
            const auto now = movement(project, *rig, result.clip);
            if (!now) return std::unexpected(now.error());
            if (const auto change = distance(*original, *now); change <= limit) result.largest_change = change;
            else std::swap(fewer, result.clip.tracks[i]);
        }
    result.after = count_keys(result.clip);
    return result;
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

} // namespace foundation
