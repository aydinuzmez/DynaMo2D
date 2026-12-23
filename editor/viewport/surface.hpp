#pragma once

#include <QSurface>

#include <memory>

class QWindow;

namespace foundation {
class SceneRenderer;

/// Selects the Qt surface type for the native graphics backend.
[[nodiscard]] QSurface::SurfaceType viewport_surface_type() noexcept;

/// Updates layer scaling when the window moves across displays.
void update_surface_scale(QWindow& window);

/// Attaches the platform-native surface to an existing Qt window.
[[nodiscard]] std::unique_ptr<SceneRenderer> make_renderer(QWindow& window, bool test_device_failure);

#ifdef __APPLE__
/// Tests without a visible window that Qt can finish its work on the layer that the renderer replaces.
[[nodiscard]] bool exercise_layer_replacement();
#endif
}
