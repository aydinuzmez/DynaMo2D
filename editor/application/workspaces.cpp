#include <QScopeGuard>
#include "workspaces.hpp"
#include "../input/input.hpp"
#include "../viewport/viewport.hpp"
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
#include <QTimer>
#include <QElapsedTimer>
#include <QInputDialog>
#include <QMainWindow>
#include <QMenuBar>
#include <QSettings>
#include <QStatusBar>
#include <QToolBar>
#include <QScrollBar>
#include <QTreeWidget>
#include <QTabWidget>
#include <QVariantMap>
#include <algorithm>

namespace foundation {
namespace {
const QStringList presets{"Rigging", "Animation", "Mesh Editing", "Weight Painting", "Deformation", "Rig Controls"};
}

Workspaces::Workspaces(QMainWindow& window, input::ActionRegistry& actions, QSettings& settings)
    : window_(window), settings_(settings), docks_{window.findChild<QDockWidget*>("hierarchy"),
      window.findChild<QDockWidget*>("inspector"), window.findChild<QDockWidget*>("animation"),
      window.findChild<QDockWidget*>("rigControls")} {
    window_.setDockNestingEnabled(true);
    auto* menu = window.menuBar()->addMenu(QStringLiteral("Workspace"));
    using namespace input;
    const auto add = [&](QString id, QString label, auto run) {
        return actions.menu(*menu, {std::move(id), std::move(label), "Workspace", {}, InputContext::global,
                                   false, false, [run](Trigger) { run(); }});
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
    add("workspace.maximize_viewport", "Toggle Viewport Focus", [this] { maximize_viewport(); });

    auto* toolbar = new QToolBar(QStringLiteral("Authoring"), &window_);
    toolbar->setObjectName("authoringToolbar");
    toolbar->setMovable(false);
    window_.addToolBar(toolbar);
    const std::array tools{
        std::pair{"animation.mode", "Setup"}, std::pair{"tool.translate", "Move"},
        std::pair{"tool.rotate", "Rotate"}, std::pair{"tool.scale", "Scale"}, std::pair{"tool.shear", "Shear"},
        std::pair{"tool.create", "Create"},
        std::pair{"mesh.viewport_vertices", "Vertices"}, std::pair{"mesh.viewport_edges", "Edges"},
        std::pair{"mesh.viewport_faces", "Faces"}, std::pair{"mesh.viewport_uv", "UV"},
        std::pair{"mesh.viewport_split", "Split Edge"}, std::pair{"tool.weights", "Weights"},
        std::pair{"mesh.viewport_warp", "Warp"}, std::pair{"animation.play_forward", "Play"},
        std::pair{"workspace.maximize_viewport", "Focus View"}};
    for (const auto& [id, label] : tools) {
        const auto found = actions.actions().find(QString::fromLatin1(id));
        if (found == actions.actions().end()) continue;
        if (found->first == "tool.translate" || found->first == "workspace.maximize_viewport")
            toolbar->addSeparator();
        auto* action = toolbar->addAction(QString::fromLatin1(label));
        action->setToolTip(found->second.label);
        toolbar_actions_.insert(found->first, action);
        actions.bind(*action, found->first);
    }
    load_mode();
}

Workspaces::~Workspaces() {
    persist();
    settings_.sync();
}

bool Workspaces::restore(const QByteArray& layout) {
    if (layout.isEmpty()) return false;
    const auto previous = window_.saveState(layout_version);
    if (window_.restoreState(layout, layout_version)) return true;
    window_.restoreState(previous, layout_version);
    return false;
}

QByteArray Workspaces::current_layout() const {
    return maximized_layout_.isEmpty() ? window_.saveState(layout_version) : maximized_layout_;
}

void Workspaces::apply_default(const QString& name) {
    for (auto* dock : docks_) {
        dock->setFloating(false);
        window_.removeDockWidget(dock);
    }
    const bool mesh_layout = name == "Mesh Editing";
    const bool authoring_default = name == "Rigging" || (animate_ && name == "Animation");
    window_.addDockWidget(mesh_layout || authoring_default ? Qt::RightDockWidgetArea : Qt::LeftDockWidgetArea, docks_[0]);
    window_.addDockWidget(mesh_layout ? Qt::LeftDockWidgetArea : Qt::RightDockWidgetArea, docks_[1]);
    if (authoring_default) window_.splitDockWidget(docks_[0], docks_[1], Qt::Vertical);
    window_.addDockWidget(Qt::BottomDockWidgetArea, docks_[2]);
    window_.setCorner(Qt::BottomRightCorner, animate_ ? Qt::RightDockWidgetArea : Qt::BottomDockWidgetArea);
    window_.addDockWidget(Qt::RightDockWidgetArea, docks_[3]);
    docks_[3]->setVisible(name == "Rig Controls");
    docks_[0]->setVisible(name != "Weight Painting");
    docks_[1]->setVisible(animate_ || name != "Animation");
    docks_[2]->setVisible(name == "Animation" || name == "Deformation");
    if (auto* diagnostics = window_.findChild<QDockWidget*>("diagnostics"))
        diagnostics->hide();

    if (authoring_default) {
        // Size hints apply only to presets and Reset. Qt restores saved layouts independently.
        window_.resizeDocks({docks_[0]}, {280}, Qt::Horizontal);
        window_.resizeDocks({docks_[0], docks_[1]}, {window_.height() * 2 / 5, window_.height() * 3 / 5}, Qt::Vertical);
        if (animate_) window_.resizeDocks({docks_[2]}, {240}, Qt::Vertical);
    }
}

bool Workspaces::activate(const QString& name) {
    if (!presets.contains(name) && !layouts_.contains(name)) return false;
    if (!active_.isEmpty()) layouts_[active_] = current_layout();
    maximized_layout_.clear();
    if (!restore(layouts_.value(name))) apply_default(presets.contains(name) ? name : presets.front());
    active_ = name;
    update_toolbar();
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
    toolbar_actions_.value("animation.mode")->setText(animate ? QStringLiteral("Animate") : QStringLiteral("Setup"));
}

void Workspaces::update_toolbar() {
    const bool custom = !presets.contains(active_);
    const bool animation = active_ == "Animation";
    const bool mesh = active_ == "Mesh Editing";
    const bool weights = active_ == "Weight Painting";
    const bool deformation = active_ == "Deformation";
    const auto show = [&](const char* id, bool visible) {
        if (auto* action = toolbar_actions_.value(QString::fromLatin1(id)))
            action->setVisible(visible || custom);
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
    show("animation.play_forward", animation || deformation);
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
        const auto save_image = [&](const QPixmap& pixmap, const QString& filename) {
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
            QSaveFile file(output.filePath(filename));
            const auto size = static_cast<qint64>(png.size());
            return !png.empty() && file.open(QIODevice::WriteOnly) &&
                   file.write(reinterpret_cast<const char*>(png.data()), size) == size && file.commit();
        };
        const auto basename = name.toLower().replace(' ', '-');
        if (!save_image(shell, basename + ".png")) return false;
        if (name == "Setup Mode" || name == "Animate Mode") {
            auto* views = window_.findChild<QMenu*>("dynamo.views");
            if (!views) return false;
            views->popup(window_.mapToGlobal(QPoint(20, 40)));
            QCoreApplication::processEvents();
            const auto menu_image = views->grab();
            views->hide();
            if (!save_image(menu_image, basename + "-views.png")) {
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
        for (auto* action : menu->actions())
            if (action->data().toString() == id) return action;
        return static_cast<QAction*>(nullptr);
    };
    const auto fail = [](int line) { qWarning() << "Views workflow failed" << line; return false; };
    auto* tree = item("view.tree");
    auto* graph = item("animation.show_graph");
    auto* dopesheet = item("animation.show_dopesheet");
    auto* animations = item("view.animations");
    auto* ghosting = item("animation.ghosting");
    auto* tabs = docks_[2]->findChild<QTabWidget*>();
    if (!tree || !graph || !dopesheet || !animations || !ghosting || !tabs) return fail(__LINE__);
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
    if (!actions.invoke("view.animations") || !actions.invoke("view.playback")) return fail(__LINE__);
    if (animations->isChecked() != !docks_[2]->isHidden() ||
        !actions.invoke("animation.ghosting") || !actions.invoke("animation.mode") ||
        !docks_[2]->isFloating() || !docks_[2]->isHidden()) return fail(__LINE__);
    reset();
    if (docks_[2]->isFloating() || tree->isChecked() != !docks_[0]->isHidden()) return fail(__LINE__);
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

bool Workspaces::exercise_restart(bool writing, const input::ActionRegistry& actions) {
    auto* tree = docks_[0]->findChild<QTreeWidget*>();
    const auto check = [](bool accepted, const char* phase) {
        if (!accepted) qWarning() << "Workspace restart assertion failed:" << phase;
        return accepted;
    };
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
    const auto menus = window_.menuBar()->findChildren<QAction*>();
    const auto create_menu = std::ranges::find_if(menus, [](const auto* action) {
        return action->data().toString() == "tool.create";
    });
    if (!create || !mode || create_menu == menus.end() || create->isEnabled() != (*create_menu)->isEnabled())
        return false;
    const bool create_in_setup = create->isEnabled();
    docks_[1]->hide();
    if (!actions.invoke("animation.mode") || mode->text() != "Animate" ||
        create->isEnabled() || (*create_menu)->isEnabled() || actions.invoke("tool.create") ||
        actions.invoke("rig.bone_create") || actions.invoke("mesh.from_region") ||
        docks_[1]->isHidden() || docks_[2]->isHidden())
        return false;
    docks_[2]->setFloating(true);
    if (!actions.invoke("animation.mode") || mode->text() != "Setup" ||
        create->isEnabled() != create_in_setup || (*create_menu)->isEnabled() != create_in_setup || !docks_[1]->isHidden() ||
        !actions.invoke("animation.mode") || !docks_[2]->isFloating() ||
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
        window_.dockWidgetArea(docks_[0]) != Qt::RightDockWidgetArea ||
        window_.dockWidgetArea(docks_[1]) != Qt::RightDockWidgetArea)
        return false;
    if (!activate("Weight Painting") || !docks_[0]->isHidden()) return false;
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
