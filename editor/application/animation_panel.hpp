#pragma once
#include "../viewport/viewport.hpp"
#include <QDockWidget>

namespace foundation {

/// Timeline and curve views over one saved clip. The playhead belongs to this editor session.
class AnimationPanel final : public QDockWidget {
  public:
    AnimationPanel(QMainWindow& owner, Viewport& viewport, input::ActionRegistry& registry);
    ~AnimationPanel() override;
    void refresh();
    /// Reloads persisted editor preferences without modifying the project or its history.
    void reload_preferences();
    /// Fields of the selected keys. The Inspector shows them.
    [[nodiscard]] QWidget* key_section() const;
    /// Fields of the selected event. The Inspector shows them.
    [[nodiscard]] QWidget* event_section() const;
    /// Refreshes timeline command hints from the active shortcut profile.
    void sync_shortcut_hints(const input::ShortcutManager& shortcuts);
    [[nodiscard]] std::shared_ptr<const CompiledAnimation> hierarchy_clip() const;
    /// Read-only active channel for this clip, valid until the panel refreshes its clip data.
    [[nodiscard]] const AnimationTrack* current_channel(ObjectId clip) const;
    void register_views(QMenu& menu, input::ActionRegistry& registry);
    void on_mode_change(std::function<void()> before, std::function<void(bool)> after);
    /// Clip preview in Setup. The viewport shows the clip, setup values stay as they are and no key is written.
    struct SetupPreview {
        bool offered{}, available{}, active{}, playing{}, repeating{};
        int frame{};
        friend bool operator==(const SetupPreview&, const SetupPreview&) = default;
    };
    /// Reports the preview now and after every change.
    void on_setup_preview(std::function<void(SetupPreview)> callback);
    /// Allows Play and Stop to preview the clip in Setup. False ends a running preview.
    void offer_setup_preview(bool offered);
    [[nodiscard]] bool exercise_setup_preview();
    [[nodiscard]] bool exercise_row_controls();
    [[nodiscard]] bool exercise_selection_rows();
    [[nodiscard]] bool exercise_target_turn();
    /// Reports the current clip name now and after every change. The name is empty without a clip.
    void on_clip_change(std::function<void(const QString&)> callback);
    /// The setup value is the neutral value when the property has no existing key at the playhead.
    [[nodiscard]] double deformation_value(ObjectId target, AnimationChannel channel, double setup) const;
    /// Reports an authored key for this channel at the current Animate playhead.
    [[nodiscard]] bool can_edit_inspector_channel(ObjectId target, AnimationChannel channel) const;
    [[nodiscard]] std::string inspector_attachment(ObjectId target, std::string setup) const;
    [[nodiscard]] bool keyed_here(ObjectId target, AnimationChannel channel) const;
    [[nodiscard]] bool transition_active() const noexcept;
    /// Runs when the command that keys the values of the active transform tool is used.
    void on_key_transform(std::function<void()> callback);
    /// Keys these channels at the playhead in one undo step. Unkeyed edits are included, and an existing key
    /// changes only when its value was edited. Returns false when nothing was keyed.
    bool key_channels(std::span<const std::pair<ObjectId, AnimationChannel>> channels);
    /// Undoes or redoes the latest unkeyed change of the pose. Returns false when a project edit comes first.
    bool step_pose(bool redo);
    [[nodiscard]] bool can_step_pose(bool redo) const;
    /// True when the next pose step belongs to a project edit that added points to a mesh.
    [[nodiscard]] bool pose_added_points(bool redo) const;
    /// Starts with the Auto Key state of the last session and keeps later changes for the next one.
    void remember_auto_key();
    /// Refreshes the panel after the project history moved from `before`.
    void follow_history(Revision before);
    void pause_deformation_playback();
    void pause();
    /// The open clip and the playhead.
    struct View { ObjectId clip; AnimationTick time{}; };
    [[nodiscard]] View view() const;
    /// Opens a clip of the shown document and moves the playhead. Returns false when the clip is missing.
    bool show_clip(ObjectId clip, AnimationTick time);
    /// Remembers the open clip, the playhead and an unkeyed pose while the viewport shows a copy of the project.
    void hold_view();
    /// Returns to the remembered clip and playhead. With `pose`, the unkeyed pose returns too and nothing stays remembered.
    void show_held_view(bool pose);
    void stage_deformation(std::span<const AnimationPreviewValue> values, bool isolate_auto_key = false);
    /// True when the open clip can key the points of this mesh.
    [[nodiscard]] bool can_edit_mesh_shape(ObjectId mesh) const;
    /// Moves mesh points at the playhead. Missing FFD bindings are added in the same undo step. With Auto Key one key
    /// holds the shape of the whole mesh, otherwise the shape stays unkeyed. `whole` also takes values that did not
    /// change. Returns false when nothing was changed.
    bool stage_mesh_shape(ObjectId mesh, const std::map<MeshVertexId, Vector2>& offsets, bool whole = false);
    void stage_inspector_values(std::span<const AnimationPreviewValue> values, bool isolate_auto_key = false);
    [[nodiscard]] bool exercise_ffd_pending(ObjectId target, AnimationChannel channel, double value) const;
    [[nodiscard]] std::pair<AnimationTick,
        std::map<std::pair<ObjectId, AnimationChannel>, std::variant<double, std::string>>>
        exercise_pending_snapshot() const;
    [[nodiscard]] bool exercise_wait_for_document_revision();
    [[nodiscard]] bool is_animating() const noexcept;
    [[nodiscard]] bool exercise();
    [[nodiscard]] bool exercise_timeline_layout();
    [[nodiscard]] bool exercise_timeline_header();
    [[nodiscard]] bool exercise_audio();
    [[nodiscard]] bool exercise_ghosting();
    /// Checks the points, keys and switch of the motion path with the clip that is open in Animate.
    [[nodiscard]] bool exercise_motion_path();
    [[nodiscard]] bool exercise_bone_transfer();
    [[nodiscard]] bool exercise_dopesheet_scale();
    [[nodiscard]] bool exercise_mix_preview();
    [[nodiscard]] bool exercise_reduce_keys();
    void trace_ffd_cold_state(const char* phase) const;
    [[nodiscard]] bool exercise_ffd_key_transfer(ObjectId clip, ObjectId binding);
    [[nodiscard]] bool exercise_ffd_key_paste_rejected(ObjectId clip, bool incompatible, AnimationTick time = 0);
    [[nodiscard]] bool exercise_ffd_reopened_clip(ObjectId clip, std::int64_t time = 48000);
    [[nodiscard]] bool exercise_ffd_keys(ObjectId clip, const std::array<ObjectId, 2>& bindings,
        const std::function<bool(Vector2, bool)>& drag,
        const std::function<bool(const std::function<bool()>&)>& interrupt_drag,
        const std::function<bool(const std::array<Vector2, 2>&)>& evaluate);
    [[nodiscard]] bool exercise_mesh_shape(ObjectId mesh, const std::function<bool(std::uint32_t, QPointF)>& drag);
    [[nodiscard]] bool exercise_deformation(const std::function<bool(ObjectId)>& direct_edit = {});
    [[nodiscard]] bool measure_timeline();

  private:
    [[nodiscard]] bool exercise_events();
    void stage_authoring_values(std::span<const AnimationPreviewValue> values, bool isolate_auto_key);
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace foundation
