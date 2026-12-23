#include "ordered_list.hpp"
#include "property_rows.hpp"

#include <QHBoxLayout>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

namespace foundation::inspector {

OrderedList::OrderedList(const QString& name, Options options, Commit commit, QWidget* parent)
    : QWidget(parent), options_(std::move(options)), commit_(std::move(commit)) {
    setObjectName(name);
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(4);
    auto* body = body_ = new QWidget(this);
    toggle_ = section_toggle(options_.title, *body, *this);
    column->addWidget(toggle_);
    column->addWidget(body);
    auto* rows = new QVBoxLayout(body);
    rows->setContentsMargins(12, 0, 0, 2);
    list_ = new QListWidget(body);
    list_->setObjectName(name + ".list");
    list_->setAccessibleName(options_.ordered ? options_.title + " in order" : options_.title);
    list_->setToolTip(options_.hint);
    // Arrow keys choose an entry instead of running editor shortcuts.
    list_->setProperty("dynamo.localInput", true);
    // Long names must not widen the panel.
    list_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    rows->addWidget(list_);
    auto* buttons = new QHBoxLayout;
    rows->addLayout(buttons);
    add_ = new QPushButton(options_.add, body);
    add_->setObjectName(name + ".add");
    add_->setFocusPolicy(Qt::StrongFocus);
    auto* menu = options_.create ? nullptr : new QMenu(add_);
    if (!menu) connect(add_, &QPushButton::clicked, this, [this] {
        next_row_ = list_->currentRow() + 1;
        options_.create();
        next_row_.reset();
    });
    else connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        menu->clear();
        for (const auto& [text, value] : choices_) {
            if (options_.unique && std::ranges::contains(items_, value, &Entry::second)) continue;
            menu->addAction(QString(text).replace("&", "&&"), this, [this, value] {
                auto next = values();
                next.push_back(value);
                const auto row = static_cast<int>(next.size()) - 1;
                submit(std::move(next), row);
            });
        }
    });
    if (menu) add_->setMenu(menu);
    buttons->addWidget(add_, 1);
    const auto button = [&](const QString& text, const QString& label, const char* suffix) {
        auto* added = new QToolButton(body);
        added->setText(text);
        added->setAccessibleName(label);
        added->setToolTip(label);
        added->setObjectName(objectName() + "." + QString::fromLatin1(suffix));
        added->setFocusPolicy(Qt::StrongFocus);
        buttons->addWidget(added);
        return added;
    };
    up_ = button(QStringLiteral("↑"), "Move " + options_.item + " up", "up");
    down_ = button(QStringLiteral("↓"), "Move " + options_.item + " down", "down");
    remove_ = button(QStringLiteral("−"), "Remove " + options_.item, "remove");
    up_->setVisible(options_.ordered);
    down_->setVisible(options_.ordered);
    add_->setVisible(!options_.arrange_only);
    remove_->setVisible(!options_.arrange_only);
    if (options_.arrange_only) {
        buttons->insertStretch(0, 1);
        list_->setDragDropMode(QAbstractItemView::InternalMove);
        list_->setSelectionMode(QAbstractItemView::ExtendedSelection);
        connect(list_, &QListWidget::itemSelectionChanged, this, [this] { update_buttons(); });
        // The list finishes its own move first.
        connect(list_->model(), &QAbstractItemModel::rowsMoved, this,
                [this] { QTimer::singleShot(0, this, [this] { take_dragged_order(); }); });
    }
    connect(up_, &QToolButton::clicked, this, [this] { move(-1); });
    connect(down_, &QToolButton::clicked, this, [this] { move(1); });
    connect(remove_, &QToolButton::clicked, this, [this] {
        const auto row = list_->currentRow();
        if (row < 0 || items_.size() <= options_.minimum) return;
        auto next = values();
        next.erase(next.begin() + row);
        const auto current = std::min(row, static_cast<int>(next.size()) - 1);
        submit(std::move(next), current);
    });
    connect(list_, &QListWidget::currentRowChanged, this, [this] { update_buttons(); });
    QWidget* last = toggle_;
    for (QWidget* next : std::initializer_list<QWidget*>{list_, add_, up_, down_, remove_}) {
        setTabOrder(last, next);
        last = next;
    }
    hide();
}

