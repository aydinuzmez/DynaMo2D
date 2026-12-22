#include "command_search.hpp"
#include "../input/command_catalog.hpp"
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QVBoxLayout>
#include <algorithm>

namespace foundation::ui {

CommandSearch::CommandSearch(QWidget& window, const input::ActionRegistry& actions,
                             const input::ShortcutManager& shortcuts)
    : QDialog(&window), actions_(actions), shortcuts_(shortcuts) {
    setObjectName("dynamo.command-search");
    setWindowTitle("Search Commands");
    setModal(true);
    auto* layout = new QVBoxLayout(this);
    query_ = new QLineEdit(this);
    query_->setObjectName("dynamo.command-search.query");
    query_->setAccessibleName("Search commands");
    query_->setPlaceholderText("Search commands");
    query_->setClearButtonEnabled(true);
    query_->installEventFilter(this);
    layout->addWidget(query_);
    results_ = new QListWidget(this);
    results_->setObjectName("dynamo.command-search.results");
    results_->setAccessibleName("Matching commands");
    results_->setUniformItemSizes(true);
    results_->setTextElideMode(Qt::ElideRight);
    results_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    layout->addWidget(results_, 1);
    status_ = new QLabel(this);
    status_->setObjectName("dynamo.command-search.status");
    status_->setTextFormat(Qt::PlainText);
    status_->setWordWrap(true);
    layout->addWidget(status_);
    connect(query_, &QLineEdit::textChanged, this, [this] { refresh(); });
    connect(query_, &QLineEdit::returnPressed, this, [this] { choose(); });
    connect(results_, &QListWidget::itemActivated, this, [this] { choose(); });
    connect(results_, &QListWidget::itemClicked, this, [this] { choose(); });
    connect(results_, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* item) {
        status_->setText(item ? item->toolTip() : QString("No matching commands"));
    });
    resize(540, 420);
    refresh();
    query_->setFocus();
}

void CommandSearch::refresh() {
    results_->clear();
    for (const auto& match : input::find_commands(actions_, shortcuts_, query_->text())) {
        auto text = match.label + QStringLiteral("  ·  ") + match.location;
        if (!match.shortcut.isEmpty()) text += QStringLiteral("  ·  ") + match.shortcut;
        auto* item = new QListWidgetItem(text, results_);
        item->setData(Qt::UserRole, match.id);
        const bool available = match.unavailable.isEmpty();
        item->setToolTip(available ? match.location : QStringLiteral("Unavailable: ") + match.unavailable);
        // Unavailable rows stay selectable so keyboard and screen reader users can read the reason.
        if (!available) {
            item->setForeground(palette().brush(QPalette::Disabled, QPalette::Text));
            item->setData(Qt::AccessibleTextRole, text + QStringLiteral(". Unavailable: ") + match.unavailable);
        }
    }
    results_->setCurrentRow(0);
    if (results_->count() == 0) status_->setText("No matching commands");
}

void CommandSearch::choose() {
    const auto* item = results_->currentItem();
    if (!item) return;
    const auto id = item->data(Qt::UserRole).toString();
    if (!actions_.available(id)) return;
    command_ = id;
    accept();
}

bool CommandSearch::eventFilter(QObject* target, QEvent* event) {
    if (target == query_ && event->type() == QEvent::KeyPress) {
        const auto key = static_cast<QKeyEvent*>(event)->key();
        const int step = key == Qt::Key_Down ? 1 : key == Qt::Key_Up ? -1
            : key == Qt::Key_PageDown ? 10 : key == Qt::Key_PageUp ? -10 : 0;
        if (step != 0 && results_->count() > 0) {
            results_->setCurrentRow(std::clamp(results_->currentRow() + step, 0, results_->count() - 1));
            return true;
        }
    }
    return QDialog::eventFilter(target, event);
}

} // namespace foundation::ui
