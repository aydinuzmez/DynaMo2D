#pragma once

#include <QByteArray>
#include <QMap>
#include <QPointer>
#include <QRect>
#include <QString>
#include <array>
#include <utility>

class QMainWindow;
class QAction;
class QDockWidget;
class QSettings;

namespace foundation::input { class ActionRegistry; class ShortcutManager; }

namespace foundation {

class Viewport;

/// Owns session layout preferences only. The viewport and document remain in the main window.
class Workspaces {
  public:
    Workspaces(QMainWindow& window, input::ActionRegistry& actions, QSettings& settings);
    ~Workspaces();
    bool activate(const QString& name);
    bool save_as(const QString& name);
    bool rename_custom(const QString& name);
    void reset();
    void maximize_viewport();
    void switch_mode(bool animate);
    void set_main_window_minimized(bool minimized);
    bool exercise_restart(bool writing, const input::ActionRegistry& actions);
    bool exercise_views(Viewport& viewport, const input::ActionRegistry& actions, const input::ShortcutManager& shortcuts);
    bool exercise_modes(const input::ActionRegistry& actions);
    bool exercise();
    bool capture_presets(Viewport& viewport, const QString& directory, const input::ActionRegistry& actions);

  private:
    static constexpr int layout_version = 1;
    bool restore(const QByteArray& layout);
    QByteArray current_layout() const;
    void apply_default(const QString& name);
    void update_toolbar();
    void persist();
    void load_mode();
    QString settings_key() const;
    QMainWindow& window_;
    QSettings& settings_;
    std::array<QDockWidget*, 4> docks_;
    QMap<QString, QByteArray> layouts_;
    QString active_;
    bool animate_ = false;
    QByteArray maximized_layout_;
    QByteArray pre_minimize_layout_;
    QList<std::pair<QPointer<QDockWidget>, QRect>> suspended_docks_;
    QMap<QString, QAction*> toolbar_actions_;
};

} // namespace foundation
