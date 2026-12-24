#include <foundation/deformation.hpp>
#include <foundation/skeleton.hpp>

#include "image_outline.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace foundation {
namespace {

bool finite(Vector2 point) {
    return std::isfinite(point.x) && std::isfinite(point.y);
}

bool finite(Transform2D transform) {
    return finite(transform.translation) && finite(Vector2{transform.linear.m00, transform.linear.m01}) &&
           finite(Vector2{transform.linear.m10, transform.linear.m11});
}

std::unexpected<ProjectError> invalid(ProjectErrorCode code, const char* detail) {
    return std::unexpected(ProjectError{code, detail});
}

struct RestFace {
    MeshFaceId id;
    std::array<Vector2, 3> points;
    BoundingBox2D bounds;
    int winding;
};

bool interiors_overlap(const RestFace& first, const RestFace& second) {
    const auto separates = [](const RestFace& edge_face, const RestFace& other) {
        for (std::size_t i = 0; i < 3; ++i) {
            const auto a = edge_face.points[i];
            const auto b = edge_face.points[(i + 1) % 3];
            const auto x = static_cast<long double>(b.x) - a.x;
            const auto y = static_cast<long double>(b.y) - a.y;
            bool outside = true;
            for (const auto p : other.points) {
                const auto left = x * (static_cast<long double>(p.y) - a.y);
                const auto right = y * (static_cast<long double>(p.x) - a.x);
                const auto tolerance = 8 * std::numeric_limits<double>::epsilon() * (std::abs(left) + std::abs(right));
                if ((left - right) * edge_face.winding > tolerance) {
                    outside = false;
                    break;
                }
            }
            if (outside)
                return true;
        }
        return false;
    };
    return !separates(first, second) && !separates(second, first);
}

} // namespace

ProjectResult<std::shared_ptr<const CompiledMesh>> compile_mesh(
    const MeshGeometry& geometry, Transform2D mesh_to_bind, std::span<const MeshBindBone> bones) {
    if (!geometry.id)
        return invalid(ProjectErrorCode::invalid_id, "Mesh identity is invalid");
    if (!finite(mesh_to_bind))
        return invalid(ProjectErrorCode::invalid_transform, "Mesh bind transform is not finite");
    if (geometry.vertices.size() > std::numeric_limits<std::uint32_t>::max())
        return invalid(ProjectErrorCode::exhausted, "Mesh exceeds the dense vertex index range");

    auto mesh = std::make_shared<CompiledMesh>();
    mesh->id_ = geometry.id;
    mesh->topology_revision_ = geometry.topology_revision;
    mesh->mesh_to_bind_ = mesh_to_bind;
    mesh->mesh_to_bone_.resize(bones.size());

    std::map<ObjectId, std::size_t> bone_indices;
    for (std::size_t i = 0; i < bones.size(); ++i) {
        if (!bones[i].id || !bone_indices.emplace(bones[i].id, i).second)
            return invalid(ProjectErrorCode::invalid_reference, "Invalid or repeated bind bone identity");
    }
    std::vector<bool> bound(bones.size());
    std::map<MeshVertexId, std::uint32_t> vertex_indices;
    mesh->influence_offsets_.push_back(0);
    for (const auto& vertex : geometry.vertices) {
        const auto index = static_cast<std::uint32_t>(mesh->vertices_.size());
        if (!vertex.id || !vertex_indices.emplace(vertex.id, index).second)
            return invalid(ProjectErrorCode::invalid_id, "Invalid or repeated mesh vertex identity");
        if (!finite(vertex.position) || !finite(vertex.uv))
            return invalid(ProjectErrorCode::malformed, "Mesh position or UV is not finite");

        std::map<ObjectId, double> weights;
        for (const auto& influence : vertex.influences) {
            if (!std::isfinite(influence.weight) || influence.weight < 0)
                return invalid(ProjectErrorCode::malformed, "Mesh weight must be finite and nonnegative");
            if (!bone_indices.contains(influence.bone))
                return invalid(ProjectErrorCode::invalid_reference, "Mesh influence references an unknown bone");
            if (!weights.emplace(influence.bone, influence.weight).second)
                return invalid(ProjectErrorCode::duplicate, "Mesh vertex repeats a bone influence");
        }
        double sum = 0;
        for (const auto& [bone, weight] : weights)
            sum += weight;
        if (!weights.empty() && (!std::isfinite(sum) || sum <= 0))
            return invalid(ProjectErrorCode::malformed, "Mesh influence sum must be positive and finite");

        for (const auto& [bone, weight] : weights) {
            if (weight == 0)
                continue;
            const auto dense_bone = bone_indices.at(bone);
            if (!bound[dense_bone]) {
                const auto inverse = bones[dense_bone].world.inverse();
                if (!inverse || !finite(*inverse * mesh_to_bind))
                    return invalid(ProjectErrorCode::invalid_transform, "Mesh influence bind matrix is singular or out of range");
                mesh->mesh_to_bone_[dense_bone] = *inverse * mesh_to_bind;
                bound[dense_bone] = true;
            }
            mesh->influences_.push_back({dense_bone, weight / sum});
        }
        mesh->vertices_.push_back({vertex.id, vertex.position, vertex.uv});
        mesh->influence_offsets_.push_back(mesh->influences_.size());
    }

    for (std::size_t bone = 0; bone < bound.size(); ++bone)
        if (bound[bone])
            mesh->used_bones_.push_back(bone);

    std::set<MeshFaceId> face_ids;
    std::set<std::array<std::uint32_t, 3>> faces;
    std::map<std::pair<std::uint32_t, std::uint32_t>, int> edges;
    std::vector<RestFace> rest_faces;
    rest_faces.reserve(geometry.triangles.size());
    for (const auto& triangle : geometry.triangles) {
        if (!triangle.id || !face_ids.insert(triangle.id).second)
            return invalid(ProjectErrorCode::invalid_id, "Invalid or repeated mesh face identity");
        std::array<std::uint32_t, 3> dense{};
        for (std::size_t i = 0; i < dense.size(); ++i) {
            const auto vertex = vertex_indices.find(triangle.vertices[i]);
            if (vertex == vertex_indices.end())
                return invalid(ProjectErrorCode::invalid_reference, "Mesh face references an unknown vertex");
            dense[i] = vertex->second;
        }
        const auto ab = mesh->vertices_[dense[1]].rest - mesh->vertices_[dense[0]].rest;
        const auto ac = mesh->vertices_[dense[2]].rest - mesh->vertices_[dense[0]].rest;
        const auto area = ab.x * ac.y - ab.y * ac.x;
        if (!std::isfinite(area) || area == 0)
            return invalid(ProjectErrorCode::malformed, "Mesh face area is zero or out of range");
        auto sorted = dense;
        std::ranges::sort(sorted);
        if (!faces.insert(sorted).second)
            return invalid(ProjectErrorCode::duplicate, "Mesh repeats a face");
        for (std::size_t i = 0; i < dense.size(); ++i) {
            const auto from = dense[i], to = dense[(i + 1) % dense.size()];
            const int direction = from < to ? 1 : -1;
            const auto [edge, inserted] = edges.try_emplace(std::pair{std::min(from, to), std::max(from, to)},
                                                            direction);
            if (!inserted) {
                if (edge->second != -direction)
                    return invalid(ProjectErrorCode::malformed, "Mesh edge has inconsistent winding or more than two faces");
                edge->second = 0;
            }
        }
        RestFace rest{triangle.id, {}, {}, area > 0 ? 1 : -1};
        for (std::size_t corner = 0; corner < 3; ++corner) {
            rest.points[corner] = mesh->vertices_[dense[corner]].rest;
            rest.bounds.expand(rest.points[corner]);
        }
        rest_faces.push_back(rest);
        mesh->indices_.insert(mesh->indices_.end(), dense.begin(), dense.end());
    }
    std::ranges::sort(rest_faces, {}, [](const RestFace& face) {
        return std::pair{face.bounds.minimum.x, face.id};
    });
    for (std::size_t first = 0; first < rest_faces.size(); ++first) {
        const auto& a = rest_faces[first];
        for (std::size_t next = first + 1; next < rest_faces.size(); ++next) {
            const auto& b = rest_faces[next];
            if (b.bounds.minimum.x >= a.bounds.maximum.x)
                break;
            if (b.bounds.minimum.y >= a.bounds.maximum.y || b.bounds.maximum.y <= a.bounds.minimum.y)
                continue;
            if (interiors_overlap(a, b))
                return invalid(ProjectErrorCode::malformed, "Rest mesh triangles have overlapping interiors");
        }
    }
    return mesh;
}

