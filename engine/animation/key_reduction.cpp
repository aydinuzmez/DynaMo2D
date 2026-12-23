#include "foundation/animation.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace foundation {
namespace {
constexpr auto impossible = std::numeric_limits<double>::infinity();

double cubic(double a, double b, double t) {
    const auto u = 1 - t;
    return 3 * u * u * t * a + 3 * u * t * t * b + t * t * t;
}

/// Speed at a key in value per tick, where the original curve passes through it without a corner.
struct Tangent {
    std::optional<double> leaving, arriving;
};

/// One interval in place of several, with its largest distance from the original.
struct Joined {
    double error = impossible;
    Interpolation interpolation = Interpolation::linear;
    std::array<double, 4> handles = AnimationKey{}.handles;
};

class Reduction {
public:
    Reduction(const AnimationTrack& track, AnimationTick step) : original_(track), step_(std::max<AnimationTick>(1, step)) {
        const auto& keys = track.keys;
        for (std::size_t i = 0; i < keys.size(); ++i) {
            const auto after = i + 1 < keys.size() ? speed(keys[i], keys[i + 1], true) : std::nullopt;
            const auto before = i ? speed(keys[i - 1], keys[i], false) : std::nullopt;
            Tangent tangent;
            if (before && after) {
                const auto scale = std::max({std::abs(*before), std::abs(*after), 1e-12});
                if (std::abs(*before - *after) <= scale * 1e-3) tangent = {after, before};
            } else {
                // The outer ends of a loop meet each other, so a curve keeps its speed there.
                if (after && keys[i].interpolation == Interpolation::bezier) tangent.leaving = after;
                if (before && keys[i - 1].interpolation == Interpolation::bezier) tangent.arriving = before;
            }
            tangents_.push_back(tangent);
        }
    }

    /// Joins the interval from one original key to another.
    [[nodiscard]] Joined join(std::size_t from, std::size_t to, double tolerance) const {
        const auto &first = original_.keys[from], &last = original_.keys[to];
        const auto a = std::get<double>(first.value), b = std::get<double>(last.value);
        const auto duration = static_cast<double>(last.time - first.time), change = b - a;
        std::vector<std::pair<double, double>> samples;
        // Every frame and the middle between two frames.
        const auto add = [&](AnimationTick time) {
            if (time > first.time && time < last.time)
                samples.emplace_back(static_cast<double>(time - first.time) / duration, *sample_animation_number(original_, time));
        };
        const auto half = std::max<AnimationTick>(1, step_ / 2);
        for (auto time = first.time / half * half; time < last.time; time += half) add(time);
        for (auto key = from + 1; key < to; ++key) add(original_.keys[key].time);

        Joined best;
        best.error = 0;
        for (const auto& [at, value] : samples) best.error = std::max(best.error, std::abs(std::lerp(a, b, at) - value));
        if (first.interpolation == Interpolation::bezier) best.interpolation = Interpolation::bezier;
        // Without a change of value a curve is the same straight line.
        if (std::abs(change) < 1e-12 || (first.interpolation == Interpolation::linear && best.error <= tolerance)) return best;

        const auto start = tangents_[from].leaving, end = tangents_[to].arriving;
        for (const auto x1 : {0.1, 0.2, 1.0 / 3, 0.45, 0.6})
            for (const auto x2 : {0.4, 0.55, 2.0 / 3, 0.8, 0.9}) {
                if (x1 > x2) continue;
                auto y1 = start ? *start * x1 * duration / change : 0;
                auto y2 = end ? 1 - *end * (1 - x2) * duration / change : 0;
                std::vector<double> places;
                places.reserve(samples.size());
                // Least squares for the handles that no tangent decides.
                double aa = 0, ab = 0, bb = 0, ar = 0, br = 0;
                for (const auto& [at, value] : samples) {
                    double lo = 0, hi = 1;
                    for (int i = 0; i < 30; ++i) {
                        const auto mid = (lo + hi) / 2;
                        (cubic(x1, x2, mid) < at ? lo : hi) = mid;
                    }
                    const auto t = (lo + hi) / 2, u = 1 - t;
                    places.push_back(t);
                    const auto p = 3 * u * u * t, q = 3 * u * t * t;
                    const auto rest = (value - a) / change - t * t * t - (start ? p * y1 : 0) - (end ? q * y2 : 0);
                    aa += p * p;
                    ab += p * q;
                    bb += q * q;
                    ar += p * rest;
                    br += q * rest;
                }
                if (!start && !end) {
                    const auto determinant = aa * bb - ab * ab;
                    if (std::abs(determinant) < 1e-12) continue;
                    y1 = (ar * bb - br * ab) / determinant;
                    y2 = (aa * br - ab * ar) / determinant;
                } else if (!start) {
                    if (aa > 0) y1 = ar / aa;
                } else if (!end) {
                    if (bb > 0) y2 = br / bb;
                }
                if (!std::isfinite(y1) || !std::isfinite(y2)) continue;
                double error = 0;
                for (std::size_t i = 0; i < samples.size() && error < best.error; ++i)
                    error = std::max(error, std::abs(a + change * cubic(y1, y2, places[i]) - samples[i].second));
                if (error < best.error) best = {error, Interpolation::bezier, {x1, y1, x2, y2}};
            }
        return best;
    }

private:
    static std::optional<double> speed(const AnimationKey& from, const AnimationKey& to, bool leaving) {
        const auto *a = std::get_if<double>(&from.value), *b = std::get_if<double>(&to.value);
        if (!a || !b || from.interpolation == Interpolation::stepped) return {};
        const auto line = (*b - *a) / static_cast<double>(to.time - from.time);
        if (from.interpolation == Interpolation::linear) return line;
        const auto [x1, y1, x2, y2] = from.handles;
        const auto x = leaving ? x1 : 1 - x2, y = leaving ? y1 : 1 - y2;
        if (x < 1e-6) return {};
        return y / x * line;
    }

