#include "editor_style.hpp"

#include <QIcon>
#include <QPainter>
#include <QPixmap>
#include <QPen>

#include <QApplication>
#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <utility>
#include <vector>
#include <QPalette>
#include <QDockWidget>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QVBoxLayout>
#include <QPointer>
#include <QTimer>
#include <QMainWindow>
#include <QProxyStyle>
#include <QStyleOptionMenuItem>
#include <QRubberBand>
#include <QScreen>
#include <QStatusBar>
#include <QTabBar>

namespace foundation {
namespace {

class DockPanelDrag final : public QObject {
public:
    DockPanelDrag(QWidget& header, QMainWindow& window, QTabBar* tabs, QDockWidget* source)
        : QObject(&header), header_(header), window_(window), tabs_(tabs), source_(source) {
        qApp->installEventFilter(this);
    }
    ~DockPanelDrag() override { clear_preview(); }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (dock_ && ((watched == qApp && event->type() == QEvent::ApplicationDeactivate) ||
                      (watched == &header_ && event->type() == QEvent::UngrabMouse))) {
            cancel_drag();
            dock_.clear();
        }
        if (event->type() == QEvent::KeyPress && dock_) {
            auto* key = static_cast<QKeyEvent*>(event);
            if (key->key() == Qt::Key_Escape) {
                cancel_drag();
                return true;
            }
        }
        if (watched != &header_) return false;
        auto* window = &window_;
        switch (event->type()) {
        case QEvent::MouseButtonPress: {
            auto* mouse = static_cast<QMouseEvent*>(event);
            if (mouse->button() != Qt::LeftButton) break;
            dock_.clear();
            cancelled_ = false;
            dragging_ = false;
            floating_origin_.reset();
            clear_preview();
            auto* dock = source_.data();
            if (tabs_) {
                const int index = tabs_->tabAt(mouse->position().toPoint());
                if (index >= 0) dock = find_dock(*window, tabs_->tabText(index));
            }
            if (dock && dock->features().testFlag(QDockWidget::DockWidgetFloatable) &&
                dock->features().testFlag(QDockWidget::DockWidgetMovable) &&
                (tabs_ || dock->titleBarWidget() == &header_)) {
                dock_ = dock;
                press_position_ = mouse->position().toPoint();
                if (dock->isFloating()) floating_origin_ = dock->frameGeometry().topLeft();
                floating_offset_ = floating_origin_
                    ? mouse->globalPosition().toPoint() - *floating_origin_
                    : QPoint(40, 12);
                if (!tabs_) return true;
                original_layout_ = window->saveState();
            }
            break;
        }
        case QEvent::MouseMove: {
            auto* mouse = static_cast<QMouseEvent*>(event);
            if (!dock_ || !mouse->buttons().testFlag(Qt::LeftButton)) break;
            if (cancelled_) return true;
            const int threshold = QApplication::startDragDistance();
            const auto local = mouse->position().toPoint();
            if (!dragging_ && (!tabs_ ? (local - press_position_).manhattanLength() < threshold :
                              tabs_->rect().adjusted(-threshold, -threshold, threshold, threshold).contains(local))) {
                // Defer the reorder to release so crossing the strip never moves
                // the source group before the user commits the gesture.
                return true;
            }
            dragging_ = true;
            const auto position = mouse->globalPosition().toPoint();
            const auto target = drop_target(*window, position);
            if (target.dock || target.edge) {
                if (!highlight_) {
                    if (floating_origin_) {
                        auto* overlay = new QWidget(dock_, Qt::Tool | Qt::FramelessWindowHint |
                            Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus);
                        overlay->setObjectName("dynamoFloatingDockTarget");
                        overlay->setAttribute(Qt::WA_ShowWithoutActivating);
                        overlay->setAttribute(Qt::WA_TranslucentBackground);
                        auto* layout = new QVBoxLayout(overlay);
                        layout->setContentsMargins(0, 0, 0, 0);
                        auto* rubber_band = new QRubberBand(QRubberBand::Rectangle, overlay);
                        layout->addWidget(rubber_band);
                        rubber_band->show();
                        highlight_ = overlay;
                    } else {
                        highlight_ = new QRubberBand(QRubberBand::Rectangle, window);
                    }
                    highlight_->setAttribute(Qt::WA_TransparentForMouseEvents);
                }
                const QRect bounds(floating_origin_ ? target.bounds.topLeft() :
                    window->mapFromGlobal(target.bounds.topLeft()), target.bounds.size());
                if (highlight_->geometry() != bounds) highlight_->setGeometry(bounds);
                if (!highlight_->isVisible()) {
                    highlight_->show();
                    highlight_->raise();
                }
            } else if (highlight_ && highlight_->isVisible()) {
                highlight_->hide();
            }
            if (floating_origin_) {
                // Let the window system present the latest position on its own
                // cadence instead of adding a second timer to pointer delivery.
                if (!target.dock && !target.edge) {
                    const auto destination = position - floating_offset_;
                    if (dock_->pos() != destination) dock_->move(destination);
                }
                return true;
            }
            if (!preview_) {
                // Moving a child overlay invalidates the editor backing store,
                // including the area around the native Metal viewport. Move a
                // separate, non-interactive window through the compositor instead.
                preview_ = new QLabel(window, Qt::Tool | Qt::FramelessWindowHint |
                    Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus);
                preview_->setObjectName("dynamoDockSingleTab");
                preview_->setAlignment(Qt::AlignLeft | Qt::AlignTop);
                preview_->setFixedSize(224, 76);
                preview_->setAccessibleName(QStringLiteral("Dock drag preview"));
                preview_->setAttribute(Qt::WA_ShowWithoutActivating);
                preview_->setAttribute(Qt::WA_TransparentForMouseEvents);
            }
            const auto text = target.dock
                ? QStringLiteral("%1 → %2").arg(dock_->windowTitle(), target.dock->windowTitle())
                : dock_->windowTitle();
            if (preview_->text() != text) preview_->setText(text);
            auto origin = position + QPoint(12, 12);
            if (auto* screen = QGuiApplication::screenAt(position)) {
                const auto bounds = screen->availableGeometry();
                origin.setX(std::clamp(origin.x(), bounds.left(),
                    std::max(bounds.left(), bounds.right() - preview_->width() + 1)));
                origin.setY(std::clamp(origin.y(), bounds.top(),
                    std::max(bounds.top(), bounds.bottom() - preview_->height() + 1)));
            }
            if (preview_->pos() != origin) preview_->move(origin);
            if (!preview_->isVisible()) preview_->show();
            return true;
        }
        case QEvent::MouseButtonRelease: {
            auto* mouse = static_cast<QMouseEvent*>(event);
            if (!dock_ || mouse->button() != Qt::LeftButton) break;
            const auto dock = dock_;
            const bool detached = dragging_;
            const auto position = mouse->globalPosition().toPoint();
            const auto drop = detached ? drop_target(*window, position) : DropTarget{};
            const QPointer<QDockWidget> target = drop.dock;
            const auto edge = drop.edge;
            const bool full_span = drop.full_span;
            const auto preview_size = drop.bounds.size();
            const auto floating_offset = floating_offset_;

            dock_.clear();
            clear_preview();
            if (cancelled_) {
                if (tabs_) {
                    const auto layout = original_layout_;
                    QTimer::singleShot(0, window, [window, layout] { window->restoreState(layout); });
                }
            } else if (detached) {
                // Finish Qt's in-strip interaction before moving the dock.
                QTimer::singleShot(0, dock, [window, dock, target, position, edge, floating_offset, full_span, preview_size] {
                    if ((target || edge) && dock->isFloating()) dock->setFloating(false);
                    if (target && edge) {
                        split_group(*window, *target, *dock, *edge);
                    } else if (target) {
                        if (!window->tabifiedDockWidgets(target).contains(dock)) {
                            window->removeDockWidget(dock);
                            window->tabifyDockWidget(target, dock);
                        }
                    } else if (edge) {
                        window->removeDockWidget(dock);
                        const auto area = dock_area(*edge);
                        if (*edge == Qt::LeftEdge || *edge == Qt::RightEdge) {
                            const auto corner = *edge == Qt::LeftEdge ? Qt::BottomLeftCorner : Qt::BottomRightCorner;
                            window->setCorner(corner, full_span ? area : Qt::BottomDockWidgetArea);
                            place_at_edge(*window, *dock, *edge, full_span);
                        } else {
                            const bool top = *edge == Qt::TopEdge;
                            window->setCorner(top ? Qt::TopLeftCorner : Qt::BottomLeftCorner,
                                              full_span ? area : Qt::LeftDockWidgetArea);
                            window->setCorner(top ? Qt::TopRightCorner : Qt::BottomRightCorner,
                                              full_span ? area : Qt::RightDockWidgetArea);
                            place_at_edge(*window, *dock, *edge, full_span);
                        }
                        const bool horizontal = *edge == Qt::LeftEdge || *edge == Qt::RightEdge;
                        window->resizeDocks({dock}, {
                            horizontal ? preview_size.width() : preview_size.height()},
                            horizontal ? Qt::Horizontal : Qt::Vertical);
                    } else {
                        if (!dock->isFloating()) dock->setFloating(true);
                        dock->move(position - floating_offset);
                    }
                    dock->show();
                    dock->raise();
                });
            } else if (tabs_ && (mouse->position().toPoint() - press_position_).manhattanLength() >=
                       QApplication::startDragDistance()) {
                const int destination = tabs_->tabAt(mouse->position().toPoint());
                const auto title = dock->windowTitle();
                QTimer::singleShot(0, tabs_, [tabs = tabs_, title, destination] {
                    if (destination < 0 || destination >= tabs->count()) return;
                    for (int source = 0; source < tabs->count(); ++source)
                        if (tabs->tabText(source) == title) {
                            if (source != destination) tabs->moveTab(source, destination);
                            break;
                        }
                });
            }
            return !tabs_;
        }
        default:
            break;
        }
        return false;
    }

private:
    static QDockWidget* find_dock(QMainWindow& window, const QString& name) {
        QDockWidget* match = nullptr;
        for (auto* dock : window.findChildren<QDockWidget*>(QString{}, Qt::FindDirectChildrenOnly)) {
            if (dock->windowTitle() != name || dock->isHidden() || dock->isFloating()) continue;
            if (match) return nullptr;
            match = dock;
        }
        return match;
    }

