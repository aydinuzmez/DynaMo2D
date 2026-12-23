#pragma once

#include "foundation/project.hpp"

#include <QWidget>
#include <cstdint>
#include <tuple>

class QLabel;
class QPushButton;
class QSpinBox;
class QTimer;
class QToolButton;

namespace foundation {

class Viewport;

/// Creates a mesh from the visible pixels of the selected image, between the viewport and its tools. The new mesh is
/// drawn on the character until Apply writes it as one undo step or Cancel drops it.
class ImageTraceBar final : public QWidget {
  public:
    ImageTraceBar(QWidget* parent, Viewport& viewport);
    /// Shows the settings and previews the mesh. A hull is a simple outline without inner points.
    void open(bool hull);
    /// Drops the preview and hides the bar.
    void cancel();
    /// Cancels after the current key event, so that Escape does not reach another command.
    void cancel_later();
    /// Previews again after the selection or the project changed.
    void sync();

  protected:
    void keyPressEvent(QKeyEvent* event) override;

  private:
    void preview();
    void apply();
    void say(const QString& text);

    using Context = std::tuple<std::uint64_t, Revision, ObjectId, ObjectId>;
    [[nodiscard]] Context context() const;

    Viewport& viewport_;
    Context context_;
    QToolButton *trace_{}, *hull_{};
    QSpinBox *threshold_{}, *detail_{};
    QLabel* message_{};
    QPushButton *apply_{}, *cancel_{};
    QTimer* timer_{};
};

} // namespace foundation
