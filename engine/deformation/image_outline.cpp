#include "image_outline.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <utility>

namespace foundation::detail {
namespace {
/// Coordinates are integers, 16 to a cell, so that every geometric decision is exact and the same on each platform.
constexpr std::int64_t unit = 16;

struct Point {
    std::int64_t x{}, y{};
    auto operator<=>(const Point&) const = default;
};
using Ring = std::vector<Point>;
using Corners = std::array<std::size_t, 3>;

std::int64_t cross(Point a, Point b, Point c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }

/// Only operations that every platform rounds alike. `std::lerp` and `std::hypot` differ between libraries.
double mix(double from, double to, double t) { return from + (to - from) * t; }

double squared_distance(Point p, Point a, Point b) {
    const auto dx = static_cast<double>(b.x - a.x), dy = static_cast<double>(b.y - a.y);
    const auto px = static_cast<double>(p.x - a.x), py = static_cast<double>(p.y - a.y);
    const auto length = dx * dx + dy * dy;
    const auto t = length > 0 ? std::clamp((px * dx + py * dy) / length, 0.0, 1.0) : 0.0;
    return (px - t * dx) * (px - t * dx) + (py - t * dy) * (py - t * dy);
}

/// Even-odd test. Points on the border may count either way.
bool inside(const std::vector<Ring>& rings, double x, double y) {
    bool contained = false;
    for (const auto& ring : rings)
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const auto a = ring[i], b = ring[(i + 1) % ring.size()];
            const auto ay = static_cast<double>(a.y), by = static_cast<double>(b.y);
            if ((ay > y) == (by > y)) continue;
            const auto ax = static_cast<double>(a.x), bx = static_cast<double>(b.x);
            if (x < ax + (y - ay) * (bx - ax) / (by - ay)) contained = !contained;
        }
    return contained;
}

/// Grows the visible cells by `radius` cells into a grid with a border of `pad` cells.
std::vector<std::uint8_t> grow(const AlphaCells& cells, double radius, std::int64_t pad) {
    const auto columns = static_cast<std::int64_t>(cells.columns), rows = static_cast<std::int64_t>(cells.rows);
    const auto width = columns + 2 * pad, height = rows + 2 * pad;
    const auto far = width + height;
    // Distance along the row to the nearest visible cell, then the best of the rows in reach.
    std::vector<std::int64_t> along(static_cast<std::size_t>(width * height), far);
    for (std::int64_t y = 0; y < rows; ++y) {
        const auto row = static_cast<std::size_t>((y + pad) * width);
        auto last = -far;
        for (std::int64_t x = 0; x < width; ++x) {
            const auto column = x - pad;
            if (column >= 0 && column < columns && cells.visible[static_cast<std::size_t>(y * columns + column)]) last = x;
            along[row + static_cast<std::size_t>(x)] = std::min(far, x - last);
        }
        last = far * 2;
        for (std::int64_t x = width; x-- > 0;) {
            auto& value = along[row + static_cast<std::size_t>(x)];
            if (value == 0) last = x;
            value = std::min(value, last - x);
        }
    }
    const auto reach = static_cast<std::int64_t>(radius);
    std::vector<std::uint8_t> result(along.size());
    for (std::int64_t y = 0; y < height; ++y)
        for (std::int64_t x = 0; x < width; ++x)
            for (auto row = std::max<std::int64_t>(0, y - reach); row <= std::min(height - 1, y + reach); ++row) {
                const auto dx = along[static_cast<std::size_t>(row * width + x)], dy = row - y;
                if (static_cast<double>(dx * dx + dy * dy) > radius * radius) continue;
                result[static_cast<std::size_t>(y * width + x)] = 1;
                break;
            }
    return result;
}

/// Closed borders of the filled cells, in cells of the image. Cells that touch at a corner stay separate.
std::vector<Ring> borders(const std::vector<std::uint8_t>& filled, std::int64_t width, std::int64_t height, std::int64_t pad) {
    const auto at = [&](std::int64_t x, std::int64_t y) {
        return x >= 0 && y >= 0 && x < width && y < height && filled[static_cast<std::size_t>(y * width + x)] != 0;
    };
    // Every border side runs with the filled cell on its right.
    std::map<Point, std::vector<Point>> sides;
    for (std::int64_t y = 0; y < height; ++y)
        for (std::int64_t x = 0; x < width; ++x) {
            if (!at(x, y)) continue;
            if (!at(x, y - 1)) sides[{x, y}].push_back({x + 1, y});
            if (!at(x + 1, y)) sides[{x + 1, y}].push_back({x + 1, y + 1});
            if (!at(x, y + 1)) sides[{x + 1, y + 1}].push_back({x, y + 1});
            if (!at(x - 1, y)) sides[{x, y + 1}].push_back({x, y});
        }
    std::vector<Ring> rings;
    while (!sides.empty()) {
        const auto start = sides.begin()->first;
        Ring ring;
        auto from = start;
        Point came{};
        do {
            const auto entry = sides.find(from);
            auto& ways = entry->second;
            auto way = ways.begin();
            if (ways.size() > 1 && !ring.empty())
                // The right turn stays at the same cell.
                way = std::ranges::max_element(ways, {}, [&](Point to) { return cross(came, from, to); });
            const auto to = *way;
            ways.erase(way);
            if (ways.empty()) sides.erase(entry);
            ring.push_back({from.x - pad, from.y - pad});
            came = std::exchange(from, to);
        } while (from != start);
        rings.push_back(std::move(ring));
    }
    return rings;
}

/// Leaves out points while the line stays within `tolerance` cells of all of them.
Ring simplify(const Ring& ring, double tolerance) {
    const auto far_from = [&](std::size_t i) {
        std::size_t best = i;
        std::int64_t distance = -1;
        for (std::size_t j = 0; j < ring.size(); ++j) {
            const auto dx = ring[j].x - ring[i].x, dy = ring[j].y - ring[i].y;
            if (dx * dx + dy * dy > distance) {
                distance = dx * dx + dy * dy;
                best = j;
            }
        }
        return best;
    };
    // Two far points are kept, so the start of the ring does not matter much.
    const auto first = far_from(0), second = far_from(first);
    const auto count = ring.size();
    std::vector<std::uint8_t> kept(count);
    kept[first] = kept[second] = 1;
    std::vector<std::pair<std::size_t, std::size_t>> open{{first, second}, {second, first}};
    while (!open.empty()) {
        const auto [from, to] = open.back();
        open.pop_back();
        double worst = tolerance * tolerance;
        auto split = count;
        for (auto i = (from + 1) % count; i != to; i = (i + 1) % count)
            if (const auto away = squared_distance(ring[i], ring[from], ring[to]); away > worst) {
                worst = away;
                split = i;
            }
        if (split == count) continue;
        kept[split] = 1;
        open.push_back({from, split});
        open.push_back({split, to});
    }
    Ring result;
    for (std::size_t i = 0; i < count; ++i)
        if (kept[i]) result.push_back({ring[i].x * unit, ring[i].y * unit});
    return result;
}

/// Cuts the ring at the sides of the image. Parts outside are laid onto the side.
Ring clip(const Ring& ring, Point limit) {
    Ring cut;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const auto a = ring[i], b = ring[(i + 1) % ring.size()];
        cut.push_back(a);
        std::vector<std::pair<double, Point>> crossings;
        const auto add = [&](std::int64_t from, std::int64_t to, std::int64_t line, bool vertical) {
            if ((from < line) == (to < line) || from == line || to == line) return;
            const auto t = static_cast<double>(line - from) / static_cast<double>(to - from);
            const auto other = vertical ? std::llround(mix(static_cast<double>(a.y), static_cast<double>(b.y), t))
                                        : std::llround(mix(static_cast<double>(a.x), static_cast<double>(b.x), t));
            crossings.emplace_back(t, vertical ? Point{line, other} : Point{other, line});
        };
        add(a.x, b.x, 0, true);
        add(a.x, b.x, limit.x, true);
        add(a.y, b.y, 0, false);
        add(a.y, b.y, limit.y, false);
        std::ranges::sort(crossings);
        for (const auto& crossing : crossings) cut.push_back(crossing.second);
    }
    for (auto& point : cut) point = {std::clamp<std::int64_t>(point.x, 0, limit.x), std::clamp<std::int64_t>(point.y, 0, limit.y)};
    const auto same_side = [&](Point a, Point b, Point c) {
        const auto all = [&](auto member, std::int64_t line) { return a.*member == line && b.*member == line && c.*member == line; };
        return all(&Point::x, 0) || all(&Point::x, limit.x) || all(&Point::y, 0) || all(&Point::y, limit.y);
    };
    for (bool changed = true; changed && cut.size() >= 3;) {
        changed = false;
        for (std::size_t i = 0; i < cut.size() && cut.size() >= 3;) {
            const auto before = cut[(i + cut.size() - 1) % cut.size()], after = cut[(i + 1) % cut.size()];
            if (cut[i] != after && !same_side(before, cut[i], after)) {
                ++i;
                continue;
            }
            cut.erase(cut.begin() + static_cast<std::ptrdiff_t>(i));
            changed = true;
        }
    }
    return cut;
}

