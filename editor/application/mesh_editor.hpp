#pragma once

#include "foundation/project.hpp"

#include <functional>

class QMainWindow;
class QString;

namespace foundation {
class Viewport;
class AnimationPanel;
namespace input { class ActionRegistry; }

[[nodiscard]] bool exercise_mesh_editor(QMainWindow& window, Viewport& viewport, const QString& capture);
[[nodiscard]] bool exercise_rig_control_authoring(QMainWindow& window, Viewport& viewport, AnimationPanel& animation,
                                                 input::ActionRegistry& registry);
/// Open the Inspector at the deformer settings of the selected object.
struct DeformInspector {
    /// Settings of a warp, warp point or FFD vertex.
    std::function<void()> properties;
    std::function<void()> warp_targets;
    /// The choice of a grid cell for a new warp point.
    std::function<void()> warp_point;
    std::function<void()> stack;
    /// The button that makes the strength of a stage animatable.
    std::function<void()> bind_strength;
    /// The weights that the selected linked character changes.
    std::function<void()> character_weights;
    /// The Weights tab for one mesh of the previewed character.
    std::function<void(ObjectId mesh)> paint_character_weights;
};
void register_mesh_editor(QMainWindow& window, Viewport& viewport, AnimationPanel& animation, input::ActionRegistry& registry,
                          DeformInspector inspector);
} // namespace foundation
