#pragma once

#include "foundation/project.hpp"
#include <tuple>
#include <set>

namespace foundation {

/// Filters the parent's linear map using the specified affine inheritance policy.
[[nodiscard]] Transform2D inherited_transform(Transform2D parent, Inheritance mode) noexcept;

/// Returns the local transforms that keep direct child bones and images in place while `edits` change setup bones.
/// Children that `edits` change themselves are left out. Images are regions and meshes without bone weights; a
/// weighted mesh follows its bones and is not listed. Fails when a changed bone cannot be inverted.
///
/// `posed` can supply world transforms of changed bones before and after the edit, with constraints applied. A bone
/// that a constraint holds does not move, so its children need no change. Other bones use the setup hierarchy.
struct BoneFrames { Transform2D before, after; };
[[nodiscard]] ProjectResult<std::vector<UpdateTransform>> keep_children_in_place(
    const Project& project, std::span<const UpdateTransform> edits, const std::map<ObjectId, BoneFrames>& posed = {});

/// Samples the raw response of a nonempty curve with strictly increasing finite input keys.
[[nodiscard]] double sample_drive_response(const DriveDefinition& binding, double input);

/// Returns structural errors for typed rig nodes in a parent-first document registry.
[[nodiscard]] ProjectResult<void> validate_rig(std::span<const ObjectRecord> records);

/// Applies full setup, then explicit components, preserving inherited shear.
[[nodiscard]] ProjectResult<Transform2D> character_setup(Transform2D base,
                                                         const CharacterBoneOverride& value);
class CompiledRig;
class RigPose;
class CompiledMesh;
class CompiledWarp;
/// Builds a graphics-independent definition from one project's skeleton root.
[[nodiscard]] ProjectResult<std::shared_ptr<const CompiledRig>> compile_rig(const Project& project,
                                                                            ObjectId skeleton);

class CompiledRig {
  public:
    struct Bone {
        ObjectId id;
        std::string name;
        std::optional<std::size_t> parent;
        Transform2D setup;
        BoneDefinition definition;
        std::size_t subtree_end;
    };
    struct Slot {
        ObjectId id;
        std::size_t bone;
        SlotDefinition definition;
    };
    struct PointAttachment { std::size_t bone; Transform2D local; };
    /// Slot-attached markers keyed by their persistent project IDs.
    [[nodiscard]] const std::map<ObjectId, PointAttachment>& point_attachments() const noexcept {
        return point_attachments_;
    }
    struct Region {
        ObjectId id;
        ObjectId slot;
        AssetId asset;
        Transform2D local;
        RegionDefinition definition;
    };
    struct FfdVertex {
        ObjectId id;
        std::size_t dense_vertex;
        Vector2 setup;
    };
    struct Warp {
        ObjectId id;
        std::shared_ptr<const CompiledWarp> mapping;
        double strength;
        bool enabled;
        std::optional<std::size_t> parent;
        std::size_t strength_source;
        std::vector<std::pair<std::size_t, std::size_t>> points;
    };
    struct WarpPoint {
        ObjectId id;
        Vector2 setup;
    };
    struct StackStrength { ObjectId id; double setup; };
    [[nodiscard]] std::span<const StackStrength> stack_strengths() const noexcept { return stack_strengths_; }
    [[nodiscard]] std::span<const ObjectRecord> controls() const noexcept { return controls_; }
    [[nodiscard]] std::span<const Warp> warps() const noexcept { return warps_; }
    [[nodiscard]] std::span<const WarpPoint> warp_points() const noexcept { return warp_points_; }
    [[nodiscard]] std::span<const FfdVertex> ffd_vertices() const noexcept { return ffd_vertices_; }
    [[nodiscard]] std::span<const Bone> bones() const noexcept { return bones_; }
    [[nodiscard]] Transform2D origin() const noexcept { return origin_; }
    [[nodiscard]] std::span<const Slot> slots() const noexcept { return slots_; }
    [[nodiscard]] std::span<const ObjectRecord> skins() const noexcept { return skins_; }
    [[nodiscard]] std::span<const ObjectRecord> constraints() const noexcept { return constraints_; }
    [[nodiscard]] Revision revision() const noexcept { return revision_; }
    [[nodiscard]] DocumentId document() const noexcept { return document_; }
    [[nodiscard]] ObjectId skeleton() const noexcept { return skeleton_; }
    [[nodiscard]] Revision content_revision() const noexcept { return content_revision_; }

