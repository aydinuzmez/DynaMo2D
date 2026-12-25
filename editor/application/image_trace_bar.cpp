#include "image_trace_bar.hpp"

#include <algorithm>
#include <utility>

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
#include <QVBoxLayout>

namespace foundation {

ImageTraceBar::ImageTraceBar(QWidget* parent, Viewport& viewport) : QWidget(parent), viewport_(viewport) {
    setObjectName("dynamo.image-trace");
    setAccessibleName(QStringLiteral("Create mesh from image"));
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet("#dynamo\\.image-trace { background: #1c2027; border-top: 1px solid #343d49; }"
                  "#dynamo\\.image-trace\\.title { font-weight: 600; }");
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(10, 6, 10, 6);
    column->setSpacing(6);
    auto* settings = new QHBoxLayout;
    settings->setSpacing(6);
    column->addLayout(settings);
    title_ = new QLabel(this);
    title_->setObjectName("dynamo.image-trace.title");
    settings->addWidget(title_);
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
    for (auto* child : findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
        if (child != title_) alpha_.push_back(child);
    detail_ = setting(QStringLiteral("Detail"), "dynamo.image-trace.detail", 2, 64, 8,
                      QStringLiteral("More detail follows the shape more closely and adds points"));
    for (auto* child : findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
        if (child != title_ && !std::ranges::contains(alpha_, child)) details_.push_back(child);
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

    connect(apply_, &QPushButton::clicked, this, [this] { apply(); });
    connect(cancel_, &QPushButton::clicked, this, [this] { cancel(); });
    timer_ = new QTimer(this);
    timer_->setInterval(100);
    connect(timer_, &QTimer::timeout, this, [this] { sync(); });
    viewport_.on_outline_changed([this](bool now) {
        if (isHidden() || shape_ != Viewport::MeshShape::draw) return;
        if (now) apply();
        else sync();
    });
}

void ImageTraceBar::open(Viewport::MeshShape shape) {
    using Shape = Viewport::MeshShape;
    if (viewport_.drawn_outline_points()) {
        // Many clicks are in a drawing, so another command does not replace it.
        const bool waited = isHidden() || !viewport_.drawing_outline();
        if (!waited || shape != Shape::draw)
            if (auto* window = qobject_cast<QMainWindow*>(this->window()))
                window->statusBar()->showMessage(QStringLiteral("Apply or cancel the drawing first"), 5000);
        viewport_.resume_outline();
        shape = Shape::draw;
    } else {
        viewport_.drop_outline();
    }
    shape_ = shape;
    const bool draw = shape == Shape::draw;
    const bool fill = shape == Shape::fill, reset = shape == Shape::reset;
    title_->setText(fill ? QStringLiteral("Fill") : reset ? QStringLiteral("Reset") : draw ? QStringLiteral("Draw")
        : shape == Shape::hull ? QStringLiteral("Hull") : QStringLiteral("Trace"));
    setAccessibleName(fill ? QStringLiteral("Fill mesh with points") : reset ? QStringLiteral("Reset mesh to four corners")
        : draw ? QStringLiteral("Draw mesh outline")
        : shape == Shape::retrace ? QStringLiteral("Trace mesh outline again") : QStringLiteral("Create mesh from image"));
    for (auto* widget : alpha_) widget->setVisible(!fill && !reset && !draw);
    for (auto* widget : details_) widget->setVisible(!reset && !draw);
    show();
    timer_->start();
    // Two lines at once, so that the bar keeps its height while points are added.
    message_->setMinimumHeight(draw ? 2 * message_->fontMetrics().lineSpacing() : 0);
    preview();
    if (draw) {
        // The bar takes room from the viewport, which has its new size after the layout.
        QTimer::singleShot(0, this, [this] {
            if (!isHidden() && shape_ == Viewport::MeshShape::draw) viewport_.frame_outline();
        });
        // The keys of a drawing belong to the viewport.
        return viewport_.requestActivate();
    }
    // Enter applies a reset at once, and Escape works in the bar also when there is nothing to apply.
    (fill ? static_cast<QWidget*>(detail_) : !reset ? static_cast<QWidget*>(threshold_)
        : apply_->isEnabled() ? static_cast<QWidget*>(apply_) : static_cast<QWidget*>(cancel_))->setFocus(Qt::OtherFocusReason);
}

void ImageTraceBar::cancel() {
    if (isHidden()) return;
    viewport_.drop_outline();
    conceal();
}

void ImageTraceBar::conceal() {
    timer_->stop();
    viewport_.cancel_image_trace();
    const bool focused = isAncestorOf(window()->focusWidget());
    hide();
    if (focused && parentWidget()) parentWidget()->setFocus(Qt::OtherFocusReason);
}

void ImageTraceBar::set_aside() {
    if (isHidden()) return;
    if (!viewport_.keeps_outline()) return cancel();
    conceal();
    viewport_.show_whole_picture();
    // The bar comes back with the object of the drawing.
    timer_->start();
}

void ImageTraceBar::resume() {
    if (isHidden() && viewport_.drawn_outline_points()) open(Viewport::MeshShape::draw);
}

bool ImageTraceBar::waiting() const {
    return shape_ == Viewport::MeshShape::draw && viewport_.keeps_outline() && !viewport_.drawing_outline();
}

void ImageTraceBar::escape_later() {
    // One key arrives as two events, and the drag is over before the second one.
    if (std::exchange(escaping_, true)) return;
    const bool dragging = viewport_.dragging_outline();
    QTimer::singleShot(0, this, [this, dragging] {
        escaping_ = false;
        if (!dragging && !viewport_.step_outline(false)) cancel();
    });
}

ImageTraceBar::Context ImageTraceBar::context() const {
    return {viewport_.project_session(), viewport_.document().revision(), viewport_.selected_object(),
            viewport_.previewed_character()};
}

void ImageTraceBar::sync() {
    if (isHidden()) {
        if (!viewport_.keeps_outline()) timer_->stop();
        else if (viewport_.drawing_outline()) resume();
        return;
    }
    if (shape_ == Viewport::MeshShape::draw && viewport_.keeps_outline() && !viewport_.has_outline_drawing()) return set_aside();
    if (!viewport_.editing_setup() || viewport_.project_session() != std::get<0>(context_)) return cancel();
    if (shape_ == Viewport::MeshShape::draw && !viewport_.has_outline_drawing()) return cancel();
    if (shape_ == Viewport::MeshShape::draw) {
        if (context() != context_ || viewport_.outline_version() != version_) preview();
        return;
    }
    if (context() != context_ || apply_->isEnabled() != viewport_.image_trace_ready()) preview();
}

void ImageTraceBar::say(const QString& text) {
    message_->setText(text);
    message_->setAccessibleName(text);
}

void ImageTraceBar::preview() {
    if (isHidden()) return;
    context_ = context();
    version_ = viewport_.outline_version();
    say(viewport_.stage_image_trace(shape_, threshold_->value(), detail_->value()));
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
    const auto written = viewport_.document().revision();
    if (shape_ == Viewport::MeshShape::draw) viewport_.start_mesh_points();
    if (auto* window = qobject_cast<QMainWindow*>(this->window())) {
        // Frame statistics leave the notice in place until this time.
        window->statusBar()->setProperty("dynamo.noticeUntil", QDateTime::currentMSecsSinceEpoch() + 5000);
        window->statusBar()->showMessage(
            (shape_ == Viewport::MeshShape::fill ? QStringLiteral("%1 points added")
             : shape_ == Viewport::MeshShape::retrace || shape_ == Viewport::MeshShape::reset || shape_ == Viewport::MeshShape::draw
                 ? QStringLiteral("The mesh has %1 points now") : QStringLiteral("Mesh created with %1 points")).arg(points), 5000);
        end_notice(written);
    }
}

void ImageTraceBar::end_notice(Revision written) {
    auto* watch = new QTimer(this);
    watch->setInterval(100);
    connect(watch, &QTimer::timeout, this, [this, watch, written, left = 50]() mutable {
        if (viewport_.document().revision() == written && --left > 0) return;
        if (auto* window = qobject_cast<QMainWindow*>(this->window()); window && left > 0) {
            window->statusBar()->setProperty("dynamo.noticeUntil", 0);
            window->statusBar()->clearMessage();
        }
        watch->deleteLater();
        watch->stop();
    });
    watch->start();
}

void ImageTraceBar::keyPressEvent(QKeyEvent* event) {
    // The number fields take Enter first to read their text, and then pass it on.
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !event->isAutoRepeat()) {
        if (shape_ == Viewport::MeshShape::draw && viewport_.close_outline()) return;
        if (apply_->isEnabled()) return apply();
    }
    QWidget::keyPressEvent(event);
}

} // namespace foundation
