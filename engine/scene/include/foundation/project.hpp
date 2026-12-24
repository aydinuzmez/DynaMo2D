#pragma once

#include "foundation/math.hpp"

#include <array>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace foundation {

/// A stable token. Zero in both fields is invalid. Tags prevent mixing identity domains.
template <typename Tag>
struct StableId {
    std::uint64_t scope = 0;
    std::uint64_t sequence = 0;
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return scope != 0 && sequence != 0; }
    auto operator<=>(const StableId&) const = default;
};

using ObjectId = StableId<struct ObjectTag>;
using AssetId = StableId<struct AssetTag>;
using DocumentId = StableId<struct DocumentTag>;
using Properties = std::map<std::string, std::string, std::less<>>;
using Revision = std::uint64_t;

enum class ProjectErrorCode {
    invalid_id, invalid_name, invalid_transform, invalid_reference, cycle, singular_parent,
    invalid_path, duplicate, stale_revision, wrong_document, empty_transaction, no_history,
    reentrant_edit, exhausted, malformed, unsupported_version, io, read_only
};

/// Stable machine name for an error code.
[[nodiscard]] std::string_view error_name(ProjectErrorCode code) noexcept;

struct ProjectError {
    ProjectErrorCode code;
    std::string detail;
    std::optional<std::size_t> command_index = {};
};

template <typename T>
using ProjectResult = std::expected<T, ProjectError>;

/// Affine parent inheritance for bone nodes.
enum class Inheritance { full, translation_only, no_rotation_or_reflection, no_scale, no_scale_or_reflection };
enum class RigBlend { normal, additive, multiply, screen };
struct SkeletonDefinition { bool operator==(const SkeletonDefinition&) const = default; };
struct BoneDefinition {
    double length=40;
    Inheritance inheritance=Inheritance::full;
    bool visible=true;
    std::uint32_t display_rgb=0x64d4dc;
    bool operator==(const BoneDefinition&) const = default;
};
struct SlotDefinition {
    int order=0;
    std::string key;
    bool visible=true;
    std::array<double,4> tint{1,1,1,1};
    RigBlend blend=RigBlend::normal;
    std::array<double,3> secondary_tint{};
    bool operator==(const SlotDefinition&) const = default;
};
enum class SequenceMode { hold, once, loop };
inline constexpr std::size_t max_sequence_frames = 1024;
inline constexpr double max_sequence_rate = 1000;
struct ImageSequence {
    std::vector<AssetId> frames{};
    std::uint32_t index{};
    double rate{24};
    SequenceMode mode{SequenceMode::hold};
    bool operator==(const ImageSequence&) const = default;
};
struct RegionDefinition {
    Vector2 dimensions{64,64};
    Vector2 pivot{0.5,0.5};
    std::array<double,4> uv{0,0,1,1};
    std::array<double,4> tint{1,1,1,1};
    bool visible=true;
    ImageSequence sequence{};
    bool operator==(const RegionDefinition&) const = default;
};
struct SkinEntry {
    ObjectId slot;
    std::string key;
    ObjectId region;
    bool operator==(const SkinEntry&) const = default;
};
struct SkinDefinition {
    bool fallback=false;
    std::vector<SkinEntry> entries;
    std::vector<ObjectId> bones{}, constraints{};
    bool operator==(const SkinDefinition&) const = default;
};
enum class ConstraintKind { aim, two_bone, transform, path, physics };
struct ConstraintDefinition {
    ConstraintKind kind=ConstraintKind::aim;
    ObjectId bone;
    ObjectId child{};
    ObjectId target{};
    Vector2 position{};
    int order=0;
    bool enabled=true;
    double mix=1;
    int bend=1;
    bool local=false;
    Transform2D offset{};
    std::array<double,4> influences{1,1,1,1};
    bool compress=false;
    bool stretch=false;
    double softness=0;
    std::vector<ObjectId> path_bones{};
    double path_position{}, path_spacing{}, path_rotation_mix{1};
    bool path_position_percent{}, path_spacing_percent{}, path_tangent{true};
    double physics_inertia{1}, physics_damping{0.5}, physics_strength{10};
    Vector2 physics_force{};
    bool operator==(const ConstraintDefinition&) const = default;
};
/// Sparse setup replacements keyed by a persistent source bone ID.
struct CharacterBoneOverride {
    std::optional<Transform2D> setup;
    std::optional<double> length;
    std::optional<Vector2> translation{};
    std::optional<double> rotation{};
    std::optional<Vector2> scale{};
    bool operator==(const CharacterBoneOverride&) const = default;
};
/// An expected source document snapshot for a rig stored in a registered project file.
struct ExternalRigPin {
    DocumentId document;
    Revision revision;
    bool operator==(const ExternalRigPin&) const = default;
};
struct CharacterRegionOverride {
    AssetId image{};
    std::optional<Transform2D> offset{};
    std::optional<Transform2D> uv_transform{};
    bool operator==(const CharacterRegionOverride&) const = default;
};
struct CharacterConstraintOverride {
    std::optional<double> mix;
    std::optional<int> bend;
    bool operator==(const CharacterConstraintOverride&) const = default;
};
/// One tick is 1/48000 second. Key and marker IDs have clip-local scope.
using AnimationTick = std::int64_t;
inline constexpr AnimationTick animation_ticks_per_second = 48000;
inline constexpr AnimationTick max_animation_tick = AnimationTick{1} << 52;
enum class AnimationChannel { translation_x, translation_y, rotation, scale_x, scale_y, shear_x, shear_y,
                              tint_r, tint_g, tint_b, tint_a, attachment, draw_order, constraint_mix, ik_bend,
                              constraint_x, constraint_y, constraint_translation, constraint_rotation,
                              constraint_scale, constraint_shear, ffd_x, ffd_y, warp_strength, warp_point_x, warp_point_y, control_value, stack_strength, sequence_index, sequence_rate, sequence_mode, path_position, path_spacing,
                              path_rotation_mix, physics_inertia, physics_damping, physics_strength,
                              physics_force_x, physics_force_y, physics_reset };
