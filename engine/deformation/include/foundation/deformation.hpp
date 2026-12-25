#pragma once

#include <foundation/project.hpp>

#include <memory>

namespace foundation {

class CompiledRig;

class CompiledMesh {
  public:
    struct Vertex {
        MeshVertexId id;
        Vector2 rest;
        Vector2 uv;
    };

    struct Influence {
        std::size_t bone;
        double weight;
    };
    /// The dense, normalized influence span for a valid vertex index.
    [[nodiscard]] std::span<const Influence> influences(std::size_t vertex) const noexcept {
        if (vertex >= vertices_.size())
            return {};
        const auto first = influence_offsets_[vertex];
        return std::span(influences_).subspan(first, influence_offsets_[vertex + 1] - first);
    }
    [[nodiscard]] std::span<const Transform2D> mesh_to_bone() const noexcept { return mesh_to_bone_; }
    [[nodiscard]] std::span<const std::size_t> used_bones() const noexcept { return used_bones_; }
    [[nodiscard]] Transform2D mesh_to_bind() const noexcept { return mesh_to_bind_; }
    [[nodiscard]] std::span<const Vertex> vertices() const noexcept { return vertices_; }
    [[nodiscard]] std::span<const std::uint32_t> indices() const noexcept { return indices_; }
    [[nodiscard]] ObjectId id() const noexcept { return id_; }
    [[nodiscard]] Revision topology_revision() const noexcept { return topology_revision_; }

    /// Evaluate into caller-owned output. Bone transforms must follow compile-time bind order.
    /// Optional offsets use mesh-local coordinates and dense vertex order.
    /// The attachment transform maps offset vertices into asset-local space before binding.
    /// Discard output on failure, since arithmetic overflow can interrupt evaluation.
    [[nodiscard]] ProjectResult<void> skin(std::span<const Transform2D> bone_world,
                                          std::span<Vector2> output,
                                          std::span<const Vector2> offsets = {},
                                          Transform2D attachment_local = {}) const;

  private:
    friend ProjectResult<std::shared_ptr<const CompiledMesh>> compile_mesh(
        const MeshGeometry&, Transform2D, std::span<const MeshBindBone>);


