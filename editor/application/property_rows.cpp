#include "property_rows.hpp"
#include "tool_strip.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace foundation::inspector {
namespace {

/// Scrolling the panel must not change a value under the pointer.
class WheelGuard final : public QObject {
  public:
    using QObject::QObject;
    bool eventFilter(QObject* target, QEvent* event) override {
        if (event->type() == QEvent::Wheel && !static_cast<QWidget*>(target)->hasFocus()) {
            event->ignore();
            return true;
        }
        return QObject::eventFilter(target, event);
    }
};

constexpr int slider_steps = 1000;

/// Commits a value once per drag. Escape cancels the drag.
class FractionSlider final : public QSlider {
  public:
    explicit FractionSlider() : QSlider(Qt::Horizontal) {
        setRange(0, slider_steps);
        setTracking(false);
        setMinimumWidth(40);
        setFocusPolicy(Qt::StrongFocus);
        // Arrow keys move the slider instead of running editor shortcuts.
        setProperty("dynamo.localInput", true);
    }

  protected:
    void keyPressEvent(QKeyEvent* event) override {
        if (event->key() == Qt::Key_Escape && isSliderDown()) {
            setSliderPosition(value());
            setSliderDown(false);
            event->accept();
            return;
        }
        QSlider::keyPressEvent(event);
    }
};

QIcon swatch(const QColor& color) {
    QPixmap image(16, 16);
    image.fill(Qt::white);
    QPainter painter(&image);
    // The checks show through a translucent color.
    painter.fillRect(0, 0, 8, 8, Qt::lightGray);
    painter.fillRect(8, 8, 8, 8, Qt::lightGray);
    painter.fillRect(image.rect(), color);
    return QIcon(image);
}

const Property& find_property(const QString& id) {
    const auto& rows = properties();
    const auto found = std::ranges::find(rows, id, &Property::id);
    Q_ASSERT(found != rows.end());
    return *found;
}

} // namespace

QString PropertySpinBox::textFromValue(double value) const {
    auto text = QDoubleSpinBox::textFromValue(value);
    const auto point = text.lastIndexOf(locale().decimalPoint());
    if (point < 0) return text;
    const auto zero = locale().zeroDigit();
    while (text.size() > point + 1 && text.endsWith(zero)) text.chop(1);
    if (text.size() == point + 1) text.chop(1);
    if (text == locale().negativeSign() + zero) return zero;
    return text;
}

QToolButton* section_toggle(const QString& title, QWidget& body, QWidget& parent) {
    auto* toggle = new QToolButton(&parent);
    toggle->setText(title);
    toggle->setAccessibleName(title + " section");
    toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toggle->setCheckable(true);
    toggle->setChecked(true);
    toggle->setArrowType(Qt::DownArrow);
    toggle->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    // macOS skips tab-only buttons unless full keyboard navigation is on.
    toggle->setFocusPolicy(Qt::StrongFocus);
    QObject::connect(toggle, &QToolButton::toggled, &body, [toggle, &body](bool open) {
        toggle->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
        body.setVisible(open);
    });
    return toggle;
}

void guard_wheel(QWidget& editor) {
    editor.installEventFilter(new WheelGuard(&editor));
}

void ScrubLabel::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || !start) return;
    setFocusPolicy(Qt::ClickFocus);
    setFocus(Qt::MouseFocusReason);
    if (!start()) return;
    origin_ = event->globalPosition().x();
    active_ = true;
    setProperty("dynamo.localInput", true);
    event->accept();
}
void ScrubLabel::mouseMoveEvent(QMouseEvent* event) {
    if (active_) move(event->globalPosition().x() - origin_);
}
void ScrubLabel::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) end(true);
}
void ScrubLabel::keyPressEvent(QKeyEvent* event) {
    if (active_ && event->key() == Qt::Key_Escape) {
        end(false);
        event->accept();
    } else QLabel::keyPressEvent(event);
}
void ScrubLabel::focusOutEvent(QFocusEvent* event) {
    end(false);
    QLabel::focusOutEvent(event);
}
bool ScrubLabel::event(QEvent* event) {
    if (event->type() == QEvent::UngrabMouse || event->type() == QEvent::Hide) end(false);
    if (active_ && event->type() == QEvent::ShortcutOverride &&
        static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        event->accept();
        return true;
    }
    return QLabel::event(event);
}
void ScrubLabel::end(bool commit) {
    if (!std::exchange(active_, false)) return;
    setProperty("dynamo.localInput", false);
    finish(commit);
}

