#include "key_section.hpp"

#include "property_rows.hpp"

#include <QComboBox>
#include <QFormLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>

namespace foundation::inspector {
namespace {

/// Escape drops the typed text.
class KeyField final : public QLineEdit {
  public:
    using QLineEdit::QLineEdit;
    std::function<void()> revert;

  protected:
    void keyPressEvent(QKeyEvent* event) override {
        if (event->key() == Qt::Key_Escape && isModified()) {
            revert();
            event->accept();
            return;
        }
        QLineEdit::keyPressEvent(event);
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) event->accept();
    }
};

} // namespace

KeySection::KeySection(Callbacks callbacks) : callbacks_(std::move(callbacks)) {
    setObjectName("dynamo.inspector.key");
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(4);
    body_ = new QWidget(this);
    toggle_ = section_toggle("Key", *body_, *this);
    column->addWidget(toggle_);
    column->addWidget(body_);
    form_ = new QFormLayout(body_);
    context_ = new QLabel(body_);
    context_->setObjectName("animation.key.context");
    context_->setTextFormat(Qt::PlainText);
    context_->setWordWrap(true);
    form_->addRow(context_);

    const auto text_field = [this](const char* object, const char* name) {
        auto* field = new KeyField(body_);
        field->setObjectName(QString::fromLatin1(object));
        field->setAccessibleName(QString::fromLatin1(name));
        field->revert = [this] { show_view(); };
        return field;
    };
    frame_ = text_field("animation.key.frame", "Key frame");
    value_ = text_field("animation.key.value", "Key value");
    form_->addRow("Frame", frame_);
    value_label_ = new QLabel(body_);
    value_label_->setBuddy(value_);
    form_->addRow(value_label_, value_);
    connect(frame_, &QLineEdit::editingFinished, this, [this] { commit_text(*frame_, callbacks_.set_frame); });
    connect(value_, &QLineEdit::editingFinished, this, [this] { commit_text(*value_, callbacks_.set_value); });

    interpolation_ = new QComboBox(body_);
    interpolation_->setObjectName("animation.interpolation.mode");
    interpolation_->setAccessibleName("Interpolation");
    interpolation_->setPlaceholderText("Mixed");
    interpolation_->setFocusPolicy(Qt::StrongFocus);
    guard_wheel(*interpolation_);
    form_->addRow("Interpolation", interpolation_);
    connect(interpolation_, &QComboBox::activated, this, [this](int index) {
        if (view_ && index >= 0) show_problem(callbacks_.set_interpolation(static_cast<Interpolation>(index)));
    });

    hint_ = new QLabel(body_);
    hint_->setTextFormat(Qt::PlainText);
    hint_->setWordWrap(true);
    form_->addRow(hint_);
    constexpr std::array labels{"First time", "First value", "Second time", "Second value"};
    for (std::size_t i = 0; i < handles_.size(); ++i) {
        auto* field = new PropertySpinBox(body_);
        handles_[i] = field;
        field->setObjectName(QStringLiteral("animation.interpolation.handle.%1").arg(i));
        field->setAccessibleName(QString::fromLatin1(labels[i]));
        field->setAccessibleDescription(i % 2 ? "Fraction of the value change, from -16 to 16"
                                              : "Fraction of elapsed time, from 0 to 1");
        field->setToolTip(field->accessibleDescription());
        field->setKeyboardTracking(false);
        field->setDecimals(6);
        field->setSingleStep(0.05);
        field->setRange(i % 2 ? -16.0 : 0.0, i % 2 ? 16.0 : 1.0);
        field->setMinimumWidth(56);
        guard_wheel(*field);
        form_->addRow(QString::fromLatin1(labels[i]), field);
        connect(field, &QDoubleSpinBox::editingFinished, this, [this, i] { commit_handle(i); });
    }
    problem_ = new QLabel(this);
    problem_->setObjectName("animation.key.problem");
    problem_->setTextFormat(Qt::PlainText);
    problem_->setWordWrap(true);
    problem_->setStyleSheet("color: #ffb4a8;");
    problem_->hide();
    column->addWidget(problem_);
    hide();
}

