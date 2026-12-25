#include "renderer/scene.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <utility>

namespace foundation::render {
namespace {
double cross(Vector2 a, Vector2 b) noexcept { return a.x * b.y - a.y * b.x; }
Vector2 point(const Vertex& v) noexcept { return {v.x, v.y}; }
bool triangle(Vector2 p, Vector2 a, Vector2 b, Vector2 c) noexcept {
    if (cross(b - a, c - a) == 0)
        return false;
    const auto x = cross(b - a, p - a), y = cross(c - b, p - b), z = cross(a - c, p - c);
    return (x >= 0 && y >= 0 && z >= 0) || (x <= 0 && y <= 0 && z <= 0);
}
} // namespace
Vector2 Camera::screen(Vector2 p) const noexcept {
    return {(p.x - center.x) * zoom * (flipped_x ? -1 : 1) + viewport.x / 2, (center.y - p.y) * zoom + viewport.y / 2};
}
Vector2 Camera::world(Vector2 p) const noexcept {
    return {(p.x - viewport.x / 2) / zoom * (flipped_x ? -1 : 1) + center.x, (viewport.y / 2 - p.y) / zoom + center.y};
}
void Camera::pan(Vector2 p) noexcept { center = center + Vector2{(flipped_x ? p.x : -p.x) / zoom, p.y / zoom}; }
void Camera::zoom_at(Vector2 cursor, double factor) noexcept {
    if (!(factor > 0) || !std::isfinite(factor))
        return;
    const auto anchor = world(cursor);
    zoom = std::clamp(zoom * factor, 0.025, 64.0);
    center = center + anchor - world(cursor);
}
void Camera::frame(BoundingBox2D box) noexcept {
    if (box.empty())
        return;
    center = lerp(box.minimum, box.maximum, 0.5);
    const auto span = box.maximum - box.minimum;
    zoom = std::clamp(0.82 * std::min(viewport.x / std::max(span.x, 1.0), viewport.y / std::max(span.y, 1.0)),
                      0.025, 64.0);
}
bool Mesh::valid() const noexcept {
    return !vertices.empty() && !indices.empty() && indices.size() % 3 == 0 &&
           std::ranges::all_of(indices, [this](auto i) { return i < vertices.size(); }) &&
           std::ranges::all_of(vertices, [](const Vertex& v) {
               return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.u) && std::isfinite(v.v) &&
                      std::ranges::all_of(v.color,
                                          [](float c) { return std::isfinite(c) && c >= 0 && c <= 1; });
           });
}
bool covers(const Item& item, Vector2 p, std::span<const std::uint8_t> rgba, std::uint32_t width, std::uint32_t height,
            std::uint8_t minimum_alpha) noexcept {
    if (!item.visible || !item.id || item.tint[3] <= 0 || !item.mesh || !item.mesh->valid()) return false;
    if (item.clip) {
        const auto& mask = item.clip->mesh;
        if (!mask.valid()) return false;
        bool inside = false;
        for (std::size_t i = 0; i < mask.indices.size() && !inside; i += 3)
            inside = triangle(p, point(mask.vertices[mask.indices[i]]), point(mask.vertices[mask.indices[i + 1]]),
                              point(mask.vertices[mask.indices[i + 2]]));
        if (inside == item.clip->inverse) return false;
    }
    const auto local = item.transform.world_to_local(p);
    if (!local) return false;
    const bool textured = width && height && rgba.size() / 4 / width >= height;
    const auto& m = *item.mesh;
    for (std::size_t i = 0; i < m.indices.size(); i += 3) {
        const auto &a = m.vertices[m.indices[i]], &b = m.vertices[m.indices[i + 1]], &c = m.vertices[m.indices[i + 2]];
        if (!triangle(*local, point(a), point(b), point(c))) continue;
        if (!textured) return true;
        const auto whole = cross(point(b) - point(a), point(c) - point(a));
        const auto to_b = cross(*local - point(a), point(c) - point(a)) / whole,
                   to_c = cross(point(b) - point(a), *local - point(a)) / whole;
        const auto pixel = [](double at, std::uint32_t size) {
            return static_cast<std::size_t>(std::clamp(at * size, 0.0, size - 1.0));
        };
        const auto u = pixel(a.u + to_b * (b.u - a.u) + to_c * (c.u - a.u), width),
                   v = pixel(a.v + to_b * (b.v - a.v) + to_c * (c.v - a.v), height);
        if (rgba[(v * width + u) * 4 + 3] * item.tint[3] >= static_cast<float>(minimum_alpha)) return true;
    }
    return false;
}
const Item* pick_item(std::span<const Item> items, Vector2 p) noexcept {
    for (auto it = items.rbegin(); it != items.rend(); ++it)
        if (covers(*it, p)) return &*it;
    return nullptr;
}
ObjectId pick(std::span<const Item> items, Vector2 p) noexcept {
    if (const auto* item = pick_item(items, p)) return item->id;
    return {};
}
BoundingBox2D bounds(const Item& item) noexcept {
    BoundingBox2D b;
    if (item.visible && item.mesh)
        for (const auto& vertex : item.mesh->vertices)
            b.expand(item.transform.local_to_world(point(vertex)));
    return b;
}
std::vector<ObjectId> select_bounds(std::span<const Item> items, BoundingBox2D region) {
    std::vector<ObjectId> result;
    for (const auto& item : items) {
        const auto b = bounds(item);
        if (item.id && !b.empty() && !region.empty() && b.minimum.x <= region.maximum.x &&
            b.maximum.x >= region.minimum.x && b.minimum.y <= region.maximum.y &&
            b.maximum.y >= region.minimum.y)
            result.push_back(item.id);
    }
    return result;
}
Mesh quad(float w, float h) {
    return {{{-w / 2, -h / 2, 0, 1, white},
             {w / 2, -h / 2, 1, 1, white},
             {w / 2, h / 2, 1, 0, white},
             {-w / 2, h / 2, 0, 0, white}},
            {0, 1, 2, 0, 2, 3}};
}
Color composite(Color s, Color d, Blend mode) noexcept {
    for (std::size_t i = 0; i < 3; ++i) {
        const auto x = s[i] * s[3], y = d[i];
        switch (mode) {
        case Blend::normal:
            d[i] = x + y * (1 - s[3]);
            break;
        case Blend::additive:
            d[i] = std::min(1.f, x + y);
            break;
        case Blend::multiply:
            d[i] = x * y + y * (1 - s[3]);
            break;
        case Blend::screen:
            d[i] = x + y * (1 - x);
            break;
        }
    }
    return d;
}
void Geometry::batch(TextureKey texture, Blend blend, Filter filter, std::uint32_t count, ClipRange clip) {
    if (!batches.empty() && batches.back().texture == texture && batches.back().blend == blend &&
        batches.back().filter == filter && batches.back().clip == clip &&
        batches.back().first + batches.back().count == indices.size()) {
        batches.back().count += count;
    } else {
        batches.push_back({texture, blend, filter, static_cast<std::uint32_t>(indices.size()), count, clip});
    }
}
void Geometry::rebuild(std::span<const Item> items) {
    vertices.clear();
    indices.clear();
    batches.clear();
    skin_ranges.clear();
    append(items);
}
void Geometry::append(std::span<const Item> items) {
    const ClipMask* current = nullptr;
    ClipRange range;
    for (const auto& item : items) {
        if (!item.visible || !item.mesh || !item.mesh->valid() || item.tint[3] <= 0 ||
            item.mesh->vertices.size() > UINT32_MAX - vertices.size() ||
            item.mesh->indices.size() > UINT32_MAX - indices.size())
            continue;
        if (item.clip != current) {
            current = item.clip;
            range = {};
            if (current) {
                const auto& mask = current->mesh;
                if (mask.vertices.size() > UINT32_MAX - vertices.size() - item.mesh->vertices.size() ||
                    mask.indices.size() > UINT32_MAX - indices.size() - item.mesh->indices.size()) {
                    current = nullptr;
                    continue;
                }
                const auto mask_base = static_cast<std::uint32_t>(vertices.size());
                range = {static_cast<std::uint32_t>(indices.size()),
                         static_cast<std::uint32_t>(mask.indices.size()), current->inverse};
                vertices.insert(vertices.end(), mask.vertices.begin(), mask.vertices.end());
                for (const auto index : mask.indices) indices.emplace_back(mask_base + index);
            }
        }
        const auto base = static_cast<std::uint32_t>(vertices.size());
        if (item.skin.mesh)
            skin_ranges.push_back({base, item.skin, item.transform});
        batch(item.texture, item.blend, item.filter, static_cast<std::uint32_t>(item.mesh->indices.size()), range);
        for (auto v : item.mesh->vertices) {
            const auto p = item.transform.local_to_world(point(v));
            constexpr double max = std::numeric_limits<float>::max();
            v.x = static_cast<float>(std::clamp(p.x, -max, max));
            v.y = static_cast<float>(std::clamp(p.y, -max, max));
            for (std::size_t i = 0; i < 4; ++i)
                v.color[i] *= item.tint[i];
            for (std::size_t c = 0; c < 3; ++c) v.secondary_tint[c] += item.secondary_tint[c];
            vertices.push_back(v);
        }
        for (auto index : item.mesh->indices)
            indices.push_back(base + index);
    }
}
void Geometry::line(Vector2 a, Vector2 b, double width, Color color) {
    const auto d = b - a;
    const auto length = std::hypot(d.x, d.y);
    if (length == 0 || vertices.size() > UINT32_MAX - 4 || indices.size() > UINT32_MAX - 6)
        return;
    const auto n = Vector2{-d.y, d.x} * (width / (2 * length));
    const auto first = static_cast<std::uint32_t>(vertices.size());
    batch(0, Blend::normal, Filter::nearest, 6);
    for (const auto p : {a + n, a - n, b - n, b + n})
        vertices.push_back({static_cast<float>(p.x), static_cast<float>(p.y), 0, 0, color});
    for (const auto i : {0U, 1U, 2U, 0U, 2U, 3U})
        indices.push_back(first + i);
}
void Geometry::antialiased_line(Vector2 a, Vector2 b, double width, double fringe, Color color) {
    const auto d = b - a;
    const auto length = std::hypot(d.x, d.y);
    if (length == 0 || vertices.size() > UINT32_MAX - 8 || indices.size() > UINT32_MAX - 18)
        return;
    const auto n = Vector2{-d.y, d.x} * (1 / length);
    auto transparent = color;
    transparent[3] = 0;
    const auto first = static_cast<std::uint32_t>(vertices.size());
    batch(0, Blend::normal, Filter::nearest, 18);
    const auto half = width * 0.5;
    for (const auto center : {a, b}) {
        for (const auto offset : {half + fringe, half, -half, -half - fringe}) {
            const auto position = center + n * offset;
            vertices.push_back({static_cast<float>(position.x), static_cast<float>(position.y), 0, 0,
                                std::abs(offset) > half ? transparent : color});
        }
    }
    for (std::uint32_t i = 0; i < 3; ++i)
        for (const auto index : {i, i + 1, i + 4, i + 1, i + 5, i + 4})
            indices.push_back(first + index);
}
void Geometry::rectangle(BoundingBox2D box, double width, Color color) {
    if (box.empty())
        return;
    const auto a = box.minimum, b = box.maximum;
    const Vector2 c{a.x, b.y}, d{b.x, a.y};
    line(a, c, width, color);
    line(c, b, width, color);
    line(b, d, width, color);
    line(d, a, width, color);
}
void Geometry::circle(Vector2 center, double radius, double width, Color color) {
    Vector2 previous = center + Vector2{radius, 0};
    for (int i = 1; i <= 32; ++i) {
        const auto angle = 2 * std::numbers::pi * i / 32;
        const auto next = center + Vector2{radius * std::cos(angle), radius * std::sin(angle)};
        line(previous, next, width, color);
        previous = next;
    }
}
void Geometry::polygon(std::span<const Vector2> points, double grow, double fringe, Color color) {
    const auto count = points.size();
    if (count < 3 || vertices.size() > UINT32_MAX - count * 2 || indices.size() > UINT32_MAX - count * 9)
        return;
    double area = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const auto a = points[i], b = points[(i + 1) % count];
        area += a.x * b.y - a.y * b.x;
    }
    if (area == 0 || !std::isfinite(area)) return;
    const auto normal = [&](std::size_t edge) {
        const auto d = points[(edge + 1) % count] - points[edge];
        const auto length = std::hypot(d.x, d.y);
        return length > 0 ? Vector2{d.y, -d.x} * ((area > 0 ? 1 : -1) / length) : Vector2{};
    };
    const auto first = static_cast<std::uint32_t>(vertices.size());
    const auto corners = static_cast<std::uint32_t>(count);
    batch(0, Blend::normal, Filter::nearest, (corners - 2) * 3 + corners * 6);
    auto transparent = color;
    transparent[3] = 0;
    for (std::size_t i = 0; i < count; ++i) {
        // Miter the corner. Sharp tips stop at twice the distance.
        const auto sum = normal((i + count - 1) % count) + normal(i);
        const auto square = sum.x * sum.x + sum.y * sum.y;
        const auto direction = square > 0 ? sum * (2 / std::max(square, std::sqrt(square))) : Vector2{};
        for (const auto& [distance, tint] : {std::pair{grow, color}, std::pair{grow + fringe, transparent}}) {
            const auto p = points[i] + direction * distance;
            vertices.push_back({static_cast<float>(p.x), static_cast<float>(p.y), 0, 0, tint});
        }
    }
    for (std::uint32_t i = 2; i < corners; ++i)
        for (const auto index : {0U, i - 1, i}) indices.push_back(first + index * 2);
    for (std::uint32_t i = 0; i < corners; ++i) {
        const auto a = first + i * 2, b = first + (i + 1) % corners * 2;
        for (const auto index : {a, a + 1, b, b, a + 1, b + 1}) indices.push_back(index);
    }
}
void Geometry::ring(Vector2 center, double radius, double width, double fringe, Color color) {
    constexpr std::uint32_t segments = 40;
    if (!(radius > 0) || vertices.size() > UINT32_MAX - segments * 4 || indices.size() > UINT32_MAX - segments * 18)
        return;
    auto transparent = color;
    transparent[3] = 0;
    const auto first = static_cast<std::uint32_t>(vertices.size());
    batch(0, Blend::normal, Filter::nearest, segments * 18);
    const auto half = width * 0.5;
    for (std::uint32_t i = 0; i < segments; ++i) {
        const auto angle = 2 * std::numbers::pi * i / segments;
        const Vector2 direction{std::cos(angle), std::sin(angle)};
        for (const auto offset : {half + fringe, half, -half, -half - fringe}) {
            const auto p = center + direction * std::max(0.0, radius + offset);
            vertices.push_back({static_cast<float>(p.x), static_cast<float>(p.y), 0, 0,
                                std::abs(offset) > half ? transparent : color});
        }
    }
    for (std::uint32_t i = 0; i < segments; ++i) {
        const auto a = first + i * 4, b = first + (i + 1) % segments * 4;
        for (std::uint32_t band = 0; band < 3; ++band)
            for (const auto index : {a + band, a + band + 1, b + band, a + band + 1, b + band + 1, b + band})
                indices.push_back(index);
    }
}
void Geometry::disc(Vector2 center, double radius, double fringe, Color color) {
    std::array<Vector2, 24> points;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto angle = 2 * std::numbers::pi * static_cast<double>(i) / static_cast<double>(points.size());
        points[i] = center + Vector2{std::cos(angle), std::sin(angle)} * radius;
    }
    polygon(points, 0, fringe, color);
}
} // namespace foundation::render