enum class Interpolation { stepped, linear, bezier };
struct AnimationKey {
    std::uint64_t id{};
    AnimationTick time{};
    std::variant<double, std::string> value{0.0};
    Interpolation interpolation = Interpolation::linear;
    std::array<double, 4> handles{1.0/3, 1.0/3, 2.0/3, 2.0/3};
    bool operator==(const AnimationKey&) const = default;
};
struct AnimationTrack {
    ObjectId target;
    AnimationChannel channel;
    std::vector<AnimationKey> keys;
    bool operator==(const AnimationTrack&) const = default;
};
struct AnimationEvent {
    std::uint64_t id{};
    AnimationTick time{};
    std::string name;
    std::variant<std::monostate, bool, double, std::string> payload;
    bool operator==(const AnimationEvent&) const = default;
};
struct AnimationDefinition {
    ObjectId rig;
    AnimationTick duration{};
    unsigned frames_per_second = 24;
    std::optional<std::pair<AnimationTick, AnimationTick>> loop{};
    std::vector<AnimationTrack> tracks{};
    std::vector<AnimationEvent> events{};
    std::uint64_t last_identity{};
    AnimationTick audio_offset{};
    bool operator==(const AnimationDefinition&) const = default;
};

using MeshVertexId = StableId<struct MeshVertexTag>;
using MeshFaceId = StableId<struct MeshFaceTag>;

struct MeshInfluence {
    ObjectId bone;
    double weight;
    bool operator==(const MeshInfluence&) const = default;
};

struct CharacterMeshWeights {
    Revision topology_revision{};
    std::map<MeshVertexId, std::vector<MeshInfluence>> vertices;
    bool operator==(const CharacterMeshWeights&) const = default;
};

