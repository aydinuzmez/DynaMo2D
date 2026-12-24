#pragma once

#include "foundation/skeleton.hpp"

#include <functional>

namespace foundation {

enum class AnimationTarget { invalid, bone, slot, constraint, ffd, warp, warp_point, control, stack, sequence };
struct AnimationChannelInfo {
    AnimationTarget target;
    std::string_view label;
};

/// Stable channel metadata shared by validation, compilation and editor presentation.
[[nodiscard]] AnimationChannelInfo animation_channel_info(AnimationChannel channel) noexcept;
[[nodiscard]] bool animation_target_matches(AnimationChannel channel, const RigDefinition& target) noexcept;

/// Validate timing, value domains, ordering and identities. Project validation checks target ownership.
[[nodiscard]] ProjectResult<void> validate_animation(const AnimationDefinition& clip);
/// Convert frames to ticks with nearest rounding, ties away from zero.
[[nodiscard]] std::optional<AnimationTick> animation_time(double frame, unsigned frames_per_second);
/// Evaluate a validated numeric track. Returns no value before the first key.
[[nodiscard]] std::optional<double> sample_animation_number(const AnimationTrack& track, AnimationTick time);

/// Immutable clip and target layout, reusable across compatible resolved characters.
class CompiledAnimation {
  public:
    [[nodiscard]] ObjectId id() const noexcept { return id_; }
    [[nodiscard]] const AnimationDefinition& clip() const noexcept { return clip_; }
    [[nodiscard]] std::span<const AnimationTick> key_times() const noexcept { return key_times_; }

  private:
    friend class AnimationMixer;
    friend ProjectResult<std::shared_ptr<const CompiledAnimation>> compile_animation(const Project&, ObjectId,
                                                                                     const AnimationDefinition&);
    ObjectId id_;
    DocumentId document_;
    Revision rig_revision_{};
    AnimationDefinition clip_;
    std::vector<std::size_t> targets_;
    std::vector<AnimationTick> key_times_;
};
[[nodiscard]] ProjectResult<std::shared_ptr<const CompiledAnimation>>
compile_animation(const Project& project, ObjectId clip);
/// Compiles another version of a clip that is not in the project, for a preview. `id` names the clip that it stands for.
/// The version must be as valid as a clip of the project.
[[nodiscard]] ProjectResult<std::shared_ptr<const CompiledAnimation>>
compile_animation(const Project& project, ObjectId id, const AnimationDefinition& clip);

/// Bezier handles that give the interval after `key` a smooth start. The curve is level at the first and last key and
/// where the direction of change turns, passes through the other keys with an even speed on both sides, and never
/// overshoots. Returns the straight default handles when the interval has no numeric change.
/// With a loop, a channel that starts and ends the loop on the same value also keeps an even speed across its ends.
/// Rotations that differ by full turns count as the same value.
using AnimationLoop = std::optional<std::pair<AnimationTick, AnimationTick>>;
[[nodiscard]] std::array<double, 4> smooth_handles(const AnimationTrack& track, std::size_t key,
                                                   const AnimationLoop& loop = {});
struct LoopSmoothing {
    std::vector<AnimationKeyEdit> edits;
    /// Moving channels that end on another value than they start with.
    std::size_t open = 0;
    /// Moving channels without a key at an end of the loop.
    std::size_t missing = 0;
    /// Channels that could join, but have a Linear key at an end.
    std::size_t linear = 0;
};
/// Joins the curves at both ends of the loop, or of the whole clip without one. It changes only the outer handles of
/// Bezier keys.
[[nodiscard]] LoopSmoothing smooth_loop(const AnimationDefinition& clip);

/// The track with fewer keys. Removes keys, the least important first, as long as the value stays within `tolerance` on
/// every frame and between frames, and gives the remaining curves the shape and the speed of the original. The first
/// and the last key stay, and so do keys for which `keep` holds. Keys for which `may_change` does not hold are neither
/// removed nor reshaped. `frame` is the length of a frame in ticks.
[[nodiscard]] AnimationTrack reduce_keys(const AnimationTrack& track, double tolerance, AnimationTick frame,
                                         const std::function<bool(const AnimationKey&)>& may_change,
                                         const std::function<bool(const AnimationKey&)>& keep);

/// A clip with fewer keys, the counts and the largest distance of a bone end or mesh point from the original clip.
struct ClipReduction {
    AnimationDefinition clip;
    std::size_t before = 0, after = 0;
    double largest_change = 0;
};
/// Distance that a point may move without catching the eye: half a percent of the size of the rig.
[[nodiscard]] ProjectResult<double> suggested_key_movement(const Project& project, ObjectId rig);
/// Removes the keys of a clip that hardly change the movement. The result is played against the original on the default
/// look of the rig, and no bone end or mesh point is further away than `limit` on any frame. The first and the last key of
/// a channel and the ends of the loop stay. `may_change` and `keep` work as for reduce_keys(). The project stays unchanged.
/// Clips with a key on every frame can take seconds. `cancelled` is asked between channels and ends the work with an error.
[[nodiscard]] ProjectResult<ClipReduction> reduce_clip_keys(const Project& project, const AnimationDefinition& clip, double limit,
                                                            const std::function<bool(const AnimationKey&)>& may_change,
                                                            const std::function<bool(const AnimationKey&)>& keep,
                                                            const std::function<bool()>& cancelled = {});
/// The key edits that turn one version of a clip into another.
[[nodiscard]] std::vector<AnimationKeyEdit> key_changes(const AnimationDefinition& before, const AnimationDefinition& after);

/// Keys to write for a paste. Keys that land on an occupied frame take over the identity of the key there.
struct KeyPastePlan {
    std::vector<AnimationKeyEdit> edits;
    /// Every pasted key in its new place, also those that change nothing.
    std::set<std::uint64_t> keys;
    /// Existing keys that get another value or curve.
    std::size_t replaced = 0;
};
/// Plans copied keys at their time plus `offset`. New keys are numbered after `watermark`.
[[nodiscard]] KeyPastePlan plan_key_paste(const AnimationDefinition& clip, std::span<const AnimationKeyEdit> keys,
                                          AnimationTick offset, std::uint64_t watermark);

/// Names of the matching part on the other side: left and right, L and R, front and rear or back, near and far.
/// A side counts only as a word of its own, also in names like armLeft. Empty when the name has no side.
[[nodiscard]] std::vector<std::string> opposite_side_names(std::string_view name);
struct SwappedKeys {
    std::vector<AnimationKeyEdit> keys;
    /// Targets that name a side but have no single match in the rig. Their keys keep their target.
    std::vector<ObjectId> unmatched;
    /// Left out keys of attachments, draw order and mesh shapes, which belong to one side.
    std::size_t skipped = 0;
};
/// What happens to the values of swapped keys. A walk cycle seen from the side keeps them for its second half. A
/// character seen from the front needs them mirrored.
enum class SideValues { keep, mirror };
/// Gives the keys of each side to the matching part on the other side of the rig. Parts without a side keep their keys.
/// Mirrored values reflect the pose left to right in the space of the rig, relative to the setup. Parts without a side
/// are reflected as well, and keys of unmatched parts stay as they are.
[[nodiscard]] SwappedKeys swap_sides(const Project& project, ObjectId rig, std::span<const AnimationKeyEdit> keys,
                                     SideValues values = SideValues::keep);

enum class AnimationBlend { override_value, additive };
struct AnimationLayer {
    const CompiledAnimation* clip{};
    AnimationTick time{};
    double weight = 1.0;
    AnimationBlend blend = AnimationBlend::override_value;
};

/// Owner-thread mixer with reusable buffers. The pose keeps its own evaluated inputs.
struct AnimationSampleTiming {
    double channels_ms{}, pose_ms{};
};
struct AnimationPreviewValue {
    ObjectId target;
    AnimationChannel channel;
    double value;
    std::optional<std::string> attachment{};
};

class AnimationMixer {
  public:
    [[nodiscard]] ProjectResult<void> sample(RigPose& pose, std::span<const AnimationLayer> layers,
                                             AnimationSampleTiming* timing = nullptr,
                                             std::span<const AnimationPreviewValue> preview = {});
    /// Samples one clip at many times and calls `visit` with the place in `times` after each of them. `times` must not
    /// decrease. Every pose equals that of `sample` at the same time, but a rig with physics is replayed only once. Stops at
    /// the first time that cannot be sampled and returns its error. The times before it have been visited. `visit` must not
    /// use this mixer or change the pose.
    [[nodiscard]] ProjectResult<void> sample_times(RigPose& pose, const CompiledAnimation& clip,
                                                   std::span<const AnimationTick> times,
                                                   const std::function<void(std::size_t)>& visit);

