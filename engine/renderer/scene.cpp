#include "renderer/scene.hpp"
#include <algorithm>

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
const Item* pick_item(std::span<const Item> items, Vector2 p) noexcept {
    for (auto it = items.rbegin(); it != items.rend(); ++it) {
        if (!it->visible || !it->id || it->tint[3] <= 0 || !it->mesh || !it->mesh->valid())
            continue;
        if (it->clip) {
            const auto& mask = it->clip->mesh;
            if (!mask.valid()) continue;
            bool inside = false;
            for (std::size_t i = 0; i < mask.indices.size() && !inside; i += 3)
                inside = triangle(p, point(mask.vertices[mask.indices[i]]), point(mask.vertices[mask.indices[i + 1]]),
                                  point(mask.vertices[mask.indices[i + 2]]));
            if (inside == it->clip->inverse) continue;
        }
        const auto local = it->transform.world_to_local(p);
        if (!local)
            continue;
        const auto& m = *it->mesh;
        for (std::size_t i = 0; i < m.indices.size(); i += 3) {
            if (triangle(*local, point(m.vertices[m.indices[i]]), point(m.vertices[m.indices[i + 1]]),
                         point(m.vertices[m.indices[i + 2]])))
                return &*it;
        }
    }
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
            v.secondary_tint = item.secondary_tint;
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
} // namespace foundation::render
