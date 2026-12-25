#include <algorithm>
#include <foundation/deformation.hpp>
#include <foundation/skeleton.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cfenv>
#include <cmath>
#include <limits>
#include <map>
#include <vector>

namespace foundation {
namespace {

MeshGeometry triangle() {
    return {{1, 1}, 7,
            {{{2, 1}, {0, 0}, {0, 0}, {{{3, 1}, 1}, {{3, 2}, 3}}},
             {{2, 2}, {2, 0}, {1, 0}, {{{3, 2}, 1}}},
             {{2, 3}, {0, 2}, {0, 1}, {}}},
            {{{4, 1}, {{{2, 1}, {2, 2}, {2, 3}}}}}};
}

const std::array weld_pairs{MeshWeldPair{{2, 2}, {2, 4}}, MeshWeldPair{{2, 3}, {2, 6}}};

MeshDefinition weld_geometry() {
    MeshDefinition mesh;
    mesh.topology_revision = 7;
    mesh.bones = {{{3, 1}, {}}, {{3, 2}, {}}};
    const std::array<Vector2, 6> points{{{0, 0}, {1, 0}, {1, 1}, {1, 0}, {2, 0}, {1, 1}}};
    for (const auto p : points)
        mesh.vertices.push_back({{2, mesh.vertices.size() + 1}, p, {p.x / 2, p.y}, {{{3, 1}, 1}, {{3, 2}, 0}}});
    const auto& v = mesh.vertices;
    mesh.triangles = {{{4, 7}, {v[0].id, v[1].id, v[2].id}}, {{4, 2}, {v[3].id, v[4].id, v[5].id}}};
    return mesh;
}

TEST(Deformation, BoundaryWeldKeepsFaceCornersWithExactUvAndNonBindSkinning) {
    const ObjectId mesh_id{1, 1};
    auto source = weld_geometry();
    std::ranges::reverse(source.vertices[3].influences);
    const auto welded = weld_mesh_boundary(mesh_id, source, weld_pairs);
    ASSERT_TRUE(welded) << welded.error().detail;
    const auto& v = source.vertices;
    EXPECT_EQ(welded->vertices, (std::vector{v[0], v[1], v[2], v[4]}));
    EXPECT_EQ(welded->triangles, (std::vector{source.triangles[0], MeshTriangle{{4, 2}, {v[1].id, v[4].id, v[2].id}}}));
    EXPECT_EQ(welded->topology_revision, source.topology_revision);

    const auto compile = [&](const MeshDefinition& mesh) {
        return compile_mesh({mesh_id, mesh.topology_revision, mesh.vertices, mesh.triangles}, mesh.mesh_to_bind, mesh.bones);
    };
    const auto before = compile(source), after = compile(*welded);
    ASSERT_TRUE(before && after);
    const std::array palette{Transform2D{{2, 1, 0, 0.5}, {0, 2}}, Transform2D{{}, {42, 0}}};
    std::array<Vector2, 6> before_pose{};
    std::array<Vector2, 4> after_pose{};
    ASSERT_TRUE((*before)->skin(palette, before_pose));
    ASSERT_TRUE((*after)->skin(palette, after_pose));
    const auto src = (*before)->indices(), dst = (*after)->indices();
    ASSERT_EQ(src.size(), dst.size());
    for (std::size_t i = 0; i < src.size(); ++i) {
        EXPECT_EQ(before_pose[src[i]], after_pose[dst[i]]);
        EXPECT_EQ((*before)->vertices()[src[i]].uv, (*after)->vertices()[dst[i]].uv);
    }
    EXPECT_EQ(after_pose[1], (Vector2{2, 2}));
    EXPECT_EQ(after_pose[2], (Vector2{3, 2.5}));
    // A linear texture ramp sampled at the seam midpoint agrees from either face.
    const auto sample = [&](std::size_t a, std::size_t b) {
        const auto uv = ((*after)->vertices()[dst[a]].uv + (*after)->vertices()[dst[b]].uv) * 0.5;
        return uv.x + 2 * uv.y;
    };
    EXPECT_EQ(sample(1, 2), 1.5);
    EXPECT_EQ(sample(5, 3), 1.5);
}

TEST(Deformation, BoundaryWeldAcceptsDisjointFacesWithRoundedEdgeDifferences) {
    auto mesh = weld_geometry();
    for (auto& vertex : mesh.vertices) vertex.position.x += 4;

    // These unrelated faces lie on opposite sides of y=x. Subtracting the
    // diagonal endpoint from other coordinates can round away the separation.
    constexpr double d = 0x1p-54;
    mesh.vertices.insert(mesh.vertices.end(), {{{2, 7}, {d, d}, {}, {}}, {{2, 8}, {1, 1}, {}, {}},
        {{2, 9}, {0, 1}, {}, {}}, {{2, 10}, {0.75, std::nextafter(0.75, 0.0)}, {}, {}},
        {{2, 11}, {2 * d, d}, {}, {}}, {{2, 12}, {1, 0}, {}, {}}});
    mesh.triangles.push_back({{4, 3}, {{{2, 7}, {2, 8}, {2, 9}}}});
    mesh.triangles.push_back({{4, 4}, {{{2, 10}, {2, 11}, {2, 12}}}});
    const auto welded = weld_mesh_boundary({1, 1}, mesh, weld_pairs);
    ASSERT_TRUE(welded) << welded.error().detail;
    EXPECT_EQ(welded->vertices.size(), 10U);
    ASSERT_EQ(welded->triangles.size(), 4U);
    EXPECT_EQ(welded->triangles[2], mesh.triangles[2]);
    EXPECT_EQ(welded->triangles[3], mesh.triangles[3]);
}

TEST(Deformation, BoundaryWeldRejectsInvalidPairsAndWholeMeshGeometry) {
    const ObjectId id{1, 1};
    auto mesh = weld_geometry();
    EXPECT_FALSE(weld_mesh_boundary(id, mesh, std::span(weld_pairs).first(1)));
    EXPECT_FALSE(weld_mesh_boundary(id, mesh, std::array{weld_pairs[0], weld_pairs[0]}));
    EXPECT_FALSE(weld_mesh_boundary(id, mesh, std::array{weld_pairs[0], MeshWeldPair{{2, 3}, {2, 5}}}));
    EXPECT_FALSE(weld_mesh_boundary(id, mesh, std::array{weld_pairs[0], MeshWeldPair{{2, 3}, {2, 99}}}));
    mesh.vertices[3].position.x = std::nextafter(1.0, 2.0);
    EXPECT_FALSE(weld_mesh_boundary(id, mesh, weld_pairs));
    mesh = weld_geometry();
    mesh.vertices[3].uv.x = std::nextafter(0.5, 1.0);
    EXPECT_FALSE(weld_mesh_boundary(id, mesh, weld_pairs));
    mesh = weld_geometry();
    mesh.vertices[3].influences.pop_back();
    EXPECT_FALSE(weld_mesh_boundary(id, mesh, weld_pairs));
    mesh = weld_geometry();
    std::ranges::reverse(mesh.triangles[1].vertices);
    EXPECT_FALSE(weld_mesh_boundary(id, mesh, weld_pairs));
    mesh = weld_geometry();
    mesh.vertices.push_back({{2, 7}, {1, 0}, {0.5, 0}, {}});
    EXPECT_FALSE(weld_mesh_boundary(id, mesh, weld_pairs));

    mesh = weld_geometry();
    mesh.vertices.insert(mesh.vertices.end(), {{{2, 7}, {-1, 0}, {}, {}}, {{2, 8}, {0, -1}, {}, {}}});
    mesh.triangles.push_back({{4, 3}, {{{2, 1}, {2, 7}, {2, 8}}}});
    const auto fan = weld_mesh_boundary(id, mesh, weld_pairs);
    ASSERT_FALSE(fan);
    EXPECT_NE(fan.error().detail.find("fan"), std::string::npos);

    mesh = weld_geometry();
    mesh.vertices.push_back({{2, 7}, {1.5, 0.5}, {}, {}});
    mesh.vertices[4].position = {2, -1};
    mesh.triangles.push_back({{4, 3}, {{{2, 3}, {2, 2}, {2, 7}}}});
    // The seam's survivor edge already has two incident faces, so it cannot be welded.
    EXPECT_FALSE(weld_mesh_boundary(id, mesh, weld_pairs));

    mesh = weld_geometry();
    mesh.vertices.insert(mesh.vertices.end(), {{{2, 7}, {10, 0}, {}, {}}, {{2, 8}, {12, 0}, {}, {}},
        {{2, 9}, {12, 2}, {}, {}}, {{2, 10}, {11, std::nextafter(1.0, 0.0)}, {}, {}},
        {{2, 11}, {12, 2}, {}, {}}, {{2, 12}, {10, 2}, {}, {}}});
    mesh.triangles.push_back({{4, 3}, {{{2, 7}, {2, 8}, {2, 9}}}});
    mesh.triangles.push_back({{4, 4}, {{{2, 10}, {2, 11}, {2, 12}}}});
    ASSERT_TRUE(compile_mesh({id, mesh.topology_revision, mesh.vertices, mesh.triangles}, mesh.mesh_to_bind, mesh.bones));
    const auto overlap = weld_mesh_boundary(id, mesh, weld_pairs);
    ASSERT_FALSE(overlap);
    EXPECT_NE(overlap.error().detail.find("overlapping"), std::string::npos);
}

TEST(Deformation, BoundaryWeldRequiresContinuousOrderedChainsAndPairsBothSeamEdges) {
    const MeshVertexId a{2, 1}, b{2, 2}, c{2, 3}, d{2, 4}, e{2, 5};
    const MeshVertexId f{2, 6}, g{2, 7}, h{2, 8}, i{2, 9}, j{2, 10};
    MeshDefinition mesh;
    mesh.vertices = {{a, {0, 0}, {}, {}}, {b, {1, 0}, {}, {}}, {c, {1, 1}, {}, {}},
                     {d, {1, 2}, {}, {}}, {e, {0, 2}, {}, {}}, {f, {1, 0}, {}, {}},
                     {g, {2, 0}, {}, {}}, {h, {2, 2}, {}, {}}, {i, {1, 2}, {}, {}}, {j, {1, 1}, {}, {}}};
    mesh.triangles = {{{4, 1}, {a, b, c}}, {{4, 2}, {a, c, e}}, {{4, 3}, {e, c, d}},
                      {{4, 4}, {f, g, j}}, {{4, 5}, {j, g, h}}, {{4, 6}, {j, h, i}}};
    const ObjectId id{1, 1};
    const std::array ordered{MeshWeldPair{b, f}, MeshWeldPair{c, j}, MeshWeldPair{d, i}};
    const auto welded = weld_mesh_boundary(id, mesh, ordered);
    ASSERT_TRUE(welded) << welded.error().detail;
    EXPECT_EQ(welded->vertices.size(), 7U);
    EXPECT_EQ(welded->triangles.size(), mesh.triangles.size());
    EXPECT_EQ(welded->triangles[3].vertices, (std::array{b, g, c}));
    EXPECT_EQ(welded->triangles[5].vertices, (std::array{c, h, d}));
    const auto count = [&](MeshVertexId from, MeshVertexId to) {
        return std::ranges::count_if(welded->triangles, [&](const auto& face) {
            const auto corner = std::ranges::find(face.vertices, from);
            return corner != face.vertices.end() && face.vertices[static_cast<std::size_t>(corner - face.vertices.begin() + 1) % 3] == to;
        });
    };
    EXPECT_EQ(count(b, c), 1);
    EXPECT_EQ(count(c, b), 1);
    EXPECT_EQ(count(c, d), 1);
    EXPECT_EQ(count(d, c), 1);
    EXPECT_EQ(count(a, b), 1);
    EXPECT_EQ(count(b, a), 0);
    const auto reversed = weld_mesh_boundary(id, mesh, std::array{ordered[2], ordered[1], ordered[0]});
    ASSERT_TRUE(reversed);
    EXPECT_EQ(*reversed, *welded);
    EXPECT_FALSE(weld_mesh_boundary(id, mesh, std::array{ordered[0], ordered[2], ordered[1]}));
}

TEST(Deformation, ConstrainedContoursRetainHoleIslandVertexAndEdge) {
    MeshGeometry geometry;
    geometry.id = {1, 1};
    for (const auto point : std::array<Vector2, 13>{{{0,0}, {8,0}, {8,8}, {0,8}, {2,2}, {6,2},
            {6,6}, {2,6}, {10,0}, {12,0}, {12,2}, {10,2}, {1,1}}})
        geometry.vertices.push_back({{1, geometry.vertices.size() + 1}, point, {}, {}});
    const std::vector<std::vector<MeshVertexId>> contours{
        {{1,1},{1,2},{1,3},{1,4}}, {{1,5},{1,6},{1,7},{1,8}}, {{1,9},{1,10},{1,11},{1,12}}};
    const std::array<std::array<MeshVertexId, 2>, 1> edges{{{{{1,13},{1,2}}}}};
    const auto triangles = triangulate_mesh_contours(geometry.vertices, contours, edges);
    ASSERT_TRUE(triangles) << triangles.error().detail;
    double area = 0;
    bool retained_edge = false;
    for (const auto& triangle : *triangles) {
        const auto p = geometry.vertices[triangle[0].sequence - 1].position;
        const auto a = geometry.vertices[triangle[1].sequence - 1].position - p;
        const auto b = geometry.vertices[triangle[2].sequence - 1].position - p;
        area += (a.x * b.y - a.y * b.x) / 2;
        retained_edge |= std::ranges::find(triangle, edges[0][0]) != triangle.end() &&
                         std::ranges::find(triangle, edges[0][1]) != triangle.end();
        geometry.triangles.push_back({{1, geometry.triangles.size() + 1}, triangle});
    }
    EXPECT_EQ(area, 52);
    EXPECT_TRUE(retained_edge);
    EXPECT_TRUE(compile_mesh(geometry, {}, {}));
    std::ranges::reverse(geometry.vertices);
    const auto repeated = triangulate_mesh_contours(geometry.vertices, contours, edges);
    ASSERT_TRUE(repeated);
    EXPECT_EQ(*triangles, *repeated);
    const std::array<std::array<MeshVertexId, 2>, 1> crosses_hole{{{{{1,5},{1,7}}}}};
    EXPECT_FALSE(triangulate_mesh_contours(geometry.vertices, contours, crosses_hole));
}

TEST(Deformation, ConstrainedContoursFillNestedIslandAndRejectInvalidSegments) {
    std::vector<MeshVertex> vertices;
    for (const auto point : std::array<Vector2, 13>{{{0, 0}, {8, 0}, {8, 8}, {0, 8},
            {2, 2}, {6, 2}, {6, 6}, {2, 6}, {3, 3}, {5, 3}, {5, 5}, {3, 5}, {4, 4}}})
        vertices.push_back({{1, vertices.size() + 1}, point, {}, {}});
    const auto id = [&](std::size_t index) { return vertices[index].id; };
    using Segment = std::array<MeshVertexId, 2>;
    const std::vector<std::vector<MeshVertexId>> contours{
        {id(0), id(1), id(2), id(3)}, {id(4), id(5), id(6), id(7)}, {id(8), id(9), id(10), id(11)}};
    const std::array<Segment, 1> constraints{Segment{id(8), id(12)}};
    const auto triangles = triangulate_mesh_contours(vertices, contours, constraints);
    ASSERT_TRUE(triangles) << triangles.error().detail;
    double area = 0;
    unsigned incident_faces = 0;
    for (const auto& face : *triangles) {
        const auto origin = vertices[face[0].sequence - 1].position;
        const auto a = vertices[face[1].sequence - 1].position - origin;
        const auto b = vertices[face[2].sequence - 1].position - origin;
        const auto signed_area = (a.x * b.y - a.y * b.x) / 2;
        EXPECT_GT(signed_area, 0);
        area += signed_area;
        if (std::ranges::find(face, id(8)) != face.end() && std::ranges::find(face, id(12)) != face.end())
            ++incident_faces;
    }
    EXPECT_EQ(area, 52);
    EXPECT_EQ(incident_faces, 2);
    auto reordered = contours;
    std::ranges::reverse(reordered);
    for (auto& contour : reordered) std::ranges::reverse(contour);
    const auto repeated = triangulate_mesh_contours(vertices, reordered, constraints);
    ASSERT_TRUE(repeated) << repeated.error().detail;
    EXPECT_EQ(*repeated, *triangles);

    const std::array<Segment, 1> unsplit{Segment{id(8), id(10)}};
    const auto rejected = triangulate_mesh_contours(vertices, contours, unsplit);
    ASSERT_FALSE(rejected);
    EXPECT_FALSE(rejected.error().detail.empty());

    auto touching = contours;
    touching.back().front() = id(4);
    const auto rejected_touching = triangulate_mesh_contours(vertices, touching, constraints);
    ASSERT_FALSE(rejected_touching);
    EXPECT_FALSE(rejected_touching.error().detail.empty());
}

using Corners = std::array<MeshVertexId, 3>;

std::vector<MeshVertex> at_places(std::initializer_list<Vector2> places) {
    std::vector<MeshVertex> result;
    for (const auto place : places) result.push_back({{2, result.size() + 1}, place, place, {}});
    return result;
}
std::vector<MeshTriangle> faces_of(const std::vector<Corners>& corners) {
    std::vector<MeshTriangle> result;
    for (const auto& face : corners) result.push_back({{4, result.size() + 1}, face});
    return result;
}
double covered_area(std::span<const MeshVertex> vertices, const std::vector<Corners>& faces) {
    double sum = 0;
    for (const auto& face : faces) {
        std::array<Vector2, 3> p;
        for (std::size_t i = 0; i < 3; ++i) p[i] = std::ranges::find(vertices, face[i], &MeshVertex::id)->position;
        sum += ((p[1].x - p[0].x) * (p[2].y - p[0].y) - (p[1].y - p[0].y) * (p[2].x - p[0].x)) / 2;
    }
    return sum;
}
bool joined(const std::vector<Corners>& faces, std::uint64_t a, std::uint64_t b) {
    return std::ranges::any_of(faces, [&](const Corners& face) {
        return std::ranges::find(face, MeshVertexId{2, a}) != face.end() && std::ranges::find(face, MeshVertexId{2, b}) != face.end();
    });
}

TEST(Deformation, RefreshedTrianglesCloseTheGapOfARemovedPoint) {
    const auto before = at_places({{0, 0}, {4, 0}, {4, 4}, {0, 4}, {2, 2}, {2, -2}});
    const std::vector<Corners> fan{{{{2, 1}, {2, 6}, {2, 2}}}, {{{2, 1}, {2, 2}, {2, 5}}}, {{{2, 2}, {2, 3}, {2, 5}}},
                                   {{{2, 3}, {2, 4}, {2, 5}}}, {{{2, 4}, {2, 1}, {2, 5}}}};
    const auto faces = faces_of(fan);
    // Nothing changed, so every triangle stays.
    auto same = refresh_mesh_triangles(before, faces, before);
    ASSERT_TRUE(same) << same.error().detail;
    EXPECT_EQ(same->size(), 5U);
    EXPECT_DOUBLE_EQ(covered_area(before, *same), 20);

    auto inside = before;
    inside.erase(inside.begin() + 4);
    const auto closed = refresh_mesh_triangles(before, faces, inside);
    ASSERT_TRUE(closed) << closed.error().detail;
    EXPECT_EQ(closed->size(), 3U);
    EXPECT_DOUBLE_EQ(covered_area(inside, *closed), 20);

    auto rim = before;
    rim.erase(rim.begin() + 5);
    const auto shorter = refresh_mesh_triangles(before, faces, rim);
    ASSERT_TRUE(shorter) << shorter.error().detail;
    EXPECT_EQ(shorter->size(), 4U);
    EXPECT_DOUBLE_EQ(covered_area(rim, *shorter), 16);

    // A mirrored mesh keeps its clockwise triangles.
    auto turned = faces;
    for (auto& face : turned) std::swap(face.vertices[1], face.vertices[2]);
    const auto mirrored = refresh_mesh_triangles(before, turned, inside);
    ASSERT_TRUE(mirrored);
    EXPECT_DOUBLE_EQ(covered_area(inside, *mirrored), -20);

    const auto two = std::vector{before[0], before[1]};
    EXPECT_FALSE(refresh_mesh_triangles(before, faces, two));
    EXPECT_FALSE(refresh_mesh_triangles(before, faces, {}));
}

TEST(Deformation, RefreshedTrianglesFollowMovedPointsAndKeepEdges) {
    const auto before = at_places({{0, 0}, {6, 0}, {6, 4}, {0, 4}, {2, 2}, {4, 2}});
    const std::vector<Corners> start{{{{2, 1}, {2, 2}, {2, 6}}}, {{{2, 1}, {2, 6}, {2, 5}}}, {{{2, 2}, {2, 3}, {2, 6}}},
                                     {{{2, 3}, {2, 4}, {2, 5}}}, {{{2, 3}, {2, 5}, {2, 6}}}, {{{2, 4}, {2, 1}, {2, 5}}}};
    const auto faces = faces_of(start);
    // Both inside points trade places. The old triangles would overlap.
    auto moved = before;
    std::swap(moved[4].position, moved[5].position);
    const auto followed = refresh_mesh_triangles(before, faces, moved);
    ASSERT_TRUE(followed) << followed.error().detail;
    EXPECT_DOUBLE_EQ(covered_area(moved, *followed), 24);
    EXPECT_TRUE(joined(*followed, 5, 2));

    const std::array<std::array<MeshVertexId, 2>, 1> diagonal{{{{{2, 5}, {2, 2}}}}};
    const auto kept = refresh_mesh_triangles(before, faces, before, diagonal);
    ASSERT_TRUE(kept) << kept.error().detail;
    EXPECT_TRUE(joined(*kept, 5, 2));
    EXPECT_DOUBLE_EQ(covered_area(before, *kept), 24);
    const std::array<std::array<MeshVertexId, 2>, 2> crossing{{{{{2, 5}, {2, 2}}}, {{{2, 1}, {2, 6}}}}};
    EXPECT_FALSE(refresh_mesh_triangles(before, faces, before, crossing));

    const auto refused = [&](std::size_t point, Vector2 place) {
        auto changed = before;
        changed[point].position = place;
        return !refresh_mesh_triangles(before, faces, changed).has_value();
    };
    EXPECT_TRUE(refused(4, {7, 2}));  // Outside.
    EXPECT_TRUE(refused(4, {3, 0}));  // On the outline.
    EXPECT_TRUE(refused(4, {4, 2}));  // On the other point.
    EXPECT_TRUE(refused(0, {7, 2}));  // The outline crosses itself.
    EXPECT_TRUE(refused(4, {std::numeric_limits<double>::quiet_NaN(), 2}));
}

TEST(Deformation, MeshUvMapContinuesOutsideTheMesh) {
    auto vertices = at_places({{0, 0}, {4, 0}, {4, 4}, {0, 4}});
    for (auto& vertex : vertices) vertex.uv = {vertex.position.x / 4, 1 - vertex.position.y / 4};
    vertices[3].uv = {0, 0.5};
    const auto faces = faces_of({{{{2, 1}, {2, 2}, {2, 3}}}, {{{2, 1}, {2, 3}, {2, 4}}}});
    const auto at = [&](Vector2 place) {
        const auto map = mesh_uv_map(vertices, faces, place);
        return map ? map->local_to_world(place) : Vector2{-9, -9};
    };
    EXPECT_EQ(at({3, 1}), (Vector2{0.75, 0.75}));
    EXPECT_EQ(at({6, 2}), (Vector2{1.5, 0.5}));   // Continues the lower triangle.
    EXPECT_EQ(at({0, 2}), (Vector2{0, 0.75}));    // The other triangle has a map of its own.
    EXPECT_FALSE(mesh_uv_map(vertices, {}, {1, 1}));
}

TEST(Deformation, RefreshedTrianglesKeepHolesAndParts) {
    // A square ring and a separate triangle.
    const auto before = at_places({{0, 0}, {6, 0}, {6, 6}, {0, 6}, {2, 2}, {4, 2}, {4, 4}, {2, 4}, {8, 0}, {10, 0}, {8, 2}});
    std::vector<Corners> start;
    for (std::uint64_t i = 0; i < 4; ++i) {
        const auto next = (i + 1) % 4;
        start.push_back({{{2, i + 1}, {2, next + 1}, {2, next + 5}}});
        start.push_back({{{2, i + 1}, {2, next + 5}, {2, i + 5}}});
    }
    start.push_back({{{2, 9}, {2, 10}, {2, 11}}});
    const auto faces = faces_of(start);
    const auto same = refresh_mesh_triangles(before, faces, before);
    ASSERT_TRUE(same) << same.error().detail;
    EXPECT_DOUBLE_EQ(covered_area(before, *same), 34);
    auto smaller = before;
    smaller.erase(smaller.begin() + 7);
    const auto three = refresh_mesh_triangles(before, faces, smaller);
    ASSERT_TRUE(three) << three.error().detail;
    EXPECT_DOUBLE_EQ(covered_area(smaller, *three), 36);
    // The hole closes when fewer than three of its points remain, and they become points inside.
    smaller.erase(smaller.begin() + 6);
    const auto filled = refresh_mesh_triangles(before, faces, smaller);
    ASSERT_TRUE(filled) << filled.error().detail;
    EXPECT_DOUBLE_EQ(covered_area(smaller, *filled), 38);
    const std::vector ring_only(before.begin(), before.begin() + 8);
    const auto alone = refresh_mesh_triangles(before, faces, ring_only);
    ASSERT_TRUE(alone);
    EXPECT_DOUBLE_EQ(covered_area(ring_only, *alone), 32);
    // A part may not be dragged over the hole or the other part.
    auto over = before;
    for (std::size_t i = 8; i < 11; ++i) over[i].position.x -= 5.5;
    EXPECT_FALSE(refresh_mesh_triangles(before, faces, over));
}

TEST(Deformation, RefreshedTrianglesStayValidForManyPoints) {
    std::vector<MeshVertex> before;
    const std::size_t side = 40;
    for (std::size_t y = 0; y < side; ++y)
        for (std::size_t x = 0; x < side; ++x)
            before.push_back({{2, before.size() + 1}, {static_cast<double>(x), static_cast<double>(y)}, {}, {}});
    std::vector<Corners> grid;
    for (std::size_t y = 0; y + 1 < side; ++y)
        for (std::size_t x = 0; x + 1 < side; ++x) {
            const auto a = y * side + x + 1;
            grid.push_back({{{2, a}, {2, a + 1}, {2, a + side + 1}}});
            grid.push_back({{{2, a}, {2, a + side + 1}, {2, a + side}}});
        }
    const auto faces = faces_of(grid);
    const auto same = refresh_mesh_triangles(before, faces, before);
    ASSERT_TRUE(same) << same.error().detail;
    // Both diagonals of a square are equally good. The one that was there stays.
    auto sorted = [](std::vector<Corners> list) {
        for (auto& face : list) std::ranges::sort(face);
        std::ranges::sort(list);
        return list;
    };
    EXPECT_EQ(sorted(*same), sorted(grid));

    std::uint32_t state = 7;
    const auto random = [&] {
        state = state * 1664525U + 1013904223U;
        return static_cast<double>(state >> 8) / 16777216.0;
    };
    auto moved = before;
    for (std::size_t y = 1; y + 1 < side; ++y)
        for (std::size_t x = 1; x + 1 < side; ++x)
            moved[y * side + x].position = {1 + random() * (side - 3), 1 + random() * (side - 3)};
    const auto scattered = refresh_mesh_triangles(before, faces, moved);
    ASSERT_TRUE(scattered) << scattered.error().detail;
    EXPECT_EQ(scattered->size(), grid.size());
    EXPECT_NEAR(covered_area(moved, *scattered), 39.0 * 39.0, 1e-6);
    MeshGeometry geometry{{1, 1}, 1, moved, faces_of(*scattered)};
    const auto compiled = compile_mesh(geometry, {}, {});
    EXPECT_TRUE(compiled) << compiled.error().detail;
}

TEST(Deformation, AlphaMeshPreservesSampledHolesAndIslands) {
    std::vector<std::uint8_t> rgba(5 * 5 * 4);
    for (unsigned y = 0; y < 3; ++y)
        for (unsigned x = 0; x < 3; ++x)
            if (x != 1 || y != 1) rgba[(y * 5 + x) * 4 + 3] = 255;
    rgba[(4 * 5 + 4) * 4 + 3] = 180;
    const auto make = [&](bool hull, std::uint8_t threshold = 128) {
        return mesh_from_alpha(rgba, 5, 5, {0, 0, 1, 1}, 5, threshold, hull);
    };
    const auto trace = make(false);
    ASSERT_TRUE(trace) << trace.error().detail;
    EXPECT_EQ(trace->triangles.size(), 18);
    EXPECT_EQ(*trace, *make(false));
    EXPECT_EQ(make(false, 200)->triangles.size(), 16);
    auto geometry = *trace;
    geometry.id = {1, 1};
    EXPECT_TRUE(compile_mesh(geometry, {}, {}));
    const auto hull = make(true);
    ASSERT_TRUE(hull) << hull.error().detail;
    EXPECT_LT(hull->triangles.size(), trace->triangles.size());
    EXPECT_EQ(*hull, *make(true));
    geometry = *hull;
    geometry.id = {1, 1};
    EXPECT_TRUE(compile_mesh(geometry, {}, {}));

    rgba.assign(rgba.size(), 0);
    EXPECT_FALSE(make(false));
    EXPECT_FALSE(mesh_from_alpha(rgba, 5, 5, {0, 0, 0, 1}, 5, 128, false));
}

TEST(Deformation, TracedOutlineIsFilledInEvenRows) {
    // A solid square with a hole.
    constexpr unsigned size = 64;
    std::vector<std::uint8_t> rgba(std::size_t{size} * size * 4);
    for (unsigned y = 4; y < 60; ++y)
        for (unsigned x = 4; x < 60; ++x)
            if (x < 24 || x >= 40 || y < 24 || y >= 40) rgba[(std::size_t{y} * size + x) * 4 + 3] = 255;
    const auto make = [&](bool inner) { return mesh_from_alpha(rgba, size, size, {0, 0, 1, 1}, 8, 128, false, inner); };
    const auto full = make(true), outline = make(false);
    ASSERT_TRUE(full && outline);
    EXPECT_LT(outline->vertices.size(), full->vertices.size());
    EXPECT_EQ(*outline, *make(false));
    std::map<std::pair<MeshVertexId, MeshVertexId>, int> uses;
    const auto count = [&](const std::vector<MeshTriangle>& triangles) {
        uses.clear();
        for (const auto& face : triangles)
            for (std::size_t i = 0; i < 3; ++i) ++uses[std::minmax(face.vertices[i], face.vertices[(i + 1) % 3])];
        return std::ranges::count_if(uses, [](const auto& use) { return use.second == 1; });
    };
    const auto rim = count(full->triangles);
    EXPECT_EQ(count(outline->triangles), rim);
    // Every point that is left lies on the outline or on the hole.
    EXPECT_EQ(static_cast<std::size_t>(rim), outline->vertices.size());

    const auto points = mesh_fill_points(outline->vertices, outline->triangles, 8);
    ASSERT_GT(points.size(), 8U);
    EXPECT_GT(mesh_fill_points(outline->vertices, outline->triangles, 16).size(), points.size());
    auto vertices = outline->vertices;
    for (const auto point : points) {
        EXPECT_TRUE(point.x < 0.375 || point.x > 0.625 || point.y < 0.375 || point.y > 0.625);
        vertices.push_back({{9, vertices.size() + 1}, point, {}, {}});
    }
    const auto filled = refresh_mesh_triangles(outline->vertices, outline->triangles, vertices);
    ASSERT_TRUE(filled) << filled.error().detail;
    EXPECT_EQ(count(faces_of(*filled)), rim);
    MeshGeometry geometry{{1, 1}, 1, vertices, faces_of(*filled)};
    EXPECT_TRUE(compile_mesh(geometry, {}, {}));
    // The mesh is full now.
    EXPECT_LT(mesh_fill_points(vertices, geometry.triangles, 8).size(), points.size() / 4 + 1);
    EXPECT_TRUE(mesh_fill_points({}, {}, 8).empty());

    const auto shares = mesh_shares(outline->vertices, outline->triangles, {-5, 0.5});
    ASSERT_TRUE(shares);
    double sum = 0;
    for (const auto& [id, share] : *shares) {
        EXPECT_GE(share, 0);
        sum += share;
    }
    EXPECT_NEAR(sum, 1, 1e-12);
}

TEST(Deformation, CoarseAlphaMeshCoversEveryVisiblePixel) {
    // A thin diagonal misses the center of most cells of a coarse grid.
    constexpr unsigned size = 30;
    std::vector<std::uint8_t> rgba(std::size_t{size} * size * 4);
    for (unsigned i = 0; i < size; ++i) rgba[(std::size_t{i} * size + (i + 3) % size) * 4 + 3] = 255;
    for (const bool flipped : {false, true})
        for (const bool hull : {false, true}) {
            const std::array<double, 4> crop = flipped ? std::array{1., 1., 0., 0.} : std::array{0., 0., 1., 1.};
            const auto mesh = mesh_from_alpha(rgba, size, size, crop, 4, 128, hull);
            ASSERT_TRUE(mesh) << mesh.error().detail;
            const auto uv = [&](MeshVertexId id) { return std::ranges::find(mesh->vertices, id, &MeshVertex::id)->uv; };
            for (unsigned i = 0; i < size; ++i) {
                Vector2 pixel{((i + 3) % size + 0.5) / size, (i + 0.5) / size};
                if (flipped) pixel = {1 - pixel.x, 1 - pixel.y};
                EXPECT_TRUE(std::ranges::any_of(mesh->triangles, [&](const MeshTriangle& triangle) {
                    int left = 0, right = 0;
                    for (std::size_t corner = 0; corner < 3; ++corner) {
                        const auto a = uv(triangle.vertices[corner]), b = uv(triangle.vertices[(corner + 1) % 3]);
                        const auto side = (b.x - a.x) * (pixel.y - a.y) - (b.y - a.y) * (pixel.x - a.x);
                        left += side > 1e-12;
                        right += side < -1e-12;
                    }
                    return !left || !right;
                })) << "pixel " << i << " hull " << hull << " flipped " << flipped;
            }
        }
}

TEST(Deformation, TraceFollowsTheOutlineOfAnImage) {
    constexpr unsigned size = 180;
    const auto make = [&](const auto& visible) {
        std::vector<std::uint8_t> rgba(std::size_t{size} * size * 4);
        for (unsigned y = 0; y < size; ++y)
            for (unsigned x = 0; x < size; ++x)
                rgba[(std::size_t{y} * size + x) * 4 + 3] = visible(static_cast<double>(x), static_cast<double>(y)) ? 255 : 0;
        return rgba;
    };
    const auto disc = [](double x, double y, double cx, double cy, double r) { return std::hypot(x - cx, y - cy) < r; };
    struct Case { std::vector<std::uint8_t> pixels; std::size_t borders; double most_empty; };
    const std::vector<Case> cases{
        // A limb across the image, a ring with an island, a comb that touches the edge, and two separate parts.
        {make([&](double x, double y) { return std::abs(x - y) < 24 && x + y > 40 && x + y < 320; }), 1, 0.35},
        {make([&](double x, double y) { return (disc(x, y, 90, 90, 80) && !disc(x, y, 90, 90, 40)) || disc(x, y, 90, 90, 14); }), 3, 0.35},
        {make([&](double x, double y) { return y > 120 || (y > 20 && static_cast<int>(x) % 60 < 30); }), 1, 0.35},
        {make([&](double x, double y) { return disc(x, y, 45, 45, 35) || disc(x, y, 130, 130, 45); }), 2, 0.35}};
    // One number for all results. It must be the same with every compiler.
    std::uint64_t checksum = 14695981039346656037U;
    const auto digest = [&](std::uint64_t value) { checksum = (checksum ^ value) * 1099511628211U; };
    for (std::size_t index = 0; index < cases.size(); ++index) {
        const auto& sample = cases[index];
        std::size_t fewer = 0;
        for (const unsigned detail : {2U, 8U, 20U, 64U}) {
            SCOPED_TRACE(testing::Message() << "case " << index << " detail " << detail);
            const auto mesh = mesh_from_alpha(sample.pixels, size, size, {0, 0, 1, 1}, detail, 128, false);
            ASSERT_TRUE(mesh) << mesh.error().detail;
            EXPECT_EQ(*mesh, *mesh_from_alpha(sample.pixels, size, size, {0, 0, 1, 1}, detail, 128, false));
            EXPECT_GT(mesh->vertices.size(), fewer);
            fewer = mesh->vertices.size();
            for (const auto& vertex : mesh->vertices) {
                digest(static_cast<std::uint64_t>(std::llround(vertex.uv.x * size * 16)));
                digest(static_cast<std::uint64_t>(std::llround(vertex.uv.y * size * 16)));
            }
            for (const auto& triangle : mesh->triangles)
                for (const auto corner : triangle.vertices) digest(corner.sequence);
            auto compiled = *mesh;
            compiled.id = {1, 1};
            EXPECT_TRUE(compile_mesh(compiled, {}, {}));

            std::map<MeshVertexId, Vector2> uv;
            for (const auto& vertex : mesh->vertices) {
                EXPECT_TRUE(vertex.uv.x >= 0 && vertex.uv.x <= 1 && vertex.uv.y >= 0 && vertex.uv.y <= 1);
                uv.emplace(vertex.id, vertex.uv);
            }
            std::vector<std::uint8_t> covered(std::size_t{size} * size);
            std::map<std::pair<MeshVertexId, MeshVertexId>, int> sides;
            double area = 0;
            for (const auto& triangle : mesh->triangles) {
                const std::array corner{uv.at(triangle.vertices[0]), uv.at(triangle.vertices[1]), uv.at(triangle.vertices[2])};
                const auto turn = [](Vector2 a, Vector2 b, Vector2 at) {
                    return (b.x - a.x) * (at.y - a.y) - (b.y - a.y) * (at.x - a.x);
                };
                // The same direction as the triangles of the exact grid.
                EXPECT_LT(turn(corner[0], corner[1], corner[2]), 0);
                area -= turn(corner[0], corner[1], corner[2]) / 2;
                for (std::size_t i = 0; i < 3; ++i) ++sides[std::minmax(triangle.vertices[i], triangle.vertices[(i + 1) % 3])];
                const auto [left, right] = std::minmax({corner[0].x, corner[1].x, corner[2].x});
                const auto [top, bottom] = std::minmax({corner[0].y, corner[1].y, corner[2].y});
                for (auto y = static_cast<unsigned>(top * size); y < std::min<double>(size, bottom * size + 1); ++y)
                    for (auto x = static_cast<unsigned>(left * size); x < std::min<double>(size, right * size + 1); ++x) {
                        const Vector2 at{(x + 0.5) / size, (y + 0.5) / size};
                        if (turn(corner[0], corner[1], at) <= 1e-12 && turn(corner[1], corner[2], at) <= 1e-12 &&
                            turn(corner[2], corner[0], at) <= 1e-12) covered[std::size_t{y} * size + x] = 1;
                    }
            }
            std::size_t missed = 0, visible = 0;
            for (std::size_t i = 0; i < covered.size(); ++i)
                if (sample.pixels[i * 4 + 3]) {
                    ++visible;
                    missed += !covered[i];
                }
            EXPECT_EQ(missed, 0);
            // Every side is a border or lies between two triangles, and holes and parts stay apart.
            std::map<MeshVertexId, std::vector<MeshVertexId>> border;
            for (const auto& [side, count] : sides) {
                EXPECT_LE(count, 2);
                if (count != 1) continue;
                border[side.first].push_back(side.second);
                border[side.second].push_back(side.first);
            }
            if (detail < 8) continue;
            EXPECT_LT(area - static_cast<double>(visible) / (size * size), sample.most_empty * area);
            std::size_t loops = 0;
            while (!border.empty()) {
                ++loops;
                std::vector<MeshVertexId> open{border.begin()->first};
                while (!open.empty()) {
                    const auto entry = border.find(open.back());
                    open.pop_back();
                    if (entry == border.end()) continue;
                    open.insert(open.end(), entry->second.begin(), entry->second.end());
                    border.erase(entry);
                }
            }
            EXPECT_EQ(loops, sample.borders);
        }
    }
    EXPECT_EQ(checksum, 4958265425253297166U);
}

TEST(Deformation, TraceKeepsTheGridForSpecksAndExactPixels) {
    // Many separate specks would each become a part. The grid limits the points.
    constexpr unsigned size = 512;
    std::vector<std::uint8_t> rgba(std::size_t{size} * size * 4);
    for (unsigned y = 0; y < size; y += 10)
        for (unsigned x = 0; x < size; x += 10) rgba[(std::size_t{y} * size + x) * 4 + 3] = 255;
    for (const unsigned detail : {2U, 8U, 30U, 64U}) {
        const auto mesh = mesh_from_alpha(rgba, size, size, {0, 0, 1, 1}, detail, 128, false);
        ASSERT_TRUE(mesh) << mesh.error().detail;
        EXPECT_LE(mesh->vertices.size(), (detail + 1) * (detail + 1)) << detail;
    }
    // The same eight pixels give the same grid at every place of an atlas, whatever the crop rounds to.
    const std::vector<std::uint8_t> opaque(std::size_t{100} * 100 * 4, 255);
    for (int at = 0; at <= 92; ++at) {
        const auto mesh = mesh_from_alpha(opaque, 100, 100, {at / 100.0, 0, (at + 8) / 100.0, 0.08}, 8, 128, false);
        ASSERT_TRUE(mesh) << mesh.error().detail;
        EXPECT_EQ(mesh->triangles.size(), 128) << at;
    }
}

TEST(Deformation, BindAndWeightedAffineSkinning) {
    const Transform2D first{{}, {1, 2}};
    const Transform2D second{{-2, 0.5, 0, 3}, {4, 5}};
    const std::array<MeshBindBone, 2> bind{{{{3, 1}, first}, {{3, 2}, second}}};
    const Transform2D mesh_bind{{}, {7, 9}};
    const auto data = triangle();
    const auto mesh = compile_mesh(data, mesh_bind, bind);
    ASSERT_TRUE(mesh) << mesh.error().detail;
    EXPECT_EQ((*mesh)->topology_revision(), 7);
    EXPECT_EQ((*mesh)->vertices()[1].uv, (Vector2{1, 0}));
    EXPECT_EQ((*mesh)->indices()[2], 2);
    std::array<Vector2, 3> result;
    ASSERT_TRUE((*mesh)->skin(std::array{first, second}, result));
    for (std::size_t i = 0; i < result.size(); ++i) {
        const auto expected = mesh_bind.local_to_world(data.vertices[i].position);
        EXPECT_NEAR(result[i].x, expected.x, 1e-12);
        EXPECT_NEAR(result[i].y, expected.y, 1e-12);
    }

    const Transform2D moved = Transform2D{{-1, 0.5, 0, 2}, {12, 0}} * second;
    const std::array<Vector2, 3> offsets{{{1, 2}, {}, {}}};
    ASSERT_TRUE((*mesh)->skin(std::array{first, moved}, result, offsets));
    EXPECT_NEAR(result[0].x, 9.125, 1e-12);
    EXPECT_NEAR(result[0].y, 19.25, 1e-12);
    EXPECT_EQ(result[2], (Vector2{7, 11}));
}

TEST(Deformation, RejectsMalformedTopologyAndInfluences) {
    const std::array<MeshBindBone, 2> bind{{{{3, 1}, {}}, {{3, 2}, {}}}};
    auto data = triangle();
    data.triangles[0].vertices[1] = {2, 7};
    EXPECT_EQ(compile_mesh(data, {}, bind).error().code, ProjectErrorCode::invalid_reference);
    data = triangle();
    data.triangles[0].vertices[1] = data.triangles[0].vertices[0];
    EXPECT_EQ(compile_mesh(data, {}, bind).error().code, ProjectErrorCode::malformed);
    data = triangle();
    auto repeated = data.triangles[0];
    repeated.id = {4, 2};
    std::swap(repeated.vertices[0], repeated.vertices[1]);
    data.triangles.push_back(repeated);
    EXPECT_EQ(compile_mesh(data, {}, bind).error().code, ProjectErrorCode::duplicate);
    data = triangle();
    data.vertices[0].uv.x = std::numeric_limits<double>::quiet_NaN();
    EXPECT_EQ(compile_mesh(data, {}, bind).error().code, ProjectErrorCode::malformed);
    data = triangle();
    data.vertices[0].influences = {{{3, 1}, 0}};
    EXPECT_EQ(compile_mesh(data, {}, bind).error().code, ProjectErrorCode::malformed);
    data.vertices[0].influences = {{{3, 4}, 1}};
    EXPECT_EQ(compile_mesh(data, {}, bind).error().code, ProjectErrorCode::invalid_reference);
}
TEST(Deformation, RejectsRestIntersectionsAndAllowsAnimatedOverlap) {
    auto data = triangle();
    for (auto& vertex : data.vertices)
        vertex.influences.clear();
    data.vertices.push_back({{2, 4}, {2, 2}, {}, {}});
    data.triangles.push_back({{4, 2}, {{{2, 2}, {2, 4}, {2, 3}}}});
    const auto joined = compile_mesh(data, {}, {});
    ASSERT_TRUE(joined);
    std::array<Vector2, 4> output, offsets{};
    offsets[3] = {-2, -2};
    EXPECT_TRUE((*joined)->skin({}, output, offsets));
    EXPECT_EQ(output[3], output[0]);

    data.vertices[3].position = {0.5, 0.5};
    EXPECT_FALSE(compile_mesh(data, {}, {}));
    data = triangle();
    for (auto& vertex : data.vertices) vertex.influences.clear();
    data.vertices.insert(data.vertices.end(), {
        {{2, 4}, {0.25, 0.25}, {}, {}},
        {{2, 5}, {0.75, 0.25}, {}, {}},
        {{2, 6}, {0.25, 0.75}, {}, {}}});
    data.triangles.push_back({{4, 2}, {{{2, 4}, {2, 5}, {2, 6}}}});
    EXPECT_FALSE(compile_mesh(data, {}, {}));
    data.vertices[3].position = {2, 0};
    data.vertices[4].position = {3, 0};
    data.vertices[5].position = {3, 1};
    EXPECT_TRUE(compile_mesh(data, {}, {}));
}

struct WeightCopyFixture {
    const ObjectId rig{1, 1}, source_mesh{1, 2}, target_mesh{1, 3}, source_attachment{1, 4}, target_attachment{1, 5};
    const ObjectId a{1, 6}, b{1, 7}, c{1, 8};
    const MeshVertexId s1{2, 1}, s2{2, 2}, s3{2, 3}, t1{3, 1}, t2{3, 2}, t3{3, 3};
    const std::array<MeshVertexId, 2> selection{t2, t1};
    const std::array<WeightCopyPair, 2> pairs{{{s2, t2}, {s1, t1}}};
    MeshDefinition source, target;