    ObjectId id_;
    Revision topology_revision_{};
    std::vector<Vertex> vertices_;
    std::vector<std::uint32_t> indices_;
    std::vector<std::size_t> influence_offsets_;
    std::vector<Influence> influences_;
    std::vector<Transform2D> mesh_to_bone_;
    std::vector<std::size_t> used_bones_;
    Transform2D mesh_to_bind_;
};

/// Validates geometry and compiles stable references to dense indices. Empty influence lists
/// produce rigid vertices in bind space. Explicit lists must have a positive finite sum.
[[nodiscard]] ProjectResult<std::shared_ptr<const CompiledMesh>> compile_mesh(
    const MeshGeometry& geometry, Transform2D mesh_to_bind, std::span<const MeshBindBone> bones);

/// Build a welded mesh with its original revision and face IDs. Pair order defines both
/// chains. The caller must check rig dependencies and assign a fresh revision on commit.
[[nodiscard]] ProjectResult<MeshDefinition> weld_mesh_boundary(
    ObjectId mesh, const MeshDefinition& geometry, std::span<const MeshWeldPair> pairs);

/// Triangulate a simple, ordered polygon and optionally insert interior points.
[[nodiscard]] ProjectResult<std::vector<std::array<MeshVertexId, 3>>> triangulate_mesh_boundary(
    std::span<const MeshVertex> vertices, std::span<const MeshVertexId> boundary);

/// Triangulate non-touching closed contours under even-odd fill, retaining every supplied vertex
/// and constrained edge. Rings omit the repeated closing vertex. Bounded to 256 vertices.
[[nodiscard]] ProjectResult<std::vector<std::array<MeshVertexId, 3>>> triangulate_mesh_contours(
    std::span<const MeshVertex> vertices, std::span<const std::vector<MeshVertexId>> contours,
    std::span<const std::array<MeshVertexId, 2>> constraints);

/// Rebuild the triangles of a mesh after points were moved or removed. `before` and `triangles` describe the mesh as it
/// was, `vertices` the points that remain, at their new places. The outline, the holes and `edges` are kept, and the
/// triangles inside get angles that are as even as possible. Points that no triangle used stay unused. A removed outline
/// point joins its neighbors. A vertex that `before` does not have is a new point inside. Refused when the outline or an edge would cross something, or a point would lie outside.
[[nodiscard]] ProjectResult<std::vector<std::array<MeshVertexId, 3>>> refresh_mesh_triangles(
    std::span<const MeshVertex> before, std::span<const MeshTriangle> triangles, std::span<const MeshVertex> vertices,
    std::span<const std::array<MeshVertexId, 2>> edges = {});

/// The affine map from rest positions to UV that a mesh has at a position: the one of the triangle there, or outside the
/// mesh the one of the nearest triangle. Empty for a mesh without usable triangles.
[[nodiscard]] std::optional<Transform2D> mesh_uv_map(
    std::span<const MeshVertex> vertices, std::span<const MeshTriangle> triangles, Vector2 position);

/// The corners of the triangle at a position with their shares, which add up to one. Outside the mesh they belong to the
/// closest place of its border. Empty for a mesh without usable triangles.
using MeshShares = std::array<std::pair<MeshVertexId, double>, 3>;
[[nodiscard]] std::optional<MeshShares> mesh_shares(
    std::span<const MeshVertex> vertices, std::span<const MeshTriangle> triangles, Vector2 position);

/// Places for new points inside a mesh, in even rows with `detail` steps along its longer side. They keep a distance to the
/// outline, to `edges` and to the points that are there, so a second call with the same detail adds hardly any. A longer
/// edge of `edges` gets points on itself at the same spacing. `split_mesh_edges` then gives its parts.
[[nodiscard]] std::vector<Vector2> mesh_fill_points(
    std::span<const MeshVertex> vertices, std::span<const MeshTriangle> triangles, std::uint32_t detail,
    std::span<const std::array<MeshVertexId, 2>> edges = {});

/// The edges, each divided at the vertices that lie on it. The result is sorted and holds no edge twice.
[[nodiscard]] std::vector<std::array<MeshVertexId, 2>> split_mesh_edges(
    std::span<const MeshVertex> vertices, std::span<const std::array<MeshVertexId, 2>> edges);

/// The edges that lie between two of the triangles, sorted and without repetition.
[[nodiscard]] std::vector<std::array<MeshVertexId, 2>> inner_mesh_edges(
    std::span<const std::array<MeshVertexId, 3>> triangles, std::span<const std::array<MeshVertexId, 2>> edges);

/// The triangles, changed only where that lets another one of `edges` lie between two of them. The outline and the inner
/// edges of `fixed` stay. An edge that does not fit is left out.
[[nodiscard]] std::vector<std::array<MeshVertexId, 3>> fit_mesh_edges(std::span<const MeshVertex> vertices,
    std::vector<std::array<MeshVertexId, 3>> triangles, std::span<const std::array<MeshVertexId, 2>> fixed,
    std::span<const std::array<MeshVertexId, 2>> edges);

/// Sample straight-alpha RGBA within a normalized crop. Generate a mesh that follows the outline of the visible
/// pixels with a small margin and covers all of them, or the convex hull of a grid of `resolution` steps.
/// Holes and islands stay when they are clearly larger than the margin. An image with no more pixels than steps
/// gives an exact grid. Many small specks, or an outline that would cross itself, give a grid of `resolution` steps.
/// The same input gives the same mesh. Without `inner_points` only the points of the outline and the holes stay.
/// Positions and UVs are region-local.
[[nodiscard]] ProjectResult<MeshGeometry> mesh_from_alpha(std::span<const std::uint8_t> rgba,
    std::uint32_t width, std::uint32_t height, std::array<double, 4> crop,
    std::uint32_t resolution, std::uint8_t threshold, bool convex_hull, bool inner_points = true);

/// The lines of a drawn outline that cross or touch another one, sorted. Line `i` runs from point `i` to the next one, and
/// the last line of a closed outline back to the first point. Neighbors only count when one runs back over the other.
[[nodiscard]] std::vector<std::size_t> crossing_outline_lines(std::span<const Vector2> outline, bool closed);

/// A mesh inside a drawn outline with 3 to 256 points, in either direction. The points are region-local, like the positions
/// of `mesh_from_alpha`, and keep their order. The triangles are as even as possible in a picture of the given size.
[[nodiscard]] ProjectResult<MeshGeometry> mesh_from_outline(std::span<const Vector2> outline, Vector2 size);

/// Prepare region-derived geometry, attachment and compatible skin mappings for one guarded edit.
[[nodiscard]] ProjectResult<std::vector<ProjectCommand>> mesh_from_region(const Project& project, ObjectId region,
    const MeshGeometry* normalized = nullptr);

enum class WeightPaintMode { add, subtract, replace, smooth };
struct WeightDab {
    Vector2 center;
    double radius;
    double strength;
    double falloff = 1;
};

/// Preview a stroke in mesh-local coordinates. The returned batch can be submitted once with a
/// document revision guard. Locked influences retain their original authoring weights.
[[nodiscard]] ProjectResult<EditMeshVertices> paint_mesh_weights(
    ObjectId mesh, const MeshDefinition& geometry, ObjectId bone, WeightPaintMode mode,
    std::span<const WeightDab> dabs, std::span<const ObjectId> locked = {});

struct WeightCleanupOptions {
    std::optional<double> threshold;
    // Zero disables the cap; otherwise the maximum is the mesh bind palette size.
    std::size_t maximum_influences = 0;
};

/// Plan one selected-vertex edit batch. Failure returns no partial batch.
[[nodiscard]] ProjectResult<EditMeshVertices> clean_mesh_weights(
    ObjectId mesh, const MeshDefinition& geometry, std::span<const MeshVertexId> selection,
    WeightCleanupOptions options, std::span<const ObjectId> locked = {});

/// Plan weights that follow the nearest bone line and blend into its neighbors. `blend` is the width of the
/// transition as a fraction of the average bone length, from 0 for one bone per vertex to 1. `placement` maps the
/// attachment into the mesh. Locked influences keep their weights. Empty edits mean no change.
[[nodiscard]] ProjectResult<EditMeshVertices> plan_smooth_weights(
    ObjectId mesh, const MeshDefinition& geometry, const CompiledRig& rig, Transform2D placement,
    std::span<const MeshVertexId> selection, double blend, std::span<const ObjectId> locked = {});

/// Return the mesh with exactly these bind bones, in this order. Bones that stay keep their bind transform, and new
/// ones take the setup pose. Weights of removed bones go to the remaining ones. New bones start without weights.
[[nodiscard]] ProjectResult<MeshDefinition> bind_mesh_bones(
    const MeshDefinition& geometry, const std::shared_ptr<const CompiledRig>& rig, std::span<const ObjectId> bones);

/// Identity and effective geometry of an attachment resolved in the current edit context.
struct WeightCopyEndpoint {
    ObjectId rig, attachment, mesh;
    const MeshDefinition& geometry;
};

struct WeightCopyPair {
    MeshVertexId source, target;
};

/// Plan exact authored-row replacements for the entire target selection. Both endpoints must
/// belong to the same rig. Paired edges and faces must agree, as must saved bind palettes and
/// locked entries. Nonempty source rows must already sum to one within binary64 roundoff.
/// Failure returns no batch. Empty edits mean no change. Callers must guard the snapshots
/// against edits before submitting the returned batch or equivalent character overrides.
[[nodiscard]] ProjectResult<EditMeshVertices> plan_weight_copy(
    WeightCopyEndpoint source, WeightCopyEndpoint target, std::span<const MeshVertexId> selection,
    std::span<const WeightCopyPair> pairs, std::span<const ObjectId> locked = {});

/// Authored attachment placement and optional character artwork offset in Setup order.
struct WeightProjectionPlacement {
    Transform2D attachment;
    std::optional<Transform2D> artwork_offset;
    bool operator==(const WeightProjectionPlacement&) const = default;
};

/// Resolve the binary64 map from rest to common bind space and reject a nonfinite or
/// ill-conditioned composition. Mesh geometry itself is validated by the planner.
[[nodiscard]] ProjectResult<Transform2D> weight_projection_bind_transform(
    Transform2D mesh_to_bind, WeightProjectionPlacement placement);

/// Plan one weight-only edit for the entire selected submesh in common bind space.
/// Both endpoints contain effective rows. Failure returns no partial batch. Callers must
/// revalidate document, owner, placement and mesh snapshots before committing the result.
[[nodiscard]] ProjectResult<EditMeshVertices> plan_weight_projection(
    WeightCopyEndpoint source, WeightProjectionPlacement source_placement,
    WeightCopyEndpoint target, WeightProjectionPlacement target_placement,
    std::span<const MeshVertexId> selection, std::span<const ObjectId> locked = {});

class CompiledWarp {
  public:
    /// Apply row-major control offsets to the mapped rest points. Strength must be in [0, 1].
    /// Discard output on failure, since arithmetic overflow can interrupt evaluation.
    [[nodiscard]] ProjectResult<void> evaluate(std::span<const Vector2> control_offsets,
                                              double strength, std::span<Vector2> output) const;
    /// Compose the warp after per-vertex mesh-local input offsets. Output remains mesh-local.
    [[nodiscard]] ProjectResult<void> evaluate_shifted(std::span<const Vector2> control_offsets,
                                                      double strength, std::span<const Vector2> input_offsets,
                                                      std::span<Vector2> output) const;
    [[nodiscard]] std::size_t control_count() const noexcept { return control_count_; }

