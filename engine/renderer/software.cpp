#include "renderer/software.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace foundation::render {
namespace {
/// Samples per pixel in each direction.
constexpr int samples = 2;
/// Steps between two samples. Whole numbers keep the edge that two triangles share exact.
constexpr double steps = 64;

float to_linear(double value) {
    return static_cast<float>(value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4));
}
std::uint8_t to_srgb(float value) {
    const auto linear = std::clamp(static_cast<double>(value), 0.0, 1.0);
    return static_cast<std::uint8_t>(
        std::lround(255 * (linear <= 0.0031308 ? 12.92 * linear : 1.055 * std::pow(linear, 1 / 2.4) - 0.055)));
}

/// Premultiplied linear texels with halved copies, so that a large image stays calm in a small picture.
struct Texture {
    struct Level {
        std::size_t width, height;
        std::vector<Color> texels;
    };
    std::vector<Level> levels;

    explicit Texture(const Image& image) {
        static const auto table = [] {
            std::array<float, 256> values{};
            for (std::size_t i = 0; i < values.size(); ++i) values[i] = to_linear(static_cast<double>(i) / 255);
            return values;
        }();
        Level first{image.width, image.height, std::vector<Color>(std::size_t{image.width} * image.height)};
        for (std::size_t i = 0; i < first.texels.size(); ++i) {
            const auto alpha = static_cast<float>(image.rgba[i * 4 + 3]) / 255;
            for (std::size_t c = 0; c < 3; ++c) first.texels[i][c] = table[image.rgba[i * 4 + c]] * alpha;
            first.texels[i][3] = alpha;
        }
        levels.push_back(std::move(first));
        while (levels.back().width > 1 || levels.back().height > 1) {
            const auto& last = levels.back();
            Level next{std::max<std::size_t>(1, last.width / 2), std::max<std::size_t>(1, last.height / 2), {}};
            next.texels.resize(next.width * next.height);
            for (std::size_t y = 0; y < next.height; ++y)
                for (std::size_t x = 0; x < next.width; ++x)
                    for (std::size_t c = 0; c < 4; ++c) {
                        const auto at = [&](std::size_t dx, std::size_t dy) {
                            return last.texels[std::min(y * 2 + dy, last.height - 1) * last.width +
                                               std::min(x * 2 + dx, last.width - 1)][c];
                        };
                        next.texels[y * next.width + x][c] = (at(0, 0) + at(1, 0) + at(0, 1) + at(1, 1)) / 4;
                    }
            levels.push_back(std::move(next));
        }
    }

    [[nodiscard]] Color sample(std::size_t level, double u, double v, Filter filter) const {
        const auto& from = levels[level];
        const auto column = [&](double x) {
            return static_cast<std::size_t>(std::clamp(x, 0.0, static_cast<double>(from.width - 1)));
        };
        const auto row = [&](double y) {
            return static_cast<std::size_t>(std::clamp(y, 0.0, static_cast<double>(from.height - 1)));
        };
        const auto x = u * static_cast<double>(from.width), y = v * static_cast<double>(from.height);
        if (filter == Filter::nearest) return from.texels[row(std::floor(y)) * from.width + column(std::floor(x))];
        const auto left = std::floor(x - 0.5), top = std::floor(y - 0.5);
        const auto fx = static_cast<float>(x - 0.5 - left), fy = static_cast<float>(y - 0.5 - top);
        const auto& a = from.texels[row(top) * from.width + column(left)];
        const auto& b = from.texels[row(top) * from.width + column(left + 1)];
        const auto& c = from.texels[row(top + 1) * from.width + column(left)];
        const auto& d = from.texels[row(top + 1) * from.width + column(left + 1)];
        Color result{};
        for (std::size_t i = 0; i < 4; ++i)
            result[i] = std::lerp(std::lerp(a[i], b[i], fx), std::lerp(c[i], d[i], fx), fy);
        return result;
    }
};

struct Point { std::int64_t x, y; };
/// Twice the signed area of a triangle.
std::int64_t area(Point a, Point b, Point c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }

/// Calls `cover(index, weights)` for each sample inside a triangle. A sample on a shared edge belongs to one of the two.
template <typename Cover>
void fill(std::array<Point, 3> at, std::size_t width, std::size_t height, Cover&& cover) {
    auto total = area(at[0], at[1], at[2]);
    if (total == 0) return;
    const bool turned = total < 0;
    if (turned) {
        std::swap(at[1], at[2]);
        total = -total;
    }
    const auto [left, right] = std::minmax({at[0].x, at[1].x, at[2].x});
    const auto [top, bottom] = std::minmax({at[0].y, at[1].y, at[2].y});
    constexpr auto step = static_cast<std::int64_t>(steps);
    const auto first = [](std::int64_t value) { return std::max<std::int64_t>(0, value / step - 1); };
    const auto last = [](std::int64_t value, std::size_t size) {
        return std::min(static_cast<std::int64_t>(size) - 1, value / step + 1);
    };
    std::array<std::int64_t, 3> bias{};
    for (std::size_t i = 0; i < 3; ++i) {
        const auto from = at[(i + 1) % 3], to = at[(i + 2) % 3];
        bias[i] = from.y > to.y || (from.y == to.y && from.x < to.x) ? 0 : -1;
    }
    for (auto y = first(top); y <= last(bottom, height); ++y)
        for (auto x = first(left); x <= last(right, width); ++x) {
            const Point p{x * step + step / 2, y * step + step / 2};
            const std::array edges{area(at[1], at[2], p), area(at[2], at[0], p), area(at[0], at[1], p)};
            if (edges[0] + bias[0] < 0 || edges[1] + bias[1] < 0 || edges[2] + bias[2] < 0) continue;
            std::array<double, 3> weights{};
            for (std::size_t i = 0; i < 3; ++i) weights[i] = static_cast<double>(edges[i]) / static_cast<double>(total);
            if (turned) std::swap(weights[1], weights[2]);
            cover(static_cast<std::size_t>(y) * width + static_cast<std::size_t>(x), weights);
        }
}
} // namespace