    WeightCopyFixture() {
        source.topology_revision = 5;
        target.topology_revision = 11;
        source.bones = {{a, {}}, {b, {{}, {4, 0}}}, {c, {}}};
        target.bones = {source.bones[2], source.bones[0], source.bones[1]};
        target.mesh_to_bind = {{2, 1, 0, 1}, {-2, 8}};
        source.vertices = {{s2, {2, 0}, {1, 0}, {{b, 1}}}, {s3, {0, 2}, {0, 1}, {}},
                           {s1, {0, 0}, {}, {{a, 0.25}, {c, 0}, {b, 0.75}}}};
        target.vertices = {{t3, {0, 1}, {0.1, 0.5}, {{b, 0.5}, {a, 0.5}}},
                           {t1, {0, 0}, {0.1, 0.2}, {{a, 1}, {c, 0}}},
                           {t2, {1, 0}, {0.4, 0.2}, {{a, 1}}}};
        source.triangles = {{{4, 1}, {s1, s2, s3}}};
        target.triangles = {{{5, 9}, {t2, t3, t1}}};
    }

    [[nodiscard]] WeightCopyEndpoint from() const { return {rig, source_attachment, source_mesh, source}; }
    [[nodiscard]] WeightCopyEndpoint to() const { return {rig, target_attachment, target_mesh, target}; }
    [[nodiscard]] ProjectResult<EditMeshVertices> plan(std::span<const ObjectId> locks = {}) const {
        return plan_weight_copy(from(), to(), selection, pairs, locks);
    }
};

struct WeightProjectionFixture {
    ObjectId a{1, 6}, b{1, 7};
    MeshDefinition source, target;
    MeshVertexId s1{2, 1}, s2{2, 2}, s3{2, 3};
    MeshVertexId t1{3, 1}, t2{3, 2}, t3{3, 3};
    WeightProjectionPlacement source_placement{}, target_placement{};

