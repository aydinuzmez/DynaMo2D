#include "foundation/math.hpp"
#include <gtest/gtest.h>
#include <random>

namespace foundation {
namespace {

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

} // namespace
} // namespace foundation