ProjectResult<void> CompiledMesh::skin(std::span<const Transform2D> bone_world,
                                     std::span<Vector2> output, std::span<const Vector2> offsets,
                                     Transform2D attachment_local) const {
    if (bone_world.size() != mesh_to_bone_.size() || output.size() != vertices_.size() ||
        (!offsets.empty() && offsets.size() != vertices_.size()))
        return invalid(ProjectErrorCode::invalid_reference, "Skinning buffer size does not match the compiled mesh");
    if (!finite(attachment_local))
        return invalid(ProjectErrorCode::invalid_transform, "Mesh attachment transform is not finite");
    for (const auto& transform : bone_world)
        if (!finite(transform))
            return invalid(ProjectErrorCode::invalid_transform, "A skinning pose transform is not finite");
    for (const auto offset : offsets)
        if (!finite(offset))
            return invalid(ProjectErrorCode::invalid_transform, "A skinning offset is not finite");

    for (std::size_t i = 0; i < vertices_.size(); ++i) {
        const auto rest = attachment_local.local_to_world(
            vertices_[i].rest + (offsets.empty() ? Vector2{} : offsets[i]));
        const auto first = influence_offsets_[i];
        const auto end = influence_offsets_[i + 1];
        Vector2 position{};
        if (first == end)
            position = mesh_to_bind_.local_to_world(rest);
        for (std::size_t j = first; j < end; ++j) {
            const auto [bone, weight] = influences_[j];
            position = position + bone_world[bone].local_to_world(mesh_to_bone_[bone].local_to_world(rest)) * weight;
        }
        if (!finite(position))
            return invalid(ProjectErrorCode::invalid_transform, "A skinned position is out of range");
        output[i] = position;
    }
    return {};
}

ProjectResult<std::vector<std::array<MeshVertexId, 3>>> triangulate_mesh_boundary(
    std::span<const MeshVertex> vertices, std::span<const MeshVertexId> boundary) {
    if (boundary.size() < 3)
        return invalid(ProjectErrorCode::malformed, "A mesh boundary needs at least three vertices");
    std::map<MeshVertexId, Vector2> points;
    for (const auto& vertex : vertices)
        if (!vertex.id || !finite(vertex.position) || !points.emplace(vertex.id, vertex.position).second)
            return invalid(ProjectErrorCode::malformed, "Triangulation requires finite positions and unique identities");

    std::set<MeshVertexId> outline;
    for (const auto id : boundary)
        if (!points.contains(id) || !outline.insert(id).second)
            return invalid(ProjectErrorCode::invalid_reference, "Mesh boundary has a missing or repeated vertex");
    const auto orientation = [&](MeshVertexId a, MeshVertexId b, MeshVertexId c) {
        const auto ab = points.at(b) - points.at(a);
        const auto ac = points.at(c) - points.at(a);
        return ab.x * ac.y - ab.y * ac.x;
    };
    const auto on_segment = [&](MeshVertexId a, MeshVertexId b, MeshVertexId c) {
        const auto first = points.at(a);
        const auto last = points.at(b);
        const auto test = points.at(c);
        return test.x >= std::min(first.x, last.x) && test.x <= std::max(first.x, last.x) &&
               test.y >= std::min(first.y, last.y) && test.y <= std::max(first.y, last.y);
    };
    double area = 0;
    for (std::size_t i = 0; i < boundary.size(); ++i) {
        const auto a = boundary[i];
        const auto b = boundary[(i + 1) % boundary.size()];
        if (points.at(a) == points.at(b))
            return invalid(ProjectErrorCode::malformed, "Mesh boundary contains a zero-length edge");
        area += orientation(boundary.front(), a, b);
        for (std::size_t j = i + 2; j < boundary.size(); ++j) {
            if (i == 0 && j + 1 == boundary.size())
                continue;
            const auto c = boundary[j];
            const auto d = boundary[(j + 1) % boundary.size()];
            const auto one = orientation(a, b, c), two = orientation(a, b, d);
            const auto three = orientation(c, d, a), four = orientation(c, d, b);
            if (!std::isfinite(one) || !std::isfinite(two) || !std::isfinite(three) || !std::isfinite(four) ||
                (((one < 0 && two > 0) || (one > 0 && two < 0)) &&
                 ((three < 0 && four > 0) || (three > 0 && four < 0))) ||
                (one == 0 && on_segment(a, b, c)) || (two == 0 && on_segment(a, b, d)) ||
                (three == 0 && on_segment(c, d, a)) || (four == 0 && on_segment(c, d, b)))
                return invalid(ProjectErrorCode::malformed, "Mesh boundary intersects itself or exceeds the numeric range");
        }
    }
    if (area == 0 || !std::isfinite(area))
        return invalid(ProjectErrorCode::malformed, "Mesh boundary area is zero or out of range");

    const auto winding = area > 0 ? 1.0 : -1.0;
    using Face = std::array<MeshVertexId, 3>;
    const auto contains = [&](Face face, MeshVertexId point, bool inclusive) {
        for (std::size_t i = 0; i < face.size(); ++i) {
            const auto side = winding * orientation(face[i], face[(i + 1) % 3], point);
            if (!(inclusive ? side >= 0 : side > 0))
                return false;
        }
        return true;
    };
    std::vector<Face> result;
    std::vector<MeshVertexId> remaining(boundary.begin(), boundary.end());
    while (remaining.size() > 3) {
        bool clipped = false;
        for (std::size_t i = 0; i < remaining.size(); ++i) {
            const Face ear{remaining[(i + remaining.size() - 1) % remaining.size()], remaining[i],
                           remaining[(i + 1) % remaining.size()]};
            if (!(winding * orientation(ear[0], ear[1], ear[2]) > 0))
                continue;
            const auto obstruction = std::ranges::any_of(remaining, [&](const auto point) {
                return std::ranges::find(ear, point) == ear.end() && contains(ear, point, true);
            });
            if (obstruction)
                continue;
            result.push_back(ear);
            remaining.erase(remaining.begin() + static_cast<std::ptrdiff_t>(i));
            clipped = true;
            break;
        }
        if (!clipped)
            return invalid(ProjectErrorCode::malformed, "Mesh boundary cannot be triangulated without degenerate faces");
    }
    if (!(winding * orientation(remaining[0], remaining[1], remaining[2]) > 0))
        return invalid(ProjectErrorCode::malformed, "Mesh boundary has a degenerate final face");
    result.push_back({remaining[0], remaining[1], remaining[2]});

    for (const auto& point : points) {
        const auto id = point.first;
        if (outline.contains(id))
            continue;
        const auto containing = std::ranges::find_if(result, [&](const auto face) { return contains(face, id, false); });
        if (containing == result.end())
            return invalid(ProjectErrorCode::invalid_reference, "Interior vertex is outside the boundary or on an edge");
        const auto [a, b, c] = *containing;
        *containing = {a, b, id};
        result.push_back({b, c, id});
        result.push_back({c, a, id});
    }
    return result;
}

