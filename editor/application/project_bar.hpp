#pragma once

#include "../input/tool_layout.hpp"

#include <QToolBar>
#include <array>

class QMainWindow;
class QMenu;
class QToolButton;
class QLabel;

namespace foundation::input { class ShortcutManager; class ActionRegistry; }

namespace foundation::ui {

/// Displays product attribution and the version of the running editor.
void show_about(QMainWindow& window);

/// Fixed project controls shared by Setup and Animate. Registered actions remain editor-owned.
class ProjectBar final : public QToolBar {
  public:
    ProjectBar(QMainWindow& window, const input::ShortcutManager& shortcuts, input::ActionRegistry& actions);
    /// Checks menu reachability, keyboard entry and responsive document presentation in the workspace smoke test.
    bool exercise();
    /// Opens the logo menu with keyboard focus on its first command.
    void open_menu();
    /// Mirrors document state without changing the project or native title.
    void sync_document(const QString& path, bool dirty, bool can_undo, bool can_redo);
    /// Names the steps that Undo and Redo go to, as their buttons show them.
    void sync_history(const QString& undo, const QString& redo);
    /// Marks the active workspace tab.
    void sync_tab(input::EditorTab tab);
    /// Updates display text after a shortcut profile change.
    void sync_hints(const input::ShortcutManager& shortcuts);

  private:
    QToolButton* logo_{};
    QLabel* name_{};
    QLabel* modified_{};
    QToolButton* undo_{};
    QToolButton* redo_{};
    QToolButton* search_{};
    std::array<QToolButton*, input::editor_tabs.size()> tabs_{};
    const input::ActionRegistry& actions_;
};

} // namespace foundation::ui
