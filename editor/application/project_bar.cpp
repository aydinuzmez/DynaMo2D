#include "project_bar.hpp"
#include "menu_organizer.hpp"
#include "tool_strip.hpp"
#ifdef Q_OS_MACOS
#include "application_menu_macos.hpp"
#endif
#include <QKeySequence>
#include <QDeadlineTimer>
#include <QDialog>
#include <QVBoxLayout>
#include "../input/command_catalog.hpp"
#include "../input/input.hpp"
#include <foundation/core.hpp>
#include <algorithm>
#include <QApplication>
#include <QButtonGroup>
#include <QStyleOptionMenuItem>
#include <QHBoxLayout>
#include <QFileInfo>
#include <QLabel>
#include <QKeyEvent>
#include <QMainWindow>
#include <QMenuBar>
#include <QSet>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>

namespace foundation::ui {

namespace {
QString editor_version() {
    const auto version = build_info().version;
    return QString::fromUtf8(version.data(), static_cast<qsizetype>(version.size()));
}

QIcon project_icon(const QString& id, qreal scale) {
    QPixmap pixels(QSize(16, 16) * scale);
    pixels.setDevicePixelRatio(scale);
    pixels.fill(Qt::transparent);
    QPainter painter(&pixels);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor("#c7d4e2"), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (id == "project.new") {
        painter.drawPolygon(QPolygonF{{3, 1}, {10, 1}, {13, 4}, {13, 15}, {3, 15}});
        painter.drawLine(6, 9, 10, 9);
        painter.drawLine(8, 7, 8, 11);
    } else if (id == "project.open_recent") {
        painter.drawEllipse(QRectF(2, 2, 12, 12));
        painter.drawPolyline(QPolygonF{{8, 5}, {8, 8}, {11, 10}});
    } else if (id == "project.open") {
        painter.drawPolyline(QPolygonF{{1, 13}, {1, 3}, {6, 3}, {8, 5}, {13, 5}, {13, 7}});
        painter.drawPolygon(QPolygonF{{1, 13}, {4, 7}, {15, 7}, {12, 13}});
    } else if (id == "project.save" || id == "project.save_as") {
        painter.drawPolygon(QPolygonF{{2, 2}, {11, 2}, {14, 5}, {14, 14}, {2, 14}});
        painter.drawPolyline(QPolygonF{{5, 2}, {5, 6}, {10, 6}, {10, 2}});
        if (id == "project.save_as") {
            painter.drawLine(6, 10, 10, 10);
            painter.drawLine(8, 8, 8, 12);
        } else painter.drawRect(QRectF(5, 10, 6, 4));
    } else {
        if (id == "history.redo") {
            painter.translate(16, 0);
            painter.scale(-1, 1);
        }
        painter.drawPolyline(QPolygonF{{6, 3}, {2, 7}, {6, 11}});
        QPainterPath path;
        path.moveTo(2, 7);
        path.lineTo(9, 7);
        path.quadTo(14, 7, 14, 13);
        painter.drawPath(path);
    }
    painter.end();
    return QIcon(pixels);
}

class MenuButton final : public QToolButton {
  public:
    MenuButton(QWidget* parent, ProjectBar& bar) : QToolButton(parent), bar_(bar) {}
    void setVersion(const QString& version) {
        version_ = version;
        setAccessibleDescription(version);
        update();
    }
  protected:
    void paintEvent(QPaintEvent* event) override {
        if (version_.isEmpty()) {
            QToolButton::paintEvent(event);
            return;
        }
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillRect(rect(), QColor("#151a20"));
        icon().paint(&painter, 5, (height() - 24) / 2, 24, 24);
        const auto& version = version_;
        const auto badgeWidth = std::min(fontMetrics().horizontalAdvance(version) + 16, width() - 42);
        const QRect badge(width() - badgeWidth - 6, 4, badgeWidth, height() - 8);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor("#245b83"));
        painter.drawRoundedRect(badge, 4, 4);
        painter.setPen(Qt::white);
        painter.drawText(badge, Qt::AlignCenter, fontMetrics().elidedText(version, Qt::ElideRight, badgeWidth - 6));
        if (badge.left() >= 42 + fontMetrics().horizontalAdvance(text()))
            painter.drawText(34, 0, badge.left() - 40, height(), Qt::AlignLeft | Qt::AlignVCenter, text());
    }