ProjectResult<std::vector<std::array<MeshVertexId, 3>>> triangulate_mesh_contours(
    std::span<const MeshVertex> vertices, std::span<const std::vector<MeshVertexId>> contours,
    std::span<const std::array<MeshVertexId, 2>> constraints) {
    using Edge = std::pair<std::size_t, std::size_t>;
    using Face = std::array<MeshVertexId, 3>;
    if (vertices.size() < 3 || vertices.size() > 256 || contours.empty())
        return invalid(ProjectErrorCode::malformed, "Constrained triangulation requires contours and 3–256 vertices");

    std::vector<MeshVertex> points(vertices.begin(), vertices.end());
    std::ranges::sort(points, {}, &MeshVertex::id);
    std::map<MeshVertexId, std::size_t> ids;
    std::set<std::pair<double, double>> coordinates;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto [x, y] = points[i].position;
        if (!points[i].id || !finite(points[i].position) || std::abs(x) > 1e100 || std::abs(y) > 1e100 ||
            !ids.emplace(points[i].id, i).second || !coordinates.emplace(x, y).second)
            return invalid(ProjectErrorCode::malformed, "Constrained triangulation requires distinct finite vertices");
    }
    const auto position = [&](std::size_t i) { return points[i].position; };
    const auto orient = [](Vector2 a, Vector2 b, Vector2 c) {
        const auto x = (static_cast<long double>(b.x) - a.x) * (static_cast<long double>(c.y) - a.y);
        const auto y = (static_cast<long double>(b.y) - a.y) * (static_cast<long double>(c.x) - a.x);
        // Region sampling and authoring transforms already rounded the coordinates to double.
        const auto uncertainty = 16 * std::numeric_limits<double>::epsilon() * (std::abs(x) + std::abs(y));
        return std::abs(x - y) <= uncertainty ? 0.0L : x - y;
    };
    const auto spans = [](Vector2 a, Vector2 b, Vector2 v) {
        return v.x >= std::min(a.x, b.x) && v.x <= std::max(a.x, b.x) &&
               v.y >= std::min(a.y, b.y) && v.y <= std::max(a.y, b.y);
    };
    const auto edge = [](std::size_t a, std::size_t b) -> Edge { return {std::min(a, b), std::max(a, b)}; };
    const auto crosses = [&](Edge left, Edge right) {
        const auto [a, b] = left;
        const auto [c, d] = right;
        const auto ab = position(a), bb = position(b), cb = position(c), db = position(d);
        const auto o1 = orient(ab, bb, cb), o2 = orient(ab, bb, db);
        const auto o3 = orient(cb, db, ab), o4 = orient(cb, db, bb);
        return o1 != 0 && o2 != 0 && o3 != 0 && o4 != 0 &&
            (o1 < 0) != (o2 < 0) && (o3 < 0) != (o4 < 0);
    };
    const auto unobstructed = [&](Edge candidate) {
        const auto [a, b] = candidate;
        if (a == b) return false;
        for (std::size_t i = 0; i < points.size(); ++i)
            if (i != a && i != b && orient(position(a), position(b), position(i)) == 0 &&
                spans(position(a), position(b), position(i))) return false;
        return true;
    };
    std::set<Edge> rim;
    std::set<std::size_t> rim_vertices;
    for (const auto& ring : contours) {
        if (ring.size() < 3 || ring.size() > points.size())
            return invalid(ProjectErrorCode::malformed, "A contour needs at least three distinct vertices");
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const auto a = ids.find(ring[i]), b = ids.find(ring[(i + 1) % ring.size()]);
            if (a == ids.end() || b == ids.end() || !rim_vertices.insert(a->second).second)
                return invalid(ProjectErrorCode::invalid_reference, "Contours repeat, touch, or reference a missing vertex");
            const auto segment = edge(a->second, b->second);
            if (!unobstructed(segment) || std::ranges::any_of(rim, [&](Edge other) { return crosses(segment, other); }))
                return invalid(ProjectErrorCode::malformed, "Contours cross or contain an unsplit edge");
            rim.insert(segment);
        }
    }
    const auto inside = [&](Vector2 at) {
        bool contained = false;
        for (const auto& [a, b] : rim) {
            const auto p = position(a), q = position(b);
            if ((p.y > at.y) != (q.y > at.y) &&
                (orient(p, q, at) > 0) == (q.y > p.y)) contained = !contained;
        }
        return contained;
    };
    for (std::size_t i = 0; i < points.size(); ++i)
        if (!rim_vertices.contains(i) && !inside(position(i)))
            return invalid(ProjectErrorCode::invalid_reference, "A retained vertex lies outside the filled contours");

    auto graph = rim;
    const auto admissible = [&](Edge candidate) {
        const auto [a, b] = candidate;
        return inside(lerp(position(a), position(b), 0.5)) && unobstructed(candidate) &&
            std::ranges::none_of(graph, [&](Edge other) { return crosses(candidate, other); });
    };
    for (const auto& constraint : constraints) {
        const auto a = ids.find(constraint[0]), b = ids.find(constraint[1]);
        if (a == ids.end() || b == ids.end())
            return invalid(ProjectErrorCode::invalid_reference, "A constrained edge references a missing vertex");
        const auto segment = edge(a->second, b->second);
        if (!graph.contains(segment) && !admissible(segment))
            return invalid(ProjectErrorCode::malformed, "A constrained edge crosses geometry or leaves the filled contours");
        graph.insert(segment);
    }
    // A maximal non-crossing graph partitions each filled component into triangles.
    for (std::size_t a = 0; a < points.size(); ++a)
        for (std::size_t b = a + 1; b < points.size(); ++b)
            if (!graph.contains({a, b}) && admissible({a, b})) graph.emplace(a, b);

    std::vector<std::vector<std::size_t>> neighbors(points.size());
    for (const auto& [a, b] : graph) {
        neighbors[a].push_back(b);
        neighbors[b].push_back(a);
    }
    for (std::size_t i = 0; i < neighbors.size(); ++i)
        std::ranges::sort(neighbors[i], {}, [&](std::size_t j) {
            const auto delta = position(j) - position(i);
            return std::atan2(delta.y, delta.x);
        });
    const auto next = [&](std::size_t from, std::size_t to) {
        const auto& adjacent = neighbors[to];
        const auto at = std::ranges::find(adjacent, from);
        return at == adjacent.begin() ? adjacent.back() : *std::prev(at);
    };
    std::vector<Face> result;
    std::map<Edge, unsigned> used;
    for (std::size_t a = 0; a < points.size(); ++a)
        for (const auto b : neighbors[a]) {
            const auto c = next(a, b);
            if (a >= b || a >= c || next(b, c) != a || next(c, a) != b ||
                orient(position(a), position(b), position(c)) <= 0 ||
                !inside(lerp(lerp(position(a), position(b), 0.5), position(c), 1.0 / 3.0))) continue;
            result.push_back({points[a].id, points[b].id, points[c].id});
            ++used[edge(a, b)];
            ++used[edge(b, c)];
            ++used[edge(c, a)];
        }
    for (const auto& segment : graph)
        if (used[segment] != (rim.contains(segment) ? 1U : 2U))
            return invalid(ProjectErrorCode::malformed, "Constrained triangulation could not fill the contours");
    return result;
}

