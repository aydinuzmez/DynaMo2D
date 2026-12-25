#include <QScopeGuard>
#include "workspaces.hpp"
#include "animation_bar.hpp"
#include "image_trace_bar.hpp"
#include "pick_bar.hpp"
#include "weight_fix_bar.hpp"
#ifdef Q_OS_MACOS
#include "dock_reopen_macos.hpp"
#endif
#include "../input/input.hpp"
#include "../viewport/viewport.hpp"
#include "dock_tab_header.hpp"
#include "menu_organizer.hpp"
#include "renderer/png.hpp"

#include <QComboBox>
#include <QDockWidget>
#include <QDateTime>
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
#include <QResizeEvent>
#include <QSettings>
#include <QStatusBar>
#include <QFrame>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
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
/// Tells the viewport about a bar below it that takes or returns height, and the owner when it opens or closes.
class BarWatch final : public QObject {
  public:
    BarWatch(QWidget* bar, Viewport& viewport, std::function<void()> toggled)
        : QObject(bar), viewport_(viewport), toggled_(std::move(toggled)) {}

  protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        const auto* resized = event->type() == QEvent::Resize ? static_cast<QResizeEvent*>(event) : nullptr;
        if (event->type() == QEvent::Show || event->type() == QEvent::Hide ||
            (resized && resized->size().height() != resized->oldSize().height()))
            viewport_.hold_view_for_bar();
        if (event->type() == QEvent::Show || event->type() == QEvent::Hide) toggled_();
        return QObject::eventFilter(watched, event);
    }

  private:
    Viewport& viewport_;
    std::function<void()> toggled_;
};

// Preset order follows the workspace tabs.
const QStringList presets{"Rigging", "Mesh Editing", "Weight Painting", "Animation"};

QString preset_for(input::EditorTab tab) { return presets.at(static_cast<qsizetype>(tab)); }

class AuthoringContextLabel final : public QLabel {
  public:
    explicit AuthoringContextLabel(QWidget* parent) : QLabel(parent) {
        setTextFormat(Qt::PlainText);
        // The label elides to the available status bar width and must not widen the window.
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        setContentsMargins(5, 0, 5, 0);
        setObjectName(QStringLiteral("dynamo.authoring-context"));
    }

    QSize sizeHint() const override {
        auto size = QLabel::sizeHint();
        size.setWidth(std::min(size.width(), 420));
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
        add("workspace." + id, name, [this, name] {
            open_tab(static_cast<input::EditorTab>(presets.indexOf(name)));
        });
    }
    add("workspace.deformation", "Deformation Tools", [this] { show_deformation_tools(); });
    add("workspace.rig_controls", "Rig Controls Panel", [this] { show_rig_controls(); });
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
        "workspace.rigging", "workspace.mesh_editing", "workspace.weight_painting", "workspace.animation",
        "workspace.deformation", "workspace.rig_controls"};
    static constexpr const char* custom_group[] = {
        "workspace.open_custom", "workspace.save_as", "workspace.rename_custom", "workspace.reset"};
    const std::array workspace_sections{
        ui::MenuSection{"Presets", "dynamo.workspace-menu.presets", presets_group},
        ui::MenuSection{"Custom", "dynamo.workspace-menu.custom", custom_group}};
    ui::organize_menu(*menu, std::span<const char* const>{}, std::span{workspace_sections});

    build_tools(actions);
    if (auto* views = window_.findChild<QMenu*>(QStringLiteral("dynamo.views")))
        extension_panels_ = std::make_unique<ExtensionPanels>(window_, *views);
    const auto preferences = read_display_preferences(settings_);
    viewport_.set_display_preferences(preferences);
    // View menu checkmarks read the viewport state through the registry.
    viewport_.on_display_preferences_changed([this] { actions_->refresh_availability(); });
    load_mode(true);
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
        // Qt puts a panel that is newer than the layout beside the others. It belongs to the tabs of the Inspector.
        QByteArray name;
        QDataStream stream(&name, QIODevice::WriteOnly);
        stream << QStringLiteral("agent");
        if (auto* agent = window_.findChild<QDockWidget*>("agent"); agent && !layout.contains(name)) {
            window_.tabifyDockWidget(docks_[1], agent);
            agent->hide();
        }
        // Restoring a floating dock can give its native window activation; keep keyboard focus with the editor.
        if (active_before && QApplication::activeWindow() != &window_) {
            window_.activateWindow();
            window_.raise();
            QCoreApplication::processEvents();
        }
        update_animation_bar();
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

void Workspaces::set_empty_project(bool empty) {
    if (start_bar_ && start_bar_->isHidden() == empty) start_bar_->setVisible(empty);
}

void Workspaces::build_tools(input::ActionRegistry& actions) {
    auto* center = window_.centralWidget();
    strip_ = new ToolStrip(center, actions);
    if (center && center->layout()) {
        for (const auto* bar : {"dynamo.proposal", "dynamo.weight-fix", "dynamo.image-trace", "dynamo.pick", "dynamo.ghosts", "dynamo.mix", "dynamo.reduce-keys"})
            if (auto* widget = window_.findChild<QWidget*>(QString::fromLatin1(bar))) {
                center->layout()->addWidget(widget);
                widget->installEventFilter(new BarWatch(widget, viewport_, [this] {
                    if (tool_guidance_) update_tool_guidance();
                }));
            }
        start_bar_ = new QWidget(center);
        start_bar_->setObjectName("dynamo.start");
        start_bar_->setAccessibleName(QStringLiteral("First steps"));
        start_bar_->setAttribute(Qt::WA_StyledBackground);
        start_bar_->setStyleSheet("#dynamo\\.start { background: #1c2027; border-top: 1px solid #343d49; }");
        auto* steps = new QHBoxLayout(start_bar_);
        steps->setContentsMargins(10, 6, 10, 6);
        steps->setSpacing(8);
        auto* hint = new QLabel(QStringLiteral("Drop the PNG files of your character into the viewport to start"), start_bar_);
        hint->setWordWrap(true);
        steps->addWidget(hint, 1);
        for (const auto& [id, label] : {std::pair{"project.psd_import", "Import PSD"}, std::pair{"rig.create", "New Skeleton"},
                                        std::pair{"project.open", "Open Project"}, std::pair{"project.welcome", "Recent and Sample"}}) {
            auto* button = new QPushButton(QString::fromLatin1(label), start_bar_);
            button->setObjectName(QStringLiteral("dynamo.start.") + QString::fromLatin1(id));
            button->setAutoDefault(false);
            QObject::connect(button, &QPushButton::clicked, start_bar_, [&actions, action = QString::fromLatin1(id)] {
                static_cast<void>(actions.invoke(action));
            });
            steps->addWidget(button);
        }
        start_bar_->hide();
        center->layout()->addWidget(start_bar_);
        center->layout()->addWidget(strip_);
        auto* row = center->findChild<QHBoxLayout*>("dynamo.viewport.row");
        if (auto* uv = window_.findChild<QWidget*>("dynamo.uv"); uv && row) row->addWidget(uv, 1);
    }
    animation_bar_ = new AnimationBar(window_, actions);
    // Qt reports this while it rearranges docks, so wait until it has finished.
    QObject::connect(docks_[2], &QDockWidget::visibilityChanged, animation_bar_, [this] { update_animation_bar(); },
                     Qt::QueuedConnection);
    strip_->set_collapsed(settings_.value("workspace/v3/tools_hidden", false).toBool());
    strip_->on_height_change([this] { viewport_.hold_view_for_bar(); });
    strip_->on_collapsed_changed([this](bool collapsed) {
        settings_.setValue("workspace/v3/tools_hidden", collapsed);
        sync_panels();
    });

    auto* menu = &strip_->view_menu();
    for (auto* action : menu->actions())
        QObject::connect(action, &QAction::triggered, &window_, [this] {
            write_display_preferences(settings_, viewport_.display_preferences());
        });
    auto* reset = menu->addAction(QStringLiteral("Restore Display Defaults"));
    reset->setObjectName(QStringLiteral("dynamo.view-button.reset"));
    QObject::connect(reset, &QAction::triggered, &window_, [this] {
        const DisplayPreferences defaults;
        viewport_.set_display_preferences(defaults);
        write_display_preferences(settings_, defaults);
        window_.statusBar()->showMessage(QStringLiteral("Viewport display preferences restored to defaults"), 3000);
    });

    // The strip and the Weights panel edit the same brush.
    const auto link = [this](QDoubleSpinBox& field, const char* panel_name, double Viewport::WeightBrush::*value) {
        field.setValue(viewport_.weight_brush().*value);
        auto* panel = window_.findChild<QDoubleSpinBox*>(QString::fromLatin1(panel_name));
        QObject::connect(&field, &QDoubleSpinBox::valueChanged, &window_, [this, panel, value](double amount) {
            auto brush = viewport_.weight_brush();
            brush.*value = amount;
            viewport_.configure_weight_brush(std::move(brush), viewport_.weight_bone());
            if (!panel) return;
            const QSignalBlocker blocker(panel);
            panel->setValue(amount);
        });
        if (panel) QObject::connect(panel, &QDoubleSpinBox::valueChanged, &field, [&field](double amount) {
            const QSignalBlocker blocker(&field);
            field.setValue(amount);
        });
    };
    QObject::connect(&strip_->paint_bone(), &QComboBox::activated, &window_, [this](int index) {
        if (index < 0) return;
        const auto target = viewport_.weight_target();
        if (lists_all_bones_ && index == 0) {
            if (target) viewport_.select_object(target->attachment);
            return;
        }
        const auto place = static_cast<std::size_t>(index) - (lists_all_bones_ ? 1 : 0);
        if (place >= paint_bones_.size()) return;
        // Like a click on the bone. While painting the mesh stays selected.
        const auto bone = paint_bones_[place];
        viewport_.configure_weight_brush(viewport_.weight_brush(), bone);
        if (!viewport_.weight_tool_active()) viewport_.select_object(bone);
    });
    link(strip_->brush_size(), "weights.radius", &Viewport::WeightBrush::radius);
    link(strip_->brush_strength(), "weights.strength", &Viewport::WeightBrush::strength);

    tool_guidance_ = new AuthoringContextLabel(window_.statusBar());
    tool_guidance_->setObjectName("dynamo.tool-guidance");
    // Status messages replace ordinary items, so the hint stays in the permanent area.
    window_.statusBar()->addPermanentWidget(tool_guidance_);
    authoring_context_ = new AuthoringContextLabel(window_.statusBar());
    window_.statusBar()->addPermanentWidget(authoring_context_);
    set_authoring_context(QStringLiteral("No rig selected"));
    // Guidance follows the availability of the tools it explains.
    for (auto* button : strip_->findChildren<QToolButton*>())
        if (auto* action = button->defaultAction()) {
            QObject::connect(action, &QAction::enabledChanged, strip_, [this] { update_tool_guidance(); });
            // A tool in use needs no hint about the others.
            QObject::connect(action, &QAction::toggled, strip_, [this] { update_tool_guidance(); });
        }
}

