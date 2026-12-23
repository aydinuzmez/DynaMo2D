#include "property_picker.hpp"

#include <QApplication>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>

namespace foundation {

PropertyPicker::PropertyPicker(QWidget* parent, Callbacks callbacks) : QWidget(parent), callbacks_(std::move(callbacks)) {
    setObjectName("dynamo.timeline.property_picker");
    setAccessibleName("Add Property");
    setAutoFillBackground(true);
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(6, 6, 6, 6);
    column->setSpacing(4);
    auto* top = new QHBoxLayout;
    column->addLayout(top);
    search_ = new QLineEdit(this);
    search_->setObjectName("dynamo.timeline.property_search");
    search_->setPlaceholderText("Find a property");
    search_->setAccessibleName("Find an animation property");
    top->addWidget(search_, 1);
    auto* close = new QToolButton(this);
    close->setText(QStringLiteral("×"));
    close->setAutoRaise(true);
    close->setAccessibleName("Close the property list");
    close->setToolTip("Close");
    top->addWidget(close);
    hint_ = new QLabel(this);
    hint_->setTextFormat(Qt::PlainText);
    hint_->setWordWrap(true);
    column->addWidget(hint_);
    list_ = new QTreeWidget(this);
    list_->setObjectName("dynamo.timeline.property_choices");
    list_->setAccessibleName("Animation properties");
    list_->setHeaderHidden(true);
    list_->setColumnCount(2);
    list_->header()->setStretchLastSection(false);
    list_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    list_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    list_->setRootIsDecorated(false);
    list_->setUniformRowHeights(true);
    column->addWidget(list_, 1);
    hide();

    connect(search_, &QLineEdit::textChanged, this, [this] { filter(); });
    connect(list_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) {
        choose(list_->indexOfTopLevelItem(item));
    });
    connect(close, &QToolButton::clicked, this, [this] {
        hide();
        callbacks_.closed();
    });
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget*, QWidget* now) {
        // Without a new widget, another application or a menu is in front.
        if (isVisible() && now && now != this && !isAncestorOf(now)) hide();
    });
    search_->installEventFilter(this);
    list_->installEventFilter(this);
    parent->installEventFilter(this);
}

void PropertyPicker::open(const QString& hint, std::vector<Row> rows) {
    hint_->setText(hint);
    search_->clear();
    set(std::move(rows));
    select_from(0);
    setGeometry(callbacks_.area());
    show();
    raise();
    search_->setFocus(Qt::OtherFocusReason);
}

void PropertyPicker::set(std::vector<Row> rows) {
    if (rows == rows_) return;
    // A click on a row can end up here, so the same properties keep their items.
    const bool same = std::ranges::equal(rows, rows_, {}, &Row::label, &Row::label);
    rows_ = std::move(rows);
    if (!same) list_->clear();
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        auto* item = same ? list_->topLevelItem(static_cast<int>(i)) : new QTreeWidgetItem(list_, {rows_[i].label});
        item->setText(1, rows_[i].added ? "Added" : "");
        item->setToolTip(0, rows_[i].label);
        item->setFlags(rows_[i].added ? Qt::ItemNeverHasChildren
                                      : Qt::ItemNeverHasChildren | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    }
    if (!same) filter();
}

void PropertyPicker::choose(int row) {
    if (row < 0 || static_cast<std::size_t>(row) >= rows_.size() || rows_[static_cast<std::size_t>(row)].added) return;
    callbacks_.add(static_cast<std::size_t>(row));
    if (isVisible()) select_from(row);
}

void PropertyPicker::filter() {
    for (int i = 0; i < list_->topLevelItemCount(); ++i) {
        auto* item = list_->topLevelItem(i);
        item->setHidden(!item->text(0).contains(search_->text().trimmed(), Qt::CaseInsensitive));
    }
    select_from(0);
}

void PropertyPicker::select_from(int row) {
    const int count = list_->topLevelItemCount();
    for (int step = 0; step < count; ++step) {
        auto* item = list_->topLevelItem((row + step) % count);
        if (item->isHidden() || !item->flags().testFlag(Qt::ItemIsEnabled)) continue;
        list_->setCurrentItem(item);
        return;
    }
    list_->setCurrentItem(nullptr);
}

bool PropertyPicker::eventFilter(QObject* object, QEvent* event) {
    if (object == parent()) {
        if (event->type() == QEvent::Resize && isVisible()) setGeometry(callbacks_.area());
        return false;
    }
    if (event->type() != QEvent::KeyPress && event->type() != QEvent::ShortcutOverride) return false;
    auto* key = static_cast<QKeyEvent*>(event);
    const bool enter = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;
    const bool down = object == search_ && key->key() == Qt::Key_Down;
    if (key->key() != Qt::Key_Escape && !enter && !down) return false;
    // The list handles these keys before any shortcut.
    event->accept();
    if (event->type() == QEvent::ShortcutOverride) return true;
    if (enter) choose(list_->currentItem() ? list_->indexOfTopLevelItem(list_->currentItem()) : -1);
    else if (down) list_->setFocus(Qt::OtherFocusReason);
    else {
        hide();
        callbacks_.closed();
    }
    return true;
}

} // namespace foundation
