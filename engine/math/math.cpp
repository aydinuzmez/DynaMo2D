#include "foundation/math.hpp"

#include <algorithm>
#include <array>
#include <initializer_list>

namespace foundation {
namespace {

bool finite(Vector2 value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y);
}

// Normalize each row independently so small and large row scales can coexist.
template <std::size_t N>
std::optional<std::array<double, N * N>> invert(std::array<double, N * N> input) noexcept {
    std::array<std::array<double, 2 * N>, N> rows{};
    std::array<double, N> scales{};
    for (std::size_t row = 0; row < N; ++row) {
        for (std::size_t col = 0; col < N; ++col) {
            const double value = input[row * N + col];
            if (!std::isfinite(value)) {
                return std::nullopt;
            }
            scales[row] = std::max(scales[row], std::abs(value));
        }
        if (scales[row] == 0) {
            return std::nullopt;
        }
        for (std::size_t col = 0; col < N; ++col) {
            rows[row][col] = input[row * N + col] / scales[row];
        }
        rows[row][N + row] = 1;
    }

    for (std::size_t col = 0; col < N; ++col) {
        std::size_t pivot = col;
        for (std::size_t row = col + 1; row < N; ++row) {
            if (std::abs(rows[row][col]) > std::abs(rows[pivot][col])) {
                pivot = row;
            }
        }
        if (rows[pivot][col] == 0) {
            return std::nullopt;
        }
        std::swap(rows[pivot], rows[col]);
        const double divisor = rows[col][col];
        for (auto& value : rows[col]) {
            value /= divisor;
        }
        for (std::size_t row = 0; row < N; ++row) {
            if (row == col || rows[row][col] == 0) {
                continue;
            }
            const double multiplier = rows[row][col];
            for (std::size_t index = 0; index < 2 * N; ++index) {
                rows[row][index] -= multiplier * rows[col][index];
            }
        }
    }

    std::array<double, N * N> result{};
    for (std::size_t row = 0; row < N; ++row) {
        for (std::size_t col = 0; col < N; ++col) {
            const double value = rows[row][N + col] / scales[col];
            if (!std::isfinite(value)) {
                return std::nullopt;
            }
            result[row * N + col] = value;
        }
    }
    return result;
}

} // namespace

double wrap_angle(double angle) noexcept {
    constexpr double pi = std::numbers::pi;
    if (!std::isfinite(angle)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    const double wrapped = std::remainder(angle, 2 * pi);
    return wrapped == pi ? -pi : wrapped;
}

std::optional<Matrix2> Matrix2::inverse() const noexcept {
    const auto result = invert<2>({m00, m01, m10, m11});
    if (!result) {
        return std::nullopt;
    }
    const auto& [a, b, c, d] = *result;
    return Matrix2{a, b, c, d};
}

std::optional<Matrix3> Matrix3::inverse() const noexcept {
    const auto result = invert<3>({m00, m01, m02, m10, m11, m12, m20, m21, m22});
    if (!result) {
        return std::nullopt;
    }
    const auto& [a, b, c, d, e, f, g, h, i] = *result;
    return Matrix3{a, b, c, d, e, f, g, h, i};
}

Transform2D Transform2D::from_components(Vector2 offset, double angle, Vector2 scale, Vector2 shear) noexcept {
    const auto c = std::cos(angle);
    const auto s = std::sin(angle);
    const Matrix2 rotation{c, -s, s, c};
    const Matrix2 scaled_shear{scale.x, shear.x * scale.y, shear.y * scale.x, scale.y};
    return {rotation * scaled_shear, offset};
}

std::optional<Transform2D> Transform2D::inverse() const noexcept {
    const auto inverse_linear = linear.inverse();
    if (!inverse_linear) {
        return std::nullopt;
    }
    const auto offset = *inverse_linear * (translation * -1);
    if (!finite(offset)) {
        return std::nullopt;
    }
    return Transform2D{*inverse_linear, offset};
}

std::optional<Vector2> Transform2D::world_to_local(Vector2 point) const noexcept {
    const auto inverse_linear = linear.inverse();
    if (!inverse_linear) {
        return std::nullopt;
    }
    const auto local = *inverse_linear * (point - translation);
    return finite(local) ? std::optional{local} : std::nullopt;
}

void BoundingBox2D::expand(Vector2 point) noexcept {
    if (!finite(point)) {
        return;
    }
    if (empty()) {
        minimum = maximum = point;
        return;
    }
    minimum = {std::min(minimum.x, point.x), std::min(minimum.y, point.y)};
    maximum = {std::max(maximum.x, point.x), std::max(maximum.y, point.y)};
}

BoundingBox2D BoundingBox2D::transformed(Transform2D transform) const noexcept {
    BoundingBox2D result;
    if (empty()) {
        return result;
    }
    for (const auto corner : {minimum, Vector2{minimum.x, maximum.y}, Vector2{maximum.x, minimum.y}, maximum}) {
        const auto point = transform.local_to_world(corner);
        if (!finite(point)) {
            return {};
        }
        result.expand(point);
    }
    return result;
}

std::vector<Vector2> arrange_in_rows(std::span<const Vector2> sizes, double gap) {
    if (sizes.empty()) return {};
    std::size_t columns = 1;
    while (columns * columns < sizes.size()) ++columns;
    std::vector<double> widths(columns), heights((sizes.size() + columns - 1) / columns);
    for (std::size_t i = 0; i < sizes.size(); ++i) {
        widths[i % columns] = std::max(widths[i % columns], sizes[i].x);
        heights[i / columns] = std::max(heights[i / columns], sizes[i].y);
    }
    const auto centers = [gap](const std::vector<double>& extents) {
        double total = gap * static_cast<double>(extents.size() - 1);
        for (const auto extent : extents) total += extent;
        std::vector<double> result;
        double edge = -total / 2;
        for (const auto extent : extents) {
            result.push_back(edge + extent / 2);
            edge += extent + gap;
        }
        return result;
    };
    const auto x = centers(widths), y = centers(heights);
    std::vector<Vector2> result;
    for (std::size_t i = 0; i < sizes.size(); ++i) result.push_back({x[i % columns], -y[i / columns]});
    return result;
}

} // namespace foundation