namespace {
MeshGeometry without_inner_points(MeshGeometry mesh) {
    std::map<std::pair<MeshVertexId, MeshVertexId>, int> uses;
    for (const auto& face : mesh.triangles)
        for (std::size_t i = 0; i < 3; ++i) ++uses[std::minmax(face.vertices[i], face.vertices[(i + 1) % 3])];
    std::set<MeshVertexId> outline;
    for (const auto& [side, count] : uses)
        if (count == 1) outline.insert({side.first, side.second});
    auto kept = mesh.vertices;
    std::erase_if(kept, [&](const MeshVertex& vertex) { return !outline.contains(vertex.id); });
    // An outline that touches itself, such as the grid of a noisy image, keeps its points.
    const auto triangles = refresh_mesh_triangles(mesh.vertices, mesh.triangles, kept);
    if (!triangles) return mesh;
    mesh.vertices = std::move(kept);
    mesh.triangles.clear();
    for (const auto& corners : *triangles) mesh.triangles.push_back({{1, mesh.triangles.size() + 1}, corners});
    return mesh;
}
} // namespace

ProjectResult<MeshGeometry> mesh_from_alpha(std::span<const std::uint8_t> rgba,
    std::uint32_t width, std::uint32_t height, std::array<double, 4> crop,
    std::uint32_t resolution, std::uint8_t threshold, bool convex_hull, bool inner_points) {
    if (!width || !height || rgba.size() / 4 / width < height || !threshold ||
        resolution < 2 || resolution > 64 || !std::ranges::all_of(crop, [](double coordinate) {
            return std::isfinite(coordinate) && coordinate >= 0 && coordinate <= 1;
        }) || crop[0] == crop[2] || crop[1] == crop[3])
        return invalid(ProjectErrorCode::malformed, "Alpha mesh needs decoded pixels, a valid crop, and 2–64 samples");

    // A crop from an atlas can be a rounding error wider than its pixels.
    const auto pixel_columns = static_cast<std::uint32_t>(std::ceil(std::abs(crop[2] - crop[0]) * width - 1e-9));
    const auto pixel_rows = static_cast<std::uint32_t>(std::ceil(std::abs(crop[3] - crop[1]) * height - 1e-9));
    const auto columns = std::min(resolution, std::max(1U, pixel_columns));
    const auto rows = std::min(resolution, std::max(1U, pixel_rows));
    MeshGeometry result;
    using GridPoint = std::pair<std::uint32_t, std::uint32_t>;
    std::map<GridPoint, MeshVertexId> vertices;
    const auto vertex = [&](GridPoint point) {
        auto [entry, inserted] = vertices.try_emplace(point, MeshVertexId{1, result.vertices.size() + 1});
        if (inserted) {
            const Vector2 uv{static_cast<double>(point.first) / columns, static_cast<double>(point.second) / rows};
            result.vertices.push_back({entry->second, {uv.x, 1 - uv.y}, uv, {}});
        }
        return entry->second;
    };
    const auto face = [&](std::array<MeshVertexId, 3> corners) {
        result.triangles.push_back({{1, result.triangles.size() + 1}, corners});
    };
    // The pixels of one grid cell along an axis. A cell counts when any of its pixels is visible, so a coarse grid
    // covers the artwork instead of cutting its edges.
    const auto span = [](double from, double to, std::uint32_t cell, std::uint32_t cells, std::uint32_t pixels) {
        const auto a = std::lerp(from, to, static_cast<double>(cell) / cells) * pixels;
        const auto b = std::lerp(from, to, (cell + 1.0) / cells) * pixels;
        const auto first = std::min(pixels - 1, static_cast<std::uint32_t>(std::min(a, b) + 1e-9));
        const auto last = std::min(pixels, static_cast<std::uint32_t>(std::ceil(std::max(a, b) - 1e-9)));
        return std::pair{first, std::max(first + 1, last)};
    };
    const auto sample = [&](std::uint32_t across, std::uint32_t down) {
        detail::AlphaCells cells{across, down, std::vector<std::uint8_t>(std::size_t{across} * down)};
        for (std::uint32_t y = 0; y < down; ++y) {
            const auto [top, bottom] = span(crop[1], crop[3], y, down, height);
            for (std::uint32_t x = 0; x < across; ++x) {
                const auto [left, right] = span(crop[0], crop[2], x, across, width);
                bool visible = false;
                for (auto row = top; row < bottom && !visible; ++row)
                    for (auto col = left; col < right && !visible; ++col)
                        visible = rgba[(std::size_t{row} * width + col) * 4 + 3] >= threshold;
                cells.visible[std::size_t{y} * across + x] = visible;
            }
        }
        return cells;
    };
    // The grid is exact when its cells are pixels. A coarser trace follows the outline instead.
    if (!convex_hull && (columns < pixel_columns || rows < pixel_rows)) {
        const auto scale = std::min(1.0, static_cast<double>(detail::outline_cells) / std::max(pixel_columns, pixel_rows));
        const auto cells = [&](std::uint32_t pixels) {
            return std::clamp(static_cast<std::uint32_t>(std::lround(pixels * scale)), 1U, detail::outline_cells);
        };
        const auto shape = sample(cells(pixel_columns), cells(pixel_rows));
        if (std::ranges::none_of(shape.visible, [](auto cell) { return cell != 0; }))
            return invalid(ProjectErrorCode::malformed, "No sampled image coverage reaches the alpha threshold");
        if (auto outline = detail::outline_mesh(shape, resolution))
            return inner_points ? std::move(*outline) : without_inner_points(std::move(*outline));
    }
    const auto grid = sample(columns, rows);
    for (std::uint32_t y = 0; y < rows; ++y) {
        for (std::uint32_t x = 0; x < columns; ++x) {
            if (!grid.visible[std::size_t{y} * columns + x]) continue;
            const auto a = vertex({x, y + 1}), b = vertex({x + 1, y + 1});
            const auto c = vertex({x + 1, y}), d = vertex({x, y});
            if (!convex_hull) {
                face({a, b, c});
                face({a, c, d});
            }
        }
    }
    if (vertices.empty())
        return invalid(ProjectErrorCode::malformed, "No sampled image coverage reaches the alpha threshold");
    if (!convex_hull) return inner_points ? std::move(result) : without_inner_points(std::move(result));

    // Monotone chain on integer grid coordinates. Collinear corners stay off the hull.
    std::vector<GridPoint> hull;
    const auto append = [&](GridPoint point, std::size_t start) {
        while (hull.size() >= start + 2) {
            const auto [ax, ay] = hull[hull.size() - 2];
            const auto [bx, by] = hull.back();
            const auto cross = (static_cast<int>(bx) - static_cast<int>(ax)) *
                    (static_cast<int>(point.second) - static_cast<int>(ay)) -
                (static_cast<int>(by) - static_cast<int>(ay)) *
                    (static_cast<int>(point.first) - static_cast<int>(ax));
            if (cross > 0) break;
            hull.pop_back();
        }
        hull.push_back(point);
    };
    for (const auto& [point, id] : vertices) append(point, 0);
    const auto upper_start = hull.size() - 1;
    for (auto it = std::next(vertices.rbegin()); it != vertices.rend(); ++it)
        append(it->first, upper_start);
    hull.pop_back();
    vertices.clear();
    result.vertices.clear();
    std::ranges::reverse(hull);
    std::vector<MeshVertexId> boundary;
    for (const auto point : hull) boundary.push_back(vertex(point));
    for (std::size_t i = 1; i + 1 < boundary.size(); ++i)
        face({boundary[0], boundary[i], boundary[i + 1]});
    return result;
}

