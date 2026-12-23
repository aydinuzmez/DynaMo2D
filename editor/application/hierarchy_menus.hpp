#pragma once

#include "../input/command_catalog.hpp"
#include <QAction>
#include <QEvent>
#include <QMenu>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <algorithm>
#include <functional>
#include <initializer_list>
#include <span>

namespace foundation::ui {

struct CommandGroup {
    const char* title;
    std::span<const char* const> ids;
};

inline constexpr const char* add_bones[] = {"rig.bone_create", "rig.create", "mesh.create_rig_control"};
inline constexpr const char* add_artwork[] = {
    "editor.new.new_slot", "rig.attachment_region", "rig.attachment_mesh", "rig.attachment_clipping",
    "rig.attachment_hitbox", "rig.attachment_path", "rig.attachment_point", "rig.reference_image"};
inline constexpr const char* add_constraints[] = {
    "rig.ik_create", "rig.aim_create", "rig.constraint_create", "rig.path_constraint_create",
    "rig.physics_constraint_create"};
inline constexpr const char* add_character[] = {"editor.new.new_skin", "character.link", "character.link_external"};
inline constexpr const char* add_motion[] = {"animation.create", "animation.events", "animation.audio_import"};

inline constexpr const char* draw_order_steps[] = {
    "editor.selection.draw_order_top", "editor.selection.draw_order_up", "editor.selection.draw_order_up_5",
    "editor.selection.draw_order_down", "editor.selection.draw_order_down_5", "editor.selection.draw_order_bottom"};
inline constexpr const char* selection_commands[] = {
    "selection.all", "selection.clear", "selection.next", "selection.previous", "selection.manage_groups"};

/// Every create command, grouped in the order used by the Add menu.
inline constexpr CommandGroup add_groups[] = {
    {"Bones", add_bones}, {"Artwork", add_artwork}, {"Constraints", add_constraints},
    {"Character", add_character}, {"Motion", add_motion}};

/// Projects registered actions onto a menu. Ids missing from this build are skipped.
inline void add_commands(QMenu& menu, input::ActionRegistry& actions, std::span<const char* const> ids) {
    for (const auto* id : ids) {
        const auto found = actions.actions().find(QString::fromLatin1(id));
        if (found == actions.actions().end()) continue;
        auto* item = menu.addAction(found->second.label);
        actions.bind(*item, found->first);
        const auto reason = input::unavailable_reason(actions, found->first);
        if (!reason.isEmpty()) {
            item->setToolTip(reason);
            item->setStatusTip(reason);
        }
    }
}

/// Rebuilds the Add menu for the current selection and mode. A disabled row states its reason on the right. `rig_locked`
/// is the reason for the commands that edit a rig when no rig can be edited, whatever is selected.
inline void populate_add_menu(QMenu& menu, input::ActionRegistry& actions, const QString& rig_locked = {}) {
    menu.clear();
    menu.setToolTipsVisible(true);
    for (const auto& group : add_groups) {
        menu.addSection(QString::fromLatin1(group.title));
        add_commands(menu, actions, group.ids);
    }
    for (auto* item : menu.actions()) {
        const auto id = item->data().toString();
        if (item->isEnabled() || id.isEmpty()) continue;
        if (!rig_locked.isEmpty() && (id.startsWith(QLatin1String("rig.")) || id.startsWith(QLatin1String("editor.new.")))) {
            item->setToolTip(rig_locked);
            item->setStatusTip(rig_locked);
        }
        // Text after a tab goes to the column on the right.
        if (!item->statusTip().isEmpty()) item->setText(item->text() + QLatin1Char('\t') + item->statusTip());
    }
}

/// Item menu button on the current tree row. It follows scrolling, expansion and resizing.
class RowMenuButton final : public QToolButton {
  public:
    RowMenuButton(QTreeWidget& tree, std::function<void(const QPoint&)> open)
        : QToolButton(tree.viewport()), tree_(tree) {
        setObjectName("dynamo.hierarchy.item-menu");
        setText(QStringLiteral("⋯"));
        setAccessibleName("Item menu");
        setToolTip("Item menu");
        setStyleSheet("QToolButton { background: transparent; border: none; border-radius: 4px; padding: 0; }"
                      "QToolButton:hover { background: #2e3642; }"
                      "QToolButton:pressed { background: #304a60; }");
        // The tree keeps focus. Its context menu key opens the same menu.
        setFocusPolicy(Qt::NoFocus);
        hide();
        connect(this, &QToolButton::clicked, this,
                [this, open = std::move(open)] { open(mapToGlobal(QPoint(0, height()))); });
        tree.viewport()->installEventFilter(this);
    }

  protected:
    bool eventFilter(QObject* target, QEvent* event) override {
        // Scrolling, expansion, selection and resizing all repaint the viewport. Move after painting ends.
        if (target == parent() && event->type() == QEvent::Paint && !pending_) {
            pending_ = true;
            QTimer::singleShot(0, this, [this] {
                pending_ = false;
                follow();
            });
        }
        return QToolButton::eventFilter(target, event);
    }

  private:
    void follow() {
        const auto* item = tree_.currentItem();
        const auto row = item && item->isSelected() ? tree_.visualItemRect(item) : QRect{};
        const int right = tree_.columnViewportPosition(0) + tree_.columnWidth(0);
        const QRect place(std::min(right, tree_.viewport()->width()) - 24, row.y(), 24, row.height());
        const bool visible = row.isValid() && row.height() > 0 && tree_.viewport()->rect().intersects(row);
        if (visible && geometry() != place) setGeometry(place);
        if (isHidden() == visible) setVisible(visible);
    }
    QTreeWidget& tree_;
    bool pending_{};
};

} // namespace foundation::ui
