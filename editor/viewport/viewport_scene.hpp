#pragma once
#include <deque>
#include <set>
#include "foundation/animation.hpp"
#include "renderer/gpu_scene.hpp"
#include <QImage>
#include <QSize>
#include <QString>

namespace foundation {

/// Host-owned document adapter. Its CPU images and presentation attributes are transient.
/// Checks motion paths and ghosts without a window. Returns the exit code of the program.
[[nodiscard]] int run_motion_path_smoke();

class ViewportScene {
  public:
    static constexpr render::TextureKey missing_artwork_texture = 4;
    explicit ViewportScene(const QString& file);
    using TextureSources = std::map<QString, std::shared_ptr<const render::Image>>;
    ViewportScene(std::unique_ptr<Project> project, const QString& file,
                  std::optional<TextureSources> preview_textures = {});
    void prepare();
    void animate();
    struct BoneTransformEdit { ObjectId id; Transform2D setup, original, value; };
    using AnimationEdit = std::function<bool(std::span<const BoneTransformEdit>)>;
    AnimationEdit animation_edit;
    enum class AdjustPhase { begin, preview, commit, cancel };
    using AnimationAdjust = std::function<bool(AdjustPhase, char, std::span<const BoneTransformEdit>)>;
    AnimationAdjust animation_adjust;
    /// Receives the new position of an IK or aim target that was moved in a clip.
    std::function<void(ObjectId, Vector2)> animation_target;
    void clear_animation_edits();
    /// The pose that the running drag would leave in the open clip: moved bones, or a moved target.
    struct PoseDrag {
        std::vector<BoneTransformEdit> bones;
        std::optional<std::pair<ObjectId, Vector2>> target;
    };
    [[nodiscard]] PoseDrag pose_drag() const;
    struct PosedBone { ObjectId bone, owner; Transform2D value; };
    /// The unkeyed bone pose that is drawn over the clip.
    [[nodiscard]] std::vector<PosedBone> animation_pose() const;
    void restore_animation_pose(std::span<const PosedBone> posed);
    /// Clip values of one bone in AnimationChannel order: translation, rotation, scale and shear on top of the setup.
    using BoneChannels = std::array<double, 7>;
    /// Draws the bone with these values over the clip, as an unkeyed pose. Returns false outside an editable clip.
    bool pose_clip_bone(ObjectId bone, const BoneChannels& values);
    void animate_clip(std::shared_ptr<const CompiledAnimation> clip, AnimationTick time,
                      std::span<const AnimationPreviewValue> preview = {});
    void blend_clip(std::shared_ptr<const CompiledAnimation> clip, AnimationTick time, double weight);
    struct PreviewLayer {
        std::shared_ptr<const CompiledAnimation> clip;
        AnimationTick time{};
        double weight{};
        AnimationBlend blend = AnimationBlend::override_value;
    };
    void preview_layers(std::vector<PreviewLayer> layers);
    using BrushWeights = std::map<MeshVertexId, std::vector<MeshInfluence>>;
    struct WeightPreviewScope {
        ObjectId attachment, owner;
    };
    void preview_weights(ObjectId mesh, Revision topology, ObjectId bone, BrushWeights weights,
                         std::optional<WeightPreviewScope> scope = {});
    void clear_weight_preview();
    /// The weights of one bone on a mesh, one number for each vertex from 0 to 1.
    struct WeightColors {
        ObjectId attachment;
        /// The character that shows the mesh. Empty stands for every one.
        ObjectId owner;
        std::vector<float> amounts;
        /// The bones of the mesh and all weights of each vertex.
        std::vector<ObjectId> bones;
        std::vector<std::vector<MeshInfluence>> rows;
        /// Shows all bones in their colors instead of the amounts of one.
        bool every_bone = false;
        bool operator==(const WeightColors&) const = default;
    };
    /// Colors a mesh by its weights. The artwork stays readable below the color.
    void show_weight_colors(std::optional<WeightColors> colors);
    /// The weights as they are drawn now, with the changes of a stroke or a preview.
    [[nodiscard]] std::span<const float> shown_weights() const noexcept { return shown_weights_; }
    /// All weights of each vertex as they are drawn now.
    [[nodiscard]] std::span<const std::vector<MeshInfluence>> shown_weight_rows() const noexcept { return shown_rows_; }
    [[nodiscard]] std::span<const ObjectId> shown_weight_bones() const noexcept {
        return weight_colors_ ? std::span<const ObjectId>{weight_colors_->bones} : std::span<const ObjectId>{};
    }
    /// The color of each bone while all bones of a mesh are shown. Empty otherwise.
    [[nodiscard]] const std::map<ObjectId, render::Color>& shown_bone_colors() const noexcept { return shown_bone_colors_; }
    /// The colors of the bones of a mesh, also while the mesh does not wear them.
    [[nodiscard]] std::map<ObjectId, render::Color> mesh_bone_colors(ObjectId attachment, std::span<const ObjectId> bones) const;
    /// How much of a weight color covers the artwork. Colors mix in linear light, where this looks like three quarters.
    static constexpr float weight_strength = 0.87f;
    /// The full color of a weight, from dark for none to bright for all.
    [[nodiscard]] static render::Color weight_color(float amount) noexcept;
    /// The color of a bone by its place among the bones of a mesh. Colors that follow each other differ strongly.
    [[nodiscard]] static render::Color bone_color(std::size_t place) noexcept;
    struct InspectorPreview {
        RigPose::StackPreview stack;
        RigPose::DrivePreview drives;
        RigPose::LengthPreview lengths;
        std::map<ObjectId, RegionDefinition> regions;
    };
    void preview_inspector_values(std::span<const AnimationPreviewValue> values, InspectorPreview setup = {});
    void preview_warp_points(std::map<ObjectId, Vector2> points, RigPose::WarpCellPreview cells = {});
    /// `indices` replaces the triangles of the mesh while it is previewed, and `uvs` the texture places. Empty keeps them.
    void preview_mesh_rest(ObjectId mesh = {}, RigPose::RestPositions positions = {}, std::vector<std::uint32_t> indices = {},
                           RigPose::RestPositions uvs = {});
    /// `vertices` holds the offsets of points of the mesh `owner` that have no FFD binding yet.
    void preview_ffd_points(std::map<ObjectId, Vector2> points, ObjectId owner = {}, RigPose::RestPositions vertices = {});
    [[nodiscard]] bool has_mesh_preview() const noexcept {
        return weight_preview_.has_value() || !warp_preview_.empty() || !warp_cell_preview_.empty() ||
            !ffd_preview_.empty() || !ffd_vertex_preview_.empty() || !rest_preview_positions_.empty();
    }
    [[nodiscard]] std::size_t previewed_weight_vertices() const noexcept { return previewed_weight_vertices_; }
    void begin(ObjectId id, Vector2 world, char mode, bool world_axes);
    /// The frame that the local transform of an object is measured in, in the pose on screen. Empty when an object
    /// above it is in the selection too, or when the object cannot be moved.
    [[nodiscard]] std::optional<Transform2D> transform_parent(ObjectId id, std::span<const ObjectId> selection) const;
    enum class TransformAxis { free, x, y };
    void begin_transform(std::span<const ObjectId> selection, ObjectId primary, Vector2 world,
                         char mode, bool world_axes, TransformAxis axis = TransformAxis::free, bool interactive = false,
                         double reach = 0);
    /// What the running drag has changed so far: the offset in the axes of the tool, the turn in radians, the shear
    /// like the Inspector shows it, or the factors.
    struct DragChange {
        char mode = 'g';
        Vector2 offset{};
        double angle = 0;
        Vector2 factors{1, 1};
        /// Where the pointer and the pivot were when the change began.
        Vector2 start{}, pivot{};
        /// The turn that the pointer shows. It differs from the angle in a mirrored frame or one with unequal scale.
        double turn = 0;
    };
    [[nodiscard]] std::optional<DragChange> drag_change() const;
    [[nodiscard]] std::optional<Vector2> transform_pivot(std::span<const ObjectId> selection) const;
    [[nodiscard]] std::optional<Transform2D> transform_gizmo(ObjectId) const;
    [[nodiscard]] std::optional<Vector2> active_transform_pivot() const;
    [[nodiscard]] std::optional<Transform2D> authoring_transform(ObjectId id) const;
    [[nodiscard]] std::optional<ObjectRecord> external_inspector_record(ObjectId id) const;
    [[nodiscard]] std::optional<ObjectRecord> pinned_source_record(ObjectId id) const;
    [[nodiscard]] const Project* pinned_source() const;
    [[nodiscard]] AnimationTick authoring_tick() const noexcept { return animation_time_; }
    [[nodiscard]] bool authoring_pose() const noexcept { return pose_mode_; }
    /// While on, moving a setup bone leaves its child bones and images where they are.
    void keep_children(bool keep) noexcept { keep_children_ = keep; }
    /// The local transform that an active gesture shows for this object, before it is committed.
    [[nodiscard]] std::optional<Transform2D> gesture_transform(ObjectId id) const {
        const auto drag = std::ranges::find(drags_, id, &Drag::id);
        return drag == drags_.end() ? std::nullopt : std::optional{drag->staged};
    }
    /// The enabled constraint that sets this bone's rotation, if any.
    [[nodiscard]] ObjectId rotation_driver(ObjectId bone) const;
    /// The IK or aim constraint whose target follows when this bone is rotated, or an empty ID.
    [[nodiscard]] ObjectId rotation_target(ObjectId bone) const;
    /// Local transforms that hold the children of these setup edits as posed now. Empty while the switch is off.
    [[nodiscard]] ProjectResult<std::vector<UpdateTransform>> kept_children(std::span<const UpdateTransform> edits);
    [[nodiscard]] bool keeps_children() const noexcept { return keep_children_; }
    /// Takes these objects and everything below them off the screen. They still animate, but are not drawn and cannot be
    /// picked. Constraint targets go along when they serve only parts that are away. This is a view state: the project, its
    /// history and exports never contain it. Another project starts without it.
    void put_away(std::set<ObjectId> roots);
    [[nodiscard]] const std::set<ObjectId>& put_away_roots() const noexcept { return away_roots_; }
    /// Everything that is off the screen, for the current revision of the project.
    [[nodiscard]] const std::set<ObjectId>& put_away_parts() const;
    [[nodiscard]] bool is_put_away(ObjectId id) const { return !away_paused_ && put_away_parts().contains(id); }
    /// Draws everything for a while, for example while a target is picked.
    void show_put_away(bool show);
    [[nodiscard]] bool showing_put_away() const noexcept { return away_paused_; }
    void preview_clip_in_setup(bool preview) noexcept { clip_preview_ = preview; }
    [[nodiscard]] bool previews_clip_in_setup() const noexcept { return clip_preview_; }
    bool begin_numeric_transform(std::span<const UpdateTransform> values);
    bool preview_numeric_transform(std::span<const UpdateTransform> values);
    void finish_numeric_transform(bool commit);
    bool apply_authoring_transforms(std::span<const UpdateTransform> values);
    [[nodiscard]] std::optional<Transform2D> bone_creation_parent(ObjectId parent) const;
    /// Moves the selection by a distance in one undo step. False when it cannot move here.
    bool nudge(std::span<const ObjectId> selection, Vector2 offset);
    void preview(Vector2 world);
    void finish(bool commit);
    void history(bool redo);
    struct BoneOverlay {
        ObjectId id;
        Vector2 origin, tip;
        std::optional<Vector2> parent;
        std::uint32_t rgb;
        bool in_active_clip = true;
        std::optional<Vector2> parent_tip{};
    };
    struct TargetOverlay {
        ObjectId id;
        Vector2 position, origin;
        std::optional<Vector2> elbow;
        QString diagnostic;
        /// A constraint that copies a bone. It has a link mark instead of a ring.
        bool link = false;
        bool in_active_clip = true;
    };
    struct GhostOptions {
        int previous = 1, next = 1, spacing = 2, opacity = 38;
        std::uint32_t past_rgb = 0xff664d, future_rgb = 0x4db2ff;
        bool textured = false;
        friend bool operator==(const GhostOptions&, const GhostOptions&) = default;
    };
    struct GhostBone {
        Vector2 origin, tip;
        bool future;
        AnimationTick time;
        friend bool operator==(const GhostBone&, const GhostBone&) = default;
    };
    struct GhostSample {
        AnimationTick time{};
        bool future{};
        /// 1 for the pose next to the current one. Poses further away are fainter.
        float strength = 1;
        std::vector<render::Item> items;
        /// Each pose owns its deformed meshes, because `items` of several poses are drawn together.
        std::vector<std::unique_ptr<render::Mesh>> meshes;
        /// The clipping masks of this pose, which `items` point to.
        std::vector<std::unique_ptr<render::ClipMask>> masks;
        std::vector<std::pair<Vector2, Vector2>> bone_lines;
    };
    std::vector<GhostBone> ghosts;
    std::vector<GhostSample> ghost_samples;
    /// Place in `items` of the first part of the ghosted character. Ghost images are drawn just before it.
    std::size_t ghost_layer = 0;
    void ghosting(bool enabled);
    void configure_ghosts(GhostOptions options);
    [[nodiscard]] const GhostOptions& ghost_settings() const noexcept { return ghost_options_; }
    [[nodiscard]] int ghost_opacity() const noexcept { return ghost_options_.opacity; }
    /// The way of the end of a bone through the shown clip.
    struct MotionPath {
        struct Point {
            AnimationTick time{};
            Vector2 position;
            friend bool operator==(const Point&, const Point&) = default;
        };
        ObjectId bone;
        /// One point per frame in the order of time. A clip of more than 1,200 frames has fewer points. The points of a
        /// clip that is too long for physics end where the character cannot be posed any more.
        std::vector<Point> points;
        /// Times of the keys of the bone, of the IK target of its limb, and of the constraint that was asked for.
        std::vector<AnimationTick> keys;
        /// The place on the path at a time inside the clip.
        [[nodiscard]] Vector2 at(AnimationTick time) const;
    };
    /// The motion path of a bone, of the bone that holds an image, or of the end of the limb that a constraint moves.
    /// Empty without a clip, during a mix preview and for parts of another rig or off the screen. `posed` is the open clip
    /// with an unkeyed pose in it. The path follows that clip, and its keys stay those of the open clip. It is calculated
    /// again only when a clip, the rig or the part is another one.
    [[nodiscard]] const MotionPath& motion_path(ObjectId part, std::shared_ptr<const CompiledAnimation> posed = {});
    std::vector<BoneOverlay> bones;
    std::vector<TargetOverlay> targets;
    std::map<ObjectId, Transform2D> evaluated_points;
    std::vector<EvaluatedHitbox> evaluated_hitboxes;
    std::vector<EvaluatedPath> evaluated_paths;
    std::deque<render::ClipMask> clipping_overlay;
    void pose_mode(bool value);
    [[nodiscard]] bool posed() const noexcept { return pose_mode_; }
    /// Puts the tested pose back to the setup. In a Test pose this is one step of its own history.
    void reset_pose();
    void commit_pose();
    /// Whether the newest change is one of the tested pose, which the project history does not hold.
    [[nodiscard]] bool can_step_test_pose(bool redo) const;
    /// Takes one change of the tested pose back, or repeats it. False when the project history is next.
    bool step_test_pose(bool redo);
    void benchmark_pose();
    void profile_animation_frame(std::size_t instances);
    double animation_evaluation_ms{}, animation_extraction_ms{}, animation_channels_ms{}, animation_pose_ms{};
    std::size_t animation_instances{};
    void skin(ObjectId id, ObjectId owner = {});
    [[nodiscard]] ObjectId active_skin(ObjectId owner) const;
    [[nodiscard]] std::vector<ObjectRecord> preview_rig_records(ObjectId character) const;
    void preview_character(ObjectId id);
    [[nodiscard]] ObjectId previewed_character() const noexcept { return character_; }
    [[nodiscard]] bool refresh_character_source(ObjectId id);
    [[nodiscard]] bool make_external_unique(ObjectId id, std::string name);
    [[nodiscard]] bool mesh_uniform_reflection(ObjectId attachment) const;
    [[nodiscard]] ProjectResult<std::vector<MeshStageResult>> inspect_mesh_stages(ObjectId mesh) const;
    // Return a read-only stage snapshot projected into viewport world space.
    [[nodiscard]] ProjectResult<MeshStageResult> inspect_viewport_stage(
        ObjectId attachment, std::uint64_t operation, std::optional<DeformerKind> implicit_kind) const;
    [[nodiscard]] std::uint64_t pose_generation() const noexcept { return pose_generation_; }
    /// Transform of a bone on screen, after constraints.
    [[nodiscard]] std::optional<Transform2D> bone_world(ObjectId id) const;
    /// Skeleton that owns a bone, constraint or attachment, or an empty ID.
    [[nodiscard]] ObjectId rig_of(ObjectId id) const;
    /// The bone that carries an image through its slot, or no object for free artwork.
    [[nodiscard]] ObjectId bone_of(ObjectId id) const;
    /// Nearest bone within `tolerance`. While a clip is shown its rig comes first. Otherwise `preferred` wins
    /// between bones that are about equally close, for example on rigs that lie on top of each other.
    /// The nearest bone within the tolerance. `only` limits the search to these bones, unless it is empty.
    [[nodiscard]] ObjectId pick_bone(Vector2 position, double tolerance, ObjectId preferred = {},
                                     std::span<const ObjectId> only = {}) const;
    /// The images at `position` from front to back, without transparent parts. The rig of the shown clip, or `preferred`,
    /// hides the images of other rigs, and loose images count for every rig. Without a hit, places up to `reach` beside
    /// count. `front_only` stops at the first image.
    /// `every_rig` keeps the images of all rigs.
    [[nodiscard]] std::vector<const render::Item*> images_at(Vector2 position, ObjectId preferred = {}, double reach = 0,
                                                             bool front_only = false, bool every_rig = false) const;
    /// Whether the image is visible at `position`. Its transparent parts do not count.
    [[nodiscard]] bool shows_at(const render::Item& item, Vector2 position) const;
    [[nodiscard]] ObjectId pick_target(Vector2 position, double tolerance) const;
    /// Whether this target has a position of its own that can be moved now.
    [[nodiscard]] bool target_movable(ObjectId id) const;
    void begin_target(ObjectId id);
    [[nodiscard]] bool dragging_target() const noexcept { return target_drag_ && !target_turn_; }
    void preview_target(Vector2 position);
    void finish_target(bool commit);
    void new_project();
    [[nodiscard]] bool open(const QString& file);
    [[nodiscard]] bool save(const QString& file);
    [[nodiscard]] bool dirty() const;
    /// Shows a copy in place of the project, which waits unchanged with its history. Transform tools refuse to edit the copy.
    void begin_project_preview(std::unique_ptr<Project> copy);
    /// Drops the copy and shows the project again. Returns false without a preview.
    bool end_project_preview();
    [[nodiscard]] bool previewing_project() const noexcept { return aside_.has_value(); }
    /// The project itself, also while a copy is shown.
    [[nodiscard]] const Project& own_document() const noexcept { return aside_ ? *aside_->project : *project_; }
    [[nodiscard]] bool write_recovery(const QString& path);
    [[nodiscard]] bool open_recovery(const QString& path);
    [[nodiscard]] const QString& path() const { return path_; }
    [[nodiscard]] QSize artwork_size(AssetId id) const;
    /// The image of an asset, no larger than the extent. Empty when the file cannot be read.
    [[nodiscard]] QImage artwork_thumbnail(AssetId id, QSize extent) const;
    void reload_images() { assets_dirty_ = dirty_ = true; }
    [[nodiscard]] bool dragging() const noexcept { return !drags_.empty(); }
    [[nodiscard]] Project* document() const noexcept { return project_.get(); }
    [[nodiscard]] const QString& animation_error() const noexcept { return animation_error_; }
    [[nodiscard]] QString message() const { return message_; }

