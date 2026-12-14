#include <algorithm>
#include <foundation/deformation.hpp>

#include <gtest/gtest.h>

#include <limits>

namespace foundation {
namespace {

MeshGeometry triangle() {
    return {{1, 1}, 7,
            {{{2, 1}, {0, 0}, {0, 0}, {{{3, 1}, 1}, {{3, 2}, 3}}},
             {{2, 2}, {2, 0}, {1, 0}, {{{3, 2}, 1}}},
             {{2, 3}, {0, 2}, {0, 1}, {}}},
            {{{4, 1}, {{{2, 1}, {2, 2}, {2, 3}}}}}};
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
} // namespace foundation