    struct DropTarget {
        QDockWidget* dock{};
        QRect bounds;
        std::optional<Qt::Edge> edge;
        bool full_span{};
    };

    // Returns the target and its tab peers in the order of their tabs.
    static QList<QDockWidget*> tab_group(QMainWindow& window, QDockWidget& target, QDockWidget* excluded) {
        auto peers = window.tabifiedDockWidgets(&target);
        peers.removeAll(excluded);
        peers.prepend(&target);
        QStringList order;
        for (const auto* bar : window.findChildren<QTabBar*>(QString{}, Qt::FindDirectChildrenOnly)) {
            if (!bar->isVisible() || bar->tabText(bar->currentIndex()) != target.windowTitle()) continue;
            for (int i = 0; i < bar->count(); ++i) order.append(bar->tabText(i));
            break;
        }
        if (!order.isEmpty()) {
            std::ranges::stable_sort(peers, {}, [&](const QDockWidget* member) {
                const auto index = order.indexOf(member->windowTitle());
                return index < 0 ? order.size() : index;
            });
        }
        return peers;
    }

    struct PlacedGroup {
        QDockWidget* front{};
        QList<QDockWidget*> peers;
        QList<bool> hidden;
        QRect bounds;
    };

    // Divides groups at a line that no group crosses. Returns one part if there is none.
    static std::vector<std::vector<PlacedGroup>> divide(std::vector<PlacedGroup> groups, Qt::Orientation orientation) {
        const bool horizontal = orientation == Qt::Horizontal;
        std::ranges::stable_sort(groups, {}, [horizontal](const PlacedGroup& group) {
            return horizontal ? group.bounds.left() : group.bounds.top();
        });
        std::vector<std::vector<PlacedGroup>> parts;
        int end{};
        for (auto& group : groups) {
            const int start = horizontal ? group.bounds.left() : group.bounds.top();
            const int finish = horizontal ? group.bounds.right() : group.bounds.bottom();
            if (parts.empty() || start > end) parts.emplace_back();
            end = parts.back().empty() ? finish : std::max(end, finish);
            parts.back().push_back(std::move(group));
        }
        return parts;
    }

