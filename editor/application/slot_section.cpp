#include "slot_section.hpp"

#include "property_rows.hpp"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <limits>

namespace foundation::inspector {

namespace {
constexpr QSize picture_size{36, 36};
constexpr int pictures_per_line = 5;
} // namespace

SlotSection::SlotSection(Callbacks callbacks, QWidget* parent) : QWidget(parent), callbacks_(std::move(callbacks)) {
    setObjectName("dynamo.inspector.slots");
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(4);
    auto* body = new QWidget(this);
    toggle_ = section_toggle("Slots", *body, *this);
    column->addWidget(toggle_);
    column->addWidget(body);
    column_ = new QVBoxLayout(body);
    column_->setContentsMargins(12, 0, 0, 2);
    column_->setSpacing(8);
    loader_ = new QTimer(this);
    connect(loader_, &QTimer::timeout, this, [this] { load_next(); });
    hide();
}

void SlotSection::set(const QString& title, std::vector<SlotView> slots) {
    toggle_->setText(title);
    toggle_->setAccessibleName(title + " section");
    const bool same = std::ranges::equal(slots, slots_, [](const SlotView& a, const SlotView& b) {
        return a.id == b.id && a.name == b.name && a.note == b.note && a.pictures == b.pictures;
    });
    slots_ = std::move(slots);
    if (!same) build();
    show_values();
    setVisible(!slots_.empty());
}

QString SlotSection::state(std::size_t slot) const { return rows_.at(slot).state->text(); }
bool SlotSection::image_marked(std::size_t slot) const { return rows_.at(slot).name->text().endsWith(QStringLiteral("◆")); }

void SlotSection::build() {
    loader_->stop();
    pending_.clear();
    for (const auto& row : rows_) {
        // One of its buttons can still be handling the click.
        row.holder->hide();
        row.holder->deleteLater();
    }
    rows_.clear();
    QWidget* last = toggle_;
    const auto follow = [&last](QWidget* next) {
        QWidget::setTabOrder(last, next);
        last = next;
    };
    for (const auto& slot : slots_) {
        const auto id = slot.id;
        const auto spoken = slot.note.isEmpty() ? slot.name : slot.name + ", " + slot.note;
        auto& row = rows_.emplace_back();
        row.holder = new QWidget(column_->parentWidget());
        auto* lines = new QVBoxLayout(row.holder);
        lines->setContentsMargins(0, 0, 0, 0);
        lines->setSpacing(4);
        auto* line = new QHBoxLayout;
        row.name = new QPushButton(row.holder);
        row.name->setObjectName("dynamo.inspector.slots.name");
        row.name->setAccessibleName("Open slot " + spoken);
        row.name->setToolTip("Open all fields of " + spoken);
        row.name->setFlat(true);
        row.name->setStyleSheet("text-align: left; padding: 3px 4px;");
        row.name->setFocusPolicy(Qt::StrongFocus);
        // A long name must not widen the panel.
        row.name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        connect(row.name, &QPushButton::clicked, this, [this, id] { callbacks_.open(id); });
        line->addWidget(row.name, 1);
        row.order_label = new QLabel(row.holder);
        row.order_label->setStyleSheet("color: #9aa7b5;");
        line->addWidget(row.order_label);
        row.order = new PropertySpinBox(row.holder);
        row.order->setObjectName("dynamo.inspector.slots.order");
        row.order->setAccessibleName("Draw order of " + spoken);
        row.order->setToolTip("Draw order. A higher number is in front.");
        row.order->setProperty("dynamo.localInput", true);
        row.order->setKeyboardTracking(false);
        row.order->setDecimals(0);
        row.order->setRange(std::numeric_limits<int>::min(), std::numeric_limits<int>::max());
        row.order->setFixedWidth(64);
        row.order->setFocusPolicy(Qt::StrongFocus);
        guard_wheel(*row.order);
        const auto index = rows_.size() - 1;
        connect(row.order, &QDoubleSpinBox::editingFinished, this, [this, index, id] {
            // A removed row can still report that it lost focus.
            if (index >= slots_.size() || slots_[index].id != id || sender() != rows_[index].order) return;
            const auto value = static_cast<int>(rows_[index].order->value());
            if (value != slots_[index].order) callbacks_.set_order(id, value);
        });
        line->addWidget(row.order);
        lines->addLayout(line);
        follow(row.name);
        follow(row.order);

        auto* grid = new QGridLayout;
        grid->setContentsMargins(4, 0, 0, 0);
        grid->setSpacing(4);
        grid->setColumnStretch(pictures_per_line, 1);
        const auto add = [&](const QString& key, const QString& text, const QString& name, const QString& tip) {
            auto* button = new QToolButton(row.holder);
            button->setObjectName("dynamo.inspector.slots.image");
            button->setCheckable(true);
            button->setText(text);
            button->setAccessibleName(name);
            button->setToolTip(tip);
            button->setIconSize(picture_size);
            button->setFixedSize(picture_size + QSize(10, 10));
            button->setFocusPolicy(Qt::StrongFocus);
            button->setStyleSheet("QToolButton { padding: 0; font-size: 11px; background: #465263; border: 1px solid #343d49; border-radius: 4px; }"
                                  "QToolButton:hover { background: #56647a; }"
                                  "QToolButton:checked { background: #386290; border: 2px solid #9acbff; }"
                                  "QToolButton:focus { border-color: #e1e7ef; }");
            connect(button, &QToolButton::clicked, this, [this, id, key] {
                callbacks_.show_image(id, key);
                // A refused change shows the old image again.
                show_values();
            });
            const auto at = static_cast<int>(row.images.size());
            grid->addWidget(button, at / pictures_per_line, at % pictures_per_line);
            row.images.push_back(button);
            follow(button);
            return button;
        };
        for (const auto& picture : slot.pictures) {
            auto* button = add(picture.key, picture.key, "Show " + picture.key + " in " + spoken,
                               picture.skin.isEmpty() ? picture.key : picture.key + "\nSkin: " + picture.skin);
            if (picture.asset) pending_.push_back({button, picture.asset});
        }
        // One image is the part itself. Several are choices, and none is one of them.
        if (slot.pictures.size() > 1) add({}, "None", "Show no image in " + spoken, "Show no image");
        lines->addLayout(grid);

        row.state = new QLabel(row.holder);
        row.state->setObjectName("dynamo.inspector.slots.state");
        row.state->setTextFormat(Qt::PlainText);
        row.state->setWordWrap(true);
        row.state->setContentsMargins(4, 0, 0, 0);
        row.state->setStyleSheet("color: #9aa7b5;");
        lines->addWidget(row.state);
        column_->addWidget(row.holder);
    }
    if (!pending_.empty()) loader_->start(0);
}

void SlotSection::show_values() {
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const auto& slot = slots_[i];
        const auto& row = rows_[i];
        for (std::size_t image = 0; image < row.images.size(); ++image)
            row.images[image]->setChecked(slot.shown == (image < slot.pictures.size() ? slot.pictures[image].key : QString{}));
        const QSignalBlocker blocked(row.order);
        if (static_cast<int>(row.order->value()) != slot.order) row.order->setValue(slot.order);
        // The marks stay in the line, so a new key does not move the buttons below.
        auto name = slot.note.isEmpty() ? slot.name : slot.name + "  " + slot.note;
        // A name may contain an ampersand, which would otherwise mark a mnemonic.
        name.replace("&", "&&");
        row.name->setText(slot.image_keyed ? name + QStringLiteral("  ◆") : name);
        row.order_label->setText(slot.order_keyed ? QStringLiteral("Order ◆") : QStringLiteral("Order"));
        row.order->setAccessibleDescription(slot.order_keyed ? QStringLiteral("Keyed on this frame") : QString{});
        for (auto* image : row.images)
            image->setAccessibleDescription(slot.image_keyed && image->isChecked() ? QStringLiteral("Keyed on this frame") : QString{});
        row.state->setText(slot.state);
        row.state->setVisible(!slot.state.isEmpty());
    }
}

/// Images load one at a time, so a bone with many of them does not hold up the editor.
void SlotSection::load_next() {
    if (pending_.empty()) return loader_->stop();
    const auto next = pending_.front();
    pending_.erase(pending_.begin());
    const auto ratio = devicePixelRatioF();
    const auto image = callbacks_.load(next.asset, picture_size * ratio);
    if (image.isNull()) {
        next.button->setToolTip(next.button->toolTip() + "\nThis image cannot be read.");
        return;
    }
    auto picture = QPixmap::fromImage(image);
    picture.setDevicePixelRatio(ratio);
    next.button->setIcon(QIcon(picture));
}

} // namespace foundation::inspector