PropertyRows::PropertyRows(QString name, std::span<const SectionSpec> sections, Callbacks callbacks, QWidget* parent)
    : QWidget(parent), callbacks_(std::move(callbacks)) {
    setObjectName("dynamo.inspector." + name);
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(4);
    for (const auto& spec : sections) {
        Section section;
        section.body = new QWidget(this);
        section.toggle = section_toggle(QString::fromUtf8(spec.title), *section.body, *this);
        section.toggle->setObjectName(objectName() + "." + QString::fromUtf8(spec.title).toLower() + ".toggle");
        section.form = new QFormLayout(section.body);
        section.form->setContentsMargins(12, 0, 0, 2);
        section.form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
        section.toggle->setChecked(spec.open);
        column->addWidget(section.toggle);
        column->addWidget(section.body);
        sections_.push_back(section);
        for (const auto& row : spec.rows) {
            auto& added = rows_.emplace_back();
            added.field = &find_property(QString::fromLatin1(row.field));
            added.section = sections_.size() - 1;
            added.title = QString::fromUtf8(row.label);
            if (row.slider) added.slider = new FractionSlider;
        }
    }
    problem_ = new QLabel(this);
    problem_->setObjectName(objectName() + ".problem");
    problem_->setTextFormat(Qt::PlainText);
    problem_->setWordWrap(true);
    problem_->hide();
    column->addWidget(problem_);
    // Rows keep their addresses from here on, so signal handlers may refer to them.
    for (auto& row : rows_) build(row);
    QWidget* last = nullptr;
    const auto follow = [&last](QWidget* next) {
        if (last) setTabOrder(last, next);
        last = next;
    };
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const auto& row = rows_[i];
        if (i == 0 || rows_[i - 1].section != row.section) follow(sections_[row.section].toggle);
        if (row.slider) follow(row.slider);
        follow(row.editor);
        follow(row.reset);
    }
}

void PropertyRows::build(Row& row) {
    const auto initial = row.field->default_value ? row.field->default_value() : std::nullopt;
    if (row.field->dynamic_options || !row.field->choices.isEmpty()) {
        auto* choice = new QComboBox;
        // Long names must not widen the panel.
        choice->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        choice->setMinimumContentsLength(8);
        connect(choice, &QComboBox::activated, this, [this, &row](int index) {
            if (index >= 0 && static_cast<std::size_t>(index) < row.values.size())
                commit(row, row.values[static_cast<std::size_t>(index)]);
        });
        row.editor = choice;
    } else if (initial && std::holds_alternative<bool>(*initial)) {
        auto* check = new QCheckBox;
        connect(check, &QCheckBox::clicked, this, [this, &row](bool checked) { commit(row, checked); });
        row.editor = check;
    } else if (initial && std::holds_alternative<QColor>(*initial)) {
        auto* color = new QPushButton;
        connect(color, &QPushButton::clicked, this, [this, &row] { callbacks_.pick_color(*row.field); });
        row.editor = color;
    } else if (initial && std::holds_alternative<QString>(*initial)) {
        auto* line = new QLineEdit;
        connect(line, &QLineEdit::editingFinished, this, [this, &row, line] {
            if (line->isModified()) commit(row, line->text());
        });
        row.editor = line;
    } else {
        auto* number = new PropertySpinBox;
        const bool whole = initial && std::holds_alternative<int>(*initial);
        number->setKeyboardTracking(false);
        // Digits and signs are text here, not editor shortcuts.
        number->setProperty("dynamo.localInput", true);
        number->setDecimals(whole ? 0 : row.field->decimals);
        number->setRange(row.field->minimum, row.field->maximum);
        number->setSuffix(row.field->unit);
        // A wide range must not widen the panel. Long values scroll inside the field.
        number->setMinimumWidth(56);
        if (row.field->maximum <= 1) number->setSingleStep(0.05);
        connect(number, &QDoubleSpinBox::editingFinished, this, [this, &row, number, whole] {
            if (!number->modified() && number->value() == row.displayed) return;
            if (whole) commit(row, static_cast<int>(number->value()));
            else commit(row, number->value());
        });
        row.editor = number;
    }
    const auto name = "dynamo.property." + row.field->id;
    row.editor->setObjectName(name);
    row.editor->setAccessibleName(row.title);
    row.editor->setFocusPolicy(Qt::StrongFocus);
    guard_wheel(*row.editor);

    row.reset = new QToolButton;
    row.reset->setText(QStringLiteral("↺"));
    row.reset->setAutoRaise(true);
    keep_viewport_focus(*row.reset);
    row.reset->setObjectName(name + ".reset");
    auto policy = row.reset->sizePolicy();
    policy.setRetainSizeWhenHidden(true);
    row.reset->setSizePolicy(policy);
    connect(row.reset, &QToolButton::clicked, this, [this, &row] {
        if (!row.state || !row.state->writable) return;
        // The button hides after the reset. Keep keyboard focus on the row.
        if (row.reset->hasFocus()) row.editor->setFocus(Qt::OtherFocusReason);
        callbacks_.reset(*row.field);
    });

    row.holder = new QWidget(sections_[row.section].body);
    auto* line = new QHBoxLayout(row.holder);
    line->setContentsMargins(0, 0, 0, 0);
    line->setSpacing(2);
    if (row.slider) {
        row.slider->setObjectName(name + ".slider");
        row.slider->setAccessibleName(row.title + " slider");
        guard_wheel(*row.slider);
        connect(row.slider, &QSlider::valueChanged, this, [this, &row](int value) {
            commit(row, static_cast<double>(value) / slider_steps);
        });
        line->addWidget(row.slider, 1);
    }
    line->addWidget(row.editor, 1);
    line->addWidget(row.reset);
    row.label = new ScrubLabel(row.title, sections_[row.section].body);
    row.label->setObjectName(name + ".label");
    if (auto* number = dynamic_cast<PropertySpinBox*>(row.editor)) {
        row.label->start = [this, &row] {
            return row.state && row.state->writable && callbacks_.scrub_start(*row.field);
        };
        row.label->move = [this, number](double distance) {
            const auto value = callbacks_.scrub_move(distance);
            if (!value) return;
            const QSignalBlocker blocked(number);
            number->setPrefix({});
            number->setValue(*value);
        };
        row.label->finish = [this](bool apply) {
            callbacks_.scrub_finish(apply);
            refresh();
        };
        row.label->setToolTip("Drag to preview. Release to apply or press Escape to cancel.");
    }
    sections_[row.section].form->addRow(row.label, row.holder);
}