/// Rig reference and per-character setup and appearance. External links use the object's asset.
struct CharacterDefinition {
    ObjectId skeleton;
    ObjectId skin;
    std::map<ObjectId, CharacterBoneOverride> bones;
    std::optional<ExternalRigPin> external{};
    std::map<ObjectId, CharacterRegionOverride> regions{};
    std::map<ObjectId, CharacterConstraintOverride> constraints{};
    std::map<ObjectId, double> controls{};
    std::map<ObjectId, CharacterMeshWeights> mesh_weights{};
    bool operator==(const CharacterDefinition&) const = default;
};
struct MeshVertex {
    MeshVertexId id;
    Vector2 position;
    Vector2 uv;
    std::vector<MeshInfluence> influences;
    bool operator==(const MeshVertex&) const = default;
};

struct MeshTriangle {
    MeshFaceId id;
    std::array<MeshVertexId, 3> vertices;
    bool operator==(const MeshTriangle&) const = default;
};

/// Authoring geometry. Persistent meshes obtain their mesh ID from the owning project record.
struct MeshGeometry {
    ObjectId id;
    Revision topology_revision{};
    std::vector<MeshVertex> vertices;
    std::vector<MeshTriangle> triangles;
    bool operator==(const MeshGeometry&) const = default;
};

/// All bind transforms map into the same bind space.
struct MeshBindBone {
    ObjectId id;
    Transform2D world;
    bool operator==(const MeshBindBone&) const = default;
};

enum class DeformerKind { ffd, warp, affine, skinning };

/// Operation identity is local to its owning mesh (the stack ID).
struct DeformerOperation {
    std::uint64_t id;
    DeformerKind kind;
    bool enabled = true;
    double strength = 1;
    Transform2D affine;
    bool operator==(const DeformerOperation&) const = default;
};

/// Rest geometry and bind palette shared by mesh attachments in the owning skeleton.
struct MeshDefinition {
    Revision topology_revision{};
    std::vector<MeshVertex> vertices;
    std::vector<MeshTriangle> triangles;
    Transform2D mesh_to_bind;
    std::vector<MeshBindBone> bones;
    Properties metadata;
    std::vector<DeformerOperation> stack;
    /// Own edges, which every rebuild of the triangles keeps. Each one is sorted, joins two vertices, and lies between two
    /// faces. An edit that leaves an edge without these faces drops it. The runtime package does not have them.
    std::vector<std::array<MeshVertexId, 2>> edges{};
    bool operator==(const MeshDefinition&) const = default;
};

/// A textured slot attachment referencing a mesh asset in the same skeleton.
struct MeshAttachmentDefinition {
    ObjectId mesh;
    std::array<double, 4> tint{1, 1, 1, 1};
    bool visible = true;
    Transform2D uv_transform{};
    ImageSequence sequence{};
    ObjectId source_attachment{};
    bool inherit_ffd = true;
    bool inherit_sequence = false;
    bool operator==(const MeshAttachmentDefinition&) const = default;
};

/// Sparse animatable vertex binding. Its object ID is the track target.
struct FfdVertexDefinition {
    MeshVertexId vertex;
    Vector2 offset;
    bool operator==(const FfdVertexDefinition&) const = default;
};

enum class WarpInterpolation { bilinear, cubic_bspline };

struct WarpGrid {
    Vector2 minimum;
    Vector2 maximum;
    std::uint32_t columns;
    std::uint32_t rows;
    WarpInterpolation interpolation = WarpInterpolation::bilinear;
    bool operator==(const WarpGrid&) const = default;
};

/// Mesh-local lattice. Edited control points are stored as children with stable object IDs.
struct WarpDefinition {
    WarpGrid grid;
    double strength = 1;
    bool enabled = true;
    std::vector<ObjectId> additional_meshes{};
    bool operator==(const WarpDefinition&) const = default;
};

struct WarpPointDefinition {
    std::uint32_t column{};
    std::uint32_t row{};
    Vector2 offset;
    bool operator==(const WarpPointDefinition&) const = default;
};

