#pragma once

class QMainWindow;
class QString;

namespace foundation {
class Viewport;
class AnimationPanel;
namespace input { class ActionRegistry; }

[[nodiscard]] bool exercise_mesh_editor(QMainWindow& window, Viewport& viewport, const QString& capture);
void register_mesh_editor(QMainWindow& window, Viewport& viewport, AnimationPanel& animation, input::ActionRegistry& registry);
} // namespace foundation