void Workspaces::sync_panels() {
    if (auto* views = window_.findChild<QMenu*>(QStringLiteral("dynamo.views")))
        if (auto* item = ui::find_menu_action(*views, QStringLiteral("view.tools")))
            item->setChecked(!strip_->collapsed());
    update_tools();
}

void Workspaces::toggle_tools() { strip_->set_collapsed(!strip_->collapsed()); }
void Workspaces::open_view_menu() { strip_->open_view_menu(); }

void Workspaces::sync_shortcut_hints(const input::ShortcutManager& shortcuts) {
    strip_->sync_shortcut_hints(shortcuts);
    update_tool_guidance();
}

void Workspaces::apply_default(const QString& name) {
    for (auto* dock : docks_) {
        dock->setFloating(false);
        window_.removeDockWidget(dock);
    }
    auto* console = window_.findChild<QDockWidget*>("pythonConsole");
    if (console) {
        console->setFloating(false);
        window_.removeDockWidget(console);
    }
    auto* agent = window_.findChild<QDockWidget*>("agent");
    if (agent) {
        agent->setFloating(false);
        window_.removeDockWidget(agent);
    }
    auto* diagnostics = window_.findChild<QDockWidget*>("diagnostics");
    if (diagnostics) {
        diagnostics->setFloating(false);
        window_.removeDockWidget(diagnostics);
    }

    // Join each tab group directly. Adding a dock to an area first makes Qt take it out again, which shows
    // every tab bar and can crash on one that Qt has already deleted.
    // Stable spatial identity: panels keep their side and order across every preset and mode.
    window_.addDockWidget(Qt::LeftDockWidgetArea, docks_[0]);
    window_.addDockWidget(Qt::RightDockWidgetArea, docks_[1]);
    window_.tabifyDockWidget(docks_[1], docks_[3]);
    if (agent) {
        window_.tabifyDockWidget(docks_[3], agent);
        agent->hide();
    }

    window_.addDockWidget(Qt::BottomDockWidgetArea, docks_[2]);
    if (console) {
        window_.tabifyDockWidget(docks_[2], console);
        console->setVisible(name == "Animation");
    }
    if (diagnostics) {
        window_.tabifyDockWidget(docks_[2], diagnostics);
        diagnostics->hide();
    }
    window_.setCorner(Qt::BottomRightCorner, Qt::BottomDockWidgetArea);

    // Presets choose which panels are shown and raised; they never move a panel to another side.
    docks_[0]->setVisible(true);
    docks_[1]->setVisible(true);
    docks_[2]->setVisible(name == "Animation");
    docks_[3]->setVisible(true);
    docks_[1]->raise();
    if (!docks_[2]->isHidden()) docks_[2]->raise();

    // Size hints apply only to presets and Reset. Qt restores saved layouts independently.
    window_.resizeDocks({docks_[0]}, {280}, Qt::Horizontal);
    window_.resizeDocks({docks_[1]}, {320}, Qt::Horizontal);
    // The viewport keeps the larger share of a small window.
    if (!docks_[2]->isHidden())
        window_.resizeDocks({docks_[2]}, {std::clamp(window_.height() * 3 / 10, 220, 320)}, Qt::Vertical);
    update_animation_bar();
}

std::optional<bool> Workspaces::preset_mode(const QString& name) {
    if (!presets.contains(name)) return std::nullopt;
    return name == preset_for(input::EditorTab::animate);
}

void Workspaces::on_tab_changed(std::function<void(input::EditorTab)> callback) {
    tab_changed_ = std::move(callback);
    if (tab_changed_) tab_changed_(tab_);
}

bool Workspaces::open_tab(input::EditorTab tab) {
    const bool animate = tab == input::EditorTab::animate;
    if (animate != animate_) {
        if (!actions_->invoke("animation.mode") || animate != animate_) {
            update_tools();
            return false;
        }
        // The mode change restored the layout last used there.
        if (tab == tab_) return true;
    }
    return activate(preset_for(tab));
}

void Workspaces::show_deformation_tools() {
    if (!open_tab(input::EditorTab::animate)) return;
    actions_->refresh_availability();
    for (const auto* id : {"mesh.viewport_vertices", "mesh.viewport_warp"}) {
        const auto key = QString::fromLatin1(id);
        const auto* button = strip_->button(key);
        if (!button || !actions_->available(key)) continue;
        // These tools toggle. Keep one that is already active.
        if (!button->isChecked()) static_cast<void>(actions_->invoke(key));
        return;
    }
    window_.statusBar()->showMessage(QStringLiteral("Select a visible mesh or warp to edit its shape."), 4000);
}

void Workspaces::show_rig_controls() {
    if (!maximized_layout_.isEmpty()) maximize_viewport();
    docks_[3]->show();
    docks_[3]->raise();
}

bool Workspaces::setup_preset(const QString& name) {
    return presets.contains(name) && name != preset_for(input::EditorTab::animate);
}

