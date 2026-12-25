#include "renderer/attachment_outline.hpp"
#include "renderer/scene.hpp"
#include "renderer/software.hpp"
#include <gtest/gtest.h>
#include <algorithm>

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


namespace foundation::render {
namespace {
TEST(AttachmentOutline, ConcaveBoundaryOmitsTriangulationAndFormsOnePath) {
    // An L-shaped mesh with three internal diagonals.
    const std::array<std::uint32_t, 12> indices{0,1,3, 1,2,3, 0,3,5, 3,4,5};
    const auto edges = mesh_boundary(indices);
    const std::vector<BoundaryEdge> expected{{0,1},{0,5},{1,2},{2,3},{3,4},{4,5}};
    EXPECT_EQ(edges, expected);
    ASSERT_EQ(boundary_paths(edges).size(), 1U);
    EXPECT_EQ(boundary_paths(edges).front(), (std::vector<std::uint32_t>{0,1,2,3,4,5,0}));
    EXPECT_TRUE(mesh_boundary(std::array<std::uint32_t, 3>{0,0,0}).empty());
}

TEST(AttachmentOutline, AlphaPaddingHolesAndIslandsSurviveCropping) {
    constexpr unsigned width = 7, height = 6;
    std::array<std::uint8_t, width * height * 4> rgba{};
    const auto alpha = [&](unsigned x, unsigned y, std::uint8_t value) {
        rgba[(y * width + x) * 4 + 3] = value;
    };
    for (unsigned y = 1; y < 4; ++y)
        for (unsigned x = 1; x < 4; ++x) alpha(x, y, 128);
    alpha(2, 2, 127);
    alpha(5, 4, 255);
    const auto outline = alpha_outline(rgba, width, height, {0, 0, 1, 1});
    ASSERT_GE(outline.size(), 12U);
    const auto in_hole = [](Vector2 uv) { return uv.x > 0.25 && uv.x < 0.5 && uv.y > 0.3 && uv.y < 0.53; };
    EXPECT_TRUE(std::ranges::any_of(outline, [&](auto edge) { return in_hole(edge.a) && in_hole(edge.b); }));
    EXPECT_TRUE(std::ranges::any_of(outline, [](auto edge) { return edge.a.x > 0.7 && edge.b.x > 0.7; }));
    for (const auto& edge : outline)
        for (const auto point : {edge.a, edge.b})
            EXPECT_TRUE(point.x > 0 && point.y > 0 && point.x < 1 && point.y < 1);
    const auto reversed_crop = alpha_outline(rgba, width, height, {0.45f, 0.4f, 0.44f, 0.2f});
    EXPECT_GE(reversed_crop.size(), 4U);
    EXPECT_TRUE(alpha_outline({}, width, height, {0,0,1,1}).empty());
}

TEST(OverlayShapes, PolygonsGrowOutwardForEitherWinding) {
    const std::array square{Vector2{0,0}, Vector2{4,0}, Vector2{4,4}, Vector2{0,4}};
    auto reversed = square;
    std::ranges::reverse(reversed);
    for (const auto& points : {square, reversed}) {
        Geometry geometry;
        geometry.polygon(points, 1, 0.5, white);
        ASSERT_EQ(geometry.vertices.size(), 8U);
        EXPECT_EQ(geometry.indices.size(), 30U);
        float low = 9, high = -9;
        for (std::size_t i = 0; i < geometry.vertices.size(); i += 2) {
            EXPECT_EQ(geometry.vertices[i].color[3], 1);
            EXPECT_EQ(geometry.vertices[i + 1].color[3], 0);
            low = std::min(low, geometry.vertices[i].x);
            high = std::max(high, geometry.vertices[i].x);
        }
        EXPECT_FLOAT_EQ(low, -1);
        EXPECT_FLOAT_EQ(high, 5);
    }
}
TEST(OverlayShapes, SharpTipsAndFlatShapesStayBounded) {
    Geometry geometry;
    geometry.polygon(std::array{Vector2{0,1}, Vector2{0,-1}, Vector2{1000,0}}, 1, 0, white);
    ASSERT_EQ(geometry.vertices.size(), 6U);
    EXPECT_LE(geometry.vertices[4].x, 1002.001f);
    const auto count = geometry.indices.size();
    geometry.polygon(std::array{Vector2{0,0}, Vector2{1,0}, Vector2{2,0}}, 1, 1, white);
    geometry.polygon(std::array{Vector2{0,0}, Vector2{1,0}}, 1, 1, white);
    geometry.ring({}, 0, 1, 1, white);
    EXPECT_EQ(geometry.indices.size(), count);
    geometry.ring({}, 10, 2, 0.5, white);
    geometry.disc({}, 3, 0.5, white);
    EXPECT_TRUE(std::ranges::all_of(geometry.indices, [&](auto index) { return index.value < geometry.vertices.size(); }));
    EXPECT_EQ(geometry.batches.size(), 1U);
}

TEST(AttachmentOutline, CoverageFringesDoNotAlterPainterPicking) {
    Geometry geometry;
    geometry.antialiased_line({0,0}, {10,0}, 1.5, 0.5, white);
    ASSERT_EQ(geometry.vertices.size(), 8U);
    EXPECT_EQ(geometry.indices.size(), 18U);
    EXPECT_EQ(geometry.vertices[0].color[3], 0);
    EXPECT_EQ(geometry.vertices[1].color[3], 1);
    EXPECT_FLOAT_EQ(geometry.vertices[0].y, 1.25f);
    auto mesh = quad(20,20);
    const std::array items{Item{{1,1},{},&mesh}, Item{{1,2},{},&mesh}};
    EXPECT_EQ(pick(items, {0,0}), items.back().id);
    EXPECT_EQ(pick_item(items, {0,0}), &items.back());
}
TEST(RenderScene, TransparentPixelsAreNotCovered) {
    // Two by two pixels. Only the one at the upper left is drawn, and a faint one lies beside it.
    std::vector<std::uint8_t> rgba(16);
    rgba[3] = 255;
    rgba[7] = 5;
    const auto mesh = quad(20, 20);
    const Item item{{1, 1}, {}, &mesh};
    EXPECT_TRUE(covers(item, {-5, 5}, rgba, 2, 2));
    for (const auto at : {Vector2{5, 5}, Vector2{-5, -5}, Vector2{5, -5}, Vector2{-15, 5}}) EXPECT_FALSE(covers(item, at, rgba, 2, 2));
    EXPECT_TRUE(covers(item, {5, 5}, rgba, 2, 2, 5));
    auto faint = item;
    faint.tint[3] = 0.01f;
    EXPECT_FALSE(covers(faint, {-5, 5}, rgba, 2, 2));
    EXPECT_TRUE(covers(faint, {-5, 5}));
    // Without pixels, or with too few of them, the shape alone counts.
    EXPECT_TRUE(covers(item, {5, -5}));
    EXPECT_TRUE(covers(item, {5, -5}, rgba, 4, 4));
    EXPECT_FALSE(covers(item, {15, 0}));
    const Item turned{{1, 2}, Transform2D::from_components({100, 0}, std::numbers::pi / 2), &mesh};
    EXPECT_TRUE(covers(turned, {95, -5}, rgba, 2, 2));
    EXPECT_FALSE(covers(turned, {105, 5}, rgba, 2, 2));
}
/// Red, green and blue of one pixel.
std::array<int, 3> pixel(const Image& image, std::size_t x, std::size_t y) {
    const auto at = (y * image.width + x) * 4;
    return {image.rgba[at], image.rgba[at + 1], image.rgba[at + 2]};
}
TEST(SoftwareDrawing, PlacesImagesUprightAndBlendsSharedEdgesOnce) {
    const Camera camera{{}, {40, 40}, 1};
    const Color black{0, 0, 0, 1};
    const auto image = std::make_shared<Image>(Image{2, 2, {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255}});
    const auto square = quad(20, 20);
    Item item{{1, 1}, {}, &square, 5};
    item.filter = Filter::nearest;
    const auto drawn = draw_software(std::array{item}, {{5, image}}, camera, black);
    ASSERT_EQ(drawn.width, 40u);
    ASSERT_EQ(drawn.rgba.size(), 40u * 40u * 4u);
    EXPECT_EQ(pixel(drawn, 12, 12), (std::array{255, 0, 0}));
    EXPECT_EQ(pixel(drawn, 28, 12), (std::array{0, 255, 0}));
    EXPECT_EQ(pixel(drawn, 12, 28), (std::array{0, 0, 255}));
    EXPECT_EQ(pixel(drawn, 28, 28), (std::array{255, 255, 255}));
    EXPECT_EQ(pixel(drawn, 5, 20), (std::array{0, 0, 0}));

    // A translucent quad has one color everywhere, also on the diagonal and when it is turned.
    Item plain{{1, 2}, {{0.8, 0.6, -0.6, 0.8}, {}}, &square};
    plain.tint = {1, 1, 1, 0.5f};
    const auto even = draw_software(std::array{plain}, {}, camera, black);
    const auto expected = pixel(even, 20, 20);
    EXPECT_EQ(expected, (std::array{188, 188, 188}));
    for (std::size_t y = 14; y < 26; ++y)
        for (std::size_t x = 14; x < 26; ++x) EXPECT_EQ(pixel(even, x, y), expected) << x << ' ' << y;
}
TEST(SoftwareDrawing, UsesTintsBlendModesAndMasks) {
    const Camera camera{{}, {40, 40}, 1};
    const auto square = quad(20, 20);
    const auto dark = std::make_shared<Image>(Image{1, 1, {0, 0, 0, 255}});
    Item item{{1, 1}, {}, &square, 5};
    item.secondary_tint = {0, 1, 0};
    EXPECT_EQ(pixel(draw_software(std::array{item}, {{5, dark}}, camera, white), 20, 20), (std::array{0, 255, 0}));
    // The dark color of a vertex adds to the one of its item, in the drawing and in the geometry for the GPU.
    auto blue = square;
    for (auto& vertex : blue.vertices) vertex.secondary_tint = {0, 0, 1};
    item.mesh = &blue;
    EXPECT_EQ(pixel(draw_software(std::array{item}, {{5, dark}}, camera, white), 20, 20), (std::array{0, 255, 255}));
    Geometry geometry;
    geometry.rebuild(std::array{item});
    ASSERT_FALSE(geometry.vertices.empty());
    EXPECT_EQ(geometry.vertices.front().secondary_tint, (std::array<float, 3>{0, 1, 1}));

    Item multiply{{1, 2}, {}, &square};
    multiply.tint = {1, 0, 0, 1};
    multiply.blend = Blend::multiply;
    EXPECT_EQ(pixel(draw_software(std::array{multiply}, {}, camera, {0, 1, 0, 1}), 20, 20), (std::array{0, 0, 0}));
    multiply.blend = Blend::additive;
    EXPECT_EQ(pixel(draw_software(std::array{multiply}, {}, camera, {0, 1, 0, 1}), 20, 20), (std::array{255, 255, 0}));

    ClipMask mask{{1, 3}, quad(10, 10), false};
    Item masked{{1, 4}, {}, &square};
    masked.clip = &mask;
    const Color black{0, 0, 0, 1};
    auto drawn = draw_software(std::array{masked}, {}, camera, black);
    EXPECT_EQ(pixel(drawn, 20, 20), (std::array{255, 255, 255}));
    EXPECT_EQ(pixel(drawn, 12, 12), (std::array{0, 0, 0}));
    mask.inverse = true;
    drawn = draw_software(std::array{masked}, {}, camera, black);
    EXPECT_EQ(pixel(drawn, 20, 20), (std::array{0, 0, 0}));
    EXPECT_EQ(pixel(drawn, 12, 12), (std::array{255, 255, 255}));

    EXPECT_TRUE(draw_software(std::array{item}, {}, {{}, {0, 40}, 1}, black).rgba.empty());
}
} // namespace
} // namespace foundation::render
