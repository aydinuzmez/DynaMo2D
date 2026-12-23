#pragma once

#include "renderer/image.hpp"

#include <span>

namespace foundation::render {

/// Decode bounded PNG bytes to straight-alpha sRGB RGBA. Invalid data returns an empty image.
[[nodiscard]] std::shared_ptr<const Image> decode_png(std::span<const std::uint8_t> data);
/// Encode straight-alpha sRGB RGBA into PNG bytes.
[[nodiscard]] std::vector<std::uint8_t> encode_png(const Image& data);

} // namespace foundation::render