  private:
    friend ProjectResult<std::shared_ptr<const CompiledRig>> compile_rig(const Project&, ObjectId);
    friend class RigPose;
    friend class CharacterRigCache;
    Transform2D origin_;
    DocumentId document_;
    ObjectId skeleton_;
    Revision content_revision_ = 0;
    Revision revision_ = 0;
    bool authoring_ = true;
    std::vector<Bone> bones_;
    std::map<ObjectId, std::size_t> indices_;
    std::vector<Slot> slots_;
    std::map<ObjectId, Region> regions_;
    std::map<ObjectId, PointAttachment> point_attachments_;
    struct HitboxAttachment { Transform2D local; BoundingBoxAttachmentDefinition definition; };
    std::map<ObjectId, HitboxAttachment> hitbox_attachments_;
    struct ClipAttachment { Transform2D local; ClippingAttachmentDefinition definition; std::vector<std::uint32_t> indices; };
    std::map<ObjectId, ClipAttachment> clip_attachments_;
    struct PathAttachment {
        Transform2D local, bind;
        PathAttachmentDefinition definition;
        std::map<ObjectId, Transform2D> inverse_binds;
    };
    std::map<ObjectId, PathAttachment> path_attachments_;
    std::map<ObjectId, std::shared_ptr<const CompiledMesh>> meshes_;
    std::map<ObjectId, std::map<ObjectId, Transform2D>> mesh_bind_inverses_;
    std::map<ObjectId, std::vector<DeformerOperation>> mesh_stacks_;
    std::map<std::pair<ObjectId, std::uint64_t>, std::size_t> stack_index_;
    std::vector<StackStrength> stack_strengths_;
    struct MeshAttachment {
        AssetId asset;
        Transform2D local;
        MeshAttachmentDefinition definition;
    };
    std::map<ObjectId, MeshAttachment> mesh_attachments_;
    std::vector<FfdVertex> ffd_vertices_;
    std::map<ObjectId, std::vector<std::size_t>> mesh_ffd_;
    std::vector<Warp> warps_;
    std::vector<WarpPoint> warp_points_;
    std::map<ObjectId, std::vector<std::size_t>> mesh_warps_;
    struct Drive {
        ObjectId id;
        std::size_t source, target;
        DriveDefinition binding;
    };
    std::vector<ObjectRecord> controls_;
    struct DriveGroup {
        ObjectId target;
        AnimationChannel property;
        std::vector<std::size_t> contributors;
    };
    std::vector<Drive> drives_;
    std::vector<DriveGroup> drive_groups_;
    std::vector<std::vector<std::size_t>> control_subscribers_;
    std::vector<bool> driven_control_;
    std::vector<ObjectRecord> skins_, constraints_;
    static constexpr std::size_t no_transform = std::numeric_limits<std::size_t>::max();
    struct PoseOperation {
        enum class Kind { fk, constraint } kind;
        std::size_t index;
        std::size_t parent, local, child, target;
        std::size_t output, child_output;
    };
    std::vector<PoseOperation> pose_operations_;
    std::vector<std::size_t> pose_edges_, pose_edge_offsets_, published_pose_values_;
    std::vector<std::size_t> constraint_operations_;
    bool ordered_constraints_{};
    std::size_t pose_fk_operations_{};
};

/// Active slot hit polygon in evaluated world coordinates.
struct EvaluatedClippingMask {
    ObjectId id, slot, end_slot;
    std::vector<Vector2> vertices;
    bool inverse;
    std::span<const std::uint32_t> indices;
};

/// Evaluated world-space spline controls for an active slot.
struct EvaluatedPath {
    ObjectId id, slot;
    std::vector<PathKnot> knots;
    bool closed;
};

struct EvaluatedHitbox {
    ObjectId id;
    ObjectId slot;
    std::vector<Vector2> vertices;
    BoundingBox2D bounds;
};

struct EvaluatedRegion {
    ObjectId id;
    ObjectId slot;
    AssetId asset;
    Transform2D world;
    RegionDefinition image;
    struct Material {
        std::array<double, 4> tint;
        RigBlend blend;
        std::array<double, 3> secondary_tint{};
    } material;
    int order{};
};
/// Active skinned attachment. Positions are in the same coordinates as the pose's bone palette.
struct EvaluatedMesh {
    ObjectId id;
    ObjectId slot;
    AssetId asset;
    const CompiledMesh* definition;
    std::array<double, 4> tint;
    RigBlend blend;
    int order;
    Transform2D attachment_local;
    bool sparse_weights{};
    Transform2D uv_transform{};
    std::array<double, 3> secondary_tint{};
};

/// Child-first GPU-ready lattice input. Controls are row-major in the associated span.
struct PoseWarp {
    WarpGrid grid;
    std::size_t first_control;
    std::size_t parent;
    double strength;
    static constexpr auto root = std::numeric_limits<std::size_t>::max();
};
struct MeshDeformationInput {
    std::span<const Vector2> offsets;
    std::span<const PoseWarp> warps;
    std::span<const Vector2> controls;
    Matrix2 warp_linear;
};

/// Opt-in authoring snapshot. Intermediate coordinates are mesh-local and final coordinates are posed.
struct MeshStageResult {
    DeformerKind kind;
    std::uint64_t operation;
    bool enabled;
    bool posed_space;
    std::vector<Vector2> positions;
};

struct RigDiagnostic {
    ObjectId constraint;
    std::string_view code;
};

/// Resolved character inputs. Instances own separate mutable poses.
struct ResolvedCharacter {
    std::shared_ptr<const CompiledRig> definition;
    ObjectId skin;
    std::map<ObjectId, CharacterRegionOverride> regions;
    std::map<ObjectId, double> controls;
    std::map<ObjectId, CharacterMeshWeights> mesh_weights;
};

/// Owner-thread cache. Equal setup overrides share their compiled definition.
class CharacterRigCache {
  public:
    [[nodiscard]] ProjectResult<ResolvedCharacter> resolve(const Project& project, ObjectId character,
                                                           const Project* external = nullptr);

