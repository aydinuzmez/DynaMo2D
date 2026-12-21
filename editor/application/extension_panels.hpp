#pragma once

#include <QByteArray>
#include <QDockWidget>
#include <QMainWindow>
#include <QMenu>
#include <QPointer>
#include <QString>
#include <functional>
#include <vector>

namespace foundation {

struct ExtensionPanelRequest {
    QString id;
    QString title;
    QString action_id;
    QString action_label;
    QString object_name;
    QByteArray layout_key;
};

struct ExtensionPanelHandle {
    QDockWidget* dock{};
    QAction* toggle{};
    QPointer<QWidget> content;
};

/// Opt-in dock contract for future editor panels. Panels opt in after a session is loaded, appear under
/// Views > Extension Panels, and are not included in workspace layout state unless their own key is restored.
class ExtensionPanels {
  public:
    explicit ExtensionPanels(QMainWindow& window, QMenu& views) : window_(window), views_(views) {}
    QMenu* menu() const { return menu_; }


    [[nodiscard]] ExtensionPanelHandle register_panel(const ExtensionPanelRequest& request,
                                                      std::function<std::unique_ptr<QWidget>(QWidget*)> factory) {
        if (!menu_) {
            menu_ = views_.addMenu(QStringLiteral("Extension Panels"));
            menu_->setObjectName(QStringLiteral("dynamo.views.extensions"));
            menu_->setEnabled(true);
        }
        if (!request.id.isEmpty()) {
            for (const auto& existing : panels_)
                if (existing->id == request.id)
                    return {existing->hook.dock, existing->hook.toggle, existing->hook.content};
        }
        auto* dock = new QDockWidget(request.title, &window_);
        dock->setObjectName(request.object_name.isEmpty() ? request.id : request.object_name);
        auto owned_content = factory ? factory(dock) : std::unique_ptr<QWidget>{};
        if (!owned_content) owned_content = std::make_unique<QWidget>();
        content_ = owned_content.get();
        content_->setObjectName(request.id + QStringLiteral(".content"));
        dock->setWidget(content_);
        dock->hide();
        window_.addDockWidget(Qt::BottomDockWidgetArea, dock);
        auto* toggle = new QAction(request.action_label.isEmpty() ? request.title : request.action_label, menu_);
        toggle->setObjectName(QStringLiteral("dynamo.views.extension.") + request.id);
        toggle->setCheckable(true);
        toggle->setData(request.action_id);
        toggle->setToolTip(request.title);
        menu_->addAction(toggle);
        QObject::connect(toggle, &QAction::triggered, dock, [dock](bool checked) {
            dock->setVisible(checked);
            if (checked) dock->raise();
        });
        QObject::connect(dock, &QDockWidget::visibilityChanged, toggle, [dock, toggle](bool visible) {
            toggle->setChecked(visible && !dock->isHidden());
        });
        auto record = std::make_unique<PanelState>();
        record->id = request.id;
        record->hook = {dock, toggle, QPointer<QWidget>(content_)};
        record->content_guard = std::move(owned_content);
        panels_.push_back(std::move(record));
        return {dock, toggle, panels_.back()->hook.content};
    }

    [[nodiscard]] bool unregister_panel(const QString& id) {
        const auto found = std::ranges::find(panels_, id, &PanelState::id);
        if (found == panels_.end()) return false;
        auto* dock = (*found)->hook.dock;
        if (auto* toggle = (*found)->hook.toggle) {
            menu_->removeAction(toggle);
            toggle->deleteLater();
        }
        window_.removeDockWidget(dock);
        dock->hide();
        dock->deleteLater();
        panels_.erase(found);
        return true;
    }

    [[nodiscard]] int count() const { return static_cast<int>(panels_.size()); }
    [[nodiscard]] QStringList identifiers() const {
        QStringList values;
        for (const auto& panel : panels_) values.append(panel->id);
        return values;
    }
    void hide_all() {
        for (const auto& panel : panels_) if (panel->hook.dock) panel->hook.dock->hide();
    }

    bool exercise_contract() {
        const auto extension = register_panel(ExtensionPanelRequest{QStringLiteral("future.sample"),
            QStringLiteral("Sample Extension"), QStringLiteral("future.sample"), QStringLiteral("Sample Extension"), {}, {}},
            [](QWidget* parent) {
            auto* content = new QWidget(parent);
            content->setAccessibleName(QStringLiteral("Sample panel content"));
            return std::unique_ptr<QWidget>(content);
        });
        if (!extension.dock || !extension.toggle || !extension.content || count() != 1)
            return false;
        ExtensionPanelRequest duplicate_request{};
        duplicate_request.id = QStringLiteral("future.sample");
        const auto duplicate = register_panel(duplicate_request, {});
        if (duplicate.dock != extension.dock || count() != 1) return false;
        if (extension.dock->parent() != &window_ || window_.dockWidgetArea(extension.dock) != Qt::BottomDockWidgetArea ||
            !extension.dock->isHidden() || extension.dock->windowTitle() != QStringLiteral("Sample Extension"))
            return false;
        extension.toggle->trigger();
        if (!extension.toggle->isChecked() || extension.dock->isHidden()) return false;
        extension.toggle->trigger();
        if (extension.toggle->isChecked() || !extension.dock->isHidden()) return false;
        const auto list = views_.findChild<QMenu*>("dynamo.views.extensions");
        if (!list || !list->isEnabled() || list->actions().size() != 1) return false;
        const auto id = identifiers();
        if (!unregister_panel(QStringLiteral("future.sample")) || count() != 0 || identifiers() == id) return false;
        return true;
    }

  private:
    struct PanelState {
        QString id;
        ExtensionPanelHandle hook;
        std::unique_ptr<QWidget> content_guard;
    };
    QMainWindow& window_;
    QMenu& views_;
    QMenu* menu_{};
    QWidget* content_{};
    std::vector<std::unique_ptr<PanelState>> panels_;
};

} // namespace foundation