    render::Mesh sprite = render::quad(172, 144);
    render::Mesh mesh;
    render::Images images;
    std::vector<render::Item> items;

  private:
    bool adjusting_animation_{};
    [[nodiscard]] std::vector<BoneTransformEdit> animation_drag_edits() const;
    struct Drag {
        ObjectId id;
        Revision revision;
        Transform2D before, staged, parent;
        Vector2 start;
        char mode;
        bool world_axes;
        std::optional<Transform2D> earlier_override;
    };
    [[nodiscard]] std::optional<Drag> prepare_drag(ObjectId id, Vector2 start, char mode, bool world_axes,
                                      bool read_only = false) const;
    struct RigEntry {
        std::shared_ptr<const CompiledRig> definition;
        std::unique_ptr<RigPose> pose;
        std::unique_ptr<RigPose> ghost{};
        std::map<ObjectId, render::Mesh> mesh_geometry{};
    };
    struct CharacterPreview {
        RigEntry entry;
        CharacterDefinition configuration;
        std::map<ObjectId, Vector2> targets;
    };
    struct TargetDrag {
        ObjectId id;
        Vector2 before, current;
        Revision revision;
        std::optional<Vector2> previous;
    };
    /// A rotation of a bone that a constraint sets. It moves the target around the bone instead.
    /// Points are in the frame of the first constrained bone.
    struct TargetTurn {
        ObjectId constraint;
        Transform2D frame;
        Vector2 pivot, target;
        double turned{};
        /// Child bone only: its angle from a straight joint, positive toward the bend, and the turn that adds to it.
        std::optional<double> joint{};
        double toward_bend{};
    };
    [[nodiscard]] std::optional<TargetTurn> target_turn(ObjectId bone) const;
    void preview_target_turn(Vector2 from, Vector2 to);
    std::optional<TargetTurn> target_turn_;
    struct WeightPreview {
        ObjectId mesh;
        Revision topology;
        ObjectId bone;
        BrushWeights weights;
        std::optional<WeightPreviewScope> scope;
    };
    std::optional<WeightPreview> weight_preview_;
    std::optional<WeightColors> weight_colors_;
    std::vector<float> shown_weights_;
    std::vector<std::vector<MeshInfluence>> shown_rows_;
    std::map<ObjectId, render::Color> shown_bone_colors_;
    std::map<ObjectId, Vector2> warp_preview_, ffd_preview_;
    ObjectId ffd_preview_mesh_;
    RigPose::RestPositions ffd_vertex_preview_;
    RigPose::WarpCellPreview warp_cell_preview_;
    /// Meshes that the current drag moves. The bones still bend them.
    RigPose::AttachmentPlacements mesh_placements_;
    ObjectId rest_preview_mesh_;
    RigPose::RestPositions rest_preview_positions_, rest_preview_uvs_;
    std::vector<std::uint32_t> rest_preview_indices_;