double area(const Ring& ring) {
    std::int64_t twice = 0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const auto a = ring[i], b = ring[(i + 1) % ring.size()];
        twice += a.x * b.y - b.x * a.y;
    }
    return static_cast<double>(twice) / 2;
}

/// Splits long sides, so that a straight limb can bend.
Ring split(const Ring& ring, double longest) {
    Ring result;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const auto a = ring[i], b = ring[(i + 1) % ring.size()];
        const auto length = std::sqrt(static_cast<double>((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y)));
        const auto parts = std::max(1, static_cast<int>(std::ceil(length / longest)));
        for (int part = 0; part < parts; ++part) {
            const auto t = static_cast<double>(part) / parts;
            result.push_back({std::llround(mix(static_cast<double>(a.x), static_cast<double>(b.x), t)),
                              std::llround(mix(static_cast<double>(a.y), static_cast<double>(b.y), t))});
        }
    }
    return result;
}

/// Delaunay triangulation inside a square that surrounds the image. All decisions are exact.
class Triangulation {
  public:
    explicit Triangulation(Point limit) {
        constexpr auto margin = 64 * unit;
        points_ = {{-margin, -margin}, {limit.x + margin, -margin}, {limit.x + margin, limit.y + margin}, {-margin, limit.y + margin}};
        for (std::size_t i = 0; i < points_.size(); ++i) ids_.emplace(points_[i], i);
        add({0, 1, 2});
        add({0, 2, 3});
    }

