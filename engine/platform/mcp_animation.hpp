#pragma once

#include "foundation/animation.hpp"

#include <nlohmann/json.hpp>

#include <set>
#include <string>

namespace foundation::mcp {

using Json = nlohmann::json;

/// A request that an agent can correct. The text names the problem.
struct Refusal { std::string text; };

/// Position of a frame in a clip. Throws a Refusal outside of the clip.
[[nodiscard]] AnimationTick tick_of(const AnimationDefinition& clip, double frame);
/// Bones, slots, images, constraints and controls of a rig with the channels that can be keyed, its clips and its characters. An empty
/// `rig` stands for the only rig of the project.
[[nodiscard]] Json describe_rig(const Project& project, ObjectId rig);
/// Length, frame rate, loop and every key of a clip by frame. Angles are in degrees.
/// Empty `parts` stands for every part.
[[nodiscard]] Json describe_clip(const Project& project, ObjectId clip, const std::set<ObjectId>& parts = {});
/// World positions of the bones on some frames, after constraints, and the bounds of the deformed mesh images in `parts`.
/// Empty `parts` stands for every bone.
[[nodiscard]] Json describe_poses(const Project& project, ObjectId clip, const std::vector<double>& frames,
                                  const std::set<ObjectId>& parts);

/// A clip while a proposal is prepared. The project is not involved until the finished proposal is staged.
struct ClipDraft {
    AnimationDefinition clip;
    /// Last used key identity.
    std::uint64_t watermark{};
    /// Keys that get a smooth curve when the draft is finished and their neighbors are known.
    std::set<std::uint64_t> smooth{};
};
/// A new clip without keys from {name, rig, frames, fps, loop}.
[[nodiscard]] AnimationDefinition new_clip(const Project& project, const Json& request);
/// The clip with that identity. Throws a Refusal when there is none.
[[nodiscard]] AnimationDefinition find_clip(const Project& project, ObjectId clip);
/// Runs one step: {keys, remove} writes and removes keys, {copy} repeats the keys of a frame range on another frame, also
/// for the other side of the rig. Returns notes for the agent.
[[nodiscard]] Json run_step(const Project& project, ClipDraft& draft, const Json& step);
/// Gives the new smooth keys their curves. `join_loop` continues all curves through the end of the loop into its start.
void finish(ClipDraft& draft, bool join_loop);
/// Removes the keys of a finished draft that hardly change the movement, from {movement, keep, existing}. Only keys that
/// the draft adds or changes against `before` are touched, or all keys with `existing`. The result is played against the
/// draft, and no bone end or mesh point is further away than `movement` on any frame. Reports the counts and that distance.
[[nodiscard]] Json simplify(const Project& project, const AnimationDefinition& before, ClipDraft& draft, const Json& request);
/// The key edits that turn one state of a clip into another.
[[nodiscard]] std::vector<AnimationKeyEdit> key_changes(const AnimationDefinition& before, const AnimationDefinition& after);
/// Counts and part names of key edits for the person who reviews them.
[[nodiscard]] Json summarize(const Project& project, const AnimationDefinition& before, std::span<const AnimationKeyEdit> edits);

/// Commands that let an image bend, with what they do.
struct WarpPlan {
    std::vector<ProjectCommand> commands;
    Json report;
};
/// Sets up a warp of three by three points on an image, driven by new controls, from {image, controls}. A plain image
/// becomes a mesh first. The request names points and moves as they are seen on the screen in the setup, whatever the
/// direction of the image. A point that is already there is used again.
[[nodiscard]] WarpPlan plan_warp(const Project& project, const Json& request);
/// Names objects of a group of commands by command instead of by identity, so that one group can create and animate them.
void refer_to_created(AnimationDefinition& clip, std::span<const ProjectCommand> commands, std::span<const ObjectId> created);

} // namespace foundation::mcp
