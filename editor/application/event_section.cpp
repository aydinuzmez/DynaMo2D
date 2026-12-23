#include "event_section.hpp"

#include "property_rows.hpp"

#include <QComboBox>
#include <QFormLayout>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>
#include <array>

namespace foundation::inspector {

EventSection::EventSection(Callbacks callbacks) : callbacks_(std::move(callbacks)) {
    setObjectName("dynamo.inspector.event");
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(4);
    body_ = new QWidget(this);
    toggle_ = section_toggle("Event", *body_, *this);
    column->addWidget(toggle_);
    column->addWidget(body_);
    form_ = new QFormLayout(body_);

    const auto list = [this](const char* object, const char* name) {
        auto* box = new QComboBox(body_);
        box->setObjectName(QString::fromLatin1(object));
        box->setAccessibleName(QString::fromLatin1(name));
        box->setFocusPolicy(Qt::StrongFocus);
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        guard_wheel(*box);
        return box;
    };
    const auto text = [this](const char* object, const char* name) {
        auto* field = new TextField(body_);
        field->setObjectName(QString::fromLatin1(object));
        field->setAccessibleName(QString::fromLatin1(name));
        field->revert = [this] { show_view(); };
        return field;
    };
    choice_ = list("animation.event.choice", "Event of the clip");
    form_->addRow("Event", choice_);
    connect(choice_, &QComboBox::activated, this, [this](int index) {
        if (view_ && index >= 0) callbacks_.choose(view_->events[static_cast<std::size_t>(index)].first);
    });
    name_ = text("animation.event.name", "Event name");
    form_->addRow("Name", name_);
    connect(name_, &QLineEdit::editingFinished, this, [this] { commit_text(*name_, callbacks_.set_name); });
    frame_ = text("animation.event.frame", "Event frame");
    form_->addRow("Frame", frame_);
    connect(frame_, &QLineEdit::editingFinished, this, [this] { commit_text(*frame_, callbacks_.set_frame); });
    type_ = list("animation.event.type", "Event value type");
    type_->addItems({"None", "Boolean", "Number", "Text"});
    type_->setToolTip("The value that the game receives with the event");
    form_->addRow("Value type", type_);
    connect(type_, &QComboBox::activated, this, [this](int index) {
        if (!view_ || index < 0 || static_cast<std::size_t>(index) == view_->payload.index()) return;
        // A number and its text keep their content when the type changes.
        EventView::Payload payload;
        const auto* number = std::get_if<double>(&view_->payload);
        const auto* old = std::get_if<std::string>(&view_->payload);
        if (index == 1) payload = false;
        if (index == 2) payload = old ? parse_number(QString::fromStdString(*old)).value_or(0.0) : 0.0;
        if (index == 3) payload = number ? QString::number(*number, 'g', 17).toStdString() : std::string{};
        show_problem(callbacks_.set_payload(std::move(payload)));
    });
    value_ = text("animation.event.value", "Event value");
    form_->addRow("Value", value_);
    connect(value_, &QLineEdit::editingFinished, this, [this] {
        commit_text(*value_, [this](const QString& typed) { return write_value(typed); });
    });
    flag_ = list("animation.event.flag", "Event value");
    flag_->addItems({"False", "True"});
    form_->addRow("Value", flag_);
    connect(flag_, &QComboBox::activated, this, [this](int index) {
        if (view_ && std::holds_alternative<bool>(view_->payload)) show_problem(callbacks_.set_payload(index == 1));
    });
    remove_ = new QToolButton(body_);
    remove_->setObjectName("animation.event.remove");
    remove_->setText("Delete event");
    remove_->setAccessibleName("Delete event");
    remove_->setFocusPolicy(Qt::StrongFocus);
    form_->addRow(remove_);
    connect(remove_, &QToolButton::clicked, this, [this] { callbacks_.remove(); });

    problem_ = new QLabel(this);
    problem_->setObjectName("animation.event.problem");
    problem_->setTextFormat(Qt::PlainText);
    problem_->setWordWrap(true);
    problem_->setStyleSheet("color: #ffb4a8;");
    problem_->hide();
    column->addWidget(problem_);
    hide();
}

void EventSection::set(std::optional<EventView> view) {
    if (view == view_) return;
    view_ = std::move(view);
    if (view_) show_view();
    setVisible(view_.has_value());
}

void EventSection::show_view() {
    if (!view_) return;
    show_problem({});
    {
        const QSignalBlocker blocked(choice_);
        choice_->clear();
        for (const auto& [id, label] : view_->events) {
            choice_->addItem(label);
            if (id == view_->id) choice_->setCurrentIndex(choice_->count() - 1);
        }
    }
    form_->setRowVisible(choice_, view_->events.size() > 1);
    // setText also clears the modified flag, so only typed text is ever written.
    name_->setText(view_->name);
    frame_->setText(view_->frame);
    type_->setCurrentIndex(static_cast<int>(view_->payload.index()));
    const auto* number = std::get_if<double>(&view_->payload);
    const auto* text = std::get_if<std::string>(&view_->payload);
    const auto* flag = std::get_if<bool>(&view_->payload);
    value_->setText(number ? QString::number(*number, 'g', 10) : text ? QString::fromStdString(*text) : QString{});
    flag_->setCurrentIndex(flag && *flag ? 1 : 0);
    form_->setRowVisible(value_, number || text);
    form_->setRowVisible(flag_, flag != nullptr);
}

void EventSection::reveal() {
    if (!view_) return;
    toggle_->setChecked(true);
    // The section lies at the top of its panel.
    for (auto* parent = parentWidget(); parent; parent = parent->parentWidget())
        if (auto* scroll = qobject_cast<QScrollArea*>(parent)) {
            scroll->verticalScrollBar()->setValue(0);
            break;
        }
    name_->setFocus(Qt::OtherFocusReason);
    name_->selectAll();
}

QString EventSection::problem() const { return problem_->text(); }

void EventSection::show_problem(const QString& text) {
    problem_->setText(text);
    problem_->setVisible(!text.isEmpty());
}

void EventSection::commit_text(TextField& field, const std::function<QString(const QString&)>& write) {
    if (!view_ || !field.isModified()) return;
    // Writing refreshes this section, so the problem is shown last.
    const auto problem = write(field.text());
    if (problem.isEmpty()) show_view();
    else show_problem(problem);
}

QString EventSection::write_value(const QString& text) {
    if (std::holds_alternative<std::string>(view_->payload)) return callbacks_.set_payload(text.toStdString());
    const auto number = parse_number(text);
    return number ? callbacks_.set_payload(*number) : QStringLiteral("Enter a number.");
}

bool EventSection::focusNextPrevChild(bool next) {
    // Some platform tab policies skip lists and buttons, so the section keeps its own order.
    std::vector<QWidget*> order;
    for (QWidget* field : std::array<QWidget*, 7>{choice_, name_, frame_, type_, value_, flag_, remove_})
        if (field->isVisible() && field->isEnabled()) order.push_back(field);
    for (std::size_t i = 0; i < order.size(); ++i) {
        if (!order[i]->hasFocus()) continue;
        if (next ? i + 1 == order.size() : i == 0) break;
        order[next ? i + 1 : i - 1]->setFocus(next ? Qt::TabFocusReason : Qt::BacktabFocusReason);
        return true;
    }
    return QWidget::focusNextPrevChild(next);
}

} // namespace foundation::inspector