void OrderedList::set(std::vector<Entry> choices, std::vector<Entry> items) {
    if (choices == choices_ && items == items_) return;
    const auto row = list_->currentRow();
    // Undo or another selection may replace the list. Keep the row only while it shows the same entry.
    const bool same = row >= 0 && static_cast<std::size_t>(row) < std::min(items.size(), items_.size()) &&
        items[static_cast<std::size_t>(row)].second == items_[static_cast<std::size_t>(row)].second;
    const auto chosen = options_.arrange_only ? chosen_entries() : std::vector<Value>{};
    choices_ = std::move(choices);
    items_ = std::move(items);
    {
        const QSignalBlocker blocked(list_);
        show_items();
        const auto wanted = next_row_ ? *next_row_ : same ? row : 0;
        list_->setCurrentRow(std::clamp(wanted, -1, list_->count() - 1));
    }
    if (!chosen.empty()) select(chosen);
    if (items_.empty() && list_->hasFocus()) add_->setFocus(Qt::OtherFocusReason);
    list_->setHidden(items_.empty());
    // Show short lists whole. Longer ones scroll.
    const auto shown = std::clamp(list_->count(), 2, options_.arrange_only ? 12 : 6);
    list_->setFixedHeight(shown * std::max(list_->sizeHintForRow(0), 18) + 2 * list_->frameWidth());
    add_->setEnabled(items_.size() < options_.maximum &&
        (options_.create || std::ranges::any_of(choices_, [this](const Entry& choice) {
            return !options_.unique || !std::ranges::contains(items_, choice.second, &Entry::second);
        })));
    update_buttons();
}

void OrderedList::show_items() {
    list_->clear();
    for (std::size_t i = 0; i < items_.size(); ++i) {
        const auto& text = items_[i].first;
        const bool numbered = options_.ordered && !options_.arrange_only;
        auto* item = new QListWidgetItem(numbered ? QStringLiteral("%1. %2").arg(i + 1).arg(text) : text, list_);
        item->setData(Qt::UserRole, static_cast<int>(i));
        // A narrow panel cuts long names.
        if (!numbered) item->setToolTip(text);
        if (options_.arrange_only) item->setFlags(item->flags() & ~Qt::ItemIsDropEnabled);
    }
}

std::vector<bool> OrderedList::chosen_rows() const {
    std::vector<bool> rows(static_cast<std::size_t>(list_->count()));
    bool any = false;
    for (int row = 0; row < list_->count(); ++row)
        if (list_->item(row)->isSelected()) rows[static_cast<std::size_t>(row)] = any = true;
    if (!any && list_->currentRow() >= 0) rows[static_cast<std::size_t>(list_->currentRow())] = true;
    return rows;
}

std::vector<Value> OrderedList::chosen_entries() const {
    std::vector<Value> entries;
    const auto add = [&](const QListWidgetItem* item) {
        const auto index = static_cast<std::size_t>(item->data(Qt::UserRole).toInt());
        if (index < items_.size() && !std::ranges::contains(entries, items_[index].second)) entries.push_back(items_[index].second);
    };
    if (const auto* current = list_->currentItem()) add(current);
    for (int row = 0; row < list_->count(); ++row)
        if (list_->item(row)->isSelected()) add(list_->item(row));
    return entries;
}

