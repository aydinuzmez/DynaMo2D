#pragma once

#include "input.hpp"
#include <QString>
#include <optional>
#include <vector>

namespace foundation::input {

/// Primary surface for an action in the approved editor layout.
enum class CommandHome {
    project_bar, project_menu, add, item_menu, properties, controls, viewport_tools, view, animation,
    panels, shortcut, application
};

/// Returns the approved home, or no value when a registered action has not been placed.
[[nodiscard]] std::optional<CommandHome> command_home(const QString& id);

/// Names the surface that holds the action in the current editor. Homes that are not built yet
/// report the menu that still contains their commands.
[[nodiscard]] QString command_location(const QString& id);

/// Explains why an action cannot run now. Empty when it is available.
[[nodiscard]] QString unavailable_reason(const ActionRegistry& registry, const QString& id);

struct CommandMatch {
    QString id, label, location, shortcut, unavailable;
};

/// Commands whose label or location contains every query word. Available commands come first, then
/// better label matches. Held keys and commands bound to one animation view are left out.
[[nodiscard]] std::vector<CommandMatch> find_commands(const ActionRegistry& registry,
                                                      const ShortcutManager& shortcuts, const QString& query);

} // namespace foundation::input