QDockWidget* Workspaces::side_dock(std::size_t side) const {
    const auto area = side == 0 ? Qt::LeftDockWidgetArea : Qt::RightDockWidgetArea;
    for (auto* dock : docks_)
        if (!dock->isHidden() && !dock->isFloating() && window_.dockWidgetArea(dock) == area &&
            // Qt keeps a panel behind another tab outside the window, at an older width.
            window_.rect().intersects(dock->geometry())) return dock;
    return nullptr;
}

bool Workspaces::activate(const QString& name) {
    if (!presets.contains(name) && !layouts_.contains(name)) return false;
    if (const auto mode = preset_mode(name); mode && *mode != animate_) {
        if (!actions_->invoke("animation.mode") || *mode != animate_) {
            update_tools();
            return false;
        }
    }
    // The widths of a maximized viewport are those of its panels before.
    if (!maximized_layout_.isEmpty() && setup_preset(active_) && setup_preset(name) && active_ != name) maximize_viewport();
    if (!active_.isEmpty()) layouts_[active_] = current_layout();
    // Rig, Mesh and Weights share their side widths, and the character stays at the same place between them.
    const bool still = maximized_layout_.isEmpty() && setup_preset(active_) && setup_preset(name) && active_ != name;
    std::array<int, 2> widths{};
    if (still) {
        for (std::size_t side = 0; side < widths.size(); ++side)
            if (const auto* dock = side_dock(side)) widths[side] = dock->width();
        viewport_.hold_view_for_bar();
    }
    maximized_layout_.clear();
    active_ = name;
    const auto left = tab_;
    tab_ = presets.contains(name) ? static_cast<input::EditorTab>(presets.indexOf(name))
        : animate_ ? input::EditorTab::animate
        : static_cast<input::EditorTab>(std::clamp(custom_tabs_.value(name), 0, 2));
    if (tab_ != left) viewport_.leave_tools_for(tab_);
    if (!restore(layouts_.value(name))) apply_default(preset_for(tab_));
    if (still)
        for (std::size_t side = 0; side < widths.size(); ++side)
            if (auto* dock = side_dock(side); dock && widths[side] > 0 && dock->width() != widths[side])
                window_.resizeDocks({dock}, {widths[side]}, Qt::Horizontal);
    update_tools();
    window_.statusBar()->showMessage(QStringLiteral("Workspace — %1").arg(name), 2500);
    return true;
}

bool Workspaces::save_as(const QString& name) {
    if (name.isEmpty() || presets.contains(name) || layouts_.contains(name)) return false;
    layouts_.insert(name, current_layout());
    custom_tabs_.insert(name, static_cast<int>(tab_));
    return activate(name);
}

bool Workspaces::rename_custom(const QString& name) {
    if (presets.contains(active_) || name.isEmpty() || presets.contains(name) || layouts_.contains(name))
        return false;
    layouts_.remove(active_);
    custom_tabs_.remove(active_);
    custom_tabs_.insert(name, static_cast<int>(tab_));
    active_ = name;
    layouts_.insert(active_, current_layout());
    return true;
}

void Workspaces::reset() {
    maximized_layout_.clear();
    apply_default(preset_for(tab_));
    layouts_[active_] = current_layout();
}

void Workspaces::maximize_viewport() {
    if (!maximized_layout_.isEmpty()) {
        restore(std::exchange(maximized_layout_, {}));
        return;
    }
    maximized_layout_ = window_.saveState(layout_version);
    for (auto* dock : window_.findChildren<QDockWidget*>()) dock->hide();
    update_animation_bar();
}

QString Workspaces::settings_key() const {
    return animate_ ? QStringLiteral("workspace/v3/animate/") : QStringLiteral("workspace/v3/setup/");
}

void Workspaces::migrate_layouts() {
    if (settings_.contains(settings_key() + "layouts")) return;
    const auto previous = animate_ ? QStringLiteral("workspace/v2/animate/") : QStringLiteral("workspace/v1/");
    const auto saved = settings_.value(previous + "layouts").toMap();
    if (saved.isEmpty()) return;
    // Each preset now belongs to one mode. Deformation and Rig Controls stay available as custom layouts.
    // Qt skips the retired Tools and Viewport docks when it restores these states.
    const auto belongs = [this](const QString& name) { return preset_mode(name).value_or(animate_) == animate_; };
    QVariantMap migrated;
    for (auto it = saved.cbegin(); it != saved.cend(); ++it)
        if (belongs(it.key())) migrated.insert(it.key(), it.value());
    settings_.setValue(settings_key() + "layouts", migrated);
    if (const auto active = settings_.value(previous + "active").toString(); migrated.contains(active))
        settings_.setValue(settings_key() + "active", active);
}

void Workspaces::load_mode(bool starting) {
    migrate_layouts();
    layouts_.clear();
    custom_tabs_.clear();
    const auto tabs = settings_.value(settings_key() + "tabs").toMap();
    for (auto it = tabs.cbegin(); it != tabs.cend(); ++it) custom_tabs_.insert(it.key(), it.value().toInt());
    const auto saved = settings_.value(settings_key() + "layouts").toMap();
    for (auto it = saved.cbegin(); it != saved.cend(); ++it)
        if (const auto state = it.value().toByteArray(); !state.isEmpty())
            layouts_.insert(it.key(), state);
    const auto fallback = animate_ ? QStringLiteral("Animation") : presets.front();
    auto start = settings_.value(settings_key() + "active", fallback).toString();
    if (starting && setup_preset(start)) start = presets.front();
    if (preset_mode(start).value_or(animate_) != animate_ || !activate(start)) activate(fallback);
}

void Workspaces::switch_mode(bool animate) {
    if (animate == animate_) return;
    persist();
    active_.clear();
    animate_ = animate;
    load_mode();
}

void Workspaces::set_authoring_context(const QString& context) {
    if (!authoring_context_ || authoring_context_->text() == context) return;
    authoring_context_->setText(context);
    authoring_context_->setAccessibleName(context);
    // Keep arbitrary project names literal, even if Qt would interpret them as rich text.
    authoring_context_->setToolTip(Qt::mightBeRichText(context)
        ? QStringLiteral("<p>%1</p>").arg(context.toHtmlEscaped()) : context);
    authoring_context_->updateGeometry();
    // The context also changes when the test pose starts or ends.
    actions_->refresh_availability();
}

void Workspaces::update_tool_guidance() {
    const auto hint = strip_->guidance();
    if (tool_guidance_->text() == hint) return;
    tool_guidance_->setText(hint);
    tool_guidance_->setToolTip(hint);
    tool_guidance_->setAccessibleName(hint);
    tool_guidance_->setVisible(!hint.isEmpty());
    tool_guidance_->updateGeometry();
}

void Workspaces::set_clip(const QString& name) { animation_bar_->show_clip(name); }

