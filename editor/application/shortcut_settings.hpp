#pragma once

#include <functional>

class QMainWindow;
class QMenu;
class QSettings;

namespace foundation::input {
class ActionRegistry;
class ShortcutManager;
}

namespace foundation {
bool exercise_shortcut_settings(const input::ActionRegistry& actions, const input::ShortcutManager& manager,
                                const QSettings& settings);
QMenu& register_shortcut_settings(QMainWindow& window, input::ActionRegistry& actions,
                                input::ShortcutManager& manager, QSettings& settings,
                                std::function<void()> profile_changed = {});
}
