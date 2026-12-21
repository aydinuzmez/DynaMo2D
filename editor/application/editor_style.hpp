#pragma once

class QApplication;
class QDockWidget;
class QMainWindow;
class QWidget;

namespace foundation {
/// Configures the shared native widget palette and editor spacing.
void apply_editor_style(QApplication& app);
/// Uses the shared dock drag preview for a standalone title bar.
void install_dock_header_drag(QWidget& header, QMainWindow& window, QDockWidget& dock);
}
