#include "renderer/atlas.hpp"

#include <algorithm>
#include <set>
#include <tuple>

namespace foundation::render {
namespace {
using Pixel = std::uint32_t;

struct Crop {
    const AtlasInput* input;
    Pixel x, y, width, height;
    bool transparent{};
};
struct Shelf { Pixel y, height, used; };
struct Location { Pixel page, x, y; bool rotated; };

std::size_t pixel(const Image& image, Pixel x, Pixel y) {
    return (static_cast<std::size_t>(y) * image.width + x) * 4;
}

Crop crop(const AtlasInput& input, bool trim) {
    const auto& image = *input.image;
    if (!trim) return {&input, 0, 0, image.width, image.height};
    Pixel left = image.width, top = image.height, right = 0, bottom = 0;
    for (Pixel y = 0; y < image.height; ++y)
        for (Pixel x = 0; x < image.width; ++x)
            if (image.rgba[pixel(image, x, y) + 3]) {
                left = std::min(left, x);
                top = std::min(top, y);
                right = std::max(right, x + 1);
                bottom = std::max(bottom, y + 1);
            }
    if (left == image.width) return {&input, 0, 0, 1, 1, true};
    return {&input, left, top, right - left, bottom - top};
}

void draw_region(Image& page, const Crop& source, const AtlasRegion& region, Pixel padding) {
    if (source.transparent) return;
    const auto& image = *source.input->image;
    for (Pixel y = 0; y < region.height + 2 * padding; ++y)
        for (Pixel x = 0; x < region.width + 2 * padding; ++x) {
            const auto px = std::clamp(x, padding, padding + region.width - 1) - padding;
            const auto py = std::clamp(y, padding, padding + region.height - 1) - padding;
            const auto sx = source.x + (region.rotated ? py : px);
            const auto sy = source.y + (region.rotated ? source.height - 1 - px : py);
            const auto input = pixel(image, sx, sy);
            const auto output = pixel(page, region.x - padding + x, region.y - padding + y);
            std::copy_n(image.rgba.data() + input, 4, page.rgba.data() + output);
        }
}
}

std::expected<Atlas, std::string> pack_atlas(std::span<const AtlasInput> inputs, AtlasOptions options) {
    constexpr std::size_t byte_limit = 256 * 1024 * 1024;
    if (inputs.empty()) return std::unexpected("No atlas images selected");
    if (!options.page_width || !options.page_height || options.page_width > 8192 ||
        options.page_height > 8192 || options.max_pages == 0 || options.max_pages > 64 || options.padding > 32)
        return std::unexpected("Invalid atlas limits");
    std::set<AssetId> ids;
    std::vector<Crop> crops;
    for (const auto& input : inputs) {
        if (!input.asset || !ids.insert(input.asset).second || !input.image || !input.image->width ||
            !input.image->height || input.image->width > 8192 || input.image->height > 8192 ||
            input.image->rgba.size() != static_cast<std::size_t>(input.image->width) * input.image->height * 4)
            return std::unexpected("Invalid or duplicate atlas image");
        crops.push_back(crop(input, options.trim));
    }
    std::ranges::sort(crops, [](const Crop& a, const Crop& b) {
        const auto area_a = a.width * a.height, area_b = b.width * b.height;
        return area_a == area_b ? a.input->asset < b.input->asset : area_a > area_b;
    });
    Atlas atlas;
    std::vector<std::vector<Shelf>> shelves;
    const auto page_bytes = static_cast<std::size_t>(options.page_width) * options.page_height * 4;
    for (const auto& source : crops) {
        const auto dimensions = [&](bool rotate) {
            const auto border = 2 * options.padding;
            return std::pair{(rotate ? source.height : source.width) + border,
                             (rotate ? source.width : source.height) + border};
        };
        std::optional<Location> location;
        const auto place = [&](Pixel page) {
            auto& rows = shelves[page];
            for (auto& row : rows)
                for (const auto rotate : {false, true}) {
                    if (rotate && !options.rotate) continue;
                    const auto [width, height] = dimensions(rotate);
                    if (width > options.page_width - row.used || height > row.height) continue;
                    location = Location{page, row.used, row.y, rotate};
                    row.used += width;
                    return;
                }
            const auto y = rows.empty() ? 0 : rows.back().y + rows.back().height;
            for (const auto rotate : {false, true}) {
                if (rotate && !options.rotate) continue;
                const auto [width, height] = dimensions(rotate);
                if (width > options.page_width || height > options.page_height - y) continue;
                rows.push_back({y, height, width});
                location = Location{page, 0, y, rotate};
                return;
            }
        };
        for (Pixel page = 0; page < shelves.size() && !location; ++page) place(page);
        if (!location) {
            if (shelves.size() >= options.max_pages || shelves.size() >= byte_limit / page_bytes)
                return std::unexpected("Atlas page or memory limit exceeded");
            shelves.emplace_back();
            place(static_cast<Pixel>(shelves.size() - 1));
            if (!location) return std::unexpected("Atlas image exceeds page dimensions");
            atlas.pages.push_back({options.page_width, options.page_height, std::vector<std::uint8_t>(page_bytes)});
        }
        const auto [page, x, y, rotated] = *location;
        const auto& image = *source.input->image;
        const AtlasRegion region{source.input->asset, page, x + options.padding, y + options.padding,
            rotated ? source.height : source.width, rotated ? source.width : source.height,
            image.width, image.height, source.x, source.y, source.width, source.height, rotated};
        draw_region(atlas.pages[page], source, region, options.padding);
        atlas.regions.push_back(region);
    }
    std::ranges::sort(atlas.regions, {}, &AtlasRegion::asset);
    return atlas;
}
}