    const AnimationTrack& original_;
    AnimationTick step_;
    std::vector<Tangent> tangents_;
};
} // namespace

AnimationTrack reduce_keys(const AnimationTrack& track, double tolerance, AnimationTick frame,
                           const std::function<bool(const AnimationKey&)>& may_change,
                           const std::function<bool(const AnimationKey&)>& keep) {
    const auto& keys = track.keys;
    if (keys.size() < 3 || !(tolerance >= 0)) return track;
    const Reduction reduction(track, frame);
    std::vector<std::size_t> left(keys.size());
    for (std::size_t i = 0; i < left.size(); ++i) left[i] = i;
    std::vector<Joined> shapes(keys.size());
    std::vector<bool> joined(keys.size());
    // What the track looks like without a key.
    const auto without = [&](std::size_t place) -> Joined {
        const auto &before = keys[left[place - 1]], &key = keys[left[place]];
        if (!may_change(key) || keep(key)) return {};
        const bool stepped = key.interpolation == Interpolation::stepped;
        if (stepped != (before.interpolation == Interpolation::stepped)) return {};
        if (stepped) return key.value == before.value ? Joined{0, Interpolation::stepped, before.handles} : Joined{};
        if (!may_change(before)) return {};
        for (const auto index : {left[place - 1], left[place], left[place + 1]})
            if (!std::holds_alternative<double>(keys[index].value)) return {};
        return reduction.join(left[place - 1], left[place + 1], tolerance);
    };
    std::vector<Joined> options(keys.size());
    for (std::size_t i = 1; i + 1 < left.size(); ++i) options[i] = without(i);
    while (left.size() > 2) {
        // The key that matters least goes first.
        const auto found = std::ranges::min_element(options.begin() + 1, options.end() - 1, {}, &Joined::error);
        if (!(found->error <= tolerance)) break;
        const auto place = static_cast<std::size_t>(found - options.begin());
        shapes[left[place - 1]] = *found;
        joined[left[place - 1]] = true;
        left.erase(left.begin() + static_cast<std::ptrdiff_t>(place));
        options.erase(found);
        if (place > 1) options[place - 1] = without(place - 1);
        if (place + 1 < left.size()) options[place] = without(place);
    }
    AnimationTrack result{track.target, track.channel, {}};
    for (const auto index : left) {
        auto key = keys[index];
        if (joined[index]) {
            key.interpolation = shapes[index].interpolation;
            key.handles = shapes[index].handles;
        }
        result.keys.push_back(std::move(key));
    }
    return result;
}

} // namespace foundation
