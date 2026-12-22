#pragma once

#include <QDialog>

class QLabel;
class QLineEdit;
class QListWidget;

namespace foundation::input {
class ActionRegistry;
class ShortcutManager;
}

namespace foundation::ui {

/// Finds and runs registered commands by name. Each result shows its location, active shortcut and,
/// when it cannot run, the reason. The caller runs command() after exec() returns Accepted.
class CommandSearch final : public QDialog {
  public:
    CommandSearch(QWidget& window, const input::ActionRegistry& actions, const input::ShortcutManager& shortcuts);
    /// The chosen action id. Empty until the dialog is accepted.
    [[nodiscard]] const QString& command() const noexcept { return command_; }

  protected:
    bool eventFilter(QObject* target, QEvent* event) override;

  private:
    void refresh();
    void choose();
    const input::ActionRegistry& actions_;
    const input::ShortcutManager& shortcuts_;
    QLineEdit* query_{};
    QListWidget* results_{};
    QLabel* status_{};
    QString command_;
};

} // namespace foundation::ui
