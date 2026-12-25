#include "tool_strip.hpp"
#include "menu_organizer.hpp"
#include "transform_values.hpp"

#include "../input/command_catalog.hpp"
#include "../input/input.hpp"

#include <QAction>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QFocusEvent>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>
#include <algorithm>

namespace foundation {
namespace {
constexpr int row_height = 26;
constexpr int row_gap = 3;
constexpr int cell_gap = 3;
constexpr int group_gap = 11;
constexpr int bar_gap = 8;
constexpr int margin = 6;

void arrow(QPainter& painter, QPointF from, QPointF to) {
    painter.drawLine(from, to);
    const auto direction = (to - from) / std::max(1.0, std::hypot(to.x() - from.x(), to.y() - from.y()));
    const QPointF normal(-direction.y(), direction.x());
    painter.drawPolyline(QPolygonF{{to - direction * 3 + normal * 2.5, to, to - direction * 3 - normal * 2.5}});
}

void mesh_outline(QPainter& painter, bool points, bool edge, bool face) {
    const QPolygonF triangle{{8, 2.5}, {13.5, 13}, {2.5, 13}};
    if (face) painter.setBrush(QColor(110, 184, 235, 130));
    painter.setOpacity(points || edge ? 0.55 : 1);
    painter.drawPolygon(triangle);
    painter.setOpacity(1);
    if (edge) {
        painter.setPen(QPen(QColor("#6eb8eb"), 2.4, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(triangle[0], triangle[1]);
    }
    if (points) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor("#6eb8eb"));
        for (const auto& point : triangle) painter.drawEllipse(point, 2.1, 2.1);
    }
}

void grid(QPainter& painter) {
    for (const double at : {2.5, 8.0, 13.5}) {
        QPainterPath path(QPointF(2.5, at));
        path.quadTo(8, at + 2, 13.5, at - 1);
        painter.drawPath(path);
        painter.drawLine(QPointF(at, 3), QPointF(at, 13));
    }
}

void brush(QPainter& painter) {
    painter.drawLine(QPointF(13.5, 2.5), QPointF(7.5, 8.5));
    painter.setBrush(QColor("#6eb8eb"));
    painter.drawEllipse(QPointF(5, 11), 2.6, 2.6);
}

QIcon tool_icon(const QString& id, qreal scale) {
    QPixmap pixels(QSize(16, 16) * scale);
    pixels.setDevicePixelRatio(scale);
    pixels.fill(Qt::transparent);
    QPainter painter(&pixels);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor("#c7d4e2"), 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (id == "tool.create") {
        painter.drawPolygon(QPolygonF{{2, 13}, {4, 7}, {13, 3}, {7, 11}});
        painter.drawLine(QPointF(11, 13), QPointF(15, 13));
        painter.drawLine(QPointF(13, 11), QPointF(13, 15));
    } else if (id == "tool.translate" || id == "warp.translate") {
        for (const auto end : {QPointF(8, 1.5), QPointF(14.5, 8), QPointF(8, 14.5), QPointF(1.5, 8)})
            arrow(painter, {8, 8}, end);
    } else if (id == "tool.rotate" || id == "warp.rotate") {
        painter.drawArc(QRectF(2.5, 2.5, 11, 11), 40 * 16, 280 * 16);
        painter.drawPolyline(QPolygonF{{9.5, 5}, {12.6, 4.6}, {12.6, 1.4}});
    } else if (id == "tool.scale" || id == "warp.scale") {
        painter.drawRect(QRectF(2, 9, 5, 5));
        arrow(painter, {8, 8}, {14, 2});
    } else if (id == "tool.shear") {
        painter.drawPolygon(QPolygonF{{5, 3}, {15, 3}, {11, 13}, {1, 13}});
    } else if (id == "tool.keep_children") {
        painter.drawRoundedRect(QRectF(3, 7, 10, 7), 1.5, 1.5);
        painter.drawArc(QRectF(5, 2, 6, 9), 0, 180 * 16);
    } else if (id == "editor.tools.local_axes") {
        painter.translate(3, 0);
        painter.rotate(20);
        arrow(painter, {3, 11}, {3, 2});
        arrow(painter, {3, 11}, {12, 11});
    } else if (id == "editor.tools.world_axes") {
        arrow(painter, {3, 13}, {3, 2});
        arrow(painter, {3, 13}, {14, 13});
    } else if (id == "character.pose_mode" || id == "Pose") {
        painter.drawEllipse(QPointF(8, 3.2), 1.9, 1.9);
        painter.drawPolyline(QPolygonF{{2.5, 5}, {8, 7.5}, {13.5, 5}});
        painter.drawLine(QPointF(8, 7.5), QPointF(8, 10.5));
        painter.drawPolyline(QPolygonF{{4.5, 14.5}, {8, 10.5}, {11.5, 14.5}});
    } else if (id == "mesh.viewport_vertices") {
        mesh_outline(painter, true, false, false);
    } else if (id == "mesh.viewport_edges") {
        mesh_outline(painter, false, true, false);
    } else if (id == "mesh.viewport_warp") {
        grid(painter);
    } else if (id == "mesh.reset_shape") {
        painter.drawRect(QRectF(3, 3, 10, 10));
        painter.setBrush(QColor("#6eb8eb"));
        painter.setPen(Qt::NoPen);
        for (const auto dot : {QPointF(3, 3), QPointF(13, 3), QPointF(3, 13), QPointF(13, 13)}) painter.drawEllipse(dot, 1.8, 1.8);
    } else if (id == "mesh.fill") {
        painter.drawPolygon(QPolygonF{{8, 1.5}, {14.5, 6.5}, {12, 14}, {4, 14}, {1.5, 6.5}});
        painter.setBrush(QColor("#6eb8eb"));
        painter.setPen(Qt::NoPen);
        for (const auto dot : {QPointF(8, 5.5), QPointF(5.6, 9.6), QPointF(10.4, 9.6)}) painter.drawEllipse(dot, 1.5, 1.5);
    } else if (id == "mesh.draw_image" || id == "mesh.redraw") {
        painter.drawPolyline(QPolygonF{{12.5, 3}, {4, 3.5}, {2.5, 11}, {9, 13.5}});
        auto pen = painter.pen();
        painter.setBrush(QColor("#6eb8eb"));
        painter.setPen(Qt::NoPen);
        for (const auto dot : {QPointF(12.5, 3), QPointF(4, 3.5), QPointF(2.5, 11), QPointF(9, 13.5)}) painter.drawEllipse(dot, 1.7, 1.7);
        pen.setDashPattern({1.6, 1.8});
        painter.setPen(pen);
        painter.drawLine(QPointF(9.6, 11.8), QPointF(12.2, 4.8));
    } else if (id == "mesh.trace_image" || id == "mesh.retrace") {
        QPainterPath path(QPointF(3, 9));
        path.cubicTo(1, 2, 8, 1, 10, 4);
        path.cubicTo(16, 5, 15, 13, 9, 13);
        path.cubicTo(5, 15, 3, 12, 3, 9);
        auto pen = painter.pen();
        pen.setDashPattern({2, 1.6});
        painter.setPen(pen);
        painter.drawPath(path);
    } else if (id == "mesh.from_region") {
        painter.drawRect(QRectF(2, 3, 12, 10));
        painter.drawPolyline(QPolygonF{{2, 11}, {6, 7}, {9, 10}, {11, 8}, {14, 11}});
    } else if (id == "tool.weights") {
        brush(painter);
    } else if (id == "mesh.viewport_weight_add" || id == "mesh.viewport_weight_subtract") {
        painter.drawEllipse(QRectF(2, 2, 12, 12));
        painter.drawLine(QPointF(5, 8), QPointF(11, 8));
        if (id.endsWith("add")) painter.drawLine(QPointF(8, 5), QPointF(8, 11));
    } else if (id == "mesh.viewport_weight_replace") {
        arrow(painter, {3, 5}, {13, 5});
        arrow(painter, {13, 11}, {3, 11});
    } else if (id == "mesh.viewport_weight_smooth") {
        QPainterPath path(QPointF(1.5, 10));
        path.cubicTo(5, 1, 9, 16, 14.5, 6);
        painter.drawPath(path);
    } else if (id == "mesh.bind_bones") {
        painter.drawPolygon(QPolygonF{{1.5, 13}, {3, 8.5}, {10.5, 3}, {6, 11}});
        painter.drawLine(QPointF(12, 9.5), QPointF(12, 14.5));
        painter.drawLine(QPointF(9.5, 12), QPointF(14.5, 12));
    } else if (id == "mesh.auto_weights") {
        painter.drawLine(QPointF(1.5, 13.5), QPointF(14.5, 13.5));
        QPainterPath falloff(QPointF(1.5, 3));
        falloff.cubicTo(8, 3, 8, 11, 14.5, 11);
        painter.drawPath(falloff);
    } else if (id == "mesh.viewport_weight_bone") {
        painter.drawPolygon(QPolygonF{{2, 13}, {4, 7}, {14, 2}, {8, 11}});
    } else if (id == "Fix weights") {
        brush(painter);
        painter.setPen(QPen(QColor("#f2b65c"), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPolyline(QPolygonF{{9.5, 12}, {11.5, 14}, {15, 9.5}});
    } else if (id.endsWith(".soft.toggle")) {
        painter.drawEllipse(QPointF(8, 8), 6, 6);
        painter.setBrush(QColor("#6eb8eb"));
        painter.drawEllipse(QPointF(8, 8), 2.2, 2.2);
    } else if (id.endsWith(".reset_to_setup")) {
        painter.drawArc(QRectF(2.5, 3, 11, 11), -140 * 16, 280 * 16);
        painter.drawPolyline(QPolygonF{{2, 3}, {3, 7}, {7, 6}});
    } else if (id == "Hide" || id == "Show") {
        const double tip = id == "Hide" ? 10.5 : 5.5;
        painter.drawPolyline(QPolygonF{{3.5, 16 - tip}, {8, tip}, {12.5, 16 - tip}});
    } else if (id == "viewport.motion_path") {
        // Dots along an arc, with the playhead at its top.
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor("#c7d4e2"));
        for (const auto dot : {QPointF(1.8, 12.5), QPointF(3.6, 8.4), QPointF(12.4, 8.4), QPointF(14.2, 12.5)})
            painter.drawEllipse(dot, 1.3, 1.3);
        painter.setBrush(QColor("#6eb8eb"));
        painter.drawEllipse(QPointF(8, 5.4), 2.4, 2.4);
    } else if (id == "editor.options.show_bones") {
        // A bone as the viewport draws it: a joint and a long tip.
        painter.drawPolygon(QPolygonF{{5.2, 10.8}, {5.2, 6.6}, {14.2, 1.8}, {9.4, 10.8}});
        painter.setBrush(QColor("#6eb8eb"));
        painter.drawEllipse(QPointF(4, 12), 2.3, 2.3);
    } else if (id == "animation.ghosting") {
        // A figure with its fainter earlier pose behind it.
        const auto figure = [&](double x) {
            painter.drawEllipse(QPointF(x, 4.6), 2.3, 2.3);
            QPainterPath body(QPointF(x - 3.6, 13.8));
            body.cubicTo(x - 3.6, 7.6, x + 3.6, 7.6, x + 3.6, 13.8);
            painter.drawPath(body);
        };
        painter.setOpacity(0.5);
        figure(5);
        painter.setOpacity(1);
        figure(10.8);
    } else if (id == "View") {
        QPainterPath eye(QPointF(1.5, 8));
        eye.quadTo(8, 0.5, 14.5, 8);
        eye.quadTo(8, 15.5, 1.5, 8);
        painter.drawPath(eye);
        painter.setBrush(QColor("#c7d4e2"));
        painter.drawEllipse(QPointF(8, 8), 1.8, 1.8);
    } else {
        painter.setBrush(QColor("#c7d4e2"));
        for (const double x : {3.0, 8.0, 13.0}) painter.drawEllipse(QPointF(x, 8), 1.1, 1.1);
    }
    painter.end();
    return QIcon(pixels);
}

class ViewportFocus final : public QObject {
  public:
    using QObject::QObject;
    bool eventFilter(QObject* target, QEvent* event) override {
        if (event->type() == QEvent::FocusIn &&
            static_cast<QFocusEvent*>(event)->reason() == Qt::MouseFocusReason) {
            const auto* host = qobject_cast<QMainWindow*>(static_cast<QWidget*>(target)->window());
            if (host && host->centralWidget()) host->centralWidget()->setFocus(Qt::OtherFocusReason);
        }
        return QObject::eventFilter(target, event);
    }
};

// Values sit in a labeled holder. The values take the focus.
std::vector<QWidget*> focus_targets(QWidget* cell) {
    if (const auto* values = dynamic_cast<TransformValues*>(cell)) return values->focus_order();
    auto* value = cell->findChild<QDoubleSpinBox*>();
    if (value) return {value};
    if (auto* list = cell->findChild<QComboBox*>()) return {list};
    return {cell};
}

QString text(const char* value) { return QString::fromUtf8(value); }

template <class Item>
void fill_menu(QMenu& menu, std::span<const Item> items, input::ActionRegistry& actions) {
    for (const auto& item : items) {
        if (!item.id) {
            menu.addSeparator();
            continue;
        }
        const auto id = text(item.id);
        const auto found = actions.actions().find(id);
        if (found == actions.actions().end()) continue;
        auto* action = menu.addAction(item.label ? text(item.label) : found->second.label);
        actions.bind(*action, id);
    }
    QObject::connect(&menu, &QMenu::aboutToShow, &menu, [&actions] { actions.refresh_availability(); });
}
} // namespace

void keep_viewport_focus(QWidget& control) {
    control.setFocusPolicy(Qt::StrongFocus);
    control.installEventFilter(new ViewportFocus(&control));
}

ToolStrip::ToolStrip(QWidget* parent, input::ActionRegistry& actions) : QWidget(parent), actions_(actions) {
    setObjectName("dynamo.tool-strip");
    setAccessibleName("Viewport tools");
    auto policy = QSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    policy.setHeightForWidth(true);
    setSizePolicy(policy);
    setStyleSheet(
        "QToolButton { background: #262c36; color: palette(window-text); border: 1px solid #343d49;"
        " border-radius: 4px; padding: 2px 6px; }"
        "QToolButton[popupMode=\"2\"] { padding-right: 16px; }"
        "QToolButton::menu-indicator { width: 8px; height: 8px; subcontrol-position: right center; right: 5px; }"
        "QToolButton:hover { background: #2e3642; border-color: #465263; }"
        "QToolButton:pressed, QToolButton:checked { background: #2b4560; border-color: palette(highlight); }"
        "QToolButton:disabled { color: #66717f; background: #1d2229; border-color: #2a323d; }"
        "QToolButton:focus { border-color: #9acbff; }"
        // A bar of kinds. Blue means on, so the chosen kind is gray with a line below it.
        "QToolButton[choice] { background: #1c2027; border-radius: 0; border-left: 0;"
        " padding: 2px 7px 1px 6px; border-bottom: 2px solid #343d49; }"
        "QToolButton[choice=\"first\"] { border-left: 1px solid #343d49;"
        " border-top-left-radius: 4px; border-bottom-left-radius: 4px; }"
        "QToolButton[choice=\"last\"] { border-top-right-radius: 4px; border-bottom-right-radius: 4px; }"
        "QToolButton[choice]:hover { background: #2e3642; }"
        "QToolButton[choice]:checked, QToolButton[choice]:pressed { background: #343d49;"
        " border-color: #343d49; border-bottom-color: #e1e7ef; }"
        "QToolButton[choice]:disabled { background: #1d2229; color: #66717f; border-color: #2a323d; }"
        "QToolButton[choice]:disabled:checked { border-bottom-color: #66717f; }"
        "QToolButton[choice]:focus { border: 1px solid #9acbff; border-bottom-width: 2px; }");

    const auto style = [](QToolButton& button) {
        button.setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        button.setIconSize({16, 16});
        keep_viewport_focus(button);
    };
    const auto menu_button = [&](const char* title, const QString& name) {
        auto* button = new QToolButton(this);
        button->setObjectName(name);
        button->setText(text(title));
        button->setAccessibleName(text(title));
        button->setIcon(tool_icon(text(title), devicePixelRatioF()));
        style(*button);
        button->setPopupMode(QToolButton::InstantPopup);
        button->setProperty("dynamo.menuTrigger", true);
        auto* menu = new QMenu(button);
        menu->setTitle(text(title));
        button->setMenu(menu);
        return button;
    };
    for (std::size_t index = 0; index < input::tool_groups.size(); ++index) {
        const auto& group = input::tool_groups[index];
        const auto add_cell = [&](QWidget* widget) {
            widget->setProperty("toolGroup", text(group.title));
            cells_.push_back({widget, group.tab, group.context, index});
        };
        const auto tab_name = text(input::editor_tabs[static_cast<std::size_t>(group.tab)].title).toLower();
        for (std::size_t place = 0; place < group.buttons.size(); ++place) {
            const auto& item = group.buttons[place];
            const auto id = text(item.id);
            // The hint for a plain image takes the place of the kinds of brush.
            if (item.choice && group.tab == input::EditorTab::weights && !plain_image_) {
                plain_image_ = new QLabel(QStringLiteral("Plain image. Make a mesh first."), this);
                plain_image_->setObjectName("dynamo.tool.plain-image");
                plain_image_->setAlignment(Qt::AlignCenter);
                add_cell(plain_image_);
            }
            const auto found = actions.actions().find(id);
            if (found == actions.actions().end()) continue;
            auto* button = new QToolButton(this);
            button->setObjectName("dynamo.tool." + tab_name + "." + id);
            button->setProperty("actionId", id);
            auto* action = new QAction(tool_icon(id, devicePixelRatioF()), text(item.label), button);
            action->setToolTip(found->second.label);
            actions.bind(*action, id);
            // A click toggles the button before its command runs. Show the authoritative state afterwards.
            connect(action, &QAction::triggered, this, [this] {
                actions_.refresh_availability();
                refresh();
            });
            if (action->isCheckable()) connect(action, &QAction::toggled, this, [this] { refresh(); });
            // The buttons of the Mesh tab follow the selected artwork.
            if (group.tab == input::EditorTab::mesh && (id == "mesh.from_region" || id == "mesh.viewport_vertices"))
                connect(action, &QAction::enabledChanged, this, [this] { refresh(); });
            button->setDefaultAction(action);
            if (item.choice)
                button->setProperty("choice", place == 0 || !group.buttons[place - 1].choice ? "first"
                    : place + 1 == group.buttons.size() || !group.buttons[place + 1].choice ? "last" : "middle");
            style(*button);
            // The visible label stays in the accessible name so voice control can address the button.
            button->setAccessibleName(text(item.label));
            button->setAccessibleDescription(found->second.label);
            add_cell(button);
            cells_.back().choice = item.choice;
        }
        if (group.buttons.data() == input::tool_items::brush) {
            const auto field = [&](const char* title, const char* name, double minimum, double maximum, double step,
                                   int decimals) {
                auto* holder = new QWidget(this);
                auto* layout = new QHBoxLayout(holder);
                layout->setContentsMargins(4, 0, 0, 0);
                layout->setSpacing(4);
                auto* label = new QLabel(text(title), holder);
                auto* value = new QDoubleSpinBox(holder);
                value->setObjectName(text(name));
                value->setAccessibleName("Brush " + text(title).toLower());
                value->setRange(minimum, maximum);
                value->setSingleStep(step);
                value->setDecimals(decimals);
                value->setKeyboardTracking(false);
                value->setFixedWidth(value->fontMetrics().horizontalAdvance("000.00") + 30);
                label->setBuddy(value);
                layout->addWidget(label);
                layout->addWidget(value);
                add_cell(holder);
                return value;
            };
            auto* holder = new QWidget(this);
            auto* layout = new QHBoxLayout(holder);
            layout->setContentsMargins(4, 0, 0, 0);
            layout->setSpacing(4);
            auto* label = new QLabel(QStringLiteral("Bone"), holder);
            paint_bone_ = new QComboBox(holder);
            paint_bone_->setObjectName("dynamo.tool.paint-bone");
            paint_bone_->setAccessibleName("Bone to paint");
            // A key sequence needs a letter to have a name, such as Cmd+A or Ctrl+A in the style of the platform.
            const auto command_key = QKeySequence(QKeyCombination(input::primary_modifier(), Qt::Key_A))
                .toString(QKeySequence::NativeText).chopped(1).remove(QLatin1Char('+'));
            paint_bone_->setToolTip(QStringLiteral("Painting changes the weights of this bone. While painting, click a bone "
                                                   "beside the mesh to choose it. Over the mesh, hold %1 and click.")
                .arg(command_key));
            paint_bone_->setFixedWidth(paint_bone_->fontMetrics().horizontalAdvance("Right shoulder") + 44);
            paint_bone_->setEnabled(false);
            label->setBuddy(paint_bone_);
            layout->addWidget(label);
            layout->addWidget(paint_bone_);
            add_cell(holder);
            brush_size_ = field("Size", "dynamo.tool.brush-size", 1, 512, 1, 0);
            brush_strength_ = field("Strength", "dynamo.tool.brush-strength", 0, 1, 0.05, 2);
        }
        const bool rig_tools = group.tab == input::EditorTab::rig && !transform_values_[0];
        if (rig_tools || (group.tab == input::EditorTab::animate && !transform_values_[1])) {
            auto* values = new TransformValues(this, !rig_tools);
            transform_values_[rig_tools ? 0 : 1] = values;
            add_cell(values);
            if (!rig_tools) cells_.back().context = input::ToolContext::bones;
        }
        if (group.menu_title) {
            auto* button = menu_button(group.menu_title, "dynamo.tool-menu." + tab_name + "." +
                                                             text(group.title).toLower().replace(' ', '-'));
            button->setAccessibleDescription(text(group.title) + " commands");
            fill_menu(*button->menu(), group.menu, actions);
            add_cell(button);
        }
    }

    view_button_ = menu_button("View", "dynamo.view-button");
    view_button_->setToolTip("Display and camera");
    view_button_->setAccessibleDescription("Display and camera commands");
    view_menu_ = view_button_->menu();
    view_menu_->setObjectName("dynamo.view-button.menu");
    connect(view_menu_, &QMenu::aboutToShow, this, [this] {
        for (const auto& item : input::view_items)
            if (item.id)
                if (auto* action = ui::find_menu_action(*view_menu_, text(item.id))) action->setVisible(item.shown(tab_, context()));
    });
    fill_menu(*view_menu_, std::span<const input::ViewItem>{input::view_items}, actions);

    for (const auto& item : input::view_switches) {
        const auto id = text(item.id);
        if (!actions.actions().contains(id)) continue;
        auto* button = new QToolButton(this);
        button->setObjectName("dynamo.view-switch." + id);
        button->setProperty("actionId", id);
        auto* action = new QAction(tool_icon(id, devicePixelRatioF()), text(item.label), button);
        actions.bind(*action, id);
        connect(action, &QAction::triggered, this, [this] { actions_.refresh_availability(); });
        button->setDefaultAction(action);
        style(*button);
        button->setToolButtonStyle(Qt::ToolButtonIconOnly);
        button->setAccessibleName(text(item.label));
        if (id == "animation.ghosting") {
            button->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(button, &QWidget::customContextMenuRequested, this,
                    [this] { static_cast<void>(actions_.invoke("animation.ghost_options")); });
        }
        view_switches_.push_back(button);
    }

    toggle_ = new QToolButton(this);
    toggle_->setObjectName("dynamo.tool-strip.toggle");
    keep_viewport_focus(*toggle_);
    connect(toggle_, &QToolButton::clicked, this, [this] { set_collapsed(!collapsed_); });

    QWidget* previous = nullptr;
    const auto chain = [&previous](QWidget* widget) {
        auto targets = focus_targets(widget);
        if (dynamic_cast<TransformValues*>(widget)) {
            // Values that are unused or disabled now still need their place.
            targets.clear();
            for (auto* field : widget->findChildren<QDoubleSpinBox*>()) targets.push_back(field);
            targets.push_back(widget->findChild<QToolButton*>());
        }
        for (auto* target : targets) {
            if (previous) setTabOrder(previous, target);
            previous = target;
        }
    };
    for (const auto& cell : cells_) chain(cell.widget);
    for (auto* button : view_switches_) chain(button);
    chain(view_button_);
    chain(toggle_);
    refresh();
}

input::ToolContext ToolStrip::context() const {
    for (const auto& cell : cells_) {
        if (cell.tab != input::EditorTab::animate) continue;
        const auto* tool = qobject_cast<QToolButton*>(cell.widget);
        if (!tool || !tool->isChecked()) continue;
        const auto id = tool->property("actionId").toString();
        if (id == "mesh.viewport_vertices") return input::ToolContext::points;
        if (id == "mesh.viewport_warp") return input::ToolContext::warp;
    }
    return input::ToolContext::bones;
}

bool ToolStrip::shown(const Cell& cell, input::ToolContext context) const {
    if (collapsed_ || cell.tab != tab_) return false;
    if (cell.widget == plain_image_) return shows_plain_image_;
    if (shows_plain_image_ && cell.choice && cell.tab == input::EditorTab::weights) return false;
    const auto usable = [this](const char* id) {
        return std::ranges::any_of(cells_, [&](const Cell& peer) {
            const auto* tool = peer.tab == input::EditorTab::mesh ? qobject_cast<QToolButton*>(peer.widget) : nullptr;
            return tool && tool->property("actionId").toString() == QLatin1String(id) && tool->defaultAction()->isEnabled();
        });
    };
    switch (cell.context) {
    case input::ToolContext::always: return true;
    case input::ToolContext::image: return usable("mesh.from_region") && !usable("mesh.viewport_vertices");
    case input::ToolContext::mesh: return usable("mesh.viewport_vertices");
    default: return cell.context == context;
    }
}

int ToolStrip::gap_between(const Cell& left, const Cell& right) {
    if (left.group != right.group) return group_gap;
    return left.choice && right.choice ? 0 : left.choice || right.choice ? bar_gap : cell_gap;
}

int ToolStrip::arrange(int width, input::ToolContext context, bool apply) {
    // Hidden widgets have no style yet, and the style decides their width.
    for (auto* widget : findChildren<QWidget*>()) widget->ensurePolished();
    const int toggle_width = std::max(row_height, toggle_->sizeHint().width());
    const int view_width = view_button_->sizeHint().width();
    int switches_width = 0;
    const auto switches = view_switches();
    for (const auto* button : switches) switches_width += button->sizeHint().width() + cell_gap;
    const int trailing = toggle_width + cell_gap + view_width + switches_width + group_gap;
    struct Row {
        std::vector<std::pair<const Cell*, int>> cells;
        int width = 0;
    };
    const auto wrap = [&](bool keep_groups) {
        std::vector<Row> rows(1);
        const auto available = [&] {
            return std::max(1, width - 2 * margin - (rows.size() == 1 ? trailing : 0));
        };
        // Width of the visible cells from `first` while `keep` accepts them.
        const auto run = [&](std::size_t first, const auto& keep) {
            int total = 0;
            const Cell* last = nullptr;
            for (std::size_t at = first; at < cells_.size() && keep(cells_[at]); ++at) {
                if (!shown(cells_[at], context)) continue;
                total += (last ? gap_between(*last, cells_[at]) : 0) + cells_[at].widget->sizeHint().width();
                last = &cells_[at];
            }
            return total;
        };
        const Cell* previous = nullptr;
        for (std::size_t index = 0; index < cells_.size(); ++index) {
            const auto& cell = cells_[index];
            if (!shown(cell, context)) continue;
            const int size = cell.widget->sizeHint().width();
            const bool new_group = previous && previous->group != cell.group;
            if (keep_groups && new_group && !rows.back().cells.empty() &&
                rows.back().width + group_gap +
                    run(index, [&](const Cell& peer) { return peer.group == cell.group; }) > available()) rows.emplace_back();
            // A bar of kinds moves to the next row as one piece, unless no row can hold it.
            int needed = size;
            if (cell.choice && !(previous && previous->choice && !new_group))
                if (const int bar = run(index, [&](const Cell& peer) { return peer.choice && peer.group == cell.group; });
                    bar <= width - 2 * margin) needed = bar;
            auto* row = &rows.back();
            const auto gap = [&] { return row->cells.empty() ? 0 : gap_between(*row->cells.back().first, cell); };
            if (row->width + gap() + needed > available() && !row->cells.empty()) row = &rows.emplace_back();
            // The first row shares its width with View. A narrow window may leave it to those buttons.
            else if (rows.size() == 1 && needed > available()) row = &rows.emplace_back();
            row->width += gap() + size;
            row->cells.emplace_back(&cell, size);
            previous = &cell;
        }
        return rows;
    };
    // Whole groups read better, but not at the cost of viewport height.
    auto rows = wrap(true);
    if (auto compact = wrap(false); compact.size() < rows.size()) rows = std::move(compact);
    const int height = margin + static_cast<int>(rows.size()) * (row_height + row_gap) - row_gap + margin / 2;
    if (!apply) return height;

    dividers_.clear();
    for (const auto& cell : cells_) cell.widget->setVisible(shown(cell, context));
    for (std::size_t index = 0; index < rows.size(); ++index) {
        const auto& row = rows[index];
        const int space = width - 2 * margin - (index == 0 ? trailing : 0);
        const int y = margin + static_cast<int>(index) * (row_height + row_gap);
        int x = margin + std::max(0, (space - row.width) / 2);
        const Cell* previous = nullptr;
        for (const auto& [cell, size] : row.cells) {
            if (previous) {
                const bool same = previous->group == cell->group;
                if (!same) dividers_.emplace_back(x + group_gap / 2, y + 5, x + group_gap / 2, y + row_height - 6);
                x += gap_between(*previous, *cell);
            }
            cell->widget->setGeometry(x, y, size, row_height);
            x += size;
            previous = cell;
        }
    }
    toggle_->setGeometry(width - margin - toggle_width, margin, toggle_width, row_height);
    view_button_->setGeometry(width - margin - toggle_width - cell_gap - view_width, margin, view_width, row_height);
    int left = view_button_->x() - switches_width;
    for (auto* button : view_switches_) button->setVisible(std::ranges::contains(switches, button));
    for (auto* button : switches) {
        button->setGeometry(left, margin, button->sizeHint().width(), row_height);
        left += button->width() + cell_gap;
    }
    update();
    return height;
}

int ToolStrip::heightForWidth(int width) const {
    auto& self = const_cast<ToolStrip&>(*this);
    if (tab_ == input::EditorTab::mesh && !collapsed_)
        // The warp row is there only while it has tools. The artwork keeps its place when it opens.
        return self.arrange(width, context(), false);
    if (tab_ != input::EditorTab::animate || collapsed_) return self.arrange(width, input::ToolContext::always, false);
    // Changing between bones, points and warp must not resize the viewport.
    return std::max({self.arrange(width, input::ToolContext::bones, false),
                     self.arrange(width, input::ToolContext::points, false),
                     self.arrange(width, input::ToolContext::warp, false)});
}

QSize ToolStrip::sizeHint() const { return {480, heightForWidth(480)}; }
QSize ToolStrip::minimumSizeHint() const { return {160, margin + row_height + margin / 2}; }

void ToolStrip::refresh() {
    toggle_->setText(collapsed_ ? QStringLiteral("Tools") : QString{});
    toggle_->setToolButtonStyle(collapsed_ ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonIconOnly);
    toggle_->setIcon(tool_icon(collapsed_ ? "Show" : "Hide", devicePixelRatioF()));
    toggle_->setAccessibleName(collapsed_ ? "Show tools" : "Hide tools");
    toggle_->setToolTip(toggle_->accessibleName());
    for (const auto& cell : cells_)
        if (const auto* tool = qobject_cast<QToolButton*>(cell.widget); tool && tool->isChecked() && cell.tab == tab_)
            for (auto* values : transform_values_) values->show_tool(tool->property("actionId").toString());
    arrange(width(), context(), true);
    if (const int next = heightForWidth(width()); tab_ == input::EditorTab::mesh && next != height_) {
        if (height_ && height_change_) height_change_();
        height_ = next;
        updateGeometry();
    }
}

void ToolStrip::show_tab(input::EditorTab tab) {
    tab_ = tab;
    refresh();
    updateGeometry();
}

void ToolStrip::show_plain_image(bool plain) {
    if (shows_plain_image_ == plain) return;
    shows_plain_image_ = plain;
    // The hint is as wide as the kinds of brush, so the other tools stay in place.
    int width = 0;
    for (const auto& cell : cells_)
        if (cell.choice && cell.tab == input::EditorTab::weights) {
            cell.widget->ensurePolished();
            width += cell.widget->sizeHint().width();
        }
    plain_image_->setFixedWidth(std::max(width, plain_image_->fontMetrics().horizontalAdvance(plain_image_->text()) + 16));
    refresh();
    updateGeometry();
}

void ToolStrip::set_collapsed(bool collapsed) {
    if (collapsed_ == collapsed) return;
    collapsed_ = collapsed;
    refresh();
    updateGeometry();
    if (collapsed_changed_) collapsed_changed_(collapsed_);
}

void ToolStrip::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    arrange(width(), context(), true);
}

void ToolStrip::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.fillRect(rect(), QColor("#1c2027"));
    painter.setPen(QColor("#343d49"));
    painter.drawLine(0, 0, width(), 0);
    painter.drawLines(dividers_.data(), static_cast<int>(dividers_.size()));
}