  private:
    struct Variant {
        std::map<ObjectId, CharacterBoneOverride> bones;
        std::map<ObjectId, CharacterConstraintOverride> constraints;
        std::shared_ptr<const CompiledRig> definition;
    };
    DocumentId document_;
    std::map<std::tuple<DocumentId, Revision, ObjectId>, std::vector<Variant>> rigs_;
};

/// Mutable animation input and evaluated output for one instance of a shared definition.
class RigPose {
  public:
    explicit RigPose(std::shared_ptr<const CompiledRig> definition, ObjectId skin = {},
                     std::map<ObjectId, CharacterRegionOverride> regions = {},
                     std::map<ObjectId, double> controls = {},
                     std::map<ObjectId, CharacterMeshWeights> weights = {});
    [[nodiscard]] std::optional<Transform2D> bone_override(ObjectId id) const;
    void clear_override(ObjectId id);
    struct DriveParameters {
        double scale, offset;
        bool operator==(const DriveParameters&) const = default;
    };
    using DrivePreview = std::map<ObjectId, DriveParameters>;
    /// Replace transient response parameters without recompiling the dependency graph.
    void preview_drives(const DrivePreview& values);
    using LengthPreview = std::map<ObjectId, double>;
    void preview_lengths(const LengthPreview& lengths);
    [[nodiscard]] double bone_length(std::size_t index) const;
    using StackPreview = std::map<std::pair<ObjectId, std::uint64_t>, double>;
    /// Transient strength for unbound mesh operations, keyed by mesh and operation.
    void preview_stack(const StackPreview& values) { preview_stack_ = values; }
    [[nodiscard]] bool override_bone(ObjectId id, Transform2D value);
    void clear_target(ObjectId id);
    [[nodiscard]] bool override_target(ObjectId id, Vector2 position);
    void clear_slot_override(ObjectId slot);
    [[nodiscard]] bool override_slot(ObjectId slot, std::string key);
    [[nodiscard]] bool select_skin(ObjectId id);
    void reset();
    /// Clear sampled animation inputs, retaining explicit editor pose overrides.
    void clear_animation();
    /// Evaluates deterministic FK and ordered constraints. Views are valid until the next edit.
    void evaluate();
    /// Recompute all pose outputs from the current inputs for diagnostics and equivalence checks.
    void reevaluate_full();
    /// Borrow-free transient overrides of stable warp point offsets for an editor gesture.
    using WarpCellPreview = std::map<std::pair<ObjectId, std::size_t>, Vector2>;
    void preview_warp_points(const std::map<ObjectId, Vector2>& points, const WarpCellPreview& cells = {}) {
        if (preview_warp_points_ != points) {
            preview_warp_points_ = points;
            drives_valid_ = false;
        }
        preview_warp_cells_ = cells;
    }
    using RestPositions = std::map<MeshVertexId, Vector2>;
    /// Evaluates temporary replacement rest positions on every attachment of this mesh.
    void preview_mesh_rest(ObjectId mesh, const RestPositions& positions);
    using AttachmentPlacements = std::map<ObjectId, Transform2D>;
    /// Evaluates temporary local transforms of mesh attachments. The bones still bend each mesh.
    void preview_mesh_placements(const AttachmentPlacements& placements) { mesh_placements_ = placements; }
    void preview_ffd_points(const std::map<ObjectId, Vector2>& points) {
        if (preview_ffd_points_ != points) {
            preview_ffd_points_ = points;
            drives_valid_ = false;
        }
    }
    /// Offsets vertices of one mesh that have no FFD binding, as if they had one.
    void preview_ffd_vertices(ObjectId mesh, const RestPositions& offsets) {
        preview_ffd_mesh_ = mesh;
        preview_ffd_vertices_ = offsets;
    }
    [[nodiscard]] bool bone_active(std::size_t index) const { return active_bones_[index]; }
    [[nodiscard]] bool constraint_active(std::size_t index) const { return active_constraints_[index]; }
    /// The settings of a constraint in this pose, with animated and driven values and with inactive ones disabled.
    [[nodiscard]] ConstraintDefinition constraint_settings(std::size_t index) const;
    [[nodiscard]] std::span<const Transform2D> world() const noexcept { return world_; }
    [[nodiscard]] std::span<const Transform2D> local() const noexcept { return local_; }
    /// Editable input at a valid dense bone index, before driven values and constraints.
    [[nodiscard]] Transform2D authored_local(std::size_t index) const noexcept;
    /// Evaluated world origin and basis of a point attachment in this pose.
    [[nodiscard]] std::optional<Transform2D> point_attachment_transform(ObjectId id) const;
    /// Selected masks before resolving overlapping painter ranges.
    [[nodiscard]] std::span<const EvaluatedPath> paths() const noexcept { return paths_; }
    [[nodiscard]] std::span<const EvaluatedClippingMask> clipping_masks() const noexcept { return clipping_masks_; }
    /// Evaluated draw order including slots with no visible attachment, available when a mask is selected.
    [[nodiscard]] std::span<const ObjectId> painter_slots() const noexcept { return painter_slots_; }
    [[nodiscard]] std::span<const EvaluatedHitbox> hitboxes() const noexcept { return hitboxes_; }
    [[nodiscard]] std::span<const EvaluatedRegion> regions() const noexcept { return regions_; }
    [[nodiscard]] std::optional<Vector2> animated_position(ObjectId constraint) const;
    /// Sets a transient instance control override. Empty restores the animation/setup value.
    [[nodiscard]] bool override_control(ObjectId id, std::optional<double> value);
    [[nodiscard]] std::optional<double> control_value(ObjectId id) const;
    /// Active mesh views remain valid until the next evaluation or pose destruction.
    /// Sample alternative influences at one active vertex without modifying the pose.
    [[nodiscard]] std::optional<Vector2> sample_mesh_weight_preview(const EvaluatedMesh& attachment,
        std::size_t vertex, std::span<const MeshInfluence> influences) const;
    [[nodiscard]] std::span<const Vector2> mesh_positions(ObjectId attachment) const noexcept;
    /// Pre-skin offsets for an active attachment, or an empty span for an undeformed rest mesh.
    [[nodiscard]] std::span<const Vector2> mesh_skin_offsets(ObjectId attachment) const;
    /// Inputs used by the viewport compute path. The CPU positions remain available for picking and fallback.
    /// Orientation parity of uniform stack affines and common skinning, relative to bind geometry.
    [[nodiscard]] bool mesh_uniform_reflection(const EvaluatedMesh& attachment) const;
    [[nodiscard]] MeshDeformationInput mesh_deformation(ObjectId attachment) const;
    /// Number of active attachments whose geometry was recomputed in the last evaluation.
    [[nodiscard]] std::size_t recomputed_drive_curves() const noexcept { return recomputed_drive_curves_; }
    /// Target and channel pairs reduced from their ordered contributors on the last evaluation.
    [[nodiscard]] std::span<const std::pair<ObjectId, AnimationChannel>> recomputed_driven_properties() const noexcept {
        return recomputed_driven_properties_;
    }
    [[nodiscard]] std::size_t recomputed_meshes() const noexcept { return recomputed_meshes_; }
    /// Enabled stack operations whose previous result was reused on the last update.
    [[nodiscard]] std::size_t reused_stack_stages() const noexcept { return reused_stack_stages_; }
    /// Active nonlinear warp stages whose previous result was reused on the last update.
    [[nodiscard]] std::size_t reused_warp_stages() const noexcept { return reused_warp_stages_; }
    /// Stable bone IDs whose world transform was recomputed, in execution order.
    [[nodiscard]] std::span<const ObjectId> recomputed_bones() const noexcept { return recomputed_bones_; }
    /// Number of compiled constrained FK versions that did not run on the last incremental update.
    [[nodiscard]] std::size_t skipped_fk_versions() const noexcept { return skipped_fk_versions_; }
    /// Stable constraint IDs whose solver ran on the last evaluation.
    [[nodiscard]] std::span<const ObjectId> recomputed_constraints() const noexcept {
        return recomputed_constraints_;
    }
    /// Stable constraint IDs whose ordered input matched the cached solve.
    [[nodiscard]] std::span<const ObjectId> reused_constraints() const noexcept {
        return reused_constraints_;
    }
    struct EvaluatedStage {
        ObjectId attachment;
        DeformerKind kind;
        std::uint64_t operation;
    };
    /// Ordered attachment stack operations executed on the last pose update.
    [[nodiscard]] std::span<const EvaluatedStage> recomputed_stack_stages() const noexcept { return recomputed_stack_stages_; }
    /// Attachment and warp IDs evaluated on the last pose update, in evaluation order.
    [[nodiscard]] std::span<const std::pair<ObjectId, ObjectId>> recomputed_warp_stages() const noexcept {
        return recomputed_warp_stages_;
    }
    /// Inspect active layers without invalidating the live instance or changing the document.
    [[nodiscard]] ProjectResult<std::vector<MeshStageResult>> inspect_mesh_stages(ObjectId attachment) const;
    [[nodiscard]] std::span<const EvaluatedMesh> meshes() const noexcept { return meshes_; }
    [[nodiscard]] std::span<const RigDiagnostic> diagnostics() const noexcept { return diagnostics_; }
    /// Commits explicit bone overrides as one guarded project group.
    [[nodiscard]] ProjectResult<EditReceipt> commit_overrides(Project& project) const;

