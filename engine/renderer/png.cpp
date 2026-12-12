#include "renderer/png.hpp"

#include <png.h>

namespace foundation::render {
namespace {
struct Png {
    png_image image{};
    Png() { image.version = PNG_IMAGE_VERSION; }
    ~Png() { png_image_free(&image); }
    Png(const Png&) = delete;
    Png& operator=(const Png&) = delete;
};
constexpr std::uint32_t max_dimension = 4096;
} // namespace
std::shared_ptr<const Image> decode_png(std::span<const std::uint8_t> data) {
    Png png;
    if (data.empty() || data.size() > 64U * 1024U * 1024U ||
        !png_image_begin_read_from_memory(&png.image, data.data(), data.size()) || !png.image.width ||
        !png.image.height || png.image.width > max_dimension || png.image.height > max_dimension)
        return {};
    png.image.format = PNG_FORMAT_RGBA;
    auto result = std::make_shared<Image>(
        Image{png.image.width, png.image.height, std::vector<std::uint8_t>(PNG_IMAGE_SIZE(png.image))});
    if (!png_image_finish_read(&png.image, nullptr, result->rgba.data(), 0, nullptr))
        return {};
    return result;
}
std::vector<std::uint8_t> encode_png(const Image& data) {
    if (!data.width || !data.height || data.width > max_dimension || data.height > max_dimension ||
        data.rgba.size() != std::size_t{data.width} * data.height * 4)
        return {};
    Png png;
    png.image.width = data.width;
    png.image.height = data.height;
    png.image.format = PNG_FORMAT_RGBA;
    png_alloc_size_t size = 0;
    if (!png_image_write_to_memory(&png.image, nullptr, &size, 0, data.rgba.data(), 0, nullptr))
        return {};
    std::vector<std::uint8_t> result(size);
    if (!png_image_write_to_memory(&png.image, result.data(), &size, 0, data.rgba.data(), 0, nullptr))
        return {};
    result.resize(size);
    return result;
}
} // namespace foundation::render