void ToolStrip::sync_shortcut_hints(const input::ShortcutManager& shortcuts) {
    for (const auto& cell : cells_) {
        auto* button = qobject_cast<QToolButton*>(cell.widget);
        const auto id = button ? button->property("actionId").toString() : QString{};
        const auto found = actions_.actions().find(id);
        if (found == actions_.actions().end()) continue;
        const auto& label = found->second.label;
        const auto hint = shortcuts.binding_text(id);
        const auto needs = id == "mesh.viewport_vertices" ? QStringLiteral("\nNeeds a selected visible mesh")
                         : id == "mesh.viewport_warp"     ? QStringLiteral("\nNeeds a selected mesh with a warp")
                                                          : QString{};
        button->defaultAction()->setToolTip((hint.isEmpty() ? label : label + QStringLiteral(" · ") + hint) + needs);
        button->setAccessibleDescription(hint.isEmpty() ? label : label + QStringLiteral(". Shortcut: ") + hint);
    }
    for (auto* button : view_switches_) {
        const auto id = button->property("actionId").toString();
        const auto hint = shortcuts.binding_text(id);
        const auto label = button->accessibleName();
        const auto more = id == "animation.ghosting" ? QStringLiteral("\nRight-click for options") : QString{};
        button->defaultAction()->setToolTip((hint.isEmpty() ? label : label + QStringLiteral(" · ") + hint) + more);
        button->setAccessibleDescription(hint.isEmpty() ? label : label + QStringLiteral(". Shortcut: ") + hint);
    }
    // A tab puts the shortcut in the right column of the menu.
    for (const auto& item : input::view_items) {
        auto* action = item.id ? ui::find_menu_action(*view_menu_, text(item.id)) : nullptr;
        if (!action) continue;
        const auto label = action->text().section(QLatin1Char('\t'), 0, 0);
        const auto hint = shortcuts.binding_text(text(item.id));
        action->setText(hint.isEmpty() ? label : label + QLatin1Char('\t') + hint);
    }
}