    std::size_t previewed_weight_vertices_{};
    std::map<ObjectId, RigEntry> rigs_;
    std::map<ObjectId, ObjectId> owners_;
    std::map<ObjectId, render::Mesh> region_meshes_, reference_meshes_;
    std::map<ObjectId, Vector2> target_positions_;
    /// Bones that a Test pose moved. They outlive a project edit, which rebuilds the poses.
    std::map<ObjectId, Transform2D> tested_bones_;
    struct TestPose {
        std::map<ObjectId, Transform2D> bones;
        std::map<ObjectId, Vector2> targets;
        /// The place in the project history, so that both histories run in one order.
        std::uint64_t project_edits{};
    };
    std::vector<TestPose> test_undo_, test_redo_;
    Revision test_redo_revision_{};
    void add_test_step(TestPose before);
    void forget_test_steps();
    std::optional<TargetDrag> target_drag_;
    std::map<ObjectId, ObjectId> preview_skins_;
    ObjectId character_;
    CharacterRigCache character_cache_;
    std::map<ObjectId, CharacterPreview> character_previews_;
    std::unique_ptr<Project> inspector_source_;
    ObjectId inspector_source_character_;
    std::optional<CharacterDefinition> active_configuration_;
    std::optional<TextureSources> preview_textures_;
    std::map<AssetId, render::TextureKey> external_images_;
    std::map<AssetId, render::TextureKey> sequence_images_;
    std::map<ObjectId, std::vector<AssetId>> sequence_assets_;
    bool pose_mode_ = false, ghosting_ = false, clip_preview_ = false, keep_children_ = false;
    /// Children held during the current gesture, and where their images were drawn before it.
    std::vector<UpdateTransform> kept_children_;
    std::map<ObjectId, Transform2D> kept_images_;
    [[nodiscard]] ProjectResult<std::vector<UpdateTransform>> kept_children();
    GhostOptions ghost_options_;
    MotionPath motion_path_;
    ObjectId motion_part_;
    std::shared_ptr<const CompiledAnimation> motion_clip_, motion_posed_;
    std::shared_ptr<const CompiledRig> motion_rig_;
    /// A copy of a shown pose with its skin, controls and weights, but without unkeyed edits and previews.
    [[nodiscard]] RigPose clip_pose(ObjectId owner, const RigPose& shown) const;
    std::shared_ptr<const CompiledAnimation> animation_;
    std::vector<PreviewLayer> preview_layers_;
    std::uint64_t pose_generation_{};
    AnimationTick animation_time_{};
    AnimationMixer animation_mixer_;
    AnimationTick profile_tick_{};
    std::map<ObjectId, ObjectId> animation_edits_;
    InspectorPreview inspector_setup_preview_;
    std::vector<AnimationPreviewValue> inspector_preview_;
    std::vector<AnimationPreviewValue> animation_preview_;
    std::size_t generic_items_ = 0;
    std::vector<render::Item> loose_items_;
    std::set<ObjectId> away_roots_;
    mutable std::set<ObjectId> away_parts_;
    mutable std::optional<Revision> away_revision_;
    bool away_paused_{};
    void park_character_preview();
    void refresh_rigs();
    void evaluate_rigs();
    void initialize_demo();
    void extract();
    /// The decoded image of an asset inside the project folder, or nothing.
    [[nodiscard]] std::shared_ptr<const render::Image> artwork(AssetId id) const;
    void read_assets();
    std::unique_ptr<Project> project_;
    Project::Subscription subscription_;
    std::map<ObjectId, render::Item> styles_;
    std::map<ObjectId, AssetId> styled_assets_;
    bool numeric_transform_ = false;
    [[nodiscard]] bool transform_root(ObjectId id, std::span<const ObjectId> selection) const;
    void evaluate_drag_preview();
    std::vector<Drag> drags_;
    Vector2 drag_pivot_;
    Matrix2 drag_basis_;
    TransformAxis drag_axis_ = TransformAxis::free;
    /// A free drag that starts closer to the pivot than this scales as if it had started that far away. A turn waits
    /// until the pointer has left a fifth of it. 0 for a handle.
    double drag_reach_ = 0;
    double drag_angle_ = 0;
    Vector2 drag_factors_{1, 1};
    QString animation_error_;
    void replace_project(std::unique_ptr<Project> project, const QString& path);
    /// What belongs to the project while a preview shows a copy of it.
    struct Aside {
        std::unique_ptr<Project> project;
        Revision demo_revision{};
        bool recovered_copy{};
        std::map<ObjectId, CharacterPreview> character_previews{};
    };
    std::optional<Aside> aside_;
    /// Replaces the document and keeps the file, the character and the skins that are shown.
    void swap_project(std::unique_ptr<Project> project);
    void observe();
    Revision demo_revision_ = 0;
    bool recovered_copy_ = false;
    QString path_;
    QString root_, message_;
    std::vector<ObjectId> changes_;
    bool dirty_ = true, assets_dirty_ = true;
    double phase_ = 0;
};
} // namespace foundation
