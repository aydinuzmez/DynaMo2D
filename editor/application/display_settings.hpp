#pragma once

#include "../viewport/viewport.hpp"

#include <QSettings>
#include <QString>
#include <array>

namespace foundation {

using DisplayPreferences = Viewport::DisplayPreferences;

struct DisplayOption {
    const char* key;
    const char* label;
    bool DisplayPreferences::*field;
};

inline constexpr std::array<DisplayOption, 8> display_options{{
    {"grid", "Show grid", &DisplayPreferences::grid},
    {"overlays", "Show selection overlays", &DisplayPreferences::overlays},
    {"bones", "Show bones", &DisplayPreferences::bones},
    {"bone_names", "Show bone names", &DisplayPreferences::bone_names},
    {"wireframe", "Show wireframe", &DisplayPreferences::wireframe},
    {"nearest", "Use nearest-neighbor texture filtering", &DisplayPreferences::nearest},
    {"light_background", "Use lighter viewport background", &DisplayPreferences::light_background},
    {"motion_path", "Show the motion path of the selected part in Animate", &DisplayPreferences::motion_path},
}};

/// The eight viewport display switches double as registered actions in Viewport::register_input.
inline constexpr std::array<const char*, 8> display_option_actions{{
    "viewport.grid", "viewport.overlays", "editor.options.show_bones", "editor.options.bone_names",
    "viewport.wireframe", "viewport.filter", "viewport.background",
    "viewport.motion_path",
}};

inline QString display_setting_key(const DisplayOption& option) {
    return QStringLiteral("viewport/v1/") + QString::fromLatin1(option.key);
}

inline DisplayPreferences read_display_preferences(const QSettings& settings) {
    DisplayPreferences preferences;
    for (const auto& option : display_options)
        preferences.*option.field = settings.value(display_setting_key(option), preferences.*option.field).toBool();
    return preferences;
}

inline void write_display_preferences(QSettings& settings, const DisplayPreferences& preferences) {
    for (const auto& option : display_options)
        settings.setValue(display_setting_key(option), preferences.*option.field);
    settings.sync();
}

} // namespace foundation
