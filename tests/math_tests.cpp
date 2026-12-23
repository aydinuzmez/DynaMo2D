#include "foundation/math.hpp"
#include "../editor/viewport/ffd_transform.hpp"
#include <gtest/gtest.h>
#include <random>
#include <tuple>

namespace foundation {
namespace {

TEST(Math, FfdFaceStateSeparatesReflectionFromLocalFold) {
    const std::array rest{Vector2{0, 0}, Vector2{-4, 0}, Vector2{1, 3}};
    EXPECT_EQ(ffd_face_state(rest, {Vector2{2, 1}, Vector2{-2, 1}, Vector2{4, 7}}), FfdFaceState::regular);
    EXPECT_EQ(ffd_face_state(rest, {Vector2{2, 1}, Vector2{-2, 1}, Vector2{4, -5}}), FfdFaceState::inverted);
    EXPECT_EQ(ffd_face_state(rest, {Vector2{2, 1}, Vector2{-2, 1}, Vector2{4, 1}}), FfdFaceState::collapsed);
    EXPECT_EQ(ffd_face_state(rest, {Vector2{2, 1}, Vector2{-2, 1}, Vector2{4, 1.01}}), FfdFaceState::regular);
}

TEST(Math, FfdSoftSelectionUsesEditableSeedsWithinTriangleComponents) {
    const std::array vertices{
        FfdInfluenceVertex{{0, 0}, true, true}, FfdInfluenceVertex{{1, 0}, false, true},
        FfdInfluenceVertex{{2, 0}, false, false}, FfdInfluenceVertex{{2, 0}, false, true},
        FfdInfluenceVertex{{4, 0}, true, true}, FfdInfluenceVertex{{1, 0}, false, true},
        FfdInfluenceVertex{{0, 0}, false, true}, FfdInfluenceVertex{{0, 0}, false, true},
        FfdInfluenceVertex{{7, 0}, false, true}, FfdInfluenceVertex{{7, 0}, true, false}};
    const std::array triangles{std::array<std::size_t, 3>{0, 1, 2},
        std::array<std::size_t, 3>{2, 3, 4}, std::array<std::size_t, 3>{0, 2, 6},
        std::array<std::size_t, 3>{4, 8, 9}};
    for (const auto [exponent, half] : {std::pair{0.1, 0.9330329915368074}, std::pair{1., 0.5},
                                      std::pair{2., 0.25}, std::pair{10., 0.0009765625}}) {
        const auto weights = ffd_soft_weights(vertices, triangles, 2, exponent);
        ASSERT_TRUE(weights);
        const std::array expected{1., half, 0., 0., 1., 0., 1., 0., 0., 0.};
        ASSERT_EQ(weights->size(), expected.size());
        for (std::size_t i = 0; i < expected.size(); ++i)
            EXPECT_NEAR((*weights)[i], expected[i], 1e-15) << "vertex " << i;
        auto reordered = vertices;
        std::ranges::reverse(reordered);
        auto remapped = triangles;
        for (auto& face : remapped)
            for (auto& index : face) index = vertices.size() - 1 - index;
        std::ranges::reverse(remapped);
        auto reversed = ffd_soft_weights(reordered, remapped, 2, exponent);
        ASSERT_TRUE(reversed);
        std::ranges::reverse(*reversed);
        EXPECT_EQ(*weights, *reversed);
    }
    EXPECT_EQ(ffd_soft_weights(vertices, triangles, 0, 1), (std::vector<double>{1, 0, 0, 0, 1, 0, 0, 0, 0, 0}));
    EXPECT_FALSE(ffd_soft_weights(vertices, triangles, -1, 1));
    EXPECT_FALSE(ffd_soft_weights(vertices, triangles, 2, 10.1));
    EXPECT_FALSE(ffd_soft_weights(vertices, triangles, std::numeric_limits<double>::infinity(), 1));
}

TEST(Math, FfdSoftTransformsWeightFullWorldDisplacement) {
    const Vector2 position{2, 0};
    for (const auto& [weight, rotated, scaled] : {
             std::tuple{0., Vector2{2, 0}, Vector2{2, 0}},
             std::tuple{0.25, Vector2{1.5, 0.5}, Vector2{2.5, 0}},
             std::tuple{0.5, Vector2{1, 1}, Vector2{3, 0}},
             std::tuple{1., Vector2{0, 2}, Vector2{4, 0}}}) {
        EXPECT_EQ(ffd_weighted_target(position, {0, 2}, weight), rotated);
        EXPECT_EQ(ffd_weighted_target(position, {4, 0}, weight), scaled);
    }
    EXPECT_EQ(ffd_weighted_target(position, {0, -2}, 0.5), (Vector2{1, -1}));
    EXPECT_EQ(ffd_weighted_target(position, {1, 0}, 0.5), (Vector2{1.5, 0}));
    EXPECT_EQ(ffd_weighted_target(position, position, 0.5), position);
    constexpr double angle_interpolation = 1.4142135623730951;
    const auto weighted_rotation = ffd_weighted_target(position, {0, 2}, 0.5);
    EXPECT_GT(std::hypot(weighted_rotation.x - angle_interpolation, weighted_rotation.y - angle_interpolation), 0.5);
}

TEST(Math, FfdSoftAxisScalingPreservesTheOtherWorldCoordinate) {
    const Vector2 pivot{4, -3};
    const Vector2 position{2, 3};
    const auto x = ffd_transform_matrix(FfdTransform::world_x, {-2, 1}, {-4, 5}, 0.1);
    const auto y = ffd_transform_matrix(FfdTransform::world_y, {-2, 2}, {-6, 1}, 0.1);
    ASSERT_TRUE(x && y);
    const auto x_target = pivot + *x * (position - pivot);
    const auto y_target = pivot + *y * (position - pivot);
    EXPECT_EQ(ffd_weighted_target(position, x_target, 0.5), (Vector2{1, 3}));
    EXPECT_EQ(ffd_weighted_target(position, y_target, 0.5), (Vector2{2, 1.5}));
    EXPECT_EQ(ffd_weighted_target(position, x_target, 0), position);
    EXPECT_EQ(ffd_weighted_target(position, y_target, 1), (Vector2{2, 0}));
}

TEST(Math, FfdPointerTransformsUseWorldAxes) {
    const auto rotate = ffd_transform_matrix(FfdTransform::rotate, {2, 0}, {0, 2}, 0.1);
    ASSERT_TRUE(rotate);
    const auto rotated = *rotate * Vector2{-1, 0};
    EXPECT_NEAR(rotated.x, 0, 1e-12);
    EXPECT_NEAR(rotated.y, -1, 1e-12);
    const auto uniform = ffd_transform_matrix(FfdTransform::uniform, {1, 1}, {2, 2}, 0.1);
    const auto world_x = ffd_transform_matrix(FfdTransform::world_x, {-1, 1}, {-2, 3}, 0.1);
    const auto world_y = ffd_transform_matrix(FfdTransform::world_y, {1, -1}, {3, -2}, 0.1);
    ASSERT_TRUE(uniform && world_x && world_y);
    EXPECT_EQ((*uniform * Vector2{-1, -1}), (Vector2{-2, -2}));
    EXPECT_EQ((*world_x * Vector2{-1, -1}), (Vector2{-2, -1}));
    EXPECT_EQ((*world_y * Vector2{-1, -1}), (Vector2{-1, -2}));
    EXPECT_FALSE(ffd_transform_matrix(FfdTransform::rotate, {}, {0, 2}, 0.1));
    EXPECT_FALSE(ffd_transform_matrix(FfdTransform::world_x, {-1, 1}, {2, 1}, 0.1));
    EXPECT_FALSE(ffd_transform_matrix(FfdTransform::world_y, {1, 1}, {2, 0}, 0.1));
    EXPECT_FALSE(ffd_transform_matrix(FfdTransform::uniform, {1, 0}, {1e8, 0}, 0.1));
}

TEST(Math, ReflectedShearAndComposition) {
    const auto local = Transform2D::from_components({5, 6}, 0, {-2, 3}, {0.5, 0.25});
    const auto parent = Transform2D::from_components({1, 2}, radians(90));
    EXPECT_EQ(local.local_to_world({1, 2}), (Vector2{6, 11.5}));
    EXPECT_LT(local.linear.determinant(), 0);
    const auto composed = parent * local;
    const auto point = composed.local_to_world({1, 2});
    EXPECT_NEAR(point.x, -10.5, 1e-12);
    EXPECT_NEAR(point.y, 8, 1e-12);
    const auto world = composed.matrix() * Vector3{1, 2, 1};
    EXPECT_NEAR(world.x, point.x, 1e-12);
    EXPECT_NEAR(world.y, point.y, 1e-12);
}

TEST(Math, SingularNonFiniteAndWideRange) {
    EXPECT_FALSE((Matrix2{1, 2, 2, 4}.inverse()));
    EXPECT_FALSE((Matrix3{1, 2, 3, 2, 4, 6, 0, 0, 1}.inverse()));
    EXPECT_FALSE((Matrix2{INFINITY, 0, 0, 1}.inverse()));
    const auto inverse = Matrix2{1e-200, 0, 0, 1e200}.inverse();
    ASSERT_TRUE(inverse);
    EXPECT_DOUBLE_EQ(inverse->m00, 1e200);
    EXPECT_DOUBLE_EQ(inverse->m11, 1e-200);
    EXPECT_DOUBLE_EQ(wrap_angle(std::numbers::pi), -std::numbers::pi);
    EXPECT_EQ(lerp({1, 2}, {3, 6}, 0.5), (Vector2{2, 4}));
}

TEST(Math, RandomizedRoundTrip) {
    std::mt19937 random(103);
    std::uniform_real_distribution<double> values(-2, 2);
    for (int i = 0; i < 200; ++i) {
        const auto transform = Transform2D::from_components({values(random), values(random)},
            values(random), {-2, 3}, {0.12, -0.3});
        const Vector2 point{values(random), values(random)};
        const auto world = transform.local_to_world(point);
        const auto round_trip = transform.world_to_local(world);
        ASSERT_TRUE(round_trip);
        EXPECT_NEAR(round_trip->x, point.x, 1e-12);
        EXPECT_NEAR(round_trip->y, point.y, 1e-12);
        const auto inverse = transform.matrix().inverse();
        ASSERT_TRUE(inverse);
        const auto homogeneous = *inverse * Vector3{world.x, world.y, 1};
        EXPECT_NEAR(homogeneous.x, point.x, 1e-12);
        EXPECT_NEAR(homogeneous.y, point.y, 1e-12);
    }
}

TEST(Math, BoundsTrackAllCorners) {
    BoundingBox2D bounds;
    EXPECT_TRUE(bounds.empty());
    bounds.expand({0, 0});
    bounds.expand({2, 3});
    const auto result = bounds.transformed(Transform2D::from_components({1, 4}, 0, {-2, 1}, {1, 0}));
    EXPECT_EQ(result.minimum, (Vector2{-3, 4}));
    EXPECT_EQ(result.maximum, (Vector2{4, 7}));
    EXPECT_TRUE(result.contains(result.maximum));
}


TEST(Arrange, KeepsBoxesApartAroundTheOrigin) {
    EXPECT_TRUE(arrange_in_rows({}, 10).empty());
    const std::vector<Vector2> one{{30, 10}};
    EXPECT_EQ(arrange_in_rows(one, 10), (std::vector<Vector2>{{0, 0}}));
    const std::vector<Vector2> pair{{30, 10}, {12, 8}};
    EXPECT_EQ(arrange_in_rows(pair, 10), (std::vector<Vector2>{{-11, 0}, {20, 0}}));
    const std::vector<Vector2> many{{30, 10}, {12, 80}, {5, 5}, {200, 3}, {7, 7}};
    const auto places = arrange_in_rows(many, 4);
    ASSERT_EQ(places.size(), many.size());
    EXPECT_GT(places[0].y, places[3].y);
    for (std::size_t a = 0; a < many.size(); ++a)
        for (std::size_t b = a + 1; b < many.size(); ++b)
            EXPECT_TRUE(std::abs(places[a].x - places[b].x) >= (many[a].x + many[b].x) / 2 + 4 - 1e-9 ||
                        std::abs(places[a].y - places[b].y) >= (many[a].y + many[b].y) / 2 + 4 - 1e-9) << a << ' ' << b;
}

} // namespace
} // namespace foundation