void Workspaces::sync_paint_bone() {
    if (tab_ != input::EditorTab::weights) return;
    const auto& project = viewport_.document();
    const PaintContext context{project.id(), project.revision(), viewport_.project_session(), viewport_.selected_object(),
                               viewport_.previewed_character(), viewport_.weight_tool_active(), viewport_.editing_point_weights()};
    auto& list = strip_->paint_bone();
    if (context != paint_context_) {
        paint_context_ = context;
        const auto selected = project.object(context.mesh);
        strip_->show_plain_image(selected && std::holds_alternative<RegionDefinition>(selected->rig) && !context.painting);
        strip_->show_weight_points(context.points);
        update_tool_guidance();
        const auto target = viewport_.weight_target();
        std::vector<ObjectId> bones;
        if (target) for (const auto& bone : target->geometry.bones) bones.push_back(bone.id);
        auto names = viewport_.weight_bone_names(bones);
        const QSignalBlocker blocked(&list);
        const bool lists_all = !bones.empty() && !context.painting;
        if (bones != paint_bones_ || names != paint_bone_names_ || lists_all != lists_all_bones_) {
            list.clear();
            if (lists_all) list.addItem(QStringLiteral("All bones"));
            list.addItems(names);
            lists_all_bones_ = lists_all;
            paint_bones_ = std::move(bones);
            paint_bone_names_ = std::move(names);
        }
        list.setEnabled(!paint_bones_.empty());
    }
    if (paint_bones_.empty()) return;
    auto current = std::ranges::find(paint_bones_, viewport_.weight_bone());
    if (current == paint_bones_.end()) {
        const auto previous = viewport_.weight_bone();
        current = paint_bones_.begin();
        viewport_.configure_weight_brush(viewport_.weight_brush(), *current);
        if (previous && project.object(previous)) {
            // Frame statistics leave the notice in place until this time.
            window_.statusBar()->setProperty("dynamo.noticeUntil", QDateTime::currentMSecsSinceEpoch() + 6000);
            window_.statusBar()->showMessage(QStringLiteral("%1 is not bound to this mesh. Painting %2. Bind bones adds more.")
                .arg(viewport_.weight_influence_name(previous), paint_bone_names_.front()), 6000);
        }
    }
    const auto index = lists_all_bones_ && !viewport_.shows_one_bone() ? 0
        : static_cast<int>(current - paint_bones_.begin()) + (lists_all_bones_ ? 1 : 0);
    if (list.currentIndex() != index) {
        const QSignalBlocker blocked(&list);
        list.setCurrentIndex(index);
    }
}

void Workspaces::update_animation_bar() {
    const bool shown = !animate_ && docks_[2]->isHidden() && maximized_layout_.isEmpty();
    if (animation_bar_->isHidden() == shown) animation_bar_->setVisible(shown);
}

void Workspaces::update_tools() {
    update_animation_bar();
    if (tab_ != input::EditorTab::weights)
        if (auto* fix = dynamic_cast<WeightFixBar*>(window_.findChild<QWidget*>("dynamo.weight-fix"))) fix->cancel();
    if (auto* trace = dynamic_cast<ImageTraceBar*>(window_.findChild<QWidget*>("dynamo.image-trace"))) {
        // A drawing waits for the tab. Other previews end with it.
        if (tab_ == input::EditorTab::mesh) trace->resume();
        else trace->set_aside();
    }
    if (auto* pick = dynamic_cast<PickBar*>(window_.findChild<QWidget*>("dynamo.pick"))) pick->cancel();
    strip_->show_tab(tab_);
    update_tool_guidance();
    if (tab_changed_) tab_changed_(tab_);
}

