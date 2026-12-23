#include "animation_bar.hpp"

#include "../input/input.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QToolButton>
#include <algorithm>

namespace foundation {

AnimationBar::AnimationBar(QMainWindow& window, input::ActionRegistry& actions) : QToolBar("Animation bar", &window) {
    setObjectName("dynamo.animation-bar");
    setAccessibleName("Animation bar");
    setAllowedAreas(Qt::BottomToolBarArea);
    setMovable(false);
    setFloatable(false);
    setContextMenuPolicy(Qt::PreventContextMenu);
    // The bar follows the Animation panel, so it has no switch of its own.
    toggleViewAction()->setVisible(false);
    setFixedHeight(std::max(28, fontMetrics().height() + 10));
    setStyleSheet("QToolBar { background: #1c2027; border: none; border-top: 1px solid #343d49; padding: 0px; }"
                  "QToolButton { background: #262d38; border: 1px solid #343d49; border-radius: 4px; padding: 1px 8px; }"
                  "QToolButton:hover { background: #2e3642; }"
                  "QToolButton:pressed { background: #304a60; }"
                  "QToolButton:checked { background: #2b4560; border-color: #4f8fc9; }"
                  "QToolButton:focus { border-color: #9acbff; }");
    auto* row = new QWidget(this);
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(10, 1, 6, 1);
    layout->setSpacing(10);
    auto* title = new QLabel("Animation", row);
    clip_ = new QLabel(row);
    clip_->setObjectName("dynamo.animation-bar.clip");
    clip_->setTextFormat(Qt::PlainText);
    clip_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    clip_->setStyleSheet("color: #9aa7b5;");
    open_ = new QToolButton(row);
    open_->setObjectName("dynamo.animation-bar.open");
    open_->setText("Open Animate");
    open_->setAccessibleName("Open Animate");
    open_->setToolTip("Open the Animate tab with the timeline");
    open_->setFocusPolicy(Qt::StrongFocus);
    connect(open_, &QToolButton::clicked, this, [&actions] { static_cast<void>(actions.invoke("workspace.animation")); });
    const auto transport = [&](const char* name, const char* label, const char* action) {
        auto* button = new QToolButton(row);
        button->setObjectName(QString::fromLatin1(name));
        button->setText(label);
        button->setAccessibleName(QString::fromLatin1(label) + QStringLiteral(" clip preview"));
        button->setFocusPolicy(Qt::StrongFocus);
        button->hide();
        connect(button, &QToolButton::clicked, this, [&actions, action] { static_cast<void>(actions.invoke(action)); });
        return button;
    };
    play_ = transport("dynamo.animation-bar.play", "Play", "animation.play_forward");
    stop_ = transport("dynamo.animation-bar.stop", "Stop", "animation.stop");
    stop_->setToolTip("End the preview and show the setup pose");
    repeat_ = transport("dynamo.animation-bar.repeat", "Repeat", "animation.repeat");
    repeat_->setCheckable(true);
    repeat_->setToolTip("Start again at the end of the clip");
    frame_ = new QLabel(row);
    frame_->setObjectName("dynamo.animation-bar.frame");
    frame_->hide();
    layout->addWidget(title);
    layout->addWidget(play_);
    layout->addWidget(repeat_);
    layout->addWidget(stop_);
    layout->addWidget(frame_);
    layout->addWidget(clip_, 1);
    layout->addWidget(open_);
    row->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    addWidget(row);
    window.addToolBar(Qt::BottomToolBarArea, this);
    update_text();
}

void AnimationBar::show_clip(const QString& name) {
    if (name_ == name) return;
    name_ = name;
    update_text();
}

void AnimationBar::show_preview(bool offered, bool available, bool active, bool playing, bool repeating,
                                int frame) {
    if (play_->isHidden() == offered) play_->setVisible(offered);
    if (play_->isEnabled() != available) play_->setEnabled(available);
    const auto label = playing ? QStringLiteral("Pause") : QStringLiteral("Play");
    if (play_->text() != label) {
        play_->setText(label);
        play_->setAccessibleName(label + QStringLiteral(" clip preview"));
    }
    const auto help = !available ? QStringLiteral("The project has no clip to preview")
        : playing ? QStringLiteral("Hold this frame and keep painting")
                  : QStringLiteral("Play the clip while you paint weights. The setup does not change.");
    if (play_->toolTip() != help) play_->setToolTip(help);
    if (repeat_->isHidden() == offered) repeat_->setVisible(offered);
    if (repeat_->isEnabled() != available) repeat_->setEnabled(available);
    if (repeat_->isChecked() != repeating) repeat_->setChecked(repeating);
    if (stop_->isHidden() == active) stop_->setVisible(active);
    if (frame_->isHidden() == active) frame_->setVisible(active);
    if (active) frame_->setText(QStringLiteral("Frame %1").arg(frame));
}

void AnimationBar::resizeEvent(QResizeEvent* event) {
    QToolBar::resizeEvent(event);
    if (layout()) layout()->activate();
    update_text();
}

void AnimationBar::update_text() {
    const auto text = name_.isEmpty() ? QStringLiteral("No animation") : name_;
    clip_->setText(clip_->fontMetrics().elidedText(text, Qt::ElideRight, std::max(clip_->width(), 80)));
    clip_->setAccessibleName(name_.isEmpty() ? text : QStringLiteral("Current animation: ") + name_);
    clip_->setToolTip(name_.isEmpty() ? QString{} : Qt::convertFromPlainText(name_));
}

} // namespace foundation
