#pragma once

#include "foundation/math.hpp"
#include <cmath>
#include <optional>

namespace foundation {

struct EditableLinearTransform {
    double rotation;
    Vector2 scale;
    double shear;
};

// Canonical rotation, signed scale and X shear. Y shear is absorbed by rotation.
inline std::optional<EditableLinearTransform> editable_linear_transform(Matrix2 matrix) {
    const auto x = std::hypot(matrix.m00, matrix.m10);
    if (!std::isfinite(x) || x < 1e-12) return std::nullopt;
    const auto y = matrix.determinant() / x;
    if (!std::isfinite(y) || std::abs(y) < 1e-12) return std::nullopt;
    const auto shear = (matrix.m00 / x * matrix.m01 + matrix.m10 / x * matrix.m11) / y;
    if (!std::isfinite(shear)) return std::nullopt;
    return EditableLinearTransform{std::atan2(matrix.m10, matrix.m00), {x, y}, shear};
}

} // namespace foundation