QString ToolStrip::guidance() const {
    const auto unavailable = [this](const char* id) {
        const auto* tool = button(QString::fromLatin1(id));
        return tool && !tool->isEnabled();
    };
    const auto in_use = [this](const char* id) {
        const auto* tool = button(QString::fromLatin1(id));
        return tool && tool->isChecked();
    };
    switch (tab_) {
    case input::EditorTab::rig:
        // Test pose creates nothing, so it needs no parent bone.
        if (in_use("character.pose_mode")) return {};
        return unavailable("tool.create") ? QStringLiteral("Select a skeleton or parent bone to create a bone.") : QString{};
    case input::EditorTab::mesh:
        if (collapsed_ || context() == input::ToolContext::warp) return {};
        // An open preview says itself what it does.
        if (const auto* bar = window()->findChild<QWidget*>("dynamo.image-trace"); bar && !bar->isHidden()) return {};
        if (in_use("mesh.viewport_vertices"))
            return QStringLiteral("Click adds a point. Double-click removes one.");
        if (in_use("mesh.viewport_edges")) return QStringLiteral("Drag from point to point to draw an edge.");
        if (button("mesh.viewport_vertices")) return {};
        // The Inspector edits a selected warp.
        if (actions_.available("mesh.viewport_warp")) return {};
        return button("mesh.from_region") ? QStringLiteral("Make mesh starts with four corners.")
                                          : QStringLiteral("Click an image to make a mesh.");
    case input::EditorTab::weights:
        if (shows_plain_image_ && !collapsed_) return {};
        if (unavailable("tool.weights")) return QStringLiteral("Select a visible mesh to paint.");
        if (in_use("tool.weights")) return {};
        return weight_points_chosen_ ? QStringLiteral("Click a bone to add it.")
                                     : QStringLiteral("Click a point, or choose Paint.");
    case input::EditorTab::animate:
        // Posing needs no mesh. The shape tools say in their tooltips what they need.
        return {};
    }
    return {};
}

