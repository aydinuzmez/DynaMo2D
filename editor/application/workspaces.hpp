#pragma once

#include "display_settings.hpp"
#include "extension_panels.hpp"

#include <QByteArray>
#include <QMap>
#include <QPointer>
#include <QRect>
#include <QString>
#include <QStringList>
#include <array>
#include <utility>

class QCheckBox;
class QLabel;
class QGridLayout;
class QMainWindow;
class QAction;
class QDockWidget;
class QSettings;
class QToolButton;
class QWidget;

namespace foundation::input { class ActionRegistry; class ShortcutManager; }

namespace foundation {

class Viewport;

/// Owns session layout preferences only. The viewport and document remain in the main window.
class Workspaces {
  public:
    Workspaces(QMainWindow& window, Viewport& viewport, input::ActionRegistry& actions, QSettings& settings);
    ~Workspaces();
    bool activate(const QString& name);
    bool save_as(const QString& name);
    bool rename_custom(const QString& name);
    void reset();
    void maximize_viewport();
    void switch_mode(bool animate);
    /// Updates the read-only authoring context beneath the mode action.
    void set_authoring_context(const QString& context);
    void set_main_window_minimized(bool minimized);
    void sync_panels();
    void sync_shortcut_hints(const input::ShortcutManager& shortcuts);
    bool exercise_panels(const input::ActionRegistry& actions, const input::ShortcutManager& shortcuts);
    bool exercise_restart(bool writing, const input::ActionRegistry& actions);
    bool exercise_views(Viewport& viewport, const input::ActionRegistry& actions, const input::ShortcutManager& shortcuts);
    bool exercise_extension_panels();
    bool exercise_modes(const input::ActionRegistry& actions);
    bool exercise();
    bool capture_presets(Viewport& viewport, const QString& directory, const input::ActionRegistry& actions);

  private:
    static constexpr int layout_version = 2;
    bool restore(const QByteArray& layout);
    QByteArray current_layout() const;
    void apply_default(const QString& name);
    void build_panels(input::ActionRegistry& actions);
    void update_toolbar();
    void update_tool_guidance();
    void sync_display_controls();
    void persist();
    void load_mode();
    QString settings_key() const;
    QMainWindow& window_;
    Viewport& viewport_;
    input::ActionRegistry* actions_{};
    QSettings& settings_;
    std::array<QDockWidget*, 4> docks_;
    QDockWidget* tools_dock_{};
    QDockWidget* viewport_dock_{};
    std::array<QCheckBox*, foundation::display_options.size()> display_checks_{};
    QMap<QString, QByteArray> layouts_;
    QString active_;
    bool animate_ = false;
    QByteArray maximized_layout_;
    QByteArray pre_minimize_layout_;
    QList<std::pair<QPointer<QDockWidget>, QRect>> suspended_docks_;
    QMap<QString, QAction*> toolbar_actions_;
    QMap<QString, QWidget*> tool_widgets_;
    QMap<QString, QLabel*> tool_sections_;
    QMap<QString, QStringList> section_actions_;
    QLabel* authoring_context_{};
    QLabel* tool_guidance_{};
    QGridLayout* mesh_grid_{};
    QToolButton* mode_button_{};
    std::unique_ptr<ExtensionPanels> extension_panels_;
};

} // namespace foundation