  private:
    [[nodiscard]] static bool has_physics(const CompiledRig& rig);
    static constexpr AnimationTick physics_step = animation_ticks_per_second / 60;
    static constexpr AnimationTick maximum_physics_steps = 36000;
    std::vector<std::array<double, 7>> bones_;
    bool replaying_physics_{};
};

/// Per-instance integer tick clock. Seek is silent. Advancing reports ordered markers.
class AnimationPlayback {
  public:
    void bind(std::shared_ptr<const CompiledAnimation> clip);
    void seek(AnimationTick time) noexcept;
    void play(bool reverse = false) noexcept { direction_ = reverse ? -1 : 1; }
    void pause() noexcept { direction_ = 0; }
    void stop() noexcept {
        pause();
        seek(0);
    }
    void repeat(bool value) noexcept { repeat_ = value; }
    [[nodiscard]] bool speed(double value) noexcept;
    void step_frames(int frames) noexcept;
    void step_key(bool forward) noexcept;
    [[nodiscard]] AnimationTick time() const noexcept { return time_; }
    [[nodiscard]] const CompiledAnimation* clip() const noexcept { return clip_.get(); }
    /// At most limit markers are retained. False indicates overflow or an invalid interval.
    [[nodiscard]] bool advance(AnimationTick elapsed, std::vector<AnimationEvent>& events,
                               std::size_t limit = 1024);

    /// Deliver retained markers in playback order after advancing the clock.
    /// False reports overflow or an invalid interval, as in advance().
    [[nodiscard]] bool advance_events(AnimationTick elapsed,
        const std::function<void(const AnimationEvent&)>& callback, std::size_t limit = 1024);

  private:
    std::shared_ptr<const CompiledAnimation> clip_;
    AnimationTick time_{};
    int direction_{};
    std::int64_t speed_milli_ = 1000;
    std::int64_t remainder_{};
    bool repeat_{};
};

} // namespace foundation
