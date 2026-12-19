#pragma once

#include "renderer/gpu_scene.hpp"
#include <expected>
#include <string>

namespace foundation::render {

struct AtlasInput { AssetId asset; std::shared_ptr<const Image> image; };
struct AtlasOptions {
    std::uint32_t page_width = 2048, page_height = 2048, padding = 2, max_pages = 8;
    bool trim = true, rotate = false;
};
struct AtlasRegion {
    AssetId asset;
    // Zero-based page and top-left pixel bounds, excluding extruded padding.
    std::uint32_t page, x, y, width, height;
    std::uint32_t source_width, source_height, trim_x, trim_y, trim_width, trim_height;
    bool rotated; // Clockwise quarter turn.
    bool operator==(const AtlasRegion&) const = default;
};
struct Atlas { std::vector<Image> pages; std::vector<AtlasRegion> regions; };

/// Pack straight-alpha RGBA inputs by descending trimmed area, breaking ties
/// by asset ID. Transparent images reserve one transparent texel.
[[nodiscard]] std::expected<Atlas, std::string> pack_atlas(std::span<const AtlasInput> inputs,
                                                        AtlasOptions options = {});
}