    void keyPressEvent(QKeyEvent* event) override {
        const auto key = event->key();
        if (event->modifiers() == Qt::NoModifier &&
            (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Space || key == Qt::Key_Down)) {
            if (!event->isAutoRepeat()) bar_.open_menu();
            event->accept();
            return;
        }
        QToolButton::keyPressEvent(event);
    }
  private:
    ProjectBar& bar_;
    QString version_;
};

class ProjectRow final : public QWidget {
  public:
    using QWidget::QWidget;
    QToolButton* logo{};
    QList<QToolButton*> quick;
    QSize minimumSizeHint() const override { return {68, 28}; }

    QWidget* quickStrip{};
    QWidget* sideStrip{};
    QWidget* tabStrip{};
    QWidget* divider{};

    void arrange(bool open) {
        expanded_ = open;
        const auto normal = std::max(115, logo->fontMetrics().horizontalAdvance(logo->text()) + 58);
        const int strip = quickStrip->sizeHint().width();
        // The tabs decide the mode, so other controls give way first.
        const int tabs = tabStrip ? tabStrip->sizeHint().width() : 0;
        const bool showTabs = QWidget::width() >= tabs + 48 + 80;
        if (tabStrip) tabStrip->setVisible(showTabs);
        const int width = QWidget::width() - (showTabs ? tabs : 0);
        const bool compact = width < normal + strip + 120;
        const bool showQuick = width >= strip + 160;
        // Both states reserve the same space to the left of the document.
        const int buttonWidth = compact ? 48 : normal;
        const int boundary = showQuick ? buttonWidth + strip : std::clamp(width - 64, 48, 48 + strip);
        logo->setToolButtonStyle(compact ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
        quickStrip->setVisible(showQuick && !open);
        logo->setFixedWidth(showQuick && !open ? buttonWidth : boundary);
        // The popup meets the divider and grows only when a command needs more room.
        logo->menu()->setMinimumWidth(boundary);
        if (sideStrip) sideStrip->setVisible(width >= boundary + sideStrip->sizeHint().width() + 160);
    }

  protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        if (quickStrip) arrange(expanded_);
    }

  private:
    bool expanded_{};
};

class DocumentName final : public QLabel {
  public:
    using QLabel::QLabel;
    void update_text() {
        setText(fontMetrics().elidedText(accessibleName(), Qt::ElideMiddle, width()));
    }
    void resizeEvent(QResizeEvent* event) override {
        QLabel::resizeEvent(event);
        update_text();
    }
};

void collect_commands(const QMenu& menu, QSet<QAction*>& commands) {
    for (auto* item : menu.actions()) {
        if (item->isSeparator()) continue;
        if (auto* child = item->menu()) collect_commands(*child, commands);
        else commands.insert(item);
    }
}

void populate_panels(QMenu& panels, QMenu& views) {
    panels.clear();
    for (auto* item : views.actions()) {
        auto* group = item->menu();
        if (!group || group->objectName() == "dynamo.views.extensions") {
            panels.addAction(item);
            continue;
        }
        panels.addSection(group->title());
        panels.addActions(group->actions());
    }
}

class ProjectMenu final : public QMenu {
  public:
    ProjectMenu(QWidget* parent, const input::ShortcutManager& shortcuts)
        : QMenu("DynaMo main menu", parent), shortcuts_(shortcuts) {
        setObjectName("dynamo.main-menu");
    }

  protected:
    void initStyleOption(QStyleOptionMenuItem* option, const QAction* action) const override {
        QMenu::initStyleOption(option, action);
        if (action->menu() || !action->data().isValid()) return;
        const auto hint = shortcuts_.binding_text(action->data().toString());
        if (!hint.isEmpty()) option->text += QStringLiteral("\t") + hint;
    }

  private:
    const input::ShortcutManager& shortcuts_;
};
} // namespace

