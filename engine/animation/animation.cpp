#include "foundation/animation.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <numbers>
#include <set>
#include <tuple>

namespace foundation {
namespace project_detail {
bool valid_text(std::string_view) noexcept;
}
namespace {

std::unexpected<ProjectError> invalid(std::string detail) {
    return std::unexpected(ProjectError{ProjectErrorCode::malformed, std::move(detail)});
}

bool sequence_channel(AnimationChannel c) {
    return c >= AnimationChannel::sequence_index && c <= AnimationChannel::sequence_mode;
}

bool valid_sequence_value(AnimationChannel channel, double value) {
    switch (channel) {
    case AnimationChannel::sequence_index:
        return value >= 0 && value <= std::numeric_limits<std::uint32_t>::max() && std::trunc(value) == value;
    case AnimationChannel::sequence_rate:
        return value >= 0 && value <= 1000;
    case AnimationChannel::sequence_mode:
        return value >= 0 && value <= static_cast<unsigned>(SequenceMode::loop) && std::trunc(value) == value;
    default: return false;
    }
}

bool constraint_parameter(AnimationChannel c) {
    return c >= AnimationChannel::path_position && c <= AnimationChannel::physics_force_y;
}

template <class Settings>
decltype(auto) constraint_parameter_value(Settings& settings, AnimationChannel channel) {
    using enum AnimationChannel;
    switch (channel) {
    case path_position: return (settings.path_position);
    case path_spacing: return (settings.path_spacing);
    case path_rotation_mix: return (settings.path_rotation_mix);
    case physics_inertia: return (settings.physics_inertia);
    case physics_damping: return (settings.physics_damping);
    case physics_strength: return (settings.physics_strength);
    case physics_force_x: return (settings.physics_force.x);
    default: return (settings.physics_force.y);
    }
}

double clamp_constraint_parameter(AnimationChannel channel, double value) {
    using enum AnimationChannel;
    if (channel == path_rotation_mix) return std::clamp(value, 0.0, 1.0);
    if (channel >= physics_inertia && channel <= physics_strength) return std::clamp(value, 0.0, 1000.0);
    if (channel == physics_force_x || channel == physics_force_y) return std::clamp(value, -1e6, 1e6);
    return value;
}

bool discrete(AnimationChannel c) {
    return c == AnimationChannel::attachment || c == AnimationChannel::draw_order ||
           c == AnimationChannel::ik_bend || c == AnimationChannel::physics_reset || sequence_channel(c);
}

double cubic(double a, double b, double t) {
    const auto u = 1 - t;
    return 3 * u * u * t * a + 3 * u * t * t * b + t * t * t;
}

} // namespace

AnimationChannelInfo animation_channel_info(AnimationChannel channel) noexcept {
    using enum AnimationTarget;
    static constexpr std::array<AnimationChannelInfo, 40> channels{{
        {bone, "Translate X"}, {bone, "Translate Y"}, {bone, "Rotation"}, {bone, "Scale X"},
        {bone, "Scale Y"}, {bone, "Shear X"}, {bone, "Shear Y"},
        {slot, "Red"}, {slot, "Green"}, {slot, "Blue"}, {slot, "Alpha"}, {slot, "Attachment"}, {slot, "Draw order"},
        {constraint, "Constraint mix"}, {constraint, "IK bend"}, {constraint, "Target X"}, {constraint, "Target Y"},
        {constraint, "Constraint translation"}, {constraint, "Constraint rotation"}, {constraint, "Constraint scale"},
        {constraint, "Constraint shear"}, {ffd, "FFD X"}, {ffd, "FFD Y"}, {warp, "Warp strength"},
        {warp_point, "Warp control X"}, {warp_point, "Warp control Y"}, {control, "Rig control"}, {stack, "Stack strength"},
        {sequence, "Sequence index"}, {sequence, "Sequence rate"}, {sequence, "Sequence mode"},
        {constraint, "Path position"}, {constraint, "Path spacing"}, {constraint, "Path rotation mix"},
        {constraint, "Physics inertia"}, {constraint, "Physics damping"}, {constraint, "Physics strength"},
        {constraint, "Physics force X"}, {constraint, "Physics force Y"}, {constraint, "Physics reset"}}};
    static_assert(channels.size() == static_cast<unsigned>(AnimationChannel::physics_reset) + 1);
    const auto index = static_cast<unsigned>(channel);
    return index < channels.size() ? channels[index] : AnimationChannelInfo{AnimationTarget::invalid, {}};
}

bool animation_target_matches(AnimationChannel channel, const RigDefinition& target) noexcept {
    using enum AnimationTarget;
    switch (animation_channel_info(channel).target) {
    case bone: return std::holds_alternative<BoneDefinition>(target);
    case slot: return std::holds_alternative<SlotDefinition>(target);
    case ffd: return std::holds_alternative<FfdVertexDefinition>(target);
    case warp: return std::holds_alternative<WarpDefinition>(target);
    case warp_point: return std::holds_alternative<WarpPointDefinition>(target);
    case control: return std::holds_alternative<ControlDefinition>(target);
    case stack: return std::holds_alternative<StackStrengthDefinition>(target);
    case sequence:
        if (const auto* region = std::get_if<RegionDefinition>(&target)) return !region->sequence.frames.empty();
        if (const auto* mesh = std::get_if<MeshAttachmentDefinition>(&target)) return !mesh->sequence.frames.empty();
        return false;
    case constraint:
        if (const auto* definition = std::get_if<ConstraintDefinition>(&target)) {
            if (channel >= AnimationChannel::physics_inertia)
                return definition->kind == ConstraintKind::physics;
            if (channel >= AnimationChannel::path_position)
                return definition->kind == ConstraintKind::path;
            if (channel >= AnimationChannel::constraint_translation)
                return definition->kind == ConstraintKind::transform;
            if (channel == AnimationChannel::ik_bend)
                return definition->kind == ConstraintKind::two_bone;
            if (channel == AnimationChannel::constraint_x || channel == AnimationChannel::constraint_y)
                return (definition->kind == ConstraintKind::aim || definition->kind == ConstraintKind::two_bone) &&
                    !definition->target;
            return true;
        }
        return false;
    case AnimationTarget::invalid: return false;
    }
    return false;
}

ProjectResult<void> validate_animation(const AnimationDefinition& clip) {
    if (clip.audio_offset < -max_animation_tick || clip.audio_offset > max_animation_tick)
        return invalid("Audio offset exceeds supported tick range");
    if (clip.duration < 0 || clip.duration > max_animation_tick || clip.frames_per_second == 0 ||
        clip.frames_per_second > 1000)
        return invalid("Invalid animation duration or frame rate");
    if (clip.loop &&
        (clip.loop->first < 0 || clip.loop->second <= clip.loop->first || clip.loop->second > clip.duration))
        return invalid("Invalid animation loop range");
    std::set<std::pair<ObjectId, AnimationChannel>> tracks;
    std::set<std::uint64_t> identities;
    for (const auto& track : clip.tracks) {
        if (!track.target || animation_channel_info(track.channel).target == AnimationTarget::invalid ||
            !tracks.emplace(track.target, track.channel).second)
            return invalid("Invalid or duplicate animation channel");
        AnimationTick previous = -1;
        for (const auto& key : track.keys) {
            if (!key.id || !identities.insert(key.id).second || key.time <= previous ||
                key.time > clip.duration || key.interpolation > Interpolation::bezier ||
                (discrete(track.channel) && key.interpolation != Interpolation::stepped))
                return invalid("Invalid key identity, time, or interpolation");
            previous = key.time;
            const auto [x1, y1, x2, y2] = key.handles;
            if (!(0 <= x1 && x1 <= x2 && x2 <= 1) || !std::isfinite(y1) || !std::isfinite(y2))
                return invalid("Invalid Bézier handles");
            const auto* number = std::get_if<double>(&key.value);
            if (track.channel == AnimationChannel::attachment) {
                if (number || !project_detail::valid_text(std::get<std::string>(key.value)))
                    return invalid("Attachment keys require a valid slot key");
            } else if (!number || !std::isfinite(*number)) {
                return invalid("Expected a finite numeric animation key");
            } else if (track.channel == AnimationChannel::physics_reset && *number != 1) {
                return invalid("Physics reset keys require value 1");
            } else if (constraint_parameter(track.channel) &&
                       clamp_constraint_parameter(track.channel, *number) != *number) {
                return invalid("Constraint parameter key is out of range");
            } else if (sequence_channel(track.channel) && !valid_sequence_value(track.channel, *number)) {
                return invalid("Invalid image sequence index, rate or mode");
            } else if (track.channel == AnimationChannel::draw_order &&
                       (*number != std::trunc(*number) || *number < -2147483648.0 ||
                        *number > 2147483647.0)) {
                return invalid("Draw order keys require a signed 32-bit integer");
            } else if (track.channel == AnimationChannel::ik_bend && *number != -1 && *number != 1) {
                return invalid("IK bend must be -1 or 1");
            }
        }
    }
    std::pair<AnimationTick, std::uint64_t> previous{-1, 0};
    for (const auto& event : clip.events) {
        const auto position = std::pair{event.time, event.id};
        if (!event.id || !identities.insert(event.id).second || event.time < 0 ||
            event.time > clip.duration || position <= previous || event.name.empty() ||
            !project_detail::valid_text(event.name))
            return invalid("Invalid animation event order, identity, or time");
        if (const auto number = std::get_if<double>(&event.payload); number && !std::isfinite(*number))
            return invalid("Invalid numeric event payload");
        if (const auto text = std::get_if<std::string>(&event.payload);
            text && !project_detail::valid_text(*text))
            return invalid("Invalid text event payload");
        previous = position;
    }
    return {};
}

std::optional<AnimationTick> animation_time(double frame, unsigned fps) {
    if (!fps || fps > 1000)
        return {};
    const auto ticks = std::round(frame * static_cast<double>(animation_ticks_per_second) / fps);
    if (!std::isfinite(ticks) || std::abs(ticks) > static_cast<double>(max_animation_tick))
        return {};
    return static_cast<AnimationTick>(ticks);
}

std::optional<double> sample_animation_number(const AnimationTrack& track, AnimationTick time) {
    const auto next = std::ranges::upper_bound(track.keys, time, {}, &AnimationKey::time);
    if (next == track.keys.begin())
        return {};
    const auto& key = *std::prev(next);
    const auto a = std::get_if<double>(&key.value);
    if (!a)
        return {};
    if (next == track.keys.end() || key.interpolation == Interpolation::stepped || time == key.time)
        return *a;
    const auto b = std::get_if<double>(&next->value);
    if (!b)
        return {};
    auto t = static_cast<double>(time - key.time) / static_cast<double>(next->time - key.time);
    if (key.interpolation == Interpolation::bezier) {
        const auto [x1, y1, x2, y2] = key.handles;
        double lo = 0, hi = 1;
        for (int i = 0; i < 48; ++i) {
            const auto mid = (lo + hi) * 0.5;
            if (cubic(x1, x2, mid) < t)
                lo = mid;
            else
                hi = mid;
        }
        t = cubic(y1, y2, (lo + hi) * 0.5);
    }
    return std::lerp(*a, *b, t);
}

} // namespace foundation

