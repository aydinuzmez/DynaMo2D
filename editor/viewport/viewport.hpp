#pragma once

#include "../input/tool_layout.hpp"
#include "../input/input.hpp"
#include "viewport_scene.hpp"
#include "ffd_transform.hpp"
#include "foundation/deformation.hpp"
#include "renderer/attachment_outline.hpp"
#include <QMimeData>
#include <QElapsedTimer>
#include <QStringList>
#include <QWindow>
#include <array>
#include <functional>
#include <memory>

namespace foundation {

class SceneRenderer;
struct ResizeTiming;
class AnimationPanel;

/// Names the characters that a change of a master rig reaches, or nothing when no character uses the rig.
[[nodiscard]] inline QString linked_character_note(std::size_t count) {
    if (!count) return {};
    return count == 1 ? QStringLiteral(" · 1 linked character") : QStringLiteral(" · %1 linked characters").arg(count);
}

/// Qt owns the native window. The renderer is released before the platform surface.
class Viewport final : public QWindow {
  public:
    Viewport(std::function<void(QSize)> presented, std::function<void()> failed,
             bool test_device_failure = false, const QString& project_file = {});
    ~Viewport() override;

  protected:
    bool event(QEvent* event) override;
    void exposeEvent(QExposeEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

  public:
    void register_input(input::ActionRegistry& registry, QMenu& view_menu);
    void use_animation_panel(AnimationPanel& panel);
    void cancel_input();
    void cancel_animated_mesh_gesture();
    void enter_animate_mode();
    [[nodiscard]] bool route_pointer(QEvent& event);
    [[nodiscard]] QString status() const;
    [[nodiscard]] QString project_metrics() const;
    [[nodiscard]] QString frame_metrics() const;
    [[nodiscard]] QString attachment_metrics() const;
    [[nodiscard]] QString ffd_rig_scope(ObjectId rig) const;
    struct DisplayPreferences {
        bool grid = true, overlays = true, bones = true, bone_names = false, wireframe = false;
        bool nearest = false, light_background = false, motion_path = false;
        friend bool operator==(const DisplayPreferences&, const DisplayPreferences&) = default;
    };
    [[nodiscard]] DisplayPreferences display_preferences() const noexcept;
    void set_display_preferences(DisplayPreferences preferences);
    void on_display_preferences_changed(std::function<void()> callback);
    /// Called when a command asks to edit the numeric texture mapping of the selected mesh attachment.
    /// Removes the selected points or edges of the mesh tool. False when no mesh tool is on in the Mesh tab.
    [[nodiscard]] bool delete_mesh_selection();
    void on_edit_attachment_uv(std::function<void()> callback) { edit_attachment_uv_ = std::move(callback); }
    [[nodiscard]] bool selection_overlays() const noexcept { return overlays_; }
    [[nodiscard]] Project& document() { return *scene_.document(); }
    [[nodiscard]] ProjectResult<std::vector<MeshStageResult>> inspect_mesh_stages(ObjectId mesh) const {
        return scene_.inspect_mesh_stages(mesh);
    }
    /// The one vertex of `mesh` that the active vertex or weight tool has selected.
    [[nodiscard]] std::optional<MeshVertexId> selected_mesh_vertex(ObjectId mesh) const;
    /// Selects one vertex while the vertex or weight tool edits `mesh`. Other tools keep their selection.
    void select_mesh_vertex(ObjectId mesh, MeshVertexId vertex);
    [[nodiscard]] ObjectId selected_object() const {
        return selected_.empty() ? ObjectId{} : selected_.front();
    }
    [[nodiscard]] std::span<const ObjectId> selected_objects() const { return selected_; }
    /// What the handles, a drag and the arrow keys change: the selection, with the bone of an image where bones are posed.
    [[nodiscard]] std::vector<ObjectId> moved_objects() const;
    /// The bone that the one selected image poses. Empty for any other selection and where no bone is posed.
    [[nodiscard]] ObjectId posed_bone() const {
        if (selected_.size() != 1) return {};
        const auto moved = moved_objects().front();
        return moved == selected_.front() ? ObjectId{} : moved;
    }
    [[nodiscard]] std::uint64_t project_session() const noexcept { return project_session_; }
    /// Changes whenever the shown pose is evaluated again.
    [[nodiscard]] std::uint64_t pose_generation() const noexcept { return scene_.pose_generation(); }
    [[nodiscard]] bool vertex_tool_active() const noexcept { return mesh_tool_ == MeshTool::vertex; }
    void select_object(ObjectId id);
    void preview_inspector_values(std::span<const AnimationPreviewValue> values,
                                  ViewportScene::InspectorPreview setup = {}) {
        scene_.preview_inspector_values(values, std::move(setup));
        schedule_draw();
    }
    /// The local record, or the one of the shown pinned rig in any mode.
    [[nodiscard]] std::optional<ObjectRecord> weight_source_record(ObjectId id) const;
    [[nodiscard]] std::optional<ObjectRecord> inspector_source(ObjectId id) const {
        if (auto local = scene_.document()->object(id)) return local;
        return scene_.external_inspector_record(id);
    }
    [[nodiscard]] std::span<const EvaluatedPath> evaluated_paths() const { return scene_.evaluated_paths; }
    [[nodiscard]] std::span<const EvaluatedHitbox> evaluated_hitboxes() const { return scene_.evaluated_hitboxes; }
    [[nodiscard]] std::optional<Transform2D> evaluated_point(ObjectId id) const {
        const auto found = scene_.evaluated_points.find(id);
        return found == scene_.evaluated_points.end() ? std::nullopt : std::optional{found->second};
    }
    [[nodiscard]] std::optional<Vector2> inspector_bone_tip(ObjectId id) const {
        const auto bone = std::ranges::find(scene_.bones, id, &ViewportScene::BoneOverlay::id);
        return bone == scene_.bones.end() ? std::nullopt : std::optional{bone->tip};
    }
    /// Transform of a bone on screen, after constraints.
    [[nodiscard]] std::optional<Transform2D> bone_world(ObjectId id) const { return scene_.bone_world(id); }
    [[nodiscard]] std::optional<ViewportScene::TargetOverlay> inspect_constraint_overlay(ObjectId id) const {
        const auto entry = std::ranges::find(scene_.targets, id, &ViewportScene::TargetOverlay::id);
        return entry == scene_.targets.end() ? std::nullopt : std::optional{*entry};
    }
    /// World position of a constraint target that can be moved now. Its bones and other kinds have none of their own.
    [[nodiscard]] std::optional<Vector2> movable_target(ObjectId id) const {
        const auto entry = inspect_constraint_overlay(id);
        return entry && scene_.target_movable(id) ? std::optional{entry->position} : std::nullopt;
    }
    /// Moves a target like a drag does: a setup edit, a value at the playhead or a part of the tested pose.
    void move_target(ObjectId id, Vector2 position) {
        if (!scene_.target_movable(id)) return;
        scene_.begin_target(id);
        scene_.preview_target(position);
        scene_.finish_target(true);
        schedule_draw();
    }
    [[nodiscard]] ObjectId external_inspector_bone() const {
        for (const auto& bone : scene_.bones)
            if (scene_.external_inspector_record(bone.id)) return bone.id;
        return {};
    }
    [[nodiscard]] QSize artwork_size(AssetId id) const { return scene_.artwork_size(id); }
    /// The image of an asset, no larger than the extent. Empty when the file cannot be read.
    [[nodiscard]] QImage artwork_thumbnail(AssetId id, QSize extent) const { return scene_.artwork_thumbnail(id, extent); }
    [[nodiscard]] bool can_load_artwork(AssetId id) const { return artwork_size(id).isValid(); }
    void prepare_authoring_frame() { scene_.prepare(); }
    [[nodiscard]] std::optional<Transform2D> authoring_transform(ObjectId id) {
        // Character switches can park the previous rig before the next viewport draw.
        scene_.prepare();
        return scene_.authoring_transform(id);
    }
    /// The local transform on screen: an active gesture, then the pose, then the setup value.
    [[nodiscard]] std::optional<Transform2D> displayed_transform(ObjectId id, bool pose) const {
        if (const auto staged = scene_.gesture_transform(id)) return staged;
        if (pose) return scene_.authoring_transform(id);
        const auto record = scene_.document()->object(id);
        return record ? std::optional{record->local} : std::nullopt;
    }
    /// A bar below the viewport is opening, closing or changing its height. The artwork keeps its place on the screen
    /// during the size change that follows.
    void hold_view_for_bar() { bar_change_.start(); }
    [[nodiscard]] Vector2 screen_position(Vector2 world) const { return camera_.screen(world); }
    /// Whether the transform tools and the values beside them use world axes.
    [[nodiscard]] bool world_axes() const noexcept { return world_axes_; }
    /// The frame that the local position of a selected object is measured in. See ViewportScene::transform_parent.
    [[nodiscard]] std::optional<Transform2D> transform_parent(ObjectId id) const { return scene_.transform_parent(id, selected_); }
    [[nodiscard]] AnimationTick authoring_tick() const noexcept { return scene_.authoring_tick(); }
    [[nodiscard]] bool authoring_pose() const noexcept { return scene_.authoring_pose(); }
    bool preview_numeric_transform(std::span<const UpdateTransform> edits, bool begin) {
        if (begin) scene_.prepare();
        const auto accepted = begin ? scene_.begin_numeric_transform(edits) : scene_.preview_numeric_transform(edits);
        if (accepted) schedule_draw();
        return accepted;
    }
    void finish_numeric_transform(bool commit) {
        scene_.finish_numeric_transform(commit);
        schedule_draw();
    }
    bool apply_authoring_transforms(std::span<const UpdateTransform> edits) {
        const auto accepted = scene_.apply_authoring_transforms(edits);
        schedule_draw();
        return accepted;
    }
    struct StackSelection {
        ObjectId mesh;
        std::uint64_t operation;
        std::optional<DeformerKind> implicit_kind{};
        bool operator==(const StackSelection&) const = default;
    };
    void select_stack_stage(StackSelection value);
    [[nodiscard]] std::optional<StackSelection> selected_stack_stage() const { return stack_selection_; }
    void select_objects(std::vector<ObjectId> ids);
    void preview_character(ObjectId id);
    [[nodiscard]] ObjectId previewed_character() const noexcept { return scene_.previewed_character(); }
    void set_animation_adjust(ViewportScene::AnimationAdjust handler) {
        scene_.animation_adjust = std::move(handler);
    }
    void set_animation_edit(ViewportScene::AnimationEdit handler) {
        scene_.animation_edit = std::move(handler);
    }
    void set_animation_target(std::function<void(ObjectId, Vector2)> handler) {
        scene_.animation_target = std::move(handler);
    }
    /// Returns the open clip with the unkeyed pose and the running drag in it, or null when there is neither. The same
    /// pose returns the same clip, so that the motion path is calculated once for it.
    using PosedClip = std::function<std::shared_ptr<const CompiledAnimation>(const ViewportScene::PoseDrag&)>;
    void set_posed_clip(PosedClip handler) { posed_clip_ = std::move(handler); }
    void configure_ghosts(ViewportScene::GhostOptions options) {
        scene_.configure_ghosts(options);
        schedule_draw();
    }
    [[nodiscard]] std::span<const ViewportScene::GhostBone> ghost_bones() const { return scene_.ghosts; }
    /// The way of the primary selected part through the open clip, as the Motion Path switch draws it.
    [[nodiscard]] const ViewportScene::MotionPath& motion_path();
    [[nodiscard]] int ghost_opacity() const { return scene_.ghost_opacity(); }
    [[nodiscard]] const ViewportScene::GhostOptions& ghost_settings() const { return scene_.ghost_settings(); }
    [[nodiscard]] std::span<const ViewportScene::GhostSample> ghost_samples() const { return scene_.ghost_samples; }
    void ghosting(bool active) {
        scene_.ghosting(active);
        schedule_draw();
    }
    [[nodiscard]] std::vector<ViewportScene::PosedBone> animation_pose() const { return scene_.animation_pose(); }
    void restore_animation_pose(std::span<const ViewportScene::PosedBone> bones) {
        scene_.prepare();
        scene_.restore_animation_pose(bones);
        schedule_draw();
    }
    /// See ViewportScene::pose_clip_bone.
    bool pose_clip_bone(ObjectId bone, const ViewportScene::BoneChannels& values) {
        const auto posed = scene_.pose_clip_bone(bone, values);
        schedule_draw();
        return posed;
    }
    /// True when Undo or Redo changes the unkeyed pose instead of the project.
    [[nodiscard]] bool can_step_pose(bool redo) const;
    /// "Undo" or "Redo" with the name of the step that it goes to.
    [[nodiscard]] QString history_label(bool redo) const;
    /// Whether the pointer and the arrow keys can move objects. Mesh and Weights only select them, except in
    /// Test pose or after a transform tool is chosen there.
    [[nodiscard]] bool transforms_enabled() const;
    /// Ends a tool that `tab` does not offer. Rig and Animate return to the last transform tool.
    void leave_tools_for(input::EditorTab tab);
    void clear_animation_edits() {
        scene_.clear_animation_edits();
        schedule_draw();
    }
    void animate_clip(std::shared_ptr<const CompiledAnimation> clip, AnimationTick time,
                      std::span<const AnimationPreviewValue> preview = {});
    void blend_clip(std::shared_ptr<const CompiledAnimation> clip, AnimationTick time, double weight);
    [[nodiscard]] bool keeps_children() const noexcept { return scene_.keeps_children(); }
    [[nodiscard]] ProjectResult<std::vector<UpdateTransform>> kept_children(std::span<const UpdateTransform> edits) {
        scene_.prepare();
        return scene_.kept_children(edits);
    }
    /// While on, a clip only shows its pose. Transform tools refuse to edit until it is off.
    void preview_clip_in_setup(bool preview) { scene_.preview_clip_in_setup(preview); }
    [[nodiscard]] bool previews_clip_in_setup() const noexcept { return scene_.previews_clip_in_setup(); }
    void preview_layers(std::vector<ViewportScene::PreviewLayer> layers);
    [[nodiscard]] bool make_external_unique(ObjectId id, std::string name) {
        return scene_.make_external_unique(id, std::move(name));
    }
    [[nodiscard]] bool refresh_character_source(ObjectId id) { return scene_.refresh_character_source(id); }
    void set_pose_mode(bool pose) {
        cancel_input();
        // A drag in the pose bends the character. Paint starts the brush again.
        if (pose && !scene_.posed() && weight_tool_active()) activate_mesh_tool(MeshTool::none, mesh_attachment_, {});
        scene_.pose_mode(pose);
        availability_dirty_ = true;
        if (input_actions_) input_actions_->refresh_availability();
        schedule_draw();
    }
    void reset_pose() {
        scene_.reset_pose();
        schedule_draw();
    }
    [[nodiscard]] ObjectId active_skin(ObjectId owner) const { return scene_.active_skin(owner); }
    [[nodiscard]] std::vector<ObjectRecord> preview_rig_records(ObjectId character) {
        scene_.prepare();
        return scene_.preview_rig_records(character);
    }
    [[nodiscard]] std::vector<ObjectId> rendered_attachments() const {
        std::vector<ObjectId> result;
        for (const auto& entry : scene_.items) if (entry.visible) result.push_back(entry.id);
        return result;
    }
    [[nodiscard]] std::vector<Vector2> evaluated_attachment_vertices(ObjectId id) const {
        std::vector<Vector2> result;
        for (const auto& item : scene_.items)
            if (item.id == id && item.mesh)
                for (const auto& vertex : item.mesh->vertices)
                    result.push_back(item.transform.local_to_world({vertex.x, vertex.y}));
        return result;
    }
    void choose_skin(ObjectId id, ObjectId owner = {}) {
        scene_.skin(id, owner);
        schedule_draw();
    }
    /// Shows a read-only copy of the project, for example with a proposal in it. The view, the selection, the open clip
    /// and an unkeyed pose return with the project. Opening, creating or saving a project ends the preview first.
    void preview_project(std::unique_ptr<Project> copy);
    void end_project_preview();
    [[nodiscard]] bool previewing_project() const noexcept { return scene_.previewing_project(); }
    /// The project itself, also while a copy is shown.
    [[nodiscard]] const Project& own_document() const noexcept { return scene_.own_document(); }
    /// The session of the project itself. project_session() differs while a copy is shown.
    [[nodiscard]] std::uint64_t own_session() const noexcept { return previewing_project() ? own_session_ : project_session_; }
    /// Called after each preview, when the project is shown again.
    void on_project_preview_ended(std::function<void()> callback) { project_preview_ended_ = std::move(callback); }
    void new_project();
    [[nodiscard]] bool open_project(const QString& file);
    [[nodiscard]] bool write_recovery(const QString& path) { return scene_.write_recovery(path); }
    [[nodiscard]] bool open_recovery(const QString& path);
    [[nodiscard]] bool save_project(const QString& file) {
        end_project_preview();
        return scene_.save(file);
    }
    [[nodiscard]] bool project_dirty() const { return scene_.dirty(); }
    [[nodiscard]] QString project_path() const { return scene_.path(); }
    [[nodiscard]] QString file_message() const { return scene_.message(); }
    [[nodiscard]] std::uint64_t reserve_capture_id() noexcept { return ++capture_sequence_; }
    [[nodiscard]] bool prepare_batch_export(Vector2 center, double zoom, int width, int height);
    QString export_openraster(const QString& destination, ObjectId clip, int width, int height,
                              int fps, int frame);
    QString export_png_frames(const QString& directory, ObjectId clip, int width, int height,
                              int fps, int first, int last, bool transparent);
    void fit_animate_layout(bool timeline_opened, QSize previous_size);
    void measure_resize(QSize previous_pixels, std::shared_ptr<ResizeTiming> timing);
    void poll_resize_timing();
    void capture(const QString& path, std::function<void(bool)> done, std::uint64_t request = 0);
    [[nodiscard]] std::size_t gpu_deformed_vertices() const noexcept;
    void use_cpu_deformation() noexcept { gpu_deformation_ = false; }
    void benchmark_animation(std::size_t count) { animation_bench_count_ = count; }
    void benchmark_rig() noexcept { rig_benchmark_ = true; }
    [[nodiscard]] bool exercise_capture_teardown();
    [[nodiscard]] bool exercise_images_first();
    /// Treats the view as one that shows artwork, which an empty project does not have. Returns the earlier state.
    bool exercise_framed(bool framed) { return std::exchange(framed_, framed); }
    /// Where the world origin is in the viewport at its present size, also before the next frame.
    [[nodiscard]] Vector2 exercise_origin() {
        update_camera_size();
        return camera_.screen({});
    }
    /// Points and presses near the origin of a selected image, where other parts lie. The image must light up and be taken.
    [[nodiscard]] bool exercise_held_image(ObjectId image);
    /// Drags the selected bone from empty space and from an image that does not belong to it, with each tool.
    [[nodiscard]] bool exercise_drag_anywhere(ObjectId bone, ObjectId target);
    /// Clicks through images that lie over each other in the shown scene.
    [[nodiscard]] bool exercise_image_steps();
    /// Clicks one place of the scene three times and returns what each click selected.
    [[nodiscard]] std::vector<ObjectId> exercise_steps_at(Vector2 world);
    /// Drags a selected image in a pose. Nothing may move, and the status bar must say why.
    [[nodiscard]] bool exercise_posed_image(ObjectId image);
    /// Turns a bone and checks the part of the ring that is filled.
    [[nodiscard]] bool exercise_turn(ObjectId bone);
    /// Clicks a tool handle beside the artwork. The whole selection must stay.
    [[nodiscard]] bool exercise_handle_click(std::size_t selected);
    /// Points at and clicks a target ring or link mark. It must light up, show its name and be selected only when shown.
    [[nodiscard]] bool exercise_target_handle(ObjectId id, bool shown);
    [[nodiscard]] bool exercise_rig();
    /// Test support: the drawn bone, and a left drag along world points.
    [[nodiscard]] std::optional<ViewportScene::BoneOverlay> exercise_bone(ObjectId bone);
    void exercise_drag(std::span<const Vector2> path, bool release = true);
    [[nodiscard]] bool exercise_character_group_pose(const std::function<bool()>& numeric);
    [[nodiscard]] bool exercise_group_drag(char tool = 'g', const std::function<void()>& interrupt = {});
    [[nodiscard]] bool exercise_first_bone();
    [[nodiscard]] bool exercise_bone_tool(ObjectId interrupt_character = {}, bool replace_document = false);
    [[nodiscard]] bool exercise_bone_names();
    [[nodiscard]] bool exercise_bone_name_places();
    /// Clicks through the name of another bone at a bone, at an empty place and, on request, at a handle.
    /// Presses on the middle of a selected bone and drags. Returns whether the bone starts to move.
    [[nodiscard]] bool exercise_bone_drag(ObjectId bone);
    /// With the bone selected, checks the light, a drag and a click over its image and over the ring of Rotate.
    /// `poses` tells whether a drag from the image moves the bone instead of the image.
    [[nodiscard]] bool exercise_image_drag(ObjectId bone, ObjectId image);
    /// Runs `exercise_image_drag` for every image of the open clip that can be reached beside its bone.
    [[nodiscard]] bool exercise_posing_from_images();
    /// Drags a selected image by the shaft of its X arrow and compares the preview with the result.
    [[nodiscard]] bool exercise_arrow_drag(ObjectId image);
    [[nodiscard]] bool exercise_name_clicks(Vector2 on_bone, bool with_handle);
    /// The place in the viewport that shows a world position.
    [[nodiscard]] Vector2 exercise_screen(Vector2 world) const { return camera_.screen(world); }
    /// The bone, or otherwise the image, that a click at this world position selects.
    [[nodiscard]] ObjectId exercise_pick(Vector2 world) {
        scene_.prepare();
        if (const auto bone = pick_bone(world)) return bone;
        const auto* item = image_at(world);
        return item ? item->id : ObjectId{};
    }
    [[nodiscard]] bool exercise_input(QWidget& host);
    [[nodiscard]] bool exercise_attachment_outlines();
    /// Test one presented animation frame against its evaluated attachment geometry.
    [[nodiscard]] bool exercise_outline_frame();
    [[nodiscard]] bool exercise_bind_overlay_frame(bool visible) const;
    [[nodiscard]] bool exercise_visible_mesh(ObjectId attachment) const;
    /// Compares pictures with and without ghost images. Solid parts of the character must stay the same.
    [[nodiscard]] bool exercise_ghost_images();
    /// Prepares the scene and returns the evaluated points of a mesh attachment, or nothing when it is not shown.
    [[nodiscard]] std::vector<Vector2> exercise_mesh_points(ObjectId attachment);
    void observe_outline_frames(std::function<void()> observer) { outline_observer_ = std::move(observer); }
    enum class StartupDraw { waiting, unexposed };
    void observe_startup_draw(std::function<void(StartupDraw)> observer) {
        startup_draw_observer_ = std::move(observer);
    }
    [[nodiscard]] bool exercise_attachment_hover(ObjectId id, bool reposition);
    void benchmark_outlines(bool legacy) { outline_benchmark_ = legacy; }
    void redraw_outline_sample();
    [[nodiscard]] bool prepare_outline_mesh_benchmark();
    /// Builds the bones and outlines of a frame without drawing them, for measurements.
    void build_outlines();
    [[nodiscard]] double outline_transition_ms() const noexcept { return outline_transition_ms_; }
    [[nodiscard]] double outline_preparation_ms() const noexcept { return outline_preparation_ms_; }
    /// Takes objects off the screen without changing the project. See ViewportScene::put_away.
    void put_away(std::set<ObjectId> roots) {
        scene_.put_away(std::move(roots));
        outline_pointer_.reset();
        schedule_draw();
    }
    void show_put_away(bool show) {
        scene_.show_put_away(show);
        schedule_draw();
    }
    /// Highlights bones and outlines images as if the pointer were on them. The hierarchy uses it for the row under the pointer.
    void point_at(std::vector<ObjectId> ids);
    [[nodiscard]] const std::vector<ObjectId>& pointed_at() const noexcept { return pointed_; }
    /// The target, bone or image under the pointer that a click would select, or an empty ID.
    [[nodiscard]] ObjectId hovered_object() const;
    [[nodiscard]] const std::set<ObjectId>& put_away_roots() const noexcept { return scene_.put_away_roots(); }
    [[nodiscard]] const std::set<ObjectId>& put_away_parts() const { return scene_.put_away_parts(); }
    /// Whether the viewport draws any part of this object now. For tests.
    [[nodiscard]] bool draws(ObjectId id) {
        scene_.prepare();
        return std::ranges::contains(scene_.bones, id, &ViewportScene::BoneOverlay::id) ||
            std::ranges::contains(scene_.targets, id, &ViewportScene::TargetOverlay::id) ||
            std::ranges::any_of(scene_.items, [id](const auto& item) { return item.id == id && item.visible; });
    }
    void commit_pose() {
        scene_.commit_pose();
        schedule_draw();
    }
    void benchmark(std::size_t count, bool multiple = false);
    void pixel_test(std::function<void(bool)> done);
    [[nodiscard]] QString pixel_test_status() const;
    [[nodiscard]] bool pixel_test_polled_while_hidden() const noexcept { return pixel_hidden_polls_ > 0; }
    void force_device_loss();
    [[nodiscard]] bool exercise_editing();
    [[nodiscard]] bool verify_attachment_reopen(const QString& expectation);
    [[nodiscard]] bool exercise_viewport_topology(QWidget& window, const QString& capture_directory);
    /// Drags FFD points and texture coordinates of the selected mesh in Setup.
    [[nodiscard]] bool exercise_setup_vertex_tools(ObjectId mesh);
    [[nodiscard]] bool exercise_weight_colors(ObjectId attachment, ObjectId bone);
    [[nodiscard]] bool exercise_animated_points(ObjectId mesh, ObjectId attachment);
    [[nodiscard]] bool exercise_mesh_viewport(const QString& capture_directory = {}, ObjectId interrupt_character = {},
                                              bool replace_document = false);
    [[nodiscard]] bool exercise_nested_warp_viewport();
    [[nodiscard]] bool exercise_stack_viewport_controls(QWidget& window);
    [[nodiscard]] bool exercise_pinned_weight_dock(QWidget& window);
    [[nodiscard]] bool exercise_weight_copy_dock(QWidget& window, bool pinned, bool projection = false);
    [[nodiscard]] bool exercise_weight_binding_dock(QWidget& window);
    [[nodiscard]] bool exercise_weight_cleanup_dock(QWidget& window);
    [[nodiscard]] bool exercise_boundary_weld_dock(QWidget& window);
    [[nodiscard]] bool exercise_beacon_reference(const QString& artifact, bool cold);
    [[nodiscard]] bool exercise_ffd_stage_one(const QString& artifact, bool cold, bool playback_only);
    [[nodiscard]] bool exercise_viewport_auto_key(ObjectId clip, const QString& capture_directory);
    void show_wireframe() noexcept { wire_ = true; }
    [[nodiscard]] QString sample() const;
    void preview_weights(ObjectId mesh, Revision topology, ObjectId bone,
                         const ViewportScene::BrushWeights& weights) {
        scene_.preview_weights(mesh, topology, bone, weights);
        schedule_draw();
    }
    [[nodiscard]] std::size_t previewed_weight_vertices() const noexcept {
        return scene_.previewed_weight_vertices();
    }
    struct WeightBrush {
        double radius = 28;
        double strength = 0.25;
        double falloff = 1;
        WeightPaintMode mode = WeightPaintMode::add;
        std::vector<ObjectId> locked;
    };
    struct WeightTarget {
        ObjectId attachment, mesh, character;
        MeshDefinition geometry;
    };
    [[nodiscard]] std::optional<WeightTarget> weight_target() const;
    [[nodiscard]] bool weight_tool_active() const;
    [[nodiscard]] const WeightBrush& weight_brush() const { return weight_brush_; }
    [[nodiscard]] ObjectId weight_bone() const { return paint_bone_; }
    /// True while the colors stand for one bone: a bone is selected, or Paint is on.
    [[nodiscard]] bool shows_one_bone() const;
    /// Mesh points are chosen in Weights, and a list on the canvas changes their weights.
    [[nodiscard]] bool editing_point_weights() const { return point_weights_.has_value(); }
    /// Applies a typed weight before the viewport loses the keys.
    void finish_point_entry();
    /// Escape ends a running change of a point weight, or leaves the points. Returns false without chosen points.
    bool leave_point_weights_later();
    [[nodiscard]] bool exercise_point_weights(ObjectId attachment);
    [[nodiscard]] QString weight_influence_name(ObjectId bone) const;
    /// The names of bones in the same order. Equal names get a word of their parents, as in the hierarchy.
    [[nodiscard]] QStringList weight_bone_names(std::span<const ObjectId> bones) const;
    void configure_weight_brush(WeightBrush brush, ObjectId bone);
    void select_weight_vertices(bool enabled);
    [[nodiscard]] bool weight_vertex_selection() const { return weight_vertex_selection_; }
    [[nodiscard]] QString inspect_weight_selection() const;
    enum class WeightAssignment { numeric, automatic, inherit };
    [[nodiscard]] QString assign_viewport_weights(WeightAssignment operation, double value = 0);
    /// Stages one cleanup preview. all_when_empty fixes the whole mesh when no vertex is selected.
    [[nodiscard]] QString stage_weight_cleanup(WeightCleanupOptions options, bool all_when_empty = false);
    /// Stages weights that follow the nearest bone line. It applies and cancels like a cleanup.
    [[nodiscard]] QString stage_smooth_weights(double blend, bool all_when_empty = false);
    [[nodiscard]] QString apply_weight_cleanup();
    [[nodiscard]] bool weight_cleanup_ready() const;
    void cancel_weight_cleanup();
    /// List distinct attachments in the target rig and describe stable IDs for the explicit mapping.
    [[nodiscard]] std::vector<std::pair<ObjectId, QString>> weight_copy_sources() const;
    [[nodiscard]] QString weight_copy_vertex_ids(ObjectId source = {}) const;
    /// Stage or commit one exact Setup Weights batch using the captured authoring context.
    [[nodiscard]] QString stage_weight_copy(ObjectId source, std::span<const WeightCopyPair> pairs);
    [[nodiscard]] QString stage_weight_projection(ObjectId source, bool all_when_empty = false);
    [[nodiscard]] QString apply_weight_copy();
    [[nodiscard]] bool weight_copy_ready() const;
    void cancel_weight_copy();
    /// Visible meshes that the Weights tool can edit, with their names. Meshes without bones are optional.
    [[nodiscard]] std::vector<std::pair<ObjectId, QString>> weight_meshes(bool without_bones = false) const;
    /// The bones of the mesh of the Weights tool in its rig.
    struct MeshBinding {
        QString problem, scope;
        std::vector<ObjectId> bound;
        std::vector<std::pair<ObjectId, QString>> rig;
        /// No vertex blends two bones, so automatic weights replace nothing that was painted.
        bool unpainted = true;
    };
    [[nodiscard]] MeshBinding mesh_binding() const;
    /// Binds exactly these bones as one edit and sets automatic weights when a blend is given. Returns the problem.
    [[nodiscard]] QString bind_mesh(std::span<const ObjectId> bones, std::optional<double> blend);
    /// While a function is set, a click in the viewport picks a bone for it and these bones are highlighted.
    void pick_bones(std::function<void(ObjectId)> picked, std::vector<ObjectId> highlighted = {});
    [[nodiscard]] bool picking_bones() const { return bool(bone_picked_); }
    /// The mesh attachment of the Weights tool.
    [[nodiscard]] ObjectId weight_attachment() const { return mesh_attachment_; }
    /// Selected vertices of the current topology. Empty means that a weight fix covers the whole mesh.
    [[nodiscard]] std::vector<MeshVertexId> weight_fix_vertices() const;
    /// Vertices that the staged cleanup or copy changes, and vertices that it covers.
    [[nodiscard]] std::pair<std::size_t, std::size_t> weight_fix_counts() const;
    /// The local PNG files of a drag.
    [[nodiscard]] static QStringList image_files(const QMimeData& mime);
    /// Called with the PNG files dropped into the viewport, the place in the world and the bone or the bone of the
    /// image below it.
    void on_images_dropped(std::function<void(const QStringList&, Vector2)> drop) { images_dropped_ = std::move(drop); }
    /// Called with a help text, a texture canvas without a parent, a function that writes its values, and one that
    /// reports that the project or the selection changed before that.
    void on_uv_edit(std::function<void(const QString&, QWidget*, std::function<void()>, std::function<void()>)> open) {
        uv_opener_ = std::move(open);
    }
    /// Points for a whole mesh at once: the outline of the selected image, a hull around it, more points inside the
    /// selected mesh, a new outline for it, or only the four corners of its picture.
    /// `draw` is an outline that the animator clicks.
    enum class MeshShape { trace, hull, fill, retrace, reset, draw };
    /// Called when a command asks for such a shape.
    void on_image_trace(std::function<void(MeshShape)> open) { image_trace_opener_ = std::move(open); }
    /// Previews the shape on the character and describes it, or the problem. Only an outline
    /// uses `alpha_threshold`, and a reset uses no setting.
    [[nodiscard]] QString stage_image_trace(MeshShape shape, int alpha_threshold, int detail);
    /// Starts Points on the selected mesh in the Mesh tab. The four corners of a new mesh only become useful with more points.
    void start_mesh_points();
    /// The selected image, or the visible image of the selected slot. Empty when neither is selected.
    [[nodiscard]] ObjectId selected_image() const;
    /// True while the preview belongs to the current selection, project and character.
    [[nodiscard]] bool image_trace_ready() const;
    /// The points of the previewed mesh, or the points that a fill adds.
    [[nodiscard]] std::size_t image_trace_points() const { return image_trace_ ? image_trace_->count : 0; }
    /// Writes the preview as one edit and selects a new mesh. Returns the problem, or an empty text.
    [[nodiscard]] QString apply_image_trace();
    void cancel_image_trace();
    /// True while an outline is drawn for an object that still exists, also when another object or tab is in use.
    [[nodiscard]] bool has_outline_drawing() const;
    [[nodiscard]] std::size_t drawn_outline_points() const;
    /// True while a drawing with points is kept. Its object can be missing until an Undo brings it back.
    [[nodiscard]] bool keeps_outline() const;
    /// Brings the whole picture into view when a part of it is outside.
    void frame_outline();
    /// True while the clicks in the viewport draw the outline.
    [[nodiscard]] bool drawing_outline() const;
    [[nodiscard]] bool dragging_outline() const;
    /// Selects the object of the drawing again.
    void resume_outline();
    /// Ends the drawing without a change of the project.
    void drop_outline();
    /// Closes the drawn shape. False when it is closed or has too few points.
    bool close_outline();
    /// Shows the whole picture of the mesh while its outline is drawn, and the mesh itself otherwise.
    void show_whole_picture();
    /// Undo and Redo inside the drawing. False when there is no such step.
    [[nodiscard]] bool can_step_outline(bool redo) const;
    bool step_outline(bool redo);
    /// Counts the changes of the drawing.
    [[nodiscard]] std::uint64_t outline_version() const { return outline_version_; }
    /// Called after each change of the drawing, and with true when it should be applied.
    void on_outline_changed(std::function<void(bool apply)> changed) { outline_changed_ = std::move(changed); }
    /// True outside Animate.
    [[nodiscard]] bool editing_setup() const;
    [[nodiscard]] bool painting_weights() const { return paint_gesture_.has_value(); }
    /// Describe current boundary IDs and stage a master weld without changing the document.
    [[nodiscard]] QString boundary_weld_vertex_ids() const;
    [[nodiscard]] QString stage_boundary_weld(std::vector<MeshWeldPair> pairs);
    [[nodiscard]] QString apply_boundary_weld();
    [[nodiscard]] bool boundary_weld_ready() const;
    void cancel_boundary_weld();
    void clear_weight_preview() {
        weight_cleanup_.reset();
        weight_copy_.reset();
        boundary_weld_.reset();
        scene_.clear_weight_preview();
        schedule_draw();
    }
    void redraw() { schedule_draw(); }
    void set_edit_scope_status(QString scope) { edit_scope_status_ = std::move(scope); }

  private:
    void schedule_draw(int delay_ms = 0);
    void draw();
    void reset_project_tools();
    void observe_animation_panel_document();
    enum class MeshTool { none, vertex, edge, face, warp, weights };
    /// True while a drag on a vertex changes its FFD offset: always in Animate, on request in Setup.
    [[nodiscard]] bool ffd_tool_active() const;
    [[nodiscard]] bool can_edit_ffd(ObjectId binding) const;
    [[nodiscard]] Vector2 ffd_offset(ObjectId id, const FfdVertexDefinition& binding) const;
    [[nodiscard]] bool ffd_transform_available() const;
    bool ffd_setup_ = false;
    FfdTransform ffd_transform_ = FfdTransform::translate;
    struct FfdPoseClipboard {
        std::uint64_t session;
        ObjectId mesh;
        Revision topology;
        std::map<MeshVertexId, Vector2> rows;
    };
    std::optional<FfdPoseClipboard> ffd_pose_clipboard_;
    void copy_ffd_pose();
    void paste_ffd_pose();
    /// Clears the selected offsets in Setup. In Animate the whole mesh returns to its setup shape at this frame.
    void reset_selected_ffd(bool animate);
    void pose_mesh_points(ObjectId mesh, const RigPose::RestPositions& offsets, bool whole = false);
    bool ffd_foldover_overlay_ = false;
    bool ffd_soft_selection_ = false;
    double ffd_soft_radius_ = 10, ffd_soft_exponent_ = 1;
    using WarpControlKey = std::tuple<ObjectId, std::uint32_t, std::uint32_t>;
    struct MeshGesture {
        ObjectId attachment;
        ObjectId mesh;
        Revision topology;
        EditContext context;
        Vector2 start;
        Vector2 delta;
        bool marquee;
        bool additive;
        bool animate;
        bool subtractive = false;
        /// Released without a move, the press makes a point.
        bool adds = false;
        /// With Edges, the point where the drag of a new edge began.
        std::optional<std::uint32_t> edge_from{};
        struct DragVertex {
            MeshVertexId id;
            std::uint32_t index;
            Vector2 input, world;
            ObjectId ffd;
            double influence = 1;
        };
        std::vector<DragVertex> vertices{};
        RigPose::RestPositions staged_positions{};
        Vector2 solved_delta{};
        FfdTransform transform = FfdTransform::translate;
        Vector2 pivot{}, pointer_start{};
        bool soft = false;
        /// The drag changes FFD offsets instead of the rest geometry.
        bool ffd = false;
        /// The triangles follow the moved points. False for a mesh whose outline touches itself, such as an open seam.
        bool refresh = false;
        std::vector<std::uint32_t> staged_indices{};
        /// The texture places that keep the picture still under the moved points.
        RigPose::RestPositions staged_uvs{};
        std::map<WarpControlKey, double> warp_influences{};
    };
    /// What a click or a box can select with the tool. Edges takes the own edges, and any edge for the commands that change
    /// one while the primary modifier is down.
    [[nodiscard]] std::set<std::array<std::uint32_t, 3>> pickable_elements(const render::Item& item) const;
    bool picks_any_edge_ = false;
    [[nodiscard]] bool begin_mesh_gesture(Vector2 screen, bool additive, bool subtractive);
    void finish_mesh_gesture(Vector2 screen);
    enum class MeshEdit { face, remove, split, flip, triangulate, triangulate_outline, uv };
    [[nodiscard]] std::optional<ObjectRecord> viewport_mesh_record() const;
    [[nodiscard]] bool can_edit_mesh(MeshEdit operation) const;
    void select_mesh_boundary_loop();
    void edit_viewport_mesh(MeshEdit operation);
    /// In Setup a click in the mesh makes a point, except while drags move FFD offsets.
    [[nodiscard]] bool adding_points() const;
    /// Where a click makes a point: on an edge or inside a face, with the share of each corner.
    struct NewMeshPoint {
        Vector2 at;
        std::vector<std::pair<std::uint32_t, double>> corners;
        std::array<std::uint32_t, 3> face{};
    };
    [[nodiscard]] std::optional<NewMeshPoint> new_mesh_point(Vector2 screen) const;
    void insert_mesh_point(const NewMeshPoint& point);
    /// The points that the triangles join with a new one, for its preview.
    [[nodiscard]] std::vector<std::uint32_t> joined_points(const NewMeshPoint& point) const;
    /// Removes the point under a double click, unless its first click made it.
    [[nodiscard]] bool remove_clicked_point(Vector2 screen);
    void remove_mesh_points(std::span<const std::uint32_t> rows);
    /// The last mesh point that a click made.
    MeshVertexId fresh_point_{};
    [[nodiscard]] bool can_generate_alpha_mesh() const;
    /// A mesh generated from the selected image, drawn above the artwork until it is applied or dropped.
    struct ImageTrace {
        EditContext context;
        std::uint64_t session;
        /// The image, or the drawn mesh that gets another shape.
        ObjectId image, character;
        MeshGeometry geometry;
        /// Points from the lower left to the upper right corner of the image.
        std::vector<Vector2> points;
        struct Edge { std::size_t from, to; bool border, own = false; };
        std::vector<Edge> edges;
        /// Set for a mesh. Each point is then a blend of three drawn vertices, and the last `fresh` points are new.
        std::optional<ReshapeMesh> reshape{};
        struct Place { std::array<std::uint32_t, 3> rows; std::array<double, 3> shares; };
        std::vector<Place> places{};
        ObjectId selection{};
        std::size_t fresh = 0;
        std::size_t count = 0;
    };
    std::optional<ImageTrace> image_trace_;
    std::function<void(MeshShape)> image_trace_opener_;
    /// True while another shape for this drawn mesh is previewed in its place.
    [[nodiscard]] bool reshaping(ObjectId attachment) const {
        return (image_trace_ && image_trace_->reshape && image_trace_->image == attachment && image_trace_ready()) ||
            (outline_ && outline_->item == attachment && drawing_outline());
    }
    /// An outline that is drawn by hand. Its points are fractions of the picture, from the lower left corner.
    struct OutlineState {
        std::vector<Vector2> points{};
        bool closed = false;
        std::optional<std::size_t> selected{};
    };
    struct OutlinePress {
        OutlineState before;
        std::size_t point = 0;
        /// The point was there before the press.
        bool held = false;
    };
    struct OutlineDrawing {
        /// The drawn image or mesh attachment, its mesh, and what was selected.
        ObjectId item{}, mesh{}, selection{}, character{};
        std::uint64_t session{};
        OutlineState now{};
        std::vector<OutlineState> undo{}, redo{};
        std::optional<OutlinePress> press{};
        /// The outline of the mesh before, for the picture below the drawing.
        std::vector<Vector2> old_points{};
        std::vector<std::array<std::size_t, 2>> old_lines{};
        std::vector<std::array<std::size_t, 3>> faces{};
        std::vector<std::size_t> crossing{};
    };
    struct OutlinePlace { Vector2 at; bool snapped; };
    std::optional<OutlineDrawing> outline_;
    std::function<void(bool)> outline_changed_;
    std::uint64_t outline_version_{};
    [[nodiscard]] bool begin_outline();
    [[nodiscard]] QString stage_drawn_outline();
    /// The corners of the drawn picture in the world, counterclockwise from the lower left one.
    [[nodiscard]] std::optional<std::array<Vector2, 4>> picture_corners() const;
    /// Where a click puts a point. Unless it is `free`, it snaps to a point of the old outline.
    [[nodiscard]] std::optional<OutlinePlace> outline_place(Vector2 screen, bool free, std::optional<std::size_t> moved) const;
    [[nodiscard]] std::optional<std::size_t> outline_point_at(Vector2 screen) const;
    [[nodiscard]] std::optional<std::size_t> outline_line_at(Vector2 screen) const;
    void press_outline(Vector2 screen, bool free);
    void drag_outline(Vector2 screen, bool free);
    void release_outline();
    void cancel_outline_drag();
    void remove_outline_point();
    void outline_step(OutlineState before);
    void outline_edited();
    void draw_outline_drawing(double unit);
    [[nodiscard]] QString stage_mesh_fill(int detail);
    /// Previews a new outline, or the four corners, for the selected mesh at the same place of its picture.
    [[nodiscard]] QString stage_mesh_outline(MeshShape shape, int alpha_threshold, int detail);
    struct ShapeTarget { const render::Item* item; ObjectRecord attachment, mesh; };
    /// The mesh that Fill, Draw, Trace and Reset change.
    [[nodiscard]] std::optional<ShapeTarget> shape_target() const;
    /// The points of a mesh at their places in the texture, and the part of the texture that is its picture.
    struct MeshPicture { std::vector<MeshVertex> spread; std::array<double, 4> crop{0, 0, 1, 1}; };
    [[nodiscard]] MeshPicture mesh_picture(const ShapeTarget& target) const;
    /// Previews an outline with places in the picture for a mesh or an image, and describes the result.
    [[nodiscard]] QString stage_mesh_shape(const ShapeTarget& target, const MeshGeometry& outline);
    [[nodiscard]] QString stage_image_shape(ObjectId image, MeshGeometry geometry);
    /// What a mesh loses with other points and faces, for the text before Apply.
    [[nodiscard]] QString mesh_losses(const ObjectRecord& mesh, std::span<const MeshVertex> vertices,
                                      std::span<const std::array<MeshVertexId, 3>> triangles) const;
    /// Previews other points and faces for a drawn mesh. The identity of a new vertex has the scope zero.
    void stage_reshape(const render::Item& item, const ObjectRecord& mesh, std::span<const MeshVertex> vertices,
                       std::span<const std::array<MeshVertexId, 3>> triangles,
                       std::span<const std::array<MeshVertexId, 2>> edges);
    std::function<void(const QString&, QWidget*, std::function<void()>, std::function<void()>)> uv_opener_;
    std::function<void(const QStringList&, Vector2)> images_dropped_;
    void draw_image_trace(double unit);
    [[nodiscard]] bool can_adjust_attachment_uv() const;
    /// Drags the texture mapping of the selected mesh attachment in a preview dialog.
    void drag_attachment_uv();
    void refuse_uv();
    [[nodiscard]] bool can_drag_vertex_uv() const;
    /// Drags the texture coordinates of one or more vertices over the texture.
    void drag_vertex_uv();
    /// Chooses the mesh that wears its weight colors and the bone they belong to. An empty bone stands for all of them.
    void show_weights();
    /// The mesh that lies above all other artwork while the Weights tab shows its colors.
    [[nodiscard]] const render::Item* raised_mesh() const;
    /// Draws the raised mesh over the faded artwork. Returns false and draws nothing without one.
    bool draw_raised_mesh();
    [[nodiscard]] render::Color background_color() const;
    void draw_weight_points(double unit);
    /// The mesh point under the pointer while the Weights tab shows colors and no tool is on.
    [[nodiscard]] std::optional<std::uint32_t> hovered_weight_point() const;
    struct PointerRow {
        std::optional<render::Color> color;
        QString name, value;
    };
    /// The nearest visible point of the colored mesh within reach of a place in the window.
    [[nodiscard]] std::optional<std::uint32_t> weight_point_at(Vector2 at) const;
    /// Shares in whole percents that add up to 100. All are zero without a weight.
    [[nodiscard]] static std::vector<int> whole_percents(std::span<const MeshInfluence> row);
    /// A disc with one part for each bone, clockwise from the top, the largest first.
    void draw_weight_pie(Vector2 at, const std::vector<MeshInfluence>& row, const std::map<ObjectId, render::Color>& colors,
                         double size, double unit);

    // Chosen mesh points, whose weights change in a list on the canvas.
    enum class PointEdit { none, held, pressed, dragging, typing };
    struct PointField {
        QRectF bounds;
        ObjectId bone;
    };
    struct PointWeights {
        ObjectId attachment, mesh;
        Revision topology{};
        std::uint64_t session{};
        std::vector<MeshVertexId> points;
        /// The mesh as of the last frame or press.
        WeightTarget target;
        /// The rows from top to bottom. They keep their places while the weights change.
        std::vector<ObjectId> bones;
        QRectF list;
        std::array<Vector2, 3> view{};
        /// The selected object and Test pose when the list was placed. Bones to pose stay free.
        ObjectId posed;
        bool posing = false;
        /// The fields were wide enough for a range, and stay so while the same points are chosen.
        bool wide = false;
        std::vector<PointField> fields;
        PointEdit edit = PointEdit::none;
        /// The bone whose share changes, the place of the press, and the revision and weights at that time.
        ObjectId bone;
        double from = 0;
        Revision context{};
        ViewportScene::BrushWeights start, staged;
        QString typed;
        /// Nothing was typed yet, so the first digit replaces the number.
        bool fresh = false;
    };
    struct PointRow {
        ObjectId bone;
        std::optional<render::Color> color;
        QString name, value;
        bool changes = false;
    };
    /// The length of the transform handles in window pixels.
    static constexpr double handle_length = 54;
    std::optional<PointWeights> point_weights_;
    bool point_list_pressed_ = false, point_leave_pending_ = false;
    Qt::CursorShape point_cursor_ = Qt::ArrowCursor;
    QString point_list_text_;
    std::shared_ptr<render::Image> point_list_label_;
    double point_list_dpr_ = 0;
    [[nodiscard]] const render::Item* point_item() const;
    /// The mesh of the chosen points, whatever bone is posed.
    [[nodiscard]] std::optional<WeightTarget> point_target() const;
    /// Leaves the points when their mesh, its topology, the tab or the tool changed.
    void sync_point_weights();
    [[nodiscard]] bool weight_point_chosen(std::uint32_t index) const;
    /// The weights of the chosen points, with those of a running drag.
    [[nodiscard]] ViewportScene::BrushWeights point_rows() const;
    void choose_weight_point(std::uint32_t index, bool adds);
    void release_point_weights();
    void cancel_point_edit();
    void commit_point_share(bool typed);
    [[nodiscard]] ObjectId point_field_at(Vector2 at) const;
    [[nodiscard]] bool over_point_list(Vector2 at) const;
    bool press_point_list(Vector2 at);
    void drag_point_share(Vector2 at);
    void release_point_list();
    bool type_point_share(const QKeyEvent& event);
    /// Chooses a point, lists a bone for the chosen points or leaves them. Returns false when the click means something else.
    bool click_weight_point(Vector2 at, bool adds);
    void show_point_cursor();
    void place_point_list(QSizeF size);
    void draw_chosen_points(double unit);
    [[nodiscard]] std::map<ObjectId, render::Color> point_colors(const WeightTarget& target) const;
    [[nodiscard]] std::vector<PointRow> point_list_rows() const;
    void draw_point_list(double unit, render::TextureKey texture);
    /// The bones of a mesh point with their share in percent, the largest first.
    [[nodiscard]] std::vector<PointerRow> weight_rows(std::uint32_t point) const;
    void draw_weight_rows(double unit);
    void draw_mesh_edit();
    /// The outline and the thin dashes of the triangles inside.
    void draw_mesh_lines(const render::Item& item, double unit);
    enum class MeshLineKind { automatic, own, border };
    struct MeshLine { Vector2 from, to; MeshLineKind kind; };
    /// The own edges of a drawn mesh as pairs of its vertex rows, the lower one first.
    [[nodiscard]] std::set<std::array<std::uint32_t, 2>> own_mesh_edges(const render::Item& item) const;
    /// The point under the pointer with Edges on.
    [[nodiscard]] std::optional<std::uint32_t> edge_end_at(Vector2 screen) const;
    void join_mesh_points(std::uint32_t from, std::uint32_t to);
    void remove_own_edges();
    void draw_mesh_lines(std::span<const MeshLine> lines, double unit);
    /// Points and Edges need a clear view of the triangles.
    [[nodiscard]] bool shaping_mesh() const;
    /// Adds artwork that starts at `first` in the scene, with the ghost images behind the ghosted character.
    void append_artwork(std::size_t first, std::span<const render::Item> items);
    [[nodiscard]] render::Color ghost_color(bool future, float strength) const;
    void draw_motion_path(double unit);
    /// The mesh whose edges are drawn because it is selected in the Mesh tab while no mesh tool is on.
    [[nodiscard]] const render::Item* shown_mesh() const;
    void draw_shown_mesh(double unit);
    /// Selected points and edges, above the outline of the mesh.
    void draw_mesh_selection(double unit);
    [[nodiscard]] const render::Item* mesh_item() const;
    /// The geometry of `mesh` while the vertex or weight tool edits it.
    [[nodiscard]] std::optional<MeshDefinition> vertex_tool_geometry(ObjectId mesh) const;
    [[nodiscard]] const render::Item* mesh_tool_target(MeshTool tool) const;
    /// The warp that the Warp grid tool edits: the selected one, or a warp of the selected mesh.
    [[nodiscard]] ObjectId warp_tool_target() const;
    void activate_mesh_tool(MeshTool tool, ObjectId attachment, ObjectId warp = {});
    void edit_stack_viewport_controls();
    struct LatticePoint {
        ObjectId id;
        WarpPointDefinition definition;
        Vector2 base;
        [[nodiscard]] auto selection_key() const {
            return std::tuple{id, id ? 0U : definition.column, id ? 0U : definition.row};
        }
    };
    std::set<WarpControlKey> warp_selection_;
    bool warp_soft_selection_ = false;
    double warp_soft_radius_ = 64, warp_soft_exponent_ = 1;
    std::optional<StackSelection> stack_selection_;
    struct StackPreview {
        StackSelection selection;
        ObjectId attachment;
        std::uint64_t session, pose;
        Revision revision;
        MeshStageResult stage;
    };
    std::optional<StackPreview> stack_preview_;
    [[nodiscard]] bool stack_preview_current() const;
    void toggle_stack_preview();
    void draw_stack_preview();
    [[nodiscard]] const render::Item* stack_viewport_target(ObjectId mesh) const;
    void synchronize_warp_objects();
    bool synchronizing_warp_objects_ = false;
    [[nodiscard]] std::vector<LatticePoint> lattice_points(ObjectId warp, bool editable_only = true) const;
    [[nodiscard]] std::vector<ObjectRecord> mesh_warps(ObjectId mesh) const;
    [[nodiscard]] std::vector<Vector2> warp_selector_positions(std::size_t count, Transform2D affine) const;
    [[nodiscard]] std::optional<ObjectId> hovered_warp_selector() const;
    void apply_lattice_gesture(Vector2 delta, bool commit);
    /// Prepares a rotate or scale drag around the center of the selected warp points.
    [[nodiscard]] bool begin_warp_transform(Vector2 screen);
    /// World displacement of a warp point during the current drag. Empty when the pointer is too close to the center.
    [[nodiscard]] std::optional<Vector2> warp_displacement(Vector2 world, Vector2 delta, double weight) const;
    FfdTransform warp_transform_ = FfdTransform::translate;
    void reset_selected_warp(bool animate);
    ObjectId mesh_warp_{};

    MeshTool mesh_tool_{};
    AnimationPanel* deformation_animation_{};
    Project::Subscription animation_panel_subscription_;
    ObjectId mesh_attachment_{};
    std::set<std::array<std::uint32_t, 3>> mesh_selection_;
    bool hide_weight_indicators_for_weld_capture_ = false;
    /// The mesh that wears its weight colors in this frame, and the bone of these weights.
    ObjectId colored_attachment_, colored_bone_;
    Revision mesh_selection_topology_{};
    void synchronize_mesh_selection(std::span<const ObjectId> selection);
    std::optional<MeshGesture> mesh_gesture_;
    bool mesh_pointer_ = false;
    void preview_mesh_gesture(MeshGesture& gesture);
    QString mesh_edit_message_;
    bool mesh_bind_overlay_ = false;
    std::uint64_t mesh_edit_context_epoch_ = 0;
    QString edit_scope_status_;
    QString gesture_scope_;
    [[nodiscard]] bool exercise_document_replacement(Vector2 release);
    [[nodiscard]] QString write_scope(ObjectId target) const;
    void capture_transform_scope(ObjectId target);
    struct PaintGesture {
        ObjectId mesh;
        ObjectId character;
        EditContext context;
        std::uint64_t session;
        ObjectId preview_owner, attachment, bone;
        WeightBrush brush;
        Transform2D world_to_rest;
        MeshDefinition geometry;
        ViewportScene::BrushWeights changes;
        std::optional<Vector2> last, last_screen;
        QString scope;
    };
    std::optional<PaintGesture> paint_gesture_;
    struct WeightCleanupPreview {
        WeightTarget target;
        EditContext context;
        std::uint64_t session, epoch;
        std::vector<ObjectId> locks;
        ViewportScene::BrushWeights rows;
    };
    std::optional<WeightCleanupPreview> weight_cleanup_;
    using WeightPlan = std::function<ProjectResult<EditMeshVertices>(const WeightTarget&, std::span<const MeshVertexId>)>;
    [[nodiscard]] QString stage_weight_plan(const WeightPlan& plan, bool all_when_empty, const QString& unchanged);
    struct WeightCopyScope {
        QStringList siblings, dependents;
        bool operator==(const WeightCopyScope&) const = default;
    };
    struct WeightCopyPreview {
        WeightTarget target;
        EditContext context;
        std::uint64_t session, epoch;
        std::vector<ObjectId> locks;
        std::vector<MeshVertexId> selection;
        bool all;
        std::optional<ExternalRigPin> pin;
        ObjectRecord source_attachment, source_mesh, target_attachment, target_mesh;
        ViewportScene::BrushWeights rows;
        WeightCopyScope scope;
        std::optional<std::array<Transform2D, 2>> projection;
        [[nodiscard]] bool endpoints_match(const Project& source) const;
    };
    std::optional<WeightCopyPreview> weight_copy_;
    struct BoundaryWeldScope {
        std::vector<ObjectId> attachments, dependents;
        bool operator==(const BoundaryWeldScope&) const = default;
    };
    struct BoundaryWeldPreview {
        WeldMeshBoundary command;
        EditContext context;
        std::uint64_t session, epoch;
        ObjectRecord attachment, mesh;
        decltype(mesh_selection_) selection;
        Revision selection_topology;
        BoundaryWeldScope scope;
        std::vector<std::array<std::uint32_t, 2>> markers;
    };
    std::optional<BoundaryWeldPreview> boundary_weld_;
    [[nodiscard]] BoundaryWeldScope boundary_weld_scope(const WeldMeshBoundary& command) const;
    ObjectId paint_bone_;
    /// The mesh attachment that was painted or selected last in Weights. A selected bone keeps acting on it.
    ObjectId weight_attachment_;
    WeightBrush weight_brush_;
    bool weight_vertex_selection_ = false;
    [[nodiscard]] bool weight_stroke_current(const PaintGesture& stroke) const;
    [[nodiscard]] QString commit_weight_rows(const WeightTarget& target, ViewportScene::BrushWeights rows,
                                            EditContext context, const Project* fresh_pin = nullptr);
    [[nodiscard]] std::optional<WeightTarget> weight_target(ObjectId attachment) const;
    [[nodiscard]] std::vector<MeshVertexId> selected_weight_vertices(const WeightTarget& target) const;
    [[nodiscard]] QString stage_weight_transfer(ObjectId source, std::optional<std::span<const WeightCopyPair>> pairs,
                                               bool all_when_empty = false);
    [[nodiscard]] const Project* weight_copy_project() const;
    [[nodiscard]] WeightCopyScope weight_copy_scope(const WeightCopyPreview& staged, const Project& source) const;
    [[nodiscard]] QString weight_copy_disclosure(const WeightCopyPreview& staged) const;
    [[nodiscard]] ProjectResult<std::unique_ptr<Project>> load_weight_pin(ObjectId character) const;
    void dab_mesh_weights(Vector2 screen);
    void finish_mesh_weights();


    void fail();
    std::unique_ptr<SceneRenderer> renderer_;
    std::function<void(QSize)> presented_;
    std::function<void(StartupDraw)> startup_draw_observer_;
    QSize animate_layout_previous_size_;
    QSize resize_previous_pixels_;
    std::shared_ptr<ResizeTiming> resize_timing_;
    std::function<void()> failed_;
    QElapsedTimer retry_window_;
    bool test_device_failure_;
    bool failed_permanently_ = false;
    bool draw_pending_ = false;
    ViewportScene scene_;
    render::Camera camera_;
    double camera_left_ = 0;
    render::Geometry geometry_;
    void draw_attachment_outlines(double unit);
    [[nodiscard]] const render::Item* hovered_attachment() const;
    [[nodiscard]] bool outline_matches_prepared_mesh(const render::Item& item);
    std::optional<Vector2> outline_pointer_;
    std::vector<ObjectId> pointed_;
    std::optional<bool> outline_benchmark_;
    std::function<void()> outline_observer_;
    double outline_preparation_ms_ = 0;
    double outline_transition_ms_ = 0;
    std::optional<Vector2> benchmark_hover_point_;

    struct RegionContour {
        std::weak_ptr<const render::Image> source;
        bool has_source = false;
        std::vector<render::OutlineSegment> segments;
    };
    struct MeshContour {
        std::vector<std::uint32_t> topology;
        std::vector<std::vector<std::uint32_t>> paths;
    };
    std::map<std::pair<render::TextureKey, std::array<float, 4>>, RegionContour> region_contours_;
    std::map<ObjectId, MeshContour> mesh_contours_;

    std::vector<ObjectId> selected_;
    std::uint64_t project_session_{}, latest_session_{};
    /// The session of the project while a copy is shown. It returns with the project.
    std::uint64_t own_session_{};
    std::function<void()> project_preview_ended_;
    void show_other_document(std::uint64_t session);
    Revision selection_revision_{};
    void prune_object_selection();
    struct TransformGizmo { Vector2 center, x, y, uniform; };
    [[nodiscard]] std::optional<TransformGizmo> transform_gizmo() const;
    enum class GizmoPart { none, x, y, all };
    /// The transform handle at a screen position.
    [[nodiscard]] GizmoPart gizmo_part(Vector2 at) const;
    /// The handle that is lit: the one under the pointer, or the one that the drag uses.
    [[nodiscard]] GizmoPart lit_part() const;
    /// The Move arrow whose shaft, not its tip, lies at a screen position.
    [[nodiscard]] GizmoPart move_shaft(Vector2 at) const;
    /// What a press at the pointer takes when no handle lies there.
    void press_below(QPointF at, Vector2 world);
    void draw_gizmo(const TransformGizmo& gizmo, double unit);
    ViewportScene::TransformAxis pressed_axis_ = ViewportScene::TransformAxis::free;
    /// Shows a short answer in the status bar for four seconds, or until the next press or selection.
    void show_notice(QString text);
    void clear_notice();
    QString notice_;
    std::uint64_t notice_count_{};
    void change_selection(std::vector<ObjectId> selection, bool record_history = true);
    void selection_history(bool next);
    void select_tool(char tool);
    /// Gives the camera the current viewport size.
    void update_camera_size();
    [[nodiscard]] bool can_create_bone() const;
    /// Weights remembers the selected mesh, and a selected bone of that mesh becomes the bone to paint.
    void follow_weight_selection();
    /// In a project without a skeleton the first bone drag creates the skeleton too.
    [[nodiscard]] bool creates_first_skeleton() const;
    const input::ActionRegistry* input_actions_ = nullptr;
    bool availability_dirty_ = true;
    bool availability_animate_ = false;
    std::vector<std::vector<ObjectId>> selections_{{}};
    std::size_t selection_index_ = 0;
    void manage_selection_groups();
    void store_selection_group(std::size_t index);
    [[nodiscard]] std::vector<ObjectId> selection_group(std::size_t index) const;
    std::array<std::vector<ObjectId>, 10> groups_;
    Vector2 last_, box_start_, press_at_;
    ObjectId pressed_object_{}, pressed_target_{};
    /// What a click selects when a drag from the same place moves something else, such as a handle or a posed bone.
    std::optional<ObjectId> pressed_below_;
    Qt::MouseButton pressed_button_ = Qt::NoButton;
    input::GestureBinding pointer_mode_ = input::GestureBinding::none;
    bool command_drag_ = false, subtract_drag_ = false, pan_key_ = false, zoom_key_ = false, moved_ = false;
    /// In the Mesh tab a click takes the artwork before the bone over it, and bones are faint.
    [[nodiscard]] bool images_first() const;
    /// Rings of the targets are in Rig, in Animate without a point tool, and in Weights while a pose is tested.
    [[nodiscard]] bool shows_targets() const;
    [[nodiscard]] ObjectId pick_target(Vector2 world) const;
    /// A Transform constraint shows a link mark while it or its bone is selected.
    [[nodiscard]] bool shows_link(const ViewportScene::TargetOverlay& target) const;
    /// Where the link mark is: in the middle between the two bones, or beside them where a bone would cover it.
    [[nodiscard]] Vector2 link_mark(const ViewportScene::TargetOverlay& target) const;
    [[nodiscard]] ObjectId pick_link(Vector2 world) const;
    /// The selected image that a press near its origin takes, whatever else lies there.
    [[nodiscard]] const render::Item* held_image(Vector2 world) const;
    /// The images of every rig under the pointer from front to back. A thin line is found a few pixels beside it.
    [[nodiscard]] std::vector<const render::Item*> images_at(Vector2 world) const;
    [[nodiscard]] const render::Item* image_at(Vector2 world) const;
    /// Whether a plain click at this point of the window steps through the images there.
    [[nodiscard]] bool steps_images(Vector2 screen) const;
    /// The images of the running steps, or none when the pointer, the view or the selection moved on.
    [[nodiscard]] std::vector<const render::Item*> stepped_images(Vector2 screen) const;
    void step_image(Vector2 screen);
    void draw_image_steps(double unit);
    /// The change of a running drag beside the pointer, and the line from the pivot for a turn or a scale.
    void draw_drag_change(double unit);
    /// Text on the canvas near a point of the window. It keeps away from the border and, if it can, from the handles.
    void draw_pointer_text(const QString& text, Vector2 at, double unit);
    /// Draws rows beside the pointer, each with an optional color before the name and a value at the right side.
    void draw_pointer_rows(std::span<const PointerRow> rows, Vector2 at, double unit);
    void place_pointer_label(Vector2 at, double unit);
    /// A point tool stays on for the next selected mesh.
    void follow_mesh_tool();
    [[nodiscard]] double left_edge() const;
    [[nodiscard]] ObjectId hovered_target() const;
    /// Frames the picture while a pose is tested, because nothing done to it is stored.
    void draw_pose_frame(double unit);
    void append_bone_names(double unit);
    void draw_bones(double unit);
    [[nodiscard]] bool exercise_bone_hover();
    /// The selected bone that a drag from this image poses. Setup without a Test pose places the image instead.
    /// Animate and a Test pose move bones only.
    [[nodiscard]] bool poses_bones() const;
    /// The selected target, when a drag can move it.
    [[nodiscard]] ObjectId chosen_target() const;
    /// Whether a drag from this point of the window changes the selection, although no handle, bone or target is there.
    [[nodiscard]] bool drags_selection(Vector2 screen) const;
    /// Whether no handle, visible bone, name or target lies here that a drag would take directly.
    [[nodiscard]] bool free_place(Vector2 screen) const;
    /// Says in the status bar why a drag moves nothing.
    void refuse_move();
    /// Lets the drag that begins change the selection. What lies at the press stays for a click without a drag.
    void hold_selection();
    /// The bone that a click would pick or a drag would pose, or no object while a tool or gesture owns the pointer.
    [[nodiscard]] ObjectId hovered_bone() const;
    /// The rig that a click prefers where rigs overlap.
    [[nodiscard]] ObjectId picked_rig() const { return selected_.empty() ? ObjectId{} : scene_.rig_of(selected_.front()); }
    [[nodiscard]] ObjectId pick_bone(Vector2 world) const;
    [[nodiscard]] bool drag_images(QEvent& event);
    bool bone_names_ = false, show_bones_ = true;
    std::function<void(ObjectId)> bone_picked_;
    /// The command key is down. While weights are painted, a click then chooses the bone to paint.
    bool command_key_ = false;
    void hold_command_key(bool held);
    [[nodiscard]] bool picks_paint_bone() const;
    /// The bone under the pointer, with those of the painted mesh before the others.
    [[nodiscard]] ObjectId pick_paint_bone(Vector2 world) const;
    /// The bone that a plain click chooses while weights are painted. It must be visible and out of reach of the brush.
    [[nodiscard]] ObjectId bone_beside_brush(Vector2 screen) const;
    /// The brush at this place covers the painted mesh or one of its points.
    [[nodiscard]] bool brush_reaches(Vector2 screen) const;
    void choose_paint_bone(Vector2 world);
    std::vector<ObjectId> highlighted_bones_;
    struct BoneLabelHit { QRectF bounds; ObjectId bone; };
    std::vector<BoneLabelHit> bone_label_hits_;
    /// The corner of its joint where each bone name was last drawn. A name moves only when another corner is clearer.
    std::map<ObjectId, std::size_t> bone_name_corners_;
    /// The name under the pointer in the previous frame. A click selects its bone.
    ObjectId hovered_label_;
    std::vector<double> bone_name_widths_;
    QStringList bone_name_lines_;
    bool keep_selection_ = false;
    struct ImageSteps {
        Vector2 at, center;
        double zoom = 1;
        bool flipped = false;
    };
    std::optional<ImageSteps> image_steps_;
    /// From the pointer to the target that a drag from elsewhere moves.
    Vector2 target_grab_;
    /// The selection has no position that this drag could change.
    bool drag_refused_ = false;
    QString image_steps_text_;
    std::shared_ptr<render::Image> image_steps_label_;
    double image_steps_dpr_ = 0, image_steps_width_ = 0, image_steps_height_ = 0;
    std::shared_ptr<render::Image> pose_label_;
    double pose_label_dpr_ = 0;
    double bone_name_dpr_ = 0;
    std::shared_ptr<const render::Image> bone_name_atlas_;
    struct BoneCreation {
        ObjectId parent;
        EditContext context;
        Transform2D inverse;
        Vector2 start, end;
        bool keep_parent;
    };
    std::optional<BoneCreation> bone_creation_;
    bool box_ = false, grid_ = true, overlays_ = true, wire_ = false, animated_ = false, world_axes_ = true;
    bool nearest_ = false;
    bool alternate_background_ = false, motion_path_ = false, framed_ = false;
    QElapsedTimer bar_change_;
    std::function<void()> display_changed_;
    PosedClip posed_clip_;
    std::function<void()> edit_attachment_uv_;
    std::size_t pixel_draw_attempts_ = 0, pixel_presentations_ = 0, pixel_waits_ = 0, pixel_losses_ = 0;
    std::size_t pixel_hidden_polls_ = 0;
    std::uint64_t capture_sequence_{};
    std::uint64_t capture_request_{};
    QElapsedTimer capture_timer_;
    QString capture_path_;
    std::function<void(bool)> capture_done_;
    bool rig_benchmark_ = false;
    bool gpu_deformation_ = true;
    std::size_t animation_bench_count_{};
    std::size_t benchmark_count_ = 0;
    bool pixel_test_ = false, multiple_textures_ = false;
    std::function<void(bool)> pixels_done_;
    double frame_ms_ = 0;
    double rig_update_ms_ = 0;
    bool recovered_ = false;
    char mode_ = 'g', last_tool_ = 'r';
    input::EditorTab tab_ = input::EditorTab::rig;
    /// A transform tool was chosen in a tab that does not offer it.
    bool transform_chosen_ = false;
};

} // namespace foundation