    WeightProjectionFixture() {
        source.bones = {{a, {}}, {b, {}}};
        target.bones = {source.bones[1], source.bones[0]};
        source.vertices = {{s1, {0, 0}, {}, {{a, 1}}}, {s2, {2, 0}, {}, {{b, 1}}},
                           {s3, {0, 2}, {}, {{a, 1}}}};
        target.vertices = {{t1, {0, 0}, {}, {{b, 1}}}, {t2, {1, 0}, {}, {{b, 1}}},
                           {t3, {0, 1}, {}, {{b, 1}}}};
        source.triangles = {{{4, 1}, {s1, s2, s3}}};
        target.triangles = {{{5, 1}, {t1, t2, t3}}};
        target.topology_revision = 9;
    }

    [[nodiscard]] ProjectResult<EditMeshVertices> plan(std::span<const MeshVertexId> selection,
            std::span<const ObjectId> locks = {}) const {
        return plan_weight_projection({{1, 1}, {1, 2}, {1, 3}, source}, source_placement,
                                      {{1, 1}, {1, 4}, {1, 5}, target}, target_placement, selection, locks);
    }
};

TEST(Deformation, WeightProjectionBarycentricsAlignmentReflectionAndExactLocks) {
    WeightProjectionFixture f;
    const std::array selection{f.t1};
    f.target.mesh_to_bind.translation = {0.5, 0.5};
    auto result = f.plan(selection);
    ASSERT_TRUE(result) << result.error().detail;
    ASSERT_EQ(result->edits.size(), 1U);
    EXPECT_EQ(result->topology_revision, 9U);
    EXPECT_EQ(result->edits[0].vertex, f.t1);
    EXPECT_EQ(*result->edits[0].influences, (std::vector<MeshInfluence>{{f.a, 0.75}, {f.b, 0.25}}));

    const std::array lock{f.b};
    f.target.vertices[0].influences = {{f.a, 0.875}, {f.b, 0.125}};
    result = f.plan(selection, lock);
    ASSERT_TRUE(result) << result.error().detail;
    EXPECT_TRUE(result->edits.empty());
    f.target.vertices[0].influences = {{f.a, 0.5}, {f.b, 0.125}};
    result = f.plan(selection, lock);
    ASSERT_TRUE(result && result->edits.size() == 1);
    EXPECT_EQ(*result->edits[0].influences, (std::vector<MeshInfluence>{{f.a, 0.875}, {f.b, 0.125}}));

    f.target.mesh_to_bind.linear = {2, 0, 0, 1};
    f.target_placement = {{{}, {0.125, 0}}, Transform2D{{}, {0.125, 0}}};
    result = f.plan(selection);
    ASSERT_TRUE(result && result->edits.size() == 1);
    EXPECT_EQ(*result->edits[0].influences, (std::vector<MeshInfluence>{{f.a, 0.5}, {f.b, 0.5}}));
    f.target_placement = {};
    f.target.mesh_to_bind.linear = {-1, 0.25, 0, 1};
    result = f.plan(selection);
    ASSERT_TRUE(result && result->edits.size() == 1);
    EXPECT_EQ(*result->edits[0].influences, (std::vector<MeshInfluence>{{f.a, 0.75}, {f.b, 0.25}}));

    f.target.vertices[0].influences = {{f.a, 1}, {f.b, 0}};
    result = f.plan(selection, lock);
    ASSERT_TRUE(result) << result.error().detail;
    EXPECT_TRUE(result->edits.empty());
    f.target.vertices[0].influences = {{f.a, 0.5}};
    result = f.plan(selection, lock);
    ASSERT_TRUE(result && result->edits.size() == 1);
    EXPECT_EQ(*result->edits[0].influences, (std::vector<MeshInfluence>{{f.a, 1}}));
    f.target.vertices[0].influences = {{f.a, 1}, {f.b, 1.125}};
    EXPECT_FALSE(f.plan(selection, lock));
    f.target.bones[0].world.translation = {1, 0};
    EXPECT_FALSE(f.plan(selection));
}

TEST(Deformation, WeightProjectionPreservesSubnormalMassUntilLockNormalization) {
    WeightProjectionFixture f;
    const double tiny = std::numeric_limits<double>::denorm_min();
    f.source.vertices[0].influences = {{f.a, 1}, {f.b, tiny}};
    f.source.vertices[1].influences = {{f.b, tiny}, {f.a, 1}};
    f.target.mesh_to_bind.translation = {1, 0};
    const std::array selection{f.t1};
    const auto unlocked = f.plan(selection);
    ASSERT_TRUE(unlocked) << unlocked.error().detail;
    ASSERT_EQ(unlocked->edits.size(), 1U);
    EXPECT_EQ(*unlocked->edits[0].influences, (std::vector<MeshInfluence>{{f.a, 1}, {f.b, tiny}}));

    f.source.vertices[0].influences = {{f.a, 2}, {f.b, tiny}};
    f.target.mesh_to_bind.translation = {};
    f.target.vertices[0].influences = {{f.b, 0.5}, {f.a, 0.125}};
    const std::array locks{f.a};
    const auto locked = f.plan(selection, locks);
    ASSERT_TRUE(locked) << locked.error().detail;
    ASSERT_EQ(locked->edits.size(), 1U);
    EXPECT_EQ(*locked->edits[0].influences, (std::vector<MeshInfluence>{{f.a, 0.125}, {f.b, 0.875}}));
}

TEST(Deformation, WeightProjectionAcceptsPositiveBarycentricBelowBinary64Range) {
    WeightProjectionFixture f;
    f.source.vertices[1].position = {4, 0};
    f.source.vertices[2].position = {0, 4};
    f.source.vertices[1].influences = {{f.a, 1}};
    f.target.mesh_to_bind.translation = {std::numeric_limits<double>::denorm_min(), 0};
    const auto covered = f.plan(std::array{f.t1});
    ASSERT_TRUE(covered) << covered.error().detail;
    ASSERT_EQ(covered->edits.size(), 1U);
    EXPECT_EQ(*covered->edits[0].influences, (std::vector<MeshInfluence>{{f.a, 1}}));

    f.source.vertices[1].influences.clear();
    const auto mixed = f.plan(std::array{f.t1});
    ASSERT_FALSE(mixed);
    EXPECT_NE(mixed.error().detail.find("mixes rigid and weighted"), std::string::npos);
}

TEST(Deformation, WeightProjectionRoundsFinalQuotientFromExactRemainder) {
    WeightProjectionFixture f;
    const double q = std::numeric_limits<double>::denorm_min();
    f.source.vertices[1].influences = {{f.a, 1}, {f.b, q}};
    f.source.vertices[2].position = {-1, 2};
    f.target.vertices[0].position = {1, 4 * q};
    f.target.vertices[1].position = {2, 0};
    const std::array selection{f.t1};
    const std::vector<MeshInfluence> minimum{{f.a, 1}, {f.b, q}};
    for (const int mode : {FE_TONEAREST, FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO}) {
        SCOPED_TRACE(mode);
        const int original = std::fegetround();
        ASSERT_EQ(std::fesetround(mode), 0);
        const auto result = f.plan(selection);
        const int restored = std::fegetround();
        ASSERT_EQ(std::fesetround(original), 0);
        EXPECT_EQ(restored, mode);
        ASSERT_TRUE(result) << result.error().detail;
        ASSERT_EQ(result->edits.size(), 1U);
        EXPECT_EQ(*result->edits[0].influences, minimum);
    }

    f.target.vertices[0].position = {1, 0}; // B is strictly below q/2 after source normalization.
    const auto below_midpoint = f.plan(selection);
    ASSERT_FALSE(below_midpoint);
    EXPECT_NE(below_midpoint.error().detail.find("unlocked mass"), std::string::npos);
    f.target.vertices[0].influences = {{f.a, 0.125}, {f.b, 0.5}};
    const auto redistributed = f.plan(selection, std::array{f.a});
    ASSERT_TRUE(redistributed && redistributed->edits.size() == 1);
    EXPECT_EQ(*redistributed->edits[0].influences, (std::vector<MeshInfluence>{{f.a, 0.125}, {f.b, 0.875}}));

    f.source.vertices[1].influences = {{f.b, 1}};
    for (const auto [x, expected] : std::array{
             std::pair{0.0, 0.0}, std::pair{3 * q, 2 * q}, std::pair{5 * q, 2 * q}}) {
        SCOPED_TRACE(x);
        f.target.vertices[0].position = {x, 0};
        auto row = std::vector<MeshInfluence>{{f.a, 1}};
        if (expected > 0) row.push_back({f.b, expected});
        const auto result = f.plan(selection);
        ASSERT_TRUE(result && result->edits.size() == 1);
        EXPECT_EQ(*result->edits[0].influences, row);
    }
    f.target.vertices[0].position = {q, 0}; // The exact q/2 tie rounds to even zero.
    const auto tie_to_zero = f.plan(selection);
    ASSERT_FALSE(tie_to_zero);
    EXPECT_NE(tie_to_zero.error().detail.find("unlocked mass"), std::string::npos);

    f.source.vertices[1].position = {3, 0};
    f.target.vertices[0].position = {1, 0};
    const auto thirds = f.plan(selection);
    ASSERT_TRUE(thirds && thirds->edits.size() == 1);
    EXPECT_EQ(*thirds->edits[0].influences,
              (std::vector<MeshInfluence>{{f.a, 0x1.5555555555555p-1}, {f.b, 0x1.5555555555555p-2}}));
}

TEST(Deformation, WeightProjectionExactNoOpIgnoresOrderAndPreservesLockedZero) {
    WeightProjectionFixture f;
    const ObjectId c{1, 8};
    f.source.bones.push_back({c, {}});
    f.target.bones.push_back({c, {}});
    f.target.mesh_to_bind.translation = {0.5, 0.5};
    f.target.vertices[0].influences = {{c, 0}, {f.b, 0.25}, {f.a, 0.75}};
    const std::array selection{f.t1};
    const std::array locks{c};
    const auto no_op = f.plan(selection, locks);
    ASSERT_TRUE(no_op) << no_op.error().detail;
    EXPECT_TRUE(no_op->edits.empty());

    const auto unlocked = f.plan(selection);
    ASSERT_TRUE(unlocked) << unlocked.error().detail;
    ASSERT_EQ(unlocked->edits.size(), 1U);
    EXPECT_EQ(*unlocked->edits[0].influences, (std::vector<MeshInfluence>{{f.a, 0.75}, {f.b, 0.25}}));
}

TEST(Deformation, WeightProjectionRejectsSingularCompositionAndRoundedCollapseOnEitherEndpoint) {
    const double d = std::ldexp(1.0, -30);
    const double shift = std::ldexp(1.0, 54);
    for (const bool source_fails : {false, true}) {
        WeightProjectionFixture f;
        auto& mesh = source_fails ? f.source : f.target;
        auto& placement = source_fails ? f.source_placement : f.target_placement;
        const std::array selection{f.t1};
        placement.attachment.linear = {1, 1, 0, d};
        mesh.mesh_to_bind.linear = {1, 1, 1, 1 + d};
        ASSERT_TRUE(placement.attachment.inverse() && mesh.mesh_to_bind.inverse());
        const auto singular = f.plan(selection);
        ASSERT_FALSE(singular);
        EXPECT_NE(singular.error().detail.find("composed transform"), std::string::npos);

        placement = {};
        f.source.vertices[1].position = {1, 0};
        f.source.vertices[2].position = {0, 1};
        mesh.mesh_to_bind = {{}, {shift, 0}};
        auto& valid = source_fails ? f.target : f.source;
        valid.mesh_to_bind = {{8, 0, 0, 8}, {shift, 0}};
        const auto collapsed = f.plan(selection);
        ASSERT_FALSE(collapsed);
        EXPECT_NE(collapsed.error().detail.find("collapsed"), std::string::npos);
    }
}

TEST(Deformation, WeightProjectionRoundsProductsBeforeTranslationsAndRestoresRoundingMode) {
    const double d = std::ldexp(1.0, -27);
    ASSERT_EQ(std::fma(1 - d, 1 + d, -1), -std::ldexp(1.0, -54));
    for (const bool composed : {false, true}) {
        WeightProjectionFixture f;
        f.source.vertices[1].position = {4, 0};
        f.source.vertices[2].position = {0, 4};
        f.source.vertices[1].influences = {{f.a, 1}};
        f.target.mesh_to_bind = {{1 - d, 0, 0, 1}, {-1, 0}};
        f.target.vertices[0].position = {composed ? 0 : 1 + d, 0};
        f.target.vertices[1].position = {composed ? 1.0 : 2.0, 0};
        f.target.vertices[2].position = {composed ? 1.0 : 2.0, 1};
        if (composed) f.target_placement.attachment.translation = {1 + d, 0};
        const std::array selection{f.t1};
        const int rounding = std::fegetround();
        ASSERT_EQ(std::fesetround(FE_DOWNWARD), 0);
        const auto result = f.plan(selection);
        const int restored = std::fegetround();
        ASSERT_EQ(std::fesetround(rounding), 0);
        EXPECT_EQ(restored, FE_DOWNWARD);
        ASSERT_TRUE(result) << result.error().detail;
        ASSERT_EQ(result->edits.size(), 1U);
        EXPECT_EQ(*result->edits[0].influences, (std::vector<MeshInfluence>{{f.a, 1}}));
    }
}

TEST(Deformation, WeightProjectionCoversSubdivisionAndRejectsHoleAtAllScales) {
    for (const int exponent : {-20, 0, 20}) {
        const double scale = std::ldexp(1.0, exponent);
        WeightProjectionFixture f;
        const MeshVertexId middle{3, 4};
        for (auto& vertex : f.source.vertices) vertex.position = vertex.position * scale;
        f.target.vertices[0].position = {};
        f.target.vertices[0].influences = {};
        f.target.vertices[1].position = {2 * scale, 0};
        f.target.vertices[1].influences = {};
        f.target.vertices[2].position = {0, 2 * scale};
        f.target.vertices[2].influences = {};
        f.target.vertices.push_back({middle, {0.5 * scale, 0.5 * scale}, {}, {}});
        f.target.triangles = {{{5, 1}, {f.t1, f.t2, middle}}, {{5, 2}, {f.t2, f.t3, middle}},
                              {{5, 3}, {f.t3, f.t1, middle}}};
        const auto result = f.plan(std::array{middle, f.t3, f.t2, f.t1});
        ASSERT_TRUE(result) << result.error().detail;
        ASSERT_EQ(result->edits.size(), 4U);
        EXPECT_EQ(*result->edits[0].influences, (std::vector<MeshInfluence>{{f.a, 1}}));
        EXPECT_EQ(*result->edits[1].influences, (std::vector<MeshInfluence>{{f.b, 1}}));
        EXPECT_EQ(*result->edits[2].influences, (std::vector<MeshInfluence>{{f.a, 1}}));
        EXPECT_EQ(*result->edits[3].influences, (std::vector<MeshInfluence>{{f.a, 0.75}, {f.b, 0.25}}));

        const MeshVertexId h1{2, 4}, h2{2, 5}, h3{2, 6};
        f.source.vertices[1].position = {4 * scale, 0};
        f.source.vertices[2].position = {0, 4 * scale};
        for (auto& vertex : f.source.vertices) vertex.influences = {{f.a, 1}};
        f.source.vertices.insert(f.source.vertices.end(), {
            {h1, {scale, scale}, {}, {{f.a, 1}}}, {h2, {2 * scale, scale}, {}, {{f.a, 1}}},
            {h3, {scale, 2 * scale}, {}, {{f.a, 1}}}});
        f.source.triangles = {{{4, 1}, {f.s1, f.s2, h2}}, {{4, 2}, {f.s1, h2, h1}},
                              {{4, 3}, {f.s2, f.s3, h3}}, {{4, 4}, {f.s2, h3, h2}},
                              {{4, 5}, {f.s3, f.s1, h1}}, {{4, 6}, {f.s3, h1, h3}}};
        f.target.vertices[1].position = {4 * scale, 0};
        f.target.vertices[2].position = {0, 4 * scale};
        f.target.triangles = {{{5, 1}, {f.t1, f.t2, f.t3}}};
        for (const auto vertex : {f.t1, f.t2, f.t3}) EXPECT_TRUE(f.plan(std::array{vertex}));
        const auto hole = f.plan(std::array{f.t1, f.t2, f.t3});
        ASSERT_FALSE(hole);
        EXPECT_NE(hole.error().detail.find("selected face"), std::string::npos);
        f.target.vertices.back().position = {1.25 * scale, 1.25 * scale};
        EXPECT_FALSE(f.plan(std::array{f.t1, middle}));
    }
}

TEST(Deformation, WeightProjectionExactBoundaryGapAmbiguityAndRigidClassification) {
    WeightProjectionFixture f;
    const MeshVertexId u{2, 4}, v{2, 5}, w{2, 6};
    const std::array selection{f.t1};
    const std::array edge_selection{f.t1, f.t2};
    f.source.vertices = {{f.s1, {}, {}, {{f.a, 1}}}, {f.s2, {1, 0}, {}, {{f.a, 1}}},
                         {f.s3, {0, 1}, {}, {{f.a, 1}}},
                         {u, {std::nextafter(1.0, 2.0), 0}, {}, {{f.a, 1}}},
                         {v, {2, 0}, {}, {{f.a, 1}}}, {w, {2, 1}, {}, {{f.a, 1}}}};
    f.source.triangles = {{{4, 8}, {f.s1, f.s2, f.s3}}, {{4, 1}, {u, v, w}}};
    f.target.vertices[1].position = {2, 0};
    ASSERT_TRUE(f.plan(selection));
    ASSERT_TRUE(f.plan(std::array{f.t2}));
    const auto gap = f.plan(edge_selection);
    ASSERT_FALSE(gap);
    EXPECT_NE(gap.error().detail.find("selected edge"), std::string::npos);
    f.source.vertices[3].position = {1, 0};
    ASSERT_TRUE(f.plan(edge_selection));

    const double small = std::ldexp(1.0, -42);
    f.source.vertices[3].influences = {{f.a, 1 - small}, {f.b, small}};
    f.target.vertices[0].position = {1, 0};
    auto tie = f.plan(selection);
    ASSERT_TRUE(tie && tie->edits.size() == 1);
    EXPECT_EQ(*tie->edits[0].influences, f.source.vertices[3].influences);
    std::ranges::reverse(f.source.triangles);
    tie = f.plan(selection);
    ASSERT_TRUE(tie && tie->edits.size() == 1);
    EXPECT_EQ(*tie->edits[0].influences, f.source.vertices[3].influences);
    f.source.vertices[3].influences = {{f.b, 1}};
    EXPECT_FALSE(f.plan(selection));
    f.source.vertices[3].influences.clear();
    EXPECT_FALSE(f.plan(selection));
    f.source.vertices[1].influences.clear();
    auto rigid = f.plan(selection);
    ASSERT_TRUE(rigid && rigid->edits.size() == 1);
    EXPECT_TRUE(rigid->edits[0].influences->empty());
    EXPECT_FALSE(f.plan(selection, std::array{f.b}));
    f.target.vertices[0].position = {0.5, 0};
    EXPECT_FALSE(f.plan(selection));
    f.target.vertices[0].position = {0, 1};
    f.target.vertices[2].position = {0, 2};
    EXPECT_TRUE(f.plan(selection)); // The rigid, zero-barycentric corner is excluded.
    f.target.vertices[0].position = {std::numeric_limits<double>::denorm_min() * -1, 1};
    EXPECT_FALSE(f.plan(selection));
}

TEST(Deformation, WeightProjectionSharedEdgeAndSubnormalMappedAreas) {
    WeightProjectionFixture f;
    const MeshVertexId far{2, 4};
    f.source.vertices.push_back({far, {2, 2}, {}, {{f.b, 1}}});
    f.source.triangles.push_back({{4, 2}, {f.s2, far, f.s3}});
    f.target.vertices[0].position = {1, 1};
    f.target.vertices[1].position = {2, 0};
    const std::array selection{f.t1, f.t2};
    const auto seam = f.plan(selection);
    ASSERT_TRUE(seam) << seam.error().detail;
    ASSERT_EQ(seam->edits.size(), 1U);
    EXPECT_EQ(*seam->edits[0].influences, (std::vector<MeshInfluence>{{f.a, 0.5}, {f.b, 0.5}}));

    // The selected triangle spans two source faces with a geometrically shared seam
    // whose endpoints have separate vertex IDs.
    auto split_b = f.source.vertices[1], split_a = f.source.vertices[2];
    split_b.id = {2, 5};
    split_a.id = {2, 6};
    f.source.vertices.push_back(split_b);
    f.source.vertices.push_back(split_a);
    f.source.triangles[1].vertices = {split_b.id, far, split_a.id};
    f.target.vertices[0].position = {};
    f.target.vertices[2].position = {2, 2};
    const auto across = f.plan(std::array{f.t1, f.t2, f.t3});
    ASSERT_TRUE(across) << across.error().detail;
    ASSERT_EQ(across->edits.size(), 1U);
    EXPECT_EQ(*across->edits[0].influences, (std::vector<MeshInfluence>{{f.a, 1}}));

    const double scale = std::ldexp(1.0, -1050);
    WeightProjectionFixture tiny;
    tiny.source_placement.attachment.linear = {scale, 0, 0, scale};
    tiny.target_placement.attachment = {{scale, 0, 0, scale}, {scale / 2, scale / 2}};
    const auto result = tiny.plan(std::array{tiny.t1});
    ASSERT_TRUE(result) << result.error().detail;
    ASSERT_EQ(result->edits.size(), 1U);
    EXPECT_EQ(*result->edits[0].influences, (std::vector<MeshInfluence>{{tiny.a, 0.75}, {tiny.b, 0.25}}));
}

TEST(Deformation, WeightProjectionRejectsMappedOverlapAndLostTJunctionIncidence) {
    for (const double x : {6.0, 10.0}) {
        WeightProjectionFixture f;
        const double y = 16 - x;
        const MeshVertexId u{2, 4}, v{2, 5}, w{2, 6};
        f.source.vertices[1].position = {16, 0};
        f.source.vertices[2].position = {0, 16};
        f.source.vertices.insert(f.source.vertices.end(), {
            {u, {x, y}, {}, {{f.a, 1}}}, {v, {x + 8, y}, {}, {{f.a, 1}}},
            {w, {x, y + 8}, {}, {{f.a, 1}}}});
        f.source.triangles.push_back({{4, 2}, {u, v, w}});
        ASSERT_TRUE(f.plan(std::array{f.t1}));
        f.target.mesh_to_bind = {{8, 0, 0, 8}, {std::ldexp(1.0, 54), 0}};
        f.source.mesh_to_bind.translation = f.target.mesh_to_bind.translation;
        const auto result = f.plan(std::array{f.t1});
        ASSERT_FALSE(result);
        EXPECT_NE(result.error().detail.find("overlap or incidence"), std::string::npos);
    }
}

TEST(Deformation, WeightProjectionChecksLooseVertexEdgeIncidenceOnEitherEndpoint) {
    const double shift = std::ldexp(1.0, 54);
    for (const bool source_fails : {false, true}) {
        for (const double y : {7.0, 8.0}) {
            SCOPED_TRACE(testing::Message() << "source=" << source_fails << " y=" << y);
            WeightProjectionFixture f;
            f.source.vertices[1].position = f.target.vertices[1].position = {8, 0};
            f.source.vertices[2].position = f.target.vertices[2].position = {0, 8};
            auto& mesh = source_fails ? f.source : f.target;
            mesh.vertices.push_back({{6, 1}, {1, y}, {}, {}});
            ASSERT_TRUE(f.plan(std::array{f.t1}));
            f.source_placement.attachment.translation = f.target_placement.attachment.translation = {shift, 0};
            const auto result = f.plan(std::array{f.t1});
            ASSERT_FALSE(result);
            EXPECT_NE(result.error().detail.find("overlap or incidence"), std::string::npos);

            mesh.vertices.back().position = {4, 4}; // This contact survives the translation.
            const auto preserved = f.plan(std::array{f.t1});
            ASSERT_TRUE(preserved && preserved->edits.size() == 1);
            EXPECT_EQ(*preserved->edits[0].influences, (std::vector<MeshInfluence>{{f.a, 1}}));
        }
    }
}

TEST(Deformation, WeightCopyExactRowsByStableIdAndNoOp) {
    WeightCopyFixture f;
    const auto before_source = f.source;
    const auto before_target = f.target;
    const std::array locks{f.c};
    const auto planned = f.plan(locks);
    ASSERT_TRUE(planned) << planned.error().detail;
    EXPECT_EQ(planned->mesh, f.target_mesh);
    EXPECT_EQ(planned->topology_revision, 11U);
    ASSERT_EQ(planned->edits.size(), 2U);
    const std::vector<MeshInfluence> first{{f.a, 0.25}, {f.c, 0}, {f.b, 0.75}}, second{{f.b, 1}};
    EXPECT_EQ(planned->edits[0].vertex, f.t1);
    EXPECT_EQ(planned->edits[0].influences, first);
    EXPECT_EQ(planned->edits[1].vertex, f.t2);
    EXPECT_EQ(planned->edits[1].influences, second);
    for (const auto& edit : planned->edits) {
        EXPECT_FALSE(edit.position);
        EXPECT_FALSE(edit.uv);
    }
    EXPECT_EQ(f.source, before_source);
    EXPECT_EQ(f.target, before_target);
    f.target.vertices[1].influences = first;
    f.target.vertices[2].influences = second;
    const auto no_op = f.plan(locks);
    ASSERT_TRUE(no_op);
    EXPECT_TRUE(no_op->edits.empty());
    const std::array rigid_pair{WeightCopyPair{f.s3, f.t3}};
    const std::array rigid_selection{f.t3};
    const auto rigid = plan_weight_copy(f.from(), f.to(), rigid_selection, rigid_pair, locks);
    ASSERT_TRUE(rigid);
    ASSERT_EQ(rigid->edits.size(), 1U);
    ASSERT_TRUE(rigid->edits.front().influences);
    EXPECT_TRUE(rigid->edits.front().influences->empty());
}

TEST(Deformation, WeightCopyRejectsAmbiguousOrIncompletePairsAndIncompatibleEndpoints) {
    WeightCopyFixture f;
    const std::array duplicate_source{WeightCopyPair{f.s1, f.t1}, WeightCopyPair{f.s1, f.t2}};
    const std::array duplicate_target{WeightCopyPair{f.s1, f.t1}, WeightCopyPair{f.s2, f.t1}};
    const std::array wrong_selection{f.t1, f.t3};
    const std::array missing_source{WeightCopyPair{f.s1, f.t1}, WeightCopyPair{{99, 1}, f.t2}};
    EXPECT_FALSE(plan_weight_copy(f.from(), f.to(), f.selection, duplicate_source));
    EXPECT_FALSE(plan_weight_copy(f.from(), f.to(), f.selection, duplicate_target));
    EXPECT_FALSE(plan_weight_copy(f.from(), f.to(), f.selection, missing_source));
    EXPECT_FALSE(plan_weight_copy(f.from(), f.to(), wrong_selection, f.pairs));
    EXPECT_FALSE(plan_weight_copy(f.from(), f.to(), f.selection, std::span(f.pairs).first(1)));
    auto other = f.to();
    other.mesh = f.source_mesh;
    EXPECT_FALSE(plan_weight_copy(f.from(), other, f.selection, f.pairs));
    auto same_attachment = f.to();
    same_attachment.attachment = f.source_attachment;
    EXPECT_FALSE(plan_weight_copy(f.from(), same_attachment, f.selection, f.pairs));
    auto different_rig = f.to();
    different_rig.rig = {9, 8};
    EXPECT_FALSE(plan_weight_copy(f.from(), different_rig, f.selection, f.pairs));
    f.target.bones.front().world.translation.x = 1;
    EXPECT_FALSE(f.plan());
    f.target.bones.front().world.translation.x = 0;
    f.target.bones.pop_back();
    EXPECT_FALSE(f.plan());
}

TEST(Deformation, WeightCopyRejectsMissingPairedEdgeAndInvalidLateRowAtomically) {
    WeightCopyFixture f;
    f.target.vertices.push_back({{3, 4}, {1, 1}, {1, 1}, {{f.a, 1}}});
    f.target.triangles.front().vertices = {f.t2, {3, 4}, f.t3};
    EXPECT_FALSE(f.plan());
    f.target.triangles.front().vertices = {f.t2, f.t3, f.t1};
    ASSERT_TRUE(f.plan());
    const std::array locks{f.c};
    f.target.vertices[2].influences.push_back({f.c, 0});
    const auto before = f.target;
    const auto absent_source = f.plan(locks);
    ASSERT_FALSE(absent_source);
    EXPECT_NE(absent_source.error().detail.find("locked"), std::string::npos);
    EXPECT_EQ(f.target, before);
    f.target.vertices[2].influences.pop_back();
    f.target.vertices[1].influences.pop_back();
    EXPECT_FALSE(f.plan(locks));
    f.target.vertices[1].influences.push_back({f.c, 0});
    f.source.vertices[0].influences = {{f.b, 0.75}, {f.c, 0.25}};
    f.target.vertices[2].influences = {{f.a, 0.875}, {f.c, 0.125}};
    EXPECT_FALSE(f.plan(locks));
    f.target.vertices[2].influences = {{f.a, 1}};
    f.source.vertices[0].influences = {{f.b, 0.75}};
    EXPECT_FALSE(f.plan());
}

// An image over the joint of two bones that are 40 long. The upper one starts at the origin.
struct WeightBindingFixture {
    Project project;
    ObjectId rig, upper, lower, slot, mesh, attachment, other_bone;

