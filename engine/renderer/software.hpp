#pragma once

#include "renderer/image.hpp"

namespace foundation::render {

/// Draws painter-ordered items without a GPU or a window, with the blending, tints and masks of the viewport. Meant for
/// small pictures from headless tools. An item whose texture is not in `images` is drawn in its plain tint. The camera
/// viewport is the size of the result in pixels. The background is opaque and linear.
[[nodiscard]] Image draw_software(std::span<const Item> items, const Images& images, const Camera& camera, Color background);

} // namespace foundation::render