void Workspaces::persist() {
    if (active_.isEmpty()) return;
    layouts_[active_] = current_layout();
    QVariantMap state;
    for (auto it = layouts_.cbegin(); it != layouts_.cend(); ++it) state.insert(it.key(), it.value());
    settings_.setValue(settings_key() + "layouts", state);
    QVariantMap tabs;
    for (auto it = custom_tabs_.cbegin(); it != custom_tabs_.cend(); ++it) tabs.insert(it.key(), it.value());
    settings_.setValue(settings_key() + "tabs", tabs);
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
        const auto* canvas = window_.findChild<QWidget*>("dynamo.viewport");
        if (!canvas) return false;
        painter.drawImage(QRect(canvas->mapTo(&window_, QPoint()), canvas->size()), rendered);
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
    const auto* animation_browser = window_.findChild<QDockWidget*>("animations");
    auto* tabs = docks_[2]->findChild<QTabWidget*>();
    if (!tree || !graph || !dopesheet || !animations || item("animation.ghosting") || !animation_browser || !tabs)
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
    const auto original_size = window_.size();
    const auto evidence = qEnvironmentVariable("DYNAMO_TAB_EVIDENCE");
    const auto settle = [this] {
        QCoreApplication::processEvents();
        window_.layout()->activate();
        window_.centralWidget()->layout()->activate();
        QCoreApplication::processEvents();
    };
    auto* canvas = window_.findChild<QWidget*>("dynamo.viewport");
    if (!strip_ || !canvas || window_.findChild<QDockWidget*>("toolsPanel") ||
        window_.findChild<QDockWidget*>("viewportPanel")) return fail(__LINE__);
    window_.resize(1080, 640);
    for (const auto& info : input::editor_tabs) {
        const auto action = QString::fromLatin1(info.action);
        if (!actions.invoke(action) || tab_ != info.tab || strip_->tab() != info.tab) return fail(__LINE__);
        const bool animate = info.tab == input::EditorTab::animate;
        const auto* marked = window_.findChild<QToolButton*>("dynamo.tab." + QString::fromLatin1(info.title).toLower());
        if (!marked || !marked->isChecked() || animate != animate_ ||
            (actions.mode() == input::EditorMode::animate) != animate) return fail(__LINE__);
        reset();
        settle();
        if (window_.dockWidgetArea(docks_[0]) != Qt::LeftDockWidgetArea ||
            window_.dockWidgetArea(docks_[1]) != Qt::RightDockWidgetArea ||
            !window_.tabifiedDockWidgets(docks_[1]).contains(docks_[3]) || docks_[0]->isHidden() ||
            docks_[1]->isHidden() || docks_[2]->isHidden() == animate) return fail(__LINE__);
        if (animation_bar_->isHidden() != animate) return fail(__LINE__);
        if (!animate) {
            // The bar gives way to the panel, and to the viewport when that fills the window.
            auto* open = &animation_bar_->open_button();
            if (animation_bar_->width() != window_.width() || !open->isVisible() ||
                open->mapTo(&window_, QPoint(open->width(), 0)).x() > window_.width() ||
                strip_->mapTo(&window_, QPoint(0, strip_->height())).y() > animation_bar_->y()) return fail(__LINE__);
            docks_[2]->show();
            settle();
            if (!animation_bar_->isHidden()) return fail(__LINE__);
            docks_[2]->hide();
            settle();
            if (animation_bar_->isHidden()) return fail(__LINE__);
            maximize_viewport();
            settle();
            if (!animation_bar_->isHidden()) return fail(__LINE__);
            maximize_viewport();
            settle();
            if (animation_bar_->isHidden()) return fail(__LINE__);
            const auto clip = animation_bar_->clip();
            auto* text = animation_bar_->findChild<QLabel*>("dynamo.animation-bar.clip");
            const auto long_name = QStringLiteral("<b>Walk</b> ").repeated(40);
            set_clip(long_name);
            settle();
            if (text->text() == long_name || !text->accessibleName().endsWith(long_name) || !open->isVisible() ||
                open->mapTo(&window_, QPoint(open->width(), 0)).x() > window_.width()) return fail(__LINE__);
            set_clip({});
            if (text->text() != "No animation") return fail(__LINE__);
            set_clip(clip);
            open->click();
            settle();
            if (tab_ != input::EditorTab::animate || !animation_bar_->isHidden() || docks_[2]->isHidden() ||
                !actions.invoke(action) || animation_bar_->isHidden()) return fail(__LINE__);
            settle();
        }
        // The Animation panel leaves the viewport the larger share.
        if (animate && docks_[2]->height() > window_.height() * 9 / 20) {
            qWarning() << "Animation panel height" << docks_[2]->height() << window_.height() << canvas->height();
            return fail(__LINE__);
        }
        if (window_.width() > 1080 || window_.height() > 640 || !strip_->fits() || canvas->height() < 160 ||
            canvas->mapTo(&window_, QPoint(0, canvas->height())).y() > strip_->mapTo(&window_, QPoint()).y()) {
            qWarning() << "Tool strip layout" << info.title << window_.size() << strip_->geometry()
                       << canvas->geometry() << strip_->fits() << "docks" << docks_[0]->width() << docks_[1]->width()
                       << docks_[1]->minimumSizeHint() << docks_[3]->minimumSizeHint();
            return fail(__LINE__);
        }
        for (const auto& group : input::tool_groups) {
            if (group.tab != info.tab || group.context == input::ToolContext::points ||
                group.context == input::ToolContext::warp) continue;
            // An image shows Make mesh and Trace, a mesh shows its tools, and any other selection shows none of them.
            if (group.context == input::ToolContext::image || group.context == input::ToolContext::mesh) {
                const bool mesh = actions.available("mesh.viewport_vertices");
                const bool wanted = group.context == input::ToolContext::mesh ? mesh : !mesh && actions.available("mesh.from_region");
                if (std::ranges::any_of(group.buttons, [&](const auto& item) {
                        return (strip_->button(QString::fromLatin1(item.id)) != nullptr) != wanted;
                    })) return fail(__LINE__);
                if (!wanted) continue;
            }
            for (const auto& item : group.buttons) {
                const auto* button = strip_->button(QString::fromLatin1(item.id));
                if (!button || !button->isVisible() || button->icon().isNull() ||
                    button->text() != QString::fromUtf8(item.label) || button->accessibleName() != button->text() ||
                    button->accessibleDescription().isEmpty() ||
                    button->isEnabled() != actions.available(QString::fromLatin1(item.id))) {
                    qWarning() << "Tool button" << item.id << button;
                    return fail(__LINE__);
                }
            }
        }
        // The switches beside View follow their commands. Animate has two of its own.
        const auto switches = strip_->view_switches();
        if (switches.size() != (animate ? 3U : 1U) ||
            switches.back()->property("actionId").toString() != "editor.options.show_bones") return fail(__LINE__);
        for (auto* button : switches) {
            const auto id = button->property("actionId").toString();
            if (!button->isVisible() || button->icon().isNull() || button->accessibleName().isEmpty()) return fail(__LINE__);
            const auto& command = actions.actions().at(id);
            const bool before = command.checked();
            button->click();
            if (command.checked() == before || button->isChecked() == before) return fail(__LINE__);
            // The key changes the button too.
            if (!actions.invoke(id)) return fail(__LINE__);
            settle();
            if (command.checked() != before || button->isChecked() != before) return fail(__LINE__);
        }
        // A bar of kinds stays in one piece.
        for (const auto& group : input::tool_groups) {
            if (group.tab != info.tab) continue;
            const QToolButton* left = nullptr;
            for (const auto& item : group.buttons) {
                const auto* button = item.choice ? strip_->button(QString::fromLatin1(item.id)) : nullptr;
                if (left && button && (button->y() != left->y() || button->x() != left->geometry().right() + 1))
                    return fail(__LINE__);
                left = button;
            }
        }
        // B frames the selection in every tab, and does nothing without one.
        for (const auto context : {input::InputContext::viewport, input::InputContext::dopesheet, input::InputContext::graph})
            if (const auto* match = shortcuts.match(QKeyEvent(QEvent::KeyPress, Qt::Key_B, Qt::NoModifier, "b"), context);
                shortcuts.binding_text("viewport.frame_selection") != "B" ||
                (viewport_.selected_objects().empty() ? match != nullptr : !match || match->id != "viewport.frame_selection"))
                return fail(__LINE__);
        // M and O work in Animate, from the viewport and from the panels below it, and nowhere else.
        for (const auto context : {input::InputContext::viewport, input::InputContext::dopesheet, input::InputContext::graph})
            for (const auto& [key, letter, id] : {std::tuple{Qt::Key_M, "m", "viewport.motion_path"},
                                                  std::tuple{Qt::Key_O, "o", "animation.ghosting"}}) {
                const auto* match = shortcuts.match(QKeyEvent(QEvent::KeyPress, key, Qt::NoModifier, letter), context);
                if (animate ? !match || match->id != id : match != nullptr) return fail(__LINE__);
            }
        if (!evidence.isEmpty() && !save_workspace_image(window_.grab(),
                QDir(evidence).filePath("tab-" + QString::fromLatin1(info.title).toLower() + ".png")))
            return fail(__LINE__);
    }
    window_.resize(original_size);

    // A refused mode change keeps the tab, the mode and the tools in step.
    {
        input::ActionRegistry refusing;
        refusing.add({"animation.mode", "Mode", "General", {}, input::InputContext::global, false, false,
                      [](input::Trigger) {}, [] { return false; }});
        refusing.set_mode(actions.mode());
        auto* original = std::exchange(actions_, &refusing);
        const bool opened = open_tab(input::EditorTab::rig);
        const bool activated = activate("Rigging");
        actions_ = original;
        const auto* animate_tab = window_.findChild<QToolButton*>("dynamo.tab.animate");
        if (opened || activated || !animate_ || tab_ != input::EditorTab::animate || !animate_tab->isChecked())
            return fail(__LINE__);
    }
    // Changing mode directly moves the tab too, and returns to the last setup tab.
    if (!actions.invoke("workspace.weight_painting") || !actions.invoke("animation.mode") ||
        tab_ != input::EditorTab::animate || !actions.invoke("animation.mode") ||
        tab_ != input::EditorTab::weights) return fail(__LINE__);

    // The strip and the Weights panel edit one brush.
    if (auto* panel_size = window_.findChild<QDoubleSpinBox*>("weights.radius")) {
        const auto brush = viewport_.weight_brush();
        strip_->brush_size().setValue(41);
        if (viewport_.weight_brush().radius != 41 || panel_size->value() != 41) return fail(__LINE__);
        panel_size->setValue(37);
        if (strip_->brush_size().value() != 37) return fail(__LINE__);
        strip_->brush_size().setValue(brush.radius);
        viewport_.configure_weight_brush(brush, viewport_.weight_bone());
    }

    if (!actions.invoke("workspace.rig_controls") || docks_[3]->isHidden() || tab_ != input::EditorTab::weights ||
        !actions.invoke("workspace.deformation") || tab_ != input::EditorTab::animate ||
        !actions.invoke("workspace.rigging")) return fail(__LINE__);

    settle();
    // Rig, Mesh and Weights keep the side widths and the place of the character.
    {
        // The project of this check is empty, and only a view with artwork keeps its place.
        const bool framed = viewport_.exercise_framed(true);
        const int before = docks_[0]->width(), wide = before + 24;
        window_.resizeDocks({docks_[0]}, {wide}, Qt::Horizontal);
        settle();
        const int left = docks_[0]->width(), right = docks_[1]->width();
        const auto place = viewport_.exercise_origin();
        for (const auto* id : {"workspace.mesh_editing", "workspace.weight_painting", "workspace.mesh_editing",
                               "workspace.weight_painting", "workspace.rigging"}) {
            if (!actions.invoke(QString::fromLatin1(id))) return fail(__LINE__);
            settle();
            const auto now = viewport_.exercise_origin();
            if (docks_[0]->width() != left || side_dock(1)->width() != right ||
                std::hypot(now.x - place.x, now.y - place.y) > 1) {
                qWarning() << "Tab change moved the picture" << id << docks_[0]->width() << left << side_dock(1)->width()
                           << right << now.x - place.x << now.y - place.y;
                return fail(__LINE__);
            }
        }
        // The place stays when a tab has other panels, and a width chosen before Focus View is kept.
        if (!actions.invoke("workspace.mesh_editing")) return fail(__LINE__);
        settle();
        const auto global = [&] { return viewport_.exercise_origin().x + canvas->mapTo(&window_, QPoint(0, 0)).x(); };
        const auto across = global();
        docks_[0]->hide();
        settle();
        for (const auto* id : {"workspace.rigging", "workspace.mesh_editing", "workspace.rigging"}) {
            const auto from = global();
            if (!actions.invoke(QString::fromLatin1(id))) return fail(__LINE__);
            settle();
            if (std::abs(global() - from) > 1) {
                qWarning() << "Tab change moved the picture sideways" << id << from << global() << across;
                return fail(__LINE__);
            }
        }
        window_.resizeDocks({docks_[0]}, {wide + 16}, Qt::Horizontal);
        settle();
        const int focused = docks_[0]->width();
        if (!actions.invoke("workspace.maximize_viewport") || !actions.invoke("workspace.weight_painting")) return fail(__LINE__);
        settle();
        if (docks_[0]->isHidden() || docks_[0]->width() != focused) return fail(__LINE__);
        if (!actions.invoke("workspace.mesh_editing")) return fail(__LINE__);
        docks_[0]->show();
        if (!actions.invoke("workspace.rigging")) return fail(__LINE__);
        settle();
        window_.resizeDocks({docks_[0]}, {before}, Qt::Horizontal);
        settle();
        viewport_.exercise_framed(framed);
    }
    const int open_height = strip_->height();
    const int canvas_height = canvas->height();
    auto* views = window_.findChild<QMenu*>("dynamo.views");
    auto* tools_item = views ? ui::find_menu_action(*views, "view.tools") : nullptr;
    auto* toggle = strip_->findChild<QToolButton*>("dynamo.tool-strip.toggle");
    if (!tools_item || !tools_item->isChecked() || !toggle || !actions.invoke("view.tools")) return fail(__LINE__);
    settle();
    if (!strip_->collapsed() || tools_item->isChecked() || strip_->button("tool.translate") || !strip_->fits() ||
        strip_->height() > open_height || canvas->height() < canvas_height || toggle->accessibleName() != "Show tools" ||
        !settings_.value("workspace/v3/tools_hidden").toBool()) return fail(__LINE__);
    toggle->click();
    settle();
    if (strip_->collapsed() || !tools_item->isChecked() || strip_->height() != open_height) return fail(__LINE__);

    auto& view = strip_->view_menu();
    auto* grid_action = ui::find_menu_action(view, "viewport.grid");
    auto* wireframe = ui::find_menu_action(view, "viewport.wireframe");
    auto* defaults = window_.findChild<QAction*>("dynamo.view-button.reset");
    for (const auto& item : input::view_items)
        if (item.id && !ui::find_menu_action(view, QString::fromLatin1(item.id))) return fail(__LINE__);
    if (!grid_action || !wireframe || !defaults || !grid_action->isCheckable()) return fail(__LINE__);
    const auto initial = viewport_.display_preferences();
    if (grid_action->isChecked() != initial.grid) return fail(__LINE__);
    grid_action->trigger();
    if (viewport_.display_preferences().grid == initial.grid || grid_action->isChecked() == initial.grid ||
        read_display_preferences(settings_).grid == initial.grid) return fail(__LINE__);
    if (!actions.invoke("viewport.grid") || viewport_.display_preferences().grid != initial.grid ||
        grid_action->isChecked() != initial.grid) return fail(__LINE__);
    static_cast<void>(actions.invoke("viewport.wireframe"));
    if (wireframe->isChecked() == initial.wireframe) return fail(__LINE__);
    defaults->trigger();
    if (viewport_.display_preferences() != DisplayPreferences{} || wireframe->isChecked() ||
        !window_.statusBar()->currentMessage().contains(QStringLiteral("restored to defaults")))
        return fail(__LINE__);
    viewport_.set_display_preferences(initial);
    write_display_preferences(settings_, initial);
    if (!actions.invoke("view.viewport_display")) return fail(__LINE__);
    QCoreApplication::processEvents();
    const bool view_opened = view.isVisible();
    view.hide();
    if (!view_opened) return fail(__LINE__);
    // The menu shows the rows of the open tab, and the others return with their tab.
    const auto open_tab = strip_->tab();
    for (const auto& tab : input::editor_tabs) {
        strip_->show_tab(tab.tab);
        Q_EMIT view.aboutToShow();
        for (const auto& item : input::view_items)
            if (item.id && ui::find_menu_action(view, QString::fromLatin1(item.id))->isVisible() !=
                    item.shown(tab.tab, strip_->context())) return fail(__LINE__);
        if (ui::find_menu_action(view, "animation.ghost_options")->isVisible() != (tab.tab == input::EditorTab::animate) ||
            !ui::find_menu_action(view, "viewport.frame_selection")->isVisible()) return fail(__LINE__);
    }
    strip_->show_tab(open_tab);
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
                           "mesh.viewport_edges", "mesh.trace_image", "mesh.fill", "mesh.retrace", "mesh.redraw", "viewport.grid", "viewport.wireframe", "viewport.frame_all",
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
    if (!new_animation_at_top || animation_entries != 82 ||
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
    std::vector<int> file_counts{3, 2, 3, 4};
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
            {"Selection", "Tools", "Mesh", "Deformation", "Weights", "Viewport"}, {5, 9, 17, 22, 5, 5}) ||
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
            {11, 6, 7, 16, 6, 13, 3}) ||
        !in_section("dynamo.rig-menu", "Bones and Objects", "selection.delete") ||
        !in_section("dynamo.rig-menu", "Constraints", "rig.constraint_configure") ||
        !in_section("dynamo.rig-menu", "Slots", "rig.draw_order") ||
        !in_section("dynamo.rig-menu", "Attachments", "rig.attachment_point") ||
        !in_section("dynamo.rig-menu", "Skins", "rig.skin_select") ||
        !in_section("dynamo.rig-menu", "Characters", "character.link") ||
        !in_section("dynamo.rig-menu", "Pose", "character.pose_mode"))
        return fail(__LINE__);
    if (!check_menu_structure("dynamo.mesh-menu", {"mesh.edit", "mesh.edit_character_weights"},
            {"Geometry", "Deformation and Controls", "Warp", "FFD"}, {4, 12, 5, 14}) ||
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
    const std::vector<int> views_counts{8, 5, 5};
#else
    const std::vector<int> views_counts{7, 5, 5};
#endif
    if (!check_menu_structure("dynamo.views", {}, {"Docks", "Panels", "Animation"}, views_counts) ||
        !in_section("dynamo.views", "Docks", "view.viewport_display") ||
        !in_section("dynamo.views", "Panels", "mesh.show_tools") ||
        !in_section("dynamo.views", "Animation", "animation.show_dopesheet"))
        return fail(__LINE__);
    auto* move_button = strip_->button("tool.translate");
    if (!move_button || !actions.invoke("tool.translate") || !move_button->isChecked()) return fail(__LINE__);
    auto* rotate = strip_->button("tool.rotate");
    move_button->click();
    if (!move_button->isChecked() || !actions.invoke("tool.rotate") || !rotate->isChecked() ||
        move_button->isChecked() || !actions.invoke("tool.last") || rotate->isChecked() ||
        !move_button->isChecked()) return fail(__LINE__);
    if (move_button->accessibleName() != QStringLiteral("Move") ||
        move_button->accessibleDescription() != QStringLiteral("Translate. Shortcut: V") ||
        !move_button->toolTip().contains(QStringLiteral("Translate")) ||
        !move_button->toolTip().contains(QStringLiteral("V"))) return fail(__LINE__);
    auto* world = strip_->button("editor.tools.world_axes");
    auto* local = strip_->button("editor.tools.local_axes");
    const bool was_world = world->isChecked();
    world->click();
    if (!world->isChecked() || local->isChecked()) return fail(__LINE__);
    local->click();
    if (world->isChecked() || !local->isChecked()) return fail(__LINE__);
    // The menu switch and the search move the mark of the bar at once.
    if (!actions.invoke("viewport.world_axes") || !world->isChecked() || local->isChecked() ||
        !actions.invoke("editor.tools.local_axes") || world->isChecked() || !local->isChecked()) return fail(__LINE__);
    if (was_world) world->click();
    auto* pose = strip_->button("character.pose_mode");
    const bool was_posed = viewport_.authoring_pose();
    pose->click();
    if (viewport_.authoring_pose() == was_posed || pose->isChecked() == was_posed) return fail(__LINE__);
    if (pose->isChecked() && tab_ == input::EditorTab::rig && !strip_->guidance().isEmpty()) return fail(__LINE__);
    pose->click();
    if (viewport_.authoring_pose() != was_posed || pose->isChecked() != was_posed) return fail(__LINE__);
    const auto key_action = [&](int key, Qt::KeyboardModifiers modifiers) {
        const QKeyEvent event(QEvent::KeyPress, key, modifiers);
        const auto* match = shortcuts.match(event, input::InputContext::global);
        return match ? match->id : QString{};
    };
    if (key_action(Qt::Key_K, input::primary_modifier()) != "editor.command_search" ||
        key_action(Qt::Key_E, input::primary_modifier()) != "animation.mode" ||
        key_action(Qt::Key_F5, Qt::NoModifier) != "workspace.rigging" ||
        key_action(Qt::Key_F6, Qt::NoModifier) != "workspace.mesh_editing" ||
        key_action(Qt::Key_F7, Qt::NoModifier) != "workspace.weight_painting" ||
        key_action(Qt::Key_F8, Qt::NoModifier) != "workspace.animation") return fail(__LINE__);
    // The icons beside View name their key. Their commands have no second place in the menu.
    for (const auto& [id, key] : {std::pair{"viewport.motion_path", "M"}, {"animation.ghosting", "O"},
                                  {"editor.options.show_bones", ""}}) {
        const auto* button = window_.findChild<QToolButton*>(QStringLiteral("dynamo.view-switch.") + QLatin1String(id));
        if (!button || ui::find_menu_action(view, QString::fromLatin1(id)) ||
            (*key && !button->toolTip().contains(QStringLiteral(" · ") + QLatin1String(key)))) return fail(__LINE__);
    }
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
    for (const auto& info : input::editor_tabs) {
        if (!actions.invoke(QString::fromLatin1(info.action))) return fail(__LINE__);
        const auto sequence = strip_->focus_order();
        if (!focus_sequence(sequence.front(), sequence)) return fail(__LINE__);
    }
    if (!activate("Rigging")) return fail(__LINE__);
    // A mouse click on a tool returns focus to the viewport. Keyboard focus stays on the control.
    strip_->button("tool.translate")->setFocus(Qt::MouseFocusReason);
    if (QApplication::focusWidget() != canvas) return fail(__LINE__);
    if (window_.centralWidget()) window_.centralWidget()->setFocus(Qt::OtherFocusReason);
    qInfo("Workspace tabs, viewport tools and the View menu verified at 1080 x 640: tab and mode sync, refused changes, "
          "labels, icons, availability, shortcut hints, keyboard order, display persistence and grouped menus");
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
                            : (full ? bounds.left() <= reference.left() + 1 && bounds.right() >= reference.right() - 1
                                    : bounds.right() < reference.left() || bounds.left() > reference.right());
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
                                       // The side panel may be on either side of the viewport.
                                       (wide ? target->geometry().left() <= receiver->geometry().left() + 1 &&
                                               target->geometry().right() >= receiver->geometry().right() - 1 :
                                           target->geometry().right() < receiver->geometry().left() ||
                                               target->geometry().left() > receiver->geometry().right()),
                                       "top or bottom dock matches intended width") ||
                                !save_edge_workspace(area, wide) || !restore(floating_layout)) return false;
                            QCoreApplication::processEvents();
                        }
                    }
                    // Drop next to occupied areas, holding one panel, a stack of two, a tab group,
                    // or a stack with a third panel beside it. A full drop
                    // lands at the window edge and a viewport drop lands beside the viewport.
                    bool ordered = true;
                    for (const auto edge : {Qt::LeftEdge, Qt::RightEdge, Qt::TopEdge, Qt::BottomEdge}) {
                        const bool side = edge == Qt::LeftEdge || edge == Qt::RightEdge;
                        const bool leading = edge == Qt::LeftEdge || edge == Qt::TopEdge;
                        const auto area = edge == Qt::LeftEdge ? Qt::LeftDockWidgetArea :
                            edge == Qt::RightEdge ? Qt::RightDockWidgetArea :
                            edge == Qt::TopEdge ? Qt::TopDockWidgetArea : Qt::BottomDockWidgetArea;
                        for (const QString& layout : {"single", "stack", "tabs", "nested"}) {
                            const bool stacked = layout == "stack" || layout == "nested";
                            const bool tabbed = layout == "tabs";
                            const bool nested = layout == "nested";
                            for (const bool full : {false, true}) {
                                auto* second = docks_[3];
                                for (auto* dock : window_.findChildren<QDockWidget*>(QString{}, Qt::FindDirectChildrenOnly))
                                    if (!dock->isFloating()) dock->hide();
                                window_.removeDockWidget(receiver);
                                window_.removeDockWidget(second);
                                window_.removeDockWidget(anchor);
                                window_.addDockWidget(area, receiver);
                                receiver->show();
                                if (nested) {
                                    window_.splitDockWidget(receiver, anchor, side ? Qt::Horizontal : Qt::Vertical);
                                    anchor->show();
                                }
                                if (tabbed) {
                                    window_.tabifyDockWidget(receiver, second);
                                    second->show();
                                    second->raise();
                                }
                                if (stacked) {
                                    window_.splitDockWidget(receiver, second, side ? Qt::Vertical : Qt::Horizontal);
                                    second->show();
                                }
                                QCoreApplication::processEvents();
                                auto* center = window_.centralWidget();
                                const auto frame = window_.contentsRect();
                                const auto middle = center->geometry().center();
                                const auto inner = center->geometry();
                                const auto destination = window_.mapToGlobal(
                                    edge == Qt::LeftEdge ? QPoint(full ? frame.left() + 2 : inner.left() + 15, middle.y()) :
                                    edge == Qt::RightEdge ? QPoint(full ? frame.right() - 2 : inner.right() - 15, middle.y()) :
                                    edge == Qt::TopEdge ? QPoint(middle.x(), full ? frame.top() + 2 : inner.top() + 15) :
                                    QPoint(middle.x(), full ? window_.statusBar()->y() - 3 : inner.bottom() - 15));
                                send(QEvent::MouseButtonPress, title->mapToGlobal(QPoint(24, title->height() / 2)),
                                     Qt::LeftButton, Qt::LeftButton);
                                send(QEvent::MouseMove, destination, Qt::NoButton, Qt::LeftButton);
                                send(QEvent::MouseButtonRelease, destination, Qt::LeftButton, Qt::NoButton);
                                QCoreApplication::processEvents();
                                const auto placed = target->geometry();
                                const auto precedes = [side](const QRect& before, const QRect& after) {
                                    return side ? before.right() < after.left() : before.bottom() < after.top();
                                };
                                const auto beside = [&](QDockWidget* occupant) {
                                    const auto rect = occupant->geometry();
                                    return occupant->isVisible() && window_.dockWidgetArea(occupant) == area &&
                                        window_.tabifiedDockWidgets(occupant).isEmpty() != tabbed &&
                                        (leading == full ? precedes(placed, rect) : precedes(rect, placed));
                                };
                                const auto first_rect = receiver->geometry();
                                const auto second_rect = second->geometry();
                                const bool intact = !stacked || (side ? first_rect.bottom() < second_rect.top()
                                                                     : first_rect.right() < second_rect.left());
                                const bool good = !target->isFloating() && window_.dockWidgetArea(target) == area &&
                                    window_.tabifiedDockWidgets(target).isEmpty() &&
                                    beside(tabbed ? second : receiver) && (!stacked || beside(second)) && intact &&
                                    (!tabbed || (window_.tabifiedDockWidgets(receiver).contains(second) &&
                                                 !second->visibleRegion().isEmpty())) &&
                                    (!nested || (beside(anchor) && precedes(first_rect, anchor->geometry()) &&
                                                 precedes(second_rect, anchor->geometry())));
                                if (!good) {
                                    qWarning() << "Edge drop order" << edge << "full" << full << layout
                                               << placed << first_rect << second_rect << center->geometry();
                                    ordered = false;
                                }
                                if (!restore(floating_layout)) return false;
                                QCoreApplication::processEvents();
                            }
                        }
                    }
                    if (!check(ordered, "edge drop lands where the silhouette shows")) return false;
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
                        // Stay clear of the 5 px window-edge zone, which docks to the frame instead.
                        case Qt::LeftEdge: point.setX(rect.left() + 16); break;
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
    if (!open_tab(input::EditorTab::rig)) return false;
    const auto* create = strip_->button("tool.create");
    if (!create || create->isEnabled() != actions.available("tool.create")) return false;
    const bool create_in_setup = create->isEnabled();
    if (!create_in_setup && !tool_guidance_->text().contains("create a bone")) return false;
    docks_[1]->hide();
    if (!actions.invoke("animation.mode") || tab_ != input::EditorTab::animate || strip_->button("tool.create") ||
        actions.available("tool.create") || !tool_guidance_->text().isEmpty() ||
        actions.invoke("tool.create") || actions.invoke("rig.bone_create") || actions.invoke("mesh.from_region") ||
        docks_[1]->isHidden() || docks_[2]->isHidden())
        return false;
    docks_[2]->setFloating(true);
    if (!actions.invoke("animation.mode") || tab_ != input::EditorTab::rig ||
        strip_->button("tool.create")->isEnabled() != create_in_setup ||
        !docks_[1]->isHidden() || !actions.invoke("animation.mode") || !docks_[2]->isFloating() ||
        !actions.invoke("animation.mode"))
        return false;
    settings_.sync();
    QSettings reopened(settings_.fileName(), settings_.format());
    const auto saved = reopened.value("workspace/v3/animate/layouts").toMap().value("Animation").toByteArray();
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

