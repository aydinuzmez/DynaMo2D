#pragma once

#include <QStringList>
#include <QWidget>
#include <functional>

class QComboBox;
class QLabel;
class QPushButton;

namespace foundation {

namespace inspector { class TextField; }

/// One line in a panel that asks for a name or a number, in place of a window. Enter applies it and Escape drops it.
class InlinePrompt final : public QWidget {
  public:
    struct Request {
        QString label;
        QString text;
        /// Explains the unit or the effect. A problem replaces it.
        QString note;
        /// Shown as a list before the text when it is not empty.
        QStringList choices;
        QString apply = QStringLiteral("Apply");
        /// Returns the problem, or an empty text when the line can close.
        std::function<QString(const QString& text, int choice)> commit;
    };
    explicit InlinePrompt(QWidget* parent);

    /// Shows the request, and selects its text for typing. An open request is dropped.
    void open(Request request);
    void close_prompt();
    /// Takes keyboard focus back when the line closes.
    std::function<void()> closed;

  protected:
    void keyPressEvent(QKeyEvent* event) override;
    bool event(QEvent* event) override;

  private:
    void commit();

    Request request_;
    /// Counts the requests, because applying one can open the next.
    unsigned number_{};
    QLabel *label_{}, *note_{};
    QComboBox* choice_{};
    inspector::TextField* text_{};
    QPushButton* apply_{};
};

} // namespace foundation
