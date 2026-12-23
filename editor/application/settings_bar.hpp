#pragma once

#include <QString>
#include <QWidget>
#include <functional>

class QHBoxLayout;
class QVBoxLayout;

namespace foundation {

/// A bar of settings between the viewport and its tools. A change shows on the character at once. The window places it.
class SettingsBar final : public QWidget {
  public:
    SettingsBar(QWidget* parent, const QString& name, const QString& title);

    /// Starts a new row of settings. The first row begins with the title.
    void add_row();
    /// Adds a labeled setting to the last row.
    void add(const QString& label, QWidget* field, const QString& name, const QString& accessible_name = {});
    /// Shows the bar and focuses its first setting.
    void open();
    /// Hides the bar and reports it once.
    void close_bar();
    /// Closes after the current key event, so that Escape does not reach another command.
    void close_later();
    std::function<void()> closed;

  private:
    QVBoxLayout* rows_{};
    QHBoxLayout* row_{};
    QWidget* first_{};
};

} // namespace foundation