ProjectResult<std::vector<ProjectCommand>> mesh_from_region(const Project& project, ObjectId region_id,
    const MeshGeometry* normalized) {
    const auto record = project.object(region_id);
    const auto region = record ? std::get_if<RegionDefinition>(&record->rig) : nullptr;
    if (!region)
        return invalid(ProjectErrorCode::invalid_reference, "Expected a region attachment");
    const auto slot = project.object(record->parent);
    if (!slot || !std::holds_alternative<SlotDefinition>(slot->rig))
        return invalid(ProjectErrorCode::invalid_reference, "Region has no slot");
    auto root = project.object(slot->parent);
    while (root && !std::holds_alternative<SkeletonDefinition>(root->rig))
        root = project.object(root->parent);
    if (!root)
        return invalid(ProjectErrorCode::invalid_reference, "Region has no skeleton");

    const auto rig = compile_rig(project, root->id);
    if (!rig)
        return std::unexpected(rig.error());
    const auto bone = std::ranges::find((*rig)->bones(), slot->parent, &CompiledRig::Bone::id);
    if (bone == (*rig)->bones().end())
        return invalid(ProjectErrorCode::invalid_reference, "Region has no bind bone");
    const RigPose pose(*rig);
    const auto world = pose.world()[static_cast<std::size_t>(bone - (*rig)->bones().begin())];

    MeshDefinition mesh;
    mesh.mesh_to_bind = world * record->local;
    mesh.bones.push_back({bone->id, world});
    const auto make_vertex = [&](MeshVertexId id, Vector2 uv) {
        const Vector2 position{(uv.x - region->pivot.x) * region->dimensions.x,
                               (1 - uv.y - region->pivot.y) * region->dimensions.y};
        const Vector2 mapped_uv{std::lerp(region->uv[0], region->uv[2], uv.x),
                                std::lerp(region->uv[1], region->uv[3], uv.y)};
        mesh.vertices.push_back({id, position, mapped_uv, {{bone->id, 1}}});
    };
    if (normalized) {
        for (const auto& vertex : normalized->vertices) {
            if (!finite(vertex.uv) || vertex.uv.x < 0 || vertex.uv.x > 1 || vertex.uv.y < 0 || vertex.uv.y > 1)
                return invalid(ProjectErrorCode::malformed, "Generated region coordinates must be normalized");
            make_vertex(vertex.id, vertex.uv);
        }
        mesh.triangles = normalized->triangles;
    } else {
        for (const auto uv : std::array{Vector2{0, 1}, Vector2{1, 1}, Vector2{1, 0}, Vector2{0, 0}})
            make_vertex({1, mesh.vertices.size() + 1}, uv);
        mesh.triangles = {{{1, 1}, {{{1, 1}, {1, 2}, {1, 3}}}},
                          {{1, 2}, {{{1, 1}, {1, 3}, {1, 4}}}}};
    }
    std::vector<ProjectCommand> commands{
        CreateObject{record->name + " Geometry", root->id, {}, {}, std::move(mesh)},
        CreateObject{record->name + " Mesh", slot->id, {}, record->asset,
                     MeshAttachmentDefinition{rig_transaction_ref(0), region->tint, region->visible}}};
    for (const auto child : project.children(root->id)) {
        const auto node = project.object(child);
        const auto skin = node ? std::get_if<SkinDefinition>(&node->rig) : nullptr;
        if (!skin || !std::ranges::any_of(skin->entries, [&](const auto& entry) { return entry.region == region_id; }))
            continue;
        auto edited = *skin;
        for (auto& entry : edited.entries)
            if (entry.region == region_id)
                entry.region = rig_transaction_ref(1);
        commands.push_back(UpdateRig{child, std::move(edited)});
    }
    for (const auto id : project.children()) {
        const auto node = project.object(id);
        const auto character = node ? std::get_if<CharacterDefinition>(&node->rig) : nullptr;
        if (!character || character->external || character->skeleton != root->id || !character->regions.contains(region_id))
            continue;
        auto edited = *character;
        const auto value = edited.regions.at(region_id);
        edited.regions.emplace(rig_transaction_ref(1), value);
        commands.push_back(UpdateRig{id, std::move(edited)});
    }
    return commands;
}

