#pragma once

class QMainWindow;

namespace foundation {
/// Routes macOS reopen events to the editor's main window.
void install_main_window_reopen(QMainWindow& window);
bool is_native_window_minimized(QMainWindow& window);
}