void OrderedList::select(const std::vector<Value>& entries) {
    {
        const QSignalBlocker blocked(list_);
        // Qt keeps an earlier selection when the current item changes from code.
        list_->clearSelection();
        QListWidgetItem* first = nullptr;
        for (const auto& entry : entries) {
            const auto found = std::ranges::find(items_, entry, &Entry::second);
            if (found == items_.end()) continue;
            auto* item = list_->item(static_cast<int>(found - items_.begin()));
            if (!first) list_->setCurrentItem(first = item);
            item->setSelected(true);
        }
    }
    update_buttons();
}

void OrderedList::take_dragged_order() {
    std::vector<Value> order;
    bool changed = false;
    for (int row = 0; row < list_->count(); ++row) {
        const auto from = list_->item(row)->data(Qt::UserRole).toInt();
        if (from < 0 || static_cast<std::size_t>(from) >= items_.size()) return;
        changed |= from != row;
        order.push_back(items_[static_cast<std::size_t>(from)].second);
    }
    if (!changed || order.size() != items_.size()) return;
    const auto row = list_->currentRow();
    const auto chosen = chosen_entries();
    {
        // A refused order must not stay on screen.
        const QSignalBlocker blocked(list_);
        show_items();
    }
    select(chosen);
    submit(std::move(order), row);
}

void OrderedList::reveal() {
    toggle_->setChecked(true);
    (items_.empty() && !options_.arrange_only ? static_cast<QWidget*>(add_) : list_)->setFocus(Qt::ShortcutFocusReason);
}

void OrderedList::append(QWidget& widget) {
    body_->layout()->addWidget(&widget);
}

void OrderedList::set_minimum(std::size_t minimum) {
    options_.minimum = minimum;
    update_buttons();
}

std::vector<Value> OrderedList::values() const {
    std::vector<Value> result;
    for (const auto& item : items_) result.push_back(item.second);
    return result;
}

void OrderedList::move(int distance) {
    if (options_.arrange_only) {
        // Selected entries move together and stop at the end of the list.
        auto order = values();
        auto chosen = chosen_rows();
        const auto count = order.size();
        for (std::size_t step = 1; step < count; ++step) {
            const auto from = distance < 0 ? step : count - 1 - step;
            const auto to = distance < 0 ? from - 1 : from + 1;
            if (!chosen[from] || chosen[to]) continue;
            std::swap(order[from], order[to]);
            chosen[to] = true;
            chosen[from] = false;
        }
        if (order != values()) submit(std::move(order), list_->currentRow());
        return;
    }
    const auto row = list_->currentRow(), next = row + distance;
    if (row < 0 || next < 0 || next >= list_->count()) return;
    auto order = values();
    std::swap(order[static_cast<std::size_t>(row)], order[static_cast<std::size_t>(next)]);
    submit(std::move(order), next);
}

void OrderedList::submit(std::vector<Value> values, int row) {
    next_row_ = row;
    commit_(std::move(values));
    next_row_.reset();
}

void OrderedList::update_buttons() {
    const auto row = list_->currentRow();
    const auto chosen = options_.arrange_only ? chosen_rows() : std::vector<bool>{};
    bool up = row > 0, down = row >= 0 && row + 1 < list_->count();
    if (options_.arrange_only) {
        up = down = false;
        for (std::size_t i = 1; i < chosen.size(); ++i) {
            up |= chosen[i] && !chosen[i - 1];
            down |= chosen[i - 1] && !chosen[i];
        }
    }
    const std::pair<QToolButton*, bool> states[]{
        {up_, up && (!options_.movable || options_.movable(row, -1))},
        {down_, down && (!options_.movable || options_.movable(row, 1))},
        {remove_, row >= 0 && items_.size() > options_.minimum && (!options_.removable || options_.removable(row))}};
    for (const auto& [button, enabled] : states) {
        // Keyboard focus stays in this section when its button turns off.
        if (!enabled && button->hasFocus())
            (items_.empty() ? static_cast<QWidget*>(add_) : list_)->setFocus(Qt::OtherFocusReason);
        button->setEnabled(enabled);
    }
}

} // namespace foundation::inspector