    // Recreates the arrangement of groups in slot, using temporary docks for each further slot.
    static void arrange(QMainWindow& window, std::vector<PlacedGroup> groups, QDockWidget& slot,
                        std::vector<std::unique_ptr<QDockWidget>>& slots_in_use,
                        std::vector<std::pair<QDockWidget*, PlacedGroup>>& placements) {
        if (groups.size() == 1) {
            placements.emplace_back(&slot, std::move(groups.front()));
            return;
        }
        auto orientation = Qt::Horizontal;
        auto parts = divide(groups, orientation);
        if (parts.size() == 1) {
            orientation = Qt::Vertical;
            parts = divide(groups, orientation);
        }
        if (parts.size() == 1) {
            parts.clear();
            for (auto& group : groups) parts.push_back({std::move(group)});
        }
        auto* previous = &slot;
        std::vector<QDockWidget*> targets{previous};
        for (std::size_t i = 1; i < parts.size(); ++i) {
            auto* next = slots_in_use.emplace_back(std::make_unique<QDockWidget>(&window)).get();
            window.splitDockWidget(previous, next, orientation);
            next->show();
            targets.push_back(next);
            previous = next;
        }
        for (std::size_t i = 0; i < parts.size(); ++i)
            arrange(window, std::move(parts[i]), *targets[i], slots_in_use, placements);
    }