  private:
    struct SequenceSample {
        std::optional<std::uint32_t> index;
        std::optional<double> rate;
        std::optional<SequenceMode> mode;
        AnimationTick elapsed{};
    };
    std::map<ObjectId, SequenceSample> animated_sequences_;
    AnimationTick sequence_elapsed_{};
    struct PhysicsState { Vector2 position{}, velocity{}; AnimationTick tick{}; };
    std::map<ObjectId, PhysicsState> physics_states_;
    AnimationTick physics_tick_{};
    bool physics_integrate_{};
    std::set<ObjectId> physics_reset_targets_;
    bool physics_active_{};
    [[nodiscard]] AssetId sequence_asset(ObjectId attachment, AssetId fallback,
                                         const ImageSequence& settings) const;
    friend class AnimationMixer;
    [[nodiscard]] double mesh_stage_strength(ObjectId mesh, const DeformerOperation& operation) const;

    struct AnimatedSlot {
        std::optional<std::string> key;
        std::array<double, 4> tint;
        int order;
        bool operator==(const AnimatedSlot&) const = default;
    };
    struct AnimatedConstraint {
        double mix;
        int bend;
        Vector2 position;
        std::array<double, 4> influences;
        double path_position, path_spacing, path_rotation_mix;
        double physics_inertia, physics_damping, physics_strength;
        Vector2 physics_force;
        explicit AnimatedConstraint(const ConstraintDefinition& c = {})
            : mix(c.mix), bend(c.bend), position(c.position), influences(c.influences),
              path_position(c.path_position), path_spacing(c.path_spacing), path_rotation_mix(c.path_rotation_mix),
              physics_inertia(c.physics_inertia), physics_damping(c.physics_damping),
              physics_strength(c.physics_strength), physics_force(c.physics_force) {}
        bool operator==(const AnimatedConstraint&) const = default;
    };
    std::vector<Transform2D> animated_bones_;
    std::vector<AnimatedSlot> animated_slots_;
    std::vector<AnimatedConstraint> animated_constraints_;
    std::vector<AnimatedSlot> driven_slots_, last_drive_slots_;
    std::vector<AnimatedConstraint> driven_constraints_, last_drive_constraints_, previous_driven_constraints_;
    bool driven_order_{};
    std::vector<double> control_setup_;
    std::vector<double> animated_controls_, evaluated_controls_;
    std::vector<std::optional<double>> control_overrides_, last_drive_overrides_;
    std::vector<double> drive_controls_, last_drive_controls_, last_drive_strengths_;
    std::vector<Vector2> last_drive_ffd_, last_drive_warp_points_;
    std::vector<std::optional<std::pair<double, double>>> drive_response_cache_;
    using DrivenValue = std::variant<double, int, std::optional<std::string>>;
    struct DriveGroupCache {
        DrivenValue base, output;