    void insert(Point point) {
        if (!ids_.emplace(point, points_.size()).second) return;
        points_.push_back(point);
        const auto id = points_.size() - 1;
        std::map<std::pair<std::size_t, std::size_t>, int> rim;
        for (std::size_t i = 0; i < triangles_.size();) {
            if (!reaches(triangles_[i], point)) {
                ++i;
                continue;
            }
            const auto corners = triangles_[i].corners;
            for (std::size_t side = 0; side < 3; ++side) rim[{corners[side], corners[(side + 1) % 3]}] = 1;
            triangles_[i] = triangles_.back();
            triangles_.pop_back();
        }
        for (const auto& [side, one] : rim)
            if (!rim.contains({side.second, side.first})) add({side.first, side.second, id});
    }

    [[nodiscard]] std::set<std::pair<std::size_t, std::size_t>> sides() const {
        std::set<std::pair<std::size_t, std::size_t>> result;
        for (const auto& triangle : triangles_)
            for (std::size_t side = 0; side < 3; ++side)
                result.insert(std::minmax(triangle.corners[side], triangle.corners[(side + 1) % 3]));
        return result;
    }
    [[nodiscard]] std::size_t id(Point point) const { return ids_.at(point); }
    [[nodiscard]] Point point(std::size_t id) const { return points_[id]; }
    [[nodiscard]] std::vector<Corners> triangles() const {
        std::vector<Corners> result;
        for (const auto& triangle : triangles_) result.push_back(triangle.corners);
        return result;
    }

  private:
    struct Triangle {
        Corners corners;
        /// The box around the circle through the corners, slightly enlarged.
        double left, right, top, bottom;
    };

    void add(Corners corners) {
        const auto a = points_[corners[0]], b = points_[corners[1]], c = points_[corners[2]];
        const auto twice = static_cast<double>(cross(a, b, c));
        const auto bx = static_cast<double>(b.x - a.x), by = static_cast<double>(b.y - a.y);
        const auto cx = static_cast<double>(c.x - a.x), cy = static_cast<double>(c.y - a.y);
        const auto x = (cy * (bx * bx + by * by) - by * (cx * cx + cy * cy)) / (2 * twice);
        const auto y = (bx * (cx * cx + cy * cy) - cx * (bx * bx + by * by)) / (2 * twice);
        const auto radius = std::sqrt(x * x + y * y) * (1 + 1e-6) + 1;
        const auto middle_x = static_cast<double>(a.x) + x, middle_y = static_cast<double>(a.y) + y;
        triangles_.push_back({corners, middle_x - radius, middle_x + radius, middle_y - radius, middle_y + radius});
    }

