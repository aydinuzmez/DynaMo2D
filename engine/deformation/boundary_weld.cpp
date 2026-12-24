#include <foundation/deformation.hpp>

#include "orientation.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <set>

namespace foundation {
namespace {

using Edge = std::pair<MeshVertexId, MeshVertexId>;

Edge edge_key(MeshVertexId from, MeshVertexId to) {
    return {std::min(from, to), std::max(from, to)};
}

// An interior edge has zero net direction after compile_mesh validates incidences.
auto boundary_directions(const MeshDefinition& mesh) {
    std::map<Edge, int> directions;
    for (const auto& face : mesh.triangles)
        for (std::size_t i = 0; i < 3; ++i) {
            const auto from = face.vertices[i], to = face.vertices[(i + 1) % 3];
            directions[edge_key(from, to)] += from < to ? 1 : -1;
        }
    return directions;
}

// The link of a surface vertex must be one path or one cycle. Edge incidence alone
// also permits several disjoint fans sharing a single vertex.
bool manifold_fans(const MeshDefinition& mesh) {
    using Link = std::map<MeshVertexId, std::vector<MeshVertexId>>;
    std::map<MeshVertexId, Link> links;
    for (const auto& face : mesh.triangles)
        for (std::size_t i = 0; i < 3; ++i) {
            auto& link = links[face.vertices[i]];
            const auto a = face.vertices[(i + 1) % 3], b = face.vertices[(i + 2) % 3];
            link[a].push_back(b);
            link[b].push_back(a);
        }
    for (const auto& [vertex, link] : links) {
        static_cast<void>(vertex);
        const auto ends = std::ranges::count_if(link, [](const auto& entry) { return entry.second.size() == 1; });
        if ((ends != 0 && ends != 2) ||
            std::ranges::any_of(link, [](const auto& entry) { return entry.second.size() > 2; })) return false;
        std::set<MeshVertexId> visited;
        std::vector<MeshVertexId> pending{link.begin()->first};
        while (!pending.empty()) {
            const auto id = pending.back();
            pending.pop_back();
            if (visited.insert(id).second) {
                const auto& adjacent = link.at(id);
                pending.insert(pending.end(), adjacent.begin(), adjacent.end());
            }
        }
        if (visited.size() != link.size()) return false;
    }
    return true;
}

int exact_orientation(Vector2 a, Vector2 b, Vector2 c) {
    static_assert(std::numeric_limits<double>::is_iec559 && std::numeric_limits<double>::digits == 53);
    // Expand the determinant into six products. Each finite binary64 coordinate
    // is an integer times 2^-1074. Products have magnitude below 2^2048,
    // so 132 limbs hold their sums in units of 2^-2148, including carry.
    using Magnitude = std::array<std::uint32_t, 132>;
    Magnitude positive{}, negative{};
    const auto add_product = [&](double x, double y, bool subtract) {
        if (x == 0 || y == 0) return;
        const auto xb = std::bit_cast<std::uint64_t>(x), yb = std::bit_cast<std::uint64_t>(y);
        const auto exponent = [](std::uint64_t bits) {
            return std::max<std::uint64_t>((bits >> 52) & 0x7ff, 1) - 1;
        };
        const auto significand = [](std::uint64_t bits) {
            const auto hidden = ((bits >> 52) & 0x7ff) != 0 ? std::uint64_t{1} << 52 : 0;
            return hidden | (bits & ((std::uint64_t{1} << 52) - 1));
        };
        auto& sum = (std::signbit(x) ^ std::signbit(y) ^ subtract) ? negative : positive;
        const auto shift = exponent(xb) + exponent(yb);
        const auto xm = significand(xb), ym = significand(yb);
        const auto add_word = [&](std::uint32_t word, std::size_t index) {
            auto carry = static_cast<std::uint64_t>(word) << (shift % 32);
            while (carry != 0) {
                carry += sum[index];
                sum[index++] = static_cast<std::uint32_t>(carry);
                carry >>= 32;
            }
        };
        for (std::size_t i = 0; i < 2; ++i)
            for (std::size_t j = 0; j < 2; ++j) {
                const auto product = std::uint64_t{static_cast<std::uint32_t>(xm >> (32 * i))} *
                    static_cast<std::uint32_t>(ym >> (32 * j));
                const auto index = shift / 32 + i + j;
                add_word(static_cast<std::uint32_t>(product), index);
                add_word(static_cast<std::uint32_t>(product >> 32), index + 1);
            }
    };
    add_product(a.x, b.y, false);
    add_product(b.x, c.y, false);
    add_product(c.x, a.y, false);
    add_product(a.y, b.x, true);
    add_product(b.y, c.x, true);
    add_product(c.y, a.x, true);
    const auto order = std::lexicographical_compare_three_way(positive.rbegin(), positive.rend(),
                                                             negative.rbegin(), negative.rend());
    return (order > 0) - (order < 0);
}

} // namespace

int detail::orientation(Vector2 a, Vector2 b, Vector2 p) {
    if (p == a || p == b) return 0;
    const auto x = b.x - a.x, y = b.y - a.y;
    const auto u = p.x - a.x, v = p.y - a.y;
    const auto left = x * v, right = y * u;
    const auto area = left - right;
    const auto bound = 8 * std::numeric_limits<double>::epsilon() * (std::abs(left) + std::abs(right));
    const auto regular = [](double value) { return value == 0 || std::isnormal(value); };
    const auto safe_product = [](double product, double first, double second) {
        return std::isnormal(product) || first == 0 || second == 0;
    };
    if (regular(x) && regular(y) && regular(u) && regular(v) &&
        safe_product(left, x, v) && safe_product(right, y, u) &&
        std::isnormal(bound) && std::isnormal(area) && std::abs(area) > bound)
        return area > 0 ? 1 : -1;
    return exact_orientation(a, b, p);
}

namespace {

using detail::orientation;

struct Triangle {
    std::array<Vector2, 3> points;
    BoundingBox2D box;
    int winding;
};

bool separates(const Triangle& face, const Triangle& other) {
    for (std::size_t i = 0; i < 3; ++i)
        if (std::ranges::all_of(other.points, [&](Vector2 point) {
                return orientation(face.points[i], face.points[(i + 1) % 3], point) * face.winding <= 0;
            })) return true;
    return false;
}

// The general mesh compiler tolerates roundoff at contacts. A weld must certify
// separation of every potentially intersecting pair, including very small overlaps.
bool disjoint_interiors(const MeshDefinition& mesh, const std::map<MeshVertexId, const MeshVertex*>& vertices) {
    std::vector<Triangle> faces;
    faces.reserve(mesh.triangles.size());
    for (const auto& face : mesh.triangles) {
        Triangle triangle{};
        for (std::size_t i = 0; i < 3; ++i) {
            triangle.points[i] = vertices.at(face.vertices[i])->position;
            triangle.box.expand(triangle.points[i]);
        }
        const auto& [a, b, c] = triangle.points;
        triangle.winding = orientation(a, b, c);
        if (triangle.winding == 0) return false;
        faces.push_back(triangle);
    }
    std::ranges::sort(faces, {}, [](const Triangle& face) { return face.box.minimum.x; });
    for (auto first = faces.begin(); first != faces.end(); ++first)
        for (auto next = first + 1; next != faces.end() && next->box.minimum.x < first->box.maximum.x; ++next) {
            if (next->box.minimum.y >= first->box.maximum.y || next->box.maximum.y <= first->box.minimum.y) continue;
            if (!separates(*first, *next) && !separates(*next, *first)) return false;
        }
    return true;
}

std::unexpected<ProjectError> invalid_weld(const char* detail) {
    return std::unexpected(ProjectError{ProjectErrorCode::malformed, detail});
}

} // namespace

ProjectResult<MeshDefinition> weld_mesh_boundary(ObjectId id, const MeshDefinition& mesh,
                                                  std::span<const MeshWeldPair> pairs) {
    if (pairs.size() < 2) return invalid_weld("Boundary welding requires at least two ordered pairs");
    const auto compile = [id](const MeshDefinition& value) {
        return compile_mesh({id, value.topology_revision, value.vertices, value.triangles}, value.mesh_to_bind, value.bones);
    };
    if (const auto valid = compile(mesh); !valid) return std::unexpected(valid.error());
    if (!manifold_fans(mesh)) return invalid_weld("The source mesh contains a non-manifold vertex fan");

    std::map<MeshVertexId, const MeshVertex*> vertices;
    std::map<std::pair<double, double>, std::size_t> coincidences;
    for (const auto& vertex : mesh.vertices) {
        vertices.emplace(vertex.id, &vertex);
        ++coincidences[{vertex.position.x, vertex.position.y}];
    }
    std::set<MeshVertexId> paired;
    std::map<MeshVertexId, MeshVertexId> replacements;
    for (const auto& [survivor, retired] : pairs) {
        if (!vertices.contains(survivor) || !vertices.contains(retired) ||
            !paired.insert(survivor).second || !paired.insert(retired).second)
            return invalid_weld("Weld pairs require distinct existing vertices on both chains");
        const auto& a = *vertices.at(survivor);
        const auto& b = *vertices.at(retired);
        if (a.position != b.position || a.uv != b.uv ||
            !std::ranges::is_permutation(a.influences, b.influences))
            return invalid_weld("Weld pairs must have exactly matching positions, UVs and weight entries");
        if (coincidences.at({a.position.x, a.position.y}) != 2)
            return invalid_weld("A weld pair has ambiguous coincident vertices");
        replacements.emplace(retired, survivor);
    }

    const auto boundary = boundary_directions(mesh);
    const auto traversal = [&](MeshVertexId from, MeshVertexId to) {
        const auto incidence = boundary.find(edge_key(from, to));
        return incidence == boundary.end() ? 0 : incidence->second * (from < to ? 1 : -1);
    };
    const auto direction = traversal(pairs[0].survivor, pairs[1].survivor);
    std::set<Edge> seam;
    for (std::size_t i = 1; i < pairs.size(); ++i) {
        const auto& from = pairs[i - 1];
        const auto& to = pairs[i];
        if (!direction || traversal(from.survivor, to.survivor) != direction ||
            traversal(from.retired, to.retired) != -direction)
            return invalid_weld("Both weld chains must follow boundary edges in opposite face traversal");
        seam.insert(edge_key(from.survivor, to.survivor));
    }
    const auto survivor_for = [&](MeshVertexId id) {
        const auto found = replacements.find(id);
        return found == replacements.end() ? id : found->second;
    };
    std::set<Edge> updated_edges;
    for (const auto& [edge, incidence] : boundary) {
        static_cast<void>(incidence);
        const auto joined = edge_key(survivor_for(edge.first), survivor_for(edge.second));
        if (!updated_edges.insert(joined).second && !seam.contains(joined))
            return invalid_weld("Welding would join an edge outside the ordered seam");
    }

    auto welded = mesh;
    std::erase_if(welded.vertices, [&](const auto& vertex) { return replacements.contains(vertex.id); });
    for (auto& face : welded.triangles)
        for (auto& corner : face.vertices)
            corner = survivor_for(corner);
    // Every geometric corner is unchanged, so the original area and winding are preserved.
    if (const auto valid = compile(welded); !valid) return std::unexpected(valid.error());
    if (!manifold_fans(welded)) return invalid_weld("Welding would create a non-manifold vertex fan");
    if (!disjoint_interiors(welded, vertices))
        return invalid_weld("Weld geometry has overlapping faces or degenerate winding");
    return welded;
}

} // namespace foundation
