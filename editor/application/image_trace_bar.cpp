#include "image_trace_bar.hpp"

#include "../viewport/viewport.hpp"

#include <QButtonGroup>
#include <QDateTime>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMainWindow>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QStatusBar>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace foundation {

ImageTraceBar::ImageTraceBar(QWidget* parent, Viewport& viewport) : QWidget(parent), viewport_(viewport) {
    setObjectName("dynamo.image-trace");
    setAccessibleName(QStringLiteral("Create mesh from image"));
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet("#dynamo\\.image-trace { background: #1c2027; border-top: 1px solid #343d49; }"
                  "QToolButton { min-height: 22px; padding: 0 8px; background: #242b34; border: 1px solid #343d49; border-radius: 4px; }"
                  "QToolButton:hover { border-color: #5c6b7d; }"
                  "QToolButton:checked { background: #2b4560; border-color: #507da5; }"
                  "QToolButton:focus { border-color: #9acbff; }");
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(10, 6, 10, 6);
    column->setSpacing(6);
    auto* settings = new QHBoxLayout;
    settings->setSpacing(6);
    column->addLayout(settings);
    auto* shapes = new QButtonGroup(this);
    const auto shape = [&](const QString& label, const char* name, const QString& tip) {
        auto* button = new QToolButton(this);
        button->setObjectName(QString::fromLatin1(name));
        button->setText(label);
        button->setToolTip(tip);
        button->setCheckable(true);
        button->setFocusPolicy(Qt::StrongFocus);
        shapes->addButton(button);
        settings->addWidget(button);
        return button;
    };
    trace_ = shape(QStringLiteral("Trace image"), "dynamo.image-trace.trace",
                   QStringLiteral("Follow the outline of the visible pixels and leave holes open"));
    hull_ = shape(QStringLiteral("Simple hull"), "dynamo.image-trace.hull",
                  QStringLiteral("Draw a simple outline around the visible pixels"));
    trace_->setChecked(true);
    settings->addSpacing(10);
    const auto setting = [&](const QString& label, const char* name, int minimum, int maximum, int value, const QString& tip) {
        auto* text = new QLabel(label, this);
        auto* slider = new QSlider(Qt::Horizontal, this);
        auto* number = new QSpinBox(this);
        slider->setRange(minimum, maximum);
        slider->setValue(value);
        slider->setMinimumWidth(60);
        slider->setMaximumWidth(150);
        // The number beside it holds the same value for the keyboard.
        slider->setFocusPolicy(Qt::NoFocus);
        number->setRange(minimum, maximum);
        number->setValue(value);
        number->setObjectName(QString::fromLatin1(name));
        number->setAccessibleName(label);
        text->setBuddy(number);
        for (QWidget* widget : {static_cast<QWidget*>(text), static_cast<QWidget*>(slider), static_cast<QWidget*>(number)})
            widget->setToolTip(tip);
        connect(slider, &QSlider::valueChanged, number, &QSpinBox::setValue);
        connect(number, &QSpinBox::valueChanged, slider, &QSlider::setValue);
        connect(number, &QSpinBox::valueChanged, this, [this] { preview(); });
        settings->addWidget(text);
        settings->addWidget(slider, 1);
        settings->addWidget(number);
        settings->addSpacing(8);
        return number;
    };
    threshold_ = setting(QStringLiteral("Alpha"), "dynamo.image-trace.alpha", 1, 255, 128,
                         QStringLiteral("Leave out pixels that are more transparent than this"));
    detail_ = setting(QStringLiteral("Detail"), "dynamo.image-trace.detail", 2, 64, 8,
                      QStringLiteral("More detail follows the shape more closely and adds points"));
    settings->addStretch(1);

    auto* result = new QHBoxLayout;
    result->setSpacing(8);
    column->addLayout(result);
    message_ = new QLabel(this);
    message_->setObjectName("dynamo.image-trace.message");
    message_->setTextFormat(Qt::PlainText);
    message_->setWordWrap(true);
    result->addWidget(message_, 1);
    apply_ = new QPushButton(QStringLiteral("Apply"), this);
    apply_->setObjectName("dynamo.image-trace.apply");
    cancel_ = new QPushButton(QStringLiteral("Cancel"), this);
    cancel_->setObjectName("dynamo.image-trace.cancel");
    result->addWidget(apply_, 0, Qt::AlignBottom);
    result->addWidget(cancel_, 0, Qt::AlignBottom);
    hide();

    connect(shapes, &QButtonGroup::buttonClicked, this, [this] { preview(); });
    connect(apply_, &QPushButton::clicked, this, [this] { apply(); });
    connect(cancel_, &QPushButton::clicked, this, [this] { cancel(); });
    timer_ = new QTimer(this);
    timer_->setInterval(100);
    connect(timer_, &QTimer::timeout, this, [this] { sync(); });
}

void ImageTraceBar::open(bool hull) {
    (hull ? hull_ : trace_)->setChecked(true);
    show();
    threshold_->setFocus(Qt::OtherFocusReason);
    timer_->start();
    preview();
}

void ImageTraceBar::cancel() {
    if (isHidden()) return;
    timer_->stop();
    viewport_.cancel_image_trace();
    const bool focused = isAncestorOf(window()->focusWidget());
    hide();
    if (focused && parentWidget()) parentWidget()->setFocus(Qt::OtherFocusReason);
}

void ImageTraceBar::cancel_later() { QTimer::singleShot(0, this, [this] { cancel(); }); }

ImageTraceBar::Context ImageTraceBar::context() const {
    return {viewport_.project_session(), viewport_.document().revision(), viewport_.selected_object(),
            viewport_.previewed_character()};
}

void ImageTraceBar::sync() {
    if (isHidden()) return;
    if (!viewport_.editing_setup() || viewport_.project_session() != std::get<0>(context_)) return cancel();
    if (context() != context_ || apply_->isEnabled() != viewport_.image_trace_ready()) preview();
}

void ImageTraceBar::say(const QString& text) {
    message_->setText(text);
    message_->setAccessibleName(text);
}

void ImageTraceBar::preview() {
    if (isHidden()) return;
    context_ = context();
    say(viewport_.stage_image_trace(hull_->isChecked(), threshold_->value(), detail_->value()));
    apply_->setEnabled(viewport_.image_trace_ready());
}

void ImageTraceBar::apply() {
    // Show the result of the current image and project before it is written.
    if (context() != context_ || !viewport_.image_trace_ready()) return sync();
    const auto points = viewport_.image_trace_points();
    if (const auto problem = viewport_.apply_image_trace(); !problem.isEmpty()) {
        apply_->setEnabled(false);
        return say(problem);
    }
    cancel();
    if (auto* window = qobject_cast<QMainWindow*>(this->window())) {
        // Frame statistics leave the notice in place until this time.
        window->statusBar()->setProperty("dynamo.noticeUntil", QDateTime::currentMSecsSinceEpoch() + 5000);
        window->statusBar()->showMessage(QStringLiteral("Mesh created with %1 points").arg(points), 5000);
    }
}

void ImageTraceBar::keyPressEvent(QKeyEvent* event) {
    // The number fields take Enter first to read their text, and then pass it on.
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !event->isAutoRepeat() && apply_->isEnabled())
        return apply();
    QWidget::keyPressEvent(event);
}

} // namespace foundation
