#include "renderer/atlas.hpp"

#include <array>
#include <iostream>

using namespace foundation::render;
using foundation::AssetId;

int main() {
    const auto fail = [](const char* check) { std::cerr << check << '\n'; return 1; };
    auto image = std::make_shared<Image>(Image{3, 4, std::vector<std::uint8_t>(48)});
    image->rgba[16] = 20;
    image->rgba[19] = 255;
    image->rgba[28] = 90;
    image->rgba[31] = 128;
    const std::array inputs{AtlasInput{AssetId{1, 1}, image}, AtlasInput{AssetId{1, 2}, image}};
    const auto packed = pack_atlas(inputs, {4, 3, 1, 2, true, true});
    if (!packed || packed->pages.size() != 2 || packed->regions.size() != 2)
        return fail("Expected two rotated atlas pages");
    const AtlasRegion first{{1, 1}, 0, 1, 1, 2, 1, 3, 4, 1, 1, 1, 2, true};
    if (packed->regions.front() != first) return fail("Incorrect atlas region metadata");
    const std::vector<std::uint8_t> row{90, 0, 0, 128, 90, 0, 0, 128, 20, 0, 0, 255, 20, 0, 0, 255};
    for (std::size_t offset = 0; offset < 48; offset += 16)
        if (!std::equal(row.begin(), row.end(), packed->pages.front().rgba.data() + offset))
            return fail("Incorrect rotation or edge extrusion");
    const std::array reversed{inputs[1], inputs[0]};
    const auto second = pack_atlas(reversed, {4, 3, 1, 2, true, true});
    if (!second || second->regions != packed->regions || second->pages[0].rgba != packed->pages[0].rgba)
        return fail("Input order changed atlas results");
    if (pack_atlas(inputs, {4, 3, 1, 1, true, true}) || pack_atlas(inputs, {4, 3, 1, 2, true, false}))
        return fail("Page limit or rotation flag ignored");
    const auto blank = std::make_shared<Image>(Image{3, 3, std::vector<std::uint8_t>(36)});
    const std::array clear{AtlasInput{AssetId{1, 3}, blank}};
    const auto transparent = pack_atlas(clear, {1, 1, 0, 1, true, false});
    if (!transparent || transparent->pages[0].rgba != std::vector<std::uint8_t>(4) ||
        transparent->regions[0].source_width != 3 || transparent->regions[0].trim_width != 1)
        return fail("Incorrect transparent region");
    return 0;
}
