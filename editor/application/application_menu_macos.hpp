#pragma once

class QMainWindow;

namespace foundation::ui {
/// Limits the native application menu to the merged About and Quit actions.
void install_application_menu(QMainWindow& window);
/// Checks visible native commands and invokes About for the workspace smoke test.
bool exercise_application_menu();
}
