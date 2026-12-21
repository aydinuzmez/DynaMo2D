#pragma once

#include <QAction>
#include <QDebug>
#include <QHash>
#include <QMenu>
#include <QString>
#include <QStringList>
#include <span>

namespace foundation::ui {

/// One submenu of a grouped top-level menu. Entries are action ids; nullptr starts a
/// new separated run, matching the order used by the editor visual system.
struct MenuSection {
    const char* title;
    const char* object_name;
    std::span<const char* const> entries;
};

/// Move already-registered menu actions into task submenus without re-registering ids.
/// Actions in top_level stay on the root menu in the given order. Existing actions without
/// an id (for example a pre-built submenu) and ids not listed anywhere are preserved at the
/// end instead of being dropped, and a warning names any expected id that was not found.
inline void organize_menu(QMenu& menu, std::span<const char* const> top_level,
                          std::span<const MenuSection> sections) {
    QHash<QString, QAction*> actions;
    QList<QAction*> unnamed;
    const auto existing = menu.actions();
    for (auto* item : existing) {
        if (item->isSeparator()) {
            menu.removeAction(item);
            item->deleteLater();
            continue;
        }
        const auto id = item->data().toString();
        if (id.isEmpty()) {
            menu.removeAction(item);
            unnamed.append(item);
            continue;
        }
        menu.removeAction(item);
        actions.insert(id, item);
    }
    bool has_item = false;
    bool separator_pending = false;
    for (const auto* id : top_level) {
        if (!id) {
            separator_pending = has_item;
            continue;
        }
        auto* item = actions.take(QString::fromLatin1(id));
        if (!item) {
            qWarning().noquote() << "Menu" << menu.title() << "missing top-level action" << id;
            continue;
        }
        if (separator_pending) menu.addSeparator();
        separator_pending = false;
        menu.addAction(item);
        has_item = true;
    }
    if (has_item && !sections.empty()) menu.addSeparator();
    for (const auto& section : sections) {
        auto* submenu = new QMenu(QString::fromLatin1(section.title), &menu);
        submenu->setObjectName(QString::fromLatin1(section.object_name));
        submenu->setToolTipsVisible(true);
        bool section_has_item = false;
        bool section_separator = false;
        for (const auto* id : section.entries) {
            if (!id) {
                section_separator = section_has_item;
                continue;
            }
            auto* item = actions.take(QString::fromLatin1(id));
            if (!item) {
                qWarning().noquote() << "Menu" << menu.title() << "section" << section.title
                                     << "missing action" << id;
                continue;
            }
            if (section_separator) submenu->addSeparator();
            section_separator = false;
            submenu->addAction(item);
            section_has_item = true;
        }
        if (section_has_item) menu.addMenu(submenu);
        else delete submenu;
    }
    if (!unnamed.isEmpty() || !actions.isEmpty()) {
        if (!menu.isEmpty()) menu.addSeparator();
        for (auto* item : unnamed) menu.addAction(item);
        if (!actions.isEmpty()) {
            auto remaining = actions.keys();
            remaining.sort();
            for (const auto& id : remaining) {
                qWarning().noquote() << "Menu" << menu.title() << "action is not in a section:" << id;
                menu.addAction(actions.value(id));
            }
        }
    }
}

/// Find an action by its registry id anywhere in a menu tree.
inline QAction* find_menu_action(QMenu& menu, const QString& id) {
    for (auto* item : menu.actions()) {
        if (item->data().toString() == id) return item;
        if (auto* submenu = item->menu())
            if (auto* found = find_menu_action(*submenu, id)) return found;
    }
    return nullptr;
}

/// Menu that directly owns an action in a menu tree (the root menu or one of its submenus).
inline QMenu* owning_menu(QMenu& menu, QAction* target) {
    if (!target) return nullptr;
    for (auto* item : menu.actions()) {
        if (item == target) return &menu;
        if (auto* submenu = item->menu())
            if (auto* found = owning_menu(*submenu, target)) return found;
    }
    return nullptr;
}

} // namespace foundation::ui