    // Docks moving where the drop preview showed it: a full-span drop at the window edge, any other
    // drop beside the viewport. Qt only appends to a dock area, which is the viewport side on the
    // left and top and the window side on the right and bottom. The other cases rebuild the visible
    // groups of the area after the new dock.
    static void place_at_edge(QMainWindow& window, QDockWidget& moving, Qt::Edge edge, bool full_span) {
        const auto area = dock_area(edge);
        const auto orientation = edge == Qt::LeftEdge || edge == Qt::RightEdge ? Qt::Horizontal : Qt::Vertical;
        const bool leading = edge == Qt::LeftEdge || edge == Qt::TopEdge;
        std::vector<PlacedGroup> groups;
        if (leading == full_span) {
            for (auto* dock : window.findChildren<QDockWidget*>(QString{}, Qt::FindDirectChildrenOnly)) {
                if (dock == &moving || dock->isHidden() || dock->isFloating() || window.dockWidgetArea(dock) != area ||
                    dock->visibleRegion().isEmpty()) continue;
                PlacedGroup group{dock, tab_group(window, *dock, &moving), {}, dock->geometry()};
                for (const auto* peer : group.peers) group.hidden.append(peer->isHidden());
                groups.push_back(std::move(group));
            }
        }
        if (groups.empty()) {
            window.addDockWidget(area, &moving, orientation);
            return;
        }

        const bool animated = window.isAnimated();
        window.setAnimated(false);
        std::vector<std::unique_ptr<QDockWidget>> slots_in_use;
        std::vector<std::pair<QDockWidget*, PlacedGroup>> placements;
        window.addDockWidget(area, &moving, orientation);
        moving.show();
        auto* body = slots_in_use.emplace_back(std::make_unique<QDockWidget>(&window)).get();
        window.addDockWidget(area, body, orientation);
        body->show();
        arrange(window, std::move(groups), *body, slots_in_use, placements);
        window.layout()->activate();
        QList<QDockWidget*> fronts;
        QList<int> widths;
        QList<int> heights;
        for (const auto& [slot, group] : placements) {
            for (qsizetype i = 0; i < group.peers.size(); ++i) {
                window.removeDockWidget(group.peers[i]);
                window.tabifyDockWidget(slot, group.peers[i]);
                group.peers[i]->setVisible(!group.hidden[i]);
            }
            fronts.append(group.front);
            widths.append(group.bounds.width());
            heights.append(group.bounds.height());
        }
        window.layout()->activate();
        for (const auto& slot : slots_in_use) {
            window.removeDockWidget(slot.get());
            window.layout()->activate();
        }
        window.resizeDocks(fronts, widths, Qt::Horizontal);
        window.resizeDocks(fronts, heights, Qt::Vertical);
        for (auto* front : fronts) front->raise();
        window.setAnimated(animated);
    }

