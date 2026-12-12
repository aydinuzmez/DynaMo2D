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
    [[nodiscard]] std::shared_ptr<const CompiledAnimation> hierarchy_clip() const;
    /// Read-only active channel for this clip, valid until the panel refreshes its clip data.
    [[nodiscard]] const AnimationTrack* current_channel(ObjectId clip) const;
    void register_views(QMenu& menu, input::ActionRegistry& registry);
    void on_mode_change(std::function<void()> before, std::function<void(bool)> after);
    /// The setup value is the neutral value when the property has no existing key at the playhead.
    [[nodiscard]] double deformation_value(ObjectId target, AnimationChannel channel, double setup) const;
    /// Reports an authored key for this channel at the current Animate playhead.
    [[nodiscard]] bool can_edit_inspector_channel(ObjectId target, AnimationChannel channel) const;
    [[nodiscard]] std::string inspector_attachment(ObjectId target, std::string setup) const;
    [[nodiscard]] bool keyed_here(ObjectId target, AnimationChannel channel) const;
    void pause_deformation_playback();
    void stage_deformation(std::span<const AnimationPreviewValue> values);
    void stage_inspector_values(std::span<const AnimationPreviewValue> values);
    [[nodiscard]] bool is_animating() const noexcept;
    [[nodiscard]] bool exercise();
    [[nodiscard]] bool exercise_deformation(const std::function<bool(ObjectId)>& direct_edit = {});
    void measure_timeline();

  private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace foundation
