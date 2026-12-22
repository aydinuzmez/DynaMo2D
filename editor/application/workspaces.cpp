#include <QScopeGuard>
#include "workspaces.hpp"
#ifdef Q_OS_MACOS
#include "dock_reopen_macos.hpp"
#endif
#include "../input/input.hpp"
#include "../viewport/viewport.hpp"
#include "dock_tab_header.hpp"
#include "menu_organizer.hpp"
#include "renderer/png.hpp"

#include <QDockWidget>
#include <QDebug>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QSaveFile>
#include <QPainter>
#include <QPointer>
#include <QTemporaryDir>
#include <QTextDocument>
#include <QTimer>
#include <QElapsedTimer>
#include <QInputDialog>
#include <QMainWindow>
#include <QMenuBar>
#include <QSettings>
#include <QStatusBar>
#include <QCheckBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QTabWidget>
#include <QTabBar>
#include <QRubberBand>
#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QLabel>
#include <QPushButton>
#include <QVariantMap>
#include <memory>
#include <algorithm>
#include <vector>

namespace foundation {
namespace {
const QStringList presets{"Rigging", "Animation", "Mesh Editing", "Weight Painting", "Deformation", "Rig Controls"};

class AuthoringContextLabel final : public QLabel {
  public:
    explicit AuthoringContextLabel(QWidget* parent) : QLabel(parent) {
        setTextFormat(Qt::PlainText);
        // The label elides to the available panel width and must not widen the dock.
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        setContentsMargins(5, 0, 5, 0);
        setObjectName(QStringLiteral("dynamo.authoring-context"));
    }

    QSize sizeHint() const override {
        auto size = QLabel::sizeHint();
        size.setWidth(std::min(size.width(), 260));
        return size;
    }

