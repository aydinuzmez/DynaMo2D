#pragma once

#include "foundation/math.hpp"
#include <cmath>
#include <optional>
#include <algorithm>
#include <array>
#include <numeric>
#include <span>
#include <vector>

namespace foundation {

enum class FfdFaceState { regular, inverted, collapsed };

inline FfdFaceState ffd_face_state(const std::array<Vector2, 3>& reference,
                                   const std::array<Vector2, 3>& evaluated) {
    const auto area = [](const auto& points) {
        const auto a = points[1] - points[0];
        const auto b = points[2] - points[0];
        return a.x * b.y - a.y * b.x;
    };
    const auto squared = [](Vector2 edge) { return edge.x * edge.x + edge.y * edge.y; };
    const auto scale = [](const auto& points, auto length_squared) {
        return std::max({length_squared(points[1] - points[0]),
                         length_squared(points[2] - points[0]),
                         length_squared(points[2] - points[1])});
    };
    // A dimensionless area tolerance accounts for float render vertex precision.
    const auto threshold = 1e-6 * std::max(scale(reference, squared), scale(evaluated, squared));
    const auto before = area(reference), after = area(evaluated);
    if (std::abs(after) <= threshold) return FfdFaceState::collapsed;
    return (before < 0) != (after < 0) ? FfdFaceState::inverted : FfdFaceState::regular;
}

enum class FfdTransform { translate, rotate, uniform, world_x, world_y };

inline bool ffd_supports_soft(FfdTransform transform) {
    return transform == FfdTransform::translate || transform == FfdTransform::rotate || transform == FfdTransform::uniform;
}

inline Vector2 ffd_weighted_target(Vector2 position, Vector2 full, double weight) {
    return position + (full - position) * weight;
}

struct FfdInfluenceVertex {
    Vector2 rest;
    bool selected;
    bool editable;
};

// Inputs and outputs use the captured mesh vertex order. Only editable hard seeds
// contribute distance, but all triangle vertices contribute connectivity.
inline std::optional<std::vector<double>> ffd_soft_weights(
    std::span<const FfdInfluenceVertex> vertices,
    std::span<const std::array<std::size_t, 3>> triangles, double radius, double exponent) {
    if (!std::isfinite(radius) || radius < 0 || !std::isfinite(exponent) || exponent < 0.1 || exponent > 10)
        return {};
    std::vector<std::size_t> parents(vertices.size());
    std::iota(parents.begin(), parents.end(), 0);
    const auto root = [&](std::size_t index) {
        while (parents[index] != index) {
            parents[index] = parents[parents[index]];
            index = parents[index];
        }
        return index;
    };
    for (const auto& triangle : triangles) {
        if (std::ranges::any_of(triangle, [&](auto index) { return index >= vertices.size(); })) return {};
        const auto first = root(triangle[0]);
        parents[root(triangle[1])] = first;
        parents[root(triangle[2])] = first;
    }
    std::vector<std::vector<Vector2>> seeds(vertices.size());
    std::vector<double> weights(vertices.size());
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        const auto& vertex = vertices[i];
        if (!std::isfinite(vertex.rest.x) || !std::isfinite(vertex.rest.y)) return {};
        if (vertex.selected && vertex.editable) {
            weights[i] = 1;
            seeds[root(i)].push_back(vertex.rest);
        }
    }
    if (radius == 0) return weights;
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        if (!vertices[i].editable || weights[i] == 1) continue;
        double nearest = radius;
        for (const auto seed : seeds[root(i)]) {
            const auto offset = vertices[i].rest - seed;
            nearest = std::min(nearest, std::hypot(offset.x, offset.y));
        }
        if (nearest < radius)
            weights[i] = std::pow(1 - nearest / radius, exponent);
    }
    return weights;
}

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