    // Qt only splits after a dock, and splitting a member of a tab group
    // tabifies it. Keep the destination slot with a temporary dock while
    // building the two sides through the public QMainWindow API.
    static void split_group(QMainWindow& window, QDockWidget& target, QDockWidget& moving, Qt::Edge edge) {
        const auto orientation = edge == Qt::LeftEdge || edge == Qt::RightEdge
            ? Qt::Horizontal : Qt::Vertical;
        const bool before = edge == Qt::LeftEdge || edge == Qt::TopEdge;
        const auto peers = tab_group(window, target, &moving);
        QList<bool> hidden;
        for (const auto* peer : peers) hidden.append(peer->isHidden());

        // Commit the split in one layout update. Reparenting temporary slots
        // while Qt animates its tab bars can leave stale animation targets.
        const bool animated = window.isAnimated();
        window.setAnimated(false);
        QDockWidget first(&window);
        QDockWidget second(&window);
        QDockWidget third(&window);
        window.removeDockWidget(&moving);
        window.tabifyDockWidget(&target, &first);
        first.show();

        for (auto* peer : peers) window.removeDockWidget(peer);
        window.splitDockWidget(&first, &second, orientation);
        second.show();
        window.layout()->activate();

        auto* leading_slot = &first;
        auto* trailing_slot = &second;
        if (window.tabifiedDockWidgets(&first).contains(&second)) {
            window.layout()->activate();
            window.removeDockWidget(&second);
            const auto perpendicular = orientation == Qt::Horizontal ? Qt::Vertical : Qt::Horizontal;
            window.splitDockWidget(&first, &second, perpendicular);
            window.splitDockWidget(&second, &third, orientation);
            second.show();
            third.show();
            window.layout()->activate();

            leading_slot = &second;
            trailing_slot = &third;
        }

        auto& group_slot = before ? *trailing_slot : *leading_slot;
        auto& moving_slot = before ? *leading_slot : *trailing_slot;
        for (qsizetype i = 0; i < peers.size(); ++i) {
            window.tabifyDockWidget(&group_slot, peers[i]);
            peers[i]->setVisible(!hidden[i]);
        }
        window.tabifyDockWidget(&moving_slot, &moving);
        window.layout()->activate();
        window.removeDockWidget(&first);
        window.layout()->activate();
        window.removeDockWidget(&second);
        window.layout()->activate();
        if (trailing_slot == &third) window.removeDockWidget(&third);
        moving.show();
        const int extent = orientation == Qt::Horizontal ? target.width() : target.height();
        window.resizeDocks({&target, &moving}, {extent, extent}, orientation);
        target.raise();
        window.setAnimated(animated);
    }

    static Qt::DockWidgetArea dock_area(Qt::Edge edge) {
        switch (edge) {
        case Qt::LeftEdge: return Qt::LeftDockWidgetArea;
        case Qt::RightEdge: return Qt::RightDockWidgetArea;
        case Qt::TopEdge: return Qt::TopDockWidgetArea;
        case Qt::BottomEdge: return Qt::BottomDockWidgetArea;
        }
        return Qt::NoDockWidgetArea;
    }

    static DropTarget panel_target(QDockWidget& target, QPoint position) {
        QRect bounds(target.mapToGlobal(QPoint{}), target.size());
        const std::array distances{
            std::pair{position.x() - bounds.left(), Qt::LeftEdge},
            std::pair{bounds.right() - position.x(), Qt::RightEdge},
            std::pair{position.y() - bounds.top(), Qt::TopEdge},
            std::pair{bounds.bottom() - position.y(), Qt::BottomEdge}
        };
        const auto [distance, edge] = *std::ranges::min_element(distances, {}, &decltype(distances)::value_type::first);
        if (distance > std::min(48, std::min(bounds.width(), bounds.height()) / 4))
            return {&target, bounds, {}};
        switch (edge) {
        case Qt::LeftEdge: bounds.setWidth(bounds.width() / 2); break;
        case Qt::RightEdge: bounds.setLeft(bounds.center().x() + 1); break;
        case Qt::TopEdge: bounds.setHeight(bounds.height() / 2); break;
        case Qt::BottomEdge: bounds.setTop(bounds.center().y() + 1); break;
        }
        return {&target, bounds, edge};
    }

