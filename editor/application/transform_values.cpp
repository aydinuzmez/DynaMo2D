#include "transform_values.hpp"

#include "property_rows.hpp"
#include "tool_strip.hpp"

#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QSignalBlocker>
#include <QToolButton>
#include <algorithm>
#include <utility>

namespace foundation {
namespace {
struct FieldInfo {
    const char* label;
    const char* name;
    double minimum, maximum, step;
};
// The ranges match the Inspector.
constexpr std::array<FieldInfo, transform_field_count> infos{{
    {"X", "Local X", -1e12, 1e12, 1}, {"Y", "Local Y", -1e12, 1e12, 1},
    {"Angle", "Rotation in degrees", -36000, 36000, 1},
    {"X", "Scale X", 0.000001, 1e6, 0.1}, {"Y", "Scale Y", -1e6, 1e6, 0.1},
    {"X", "Shear X", -1e6, 1e6, 0.1}}};

const FieldInfo& info(TransformField field) { return infos[static_cast<std::size_t>(field)]; }
} // namespace

/// Shows up to three decimals. Only typing or stepping counts as an edit, so a shortened value is never written back.
class TransformValues::Field final : public QDoubleSpinBox {
  public:
    explicit Field(QWidget* parent) : QDoubleSpinBox(parent) {
        setDecimals(6);
        setKeyboardTracking(false);
        setFixedWidth(fontMetrics().horizontalAdvance(QStringLiteral("-0000.000")) + 30);
        connect(lineEdit(), &QLineEdit::textEdited, this, [this] { touched_ = true; });
    }
    QString textFromValue(double value) const override {
        auto text = locale().toString(value, 'f', 3);
        const auto point = locale().decimalPoint();
        while (text.endsWith(QLatin1Char('0'))) text.chop(1);
        if (text.endsWith(point)) text.chop(point.size());
        return text == QLatin1String("-0") ? QStringLiteral("0") : text;
    }
    void stepBy(int steps) override {
        QDoubleSpinBox::stepBy(steps);
        touched_ = true;
    }
    bool take_edit() { return std::exchange(touched_, false); }

