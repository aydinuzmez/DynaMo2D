#pragma once

#include "foundation/project.hpp"

#include <QPointer>
#include <QWidget>
#include <cstdint>
#include <functional>
#include <tuple>

class QLabel;
class QPushButton;
class QTimer;
class QVBoxLayout;

namespace foundation {

class Viewport;

/// Shows the texture beside the character while texture coordinates are dragged over it. Apply writes the drag as one
/// undo step and Cancel drops it.
class UvPanel final : public QWidget {
  public:
    UvPanel(QWidget* parent, Viewport& viewport);
    /// Shows a texture canvas and takes ownership of it. `apply` writes its values. `refuse` reports that the project
    /// or the selection changed before that.
    void open(const QString& help, QWidget* canvas, std::function<void()> apply, std::function<void()> refuse);
    /// Drops the drag and hides the panel.
    void cancel();
    /// Cancels after the current key event, so that Escape does not reach another command. Escape during a drag ends
    /// only that drag.
    void cancel_later();

  protected:
    void keyPressEvent(QKeyEvent* event) override;

  private:
    void apply();
    void close_panel();
    using Context = std::tuple<std::uint64_t, Revision, ObjectId, ObjectId, bool>;
    [[nodiscard]] Context context() const;

    Viewport& viewport_;
    Context context_;
    QVBoxLayout* column_{};
    QLabel* help_{};
    QPointer<QWidget> canvas_;
    QPushButton *apply_{}, *cancel_{};
    QTimer* timer_{};
    std::function<void()> commit_, refuse_;
};

} // namespace foundation
