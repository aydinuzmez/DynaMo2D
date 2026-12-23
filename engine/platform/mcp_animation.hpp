#pragma once

#include "foundation/animation.hpp"

#include <nlohmann/json.hpp>

#include <set>
#include <string>

namespace foundation::mcp {

using Json = nlohmann::json;

/// A request that an agent can correct. The text names the problem.
struct Refusal { std::string text; };

/// Bones, slots, images, constraints and controls of a rig with the channels that can be keyed, and its clips. An empty
/// `rig` stands for the only rig of the project.
[[nodiscard]] Json describe_rig(const Project& project, ObjectId rig);
/// Length, frame rate, loop and every key of a clip by frame. Angles are in degrees.
/// Empty `parts` stands for every part.
[[nodiscard]] Json describe_clip(const Project& project, ObjectId clip, const std::set<ObjectId>& parts = {});
/// World positions of the bones on some frames, after constraints. Empty `parts` stands for every bone.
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
/// The key edits that turn one state of a clip into another.
[[nodiscard]] std::vector<AnimationKeyEdit> key_changes(const AnimationDefinition& before, const AnimationDefinition& after);
/// Counts and part names of key edits for the person who reviews them.
[[nodiscard]] Json summarize(const Project& project, const AnimationDefinition& before, std::span<const AnimationKeyEdit> edits);

} // namespace foundation::mcp