  private:
    bool touched_ = false;
};

TransformValues::TransformValues(QWidget* parent, bool keyable) : QWidget(parent) {
    setObjectName("dynamo.tool.transform-values");
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(4, 0, 0, 0);
    layout->setSpacing(4);
    for (std::size_t slot = 0; slot < inputs_.size(); ++slot) {
        auto* label = labels_[slot] = new QLabel(this);
        auto* input = inputs_[slot] = new Field(this);
        input->setObjectName(QStringLiteral("dynamo.tool.transform-value.%1").arg(slot));
        inspector::guard_wheel(*input);
        label->setBuddy(input);
        layout->addWidget(label);
        layout->addWidget(input);
        connect(input, &QDoubleSpinBox::editingFinished, this, [this, slot, input] {
            if (!input->take_edit() || slot >= fields_.size() || !input->isEnabled()) return;
            const auto field = fields_[slot];
            const auto value = input->value();
            if (edited_) edited_(field, value);
            // A refused edit publishes nothing new, so show the stored value again.
            refresh();
        });
    }
    key_ = new QToolButton(this);
    key_->setObjectName("dynamo.tool.transform-key");
    key_->setFixedWidth(26);
    keep_viewport_focus(*key_);
    connect(key_, &QToolButton::clicked, this, [this] { if (keyed_) keyed_(); });
    layout->addWidget(key_);
    key_->setVisible(keyable);
    // Every tool takes the same width, so changing tools does not move the others.
    for (QWidget* part : {static_cast<QWidget*>(labels_[1]), static_cast<QWidget*>(inputs_[1])}) {
        auto policy = part->sizePolicy();
        policy.setRetainSizeWhenHidden(true);
        part->setSizePolicy(policy);
    }
    int width = 0;
    for (const auto& item : infos)
        width = std::max(width, labels_[0]->fontMetrics().horizontalAdvance(QString::fromLatin1(item.label)));
    labels_[0]->setFixedWidth(width + 2);
    labels_[0]->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    labels_[1]->setFixedWidth(labels_[1]->fontMetrics().horizontalAdvance(QStringLiteral("Y")) + 2);
    show_tool("tool.translate");
}

void TransformValues::show_tool(const QString& action) {
    std::vector<TransformField> next;
    if (action == "tool.translate") next = {TransformField::x, TransformField::y};
    else if (action == "tool.rotate") next = {TransformField::rotation};
    else if (action == "tool.scale") next = {TransformField::scale_x, TransformField::scale_y};
    else if (action == "tool.shear") next = {TransformField::shear};
    if (next.empty()) return;
    tool_fields_ = std::move(next);
    show_fields();
}

void TransformValues::show_fields() {
    const auto next = state_.position_only ? std::vector{TransformField::x, TransformField::y} : tool_fields_;
    if (next == fields_) return;
    // Finish typing for the tool it was typed for.
    for (auto* input : inputs_)
        if (input->hasFocus()) input->clearFocus();
    fields_ = next;
    refresh();
}

void TransformValues::show_state(const TransformState& state) {
    if (state == state_) return;
    state_ = state;
    show_fields();
    refresh();
}

void TransformValues::refresh() {
    for (std::size_t slot = 0; slot < inputs_.size(); ++slot) {
        auto* input = inputs_[slot];
        const bool used = slot < fields_.size();
        labels_[slot]->setVisible(used);
        input->setVisible(used);
        if (!used) continue;
        const auto& item = info(fields_[slot]);
        const auto& value = state_.values[static_cast<std::size_t>(fields_[slot])];
        const QSignalBlocker block(input);
        labels_[slot]->setText(QString::fromLatin1(item.label));
        input->setRange(item.minimum, item.maximum);
        input->setSingleStep(item.step);
        const bool position = fields_[slot] == TransformField::x || fields_[slot] == TransformField::y;
        const auto name = position && state_.world ? QStringLiteral("World %1").arg(QLatin1String(item.label))
                                                   : QString::fromLatin1(item.name);
        input->setAccessibleName(name);
        input->setSpecialValueText(value.enabled ? QString{} : QStringLiteral("—"));
        input->setPrefix(value.enabled && value.mixed ? QStringLiteral("≠ ") : QString{});
        input->setValue(value.enabled ? value.value : item.minimum);
        input->setEnabled(value.enabled);
        const auto hint = value.mixed ? QStringLiteral("%1. Selected objects have different values").arg(name) : name;
        input->setToolTip(hint);
        input->setAccessibleDescription(value.mixed ? hint : QString{});
        input->take_edit();
    }
    bool enabled = true, all = true, any = false;
    for (const auto field : fields_) {
        const auto& value = state_.values[static_cast<std::size_t>(field)];
        enabled = enabled && value.enabled;
        all = all && value.keys == TransformValue::Keys::all;
        any = any || value.keys != TransformValue::Keys::none;
    }
    key_->setEnabled(enabled);
    key_->setText(all ? QStringLiteral("◆") : any ? QStringLiteral("◈") : QStringLiteral("◇"));
    key_->setAccessibleName("Key Transform Values");
    const auto status = all ? "All shown values have a key at the playhead"
        : any ? "Some shown values have a key at the playhead" : "Key the shown values at the playhead";
    key_->setToolTip(QString::fromLatin1(status));
    key_->setAccessibleDescription(QString::fromLatin1(status));
}

std::vector<QWidget*> TransformValues::focus_order() const {
    std::vector<QWidget*> result;
    for (std::size_t slot = 0; slot < fields_.size(); ++slot)
        if (inputs_[slot]->isEnabled()) result.push_back(inputs_[slot]);
    if (!key_->isHidden() && key_->isEnabled()) result.push_back(key_);
    return result;
}

} // namespace foundation