ProjectResult<EditMeshVertices> paint_mesh_weights(ObjectId mesh, const MeshDefinition& geometry,
                                                   ObjectId bone, WeightPaintMode mode,
                                                   std::span<const WeightDab> dabs,
                                                   std::span<const ObjectId> locked) {
    if (!mesh || !bone || std::ranges::find(geometry.bones, bone, &MeshBindBone::id) == geometry.bones.end())
        return invalid(ProjectErrorCode::invalid_reference, "Weight brush requires a known mesh and bind bone");
    const std::set<ObjectId> locks(locked.begin(), locked.end());
    if (locks.contains(bone))
        return invalid(ProjectErrorCode::invalid_reference, "Weight brush bone is locked");
    if (mode != WeightPaintMode::add && mode != WeightPaintMode::subtract &&
        mode != WeightPaintMode::replace && mode != WeightPaintMode::smooth)
        return invalid(ProjectErrorCode::malformed, "Unknown weight brush mode");

    std::vector<std::map<ObjectId, double>> weights(geometry.vertices.size());
    std::map<MeshVertexId, std::size_t> indices;
    for (std::size_t i = 0; i < geometry.vertices.size(); ++i) {
        const auto& vertex = geometry.vertices[i];
        if (!vertex.id || !indices.emplace(vertex.id, i).second || !finite(vertex.position))
            return invalid(ProjectErrorCode::malformed, "Invalid weight brush vertex");
        for (const auto& influence : vertex.influences)
            if (!std::isfinite(influence.weight) || influence.weight < 0 ||
                !weights[i].emplace(influence.bone, influence.weight).second)
                return invalid(ProjectErrorCode::malformed, "Invalid weight brush source weights");
    }

    std::vector<std::set<std::size_t>> neighbors;
    if (mode == WeightPaintMode::smooth) {
        neighbors.resize(geometry.vertices.size());
        for (const auto& triangle : geometry.triangles)
            for (std::size_t corner = 0; corner < triangle.vertices.size(); ++corner) {
                const auto a = indices.find(triangle.vertices[corner]);
                const auto b = indices.find(triangle.vertices[(corner + 1) % triangle.vertices.size()]);
                if (a == indices.end() || b == indices.end())
                    return invalid(ProjectErrorCode::invalid_reference, "Weight brush face has an unknown vertex");
                neighbors[a->second].insert(b->second);
                neighbors[b->second].insert(a->second);
            }
    }

    const auto bone_weight = [bone](const std::map<ObjectId, double>& values) {
        const auto found = values.find(bone);
        return found == values.end() ? 0.0 : found->second;
    };
    std::vector<double> sampled(weights.size());
    std::vector<bool> touched(weights.size());
    for (const auto& dab : dabs) {
        if (!finite(dab.center) || !std::isfinite(dab.radius) || dab.radius <= 0 ||
            !std::isfinite(dab.strength) || dab.strength < 0 || dab.strength > 1 ||
            !std::isfinite(dab.falloff) || dab.falloff <= 0)
            return invalid(ProjectErrorCode::malformed, "Invalid brush radius, strength or falloff");
        if (mode == WeightPaintMode::smooth)
            std::ranges::transform(weights, sampled.begin(), bone_weight);
        for (std::size_t i = 0; i < geometry.vertices.size(); ++i) {
            const auto difference = geometry.vertices[i].position - dab.center;
            const auto distance = std::hypot(difference.x, difference.y);
            const auto factor = dab.strength * std::pow(std::max(0.0, 1 - distance / dab.radius), dab.falloff);
            if (factor <= 0)
                continue;
            auto& values = weights[i];
            double locked_total = 0, others = 0;
            for (const auto& [id, weight] : values) {
                if (locks.contains(id))
                    locked_total += weight;
                else if (id != bone)
                    others += weight;
            }
            if (locked_total > 1 || !std::isfinite(others))
                return invalid(ProjectErrorCode::malformed, "Locked weights leave no valid normalization");
            const auto available = 1 - locked_total;
            const auto old = bone_weight(values);
            double desired = old;
            switch (mode) {
            case WeightPaintMode::add: desired += factor; break;
            case WeightPaintMode::subtract: desired -= factor; break;
            case WeightPaintMode::replace: desired = std::lerp(old, available, factor); break;
            case WeightPaintMode::smooth: {
                if (!neighbors[i].empty()) {
                    double average = 0;
                    for (const auto neighbor : neighbors[i])
                        average += sampled[neighbor] / static_cast<double>(neighbors[i].size());
                    desired = std::lerp(old, average, factor);
                }
                break;
            }
            }
            if (old == 0 && desired <= 0)
                continue;
            const double updated = std::clamp(desired, 0.0, available);
            const double remainder = available - updated;
            if (others == 0 && remainder > 0)
                return invalid(ProjectErrorCode::malformed, "No unlocked influence can receive the remaining weight");
            if (others > 0)
                for (auto& [id, weight] : values)
                    if (id != bone && !locks.contains(id))
                        weight = (weight / others) * remainder;
            values[bone] = updated;
            touched[i] = true;
        }
    }

    EditMeshVertices edit{mesh, geometry.topology_revision, {}};
    for (std::size_t i = 0; i < weights.size(); ++i) {
        if (!touched[i])
            continue;
        std::vector<MeshInfluence> influences;
        for (const auto& [id, weight] : weights[i])
            if (weight > 0 || locks.contains(id))
                influences.push_back({id, weight});
        if (influences != geometry.vertices[i].influences)
            edit.edits.push_back({geometry.vertices[i].id, {}, {}, std::move(influences)});
    }
    return edit;
}

