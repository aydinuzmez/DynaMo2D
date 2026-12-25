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

/// Gives the selected image a mesh that follows its visible pixels or a drawn outline, or the selected mesh more points
/// inside, a new outline or only its corners. The bar sits
/// between the viewport and its tools. The result is drawn on the character until Apply writes it as one undo step or
/// Cancel drops it.
class ImageTraceBar final : public QWidget {
  public:
    ImageTraceBar(QWidget* parent, Viewport& viewport);
    /// Shows the settings of the shape and previews it.
    void open(Viewport::MeshShape shape);
    /// Drops the preview and hides the bar.
    void cancel();
    /// Hides the bar for another tab. A drawing waits until `resume`, and other previews end.
    void set_aside();
    /// Opens the bar again for a drawing that waits.
    void resume();
    /// Escape in the bar or the viewport. A drawing cancels its drag or takes back one step, and the bar closes when there
    /// is none. It works after the current key event, so that Escape does not reach another command.
    void escape_later();
    /// True while a drawing waits for its object. Escape then has its usual meaning.
    [[nodiscard]] bool waiting() const;
    /// Previews again after the selection or the project changed.
    void sync();

  protected:
    void keyPressEvent(QKeyEvent* event) override;

  private:
    void preview();
    void apply();
    void conceal();
    /// Takes the notice about the result away with the next change of the project.
    void end_notice(Revision written);
    void say(const QString& text);

    using Context = std::tuple<std::uint64_t, Revision, ObjectId, ObjectId>;
    [[nodiscard]] Context context() const;

    Viewport& viewport_;
    Context context_;
    Viewport::MeshShape shape_{};
    std::uint64_t version_{};
    std::vector<QWidget*> alpha_, details_;
    QLabel* title_{};
    QSpinBox *threshold_{}, *detail_{};
    QLabel* message_{};
    QPushButton *apply_{}, *cancel_{};
    QTimer* timer_{};
    bool escaping_ = false;
};

} // namespace foundation
