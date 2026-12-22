#include "response_editor.hpp"
#include "foundation/skeleton.hpp"

#include <QFormLayout>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace foundation::inspector {

class ResponseGraph final : public QWidget {
  public:
    explicit ResponseGraph() {
        setMinimumSize(160, 110);
        setObjectName("dynamo.inspector.response.graph");
        setAccessibleName("Response curve");
    }

    void show_response(DriveDefinition response, double input) {
        response_ = std::move(response);
        input_ = input;
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto area = QRectF(rect()).adjusted(12, 12, -12, -12);
        painter.fillRect(rect(), palette().base());
        painter.setPen(palette().mid().color());
        painter.drawRect(area);
        if (response_.response.empty()) return;
        const auto& keys = response_.response;
        const auto [low, high] = std::ranges::minmax(keys, {}, &ResponseKey::output);
        const auto normalized = [](double value, double min, double max) {
            if (min == max) return 0.5;
            const auto span = max - min;
            return std::isfinite(span) ? (value - min) / span :
                (value * 0.5 - min * 0.5) / (max * 0.5 - min * 0.5);
        };
        const auto point = [&](double x, double y) {
            return QPointF{area.left() + area.width() * x,
                area.bottom() - area.height() * normalized(y, low.output, high.output)};
        };
        const auto x_at = [&](double input) { return normalized(input, keys.front().input, keys.back().input); };
        painter.setPen(QPen(palette().highlight().color(), 2));
        QPainterPath path;
        path.moveTo(point(0, keys.front().output));
        if (response_.interpolation == ResponseInterpolation::stepped) {
            for (std::size_t i = 1; i < keys.size(); ++i) {
                path.lineTo(point(x_at(keys[i].input), keys[i - 1].output));
                path.lineTo(point(x_at(keys[i].input), keys[i].output));
            }
        } else {
            for (int sample = 1; sample <= 128; ++sample) {
                const double x = sample / 128.0;
                const auto y = sample_drive_response(response_, std::lerp(keys.front().input, keys.back().input, x));
                if (!std::isfinite(y)) return;
                path.lineTo(point(x, y));
            }
        }
        painter.drawPath(path);
        for (const auto& key : keys) painter.drawEllipse(point(x_at(key.input), key.output), 3, 3);
        painter.setBrush(palette().highlight());
        const auto probe = std::clamp(input_, keys.front().input, keys.back().input);
        const auto y = sample_drive_response(response_, probe);
        if (std::isfinite(y)) painter.drawEllipse(point(x_at(probe), y), 5, 5);
    }

  private:
    DriveDefinition response_;
    double input_{};
};

ResponseEditor::ResponseEditor(Commit commit, std::function<void(const QString&)> refuse, QWidget* parent)
    : QWidget(parent), commit_(std::move(commit)), refuse_(std::move(refuse)) {
    setObjectName("dynamo.inspector.response");
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(4);
    subject_ = new QLabel(this);
    subject_->setObjectName("dynamo.inspector.response.subject");
    subject_->setTextFormat(Qt::PlainText);
    subject_->setWordWrap(true);
    column->addWidget(subject_);
    keys_ = new OrderedList("dynamo.inspector.response.keys",
        {.title = "Response", .add = "Add key", .item = "key",
         .hint = "Each key maps an input of the control to an output. Keys sort by input.", .minimum = 1,
         .ordered = false, .create = [this] {
             const auto after = current();
             auto keys = insert_response_key(drive_, after);
             if (keys.size() == drive_.response.size()) {
                 refuse_("There is no room for another key here.");
                 return;
             }
             commit_(std::move(keys));
         }},
        [this](std::vector<Value> order) {
            std::vector<ResponseKey> keys;
            for (const auto& entry : order) keys.push_back(drive_.response.at(static_cast<std::size_t>(std::get<int>(entry))));
            commit_(std::move(keys));
        }, this);
    column->addWidget(keys_);
    keys_->show();
    auto* body = new QWidget;
    auto* form = new QFormLayout(body);
    form->setContentsMargins(0, 0, 0, 0);
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    keys_->append(*body);
    const auto number = [&](const QString& label, const QString& name) {
        auto* field = new PropertySpinBox;
        field->setObjectName("dynamo.inspector.response." + name);
        field->setKeyboardTracking(false);
        field->setProperty("dynamo.localInput", true);
        field->setDecimals(10);
        field->setRange(-1e12, 1e12);
        field->setMinimumWidth(56);
        field->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        field->setFocusPolicy(Qt::StrongFocus);
        guard_wheel(*field);
        form->addRow(label, field);
        return field;
    };
    static constexpr std::array names{"Input", "Output"};
    for (std::size_t i = 0; i < fields_.size(); ++i) {
        const auto name = QString::fromLatin1(names[i]);
        fields_[i] = number(name, name.toLower());
        fields_[i]->setAccessibleName("Response key " + name.toLower());
        connect(fields_[i], &QDoubleSpinBox::editingFinished, this, [this, i] {
            if (fields_[i]->value() == displayed_[i]) return;
            displayed_[i] = fields_[i]->value();
            edit(i, displayed_[i]);
        });
    }
    graph_ = new ResponseGraph;
    form->addRow(graph_);
    probe_ = number("Test input", "probe");
    probe_->setAccessibleName("Test input");
    probe_->setToolTip("Shows the output for this input. The project does not change.");
    result_ = new QLabel;
    result_->setObjectName("dynamo.inspector.response.result");
    result_->setWordWrap(true);
    form->addRow(result_);
    connect(probe_, &QDoubleSpinBox::valueChanged, this, [this] { show_result(); });
    connect(&keys_->list(), &QListWidget::currentRowChanged, this, [this] { show_key(); });
    QWidget* last = &keys_->remove();
    for (QWidget* next : {fields_[0], fields_[1], probe_}) {
        setTabOrder(last, next);
        last = next;
    }
}

