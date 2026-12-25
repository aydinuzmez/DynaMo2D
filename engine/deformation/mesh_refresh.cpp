#include <foundation/deformation.hpp>

#include "orientation.hpp"

#include <algorithm>
#include <cmath>
#include <deque>
#include <limits>
#include <map>
#include <set>

namespace foundation {
namespace {

using Index = std::size_t;
using Side = std::pair<Index, Index>;

Side undirected(Index a, Index b) { return {std::min(a, b), std::max(a, b)}; }

std::unexpected<ProjectError> refused(const char* detail) {
    return std::unexpected(ProjectError{ProjectErrorCode::malformed, detail});
}

/// A triangulation of all points. Decisions about sides are exact, so every triangle stays counterclockwise.
class Surface {
  public:
    enum class Insertion { done, crosses, meets_point };

    /// The points are distinct and sorted by x, then y. At least three of them are not on one line.
    explicit Surface(std::span<const Vector2> points) : points_(points) {
        Index apex = 2;
        while (turn(0, 1, apex) == 0) ++apex;
        const bool left = turn(0, 1, apex) > 0;
        std::vector<Index> ahead(points.size()), behind(points.size());
        const auto join = [&](Index a, Index b) {
            ahead[a] = b;
            behind[b] = a;
        };
        for (Index i = 0; i + 1 < apex; ++i) {
            if (left) add(i, i + 1, apex);
            else add(i + 1, i, apex);
            if (left) join(i, i + 1);
            else join(i + 1, i);
        }
        if (left) {
            join(apex - 1, apex);
            join(apex, 0);
        } else {
            join(0, apex);
            join(apex, apex - 1);
        }
        for (Index point = apex + 1; point < points.size(); ++point) {
            auto first = point - 1, last = point - 1;
            while (turn(last, ahead[last], point) < 0) {
                add(ahead[last], last, point);
                last = ahead[last];
            }
            while (turn(behind[first], first, point) < 0) {
                add(first, behind[first], point);
                first = behind[first];
            }
            join(first, point);
            join(point, last);
        }
        improve();
    }

    /// Make the line between two points a side of the triangles that `improve` keeps.
    Insertion insert(Index a, Index b) {
        if (!apex_.contains({a, b}) && !apex_.contains({b, a})) {
            std::deque<Side> crossed;
            Side gate;
            for (auto at = apex_.lower_bound({a, 0}); at != apex_.end() && at->first.first == a; ++at) {
                const auto right = at->first.second, left = at->second;
                for (const auto corner : {right, left})
                    if (turn(a, b, corner) == 0 && toward(a, b, corner)) return Insertion::meets_point;
                if (turn(a, b, right) < 0 && turn(a, b, left) > 0) {
                    gate = {right, left};
                    crossed.push_back(gate);
                }
            }
            while (!crossed.empty()) {
                if (fixed_.contains(undirected(gate.first, gate.second))) return Insertion::crosses;
                const auto next = apex_.at({gate.second, gate.first});
                if (next == b) break;
                const auto side = turn(a, b, next);
                if (side == 0) return Insertion::meets_point;
                if (side > 0) gate.second = next;
                else gate.first = next;
                crossed.push_back(gate);
            }
            while (!crossed.empty()) {
                const auto [u, v] = crossed.front();
                crossed.pop_front();
                if (!convex(u, v)) {
                    crossed.emplace_back(u, v);
                    continue;
                }
                const auto c = apex_.at({u, v}), d = apex_.at({v, u});
                flip(u, v);
                if (c != a && c != b && d != a && d != b && turn(a, b, c) != turn(a, b, d)) crossed.emplace_back(c, d);
            }
        }
        fixed_.insert(undirected(a, b));
        return Insertion::done;
    }

    /// Flip free sides until the angles are as even as possible.
    void improve() {
        std::vector<Side> open;
        for (const auto& [side, corner] : apex_)
            if (side.first < side.second) open.push_back(side);
        while (!open.empty()) {
            const auto [u, v] = open.back();
            open.pop_back();
            if (!free(u, v) || roundness(u, v) <= 0 || !convex(u, v)) continue;
            const auto c = apex_.at({u, v}), d = apex_.at({v, u});
            flip(u, v);
            open.insert(open.end(), {{u, c}, {c, v}, {v, d}, {d, u}});
        }
    }