enum class ControlValueKind { scalar, boolean, discrete };

struct ControlDefinition {
    ControlValueKind kind = ControlValueKind::scalar;
    double value{};
    double minimum = -1;
    double maximum = 1;
    bool clamp = true;
    std::string description;
    std::string unit;
    std::string group;
    int order{};
    bool operator==(const ControlDefinition&) const = default;
};

enum class DriveCombination { override_value, add, multiply };
enum class ResponseInterpolation { stepped, linear, smooth };

struct ResponseKey {
    double input;
    double output;
    bool operator==(const ResponseKey&) const = default;
};

struct DriveDefinition {
    ObjectId source;
    ObjectId target;
    AnimationChannel property;
    std::vector<ResponseKey> response;
    DriveCombination combination = DriveCombination::add;
    ResponseInterpolation interpolation = ResponseInterpolation::linear;
    double scale = 1;
    double offset{};
    bool enabled = true;
    std::vector<std::string> attachment_choices{};
    bool operator==(const DriveDefinition&) const = default;
};

/// The object ID names an animatable strength for an explicit stack operation.
struct StackStrengthDefinition {
    std::uint64_t operation;
    bool operator==(const StackStrengthDefinition&) const = default;
};

struct PointAttachmentDefinition { bool operator==(const PointAttachmentDefinition&) const = default; };

struct ReferenceImageDefinition {
    bool visible = true;
    /// Artwork that is not attached to a bone yet. Editors draw it above the rigs, and other reference images below.
    bool loose = false;
    bool operator==(const ReferenceImageDefinition&) const = default;
};

/// Ordered local polygon used as a non-rendering slot attachment.
struct BoundingBoxAttachmentDefinition {
    std::vector<Vector2> vertices;
    bool operator==(const BoundingBoxAttachmentDefinition&) const = default;
};

/// A slot-owned local polygon masking subsequent slots through end_slot.
struct ClippingAttachmentDefinition {
    std::vector<Vector2> vertices;
    ObjectId end_slot;
    bool inverse = false;
    bool operator==(const ClippingAttachmentDefinition&) const = default;
};

struct PathControl {
    Vector2 position{};
    std::vector<MeshInfluence> influences{};
    bool operator==(const PathControl&) const = default;
};
struct PathKnot {
    MeshVertexId id;
    PathControl position, incoming, outgoing;
    bool operator==(const PathKnot&) const = default;
};
struct PathAttachmentDefinition {
    std::vector<PathKnot> knots;
    bool closed{};
    bool operator==(const PathAttachmentDefinition&) const = default;
};

using RigDefinition=std::variant<std::monostate,SkeletonDefinition,BoneDefinition,SlotDefinition,
                                 RegionDefinition,SkinDefinition,ConstraintDefinition,CharacterDefinition,AnimationDefinition,
                                 MeshDefinition,MeshAttachmentDefinition,FfdVertexDefinition,WarpDefinition,WarpPointDefinition,ControlDefinition,DriveDefinition,StackStrengthDefinition,PointAttachmentDefinition,ReferenceImageDefinition,BoundingBoxAttachmentDefinition,ClippingAttachmentDefinition,PathAttachmentDefinition>;

/// Returns the sequence field on a region or mesh attachment.
[[nodiscard]] inline const ImageSequence* image_sequence(const RigDefinition& definition) noexcept {
    if (const auto* region = std::get_if<RegionDefinition>(&definition)) return &region->sequence;
    if (const auto* mesh = std::get_if<MeshAttachmentDefinition>(&definition)) return &mesh->sequence;
    return nullptr;
}

/// Refers to the object created by an earlier zero-based command in the same group.
/// Valid only in typed rig creation, UpdateRig and rig reference fields.
[[nodiscard]] constexpr ObjectId rig_transaction_ref(std::size_t index) noexcept {
    return {0,static_cast<std::uint64_t>(index)+1};
}