void KeySection::set(std::optional<KeyView> view) {
    if (view == view_) return;
    view_ = std::move(view);
    if (view_) show_view();
    setVisible(view_.has_value());
}

void KeySection::show_view() {
    if (!view_) return;
    show_problem({});
    const auto title = view_->keys.size() == 1 ? QStringLiteral("Key") : QStringLiteral("Keys (%1)").arg(view_->keys.size());
    toggle_->setText(title);
    toggle_->setAccessibleName(title + " section");
    context_->setText(view_->context);
    form_->setRowVisible(frame_, view_->frame.has_value());
    form_->setRowVisible(value_, view_->value.has_value());
    // setText also clears the modified flag, so only typed text is ever written.
    frame_->setText(view_->frame.value_or(QString{}));
    value_->setText(view_->value.value_or(QString{}));
    value_->setEnabled(view_->value_editable);
    value_label_->setText(view_->degrees ? "Value (degrees)" : "Value");
    {
        const QSignalBlocker blocked(interpolation_);
        interpolation_->clear();
        interpolation_->addItem("Stepped");
        if (!view_->stepped_only) interpolation_->addItems({"Linear", "Bézier"});
        const int index = view_->interpolation ? static_cast<int>(*view_->interpolation) : -1;
        interpolation_->setCurrentIndex(index < interpolation_->count() ? index : -1);
    }
    const bool bezier = view_->interpolation == Interpolation::bezier && !view_->stepped_only;
    hint_->setText(view_->handles_differ
        ? QStringLiteral("The handles differ. The first key is shown, and a change applies to every selected key.")
        : QStringLiteral("Handles are fractions of the way to the next key. A value can overshoot."));
    form_->setRowVisible(hint_, bezier);
    for (std::size_t i = 0; i < handles_.size(); ++i) {
        const QSignalBlocker blocked(handles_[i]);
        handles_[i]->setValue(view_->handles[i]);
        shown_handles_[i] = handles_[i]->value();
        form_->setRowVisible(handles_[i], bezier);
    }
}

void KeySection::reveal() {
    if (!view_) return;
    toggle_->setChecked(true);
    // The section is the first one in its panel.
    for (auto* parent = parentWidget(); parent; parent = parent->parentWidget())
        if (auto* scroll = qobject_cast<QScrollArea*>(parent)) {
            scroll->verticalScrollBar()->setValue(0);
            break;
        }
    if (view_->value && view_->value_editable) {
        value_->setFocus(Qt::OtherFocusReason);
        value_->selectAll();
    } else if (view_->frame) {
        frame_->setFocus(Qt::OtherFocusReason);
        frame_->selectAll();
    } else {
        interpolation_->setFocus(Qt::OtherFocusReason);
    }
}

QString KeySection::problem() const { return problem_->text(); }

void KeySection::show_problem(const QString& text) {
    problem_->setText(text);
    problem_->setVisible(!text.isEmpty());
}

void KeySection::commit_text(QLineEdit& field, const std::function<QString(const QString&)>& write) {
    if (!view_ || !field.isModified()) return;
    // Writing refreshes this section, so the problem is shown last.
    const auto problem = write(field.text());
    if (problem.isEmpty()) show_view();
    else show_problem(problem);
}

void KeySection::commit_handle(std::size_t index) {
    const auto value = handles_[index]->value();
    if (!view_ || value == shown_handles_[index]) return;
    const auto problem = callbacks_.set_handle(index, value);
    if (problem.isEmpty()) return show_view();
    show_view();
    show_problem(problem);
}

bool KeySection::focusNextPrevChild(bool next) {
    // Some platform tab policies skip a list that is not editable.
    const bool from_value = next && (value_->hasFocus() || (frame_->hasFocus() && !value_->isEnabled()));
    if (interpolation_->isVisible() && (from_value || (!next && handles_.front()->hasFocus()))) {
        interpolation_->setFocus(next ? Qt::TabFocusReason : Qt::BacktabFocusReason);
        return true;
    }
    return QWidget::focusNextPrevChild(next);
}

} // namespace foundation::inspector
