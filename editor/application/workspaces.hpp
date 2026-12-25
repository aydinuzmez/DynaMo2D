#pragma once

#include "display_settings.hpp"
#include "extension_panels.hpp"
#include "tool_strip.hpp"

#include <QByteArray>
#include <QMap>
#include <QPointer>
#include <QRect>
#include <QString>
#include <QStringList>
#include <array>
#include <functional>
#include <optional>
#include <utility>

class QLabel;
class QMainWindow;
class QDockWidget;
class QSettings;
class QWidget;

namespace foundation::input { class ActionRegistry; class ShortcutManager; }

namespace foundation {

class AnimationBar;
class Viewport;

/// Owns session layout preferences only. The viewport and document remain in the main window.
class Workspaces {
  public:
    Workspaces(QMainWindow& window, Viewport& viewport, input::ActionRegistry& actions, QSettings& settings);
    ~Workspaces();
    /// Opens a layout. Setup and Animate layouts switch the editor mode first and fail when it is refused.
    [[nodiscard]] static bool setup_preset(const QString& name);
    /// A docked, open panel on the left (0) or right (1) side.
    [[nodiscard]] QDockWidget* side_dock(std::size_t side) const;
    bool activate(const QString& name);
    /// Opens a tab with the layout last used in its mode, or its own preset.
    bool open_tab(input::EditorTab tab);
    [[nodiscard]] input::EditorTab tab() const noexcept { return tab_; }
    /// Reports the active tab after every layout or mode change, and after a refused change.
    void on_tab_changed(std::function<void(input::EditorTab)> callback);
    bool save_as(const QString& name);
    bool rename_custom(const QString& name);
    void reset();
    void maximize_viewport();
    void switch_mode(bool animate);
    /// Shows or hides the first steps for a project without objects.
    void set_empty_project(bool empty);
    /// Updates the read-only authoring context in the status bar.
    void set_authoring_context(const QString& context);
    void set_main_window_minimized(bool minimized);
    void sync_panels();
    [[nodiscard]] ToolStrip& tool_strip() const noexcept { return *strip_; }
    /// Names the current clip in the bar that replaces the closed Animation panel in Setup.
    /// Shows the clip preview controls in the Animation bar.
    [[nodiscard]] AnimationBar& animation_bar() const { return *animation_bar_; }
    void set_clip(const QString& name);
    /// Shows the bone that weight painting changes. Call after a frame.
    void sync_paint_bone();
    void toggle_tools();
    void open_view_menu();
    void sync_shortcut_hints(const input::ShortcutManager& shortcuts);
    bool exercise_panels(const input::ActionRegistry& actions, const input::ShortcutManager& shortcuts);
    bool exercise_restart(bool writing, const input::ActionRegistry& actions);
    bool exercise_views(Viewport& viewport, const input::ActionRegistry& actions, const input::ShortcutManager& shortcuts);
    bool exercise_extension_panels();
    bool exercise_modes(const input::ActionRegistry& actions);
    bool exercise();
    bool capture_presets(Viewport& viewport, const QString& directory, const input::ActionRegistry& actions);

  private:
    struct PaintContext {
        DocumentId document;
        Revision revision{};
        std::uint64_t session{};
        ObjectId mesh, character;
        bool painting{}, points{};
        bool operator==(const PaintContext&) const = default;
    };
    std::optional<PaintContext> paint_context_;
    std::vector<ObjectId> paint_bones_;
    QStringList paint_bone_names_;
    /// The first entry of the Bone field stands for all bones. Painting needs one, so it is missing then.
    bool lists_all_bones_{};
    static constexpr int layout_version = 2;
    bool exercise_migration();
    bool restore(const QByteArray& layout);
    QByteArray current_layout() const;
    void apply_default(const QString& name);
    void build_tools(input::ActionRegistry& actions);
    void update_tools();
    void update_tool_guidance();
    void update_animation_bar();
    void show_rig_controls();
    void show_deformation_tools();
    void persist();
    /// Opens the last layout of the mode. The editor starts in Rig instead of Mesh or Weights, where nothing can be moved.
    void load_mode(bool starting = false);
    /// Copies layouts saved by the dock version. Their original keys stay as a backup.
    void migrate_layouts();
    QString settings_key() const;
    static std::optional<bool> preset_mode(const QString& name);
    QMainWindow& window_;
    Viewport& viewport_;
    input::ActionRegistry* actions_{};
    QSettings& settings_;
    std::array<QDockWidget*, 4> docks_;
    ToolStrip* strip_{};
    AnimationBar* animation_bar_{};
    QWidget* start_bar_{};
    QMap<QString, QByteArray> layouts_;
    QMap<QString, int> custom_tabs_;
    QString active_;
    input::EditorTab tab_ = input::EditorTab::rig;
    std::function<void(input::EditorTab)> tab_changed_;
    bool animate_ = false;
    QByteArray maximized_layout_;
    QByteArray pre_minimize_layout_;
    QList<std::pair<QPointer<QDockWidget>, QRect>> suspended_docks_;
    QLabel* authoring_context_{};
    QLabel* tool_guidance_{};
    std::unique_ptr<ExtensionPanels> extension_panels_;
};

} // namespace foundation