void ToolStrip::open_view_menu() {
    if (!isVisible() || view_menu_->isVisible()) return;
    view_button_->setFocus(Qt::ShortcutFocusReason);
    view_menu_->popup(view_button_->mapToGlobal(QPoint(0, 0)) - QPoint(0, view_menu_->sizeHint().height()));
}

QToolButton* ToolStrip::button(const QString& id) const {
    const auto current = context();
    for (const auto& cell : cells_)
        if (shown(cell, current) && cell.widget->property("actionId").toString() == id)
            return qobject_cast<QToolButton*>(cell.widget);
    return nullptr;
}

std::vector<QToolButton*> ToolStrip::view_switches() const {
    std::vector<QToolButton*> result;
    for (auto* button : view_switches_) {
        const auto id = button->property("actionId").toString();
        if (std::ranges::any_of(input::view_switches, [&](const auto& item) {
                return id == QLatin1String(item.id) && item.shown(tab_, input::ToolContext::always);
            })) result.push_back(button);
    }
    return result;
}

std::vector<QWidget*> ToolStrip::focus_order() const {
    std::vector<QWidget*> result;
    const auto current = context();
    for (const auto& cell : cells_) {
        if (!shown(cell, current)) continue;
        for (auto* target : focus_targets(cell.widget))
            if (target->isEnabled()) result.push_back(target);
    }
    const auto switches = view_switches();
    result.insert(result.end(), switches.begin(), switches.end());
    result.push_back(view_button_);
    result.push_back(toggle_);
    return result;
}

bool ToolStrip::fits() const {
    const auto current = context();
    const auto inside = [this](const QWidget& widget) {
        return rect().contains(widget.geometry()) && widget.width() >= widget.sizeHint().width();
    };
    std::vector<QRect> used{view_button_->geometry(), toggle_->geometry()};
    if (!inside(*view_button_) || !inside(*toggle_)) return false;
    for (const auto* button : view_switches()) {
        if (!inside(*button) || button->geometry().intersects(view_button_->geometry())) return false;
        used.push_back(button->geometry());
    }
    for (const auto& cell : cells_) {
        if (!shown(cell, current)) continue;
        if (!inside(*cell.widget) ||
            std::ranges::any_of(used, [&](const QRect& row) { return row.intersects(cell.widget->geometry()); }))
            return false;
        used.push_back(cell.widget->geometry());
    }
    return true;
}

} // namespace foundation