namespace foundation {

namespace {
/// The first and last key of a loop that ends on the value it starts with.
std::optional<std::pair<std::size_t, std::size_t>> closed_loop(const AnimationTrack& track, const AnimationLoop& loop) {
    if (!loop) return {};
    const auto first = std::ranges::find(track.keys, loop->first, &AnimationKey::time);
    const auto last = std::ranges::find(track.keys, loop->second, &AnimationKey::time);
    if (first == track.keys.end() || last == track.keys.end() || first >= last) return {};
    const auto* from = std::get_if<double>(&first->value);
    const auto* to = std::get_if<double>(&last->value);
    if (!from || !to) return {};
    auto difference = *to - *from;
    if (track.channel == AnimationChannel::rotation) difference = std::remainder(difference, 2 * std::numbers::pi);
    if (!(std::abs(difference) <= 1e-9)) return {};
    return std::pair{static_cast<std::size_t>(first - track.keys.begin()),
                     static_cast<std::size_t>(last - track.keys.begin())};
}
} // namespace

std::array<double, 4> smooth_handles(const AnimationTrack& track, std::size_t key, const AnimationLoop& loop) {
    const auto& keys = track.keys;
    // Value change per tick of the interval after a key. Zero without a numeric interval.
    const auto secant = [&](std::size_t index) {
        if (index + 1 >= keys.size()) return 0.0;
        const auto* from = std::get_if<double>(&keys[index].value);
        const auto* to = std::get_if<double>(&keys[index + 1].value);
        const auto duration = static_cast<double>(keys[index + 1].time - keys[index].time);
        return from && to && duration > 0 ? (*to - *from) / duration : 0.0;
    };
    auto handles = AnimationKey{}.handles;
    const auto slope = secant(key);
    if (slope == 0 || !std::isfinite(slope)) return handles;
    // The harmonic mean keeps a monotonic run of keys monotonic.
    const auto tangent = [&](double before, double after) {
        return before * after > 0 ? 2 / (1 / before + 1 / after) : 0.0;
    };
    // The interval before the start of a closed loop is its last one, and the interval after its end is its first one.
    const auto closed = closed_loop(track, loop);
    const auto before = closed && key == closed->first ? secant(closed->second - 1) : key ? secant(key - 1) : 0.0;
    const auto after = secant(closed && key + 1 == closed->second ? closed->first : key + 1);
    const auto start = tangent(before, slope);
    const auto end = tangent(slope, after);
    handles[1] = start / slope / 3;
    handles[3] = 1 - end / slope / 3;
    return handles;
}

std::vector<std::string> opposite_side_names(std::string_view name) {
    struct Pair { std::string_view from, to; };
    static constexpr Pair words[] = {{"left", "right"}, {"right", "left"}, {"front", "rear"}, {"front", "back"},
                                     {"rear", "front"}, {"back", "front"}, {"near", "far"}, {"far", "near"},
                                     {"l", "r"}, {"r", "l"}};
    const auto upper = [](char c) { return c >= 'A' && c <= 'Z'; };
    const auto letter = [&](char c) { return upper(c) || (c >= 'a' && c <= 'z'); };
    const auto lowered = [&](char c) { return upper(c) ? static_cast<char>(c - 'A' + 'a') : c; };
    const auto raised = [&](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; };
    std::vector<std::string> names;
    for (const auto& [from, to] : words)
        for (std::size_t at = 0; at + from.size() <= name.size(); ++at) {
            const auto word = name.substr(at, from.size());
            if (!std::ranges::equal(word, from, {}, lowered)) continue;
            const auto end = at + from.size();
            // A single letter needs a separator. A word can also start or end at a capital letter.
            const bool camel = from.size() > 1;
            if (at && letter(name[at - 1]) && !(camel && upper(name[at]) && !upper(name[at - 1]))) continue;
            if (end < name.size() && letter(name[end]) && !(camel && upper(name[end]) && !upper(name[end - 1]))) continue;
            std::string other(to);
            if (upper(word.front())) other.front() = raised(other.front());
            if (word.size() > 1 && std::ranges::all_of(word, upper)) std::ranges::transform(other, other.begin(), raised);
            names.push_back(std::string(name.substr(0, at)) + other + std::string(name.substr(end)));
        }
    return names;
}

namespace {
double determinant(const Matrix2& m) { return m.m00 * m.m11 - m.m01 * m.m10; }

/// Reflects one value of a part for its counterpart, except bone positions, which need both axes.
void mirror_value(const Project& project, ObjectId source, ObjectId target, AnimationChannel channel, AnimationKey& key) {
    auto* value = std::get_if<double>(&key.value);
    if (!value) return;
    using enum AnimationChannel;
    if (channel == rotation || channel == shear_x || channel == shear_y) {
        const auto from = project.world_transform(source), to = project.world_transform(target);
        // A part that the setup flips by a negative scale turns the same way already.
        if (from && to && determinant(from->linear) * determinant(to->linear) > 0) *value = -*value;
    } else if (channel == ik_bend || channel == physics_force_x) {
        *value = -*value;
    } else if (channel == constraint_x) {
        const auto from = project.object(source), to = project.object(target);
        *value = std::get<ConstraintDefinition>(from->rig).position.x + std::get<ConstraintDefinition>(to->rig).position.x - *value;
    }
}

/// Maps a bone movement in the frame of its parent to the mirrored one in the frame of the parent of the counterpart.
std::optional<Matrix2> mirrored_frame(const Project& project, ObjectId rig, ObjectId source, ObjectId target) {
    const auto frame = [&](ObjectId bone) { return project.world_transform(project.object(bone)->parent); };
    const auto space = project.world_transform(rig), from = frame(source), to = frame(target);
    if (!space || !from || !to) return {};
    const auto into = space->inverse(), back = to->inverse();
    if (!into || !back) return {};
    return back->linear * space->linear * Matrix2{-1, 0, 0, 1} * into->linear * from->linear;
}
} // namespace

SwappedKeys swap_sides(const Project& project, ObjectId rig, std::span<const AnimationKeyEdit> keys, SideValues values) {
    std::map<std::pair<std::size_t, std::string>, std::vector<ObjectId>> named;
    std::vector<ObjectId> pending{rig};
    while (!pending.empty()) {
        const auto parent = pending.back();
        pending.pop_back();
        for (const auto child : project.children(parent)) {
            pending.push_back(child);
            if (const auto record = project.object(child)) named[{record->rig.index(), record->name}].push_back(child);
        }
    }
    const auto single_match = [&](ObjectId id) -> std::optional<ObjectId> {
        const auto record = project.object(id);
        if (!record) return {};
        std::optional<ObjectId> match;
        for (const auto& name : opposite_side_names(record->name)) {
            const auto found = named.find({record->rig.index(), name});
            if (found == named.end()) continue;
            if (match || found->second.size() != 1) return {};
            match = found->second.front();
        }
        return match;
    };
    SwappedKeys result;
    // The keys of a bone position at one time, X and Y.
    std::map<std::tuple<ObjectId, ObjectId, AnimationTick>, std::array<std::optional<std::size_t>, 2>> moves;
    for (auto key : keys) {
        const auto source = key.target;
        bool matched = true;
        using enum AnimationTarget;
        const auto target = animation_channel_info(key.channel).target;
        if (key.channel == AnimationChannel::attachment || key.channel == AnimationChannel::draw_order ||
            (target != bone && target != slot && target != constraint && target != control)) {
            ++result.skipped;
            continue;
        }
        const auto match = single_match(key.target);
        // Both parts have to name each other, so that two parts never share one.
        if (match && single_match(*match) == key.target) key.target = *match;
        else if (const auto record = project.object(key.target);
                 record && !opposite_side_names(record->name).empty()) {
            matched = false;
            if (!std::ranges::contains(result.unmatched, key.target)) result.unmatched.push_back(key.target);
        }
        if (values == SideValues::mirror && matched && key.value) {
            if (key.channel == AnimationChannel::translation_x || key.channel == AnimationChannel::translation_y)
                moves[{source, key.target, key.value->time}][key.channel == AnimationChannel::translation_y] = result.keys.size();
            else mirror_value(project, source, key.target, key.channel, *key.value);
        }
        result.keys.push_back(std::move(key));
    }
    for (const auto& [move, at] : moves) {
        const auto& [source, target, time] = move;
        const auto frame = mirrored_frame(project, rig, source, target);
        if (!frame) continue;
        const auto number = [&](std::size_t axis) -> double* {
            return at[axis] ? std::get_if<double>(&result.keys[*at[axis]].value->value) : nullptr;
        };
        auto *x = number(0), *y = number(1);
        if (x && y) {
            const auto moved = *frame * Vector2{*x, *y};
            *x = moved.x;
            *y = moved.y;
        } else {
            // One axis alone cannot turn into both, so it keeps its size.
            if (x) *x = std::copysign(*x, *x * frame->m00);
            if (y) *y = std::copysign(*y, *y * frame->m11);
        }
    }
    return result;
}

LoopSmoothing smooth_loop(const AnimationDefinition& clip) {
    LoopSmoothing result;
    const auto loop = clip.loop.value_or(std::pair{AnimationTick{0}, clip.duration});
    for (const auto& track : clip.tracks) {
        const auto numeric = [](const AnimationKey& key) { return std::holds_alternative<double>(key.value); };
        if (track.keys.size() < 2 || !std::ranges::all_of(track.keys, numeric) ||
            std::ranges::all_of(track.keys, [&](const auto& key) { return key.value == track.keys.front().value; }) ||
            std::ranges::all_of(track.keys, [](const auto& key) { return key.interpolation == Interpolation::stepped; }))
            continue;
        const auto closed = closed_loop(track, loop);
        if (!closed) {
            const bool keyed = std::ranges::contains(track.keys, loop.first, &AnimationKey::time) &&
                std::ranges::contains(track.keys, loop.second, &AnimationKey::time);
            ++(keyed ? result.open : result.missing);
            continue;
        }
        const auto [first, last] = *closed;
        if (track.keys[first].interpolation == Interpolation::linear ||
            track.keys[last - 1].interpolation == Interpolation::linear) ++result.linear;
        const std::set<std::size_t> outer{first, last - 1};
        for (const auto index : outer) {
            auto key = track.keys[index];
            if (key.interpolation != Interpolation::bezier) continue;
            const auto smooth = smooth_handles(track, index, loop);
            if (index == first) std::copy_n(smooth.begin(), 2, key.handles.begin());
            if (index + 1 == last) std::copy_n(smooth.begin() + 2, 2, key.handles.begin() + 2);
            if (key != track.keys[index]) result.edits.push_back({track.target, track.channel, key.id, key});
        }
    }
    return result;
}

KeyPastePlan plan_key_paste(const AnimationDefinition& clip, std::span<const AnimationKeyEdit> keys,
                            AnimationTick offset, std::uint64_t watermark) {
    KeyPastePlan plan;
    for (auto key : keys) {
        if (!key.value) continue;
        key.value->time += offset;
        const AnimationKey* existing = nullptr;
        for (const auto& track : clip.tracks) {
            if (track.target != key.target || track.channel != key.channel) continue;
            const auto found = std::ranges::find(track.keys, key.value->time, &AnimationKey::time);
            if (found != track.keys.end()) existing = &*found;
        }
        key.id = key.value->id = existing ? existing->id : ++watermark;
        plan.keys.insert(key.id);
        if (existing && *existing == *key.value) continue;
        if (existing) ++plan.replaced;
        plan.edits.push_back(std::move(key));
    }
    return plan;
}

ProjectResult<std::shared_ptr<const CompiledAnimation>> compile_animation(const Project& project,
                                                                          ObjectId id) {
    const auto record = project.object(id);
    const auto* clip = record ? std::get_if<AnimationDefinition>(&record->rig) : nullptr;
    if (!clip)
        return invalid("Expected an animation asset");
    return compile_animation(project, id, *clip);
}

ProjectResult<std::shared_ptr<const CompiledAnimation>> compile_animation(const Project& project, ObjectId id,
                                                                          const AnimationDefinition& clip) {
    const auto rig = compile_rig(project, clip.rig);
    if (!rig)
        return std::unexpected(rig.error());
    auto result = std::make_shared<CompiledAnimation>();
    result->id_ = id;
    result->document_ = project.id();
    result->rig_revision_ = (*rig)->content_revision();
    result->clip_ = clip;
    const auto resolve = [](auto records, ObjectId target, auto id_member) -> std::optional<std::size_t> {
        const auto found = std::ranges::find(records, target, id_member);
        if (found == records.end())
            return {};
        return static_cast<std::size_t>(found - records.begin());
    };
    for (const auto& track : clip.tracks) {
        std::optional<std::size_t> index;
        using enum AnimationTarget;
        switch (animation_channel_info(track.channel).target) {
        case bone: index = resolve((*rig)->bones(), track.target, &CompiledRig::Bone::id); break;
        case slot: index = resolve((*rig)->slots(), track.target, &CompiledRig::Slot::id); break;
        case constraint: index = resolve((*rig)->constraints(), track.target, &ObjectRecord::id); break;
        case ffd: index = resolve((*rig)->ffd_vertices(), track.target, &CompiledRig::FfdVertex::id); break;
        case warp: index = resolve((*rig)->warps(), track.target, &CompiledRig::Warp::id); break;
        case warp_point: index = resolve((*rig)->warp_points(), track.target, &CompiledRig::WarpPoint::id); break;
        case control: index = resolve((*rig)->controls(), track.target, &ObjectRecord::id); break;
        case stack: index = resolve((*rig)->stack_strengths(), track.target, &CompiledRig::StackStrength::id); break;
        case sequence:
            // Sequence sampling uses the persistent attachment ID, not a dense target.
            if (const auto attachment = project.object(track.target);
                attachment && animation_target_matches(track.channel, attachment->rig)) index = 0;
            break;
        case AnimationTarget::invalid: break;
        }
        if (!index)
            return std::unexpected(
                ProjectError{ProjectErrorCode::invalid_reference, "Animation target is missing"});
        result->targets_.push_back(*index);
        for (const auto& key : track.keys)
            result->key_times_.push_back(key.time);
    }
    std::ranges::sort(result->key_times_);
    const auto duplicate = std::ranges::unique(result->key_times_);
    result->key_times_.erase(duplicate.begin(), duplicate.end());
    return result;
}

bool AnimationMixer::has_physics(const CompiledRig& rig) {
    return std::ranges::any_of(rig.constraints(), [](const auto& record) {
        const auto& constraint = std::get<ConstraintDefinition>(record.rig);
        return constraint.kind == ConstraintKind::physics && constraint.enabled;
    });
}

ProjectResult<void> AnimationMixer::sample_times(RigPose& pose, const CompiledAnimation& clip,
                                                 std::span<const AnimationTick> times,
                                                 const std::function<void(std::size_t)>& visit) {
    if (!std::ranges::is_sorted(times)) return invalid("Expected sample times in ascending order");
    AnimationLayer layer{&clip, 0};
    const auto sample_at = [&](AnimationTick time) {
        layer.time = time;
        return sample(pose, std::span{&layer, std::size_t{1}});
    };
    if (!has_physics(*pose.definition_)) {
        for (std::size_t i = 0; i < times.size(); ++i) {
            if (auto result = sample_at(times[i]); !result) return result;
            visit(i);
        }
        return {};
    }
    std::map<AnimationTick, std::set<ObjectId>> resets;
    for (const auto& track : clip.clip_.tracks)
        if (track.channel == AnimationChannel::physics_reset)
            for (const auto& key : track.keys) resets[key.time].insert(track.target);
    pose.physics_states_.clear();
    pose.physics_active_ = false;
    replaying_physics_ = true;
    const auto step_to = [&](AnimationTick tick, bool integrate) {
        pose.physics_reset_targets_.clear();
        if (const auto reset = resets.find(tick); reset != resets.end()) {
            pose.physics_reset_targets_ = reset->second;
            for (const auto constraint : reset->second) pose.physics_states_.erase(constraint);
        }
        pose.physics_tick_ = tick;
        pose.physics_integrate_ = integrate;
        return sample_at(tick);
    };
    ProjectResult<void> result;
    AnimationTick next = 0;
    for (std::size_t i = 0; result && i < times.size(); ++i) {
        const auto time = std::clamp(times[i], AnimationTick{0}, clip.clip_.duration);
        if (time > physics_step * maximum_physics_steps) {
            result = invalid("Physics replay exceeds the supported fixed-step budget");
            break;
        }
        pose.physics_active_ = time > 0;
        while (result && next < time) {
            result = step_to(next, next % physics_step == 0);
            const auto reset = resets.upper_bound(next);
            next = (next / physics_step + 1) * physics_step;
            if (reset != resets.end()) next = std::min(next, reset->first);
        }
        if (!result) break;
        // The last step of a sample may lie between two fixed steps, so the replay goes on from the state before it.
        const auto states = pose.physics_states_;
        result = step_to(time, true);
        if (!result) break;
        visit(i);
        pose.physics_states_ = states;
    }
    pose.physics_integrate_ = false;
    pose.physics_reset_targets_.clear();
    replaying_physics_ = false;
    return result;
}

ProjectResult<void> AnimationMixer::sample(RigPose& pose, std::span<const AnimationLayer> layers,
                                           AnimationSampleTiming* timing,
                                           std::span<const AnimationPreviewValue> preview) {
    using Clock = std::chrono::steady_clock;
    const auto start = timing ? Clock::now() : Clock::time_point{};
    const auto& rig = *pose.definition_;
    for (const auto& layer : layers) {
        if (!layer.clip || layer.clip->document_ != rig.document() ||
            layer.clip->clip_.rig != rig.skeleton() || layer.clip->rig_revision_ != rig.content_revision())
            return std::unexpected(
                ProjectError{ProjectErrorCode::invalid_reference, "Animation and pose rig revisions differ"});
        if (!(layer.weight >= 0 && layer.weight <= 1))
            return invalid("Expected animation weight in [0,1]");
    }
    if (!replaying_physics_ && has_physics(rig)) {
        // Replay from the clip origin on integer ticks so seek and playback have identical results.
        constexpr auto step = physics_step;
        constexpr auto maximum_steps = maximum_physics_steps;
        AnimationTick elapsed = 0;
        for (const auto& layer : layers)
            if (layer.weight > 0) elapsed = std::max(elapsed, std::clamp(layer.time, AnimationTick{0}, layer.clip->clip_.duration));
        if (elapsed > step * maximum_steps)
            return invalid("Physics replay exceeds the supported fixed-step budget");
        std::map<AnimationTick, std::set<ObjectId>> resets;
        for (const auto& layer : layers) {
            if (layer.weight == 0) continue;
            const auto time = std::clamp(layer.time, AnimationTick{0}, layer.clip->clip_.duration);
            for (const auto& track : layer.clip->clip_.tracks) {
                if (track.channel != AnimationChannel::physics_reset) continue;
                for (const auto& key : track.keys) {
                    if (key.time > time) break;
                    resets[key.time + elapsed - time].insert(track.target);
                }
            }
        }
        if (resets.size() > maximum_steps)
            return invalid("Physics reset timeline exceeds the supported replay budget");
        pose.physics_states_.clear();
        pose.physics_active_ = elapsed > 0;
        std::vector<AnimationLayer> historical(layers.begin(), layers.end());
        replaying_physics_ = true;
        AnimationTick previous = 0;
        ProjectResult<void> result;
        for (AnimationTick tick = 0;;) {
            pose.physics_reset_targets_.clear();
            if (const auto reset = resets.find(tick); reset != resets.end()) {
                pose.physics_reset_targets_ = reset->second;
                for (const auto constraint : reset->second)
                    pose.physics_states_.erase(constraint);
            }
            for (std::size_t i = 0; i < historical.size(); ++i) {
                const auto time = std::clamp(layers[i].time, AnimationTick{0}, layers[i].clip->clip_.duration);
                historical[i].time = std::max(AnimationTick{0}, time - (elapsed - tick));
            }
            pose.physics_tick_ = tick;
            pose.physics_integrate_ = tick % step == 0 || tick == elapsed;
            result = sample(pose, historical, tick == elapsed ? timing : nullptr,
                            tick == elapsed ? preview : std::span<const AnimationPreviewValue>{});
            if (!result || tick == elapsed) break;
            previous = tick;
            tick = std::min(elapsed, (tick / step + 1) * step);
            if (const auto reset = resets.upper_bound(previous); reset != resets.end())
                tick = std::min(tick, reset->first);
        }
        pose.physics_integrate_ = false;
        pose.physics_reset_targets_.clear();
        replaying_physics_ = false;
        return result;
    }
    if (layers.empty() && preview.empty()) {
        pose.clear_animation();
        pose.evaluate();
        return {};
    }
    bones_.assign(rig.bones().size(), {0, 0, 0, 1, 1, 0, 0});
    pose.animated_bones_.resize(rig.bones().size());
    pose.animated_slots_.resize(rig.slots().size());
    pose.animated_constraints_.resize(rig.constraints().size());
    pose.animated_order_ = false;
    pose.animated_sequences_.clear();
    pose.sequence_elapsed_ = 0;
    pose.animated_ffd_.resize(rig.ffd_vertices().size());
    std::ranges::transform(rig.ffd_vertices(), pose.animated_ffd_.begin(), &CompiledRig::FfdVertex::setup);
    pose.animated_warp_strengths_.resize(rig.warps().size());
    std::ranges::transform(rig.warps(), pose.animated_warp_strengths_.begin(), &CompiledRig::Warp::strength);
    pose.animated_warp_points_.resize(rig.warp_points().size());
    std::ranges::transform(rig.warp_points(), pose.animated_warp_points_.begin(), &CompiledRig::WarpPoint::setup);
    pose.animated_stack_strengths_.resize(rig.stack_strengths().size());
    std::ranges::transform(rig.stack_strengths(), pose.animated_stack_strengths_.begin(), &CompiledRig::StackStrength::setup);
    pose.animated_controls_ = pose.control_setup_;
    for (std::size_t i = 0; i < rig.slots().size(); ++i) {
        const auto& source = rig.slots()[i].definition;
        auto& slot = pose.animated_slots_[i];
        slot.key.reset();
        slot.tint = source.tint;
        slot.order = source.order;
    }
    for (std::size_t i = 0; i < rig.constraints().size(); ++i) {
        const auto& source = std::get<ConstraintDefinition>(rig.constraints()[i].rig);
        pose.animated_constraints_[i] = RigPose::AnimatedConstraint{source};
    }
    const auto continuous = [](double& current, double sample, double neutral, const AnimationLayer& layer) {
        current = layer.blend == AnimationBlend::override_value ? std::lerp(current, sample, layer.weight)
                                                                : current + (sample - neutral) * layer.weight;
    };
    const auto assign_sequence = [](auto& sample, AnimationChannel channel, double value) {
        switch (channel) {
        case AnimationChannel::sequence_index: sample.index = static_cast<std::uint32_t>(value); break;
        case AnimationChannel::sequence_rate: sample.rate = value; break;
        case AnimationChannel::sequence_mode: sample.mode = static_cast<SequenceMode>(value); break;
        default: break;
        }
    };
    for (const auto& layer : layers) {
        const auto& clip = layer.clip->clip_;
        const auto time = std::clamp(layer.time, AnimationTick{0}, clip.duration);
        decltype(pose.animated_sequences_) sequences;
        if (layer.weight >= 0.5) pose.sequence_elapsed_ = time;
        for (std::size_t i = 0; layer.weight > 0 && i < clip.tracks.size(); ++i) {
            const auto& track = clip.tracks[i];
            const auto index = layer.clip->targets_[i];
            const auto channel = static_cast<unsigned>(track.channel);
            if (sequence_channel(track.channel)) {
                if (layer.weight < 0.5) continue;
                const auto next = std::ranges::upper_bound(track.keys, time, {}, &AnimationKey::time);
                if (next == track.keys.begin()) continue;
                const auto& key = *std::prev(next);
                auto [entry, fresh] = sequences.try_emplace(track.target);
                const auto elapsed = time - key.time;
                entry->second.elapsed = fresh ? elapsed : std::min(entry->second.elapsed, elapsed);
                assign_sequence(entry->second, track.channel, std::get<double>(key.value));
                continue;
            }
            if (track.channel == AnimationChannel::attachment) {
                const auto next = std::ranges::upper_bound(track.keys, time, {}, &AnimationKey::time);
                if (layer.weight >= 0.5 && next != track.keys.begin())
                    pose.animated_slots_[index].key = std::get<std::string>(std::prev(next)->value);
                continue;
            }
            if (track.channel == AnimationChannel::physics_reset) continue;
            const auto value = sample_animation_number(track, time);
            if (!value)
                continue;
            if (!std::isfinite(*value)) {
                pose.clear_animation();
                pose.evaluate();
                return invalid("Sampled animation channel exceeds finite range");
            }
            if (channel <= 6) {
                continuous(bones_[index][channel], *value, channel == 3 || channel == 4 ? 1.0 : 0.0, layer);
            } else if (channel <= 10) {
                auto& tint = pose.animated_slots_[index].tint[channel - 7];
                continuous(tint, *value, rig.slots()[index].definition.tint[channel - 7], layer);
                tint = std::clamp(tint, 0.0, 1.0);
            } else if (track.channel == AnimationChannel::draw_order && layer.weight >= 0.5) {
                pose.animated_slots_[index].order = static_cast<int>(*value);
                pose.animated_order_ = true;
            } else if (track.channel == AnimationChannel::constraint_mix) {
                auto& mix = pose.animated_constraints_[index].mix;
                continuous(mix, *value, std::get<ConstraintDefinition>(rig.constraints()[index].rig).mix,
                           layer);
                mix = std::clamp(mix, 0.0, 1.0);
            } else if (track.channel == AnimationChannel::ik_bend && layer.weight >= 0.5) {
                pose.animated_constraints_[index].bend = static_cast<int>(*value);
            } else if (track.channel == AnimationChannel::constraint_x ||
                       track.channel == AnimationChannel::constraint_y) {
                auto& p = pose.animated_constraints_[index].position;
                const auto origin = std::get<ConstraintDefinition>(rig.constraints()[index].rig).position;
                if (track.channel == AnimationChannel::constraint_x)
                    continuous(p.x, *value, origin.x, layer);
                else
                    continuous(p.y, *value, origin.y, layer);
                if (!std::isfinite(p.x) || !std::isfinite(p.y)) {
                    pose.clear_animation();
                    pose.evaluate();
                    return invalid("Animated constraint target exceeds finite range");
                }
            } else if (constraint_parameter(track.channel)) {
                auto& setting = constraint_parameter_value(pose.animated_constraints_[index], track.channel);
                const auto& setup = std::get<ConstraintDefinition>(rig.constraints()[index].rig);
                continuous(setting, *value, constraint_parameter_value(setup, track.channel), layer);
                if (!std::isfinite(setting)) {
                    pose.clear_animation();
                    pose.evaluate();
                    return invalid("Animated constraint parameter exceeds finite range");
                }
                setting = clamp_constraint_parameter(track.channel, setting);
            } else if (track.channel == AnimationChannel::ffd_x || track.channel == AnimationChannel::ffd_y) {
                auto& offset = pose.animated_ffd_[index];
                const auto setup = rig.ffd_vertices()[index].setup;
                if (track.channel == AnimationChannel::ffd_x)
                    continuous(offset.x, *value, setup.x, layer);
                else
                    continuous(offset.y, *value, setup.y, layer);
                if (!std::isfinite(offset.x) || !std::isfinite(offset.y)) {
                    pose.clear_animation();
                    pose.evaluate();
                    return invalid("FFD offset exceeds finite range");
                }
            } else if (track.channel == AnimationChannel::warp_strength) {
                auto& strength = pose.animated_warp_strengths_[index];
                continuous(strength, *value, rig.warps()[index].strength, layer);
                strength = std::clamp(strength, 0.0, 1.0);
            } else if (track.channel == AnimationChannel::warp_point_x || track.channel == AnimationChannel::warp_point_y) {
                auto& point = pose.animated_warp_points_[index];
                const auto setup = rig.warp_points()[index].setup;
                if (track.channel == AnimationChannel::warp_point_x)
                    continuous(point.x, *value, setup.x, layer);
                else
                    continuous(point.y, *value, setup.y, layer);
                if (!std::isfinite(point.x) || !std::isfinite(point.y)) {
                    pose.clear_animation();
                    pose.evaluate();
                    return invalid("Warp point exceeds finite range");
                }
            } else if (track.channel == AnimationChannel::stack_strength) {
                auto& strength = pose.animated_stack_strengths_[index];
                continuous(strength, *value, rig.stack_strengths()[index].setup, layer);
                strength = std::clamp(strength, 0.0, 1.0);
            } else if (track.channel == AnimationChannel::control_value) {
                const auto& control = std::get<ControlDefinition>(rig.controls()[index].rig);
                if (control.kind == ControlValueKind::scalar) {
                    continuous(pose.animated_controls_[index], *value, pose.control_setup_[index], layer);
                    if (!std::isfinite(pose.animated_controls_[index])) {
                        pose.clear_animation();
                        pose.evaluate();
                        return invalid("Animated control exceeds finite range");
                    }
                } else if (layer.weight >= 0.5) {
                    pose.animated_controls_[index] = *value;
                }
            } else if (track.channel >= AnimationChannel::constraint_translation) {
                const auto component =
                    channel - static_cast<unsigned>(AnimationChannel::constraint_translation);
                auto& influence = pose.animated_constraints_[index].influences[component];
                const auto neutral =
                    std::get<ConstraintDefinition>(rig.constraints()[index].rig).influences[component];
                continuous(influence, *value, neutral, layer);
                influence = std::clamp(influence, 0.0, 1.0);
            }
        }
        for (const auto& [target, sample] : sequences) {
            auto& result = pose.animated_sequences_[target];
            if (sample.index) result.index = sample.index;
            if (sample.rate) result.rate = sample.rate;
            if (sample.mode) result.mode = sample.mode;
            result.elapsed = sample.elapsed;
        }
    }
    for (const auto& value : preview) {
        if (!std::isfinite(value.value))
            continue;
        const auto index = [&](auto records, auto member) -> std::optional<std::size_t> {
            const auto at = std::ranges::find(records, value.target, member);
            return at == records.end() ? std::nullopt :
                std::optional{static_cast<std::size_t>(at - records.begin())};
        };
        using enum AnimationChannel;
        switch (value.channel) {
        case sequence_index: case sequence_rate: case sequence_mode:
            if (valid_sequence_value(value.channel, value.value)) {
                auto& sample = pose.animated_sequences_[value.target];
                sample.elapsed = 0;
                assign_sequence(sample, value.channel, value.value);
            }
            break;
        case attachment:
            if (value.attachment)
                if (const auto at = index(rig.slots(), &CompiledRig::Slot::id))
                    pose.animated_slots_[*at].key = *value.attachment;
            break;
        case tint_r: case tint_g: case tint_b: case tint_a: case draw_order:
            if (const auto at = index(rig.slots(), &CompiledRig::Slot::id)) {
                auto& slot = pose.animated_slots_[*at];
                if (value.channel == draw_order) {
                    slot.order = static_cast<int>(std::clamp(value.value, -2147483648., 2147483647.));
                    pose.animated_order_ = true;
                } else {
                    const auto component = static_cast<unsigned>(value.channel) - static_cast<unsigned>(tint_r);
                    slot.tint[component] = std::clamp(value.value, 0.0, 1.0);
                }
            }
            break;
        case constraint_mix: case ik_bend: case constraint_x: case constraint_y:
        case constraint_translation: case constraint_rotation: case constraint_scale: case constraint_shear:
            if (const auto at = index(rig.constraints(), &ObjectRecord::id)) {
                auto& constraint = pose.animated_constraints_[*at];
                if (value.channel == constraint_mix) constraint.mix = std::clamp(value.value, 0.0, 1.0);
                else if (value.channel == ik_bend) constraint.bend = value.value < 0 ? -1 : 1;
                else if (value.channel == constraint_x) constraint.position.x = value.value;
                else if (value.channel == constraint_y) constraint.position.y = value.value;
                else {
                    const auto component = static_cast<unsigned>(value.channel) -
                                           static_cast<unsigned>(constraint_translation);
                    constraint.influences[component] = std::clamp(value.value, 0.0, 1.0);
                }
            }
            break;
        case path_position: case path_spacing: case path_rotation_mix:
        case physics_inertia: case physics_damping: case physics_strength:
        case physics_force_x: case physics_force_y:
            if (const auto at = index(rig.constraints(), &ObjectRecord::id))
                constraint_parameter_value(pose.animated_constraints_[*at], value.channel) =
                    clamp_constraint_parameter(value.channel, value.value);
            break;
        case physics_reset:
            if (const auto at = index(rig.constraints(), &ObjectRecord::id))
                pose.physics_states_.erase(rig.constraints()[*at].id);
            break;
        case ffd_x: case ffd_y:
            if (const auto at = index(rig.ffd_vertices(), &CompiledRig::FfdVertex::id)) {
                auto& offset = pose.animated_ffd_[*at];
                (value.channel == ffd_x ? offset.x : offset.y) = value.value;
            }
            break;
        case warp_strength:
            if (const auto at = index(rig.warps(), &CompiledRig::Warp::id))
                pose.animated_warp_strengths_[*at] = std::clamp(value.value, 0.0, 1.0);
            break;
        case warp_point_x: case warp_point_y:
            if (const auto at = index(rig.warp_points(), &CompiledRig::WarpPoint::id)) {
                auto& point = pose.animated_warp_points_[*at];
                (value.channel == warp_point_x ? point.x : point.y) = value.value;
            }
            break;
        case stack_strength:
            if (const auto at = index(rig.stack_strengths(), &CompiledRig::StackStrength::id))
                pose.animated_stack_strengths_[*at] = std::clamp(value.value, 0.0, 1.0);
            break;
        case control_value:
            if (const auto at = index(rig.controls(), &ObjectRecord::id))
                pose.animated_controls_[*at] = value.value;
            break;
        default: break;
        }
    }
    for (std::size_t i = 0; i < bones_.size(); ++i) {
        const auto& [x, y, rotation, sx, sy, hx, hy] = bones_[i];
        auto setup = rig.bones()[i].setup;
        setup.translation = setup.translation + Vector2{x, y};
        setup.linear = setup.linear * Transform2D::from_components({}, rotation, {sx, sy}, {hx, hy}).linear;
        const auto [a, b, c, d] = setup.linear;
        if (!std::isfinite(a) || !std::isfinite(b) || !std::isfinite(c) || !std::isfinite(d) ||
            !std::isfinite(setup.translation.x) || !std::isfinite(setup.translation.y)) {
            pose.clear_animation();
            pose.evaluate();
            return invalid("Animated transform exceeds finite range");
        }
        pose.animated_bones_[i] = setup;
    }
    pose.first_dirty_ = 0;
    pose.last_dirty_ = bones_.size();
    const auto before_pose = timing ? Clock::now() : Clock::time_point{};
    pose.evaluate();
    if (timing) {
        timing->channels_ms = std::chrono::duration<double, std::milli>(before_pose - start).count();
        timing->pose_ms = std::chrono::duration<double, std::milli>(Clock::now() - before_pose).count();
    }
    return {};
}

void AnimationPlayback::bind(std::shared_ptr<const CompiledAnimation> clip) {
    clip_ = std::move(clip);
    stop();
}
void AnimationPlayback::seek(AnimationTick time) noexcept {
    time_ = std::clamp(time, AnimationTick{0}, clip_ ? clip_->clip().duration : 0);
    remainder_ = 0;
}
bool AnimationPlayback::speed(double value) noexcept {
    if (!(value >= 0.001 && value <= 100))
        return false;
    speed_milli_ = std::llround(value * 1000);
    remainder_ = 0;
    return true;
}
void AnimationPlayback::step_frames(int frames) noexcept {
    if (!clip_)
        return;
    const auto fps = clip_->clip().frames_per_second;
    const auto frame = std::round(static_cast<double>(time_) * fps / animation_ticks_per_second);
    if (const auto tick = animation_time(frame + frames, fps))
        seek(*tick);
}
void AnimationPlayback::step_key(bool forward) noexcept {
    if (!clip_)
        return;
    const auto keys = clip_->key_times();
    if (forward) {
        const auto found = std::ranges::upper_bound(keys, time_);
        if (found != keys.end())
            seek(*found);
    } else {
        const auto found = std::ranges::lower_bound(keys, time_);
        if (found != keys.begin())
            seek(*std::prev(found));
    }
}
bool AnimationPlayback::advance(AnimationTick elapsed, std::vector<AnimationEvent>& events,
                                std::size_t limit) {
    events.clear();
    if (elapsed < 0 || elapsed > max_animation_tick / 100)
        return false;
    if (!clip_ || !direction_ || !elapsed || !clip_->clip().duration)
        return true;
    // Split before multiplication to keep the integer accumulator in range.
    const auto fraction = (elapsed % 1000) * speed_milli_ + remainder_;
    auto remaining = (elapsed / 1000) * speed_milli_ + fraction / 1000;
    remainder_ = fraction % 1000;
    const auto& clip = clip_->clip();
    const auto [start, end] = repeat_ && clip.loop ? *clip.loop : std::pair{AnimationTick{}, clip.duration};
    if (repeat_ && (time_ < start || time_ > end))
        time_ = direction_ > 0 ? start : end;
    bool complete = true;
    const auto emit = [&](const AnimationEvent& event) {
        if (events.size() == limit)
            complete = false;
        else
            events.push_back(event);
    };
    const auto collect = [&](AnimationTick from, AnimationTick to) {
        if (direction_ > 0) {
            for (const auto& event : clip.events)
                if (from < event.time && event.time <= to)
                    emit(event);
        } else {
            for (auto event = clip.events.rbegin(); event != clip.events.rend(); ++event)
                if (to <= event->time && event->time < from)
                    emit(*event);
        }
    };
    const auto destination = direction_ > 0 ? end : start;
    const auto restart = direction_ > 0 ? start : end;
    const auto distance = std::abs(destination - time_);
    if (remaining <= distance || !repeat_) {
        const auto to = time_ + direction_ * std::min(distance, remaining);
        collect(time_, to);
        time_ = to;
        if (!repeat_ && time_ == destination)
            pause();
        return complete;
    }
    collect(time_, destination);
    remaining -= distance;
    const auto span = end - start;
    const auto cycles = (remaining - 1) / span;
    const auto tail = remaining - cycles * span;
    const auto boundary = [&] {
        if (direction_ > 0) {
            for (const auto& e : clip.events)
                if (e.time == restart)
                    emit(e);
        } else {
            for (auto e = clip.events.rbegin(); e != clip.events.rend(); ++e)
                if (e->time == restart)
                    emit(*e);
        }
    };
    const bool markers = std::ranges::any_of(
        clip.events, [&](const AnimationEvent& e) { return e.time >= start && e.time <= end; });
    if (markers) {
        for (AnimationTick i = 0; i < cycles && complete; ++i) {
            boundary();
            collect(restart, destination);
        }
        boundary();
    }
    time_ = restart + direction_ * tail;
    collect(restart, time_);
    return complete;
}

bool AnimationPlayback::advance_events(AnimationTick elapsed,
    const std::function<void(const AnimationEvent&)>& callback, std::size_t limit) {
    std::vector<AnimationEvent> events;
    const bool complete = advance(elapsed, events, limit);
    for (const auto& event : events) callback(event);
    return complete;
}

} // namespace foundation