/// Authoring data for one hierarchy node.
struct ObjectRecord {
    ObjectId id;
    std::string name;
    ObjectId parent{};
    Transform2D local{};
    AssetId asset{};
    RigDefinition rig{};
    std::optional<std::uint64_t> sibling_order{};
    bool operator==(const ObjectRecord&) const = default;
};

struct ProjectMetadata {
    std::string name = "Untitled";
    Properties fields;
    bool operator==(const ProjectMetadata&) const = default;
};

/// Project-relative UTF-8 asset path and adapter-defined string metadata.
struct AssetRecord {
    AssetId id;
    std::string path;
    Properties metadata;
    bool linked = false;
    bool operator==(const AssetRecord&) const = default;
};

enum class ReparentMode { preserve_local, preserve_world };
struct CreateObject { std::string name; ObjectId parent{}; Transform2D local{}; AssetId asset{}; RigDefinition rig{}; std::optional<std::size_t> parent_command{}; std::optional<std::size_t> asset_command{}; };
struct DeleteObject { ObjectId id; }; // Deletes the subtree.
struct RenameObject { ObjectId id; std::string name; };
struct UpdateTransform { ObjectId id; Transform2D local; };
struct ReparentObject { ObjectId id; ObjectId parent; ReparentMode mode = ReparentMode::preserve_local; };
/// Insert objects in command order before a sibling. An invalid (zero) anchor appends.
struct OrderObjects {
    std::vector<ObjectId> ids;
    ObjectId parent;
    ObjectId before{};
    ReparentMode mode = ReparentMode::preserve_world;
};
struct UpdateMetadata { ProjectMetadata value; };
struct UpdateSettings { Properties value; };
struct RegisterAsset { std::string path; Properties metadata; bool linked = false; };
/// Changes a project-local asset path while retaining its identity and references.
struct RelinkAsset { AssetId id; std::string path; std::optional<Properties> metadata{}; };
struct RemoveAsset { AssetId id; }; // Rejects live references.
struct UpdateRig { ObjectId id; RigDefinition definition; };
/// Modify selected stable vertices without changing topology. Omitted properties remain unchanged.
struct MeshVertexEdit {
    MeshVertexId vertex;
    std::optional<Vector2> position{};
    std::optional<Vector2> uv{};
    std::optional<std::vector<MeshInfluence>> influences{};
};
struct EditMeshVertices {
    ObjectId mesh;
    Revision topology_revision;
    std::vector<MeshVertexEdit> edits;
    /// Rebuild the triangles inside the outline, so that they fit the new positions.
    bool refresh = false;
};
/// Insert a vertex on a manifold edge, retaining one face ID per adjacent face. The fraction runs from the first
/// endpoint to the second and lies strictly between 0 and 1. UV and weights are interpolated with it. Setup FFD offsets
/// of the endpoints give the new vertex its own FFD binding. The own weights of linked characters are kept, and the new
/// vertex takes its share of them.
struct SplitMeshEdge {
    ObjectId mesh;
    Revision topology_revision;
    MeshVertexId first;
    MeshVertexId second;
    double fraction = 0.5;
    /// Also rebuild the other triangles inside the outline, for even angles.
    bool refresh = false;
};
/// Insert a vertex strictly inside a face and split the face in three. One part keeps the face ID. UV and weights are
/// interpolated from the corners, and setup FFD offsets and the own weights of linked characters as for an edge.
struct SplitMeshFace { ObjectId mesh; Revision topology_revision; MeshFaceId face; Vector2 position; bool refresh = false; };
/// Flip a shared diagonal of two consistently wound triangles forming a convex quadrilateral. An own edge stays an own edge
/// in its new direction.
struct FlipMeshEdge {
    ObjectId mesh;
    Revision topology_revision;
    MeshVertexId first;
    MeshVertexId second;
};
/// New mesh elements receive identities from the project's monotonic allocator.
struct AddMeshVertex { ObjectId mesh; Revision topology_revision; Vector2 position; Vector2 uv; };
struct AddMeshFace { ObjectId mesh; Revision topology_revision; std::array<MeshVertexId, 3> vertices; };
struct RemoveMeshElements {
    ObjectId mesh;
    Revision topology_revision;
    std::vector<MeshVertexId> vertices;
    std::vector<MeshFaceId> faces;
    /// Close the gap that removed vertices leave: rebuild the triangles, and join the neighbors of an outline vertex.
    /// The FFD bindings, keys and own weights of the removed vertices go with them. Cannot be combined with `faces`.
    bool refresh = false;
};
/// A coincident boundary pair in chain order. Faces keep their IDs and use the survivor.
struct MeshWeldPair {
    MeshVertexId survivor, retired;
    bool operator==(const MeshWeldPair&) const = default;
};
/// Join two oppositely traversed open chains in the same writable master mesh.
/// The owner must be the mesh's local skeleton. No vertex attributes are remapped.
struct WeldMeshBoundary {
    ObjectId owner, mesh;
    Revision topology_revision;
    std::vector<MeshWeldPair> pairs;
};
/// A point of a new mesh shape. `keep` names a vertex that stays with its place, UV, weights and FFD binding. Otherwise the
/// point is new. It takes UV, weights and setup FFD offset from the mesh as it was at `position`, or from the closest place.
struct MeshShapePoint {
    MeshVertexId keep{};
    Vector2 position{};
};
/// Give a mesh other points and faces in one edit. The corners of `triangles` are places in `points`. A vertex that is not
/// kept goes away with its FFD binding, its keys and the own weights of linked characters on it. Faces with the same
/// corners keep their identity. An own edge stays when it lies between two of the faces, and new points on it divide it.
struct ReshapeMesh {
    ObjectId mesh;
    Revision topology_revision;
    std::vector<MeshShapePoint> points;
    std::vector<std::array<std::size_t, 3>> triangles;
};
/// Add and remove own edges of a mesh, and rebuild the triangles inside the outline. An edge that crosses the outline or
/// another own edge, or passes through a point, is refused.
struct EditMeshEdges {
    ObjectId mesh;
    Revision topology_revision;
    std::vector<std::array<MeshVertexId, 2>> add;
    std::vector<std::array<MeshVertexId, 2>> remove{};
};
struct TriangulateMesh {
    ObjectId mesh;
    Revision topology_revision;
    std::vector<MeshVertexId> boundary;
    std::vector<std::vector<MeshVertexId>> contours{};
    std::vector<std::array<MeshVertexId, 2>> constraints{};
};
/// Copy a complete rig subtree, remapping IDs but sharing registered images.
struct DuplicateRig { ObjectId id; std::string name; };
/// Copy selected disjoint hierarchy roots. Links within the selection follow the copies.
struct DuplicateHierarchy { std::vector<ObjectId> roots; std::optional<std::string> name{}; };
/// Copy the current source rig, bake overrides and relink the same character.
struct ExternalRigCopy {
    ExternalRigPin pin;
    std::vector<ObjectRecord> records;
    std::map<AssetId, AssetRecord> images;
};
struct MakeUnique {
    ObjectId character;
    std::string name;
    std::optional<ExternalRigCopy> external{};
};
/// Insert, replace or erase a key by clip-local ID. Apply a batch atomically. A target can be an object that an earlier
/// command of the same transaction creates, given by rig_transaction_ref.
struct AnimationKeyEdit {
    ObjectId target;
    AnimationChannel channel;
    std::uint64_t id;
    std::optional<AnimationKey> value;
};
struct EditAnimationKeys { ObjectId clip; std::vector<AnimationKeyEdit> edits; };
struct DuplicateAnimation { ObjectId clip; std::string name; };
struct DuplicateBone { ObjectId id; std::string name; };
struct AssignAsset { ObjectId id; AssetId asset; std::optional<std::size_t> asset_command{}; }; // An empty asset clears the link.

