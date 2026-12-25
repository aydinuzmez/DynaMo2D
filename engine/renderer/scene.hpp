#pragma once
#include "foundation/project.hpp"
#include <array>
#include <span>
#include <vector>

namespace foundation { class CompiledMesh; struct PoseWarp; }

namespace foundation::render {

/// Logical viewport coordinates have +Y down. World coordinates have +Y up.
struct Camera {
    Vector2 center{};
    Vector2 viewport{1, 1};
    double zoom = 1;
    bool flipped_x = false;
    [[nodiscard]] Vector2 screen(Vector2 world) const noexcept;
    [[nodiscard]] Vector2 world(Vector2 screen) const noexcept;
    void pan(Vector2 screen_delta) noexcept;
    void zoom_at(Vector2 cursor, double factor) noexcept;
    void frame(BoundingBox2D bounds) noexcept;
};

using Color = std::array<float, 4>;
enum class Blend : unsigned { normal, additive, multiply, screen };
enum class Filter : unsigned { nearest, linear };
using TextureKey = std::uint64_t;
inline constexpr Color white{1, 1, 1, 1};

/// Interleaved linear-tint geometry. UV zero is the top-left image corner.
struct Vertex {
    float x, y, u, v;
    Color color;
    std::array<float, 3> secondary_tint{};
};
struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    [[nodiscard]] bool valid() const noexcept;
};
/// Borrowed skinning input for the same frame as the CPU picking mesh.
struct SkinInput {
    const CompiledMesh* mesh{};
    std::span<const Transform2D> bones{};
    std::span<const Vector2> offsets{};
    Transform2D attachment_local{};
    std::span<const PoseWarp> warps{};
    std::span<const Vector2> warp_controls{};
    Matrix2 warp_linear{};
};
struct SkinRange {
    std::uint32_t first;
    SkinInput skin;
    Transform2D scene_transform;
};
/// A triangulated world-space mask for a contiguous set of painter draws.
struct ClipMask {
    ObjectId id;
    Mesh mesh;
    bool inverse{};
};
struct Item {
    ObjectId id;
    Transform2D transform;
    const Mesh* mesh;
    TextureKey texture = 0;
    Blend blend = Blend::normal;
    Filter filter = Filter::linear;
    Color tint = white;
    bool visible = true;
    SkinInput skin{};
    bool mesh_attachment = false;
    std::array<float, 3> secondary_tint{};
    const ClipMask* clip{};
};

/// Whether the drawn part of `item` lies at `world`. With `rgba` pixels of its texture, a point counts only where the
/// texture and the tint together have at least `minimum_alpha` of 255.
[[nodiscard]] bool covers(const Item& item, Vector2 world, std::span<const std::uint8_t> rgba = {}, std::uint32_t width = 0,
                          std::uint32_t height = 0, std::uint8_t minimum_alpha = 13) noexcept;
/// Entries are painter ordered from back to front. The newest matching triangle wins.
[[nodiscard]] const Item* pick_item(std::span<const Item> items, Vector2 world) noexcept;
[[nodiscard]] ObjectId pick(std::span<const Item> items, Vector2 world) noexcept;
[[nodiscard]] BoundingBox2D bounds(const Item& item) noexcept;
[[nodiscard]] std::vector<ObjectId> select_bounds(std::span<const Item> items, BoundingBox2D region);
[[nodiscard]] Mesh quad(float width, float height);
/// Reference linear blend with a straight-alpha source and opaque destination.
[[nodiscard]] Color composite(Color source, Color destination, Blend mode) noexcept;

struct ClipRange {
    std::uint32_t first{}, count{};
    bool inverse{};
    bool operator==(const ClipRange&) const = default;
};
struct Batch {
    TextureKey texture;
    Blend blend;
    Filter filter;
    std::uint32_t first;
    std::uint32_t count;
    ClipRange clip{};
};
/// Reusable CPU staging. Consecutive compatible items share a draw.
struct UploadIndex {
    std::uint32_t value;
    constexpr UploadIndex(std::uint32_t index) noexcept : value(index) {}
    bool operator==(const UploadIndex&) const = default;
};
static_assert(sizeof(UploadIndex) == sizeof(std::uint32_t));

struct Geometry {
    std::vector<Vertex> vertices;
    std::vector<UploadIndex> indices;
    std::vector<Batch> batches;
    std::vector<SkinRange> skin_ranges;
    void rebuild(std::span<const Item> items);
    void append(std::span<const Item> items);
    void line(Vector2 a, Vector2 b, double width, Color color);
    /// Screen-scaled line with a one-pixel coverage fringe on both sides.
    void antialiased_line(Vector2 a, Vector2 b, double width, double fringe, Color color);
    void rectangle(BoundingBox2D box, double width, Color color);
    void circle(Vector2 center, double radius, double width, Color color);
    /// Filled convex polygon with a coverage fringe. `grow` moves every edge outward first.
    void polygon(std::span<const Vector2> points, double grow, double fringe, Color color);
    /// Ring with a coverage fringe on both sides.
    void ring(Vector2 center, double radius, double width, double fringe, Color color);
    /// Filled circle with a coverage fringe.
    void disc(Vector2 center, double radius, double fringe, Color color);

  private:
    void batch(TextureKey texture, Blend blend, Filter filter, std::uint32_t count, ClipRange clip = {});
};

} // namespace foundation::render