    /// Where two diagonals are equally good, take the one that was there before.
    void prefer(const std::set<Side>& wanted) {
        std::vector<Side> sides;
        for (const auto& [side, corner] : apex_)
            if (side.first < side.second) sides.push_back(side);
        for (const auto& [u, v] : sides) {
            if (!free(u, v) || wanted.contains({u, v}) || roundness(u, v) != 0 || !convex(u, v)) continue;
            if (wanted.contains(undirected(apex_.at({u, v}), apex_.at({v, u})))) flip(u, v);
        }
    }

    /// The directed sides, each with the third corner of the triangle on its left.
    [[nodiscard]] const std::map<Side, Index>& sides() const { return apex_; }

  private:
    [[nodiscard]] int turn(Index a, Index b, Index c) const {
        return detail::orientation(points_[a], points_[b], points_[c]);
    }
    /// For a corner on the line through a and b.
    [[nodiscard]] bool toward(Index a, Index b, Index corner) const {
        // The points are sorted along every line.
        return (b > a) == (corner > a);
    }
    [[nodiscard]] bool free(Index u, Index v) const {
        return apex_.contains({u, v}) && apex_.contains({v, u}) && !fixed_.contains(undirected(u, v));
    }
    [[nodiscard]] bool convex(Index u, Index v) const {
        const auto c = apex_.at({u, v}), d = apex_.at({v, u});
        return turn(c, d, u) * turn(c, d, v) < 0;
    }
    /// Positive when the other diagonal is clearly better, and zero when both are equally good.
    [[nodiscard]] int roundness(Index u, Index v) const {
        const auto origin = points_[apex_.at({v, u})];
        const auto a = points_[u] - origin, b = points_[v] - origin, c = points_[apex_.at({u, v})] - origin;
        const auto lift = [](Vector2 p) { return p.x * p.x + p.y * p.y; };
        const auto one = lift(a) * (b.x * c.y - c.x * b.y), two = lift(b) * (a.x * c.y - c.x * a.y),
                   three = lift(c) * (a.x * b.y - b.x * a.y);
        const auto size = lift(a) * (std::abs(b.x * c.y) + std::abs(c.x * b.y)) +
            lift(b) * (std::abs(a.x * c.y) + std::abs(c.x * a.y)) + lift(c) * (std::abs(a.x * b.y) + std::abs(b.x * a.y));
        const auto inside = one - two + three;
        // The margin is far above the rounding error. Every flip is a real improvement, so the loop ends.
        if (inside > size * 1e-11) return 1;
        return inside < -size * 1e-11 ? -1 : 0;
    }
    void add(Index a, Index b, Index c) {
        apex_[{a, b}] = c;
        apex_[{b, c}] = a;
        apex_[{c, a}] = b;
    }
    void flip(Index u, Index v) {
        const auto c = apex_.at({u, v}), d = apex_.at({v, u});
        apex_.erase({u, v});
        apex_.erase({v, u});
        add(u, d, c);
        add(d, v, c);
    }