using ProjectCommand = std::variant<CreateObject, DeleteObject, RenameObject, UpdateTransform, ReparentObject,
                                    OrderObjects, UpdateMetadata, UpdateSettings, RegisterAsset, RemoveAsset, AssignAsset, UpdateRig, DuplicateBone, DuplicateRig, DuplicateHierarchy, MakeUnique, EditAnimationKeys, DuplicateAnimation, EditMeshVertices, SplitMeshEdge, FlipMeshEdge, AddMeshVertex, AddMeshFace, RemoveMeshElements, TriangulateMesh, WeldMeshBoundary, RelinkAsset, SplitMeshFace, ReshapeMesh, EditMeshEdges>;

/// Optimistic concurrency guard. Empty fields use the explicitly selected session and current revision.
struct EditContext {
    std::optional<DocumentId> document;
    std::optional<Revision> revision;
    /// Names the history entry of this edit. Empty uses the name of the command. Undo and Redo ignore it.
    std::string description{};
};

enum class ChangeKind { created, deleted, modified };
enum class EditKind { transaction, undo, redo };
struct ObjectChange { ObjectId id; ChangeKind kind; bool hierarchy_changed; bool presentation_only = false; };
struct AssetChange { AssetId id; ChangeKind kind; };

/// A single committed batch. Records are ordered by persistent ID.
struct ProjectChange {
    DocumentId document;
    Revision previous_revision;
    Revision revision;
    EditKind kind;
    std::vector<ObjectChange> objects;
    std::vector<AssetChange> assets;
    bool metadata_changed = false;
    bool settings_changed = false;
    std::vector<ObjectId> changed_rigs{};
};