    WeightBindingFixture() {
        const auto asset = project.execute(RegisterAsset{"parts/arm.png", {}})->created_assets.front();
        const std::vector<ProjectCommand> commands{
            CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Upper", rig_transaction_ref(0), {}, {}, BoneDefinition{40}},
            CreateObject{"Lower", rig_transaction_ref(1), {{}, {40, 0}}, {}, BoneDefinition{40}},
            CreateObject{"Slot", rig_transaction_ref(1), {}, {}, SlotDefinition{}},
            CreateObject{"Arm", rig_transaction_ref(3), {{}, {40, 0}}, {asset}, RegionDefinition{}},
            CreateObject{"Other", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Stray", rig_transaction_ref(5), {}, {}, BoneDefinition{40}}};
        const auto ids = project.execute(commands).value().created_objects;
        rig = ids[0];
        upper = ids[1];
        lower = ids[2];
        slot = ids[3];
        other_bone = ids[6];
        const auto created = project.execute(mesh_from_region(project, ids[4]).value()).value().created_objects;
        mesh = created.front();
        attachment = created.back();
    }
    [[nodiscard]] std::shared_ptr<const CompiledRig> compiled() const { return compile_rig(project, rig).value(); }
    [[nodiscard]] MeshDefinition geometry() const { return std::get<MeshDefinition>(project.object(mesh)->rig); }
    [[nodiscard]] std::vector<MeshVertexId> vertices() const {
        std::vector<MeshVertexId> ids;
        for (const auto& vertex : geometry().vertices) ids.push_back(vertex.id);
        return ids;
    }
    [[nodiscard]] std::vector<Vector2> positions() const {
        const RigPose pose(compiled());
        const auto all = pose.mesh_positions(attachment);
        return {all.begin(), all.end()};
    }
};

double weight_of(const std::vector<MeshInfluence>& row, ObjectId bone) {
    const auto found = std::ranges::find(row, bone, &MeshInfluence::bone);
    return found == row.end() ? 0 : found->weight;
}

TEST(Deformation, BindingABoneKeepsTheMeshInPlaceAfterTheSetupPoseMoved) {
    WeightBindingFixture f;
    ASSERT_EQ(f.geometry().bones.size(), 1u);
    ASSERT_TRUE(f.project.execute(UpdateTransform{f.upper, Transform2D::from_components({10, 5}, 0.5)}));
    const auto before = f.positions();
    const std::array both{f.upper, f.lower};
    auto bound = bind_mesh_bones(f.geometry(), f.compiled(), both);
    ASSERT_TRUE(bound);
    EXPECT_EQ(bound->bones.front(), f.geometry().bones.front());
    // A new bone starts without weights, so the painted ones stay.
    EXPECT_EQ(bound->vertices, f.geometry().vertices);
    const auto rows = plan_smooth_weights(f.mesh, *bound, *f.compiled(), {}, f.vertices(), 0.5);
    ASSERT_TRUE(rows);
    ASSERT_EQ(rows->edits.size(), 4u);
    for (std::size_t i = 0; i < rows->edits.size(); ++i) bound->vertices[i].influences = *rows->edits[i].influences;
    const auto original = f.geometry();
    ASSERT_TRUE(f.project.execute(UpdateRig{f.mesh, *bound}));
    const auto after = f.positions();
    ASSERT_EQ(after.size(), before.size());
    for (std::size_t i = 0; i < after.size(); ++i) {
        EXPECT_NEAR(after[i].x, before[i].x, 1e-9);
        EXPECT_NEAR(after[i].y, before[i].y, 1e-9);
    }
    ASSERT_TRUE(f.project.undo());
    EXPECT_EQ(f.geometry(), original);
}

TEST(Deformation, SmoothWeightsFollowTheNearestBoneLineAndBlendAtTheJoint) {
    WeightBindingFixture f;
    const std::array both{f.upper, f.lower};
    auto bound = bind_mesh_bones(f.geometry(), f.compiled(), both).value();
    const auto plan = [&](double blend, std::span<const ObjectId> locks = {}) {
        return plan_smooth_weights(f.mesh, bound, *f.compiled(), {}, f.vertices(), blend, locks);
    };
    const auto smooth = plan(0.5);
    ASSERT_TRUE(smooth);
    ASSERT_EQ(smooth->edits.size(), 4u);
    for (const auto& edit : smooth->edits) {
        const auto vertex = std::ranges::find(bound.vertices, edit.vertex, &MeshVertex::id);
        const auto nearer = vertex->position.x < 0 ? f.upper : f.lower;
        const auto farther = nearer == f.upper ? f.lower : f.upper;
        EXPECT_GT(weight_of(*edit.influences, nearer), 0.5);
        EXPECT_GT(weight_of(*edit.influences, farther), 0);
        EXPECT_NEAR(weight_of(*edit.influences, nearer) + weight_of(*edit.influences, farther), 1, 1e-12);
    }
    // Without a blend each point follows one bone. The left points follow the upper bone already.
    const auto rigid = plan(0);
    ASSERT_TRUE(rigid);
    ASSERT_EQ(rigid->edits.size(), 2u);
    for (const auto& edit : rigid->edits) EXPECT_EQ(*edit.influences, (std::vector<MeshInfluence>{{f.lower, 1}}));

    for (std::size_t i = 0; i < smooth->edits.size(); ++i)
        std::ranges::find(bound.vertices, smooth->edits[i].vertex, &MeshVertex::id)->influences = *smooth->edits[i].influences;
    EXPECT_TRUE(plan(0.5)->edits.empty());
    const std::array lock{f.lower};
    const auto locked = plan(0, lock);
    ASSERT_TRUE(locked);
    for (const auto& edit : locked->edits) {
        const auto prior = std::ranges::find(bound.vertices, edit.vertex, &MeshVertex::id);
        EXPECT_EQ(weight_of(*edit.influences, f.lower), weight_of(prior->influences, f.lower));
    }
    EXPECT_FALSE(plan(0.5, both));
    EXPECT_FALSE(plan(-0.1));
    EXPECT_FALSE(plan(std::numeric_limits<double>::quiet_NaN()));
    const std::array missing{MeshVertexId{9, 9}};
    EXPECT_FALSE(plan_smooth_weights(f.mesh, bound, *f.compiled(), {}, missing, 0.5));
}

TEST(Deformation, RemovingABoneGivesItsWeightsToTheOthers) {
    WeightBindingFixture f;
    const std::array both{f.upper, f.lower};
    auto bound = bind_mesh_bones(f.geometry(), f.compiled(), both).value();
    bound.vertices[0].influences = {{f.upper, 0.25}, {f.lower, 0.75}};
    const std::array rest{f.lower};
    const auto removed = bind_mesh_bones(bound, f.compiled(), rest);
    ASSERT_TRUE(removed);
    ASSERT_EQ(removed->bones, (std::vector<MeshBindBone>{bound.bones.back()}));
    // The other points had no weight for the remaining bone and follow it now.
    for (const auto& vertex : removed->vertices)
        EXPECT_EQ(vertex.influences, (std::vector<MeshInfluence>{{f.lower, 1}}));

    const std::array repeated{f.upper, f.upper}, foreign{f.upper, f.other_bone};
    EXPECT_FALSE(bind_mesh_bones(bound, f.compiled(), {}));
    EXPECT_FALSE(bind_mesh_bones(bound, f.compiled(), repeated));
    EXPECT_FALSE(bind_mesh_bones(bound, f.compiled(), foreign));
    EXPECT_FALSE(bind_mesh_bones(bound, nullptr, both));
}

TEST(Deformation, WeightCleanupUsesNormalizedThresholdAndStableBoneTie) {
    const ObjectId locked{3, 1}, lower{3, 2}, higher{3, 3}, removed{3, 4};
    MeshDefinition mesh;
    mesh.topology_revision = 7;
    mesh.bones = {{locked, {}}, {lower, {}}, {higher, {}}, {removed, {}}};
    mesh.vertices = {{{2, 1}, {}, {}, {{locked, 0.25}, {higher, 0.3125}, {lower, 0.3125}, {removed, 0.125}}},
                     {{2, 2}, {}, {}, {{lower, 2}, {higher, 2}}}};
    const std::array selected{MeshVertexId{2, 1}};
    const std::array locks{locked};
    const auto boundary = clean_mesh_weights({1, 1}, mesh, selected, {0.125, 0}, locks);
    ASSERT_TRUE(boundary);
    EXPECT_TRUE(boundary->edits.empty());
    const auto threshold_only = clean_mesh_weights({1, 1}, mesh, selected, {0.126, 0}, locks);
    ASSERT_TRUE(threshold_only);
    ASSERT_EQ(threshold_only->edits.size(), 1u);
    EXPECT_EQ(*threshold_only->edits.front().influences,
              (std::vector<MeshInfluence>{{locked, 0.25}, {higher, 0.375}, {lower, 0.375}}));
    const auto capped = clean_mesh_weights({1, 1}, mesh, selected, {0.125, 2}, locks);
    ASSERT_TRUE(capped);
    ASSERT_EQ(capped->edits.size(), 1u);
    EXPECT_EQ(capped->topology_revision, 7u);
    EXPECT_EQ(capped->edits.front().vertex, selected.front());
    EXPECT_EQ(*capped->edits.front().influences, (std::vector<MeshInfluence>{{locked, 0.25}, {lower, 0.75}}));
    std::ranges::reverse(mesh.vertices.front().influences);
    const auto reversed = clean_mesh_weights({1, 1}, mesh, selected, {0.125, 2}, locks);
    ASSERT_TRUE(reversed);
    EXPECT_EQ(*reversed->edits.front().influences, (std::vector<MeshInfluence>{{lower, 0.75}, {locked, 0.25}}));
    const std::array unnormalized{MeshVertexId{2, 2}};
    const auto normalized = clean_mesh_weights({1, 1}, mesh, unnormalized, {0.5, 0});
    ASSERT_TRUE(normalized);
    EXPECT_EQ(*normalized->edits.front().influences, (std::vector<MeshInfluence>{{lower, 0.5}, {higher, 0.5}}));
}

TEST(Deformation, WeightCleanupRejectsTheWholeBatchAndPreservesLockedAndEmptyRows) {
    const ObjectId a{3, 1}, b{3, 2};
    MeshDefinition mesh;
    mesh.bones = {{a, {}}, {b, {}}};
    mesh.vertices = {{{2, 1}, {}, {}, {{a, 2}}},
                     {{2, 2}, {}, {}, {{a, 0.5}, {b, 0.5}}},
                     {{2, 3}, {}, {}, {}},
                     {{2, 4}, {}, {}, {{a, 1}, {b, 0}}}};
    const auto before = mesh;
    const std::array selected{MeshVertexId{2, 1}, MeshVertexId{2, 2}};
    const std::array locks{a, b};
    const std::array locked_row{MeshVertexId{2, 2}};
    const auto unchanged = clean_mesh_weights({1, 1}, mesh, locked_row, {1, 2}, locks);
    ASSERT_TRUE(unchanged);
    EXPECT_TRUE(unchanged->edits.empty());
    EXPECT_FALSE(clean_mesh_weights({1, 1}, mesh, locked_row, {{}, 1}, locks));
    EXPECT_FALSE(clean_mesh_weights({1, 1}, mesh, selected, {0.75, 0}));
    EXPECT_FALSE(clean_mesh_weights({1, 1}, mesh, selected, {{}, 0}, locks));
    EXPECT_FALSE(clean_mesh_weights({1, 1}, mesh, selected, {{}, 3}));
    EXPECT_FALSE(clean_mesh_weights({1, 1}, mesh, selected, {-0.1, 0}));
    EXPECT_EQ(mesh, before);
    const std::array zero_and_empty{MeshVertexId{2, 3}, MeshVertexId{2, 4}};
    const auto normalize_only = clean_mesh_weights({1, 1}, mesh, zero_and_empty, {});
    ASSERT_TRUE(normalize_only);
    EXPECT_TRUE(normalize_only->edits.empty());
    const auto zero_boundary = clean_mesh_weights({1, 1}, mesh, zero_and_empty, {0, 0});
    ASSERT_TRUE(zero_boundary);
    EXPECT_TRUE(zero_boundary->edits.empty());
    const auto cleanup = clean_mesh_weights({1, 1}, mesh, zero_and_empty, {0.01, 0});
    ASSERT_TRUE(cleanup);
    ASSERT_EQ(cleanup->edits.size(), 1u);
    EXPECT_EQ(*cleanup->edits.front().influences, (std::vector<MeshInfluence>{{a, 1}}));
    const auto locked_zero = clean_mesh_weights({1, 1}, mesh, zero_and_empty, {{}, 1}, locks);
    ASSERT_TRUE(locked_zero);
    EXPECT_TRUE(locked_zero->edits.empty());
    mesh.vertices[1].influences[0].weight = 0;
    mesh.vertices[1].influences[1].weight = 0;
    EXPECT_FALSE(clean_mesh_weights({1, 1}, mesh, selected, {}));
    mesh.vertices[1].influences[0].weight = std::numeric_limits<double>::infinity();
    EXPECT_FALSE(clean_mesh_weights({1, 1}, mesh, selected, {}));
}

TEST(Deformation, WeightPreviewPreservesLockedValuesAndSupportsCancellation) {
    MeshDefinition geometry;
    geometry.vertices = triangle().vertices;
    geometry.triangles = triangle().triangles;
    geometry.bones = {{{3, 1}, {}}, {{3, 2}, {}}, {{3, 3}, {}}};
    geometry.vertices[0].influences = {{{3, 1}, 0.2}, {{3, 2}, 0.5}, {{3, 3}, 0.3}};
    const std::array dabs{WeightDab{{}, 1, 0.25}, WeightDab{{}, 1, 0.25}};
    const std::array locks{ObjectId{3, 3}};
    const auto edit = paint_mesh_weights({1, 1}, geometry, {3, 1}, WeightPaintMode::add, dabs, locks);
    ASSERT_TRUE(edit) << edit.error().detail;
    ASSERT_EQ(edit->edits.size(), 1U);
    const auto& weights = *edit->edits.front().influences;
    ASSERT_EQ(weights.size(), 2U);
    EXPECT_NEAR(weights[0].weight, 0.7, 1e-12);
    EXPECT_EQ(weights[1].weight, 0.3);
    EXPECT_EQ(geometry.vertices[0].influences[0].weight, 0.2);
    EXPECT_FALSE(paint_mesh_weights({1, 1}, geometry, {3, 3}, WeightPaintMode::add, dabs, locks));
    geometry.vertices[0].influences.back().weight = 1.1;
    EXPECT_FALSE(paint_mesh_weights({1, 1}, geometry, {3, 1}, WeightPaintMode::add, dabs, locks));
}

TEST(Deformation, WeightBrushModesNormalizeOnlyUnlockedMass) {
    const ObjectId active{3, 1}, other{3, 2}, locked{3, 3};
    const auto data = triangle();
    MeshDefinition geometry;
    geometry.vertices = data.vertices;
    geometry.triangles = data.triangles;
    geometry.bones = {{active, {}}, {other, {}}, {locked, {}}};
    geometry.vertices[0].influences = {{active, 0.25}, {other, 0.5}, {locked, 0.25}};
    geometry.vertices[1].influences = geometry.vertices[2].influences =
        {{active, 0.5}, {other, 0.25}, {locked, 0.25}};
    const auto original = geometry;
    const std::array dabs{WeightDab{geometry.vertices[0].position, 0.1, 0.25, 2}};
    const std::array locks{locked};
    const std::array cases{
        std::pair{WeightPaintMode::add, 0.5}, std::pair{WeightPaintMode::subtract, 0.0},
        std::pair{WeightPaintMode::replace, 0.375}, std::pair{WeightPaintMode::smooth, 0.3125}};
    for (const auto& [mode, expected] : cases) {
        const auto edit = paint_mesh_weights({1, 1}, geometry, active, mode, dabs, locks);
        ASSERT_TRUE(edit) << edit.error().detail;
        ASSERT_EQ(edit->edits.size(), 1U);
        const auto& values = *edit->edits.front().influences;
        const auto weight = [&](ObjectId id) {
            const auto entry = std::ranges::find(values, id, &MeshInfluence::bone);
            return entry == values.end() ? 0.0 : entry->weight;
        };
        EXPECT_EQ(weight(active), expected);
        EXPECT_EQ(weight(other), 0.75 - expected);
        EXPECT_EQ(weight(locked), 0.25);
        EXPECT_EQ(geometry, original);
    }
    geometry.vertices[0].influences = {{active, 0.75}, {locked, 0.25}};
    const auto impossible = geometry;
    EXPECT_FALSE(paint_mesh_weights({1, 1}, geometry, active, WeightPaintMode::subtract, dabs, locks));
    EXPECT_EQ(geometry, impossible);
}

TEST(Deformation, TriangulatesConcaveOutlineAndInsertsInteriorVertex) {
    const std::array<MeshVertex, 6> points{{
        {{2, 1}, {0, 0}, {}, {}}, {{2, 2}, {4, 0}, {}, {}}, {{2, 3}, {4, 4}, {}, {}},
        {{2, 4}, {2, 2}, {}, {}}, {{2, 5}, {0, 4}, {}, {}}, {{2, 6}, {1.8, 0.4}, {}, {}}}};
    const std::array<MeshVertexId, 5> outline{{{2, 1}, {2, 2}, {2, 3}, {2, 4}, {2, 5}}};
    const auto triangles = triangulate_mesh_boundary(points, outline);
    ASSERT_TRUE(triangles) << triangles.error().detail;
    EXPECT_EQ(triangles->size(), 5U);
    EXPECT_EQ(std::ranges::count_if(*triangles, [](const auto& face) {
        return std::ranges::find(face, MeshVertexId{2, 6}) != face.end();
    }), 3);
    auto invalid_outline = outline;
    std::swap(invalid_outline[1], invalid_outline[2]);
    EXPECT_FALSE(triangulate_mesh_boundary(points, invalid_outline));
}

TEST(Deformation, BilinearWarpAndClampedBoundary) {
    const std::array<Vector2, 3> points{{{0.5, 0.5}, {3, 0}, {-1, -1}}};
    const auto warp = compile_warp({{0, 0}, {1, 1}, 2, 2, WarpInterpolation::bilinear}, points);
    ASSERT_TRUE(warp);
    const std::array<Vector2, 4> controls{{{}, {4, 0}, {}, {}}};
    std::array<Vector2, 3> output;
    ASSERT_TRUE(warp->evaluate(controls, 0.5, output));
    EXPECT_EQ(output[0], (Vector2{1, 0.5}));
    EXPECT_EQ(output[1], (Vector2{5, 0}));
    EXPECT_EQ(output[2], points[2]);
    ASSERT_TRUE(warp->evaluate(controls, 0, output));
    EXPECT_EQ(output, points);
}

TEST(Deformation, CubicWarpRestAndInteriorContinuity) {
    const std::array<Vector2, 3> points{{{1 - 1e-7, 1}, {1, 1}, {1 + 1e-7, 1}}};
    const auto warp = compile_warp({{0, 0}, {2, 2}, 3, 3, WarpInterpolation::cubic_bspline}, points);
    ASSERT_TRUE(warp);
    std::array<Vector2, 9> controls{};
    std::array<Vector2, 3> output;
    ASSERT_TRUE(warp->evaluate(controls, 1, output));
    EXPECT_EQ(output, points);
    controls[4] = {0, 9};
    ASSERT_TRUE(warp->evaluate(controls, 1, output));
    EXPECT_NEAR(output[1].y, 5, 1e-12);
    EXPECT_NEAR(output[0].y, output[2].y, 1e-12);
    EXPECT_NEAR(output[0].y, output[1].y, 1e-12);
    EXPECT_FALSE(warp->evaluate(controls, -1, output));
    EXPECT_FALSE(compile_warp({{0, 0}, {0, 2}, 3, 3, WarpInterpolation::cubic_bspline}, points));
}

} // namespace

TEST(Deformation, DrawnOutlineBecomesAMesh) {
    // The notch makes the outline hollow, and the points run clockwise.
    const std::vector<Vector2> drawn{{0.1, 0.1}, {0.1, 0.9}, {0.5, 0.4}, {0.9, 0.9}, {0.9, 0.1}};
    EXPECT_TRUE(crossing_outline_lines(drawn, true).empty());
    for (const bool turned : {false, true}) {
        auto points = drawn;
        if (turned) std::ranges::reverse(points);
        const auto mesh = mesh_from_outline(points, {300, 100});
        ASSERT_TRUE(mesh) << mesh.error().detail;
        ASSERT_EQ(mesh->vertices.size(), points.size());
        EXPECT_EQ(mesh->triangles.size(), points.size() - 2);
        double area = 0;
        for (const auto& face : mesh->triangles) {
            std::array<Vector2, 3> corner;
            for (std::size_t i = 0; i < 3; ++i) corner[i] = points[static_cast<std::size_t>(face.vertices[i].sequence) - 1];
            const auto one = corner[1] - corner[0], two = corner[2] - corner[0];
            EXPECT_GT(one.x * two.y - one.y * two.x, 0);
            area += (one.x * two.y - one.y * two.x) / 2;
        }
        EXPECT_NEAR(area, 0.64 - 0.8 * 0.5 / 2, 1e-7);
        for (std::size_t i = 0; i < points.size(); ++i) {
            // The points sit on a fine grid of the picture.
            const auto at = mesh->vertices[i].position;
            EXPECT_NEAR(at.x, points[i].x, 1e-8);
            EXPECT_NEAR(at.y, points[i].y, 1e-8);
            EXPECT_EQ(mesh->vertices[i].uv, (Vector2{at.x, 1 - at.y}));
        }
    }
    const std::vector<Vector2> crossed{{0, 0}, {1, 1}, {1, 0}, {0, 1}};
    EXPECT_EQ(crossing_outline_lines(crossed, false), (std::vector<std::size_t>{0, 2}));
    EXPECT_FALSE(mesh_from_outline(crossed, {1, 1}));
    // The last line may cross while the outline is open.
    const std::vector<Vector2> hook{{0, 0}, {1, 0}, {1, 1}, {0.5, -1}};
    EXPECT_EQ(crossing_outline_lines(hook, false), (std::vector<std::size_t>{0, 2}));
    const std::vector<Vector2> open{{0.5, 0.5}, {1, 0}, {0, 0}, {0, 1}, {1, 1}, {0.2, 0.6}};
    EXPECT_TRUE(crossing_outline_lines(open, false).empty());
    // A line back over its neighbor, and a point on another line.
    EXPECT_EQ(crossing_outline_lines(std::vector<Vector2>{{0, 0}, {1, 0}, {0.5, 0}}, false), (std::vector<std::size_t>{0, 1}));
    EXPECT_EQ(crossing_outline_lines(std::vector<Vector2>{{0, 0}, {1, 0}, {1, 1}, {0.5, 0}}, false), (std::vector<std::size_t>{0, 2}));
    // Points on one straight side are fine.
    EXPECT_TRUE(mesh_from_outline(std::vector<Vector2>{{0, 0}, {0.5, 0}, {1, 0}, {1, 1}, {0, 1}}, {10, 10}));
    EXPECT_FALSE(mesh_from_outline(std::vector<Vector2>{{0, 0}, {1, 0}}, {1, 1}));
    EXPECT_FALSE(mesh_from_outline(std::vector<Vector2>{{0, 0}, {0.5, 0}, {1, 0}}, {1, 1}));
    EXPECT_FALSE(mesh_from_outline(drawn, {0, 1}));
    EXPECT_FALSE(mesh_from_outline(std::vector<Vector2>(257, Vector2{0.5, 0.5}), {1, 1}));

    // Points along a slanted side have rounding in them. An outline without crossing lines always gets triangles.
    for (int turn = 1; turn < 200; ++turn) {
        const auto part = [&](int step) { return std::fmod(turn * step * 0.61803398874989, 1.0); };
        const Vector2 a{part(1), part(2)}, b{part(3), part(5)}, c{part(7), part(11)};
        std::vector<Vector2> side;
        for (int i = 0; i < 12; ++i) side.push_back({std::lerp(a.x, b.x, i / 12.0), std::lerp(a.y, b.y, i / 12.0)});
        side.push_back(b);
        side.push_back(c);
        if (!crossing_outline_lines(side, true).empty()) continue;
        const auto slanted = mesh_from_outline(side, {237.7 + turn, 510.5});
        ASSERT_TRUE(slanted) << turn << ' ' << slanted.error().detail;
        EXPECT_EQ(slanted->triangles.size(), side.size() - 2);
    }
}
} // namespace foundation
