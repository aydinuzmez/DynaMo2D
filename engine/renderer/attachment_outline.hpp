#pragma once

#include "renderer/scene.hpp"

namespace foundation::render {

struct OutlineSegment { Vector2 a, b; };
using BoundaryEdge = std::array<std::uint32_t, 2>;

/// Undirected edges used by exactly one triangle, in index order.
[[nodiscard]] std::vector<BoundaryEdge> mesh_boundary(std::span<const std::uint32_t> indices);

/// Join boundary edges into deterministic index paths for continuous dash spacing.
[[nodiscard]] std::vector<std::vector<std::uint32_t>> boundary_paths(std::span<const BoundaryEdge> edges);

/// Trace the 8-bit alpha mask in normalized UV space, treating the crop exterior as transparent.
[[nodiscard]] std::vector<OutlineSegment> alpha_outline(std::span<const std::uint8_t> rgba,
    std::uint32_t width, std::uint32_t height, std::array<float, 4> crop);

} // namespace foundation::render