void PropertyRows::show(Row& row) {
    const auto& state = *row.state;
    const QSignalBlocker blocked(row.editor);
    row.editor->setEnabled(state.writable);
    row.reset->setVisible(state.writable && state.resettable);
    const auto reset = (state.overridden ? "Use the master value for " : "Reset ") + row.title;
    row.reset->setAccessibleName(reset);
    row.reset->setToolTip(reset);
    row.label->setText(state.overridden ? row.title + QStringLiteral(" · override")
                       : state.keys == 0 ? row.title
                                         : row.title + (state.keys == state.objects ? QStringLiteral(" ◆")
                                                                                    : QStringLiteral(" ◇")));
    const auto detail = state.overridden ? QStringLiteral("Replaces the master value for this character")
        : state.keys == 0 ? QString{}
        : QStringLiteral("%1 of %2 selected objects have a key at the playhead").arg(state.keys).arg(state.objects);
    row.editor->setAccessibleDescription(state.mixed ? QStringLiteral("Mixed values. ") + detail : detail);
    row.editor->setToolTip(detail);
    if (auto* choice = qobject_cast<QComboBox*>(row.editor)) {
        row.values.clear();
        choice->clear();
        const auto add = [&](const QString& text, const Value& value) {
            choice->addItem(text);
            row.values.push_back(value);
        };
        if (row.field->dynamic_options)
            for (const auto& [text, value] : state.options) add(text, value);
        else
            for (qsizetype i = 0; i < row.field->choices.size(); ++i)
                add(row.field->choices[i], static_cast<int>(i));
        const auto current = std::ranges::find(row.values, state.value);
        choice->setPlaceholderText(state.mixed ? QStringLiteral("Mixed values") : QString{});
        choice->setCurrentIndex(state.mixed || current == row.values.end()
                                    ? -1 : static_cast<int>(current - row.values.begin()));
        if (!state.mixed) choice->setToolTip(choice->currentText());
    } else if (auto* check = qobject_cast<QCheckBox*>(row.editor)) {
        check->setTristate(state.mixed);
        check->setCheckState(state.mixed ? Qt::PartiallyChecked
                                         : std::get<bool>(state.value) ? Qt::Checked : Qt::Unchecked);
    } else if (auto* color = qobject_cast<QPushButton*>(row.editor)) {
        const auto value = std::get<QColor>(state.value);
        color->setIcon(state.mixed ? QIcon{} : swatch(value));
        color->setText(state.mixed ? QStringLiteral("Mixed colors…") : value.name(QColor::HexArgb));
    } else if (auto* line = qobject_cast<QLineEdit*>(row.editor)) {
        line->setPlaceholderText(state.mixed ? QStringLiteral("Mixed values") : QString{});
        line->setText(state.mixed ? QString{} : std::get<QString>(state.value));
        line->setModified(false);
    } else if (auto* number = dynamic_cast<PropertySpinBox*>(row.editor)) {
        const auto* whole = std::get_if<int>(&state.value);
        number->setPrefix(state.mixed ? QStringLiteral("Mixed · ") : QString{});
        number->setValue(whole ? *whole : std::get<double>(state.value));
        row.displayed = number->value();
        number->clear_modified();
        if (row.slider) {
            const QSignalBlocker slider_blocked(row.slider);
            // A refresh during a drag ends it at the current value.
            row.slider->setSliderDown(false);
            row.slider->setValue(static_cast<int>(std::lround(number->value() * slider_steps)));
            row.slider->setEnabled(state.writable && !state.mixed);
        }
    }
}