    std::span<const Vector2> points_;
    std::map<Side, Index> apex_;
    std::set<Side> fixed_;
};

} // namespace

namespace {
struct ClosestFace {
    std::array<const MeshVertex*, 3> corner{};
    /// From an offset to the first corner to the shares of the other two.
    Matrix2 inverse;
    std::array<double, 3> shares{};
};

/// The triangle at the position, or the closest one. The shares belong to the closest place of that triangle.
std::optional<ClosestFace> closest_face(
    std::span<const MeshVertex> vertices, std::span<const MeshTriangle> triangles, Vector2 position) {
    std::map<MeshVertexId, const MeshVertex*> rows;
    for (const auto& vertex : vertices) rows.emplace(vertex.id, &vertex);
    std::optional<ClosestFace> result;
    double nearest = std::numeric_limits<double>::infinity();
    for (const auto& triangle : triangles) {
        ClosestFace face;
        for (std::size_t i = 0; i < 3; ++i) {
            const auto found = rows.find(triangle.vertices[i]);
            if (found == rows.end()) return {};
            face.corner[i] = found->second;
        }
        const auto one = face.corner[1]->position - face.corner[0]->position;
        const auto two = face.corner[2]->position - face.corner[0]->position;
        const auto inverse = Matrix2{one.x, two.x, one.y, two.y}.inverse();
        if (!inverse) continue;
        face.inverse = *inverse;
        const auto place = *inverse * (position - face.corner[0]->position);
        face.shares = {1 - place.x - place.y, place.x, place.y};
        double distance = 0;
        if (std::ranges::any_of(face.shares, [](double share) { return share < 0; })) {
            distance = std::numeric_limits<double>::infinity();
            for (std::size_t i = 0; i < 3; ++i) {
                const auto next = (i + 1) % 3;
                const auto from = face.corner[i]->position, way = face.corner[next]->position - from, offset = position - from;
                const auto along = std::clamp((offset.x * way.x + offset.y * way.y) / (way.x * way.x + way.y * way.y), 0.0, 1.0);
                const auto away = offset - way * along;
                const auto squared = away.x * away.x + away.y * away.y;
                if (!(squared < distance)) continue;
                distance = squared;
                face.shares = {};
                face.shares[i] = 1 - along;
                face.shares[next] = along;
            }
        }
        if (!(distance < nearest)) continue;
        nearest = distance;
        result = face;
        if (distance == 0) break;
    }
    return result;
}
} // namespace

std::optional<Transform2D> mesh_uv_map(
    std::span<const MeshVertex> vertices, std::span<const MeshTriangle> triangles, Vector2 position) {
    const auto face = closest_face(vertices, triangles, position);
    if (!face) return {};
    const auto& [corner, inverse, shares] = *face;
    const auto u = corner[1]->uv - corner[0]->uv, v = corner[2]->uv - corner[0]->uv;
    const auto linear = Matrix2{u.x, v.x, u.y, v.y} * inverse;
    return Transform2D{linear, corner[0]->uv - linear * corner[0]->position};
}

std::optional<MeshShares> mesh_shares(
    std::span<const MeshVertex> vertices, std::span<const MeshTriangle> triangles, Vector2 position) {
    const auto face = closest_face(vertices, triangles, position);
    if (!face) return {};
    MeshShares result;
    for (std::size_t i = 0; i < 3; ++i) result[i] = {face->corner[i]->id, face->shares[i]};
    return result;
}

std::vector<Vector2> mesh_fill_points(
    std::span<const MeshVertex> vertices, std::span<const MeshTriangle> triangles, std::uint32_t detail,
    std::span<const std::array<MeshVertexId, 2>> edges) {
    std::map<MeshVertexId, Vector2> places;
    for (const auto& vertex : vertices) places.emplace(vertex.id, vertex.position);
    std::map<std::pair<MeshVertexId, MeshVertexId>, int> uses;
    BoundingBox2D box;
    for (const auto& triangle : triangles)
        for (std::size_t i = 0; i < 3; ++i) {
            const auto a = triangle.vertices[i], b = triangle.vertices[(i + 1) % 3];
            if (!places.contains(a)) return {};
            box.expand(places.at(a));
            ++uses[std::minmax(a, b)];
        }
    if (uses.empty() || !detail) return {};
    const auto size = box.maximum - box.minimum;
    const auto step = std::max(size.x, size.y) / detail;
    if (!(step > 0) || !std::isfinite(step)) return {};
    // Rows are half a step apart from their neighbors, which gives even triangles.
    const auto row_step = step * 0.8660254037844386;
    const auto fits = [](double length, double part) { return std::max(1.0, std::floor(length / part + 1e-9)); };
    const auto rows = fits(size.y, row_step), columns = fits(size.x, step);
    const auto squared = [](Vector2 way) { return way.x * way.x + way.y * way.y; };
    const auto inside = [&](Vector2 point) {
        return std::ranges::any_of(triangles, [&](const MeshTriangle& triangle) {
            const auto a = places.at(triangle.vertices[0]), b = places.at(triangle.vertices[1]), c = places.at(triangle.vertices[2]);
            const auto turn = detail::orientation(a, b, c);
            return turn != 0 && detail::orientation(a, b, point) * turn >= 0 && detail::orientation(b, c, point) * turn >= 0 &&
                detail::orientation(c, a, point) * turn >= 0;
        });
    };
    std::vector<Vector2> result;
    const auto near_point = [&](Vector2 point) {
        const auto close = [&](Vector2 other) { return squared(other - point) < 0.36 * step * step; };
        return std::ranges::any_of(vertices, close, &MeshVertex::position) || std::ranges::any_of(result, close);
    };
    for (const auto& [a, b] : edges) {
        const auto use = uses.find(std::minmax(a, b));
        if (use == uses.end() || use->second != 2) continue;
        const auto from = places.at(a), way = places.at(b) - from;
        const auto parts = std::round(std::sqrt(squared(way)) / step);
        for (double part = 1; part < parts; ++part)
            if (const auto point = from + way * (part / parts); !near_point(point)) result.push_back(point);
    }
    // The points keep away from an own edge as from the outline.
    for (const auto& [a, b] : edges)
        if (const auto use = uses.find(std::minmax(a, b)); use != uses.end()) use->second = 1;
    for (double row = 0; row < rows; ++row)
        for (double column = 0; column < columns; ++column) {
            const auto shift = rows > 1 ? (std::fmod(row, 2) == 0 ? -0.25 : 0.25) : 0;
            const Vector2 point{box.minimum.x + size.x / 2 + (column - (columns - 1) / 2 + shift) * step,
                                box.minimum.y + size.y / 2 + (row - (rows - 1) / 2) * row_step};
            const auto free = !near_point(point) && std::ranges::none_of(uses, [&](const auto& use) {
                if (use.second != 1) return false;
                const auto from = places.at(use.first.first), way = places.at(use.first.second) - from, offset = point - from;
                const auto along = std::clamp((offset.x * way.x + offset.y * way.y) / squared(way), 0.0, 1.0);
                return squared(offset - way * along) < 0.16 * step * step;
            });
            if (free && inside(point)) result.push_back(point);
        }
    return result;
}

std::vector<std::array<MeshVertexId, 2>> split_mesh_edges(
    std::span<const MeshVertex> vertices, std::span<const std::array<MeshVertexId, 2>> edges) {
    std::vector<std::array<MeshVertexId, 2>> result;
    for (const auto& edge : edges) {
        const auto from = std::ranges::find(vertices, edge[0], &MeshVertex::id), to = std::ranges::find(vertices, edge[1], &MeshVertex::id);
        std::vector<std::pair<double, MeshVertexId>> chain{{0, edge[0]}, {1, edge[1]}};
        if (from != vertices.end() && to != vertices.end()) {
            const auto way = to->position - from->position;
            const auto whole = way.x * way.x + way.y * way.y;
            for (const auto& vertex : vertices) {
                const auto offset = vertex.position - from->position;
                const auto along = (offset.x * way.x + offset.y * way.y) / whole;
                // Rounding alone may leave a point beside the edge.
                if (along > 1e-9 && along < 1 - 1e-9 && std::abs(offset.x * way.y - offset.y * way.x) <= whole * 1e-9)
                    chain.emplace_back(along, vertex.id);
            }
        }
        std::ranges::sort(chain);
        for (std::size_t i = 1; i < chain.size(); ++i) {
            const auto [first, second] = std::minmax(chain[i - 1].second, chain[i].second);
            result.push_back({first, second});
        }
    }
    std::ranges::sort(result);
    const auto [first, last] = std::ranges::unique(result);
    result.erase(first, last);
    return result;
}

std::vector<std::array<MeshVertexId, 2>> inner_mesh_edges(
    std::span<const std::array<MeshVertexId, 3>> triangles, std::span<const std::array<MeshVertexId, 2>> edges) {
    std::vector<std::array<MeshVertexId, 2>> result(edges.begin(), edges.end());
    if (result.empty()) return result;
    std::map<std::pair<MeshVertexId, MeshVertexId>, int> uses;
    for (const auto& face : triangles)
        for (std::size_t i = 0; i < 3; ++i) ++uses[std::minmax(face[i], face[(i + 1) % 3])];
    for (auto& edge : result) std::ranges::sort(edge);
    std::ranges::sort(result);
    const auto [first, last] = std::ranges::unique(result);
    result.erase(first, last);
    std::erase_if(result, [&](const auto& edge) {
        const auto found = uses.find({edge[0], edge[1]});
        return found == uses.end() || found->second != 2;
    });
    return result;
}

std::vector<std::array<MeshVertexId, 3>> fit_mesh_edges(std::span<const MeshVertex> vertices,
    std::vector<std::array<MeshVertexId, 3>> triangles, std::span<const std::array<MeshVertexId, 2>> fixed,
    std::span<const std::array<MeshVertexId, 2>> edges) {
    auto kept = inner_mesh_edges(triangles, fixed);
    for (const auto& edge : edges) {
        const std::array<std::array<MeshVertexId, 2>, 1> one{edge};
        if (inner_mesh_edges(triangles, one).empty()) {
            std::vector<MeshTriangle> faces;
            for (const auto& corners : triangles) faces.push_back({{1, faces.size() + 1}, corners});
            auto tried = kept;
            tried.push_back(edge);
            auto changed = refresh_mesh_triangles(vertices, faces, vertices, tried);
            if (!changed || inner_mesh_edges(*changed, one).empty()) continue;
            triangles = std::move(*changed);
        }
        kept.push_back(edge);
    }
    return triangles;
}

ProjectResult<std::vector<std::array<MeshVertexId, 3>>> refresh_mesh_triangles(
    std::span<const MeshVertex> before, std::span<const MeshTriangle> triangles, std::span<const MeshVertex> vertices,
    std::span<const std::array<MeshVertexId, 2>> edges) {
    std::map<MeshVertexId, Vector2> old;
    for (const auto& vertex : before) old.emplace(vertex.id, vertex.position);
    std::set<MeshVertexId> used;
    std::set<std::pair<MeshVertexId, MeshVertexId>> directed;
    bool clockwise = false;
    for (const auto& triangle : triangles) {
        auto [a, b, c] = triangle.vertices;
        if (!old.contains(a) || !old.contains(b) || !old.contains(c)) return refused("A triangle uses an unknown point");
        const bool turned = detail::orientation(old.at(a), old.at(b), old.at(c)) < 0;
        if (&triangle == &triangles.front()) clockwise = turned;
        if (turned) std::swap(b, c);
        used.insert({a, b, c});
        directed.insert({{a, b}, {b, c}, {c, a}});
    }
    std::map<MeshVertexId, MeshVertexId> following;
    for (const auto& [from, to] : directed)
        if (!directed.contains({to, from}) && !following.emplace(from, to).second)
            return refused("The outline of this mesh touches itself at a point");

    std::vector<MeshVertex> kept;
    for (const auto& vertex : vertices) {
        if (old.contains(vertex.id) && !used.contains(vertex.id)) continue;
        if (!std::isfinite(vertex.position.x) || !std::isfinite(vertex.position.y))
            return refused("A point has no valid position");
        kept.push_back(vertex);
    }
    const auto place = [](const MeshVertex& vertex) { return std::pair{vertex.position.x, vertex.position.y}; };
    std::ranges::sort(kept, {}, place);
    if (std::ranges::adjacent_find(kept, {}, place) != kept.end()) return refused("Two points are at the same place");
    std::map<MeshVertexId, Index> index;
    std::vector<Vector2> points;
    for (const auto& vertex : kept) {
        index.emplace(vertex.id, points.size());
        points.push_back(vertex.position);
    }

    std::vector<Side> outline;
    while (!following.empty()) {
        std::vector<MeshVertexId> ring;
        for (auto at = following.begin(); at != following.end(); at = following.find(at->second)) {
            ring.push_back(at->first);
            if (!following.contains(at->second) || at->second == ring.front()) break;
        }
        double area = 0;
        const auto origin = old.at(ring.front());
        for (Index i = 0; i < ring.size(); ++i) {
            const auto a = old.at(ring[i]) - origin, b = old.at(ring[(i + 1) % ring.size()]) - origin;
            area += a.x * b.y - a.y * b.x;
        }
        for (const auto id : ring) following.erase(id);
        std::erase_if(ring, [&](MeshVertexId id) { return !index.contains(id); });
        // The rest of a removed hole becomes ordinary points. A part goes away with all its points.
        if (ring.size() < 3 && (area < 0 || ring.empty())) continue;
        if (ring.size() < 3) return refused("An outline needs at least three points");
        for (Index i = 0; i < ring.size(); ++i)
            outline.emplace_back(index.at(ring[i]), index.at(ring[(i + 1) % ring.size()]));
    }
    if (outline.empty()) return refused("An outline needs at least three points");
    if (std::ranges::all_of(points, [&](Vector2 point) { return detail::orientation(points[0], points[1], point) == 0; }))
        return refused("The points of the mesh are on one line");

    Surface surface(points);
    std::set<Side> rim;
    for (const auto& [a, b] : outline) {
        const auto inserted = surface.insert(a, b);
        if (inserted == Surface::Insertion::crosses) return refused("The outline would cross itself");
        if (inserted == Surface::Insertion::meets_point) return refused("A point would lie on the outline");
        rim.insert(undirected(a, b));
    }
    std::vector<Side> lines;
    for (const auto& [first, second] : edges) {
        const auto a = index.find(first), b = index.find(second);
        if (a == index.end() || b == index.end() || a == b) return refused("An edge needs two points of the mesh");
        const auto inserted = surface.insert(a->second, b->second);
        if (inserted == Surface::Insertion::crosses) return refused("An edge would cross another edge or the outline");
        if (inserted == Surface::Insertion::meets_point) return refused("An edge would pass through a point");
        lines.push_back(undirected(a->second, b->second));
    }
    surface.improve();
    std::set<Side> former;
    for (const auto& [from, to] : directed)
        if (const auto a = index.find(from), b = index.find(to); a != index.end() && b != index.end())
            former.insert(undirected(a->second, b->second));
    surface.prefer(former);

    // Walk in from the open sides. Crossing the outline changes between outside and inside.
    const auto& sides = surface.sides();
    std::map<Side, bool> filled;
    std::vector<std::pair<Side, bool>> open;
    for (const auto& [side, corner] : sides)
        if (!sides.contains({side.second, side.first})) open.emplace_back(side, rim.contains(undirected(side.first, side.second)));
    while (!open.empty()) {
        const auto [side, inside] = open.back();
        open.pop_back();
        if (filled.contains(side)) continue;
        const auto [a, b] = side;
        const auto c = sides.at(side);
        for (const auto& [from, to] : {side, Side{b, c}, Side{c, a}}) {
            filled.emplace(Side{from, to}, inside);
            if (sides.contains({to, from})) open.emplace_back(Side{to, from}, inside != rim.contains(undirected(from, to)));
        }
    }
    const auto is_filled = [&](Index a, Index b) {
        const auto found = filled.find({a, b});
        return found != filled.end() && found->second;
    };
    for (const auto& [a, b] : outline)
        if (!is_filled(a, b) || is_filled(b, a)) return refused("The outline would turn inside out");
    for (const auto& [a, b] : lines)
        if (!rim.contains({a, b}) && !is_filled(a, b)) return refused("An edge would lie outside the outline");

    std::vector<std::array<MeshVertexId, 3>> result;
    std::vector<bool> covered(points.size());
    for (const auto& [side, c] : sides) {
        const auto [a, b] = side;
        if (a > b || a > c || !is_filled(a, b)) continue;
        for (const auto corner : {a, b, c}) covered[corner] = true;
        const auto one = points[b] - points[a], two = points[c] - points[a];
        if (one.x * two.y - one.y * two.x == 0) return refused("Three points are too close to one line");
        if (clockwise) result.push_back({kept[a].id, kept[c].id, kept[b].id});
        else result.push_back({kept[a].id, kept[b].id, kept[c].id});
    }
    if (std::ranges::find(covered, false) != covered.end()) return refused("A point would lie outside the outline");
    return result;
}

namespace {
// Outline points sit on a grid of 2^-26 of the picture, far below a pixel. The products of their distances then fit a
// double, so that the crossing check and the triangles agree on points along a straight side.
std::vector<Vector2> on_outline_grid(std::span<const Vector2> outline) {
    constexpr double steps = 67108864;
    std::vector<Vector2> result(outline.begin(), outline.end());
    for (auto& point : result) point = {std::round(point.x * steps) / steps, std::round(point.y * steps) / steps};
    return result;
}
} // namespace

std::vector<std::size_t> crossing_outline_lines(std::span<const Vector2> drawn, bool closed) {
    const auto outline = on_outline_grid(drawn);
    const auto count = outline.size();
    if (count < 2) return {};
    const auto lines = closed && count > 2 ? count : count - 1;
    const auto sign = [](int value) { return (value > 0) - (value < 0); };
    // Whether a point on the line through a and b lies between them.
    const auto between = [](Vector2 a, Vector2 b, Vector2 p) {
        return p.x >= std::min(a.x, b.x) && p.x <= std::max(a.x, b.x) && p.y >= std::min(a.y, b.y) && p.y <= std::max(a.y, b.y);
    };
    std::set<std::size_t> result;
    for (std::size_t i = 0; i < lines; ++i)
        for (std::size_t j = i + 1; j < lines; ++j) {
            const auto a = outline[i], b = outline[(i + 1) % count], c = outline[j], d = outline[(j + 1) % count];
            bool meets = false;
            if (j == i + 1 || (j + 1) % count == i) {
                const auto shared = j == i + 1 ? b : a, first = j == i + 1 ? a : b, second = j == i + 1 ? d : c;
                const auto one = first - shared, two = second - shared;
                meets = detail::orientation(first, shared, second) == 0 && one.x * two.x + one.y * two.y >= 0;
            } else {
                const auto one = sign(detail::orientation(a, b, c)), two = sign(detail::orientation(a, b, d)),
                           three = sign(detail::orientation(c, d, a)), four = sign(detail::orientation(c, d, b));
                meets = (one * two < 0 && three * four < 0) || (!one && between(a, b, c)) || (!two && between(a, b, d)) ||
                    (!three && between(c, d, a)) || (!four && between(c, d, b));
            }
            if (meets) result.insert({i, j});
        }
    return {result.begin(), result.end()};
}

ProjectResult<MeshGeometry> mesh_from_outline(std::span<const Vector2> drawn, Vector2 size) {
    const auto outline = on_outline_grid(drawn);
    if (outline.size() < 3 || outline.size() > 256) return refused("An outline needs 3 to 256 points");
    if (!std::isfinite(size.x) || !std::isfinite(size.y) || size.x <= 0 || size.y <= 0) return refused("The picture has no size");
    for (const auto point : outline)
        if (!std::isfinite(point.x) || !std::isfinite(point.y)) return refused("A point has no valid position");
    if (!crossing_outline_lines(outline, true).empty()) return refused("The outline crosses itself");
    // A factor that is a power of two rounds nothing, so points on one line stay on it.
    const auto wider = std::exp2(std::clamp(std::round(std::log2(size.x / size.y)), -32.0, 32.0));
    MeshGeometry result;
    std::vector<MeshVertex> scaled;
    std::vector<MeshVertexId> ring;
    for (const auto point : outline) {
        const MeshVertexId id{1, ring.size() + 1};
        ring.push_back(id);
        result.vertices.push_back({id, point, {point.x, 1 - point.y}, {}});
        scaled.push_back({id, {point.x * wider, point.y}, {}, {}});
    }
    double area = 0;
    for (std::size_t i = 0; i < scaled.size(); ++i) {
        const auto a = scaled[i].position, b = scaled[(i + 1) % scaled.size()].position;
        area += a.x * b.y - a.y * b.x;
    }
    // The triangles run counterclockwise for both directions of the outline.
    if (area < 0) std::ranges::reverse(ring);
    const auto simple = triangulate_mesh_boundary(scaled, ring);
    if (!simple) return std::unexpected(simple.error());
    std::vector<MeshTriangle> faces;
    for (const auto& corners : *simple) faces.push_back({{1, faces.size() + 1}, corners});
    const auto even = refresh_mesh_triangles(scaled, faces, scaled);
    if (!even) return std::unexpected(even.error());
    for (const auto& corners : *even) result.triangles.push_back({{1, result.triangles.size() + 1}, corners});
    return result;
}

} // namespace foundation