    [[nodiscard]] bool reaches(const Triangle& triangle, Point point) const {
        const auto x = static_cast<double>(point.x), y = static_cast<double>(point.y);
        if (x < triangle.left || x > triangle.right || y < triangle.top || y > triangle.bottom) return false;
        const auto offset = [&](std::size_t corner) {
            const auto at = points_[triangle.corners[corner]];
            return Point{at.x - point.x, at.y - point.y};
        };
        const auto a = offset(0), b = offset(1), c = offset(2);
        const auto lift = [](Point p) { return p.x * p.x + p.y * p.y; };
        return lift(a) * (b.x * c.y - c.x * b.y) - lift(b) * (a.x * c.y - c.x * a.y) + lift(c) * (a.x * b.y - b.x * a.y) > 0;
    }

    std::vector<Point> points_;
    std::map<Point, std::size_t> ids_;
    std::vector<Triangle> triangles_;
};

/// Whether every corner of every visible cell lies in a triangle.
bool covers(const AlphaCells& cells, const Triangulation& mesh, const std::vector<Corners>& triangles) {
    const auto columns = static_cast<std::int64_t>(cells.columns), rows = static_cast<std::int64_t>(cells.rows);
    std::vector<std::uint8_t> covered(static_cast<std::size_t>((columns + 1) * (rows + 1)));
    for (const auto& corners : triangles) {
        const auto a = mesh.point(corners[0]), b = mesh.point(corners[1]), c = mesh.point(corners[2]);
        const auto [left, right] = std::minmax({a.x, b.x, c.x});
        const auto [top, bottom] = std::minmax({a.y, b.y, c.y});
        for (auto y = (top + unit - 1) / unit; y <= bottom / unit; ++y)
            for (auto x = (left + unit - 1) / unit; x <= right / unit; ++x) {
                const Point at{x * unit, y * unit};
                if (cross(a, b, at) >= 0 && cross(b, c, at) >= 0 && cross(c, a, at) >= 0)
                    covered[static_cast<std::size_t>(y * (columns + 1) + x)] = 1;
            }
    }
    for (std::int64_t y = 0; y < rows; ++y)
        for (std::int64_t x = 0; x < columns; ++x) {
            if (!cells.visible[static_cast<std::size_t>(y * columns + x)]) continue;
            const auto corner = static_cast<std::size_t>(y * (columns + 1) + x), below = corner + static_cast<std::size_t>(columns) + 1;
            if (!covered[corner] || !covered[corner + 1] || !covered[below] || !covered[below + 1]) return false;
        }
    return true;
}

