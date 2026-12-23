#include "inline_prompt.hpp"

#include "property_rows.hpp"

#include <QComboBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>

namespace foundation {

InlinePrompt::InlinePrompt(QWidget* parent) : QWidget(parent) {
    setObjectName("dynamo.timeline.prompt");
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet("#dynamo\\.timeline\\.prompt { background: #1c2027; border-top: 1px solid #343d49; }");
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(8, 4, 8, 4);
    row->setSpacing(6);
    label_ = new QLabel(this);
    label_->setTextFormat(Qt::PlainText);
    label_->setStyleSheet("font-weight: 600;");
    row->addWidget(label_);
    choice_ = new QComboBox(this);
    choice_->setObjectName("dynamo.timeline.prompt.choice");
    choice_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    choice_->setMinimumContentsLength(14);
    row->addWidget(choice_);
    text_ = new inspector::TextField(this);
    text_->setObjectName("dynamo.timeline.prompt.text");
    text_->setMaximumWidth(200);
    text_->revert = [this] { close_prompt(); };
    row->addWidget(text_, 1);
    apply_ = new QPushButton(this);
    apply_->setObjectName("dynamo.timeline.prompt.apply");
    row->addWidget(apply_);
    auto* cancel = new QPushButton(QStringLiteral("Cancel"), this);
    cancel->setObjectName("dynamo.timeline.prompt.cancel");
    row->addWidget(cancel);
    note_ = new QLabel(this);
    note_->setObjectName("dynamo.timeline.prompt.note");
    note_->setTextFormat(Qt::PlainText);
    // A long note must not widen the panel.
    note_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    row->addWidget(note_, 2);
    hide();
    connect(text_, &QLineEdit::returnPressed, this, [this] { commit(); });
    connect(apply_, &QPushButton::clicked, this, [this] { commit(); });
    connect(cancel, &QPushButton::clicked, this, [this] { close_prompt(); });
}

void InlinePrompt::open(Request request) {
    request_ = std::move(request);
    ++number_;
    setAccessibleName(request_.label);
    label_->setText(request_.label);
    choice_->clear();
    choice_->addItems(request_.choices);
    choice_->setVisible(!request_.choices.empty());
    choice_->setAccessibleName(request_.label);
    text_->setText(request_.text);
    text_->setAccessibleName(request_.label);
    text_->setAccessibleDescription(request_.note);
    apply_->setText(request_.apply);
    note_->setStyleSheet("color: #9aa6b5;");
    note_->setText(request_.note);
    note_->setToolTip(request_.note);
    show();
    text_->setFocus(Qt::OtherFocusReason);
    text_->selectAll();
}

void InlinePrompt::close_prompt() {
    if (isHidden()) return;
    const auto* focus = window()->focusWidget();
    const bool focused = focus && isAncestorOf(focus);
    hide();
    request_ = {};
    if (focused && closed) closed();
}

void InlinePrompt::commit() {
    if (isHidden() || !request_.commit) return;
    const auto number = number_;
    // The request can be replaced while it runs.
    const auto action = request_.commit;
    const auto problem = action(text_->text(), choice_->currentIndex());
    if (number != number_) return;
    if (problem.isEmpty()) return close_prompt();
    note_->setStyleSheet("color: #ffb4a8;");
    note_->setText(problem);
    note_->setToolTip(problem);
    text_->setFocus(Qt::OtherFocusReason);
}

bool InlinePrompt::event(QEvent* event) {
    // Escape belongs to this line, not to a shortcut.
    if (event->type() == QEvent::ShortcutOverride && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        event->accept();
        return true;
    }
    return QWidget::event(event);
}

void InlinePrompt::keyPressEvent(QKeyEvent* event) {
    if (event->key() != Qt::Key_Escape) return QWidget::keyPressEvent(event);
    event->accept();
    close_prompt();
}

} // namespace foundation
