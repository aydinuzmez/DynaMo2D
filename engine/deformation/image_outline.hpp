#pragma once

#include <foundation/deformation.hpp>

#include <cstdint>
#include <optional>
#include <vector>

namespace foundation::detail {

/// Visible cells of an image region, row by row from the top. A cell counts when any of its pixels is visible.
struct AlphaCells {
    std::uint32_t columns{}, rows{};
    std::vector<std::uint8_t> visible;
};

/// The longer side of the grid that `outline_mesh` reads. Exact integer predicates rely on this limit.
inline constexpr std::uint32_t outline_cells = 256;

/// A mesh whose border follows the visible cells with a small margin, and which covers all of them.
/// `detail` is the number of steps along the longer side. Returns nothing when no such mesh was found,
/// or when many small parts would need far more points than a grid with the same detail.
[[nodiscard]] std::optional<MeshGeometry> outline_mesh(const AlphaCells& cells, std::uint32_t detail);

} // namespace foundation::detail
