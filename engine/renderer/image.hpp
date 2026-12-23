#pragma once

#include "renderer/scene.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <vector>

namespace foundation::render {

/// Immutable decoded, straight-alpha sRGB bytes in top-to-bottom RGBA order.
struct Image {
    std::uint32_t width, height;
    std::vector<std::uint8_t> rgba;
};
using Images = std::map<TextureKey, std::shared_ptr<const Image>>;

} // namespace foundation::render