    DropTarget drop_target(QMainWindow& window, QPoint position) const {
        const auto under_pointer = [position](const QWidget& widget) {
            return widget.isVisible() && widget.rect().contains(widget.mapFromGlobal(position));
        };
        const auto accepts = [&](QDockWidget* target) {
            return target && target != dock_ && !target->isFloating() &&
                dock_->isAreaAllowed(window.dockWidgetArea(target));
        };
        const auto* center = window.centralWidget();
        if (center && center->isVisible()) {
            const QRect viewport(center->mapToGlobal(QPoint{}), center->size());
            const QRect frame(window.mapToGlobal(window.contentsRect().topLeft()), window.contentsRect().size());
            QRect dock_bounds = viewport;
            for (auto* panel : window.findChildren<QDockWidget*>(QString{}, Qt::FindDirectChildrenOnly)) {
                if (panel != dock_ && panel->isVisible() && !panel->isFloating() &&
                    !panel->visibleRegion().isEmpty())
                    dock_bounds |= QRect(panel->mapToGlobal(QPoint{}), panel->size());
            }
            const auto* status = window.findChild<QStatusBar*>(QString{}, Qt::FindDirectChildrenOnly);
            const int outer_bottom = status && status->isVisible()
                ? status->mapToGlobal(QPoint{}).y() - 1 : frame.bottom();
            const auto distance = [position](const QRect& bounds, Qt::Edge edge) {
                switch (edge) {
                case Qt::LeftEdge: return position.x() - bounds.left();
                case Qt::RightEdge: return bounds.right() - position.x();
                case Qt::TopEdge: return position.y() - bounds.top();
                case Qt::BottomEdge: return bounds.bottom() - position.y();
                }
                return -1;
            };
            for (const bool full_span : {true, false}) {
                for (const auto edge : {Qt::LeftEdge, Qt::RightEdge, Qt::TopEdge, Qt::BottomEdge}) {
                    if (!dock_->isAreaAllowed(dock_area(edge))) continue;
                    const bool side = edge == Qt::LeftEdge || edge == Qt::RightEdge;
                    QRect zone = full_span ? frame : viewport;
                    if (full_span && !side) zone.setBottom(outer_bottom);
                    const int depth = distance(zone, edge);
                    if (!zone.contains(position) || depth > (full_span ? 5 : 35)) continue;
                    QRect bounds = viewport;
                    if (full_span) {
                        if (side) {
                            if (position.y() < dock_bounds.top() || position.y() > dock_bounds.bottom()) continue;
                            bounds = QRect(frame.left(), dock_bounds.top(), frame.width(), dock_bounds.height());
                        } else {
                            bounds = QRect(frame.left(), dock_bounds.top(), frame.width(), dock_bounds.height());
                        }
                    }
                    const int width = std::max(1, viewport.width() / 3);
                    const int height = std::max(1, viewport.height() / 3);
                    switch (edge) {
                    case Qt::LeftEdge: bounds.setWidth(width); break;
                    case Qt::RightEdge: bounds.setLeft(bounds.right() - width + 1); break;
                    case Qt::TopEdge: bounds.setHeight(height); break;
                    case Qt::BottomEdge: bounds.setTop(bounds.bottom() - height + 1); break;
                    }
                    return {nullptr, bounds, edge, full_span};
                }
            }
        }
        for (auto* bar : window.findChildren<QTabBar*>(QString{}, Qt::FindDirectChildrenOnly)) {
            if (!under_pointer(*bar)) continue;
            if (auto* target = find_dock(window, bar->tabText(bar->currentIndex())); accepts(target))
                return {target, QRect(bar->mapToGlobal(QPoint{}), bar->size()), {}};
            if (bar == tabs_) {
                for (auto* peer : window.tabifiedDockWidgets(dock_))
                    if (!peer->isHidden() && accepts(peer)) return {peer, QRect(bar->mapToGlobal(QPoint{}), bar->size()), {}};
            }
        }
        for (auto* target : window.findChildren<QDockWidget*>(QString{}, Qt::FindDirectChildrenOnly)) {
            if (under_pointer(*target) && accepts(target) && !target->visibleRegion().isEmpty()) return panel_target(*target, position);
        }
        return {};
    }

    void cancel_drag() {
        cancelled_ = true;
        clear_preview();
        if (floating_origin_ && dragging_ && dock_->isFloating())
            dock_->move(*floating_origin_);
    }

    void clear_preview() {
        delete preview_.data();
        delete highlight_.data();
    }

    QWidget& header_;
    QMainWindow& window_;
    QTabBar* tabs_{};
    QPointer<QDockWidget> source_;
    QPointer<QDockWidget> dock_;
    QPointer<QLabel> preview_;
    QPointer<QWidget> highlight_;
    QByteArray original_layout_;
    QPoint press_position_;
    QPoint floating_offset_;
    std::optional<QPoint> floating_origin_;
    bool dragging_{};
    bool cancelled_{};

};

class EditorStyle final : public QProxyStyle {
public:
    using QProxyStyle::QProxyStyle;