struct EditReceipt {
    Revision revision;
    std::vector<ObjectId> created_objects;
    std::vector<AssetId> created_assets;
};

/// The oldest edits are forgotten when either limit is passed. A clip edit keeps only what changed. A mesh edit keeps the
/// whole mesh twice, so large meshes reach the byte limit first.
struct HistoryLimits {
    std::size_t entries = 1000;
    std::size_t estimated_bytes = 256 * 1024 * 1024;
};

struct HistoryUsage {
    std::size_t undo_entries;
    std::size_t redo_entries;
    std::size_t estimated_bytes;
    /// Edits below the current state, including those that the limits removed. Every edit and Redo adds one and Undo takes
    /// one away, also when the history is full.
    std::uint64_t position{};
};

/// Counts of authored records, independent of visibility and runtime instances.
struct ProjectStructureUsage {
    std::size_t objects, rigs, bones, meshes, regions, characters, assets;
};

/// Immutable dense evaluation data. Handles resolve only in the snapshot that issued them.
class RuntimeSnapshot {
public:
    struct Node { ObjectId id; Transform2D world; };
    struct Handle {
        friend class RuntimeSnapshot;
        Handle() = default;
    private:
        Handle(std::weak_ptr<const std::vector<Node>> owner, std::size_t index)
            : owner_(std::move(owner)), index_(index) {}
        std::weak_ptr<const std::vector<Node>> owner_;
        std::size_t index_ = 0;
    };

    /// Read-only records in deterministic parent-first order.
    [[nodiscard]] std::span<const Node> nodes() const noexcept { return nodes_ ? std::span<const Node>{*nodes_} : std::span<const Node>{}; }
    [[nodiscard]] Revision revision() const noexcept { return revision_; }
    /// An out-of-range index produces an invalid handle.
    [[nodiscard]] Handle handle(std::size_t index) const noexcept;
    [[nodiscard]] std::optional<Node> resolve(const Handle& handle) const noexcept;

private:
    friend class Project;
    RuntimeSnapshot(Revision revision, std::vector<Node> nodes);
    Revision revision_;
    std::shared_ptr<const std::vector<Node>> nodes_;
};

/// Single-owner-thread document. Queries return copies, except for immutable runtime snapshots.
class Project {
public:
    using Listener = std::function<void(const ProjectChange&)>;
    /// Shared connection. Destroy it on the document owner thread to disconnect.
    using Subscription = std::shared_ptr<const Listener>;

