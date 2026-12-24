#pragma once

#include <foundation/math.hpp>

namespace foundation::detail {

/// The exact sign of the area of a, b, p: positive for a counterclockwise turn, and zero on a straight line.
[[nodiscard]] int orientation(Vector2 a, Vector2 b, Vector2 p);

} // namespace foundation::detail
