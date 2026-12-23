#pragma once

#include <cmath>
#include <limits>
#include <numbers>
#include <optional>
#include <span>
#include <vector>

namespace foundation {

/// Position or displacement in the +X-right, +Y-up authoring plane.
struct Vector2 {
    double x = 0;
    double y = 0;
    friend constexpr bool operator==(Vector2, Vector2) = default;
    friend constexpr Vector2 operator+(Vector2 a, Vector2 b) noexcept { return {a.x + b.x, a.y + b.y}; }
    friend constexpr Vector2 operator-(Vector2 a, Vector2 b) noexcept { return {a.x - b.x, a.y - b.y}; }
    friend constexpr Vector2 operator*(Vector2 a, double scalar) noexcept { return {a.x * scalar, a.y * scalar}; }
};

/// Column vector used for homogeneous 2D matrix operations.
struct Vector3 {
    double x = 0;
    double y = 0;
    double z = 0;
    friend constexpr bool operator==(Vector3, Vector3) = default;
};

/// Converts degrees to radians.
[[nodiscard]] constexpr double radians(double degrees) noexcept {
    return degrees * (std::numbers::pi / 180.0);
}
/// Converts radians to degrees.
[[nodiscard]] constexpr double degrees(double radians_value) noexcept {
    return radians_value * (180.0 / std::numbers::pi);
}
/// Wraps finite radians into [-pi, pi). Non-finite input returns NaN.
[[nodiscard]] double wrap_angle(double angle) noexcept;

/// Interpolates each component. Values of t outside [0, 1] extrapolate.
[[nodiscard]] constexpr Vector2 lerp(Vector2 a, Vector2 b, double t) noexcept {
    return {std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t)};
}

/// Identity by default. Elements are named by row and column, starting at zero.
struct Matrix2 {
    double m00 = 1, m01 = 0;
    double m10 = 0, m11 = 1;

    friend constexpr bool operator==(Matrix2, Matrix2) = default;
    friend constexpr Vector2 operator*(Matrix2 m, Vector2 v) noexcept {
        return {m.m00 * v.x + m.m01 * v.y, m.m10 * v.x + m.m11 * v.y};
    }
    /// Composes a and b, applying b first.
    friend constexpr Matrix2 operator*(Matrix2 a, Matrix2 b) noexcept {
        const auto x = a * Vector2{b.m00, b.m10};
        const auto y = a * Vector2{b.m01, b.m11};
        return {x.x, y.x, x.y, y.y};
    }
    /// Returns the signed area multiplier. Negative means reflection.
    [[nodiscard]] constexpr double determinant() const noexcept { return m00 * m11 - m01 * m10; }
    /// Returns an inverse when nonsingular and representable.
    [[nodiscard]] std::optional<Matrix2> inverse() const noexcept;
};

/// Identity by default. Elements are named by row and column, starting at zero.
struct Matrix3 {
    double m00 = 1, m01 = 0, m02 = 0;
    double m10 = 0, m11 = 1, m12 = 0;
    double m20 = 0, m21 = 0, m22 = 1;

    friend constexpr bool operator==(Matrix3, Matrix3) = default;
    friend constexpr Vector3 operator*(Matrix3 m, Vector3 v) noexcept {
        return {
            m.m00 * v.x + m.m01 * v.y + m.m02 * v.z,
            m.m10 * v.x + m.m11 * v.y + m.m12 * v.z,
            m.m20 * v.x + m.m21 * v.y + m.m22 * v.z,
        };
    }
    /// Composes a and b, applying b first.
    friend constexpr Matrix3 operator*(Matrix3 a, Matrix3 b) noexcept {
        const auto x = a * Vector3{b.m00, b.m10, b.m20};
        const auto y = a * Vector3{b.m01, b.m11, b.m21};
        const auto z = a * Vector3{b.m02, b.m12, b.m22};
        return {x.x, y.x, z.x, x.y, y.y, z.y, x.z, y.z, z.z};
    }
    /// Returns an inverse when nonsingular and representable.
    [[nodiscard]] std::optional<Matrix3> inverse() const noexcept;
};

/// An affine transform with an identity linear map and zero translation by default.
struct Transform2D {
    Matrix2 linear{};
    Vector2 translation{};

    friend constexpr bool operator==(Transform2D, Transform2D) = default;
    /// Applies scale, shear, counterclockwise rotation, then translation.
    /// Shear factors map (x, y) to (x + shear.x * y, y + shear.y * x).
    [[nodiscard]] static Transform2D from_components(Vector2 translation, double angle,
                                                     Vector2 scale = {1, 1}, Vector2 shear = {}) noexcept;
    /// Applies the linear map and translation to a point.
    [[nodiscard]] constexpr Vector2 local_to_world(Vector2 point) const noexcept { return linear * point + translation; }
    /// Maps a world point back to local coordinates if the result is representable.
    [[nodiscard]] std::optional<Vector2> world_to_local(Vector2 point) const noexcept;
    /// Returns the inverse affine map when representable.
    [[nodiscard]] std::optional<Transform2D> inverse() const noexcept;
    /// Returns the homogeneous matrix with translation in its last column.
    [[nodiscard]] constexpr Matrix3 matrix() const noexcept {
        return {linear.m00, linear.m01, translation.x,
                linear.m10, linear.m11, translation.y, 0, 0, 1};
    }
    /// Composes parent and local, applying local first.
    friend constexpr Transform2D operator*(Transform2D parent, Transform2D local) noexcept {
        return {parent.linear * local.linear, parent.local_to_world(local.translation)};
    }
};

/// Closed axis-aligned bounds. Defaults to the empty set.
struct BoundingBox2D {
    Vector2 minimum{std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity()};
    Vector2 maximum{-std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()};

    /// True when either interval is invalid.
    [[nodiscard]] constexpr bool empty() const noexcept {
        return !(minimum.x <= maximum.x && minimum.y <= maximum.y);
    }
    /// True for points within or on the boundary.
    [[nodiscard]] constexpr bool contains(Vector2 point) const noexcept {
        return minimum.x <= point.x && point.x <= maximum.x && minimum.y <= point.y && point.y <= maximum.y;
    }
    /// Expands these bounds to include a finite point. Ignores non-finite input.
    void expand(Vector2 point) noexcept;
    /// Returns the axis-aligned bounds of the transformed corners. Requires finite transformed points.
    [[nodiscard]] BoundingBox2D transformed(Transform2D transform) const noexcept;
};

/// Centers for boxes of these sizes in rows, from the upper left to the lower right, with the given gap between them.
/// The arrangement is centered on the origin, and no two boxes overlap.
[[nodiscard]] std::vector<Vector2> arrange_in_rows(std::span<const Vector2> sizes, double gap);

} // namespace foundation