    explicit Project(HistoryLimits limits = {});
    ~Project();
    Project(const Project&) = delete;
    Project& operator=(const Project&) = delete;

    [[nodiscard]] DocumentId id() const noexcept;
    [[nodiscard]] Revision revision() const noexcept;
    /// Latest change to the skeleton subtree, including undo and redo.
    [[nodiscard]] std::optional<Revision> rig_revision(ObjectId skeleton) const;
    [[nodiscard]] std::uint64_t animation_key_watermark(ObjectId clip) const;
    /// Enumerate local characters linked to this rig in persistent ID order.
    [[nodiscard]] std::vector<ObjectId> rig_dependents(ObjectId skeleton) const;
    [[nodiscard]] bool dirty() const noexcept;
    [[nodiscard]] ProjectMetadata metadata() const;
    [[nodiscard]] Properties settings() const;
    [[nodiscard]] std::optional<ObjectRecord> object(ObjectId id) const;
    [[nodiscard]] std::optional<AssetRecord> asset(AssetId id) const;
    /// Registered assets in stable ID order, including assets with no current users.
    [[nodiscard]] std::vector<AssetId> asset_ids() const;
    [[nodiscard]] std::vector<ObjectId> children(ObjectId parent = {}) const;
    [[nodiscard]] std::vector<ObjectId> traversal() const;
    /// Presentation order. Existing children()/traversal() retain canonical ID order.
    [[nodiscard]] std::vector<ObjectId> ordered_children(ObjectId parent = {}) const;
    [[nodiscard]] ProjectResult<Transform2D> world_transform(ObjectId id) const;
    [[nodiscard]] ProjectResult<RuntimeSnapshot> runtime_snapshot() const;
    [[nodiscard]] ProjectResult<void> validate() const;
    /// Inspect relative references. Missing files are reported as IDs, filesystem errors as errors.
    [[nodiscard]] ProjectResult<std::vector<AssetId>> missing_assets(const std::filesystem::path& root) const;

    /// Check a single weld against the same staged rig validation used by execute.
    /// This creates no document changes, history entries, or notifications.
    [[nodiscard]] ProjectResult<void> preview_mesh_weld(const WeldMeshBoundary& command, EditContext context = {}) const;

    /// Atomically execute one command or an ordered command group.
    [[nodiscard]] ProjectResult<EditReceipt> execute(const ProjectCommand& command, EditContext context = {});
    [[nodiscard]] ProjectResult<EditReceipt> execute(std::span<const ProjectCommand> commands, EditContext context = {});
    [[nodiscard]] ProjectResult<EditReceipt> undo(EditContext context = {});
    [[nodiscard]] ProjectResult<EditReceipt> redo(EditContext context = {});
    /// Refuses every later edit, Undo and Redo of this document with `read_only` and this reason. It cannot be taken back.
    /// Previews use it for a private copy.
    void make_read_only(std::string reason);
    [[nodiscard]] bool read_only() const noexcept;
    [[nodiscard]] HistoryUsage history_usage() const noexcept;
    /// Human-readable descriptions of the next history entries, empty when unavailable. Valid until the next edit.
    [[nodiscard]] std::string_view undo_description() const noexcept;
    [[nodiscard]] std::string_view redo_description() const noexcept;
    /// Inspect aggregate authored counts without copying object or mesh records.
    [[nodiscard]] ProjectStructureUsage structure_usage() const noexcept;
    /// Register a synchronous listener. Keep the returned connection alive to receive future batches.
    [[nodiscard]] Subscription subscribe(Listener listener);

private:
    struct State;
    std::unique_ptr<State> state_;
    friend class ProjectFormat;
};

/// A name for a new bone that no other bone of the rig has. The first bone of a rig is "Root". A bone below another one
/// continues its name with a number, such as "Arm 2" below "Arm". Below a root it is "Bone".
[[nodiscard]] std::string new_bone_name(const Project& project, ObjectId parent);

} // namespace foundation