bool Workspaces::exercise_migration() {
    const auto fail = [](int line) { qWarning() << "Layout migration failed" << line; return false; };
    // The restart test opens settings written by the previous version, including its retired docks.
    // This check covers which layouts move to which mode, and that the original keys stay.
    window_.addDockWidget(Qt::RightDockWidgetArea, docks_[0]);
    const auto previous_state = window_.saveState(layout_version);
    apply_default("Rigging");
    const QVariantMap setup{{"Rigging", previous_state}, {"Animation", previous_state}, {"My Setup", previous_state},
                            {"Rig Controls", previous_state}};
    const QVariantMap animate{{"Animation", previous_state}, {"Mesh Editing", previous_state},
                              {"Deformation", previous_state}};
    settings_.remove("workspace/v3/setup");
    settings_.remove("workspace/v3/animate");
    settings_.setValue("workspace/v1/layouts", setup);
    settings_.setValue("workspace/v1/active", "My Setup");
    settings_.setValue("workspace/v2/animate/layouts", animate);
    settings_.setValue("workspace/v2/animate/active", "Mesh Editing");
    active_.clear();
    load_mode();
    QCoreApplication::processEvents();
    if (active_ != "My Setup" || tab_ != input::EditorTab::rig ||
        layouts_.keys() != QStringList{"My Setup", "Rig Controls", "Rigging"} ||
        window_.dockWidgetArea(docks_[0]) != Qt::RightDockWidgetArea || docks_[0]->isHidden() ||
        docks_[1]->isHidden()) return fail(__LINE__);
    if (settings_.value("workspace/v1/layouts").toMap() != setup ||
        settings_.value("workspace/v2/animate/layouts").toMap() != animate) return fail(__LINE__);
    if (!open_tab(input::EditorTab::animate) || active_ != "Animation" ||
        layouts_.keys() != QStringList{"Animation", "Deformation"} || !activate("Deformation") ||
        tab_ != input::EditorTab::animate) return fail(__LINE__);
    // A second start keeps the new layouts and leaves the backup alone.
    persist();
    settings_.setValue("workspace/v2/animate/layouts", QVariantMap{});
    active_.clear();
    load_mode();
    if (active_ != "Deformation" || layouts_.size() != 2) return fail(__LINE__);
    // The editor starts in Rig with Move, also when it was closed in Mesh. Coming back from Animate keeps the last tab.
    if (!open_tab(input::EditorTab::mesh)) return fail(__LINE__);
    persist();
    active_.clear();
    load_mode(true);
    const auto buttons = strip_->findChildren<QToolButton*>();
    const bool move = std::ranges::any_of(buttons, [](const auto* button) {
        return button->text() == "Move" && button->isChecked() && !button->isHidden();
    });
    if (active_ != "Rigging" || tab_ != input::EditorTab::rig || !move) return fail(__LINE__);
    if (!open_tab(input::EditorTab::mesh) || !open_tab(input::EditorTab::animate)) return fail(__LINE__);
    if (!actions_->invoke("animation.mode") || animate_ || active_ != "Mesh Editing") return fail(__LINE__);
    if (!activate("Rigging")) return fail(__LINE__);
    settings_.remove("workspace/v1");
    settings_.remove("workspace/v2");
    settings_.remove("workspace/v3/setup");
    settings_.remove("workspace/v3/animate");
    layouts_.clear();
    custom_tabs_.clear();
    reset();
    qInfo("Previous workspace layouts moved to their modes and the original keys stayed");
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
    const auto fail = [](int line) { qWarning() << "Workspace layouts failed" << line; return false; };
    if (!activate("Animation") || docks_[2]->isHidden() || !animate_) return fail(__LINE__);
    docks_[2]->setFloating(true);
    if (!docks_[2]->isFloating() || !activate("Rigging") || animate_ || !activate("Animation") ||
        !docks_[2]->isFloating()) return fail(__LINE__);
    reset();
    if (docks_[2]->isFloating() || window_.dockWidgetArea(docks_[2]) != Qt::BottomDockWidgetArea)
        return fail(__LINE__);
    if (!activate("Rigging") || docks_[0]->isHidden() || docks_[1]->isHidden() || !docks_[2]->isHidden() ||
        window_.dockWidgetArea(docks_[0]) != Qt::LeftDockWidgetArea ||
        window_.dockWidgetArea(docks_[1]) != Qt::RightDockWidgetArea) return fail(__LINE__);
    if (!exercise_migration()) return fail(__LINE__);
    // The first visit to a tab has no saved layout. Panels outside the presets may share a tab group
    // with a main panel then, as in layouts saved by earlier versions.
    const auto arrangement = window_.saveState(layout_version);
    const auto saved_layouts = layouts_;
    QList<QDockWidget*> others;
    for (auto* dock : window_.findChildren<QDockWidget*>(QString{}, Qt::FindDirectChildrenOnly))
        if (std::ranges::find(docks_, dock) == docks_.end()) others.append(dock);
    for (const auto from : {input::EditorTab::rig, input::EditorTab::mesh, input::EditorTab::weights})
        for (const auto to : {input::EditorTab::rig, input::EditorTab::mesh, input::EditorTab::weights})
            for (auto* anchor : docks_) {
                if (from == to) continue;
                if (!open_tab(from)) return fail(__LINE__);
                anchor->show();
                for (auto* dock : others) {
                    window_.removeDockWidget(dock);
                    window_.tabifyDockWidget(anchor, dock);
                    dock->show();
                }
                QCoreApplication::processEvents();
                for (auto* dock : others.sliced(1)) dock->hide();
                layouts_.remove(preset_for(to));
                if (!open_tab(to) || docks_[0]->isHidden() || docks_[1]->isHidden() || docks_[3]->isHidden() ||
                    !docks_[2]->isHidden() || !window_.tabifiedDockWidgets(docks_[1]).contains(docks_[3]))
                    return fail(__LINE__);
                for (auto* dock : others) dock->hide();
            }
    if (!activate("Rigging") || !restore(arrangement)) return fail(__LINE__);
    layouts_ = saved_layouts;
    qInfo("First visits to every Setup tab verified");
    if (!activate("Weight Painting") || docks_[0]->isHidden()) return fail(__LINE__);
    if (!save_as("Custom Test") || !rename_custom("Renamed Test") || tab_ != input::EditorTab::weights)
        return fail(__LINE__);
    maximize_viewport();
    if (!std::ranges::all_of(docks_, [](const auto* dock) { return dock->isHidden(); })) return fail(__LINE__);
    maximize_viewport();
    if (docks_[1]->isHidden()) return fail(__LINE__);
    persist();
    settings_.sync();
    QSettings reopened(settings_.fileName(), settings_.format());
    return settings_.status() == QSettings::NoError &&
           reopened.value("workspace/v3/setup/active").toString() == "Renamed Test" &&
           restore(reopened.value("workspace/v3/setup/layouts").toMap().value("Renamed Test").toByteArray());
}

} // namespace foundation