ProjectResult<EditMeshVertices> clean_mesh_weights(ObjectId mesh, const MeshDefinition& geometry,
                                                   std::span<const MeshVertexId> selection,
                                                   WeightCleanupOptions options, std::span<const ObjectId> locked) {
    if (!mesh || options.maximum_influences > geometry.bones.size() ||
        (options.threshold && (!std::isfinite(*options.threshold) || *options.threshold < 0 || *options.threshold > 1)))
        return invalid(ProjectErrorCode::malformed, "Invalid weight cleanup options");
    EditMeshVertices edit{mesh, geometry.topology_revision, {}};
    std::map<MeshVertexId, const MeshVertex*> vertices;
    for (const auto& vertex : geometry.vertices)
        vertices.emplace(vertex.id, &vertex);
    const std::set<ObjectId> locks(locked.begin(), locked.end());
    std::set<ObjectId> bound;
    for (const auto& bone : geometry.bones) bound.insert(bone.id);
    const std::set<MeshVertexId> selected(selection.begin(), selection.end());
    for (const auto id : selected) {
        const auto vertex = vertices.find(id);
        if (!id || vertex == vertices.end())
            return invalid(ProjectErrorCode::invalid_reference, "Weight cleanup vertex is missing");
        const auto& original = vertex->second->influences;
        if (original.empty()) continue;
        std::map<ObjectId, double> ordered;
        for (const auto& influence : original) {
            if (!bound.contains(influence.bone) || !std::isfinite(influence.weight) || influence.weight < 0 ||
                !ordered.emplace(influence.bone, influence.weight).second)
                return invalid(ProjectErrorCode::malformed, "Invalid influence in weight cleanup");
        }
        double total = 0, locked_mass = 0;
        std::size_t locked_positive = 0;
        for (const auto& [bone, weight] : ordered) {
            total += weight;
            if (locks.contains(bone)) {
                locked_mass += weight;
                if (weight > 0) ++locked_positive;
            }
        }
        if (!std::isfinite(total) || total <= 0 || locked_mass > 1)
            return invalid(ProjectErrorCode::malformed, "Weight cleanup requires valid total and locked mass");
        const auto cap = options.maximum_influences;
        if (cap && locked_positive > cap)
            return invalid(ProjectErrorCode::malformed, "Locked influences exceed the requested limit");
        std::vector<MeshInfluence> survivors;
        for (const auto& [bone, weight] : ordered)
            if (!locks.contains(bone) && weight > 0 && (!options.threshold || weight / total >= *options.threshold))
                survivors.push_back({bone, weight});
        std::ranges::sort(survivors, [](const auto& left, const auto& right) {
            return left.weight == right.weight ? left.bone < right.bone : left.weight > right.weight;
        });
        if (cap && survivors.size() > cap - locked_positive) survivors.resize(cap - locked_positive);
        double surviving_mass = 0;
        for (const auto& value : survivors) surviving_mass += value.weight;
        const double available = 1 - locked_mass;
        if (available > 0 && surviving_mass == 0)
            return invalid(ProjectErrorCode::malformed, "No positive unlocked survivor can receive the remaining weight");
        std::map<ObjectId, double> result;
        for (const auto& [bone, weight] : ordered)
            if (locks.contains(bone) || (weight == 0 && (!options.threshold || *options.threshold == 0)))
                result.emplace(bone, weight);
        for (const auto& value : survivors) {
            const double normalized = surviving_mass == available ? value.weight :
                (value.weight / surviving_mass) * available;
            if (available > 0 && normalized == 0)
                return invalid(ProjectErrorCode::malformed, "Weight cleanup normalization underflows");
            result.emplace(value.bone, normalized);
        }
        if (result == ordered) continue;
        std::vector<MeshInfluence> rows;
        // Retain authored order for surviving entries so unchanged legacy rows remain exact.
        for (const auto& value : original)
            if (const auto entry = result.find(value.bone); entry != result.end())
                rows.push_back({entry->first, entry->second});
        edit.edits.push_back({id, {}, {}, std::move(rows)});
    }
    return edit;
}

ProjectResult<EditMeshVertices> plan_weight_copy(
    WeightCopyEndpoint source, WeightCopyEndpoint target, std::span<const MeshVertexId> selection,
    std::span<const WeightCopyPair> pairs, std::span<const ObjectId> locked) {
    if (!source.rig || source.rig != target.rig || !source.attachment || !target.attachment ||
        source.attachment == target.attachment || !source.mesh || !target.mesh || source.mesh == target.mesh)
        return invalid(ProjectErrorCode::invalid_reference, "Weight copy requires distinct attachments and meshes in one rig");
    const auto invertible = [](Transform2D transform) {
        const auto inverse = transform.inverse();
        return finite(transform) && inverse && finite(*inverse);
    };
    using Palette = std::map<ObjectId, Transform2D>;
    using Vertices = std::map<MeshVertexId, const MeshVertex*>;
    const auto index = [&](const MeshDefinition& mesh, Palette& palette, Vertices& vertices) {
        if (!invertible(mesh.mesh_to_bind)) return false;
        for (const auto& bone : mesh.bones)
            if (!bone.id || !invertible(bone.world) || !palette.emplace(bone.id, bone.world).second)
                return false;
        for (const auto& vertex : mesh.vertices)
            if (!vertex.id || !vertices.emplace(vertex.id, &vertex).second) return false;
        return true;
    };
    Palette source_palette, target_palette;
    Vertices source_vertices, target_vertices;
    if (!index(source.geometry, source_palette, source_vertices) ||
        !index(target.geometry, target_palette, target_vertices) || source_palette != target_palette)
        return invalid(ProjectErrorCode::malformed, "Weight copy requires valid vertex IDs and matching saved bind palettes");

    std::set<MeshVertexId> remaining(selection.begin(), selection.end());
    if (remaining.empty() || remaining.size() != selection.size() || pairs.size() != selection.size())
        return invalid(ProjectErrorCode::malformed, "Provide one explicit weight pair for every selected target vertex");
    std::map<MeshVertexId, MeshVertexId> source_to_target, target_to_source;
    for (const auto& pair : pairs) {
        if (!source_vertices.contains(pair.source) || !target_vertices.contains(pair.target) ||
            !remaining.erase(pair.target) || !source_to_target.emplace(pair.source, pair.target).second)
            return invalid(ProjectErrorCode::invalid_reference, "Weight copy pairs must map unique existing vertices to the selection");
        target_to_source.emplace(pair.target, pair.source);
    }

    // Compare the induced edges and faces in source IDs, independent of ordering and winding.
    using Edge = std::array<MeshVertexId, 2>;
    using Face = std::array<MeshVertexId, 3>;
    const auto adjacency = [](const MeshDefinition& mesh, const Vertices& vertices, auto mapped)
        -> std::optional<std::pair<std::set<Edge>, std::set<Face>>> {
        std::pair<std::set<Edge>, std::set<Face>> result;
        for (const auto& triangle : mesh.triangles) {
            Face face;
            for (std::size_t i = 0; i < face.size(); ++i) {
                if (!vertices.contains(triangle.vertices[i])) return {};
                face[i] = mapped(triangle.vertices[i]);
            }
            for (std::size_t i = 0; i < face.size(); ++i) {
                const auto [a, b] = std::minmax(face[i], face[(i + 1) % face.size()]);
                if (a && b) result.first.insert({a, b});
            }
            if (std::ranges::all_of(face, [](MeshVertexId id) { return bool(id); })) {
                std::ranges::sort(face);
                if (!result.second.insert(face).second) return {};
            }
        }
        return result;
    };
    const auto source_adjacency = adjacency(source.geometry, source_vertices, [&](MeshVertexId id) {
        return source_to_target.contains(id) ? id : MeshVertexId{};
    });
    const auto target_adjacency = adjacency(target.geometry, target_vertices, [&](MeshVertexId id) {
        const auto entry = target_to_source.find(id);
        return entry == target_to_source.end() ? MeshVertexId{} : entry->second;
    });
    if (!source_adjacency || !target_adjacency || source_adjacency != target_adjacency)
        return invalid(ProjectErrorCode::malformed, "Weight copy pairs have incompatible adjacency");

    using Entries = std::map<ObjectId, double>;
    const auto read_row = [&](const std::vector<MeshInfluence>& row, bool normalized) -> std::optional<Entries> {
        Entries entries;
        for (const auto& [bone, weight] : row)
            if (!source_palette.contains(bone) || !std::isfinite(weight) || weight < 0 ||
                !entries.emplace(bone, weight).second)
                return {};
        long double total = 0;
        for (const auto& [bone, weight] : entries) total += weight;
        constexpr auto tolerance = 8 * std::numeric_limits<double>::epsilon();
        if (!entries.empty() && (!std::isfinite(static_cast<double>(total)) || total <= 0 ||
                                (normalized && std::abs(total - 1) > tolerance)))
            return {};
        return entries;
    };
    const auto entry = [](const Entries& row, ObjectId bone) -> std::optional<double> {
        const auto found = row.find(bone);
        return found == row.end() ? std::nullopt : std::optional{found->second};
    };
    EditMeshVertices edits{target.mesh, target.geometry.topology_revision, {}};
    for (const auto& [target_id, source_id] : target_to_source) {
        const auto& incoming = source_vertices.at(source_id)->influences;
        const auto& existing = target_vertices.at(target_id)->influences;
        const auto source_row = read_row(incoming, true);
        const auto target_row = read_row(existing, false);
        if (!source_row || !target_row)
            return invalid(ProjectErrorCode::malformed, "Weight copy requires valid rows and normalized source weights");
        for (const auto bone : locked)
            if (entry(*source_row, bone) != entry(*target_row, bone))
                return invalid(ProjectErrorCode::malformed, "Weight copy would change a locked influence entry");
        if (incoming != existing) edits.edits.push_back({target_id, {}, {}, incoming});
    }
    return edits;
}