    QSize minimumSizeHint() const override {
        return {0, QLabel::minimumSizeHint().height()};
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        const auto area = contentsRect();
        QPainter painter(this);
        const auto visible = fontMetrics().elidedText(text(), Qt::ElideRight, area.width());
        style()->drawItemText(&painter, area, Qt::AlignLeading | Qt::AlignVCenter,
                             palette(), isEnabled(), visible, foregroundRole());
    }
};

bool save_workspace_image(const QPixmap& pixmap, const QString& path) {
    if (pixmap.isNull()) return false;
    const auto rgba = pixmap.toImage().convertToFormat(QImage::Format_RGBA8888);
    render::Image image{static_cast<std::uint32_t>(rgba.width()),
                        static_cast<std::uint32_t>(rgba.height()), {}};
    const auto stride = static_cast<std::size_t>(image.width) * 4;
    image.rgba.reserve(stride * image.height);
    for (int y = 0; y < rgba.height(); ++y) {
        const auto* row = rgba.constScanLine(y);
        image.rgba.insert(image.rgba.end(), row, row + stride);
    }
    const auto png = render::encode_png(image);
    QSaveFile file(path);
    const auto size = static_cast<qint64>(png.size());
    return !png.empty() && file.open(QIODevice::WriteOnly) &&
           file.write(reinterpret_cast<const char*>(png.data()), size) == size && file.commit();
}

}

Workspaces::Workspaces(QMainWindow& window, Viewport& viewport, input::ActionRegistry& actions, QSettings& settings)
    : window_(window), viewport_(viewport), actions_(&actions), settings_(settings),
      docks_{window.findChild<QDockWidget*>("hierarchy"),
      window.findChild<QDockWidget*>("inspector"), window.findChild<QDockWidget*>("animation"),
      window.findChild<QDockWidget*>("rigControls")} {
    window_.setDockNestingEnabled(true);
    window_.setTabPosition(Qt::AllDockWidgetAreas, QTabWidget::North);
    auto* menu = window.menuBar()->addMenu(QStringLiteral("Workspace"));
    menu->setObjectName(QStringLiteral("dynamo.workspace-menu"));
    using namespace input;
    const auto add = [&](QString id, QString label, auto run, bool menu_item = true) -> QAction* {
        Action action{std::move(id), std::move(label), "Workspace", {}, InputContext::global, false, false,
                      [run](Trigger) { run(); }};
        if (menu_item) return actions.menu(*menu, std::move(action));
        actions.add(std::move(action));
        return nullptr;
    };
    for (const auto& name : presets) {
        auto id = name.toLower().replace(' ', '_');
        add("workspace." + id, name, [this, name] { activate(name); });
    }
    menu->addSeparator();
    add("workspace.open_custom", "Open Custom Workspace…", [this] {
        QStringList names;
        for (const auto& name : layouts_.keys())
            if (!presets.contains(name)) names.append(name);
        if (names.isEmpty()) {
            window_.statusBar()->showMessage(QStringLiteral("Save a workspace to add a custom layout."), 4000);
            return;
        }
        bool accepted = false;
        const auto name = QInputDialog::getItem(&window_, "Open Workspace", "Workspace", names, 0, false, &accepted);
        if (accepted) activate(name);
    });
    const auto ask_name = [this](QString title) {
        bool accepted = false;
        const auto name = QInputDialog::getText(&window_, title, "Name", QLineEdit::Normal, {}, &accepted);
        return accepted ? name.trimmed() : QString{};
    };
    add("workspace.save_as", "Save Workspace As…", [this, ask_name] {
        const auto name = ask_name("Save Workspace As");
        if (!name.isEmpty() && !save_as(name))
            window_.statusBar()->showMessage(QStringLiteral("That workspace name is already in use."), 4000);
    });
    add("workspace.rename_custom", "Rename Custom Workspace…", [this, ask_name] {
        if (presets.contains(active_)) return;
        const auto name = ask_name("Rename Workspace");
        if (!name.isEmpty() && !rename_custom(name))
            window_.statusBar()->showMessage(QStringLiteral("That workspace name is already in use."), 4000);
    });
    auto* corners = menu->addMenu("Animation Dock Width");
    corners->setObjectName(QStringLiteral("dynamo.workspace-menu.animation-dock-width"));
    auto* full = corners->addAction("Full window");
    auto* viewport_only = corners->addAction("Under viewport");
    for (auto* option : {full, viewport_only}) option->setCheckable(true);
    QObject::connect(corners, &QMenu::aboutToShow, &window_, [this, full, viewport_only] {
        const bool under_viewport = window_.corner(Qt::BottomRightCorner) == Qt::RightDockWidgetArea;
        full->setChecked(!under_viewport);
        viewport_only->setChecked(under_viewport);
    });
    for (const auto& [option, area] : {std::pair{full, Qt::BottomDockWidgetArea},
                                      {viewport_only, Qt::RightDockWidgetArea}}) {
        QObject::connect(option, &QAction::triggered, &window_, [this, area] {
            if (!maximized_layout_.isEmpty()) maximize_viewport();
            window_.setCorner(Qt::BottomRightCorner, area);
            layouts_[active_] = current_layout();
            persist();
        });
    }
    add("workspace.reset", "Restore Default Layout", [this] { reset(); });
    add("workspace.maximize_viewport", "Toggle Viewport Focus", [this] { maximize_viewport(); }, false);
    static constexpr const char* presets_group[] = {
        "workspace.rigging", "workspace.animation", "workspace.mesh_editing", "workspace.weight_painting",
        "workspace.deformation", "workspace.rig_controls"};
    static constexpr const char* custom_group[] = {
        "workspace.open_custom", "workspace.save_as", "workspace.rename_custom", "workspace.reset"};
    const std::array workspace_sections{
        ui::MenuSection{"Presets", "dynamo.workspace-menu.presets", presets_group},
        ui::MenuSection{"Custom", "dynamo.workspace-menu.custom", custom_group}};
    ui::organize_menu(*menu, std::span<const char* const>{}, std::span{workspace_sections});

    build_panels(actions);
    if (auto* views = window_.findChild<QMenu*>(QStringLiteral("dynamo.views")))
        extension_panels_ = std::make_unique<ExtensionPanels>(window_, *views);
    const auto preferences = read_display_preferences(settings_);
    viewport_.set_display_preferences(preferences);
    sync_display_controls();
    viewport_.on_display_preferences_changed([this] { sync_display_controls(); });
    load_mode();
}

Workspaces::~Workspaces() {
    viewport_.on_display_preferences_changed({});
    persist();
    settings_.sync();
}

bool Workspaces::restore(const QByteArray& layout) {
    if (layout.isEmpty()) return false;
    const auto previous = window_.saveState(layout_version);
    const bool active_before = QApplication::activeWindow() == &window_;
    if (window_.restoreState(layout, layout_version)) {
        // Restoring a floating dock can give its native window activation; keep keyboard focus with the editor.
        if (active_before && QApplication::activeWindow() != &window_) {
            window_.activateWindow();
            window_.raise();
            QCoreApplication::processEvents();
        }
        return true;
    }
    window_.restoreState(previous, layout_version);
    return false;
}

QByteArray Workspaces::current_layout() const {
    if (!pre_minimize_layout_.isEmpty()) return pre_minimize_layout_;
    return maximized_layout_.isEmpty() ? window_.saveState(layout_version) : maximized_layout_;
}

void Workspaces::set_main_window_minimized(bool minimized) {
    if (minimized) {
        for (auto* dock : window_.findChildren<QDockWidget*>(QString{}, Qt::FindDirectChildrenOnly)) {
            if (dock->isFloating() && !dock->isHidden()) suspended_docks_.append({dock, dock->geometry()});
        }
        if (suspended_docks_.isEmpty()) return;
        pre_minimize_layout_ = current_layout();
        for (const auto& [dock, geometry] : suspended_docks_)
            if (dock) dock->hide();
        return;
    }
    const auto docks = std::exchange(suspended_docks_, {});
    pre_minimize_layout_.clear();
    for (const auto& [dock, geometry] : docks) {
        if (!dock || !dock->isFloating()) continue;
        dock->setGeometry(geometry);
        dock->show();
    }
}

void Workspaces::build_panels(input::ActionRegistry& actions) {
    const auto short_label = [](const QString& id) -> QString {
        static const QMap<QString, QString> labels{
            {"animation.mode", QStringLiteral("Setup")},
            {"tool.translate", QStringLiteral("Move")},
            {"tool.rotate", QStringLiteral("Rotate")},
            {"tool.scale", QStringLiteral("Scale")},
            {"tool.shear", QStringLiteral("Shear")},
            {"tool.create", QStringLiteral("Create")},
            {"mesh.viewport_vertices", QStringLiteral("Vertices")},
            {"mesh.viewport_edges", QStringLiteral("Edges")},
            {"mesh.viewport_faces", QStringLiteral("Faces")},
            {"mesh.viewport_uv", QStringLiteral("UV")},
            {"mesh.viewport_split", QStringLiteral("Split Edge")},
            {"tool.weights", QStringLiteral("Weights")},
            {"mesh.viewport_warp", QStringLiteral("Warp")},
            {"animation.play_forward", QStringLiteral("Play")},
            {"workspace.maximize_viewport", QStringLiteral("Focus View")},
            {"viewport.frame_all", QStringLiteral("Zoom To Fit")},
            {"viewport.zoom_100", QStringLiteral("100%")},
            {"viewport.frame_selection", QStringLiteral("Frame Selection")},
            {"viewport.flip_horizontal", QStringLiteral("Flip Horizontally")},
            {"viewport.reload_images", QStringLiteral("Reload Images")},
        };
        const auto found = labels.constFind(id);
        return found == labels.constEnd() ? id : found.value();
    };
    const auto make_button = [&](QWidget& parent, const QString& id) -> QToolButton* {
        const auto found = actions.actions().find(id);
        if (found == actions.actions().end()) return nullptr;
        auto* button = new QToolButton(&parent);
        const bool mode = id == QStringLiteral("animation.mode");
        button->setObjectName(mode ? QStringLiteral("dynamo.mode-button")
                                   : QStringLiteral("dynamo.tool.") + id);
        button->setProperty("actionId", id);
        const auto visible_label = short_label(id);
        const auto full_label = found->second.label;
        button->setText(visible_label);
        button->setToolTip(full_label);
        // Keep the visible label in the accessible name so voice control can address the button.
        button->setAccessibleName(mode ? full_label : visible_label);
        button->setAccessibleDescription(full_label);
        button->setToolButtonStyle(Qt::ToolButtonTextOnly);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        button->setMinimumHeight(22);
        button->setFocusPolicy(Qt::StrongFocus);
        auto* action = new QAction(visible_label, button);
        action->setToolTip(full_label);
        if (mode) action->setCheckable(true);
        actions.bind(*action, id);
        button->setDefaultAction(action);
        toolbar_actions_.insert(id, action);
        tool_widgets_.insert(id, button);
        if (mode) mode_button_ = button;
        return button;
    };

    tools_dock_ = new QDockWidget(QStringLiteral("Tools"), &window_);
    tools_dock_->setObjectName(QStringLiteral("toolsPanel"));
    tools_dock_->setTitleBarWidget(new DockTabHeader(window_, *tools_dock_));
    auto* tools_scroll = new QScrollArea(tools_dock_);
    tools_scroll->setObjectName(QStringLiteral("dynamoToolsScroll"));
    tools_scroll->setWidgetResizable(true);
    tools_scroll->setFrameShape(QFrame::NoFrame);
    tools_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* tools_content = new QWidget(tools_scroll);
    tools_content->setObjectName(QStringLiteral("dynamoToolsContent"));
    auto* tools_layout = new QVBoxLayout(tools_content);
    tools_layout->setContentsMargins(6, 5, 6, 5);
    tools_layout->setSpacing(2);
    const auto section = [&](const char* key, const char* title) {
        auto* label = new QLabel(QString::fromLatin1(title), tools_content);
        label->setObjectName(QStringLiteral("dynamoPanelSection"));
        label->setAccessibleName(QString::fromLatin1(title) + QStringLiteral(" tools"));
        tools_layout->addWidget(label);
        tool_sections_.insert(QString::fromLatin1(key), label);
        section_actions_.insert(QString::fromLatin1(key), {});
        auto* grid = new QGridLayout;
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setHorizontalSpacing(4);
        grid->setVerticalSpacing(2);
        tools_layout->addLayout(grid);
        return grid;
    };
    const auto section_row = [&](const char* key, const char* title) {
        auto* label = new QLabel(QString::fromLatin1(title), tools_content);
        label->setObjectName(QStringLiteral("dynamoPanelSection"));
        label->setAccessibleName(QString::fromLatin1(title) + QStringLiteral(" tools"));
        label->setFixedWidth(58);
        label->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        tool_sections_.insert(QString::fromLatin1(key), label);
        section_actions_.insert(QString::fromLatin1(key), {});
        auto* row = new QHBoxLayout;
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(4);
        row->addWidget(label);
        tools_layout->addLayout(row);
        return row;
    };
    std::vector<QWidget*> tool_focus_order;
    const auto place = [&](QGridLayout* grid, const char* section_key, const char* id, int row, int column,
                           int span = 1) {
        auto* button = make_button(*tools_content, QString::fromLatin1(id));
        if (!button) return;
        button->setProperty("panelSection", QString::fromLatin1(section_key));
        grid->addWidget(button, row, column, 1, span);
        section_actions_[QString::fromLatin1(section_key)].append(QString::fromLatin1(id));
        tool_focus_order.push_back(button);
    };
    const auto place_row = [&](QHBoxLayout* row, const char* section_key, const char* id) {
        auto* button = make_button(*tools_content, QString::fromLatin1(id));
        if (!button) return;
        button->setProperty("panelSection", QString::fromLatin1(section_key));
        row->addWidget(button, 1);
        section_actions_[QString::fromLatin1(section_key)].append(QString::fromLatin1(id));
        tool_focus_order.push_back(button);
    };
    auto* mode_row = section_row("mode", "Mode");
    place_row(mode_row, "mode", "animation.mode");
    authoring_context_ = new AuthoringContextLabel(tools_content);
    tools_layout->addWidget(authoring_context_);
    tool_guidance_ = new AuthoringContextLabel(tools_content);
    tool_guidance_->setObjectName("dynamo.tool-guidance");
    tools_layout->addWidget(tool_guidance_);
    set_authoring_context(QStringLiteral("No rig selected"));
    auto* transform_grid = section("transform", "Transform");
    place(transform_grid, "transform", "tool.translate", 0, 0);
    place(transform_grid, "transform", "tool.rotate", 0, 1);
    place(transform_grid, "transform", "tool.scale", 1, 0);
    place(transform_grid, "transform", "tool.shear", 1, 1);
    place(transform_grid, "transform", "tool.create", 2, 0, 2);
    auto* mesh_grid = section("mesh", "Mesh");
    mesh_grid_ = mesh_grid;
    place(mesh_grid, "mesh", "mesh.viewport_vertices", 0, 0);
    place(mesh_grid, "mesh", "mesh.viewport_edges", 0, 1);
    place(mesh_grid, "mesh", "mesh.viewport_faces", 1, 0);
    place(mesh_grid, "mesh", "mesh.viewport_uv", 1, 1);
    place(mesh_grid, "mesh", "mesh.viewport_split", 2, 0);
    place(mesh_grid, "mesh", "mesh.viewport_warp", 2, 1);
    auto* paint_row = section_row("paint", "Paint");
    place_row(paint_row, "paint", "tool.weights");
    auto* view_grid = section("view", "View");
    place(view_grid, "view", "animation.play_forward", 0, 0);
    place(view_grid, "view", "workspace.maximize_viewport", 0, 1);
    for (auto* action : toolbar_actions_)
        QObject::connect(action, &QAction::enabledChanged, tools_content, [this] { update_tool_guidance(); });
    tools_layout->addStretch(1);
    tools_scroll->setWidget(tools_content);
    tools_dock_->setWidget(tools_scroll);
    for (std::size_t i = 1; i < tool_focus_order.size(); ++i)
        QWidget::setTabOrder(tool_focus_order[i - 1], tool_focus_order[i]);

    viewport_dock_ = new QDockWidget(QStringLiteral("Viewport"), &window_);
    viewport_dock_->setObjectName(QStringLiteral("viewportPanel"));
    viewport_dock_->setTitleBarWidget(new DockTabHeader(window_, *viewport_dock_));
    auto* display_content = new QWidget(viewport_dock_);
    display_content->setObjectName(QStringLiteral("dynamoViewportPanelContent"));
    auto* display_layout = new QVBoxLayout(display_content);
    display_layout->setContentsMargins(8, 8, 8, 8);
    display_layout->setSpacing(6);
    auto* display_heading = new QLabel(QStringLiteral("Display"), display_content);
    display_heading->setObjectName(QStringLiteral("dynamoPanelSection"));
    display_layout->addWidget(display_heading);
    for (std::size_t i = 0; i < display_options.size(); ++i) {
        const auto& option = display_options[i];
        auto* box = new QCheckBox(QString::fromLatin1(option.label), display_content);
        box->setObjectName(QStringLiteral("dynamo.viewport-panel.") + QString::fromLatin1(option.key));
        box->setAccessibleName(QString::fromLatin1(option.label));
        box->setFocusPolicy(Qt::StrongFocus);
        display_checks_[i] = box;
        QObject::connect(box, &QCheckBox::clicked, &window_, [this, i] {
            if (actions_) static_cast<void>(actions_->invoke(QString::fromLatin1(display_option_actions[i])));
            write_display_preferences(settings_, viewport_.display_preferences());
            sync_display_controls();
        });
        display_layout->addWidget(box);
    }
    auto* reset = new QPushButton(QStringLiteral("Restore Defaults"), display_content);
    reset->setObjectName(QStringLiteral("dynamo.viewport-panel.reset"));
    reset->setAccessibleName(QStringLiteral("Restore Defaults"));
    reset->setAccessibleDescription(QStringLiteral("Restore viewport display defaults"));
    reset->setToolTip(QStringLiteral("Restore viewport display defaults"));
    reset->setFocusPolicy(Qt::StrongFocus);
    QObject::connect(reset, &QPushButton::clicked, &window_, [this] {
        const DisplayPreferences defaults;
        viewport_.set_display_preferences(defaults);
        write_display_preferences(settings_, defaults);
        sync_display_controls();
        window_.statusBar()->showMessage(QStringLiteral("Viewport display preferences restored to defaults"), 3000);
    });
    display_layout->addWidget(reset);
    auto* view_heading = new QLabel(QStringLiteral("View"), display_content);
    view_heading->setObjectName(QStringLiteral("dynamoPanelSection"));
    display_layout->addWidget(view_heading);
    auto* quick = new QGridLayout;
    quick->setContentsMargins(0, 0, 0, 0);
    quick->setHorizontalSpacing(4);
    quick->setVerticalSpacing(4);
    int quick_index = 0;
    std::vector<QWidget*> quick_focus_order;
    for (const auto* id : {"viewport.frame_all", "viewport.zoom_100", "viewport.frame_selection",
                           "viewport.flip_horizontal", "viewport.reload_images"}) {
        auto* button = make_button(*display_content, QString::fromLatin1(id));
        if (!button) continue;
        // Quick view actions are momentary commands, not checkable tool modes.
        quick->addWidget(button, quick_index / 2, quick_index % 2);
        quick_focus_order.push_back(button);
        ++quick_index;
    }
    display_layout->addLayout(quick);
    display_layout->addStretch(1);
    viewport_dock_->setWidget(display_content);
    std::vector<QWidget*> viewport_focus_order;
    for (auto* box : display_checks_)
        if (box) viewport_focus_order.push_back(box);
    viewport_focus_order.push_back(reset);
    viewport_focus_order.insert(viewport_focus_order.end(), quick_focus_order.begin(), quick_focus_order.end());
    for (std::size_t i = 1; i < viewport_focus_order.size(); ++i)
        QWidget::setTabOrder(viewport_focus_order[i - 1], viewport_focus_order[i]);
    QObject::connect(viewport_dock_, &QDockWidget::visibilityChanged, &window_, [this](bool visible) {
        if (visible) sync_display_controls();
    });
}

void Workspaces::sync_display_controls() {
    const auto preferences = viewport_.display_preferences();
    for (std::size_t i = 0; i < display_checks_.size(); ++i) {
        auto* box = display_checks_[i];
        if (!box) continue;
        const QSignalBlocker blocker(box);
        box->setChecked(preferences.*display_options[i].field);
    }
}

void Workspaces::sync_panels() {
    sync_display_controls();
    update_toolbar();
}

void Workspaces::sync_shortcut_hints(const input::ShortcutManager& shortcuts) {
    if (!actions_) return;
    for (auto it = tool_widgets_.cbegin(); it != tool_widgets_.cend(); ++it) {
        const auto found = actions_->actions().find(it.key());
        if (found == actions_->actions().end()) continue;
        const auto label = found->second.label;
        const auto hint = shortcuts.binding_text(it.key());
        const auto tooltip = hint.isEmpty() ? label : label + QStringLiteral(" · ") + hint;
        const auto description = hint.isEmpty() ? label : label + QStringLiteral(". Shortcut: ") + hint;
        const bool mode = it.key() == QStringLiteral("animation.mode");
        if (auto* button = qobject_cast<QToolButton*>(it.value())) {
            if (!mode) button->setToolTip(tooltip);
            button->setAccessibleDescription(description);
        }
        if (auto* action = toolbar_actions_.value(it.key()); action && !mode) action->setToolTip(tooltip);
    }
    update_tool_guidance();
    for (std::size_t i = 0; i < display_checks_.size(); ++i) {
        auto* box = display_checks_[i];
        if (!box) continue;
        const auto id = QString::fromLatin1(display_option_actions[i]);
        const auto label = QString::fromLatin1(display_options[i].label);
        const auto hint = shortcuts.binding_text(id);
        box->setToolTip(hint.isEmpty() ? label : label + QStringLiteral(" · ") + hint);
        box->setAccessibleDescription(hint.isEmpty() ? QStringLiteral("Viewport display option.")
                                                     : QStringLiteral("Viewport display option. Shortcut: ") + hint);
    }
}

void Workspaces::apply_default(const QString& name) {
    for (auto* dock : docks_) {
        dock->setFloating(false);
        window_.removeDockWidget(dock);
    }
    auto* tools = tools_dock_;
    auto* viewport_panel = viewport_dock_;
    if (tools) {
        tools->setFloating(false);
        window_.removeDockWidget(tools);
    }
    if (viewport_panel) {
        viewport_panel->setFloating(false);
        window_.removeDockWidget(viewport_panel);
    }
    auto* console = window_.findChild<QDockWidget*>("pythonConsole");
    if (console) {
        console->setFloating(false);
        window_.removeDockWidget(console);
    }
    auto* diagnostics = window_.findChild<QDockWidget*>("diagnostics");
    if (diagnostics) {
        diagnostics->setFloating(false);
        window_.removeDockWidget(diagnostics);
    }

    // Stable spatial identity: panels keep their side and order across every preset and mode.
    if (tools) window_.addDockWidget(Qt::LeftDockWidgetArea, tools);
    window_.addDockWidget(Qt::LeftDockWidgetArea, docks_[0]);
    if (tools) window_.splitDockWidget(tools, docks_[0], Qt::Vertical);

    window_.addDockWidget(Qt::RightDockWidgetArea, docks_[1]);
    if (viewport_panel) {
        window_.addDockWidget(Qt::RightDockWidgetArea, viewport_panel);
        window_.splitDockWidget(docks_[1], viewport_panel, Qt::Vertical);
    }
    window_.addDockWidget(Qt::RightDockWidgetArea, docks_[3]);
    if (viewport_panel) window_.tabifyDockWidget(viewport_panel, docks_[3]);

    window_.addDockWidget(Qt::BottomDockWidgetArea, docks_[2]);
    if (console) {
        window_.addDockWidget(Qt::BottomDockWidgetArea, console);
        window_.tabifyDockWidget(docks_[2], console);
        console->setVisible(name == "Animation");
    }
    if (diagnostics) {
        window_.addDockWidget(Qt::BottomDockWidgetArea, diagnostics);
        window_.tabifyDockWidget(docks_[2], diagnostics);
        diagnostics->hide();
    }
    window_.setCorner(Qt::BottomRightCorner, Qt::BottomDockWidgetArea);

    // Presets choose which panels are shown and raised; they never move a panel to another side.
    docks_[0]->setVisible(true);
    docks_[1]->setVisible(true);
    docks_[2]->setVisible(name == "Animation" || name == "Deformation");
    docks_[3]->setVisible(name == "Rig Controls");
    if (tools) tools->setVisible(true);
    if (viewport_panel) viewport_panel->setVisible(true);
    if (diagnostics) diagnostics->hide();
    if (!docks_[3]->isHidden()) docks_[3]->raise();
    else if (!docks_[2]->isHidden()) docks_[2]->raise();
    else if (viewport_panel) viewport_panel->raise();

    // Size hints apply only to presets and Reset. Qt restores saved layouts independently.
    const int height = std::max(window_.height(), 560);
    window_.resizeDocks({docks_[0]}, {280}, Qt::Horizontal);
    window_.resizeDocks({docks_[1]}, {320}, Qt::Horizontal);
    if (viewport_panel)
        window_.resizeDocks({docks_[1], viewport_panel}, {height * 3 / 5, height * 2 / 5}, Qt::Vertical);
    if (!docks_[2]->isHidden()) window_.resizeDocks({docks_[2]}, {animate_ ? 240 : 220}, Qt::Vertical);
    if (tools) {
        auto* content = static_cast<QScrollArea*>(tools->widget())->widget();
        // Reserve one guidance line even when the current selection needs no hint.
        const int spare = tool_guidance_->isHidden() ? tool_guidance_->sizeHint().height() + 2 : 0;
        const int target = tools->titleBarWidget()->sizeHint().height() +
                           content->layout()->sizeHint().height() + spare;
        window_.layout()->activate();
        const int available = tools->height() + docks_[0]->height();
        window_.resizeDocks({tools, docks_[0]}, {target, std::max(1, available - target)}, Qt::Vertical);
    }
}

bool Workspaces::activate(const QString& name) {
    if (!presets.contains(name) && !layouts_.contains(name)) return false;
    if (!active_.isEmpty()) layouts_[active_] = current_layout();
    maximized_layout_.clear();
    active_ = name;
    update_toolbar();
    if (!restore(layouts_.value(name))) apply_default(presets.contains(name) ? name : presets.front());
    window_.statusBar()->showMessage(QStringLiteral("Workspace — %1").arg(name), 2500);
    return true;
}

bool Workspaces::save_as(const QString& name) {
    if (name.isEmpty() || presets.contains(name) || layouts_.contains(name)) return false;
    layouts_.insert(name, current_layout());
    return activate(name);
}

bool Workspaces::rename_custom(const QString& name) {
    if (presets.contains(active_) || name.isEmpty() || presets.contains(name) || layouts_.contains(name))
        return false;
    layouts_.remove(active_);
    active_ = name;
    layouts_.insert(active_, current_layout());
    return true;
}

void Workspaces::reset() {
    maximized_layout_.clear();
    apply_default(presets.contains(active_) ? active_ : presets.front());
    layouts_[active_] = current_layout();
}

void Workspaces::maximize_viewport() {
    if (!maximized_layout_.isEmpty()) {
        restore(maximized_layout_);
        maximized_layout_.clear();
        return;
    }
    maximized_layout_ = window_.saveState(layout_version);
    for (auto* dock : window_.findChildren<QDockWidget*>()) dock->hide();
}

QString Workspaces::settings_key() const {
    return animate_ ? QStringLiteral("workspace/v2/animate/") : QStringLiteral("workspace/v1/");
}

void Workspaces::load_mode() {
    layouts_.clear();
    const auto saved = settings_.value(settings_key() + "layouts").toMap();
    for (auto it = saved.cbegin(); it != saved.cend(); ++it)
        if (const auto state = it.value().toByteArray(); !state.isEmpty())
            layouts_.insert(it.key(), state);
    const auto fallback = animate_ ? QStringLiteral("Animation") : presets.front();
    const auto start = settings_.value(settings_key() + "active", fallback).toString();
    if (!activate(start)) activate(fallback);
}

void Workspaces::switch_mode(bool animate) {
    if (animate == animate_) return;
    persist();
    active_.clear();
    animate_ = animate;
    load_mode();
    if (auto* mode = toolbar_actions_.value("animation.mode")) {
        mode->setText(animate ? QStringLiteral("Animate") : QStringLiteral("Setup"));
        if (mode->isCheckable()) mode->setChecked(animate);
    }
    set_authoring_context(authoring_context_ ? authoring_context_->text()
                                             : QStringLiteral("No rig selected"));
}

void Workspaces::set_authoring_context(const QString& context) {
    auto* action = toolbar_actions_.value("animation.mode");
    if (!action || !mode_button_ || !authoring_context_) return;
    const auto destination = animate_ ? QStringLiteral("Setup") : QStringLiteral("Animate");
    const auto accessible_name = QStringLiteral("%1. %2. Switch to %3.").arg(action->text(), context, destination);
    if (mode_button_->accessibleName() == accessible_name) return;

    authoring_context_->setText(context);
    authoring_context_->setAccessibleName(context);
    // Qt can expose a tooltip as an accessibility description. Keep arbitrary
    // project names literal, even if Qt would interpret them as rich text.
    authoring_context_->setAccessibleDescription(QStringLiteral("Switch to %1.").arg(destination));
    const auto tooltip = Qt::mightBeRichText(accessible_name)
        ? QStringLiteral("<p>%1</p>").arg(accessible_name.toHtmlEscaped()) : accessible_name;
    authoring_context_->setToolTip(tooltip);
    action->setToolTip(tooltip);
    mode_button_->setToolTip(tooltip);
    mode_button_->setAccessibleName(accessible_name);
}

void Workspaces::update_tool_guidance() {
    const auto disabled = [this](const char* id) {
        const auto* action = toolbar_actions_.value(QString::fromLatin1(id));
        return action && action->isVisible() && !action->isEnabled();
    };
    QString hint;
    if (disabled("mesh.viewport_warp"))
        hint = "Select a warp on a visible mesh.";
    else if (disabled("mesh.viewport_vertices"))
        hint = "Select a visible mesh attachment.";
    else if (disabled("tool.weights"))
        hint = animate_ ? "Switch to Setup to paint weights." : "Select a visible mesh to paint.";
    else if (disabled("mesh.viewport_uv") || disabled("mesh.viewport_split"))
        hint = animate_ ? "Switch to Setup for UV or Split." : "UV: one vertex. Split: one edge.";
    // Creation is a separate task. Do not direct an animator away from their clip.
    if (auto* create = tool_widgets_.value("tool.create")) {
        const auto base = toolbar_actions_.value("tool.create")->toolTip();
        const auto reason = animate_ ? QStringLiteral("Switch to Setup to create bones.")
                                     : QStringLiteral("Select a skeleton or parent bone.");
        const auto help = disabled("tool.create") ? base + QStringLiteral(". ") + reason : base;
        create->setToolTip(help);
        create->setAccessibleDescription(help);
        if (hint.isEmpty() && !animate_ && active_ == "Rigging" && disabled("tool.create"))
            hint = reason;
    }
    tool_guidance_->setText(hint);
    tool_guidance_->setToolTip(hint);
    tool_guidance_->setAccessibleName(hint);
    tool_guidance_->setVisible(!hint.isEmpty());
}

void Workspaces::update_toolbar() {
    const bool custom = !presets.contains(active_);
    const bool animation = active_ == "Animation";
    const bool mesh = active_ == "Mesh Editing";
    const bool weights = active_ == "Weight Painting";
    const bool deformation = active_ == "Deformation";
    const auto show = [&](const char* id, bool visible) {
        const auto key = QString::fromLatin1(id);
        if (auto* action = toolbar_actions_.value(key)) action->setVisible(visible || custom);
        if (auto* widget = tool_widgets_.value(key)) widget->setVisible(visible || custom);
    };
    show("tool.translate", !weights);
    show("tool.rotate", !mesh && !weights);
    show("tool.scale", !mesh && !weights);
    show("tool.shear", !mesh && !weights);
    show("mesh.viewport_vertices", mesh || deformation);
    show("mesh.viewport_edges", mesh);
    show("mesh.viewport_faces", mesh);
    show("mesh.viewport_uv", mesh);
    show("mesh.viewport_split", mesh);
    show("tool.weights", weights || mesh);
    show("mesh.viewport_warp", deformation);
    // In Deformation, use the otherwise hidden Edges cell beside Vertices.
    if (auto* warp = tool_widgets_.value("mesh.viewport_warp")) {
        mesh_grid_->removeWidget(warp);
        mesh_grid_->addWidget(warp, deformation ? 0 : 2, 1);
    }
    show("animation.play_forward", animation || deformation);
    for (auto it = tool_sections_.cbegin(); it != tool_sections_.cend(); ++it) {
        bool visible = custom;
        if (!custom) {
            for (const auto& id : section_actions_.value(it.key())) {
                const auto* action = toolbar_actions_.value(id);
                if (action && action->isVisible()) {
                    visible = true;
                    break;
                }
            }
        }
        if (auto* label = it.value()) label->setVisible(visible);
    }
    update_tool_guidance();
}


void Workspaces::persist() {
    if (active_.isEmpty()) return;
    layouts_[active_] = current_layout();
    QVariantMap state;
    for (auto it = layouts_.cbegin(); it != layouts_.cend(); ++it) state.insert(it.key(), it.value());
    settings_.setValue(settings_key() + "layouts", state);
    settings_.setValue(settings_key() + "active", active_);
}

bool Workspaces::capture_presets(Viewport& viewport, const QString& directory, const input::ActionRegistry& actions) {
    const QDir output(directory);
    QTemporaryDir temporary;
    if (directory.isEmpty() || !temporary.isValid() || !output.mkpath("."))
        return false;
    QStringList captures;
    if (!qEnvironmentVariableIsSet("DYNAMO_CAPTURE_MODE_VIEWS")) captures = presets;
    captures.append({"Setup Mode", "Animate Mode"});
    for (const auto& name : captures) {
        if (name == "Setup Mode") {
            if (!activate("Rigging")) return false;
        } else if (name == "Animate Mode") {
            if (!actions.invoke("animation.mode")) return false;
        } else if (!activate(name)) return false;
        if (qEnvironmentVariableIsSet("DYNAMO_CAPTURE_INSPECTOR")) {
            window_.resize(1050, 820);
            window_.resizeDocks({docks_[0], docks_[1]}, {180, 440}, Qt::Vertical);
            for (const auto id : viewport.document().traversal()) {
                const auto record = viewport.document().object(id);
                if (record && std::holds_alternative<BoneDefinition>(record->rig)) {
                    viewport.select_object(id);
                    break;
                }
            }
        }
        const auto original_corner = window_.corner(Qt::BottomRightCorner);
        const auto restore_corner = qScopeGuard([&] { window_.setCorner(Qt::BottomRightCorner, original_corner); });
        if (name == "Animate Mode") {
            const auto corner = qEnvironmentVariable("DYNAMO_CAPTURE_ANIMATION_CORNER");
            if (corner == "viewport" || corner == "full") {
                window_.setCorner(Qt::BottomRightCorner, corner == "viewport" ? Qt::RightDockWidgetArea
                                                                               : Qt::BottomDockWidgetArea);
                QCoreApplication::processEvents();
            }
        }
        const auto raw = temporary.filePath("viewport.png");
        QEventLoop loop;
        auto captured = std::make_shared<bool>(false);
        viewport.capture(raw, [guard = QPointer(&loop), captured](bool ok) {
            *captured = ok;
            if (guard) guard->quit();
        });
        QTimer::singleShot(4000, &loop, &QEventLoop::quit);
        loop.exec();
        if (!*captured) {
            qWarning() << "No viewport capture for workspace" << name;
            return false;
        }
        QFile capture(raw);
        if (!capture.open(QIODevice::ReadOnly)) return false;
        const auto bytes = capture.readAll();
        const auto pixels = render::decode_png({reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                                static_cast<std::size_t>(bytes.size())});
        auto shell = window_.grab();
        if (!pixels || shell.isNull()) {
            qWarning() << "Could not read captured workspace layers" << name;
            return false;
        }
        const QImage rendered(pixels->rgba.data(), static_cast<int>(pixels->width), static_cast<int>(pixels->height),
                              QImage::Format_RGBA8888);
        QPainter painter(&shell);
        painter.drawImage(window_.centralWidget()->geometry(), rendered);
        painter.end();
        const auto basename = name.toLower().replace(' ', '-');
        if (!save_workspace_image(shell, output.filePath(basename + ".png"))) return false;
        if (name == "Setup Mode" || name == "Animate Mode") {
            auto* views = window_.findChild<QMenu*>("dynamo.views");
            if (!views) return false;
            views->popup(window_.mapToGlobal(QPoint(20, 40)));
            QCoreApplication::processEvents();
            const auto menu_image = views->grab();
            views->hide();
            if (!save_workspace_image(menu_image, output.filePath(basename + "-views.png"))) {
                qWarning() << "Could not capture Views menu";
                return false;
            }
        }
    }
    return true;
}

bool Workspaces::exercise_views(Viewport& viewport, const input::ActionRegistry& actions, const input::ShortcutManager& shortcuts) {
    using namespace input;
    auto* menu = window_.findChild<QMenu*>("dynamo.views");
    if (!menu) return false;
    const auto item = [menu](const char* id) {
        return ui::find_menu_action(*menu, QString::fromLatin1(id));
    };
    const auto fail = [](int line) { qWarning() << "Views workflow failed" << line; return false; };
    auto* tree = item("view.tree");
    auto* graph = item("animation.show_graph");
    auto* dopesheet = item("animation.show_dopesheet");
    auto* animations = item("view.animations");
    auto* ghosting = item("animation.ghosting");
    const auto* animation_browser = window_.findChild<QDockWidget*>("animations");
    auto* tabs = docks_[2]->findChild<QTabWidget*>();
    if (!tree || !graph || !dopesheet || !animations || !ghosting || !animation_browser || !tabs)
        return fail(__LINE__);
    const auto* colors = item("view.slot_color");
    const auto* weights = item("mesh.show_weights");
    if (!colors || !weights || item("view.audio") || colors->isEnabled() || weights->isEnabled() ||
        actions.invoke("mesh.show_tools") || actions.invoke("animation.ghosting")) return fail(__LINE__);
    tree->trigger();
    if (tree->isChecked() != !docks_[0]->isHidden() || !actions.invoke("view.tree") ||
        tree->isChecked() != !docks_[0]->isHidden()) return fail(__LINE__);
    const QKeyEvent graph_key(QEvent::KeyPress, Qt::Key_G, Qt::AltModifier, "g");
    const auto* graph_binding = shortcuts.match(graph_key, InputContext::global);
    if (!graph_binding || graph_binding->id != "animation.show_graph" ||
        !actions.invoke(graph_binding->id) || !graph->isChecked() ||
        dopesheet->isChecked() || tabs->currentIndex() != 1) return fail(__LINE__);
    docks_[2]->setFloating(true);
    docks_[2]->hide();
    if (graph->isChecked() || !actions.invoke("animation.mode")) return fail(__LINE__);
    if (!actions.invoke("view.animations") || animations->isChecked() != !animation_browser->isHidden())
        return fail(__LINE__);
    if (!actions.invoke("view.playback") || docks_[2]->isHidden()) return fail(__LINE__);
    if (!actions.invoke("animation.ghosting") || !actions.invoke("animation.mode")) {
        qWarning() << "Animation mode restore action failed";
        return fail(__LINE__);
    }
    if (!docks_[2]->isFloating() || !docks_[2]->isHidden()) {
        qWarning() << "Animation after mode restore" << docks_[2]->isFloating() << docks_[2]->isHidden();
        return fail(__LINE__);
    }
    reset();
    if (docks_[2]->isFloating() || tree->isChecked() != !docks_[0]->isHidden()) return fail(__LINE__);
    if (!exercise_extension_panels()) return fail(__LINE__);
    auto& document = viewport.document();
    ObjectId bone;
    for (auto id : document.traversal()) {
        const auto row = document.object(id);
        if (row && std::holds_alternative<BoneDefinition>(row->rig)) {
            bone = id;
            break;
        }
    }
    if (!bone) return fail(__LINE__);
    const auto created = document.execute(CreateObject{"Views test slot", bone, {}, {}, SlotDefinition{}});
    if (!created) return fail(__LINE__);
    viewport.set_pose_mode(false);
    viewport.select_object(created->created_objects.front());
    const auto revision = document.revision();
    if (!colors->isEnabled() || !actions.invoke("view.slot_color") || docks_[1]->isHidden() ||
        !actions.invoke("animation.mode") || colors->isEnabled() ||
        actions.invoke("view.slot_color") || document.revision() != revision ||
        !actions.invoke("animation.mode")) return fail(__LINE__);
    viewport.new_project();
    actions.refresh_availability();
    if (colors->isEnabled() || weights->isEnabled() || !tree->isEnabled()) return fail(__LINE__);
    qInfo("Native Views verified menu state, selection gating, shortcuts, floating restore and reset");
    return true;
}

bool Workspaces::exercise_panels(const input::ActionRegistry& actions, const input::ShortcutManager& shortcuts) {
    const auto fail = [](int line) { qWarning() << "Panels workflow failed" << line; return false; };
    if (!tools_dock_ || !viewport_dock_ || !actions_) return fail(__LINE__);
    for (const auto& name : presets) {
        if (!activate(name)) return fail(__LINE__);
        if (tools_dock_->isHidden() || viewport_dock_->isHidden() || docks_[0]->isHidden() || docks_[1]->isHidden())
            return fail(__LINE__);
        if (window_.dockWidgetArea(tools_dock_) != Qt::LeftDockWidgetArea ||
            window_.dockWidgetArea(docks_[0]) != Qt::LeftDockWidgetArea ||
            window_.dockWidgetArea(docks_[1]) != Qt::RightDockWidgetArea ||
            window_.dockWidgetArea(viewport_dock_) != Qt::RightDockWidgetArea ||
            window_.dockWidgetArea(docks_[3]) != Qt::RightDockWidgetArea)
            return fail(__LINE__);
        const bool animation_expected = name == "Animation" || name == "Deformation";
        const bool rig_expected = name == "Rig Controls";
        if (docks_[2]->isHidden() == animation_expected) return fail(__LINE__);
        if (docks_[3]->isHidden() == rig_expected) return fail(__LINE__);
        if (rig_expected && !window_.tabifiedDockWidgets(viewport_dock_).contains(docks_[3]))
            return fail(__LINE__);
        if (tool_widgets_.size() != toolbar_actions_.size()) return fail(__LINE__);
        for (auto* action : toolbar_actions_)
            if (!action) return fail(__LINE__);
        for (auto* widget : tool_widgets_)
            if (!widget) return fail(__LINE__);
        const bool mesh = name == "Mesh Editing";
        const auto visible = [this](const char* id) {
            const auto* action = toolbar_actions_.value(QString::fromLatin1(id));
            const auto* widget = tool_widgets_.value(QString::fromLatin1(id));
            return action && widget && action->isVisible() && widget->isVisible();
        };
        if (visible("tool.rotate") != (!mesh && name != "Weight Painting")) return fail(__LINE__);
        if (mesh && !toolbar_actions_.value("mesh.viewport_vertices")->isEnabled() &&
            !tool_guidance_->text().contains("mesh")) return fail(__LINE__);
        if (visible("mesh.viewport_edges") != mesh) return fail(__LINE__);
        if (visible("mesh.viewport_warp") != (name == "Deformation")) return fail(__LINE__);
        if (name == "Deformation") {
            window_.layout()->activate();
            auto* warp = tool_widgets_.value("mesh.viewport_warp");
            auto* area = static_cast<QScrollArea*>(tools_dock_->widget())->viewport();
            if (window_.height() >= 800 && warp->mapTo(area, warp->rect().bottomLeft()).y() >= area->height())
                return fail(__LINE__);
        }
    }
    if (!activate("Rigging")) return fail(__LINE__);
    auto* grid_action = window_.findChild<QCheckBox*>("dynamo.viewport-panel.grid");
    auto* overlays = window_.findChild<QCheckBox*>("dynamo.viewport-panel.overlays");
    auto* reset = window_.findChild<QPushButton*>("dynamo.viewport-panel.reset");
    if (!grid_action || !overlays || !reset || display_checks_[0] != grid_action) return fail(__LINE__);
    const auto initial = viewport_.display_preferences();
    if (grid_action->isChecked() != initial.grid || overlays->isChecked() != initial.overlays) return fail(__LINE__);
    grid_action->click();
    if (viewport_.display_preferences().grid == initial.grid ||
        grid_action->isChecked() == initial.grid) return fail(__LINE__);
    if (!actions.invoke("viewport.grid") || viewport_.display_preferences().grid != initial.grid ||
        grid_action->isChecked() != initial.grid) return fail(__LINE__);
    static_cast<void>(actions.invoke("viewport.wireframe"));
    if (viewport_.display_preferences().wireframe == initial.wireframe ||
        display_checks_[4]->isChecked() != viewport_.display_preferences().wireframe) return fail(__LINE__);
    reset->click();
    if (viewport_.display_preferences().grid != DisplayPreferences{}.grid ||
        viewport_.display_preferences().wireframe != DisplayPreferences{}.wireframe ||
        grid_action->isChecked() != DisplayPreferences{}.grid ||
        !window_.statusBar()->currentMessage().contains(QStringLiteral("restored to defaults")))
        return fail(__LINE__);
    // Restore the state that the remaining smoke checks expect.
    viewport_.set_display_preferences(initial);
    write_display_preferences(settings_, initial);
    sync_display_controls();
    if (tools_dock_->isHidden()) {
        if (!actions.invoke("view.tools") || tools_dock_->isHidden()) return fail(__LINE__);
        if (!actions.invoke("view.tools") || !tools_dock_->isHidden()) return fail(__LINE__);
        if (!actions.invoke("view.tools")) return fail(__LINE__);
    } else {
        if (!actions.invoke("view.tools") || !tools_dock_->isHidden()) return fail(__LINE__);
        if (!actions.invoke("view.tools") || tools_dock_->isHidden()) return fail(__LINE__);
    }
    if (viewport_dock_->isHidden()) {
        if (!actions.invoke("view.viewport_display") || viewport_dock_->isHidden()) return fail(__LINE__);
        if (!actions.invoke("view.viewport_display") || !viewport_dock_->isHidden()) return fail(__LINE__);
        if (!actions.invoke("view.viewport_display")) return fail(__LINE__);
    } else {
        if (!actions.invoke("view.viewport_display") || !viewport_dock_->isHidden()) return fail(__LINE__);
        if (!actions.invoke("view.viewport_display") || viewport_dock_->isHidden()) return fail(__LINE__);
    }
    const auto menu_has = [&](const QString& name, const char* id) {
        auto* source = window_.findChild<QMenu*>(name);
        return source && ui::find_menu_action(*source, QString::fromLatin1(id));
    };
    if (window_.findChildren<QMenu*>("dynamo.settings-menu").size() != 1) return fail(__LINE__);
    auto* root = window_.findChild<QMenu*>("dynamo.main-menu");
    if (!root || !ui::find_menu_action(*root, "project.save") ||
        !ui::find_menu_action(*root, "settings.editor") ||
        !ui::find_menu_action(*root, "view.viewport_display")) return fail(__LINE__);
    for (auto* action : window_.menuBar()->actions())
        if (action->menu() && ui::find_menu_action(*action->menu(), "project.open")) return fail(__LINE__);
    for (const auto* id : {"tool.translate", "tool.create", "tool.weights", "mesh.viewport_vertices",
                           "mesh.viewport_split", "viewport.grid", "viewport.wireframe", "viewport.frame_all",
                           "viewport.zoom_100", "viewport.reload_images"})
        if (menu_has("dynamo.view-menu", id)) return fail(__LINE__);
    if (menu_has("dynamo.animation-menu", "animation.mode") || menu_has("dynamo.animation-menu", "animation.play_forward") ||
        menu_has("dynamo.workspace-menu", "workspace.maximize_viewport") || menu_has("dynamo.views", "viewport.overlays"))
        return fail(__LINE__);
    if (!menu_has("dynamo.settings-menu", "settings.viewport") || !menu_has("dynamo.settings-menu", "settings.shortcuts") ||
        !menu_has("dynamo.views", "view.tools") || !menu_has("dynamo.views", "view.viewport_display"))
        return fail(__LINE__);
    auto* animation_menu = window_.findChild<QMenu*>("dynamo.animation-menu");
    if (!animation_menu) return fail(__LINE__);
    QStringList animation_sections;
    bool new_animation_at_top = false;
    int animation_entries = 0;
    for (auto* item : animation_menu->actions()) {
        if (item->isSeparator()) continue;
        if (auto* section = item->menu()) {
            animation_sections.append(item->text());
            if (section->objectName().isEmpty()) return fail(__LINE__);
            bool has_entry = false;
            for (auto* entry : section->actions()) {
                if (entry->isSeparator()) continue;
                if (entry->data().toString().isEmpty()) return fail(__LINE__);
                has_entry = true;
                ++animation_entries;
            }
            if (!has_entry) return fail(__LINE__);
        } else {
            if (item->data().toString() != "animation.create") return fail(__LINE__);
            new_animation_at_top = true;
        }
    }
    if (!new_animation_at_top || animation_entries != 73 ||
        animation_sections != QStringList{"Playback", "Keying", "Keys", "Clip", "Audio", "Timeline"})
        return fail(__LINE__);
    const auto animation_section_has = [&](const QString& title, const char* id) {
        for (auto* item : animation_menu->actions()) {
            if (!item->menu() || item->text() != title) continue;
            for (auto* entry : item->menu()->actions())
                if (entry->data().toString() == QLatin1String(id)) return true;
        }
        return false;
    };
    for (const auto& [section, id] : {
             std::pair{"Playback", "animation.play_reverse"}, {"Playback", "animation.next_frame"},
             {"Playback", "animation.repeat"}, {"Keying", "animation.auto_key"},
             {"Keying", "animation.key_selected"}, {"Keying", "animation.add_property"},
             {"Keys", "animation.copy_keys"}, {"Keys", "animation.interpolation.bezier"},
             {"Keys", "animation.scale_time"}, {"Clip", "animation.duration"},
             {"Clip", "animation.events"}, {"Clip", "animation.ghosting"},
             {"Audio", "animation.audio_import"}, {"Audio", "animation.audio_export"},
             {"Timeline", "animation.show_graph"}, {"Timeline", "animation.expand_all"},
             {"Timeline", "animation.timing_adjust"}})
        if (!animation_section_has(QString::fromLatin1(section), id)) return fail(__LINE__);
    const auto check_menu_structure = [&](const char* object_name, const QStringList& expected_direct,
                                          const QStringList& expected_sections,
                                          const std::vector<int>& expected_counts) {
        auto* menu = window_.findChild<QMenu*>(QString::fromLatin1(object_name));
        if (!menu) return false;
        QStringList direct;
        QStringList sections;
        std::vector<int> counts;
        for (auto* item : menu->actions()) {
            if (item->isSeparator()) continue;
            if (auto* submenu = item->menu()) {
                sections.append(item->text());
                int count = 0;
                for (auto* entry : submenu->actions())
                    if (!entry->isSeparator()) ++count;
                counts.push_back(count);
            } else {
                const auto id = item->data().toString();
                if (id.isEmpty()) return false;
                direct.append(id);
            }
        }
        return direct == expected_direct && sections == expected_sections && counts == expected_counts;
    };
    const auto menu_section = [&](const char* object_name, const char* id) -> QString {
        auto* menu = window_.findChild<QMenu*>(QString::fromLatin1(object_name));
        if (!menu) return {};
        auto* action = ui::find_menu_action(*menu, QString::fromLatin1(id));
        auto* owner = action ? ui::owning_menu(*menu, action) : nullptr;
        return owner == menu ? QStringLiteral("<root>") : owner ? owner->title() : QString{};
    };
    const auto in_section = [&](const char* object_name, const QString& section, const char* id) {
        return menu_section(object_name, id) == section;
    };
    QStringList file_sections{"Project", "Recent and Welcome", "Import and Merge", "Export and Preview"};
    std::vector<int> file_counts{3, 2, 3, 3};
#ifdef FOUNDATION_PYTHON
    file_sections.append("Scripting");
    file_counts.push_back(1);
#endif
    if (!check_menu_structure("dynamo.file-menu",
            {"project.new", "project.open", "project.save", "project.save_as"},
            file_sections, file_counts) ||
        !in_section("dynamo.file-menu", "Project", "project.recover") ||
        !in_section("dynamo.file-menu", "Recent and Welcome", "project.welcome") ||
        !in_section("dynamo.file-menu", "Import and Merge", "project.merge") ||
        !in_section("dynamo.file-menu", "Export and Preview", "project.png_export") ||
        !in_section("dynamo.file-menu", "Project", "project.open_browse"))
        return fail(__LINE__);
    if (!check_menu_structure("dynamo.view-menu", {"history.undo", "history.redo"},
            {"Selection", "Tools", "Mesh", "Deformation", "Weights", "Viewport"}, {5, 9, 14, 18, 5, 4}) ||
        menu_section("dynamo.view-menu", "history.undo") != "<root>" ||
        !in_section("dynamo.view-menu", "Selection", "selection.manage_groups") ||
        !in_section("dynamo.view-menu", "Tools", "editor.tools.nudge_up_10") ||
        !in_section("dynamo.view-menu", "Mesh", "mesh.viewport_triangulate") ||
        !in_section("dynamo.view-menu", "Deformation", "ffd.soft.radius") ||
        !in_section("dynamo.view-menu", "Weights", "mesh.viewport_weight_add") ||
        !in_section("dynamo.view-menu", "Viewport", "viewport.demo"))
        return fail(__LINE__);
    if (!check_menu_structure("dynamo.rig-menu", {"rig.create", "rig.bone_create"},
            {"Bones and Objects", "Constraints", "Slots", "Attachments", "Skins", "Characters", "Pose"},
            {8, 6, 7, 15, 6, 13, 3}) ||
        !in_section("dynamo.rig-menu", "Bones and Objects", "selection.delete") ||
        !in_section("dynamo.rig-menu", "Constraints", "rig.constraint_configure") ||
        !in_section("dynamo.rig-menu", "Slots", "rig.draw_order") ||
        !in_section("dynamo.rig-menu", "Attachments", "rig.attachment_point") ||
        !in_section("dynamo.rig-menu", "Skins", "rig.skin_select") ||
        !in_section("dynamo.rig-menu", "Characters", "character.link") ||
        !in_section("dynamo.rig-menu", "Pose", "character.pose_mode"))
        return fail(__LINE__);
    if (!check_menu_structure("dynamo.mesh-menu", {"mesh.edit", "mesh.edit_character_weights"},
            {"Geometry", "Deformation and Controls", "Warp", "FFD"}, {4, 12, 5, 13}) ||
        !in_section("dynamo.mesh-menu", "Geometry", "mesh.show_tools") ||
        !in_section("dynamo.mesh-menu", "Deformation and Controls", "mesh.create_drive") ||
        !in_section("dynamo.mesh-menu", "Warp", "mesh.warp_targets") ||
        !in_section("dynamo.mesh-menu", "FFD", "ffd.soft.exponent"))
        return fail(__LINE__);
    if (!check_menu_structure("dynamo.workspace-menu", {}, {"Presets", "Custom", "Animation Dock Width"},
            {6, 4, 2}) ||
        !in_section("dynamo.workspace-menu", "Presets", "workspace.rigging") ||
        !in_section("dynamo.workspace-menu", "Custom", "workspace.reset"))
        return fail(__LINE__);
#ifdef FOUNDATION_PYTHON
    const std::vector<int> views_counts{7, 5, 6};
#else
    const std::vector<int> views_counts{6, 5, 6};
#endif
    if (!check_menu_structure("dynamo.views", {}, {"Docks", "Panels", "Animation"}, views_counts) ||
        !in_section("dynamo.views", "Docks", "view.viewport_display") ||
        !in_section("dynamo.views", "Panels", "mesh.show_tools") ||
        !in_section("dynamo.views", "Animation", "animation.show_dopesheet"))
        return fail(__LINE__);
    auto* move_button = qobject_cast<QToolButton*>(tool_widgets_.value(QStringLiteral("tool.translate")));
    auto* mode_button = qobject_cast<QToolButton*>(tool_widgets_.value(QStringLiteral("animation.mode")));
    auto* reset_button = window_.findChild<QPushButton*>("dynamo.viewport-panel.reset");
    if (!move_button || !mode_button || !reset_button) return fail(__LINE__);
    auto* rotate = toolbar_actions_.value("tool.rotate");
    if (!rotate || !actions.invoke("tool.translate") || !move_button->isChecked()) return fail(__LINE__);
    move_button->click();
    if (!move_button->isChecked() || !actions.invoke("tool.rotate") || !rotate->isChecked() ||
        move_button->isChecked() || !actions.invoke("tool.last") || rotate->isChecked() ||
        !move_button->isChecked()) return fail(__LINE__);
    if (move_button->accessibleName() != QStringLiteral("Move") ||
        move_button->accessibleDescription() != QStringLiteral("Translate. Shortcut: V") ||
        !move_button->toolTip().contains(QStringLiteral("Translate")) ||
        !move_button->toolTip().contains(QStringLiteral("V")) ||
        !mode_button->accessibleName().contains(QStringLiteral("Setup")) ||
        !mode_button->accessibleName().contains(QStringLiteral("Animate")) ||
        mode_button->accessibleDescription() != QStringLiteral("Setup / Animate. Shortcut: cmd + TAB") ||
        reset_button->accessibleName() != QStringLiteral("Restore Defaults") ||
        reset_button->accessibleDescription() != QStringLiteral("Restore viewport display defaults") ||
        !display_checks_[0]->accessibleDescription().startsWith(QStringLiteral("Viewport display option")))
        return fail(__LINE__);
    auto custom_profile = input::ShortcutProfile::import_text("--- Tools ---\nTranslate Tool: shift + V\n");
    if (!custom_profile.diagnostics.empty()) return fail(__LINE__);
    input::ShortcutManager custom_shortcuts(actions, custom_profile);
    sync_shortcut_hints(custom_shortcuts);
    if (move_button->accessibleDescription() != QStringLiteral("Translate. Shortcut: shift + V") ||
        !move_button->toolTip().contains(QStringLiteral("shift + V"))) return fail(__LINE__);
    sync_shortcut_hints(shortcuts);
    if (move_button->accessibleDescription() != QStringLiteral("Translate. Shortcut: V")) return fail(__LINE__);
    const auto send_tab = [](QWidget* target) {
        if (!target) return false;
        QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
        QApplication::sendEvent(target, &tab);
        QCoreApplication::processEvents();
        return true;
    };
    const auto focus_sequence = [&](QWidget* first, const std::vector<QWidget*>& expected) {
        if (!first || expected.empty() || expected.front() != first) return false;
        window_.activateWindow();
        if (QApplication::activeWindow() != &window_) {
            // The fixture sends Qt Tab events directly, so activate its host even when another app is in front.
            QT_WARNING_PUSH
            QT_WARNING_DISABLE_DEPRECATED
            QApplication::setActiveWindow(&window_);
            QT_WARNING_POP
        }
        QCoreApplication::processEvents();
        first->setFocus(Qt::TabFocusReason);
        QCoreApplication::processEvents();
        if (QApplication::focusWidget() != first) {
            qWarning() << "Panel focus seed mismatch" << first->objectName() << QApplication::focusWidget();
            return false;
        }
        for (std::size_t i = 1; i < expected.size(); ++i) {
            if (!send_tab(QApplication::focusWidget()) || QApplication::focusWidget() != expected[i]) {
                qWarning() << "Panel focus order mismatch at" << i << expected[i]->objectName()
                           << QApplication::focusWidget();
                return false;
            }
        }
        return true;
    };
    std::vector<QWidget*> tools_sequence;
    for (const auto* id : {"animation.mode", "tool.translate", "tool.rotate", "tool.scale", "tool.shear",
                           "tool.create", "workspace.maximize_viewport"}) {
        auto* widget = tool_widgets_.value(QString::fromLatin1(id));
        const auto* action = toolbar_actions_.value(QString::fromLatin1(id));
        if (!widget || !action) return fail(__LINE__);
        if (widget->isHidden() || !widget->isEnabled() || !action->isEnabled()) continue;
        tools_sequence.push_back(widget);
    }
    if (!focus_sequence(tools_sequence.front(), tools_sequence)) return fail(__LINE__);
    std::vector<QWidget*> viewport_sequence;
    for (auto* box : display_checks_)
        if (!box || box->isHidden() || !box->isEnabled()) return fail(__LINE__);
        else viewport_sequence.push_back(box);
    viewport_sequence.push_back(reset_button);
    for (const auto* id : {"viewport.frame_all", "viewport.zoom_100", "viewport.frame_selection",
                           "viewport.flip_horizontal", "viewport.reload_images"}) {
        auto* widget = tool_widgets_.value(QString::fromLatin1(id));
        const auto* action = toolbar_actions_.value(QString::fromLatin1(id));
        if (!widget || !action) return fail(__LINE__);
        if (widget->isHidden() || !widget->isEnabled() || !action->isEnabled()) continue;
        viewport_sequence.push_back(widget);
    }
    if (!focus_sequence(viewport_sequence.front(), viewport_sequence)) return fail(__LINE__);
    if (window_.centralWidget()) window_.centralWidget()->setFocus(Qt::OtherFocusReason);
    qInfo("Editor Tools and Viewport panels verified stable placement, action binding, preference sync, "
          "accessible labels, shortcut hints, keyboard order, reset feedback, menu deduplication and "
          "grouped top-level menus");
    return true;
}

bool Workspaces::exercise_extension_panels() {
    if (!extension_panels_ || !extension_panels_->exercise_contract()) return false;
    if (auto* views = window_.findChild<QMenu*>("dynamo.views")) {
        if (!views->findChild<QMenu*>("dynamo.views.extensions")) return false;
    }
    qInfo("Native future extension panel registration, duplicate guard, Views toggle, unregister and workspace isolation verified");
    return true;
}

bool Workspaces::exercise_restart(bool writing, const input::ActionRegistry& actions) {
    auto* tree = docks_[0]->findChild<QTreeWidget*>();
    const auto check = [](bool accepted, const char* phase) {
        if (!accepted) qWarning() << "Workspace restart assertion failed:" << phase;
        return accepted;
    };
    const auto inspector_evidence = qEnvironmentVariable("DYNAMO_INSPECTOR_DOCK_EVIDENCE");
    if (!inspector_evidence.isEmpty()) {
        const auto target_name = qEnvironmentVariable("DYNAMO_DOCK_HEADER_TARGET");
        auto* target = target_name.isEmpty() ? docks_[1] : window_.findChild<QDockWidget*>(target_name);
        if (!check(target, "target dock exists")) return false;
        const auto grouped_workspace = target->windowTitle() + " Group";
        const auto floating_workspace = target->windowTitle() + " Floating";
        const auto standalone_group = target->windowTitle() + " from Standalone";
        const auto standalone_edge = target->windowTitle() + " Standalone Edge";
        auto* animation = docks_[2];
        auto* console = window_.findChild<QDockWidget*>("pythonConsole");
        auto* anchor = target == animation ? docks_[1] : animation;
        auto* companion = target == console ? docks_[1] : console;
        auto* title = target->titleBarWidget();
        if (!check(console && title, "target and Console docks")) return false;
        const auto native_tabs = [&]() -> QTabBar* {
            for (auto* bar : window_.findChildren<QTabBar*>(QString{}, Qt::FindDirectChildrenOnly)) {
                QStringList names;
                for (int tab = 0; tab < bar->count(); ++tab) names.append(bar->tabText(tab));
                if (bar->isVisible() && names.contains(target->windowTitle()) &&
                    names.contains(anchor->windowTitle()) && names.contains(companion->windowTitle())) return bar;
            }
            return nullptr;
        };
        const std::array edge_workspaces{
            std::pair{Qt::LeftDockWidgetArea, QStringLiteral("Left")},
            std::pair{Qt::RightDockWidgetArea, QStringLiteral("Right")},
            std::pair{Qt::TopDockWidgetArea, QStringLiteral("Top")},
            std::pair{Qt::BottomDockWidgetArea, QStringLiteral("Bottom")}
        };
        const auto edge_workspace_name = [&](Qt::DockWidgetArea area, bool full) {
            const auto entry = std::ranges::find(edge_workspaces, area, &decltype(edge_workspaces)::value_type::first);
            return QStringLiteral("Inspector %1 %2").arg(entry->second, full ? "Full" : "Viewport");
        };
        const auto save_edge_workspace = [&](Qt::DockWidgetArea area, bool full) {
            return save_as(edge_workspace_name(area, full)) && activate("Rigging");
        };
        if (!writing && qEnvironmentVariable("DYNAMO_DOCK_GESTURE_LIVE") == "1") {
            for (auto* dock : {target, anchor, companion, docks_[0], docks_[3]}) {
                dock->setFloating(false);
                window_.removeDockWidget(dock);
            }
            window_.addDockWidget(Qt::BottomDockWidgetArea, anchor);
            window_.tabifyDockWidget(anchor, companion);
            window_.tabifyDockWidget(anchor, target);
            window_.addDockWidget(Qt::RightDockWidgetArea, docks_[0]);
            window_.tabifyDockWidget(docks_[0], docks_[3]);
            for (auto* dock : {target, anchor, companion, docks_[0], docks_[3]}) dock->show();
            docks_[0]->raise();
            if (qEnvironmentVariableIsSet("DYNAMO_DOCK_STANDALONE_LIVE")) {
                window_.removeDockWidget(target);
                window_.addDockWidget(Qt::LeftDockWidgetArea, target);
                target->show();
            }
            target->raise();
            return true;
        }
        if (!writing) {
            if (!check(active_ == grouped_workspace && !target->isFloating() &&
                       window_.tabifiedDockWidgets(target).contains(anchor) &&
                       window_.tabifiedDockWidgets(target).contains(companion), "cold group membership"))
                return false;
            QCoreApplication::processEvents();
            const auto* bar = native_tabs();
            if (!check(bar && bar->tabText(bar->currentIndex()) == target->windowTitle() &&
                       settings_.value("inspectorPilot/tabOrder").toStringList() ==
                           QStringList{bar->tabText(0), bar->tabText(1), bar->tabText(2)},
                       "cold active tab and order")) return false;
            if (!check(activate(floating_workspace) && target->isFloating(), "cold floating dock"))
                return false;
            QCoreApplication::processEvents();
            const auto expected = settings_.value("inspectorPilot/floatGeometry").toRect();
            if (target->geometry() != expected) {
                qWarning() << "Cold floating Inspector geometry expected" << expected << "actual" << target->geometry();
                return check(false, "cold floating placement");
            }
            if (settings_.value("inspectorPilot/standaloneDrops").toBool()) {
                auto* receiver = docks_[0];
                auto* peer = docks_[3];
                if (!check(activate(standalone_group) && !target->isFloating() &&
                           window_.tabifiedDockWidgets(receiver).contains(target) &&
                           window_.tabifiedDockWidgets(receiver).contains(peer),
                           "cold standalone-to-group workspace")) return false;
                if (!check(activate(standalone_edge), "activate cold standalone edge workspace")) return false;
                QCoreApplication::processEvents();
                if (!check(!target->isFloating() && window_.tabifiedDockWidgets(target).isEmpty() &&
                           window_.tabifiedDockWidgets(receiver).contains(peer) &&
                           target->geometry().center().x() > receiver->geometry().center().x(),
                           "cold standalone edge workspace")) return false;
                qInfo("Native standalone group and edge workspaces restored in separate process");
            }
            if (settings_.value("inspectorPilot/edgeWorkspaces").toBool()) {
                for (const auto& entry : edge_workspaces) {
                    const auto area = entry.first;
                    for (const bool full : {false, true}) {
                        const auto name = edge_workspace_name(area, full);
                        if (!check(activate(name), "activate saved edge workspace")) return false;
                        QCoreApplication::processEvents();
                        const bool side = area == Qt::LeftDockWidgetArea || area == Qt::RightDockWidgetArea;
                        const bool left = area == Qt::LeftDockWidgetArea;
                        const bool top = area == Qt::TopDockWidgetArea;
                        const auto bounds = target->geometry();
                        const auto reference = side ? anchor->geometry() : docks_[0]->geometry();
                        const bool corners = side
                            ? window_.corner(left ? Qt::BottomLeftCorner : Qt::BottomRightCorner) ==
                                (full ? area : Qt::BottomDockWidgetArea)
                            : window_.corner(top ? Qt::TopLeftCorner : Qt::BottomLeftCorner) ==
                                (full ? area : Qt::LeftDockWidgetArea) &&
                              window_.corner(top ? Qt::TopRightCorner : Qt::BottomRightCorner) ==
                                (full ? area : Qt::RightDockWidgetArea);
                        const bool extent = side
                            ? (full ? bounds.bottom() >= reference.bottom() - 1 &&
                                  (left ? bounds.right() < reference.left() : reference.right() < bounds.left())
                                    : bounds.bottom() < reference.top())
                            : (full ? bounds.right() >= reference.right() - 1 : bounds.right() < reference.left());
                        const auto* peer = side ? anchor : docks_[0];
                        if (!check(target->isVisible() && peer->isVisible() && !target->isFloating() &&
                                   window_.dockWidgetArea(target) == area &&
                                   window_.tabifiedDockWidgets(target).isEmpty() && corners && extent,
                                   "cold edge workspace preserves dock area and extent")) {
                            qWarning() << name << bounds << reference;
                            return false;
                        }
                        qInfo() << "Cold workspace restored" << name;
                    }
                }
            }
            qInfo("Native dock header cold workspace restores group, tab order, active tab and floating placement");
            return true;
        }
        const auto save_picture = [&](const QString& state, int width) {
            QCoreApplication::processEvents();
            if (target->width() != width) {
                qWarning() << "Inspector screenshot width" << state << target->width() << "expected" << width;
                return false;
            }
            QPixmap picture;
            if (auto* bar = native_tabs(); state == "grouped" && bar) {
                const auto origin = target->mapTo(&window_, QPoint{});
                const auto top = bar->mapTo(&window_, QPoint{}).y();
                picture = window_.grab(QRect(origin.x(), top, width, origin.y() + target->height() - top));
            } else {
                picture = target->grab();
            }
            return save_workspace_image(picture, QDir(inspector_evidence).filePath(
                QStringLiteral("%1-%2.png").arg(state).arg(width)));
        };
        auto* menu_button = title->findChild<QPushButton*>("dynamoDockTabActions");
        auto* dock_menu = menu_button ? menu_button->findChild<QMenu*>() : nullptr;
        auto* tab_label = title->findChild<QLabel*>("dynamoDockSingleTab");
        if (!check(dock_menu && tab_label, "Inspector keyboard menu")) return false;
        const auto header_separated = [&] {
            return tab_label->geometry().right() < menu_button->geometry().left() &&
                menu_button->geometry().right() >= title->width() - 6;
        };
        window_.activateWindow();
        // Match the real dock's lower bound so the cold window need not clamp fixture geometry.
        const int capture_height = std::max(360, target->minimumSizeHint().height());
        for (const int width : {360, 640}) {
            window_.removeDockWidget(target);
            target->setFloating(false);
            window_.addDockWidget(Qt::RightDockWidgetArea, target);
            target->setFixedSize(width, capture_height);
            target->show();
            QCoreApplication::processEvents();
            const bool single = save_picture("single", width);
            if (!single || title->height() <= 0 || !header_separated()) {
                qWarning() << "Standalone Inspector title height" << title->height() << "hint" << title->sizeHint()
                           << "dock visible" << target->isVisible() << "peer count"
                           << window_.tabifiedDockWidgets(target).size();
                return check(false, "standalone header");
            }
            menu_button->setFocus(Qt::TabFocusReason);
            QKeyEvent press(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
            QKeyEvent release(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
            QApplication::sendEvent(menu_button, &press);
            QApplication::sendEvent(menu_button, &release);
            QCoreApplication::processEvents();
            if (!check(dock_menu->isVisible(), "keyboard opens Inspector dock menu")) return false;
            dock_menu->actions().front()->trigger();
            dock_menu->close();
            QCoreApplication::processEvents();
            if (!check(target->isFloating() && save_picture("floating", width) && header_separated(), "floating tab header")) return false;
            if (width == 640) {
                if (qEnvironmentVariableIsSet("DYNAMO_DOCK_GESTURE_TEST") && target == docks_[1]) {
                    const auto original = target->frameGeometry().topLeft();
                    const auto free_point = window_.mapToGlobal(QPoint(-30, window_.height() / 2));
                    const auto send = [&](QEvent::Type type, QPoint position, Qt::MouseButton button,
                                          Qt::MouseButtons buttons) {
                        QMouseEvent event(type, title->mapFromGlobal(position), position, button, buttons, {});
                        QApplication::sendEvent(title, &event);
                    };
                    const auto begin = [&] {
                        const auto start = title->mapToGlobal(QPoint(24, title->height() / 2));
                        send(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
                        send(QEvent::MouseMove, free_point, Qt::NoButton, Qt::LeftButton);
                        return target->isFloating() && target->frameGeometry().topLeft() != original &&
                            std::ranges::none_of(window_.findChildren<QLabel*>("dynamoDockSingleTab"),
                                [](const auto* label) { return label->isVisible() &&
                                    label->accessibleName() == "Dock drag preview"; });
                    };
                    if (!check(begin(), "floating Inspector content moves before release")) return false;
                    QKeyEvent cancel(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
                    QApplication::sendEvent(title, &cancel);
                    send(QEvent::MouseButtonRelease, free_point, Qt::LeftButton, Qt::NoButton);
                    QCoreApplication::processEvents();
                    if (!check(target->frameGeometry().topLeft() == original, "floating drag Escape restores position") ||
                        !check(begin(), "second floating drag moves panel content")) return false;
                    send(QEvent::MouseButtonRelease, free_point, Qt::LeftButton, Qt::NoButton);
                    QCoreApplication::processEvents();
                    if (!check(target->isFloating() && target->frameGeometry().topLeft() != original,
                               "floating panel retains the released position")) return false;
                    target->move(original);
                    QCoreApplication::processEvents();
                    auto* receiver = docks_[0];
                    receiver->show();
                    receiver->raise();
                    QCoreApplication::processEvents();
                    const auto floating_layout = current_layout();
                    for (const bool edge : {false, true}) {
                        const auto start = title->mapToGlobal(QPoint(24, title->height() / 2));
                        auto point = receiver->rect().center();
                        if (edge) point.setX(receiver->rect().right() - 16);
                        const auto destination = receiver->mapToGlobal(point);
                        send(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
                        send(QEvent::MouseMove, destination, Qt::NoButton, Qt::LeftButton);
                        if (!check(target->isFloating() && std::ranges::any_of(
                            target->findChildren<QWidget*>("dynamoFloatingDockTarget"), [](const auto* band) {
                                return band->isWindow() && band->isVisible();
                            }), "floating dock shows its target silhouette before release")) return false;
                        send(QEvent::MouseButtonRelease, destination, Qt::LeftButton, Qt::NoButton);
                        QCoreApplication::processEvents();
                        const bool placed = edge ? window_.tabifiedDockWidgets(target).isEmpty() &&
                            target->geometry().center().x() > receiver->geometry().center().x() :
                            window_.tabifiedDockWidgets(receiver).contains(target);
                        if (!check(!target->isFloating() && placed, "floating dock lands on its silhouette target") ||
                            !restore(floating_layout)) return false;
                        QCoreApplication::processEvents();
                    }
                    target->setMinimumHeight(0);
                    target->setMaximumHeight(QWIDGETSIZE_MAX);

                    for (const bool left : {false, true}) {
                        const auto side = left ? Qt::LeftDockWidgetArea : Qt::RightDockWidgetArea;
                        const auto corner = left ? Qt::BottomLeftCorner : Qt::BottomRightCorner;
                        const int outer_x = left ? window_.contentsRect().left() + 2 : window_.contentsRect().right() - 2;
                        for (const bool full_height : {false, true}) {
                            for (auto* dock : window_.findChildren<QDockWidget*>(QString{}, Qt::FindDirectChildrenOnly)) {
                                if (!dock->isFloating() && window_.dockWidgetArea(dock) == side)
                                    dock->hide();
                            }
                            QCoreApplication::processEvents();
                            auto* center = window_.centralWidget();
                            window_.addDockWidget(Qt::BottomDockWidgetArea, anchor);
                            anchor->show();
                            QCoreApplication::processEvents();
                            const auto destination = full_height
                                ? window_.mapToGlobal(QPoint(outer_x, anchor->geometry().center().y()))
                                : center->mapToGlobal(QPoint(left ? 15 : center->width() - 16, center->height() / 2));
                            send(QEvent::MouseButtonPress, title->mapToGlobal(QPoint(24, title->height() / 2)),
                                 Qt::LeftButton, Qt::LeftButton);
                            send(QEvent::MouseMove, destination, Qt::NoButton, Qt::LeftButton);
                            if (!check(std::ranges::any_of(target->findChildren<QWidget*>("dynamoFloatingDockTarget"),
                                           [&](const auto* overlay) {
                                               return overlay->isVisible() && (overlay->height() > center->height()) == full_height;
                                           }),
                                       "side dock area shows silhouette")) return false;
                            send(QEvent::MouseButtonRelease, destination, Qt::LeftButton, Qt::NoButton);
                            QCoreApplication::processEvents();

                            if (!check(!target->isFloating() && window_.dockWidgetArea(target) == side &&
                                       window_.tabifiedDockWidgets(target).isEmpty() &&
                                       window_.corner(corner) == (full_height
                                           ? side : Qt::BottomDockWidgetArea) &&
                                       (full_height ? target->geometry().bottom() >= anchor->geometry().bottom() - 1 &&
                                           (left ? target->geometry().right() < anchor->geometry().left() :
                                               anchor->geometry().right() < target->geometry().left()) :
                                           target->geometry().bottom() < anchor->geometry().top()),
                                       "side dock geometry matches preview height") ||
                                !save_edge_workspace(side, full_height) || !restore(floating_layout)) return false;
                            QCoreApplication::processEvents();
                        }
                    }
                    target->setMinimumWidth(0);
                    target->setMaximumWidth(QWIDGETSIZE_MAX);
                    for (const auto edge : {Qt::TopEdge, Qt::BottomEdge}) {
                        const bool top = edge == Qt::TopEdge;
                        const auto area = top ? Qt::TopDockWidgetArea : Qt::BottomDockWidgetArea;
                        for (const bool wide : {false, true}) {
                            receiver->show();
                            receiver->raise();
                            QCoreApplication::processEvents();
                            auto* center = window_.centralWidget();
                            const auto destination = wide
                                ? window_.mapToGlobal(QPoint(window_.width() / 2, top
                                      ? window_.contentsRect().top() + 2 : window_.statusBar()->y() - 3))
                                : center->mapToGlobal(QPoint(center->width() / 2, top ? 15 : center->height() - 16));
                            send(QEvent::MouseButtonPress, title->mapToGlobal(QPoint(24, title->height() / 2)),
                                 Qt::LeftButton, Qt::LeftButton);
                            send(QEvent::MouseMove, destination, Qt::NoButton, Qt::LeftButton);
                            if (!check(std::ranges::any_of(target->findChildren<QWidget*>("dynamoFloatingDockTarget"),
                                           [&](const auto* overlay) {
                                               return overlay->isVisible() && overlay->width() ==
                                                   (wide ? window_.contentsRect().width() : center->width());
                                           }), "top or bottom silhouette matches intended width")) return false;
                            send(QEvent::MouseButtonRelease, destination, Qt::LeftButton, Qt::NoButton);
                            QCoreApplication::processEvents();
                            if (!check(!target->isFloating() && window_.dockWidgetArea(target) == area &&
                                       window_.corner(top ? Qt::TopRightCorner : Qt::BottomRightCorner) ==
                                           (wide ? area : Qt::RightDockWidgetArea) &&
                                       (wide ? target->geometry().right() >= receiver->geometry().right() - 1 :
                                           target->geometry().right() < receiver->geometry().left()),
                                       "top or bottom dock matches intended width") ||
                                !save_edge_workspace(area, wide) || !restore(floating_layout)) return false;
                            QCoreApplication::processEvents();
                        }
                    }
                    settings_.setValue("inspectorPilot/edgeWorkspaces", true);
                    target->setFixedWidth(width);
                    qInfo("Native viewport-width and full-width top and bottom dock targets verified");
                    target->setFixedHeight(capture_height);

                    qInfo("Native viewport and full-height left and right dock targets verified");
                    qInfo("Native floating Inspector live content, Escape, group and edge release verified");
                }
                if (!save_as(floating_workspace)) return false;
                QCoreApplication::processEvents();
                settings_.setValue("inspectorPilot/floatGeometry", target->geometry());
                if (!activate("Rigging")) return false;
            }
            target->setFloating(false);
            anchor->show();
            companion->show();
            window_.tabifyDockWidget(anchor, companion);
            window_.tabifyDockWidget(anchor, target);
            target->raise();
            QCoreApplication::processEvents();
            QCoreApplication::processEvents();
            auto* bar = native_tabs();
            if (!check(bar && title->height() == 0 && save_picture("grouped", width), "native shared tab strip")) return false;
            if (width == 640) {
                if (qEnvironmentVariableIsSet("DYNAMO_DOCK_GESTURE_TEST") && target == docks_[1]) {
                    auto* receiver = docks_[0];
                    receiver->show();
                    const auto layout = current_layout();
                    QPoint outside;
                    const auto destination = receiver->widget()->mapToGlobal(receiver->widget()->rect().center());
                    const auto mouse = [&](QEvent::Type type, QPoint global, Qt::MouseButton button,
                                           Qt::MouseButtons buttons) {
                        QMouseEvent event(type, bar->mapFromGlobal(global), global, button, buttons, {});
                        QApplication::sendEvent(bar, &event);
                    };
                    const auto begin = [&] {
                        const auto start = bar->mapToGlobal(bar->tabRect(bar->currentIndex()).center());
                        outside = start + QPoint(0, -bar->height() - QApplication::startDragDistance() - 8);
                        mouse(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
                        mouse(QEvent::MouseMove, outside, Qt::NoButton, Qt::LeftButton);
                        return !target->isFloating() && std::ranges::any_of(
                            window_.findChildren<QLabel*>("dynamoDockSingleTab"), [](const auto* label) {
                                return label->isVisible() && label->accessibleName() == "Dock drag preview";
                            });
                    };
                    if (!check(begin(), "dock gesture began")) return false;
                    const auto free_point = window_.mapToGlobal(QPoint(-30, window_.height() / 2));
                    const auto free_layout = current_layout();
                    for (const int offset : {0, 16, 32, 48}) {
                        mouse(QEvent::MouseMove, free_point + QPoint(0, offset), Qt::NoButton, Qt::LeftButton);
                        if (!check(current_layout() == free_layout &&
                                   std::ranges::any_of(window_.findChildren<QLabel*>("dynamoDockSingleTab"),
                                       [](const auto* label) {
                                           return label->isVisible() && label->isWindow() &&
                                               label->windowFlags().testFlag(Qt::WindowTransparentForInput) &&
                                               label->accessibleName() == "Dock drag preview";
                                       }) &&
                                   std::ranges::none_of(window_.findChildren<QRubberBand*>(),
                                       [](const auto* band) { return band->isVisible(); }),
                                   "free drag moves only the input-transparent preview window")) return false;
                    }
                    qInfo("Native free drag keeps the editor layout and target overlays unchanged");
                    QKeyEvent cancel(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
                    QApplication::sendEvent(bar, &cancel);
                    mouse(QEvent::MouseButtonRelease, outside, Qt::LeftButton, Qt::NoButton);
                    QCoreApplication::processEvents();
                    if (!check(current_layout() == layout, "Escape restores exact dock state")) return false;
                    bar = native_tabs();
                    if (!bar || !begin()) return false;
                    mouse(QEvent::MouseMove, destination, Qt::NoButton, Qt::LeftButton);
                    if (!check(!target->isFloating() && window_.tabifiedDockWidgets(anchor).contains(target) &&
                               std::ranges::any_of(window_.findChildren<QLabel*>("dynamoDockSingleTab"),
                                   [receiver](const QLabel* label) {
                                       return label->isVisible() && label->accessibleName() == "Dock drag preview" &&
                                              label->text().endsWith(QStringLiteral(" → ") + receiver->windowTitle());
                                   }), "drop preview matches receiver while Inspector stays in source group")) return false;
                    mouse(QEvent::MouseButtonRelease, destination, Qt::LeftButton, Qt::NoButton);
                    QCoreApplication::processEvents();
                    if (!check(window_.tabifiedDockWidgets(receiver).contains(target) && !target->isFloating(),
                               "one gesture moves Inspector to Hierarchy")) return false;
                    if (!restore(layout)) return false;
                    QCoreApplication::processEvents();
                    bar = native_tabs();
                    if (!bar) return false;
                    auto* receiver_peer = docks_[3];
                    receiver_peer->show();
                    window_.tabifyDockWidget(receiver, receiver_peer);
                    receiver->raise();
                    QCoreApplication::processEvents();
                    const auto split_layout = current_layout();
                    for (const auto edge : {Qt::LeftEdge, Qt::RightEdge, Qt::TopEdge, Qt::BottomEdge}) {
                        const auto rect = receiver->rect();
                        auto point = rect.center();
                        switch (edge) {
                        case Qt::LeftEdge: point.setX(rect.left() + 3); break;
                        case Qt::RightEdge: point.setX(rect.right() - 16); break;
                        case Qt::TopEdge: point.setY(rect.top() + 20); break;
                        case Qt::BottomEdge: point.setY(rect.bottom() - 3); break;
                        }
                        const auto global = receiver->mapToGlobal(point);
                        if (!begin()) return false;
                        mouse(QEvent::MouseMove, global, Qt::NoButton, Qt::LeftButton);
                        if (!check(window_.tabifiedDockWidgets(anchor).contains(target),
                                   "edge preview keeps source panel in place")) return false;
                        if (edge == Qt::RightEdge && !check(save_workspace_image(window_.grab(),
                            QDir(inspector_evidence).filePath("edge-preview.png")), "edge preview capture")) return false;
                        mouse(QEvent::MouseButtonRelease, global, Qt::LeftButton, Qt::NoButton);
                        QCoreApplication::processEvents();
                        const auto target_center = target->geometry().center();
                        const auto receiver_center = receiver->geometry().center();
                        const bool correct_side = edge == Qt::LeftEdge ? target_center.x() < receiver_center.x() :
                            edge == Qt::RightEdge ? target_center.x() > receiver_center.x() :
                            edge == Qt::TopEdge ? target_center.y() < receiver_center.y() :
                            target_center.y() > receiver_center.y();


                        if (!check(correct_side && !target->isFloating() &&
                                   window_.tabifiedDockWidgets(target).isEmpty() &&
                                   window_.tabifiedDockWidgets(receiver).contains(receiver_peer),
                                   "edge drop splits beside intact destination group")) return false;
                        if (edge == Qt::RightEdge && !check(save_workspace_image(window_.grab(),
                            QDir(inspector_evidence).filePath("edge-dropped.png")), "edge drop capture")) return false;
                        if (!restore(split_layout)) return false;
                        QCoreApplication::processEvents();
                        bar = native_tabs();
                        if (!bar) return false;
                    }
                    if (!restore(layout)) return false;
                    QCoreApplication::processEvents();
                    bar = native_tabs();
                    if (!bar) return false;
                    if (!restore(split_layout)) return false;
                    window_.removeDockWidget(target);
                    window_.addDockWidget(Qt::LeftDockWidgetArea, target);
                    target->show();
                    receiver->raise();
                    QCoreApplication::processEvents();
                    const auto standalone_layout = current_layout();
                    for (const bool edge : {false, true}) {
                        const auto start = title->mapToGlobal(QPoint(24, title->height() / 2));
                        auto point = receiver->rect().center();
                        if (edge) point.setX(receiver->rect().right() - 16);
                        const auto global = receiver->mapToGlobal(point);
                        const auto send = [&](QEvent::Type type, QPoint position, Qt::MouseButton button,
                                              Qt::MouseButtons buttons) {
                            QMouseEvent event(type, title->mapFromGlobal(position), position, button, buttons, {});
                            QApplication::sendEvent(title, &event);
                        };
                        const auto source_geometry = target->geometry();
                        send(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
                        send(QEvent::MouseMove, global, Qt::NoButton, Qt::LeftButton);
                        if (!check(!target->isFloating() && target->geometry() == source_geometry &&
                                   window_.tabifiedDockWidgets(target).isEmpty() &&
                                   std::ranges::any_of(window_.findChildren<QRubberBand*>(),
                                       [](const auto* band) { return band->isVisible(); }),
                                   "standalone silhouette leaves panel in place")) return false;
                        send(QEvent::MouseButtonRelease, global, Qt::LeftButton, Qt::NoButton);
                        QCoreApplication::processEvents();
                        const bool placed = edge ? window_.tabifiedDockWidgets(target).isEmpty() &&
                            target->geometry().center().x() > receiver->geometry().center().x() :
                            window_.tabifiedDockWidgets(receiver).contains(target);
                        if (!check(!target->isFloating() && placed &&
                                   window_.tabifiedDockWidgets(receiver).contains(receiver_peer),
                                   "standalone drop preserves destination group")) return false;
                        if (!save_as(edge ? standalone_edge : standalone_group) || !activate("Rigging") ||
                            !restore(standalone_layout))
                            return false;
                        QCoreApplication::processEvents();
                    }
                    settings_.setValue("inspectorPilot/standaloneDrops", true);
                    if (!restore(layout)) return false;
                    QCoreApplication::processEvents();
                    bar = native_tabs();
                    if (!bar) return false;
                    qInfo("Native standalone header drop verified for group and edge");
                    qInfo("Native dock edge drops verified on all four sides");
                    qInfo("Native dock gesture verifies continuous transfer and exact Escape restoration");
                }
                const QStringList order{bar->tabText(0), bar->tabText(1), bar->tabText(2)};
                if (!save_as(grouped_workspace)) return false;
                settings_.setValue("inspectorPilot/tabOrder", order);
            }
            qInfo() << "Native dock captures and keyboard menu verified for" << target->windowTitle() << "at" << width;
        }
        if (qEnvironmentVariableIsSet("DYNAMO_DOCK_GESTURE_TEST") && target == docks_[1]) {
#ifdef Q_OS_MACOS
            auto* closed_panel = docks_[3];
            if (!activate(floating_workspace)) return false;
            QCoreApplication::processEvents();
            const auto saved_layout = current_layout();
            closed_panel->setFloating(true);
            closed_panel->hide();
            console->setFloating(true);
            console->show();
            const auto state = window_.windowState();
            target->move(window_.mapToGlobal(QPoint(30, 60)));
            console->move(window_.mapToGlobal(QPoint(170, 100)));
            QCoreApplication::processEvents();

            const auto inspector_geometry = target->geometry();
            const auto console_geometry = console->geometry();
            const auto open_layout = current_layout();
            const auto wait_for_minimize_state = [&](bool minimized) {
                QEventLoop loop;
                QTimer poll;
                QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
                    if (window_.isMinimized() == minimized &&
                        is_native_window_minimized(window_) == minimized) loop.quit();
                });
                QTimer::singleShot(2500, &loop, &QEventLoop::quit);
                poll.start(10);
                loop.exec();
                return window_.isMinimized() == minimized &&
                       is_native_window_minimized(window_) == minimized;
            };
            window_.setWindowState(state | Qt::WindowMinimized);
            if (!check(wait_for_minimize_state(true), "native minimize completed")) return false;
            if (!check(target->isHidden() && !target->windowHandle()->isVisible() &&
                       console->isHidden() && !console->windowHandle()->isVisible() &&
                       closed_panel->isHidden() && current_layout() == open_layout,
                       "minimize hides Inspector and Console and preserves workspace")) return false;
            window_.setWindowState(state);
            if (!check(wait_for_minimize_state(false), "native restore completed")) return false;
            if (!check(target->isFloating() && target->windowHandle()->isVisible() &&
                       console->isFloating() && console->windowHandle()->isVisible() &&
                       target->geometry() == inspector_geometry && console->geometry() == console_geometry &&
                       closed_panel->isHidden(), "restore floating Inspector and Console at exact geometry")) {
                qWarning() << "Inspector expected/actual" << inspector_geometry << target->geometry()
                           << "Console expected/actual" << console_geometry << console->geometry()
                           << "main minimized" << window_.isMinimized() << "closed panel hidden" << closed_panel->isHidden();
                return false;
            }
            if (!restore(saved_layout) || !activate(grouped_workspace)) return false;
            QCoreApplication::processEvents();
            qInfo("Native minimize and restore preserve Inspector and Console geometry and workspace");
#endif
        }
        return true;
    }
    if (!check(tree && tree->topLevelItemCount(), "loaded Tree")) return false;
    int branch_index = 0;
    while (branch_index < tree->topLevelItemCount() && !tree->topLevelItem(branch_index)->childCount())
        ++branch_index;
    auto* branch = tree->topLevelItem(branch_index);
    if (!check(branch, "expandable rig branch")) return false;
    const auto change_mode = [&] { return actions.invoke("animation.mode"); };
    if (writing) {
        docks_[1]->hide();
        if (!save_as("Restart Setup") || !change_mode()) return false;
        docks_[2]->setFloating(true);
        docks_[2]->show();
        docks_[3]->show();
        if (!save_as("Restart Animate")) return false;
        // Destruction persists the active Animate layout; switching persisted Setup.
        qInfo("Workspace restart fixture written");
        return true;
    }
    if (!check(!animate_ && active_ == "Restart Setup" && docks_[1]->isHidden(), "cold Setup")) return false;
    branch->setExpanded(true);
    tree->expandAll();
    tree->doItemsLayout();
    auto* scroll = tree->verticalScrollBar();
    if (!check(scroll->maximum() > 0, "scroll fixture")) return false;
    scroll->setValue(scroll->maximum() / 2);
    const auto scroll_anchor = scroll->value();
    for (int i = 0; i < 2; ++i) {
        if (!check(change_mode() && active_ == "Restart Animate" && docks_[2]->isFloating() &&
                   !docks_[2]->isHidden() && !docks_[3]->isHidden() && !docks_[1]->isHidden(),
                   "cold Animate and floating panel"))
            return false;
        if (!check(change_mode() && active_ == "Restart Setup" && docks_[1]->isHidden() &&
                   tree->topLevelItem(branch_index) == branch && branch->isExpanded() && scroll->value() == scroll_anchor,
                   "round-trip Setup and Tree anchor"))
            return false;
    }
    if (qEnvironmentVariableIsSet("DYNAMO_MEASURE_MODE_INTEGRATION")) {
        std::array<qint64, 30> samples{};
        QElapsedTimer timer;
        for (auto& sample : samples) {
            timer.start();
            if (!change_mode()) return false;
            sample = timer.nsecsElapsed();
        }
        std::ranges::sort(samples);
        qInfo("Restored workspace mode switch (30 samples): median %.3f ms, P95 %.3f ms, P99 %.3f ms",
              static_cast<double>(samples[14]) / 1e6, static_cast<double>(samples[28]) / 1e6,
              static_cast<double>(samples[29]) / 1e6);
    }
    qInfo("Workspace cold restart verified both custom layouts, floating panels and Tree state");
    return true;
}

bool Workspaces::exercise_modes(const input::ActionRegistry& actions) {
    const auto* create = toolbar_actions_.value("tool.create");
    const auto* mode = toolbar_actions_.value("animation.mode");
    if (!create || !mode || create->isEnabled() != actions.available("tool.create")) return false;
    const bool create_in_setup = create->isEnabled();
    docks_[1]->hide();
    if (!actions.invoke("animation.mode") || mode->text() != "Animate" ||
        create->isEnabled() || create->isEnabled() != actions.available("tool.create") ||
        !tool_widgets_.value("tool.create")->accessibleDescription().contains("Switch to Setup") ||
        tool_guidance_->text().contains("create bones") ||
        actions.invoke("tool.create") || actions.invoke("rig.bone_create") || actions.invoke("mesh.from_region") ||
        docks_[1]->isHidden() || docks_[2]->isHidden())
        return false;
    docks_[2]->setFloating(true);
    if (!actions.invoke("animation.mode") || mode->text() != "Setup" ||
        create->isEnabled() != create_in_setup || create->isEnabled() != actions.available("tool.create") ||
        !docks_[1]->isHidden() || !actions.invoke("animation.mode") || !docks_[2]->isFloating() ||
        !actions.invoke("animation.mode"))
        return false;
    settings_.sync();
    QSettings reopened(settings_.fileName(), settings_.format());
    const auto saved = reopened.value("workspace/v2/animate/layouts").toMap().value("Animation").toByteArray();
    if (saved.isEmpty() || settings_.status() != QSettings::NoError) return false;
    qInfo("Editor mode action and dock restoration verified in the native workspace");
    if (qEnvironmentVariableIsSet("DYNAMO_MEASURE_MODE_SWITCH")) {
        std::array<qint64, 30> samples{};
        QElapsedTimer timer;
        for (auto& sample : samples) {
            timer.start();
            if (!actions.invoke("animation.mode")) return false;
            sample = timer.nsecsElapsed();
        }
        std::ranges::sort(samples);
        qInfo("Setup/Animate mode switch (30 switches): median %.3f ms, P95 %.3f ms, P99 %.3f ms",
              static_cast<double>(samples[14]) / 1e6, static_cast<double>(samples[28]) / 1e6,
              static_cast<double>(samples[29]) / 1e6);
    }
    return true;
}

bool Workspaces::exercise() {
    for (const auto& name : presets)
        if (!activate(name)) return false;
    if (qEnvironmentVariableIsSet("DYNAMO_MEASURE_MODE_SWITCH")) {
        std::array<qint64, 30> switch_samples{};
        QElapsedTimer timer;
        for (std::size_t i = 0; i < switch_samples.size(); ++i) {
            timer.start();
            if (!activate(presets[static_cast<qsizetype>(i % static_cast<std::size_t>(presets.size()))]))
                return false;
            switch_samples[i] = timer.nsecsElapsed();
        }
        std::ranges::sort(switch_samples);
        qInfo("Workspace switch through restored Qt layout (30 switches): median %.3f ms, P95 %.3f ms, P99 %.3f ms",
              static_cast<double>(switch_samples[14]) / 1e6, static_cast<double>(switch_samples[28]) / 1e6,
              static_cast<double>(switch_samples[29]) / 1e6);
    }
    if (!activate("Animation") || docks_[2]->isHidden()) return false;
    docks_[2]->setFloating(true);
    if (!docks_[2]->isFloating() || !activate("Rigging") || !activate("Animation") || !docks_[2]->isFloating())
        return false;
    reset();
    if (docks_[2]->isFloating() || window_.dockWidgetArea(docks_[2]) != Qt::BottomDockWidgetArea)
        return false;
    if (!activate("Rigging") || docks_[0]->isHidden() || docks_[1]->isHidden() || !docks_[2]->isHidden() ||
        window_.dockWidgetArea(docks_[0]) != Qt::LeftDockWidgetArea ||
        window_.dockWidgetArea(docks_[1]) != Qt::RightDockWidgetArea ||
        !tools_dock_ || tools_dock_->isHidden() || !viewport_dock_ || viewport_dock_->isHidden() ||
        window_.dockWidgetArea(tools_dock_) != Qt::LeftDockWidgetArea ||
        window_.dockWidgetArea(viewport_dock_) != Qt::RightDockWidgetArea)
        return false;
    if (!activate("Weight Painting") || docks_[0]->isHidden()) return false;
    if (!save_as("Custom Test") || !rename_custom("Renamed Test")) return false;
    maximize_viewport();
    if (!std::ranges::all_of(docks_, [](const auto* dock) { return dock->isHidden(); })) return false;
    maximize_viewport();
    if (docks_[1]->isHidden()) return false;
    persist();
    settings_.sync();
    QSettings reopened(settings_.fileName(), settings_.format());
    return settings_.status() == QSettings::NoError &&
           reopened.value("workspace/v1/active").toString() == "Renamed Test" &&
           restore(reopened.value("workspace/v1/layouts").toMap().value("Renamed Test").toByteArray());
}

} // namespace foundation
