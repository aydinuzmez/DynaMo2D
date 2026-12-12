#pragma once

class QMainWindow;
class QSettings;

namespace foundation::input {
class ActionRegistry;
class ShortcutManager;
}

namespace foundation {
bool exercise_shortcut_settings(const input::ActionRegistry& actions, const input::ShortcutManager& manager,
                                const QSettings& settings);
void register_shortcut_settings(QMainWindow& window, input::ActionRegistry& actions,
                                input::ShortcutManager& manager, QSettings& settings);
}
