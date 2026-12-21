#pragma once

#include "editor_style.hpp"

#include <QDockWidget>
#include <QEvent>
#include <QResizeEvent>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QPainter>
#include <QTimer>
#include <QPushButton>
#include <algorithm>

namespace foundation {

class DockTabHeader final : public QWidget {
public:
    DockTabHeader(QMainWindow& window, QDockWidget& dock)
        : QWidget(&dock), window_(window), dock_(dock) {
        setObjectName("dynamoDockTabHeader");
        setAttribute(Qt::WA_StyledBackground);
        auto* tab = tab_ = new QLabel(dock.windowTitle(), this);
        tab->setObjectName("dynamoDockSingleTab");
        auto* button = button_ = new QPushButton(this);
        button->setObjectName("dynamoDockTabActions");
        QPixmap dots(16, 16);
        dots.fill(Qt::transparent);
        QPainter painter(&dots);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(palette().buttonText());
        for (const int y : {4, 8, 12}) painter.drawEllipse(QPointF(8, y), 1.2, 1.2);
        painter.end();
        button->setIcon(QIcon(dots));
        button->setFlat(true);
        button->setFixedWidth(28);
        button->setAccessibleName(dock.windowTitle() + QStringLiteral(" dock actions"));
        button->setToolTip(button->accessibleName());
        button->setFocusPolicy(Qt::StrongFocus);
        button->setProperty("dynamo.localInput", true);
        auto* menu = new QMenu(button);
        auto* floating = menu->addAction("Float");
        connect(menu, &QMenu::aboutToShow, this, [this, floating] {
            floating->setText(dock_.isFloating() ? "Dock" : "Float");
        });
        connect(floating, &QAction::triggered, this, [this] { dock_.setFloating(!dock_.isFloating()); });
        menu->addAction("Close", &dock_, &QDockWidget::close);
        connect(button, &QPushButton::clicked, menu, [button, menu] {
            menu->popup(button->mapToGlobal(QPoint(0, button->height())));
        });
        // Route drags from the label and empty space through the shared header.
        tab->setAttribute(Qt::WA_TransparentForMouseEvents);
        install_dock_header_drag(*this, window, dock);

        sync_.setSingleShot(true);
        connect(&sync_, &QTimer::timeout, this, [this] { sync_group(); });
        window_.installEventFilter(this);
        dock_.installEventFilter(this);
        connect(&dock_, &QDockWidget::topLevelChanged, this, [this] { sync_group(); });
        connect(&dock_, &QDockWidget::visibilityChanged, this, [this] { sync_.start(0); });
        connect(&dock_, &QDockWidget::dockLocationChanged, this, [this] { sync_.start(0); });
        sync_.start(0);
    }

    QSize sizeHint() const override {
        return grouped_ ? QSize(0, 0) :
            QSize(tab_->sizeHint().width() + button_->width() + 4,
                  std::max(tab_->sizeHint().height(), button_->sizeHint().height()));
    }
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        const int action_x = std::max(0, width() - button_->width() - 4);
        tab_->setGeometry(0, 0, std::min(action_x, tab_->sizeHint().width()), height());
        button_->setGeometry(action_x, 0, button_->width(), height());
    }

    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::LayoutRequest || event->type() == QEvent::Show ||
            event->type() == QEvent::Hide || event->type() == QEvent::Move)
            sync_.start(0);
        return QWidget::eventFilter(watched, event);
    }

private:
    void sync_group() {
        const auto peers = window_.tabifiedDockWidgets(&dock_);
        const bool grouped = !dock_.isFloating() && std::ranges::any_of(peers,
            [](const QDockWidget* peer) { return !peer->isHidden(); });
        if (grouped_ == grouped) return;
        grouped_ = grouped;
        setMaximumHeight(grouped ? 0 : QWIDGETSIZE_MAX);
        updateGeometry();
    }

    QMainWindow& window_;
    QDockWidget& dock_;
    QLabel* tab_{};
    QPushButton* button_{};
    QTimer sync_;
    bool grouped_{};
};

} // namespace foundation
