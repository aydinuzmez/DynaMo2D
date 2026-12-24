#pragma once

#include "../viewport/viewport.hpp"

#include <QWidget>
#include <cstdint>
#include <tuple>
#include <vector>

class QLabel;
class QPushButton;
class QSpinBox;
class QTimer;

namespace foundation {

/// Gives the selected image a mesh that follows its visible pixels, or the selected mesh more points inside. The bar sits
/// between the viewport and its tools. The result is drawn on the character until Apply writes it as one undo step or
/// Cancel drops it.
class ImageTraceBar final : public QWidget {
  public:
    ImageTraceBar(QWidget* parent, Viewport& viewport);
    /// Shows the settings of the shape and previews it.
    void open(Viewport::MeshShape shape);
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
    Viewport::MeshShape shape_{};
    /// The settings that Fill does not have.
    std::vector<QWidget*> alpha_;
    QLabel* title_{};
    QSpinBox *threshold_{}, *detail_{};
    QLabel* message_{};
    QPushButton *apply_{}, *cancel_{};
    QTimer* timer_{};
};

} // namespace foundation