QString ResponseEditor::result() const { return result_->text(); }

std::size_t ResponseEditor::current() const { return static_cast<std::size_t>(std::max(0, keys_->list().currentRow())); }

void ResponseEditor::set(const DriveDefinition& drive, const QString& subject, bool restart) {
    drive_ = drive;
    subject_->setText(subject);
    std::vector<OrderedList::Entry> entries;
    for (const auto& key : drive_.response)
        entries.emplace_back(QStringLiteral("%1 → %2").arg(key.input, 0, 'g', 6).arg(key.output, 0, 'g', 6),
                             static_cast<int>(entries.size()));
    keys_->set({}, std::move(entries));
    if (restart) {
        const QSignalBlocker list(keys_->list()), probe(probe_);
        keys_->list().setCurrentRow(0);
        keys_->refresh_buttons();
        probe_->setValue(drive_.response.empty() ? 0 : drive_.response.front().input);
        probe_->clear_modified();
    }
    show_key();
    show_result();
}

void ResponseEditor::show_key() {
    const auto row = current();
    if (row >= drive_.response.size()) return;
    const auto& key = drive_.response[row];
    const std::array values{key.input, key.output};
    for (std::size_t i = 0; i < fields_.size(); ++i) {
        const QSignalBlocker blocked(fields_[i]);
        fields_[i]->setValue(values[i]);
        displayed_[i] = fields_[i]->value();
        fields_[i]->clear_modified();
    }
}

void ResponseEditor::show_result() {
    const auto value = sample_drive_response(drive_, probe_->value()) * drive_.scale + drive_.offset;
    result_->setText(!std::isfinite(value) ? QStringLiteral("The output is outside the finite range.")
        : (drive_.enabled ? QStringLiteral("Output: %1") : QStringLiteral("Output while off: %1")).arg(value, 0, 'g', 12));
    graph_->show_response(drive_, probe_->value());
}

void ResponseEditor::edit(std::size_t field, double value) {
    const auto row = current();
    if (row >= drive_.response.size()) return;
    auto keys = drive_.response;
    (field == 0 ? keys[row].input : keys[row].output) = value;
    const auto taken = std::ranges::count(keys, keys[row].input, &ResponseKey::input) > 1;
    if (taken) {
        show_key();
        refuse_("Another key already uses this input.");
        return;
    }
    const auto edited = keys[row];
    std::ranges::sort(keys, {}, &ResponseKey::input);
    commit_(std::move(keys));
    // The key may have moved past another one.
    if (const auto found = std::ranges::find(drive_.response, edited); found != drive_.response.end())
        keys_->list().setCurrentRow(static_cast<int>(found - drive_.response.begin()));
}

std::vector<ResponseKey> insert_response_key(const DriveDefinition& drive, std::size_t after) {
    auto keys = drive.response;
    if (after >= keys.size()) return keys;
    ResponseKey added = keys[after];
    if (after + 1 < keys.size()) added.input = std::midpoint(keys[after].input, keys[after + 1].input);
    else added.input += after > 0 ? keys[after].input - keys[after - 1].input : 1;
    if (!std::isfinite(added.input) || added.input <= keys[after].input ||
        (after + 1 < keys.size() && added.input >= keys[after + 1].input)) return keys;
    added.output = sample_drive_response(drive, added.input);
    if (!std::isfinite(added.output)) return keys;
    keys.insert(keys.begin() + static_cast<std::ptrdiff_t>(after) + 1, added);
    return keys;
}

} // namespace foundation::inspector
