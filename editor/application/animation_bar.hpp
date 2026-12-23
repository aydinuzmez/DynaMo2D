#pragma once

#include <QToolBar>

class QLabel;
class QMainWindow;
class QToolButton;

namespace foundation {

namespace input { class ActionRegistry; }

/// Slim bar below the docks that stands in for the closed Animation panel in the Setup tabs.
class AnimationBar final : public QToolBar {
  public:
    AnimationBar(QMainWindow& window, input::ActionRegistry& actions);
    /// Shows the clip that Animate opens with. An empty name means that the project has no clip.
    void show_clip(const QString& name);
    /// Shows Play and Stop where the clip can be previewed in Setup.
    void show_preview(bool offered, bool available, bool active, bool playing, bool repeating,
                      int frame);
    [[nodiscard]] QString clip() const { return name_; }
    [[nodiscard]] QToolButton& open_button() const { return *open_; }

  protected:
    void resizeEvent(QResizeEvent* event) override;

  private:
    void update_text();
    QString name_;
    QLabel* clip_{};
    QToolButton *open_{}, *play_{}, *stop_{}, *repeat_{};
    QLabel* frame_{};
};

} // namespace foundation