std::optional<MeshGeometry> attempt(const AlphaCells& cells, double step, double tolerance, std::size_t limit_points) {
    const Point limit{static_cast<std::int64_t>(cells.columns) * unit, static_cast<std::int64_t>(cells.rows) * unit};
    // The line may leave the grown border by the tolerance and still clears the corner of a visible cell.
    const auto radius = tolerance + 1.5;
    const auto pad = static_cast<std::int64_t>(std::ceil(radius)) + 1;
    const auto filled = grow(cells, radius, pad);
    const auto spacing = step * 1.25 * static_cast<double>(unit);
    std::vector<Ring> rings;
    for (const auto& border : borders(filled, cells.columns + 2 * pad, cells.rows + 2 * pad, pad)) {
        auto ring = clip(simplify(border, tolerance), limit);
        if (ring.size() < 3) {
            if (area(border) > 0) return std::nullopt;
            continue;
        }
        // A gap that is much smaller than a step only adds points.
        if (area(border) < 0 && -area(ring) < spacing * spacing / 8) continue;
        rings.push_back(split(ring, spacing));
    }
    // Every speck of a noisy image would become a part of its own.
    std::size_t border_points = 0;
    for (const auto& ring : rings) border_points += ring.size();
    if (rings.empty() || border_points > limit_points) return std::nullopt;

    Triangulation mesh(limit);
    for (const auto& ring : rings)
        for (const auto point : ring) mesh.insert(point);
    // Rows are offset by half a step, which gives even triangles.
    const auto height = spacing * std::sqrt(0.75);
    const auto lines = static_cast<int>(static_cast<double>(limit.y) / height);
    for (int line = 0; line <= lines; ++line) {
        const auto y = (static_cast<double>(limit.y) - lines * height) / 2 + line * height;
        for (auto x = line % 2 ? spacing / 2 : spacing; x < static_cast<double>(limit.x); x += spacing) {
            const Point point{std::llround(x), std::llround(y)};
            if (!inside(rings, static_cast<double>(point.x), static_cast<double>(point.y))) continue;
            const auto clear = spacing * spacing * 0.3;
            if (std::ranges::any_of(rings, [&](const Ring& ring) {
                    for (std::size_t i = 0; i < ring.size(); ++i)
                        if (squared_distance(point, ring[i], ring[(i + 1) % ring.size()]) < clear) return true;
                    return false;
                })) continue;
            mesh.insert(point);
        }
    }
    // A side of the outline that the triangles do not use is halved until they do.
    bool complete = false;
    for (int round = 0; round < 12 && !complete; ++round) {
        complete = true;
        const auto used = mesh.sides();
        for (auto& ring : rings) {
            Ring finer;
            for (std::size_t i = 0; i < ring.size(); ++i) {
                const auto a = ring[i], b = ring[(i + 1) % ring.size()];
                finer.push_back(a);
                if (a == b || used.contains(std::minmax(mesh.id(a), mesh.id(b)))) continue;
                const Point middle{(a.x + b.x) / 2, (a.y + b.y) / 2};
                if (middle == a || middle == b) return std::nullopt;
                finer.push_back(middle);
                mesh.insert(middle);
                complete = false;
            }
            ring = std::move(finer);
        }
    }
    if (!complete) return std::nullopt;

    std::vector<Corners> kept;
    for (auto corners : mesh.triangles()) {
        const auto a = mesh.point(corners[0]), b = mesh.point(corners[1]), c = mesh.point(corners[2]);
        if (!inside(rings, static_cast<double>(a.x + b.x + c.x) / 3, static_cast<double>(a.y + b.y + c.y) / 3)) continue;
        // Start at the first point, so that the order does not depend on the way the triangles were found.
        std::ranges::rotate(corners, std::ranges::min_element(corners));
        kept.push_back(corners);
    }
    if (kept.empty() || !covers(cells, mesh, kept)) return std::nullopt;
    std::ranges::sort(kept);

    MeshGeometry result;
    std::map<std::size_t, MeshVertexId> vertices;
    for (const auto& corners : kept)
        for (const auto corner : corners) vertices.emplace(corner, MeshVertexId{});
    for (auto& [id, vertex] : vertices) {
        vertex = {1, result.vertices.size() + 1};
        const Vector2 uv{static_cast<double>(mesh.point(id).x) / static_cast<double>(limit.x),
                         static_cast<double>(mesh.point(id).y) / static_cast<double>(limit.y)};
        result.vertices.push_back({vertex, {uv.x, 1 - uv.y}, uv, {}});
    }
    // Image rows run down and mesh positions run up, which turns the order around.
    for (const auto& corners : kept)
        result.triangles.push_back({{1, result.triangles.size() + 1},
            {vertices.at(corners[0]), vertices.at(corners[2]), vertices.at(corners[1])}});
    return result;
}
} // namespace

std::optional<MeshGeometry> outline_mesh(const AlphaCells& cells, std::uint32_t detail) {
    if (!cells.columns || !cells.rows || !detail || cells.columns > outline_cells || cells.rows > outline_cells ||
        cells.visible.size() != std::size_t{cells.columns} * cells.rows) return std::nullopt;
    const auto step = static_cast<double>(std::max(cells.columns, cells.rows)) / detail;
    const auto steps = std::size_t{detail} + 1;
    const auto limit_points = std::min<std::size_t>(2 * steps * steps + 48, 4096);
    // A closer line helps where two borders run side by side.
    for (auto tolerance = std::max(0.5, step * 0.1);; tolerance /= 2) {
        if (auto mesh = attempt(cells, step, tolerance, limit_points)) return mesh;
        if (tolerance < 0.5) return std::nullopt;
    }
}

} // namespace foundation::detail