Image draw_software(std::span<const Item> items, const Images& images, const Camera& camera, Color background) {
    constexpr double largest = 4096;
    if (!(camera.viewport.x >= 1) || !(camera.viewport.y >= 1) || camera.viewport.x > largest || camera.viewport.y > largest)
        return {};
    const auto width = static_cast<std::size_t>(camera.viewport.x), height = static_cast<std::size_t>(camera.viewport.y);
    const auto wide = width * samples, high = height * samples;
    background[3] = 1;
    std::vector<Color> canvas(wide * high, background);

    const auto place = [&](const Item& item, const Vertex& vertex) -> std::optional<Point> {
        const auto at = camera.screen(item.transform.local_to_world({vertex.x, vertex.y}));
        // Positions far outside would leave the exact range.
        constexpr double limit = 1e6;
        if (!(std::abs(at.x) < limit) || !(std::abs(at.y) < limit)) return {};
        return Point{std::llround(at.x * samples * steps), std::llround(at.y * samples * steps)};
    };
    const auto triangles = [&](const Item& item, const Mesh& mesh, auto&& draw) {
        for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
            const std::array corners{&mesh.vertices[mesh.indices[i]], &mesh.vertices[mesh.indices[i + 1]],
                                     &mesh.vertices[mesh.indices[i + 2]]};
            const auto a = place(item, *corners[0]), b = place(item, *corners[1]), c = place(item, *corners[2]);
            if (a && b && c) draw(corners, std::array{*a, *b, *c});
        }
    };

    std::map<TextureKey, Texture> textures;
    std::map<const ClipMask*, std::vector<bool>> masks;
    for (const auto& item : items) {
        if (!item.visible || !item.mesh || !item.mesh->valid()) continue;
        const Texture* texture = nullptr;
        if (const auto image = images.find(item.texture); image != images.end() && image->second &&
            image->second->width && image->second->height &&
            image->second->rgba.size() == std::size_t{image->second->width} * image->second->height * 4)
            texture = &textures.try_emplace(item.texture, *image->second).first->second;
        const std::vector<bool>* mask = nullptr;
        if (item.clip) {
            auto [entry, missing] = masks.try_emplace(item.clip);
            if (missing) {
                entry->second.resize(canvas.size());
                triangles(Item{}, item.clip->mesh, [&](const auto&, const auto& at) {
                    fill(at, wide, high, [&](std::size_t index, const auto&) { entry->second[index] = true; });
                });
            }
            mask = &entry->second;
        }
        triangles(item, *item.mesh, [&](const auto& corners, const auto& at) {
            std::size_t level = 0;
            if (texture) {
                const auto& [a, b, c] = corners;
                const auto& full = texture->levels.front();
                const auto texels = std::abs((double{b->u} - a->u) * (double{c->v} - a->v) - (double{b->v} - a->v) * (double{c->u} - a->u)) *
                    static_cast<double>(full.width) * static_cast<double>(full.height);
                const auto covered = static_cast<double>(std::abs(area(at[0], at[1], at[2]))) / (steps * steps);
                if (covered > 0 && texels > covered)
                    level = std::min(texture->levels.size() - 1, static_cast<std::size_t>(std::lround(std::log2(texels / covered) / 2)));
            }
            fill(at, wide, high, [&](std::size_t index, const std::array<double, 3>& weights) {
                if (mask && (*mask)[index] == item.clip->inverse) return;
                double u = 0, v = 0;
                Color tint{};
                std::array<float, 3> dark = item.secondary_tint;
                for (std::size_t i = 0; i < 3; ++i) {
                    const auto weight = static_cast<float>(weights[i]);
                    u += weights[i] * double{corners[i]->u};
                    v += weights[i] * double{corners[i]->v};
                    for (std::size_t channel = 0; channel < 4; ++channel) tint[channel] += weight * corners[i]->color[channel];
                    for (std::size_t channel = 0; channel < 3; ++channel) dark[channel] += weight * corners[i]->secondary_tint[channel];
                }
                for (std::size_t channel = 0; channel < 4; ++channel) tint[channel] *= item.tint[channel];
                const auto texel = texture ? texture->sample(level, u, v, item.filter) : white;
                Color source{0, 0, 0, texel[3] * tint[3]};
                if (!(source[3] > 0)) return;
                for (std::size_t channel = 0; channel < 3; ++channel)
                    source[channel] = (texel[channel] * tint[channel] + std::max(0.f, texel[3] - texel[channel]) * dark[channel]) / texel[3];
                canvas[index] = composite(source, canvas[index], item.blend);
            });
        });
    }

    Image result{static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), std::vector<std::uint8_t>(width * height * 4, 255)};
    for (std::size_t y = 0; y < height; ++y)
        for (std::size_t x = 0; x < width; ++x)
            for (std::size_t channel = 0; channel < 3; ++channel) {
                float sum = 0;
                for (std::size_t dy = 0; dy < samples; ++dy)
                    for (std::size_t dx = 0; dx < samples; ++dx) sum += canvas[(y * samples + dy) * wide + x * samples + dx][channel];
                result.rgba[(y * width + x) * 4 + channel] = to_srgb(sum / (samples * samples));
            }
    return result;
}

} // namespace foundation::render