    void drawControl(ControlElement element, const QStyleOption* option, QPainter* painter,
                     const QWidget* widget) const override {
        const auto* item = qstyleoption_cast<const QStyleOptionMenuItem*>(option);
        if (element != CE_MenuItem || !item || item->menuItemType != QStyleOptionMenuItem::SubMenu) {
            QProxyStyle::drawControl(element, option, painter, widget);
            return;
        }
        // Keep the native submenu metrics and hit target. Some styles tile the arrow on Retina displays.
        auto label = *item;
        label.menuItemType = QStyleOptionMenuItem::Normal;
        QProxyStyle::drawControl(element, &label, painter, widget);
        const bool rtl = item->direction == Qt::RightToLeft;
        const auto role = item->state & State_Selected ? QPalette::HighlightedText : QPalette::Text;
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->translate(rtl ? item->rect.left() + 14 : item->rect.right() - 14, item->rect.center().y());
        if (rtl) painter->scale(-1, 1);
        painter->setPen(QPen(item->palette.color(role), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter->drawPolyline(QPolygonF{{-2, -4}, {2, 0}, {-2, 4}});
        painter->restore();
    }

    void polish(QWidget* widget) override {
        QProxyStyle::polish(widget);
        if (auto* tabs = qobject_cast<QTabBar*>(widget);
            tabs && qobject_cast<QMainWindow*>(tabs->parentWidget())) {
            if (!tabs->property("dynamoDockDetachInstalled").toBool()) {
                new DockPanelDrag(*tabs, *static_cast<QMainWindow*>(tabs->parentWidget()), tabs, nullptr);
                tabs->setProperty("dynamoDockDetachInstalled", true);
            }
            tabs->setDrawBase(false);
            tabs->setAttribute(Qt::WA_StyledBackground);
        }
    }

    int styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget,
                  QStyleHintReturn* result) const override {
        if (hint == SH_TabBar_Alignment && qobject_cast<const QTabBar*>(widget) &&
            qobject_cast<const QMainWindow*>(widget->parentWidget()))
            return Qt::AlignLeft;
        return QProxyStyle::styleHint(hint, option, widget, result);
    }
};

} // namespace

void install_dock_header_drag(QWidget& header, QMainWindow& window, QDockWidget& dock) {
    new DockPanelDrag(header, window, nullptr, &dock);
}

void apply_editor_style(QApplication& app) {
    const QColor window("#16191f"), base("#1c2027"), raised("#262c36");
    const QColor text("#e1e7ef"), muted("#94a0af"), accent("#386290");
    QPalette palette;
    palette.setColor(QPalette::Window, window);
    palette.setColor(QPalette::Base, base);
    palette.setColor(QPalette::AlternateBase, raised);
    palette.setColor(QPalette::Button, raised);
    palette.setColor(QPalette::WindowText, text);
    palette.setColor(QPalette::Text, text);
    palette.setColor(QPalette::ButtonText, text);
    palette.setColor(QPalette::ToolTipBase, raised);
    palette.setColor(QPalette::ToolTipText, text);
    palette.setColor(QPalette::Highlight, accent);
    palette.setColor(QPalette::HighlightedText, Qt::white);
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        palette.setColor(QPalette::Disabled, role, muted);
    app.setStyle(new EditorStyle(app.style()));
    app.setPalette(palette);
    app.setStyleSheet(QStringLiteral(
        "QMainWindow, QStatusBar { background: palette(window); color: palette(window-text); }"
        "QStatusBar { padding: 4px 8px; }"
        "QScrollBar:vertical { background: #1c2027; width: 10px; margin: 0; }"
        "QScrollBar::handle:vertical { background: #3a4452; min-height: 28px; border-radius: 4px; margin: 2px; }"
        "QScrollBar::handle:vertical:hover { background: #4a5767; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }"
        "QMainWindow > QTabBar { background: palette(base); }"
        "QMainWindow > QTabBar::tab {"
        " background: transparent; color: palette(window-text); border: 1px solid transparent;"
        " padding: 4px 12px; margin-right: 2px; }"
        "QMainWindow > QTabBar::tab:hover { background: palette(alternate-base); }"
        "QMainWindow > QTabBar::tab:selected { background: palette(window);"
        " border: 1px solid palette(highlight); border-bottom: 1px solid palette(window);"
        " border-top-left-radius: 4px; border-top-right-radius: 4px; }"
        "QWidget#dynamoDockTabHeader { background: palette(base); }"
        "QLabel#dynamoDockSingleTab { background: palette(window); color: palette(window-text);"
        " border: 1px solid palette(highlight); border-bottom-color: palette(window);"
        " border-top-left-radius: 4px; border-top-right-radius: 4px; padding: 4px 12px; }"
        "QPushButton#dynamoDockTabActions { background: transparent; border: 1px solid transparent;"
        " padding: 2px 5px; }"
        "QPushButton#dynamoDockTabActions:hover { background: palette(button); }"
        "QPushButton#dynamoDockTabActions:focus { border-color: palette(highlight); }"
        "QDockWidget::title { padding: 5px; background: palette(button); }"
        "QWidget[timelineControls=true] QToolButton { padding: 0px; border: 1px solid transparent;"
        " background: rgba(128, 148, 172, 22); border-radius: 3px; }"
        "QWidget[timelineControls=true] QToolButton::menu-indicator { width: 6px; height: 6px; }"
        "QWidget[timelineControls=true] QToolButton:hover { background: #303b48; border-color: #48596d; }"
        "QWidget[timelineControls=true] QToolButton:pressed, QWidget[timelineControls=true] QToolButton:checked {"
        " background: #2b4560; border-color: #507da5; }"
        "QWidget[timelineControls=true] QToolButton:disabled { background: transparent; color: #7e8996; }"
        "QWidget[timelineControls=true] QToolButton:focus { border-color: #9acbff; }"
        "QToolButton { padding: 4px 6px; }"
        "QWidget[timelineBar=true] > QToolButton { padding: 3px 7px; border: 1px solid transparent; border-radius: 3px;"
        " background: rgba(128, 148, 172, 22); }"
        "QWidget[timelineBar=true] > QToolButton[popupMode=\"1\"], QWidget[timelineBar=true] > QToolButton[popupMode=\"2\"] {"
        " padding-right: 18px; }"
        "QWidget[timelineBar=true] > QToolButton::menu-button { width: 16px; border: none; }"
        "QWidget[timelineBar=true] > QToolButton::menu-indicator { width: 8px; height: 8px;"
        " subcontrol-position: right center; right: 5px; }"
        "QWidget[timelineBar=true] > QToolButton:hover { background: #303b48; border-color: #48596d; }"
        "QWidget[timelineBar=true] > QToolButton:pressed, QWidget[timelineBar=true] > QToolButton:checked {"
        " background: #2b4560; border-color: #507da5; }"
        "QWidget[timelineBar=true] > QToolButton:disabled { background: transparent; color: #7e8996; }"
        "QWidget[timelineBar=true] > QToolButton:focus { border-color: #9acbff; }"
        "QToolButton:hover { background: palette(button); }"
        "QToolButton:focus { border: 1px solid palette(highlight); }"));
}


namespace visual_design {

QIcon editor_icon(const QString& name) {
    // Centralized icon factory: returns a consistent pixmap-based icon for
    // named editor actions. Falls back to a neutral glyph when unknown.
    QPixmap pixmap(16, 16);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor("#e1e7ef"), 1.5));
    if (name == "play") {
        QPolygon triangle; triangle << QPoint(4, 3) << QPoint(4, 13) << QPoint(13, 8);
        painter.setBrush(QColor("#e1e7ef")); painter.drawPolygon(triangle);
    } else if (name == "pause") {
        painter.fillRect(4, 3, 3, 10, QColor("#e1e7ef"));
        painter.fillRect(9, 3, 3, 10, QColor("#e1e7ef"));
    } else if (name == "stop") {
        painter.fillRect(4, 4, 8, 8, QColor("#e1e7ef"));
    } else if (name == "settings") {
        painter.drawEllipse(5, 5, 6, 6);
        painter.drawEllipse(2, 2, 12, 12);
    } else {
        // Default: small square glyph
        painter.fillRect(5, 5, 6, 6, QColor("#94a0af"));
    }
    painter.end();
    return QIcon(pixmap);
}

QString canvas_style_sheet() {
    return QStringLiteral(
        "QWidget.dynamoCanvas { background: #1a1d23; border: 1px solid #343d49; }"
        "QWidget.dynamoCanvas:focus { border-color: #386290; }");
}

QString component_style_sheet() {
    return QStringLiteral(
        "QToolButton.dynamoComponent { background: #262c36; color: #e1e7ef;"
        " border: 1px solid #343d49; border-radius: 4px; padding: 2px 6px; }"
        "QToolButton.dynamoComponent:hover { background: #2e3642; border-color: #465263; }"
        "QToolButton.dynamoComponent:pressed { background: #2b4560; border-color: #386290; }"
        "QLabel.dynamoComponent { color: #e1e7ef; }");
}

} // namespace visual_design

} // namespace foundation