void show_about(QMainWindow& window) {
    auto* dialog = new QDialog(&window, Qt::Dialog | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setObjectName("dynamo.about");
    dialog->setWindowTitle("About DynaMo");
    dialog->setWindowModality(Qt::ApplicationModal);
    auto* layout = new QVBoxLayout(dialog);
    layout->setContentsMargins(32, 26, 32, 26);
    layout->setSpacing(7);
    layout->setSizeConstraint(QLayout::SetFixedSize);
    auto label = [dialog, layout](const QString& text) {
        auto* line = new QLabel(text, dialog);
        line->setAlignment(Qt::AlignCenter);
        layout->addWidget(line);
        return line;
    };
    label({})->setPixmap(QApplication::windowIcon().pixmap(QSize(80, 80), window.devicePixelRatioF()));
    layout->addSpacing(6);
    auto* name = label("DynaMo");
    auto font = name->font();
    font.setPointSizeF(font.pointSizeF() * 1.5);
    font.setBold(true);
    name->setFont(font);
    label("Version " + editor_version())->setObjectName("dynamo.about.version");
    layout->addSpacing(12);
    label(QStringLiteral("Copyright © 2026 Aydin Uzmez"));
    label("Project code licensed under Apache 2.0");
    dialog->show();
}

ProjectBar::ProjectBar(QMainWindow& window, const input::ShortcutManager& shortcuts, input::ActionRegistry& actions)
    : QToolBar("Project", &window), actions_(actions) {
    setObjectName("dynamo.project-bar");
    setAccessibleName("Project controls");
    setAllowedAreas(Qt::TopToolBarArea);
    setMovable(false);
    setFloatable(false);
    setContextMenuPolicy(Qt::PreventContextMenu);
    toggleViewAction()->setVisible(false);
    setFixedHeight(std::max(34, fontMetrics().height() + 12));
    setStyleSheet("QToolBar { background: #1c2027; border: none; border-bottom: 1px solid #343d49; padding: 0px; }");
    window.addToolBar(Qt::TopToolBarArea, this);
    auto* row = new ProjectRow(this);
    row->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    auto* layout = new QHBoxLayout(row);
    layout->setSizeConstraint(QLayout::SetNoConstraint);
    layout->setContentsMargins(6, 1, 6, 1);
    layout->setSpacing(0);
    addWidget(row);
    row->setStyleSheet(
        "QToolButton { background: transparent; border: 1px solid transparent; border-radius: 4px; padding: 0; }"
        "QToolButton:hover { background: #2e3642; }"
        "QToolButton:pressed, QToolButton:checked { background: #304a60; }"
        "QToolButton:focus { border-color: #9acbff; }"
        "QToolButton::menu-indicator { width: 8px; height: 8px; subcontrol-position: right center; right: 6px; }");
    auto* logo = new MenuButton(row, *this);
    logo_ = logo;
    row->logo = logo;
    logo->setProperty("dynamo.menuTrigger", true);
    logo->setObjectName("dynamo.main-menu-button");
    logo->setAccessibleName("DynaMo main menu");
    logo->setToolTip("DynaMo main menu");
    logo->setIcon(QApplication::windowIcon());
    logo->setIconSize({24, 24});
    logo->setText("DynaMo");
    logo->setFont(QApplication::font());
    logo->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    logo->setFixedSize(115, height() - 4);
    logo->setFocusPolicy(Qt::StrongFocus);
    auto* menu = new ProjectMenu(logo, shortcuts);
    logo->setPopupMode(QToolButton::InstantPopup);
    logo->setMenu(menu);
    layout->addWidget(logo);
    connect(menu, &QMenu::aboutToShow, row, [row, logo] {
        logo->setVersion(editor_version());
        row->arrange(true);
    });
    connect(menu, &QMenu::aboutToHide, row, [row, logo] {
        logo->setVersion({});
        row->arrange(false);
    });
    auto* files = window.findChild<QMenu*>("dynamo.file-menu");
    for (const auto* id : {"project.new", "project.open", "project.open_recent", "project.save", "project.save_as"})
        if (auto* action = find_menu_action(*files, id)) {
            action->setIcon(project_icon(id, devicePixelRatioF()));
            action->setIconVisibleInMenu(true);
            menu->addAction(action);
        }
    menu->addSeparator();
    auto* project = menu->addMenu("Project");
    project->setObjectName("dynamo.main-menu.project");
    if (auto* welcome = find_menu_action(*files, "project.welcome")) project->addAction(welcome);
    for (auto* item : files->actions()) {
        if (item->isSeparator() || menu->actions().contains(item)) continue;
        auto* group = item->menu();
        if (group && (group->objectName() == "dynamo.file-menu.project" ||
                      group->objectName() == "dynamo.file-menu.recent")) {
            for (auto* entry : group->actions())
                if (!menu->actions().contains(entry) && !project->actions().contains(entry)) project->addAction(entry);
        } else menu->addAction(item);
    }
    menu->addSeparator();
    auto* view = window.findChild<QMenu*>("dynamo.view-menu");
    // These groups stay together until the Properties and Animation slices give every command a panel.
    auto* more = menu->addMenu("More Commands");
    more->setObjectName("dynamo.main-menu.more");
    more->addMenu(view);
    for (const auto* key : {"dynamo.rig-menu", "dynamo.mesh-menu", "dynamo.animation-menu"})
        more->addMenu(window.findChild<QMenu*>(key));
    menu->addSeparator();
    auto* panels = menu->addMenu("Panels");
    panels->setObjectName("dynamo.main-menu.panels");
    auto* views = window.findChild<QMenu*>("dynamo.views");
    populate_panels(*panels, *views);
    connect(panels, &QMenu::aboutToShow, panels, [panels, views] { populate_panels(*panels, *views); });
    menu->addMenu(window.findChild<QMenu*>("dynamo.workspace-menu"));
    menu->addMenu(window.findChild<QMenu*>("dynamo.settings-menu"));

    QSet<QAction*> original, mapped;
    for (auto* entry : window.menuBar()->actions())
        if (auto* source = entry->menu()) collect_commands(*source, original);
    collect_commands(*menu, mapped);
    const bool complete = !original.isEmpty() && original == mapped;
    if (!complete) qWarning() << "Project menu coverage mismatch" << original.size() << mapped.size();
    if (actions.actions().contains("editor.command_search")) {
        auto* search = new QAction("Search Commands…", menu);
        actions.bind(*search, "editor.command_search");
        menu->insertAction(more->menuAction(), search);
    }
    setProperty("commandParity", complete);
    setProperty("commandCount", original.size());
    if (complete) {
        auto* bar = window.menuBar();
        // Removing the root actions keeps the source menus and their registered actions alive.
        for (auto* root : bar->actions()) bar->removeAction(root);
        view->setTitle("Edit && Tools");
        if (platform() == Platform::macos) {
            bar->setNativeMenuBar(true);
            auto* application = bar->addMenu("DynaMo");
            auto* about = application->addAction("About DynaMo");
            about->setMenuRole(QAction::AboutRole);
            actions.bind(*about, "editor.about");
            auto* quit = application->addAction("Quit DynaMo");
            quit->setMenuRole(QAction::QuitRole);
            quit->setShortcut(QKeySequence::Quit);
            actions.bind(*quit, "editor.quit");
#ifdef Q_OS_MACOS
            install_application_menu(window);
#endif
        } else {
            bar->hide();
        }
    }

    row->quickStrip = new QWidget(row);
    auto* quickLayout = new QHBoxLayout(row->quickStrip);
    quickLayout->setContentsMargins(8, 0, 8, 0);
    quickLayout->setSpacing(2);
    quickLayout->setSizeConstraint(QLayout::SetFixedSize);
    layout->addWidget(row->quickStrip);
    for (const auto* key : {"project.save", "history.undo", "history.redo"}) {
        const auto id = QString::fromLatin1(key);
        auto* action = find_menu_action(id.startsWith("project.") ? *files : *view, id);
        if (!action) continue;
        if (id == "history.undo") quickLayout->addSpacing(6);
        auto* button = new QToolButton(row->quickStrip);
        button->setObjectName("dynamo.quick." + id);
        row->quick.append(button);
        button->setProperty("commandId", id);
        button->setFixedSize(28, 28);
        button->setFocusPolicy(Qt::StrongFocus);
        button->setAccessibleName(action->text());
        button->setIcon(action->icon().isNull() ? project_icon(id, devicePixelRatioF()) : action->icon());
        button->setIconSize({16, 16});
        if (id == "history.undo") undo_ = button;
        if (id == "history.redo") redo_ = button;
        connect(button, &QToolButton::clicked, action, &QAction::trigger);
        connect(action, &QAction::enabledChanged, button, &QToolButton::setEnabled);
        button->setEnabled(action->isEnabled());
        quickLayout->addWidget(button);
    }
    sync_hints(shortcuts);
    row->divider = new QWidget(row);
    row->divider->setObjectName("projectBarDivider");
    row->divider->setFixedSize(1, 18);
    row->divider->setStyleSheet("#projectBarDivider { background: #586574; }");
    layout->addWidget(row->divider, 0, Qt::AlignVCenter);
    layout->addSpacing(8);
    name_ = new DocumentName(row);
    name_->setObjectName("dynamo.project-name");
    name_->setTextFormat(Qt::PlainText);
    name_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    layout->addWidget(name_, 1);
    modified_ = new QLabel("●", row);
    modified_->setObjectName("dynamo.project-modified");
    modified_->setStyleSheet("color: #f2b65c;");
    modified_->setAccessibleName("Unsaved changes");
    modified_->setToolTip("Unsaved changes");
    layout->addSpacing(2);
    layout->addWidget(modified_);
    layout->addStretch(1);

    row->tabStrip = new QWidget(row);
    row->tabStrip->setObjectName("dynamo.project-bar.tabs");
    row->tabStrip->setAccessibleName("Workspace tabs");
    auto* tabs = new QHBoxLayout(row->tabStrip);
    tabs->setContentsMargins(8, 0, 8, 0);
    tabs->setSpacing(2);
    tabs->setSizeConstraint(QLayout::SetFixedSize);
    // An exclusive group also moves between tabs with the arrow keys.
    auto* group = new QButtonGroup(row->tabStrip);
    for (const auto& info : input::editor_tabs) {
        const auto id = QString::fromLatin1(info.action);
        if (!actions.actions().contains(id)) continue;
        auto* button = new QToolButton(row->tabStrip);
        button->setObjectName("dynamo.tab." + QString::fromLatin1(info.title).toLower());
        button->setProperty("commandId", id);
        button->setText(QString::fromLatin1(info.title));
        button->setAccessibleName(button->text());
        button->setCheckable(true);
        button->setFixedHeight(28);
        button->setMinimumWidth(button->fontMetrics().horizontalAdvance(button->text()) + 24);
        keep_viewport_focus(*button);
        group->addButton(button);
        // The workspace reports the resulting tab, including after a refused mode change.
        connect(button, &QToolButton::clicked, this, [&actions, id] { static_cast<void>(actions.invoke(id)); });
        tabs->addWidget(button);
        tabs_[static_cast<std::size_t>(info.tab)] = button;
    }
    layout->addWidget(row->tabStrip);
    layout->addStretch(1);
    sync_hints(shortcuts);

    row->sideStrip = new QWidget(row);
    row->sideStrip->setObjectName("dynamo.project-bar.side");
    auto* side = new QHBoxLayout(row->sideStrip);
    side->setContentsMargins(8, 0, 0, 0);
    side->setSpacing(4);
    side->setSizeConstraint(QLayout::SetFixedSize);
    const auto side_button = [&](const char* name, const char* text, const char* description, QMenu* popup) {
        auto* button = new QToolButton(row->sideStrip);
        button->setObjectName(QString::fromLatin1(name));
        button->setText(QString::fromLatin1(text));
        button->setAccessibleName(QString::fromLatin1(description));
        button->setToolTip(QString::fromLatin1(description));
        button->setFixedHeight(28);
        button->setFocusPolicy(Qt::StrongFocus);
        button->setProperty("dynamo.menuTrigger", true);
        if (popup) {
            button->setPopupMode(QToolButton::InstantPopup);
            button->setMenu(popup);
            button->setStyleSheet("padding-right: 14px;");
        }
        button->setMinimumWidth(button->fontMetrics().horizontalAdvance(button->text()) + (popup ? 34 : 18));
        side->addWidget(button);
        return button;
    };
    if (auto* exports = window.findChild<QMenu*>("dynamo.file-menu.export"))
        side_button("dynamo.project-bar.export", "Export", "Export and preview", exports);
    side_button("dynamo.project-bar.panels", "Panels", "Show or hide panels", panels);
    if (actions.actions().contains("editor.command_search")) {
        search_ = side_button("dynamo.project-bar.search", "Search", "Search Commands", nullptr);
        search_->setProperty("commandId", "editor.command_search");
        connect(search_, &QToolButton::clicked, this,
                [&actions] { static_cast<void>(actions.invoke("editor.command_search")); });
        sync_hints(shortcuts);
    }
    layout->addWidget(row->sideStrip);
}

bool ProjectBar::exercise() {
#ifdef Q_OS_MACOS
    if (!exercise_application_menu()) {
        qWarning("Native application menu mismatch");
        return false;
    }
    // AppKit and Qt deliver merged menu actions through queued callbacks.
    QDeadlineTimer deadline(1000);
    auto* about = window()->findChild<QDialog*>("dynamo.about");
    while (!about && !deadline.hasExpired()) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        about = window()->findChild<QDialog*>("dynamo.about");
    }
    auto* version = about ? about->findChild<QLabel*>("dynamo.about.version") : nullptr;
    if (!about || !about->isVisible() || !version || version->text() != "Version " + editor_version()) {
        qWarning() << "Native About action failed" << about << version;
        return false;
    }
    QKeyEvent dismiss(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(about, &dismiss);
    if (about->isVisible()) return false;
#endif
    if (!property("commandParity").toBool() || !isVisible() || logo_->icon().isNull() ||
        isMovable() || isFloatable() || !undo_ || !redo_) return false;
    auto* row = static_cast<ProjectRow*>(logo_->parentWidget());
    const auto original = row->size();
    const auto path = name_->toolTip();
    const auto dirty = !modified_->isHidden();
    const auto undo = undo_->isEnabled(), redo = redo_->isEnabled();
    // The buttons name the step and keep their shortcuts.
    const auto undo_name = undo_->accessibleName(), redo_name = redo_->accessibleName();
    sync_history("Undo Edit Slot", "Redo Pose Change");
    const bool named = undo_->toolTip().startsWith("Undo Edit Slot · ") && redo_->toolTip().startsWith("Redo Pose Change · ");
    sync_history(undo_name, redo_name);
    if (!named || !undo_->toolTip().startsWith(undo_name)) return false;
    sync_document({}, false, false, false);
    bool ok = name_->accessibleName() == "Untitled" && modified_->isHidden();
    auto note = [&ok, reported = false](int line) mutable {
        if (ok || reported) return;
        reported = true;
        qWarning() << "Project bar check failed before line" << line << QApplication::applicationState();
    };
    note(__LINE__);
    const auto filename = QString(180, 'a') + ".dynamo";
    sync_document(filename, true, true, false);
    // Three quick buttons and the document minimum need 160 px beside the strip and tabs.
    row->resize(row->tabStrip->sizeHint().width() + row->quickStrip->sizeHint().width() + 150, original.height());
    row->layout()->activate();
    ok &= logo_->toolButtonStyle() == Qt::ToolButtonIconOnly && !undo_->isVisibleTo(row) &&
          std::ranges::all_of(tabs_, [row](const auto* tab) {
              return tab && tab->isVisibleTo(row) && row->rect().contains(QRect(tab->mapTo(row, QPoint()), tab->size()));
          }) &&
          !modified_->isHidden() && name_->toolTip() == filename && name_->text().contains(QChar(0x2026));
    note(__LINE__);
    row->resize(original);
    sync_document(path, dirty, undo, redo);
    for (const auto& [id, action] : actions_.actions()) {
        if (input::command_home(id)) continue;
        qWarning().noquote() << "Command has no home:" << id;
        ok = false;
    }
    const auto checked = std::ranges::count_if(tabs_, [](const auto* tab) { return tab->isChecked(); });
    ok &= checked == 1 && tabs_[0]->toolTip().endsWith("F5") && tabs_[3]->toolTip().endsWith("F8");
    note(__LINE__);
    for (const auto* name : {"dynamo.project-bar.export", "dynamo.project-bar.panels"}) {
        const auto* button = row->sideStrip->findChild<QToolButton*>(name);
        ok &= button && button->menu() && !button->menu()->isEmpty();
        note(__LINE__);
    }
    auto* menu = logo_->menu();
    const auto& buttons = row->quick;
    if (buttons.size() != 3) return false;
    for (auto* button : buttons) {
        const auto id = button->property("commandId").toString();
        auto* action = find_menu_action(*menu, id);
        if (!action || button->icon().isNull() || button->accessibleName().isEmpty() ||
            !button->toolTip().startsWith(button->accessibleName())) return false;
    }
    ok &= buttons.first()->property("commandId").toString() == "project.save" && search_ &&
          find_menu_action(*menu, "editor.command_search") && find_menu_action(*menu, "project.save_as");
    note(__LINE__);
    const auto all_hidden = [&buttons, row](bool hidden) {
        return std::all_of(buttons.begin(), buttons.end(), [hidden, row](const auto* button) {
            return button->isVisibleTo(row) != hidden;
        });
    };
    const auto closedWidth = logo_->width();
    const auto quickHidden = !undo_->isVisibleTo(row);
    auto* project = menu->findChild<QMenu*>("dynamo.main-menu.project");
    if (!project) return false;
    open_menu();
    project->popup(menu->mapToGlobal(QPoint(menu->width(), 0)));
    ok &= menu->isVisible() && project->isVisible();
    note(__LINE__);
    ok &= QMetaObject::invokeMethod(qApp, "applicationStateChanged", Qt::DirectConnection,
                                    Q_ARG(Qt::ApplicationState, Qt::ApplicationInactive));
    note(__LINE__);
    ok &= !menu->isVisible() && !project->isVisible() && !QApplication::activePopupWidget();
    note(__LINE__);
    for (auto key : {Qt::Key_Space, Qt::Key_Return, Qt::Key_Down}) {
        sync_document(key == Qt::Key_Space ? QString{} : filename, key != Qt::Key_Space, undo, redo);
        row->layout()->activate();
        const auto nameRect = name_->geometry();
        const auto dividerX = row->divider->x();
        const auto markerX = modified_->x();
        QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
        QApplication::sendEvent(logo_, &press);
        row->layout()->activate();
        ok &= row->divider->x() == dividerX && name_->geometry() == nameRect &&
              (modified_->isHidden() || modified_->x() == markerX) &&
              logo_->x() + logo_->width() == dividerX && nameRect.x() > dividerX &&
              menu->mapToGlobal(QPoint(menu->width(), 0)).x() >= row->divider->mapToGlobal(QPoint()).x();
        note(__LINE__);
        ok &= menu->isVisible() && menu->activeAction() == find_menu_action(*menu, "project.new") &&
              menu->actions().first() == menu->activeAction() && all_hidden(true) &&
              !logo_->accessibleDescription().isEmpty() && logo_->width() <= menu->width();
        note(__LINE__);
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(menu, &escape);
        row->layout()->activate();
        ok &= row->divider->x() == dividerX && name_->geometry() == nameRect;
        note(__LINE__);
        ok &= !menu->isVisible() && logo_->width() == closedWidth && all_hidden(quickHidden) &&
              logo_->accessibleDescription().isEmpty();
        note(__LINE__);
        menu->hide();
    }
    sync_document(path, dirty, undo, redo);
    return ok;
}

void ProjectBar::open_menu() {
    auto* menu = logo_->menu();
    if (!isVisible() || !menu || menu->isVisible()) return;
    logo_->setFocus(Qt::ShortcutFocusReason);
    menu->popup(logo_->mapToGlobal(QPoint(0, logo_->height())));
    menu->setActiveAction(find_menu_action(*menu, "project.new"));
}

namespace {
/// The name of a button with its shortcut.
void show_hint(QToolButton& button) {
    const auto shortcut = button.accessibleDescription();
    button.setToolTip(button.accessibleName() + (shortcut.isEmpty() ? QString{} : " · " + shortcut));
}
} // namespace

void ProjectBar::sync_tab(input::EditorTab tab) {
    if (auto* button = tabs_[static_cast<std::size_t>(tab)]) button->setChecked(true);
}

void ProjectBar::sync_hints(const input::ShortcutManager& shortcuts) {
    for (auto* button : findChildren<QToolButton*>()) {
        const auto id = button->property("commandId").toString();
        if (id.isEmpty()) continue;
        button->setAccessibleDescription(shortcuts.binding_text(id));
        show_hint(*button);
    }
}

void ProjectBar::sync_history(const QString& undo, const QString& redo) {
    for (const auto& [button, text] : {std::pair{undo_, undo}, std::pair{redo_, redo}}) {
        if (!button || button->accessibleName() == text) continue;
        button->setAccessibleName(text);
        show_hint(*button);
    }
}

void ProjectBar::sync_document(const QString& path, bool dirty, bool can_undo, bool can_redo) {
    if (undo_) undo_->setEnabled(can_undo);
    if (redo_) redo_->setEnabled(can_redo);
    modified_->setVisible(dirty);
    if (name_->toolTip() == path && !name_->accessibleName().isEmpty()) return;
    const auto filename = path.isEmpty() ? QStringLiteral("Untitled") : QFileInfo(path).fileName();
    name_->setAccessibleName(filename);
    name_->setToolTip(path);
    name_->setMaximumWidth(name_->fontMetrics().horizontalAdvance(filename) + 5);
    static_cast<DocumentName*>(name_)->update_text();
}

} // namespace foundation::ui