        bool writes_order{};
        bool valid{};
    };
    std::vector<DriveGroupCache> drive_group_cache_;
    std::vector<double> previous_evaluated_controls_;
    std::vector<bool> dirty_drive_groups_;

    std::vector<std::pair<ObjectId, AnimationChannel>> recomputed_driven_properties_;

    std::size_t recomputed_drive_curves_{};
    bool drives_valid_{};
    std::vector<std::array<double, 7>> driven_bones_, previous_driven_bones_;
    std::vector<Vector2> driven_ffd_, driven_warp_points_;
    std::vector<double> driven_warp_strengths_, animated_stack_strengths_, driven_stack_strengths_, last_drive_stack_strengths_;
    std::vector<Vector2> animated_ffd_;
    std::vector<double> animated_warp_strengths_;
    std::vector<Vector2> animated_warp_points_;
    LengthPreview length_preview_;
    DrivePreview drive_preview_;
    StackPreview preview_stack_;
    std::map<ObjectId, Vector2> preview_warp_points_, preview_ffd_points_;
    ObjectId preview_ffd_mesh_;
    RestPositions preview_ffd_vertices_;
    WarpCellPreview preview_warp_cells_;
    std::vector<Vector2> warp_controls_scratch_;
    std::vector<std::vector<Vector2>> nested_warp_inputs_;
    std::vector<Vector2> mesh_offset_scratch_;
    bool animated_order_ = false;
    void fk(std::size_t first, std::size_t last, bool force = false);
    void evaluate_path_constraint(const ConstraintDefinition& c);
    [[nodiscard]] bool solve_constraint(const ConstraintDefinition& definition, Transform2D parent,
                                        Transform2D transform_target, Vector2 target,
                                        Transform2D& first, Transform2D& second) const;
    [[nodiscard]] Transform2D input_local(std::size_t index) const;
    void evaluate_impl(bool reference);
    void evaluate_constraint_graph();
    void attachments();
    void evaluate_drives();
    std::shared_ptr<const CompiledRig> definition_;
    std::vector<Transform2D> local_, world_;
    struct BoneInputs {
        Transform2D parent, local;
        bool operator==(const BoneInputs&) const = default;
    };
    std::vector<std::optional<BoneInputs>> bone_stamps_;
    std::vector<ObjectId> recomputed_bones_;
    std::size_t skipped_fk_versions_{};
    std::vector<std::optional<Transform2D>> overrides_;
    struct ConstraintInputs {
        ConstraintDefinition settings;
        Transform2D parent, bone, child, transform_target;
        Vector2 target;
        bool operator==(const ConstraintInputs&) const = default;
    };
    std::vector<std::optional<ConstraintInputs>> constraint_inputs_;
    std::vector<std::optional<Vector2>> previous_targets_;
    std::vector<ConstraintDefinition> previous_constraint_settings_;
    std::vector<Transform2D> pose_values_;
    std::vector<std::size_t> pose_queue_;
    std::vector<bool> pose_queued_, constraint_failed_, constraint_ran_;
    bool pose_graph_valid_{}, constraint_inputs_dirty_{};
    std::vector<ObjectId> recomputed_constraints_, reused_constraints_;
    std::vector<std::optional<Vector2>> targets_;
    std::map<ObjectId, std::string> slot_overrides_;
    std::map<ObjectId, CharacterRegionOverride> appearance_;
    std::map<ObjectId, CharacterMeshWeights> weights_;
    std::map<ObjectId, std::vector<std::size_t>> weight_bones_;
    ObjectId default_skin_, active_skin_;
    std::vector<bool> active_bones_, active_constraints_;
    void update_skin_membership();
    std::vector<EvaluatedClippingMask> clipping_masks_;
    std::vector<EvaluatedPath> paths_;
    std::vector<ObjectId> painter_slots_;
    std::vector<EvaluatedHitbox> hitboxes_;
    std::vector<EvaluatedRegion> regions_;
    std::vector<EvaluatedMesh> meshes_;
    std::map<ObjectId, std::vector<Vector2>> mesh_positions_, mesh_skin_offsets_;
    struct MeshInputStamp {
        Transform2D local;
        std::vector<Transform2D> palette;
        std::vector<Vector2> properties;
        WarpCellPreview virtual_cells;
        RestPositions rest_preview;
        bool valid{};
    };
    std::map<ObjectId, MeshInputStamp> mesh_stamps_;
    std::vector<Transform2D> palette_stamp_;
    std::vector<Vector2> property_stamp_;
    WarpCellPreview warp_cell_stamp_;
    AttachmentPlacements mesh_placements_;
    ObjectId rest_preview_mesh_;
    RestPositions rest_preview_positions_;
    std::vector<Vector2> rest_preview_offsets_, warp_preview_input_;