    struct Axis {
        std::array<std::uint32_t, 4> indices;
        std::array<double, 4> weights;
    };
    struct Point {
        Vector2 rest;
        Axis x, y;
    };
    /// Static interpolation map for a device backend. Zero-weight taps are retained.
    [[nodiscard]] std::span<const Point> points() const noexcept { return points_; }
    [[nodiscard]] std::size_t columns() const noexcept { return columns_; }
    [[nodiscard]] WarpGrid grid() const noexcept { return grid_; }

  private:
    friend ProjectResult<CompiledWarp> compile_warp(WarpGrid, std::span<const Vector2>);
    [[nodiscard]] Axis axis(double coordinate, std::uint32_t count) const noexcept;
    [[nodiscard]] Point map_point(Vector2 point) const noexcept;
    [[nodiscard]] ProjectResult<void> evaluate_mapped(std::span<const Vector2> control_offsets, double strength,
                                                     std::span<const Vector2> input_offsets,
                                                     std::span<Vector2> output) const;
    WarpGrid grid_{};
    std::vector<Point> points_;
    std::size_t control_count_{};
    std::size_t columns_{};
    std::size_t taps_{};
};

/// Bakes mesh-local grid weights. Points outside the rectangle receive its nearest edge displacement.
[[nodiscard]] ProjectResult<CompiledWarp> compile_warp(WarpGrid grid, std::span<const Vector2> rest);

} // namespace foundation