ProjectResult<CompiledWarp> compile_warp(WarpGrid grid, std::span<const Vector2> rest) {
    const auto extent = grid.maximum - grid.minimum;
    if (!finite(grid.minimum) || !finite(grid.maximum) || !finite(extent) || extent.x <= 0 || extent.y <= 0 ||
        grid.columns < 2 || grid.rows < 2 || grid.columns > 256 || grid.rows > 256)
        return invalid(ProjectErrorCode::malformed, "Warp rectangle or grid dimensions are invalid");
    if (grid.interpolation != WarpInterpolation::bilinear && grid.interpolation != WarpInterpolation::cubic_bspline)
        return invalid(ProjectErrorCode::malformed, "Warp interpolation mode is invalid");

    CompiledWarp warp;
    warp.grid_ = grid;
    warp.columns_ = grid.columns;
    warp.control_count_ = static_cast<std::size_t>(grid.columns) * grid.rows;
    warp.taps_ = grid.interpolation == WarpInterpolation::cubic_bspline ? 4 : 2;
    warp.points_.reserve(rest.size());
    for (const auto point : rest) {
        if (!finite(point))
            return invalid(ProjectErrorCode::malformed, "Warp rest point is not finite");
        warp.points_.push_back(warp.map_point(point));
    }
    return warp;
}

CompiledWarp::Axis CompiledWarp::axis(double coordinate, std::uint32_t count) const noexcept {
    const auto position = coordinate * (count - 1);
    const auto cell = std::min(static_cast<int>(position), static_cast<int>(count) - 2);
    const auto fraction = position - cell;
    const auto index = [count](int value) {
        return static_cast<std::uint32_t>(std::clamp(value, 0, static_cast<int>(count) - 1));
    };
    if (taps_ == 2)
        return Axis{{index(cell), index(cell + 1), 0, 0}, {1 - fraction, fraction, 0, 0}};

    const auto square = fraction * fraction;
    const auto cube = square * fraction;
    const auto remaining = 1 - fraction;
    return Axis{{index(cell - 1), index(cell), index(cell + 1), index(cell + 2)},
        {remaining * remaining * remaining / 6, (4 - 6 * square + 3 * cube) / 6,
         (1 + 3 * fraction + 3 * square - 3 * cube) / 6, cube / 6}};
}

CompiledWarp::Point CompiledWarp::map_point(Vector2 point) const noexcept {
    const auto extent = grid_.maximum - grid_.minimum;
    const auto x = (std::clamp(point.x, grid_.minimum.x, grid_.maximum.x) - grid_.minimum.x) / extent.x;
    const auto y = (std::clamp(point.y, grid_.minimum.y, grid_.maximum.y) - grid_.minimum.y) / extent.y;
    return {point, axis(x, grid_.columns), axis(y, grid_.rows)};
}

ProjectResult<void> CompiledWarp::evaluate(std::span<const Vector2> control_offsets,
                                          double strength, std::span<Vector2> output) const {
    return evaluate_mapped(control_offsets, strength, {}, output);
}

ProjectResult<void> CompiledWarp::evaluate_shifted(std::span<const Vector2> control_offsets,
                                                  double strength, std::span<const Vector2> input_offsets,
                                                  std::span<Vector2> output) const {
    if (input_offsets.size() != points_.size())
        return invalid(ProjectErrorCode::invalid_reference, "Warp displacement count does not match mapped geometry");
    return evaluate_mapped(control_offsets, strength, input_offsets, output);
}

ProjectResult<void> CompiledWarp::evaluate_mapped(std::span<const Vector2> control_offsets,
                                                 double strength, std::span<const Vector2> input_offsets,
                                                 std::span<Vector2> output) const {
    if (control_offsets.size() != control_count_ || output.size() != points_.size())
        return invalid(ProjectErrorCode::invalid_reference, "Warp buffer size does not match the compiled mapping");
    if (!std::isfinite(strength) || strength < 0 || strength > 1)
        return invalid(ProjectErrorCode::malformed, "Warp strength must be in [0, 1]");
    for (const auto offset : control_offsets)
        if (!finite(offset))
            return invalid(ProjectErrorCode::malformed, "Warp offset is not finite");

    for (std::size_t i = 0; i < points_.size(); ++i) {
        const auto rest = points_[i].rest + (input_offsets.empty() ? Vector2{} : input_offsets[i]);
        if (!finite(rest))
            return invalid(ProjectErrorCode::invalid_transform, "Warp input position is not finite");
        const auto point = input_offsets.empty() || input_offsets[i] == Vector2{} ? points_[i] : map_point(rest);
        Vector2 offset{};
        if (strength > 0) {
            for (std::size_t y = 0; y < taps_; ++y) {
                const auto row = point.y.indices[y] * columns_;
                for (std::size_t x = 0; x < taps_; ++x)
                    offset = offset + control_offsets[row + point.x.indices[x]] *
                        (point.y.weights[y] * point.x.weights[x]);
            }
        }
        const auto position = point.rest + offset * strength;
        if (!finite(position))
            return invalid(ProjectErrorCode::invalid_transform, "Warp output is out of range");
        output[i] = position;
    }
    return {};
}

} // namespace foundation