    std::size_t recomputed_meshes_{}, reused_stack_stages_{}, reused_warp_stages_{};
    struct MeshOffsetStageCache {
        double strength{};
        std::vector<Vector2> input, parameters, output;
        bool valid{};
    };
    std::map<ObjectId, std::map<std::uint64_t, MeshOffsetStageCache>> mesh_offset_stage_cache_;
    std::vector<Vector2> ffd_parameter_scratch_;
    struct WarpStageCache {
        double strength{};
        std::vector<Vector2> controls, child_input, positions;
        bool valid{};
    };
    std::map<ObjectId, std::map<std::size_t, WarpStageCache>> warp_stage_cache_;
    std::vector<std::pair<ObjectId, ObjectId>> recomputed_warp_stages_;
    std::vector<EvaluatedStage> recomputed_stack_stages_;
    struct MeshWarpState {
        std::vector<Vector2> offsets, root_displacement, controls;
        std::vector<PoseWarp> warps;
        Matrix2 linear;
    };
    std::map<ObjectId, MeshWarpState> mesh_warp_state_;
    ObjectId inspected_attachment_;
    std::vector<MeshStageResult> inspected_stages_;
    std::vector<RigDiagnostic> diagnostics_;
    std::size_t first_dirty_ = 0, last_dirty_ = 0;
};

} // namespace foundation
