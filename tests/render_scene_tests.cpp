#include "renderer/scene.hpp"
#include <gtest/gtest.h>

namespace foundation::render {
namespace {
TEST(ViewCamera, CursorAnchoringAndHighDpi) {
    Camera a{{100, -55}, {800, 500}, 2};
    const Vector2 cursor{536, 207};
    const auto anchor = a.world(cursor);
    a.zoom_at(cursor, 1.57);
    const auto back = a.screen(anchor);
    EXPECT_NEAR(back.x, cursor.x, 1e-11);
    EXPECT_NEAR(back.y, cursor.y, 1e-11);
    auto physical = a;
    physical.zoom *= 2;
    physical.viewport = physical.viewport * 2;
    EXPECT_EQ(physical.world(cursor * 2), a.world(cursor));
    a.pan({15, 30});
    EXPECT_NE(a.world(cursor), anchor);
}
TEST(RenderScene, PreservesPainterOrderAndValidatesMesh) {
    auto mesh = quad(20, 20);
    const std::array items{Item{{1, 1}, {}, &mesh, 2}, Item{{1, 2}, {{-1, 0.1, 0, 1}, {}}, &mesh, 2},
                           Item{{1, 3}, {}, &mesh, 1, Blend::screen}, Item{{1, 4}, {}, &mesh, 2}};
    Geometry g;
    g.rebuild(items);
    ASSERT_EQ(g.batches.size(), 3U);
    EXPECT_EQ(g.batches[0].count, 12U);
    EXPECT_EQ(g.batches[2].first, 18U);
    EXPECT_EQ(pick(items, {0, 0}), items.back().id);
    EXPECT_EQ(select_bounds(items, {{-1, -1}, {1, 1}}).size(), 4U);
    EXPECT_FALSE(pick(items, {50, 50}));
    mesh.indices[0] = 99;
    EXPECT_FALSE(mesh.valid());
    g.rebuild(items);
    EXPECT_TRUE(g.indices.empty());
}
TEST(RenderScene, DynamicVerticesRetainTopologyAndAlpha) {
    auto mesh = quad(20, 20);
    const std::array items{Item{{1, 1}, {}, &mesh}};
    Geometry g;
    g.rebuild(items);
    const auto topology = g.indices;
    mesh.vertices[0].x += 4;
    g.rebuild(items);
    EXPECT_EQ(g.indices, topology);
    EXPECT_EQ(g.vertices[0].x, -6);
    const Color destination{0.2f, 0.3f, 0.4f, 1};
    for (auto mode : {Blend::normal, Blend::additive, Blend::multiply, Blend::screen})
        EXPECT_EQ(composite({0.9f, 0.6f, 0.2f, 0}, destination, mode), destination);
}
} // namespace
} // namespace foundation::render
