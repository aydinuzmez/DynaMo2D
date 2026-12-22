#include "chain_editor.hpp"
#include "property_rows.hpp"

#include <QHBoxLayout>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

namespace foundation::inspector {

ChainEditor::ChainEditor(const QString& name, Commit commit, QWidget* parent)
    : QWidget(parent), commit_(std::move(commit)) {
    setObjectName(name);
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(4);
    auto* body = new QWidget(this);
    auto* toggle = section_toggle("Path bones", *body, *this);
    column->addWidget(toggle);
    column->addWidget(body);
    auto* rows = new QVBoxLayout(body);
    rows->setContentsMargins(12, 0, 0, 2);
    list_ = new QListWidget(body);
    list_->setObjectName(name + ".list");
    list_->setAccessibleName("Path bones in order");
    list_->setToolTip("The first bone starts at the path position. Each next bone follows at the spacing.");
    // Arrow keys choose a bone instead of running editor shortcuts.
    list_->setProperty("dynamo.localInput", true);
    // Long names must not widen the panel.
    list_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    rows->addWidget(list_);
    auto* buttons = new QHBoxLayout;
    rows->addLayout(buttons);
    add_ = new QPushButton("Add bone", body);
    add_->setObjectName(name + ".add");
    add_->setFocusPolicy(Qt::StrongFocus);
    auto* menu = new QMenu(add_);
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        menu->clear();
        for (const auto& [text, id] : bones_) {
            if (std::ranges::contains(chain_, id)) continue;
            menu->addAction(QString(text).replace("&", "&&"), this, [this, id] {
                auto chain = chain_;
                chain.push_back(id);
                submit(std::move(chain), id);
            });
        }
    });
    add_->setMenu(menu);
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
    up_ = button(QStringLiteral("↑"), "Move bone up", "up");
    down_ = button(QStringLiteral("↓"), "Move bone down", "down");
    remove_ = button(QStringLiteral("−"), "Remove bone from the path", "remove");
    connect(up_, &QToolButton::clicked, this, [this] { move(-1); });
    connect(down_, &QToolButton::clicked, this, [this] { move(1); });
    connect(remove_, &QToolButton::clicked, this, [this] {
        const auto row = list_->currentRow();
        if (row < 0 || chain_.size() < 2) return;
        auto chain = chain_;
        chain.erase(chain.begin() + row);
        const auto next = chain[std::min(static_cast<std::size_t>(row), chain.size() - 1)];
        submit(std::move(chain), next);
    });
    connect(list_, &QListWidget::currentRowChanged, this, [this](int row) {
        selected_ = row < 0 ? ObjectId{} : chain_[static_cast<std::size_t>(row)];
        update_buttons();
    });
    QWidget* last = toggle;
    for (QWidget* next : std::initializer_list<QWidget*>{list_, add_, up_, down_, remove_}) {
        setTabOrder(last, next);
        last = next;
    }
    hide();
}

void ChainEditor::set(std::vector<std::pair<QString, ObjectId>> bones, std::span<const ObjectId> chain) {
    if (bones == bones_ && std::ranges::equal(chain, chain_)) return;
    bones_ = std::move(bones);
    chain_.assign(chain.begin(), chain.end());
    {
        const QSignalBlocker blocked(list_);
        list_->clear();
        for (std::size_t i = 0; i < chain_.size(); ++i) {
            const auto bone = std::ranges::find(bones_, chain_[i], &std::pair<QString, ObjectId>::second);
            list_->addItem(QStringLiteral("%1. %2").arg(i + 1).arg(bone == bones_.end() ? QString{} : bone->first));
        }
        const auto kept = std::ranges::find(chain_, selected_);
        list_->setCurrentRow(kept == chain_.end() ? 0 : static_cast<int>(kept - chain_.begin()));
    }
    selected_ = chain_.empty() ? ObjectId{} : chain_[static_cast<std::size_t>(list_->currentRow())];
    // Show short chains whole. Longer ones scroll.
    const auto shown = std::clamp(list_->count(), 2, 6);
    list_->setFixedHeight(shown * std::max(list_->sizeHintForRow(0), 18) + 2 * list_->frameWidth());
    add_->setEnabled(chain_.size() < bones_.size());
    update_buttons();
}

void ChainEditor::move(int distance) {
    const auto row = list_->currentRow(), next = row + distance;
    if (row < 0 || next < 0 || next >= list_->count()) return;
    auto chain = chain_;
    std::swap(chain[static_cast<std::size_t>(row)], chain[static_cast<std::size_t>(next)]);
    submit(std::move(chain), chain_[static_cast<std::size_t>(row)]);
}

void ChainEditor::submit(std::vector<ObjectId> chain, ObjectId selected) {
    selected_ = selected;
    commit_(std::move(chain));
}

void ChainEditor::update_buttons() {
    const auto row = list_->currentRow();
    const std::pair<QToolButton*, bool> states[]{
        {up_, row > 0}, {down_, row >= 0 && row + 1 < list_->count()}, {remove_, row >= 0 && list_->count() > 1}};
    for (const auto& [button, enabled] : states) {
        // Keyboard focus stays in this section when its button turns off.
        if (!enabled && button->hasFocus()) list_->setFocus(Qt::OtherFocusReason);
        button->setEnabled(enabled);
    }
}

} // namespace foundation::inspector
