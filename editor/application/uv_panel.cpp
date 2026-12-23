#include "uv_panel.hpp"

#include "../viewport/viewport.hpp"

#include <QApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include <utility>

namespace foundation {

UvPanel::UvPanel(QWidget* parent, Viewport& viewport) : QWidget(parent), viewport_(viewport) {
    setObjectName("dynamo.uv");
    setAccessibleName(QStringLiteral("Texture coordinates"));
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet("#dynamo\\.uv { background: #1c2027; border-left: 1px solid #343d49; }");
    column_ = new QVBoxLayout(this);
    column_->setContentsMargins(10, 8, 10, 8);
    column_->setSpacing(6);
    help_ = new QLabel(this);
    help_->setObjectName("dynamo.uv.help");
    help_->setTextFormat(Qt::PlainText);
    help_->setWordWrap(true);
    column_->addWidget(help_);
    auto* result = new QHBoxLayout;
    result->setSpacing(8);
    result->addStretch(1);
    apply_ = new QPushButton(QStringLiteral("Apply"), this);
    apply_->setObjectName("dynamo.uv.apply");
    cancel_ = new QPushButton(QStringLiteral("Cancel"), this);
    cancel_->setObjectName("dynamo.uv.cancel");
    result->addWidget(apply_);
    result->addWidget(cancel_);
    column_->addLayout(result);
    hide();
    connect(apply_, &QPushButton::clicked, this, [this] { apply(); });
    connect(cancel_, &QPushButton::clicked, this, [this] { cancel(); });
    timer_ = new QTimer(this);
    timer_->setInterval(100);
    connect(timer_, &QTimer::timeout, this, [this] {
        if (context() == context_) return;
        const auto refuse = refuse_;
        close_panel();
        refuse();
    });
}

void UvPanel::open(const QString& help, QWidget* canvas, std::function<void()> apply, std::function<void()> refuse) {
    close_panel();
    commit_ = std::move(apply);
    refuse_ = std::move(refuse);
    context_ = context();
    help_->setText(help);
    canvas_ = canvas;
    // The canvas uses the arrow keys itself.
    canvas->setProperty("dynamo.localInput", true);
    column_->insertWidget(1, canvas, 1);
    show();
    canvas->show();
    canvas->setFocus(Qt::OtherFocusReason);
    timer_->start();
}

void UvPanel::close_panel() {
    timer_->stop();
    commit_ = {};
    refuse_ = {};
    const auto* focus = window()->focusWidget();
    const bool focused = focus && isAncestorOf(focus);
    hide();
    if (canvas_) {
        column_->removeWidget(canvas_);
        canvas_->hide();
        canvas_->deleteLater();
        canvas_.clear();
    }
    if (focused && parentWidget()) parentWidget()->setFocus(Qt::OtherFocusReason);
}

void UvPanel::cancel() {
    if (!isHidden()) close_panel();
}

void UvPanel::cancel_later() {
    if (QApplication::mouseButtons() != Qt::NoButton && canvas_) {
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, {});
        // The event goes to the canvas directly, because the input router sends Escape here.
        static_cast<QObject*>(canvas_.data())->event(&escape);
        return;
    }
    QTimer::singleShot(0, this, [this, canvas = canvas_] {
        if (canvas && canvas == canvas_) cancel();
    });
}

void UvPanel::apply() {
    if (isHidden() || !commit_) return;
    // It checks the project and the selection again.
    const auto commit = commit_;
    commit();
    close_panel();
}

UvPanel::Context UvPanel::context() const {
    return {viewport_.project_session(), viewport_.document().revision(), viewport_.selected_object(),
            viewport_.previewed_character(), viewport_.editing_setup()};
}

void UvPanel::keyPressEvent(QKeyEvent* event) {
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !event->isAutoRepeat())
        return cancel_->hasFocus() ? cancel() : apply();
    QWidget::keyPressEvent(event);
}

} // namespace foundation
