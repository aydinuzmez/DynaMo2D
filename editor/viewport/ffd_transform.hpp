#pragma once

#include "foundation/math.hpp"
#include <cmath>
#include <optional>

namespace foundation {

enum class FfdTransform { translate, rotate, uniform, world_x, world_y };

// Pointer vectors are relative to the evaluated-world centroid.
inline std::optional<Matrix2> ffd_transform_matrix(FfdTransform transform, Vector2 start, Vector2 end,
                                                   double minimum) {
    if (!std::isfinite(start.x) || !std::isfinite(start.y) || !std::isfinite(end.x) || !std::isfinite(end.y))
        return {};
    const bool x = transform == FfdTransform::world_x;
    const bool y = transform == FfdTransform::world_y;
    const auto measure = [&](Vector2 v) { return x ? v.x : y ? v.y : std::hypot(v.x, v.y); };
    const double initial = measure(start), current = measure(end);
    if (!std::isfinite(initial) || !std::isfinite(current) || std::abs(initial) < minimum) return {};
    if (transform == FfdTransform::rotate) {
        if (current < minimum) return {};
        return Transform2D::from_components({}, std::atan2(end.y, end.x) - std::atan2(start.y, start.x)).linear;
    }
    // Bound manual scale away from collapse and excessively large targets.
    const double ratio = current / initial;
    if (!std::isfinite(ratio) || ratio < 1e-4 || ratio > 1e4) return {};
    return Matrix2{y ? 1 : ratio, 0, 0, x ? 1 : ratio};
}

} // namespace foundation