bool PropertyRows::refresh() {
    for (auto& section : sections_) section.shown = false;
    for (auto& row : rows_) {
        row.state = callbacks_.state(*row.field);
        sections_[row.section].form->setRowVisible(row.holder, row.state.has_value());
        if (!row.state) continue;
        sections_[row.section].shown = true;
        show(row);
    }
    bool any = false;
    for (auto& section : sections_) {
        section.toggle->setVisible(section.shown);
        section.body->setVisible(section.shown && section.toggle->isChecked());
        any |= section.shown;
    }
    setVisible(any);
    return any;
}

void PropertyRows::commit(const Row& row, const Value& value) {
    if (!row.state || !row.state->writable) return;
    callbacks_.commit(*row.field, value);
}

const PropertyRows::Row* PropertyRows::find(const QString& field) const {
    const auto found = std::ranges::find(rows_, field, [](const Row& row) { return row.field->id; });
    return found == rows_.end() ? nullptr : &*found;
}

bool PropertyRows::reveal(const QString& field) {
    const auto* row = find(field);
    if (!row || !row->state) return false;
    sections_[row->section].toggle->setChecked(true);
    row->editor->setFocus(Qt::ShortcutFocusReason);
    return true;
}

void PropertyRows::set_problem(const QString& text) {
    problem_->setText(text);
    problem_->setVisible(!text.isEmpty());
}

QString PropertyRows::problem() const { return problem_->text(); }

QWidget* PropertyRows::editor(const QString& field) const {
    const auto* row = find(field);
    return row && row->state ? row->editor : nullptr;
}
QSlider* PropertyRows::slider(const QString& field) const {
    const auto* row = find(field);
    return row && row->state ? row->slider : nullptr;
}
QToolButton* PropertyRows::toggle(const QString& section) const {
    const auto found = std::ranges::find(sections_, section, [](const Section& entry) { return entry.toggle->text(); });
    return found == sections_.end() ? nullptr : found->toggle;
}
QLabel* PropertyRows::label(const QString& field) const {
    const auto* row = find(field);
    return row && row->state ? row->label : nullptr;
}
QAbstractButton* PropertyRows::reset_button(const QString& field) const {
    const auto* row = find(field);
    return row && row->state && !row->reset->isHidden() ? row->reset : nullptr;
}
std::vector<QWidget*> PropertyRows::focus_order() const {
    std::vector<QWidget*> order;
    const Section* section = nullptr;
    for (const auto& row : rows_) {
        if (!sections_[row.section].shown) continue;
        if (section != &sections_[row.section]) {
            section = &sections_[row.section];
            order.push_back(section->toggle);
        }
        if (!row.state || !section->toggle->isChecked()) continue;
        if (row.slider && row.slider->isEnabled()) order.push_back(row.slider);
        if (row.editor->isEnabled()) order.push_back(row.editor);
        if (!row.reset->isHidden()) order.push_back(row.reset);
    }
    return order;
}

std::optional<double> parse_number(QString text) {
    bool valid = false;
    const auto value = text.trimmed().replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&valid);
    return valid && std::isfinite(value) ? std::optional(value) : std::nullopt;
}

void TextField::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape && isModified()) {
        revert();
        event->accept();
        return;
    }
    QLineEdit::keyPressEvent(event);
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) event->accept();
}

} // namespace foundation::inspector
