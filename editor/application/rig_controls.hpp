#pragma once

#include "dock_tab_header.hpp"
#include "../viewport/viewport.hpp"
#include "../transform_components.hpp"
#include "character_sections.hpp"
#include "inspector_properties.hpp"
#include "mesh_editor.hpp"
#include "ordered_list.hpp"
#include "pick_bar.hpp"
#include "point_editor.hpp"
#include "property_rows.hpp"
#include "response_editor.hpp"
#include "animation_panel.hpp"
#include "menu_organizer.hpp"
#include "hierarchy_menus.hpp"
#include "tree_key_state.hpp"
#include "row_notes.hpp"
#include "slot_section.hpp"
#include <QActionGroup>
#include <QStyledItemDelegate>
#include <QColorDialog>
#include <QStackedWidget>
#include <numbers>
#include <QDockWidget>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QDrag>
#include <QDropEvent>
#include <QMimeData>
#include <QUrl>
#include <QPainter>
#include <QTreeWidgetItemIterator>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QKeyEvent>
#include <QKeyEvent>
#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QSaveFile>
#include <QTimer>
#include <QTemporaryDir>
#include <QWindow>
#include <ranges>
#include <type_traits>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QScrollArea>
#include <QToolButton>
#include <QSlider>
#include <QScopedValueRollback>
#include <QInputDialog>
#include <QFileDialog>
#ifdef FOUNDATION_VIEWPORT_FORMAT
#include "foundation/project_format.hpp"
#endif
#include <QHeaderView>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include "renderer/png.hpp"
#include <QPointer>
#include "transform_values.hpp"
#include "hierarchy_icons.hpp"
#include <QListWidget>
#include <QDialog>
#include <QDialogButtonBox>
#include <QSpinBox>
#include <QPushButton>
#include <QScrollBar>
#include <QMainWindow>
#include <QStatusBar>
#include <QMenuBar>
#include <QMessageBox>
#include <QAbstractButton>
#include <QApplication>
#include <QSignalBlocker>
#include <QTreeWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace foundation {

/// Thin native inspector for the authoritative project commands.
class RigControls {
  public:
    /// Asks where to save a project that has no file yet. Returns whether it was saved.
    std::function<bool()> save_first;
    RigControls(const RigControls&) = delete;
    RigControls& operator=(const RigControls&) = delete;
    /// The window closes after this object. Its list still hides, scrolls and paints then, and must not call back.
    ~RigControls() {
        if (!listening_tree_) return;
        point_delay_->stop();
        QObject::disconnect(scroll_follow_);
        auto* tree = static_cast<HierarchyTree*>(tree_);
        tree->hovered = [](const QTreeWidgetItem*) {};
        tree->painted = [] {};
    }
    RigControls(QMainWindow& window, Viewport& viewport, input::ActionRegistry& actions,
                std::function<bool()> animating,
                std::function<bool(ObjectId, AnimationChannel)> keyed_here)
        : window_(window), viewport_(viewport), actions_(actions), animating_(std::move(animating)), keyed_here_(std::move(keyed_here)) {
        viewport_.on_images_dropped([this](const QStringList& files, Vector2 place) {
            drop_images(files, place);
        });
        auto* menu = window.menuBar()->addMenu(QStringLiteral("&Rig"));
        menu->setObjectName(QStringLiteral("dynamo.rig-menu"));
        auto* dock = new QDockWidget(QStringLiteral("Hierarchy"), &window);
        dock->setObjectName("hierarchy");
        dock->setTitleBarWidget(new DockTabHeader(window, *dock));
        auto* panel = new QWidget(dock);
        auto* layout = new QVBoxLayout(panel);
        layout->setContentsMargins(6, 5, 6, 5);
        layout->setSpacing(4);
        search_ = new QLineEdit(panel);
        search_->setPlaceholderText("Search hierarchy");
        search_->setAccessibleName("Search hierarchy");
        search_->setObjectName("dynamo.hierarchy.search");
        auto* add_button = new QToolButton(panel);
        add_button->setObjectName("dynamo.hierarchy.add");
        add_button->setText("+ Add");
        add_button->setAccessibleName("Add to the project");
        add_button->setToolTip("Add bones, artwork, constraints, characters or motion");
        add_button->setFocusPolicy(Qt::StrongFocus);
        add_button->setProperty("dynamo.menuTrigger", true);
        add_button->setPopupMode(QToolButton::InstantPopup);
        add_button->setMinimumHeight(24);
        add_button->setStyleSheet(
            "QToolButton { background: #262c36; border: 1px solid #343d49; border-radius: 4px; padding: 2px 20px 2px 8px; }"
            "QToolButton:hover { background: #2e3642; }"
            "QToolButton:pressed { background: #304a60; }"
            "QToolButton:focus { border-color: #9acbff; }"
            "QToolButton::menu-indicator { width: 8px; height: 8px; subcontrol-position: right center; right: 6px; }");
        auto* add_menu = new QMenu(add_button);
        add_menu->setObjectName("dynamo.hierarchy.add-menu");
        add_menu->setAccessibleName("Add");
        add_button->setMenu(add_menu);
        QObject::connect(add_menu, &QMenu::aboutToShow, &connection_context_,
                         [this, add_menu] {
                             const bool shared = !animating_() && !master_setup();
                             ui::populate_add_menu(*add_menu, actions_,
                                 shared ? QStringLiteral("Choose Show Rig Assets first") : QString{});
                         });
        auto* search_row = new QHBoxLayout;
        search_row->addWidget(search_, 1);
        search_row->addWidget(add_button);
        layout->addLayout(search_row);
        // The type filter lies inside the search field, so the panel needs one line above the rows.
        filter_button_ = new QToolButton(search_);
        filter_button_->setObjectName("dynamo.hierarchy.filter");
        filter_button_->setFocusPolicy(Qt::StrongFocus);
        filter_button_->setProperty("dynamo.menuTrigger", true);
        filter_button_->setPopupMode(QToolButton::InstantPopup);
        filter_button_->setIconSize({16, 16});
        filter_button_->setCursor(Qt::ArrowCursor);
        filter_button_->setStyleSheet("QToolButton { background: transparent; border: 1px solid transparent; border-radius: 3px; padding: 0 10px 0 2px; }"
                                      "QToolButton:hover { background: #2e3642; }"
                                      "QToolButton:focus { border-color: #9acbff; }"
                                      "QToolButton[filtering=\"true\"] { background: #2b4560; }"
                                      "QToolButton::menu-indicator { width: 7px; height: 7px; subcontrol-position: right center; right: 2px; }");
        auto* in_search = new QHBoxLayout(search_);
        in_search->setContentsMargins(0, 2, 2, 2);
        in_search->addStretch(1);
        in_search->addWidget(filter_button_);
        search_->setTextMargins(0, 0, 32, 0);
        auto search_colors = search_->palette();
        search_colors.setColor(QPalette::PlaceholderText, QColor(0x94, 0xa0, 0xaf));
        search_->setPalette(search_colors);
        search_->installEventFilter(new EscapeClears(*search_));
        kind_filter_ = new KindFilter(filter_button_);
        kind_filter_->setObjectName("dynamo.hierarchy.filter-menu");
        kind_filter_->setAccessibleName("Hierarchy object type");
        kind_filter_->add("All types", ui::hierarchy_filter_icon());
        constexpr std::pair<const char*, std::size_t> types[]{{"Object", 0U}, {"Skeleton", 1U}, {"Bone", 2U}, {"Slot", 3U},
            {"Region", 4U}, {"Skin", 5U}, {"Constraint", 6U}, {"Character", 7U}, {"Animation", 8U}, {"Mesh", 9U},
            {"Mesh attachment", 10U}, {"FFD vertex", 11U}, {"Warp", 12U}, {"Warp point", 13U}, {"Rig control", 14U},
            {"Driven parameter", 15U}, {"Stack strength", 16U}, {"Attachments", 4U}};
        for (const auto& [text, kind] : types) kind_filter_->add(QString::fromLatin1(text), ui::hierarchy_icon(kind));
        kind_filter_->addSeparator();
        for (const bool expand : {true, false}) {
            auto* action = kind_filter_->addAction(expand ? QStringLiteral("Expand All") : QStringLiteral("Collapse All"));
            action->setObjectName(expand ? "dynamo.hierarchy.expand" : "dynamo.hierarchy.collapse");
            action->setToolTip(expand ? "Expand all, except slots with one image" : "Collapse all");
            QObject::connect(action, &QAction::triggered, &connection_context_, [this, expand] {
                if (expand) {
                    tree_->expandAll();
                    fold_single_images();
                } else tree_->collapseAll();
            });
        }
        filter_button_->setMenu(kind_filter_);
        const auto show_filter = [this] {
            const bool active = kind_filter_->currentIndex() != 0;
            const auto text = active ? QStringLiteral("Showing only: %1").arg(kind_filter_->currentText())
                                     : QStringLiteral("Filter by type, expand or collapse");
            filter_button_->setIcon(kind_filter_->currentIcon());
            filter_button_->setToolTip(text);
            filter_button_->setAccessibleName(text);
            filter_button_->setProperty("filtering", active);
            filter_button_->style()->unpolish(filter_button_);
            filter_button_->style()->polish(filter_button_);
        };
        show_filter();
        kind_filter_->changed = [this, show_filter] {
            show_filter();
            filter();
        };
        // This line shows only while something is away.
        away_notice_ = new QWidget(panel);
        auto* away_row = new QHBoxLayout(away_notice_);
        away_row->setContentsMargins(4, 0, 0, 0);
        away_text_ = new QLabel(away_notice_);
        away_text_->setObjectName("dynamo.hierarchy.away");
        away_text_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        away_text_->setStyleSheet("color: #94a0af;");
        auto* bring_back = new QToolButton(away_notice_);
        bring_back->setObjectName("dynamo.hierarchy.bring_back");
        bring_back->setText(QStringLiteral("×"));
        bring_back->setAccessibleName("Bring All Back");
        bring_back->setToolTip("Bring All Back");
        bring_back->setFocusPolicy(Qt::StrongFocus);
        bring_back->setFixedSize(24, 22);
        bring_back->setStyleSheet("QToolButton { background: transparent; border: 1px solid transparent; border-radius: 3px; }"
                                  "QToolButton:hover { background: #2e3642; }"
                                  "QToolButton:focus { border-color: #9acbff; }");
        away_row->addWidget(away_text_, 1);
        away_row->addWidget(bring_back);
        layout->addWidget(away_notice_);
        away_notice_->hide();
        QObject::connect(bring_back, &QToolButton::clicked, &connection_context_, [this] { set_put_away({}); });
        // This line shows only while a search or filter keeps the selection out of the list.
        selection_notice_ = new QWidget(panel);
        auto* selection_row = new QHBoxLayout(selection_notice_);
        selection_row->setContentsMargins(4, 0, 0, 0);
        selection_visibility_ = new QLabel(selection_notice_);
        selection_visibility_->setObjectName("dynamo.hierarchy.selection_visibility");
        selection_visibility_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        reveal_selection_ = new QPushButton("Reveal", selection_notice_);
        reveal_selection_->setAccessibleName("Reveal Selection");
        reveal_selection_->setObjectName("dynamo.hierarchy.reveal_selection");
        reveal_selection_->setProperty("dynamo.localInput", true);
        reveal_selection_->setToolTip("Clear search and filter, and show the selected objects");
        selection_row->addWidget(selection_visibility_, 1);
        selection_row->addWidget(reveal_selection_);
        layout->addWidget(selection_notice_);
        selection_notice_->hide();
        QObject::connect(reveal_selection_, &QPushButton::clicked, &connection_context_, [this] {
            reveal_selection();
        });

        auto* authoring_tree = new HierarchyTree(panel);
        authoring_tree->setMinimumHeight(authoring_tree->fontMetrics().height() * 3);
        authoring_tree->begin = [this](ObjectId object) { return begin_tree_move(object); };
        auto* drag_scope = new QLabel(window_.statusBar());
        drag_scope->setObjectName("dynamo.tree-drop-scope");
        window_.statusBar()->addPermanentWidget(drag_scope);
        drag_scope->hide();
        authoring_tree->accepts = [this, drag_scope](ObjectId target, DropPosition position) {
            const auto destination = hierarchy_drop(target, position);
            const auto accepted = destination.has_value();
            const auto target_scope = rig_edit_scope(target);
            const auto row = viewport_.document().object(target);
            const auto description = target_scope.isEmpty() && row ? QString::fromStdString(row->name) : target_scope;
            drag_scope->setText((accepted ? QStringLiteral("Drop target: ") : QStringLiteral("Unavailable drop target: ")) +
                                description);
            drag_scope->show();
            return accepted;
        };
        authoring_tree->commit = [this](ObjectId target, DropPosition position) {
            const auto destination = hierarchy_drop(target, position);
            return destination && commit_tree_move(destination->first, destination->second);
        };
        authoring_tree->whole_row = [this](ObjectId target) { return attaches_images(target); };
        authoring_tree->scope = [this] {
            return tree_move_ ? rig_edit_scopes(tree_move_->objects).join(QLatin1Char('\n')) : QString{};
        };
        authoring_tree->end = [this, drag_scope] {
            drag_scope->hide();
            tree_move_.reset();
        };
        authoring_tree->leave = [drag_scope] { drag_scope->hide(); };
        tree_ = authoring_tree;
        listening_tree_ = tree_;
        tree_->setAccessibleName("Project hierarchy");
        tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
        tree_->setHeaderLabels({QStringLiteral("Name"), QStringLiteral("Kind"), QString{}});
        tree_->header()->setStretchLastSection(false);
        tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        tree_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        // Icons and tooltips name the type. The hidden text still serves search and the type filter.
        tree_->setColumnHidden(1, true);
        tree_->header()->setMinimumSectionSize(20);
        tree_->header()->setSectionResizeMode(eye_column, QHeaderView::Fixed);
        tree_->header()->resizeSection(eye_column, 24);
        tree_->header()->moveSection(eye_column, 0);
        tree_->headerItem()->setData(eye_column, Qt::AccessibleTextRole, "Visibility");
        tree_->setHeaderHidden(true);
        tree_->setIconSize({16, 16});
        tree_->setItemDelegate(new QuietRows(*authoring_tree, animating_));
        authoring_tree->toggle_visibility = [this](ObjectId object) { toggle_row_visibility(object); };
        authoring_tree->bring_back = [this](ObjectId object) {
            auto roots = viewport_.put_away_roots();
            roots.erase(object);
            set_put_away(std::move(roots));
        };
        authoring_tree->image_file = [this](AssetId image) {
            if (viewport_.can_load_artwork(image)) return image_path(image);
            say(QStringLiteral("This image cannot be read. Relink it in Browse Project Assets."));
            return QString{};
        };
        authoring_tree->accepts_images = [this](ObjectId target, qsizetype count) {
            const auto record = viewport_.document().object(target);
            return master_setup() && record && (std::holds_alternative<BoneDefinition>(record->rig) ||
                (count == 1 && std::holds_alternative<SlotDefinition>(record->rig)));
        };
        authoring_tree->drop_images = [this](ObjectId target, const QStringList& files) { drop_on_row(target, files); };
        authoring_tree->use_image = [this](AssetId image) { use_image(image); };
        image_loader_ = new QTimer(tree_);
        QObject::connect(image_loader_, &QTimer::timeout, tree_, [this] { load_next_picture(); });
        // A slot that the user opens or closes stays that way.
        QObject::connect(tree_, &QTreeWidget::itemCollapsed, tree_, [this](QTreeWidgetItem* item) {
            if (item_id(*item) == opened_slot_) opened_slot_ = {};
        });
        QObject::connect(tree_, &QTreeWidget::itemExpanded, tree_, [this](QTreeWidgetItem* item) {
            if (item_id(*item) == opened_slot_) opened_slot_ = {};
            if (item != images_folder()) return;
            // Opening the folder reads the files again, because they can change outside the editor.
            for (int i = 0; i < item->childCount(); ++i) item->child(i)->setData(0, Qt::UserRole + 5, false);
            pictures_pending_ = true;
        });
        // Search and Expand All open the folder without a signal, but every open folder is painted.
        authoring_tree->painted = [this] {
            place_row_name();
            const auto* folder = images_folder();
            if (pictures_pending_ && folder && folder->isExpanded() && !image_loader_->isActive()) image_loader_->start(0);
        };
        authoring_tree->hovered = [this](const QTreeWidgetItem* item) { point_at_row(item); };
        point_delay_ = new QTimer(tree_);
        point_delay_->setSingleShot(true);
        point_delay_->setInterval(120);
        QObject::connect(point_delay_, &QTimer::timeout, tree_, [this] { viewport_.point_at(parts_of(pointed_row_)); });
        // The rows move under a pointer that stays.
        scroll_follow_ = QObject::connect(tree_->verticalScrollBar(), &QScrollBar::valueChanged, tree_, [this] { point_at_row(nullptr); });
        tree_->setIndentation(12);
        tree_->setTextElideMode(Qt::ElideRight);
        const auto reserve_name_column = [tree = tree_] {
            constexpr int name_minimum = 120;
            const auto* header = tree->header();
            const auto eye = header->sectionSize(eye_column);
            const auto frame_and_scrollbar = tree->verticalScrollBar()->sizeHint().width() + 2 * tree->frameWidth();
            tree->setMinimumWidth(name_minimum + eye + frame_and_scrollbar);
        };
        QObject::connect(tree_->header(), &QHeaderView::sectionResized, tree_,
                         [reserve_name_column](int column, int, int) {
            if (column != 0) reserve_name_column();
        }, Qt::QueuedConnection);
        reserve_name_column();
        auto* controls_dock = new QDockWidget("Rig Controls", &window);
        controls_dock->setObjectName("rigControls");
        controls_dock->setTitleBarWidget(new DockTabHeader(window, *controls_dock));
        auto* controls_panel = new QWidget(controls_dock);
        auto* controls_layout = new QVBoxLayout(controls_panel);
        // Two columns keep the tab as narrow as Inspector, which shares its dock area.
        auto* control_buttons = new QGridLayout;
        control_buttons->setColumnStretch(2, 1);
        int position = 0;
        for (const auto* id : {"rig.controls.add", "rig.controls.edit", "rig.controls.reset",
                               "rig.controls.animate", "rig.controls.key"}) {
            auto* button = new QToolButton(controls_panel);
            button->setObjectName(QString::fromLatin1(id));
            button->setToolButtonStyle(Qt::ToolButtonTextOnly);
            control_buttons->addWidget(button, position / 2, position % 2);
            ++position;
        }
        controls_layout->addLayout(control_buttons);
        controls_list_ = new QListWidget(controls_panel);
        controls_list_->setObjectName("rig.controls.list");
        controls_list_->setAccessibleName("Rig control selection");
        controls_list_->setSelectionMode(QAbstractItemView::ExtendedSelection);
        controls_layout->addWidget(controls_list_);
        controls_dock->setWidget(controls_panel);
        window.addDockWidget(Qt::RightDockWidgetArea, controls_dock);
        controls_dock->hide();
        QObject::connect(controls_list_, &QListWidget::itemSelectionChanged, &connection_context_, [this] {
            std::vector<ObjectId> ids;
            const auto read = [](const QListWidgetItem& item) {
                return ObjectId{item.data(Qt::UserRole).toULongLong(), item.data(Qt::UserRole + 1).toULongLong()};
            };
            const auto* current = controls_list_->currentItem();
            if (current && current->isSelected()) ids.push_back(read(*current));
            for (const auto* item : controls_list_->selectedItems())
                if (item != current) ids.push_back(read(*item));
            viewport_.select_objects(std::move(ids));
        });
        auto* inspector_dock = new QDockWidget(QStringLiteral("Inspector"), &window);
        inspector_dock->setObjectName("inspector");
        inspector_dock->setTitleBarWidget(new DockTabHeader(window, *inspector_dock));
        auto* scroll = new QScrollArea(inspector_dock);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        auto* properties = new QWidget(scroll);
        auto* property_layout = new QVBoxLayout(properties);
        name_ = new QLineEdit(properties);
        name_->setAccessibleName("Selected object name");
        name_->setPlaceholderText("Object name");
        inspector_context_ = new QLabel(properties);
        auto context_font = inspector_context_->font();
        context_font.setBold(true);
        inspector_context_->setFont(context_font);
        property_layout->addWidget(inspector_context_);
        inspector_edit_scope_ = new QLabel(properties);
        inspector_edit_scope_->setWordWrap(true);
        inspector_edit_scope_->hide();
        property_layout->addWidget(inspector_edit_scope_);
        property_layout->addWidget(name_);
        slot_section_ = new inspector::SlotSection({
            [this](ObjectId slot) { viewport_.select_object(slot); },
            [this](ObjectId slot, const QString& key) { edit_slot(slot, "slot.key", key); },
            [this](ObjectId slot, int order) { edit_slot(slot, "slot.order", order); },
            [this](AssetId image, QSize extent) { return viewport_.artwork_thumbnail(image, extent); }}, properties);
        property_layout->addWidget(slot_section_);
        auto* transform = new QGroupBox("Transform", properties);
        auto* category = new QGroupBox("Properties", properties);
        category->setObjectName("dynamo.inspector.context-properties");
        transform_group_ = transform;
        property_group_ = category;
        transform_fields_ = new QFormLayout(transform);
        property_fields_ = new QFormLayout(category);
        property_layout->addWidget(transform);
        build_property_rows(*properties, *property_layout);
        property_layout->addWidget(category);
        auto* fields = property_fields_;
        const std::array labels{"Local X", "Local Y", "Bone Length", "Constraint Mix", "Slot Draw Order",
                                "Rotation (deg)", "Scale X", "Scale Y", "Shear X"};
        for (std::size_t i = 0; i < numeric_.size(); ++i) {
            auto* field = new PropertySpinBox(properties);
            field->setAccessibleName(QString::fromLatin1(labels[i]));
            field->setDecimals(i == 4 ? 0 : 6);
            field->setKeyboardTracking(false);
            if (i == 4) field->setRange(-1000000, 1000000);
            else if (i == 5) field->setRange(-36000, 36000); // edit_number turns it into -180 to 180.
            else if (i == 6) field->setRange(0.000001, 1e6);
            else if (i >= 7) field->setRange(-1e6, 1e6);
            else field->setRange(i < 2 ? -1e12 : 0, i == 3 ? 1 : 1e12);
            // The wide range must not widen the panel.
            field->setMinimumWidth(56);
            if (transform_field(i)) {
                auto* label = new TransformScrubLabel(QString::fromLatin1(labels[i]), properties);
                scrub_labels_[i] = label;
                label->setObjectName(QStringLiteral("dynamo.transform-scrub.%1").arg(i));
                label->setToolTip("Drag to preview. Release to apply or press Escape to cancel.");
                label->start = [this, i] { return begin_numeric_scrub(i); };
                label->move = [this](double dx) { preview_numeric_scrub(dx); };
                label->finish = [this](bool commit) { finish_numeric_scrub(commit); };
                transform_fields_->addRow(label, field);
            } else {
                fields->addRow(QString::fromLatin1(labels[i]), field);
            }
            numeric_[i] = field;
            QObject::connect(field, &QDoubleSpinBox::editingFinished, &connection_context_, [this, i] {
                edit_number(i);
            });
        }
        key_edited_ = new QPushButton("Key Edited", properties);
        key_edited_->setVisible(false);
        fields->addRow(key_edited_);
        QObject::connect(key_edited_, &QPushButton::clicked, &connection_context_, [this] {
            static_cast<void>(actions_.invoke("animation.key_edited"));
        });
        property_selector_ = new QComboBox(properties);
        property_selector_->setAccessibleName("Inspector property");
        fields->addRow("Property", property_selector_);
        property_input_ = new QStackedWidget(properties);
        property_number_ = new PropertySpinBox(property_input_);
        property_number_->setKeyboardTracking(false);
        property_number_->setDecimals(6);
        property_text_ = new QLineEdit(property_input_);
        property_choice_ = new QComboBox(property_input_);
        property_color_ = new QPushButton(property_input_);
        for (auto* widget : std::array<QWidget*, 4>{property_number_, property_text_, property_choice_, property_color_})
            property_input_->addWidget(widget);
        auto* value_label = new TransformScrubLabel("Value", properties);
        property_value_label_ = value_label;
        value_label->setObjectName("dynamo.inspector.property-scrub");
        value_label->start = [this] { return begin_property_scrub(); };
        value_label->move = [this](double dx) { preview_property_scrub(dx); };
        value_label->finish = [this](bool commit) { finish_property_scrub(commit); };
        fields->addRow(value_label, property_input_);
        property_reset_ = new QPushButton("Reset Property", properties);
        fields->addRow(property_reset_);
        QObject::connect(property_selector_, &QComboBox::currentIndexChanged, &connection_context_,
                         [this](int) {
                             if (property_scrub_) finish_property_scrub(false);
                             else display_property();
                         });
        QObject::connect(property_number_, &QDoubleSpinBox::editingFinished, &connection_context_, [this] {
            if (!property_number_->modified() && property_number_->value() == initial_property_number_) return;
            if (std::holds_alternative<int>(current_value_)) edit_property(static_cast<int>(property_number_->value()));
            else edit_property(property_number_->value());
        });
        QObject::connect(property_text_, &QLineEdit::editingFinished, &connection_context_, [this] {
            if (property_text_->isModified()) edit_property(property_text_->text());
        });
        QObject::connect(property_choice_, &QComboBox::activated, &connection_context_, [this](int row) {
            const auto item = property_choice_->itemData(row);
            if (std::holds_alternative<AssetId>(current_value_)) {
                if (row >= 0 && static_cast<std::size_t>(row) < property_assets_.size())
                    edit_property(property_assets_[static_cast<std::size_t>(row)]);
            } else if (std::holds_alternative<bool>(current_value_)) edit_property(item.toBool());
            else edit_property(item.toInt());
        });
        QObject::connect(property_color_, &QPushButton::clicked, &connection_context_, [this] {
            const auto* current = std::get_if<QColor>(&current_value_);
            if (const auto* field = active_property(); field && current) pick_color(*field, *current);
        });
        QObject::connect(property_reset_, &QPushButton::clicked, &connection_context_, [this] {
            if (const auto* field = active_property(); field && viewport_.authoring_pose())
                edit_property(current_value_, true);
            else if (field && field->default_value)
                if (auto value = field->default_value()) edit_property(*value);
        });
        inspector_ = new QLabel(properties);
        inspector_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        inspector_->setMargin(4);
        property_layout->addWidget(inspector_, 1);
        scroll->setWidget(properties);
        inspector_dock->setWidget(scroll);
        QObject::connect(name_, &QLineEdit::editingFinished, &connection_context_, [this] {
            auto& project = viewport_.document();
            const auto record = project.object(inspected_);
            const auto name = name_->text().trimmed().toStdString();
            if (refreshing_ || !record || name == record->name || animating_() || viewport_.selected_objects().size() != 1 ||
                viewport_.selected_object() != inspected_ ||
                project.id() != document_ || project.revision() != inspected_revision_)
                return;
            const auto edited = project.execute(RenameObject{inspected_, name}, {document_, inspected_revision_});
            if (!edited) {
                window_.statusBar()->showMessage(QString::fromStdString(edited.error().detail), 4000);
                name_->setText(QString::fromStdString(record->name));
            }
            viewport_.redraw();
        });
        QObject::connect(search_, &QLineEdit::textChanged, &connection_context_, [this] { filter(); });
        window.addDockWidget(Qt::RightDockWidgetArea, inspector_dock);
        inspector_dock->hide();
        inspector_->setWordWrap(true);
        layout->addWidget(tree_);

        dock->setWidget(panel);
        window.addDockWidget(Qt::LeftDockWidgetArea, dock);
        dock->hide();
        QObject::connect(tree_, &QTreeWidget::itemSelectionChanged, &connection_context_, [this] {
            std::vector<ObjectId> ids;
            const auto* primary = tree_->currentItem();
            if (primary && primary->isSelected() && !primary->isHidden())
                ids.push_back(item_id(*primary));
            for (const auto* item : tree_->selectedItems())
                if (item != primary && !item->isHidden())
                    ids.push_back(item_id(*item));
            viewport_.select_objects(std::move(ids));
        });
        QObject::connect(tree_, &QTreeWidget::itemDoubleClicked, &connection_context_, [this](QTreeWidgetItem* item, int) {
            const auto id = item_id(*item);
            const auto record = viewport_.document().object(id);
            if (record && std::holds_alternative<SkinDefinition>(record->rig))
                viewport_.choose_skin(id);
            if (record && std::holds_alternative<CharacterDefinition>(record->rig))
                viewport_.preview_character(id);
        });
        tree_->setContextMenuPolicy(Qt::CustomContextMenu);
        QObject::connect(tree_, &QTreeWidget::customContextMenuRequested, &connection_context_,
            [this](const QPoint& point) {
                auto* item = tree_->itemAt(point);
                if (!item || is_folder(*item)) return;
                if (!item->isSelected()) tree_->setCurrentItem(item);
                else tree_->setCurrentItem(item, 0, QItemSelectionModel::NoUpdate);
                open_hierarchy_menu(tree_->viewport()->mapToGlobal(point));
            });
        new ui::RowMenuButton(*tree_, [this](const QPoint& point) { open_hierarchy_menu(point); });
        const auto one_of = [this](std::initializer_list<std::size_t> kinds) {
            return [this, kinds = std::vector<std::size_t>(kinds)] {
                const auto record = selected();
                return record && std::ranges::find(kinds, record->rig.index()) != kinds.end();
            };
        };
        const auto bone_on_master = [this] {
            const auto record = selected();
            return master_setup() && record && std::holds_alternative<BoneDefinition>(record->rig);
        };
        add(menu, "rig.bone_compensate", "", "", QStringLiteral("Compensated Bone Transform…"),
            [this] { compensate_bone(); }, input::EditorMode::setup, [this, bone_on_master] {
                return viewport_.selected_objects().size() == 1 && bone_on_master();
            });
        add(menu, "rig.create", "Menu", "New Skeleton", QStringLiteral("New Skeleton"), [this] {
            const auto revision = viewport_.document().revision();
            edit(CreateObject{"Skeleton", {}, {}, {}, SkeletonDefinition{}}, true);
            if (viewport_.document().revision() != revision) name_in_row(viewport_.selected_object());
        });
        add(menu, "rig.bone_create", "New", "New Bone", QStringLiteral("New Bone"), [this] {
            const auto parent = selected();
            if (animating_() || viewport_.authoring_pose() || !parent ||
                (parent->rig.index() != 1 && parent->rig.index() != 2)) return;
            const auto& project = viewport_.document();
            const EditContext context{project.id(), project.revision()};
            const double x = parent->rig.index() == 2 ? std::get<BoneDefinition>(parent->rig).length : 0;
            const auto result = viewport_.document().execute(
                CreateObject{new_bone_name(project, parent->id), parent->id, {{}, {x, 0}}, {}, BoneDefinition{}}, context);
            if (result) viewport_.select_object(result->created_objects.front());
            else window_.statusBar()->showMessage(QString::fromStdString(result.error().detail), 4000);
            refresh();
            viewport_.redraw();
            if (result) name_in_row(result->created_objects.front());
        }, input::EditorMode::setup, [this, parent = one_of({1, 2})] {
            return !viewport_.authoring_pose() && parent();
        });
        add(menu, "rig.bone_duplicate", "Selection", "Duplicate", QStringLiteral("Duplicate"), [this] {
            if (animating_() || viewport_.authoring_pose()) return;
            auto& project = viewport_.document();
            const auto roots = selection_roots(viewport_.selected_objects());
            if (roots.empty()) return;
            const auto result = project.execute(DuplicateHierarchy{roots, {}}, {project.id(), project.revision()});
            if (result) {
                auto ids = result->created_objects;
                ids.resize(roots.size());
                viewport_.select_objects(std::move(ids));
            } else window_.statusBar()->showMessage(QString::fromStdString(result.error().detail), 5000);
            refresh();
            viewport_.redraw();
            if (result && roots.size() == 1) name_in_row(result->created_objects.front());
        }, input::EditorMode::setup, [this] { return !viewport_.authoring_pose() && !selection_roots(viewport_.selected_objects()).empty(); });
        add(menu, "selection.rename", "Selection", "Rename", QStringLiteral("Rename"), [this] {
            const auto record = selected();
            if (!record || refuse_on_image())
                return;
            name_in_row(record->id);
        }, input::EditorMode::setup, [this] { return selected().has_value(); });
        add(menu, "rig.bone_length", "", "", QStringLiteral("Bone Length"), [this] { reveal_field("bone.length"); },
            input::EditorMode::setup, [this] {
                const auto ids = viewport_.selected_objects();
                return !viewport_.authoring_pose() && !ids.empty() && std::ranges::all_of(ids, [this](ObjectId id) {
                    const auto record = viewport_.document().object(id);
                    return record && std::holds_alternative<BoneDefinition>(record->rig);
                });
            });
        add(menu, "rig.bone_visibility", "Selection", "Visibility", QStringLiteral("Hide in Setup"), [this] {
            if (animating_()) return;
            auto& project = viewport_.document();
            std::vector<UpdateRig> edits;
            bool any_hidden = false;
            for (const auto object : viewport_.selected_objects()) {
                const auto record = project.object(object);
                if (!record) return;
                auto definition = record->rig;
                const auto visible = visibility(definition);
                if (!visible) return;
                any_hidden |= !*visible;
                edits.push_back({object, std::move(definition)});
            }
            std::vector<ProjectCommand> commands;
            for (auto& changed : edits) {
                auto* flag = visibility(changed.definition);
                if (*flag != any_hidden) {
                    *flag = any_hidden;
                    commands.emplace_back(std::move(changed));
                }
            }
            if (!commands.empty()) static_cast<void>(edit_batch(commands, {project.id(), project.revision()}));
        }, input::EditorMode::setup, [this] {
            const auto ids = viewport_.selected_objects();
            return !ids.empty() && std::ranges::all_of(ids, [this](ObjectId id) {
                auto row = viewport_.document().object(id);
                return row && visibility(row->rig);
            });
        });
        add(menu, "selection.put_away", "Selection", "Put Away", QStringLiteral("Put Away"), [this] { toggle_put_away(); },
            std::nullopt, [this] { return !away_targets().empty(); });
        add(menu, "selection.put_away_others", "Selection", "Put Away Others", QStringLiteral("Put Away Others"),
            [this] { put_away_others(); }, std::nullopt, [this] { return !away_targets().empty(); });
        add(menu, "selection.bring_back_all", "Selection", "Bring All Back", QStringLiteral("Bring All Back"),
            [this] { set_put_away({}); }, std::nullopt, [this] { return !viewport_.put_away_roots().empty(); });
        add(menu, "rig.reparent", "Setup Mode", "Set Parent", QStringLiteral("Reparent Bone…"), [this] {
            const auto record = selected();
            if (!record || record->rig.index() != 2)
                return;
            if (const auto parent = choose(QStringLiteral("New parent"), {1, 2}))
                edit(ReparentObject{record->id, parent, ReparentMode::preserve_world});
        }, input::EditorMode::setup, one_of({2}));
        add(menu, "rig.animate_order_top", "", "", QStringLiteral("Animate Group to Front"),
            [this] { move_draw_order(std::numeric_limits<int>::max(), true); }, input::EditorMode::animate,
            [this] { return draw_order(true).has_value(); });
        add(menu, "rig.animate_order_bottom", "", "", QStringLiteral("Animate Group to Back"),
            [this] { move_draw_order(std::numeric_limits<int>::min(), true); }, input::EditorMode::animate,
            [this] { return draw_order(true).has_value(); });
        add(menu, "rig.draw_order", "", "", QStringLiteral("Slot Draw Order"),
            [this] { if (draw_order()) reveal_list(*slot_order_); }, input::EditorMode::setup,
            [this] { return draw_order().has_value(); });
        for (const auto& [id, name, delta] : std::array{
                 std::tuple{"draw_order_down", "Draw Order Down", -1},
                 std::tuple{"draw_order_down_5", "Draw Order Down (5)", -5},
                 std::tuple{"draw_order_up", "Draw Order Up", 1},
                 std::tuple{"draw_order_up_5", "Draw Order Up (5)", 5},
                 std::tuple{"draw_order_bottom", "Draw Order Bottom", std::numeric_limits<int>::min()},
                 std::tuple{"draw_order_top", "Draw Order Top", std::numeric_limits<int>::max()}}) {
            actions_.add({QStringLiteral("editor.selection.") + QString::fromLatin1(id), QString::fromLatin1(name),
                          "Selection", QString::fromLatin1(name), input::InputContext::viewport, false, false,
                          [this, delta](input::Trigger) { move_draw_order(delta); },
                          {}, input::EditorMode::setup});
        }
        add(menu, "character.reset_transform", "", "", QStringLiteral("Reset Selected Transforms to Inherited"), [this] {
            if (animating_() || !viewport_.authoring_pose()) return;
            auto& project = viewport_.document();
            const auto character = project.object(viewport_.previewed_character());
            if (!character) return;
            const auto* source = std::get_if<CharacterDefinition>(&character->rig);
            if (!source) return;
            auto value = *source;
            for (const auto id : viewport_.selected_objects()) {
                const auto found = value.bones.find(id);
                if (found == value.bones.end()) continue;
                if (found->second.length) found->second = CharacterBoneOverride{std::nullopt, found->second.length};
                else value.bones.erase(found);
            }
            if (value != *source) edit(UpdateRig{character->id, std::move(value)});
        });
        add(menu, "rig.aim_create", "", "", QStringLiteral("Add One-Bone IK / Aim"),
            [this] { add_constraint(ConstraintKind::aim); }, input::EditorMode::setup, bone_on_master);
        add(menu, "rig.ik_create", "New", "New IK Constraint", QStringLiteral("Add IK Constraint"),
            [this] { add_constraint(ConstraintKind::two_bone); }, input::EditorMode::setup, bone_on_master);
        add(menu, "rig.constraint_create", "New", "New Transform Constraint",
            QStringLiteral("Add Transform Constraint…"),
            [this] { add_constraint(ConstraintKind::transform); }, input::EditorMode::setup, bone_on_master);
        add(menu, "rig.physics_constraint_create", "", "", QStringLiteral("Add Physics Constraint"),
            [this] { add_constraint(ConstraintKind::physics); }, input::EditorMode::setup, bone_on_master);
        add(menu, "rig.path_constraint_create", "", "", QStringLiteral("Add Path Constraint…"),
            [this] { add_constraint(ConstraintKind::path); }, input::EditorMode::setup, bone_on_master);
        add(menu, "rig.constraint_configure", "", "", QStringLiteral("Constraint Properties"),
            [this] { reveal_field("constraint.enabled"); }, input::EditorMode::setup, [this, constraint = one_of({6})] {
                return master_setup() && constraint();
            });
        add(menu, "editor.new.new_slot", "New", "New Slot", QStringLiteral("New Slot"),
            [this] { create_slot(); }, input::EditorMode::setup, bone_on_master);
        add(menu, "rig.slot_configure", "", "", QStringLiteral("Slot Properties"),
            [this] { reveal_field("slot.parent"); }, input::EditorMode::setup, [this, slot = one_of({3})] {
                return master_setup() && viewport_.selected_objects().size() == 1 && slot();
            });
        add(menu, "rig.reference_image", "", "", QStringLiteral("New Reference Image…"),
            [this] { create_reference_image(); }, input::EditorMode::setup, [this] { return master_setup(); });
        add(menu, "rig.reference_visibility", "", "", QStringLiteral("Toggle Reference Image Visibility"), [this] {
            const auto row = selected();
            if (!row || !master_setup() || viewport_.selected_objects().size() != 1) return;
            const auto* image = std::get_if<ReferenceImageDefinition>(&row->rig);
            if (image) edit(UpdateRig{row->id, ReferenceImageDefinition{!image->visible, image->loose}});
        }, input::EditorMode::setup, [this, reference = one_of({18})] {
            return master_setup() && viewport_.selected_objects().size() == 1 && reference();
        });
        add(menu, "rig.attach_image", "", "", QStringLiteral("Attach to Bone…"),
            [this] { ask_bone_for_images(); }, input::EditorMode::setup, [this] { return master_setup() && !selected_references().empty(); });
        add(menu, "rig.attachment_path", "", "", QStringLiteral("New Bézier Path"),
            [this] { create_slot_shape(SlotShape::path); }, input::EditorMode::setup, [this, slot = one_of({3})] {
                return master_setup() && viewport_.selected_objects().size() == 1 && slot();
            });
        add(menu, "rig.path_configure", "", "", QStringLiteral("Path Properties"),
            [this] { reveal_list(*path_knots_); }, input::EditorMode::setup, [this, path = one_of({21})] {
                return master_setup() && viewport_.selected_objects().size() == 1 && path();
            });
        add(menu, "rig.attachment_clipping", "", "", QStringLiteral("New Clipping Attachment"),
            [this] { create_slot_shape(SlotShape::clipping); }, input::EditorMode::setup, [this, slot = one_of({3})] {
                return master_setup() && viewport_.selected_objects().size() == 1 && slot();
            });
        add(menu, "rig.clipping_configure", "", "", QStringLiteral("Clipping Properties"),
            [this] { reveal_field("clipping.end_slot"); }, input::EditorMode::setup, [this, mask = one_of({20})] {
                return master_setup() && viewport_.selected_objects().size() == 1 && mask();
            });
        add(menu, "rig.attachment_hitbox", "", "", QStringLiteral("New Bounding Box Attachment"),
            [this] { create_slot_shape(SlotShape::box); }, input::EditorMode::setup, [this, slot = one_of({3})] {
                return master_setup() && viewport_.selected_objects().size() == 1 && slot();
            });
        add(menu, "rig.hitbox_configure", "", "", QStringLiteral("Bounding Box Properties"),
            [this] { reveal_list(*polygon_points_); }, input::EditorMode::setup, [this, box = one_of({19})] {
                return master_setup() && viewport_.selected_objects().size() == 1 && box();
            });
        add(menu, "rig.hitbox_bounds", "", "", QStringLiteral("Inspect Evaluated Bounds"), [this] { reveal_world_values(); }, {}, one_of({19}));
        add(menu, "rig.attachment_point", "", "", QStringLiteral("New Point Attachment"),
            [this] { create_slot_shape(SlotShape::point); }, input::EditorMode::setup, [this, slot = one_of({3})] {
                return master_setup() && viewport_.selected_objects().size() == 1 && slot();
            });
        add(menu, "rig.point_coordinates", "", "", QStringLiteral("Inspect Evaluated Point"), [this] { reveal_world_values(); }, {}, one_of({17}));
        add(menu, "rig.attachment_region", "", "", QStringLiteral("New Region Attachment…"),
            [this] { create_region(); }, input::EditorMode::setup, [this, slot = one_of({3})] { return master_setup() && slot(); });
        add(menu, "rig.attachment_mesh", "", "", QStringLiteral("New Mesh Attachment…"),
            [this] { create_mesh_attachment(); }, input::EditorMode::setup, [this, slot = one_of({3})] { return master_setup() && slot(); });
        add(menu, "rig.image_sequence", "", "", QStringLiteral("Image Sequence"),
            [this] {
                reveal_list(*sequence_frames_);
            }, input::EditorMode::setup, [this, attachment = one_of({4, 10})] {
                return master_setup() && viewport_.selected_objects().size() == 1 && attachment();
            });
        add(menu, "rig.attachment_configure", "", "", QStringLiteral("Image Properties"),
            [this] { reveal_field("attachment.image"); }, input::EditorMode::setup, [this, attachment = one_of({4, 10})] {
                return master_setup() && attachment();
            });
        viewport_.on_edit_attachment_uv([this] { reveal_field("mesh_attachment.uv_x"); });
        add(menu, "editor.new.new_skin", "New", "New Skin", QStringLiteral("New Skin"),
            [this] { create_skin(); }, input::EditorMode::setup, [this] { return master_setup() && skeleton_owner(viewport_.selected_object()); });
        add(menu, "rig.skin_configure", "", "", QStringLiteral("Skin Properties"),
            [this] { reveal_field("skin.fallback"); }, input::EditorMode::setup, [this, skin = one_of({5})] {
                return master_setup() && viewport_.selected_objects().size() == 1 && skin();
            });
        add(menu, "rig.slot_attachment", "", "", QStringLiteral("Slot Image"),
            [this] { reveal_field("slot.key"); }, {}, [this, slot = one_of({3})] {
                return !viewport_.authoring_pose() && !viewport_.previewed_character() &&
                    viewport_.selected_objects().size() == 1 && slot() &&
                    (!animating_() || (property_animation_ && property_animation_->can_edit_inspector_channel(
                        viewport_.selected_object(), AnimationChannel::attachment)));
            });
        add(menu, "rig.skin_select", "", "", QStringLiteral("Choose Skin…"), [this] {
            if (const auto id = choose(QStringLiteral("Skin"), {5}))
                viewport_.choose_skin(id);
        }, {}, [this] { return has_rig_type<SkinDefinition>(); });
        actions_.add({"view.slot_color", "Slot Color", "Views", {}, input::InputContext::global, false, false,
            [this](input::Trigger) { reveal_field(animating_() ? "slot.red" : "slot.tint");
            }, [this] {
                const auto row = selected();
                if (!row || viewport_.selected_objects().size() != 1 || viewport_.authoring_pose()) return false;
                const bool tint = std::holds_alternative<SlotDefinition>(row->rig);
                return tint && (!animating_() || (property_animation_ &&
                    property_animation_->can_edit_inspector_channel(row->id, AnimationChannel::tint_r)));
            }});
        add(menu, "rig.skin_default", "", "", QStringLiteral("Default Skin"),
            [this] { viewport_.choose_skin({}); }, {});
        add(menu, "editor.general.next_skin", "General", "Next Skin", QStringLiteral("Next Skin"),
            [this] { cycle_skin(1); }, {});
        add(menu, "editor.general.previous_skin", "General", "Previous Skin", QStringLiteral("Previous Skin"),
            [this] { cycle_skin(-1); }, {});
        menu->addSeparator();
        add(menu, "character.link", "", "", QStringLiteral("Link Character…"), [this] {
            const auto source = choose(QStringLiteral("Source Rig"), {1});
            if (source)
                name(QStringLiteral("Character Name"), QStringLiteral("Character"), [&](std::string value) {
                    edit(CreateObject{std::move(value), {}, {}, {}, CharacterDefinition{source, {}, {}}},
                         true);
                    viewport_.preview_character(viewport_.selected_object());
                });
        });
#ifdef FOUNDATION_VIEWPORT_FORMAT
        add(menu, "character.link_external", "", "", QStringLiteral("Link External Character…"),
            [this] { link_external_character(); }, input::EditorMode::setup,
            [this] { return !viewport_.project_path().isEmpty(); });
#endif
        add(menu, "character.preview", "", "", QStringLiteral("Preview Character…"), [this] {
            if (const auto id = choose(QStringLiteral("Character"), {7}))
                viewport_.preview_character(id);
        }, {}, [this] { return has_rig_type<CharacterDefinition>(); });
        add(menu, "character.show_rigs", "", "", QStringLiteral("Show Rig Assets"),
            [this] { viewport_.preview_character({}); }, {});
        add(menu, "character.skin", "", "", QStringLiteral("Character Skin"),
            [this] { reveal_character(CharacterPart::skin); }, input::EditorMode::setup, [this] { return has_selected_character(); });
        add(menu, "character.artwork", "", "", QStringLiteral("Character Images"),
            [this] { reveal_character(CharacterPart::images); }, input::EditorMode::setup, [this] { return has_selected_character(); });
        add(menu, "character.mesh_attachment", "", "", QStringLiteral("Assign Character Mesh"),
            [this] { reveal_character(CharacterPart::meshes); }, input::EditorMode::setup, [this] {
                const auto row = selected();
                const auto* link = row ? std::get_if<CharacterDefinition>(&row->rig) : nullptr;
                return viewport_.selected_objects().size() == 1 && link && !link->external;
            });
        add(menu, "character.refresh", "", "", QStringLiteral("Refresh External Rig"), [this] {
            const auto record = selected();
            const auto link = record ? std::get_if<CharacterDefinition>(&record->rig) : nullptr;
            if (!link || !link->external)
                return;
            if (!viewport_.refresh_character_source(record->id))
                QMessageBox::warning(&window_, QStringLiteral("External Rig"), viewport_.file_message());
            viewport_.redraw();
        }, input::EditorMode::setup, [this] {
            const auto row = selected();
            const auto* link = row ? std::get_if<CharacterDefinition>(&row->rig) : nullptr;
            return viewport_.selected_objects().size() == 1 && link && link->external;
        });
#ifdef FOUNDATION_VIEWPORT_FORMAT
        add(menu, "character.preview_external_animation", "", "", QStringLiteral("Preview External Animation…"),
            [this] { preview_external_animation(); }, input::EditorMode::setup, [this] {
                const auto record = selected();
                const auto* link = record ? std::get_if<CharacterDefinition>(&record->rig) : nullptr;
                return viewport_.selected_objects().size() == 1 && link && link->external;
            });
#endif
        add(menu, "character.translation", "", "", QStringLiteral("Character Bone Position"),
            [this] { reveal_character(CharacterPart::bones); }, input::EditorMode::setup, [this] { return has_selected_character(); });
        add(menu, "character.length", "", "", QStringLiteral("Character Bone Length"),
            [this] { reveal_character(CharacterPart::bones); }, input::EditorMode::setup, [this] { return has_selected_character(); });
        add(menu, "character.reset_override", "", "", QStringLiteral("Reset Character Bone"),
            [this] { reveal_character(CharacterPart::bones); }, input::EditorMode::setup, [this] { return has_selected_character(); });
        add(menu, "rig.duplicate", "", "", QStringLiteral("Duplicate Rig…"), [this] {
            const auto record = selected();
            if (!record || !std::holds_alternative<SkeletonDefinition>(record->rig))
                return;
            rig_copy_name(record->id, QStringLiteral(" Copy"),
                 [&](std::string value) { edit(DuplicateRig{record->id, std::move(value)}); });
        }, input::EditorMode::setup, [this] {
            const auto record = selected();
            return viewport_.selected_objects().size() == 1 && record &&
                std::holds_alternative<SkeletonDefinition>(record->rig);
        });
        add(menu, "character.make_unique", "", "", QStringLiteral("Make Character Rig Unique…"), [this] {
            const auto record = selected();
            if (!record || !std::holds_alternative<CharacterDefinition>(record->rig))
                return;
            rig_copy_name(record->id, QStringLiteral(" Rig"), [&](std::string value) {
                     if (std::get<CharacterDefinition>(record->rig).external) {
                         if (!viewport_.make_external_unique(record->id, std::move(value)))
                             QMessageBox::warning(&window_, QStringLiteral("External Rig"),
                                                  viewport_.file_message());
                         viewport_.redraw();
                     } else {
                         edit(MakeUnique{record->id, std::move(value)});
                     }
                 });
        }, input::EditorMode::setup, [this] {
            const auto record = selected();
            return viewport_.selected_objects().size() == 1 && record &&
                std::holds_alternative<CharacterDefinition>(record->rig);
        });
        pose_action_ = actions_.menu(*menu, {"character.pose_mode",
                                           "Pose Mode",
                                           {},
                                           {},
                                           input::InputContext::global,
                                           false,
                                           false,
                                           [this](input::Trigger) {
                                               viewport_.set_pose_mode(!viewport_.authoring_pose());
                                               pose_action_->setChecked(viewport_.authoring_pose());
                                           }, {}, input::EditorMode::setup,
                                           [this] { return viewport_.authoring_pose(); }});
        pose_action_->setCheckable(true);
        QObject::connect(menu, &QMenu::aboutToShow, &window_, [this] {
            pose_action_->setChecked(viewport_.authoring_pose());
        });
        add(menu, "character.commit_pose", "", "", QStringLiteral("Commit Bone Overrides to Setup"),
            [this] { viewport_.commit_pose(); }, input::EditorMode::setup,
            [this] { return viewport_.authoring_pose() && !viewport_.previewed_character(); });
        add(menu, "selection.delete", "Selection", "Delete", QStringLiteral("Delete Selected Subtrees"),
            [this] {
                // With a mesh tool on, Delete means its points and never the image.
                if (viewport_.delete_mesh_selection()) return;
                if (animating_() || refuse_on_image()) return;
                const auto roots = selection_roots(viewport_.selected_objects());
                if (roots.empty()) return;
                const auto& project = viewport_.document();
                const EditContext context{project.id(), project.revision()};
                const auto label = roots.size() == 1 ? object_name(roots.front())
                                                     : QStringLiteral("%1 objects").arg(roots.size());
                auto commands = delete_rig_nodes(roots);
                if (!edit_batch(commands, context)) return;
                viewport_.select_object({});
                say(roots.size() == 1 ? QStringLiteral("Deleted %1 and everything below it. Undo brings it back.").arg(label)
                                      : QStringLiteral("Deleted %1 and everything below them. Undo brings them back.").arg(label));
            }, input::EditorMode::setup, [this] { return !selection_roots(viewport_.selected_objects()).empty(); });
        add(menu, "character.reset_pose", "", "", QStringLiteral("Reset Pose"),
            [this] { viewport_.reset_pose(); }, input::EditorMode::setup,
            [this] { return viewport_.authoring_pose(); });
        static constexpr const char* rig_root[] = {"rig.create", "rig.bone_create"};
        static constexpr const char* bones[] = {
            "rig.bone_duplicate", "selection.rename", "rig.bone_length", "rig.bone_visibility", nullptr,
            "selection.put_away", "selection.put_away_others", "selection.bring_back_all", nullptr,
            "rig.reparent", "rig.bone_compensate", "character.reset_transform", nullptr,
            "selection.delete"};
        static constexpr const char* constraints[] = {
            "rig.aim_create", "rig.ik_create", "rig.constraint_create", "rig.physics_constraint_create",
            "rig.path_constraint_create", nullptr,
            "rig.constraint_configure"};
        static constexpr const char* slots[] = {
            "editor.new.new_slot", "rig.slot_configure", "rig.slot_attachment", nullptr,
            "rig.draw_order", "rig.animate_order_top", "rig.animate_order_bottom", nullptr,
            "rig.duplicate"};
        static constexpr const char* attachments[] = {
            "rig.attachment_region", "rig.attachment_mesh", "rig.attachment_path", "rig.attachment_hitbox",
            "rig.attachment_clipping", "rig.attachment_point", nullptr,
            "rig.attachment_configure", "rig.path_configure", "rig.hitbox_configure", "rig.clipping_configure",
            "rig.point_coordinates", "rig.hitbox_bounds", "rig.image_sequence", nullptr,
            "rig.reference_image", "rig.attach_image", "rig.reference_visibility"};
        static constexpr const char* skins[] = {
            "editor.new.new_skin", "rig.skin_configure", "rig.skin_select", "rig.skin_default",
            "editor.general.next_skin", "editor.general.previous_skin"};
        static constexpr const char* characters[] = {
            "character.link", "character.link_external", "character.preview", "character.show_rigs", nullptr,
            "character.preview_external_animation", "character.refresh", nullptr,
            "character.skin", "character.artwork", "character.mesh_attachment", nullptr,
            "character.translation", "character.length", "character.reset_override",
            "character.make_unique"};
        static constexpr const char* pose[] = {
            "character.pose_mode", "character.reset_pose", "character.commit_pose"};
        const std::array sections{
            ui::MenuSection{"Bones and Objects", "dynamo.rig-menu.bones", bones},
            ui::MenuSection{"Constraints", "dynamo.rig-menu.constraints", constraints},
            ui::MenuSection{"Slots", "dynamo.rig-menu.slots", slots},
            ui::MenuSection{"Attachments", "dynamo.rig-menu.attachments", attachments},
            ui::MenuSection{"Skins", "dynamo.rig-menu.skins", skins},
            ui::MenuSection{"Characters", "dynamo.rig-menu.characters", characters},
            ui::MenuSection{"Pose", "dynamo.rig-menu.pose", pose}};
        ui::organize_menu(*menu, std::span{rig_root}, std::span{sections});
        register_tree_navigation();
        refresh();
    }

    /// Shows the rows of the new tab at once, after the panels have their new size.
    void follow_mode() { update_short_list(); }
    void cancel_mode_gestures() {
        // The panels change their size with the tab, so the place in the list is read before.
        if (!animating_()) {
            const auto selection = viewport_.selected_objects();
            full_list_scroll_ = tree_->verticalScrollBar()->value();
            full_list_selection_.assign(selection.begin(), selection.end());
        }
        tree_move_.reset();
        finish_property_scrub(false);
        finish_numeric_scrub(false);
    }

    bool exercise_mode_integration(bool writing) {
        const auto fail = [](int line) { qWarning() << "Mode integration failed" << line; return false; };
        auto& project = viewport_.document();
        const auto named = [&](std::string_view name) {
            for (const auto id : project.traversal())
                if (project.object(id)->name == name) return id;
            return ObjectId{};
        };
        const auto clip = named("Torso Bend");
        const auto character_named = [&](std::string_view name) {
            for (const auto id : project.children())
                if (const auto row = project.object(id); row->name == name && std::holds_alternative<CharacterDefinition>(row->rig))
                    return id;
            return ObjectId{};
        };
        const auto beacon = character_named("Beacon"), ember = character_named("Ember");
        if (!clip || !beacon || !ember || !property_animation_) return fail(__LINE__);
        if (!writing) {
            const auto bone = named("Integration bone");
            const auto clip_record = project.object(clip);
            const auto& tracks = std::get<AnimationDefinition>(clip_record->rig).tracks;
            const bool persisted = bone && project.validate() &&
                std::ranges::any_of(tracks, [&](const auto& track) {
                    return track.target == bone && track.channel == AnimationChannel::translation_x && !track.keys.empty();
                });
            if (!persisted) return fail(__LINE__);
            viewport_.preview_character({});
            viewport_.select_object(bone);
            viewport_.requestActivate();
            if (auto* container = window_.centralWidget()) container->setFocus();
            QCoreApplication::processEvents();
            if (!viewport_.exercise_bone_tool({}, true)) return fail(__LINE__);
            qInfo("Native Create Bone document replacement and fresh gesture verified");
            // The deformer order command opens the Inspector. The restart check expects the saved layout.
            auto* inspector = window_.findChild<QDockWidget*>("inspector");
            const bool hidden = inspector->isHidden();
            if (!viewport_.exercise_mesh_viewport({}, {}, true)) return fail(__LINE__);
            inspector->setHidden(hidden);
            qInfo("Integration project reopened with the authored bone pose");
            refresh();
            return true;
        }

        const auto source = std::get<CharacterDefinition>(project.object(beacon)->rig).skeleton;
        viewport_.preview_character({});
        viewport_.select_object(source);
        viewport_.requestActivate();
        if (auto* container = window_.centralWidget()) container->setFocus();
        QCoreApplication::processEvents();
        const auto original_children = project.children(source);
        if (!viewport_.exercise_bone_tool(ember)) return fail(__LINE__);
        ObjectId bone;
        for (const auto id : project.children(source)) {
            if (std::ranges::find(original_children, id) != original_children.end()) continue;
            const auto row = project.object(id);
            const auto& candidate = std::get<BoneDefinition>(row->rig);
            if (candidate.length > 0) bone = id;
        }
        if (!bone || !project.execute(RenameObject{bone, "Integration bone"})) return fail(__LINE__);
        viewport_.select_object(bone);
        const auto setup_before = project.object(bone);
        if (!viewport_.exercise_group_drag() || project.object(bone) == setup_before) return fail(__LINE__);
        const auto setup = project.object(bone);
        if (!actions_.invoke("history.undo") || project.object(bone) != setup_before ||
            !actions_.invoke("history.redo") || project.object(bone) != setup) return fail(__LINE__);

        for (const char tool : {'r', 's', 'h'}) {
            if (!viewport_.exercise_group_drag(tool) || project.object(bone)->local.linear == setup->local.linear ||
                !actions_.invoke("history.undo") || project.object(bone) != setup) return fail(__LINE__);
        }
        const auto beacon_before = project.object(beacon), ember_before = project.object(ember);
        viewport_.preview_character(beacon);
        viewport_.set_pose_mode(true);
        viewport_.select_object(bone);
        if (!viewport_.exercise_group_drag('g', [&] { viewport_.preview_character(ember); }) ||
            project.object(bone) != setup || project.object(beacon) != beacon_before ||
            project.object(ember) != ember_before) return fail(__LINE__);
        const auto select_linked_bone = [&] {
            viewport_.preview_character(beacon);
            viewport_.set_pose_mode(true);
            viewport_.select_object(bone);
            viewport_.prepare_authoring_frame();
        };
        for (const char tool : {'r', 's', 'h'}) {
            select_linked_bone();
            if (!viewport_.exercise_group_drag(tool, [&] { viewport_.preview_character(ember); }))
                return fail(__LINE__);
            select_linked_bone();
            if (!viewport_.exercise_group_drag(tool, [&] { viewport_.select_object(source); }))
                return fail(__LINE__);
            select_linked_bone();
            bool entered_animate = false;
            if (!viewport_.exercise_group_drag(tool, [&] { entered_animate = actions_.invoke("animation.mode"); }) ||
                !entered_animate || !actions_.invoke("animation.mode") ||
                project.object(beacon) != beacon_before || project.object(ember) != ember_before ||
                project.object(bone) != setup) return fail(__LINE__);
            select_linked_bone();
            const auto revision = project.revision();
            if (!viewport_.exercise_group_drag(tool) || project.revision() != revision + 1 ||
                project.object(bone) != setup || project.object(ember) != ember_before) return fail(__LINE__);
            const auto edited = project.object(beacon);
            const auto& overrides = std::get<CharacterDefinition>(edited->rig).bones;
            const auto changed = overrides.find(bone);
            if (changed == overrides.end() || !changed->second.setup ||
                changed->second.setup->linear == setup->local.linear ||
                !project.undo() || project.object(beacon) != beacon_before ||
                !project.redo() || project.object(beacon) != edited ||
                !project.undo() || project.object(beacon) != beacon_before) return fail(__LINE__);
            qInfo() << "Linked transform scope, interruptions and exact history verified" << tool;
        }
        viewport_.preview_character({});
        viewport_.set_pose_mode(false);
        viewport_.select_object(bone);
        bool switched_mode = false;
        if (!viewport_.exercise_group_drag('g', [&] { switched_mode = actions_.invoke("animation.mode"); }) ||
            !switched_mode || !actions_.invoke("animation.mode") || project.object(bone) != setup) return fail(__LINE__);
        if (!viewport_.exercise_group_drag('g', [&] { viewport_.select_object(source); }) ||
            project.object(bone) != setup) return fail(__LINE__);
        if (!actions_.invoke("character.pose_mode") || !viewport_.authoring_pose() ||
            !actions_.invoke("character.pose_mode") || viewport_.authoring_pose()) return fail(__LINE__);

        ObjectId constraint;
        for (const auto id : project.children(source))
            if (std::holds_alternative<ConstraintDefinition>(project.object(id)->rig)) {
                constraint = id;
                break;
            }
        if (!constraint) return fail(__LINE__);
        viewport_.select_object(constraint);
        refresh();
        if (!actions_.invoke("rig.constraint_configure") || !enter_row_number("constraint.mix", 0.75) ||
            std::get<ConstraintDefinition>(project.object(constraint)->rig).mix != 0.75)
            return fail(__LINE__);
        const auto setup_constraint = project.object(constraint);
        const auto other = project.execute(CreateObject{"Integration alternate clip", {}, {}, {},
            AnimationDefinition{.rig = source, .duration = 48000}});
        if (!other) return fail(__LINE__);

        viewport_.preview_character(beacon);
        viewport_.prepare_authoring_frame();
        ObjectId mesh;
        for (const auto id : viewport_.rendered_attachments()) {
            const auto row = project.object(id);
            const auto* binding = row ? std::get_if<MeshAttachmentDefinition>(&row->rig) : nullptr;
            if (!binding) continue;
            mesh = binding->mesh;
            viewport_.select_object(id);
            break;
        }
        if (!mesh) return fail(__LINE__);
        // A topology revision cannot preserve weight overrides authored against its predecessor.
        for (const auto id : project.children()) {
            const auto row = project.object(id);
            if (const auto* link = std::get_if<CharacterDefinition>(&row->rig); link && link->mesh_weights.contains(mesh)) {
                auto updated = *link;
                updated.mesh_weights.erase(mesh);
                if (!project.execute(UpdateRig{id, std::move(updated)})) return fail(__LINE__);
            }
        }
        const auto first_character = project.object(beacon), second_character = project.object(ember);
        const auto original_geometry = project.object(mesh);
        if (!actions_.invoke("mesh.inspect_geometry") || QApplication::focusWidget() != vertex_index_ ||
            !project.execute(AddMeshVertex{mesh, std::get<MeshDefinition>(original_geometry->rig).topology_revision,
                                           {250, 0}, {0.5, 0.5}})) return fail(__LINE__);
        const auto geometry = project.object(mesh);
        if (std::get<MeshDefinition>(geometry->rig).vertices.size() !=
            std::get<MeshDefinition>(original_geometry->rig).vertices.size() + 1) return fail(__LINE__);
        const auto session = viewport_.project_session();
        if (!viewport_.exercise_mesh_viewport({}, ember) || viewport_.project_session() != session)
            return fail(__LINE__);
        const auto switched_revision = project.revision();
        viewport_.preview_character(ember);
        viewport_.prepare_authoring_frame();
        if (viewport_.rendered_attachments().empty() || viewport_.previewed_character() != ember) return fail(__LINE__);
        viewport_.preview_character(beacon);
        viewport_.prepare_authoring_frame();
        const auto initial_skin = viewport_.active_skin(beacon);
        const auto alternate_skin = std::get<CharacterDefinition>(second_character->rig).skin;
        viewport_.choose_skin(alternate_skin, beacon);
        viewport_.prepare_authoring_frame();
        if (viewport_.active_skin(beacon) != alternate_skin) return fail(__LINE__);
        viewport_.choose_skin(initial_skin, beacon);
        viewport_.prepare_authoring_frame();
        if (project.revision() != switched_revision || project.object(beacon) != first_character ||
            project.object(ember) != second_character) return fail(__LINE__);

        if (!property_animation_->exercise_deformation([&](ObjectId selected_clip) {
            return selected_clip == clip && viewport_.exercise_viewport_auto_key(clip, {});
        }) || project.object(mesh) != geometry) return fail(__LINE__);
        viewport_.select_object(constraint);
        refresh();
        auto* views = window_.findChild<QMenu*>("dynamo.views");
        if (!views) return fail(__LINE__);
        const auto entry = [views](const char* id) {
            return ui::find_menu_action(*views, QString::fromLatin1(id));
        };
        auto* graph = entry("animation.show_graph");
        const auto* weights = entry("mesh.show_weights");
        if (!graph || !weights || weights->isEnabled() || entry("view.audio") ||
            actions_.invoke("tool.create") || actions_.invoke("tool.weights")) return fail(__LINE__);
        graph->trigger();
        if (!graph->isChecked()) return fail(__LINE__);
        if (actions_.invoke("rig.constraint_configure")) return fail(__LINE__);
        const auto mix_revision = project.revision();
        if (!enter_row_number("constraint.mix", 0.35)) return fail(__LINE__);
        if (project.revision() != mix_revision + 1 || project.object(constraint) != setup_constraint ||
            !keyed_here_(constraint, AnimationChannel::constraint_mix)) return fail(__LINE__);
        viewport_.select_object(bone);
        const auto before_key = project.revision();
        if (!viewport_.exercise_group_drag() || project.revision() != before_key + 1 ||
            project.object(bone) != setup || !keyed_here_(bone, AnimationChannel::translation_x))
            return fail(__LINE__);
        refresh();
        if (!keyed_here_(bone, AnimationChannel::translation_x) ||
            !scrub_labels_[0]->text().endsWith(QStringLiteral("◆")) ||
            !actions_.invoke("animation.next_frame")) return fail(__LINE__);
        refresh();
        if (keyed_here_(bone, AnimationChannel::translation_x)) return fail(__LINE__);
        const auto alternate = other->created_objects.front();
        for (std::size_t attempts = 0; attempts < project.children().size(); ++attempts) {
            if (!actions_.invoke("animation.next_clip")) return fail(__LINE__);
            refresh();
            if (tree_clip_ && tree_clip_->id() == alternate) break;
        }
        if (!tree_clip_ || tree_clip_->id() != alternate || tree_keys_.authored().contains(bone) || !actions_.invoke("animation.mode")) return fail(__LINE__);
        refresh();
        if (short_list_rig_ || !project.validate() ||
            !viewport_.save_project(viewport_.project_path())) return fail(__LINE__);
        qInfo("Integration verified Create, transforms, topology, FFD, constraints, linked previews, key indicators and save");
        return true;
    }

    bool exercise_transform_strip() {
        const auto fail = [](int line) { qWarning() << "Transform strip failed" << line; return false; };
        const auto near = [](double a, double b) { return std::abs(a - b) < 1e-9; };
        if (animating_() && !actions_.invoke("animation.mode")) return fail(__LINE__);
        viewport_.new_project();
        auto& project = viewport_.document();
        const auto rig = project.execute(CreateObject{"Strip rig", {}, {}, {}, SkeletonDefinition{}});
        if (!rig) return fail(__LINE__);
        const auto owner = rig->created_objects.front();
        const auto made = project.execute(std::array<ProjectCommand, 3>{
            CreateObject{"Strip bone", owner, {{}, {10.123456, 4}}, {}, BoneDefinition{}},
            CreateObject{"Strip peer", owner, {{}, {30, 4}}, {}, BoneDefinition{}},
            CreateObject{"Strip clip", {}, {}, {}, AnimationDefinition{owner, 48000, 24, {}}}});
        if (!made) return fail(__LINE__);
        const auto bone = made->created_objects[0], peer = made->created_objects[1], clip = made->created_objects[2];
        const auto select = [&](std::vector<ObjectId> ids) {
            viewport_.select_objects(ids);
            viewport_.prepare_authoring_frame();
            property_animation_->refresh();
            refresh();
            QCoreApplication::processEvents();
        };
        const auto tool = [&](const char* id) {
            const bool chosen = actions_.invoke(QString::fromLatin1(id));
            actions_.refresh_availability();
            QCoreApplication::processEvents();
            return chosen;
        };
        const auto strip = [&](std::size_t tab) {
            return static_cast<TransformValues*>(
                window_.findChildren<QWidget*>("dynamo.tool.transform-values").at(static_cast<qsizetype>(tab)));
        };
        const auto field = [&](std::size_t tab, int slot) {
            return strip(tab)->findChild<QDoubleSpinBox*>(QStringLiteral("dynamo.tool.transform-value.%1").arg(slot));
        };
        const auto press = [](QWidget& target, int key, const QString& text = {}) {
            QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier, text);
            QCoreApplication::sendEvent(&target, &event);
        };
        const auto type = [&](QDoubleSpinBox& target, const QString& text) {
            target.selectAll();
            for (const auto letter : text) press(target, 0, QString(letter));
            press(target, Qt::Key_Return);
        };
        const auto local = [&](ObjectId id) { return project.object(id)->local; };
        if (!tool("workspace.rigging") || !tool("tool.translate")) return fail(__LINE__);
        select({});
        auto* x = field(0, 0);
        auto* y = field(0, 1);
        if (!x || !y || !x->isVisible() || x->isEnabled() || !strip(0)->focus_order().empty()) return fail(__LINE__);
        select({bone});
        if (!x->isEnabled() || !near(x->value(), 10.123456) || !near(y->value(), 4)) return fail(__LINE__);

        // Leaving a shortened value alone keeps its full precision.
        const auto untouched = project.revision();
        press(*x, Qt::Key_Return);
        if (project.revision() != untouched || !near(local(bone).translation.x, 10.123456)) return fail(__LINE__);
        type(*x, "25");
        if (project.revision() != untouched + 1 || !near(local(bone).translation.x, 25) ||
            !near(numeric_[0]->value(), 25)) return fail(__LINE__);
        press(*x, Qt::Key_Up);
        press(*x, Qt::Key_Return);
        if (project.revision() != untouched + 2 || !near(local(bone).translation.x, 26)) return fail(__LINE__);
        if (!actions_.invoke("history.undo") || !actions_.invoke("history.undo")) return fail(__LINE__);
        refresh();
        if (!near(local(bone).translation.x, 10.123456) || !near(x->value(), 10.123456)) return fail(__LINE__);

        // Each tool shows its own values.
        if (!tool("tool.rotate") || !y->isHidden() || strip(0)->fields().size() != 1) return fail(__LINE__);
        type(*x, "90");
        if (!near(editable_linear_transform(local(bone).linear)->rotation, std::numbers::pi / 2)) return fail(__LINE__);
        // Angles beyond half a turn are taken whole, in both places.
        type(*x, "-205");
        if (!near(editable_linear_transform(local(bone).linear)->rotation, 155 * std::numbers::pi / 180) ||
            !near(x->value(), 155) || !near(numeric_[5]->value(), 155)) return fail(__LINE__);
        type(*numeric_[5], "450");
        refresh();
        if (!near(editable_linear_transform(local(bone).linear)->rotation, std::numbers::pi / 2) ||
            !near(x->value(), 90) || !near(numeric_[5]->value(), 90)) return fail(__LINE__);
        if (!tool("tool.scale") || y->isHidden()) return fail(__LINE__);
        type(*y, "2");
        if (!near(editable_linear_transform(local(bone).linear)->scale.y, 2)) return fail(__LINE__);
        const auto refused = project.revision();
        type(*y, "0");
        if (project.revision() != refused || !near(y->value(), 2)) return fail(__LINE__);
        if (!tool("tool.shear") || strip(0)->fields().size() != 1 || !tool("tool.translate")) return fail(__LINE__);

        select({bone, peer});
        if (x->prefix().isEmpty() || !y->prefix().isEmpty()) return fail(__LINE__);
        const auto shared = project.revision();
        type(*x, "7");
        if (project.revision() != shared + 1 || !near(local(bone).translation.x, 7) ||
            !near(local(peer).translation.x, 7) || !x->prefix().isEmpty()) return fail(__LINE__);

        // With World chosen X and Y are world positions, also below a turned bone. Local shows the parent's axes.
        const auto child_made = project.execute(std::array<ProjectCommand, 2>{
            UpdateTransform{peer, Transform2D::from_components({30, 4}, std::numbers::pi / 2, {1, 1})},
            CreateObject{"Strip child", peer, {{}, {10, 0}}, {}, BoneDefinition{}}});
        if (!child_made) return fail(__LINE__);
        const auto child = child_made->created_objects.front();
        select({child});
        const auto close = [](double a, double b) { return std::abs(a - b) < 1e-6; };
        if (!viewport_.world_axes() || x->accessibleName() != "World X" || !close(x->value(), 30) || !close(y->value(), 14) ||
            !near(numeric_[0]->value(), 10)) return fail(__LINE__);
        const auto placed = project.revision();
        type(*x, "25");
        if (project.revision() != placed + 1 || !close(local(child).translation.x, 10) ||
            !close(local(child).translation.y, 5) || !close(x->value(), 25) || !close(y->value(), 14)) return fail(__LINE__);
        if (!tool("editor.tools.local_axes")) return fail(__LINE__);
        refresh();
        if (x->accessibleName() != "Local X" || !close(x->value(), 10) || !close(y->value(), 5)) return fail(__LINE__);
        type(*y, "0");
        if (!close(local(child).translation.y, 0) || !tool("editor.tools.world_axes")) return fail(__LINE__);
        refresh();
        // A bone below a selected bone has no position of its own to type, so both show local values.
        select({peer, child});
        if (x->accessibleName() != "Local X") return fail(__LINE__);
        select({bone, child});
        type(*y, "50");
        if (x->accessibleName() != "World X" || !close(local(bone).translation.y, 50) ||
            !close(local(child).translation.x, 46) || !y->prefix().isEmpty()) return fail(__LINE__);
        for (int step = 0; step < 4; ++step)
            if (!actions_.invoke("history.undo")) return fail(__LINE__);

        // Animate: values pose the bone, and the button keys both shown channels in one step.
        select({bone});
        if (!tool("workspace.animation") || !tool("tool.translate")) return fail(__LINE__);
        select({bone});
        auto* pose = field(1, 0);
        auto* key = strip(1)->findChild<QToolButton*>("dynamo.tool.transform-key");
        if (!pose || !pose->isVisible() || !key || !key->isEnabled() || key->text() != QStringLiteral("◇") ||
            strip(0)->findChild<QToolButton*>("dynamo.tool.transform-key")->isVisible()) return fail(__LINE__);
        const auto setup = project.object(bone);
        const auto tracks = [&] { return std::get<AnimationDefinition>(project.object(clip)->rig).tracks; };
        const auto& auto_action = actions_.actions().at("animation.auto_key");
        const bool auto_key = auto_action.checked && auto_action.checked();
        if (auto_key && !tool("animation.auto_key")) return fail(__LINE__);
        const auto before = project.revision();
        type(*pose, "12");
        if (project.revision() != before || project.object(bone) != setup || !near(pose->value(), 12)) return fail(__LINE__);
        key->click();
        refresh();
        if (project.revision() != before + 1 || project.object(bone) != setup || tracks().size() != 2 ||
            !keyed_here_(bone, AnimationChannel::translation_x) || !keyed_here_(bone, AnimationChannel::translation_y) ||
            key->text() != QStringLiteral("◆") || !near(pose->value(), 12)) return fail(__LINE__);
        key->click();
        if (project.revision() != before + 1) return fail(__LINE__);
        type(*pose, "15");
        key->click();
        refresh();
        if (project.revision() != before + 2 || tracks().front().keys.size() != 1 || !near(pose->value(), 15))
            return fail(__LINE__);
        select({bone, peer});
        if (key->text() != QStringLiteral("◈")) return fail(__LINE__);
        if (!actions_.invoke("history.undo") || !actions_.invoke("history.undo") || !tracks().empty()) return fail(__LINE__);
        select({bone});
        if (key->text() != QStringLiteral("◇") || !near(pose->value(), 7)) return fail(__LINE__);
        // A constraint target is a handle: X and Y are its world position with every tool, and it can be typed and keyed.
        const auto held = project.execute(std::array<ProjectCommand, 4>{
            CreateObject{"Aimed", owner, {{}, {-60, -60}}, {}, BoneDefinition{}},
            CreateObject{"Strip aim", owner, {}, {}, ConstraintDefinition{.kind = ConstraintKind::aim,
                .bone = rig_transaction_ref(0), .position = {-90, 70}}},
            CreateObject{"Copied", owner, {{}, {10, 120}}, {}, BoneDefinition{}},
            CreateObject{"Strip copy", owner, {}, {}, ConstraintDefinition{.kind = ConstraintKind::transform,
                .bone = rig_transaction_ref(2), .target = peer, .mix = 0}}});
        if (!held) return fail(__LINE__);
        const auto aim = held->created_objects[1], copied = held->created_objects[2], copy = held->created_objects[3];
        const auto point = [&] { return std::get<ConstraintDefinition>(project.object(aim)->rig).position; };
        const auto shown = [&] { return viewport_.inspect_constraint_overlay(aim)->position; };
        select({});
        if (!viewport_.exercise_target_handle(aim, true) || !viewport_.exercise_target_handle(copy, false)) return fail(__LINE__);
        select({copied});
        if (!viewport_.exercise_target_handle(copy, true)) return fail(__LINE__);
        // A full copy lies on its bone. The mark stays beside it and can still be clicked.
        auto full = std::get<ConstraintDefinition>(project.object(copy)->rig);
        full.mix = 1;
        if (!project.execute(UpdateRig{copy, full})) return fail(__LINE__);
        select({copied});
        if (!viewport_.exercise_target_handle(copy, true) || !project.undo()) return fail(__LINE__);
        select({bone, peer});
        if (!viewport_.exercise_handle_click(2)) return fail(__LINE__);
        select({copy});
        if (viewport_.movable_target(copy)) return fail(__LINE__);
        if (!tool("tool.rotate")) return fail(__LINE__);
        select({aim});
        pose = field(1, 0);
        if (strip(1)->fields().size() != 2 || !close(pose->value(), -90) || !close(field(1, 1)->value(), 70) ||
            pose->accessibleName() != "World X" || key->text() != QStringLiteral("◇")) return fail(__LINE__);
        const auto placed_point = point();
        auto stored = project.revision();
        type(*pose, "-80");
        if (project.revision() != stored || point() != placed_point || !close(shown().x, -80) || !close(shown().y, 70) ||
            !close(pose->value(), -80)) return fail(__LINE__);
        key->click();
        refresh();
        if (project.revision() != stored + 1 || point() != placed_point || !keyed_here_(aim, AnimationChannel::constraint_x) ||
            !keyed_here_(aim, AnimationChannel::constraint_y) || key->text() != QStringLiteral("◆") ||
            !close(shown().x, -80) || !actions_.invoke("history.undo") || !tracks().empty()) return fail(__LINE__);
        if (auto_key && !tool("animation.auto_key")) return fail(__LINE__);
        if (!tool("workspace.rigging")) return fail(__LINE__);
        select({aim});
        x = field(0, 0);
        y = field(0, 1);
        if (strip(0)->fields().size() != 2 || !close(x->value(), -90)) return fail(__LINE__);
        stored = project.revision();
        type(*y, "65");
        if (project.revision() != stored + 1 || point() != Vector2{-90, 65} || !close(y->value(), 65) ||
            !actions_.invoke("history.undo") || point() != placed_point) return fail(__LINE__);
        select({aim});
        if (!close(y->value(), 70) || !tool("character.pose_mode")) return fail(__LINE__);
        select({aim});
        stored = project.revision();
        type(*x, "-70");
        if (project.revision() != stored || point() != placed_point || !close(shown().x, -70) || !close(x->value(), -70))
            return fail(__LINE__);
        if (!viewport_.history_label(false).endsWith("Pose Change") || !actions_.invoke("history.undo") ||
            project.revision() != stored || !close(shown().x, -90) || !actions_.invoke("history.redo") ||
            project.revision() != stored || !close(shown().x, -70)) return fail(__LINE__);
        // The rings are away where they would be in the way.
        if (!tool("workspace.weight_painting") || !viewport_.exercise_target_handle(aim, true) || !tool("character.pose_mode") ||
            !viewport_.exercise_target_handle(aim, false) || !tool("workspace.mesh_editing") ||
            !viewport_.exercise_target_handle(aim, false) || !tool("workspace.rigging") ||
            !viewport_.exercise_target_handle(aim, true)) return fail(__LINE__);
        select({bone});
        if (strip(0)->fields().size() != 1 || !tool("tool.translate")) return fail(__LINE__);
        qInfo("Tool strip transform values verified typing, stepping, precision, mixed values, refusal, posing, keys and history");
        qInfo("Constraint targets verified as handles with names, typed positions, keys, Test pose and the tabs that hide them");
        return true;
    }

    bool exercise_multiple_skeletons() {
        const auto fail = [](int line) { qWarning() << "Multiple Skeletons fixture failed at line" << line; return false; };
        if (!actions_.invoke("project.new")) return fail(__LINE__);
        auto& project = viewport_.document();
        const auto create = [&](const char* action, const char* name) {
            return actions_.invoke(action) && answer_row_name(QString::fromLatin1(name));
        };
        if (!create("rig.create", "First Skeleton")) return fail(__LINE__);
        const auto a = viewport_.selected_object();
        if (!create("rig.bone_create", "Root Bone")) return fail(__LINE__);
        const auto ax = viewport_.selected_object();
        if (!create("rig.create", "Second Skeleton")) return fail(__LINE__);
        const auto b = viewport_.selected_object();
        if (!create("rig.bone_create", "Root Bone")) return fail(__LINE__);
        const auto bx = viewport_.selected_object();
        const auto edit_x = [&](ObjectId id, double value) {
            viewport_.select_object(id);
            viewport_.prepare_authoring_frame();
            refresh();
            const auto* row = tree_->currentItem();
            if (!row || item_id(*row) != id || !numeric_[0]->isEnabled()) return false;
            numeric_[0]->setValue(value);
            return QMetaObject::invokeMethod(numeric_[0], "editingFinished");
        };
        const auto placement = [&](ObjectId id, double expected) {
            viewport_.prepare_authoring_frame();
            const auto tip = viewport_.inspector_bone_tip(id);
            constexpr double default_bone_length = 40;
            if (!tip || std::hypot(tip->x - expected - default_bone_length, tip->y) >= 1e-8) {
                qWarning() << "Multiple Skeletons world tip expected" << expected + default_bone_length
                           << "actual" << (tip ? QPointF(tip->x, tip->y) : QPointF{}) << "present" << tip.has_value();
                return false;
            }
            return true;
        };
        const auto ax_before = project.object(ax), bx_before = project.object(bx);
        if (!a || !b || a == b || !ax_before || !bx_before ||
            ax_before->parent != a || bx_before->parent != b ||
            !edit_x(a, -24) || !edit_x(b, 31) ||
            project.object(ax) != ax_before || project.object(bx) != bx_before ||
            !placement(ax, -24) || !placement(bx, 31)) return fail(__LINE__);
        const auto a_record = project.object(a), b_record = project.object(b);
        if (!a_record || !b_record || a_record->local.translation != Vector2{-24, 0} ||
            b_record->local.translation != Vector2{31, 0}) return fail(__LINE__);
        const auto revision = project.revision();
        const auto history = project.history_usage();
        if (!edit_x(ax, 7) || !placement(ax, -17) || !placement(bx, 31) ||
            project.object(a) != a_record || project.object(b) != b_record || project.object(bx) != bx_before ||
            project.revision() != revision + 1 || project.history_usage().undo_entries != history.undo_entries + 1)
            return fail(__LINE__);
        const auto ax_edited = project.object(ax);
        if (!actions_.invoke("history.undo") || project.object(ax) != ax_before ||
            !placement(ax, -24) || !placement(bx, 31) ||
            !actions_.invoke("history.redo") || project.object(ax) != ax_edited ||
            !placement(ax, -17) || !placement(bx, 31)) return fail(__LINE__);
        if (!edit_x(bx, -9) || !placement(bx, 22) || !placement(ax, -17) ||
            project.object(ax) != ax_edited || project.object(a) != a_record || project.object(b) != b_record)
            return fail(__LINE__);
        const auto bx_edited = project.object(bx);
        if (!bx_edited || !actions_.invoke("history.undo") || project.object(bx) != bx_before ||
            project.object(ax) != ax_edited || !placement(bx, 31) ||
            !actions_.invoke("history.redo") || project.object(bx) != bx_edited ||
            project.object(ax) != ax_edited || !placement(bx, 22)) return fail(__LINE__);
        // Rigs that lie on top of each other: the selected rig wins in Setup and the clip's rig in Animate.
        if (!edit_x(a, 40) || !edit_x(b, 40) || !edit_x(ax, 0) || !edit_x(bx, 0)) return fail(__LINE__);
        const Vector2 shared{60, 0};
        for (const auto bone : {ax, bx, ax}) {
            viewport_.select_object(bone);
            if (viewport_.exercise_pick(shared) != bone) return fail(__LINE__);
        }
        AnimationDefinition clip{b, animation_ticks_per_second, 24};
        clip.tracks.push_back({bx, AnimationChannel::translation_x, {{1, 0, 0.0}}});
        const auto authored = project.execute(CreateObject{"Second clip", {}, {}, {}, std::move(clip)});
        if (!authored) return fail(__LINE__);
        const auto compiled = compile_animation(project, authored->created_objects.front());
        if (!compiled) return fail(__LINE__);
        viewport_.prepare_authoring_frame();
        viewport_.animate_clip(*compiled, 0);
        viewport_.select_object(ax);
        if (viewport_.exercise_pick(shared) != bx) return fail(__LINE__);
        viewport_.animate_clip(nullptr, 0);
        if (viewport_.exercise_pick(shared) != ax) return fail(__LINE__);
        qInfo("Overlapping rigs verified selection by the selected rig and by the current clip");
        qInfo("Native multiple skeletons, independent origins and hierarchy edits verified");
        return true;
    }

    bool exercise_mode_policy() {
        const auto fail = [](int line) { qWarning() << "Mode action policy failed" << line; return false; };
        viewport_.new_project();
        auto& project = viewport_.document();
        const auto rig = project.execute(CreateObject{"Mode rig", {}, {}, {}, SkeletonDefinition{}});
        if (!rig) return fail(__LINE__);
        const auto rig_id = rig->created_objects.front();
        const auto bone = project.execute(CreateObject{"Mode bone", rig_id, {}, {}, BoneDefinition{}});
        if (!bone) return fail(__LINE__);
        const auto bone_id = bone->created_objects.front();
        CharacterDefinition variation{rig_id, {}, {}};
        variation.bones[bone_id].translation = Vector2{12, 3};
        const auto links = project.execute(std::array<ProjectCommand, 2>{
            CreateObject{"Edited link", {}, {}, {}, variation},
            CreateObject{"Peer link", {}, {}, {}, CharacterDefinition{rig_id, {}, {}}}});
        if (!links) return fail(__LINE__);
        const auto link = links->created_objects.front(), peer = links->created_objects.back();
        const auto source = project.object(bone_id), peer_before = project.object(peer), original = project.object(link);
        const auto widgets = window_.findChildren<QAction*>();
        const auto projected = [&](const char* id, bool expected) {
            bool found = false;
            for (auto* item : widgets) {
                if (item->data().toString() != id) continue;
                found = true;
                if (item->isEnabled() != expected) return false;
            }
            return found && actions_.available(actions_.actions().at(id)) == expected;
        };
        const auto context_allows_rename = [&] {
            QMenu menu;
            populate_hierarchy_menu(menu);
            return std::ranges::any_of(menu.actions(), [](const auto* action) {
                return action->data().toString() == "selection.rename" && action->isEnabled();
            });
        };
        viewport_.prepare_authoring_frame();
        if (!projected("rig.create", true) || !projected("tool.create", false) ||
            !projected("character.pose_mode", true) || actions_.invoke("animation.key_edited") ||
            actions_.invoke("animation.auto_key") || !projected("rig.bone_create", false) || context_allows_rename() || actions_.invoke("rig.bone_create"))
            return fail(__LINE__);
        viewport_.select_object(rig_id);
        if (!projected("tool.create", true) || !projected("rig.bone_create", true) ||
            !projected("editor.new.new_slot", false))
            return fail(__LINE__);
        viewport_.select_object(bone_id);
        if (!projected("editor.new.new_slot", true) || !projected("tool.create", true) || !context_allows_rename())
            return fail(__LINE__);
        viewport_.preview_character(link);
        if (viewport_.authoring_pose() && !actions_.invoke("character.pose_mode")) return fail(__LINE__);
        if (!actions_.invoke("character.pose_mode") || !viewport_.authoring_pose() ||
            !pose_action_->isChecked() || actions_.invoke("character.commit_pose"))
            return fail(__LINE__);
        viewport_.select_object(bone_id);
        viewport_.prepare_authoring_frame();
        actions_.refresh_availability();
        const auto unchanged = project.revision();
        for (int i = 0; i < 2; ++i) {
            if (!actions_.invoke("animation.mode") || !projected("tool.create", false) ||
                context_allows_rename() || actions_.invoke("rig.create") || actions_.invoke("mesh.from_region") ||
                actions_.invoke("selection.delete") || !projected("character.pose_mode", false) ||
                actions_.invoke("character.pose_mode") || actions_.invoke("character.commit_pose") ||
                actions_.invoke("character.reset_pose") || !actions_.invoke("animation.mode") ||
                viewport_.previewed_character() != link || viewport_.selected_object() != bone_id ||
                project.revision() != unchanged)
                return fail(__LINE__);
        }
        if (!projected("tool.create", false) || actions_.invoke("tool.create") ||
            !actions_.invoke("character.reset_transform") || project.revision() != unchanged + 1)
            return fail(__LINE__);
        const auto updated = project.object(link);
        if (updated == original || project.object(peer) != peer_before || project.object(bone_id) != source ||
            !actions_.invoke("history.undo") || project.object(link) != original ||
            !actions_.invoke("history.redo") || project.object(link) != updated)
            return fail(__LINE__);
        QTemporaryDir fixture;
        const auto path = fixture.filePath("mode-policy.dynamo");
        if (!fixture.isValid() || !viewport_.save_project(path) || !viewport_.open_project(path))
            return fail(__LINE__);
        const auto& reopened = viewport_.document();
        if (reopened.object(link) != updated || reopened.object(peer) != peer_before ||
            reopened.object(bone_id) != source || actions_.invoke("tool.create"))
            return fail(__LINE__);
        qInfo("Native mode policy verified Create contexts, linked selection, ownership, history and project reopen");
        return true;
    }

    /// Folders, the visibility eye and expand or collapse all.
    /// Puts a bone with a child and a slot away and brings it back in every way the editor offers.
    /// Changes the mouth of a head as in lip sync, from the bone and from the artwork.
    bool exercise_slot_section(ObjectId rig, AssetId picture) {
        const auto fail = [](int line) { qWarning() << "Slot section workflow failed" << line; return false; };
        auto& project = viewport_.document();
        const auto ref = [](std::uint64_t i) { return rig_transaction_ref(i); };
        const auto made = project.execute(std::vector<ProjectCommand>{
            CreateObject{"Face", rig, {}, {}, BoneDefinition{}},
            CreateObject{"Mouth", ref(0), {}, {}, SlotDefinition{.order = 3, .key = "A"}},
            CreateObject{"Eyes", ref(0), {}, {}, SlotDefinition{.order = 4, .key = "open"}},
            CreateObject{"Mouth A", ref(1), {}, picture, RegionDefinition{.dimensions = {4, 4}}},
            CreateObject{"Mouth O", ref(1), {}, picture, RegionDefinition{.dimensions = {4, 4}}},
            CreateObject{"Eyes open", ref(2), {}, picture, RegionDefinition{.dimensions = {4, 4}}},
            CreateObject{"Face skin", rig, {}, {}, SkinDefinition{false, {{ref(1), "A", ref(3)}, {ref(1), "O", ref(4)}, {ref(2), "open", ref(5)}}}},
            CreateObject{"No slots", rig, {}, {}, BoneDefinition{}},
            CreateObject{"Other skin", rig, {}, {}, SkinDefinition{false, {{ref(1), "A", ref(4)}}}}});
        if (!made) {
            qWarning() << QString::fromStdString(made.error().detail);
            return fail(__LINE__);
        }
        const auto& ids = made->created_objects;
        const auto face = ids[0], mouth = ids[1], eyes = ids[2], artwork = ids[3];
        const auto slot = [&](ObjectId id) { return std::get<SlotDefinition>(project.object(id)->rig); };
        const auto select = [&](ObjectId id) {
            viewport_.select_object(id);
            refresh();
        };
        const auto& section = *slot_section_;
        select(ids[7]);
        if (!section.isHidden()) return fail(__LINE__);
        // The bone shows its slots above its transform. Several images offer "None", and one image does not.
        select(face);
        const auto* layout = section.parentWidget()->layout();
        if (section.isHidden() || section.count() != 2 || section.images(0).size() != 3 || section.images(1).size() != 1 ||
            layout->indexOf(slot_section_) > layout->indexOf(transform_group_) || !section.images(0)[0]->isChecked() ||
            section.images(0)[1]->isChecked() || section.order(0).value() != 3) return fail(__LINE__);
        // One click changes the image in one undo step, and the bone stays selected.
        const auto revision = project.revision();
        const auto* button = section.images(0)[1];
        section.images(0)[1]->click();
        if (slot(mouth).key != "O" || slot(eyes).key != "open" || project.revision() != revision + 1 ||
            viewport_.selected_object() != face || section.images(0)[1] != button || !button->isChecked() ||
            section.images(0)[0]->isChecked()) return fail(__LINE__);
        section.images(0)[2]->click();
        if (!slot(mouth).key.empty() || !section.images(0)[2]->isChecked() || !section.state(0).isEmpty() || !project.undo())
            return fail(__LINE__);
        refresh();
        if (slot(mouth).key != "O" || !section.state(0).isEmpty() || !button->isChecked() || !project.undo()) return fail(__LINE__);
        refresh();
        // The shown image changes nothing and stays marked.
        const auto idle = project.revision();
        section.images(0)[0]->click();
        if (project.revision() != idle || !section.images(0)[0]->isChecked()) return fail(__LINE__);
        section.order(1).setValue(9);
        QMetaObject::invokeMethod(&section.order(1), "editingFinished");
        if (slot(eyes).order != 9 || slot(mouth).order != 3 || project.revision() != idle + 1 || !project.undo()) return fail(__LINE__);
        refresh();
        // A slot with one image says when it shows none, and a key outside every skin is named.
        auto blank = slot(eyes);
        blank.key.clear();
        blank.visible = false;
        if (!project.execute(UpdateRig{eyes, blank})) return fail(__LINE__);
        refresh();
        if (section.state(1) != "No image · Hidden in Setup" || section.images(1)[0]->isChecked() || !project.undo()) return fail(__LINE__);
        refresh();
        // The images follow the skin on the character.
        const auto skin_of = [&] { return section.slots()[0].pictures[0].skin; };
        const auto worn = viewport_.active_skin(rig);
        viewport_.choose_skin(ids[8], rig);
        refresh();
        if (skin_of() != "Other skin") return fail(__LINE__);
        viewport_.choose_skin(ids[6], rig);
        refresh();
        if (skin_of() != "Face skin") return fail(__LINE__);
        viewport_.choose_skin(worn, rig);
        refresh();
        // Artwork shows only its own slot. The name opens the slot, which has all fields and needs no section.
        select(artwork);
        if (section.count() != 1 || section.isHidden() || section.images(0).size() != 3) return fail(__LINE__);
        section.images(0)[1]->click();
        if (slot(mouth).key != "O" || viewport_.selected_object() != artwork || !project.undo()) return fail(__LINE__);
        refresh();
        section.name(0).click();
        refresh();
        if (viewport_.selected_object() != mouth || !section.isHidden() || slot_rows_->isHidden()) return fail(__LINE__);
        // Tab visits every control in its visual order, and each one is named.
        select(face);
        QWidget* next = &section.name(0);
        const std::vector<QWidget*> expected{&section.name(0), &section.order(0), section.images(0)[0], section.images(0)[1],
            section.images(0)[2], &section.name(1), &section.order(1), section.images(1)[0]};
        for (auto* wanted : expected) {
            while (next != wanted && !std::ranges::contains(expected, next)) next = next->nextInFocusChain();
            if (next != wanted || wanted->accessibleName().isEmpty()) return fail(__LINE__);
            next = next->nextInFocusChain();
        }
        if (!project.undo()) return fail(__LINE__);
        refresh();
        qInfo("Slot section verified images, draw order, artwork, focus order and undo");
        return true;
    }
    bool exercise_put_away(ObjectId rig, ObjectId bone, ObjectId child, ObjectId slot) {
        const auto fail = [](int line) { qWarning() << "Put Away workflow failed" << line; return false; };
        auto& project = viewport_.document();
        const auto made = project.execute(std::array<ProjectCommand, 6>{
            CreateObject{"Target", rig, {}, {}, BoneDefinition{}},
            CreateObject{"Reach", rig, {}, {}, ConstraintDefinition{.kind = ConstraintKind::aim, .bone = bone, .target = rig_transaction_ref(0)}},
            CreateObject{"Shared", rig, {}, {}, BoneDefinition{}},
            CreateObject{"Other bone", rig, {}, {}, BoneDefinition{}},
            CreateObject{"Reach shared", rig, {}, {}, ConstraintDefinition{.kind = ConstraintKind::aim, .bone = child, .target = rig_transaction_ref(2)}},
            CreateObject{"Other shared", rig, {}, {}, ConstraintDefinition{.kind = ConstraintKind::aim, .bone = rig_transaction_ref(3), .target = rig_transaction_ref(2)}}});
        if (!made) {
            qWarning() << QString::fromStdString(made.error().detail);
            return fail(__LINE__);
        }
        const auto target = made->created_objects[0], shared = made->created_objects[2], other = made->created_objects[3];
        const auto run = [&](const char* id) {
            static_cast<void>(actions_.invoke(QString::fromLatin1(id)));
            refresh();
        };
        const auto select = [&](ObjectId id) {
            viewport_.select_object(id);
            refresh();
        };
        const auto spoken = [&](ObjectId id) { return items_.at(id)->data(0, Qt::AccessibleTextRole).toString(); };
        select(bone);
        items_.at(bone)->setExpanded(true);
        const auto revision = project.revision();
        for (const auto id : {bone, child, target, shared, other})
            if (!viewport_.draws(id)) return fail(__LINE__);
        run("selection.put_away");
        // The part, what lies below it and its own target go. A target that another bone uses stays.
        if (viewport_.draws(bone) || viewport_.draws(child) || viewport_.draws(target) || !viewport_.draws(shared) ||
            !viewport_.draws(other)) return fail(__LINE__);
        if (project.revision() != revision || viewport_.selected_object() != bone || items_.at(bone)->isExpanded() ||
            !spoken(bone).endsWith(", away") || away_notice_->isHidden() || away_text_->text() != "Folder bone is away")
            return fail(__LINE__);
        QMenu row_menu;
        populate_hierarchy_menu(row_menu);
        if (!std::ranges::any_of(row_menu.actions(), [](const QAction* item) { return item->text() == "Bring Back"; }) ||
            std::ranges::any_of(row_menu.actions(), [](const QAction* item) { return item->text() == "Put Away"; }))
            return fail(__LINE__);
        // While a target is picked, everything shows.
        viewport_.show_put_away(true);
        if (!viewport_.draws(bone)) return fail(__LINE__);
        viewport_.show_put_away(false);
        // An edit of the project keeps the part away, and undo leaves it away.
        if (!project.execute(RenameObject{bone, "Renamed bone"})) return fail(__LINE__);
        refresh();
        if (viewport_.draws(bone) || away_text_->text() != "Renamed bone is away" || !project.undo()) return fail(__LINE__);
        refresh();
        if (viewport_.draws(bone)) return fail(__LINE__);
        run("selection.put_away");
        if (!viewport_.draws(bone) || !viewport_.draws(target) || !items_.at(bone)->isExpanded() || !away_notice_->isHidden() ||
            spoken(bone).contains("away")) return fail(__LINE__);
        // Below a part that is away, the key brings that part back.
        run("selection.put_away");
        select(child);
        run("selection.put_away");
        if (!viewport_.draws(bone) || !viewport_.put_away_roots().empty()) return fail(__LINE__);
        // A click on the word in the row brings it back.
        select(bone);
        run("selection.put_away");
        const auto* tree = static_cast<HierarchyTree*>(tree_);
        tree_->scrollToItem(items_.at(bone));
        const auto word = tree->away_rect(tree_->indexFromItem(items_.at(bone), 0)).center();
        for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent event(type, QPointF(word), QPointF(tree_->viewport()->mapToGlobal(word)), Qt::LeftButton,
                              type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(tree_->viewport(), &event);
        }
        if (!viewport_.draws(bone)) return fail(__LINE__);
        // Put Away Others leaves the part, what lies below it and the targets that move it.
        run("selection.put_away_others");
        if (!viewport_.draws(bone) || !viewport_.draws(child) || !viewport_.draws(target) || !viewport_.draws(shared) ||
            viewport_.draws(other)) return fail(__LINE__);
        run("selection.bring_back_all");
        if (!viewport_.draws(other) || !away_notice_->isHidden() || project.revision() <= revision) return fail(__LINE__);
        // A slot stands for its images.
        select(slot);
        run("selection.put_away");
        if (viewport_.put_away_roots() != std::set{slot}) return fail(__LINE__);
        run("selection.bring_back_all");
        return static_cast<bool>(project.undo());
    }

    bool exercise_hierarchy_folders() {
        const auto fail = [](int line) { qWarning() << "Hierarchy folder workflow failed" << line; return false; };
        viewport_.new_project();
        auto& project = viewport_.document();
        const auto made = project.execute(std::array<ProjectCommand, 5>{
            CreateObject{"Folder rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"First skin", rig_transaction_ref(0), {}, {}, SkinDefinition{}},
            CreateObject{"Folder bone", rig_transaction_ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Second skin", rig_transaction_ref(0), {}, {}, SkinDefinition{}},
            CreateObject{"Child bone", rig_transaction_ref(2), {}, {}, BoneDefinition{}}});
        if (!made) return fail(__LINE__);
        const auto& ids = made->created_objects;
        refresh();
        auto* rig = items_.at(ids[0]);
        const auto* folder = items_.at(ids[1])->parent();
        if (rig->childCount() != 2 || rig->child(0) != items_.at(ids[2]) || rig->child(1) != folder ||
            !is_folder(*folder) || folder != items_.at(ids[3])->parent() || folder->text(0) != "Skins (2)" ||
            folder->flags().testFlag(Qt::ItemIsSelectable) || logical_parent(*items_.at(ids[1])) != ids[0])
            return fail(__LINE__);
        const auto click = [this](QPoint at) {
            for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
                QMouseEvent event(type, QPointF(at), QPointF(tree_->viewport()->mapToGlobal(at)), Qt::LeftButton,
                                  type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
                QCoreApplication::sendEvent(tree_->viewport(), &event);
            }
        };
        // The eye hides one object in one undo step and leaves the selection alone.
        viewport_.select_object(ids[0]);
        refresh();
        tree_->expandAll();
        tree_->doItemsLayout();
        const auto revision = project.revision();
        const auto visible = [&] { return std::get<BoneDefinition>(project.object(ids[2])->rig).visible; };
        click({tree_->columnViewportPosition(eye_column) + tree_->columnWidth(eye_column) / 2,
               tree_->visualItemRect(items_.at(ids[2])).center().y()});
        if (visible() || project.revision() != revision + 1 || viewport_.selected_object() != ids[0] ||
            items_.at(ids[2])->toolTip(eye_column) != "Show") return fail(__LINE__);
        if (!project.undo() || !visible()) return fail(__LINE__);
        refresh();
        if (items_.at(ids[2])->toolTip(eye_column) != "Hide") return fail(__LINE__);
        // Clicking a folder selects no object and keeps the row menu away.
        click(tree_->visualItemRect(folder).center());
        if (viewport_.selected_objects().size() > 1 || (viewport_.selected_object() && viewport_.selected_object() != ids[0]))
            return fail(__LINE__);
        search_->setText("Second skin");
        if (folder->isHidden() || !folder->isExpanded() || !items_.at(ids[1])->isHidden() ||
            !items_.at(ids[2])->isHidden() || search_matches_ != std::vector{ids[3]}) return fail(__LINE__);
        search_->clear();
        // A folder disappears with its last row and returns with undo.
        if (!project.execute(std::array<ProjectCommand, 2>{DeleteObject{ids[1]}, DeleteObject{ids[3]}})) return fail(__LINE__);
        refresh();
        if (!folders_.empty() || rig->childCount() != 1) return fail(__LINE__);
        if (!project.undo()) return fail(__LINE__);
        refresh();
        if (folders_.size() != 1 || folders_.begin()->second->childCount() != 2 || rig->child(1) != folders_.begin()->second)
            return fail(__LINE__);
        // A new bone stays before the folders.
        if (!project.execute(CreateObject{"Later bone", ids[0], {}, {}, BoneDefinition{}})) return fail(__LINE__);
        refresh();
        if (rig->childCount() != 3 || rig->child(2) != folders_.begin()->second) return fail(__LINE__);
        const auto press = [this](const char* name) {
            auto* action = kind_filter_->findChild<QAction*>(QString::fromLatin1(name));
            if (action) action->trigger();
            return action != nullptr;
        };
        if (!press("dynamo.hierarchy.collapse") || rig->isExpanded() || !press("dynamo.hierarchy.expand") ||
            !rig->isExpanded() || !folders_.begin()->second->isExpanded()) return fail(__LINE__);
        // A slot with one image takes one row until its image is needed.
        const auto registered = project.execute(RegisterAsset{"single.png", {}});
        if (!registered) return fail(__LINE__);
        const auto picture = registered->created_assets.front();
        const auto art = project.execute(std::array<ProjectCommand, 5>{
            CreateObject{"Single slot", ids[2], {}, {}, SlotDefinition{.key = "one"}},
            CreateObject{"Only image", rig_transaction_ref(0), {}, picture, RegionDefinition{.dimensions = {4, 4}}},
            CreateObject{"Double slot", ids[2], {}, {}, SlotDefinition{.key = "two"}},
            CreateObject{"Image A", rig_transaction_ref(2), {}, picture, RegionDefinition{.dimensions = {4, 4}}},
            CreateObject{"Image B", rig_transaction_ref(2), {}, picture, RegionDefinition{.dimensions = {4, 4}}}});
        if (!art) {
            qWarning() << QString::fromStdString(art.error().detail);
            return fail(__LINE__);
        }
        const auto single = art->created_objects[0], image = art->created_objects[1], twin = art->created_objects[2];
        tree_->clearFocus();
        const auto select = [&](ObjectId id) {
            viewport_.select_object(id);
            refresh();
        };
        const auto open = [&](ObjectId slot) { return items_.at(slot)->isExpanded(); };
        select(ids[0]);
        if (!press("dynamo.hierarchy.expand") || open(single) || !open(twin) || !items_.at(ids[2])->isExpanded())
            return fail(__LINE__);
        // Selecting the image opens the row, and leaving it closes the row again.
        select(image);
        if (!open(single) || !items_.at(image)->isSelected()) return fail(__LINE__);
        select(single);
        if (!open(single)) return fail(__LINE__);
        select(ids[2]);
        if (open(single) || !open(twin)) return fail(__LINE__);
        // A slot that the user opened stays open.
        items_.at(single)->setExpanded(true);
        select(image);
        select(ids[2]);
        if (!open(single)) return fail(__LINE__);
        // A second image makes it an ordinary slot, which Expand all opens.
        const auto more = project.execute(CreateObject{"Second image", single, {}, picture, RegionDefinition{.dimensions = {4, 4}}});
        if (!more) return fail(__LINE__);
        refresh();
        if (!press("dynamo.hierarchy.collapse") || !press("dynamo.hierarchy.expand") || !open(single)) return fail(__LINE__);
        // Rows with the same name get a note, which follows a rename and undo.
        const auto twins = project.execute(std::array<ProjectCommand, 4>{
            CreateObject{"Arm", ids[0], {}, {}, BoneDefinition{}}, CreateObject{"Palm", rig_transaction_ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Arm Back", ids[0], {}, {}, BoneDefinition{}}, CreateObject{"Palm", rig_transaction_ref(2), {}, {}, BoneDefinition{}}});
        if (!twins) return fail(__LINE__);
        refresh();
        const auto note = [&](std::size_t row) { return items_.at(twins->created_objects[row])->data(0, note_role).toString(); };
        if (!note(0).isEmpty() || !note(1).isEmpty() || note(3) != "Back" ||
            items_.at(twins->created_objects[3])->data(0, Qt::AccessibleTextRole).toString() != "Palm, Bone, Back") return fail(__LINE__);
        if (!project.execute(RenameObject{twins->created_objects[2], "Arm Far"})) return fail(__LINE__);
        refresh();
        if (note(3) != "Far") return fail(__LINE__);
        if (!project.execute(RenameObject{twins->created_objects[3], "Hand"})) return fail(__LINE__);
        refresh();
        if (!note(3).isEmpty() || !project.undo()) return fail(__LINE__);
        refresh();
        if (note(3) != "Far") return fail(__LINE__);
        if (!exercise_put_away(ids[0], ids[2], ids[4], single) || !exercise_slot_section(ids[0], picture)) return fail(__LINE__);
        // Less room for the list keeps the selected row in view.
        tree_->expandAll();
        select(twins->created_objects[3]);
        const auto full = tree_->size();
        auto* last = items_.at(twins->created_objects[3]);
        tree_->resize(full.width(), tree_->visualItemRect(last).bottom() + 2 * tree_->frameWidth() + 4);
        tree_->resize(full.width(), tree_->visualItemRect(last).height() * 3);
        if (!tree_->viewport()->rect().contains(tree_->visualItemRect(last).center())) return fail(__LINE__);
        tree_->resize(full);
        // Escape empties the search and leaves the selection.
        search_->setText("Palm");
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(search_, &escape);
        if (!search_->text().isEmpty() || viewport_.selected_object() != twins->created_objects[3]) return fail(__LINE__);
        for (int step = 0; step < 2; ++step)
            if (!project.undo()) return fail(__LINE__);
        refresh();
        // A project opens with its single-image slots closed.
        if (!project.undo()) return fail(__LINE__);
        needs_rebuild_ = true;
        refresh();
        if (open(single)) return fail(__LINE__);
        qInfo("Hierarchy verified folders, the visibility eye, single-image slots, filtering and undo");
        return true;
    }

    /// Animate lists the rig of the open clip with its bones, constraints and controls. Search still finds everything.
    bool exercise_short_list() {
        const auto fail = [](int line) { qWarning() << "Short Animate list failed" << line; return false; };
        if (animating_() && !actions_.invoke("animation.mode")) return fail(__LINE__);
        viewport_.new_project();
        auto& project = viewport_.document();
        const auto pictures = project.execute(std::array<ProjectCommand, 2>{RegisterAsset{"one.png", {}}, RegisterAsset{"two.png", {}}});
        if (!pictures) return fail(__LINE__);
        const auto ref = [](std::size_t index) { return rig_transaction_ref(index); };
        const auto made = project.execute(std::array<ProjectCommand, 11>{
            CreateObject{"Actor", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Arm", ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Hand", ref(1), {}, {}, BoneDefinition{}},
            CreateObject{"Arm slot", ref(1), {}, {}, SlotDefinition{.key = "one"}},
            CreateObject{"Arm art", ref(3), {}, pictures->created_assets[0], RegionDefinition{.dimensions = {4, 4}}},
            CreateObject{"Actor skin", ref(0), {}, {}, SkinDefinition{false, {{ref(3), "one", ref(4)}}}},
            CreateObject{"Smile", ref(0), {}, {}, ControlDefinition{}},
            CreateObject{"Other", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Other bone", ref(7), {}, {}, BoneDefinition{}},
            CreateObject{"Actor link", {}, {}, {}, CharacterDefinition{ref(0), {}, {}}},
            CreateObject{"Hand rule", ref(0), {}, {}, ConstraintDefinition{.kind = ConstraintKind::transform, .bone = ref(2), .target = ref(1)}}});
        if (!made) return fail(__LINE__);
        const auto& ids = made->created_objects;
        const auto actor = ids[0], arm = ids[1], hand = ids[2], slot = ids[3], art = ids[4], skin = ids[5], control = ids[6],
                   other = ids[7], other_bone = ids[8], link = ids[9], rule = ids[10];
        const auto clip_of = [](ObjectId rig, ObjectId bone) {
            AnimationDefinition clip{rig, 48000, 24};
            clip.tracks = {{bone, AnimationChannel::rotation, {{1, 0, 0.0}}}};
            return clip;
        };
        const auto clips = project.execute(std::array<ProjectCommand, 2>{
            CreateObject{"Actor clip", {}, {}, {}, clip_of(actor, arm)},
            CreateObject{"Other clip", {}, {}, {}, clip_of(other, other_bone)}});
        if (!clips) return fail(__LINE__);
        const auto synchronize = [&] { property_animation_->refresh(); refresh(); };
        const auto listed = [&](std::vector<ObjectId> expected) {
            std::ranges::sort(expected);
            std::vector<ObjectId> shown;
            for (const auto& [id, item] : items_)
                if (const QTreeWidgetItem* row = item; true) {
                    while (row && !row->isHidden()) row = row->parent();
                    if (!row) shown.push_back(id);
                }
            std::ranges::sort(shown);
            return shown == expected;
        };
        const auto folder_shown = [&](ObjectId owner, int type) {
            const auto folder = folders_.find({owner, type});
            return folder != folders_.end() && !folder->second->isHidden();
        };
        std::vector<ObjectId> all(ids.begin(), ids.end());
        all.insert(all.end(), clips->created_objects.begin(), clips->created_objects.end());
        const std::vector short_rows{actor, arm, hand, control, rule};
        viewport_.select_object(slot);
        synchronize();
        if (!listed(all) || !images_folder() || images_folder()->isHidden()) return fail(__LINE__);
        items_.at(arm)->setExpanded(false);
        if (!actions_.invoke("animation.mode")) return fail(__LINE__);
        synchronize();
        // The slot stays selected without a row, and its closed bone does not open.
        if (!listed(short_rows) || !images_folder()->isHidden() || !folder_shown(actor, 0) || !folder_shown(actor, 1) ||
            folder_shown(actor, 2) || viewport_.selected_object() != slot || tree_->currentItem() || items_.at(arm)->isExpanded() ||
            !selection_notice_->isHidden()) return fail(__LINE__);
        viewport_.select_object(hand);
        synchronize();
        if (tree_->currentItem() != items_.at(hand) || !items_.at(arm)->isExpanded()) return fail(__LINE__);
        // Search and the type filter look through the whole project, and the short list returns after them.
        search_->setText("Arm art");
        if (items_.at(art)->isHidden() || items_.at(slot)->isHidden() || selection_notice_->isHidden()) return fail(__LINE__);
        search_->setText("Other bone");
        if (items_.at(other_bone)->isHidden() || items_.at(other)->isHidden()) return fail(__LINE__);
        search_->clear();
        kind_filter_->setCurrentText("Skin");
        if (items_.at(skin)->isHidden()) return fail(__LINE__);
        kind_filter_->setCurrentIndex(0);
        if (!listed(short_rows) || !selection_notice_->isHidden()) return fail(__LINE__);
        // New rows follow the same rule.
        const auto added = project.execute(std::array<ProjectCommand, 2>{
            CreateObject{"Late bone", hand, {}, {}, BoneDefinition{}}, CreateObject{"Late slot", hand, {}, {}, SlotDefinition{}}});
        if (!added) return fail(__LINE__);
        synchronize();
        auto with_late = short_rows;
        with_late.push_back(added->created_objects[0]);
        if (!listed(with_late) || !project.undo()) return fail(__LINE__);
        synchronize();
        // An open question shows everything, because the answer can be any row.
        pick_bar_->open_image("Pick an image.", [](AssetId) { return QString{}; });
        synchronize();
        if (!listed(all) || images_folder()->isHidden()) return fail(__LINE__);
        pick_bar_->cancel();
        synchronize();
        if (!listed(short_rows)) return fail(__LINE__);
        // The clip decides which rig is listed.
        for (int step = 0; step < 2 && short_list_rig_ != other; ++step) {
            if (!actions_.invoke("animation.next_clip")) return fail(__LINE__);
            synchronize();
        }
        if (!listed({other, other_bone})) return fail(__LINE__);
        // Other tabs list the whole project, with the selected row.
        viewport_.select_object(art);
        synchronize();
        if (!actions_.invoke("animation.mode")) return fail(__LINE__);
        synchronize();
        if (!listed(all) || tree_->currentItem() != items_.at(art) || items_.at(link)->isHidden() || images_folder()->isHidden())
            return fail(__LINE__);
        // A round trip with the same selection leaves the list where it was, even with the selected row out of view.
        std::vector<ProjectCommand> many;
        for (int i = 0; i < 200; ++i)
            many.emplace_back(CreateObject{"Row " + std::to_string(i), actor, {}, {}, BoneDefinition{}});
        const auto rows = project.execute(many);
        if (!rows) return fail(__LINE__);
        viewport_.select_object(arm);
        synchronize();
        tree_->expandAll();
        tree_->doItemsLayout();
        auto* scroll = tree_->verticalScrollBar();
        const auto place = scroll->maximum() / 2;
        scroll->setValue(place);
        if (place <= 0) return fail(__LINE__);
        for (int trip = 0; trip < 2; ++trip) {
            if (!actions_.invoke("animation.mode") || !short_list_rig_ || !actions_.invoke("animation.mode") || short_list_rig_ ||
                scroll->value() != place) return fail(__LINE__);
            synchronize();
            if (scroll->value() != place) return fail(__LINE__);
        }
        if (!actions_.invoke("animation.mode")) return fail(__LINE__);
        viewport_.select_object(rows->created_objects.back());
        synchronize();
        if (!actions_.invoke("animation.mode")) return fail(__LINE__);
        synchronize();
        if (!tree_->viewport()->rect().contains(tree_->visualItemRect(items_.at(rows->created_objects.back())).center()))
            return fail(__LINE__);
        qInfo("Short Animate list verified rows, folders, selection, search, new rows, questions, clips and the other tabs");
        return true;
    }

    /// The row under the pointer shows its parts on the character, and a part under the pointer lights its row.
    bool exercise_hover_link() {
        const auto fail = [](int line) { qWarning() << "Hierarchy hover link failed" << line; return false; };
        if (animating_() && !actions_.invoke("animation.mode")) return fail(__LINE__);
        viewport_.new_project();
        auto& project = viewport_.document();
        const auto picture = project.execute(RegisterAsset{"one.png", {}});
        if (!picture) return fail(__LINE__);
        const auto ref = [](std::size_t index) { return rig_transaction_ref(index); };
        const auto made = project.execute(std::array<ProjectCommand, 6>{
            CreateObject{"Actor", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Arm", ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Hand", ref(1), {}, {}, BoneDefinition{}},
            CreateObject{"Arm slot", ref(1), {}, {}, SlotDefinition{.key = "one"}},
            CreateObject{"Arm art", ref(3), {}, picture->created_assets[0], RegionDefinition{.dimensions = {4, 4}}},
            CreateObject{"Hand rule", ref(0), {}, {}, ConstraintDefinition{.kind = ConstraintKind::transform, .bone = ref(2), .target = ref(1)}}});
        if (!made) return fail(__LINE__);
        const auto& ids = made->created_objects;
        const auto arm = ids[1], hand = ids[2], slot = ids[3], art = ids[4], rule = ids[5];
        viewport_.select_object(hand);
        refresh();
        tree_->expandAll();
        tree_->doItemsLayout();
        const auto revision = project.revision();
        auto* tree = static_cast<HierarchyTree*>(tree_);
        const auto hover = [&](const QTreeWidgetItem* item) {
            const auto at = item ? QPointF(tree_->visualItemRect(item).center()) : QPointF(-1, -1);
            QHoverEvent event(item ? QEvent::HoverMove : QEvent::HoverLeave, at, tree_->viewport()->mapToGlobal(at), QPointF(-1, -1));
            QCoreApplication::sendEvent(tree_->viewport(), &event);
        };
        const auto shows = [&](std::vector<ObjectId> expected) {
            auto parts = viewport_.pointed_at();
            std::ranges::sort(parts);
            std::ranges::sort(expected);
            return parts == expected;
        };
        // The first row waits, the next ones follow at once, and nothing stays when the pointer leaves.
        tree_->scrollToItem(items_.at(arm));
        hover(items_.at(arm));
        if (!shows({}) || !point_delay_->isActive()) return fail(__LINE__);
        hover(nullptr);
        if (point_delay_->isActive() || !shows({})) return fail(__LINE__);
        hover(items_.at(arm));
        QEventLoop wait;
        QTimer::singleShot(300, &wait, &QEventLoop::quit);
        wait.exec();
        if (!shows({arm})) return fail(__LINE__);
        hover(items_.at(slot));
        if (!shows({art})) return fail(__LINE__);
        hover(items_.at(rule));
        if (!shows({arm, hand})) return fail(__LINE__);
        hover(folders_.at({ids[0], 0}));
        if (!shows({})) return fail(__LINE__);
        hover(nullptr);
        if (viewport_.selected_object() != hand || project.revision() != revision) return fail(__LINE__);
        // A closed or left out row lights the row above it, and the list neither opens nor scrolls.
        if (shown_row(art) != items_.at(art) || shown_row({})) return fail(__LINE__);
        items_.at(slot)->setExpanded(false);
        if (shown_row(art) != items_.at(slot)) return fail(__LINE__);
        items_.at(arm)->setExpanded(false);
        if (shown_row(art) != items_.at(arm) || items_.at(arm)->isExpanded()) return fail(__LINE__);
        items_.at(arm)->setExpanded(true);
        items_.at(slot)->setHidden(true);
        if (shown_row(art) != items_.at(arm)) return fail(__LINE__);
        items_.at(slot)->setHidden(false);
        const auto pixel = [&] {
            const auto row = tree_->visualItemRect(items_.at(arm));
            return tree_->viewport()->grab().toImage().pixelColor(
                static_cast<int>((tree_->viewport()->width() - 4) * tree_->devicePixelRatioF()),
                static_cast<int>(row.center().y() * tree_->devicePixelRatioF()));
        };
        const auto plain = pixel();
        tree->light(items_.at(arm));
        if (pixel() == plain) return fail(__LINE__);
        tree->light(nullptr);
        if (pixel() != plain) return fail(__LINE__);
        qInfo("Hierarchy hover link verified rows, slots, constraints, folders, the wait, closed rows and the light");
        return true;
    }

    bool exercise_mode_tree() {
        const auto fail = [](int line) { qWarning() << "Mode-aware Tree workflow failed" << line; return false; };
        // Establish native keyboard focus before creating the fixture document.
        if (!window_.isActiveWindow()) {
            QEventLoop activation;
            QObject::connect(qApp, &QApplication::focusChanged, &activation,
                [&](QWidget*, QWidget*) {
                    if (window_.isActiveWindow()) activation.quit();
                });
            QTimer::singleShot(2000, &activation, &QEventLoop::quit);
            window_.activateWindow();
            if (!window_.isActiveWindow()) activation.exec();
        }
        if (!window_.isActiveWindow()) {
            qWarning() << "Hierarchy fixture requires an active window" << QApplication::activeWindow();
            return fail(__LINE__);
        }
        viewport_.new_project();
        auto& project = viewport_.document();
        const auto rig = project.execute(std::array<ProjectCommand, 4>{
            CreateObject{"Tree rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Parent bone", rig_transaction_ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Tracked child", rig_transaction_ref(1), {}, {}, BoneDefinition{}},
            CreateObject{"Other parent", rig_transaction_ref(0), {}, {}, BoneDefinition{}}});
        if (!rig) return fail(__LINE__);
        const auto& ids = rig->created_objects;
        const auto parent = ids[1], bone = ids[2], other = ids[3];
        AnimationDefinition first{ids[0], 48000, 24};
        first.tracks = {{bone, AnimationChannel::translation_x, {{1, 0, 2.0}, {2, 2000, 12.0}}},
                        {bone, AnimationChannel::rotation, {{3, 0, 0.0}}}};
        AnimationDefinition second{ids[0], 48000, 24};
        second.tracks = {{parent, AnimationChannel::translation_y, {{1, 0, 5.0}}}};
        const auto assets = project.execute(std::array<ProjectCommand, 4>{
            CreateObject{"First clip", {}, {}, {}, first},
            CreateObject{"Second clip", {}, {}, {}, second},
            CreateObject{"First linked character", {}, {}, {}, CharacterDefinition{ids[0], {}, {}}},
            CreateObject{"Second linked character", {}, {}, {}, CharacterDefinition{ids[0], {}, {}}}});
        if (!assets || !property_animation_) return fail(__LINE__);
        const auto& created = assets->created_objects;
        const auto synchronize = [&] { property_animation_->refresh(); refresh(); };
        viewport_.preview_character(created[2]);
        synchronize();
        auto* row = items_.at(bone);
        auto* parent_row = items_.at(parent);
        parent_row->setExpanded(true);
        tree_->setCurrentItem(parent_row);
        row->setSelected(true);
        const auto expected = std::array{parent, bone};
        auto* hierarchy_dock = window_.findChild<QDockWidget*>("hierarchy");
        if (!hierarchy_dock) return fail(__LINE__);
        const auto readable_columns = [&](bool animate) {
            const auto previous_width = hierarchy_dock->width();
            window_.resizeDocks({hierarchy_dock}, {160}, Qt::Horizontal);
            QCoreApplication::processEvents();
            const auto* header = tree_->header();
            const auto name = header->sectionSize(0);
            const auto eye = header->sectionSize(eye_column);
            const auto name_rect = tree_->visualItemRect(row);
            const bool readable = header->sectionResizeMode(0) == QHeaderView::Stretch &&
                tree_->isColumnHidden(1) && row->toolTip(0).startsWith(row->text(1)) && !row->icon(0).isNull() &&
                header->visualIndex(eye_column) == 0 && header->count() == 3 && name >= 120 && eye == 24 &&
                tree_->minimumWidth() >= 120 + eye + tree_->verticalScrollBar()->sizeHint().width() +
                    2 * tree_->frameWidth() &&
                name_rect.isValid() && name_rect.left() < eye + name;
            qInfo() << "Native Rig Hierarchy columns" << (animate ? "Animate" : "Setup")
                    << "Name" << name << "Eye" << eye
                    << "dock" << hierarchy_dock->width() << "minimum" << tree_->minimumWidth()
                    << "nested item x" << name_rect.left();
            window_.resizeDocks({hierarchy_dock}, {previous_width}, Qt::Horizontal);
            return readable;
        };
        // The channels with keys of an object, at the playhead and in the whole clip.
        using KeyCount = std::pair<std::size_t, std::size_t>;
        const auto keys = [&](ObjectId object) {
            const auto count = [&](const TreeKeyState::Rows& rows) {
                const auto found = rows.find(object);
                return found == rows.end() ? std::size_t{} : found->second.size();
            };
            return KeyCount{count(tree_keys_.at(tree_key_tick_)), count(tree_keys_.authored())};
        };
        const auto active = [&](ObjectId clip) { return tree_clip_ && tree_clip_->id() == clip; };
        if (!std::ranges::equal(viewport_.selected_objects(), expected) ||
            !readable_columns(false)) return fail(__LINE__);
        const auto selection_context = [&](bool animate, ObjectId character) {
            const bool viewport_matches = viewport_.selected_object() == parent &&
                std::ranges::equal(viewport_.selected_objects(), expected);
            const bool hierarchy_matches = tree_->currentItem() == parent_row &&
                parent_row->isSelected() && row->isSelected() &&
                std::cmp_equal(tree_->selectedItems().size(), expected.size());
            const bool inspector_matches = inspected_ == parent &&
                std::ranges::equal(inspected_objects_, expected) && inspector_character_ == character &&
                inspector_animate_ == animate &&
                inspector_->text() == QStringLiteral("2 objects selected");
            if (!viewport_matches || !hierarchy_matches || !inspector_matches ||
                viewport_.previewed_character() != character || animating_() != animate) {
                qWarning() << "Hierarchy mode selection mismatch"
                           << "Animate" << animate << "Viewport" << viewport_matches
                           << "Hierarchy" << hierarchy_matches << "Inspector" << inspector_matches
                           << "linked character preserved" << (viewport_.previewed_character() == character);
                return false;
            }
            qInfo() << "Native linked multi-selection primary agrees across Viewport, Hierarchy and Inspector"
                    << (animate ? "Animate" : "Setup") << "character" << character.sequence;
            return true;
        };
        if (!selection_context(false, created[2])) return fail(__LINE__);
        const auto reveal_check = [&] {
            const auto stamp = project.revision();
            const auto history = project.history_usage();
            const auto dirty = project.dirty();
            search_->setText("Tracked child");
            if (selection_visibility_->accessibleName() != "2 objects selected · 0 hidden by filters" ||
                !selection_notice_->isHidden()) return false;
            search_->setText("Parent bone");
            if (selection_visibility_->accessibleName() != "2 objects selected · 1 hidden by filters" ||
                selection_notice_->isHidden() || selection_visibility_->text() != "1 of 2 selected not in list") return false;
            search_->clear();
            kind_filter_->setCurrentText("Slot");
            if (selection_visibility_->accessibleName() != "2 objects selected · 2 hidden by filters") return false;
            kind_filter_->setCurrentIndex(0);
            search_->setText("No matching selected row");
            if (selection_visibility_->accessibleName() != "2 objects selected · 2 hidden by filters" ||
                selection_visibility_->text() != "Selection not in list" || !await_hierarchy_focus()) return false;
            reveal_selection_->setFocus(Qt::TabFocusReason);
            if (!reveal_selection_->hasFocus()) return false;
            QKeyEvent press(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
            QKeyEvent release(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
            QApplication::sendEvent(reveal_selection_, &press);
            QApplication::sendEvent(reveal_selection_, &release);
            const auto check = [](bool pass, const char* name) {
                if (!pass) qWarning() << "Reveal Selection first failed check:" << name
                    << "active window" << QApplication::activeWindow()
                    << "focus widget" << QApplication::focusWidget();
                return pass;
            };
            return check(search_->text().isEmpty(), "search cleared") &&
                check(kind_filter_->currentIndex() == 0, "kind cleared") &&
                check(!row->isHidden() && !parent_row->isHidden() && parent_row->isExpanded(), "rows visible") &&
                check(tree_->currentItem() == parent_row, "primary row") &&
                check(tree_->hasFocus(), "tree keyboard focus") &&
                check(row->isSelected() && parent_row->isSelected() && tree_->selectedItems().size() == 2, "tree selection") &&
                check(std::ranges::equal(viewport_.selected_objects(), expected), "ordered viewport selection") &&
                check(selection_notice_->isHidden() && reveal_selection_->accessibleName() == "Reveal Selection", "visibility count") &&
                check(project.revision() == stamp && project.dirty() == dirty, "document state") &&
                check(project.history_usage().undo_entries == history.undo_entries &&
                      project.history_usage().redo_entries == history.redo_entries, "history");
        };
        if (!reveal_check()) return fail(__LINE__);
        qInfo("Native Hierarchy Reveal Selection preserves Setup selection and history");
        if (!actions_.invoke("animation.mode")) return fail(__LINE__);
        synchronize();
        if (!selection_context(true, created[2]) || !reveal_check()) return fail(__LINE__);
        qInfo("Native Hierarchy Reveal Selection preserves Animate selection and history");
        if (!readable_columns(true) || keys(bone) != KeyCount{2, 2} || !active(created[0]) || tree_->currentItem() != parent_row ||
            !std::ranges::equal(viewport_.selected_objects(), expected) || !parent_row->isExpanded())
            return fail(__LINE__);
        if (!actions_.invoke("animation.next_frame")) return fail(__LINE__);
        synchronize();
        if (keys(bone) != KeyCount{1, 2} || items_.at(bone) != row) return fail(__LINE__);
        search_->setText("Other parent");
        if (!row->isHidden() || !std::ranges::equal(viewport_.selected_objects(), expected)) return fail(__LINE__);
        const EditAnimationKeys edit{created[0], {
            {bone, AnimationChannel::translation_x, 2, AnimationKey{2, 4000, 13.0}},
            {bone, AnimationChannel::rotation, 3, std::nullopt},
            {bone, AnimationChannel::translation_y, 4, AnimationKey{4, 2000, 7.0}}}};
        if (!project.execute(edit)) return fail(__LINE__);
        synchronize();
        const auto rotation = [&] { return std::ranges::contains(tree_keys_.authored().at(bone), AnimationChannel::rotation); };
        if (keys(bone) != KeyCount{1, 2} || rotation() || !project.undo())
            return fail(__LINE__);
        synchronize();
        if (!rotation() || !project.redo()) return fail(__LINE__);
        synchronize();
        if (rotation()) return fail(__LINE__);
        search_->clear();
        viewport_.preview_character(created[3]);
        viewport_.select_objects({parent, bone});
        if (!actions_.invoke("animation.next_clip")) return fail(__LINE__);
        synchronize();
        if (keys(bone).second || keys(parent) != KeyCount{1, 1} || !active(created[1]) || viewport_.previewed_character() != created[3] ||
            !std::ranges::equal(viewport_.selected_objects(), expected))
            return fail(__LINE__);
        const auto parent_transform = viewport_.authoring_transform(parent);
        const auto child_transform = viewport_.authoring_transform(bone);
        if (!parent_transform || !child_transform ||
            parent_transform->translation.y != 5.0 || child_transform->translation.x != 0.0)
            return fail(__LINE__);
        qInfo("Native Hierarchy Inspector reads the new character and clip before viewport draw");
        if (!selection_context(true, created[3])) return fail(__LINE__);
        if (!actions_.invoke("animation.mode")) return fail(__LINE__);
        synchronize();
        if (!selection_context(false, created[3])) return fail(__LINE__);
        const auto temporary = project.execute(CreateObject{"Temporary Tree node", other, {}, {}, BoneDefinition{}});
        if (!temporary) return fail(__LINE__);
        const auto added = temporary->created_objects.front();
        if (!items_.contains(added) || !project.execute(ReparentObject{bone, other, ReparentMode::preserve_world}) ||
            items_.at(bone) != row || row->parent() != items_.at(other) ||
            !project.execute(DeleteObject{added}) || items_.contains(added))
            return fail(__LINE__);
        synchronize();
        if (!row->isSelected() || tree_->currentItem() != parent_row ||
            !std::ranges::equal(viewport_.selected_objects(), expected)) return fail(__LINE__);
        QTemporaryDir fixture;
        const auto path = fixture.filePath("tree.dynamo");
        if (!fixture.isValid() || !viewport_.save_project(path) || !viewport_.open_project(path))
            return fail(__LINE__);
        synchronize();
        if (items_.at(bone)->parent() != items_.at(other) || !actions_.invoke("animation.mode"))
            return fail(__LINE__);
        synchronize();
        if (keys(bone) != KeyCount{1, 2} || !actions_.invoke("animation.mode"))
            return fail(__LINE__);
        qInfo("Native mode-aware Tree verified clip and key edits, linked selection, filtering and reopen");
        if (!exercise_short_list() || !exercise_hover_link()) return fail(__LINE__);
        if (qEnvironmentVariableIsSet("DYNAMO_MEASURE_LARGE_RIG") && !measure_large_rig()) return fail(__LINE__);
        return !qEnvironmentVariableIsSet("DYNAMO_MEASURE_TREE_KEYS") || measure_tree_keys();
    }

    bool exercise_contextual_inspector() {
        const auto fail = [](int line) { qWarning() << "Contextual Inspector failed" << line; return false; };
        viewport_.new_project();
        auto& project = viewport_.document();
        const auto entities = project.execute(std::array<ProjectCommand, 5>{
            CreateObject{"Context rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Context bone", rig_transaction_ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Context control", rig_transaction_ref(0), {}, {}, ControlDefinition{}},
            CreateObject{"Context character", {}, {}, {}, CharacterDefinition{rig_transaction_ref(0), {}, {}}},
            CreateObject{"Peer character", {}, {}, {}, CharacterDefinition{rig_transaction_ref(0), {}, {}}}});
        if (!entities || !property_animation_) return fail(__LINE__);
        const auto& ids = entities->created_objects;
        const auto bone = ids[1], control = ids[2], character = ids[3];
        const auto peer_before = project.object(ids[4]), master_before = project.object(control);
        AnimationDefinition clip{ids[0], 48000, 24};
        clip.tracks = {{control, AnimationChannel::control_value, {{1, 0, 0.25}, {2, 2000, 0.5}}}};
        const auto created = project.execute(CreateObject{"Context clip", {}, {}, {}, clip});
        if (!created) return fail(__LINE__);
        const auto clip_id = created->created_objects.front();
        property_animation_->refresh();
        viewport_.preview_character(character);
        viewport_.set_pose_mode(true);
        viewport_.select_object(control);
        refresh();
        if (inspector_context_->text() != "Rig Control" || property_selector_->currentText() != "Control value" ||
            property_value_label_->text() != "Inherited" || !property_input_->isEnabled() ||
            !transform_group_->isHidden()) return fail(__LINE__);
        property_number_->setValue(0.4);
        QMetaObject::invokeMethod(property_number_, "editingFinished", Qt::DirectConnection);
        if (std::get<CharacterDefinition>(project.object(character)->rig).controls.at(control) != 0.4 ||
            property_value_label_->text() != "Override") return fail(__LINE__);
        property_reset_->click();
        const auto inherited = project.object(character);
        if (!inherited || !std::get<CharacterDefinition>(inherited->rig).controls.empty() ||
            !actions_.invoke("animation.mode")) return fail(__LINE__);
        property_animation_->refresh();
        refresh();
        if (property_group_->title() != "Keyable Properties" || !property_input_->isEnabled() ||
            property_selector_->findText("Control minimum") >= 0 || !property_reset_->isHidden() ||
            !property_value_label_->text().endsWith(QStringLiteral("◆"))) return fail(__LINE__);
        auto* label = property_value_label_;
        const auto send = [&](QEvent::Type type, int dx, Qt::MouseButton button, Qt::MouseButtons buttons) {
            const auto point = label->rect().center() + QPoint(dx, 0);
            QMouseEvent event(type, point, label->mapToGlobal(point), button, buttons, {});
            QCoreApplication::sendEvent(label, &event);
        };
        const auto before = project.revision();
        send(QEvent::MouseButtonPress, 0, Qt::LeftButton, Qt::LeftButton);
        send(QEvent::MouseMove, 10, Qt::NoButton, Qt::LeftButton);
        if (!property_scrub_) return fail(__LINE__);
        QFocusEvent focus_out(QEvent::FocusOut);
        QCoreApplication::sendEvent(label, &focus_out);
        send(QEvent::MouseButtonRelease, 10, Qt::LeftButton, {});
        if (property_scrub_ || project.revision() != before || property_number_->value() != 0.25)
            return fail(__LINE__);
        auto* const property_model = property_selector_->model();
        int resets = 0;
        const auto spy = QObject::connect(property_model, &QAbstractItemModel::rowsRemoved, tree_,
                                          [&] { ++resets; });
        if (!actions_.invoke("animation.next_frame")) return fail(__LINE__);
        refresh();
        QObject::disconnect(spy);
        if (resets != 0 || property_number_->value() != 0.5 ||
            !property_value_label_->text().endsWith(QStringLiteral("◆"))) return fail(__LINE__);
        property_number_->setValue(0.65);
        QMetaObject::invokeMethod(property_number_, "editingFinished", Qt::DirectConnection);
        if (project.revision() == before && !actions_.invoke("animation.key_edited")) return fail(__LINE__);
        if (project.revision() != before + 1 || project.object(character) != inherited ||
            project.object(ids[4]) != peer_before || project.object(control) != master_before ||
            !project.undo() || std::get<AnimationDefinition>(project.object(clip_id)->rig).tracks != clip.tracks ||
            !project.redo()) return fail(__LINE__);
        property_animation_->refresh();
        viewport_.select_object(clip_id);
        refresh();
        if (inspector_context_->text() != "Animation Clip" || !inspector_->text().contains("Active clip") ||
            !inspector_->text().contains("2 keys") || !actions_.invoke("animation.mode")) return fail(__LINE__);
        viewport_.set_pose_mode(false);
        viewport_.preview_character({});
        viewport_.select_object(bone);
        refresh();
        if (inspector_context_->text() != "Bone" || transform_group_->isHidden() || !name_->isEnabled())
            return fail(__LINE__);
        const auto bone_before = project.object(bone);
        numeric_[0]->setValue(40);
        viewport_.select_object(control);
        QMetaObject::invokeMethod(numeric_[0], "editingFinished", Qt::DirectConnection);
        if (project.object(bone) != bone_before || !project.execute(DeleteObject{bone})) return fail(__LINE__);
        viewport_.select_object(bone);
        refresh();
        if (name_->isEnabled() || !transform_group_->isHidden() || property_input_->isEnabled())
            return fail(__LINE__);
        qInfo("Contextual Inspector verified ownership, keyable mode, focus cancellation and stale selection");
        return !qEnvironmentVariableIsSet("DYNAMO_MEASURE_CONTEXT_INSPECTOR") || measure_context_inspector(ids[0], control);
    }

    bool exercise_bone_creation() {
        auto& project = viewport_.document();
        ObjectId parent;
        for (const auto id : project.traversal()) {
            const auto candidate = project.object(id);
            if (candidate && std::holds_alternative<BoneDefinition>(candidate->rig)) { parent = id; break; }
        }
        const auto record = project.object(parent);
        if (!record) return false;
        viewport_.select_object(parent);
        refresh();
        const auto revision = project.revision();
        // Escape keeps the suggested name of the new bone.
        const auto suggested = new_bone_name(project, parent);
        if (!actions_.invoke("rig.bone_create") || project.revision() != revision + 1 || !answer_row_name({}) ||
            project.revision() != revision + 1 || project.object(viewport_.selected_object())->name != suggested ||
            !project.undo()) return false;
        viewport_.select_object(parent);
        refresh();
        const auto before_child = project.revision();
        if (!actions_.invoke("rig.bone_create") || !answer_row_name("Native child bone") ||
            project.revision() != before_child + 2) return false;
        const auto child = viewport_.selected_object();
        const auto created = project.object(child);
        if (!created || created->parent != parent || created->name != "Native child bone" ||
            created->local.translation.x != std::get<BoneDefinition>(record->rig).length ||
            !std::holds_alternative<BoneDefinition>(created->rig) ||
            !project.undo() || !project.undo() || project.object(child) || !project.redo() || !project.redo() ||
            project.object(child) != created)
            return false;
        qInfo("Bone creation verified the name field, parent tip placement and undo/redo");
        window_.centralWidget()->setFocus(Qt::OtherFocusReason);
        return viewport_.exercise_bone_tool();
    }

    bool exercise_continuous_pose(bool linked, bool auto_key = false) {
        viewport_.prepare_authoring_frame();
        inspected_revision_ = 0;
        refresh();
        auto& project = viewport_.document();
        const auto id = viewport_.selected_object();
        const auto setup = project.object(id);
        const auto character = viewport_.previewed_character();
        const auto inherited = project.object(character);
        const auto revision = project.revision();
        const auto initial = viewport_.authoring_transform(id);
        if (!initial || !numeric_[0]->isEnabled() || viewport_.selected_objects().size() != 2) return false;
        auto* label = scrub_labels_[0];
        const QPoint origin = label->rect().center();
        const auto send = [&](QEvent::Type type, QPoint offset, Qt::MouseButton button, Qt::MouseButtons held) {
            const auto point = origin + offset;
            QMouseEvent event(type, point, label->mapToGlobal(point), button, held, Qt::NoModifier);
            QCoreApplication::sendEvent(label, &event);
        };
        const auto drag = [&] {
            send(QEvent::MouseButtonPress, {}, Qt::LeftButton, Qt::LeftButton);
            send(QEvent::MouseMove, {7, 0}, Qt::NoButton, Qt::LeftButton);
            const auto preview = viewport_.authoring_transform(id);
            return numeric_scrub_.has_value() && project.revision() == revision && preview &&
                   std::abs(preview->translation.x - initial->translation.x - 7) < 1e-5;
        };
        if (!drag()) {
            qWarning() << "Pose scrub preview failed" << linked << numeric_scrub_.has_value()
                       << numeric_[0]->value() << initial->translation.x
                       << viewport_.authoring_transform(id).value_or(Transform2D{}).translation.x;
            return false;
        }
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(label, &escape);
        if (numeric_scrub_ || viewport_.authoring_transform(id) != initial ||
            project.revision() != revision || !drag()) {
            qWarning() << "Pose scrub cancellation failed" << linked << numeric_scrub_.has_value()
                       << numeric_[0]->value() << initial->translation.x
                       << viewport_.authoring_transform(id).value_or(Transform2D{}).translation.x;
            return false;
        }
        send(QEvent::MouseButtonRelease, {7, 0}, Qt::LeftButton, Qt::NoButton);
        if (project.object(id) != setup) return false;
        if (linked) {
            const auto edited = project.object(character);
            if (!edited || edited == inherited || project.revision() != revision + 1 ||
                !project.undo() || project.object(character) != inherited ||
                !project.redo() || project.object(character) != edited || !project.undo()) return false;
        } else {
            if ((!auto_key && (project.revision() != revision || !actions_.invoke("animation.key_edited"))) ||
                project.revision() != revision + 1 || !project.undo() || !project.redo()) {
                qWarning() << "Unkeyed scrub did not commit via Key Edited" << project.revision() << revision;
                return false;
            }
        }
        qInfo() << "Continuous numeric pose preview, Escape and history verified, linked:" << linked;
        return true;
    }

    bool exercise_animate_numbers() {
        if (!animating_() || viewport_.selected_objects().size() != 2) return false;
        refresh();
        auto& project = viewport_.document();
        const auto id = viewport_.selected_object();
        const auto setup = project.object(id)->local;
        const auto revision = project.revision();
        if (!numeric_[0]->isEnabled()) return false;
        const auto set_x = [this](double value) {
            numeric_[0]->setValue(value);
            QMetaObject::invokeMethod(numeric_[0], "editingFinished", Qt::DirectConnection);
        };
        const auto x = numeric_[0]->value() + 2;
        set_x(x);
        if (project.revision() != revision + 1 || project.object(id)->local != setup) return false;
        if (!actions_.invoke("animation.auto_key")) return false;
        set_x(x + 2);
        if (project.revision() != revision + 1 || !viewport_.authoring_transform(id) ||
            std::abs(viewport_.authoring_transform(id)->translation.x - (x + 2)) > 1e-6 ||
            !key_edited_->isEnabled())
            return false;
        key_edited_->click();
        refresh();
        if (project.revision() != revision + 2 || !scrub_labels_[0]->text().endsWith(QStringLiteral("◆")) ||
            !project.undo() || !project.redo())
            return false;
        qInfo("Animate numeric group edit verified Auto Key, unkeyed pose, Inspector key button and indicator");
        if (!exercise_continuous_pose(false) || !actions_.invoke("animation.auto_key") ||
            !exercise_continuous_pose(false, true)) return false;
        auto rig = id;
        for (auto record = project.object(rig); record && record->parent; record = project.object(rig))
            rig = record->parent;
        for (const auto candidate : project.children(rig)) {
            const auto record = project.object(candidate);
            const auto* constraint = record ? std::get_if<ConstraintDefinition>(&record->rig) : nullptr;
            if (!constraint) continue;
            viewport_.select_object(candidate);
            refresh();
            property_selector_->setCurrentText("Constraint mix");
            if (property_selector_->currentText() != "Constraint mix") return false;
            const auto previous = project.revision();
            property_number_->setValue(0.625);
            QMetaObject::invokeMethod(property_number_, "editingFinished", Qt::DirectConnection);
            if (project.revision() != previous + 1 ||
                !keyed_here_(candidate, AnimationChannel::constraint_mix) ||
                project.object(candidate) != record || !project.undo() || !project.redo()) return false;
            qInfo("Inspector Animate constraint channel verified Auto Key and unchanged Setup");
            return true;
        }
        return false;
    }

    bool exercise_inherited_properties() {
        const auto fail = [](int line) { qWarning() << "Inherited property check failed" << line; return false; };
        auto& project = viewport_.document();
        const auto target = viewport_.selected_object();
        const auto master = viewport_.inspector_source(target);
        const auto character = project.object(viewport_.previewed_character());
        if (!master || !character) return fail(__LINE__);
        auto overrides = std::get<CharacterDefinition>(character->rig);
        QFile source;
        QByteArray source_bytes;
        if (overrides.external) {
            const auto asset = project.asset(character->asset);
            if (!asset) return fail(__LINE__);
            source.setFileName(QDir(QFileInfo(viewport_.project_path()).absolutePath())
                                   .filePath(QString::fromStdString(asset->path)));
            if (!source.open(QIODevice::ReadOnly)) return fail(__LINE__);
            source_bytes = source.readAll();
            source.close();
        }
        overrides.bones[target].setup = master->local;
        if (!project.execute(UpdateRig{character->id, overrides})) return fail(__LINE__);
        viewport_.select_object(target);
        refresh();
        if (!bone_rows_->editor("bone.length") || bone_rows_->reset_button("bone.length") ||
            bone_rows_->editor("bone.inheritance")) return fail(__LINE__);
        const auto revision = project.revision();
        viewport_.prepare_authoring_frame();
        const auto original_tip = viewport_.inspector_bone_tip(target);
        auto* label = bone_rows_->label("bone.length");
        const auto pointer = [&](QEvent::Type type, int dx, Qt::MouseButton button, Qt::MouseButtons held) {
            const auto point = label->rect().center() + QPoint(dx, 0);
            QMouseEvent event(type, point, label->mapToGlobal(point), button, held, {});
            QCoreApplication::sendEvent(label, &event);
        };
        const auto drag = [&] {
            pointer(QEvent::MouseButtonPress, 0, Qt::LeftButton, Qt::LeftButton);
            pointer(QEvent::MouseMove, 700, Qt::NoButton, Qt::LeftButton);
            return property_scrub_ && project.revision() == revision &&
                   viewport_.inspector_bone_tip(target) != original_tip;
        };
        if (!original_tip || !drag()) return fail(__LINE__);
        QKeyEvent cancel(QEvent::KeyPress, Qt::Key_Escape, {});
        QCoreApplication::sendEvent(label, &cancel);
        if (viewport_.inspector_bone_tip(target) != original_tip || project.revision() != revision || !drag())
            return fail(__LINE__);
        const auto preview_tip = viewport_.inspector_bone_tip(target);
        pointer(QEvent::MouseButtonRelease, 700, Qt::LeftButton, {});
        viewport_.prepare_authoring_frame();
        if (viewport_.inspector_bone_tip(target) != preview_tip) return fail(__LINE__);
        const auto changed = project.object(character->id);
        if (!changed || project.revision() != revision + 1 || viewport_.inspector_source(target) != master ||
            !std::get<CharacterDefinition>(changed->rig).bones.at(target).length) return fail(__LINE__);
        refresh();
        auto* inherit = bone_rows_->reset_button("bone.length");
        if (!inherit || !bone_rows_->label("bone.length")->text().contains("override")) return fail(__LINE__);
        inherit->click();
        const auto reset = project.object(character->id);
        if (!reset || std::get<CharacterDefinition>(reset->rig) != overrides ||
            project.revision() != revision + 2 || !project.undo() ||
            project.object(character->id) != changed || !project.redo() || project.object(character->id) != reset)
            return fail(__LINE__);
        if (!source_bytes.isEmpty()) {
            if (!source.open(QIODevice::ReadOnly) || source.readAll() != source_bytes) return fail(__LINE__);
            qInfo("External pinned source bytes survived Inspector override and history");
        }
        qInfo("Inspector inherited length reset retained the unrelated character transform override");
        return true;
    }

    /// Reports the transform values of the selection now and whenever the Inspector shows new ones.
    void on_transform_state(std::function<void(const TransformState&)> callback) {
        transform_state_changed_ = std::move(callback);
        publish_transform_state();
    }
    /// Edits one transform value of the tool strip. X and Y are world positions while the strip shows them.
    void edit_transform_value(TransformField field, double value) {
        if (auto target = displayed_target()) {
            if (field != TransformField::x && field != TransformField::y) return;
            (field == TransformField::x ? target->x : target->y) = value;
            viewport_.move_target(inspected_objects_.front(), *target);
            inspected_revision_ = 0;
            return refresh();
        }
        if (field == TransformField::x || field == TransformField::y)
            if (const auto world = displayed_world_positions(); !world.empty())
                return edit_world_position(field, value, world);
        const auto index = transform_numeric(field);
        {
            const QSignalBlocker block(numeric_[index]);
            numeric_[index]->setPrefix({});
            numeric_[index]->setValue(value);
        }
        edit_number(index, true);
        inspected_revision_ = 0;
        refresh();
    }
    /// Keys these values of the selection at the playhead in one undo step.
    void key_transform_values(std::span<const TransformField> fields) {
        if (!animating_() || !property_animation_) return;
        std::vector<std::pair<ObjectId, AnimationChannel>> channels;
        const bool target = displayed_target().has_value();
        for (const auto id : viewport_.selected_objects())
            for (const auto field : fields)
                if (target) channels.emplace_back(id, target_channel(field));
                else channels.emplace_back(id, transform_channels[transform_numeric(field)]);
        if (channels.empty()) return;
        static_cast<void>(property_animation_->key_channels(channels));
        inspected_revision_ = 0;
        refresh();
    }

    void use_animation_panel(AnimationPanel& panel) {
        property_animation_ = &panel;
        // Selected keys and events come before the selected object.
        auto* layout = static_cast<QVBoxLayout*>(inspector_context_->parentWidget()->layout());
        layout->insertWidget(0, panel.event_section());
        layout->insertWidget(0, panel.key_section());
    }

    bool exercise_property_editors() {
        const auto fail = [](int line) { qWarning() << "Inspector property workflow failed" << line; return false; };
        auto& project = viewport_.document();
        ObjectId slot, constraint;
        for (const auto id : project.traversal()) {
            const auto row = project.object(id);
            if (!slot && row && std::holds_alternative<SlotDefinition>(row->rig)) slot = id;
            if (!constraint && row && std::holds_alternative<ConstraintDefinition>(row->rig)) constraint = id;
        }
        if (!slot || !constraint) return fail(__LINE__);
        const auto assets = project.execute(std::vector<ProjectCommand>{{RegisterAsset{"first.png", {}}}, {RegisterAsset{"second.png", {}}}});
        if (!assets || assets->created_assets.size() != 2) return fail(__LINE__);
        const auto first = assets->created_assets.front(), second = assets->created_assets.back();
        const auto created = project.execute(CreateObject{"Inspector color fixture", slot, {}, first, RegionDefinition{}});
        if (!created) return fail(__LINE__);
        const auto region = created->created_objects.front();
        const auto show_property = [&](ObjectId id, const char* label) {
            viewport_.select_object(id);
            refresh();
            property_selector_->setCurrentText(QString::fromLatin1(label));
            return property_selector_->currentText() == QString::fromLatin1(label);
        };
        if (!show_property(region, "Image asset")) return fail(__LINE__);
        const auto asset_row = std::ranges::find(property_assets_, second);
        if (asset_row == property_assets_.end()) return fail(__LINE__);
        QMetaObject::invokeMethod(property_choice_, "activated", Qt::DirectConnection,
                                  static_cast<int>(asset_row - property_assets_.begin()));
        if (project.object(region)->asset != second || !project.undo() || project.object(region)->asset != first ||
            !project.redo() || project.object(region)->asset != second) return fail(__LINE__);
        if (!show_property(region, "Tint")) return fail(__LINE__);
        const QColor test_color(32, 95, 207, 255);
        QTimer::singleShot(0, &window_, [test_color] {
            if (auto* dialog = qobject_cast<QColorDialog*>(QApplication::activeModalWidget())) {
                dialog->setCurrentColor(test_color);
                dialog->accept();
            }
        });
        property_color_->click();
        const auto tint = std::get<RegionDefinition>(project.object(region)->rig).tint;
        if (std::abs(tint[0] - test_color.redF()) > 1e-5) return fail(__LINE__);
        property_reset_->click();
        if (std::get<RegionDefinition>(project.object(region)->rig).tint != RegionDefinition{}.tint) return fail(__LINE__);
        if (!show_property(constraint, "Constraint mix")) return fail(__LINE__);
        const auto before = project.object(constraint);
        const auto revision = project.revision();
        auto* label = window_.findChild<QLabel*>("dynamo.inspector.property-scrub");
        if (!label) return fail(__LINE__);
        const auto start = label->rect().center();
        const auto pointer = [&](QEvent::Type type, int dx, Qt::MouseButton button, Qt::MouseButtons buttons) {
            const QPoint p = start + QPoint(dx, 0);
            QMouseEvent event(type, p, label->mapToGlobal(p), button, buttons, {});
            QCoreApplication::sendEvent(label, &event);
        };
        const auto drag = [&] {
            pointer(QEvent::MouseButtonPress, 0, Qt::LeftButton, Qt::LeftButton);
            pointer(QEvent::MouseMove, -25, Qt::NoButton, Qt::LeftButton);
            return property_scrub_.has_value() && project.revision() == revision;
        };
        if (!drag()) return fail(__LINE__);
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, {});
        QCoreApplication::sendEvent(label, &escape);
        if (property_scrub_ || project.object(constraint) != before || !drag()) return fail(__LINE__);
        pointer(QEvent::MouseButtonRelease, -25, Qt::LeftButton, {});
        if (project.revision() != revision + 1 ||
            std::abs(std::get<ConstraintDefinition>(project.object(constraint)->rig).mix -
                     (std::get<ConstraintDefinition>(before->rig).mix - 0.25)) > 1e-9 ||
            !project.undo() || project.object(constraint) != before || !project.redo()) return fail(__LINE__);
        if (!project.execute(std::array<ProjectCommand, 3>{DeleteObject{region}, RemoveAsset{first}, RemoveAsset{second}}))
            return fail(__LINE__);
        qInfo("Inspector property editors verified asset assignment, color/default reset and constraint scrub history");
        return true;
    }

    bool exercise_constraint_authoring() {
        const auto fail = [](int line) { qWarning() << "Constraint authoring smoke failed" << line; return false; };
        auto& project = viewport_.document();
        const auto images = project.asset_ids();
        if (images.empty()) return fail(__LINE__);
        const auto ref = rig_transaction_ref;
        const std::vector<ProjectCommand> fixture{
            CreateObject{"Constraint rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Upper arm", ref(0), {}, {}, BoneDefinition{24}},
            CreateObject{"Forearm", ref(1), {{}, {24, 0}}, {}, BoneDefinition{24}},
            CreateObject{"Target A", ref(0), {{}, {32, 18}}, {}, BoneDefinition{8}},
            CreateObject{"Target B", ref(0), {{}, {18, 33}}, {}, BoneDefinition{8}},
            CreateObject{"Follower", ref(0), {{}, {-18, 12}}, {}, BoneDefinition{12}},
            CreateObject{"Look", ref(0), {{}, {-20, -10}}, {}, BoneDefinition{12}},
            CreateObject{"Forearm slot", ref(2), {}, {}, SlotDefinition{0, "art"}},
            CreateObject{"Forearm texture", ref(7), {}, images.front(), RegionDefinition{}},
            CreateObject{"Default skin", ref(0), {}, {}, SkinDefinition{true, {{ref(7), "art", ref(8)}}}},
            CreateObject{"Separate rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Other rig target", ref(10), {}, {}, BoneDefinition{}}
        };
        const auto result = project.execute(fixture);
        if (!result) { qWarning().noquote() << QString::fromStdString(result.error().detail); return fail(__LINE__); }
        const auto ids = result->created_objects;
        const auto tip = [&](ObjectId bone) {
            viewport_.prepare_authoring_frame();
            return viewport_.inspector_bone_tip(bone);
        };
        const auto near = [](std::optional<Vector2> seen, Vector2 expected) {
            return seen && std::abs(seen->x - expected.x) < 1e-8 && std::abs(seen->y - expected.y) < 1e-8;
        };
        const auto combo_item = [](const QComboBox& combo, const QString& title) {
            for (int i = 0; i < combo.count(); ++i)
                if (combo.itemText(i).startsWith(title + " [")) return i;
            return -1;
        };
        // Adds a constraint without a dialog. A transform constraint then takes its target from a click.
        const auto place = [&](const char* action, const QString& name, ObjectId target = {}) {
            const auto before = project.revision();
            const auto depth = project.history_usage().undo_entries;
            const auto from = viewport_.selected_object();
            const auto shown = [&] {
                std::vector<Vector2> tips;
                for (const auto id : {ids[1], ids[2], ids[5], ids[6]}) tips.push_back(tip(id).value_or(Vector2{1e9, 1e9}));
                return tips;
            };
            const auto pose = shown();
            if (!actions_.invoke(QString::fromLatin1(action)) || QApplication::activeModalWidget()) return false;
            if (target) {
                auto* choice = pick_bar_->findChild<QComboBox*>("dynamo.pick.choice");
                auto* problem = pick_bar_->findChild<QLabel*>("dynamo.pick.problem");
                // The bone itself and other rigs are not offered, and picking one explains that.
                if (pick_bar_->isHidden() || combo_item(*choice, "Other rig target") >= 0 ||
                    combo_item(*choice, object_name(from)) >= 0 || project.revision() != before) return false;
                viewport_.select_object(ids[11]);
                pick_bar_->sync();
                if (problem->isHidden() || project.revision() != before) return false;
                QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, {});
                QCoreApplication::sendEvent(choice, &escape);
                // The bar closes after its key event.
                for (int i = 0; i < 20 && pick_bar_->isVisible(); ++i) QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
                if (!pick_bar_->isHidden() || viewport_.selected_object() != from || project.revision() != before ||
                    !actions_.invoke(QString::fromLatin1(action))) return false;
                viewport_.select_object(target);
                pick_bar_->sync();
            }
            const auto id = viewport_.selected_object();
            const auto added = project.object(id);
            if (!pick_bar_->isHidden() || !added || !std::holds_alternative<ConstraintDefinition>(added->rig) ||
                QString::fromStdString(added->name) != name || project.revision() != before + 1 ||
                project.history_usage().undo_entries != depth + 1) return false;
            const auto unmoved = [&] { return std::ranges::equal(shown(), pose, near); };
            if (!unmoved() || !project.undo() || project.object(id) || !unmoved() || !project.redo() ||
                project.object(id) != added || !unmoved()) return false;
            viewport_.select_object(id);
            refresh();
            return true;
        };
        // Sets the order before the target, so each step on its own is valid. The target is the last undo step.
        const auto retarget = [&](const QString& target_name, int evaluation_order) {
            if (!actions_.invoke("rig.constraint_configure")) return false;
            const auto* target = qobject_cast<QComboBox*>(row_editor("constraint.target"));
            return target && combo_item(*target, "Other rig target") < 0 &&
                enter_row_number("constraint.order", evaluation_order) && choose_row("constraint.target", target_name);
        };

        viewport_.select_object(ids[1]);
        // The elbow keeps its side, also on a mirrored bone, and the target starts at the tip.
        for (const double mirror : {1.0, -1.0})
            for (const double turn : {0.7, -0.7}) {
                const auto straight = project.revision();
                if (!project.execute(std::vector<ProjectCommand>{
                        UpdateTransform{ids[1], {{1, 0, 0, mirror}, {}}},
                        UpdateTransform{ids[2], {{std::cos(turn), -std::sin(turn), std::sin(turn), std::cos(turn)}, {24, 0}}}})) return fail(__LINE__);
                viewport_.select_object(ids[1]);
                const auto end = tip(ids[2]);
                if (!place("rig.ik_create", "Forearm IK")) return fail(__LINE__);
                const auto bent = std::get<ConstraintDefinition>(project.object(viewport_.selected_object())->rig);
                if (bent.bone != ids[1] || bent.child != ids[2] || bent.target || !near(end, bent.position)) return fail(__LINE__);
                if (!project.undo() || !project.undo() || project.revision() <= straight) return fail(__LINE__);
            }
        // The last bone of a limb uses its parent, and two selected bones are the chain.
        for (const auto& chosen : {std::vector{ids[2]}, std::vector{ids[2], ids[1]}}) {
            viewport_.select_objects(chosen);
            if (!place("rig.ik_create", "Forearm IK") ||
                std::get<ConstraintDefinition>(project.object(viewport_.selected_object())->rig).bone != ids[1] ||
                !project.undo()) return fail(__LINE__);
        }
        // A lone bone cannot form a chain, and a rig without a path has nothing to follow.
        viewport_.select_object(ids[6]);
        const auto lone = project.revision();
        if (!actions_.invoke("rig.ik_create") || project.revision() != lone ||
            !window_.statusBar()->currentMessage().contains("child bone") ||
            !actions_.invoke("rig.path_constraint_create") || project.revision() != lone ||
            !window_.statusBar()->currentMessage().contains("no path")) return fail(__LINE__);
        viewport_.select_object(ids[1]);
        if (!place("rig.ik_create", "Forearm IK") || !retarget("Target A", 0)) return fail(__LINE__);
        const auto ik = viewport_.selected_object();
        if (!near(tip(ids[2]), {32, 18})) return fail(__LINE__);
        const auto overlay = viewport_.inspect_constraint_overlay(ik);
        if (!overlay || !overlay->elbow || !overlay->diagnostic.isEmpty()) return fail(__LINE__);
        viewport_.select_object(ids[5]);
        if (!place("rig.constraint_create", "Follower Transform", ids[2])) return fail(__LINE__);
        const auto follow = viewport_.selected_object();
        auto matched = std::get<ConstraintDefinition>(project.object(follow)->rig);
        matched.offset = {};
        if (!project.execute(UpdateRig{follow, matched})) return fail(__LINE__);
        refresh();
        if (!enter_row_number("constraint.order", 20)) return fail(__LINE__);
        const auto follows = [&] {
            viewport_.prepare_authoring_frame();
            const auto info = viewport_.inspect_constraint_overlay(follow);
            return info && near(info->origin, info->position);
        };
        if (!follows()) return fail(__LINE__);
        refresh();
        // Offset starts closed. Its values stay in the section.
        auto* offset_group = constraint_rows_->toggle("Offset");
        auto* offset_x = row_editor("constraint.offset_x");
        if (!offset_x || offset_group->isHidden() || offset_group->isChecked() ||
            !offset_x->parentWidget()->parentWidget()->isHidden()) return fail(__LINE__);
        offset_group->click();
        if (offset_x->parentWidget()->parentWidget()->isHidden()) return fail(__LINE__);
        const auto unshifted = project.object(follow);
        if (!enter_row_number("constraint.offset_x", 2.5) ||
            std::get<ConstraintDefinition>(project.object(follow)->rig).offset.translation.x != 2.5 ||
            !project.undo() || project.object(follow) != unshifted || !follows()) return fail(__LINE__);
        refresh();
        auto* mix_slider = constraint_rows_->slider("constraint.mix");
        if (!mix_slider) return fail(__LINE__);
        const auto mix_revision = project.revision();
        mix_slider->setSliderDown(true);
        mix_slider->setSliderPosition(600);
        QKeyEvent cancel_slider(QEvent::KeyPress, Qt::Key_Escape, {});
        QCoreApplication::sendEvent(mix_slider, &cancel_slider);
        if (mix_slider->value() != 1000 || project.revision() != mix_revision) return fail(__LINE__);
        QKeyEvent slider_left(QEvent::KeyPress, Qt::Key_Left, {});
        QCoreApplication::sendEvent(mix_slider, &slider_left);
        if (project.revision() != mix_revision + 1 ||
            std::get<ConstraintDefinition>(project.object(follow)->rig).mix != 0.999 ||
            !project.undo() || !follows()) return fail(__LINE__);
        viewport_.select_object(ids[6]);
        if (!place("rig.aim_create", "Look Aim") || !retarget("Target B", 30)) return fail(__LINE__);
        const auto aim = viewport_.selected_object();
        const auto direction = Vector2{38, 43};
        const auto look_tip = Vector2{-20, -10} + direction * (12 / std::hypot(direction.x, direction.y));
        if (!near(tip(ids[6]), look_tip)) return fail(__LINE__);

        viewport_.select_object(ik);
        if (!project.execute(RenameObject{ik, "Retargeted Arm IK"})) return fail(__LINE__);
        refresh();
        if (!retarget("Target B", 10) ||
            !near(tip(ids[2]), {18, 33}) || !follows() || !project.undo() ||
            !near(tip(ids[2]), {32, 18}) || !project.redo() || !near(tip(ids[2]), {18, 33}))
            return fail(__LINE__);
        viewport_.select_object(follow);
        refresh();
        // The engine rejects an order that reads the target before the constraint that moves it.
        const auto valid_follow = project.object(follow);
        if (!enter_row_number("constraint.order", -10) || project.object(follow) != valid_follow ||
            !constraint_rows_->problem().contains("subtree") || !enter_row_number("constraint.order", 40) ||
            !constraint_rows_->problem().isEmpty() || !enter_row_number("constraint.offset_x", 3))
            return fail(__LINE__);
        viewport_.prepare_authoring_frame();
        const auto offset_overlay = viewport_.inspect_constraint_overlay(follow);
        const auto forearm_tip = tip(ids[2]);
        if (!offset_overlay || !forearm_tip ||
            !near(offset_overlay->origin, offset_overlay->position + (*forearm_tip - offset_overlay->position) * (3.0 / 24.0)) ||
            !enter_row_number("constraint.offset_x", 0) || !follows())
            return fail(__LINE__);

        // Duplicate and remove an aim through the same hierarchy actions used for bones.
        viewport_.select_object(aim);
        if (!actions_.invoke("rig.bone_duplicate")) return fail(__LINE__);
        const auto copy = viewport_.selected_object();
        const auto duplicate = project.object(copy);
        auto duplicate_definition = std::get<ConstraintDefinition>(project.object(aim)->rig);
        duplicate_definition.enabled = false;
        if (copy == aim || !duplicate || duplicate->rig != RigDefinition{duplicate_definition} || !project.undo() ||
            project.object(copy) || !project.redo() || project.object(copy) != duplicate)
            return fail(__LINE__);
        viewport_.select_object(copy);
        if (!actions_.invoke("selection.delete") || QApplication::activeModalWidget() || project.object(copy) ||
            !project.undo() || project.object(copy) != duplicate || !project.redo() || project.object(copy))
            return fail(__LINE__);

        viewport_.select_object(ids[6]);
        refresh();
        if (!choose_row("bone.inheritance", "Translation only")) return fail(__LINE__);
        if (std::get<BoneDefinition>(project.object(ids[6])->rig).inheritance != Inheritance::translation_only ||
            !near(tip(ids[6]), look_tip)) return fail(__LINE__);

        viewport_.select_object(ids[2]);
        refresh();
        if (!choose_row("bone.inheritance", "Translation only")) return fail(__LINE__);
        viewport_.prepare_authoring_frame();
        const auto unsupported = viewport_.inspect_constraint_overlay(ik);
        if (!unsupported || unsupported->diagnostic.isEmpty() || !project.undo() ||
            !near(tip(ids[2]), {18, 33})) return fail(__LINE__);

        const auto hierarchy_revision = project.revision();
        if (project.execute(ReparentObject{ids[4], ids[2], ReparentMode::preserve_world}) ||
            project.revision() != hierarchy_revision ||
            !project.execute(ReparentObject{ids[4], ids[3], ReparentMode::preserve_world}) ||
            !near(tip(ids[2]), {18, 33}) || !project.undo() || !near(tip(ids[2]), {18, 33}))
            return fail(__LINE__);
        const auto clip = project.execute(CreateObject{"IK motion", {}, {}, {},
            AnimationDefinition{.rig = ids[0], .duration = 48000}});
        if (!clip || !property_animation_) return fail(__LINE__);
        const auto clip_id = clip->created_objects.front();
        property_animation_->refresh();
        viewport_.select_object(ik);
        if (!actions_.invoke("animation.mode")) return fail(__LINE__);
        refresh();
        if (!row_editor("constraint.mix") || row_editor("constraint.offset_x") || row_editor("constraint.enabled") ||
            actions_.invoke("rig.constraint_configure")) return fail(__LINE__);
        const auto revision = project.revision();
        auto* scrub = constraint_rows_->label("constraint.mix");
        const auto pointer = [&](QEvent::Type type, int dx, Qt::MouseButton button, Qt::MouseButtons held) {
            const auto at = scrub->rect().center() + QPoint(dx, 0);
            QMouseEvent event(type, at, scrub->mapToGlobal(at), button, held, {});
            QCoreApplication::sendEvent(scrub, &event);
        };
        const auto drag = [&] {
            pointer(QEvent::MouseButtonPress, 0, Qt::LeftButton, Qt::LeftButton);
            pointer(QEvent::MouseMove, -50, Qt::NoButton, Qt::LeftButton);
            return property_scrub_ && project.revision() == revision && !near(tip(ids[2]), {18, 33});
        };
        if (qEnvironmentVariableIsSet("DYNAMO_MEASURE_CONSTRAINT_INSPECTOR")) {
            std::array<qint64, 60> select_times{}, preview_times{};
            QElapsedTimer timer;
            for (std::size_t sample = 0; sample < select_times.size(); ++sample) {
                viewport_.select_object(follow);
                refresh();
                timer.start();
                viewport_.select_object(ik);
                refresh();
                select_times[sample] = timer.nsecsElapsed();
                timer.start();
                if (!drag()) return fail(__LINE__);
                preview_times[sample] = timer.nsecsElapsed();
                finish_property_scrub(false);
            }
            const auto report = [](const char* operation, auto& samples) {
                std::ranges::sort(samples);
                qInfo("Constraint Inspector %s (60 samples): median %.4f ms, P95 %.4f ms, P99 %.4f ms",
                      operation, static_cast<double>(samples[29]) / 1e6,
                      static_cast<double>(samples[56]) / 1e6, static_cast<double>(samples[59]) / 1e6);
            };
            report("selection refresh", select_times);
            report("input to evaluated preview", preview_times);
        }
        const auto preview_record = project.object(ik);
        const auto preview_clip = project.object(clip_id);
        const auto preview_history = project.history_usage();
        const auto preview_dirty = project.dirty();
        if (!drag()) return fail(__LINE__);
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, {});
        QCoreApplication::sendEvent(scrub, &escape);
        if (!near(tip(ids[2]), {18, 33}) || project.object(ik) != preview_record ||
            project.object(clip_id) != preview_clip || project.revision() != revision || project.dirty() != preview_dirty ||
            project.history_usage().undo_entries != preview_history.undo_entries ||
            project.history_usage().redo_entries != preview_history.redo_entries) return fail(__LINE__);
        qInfo("Native constraint mix preview and read-only restoration verified");
        if (!drag()) return fail(__LINE__);
        const auto partial = tip(ids[2]);
        pointer(QEvent::MouseButtonRelease, -50, Qt::LeftButton, {});
        if (project.revision() != revision || tip(ids[2]) != partial ||
            !actions_.invoke("animation.key_edited") || project.revision() != revision + 1 ||
            !keyed_here_(ik, AnimationChannel::constraint_mix) ||
            !actions_.invoke("animation.next_frame") || !actions_.invoke("animation.auto_key"))
            return fail(__LINE__);
        refresh();
        if (!enter_row_number("constraint.mix", 0.25)) return fail(__LINE__);
        const auto keyed_clip = project.object(clip_id);
        if (project.revision() != revision + 2 || !keyed_clip ||
            !keyed_here_(ik, AnimationChannel::constraint_mix) ||
            std::get<AnimationDefinition>(keyed_clip->rig).tracks.front().keys.size() != 2 ||
            !project.undo() || !project.redo() || project.object(clip_id) != keyed_clip ||
            !actions_.invoke("animation.mode") || !near(tip(ids[2]), {18, 33})) return fail(__LINE__);

        CharacterDefinition variation{ids[0], {}, {}};
        variation.constraints[ik].mix = 0.5;
        const auto characters = project.execute(std::array<ProjectCommand, 2>{
            CreateObject{"Unmodified arm", {}, {}, {}, CharacterDefinition{ids[0], {}, {}}},
            CreateObject{"Partial arm", {}, {}, {}, variation}});
        if (!characters) return fail(__LINE__);
        const auto full = characters->created_objects.front(), half = characters->created_objects.back();
        viewport_.preview_character(full);
        if (!near(tip(ids[2]), {18, 33})) return fail(__LINE__);
        viewport_.preview_character(half);
        if (tip(ids[2]) != partial) return fail(__LINE__);
        viewport_.set_pose_mode(true);
        viewport_.select_object(ik);
        refresh();
        if (row_editor("constraint.order")) return fail(__LINE__);
        const auto master = project.object(ik), peer = project.object(full);
        if (!choose_row("constraint.bend", "Negative")) return fail(__LINE__);
        const auto edited_link = project.object(half);
        const auto& overrides = std::get<CharacterDefinition>(edited_link->rig).constraints.at(ik);
        if (overrides.bend != -1 || overrides.mix != 0.5 || project.object(ik) != master ||
            project.object(full) != peer || !project.undo() || !project.redo() || project.object(half) != edited_link)
            return fail(__LINE__);
        refresh();
        auto* inherit = constraint_rows_->reset_button("constraint.bend");
        if (!inherit || !constraint_rows_->label("constraint.bend")->text().contains("override")) return fail(__LINE__);
        inherit->click();
        if (std::get<CharacterDefinition>(project.object(half)->rig) != variation) return fail(__LINE__);
        viewport_.set_pose_mode(false);
        viewport_.preview_character({});
        viewport_.select_object(ik);
        if (!retarget("Target A", 10))
            return fail(__LINE__);
        viewport_.preview_character(full);
        if (!near(tip(ids[2]), {32, 18})) return fail(__LINE__);
        viewport_.preview_character(half);
        if (near(tip(ids[2]), {32, 18}) || tip(ids[2]) == partial ||
            std::get<CharacterDefinition>(project.object(half)->rig) != variation) return fail(__LINE__);
        viewport_.preview_character({});
        if (!project.undo() || !near(tip(ids[2]), {18, 33})) return fail(__LINE__);
        qInfo("Constraint Animate preview, Escape, Key Edited, Auto Key and isolated character overrides verified");

        const auto saved_ik = project.object(ik), saved_follow = project.object(follow), saved_aim = project.object(aim);
        const auto path = viewport_.project_path();
        if (path.isEmpty() || !viewport_.save_project(path)) return fail(__LINE__);
        viewport_.new_project();
        if (!viewport_.open_project(path)) return fail(__LINE__);
        auto& reopened = viewport_.document();
        if (reopened.object(ik) != saved_ik || reopened.object(follow) != saved_follow ||
            reopened.object(aim) != saved_aim || reopened.object(clip_id) != keyed_clip ||
            !near(tip(ids[2]), {18, 33}) || !follows())
            return fail(__LINE__);
        const QFileInfo source_path(path);
        const auto owner_path = source_path.dir().filePath("constraint-dependent.dynamo");
        QFile source(path);
        if (!source.open(QIODevice::ReadOnly)) return fail(__LINE__);
        const auto source_bytes = source.readAll();
        source.close();
        const ExternalRigPin pin{reopened.id(), reopened.revision()};
        viewport_.new_project();
        auto& dependent = viewport_.document();
        const auto asset = dependent.execute(RegisterAsset{source_path.fileName().toStdString(), {}});
        if (!asset) return fail(__LINE__);
        CharacterDefinition external{ids[0], {}, {}};
        external.external = pin;
        const auto character = dependent.execute(CreateObject{"Pinned constraint rig", {}, {},
            asset->created_assets.front(), external});
        if (!character || !viewport_.save_project(owner_path)) return fail(__LINE__);
        const auto linked = character->created_objects.front();
        viewport_.preview_character(linked);
        viewport_.set_pose_mode(true);
        viewport_.prepare_authoring_frame();
        viewport_.select_object(ik);
        refresh();
        if (row_editor("constraint.offset_x") || actions_.invoke("rig.constraint_configure") ||
            !enter_row_number("constraint.mix", 0.75)) {
            qWarning() << "Pinned constraint context" << viewport_.status() << viewport_.file_message()
                       << viewport_.inspector_source(ik).has_value() << viewport_.selected_object().sequence;
            return fail(__LINE__);
        }
        const auto modified = dependent.object(linked);
        const auto& external_overrides = std::get<CharacterDefinition>(modified->rig).constraints;
        if (!external_overrides.contains(ik) || external_overrides.at(ik).mix != 0.75 || dependent.object(ik) ||
            !dependent.undo() || std::get<CharacterDefinition>(dependent.object(linked)->rig) != external ||
            !dependent.redo() || dependent.object(linked) != modified ||
            !viewport_.save_project(owner_path) || !viewport_.open_project(owner_path) ||
            viewport_.document().object(linked) != modified ||
            !source.open(QIODevice::ReadOnly) || source.readAll() != source_bytes)
            return fail(__LINE__);
        qInfo("Constraint groups verified all three kinds, hierarchy validation, pose isolation and byte-identical pinned source after reopen");
        return exercise_ik_reach(path) && exercise_bone_compensation(path);
    }

    bool exercise_ik_reach(const QString& path) {
        const auto fail = [](int line) { qWarning() << "Native IK reach failed" << line; return false; };
        if (!viewport_.open_project(path)) return fail(__LINE__);
        viewport_.set_pose_mode(false);
        auto& project = viewport_.document();
        const auto ref = rig_transaction_ref;
        const auto fixture = project.execute(std::array<ProjectCommand, 5>{
            CreateObject{"IK reach rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Upper", ref(0), {}, {}, BoneDefinition{30}},
            CreateObject{"Lower", ref(1), {{}, {30, 0}}, {}, BoneDefinition{20}},
            CreateObject{"Reach target", ref(0), {{}, {60, 0}}, {}, BoneDefinition{1}},
            CreateObject{"Reach IK", ref(0), {}, {},
                ConstraintDefinition{ConstraintKind::two_bone, ref(1), ref(2), ref(3)}}});
        if (!fixture || fixture->created_objects.size() != 5) return fail(__LINE__);
        const auto ids = fixture->created_objects;
        const auto tip_matches = [&](double x) {
            viewport_.prepare_authoring_frame();
            const auto tip = viewport_.inspector_bone_tip(ids[2]);
            return tip && std::hypot(tip->x - x, tip->y) < 1e-8;
        };
        const auto edit = [&](bool stretch, bool compress, double softness) {
            viewport_.select_object(ids[4]);
            if (!actions_.invoke("rig.constraint_configure")) return false;
            const auto check = [&](const char* field, bool value) {
                auto* box = qobject_cast<QCheckBox*>(row_editor(QString::fromLatin1(field)));
                if (box && box->isChecked() != value) box->click();
                return box != nullptr;
            };
            return check("constraint.stretch", stretch) && check("constraint.compress", compress) &&
                enter_row_number("constraint.softness", softness);
        };
        const auto initial = project.object(ids[4]);
        const auto history = project.history_usage();
        if (!tip_matches(50) || !edit(true, false, 0) || !tip_matches(60) ||
            project.history_usage().undo_entries != history.undo_entries + 1) return fail(__LINE__);
        const auto stretched = project.object(ids[4]);
        if (!actions_.invoke("history.undo") || project.object(ids[4]) != initial || !tip_matches(50) ||
            !actions_.invoke("history.redo") || project.object(ids[4]) != stretched || !tip_matches(60) ||
            !project.execute(UpdateTransform{ids[3], {{}, {5, 0}}}) ||
            !edit(false, true, 0) || !tip_matches(5) ||
            !project.execute(UpdateTransform{ids[3], {{}, {50, 0}}}) ||
            !edit(false, false, 10) || !tip_matches(50 - 10 / std::numbers::e)) return fail(__LINE__);
        if (!edit(true, true, 10) || !tip_matches(50)) return fail(__LINE__);
        const auto softened = project.object(ids[4]);
        const auto saved = QFileInfo(path).dir().filePath("ik-reach.dynamo");
        if (!viewport_.save_project(saved) || !viewport_.open_project(saved) ||
            viewport_.document().object(ids[4]) != softened || !tip_matches(50))
            return fail(__LINE__);
        qInfo("Native two-bone IK compress, stretch, softness, history and reopen verified");
        return true;
    }

    bool exercise_bone_compensation(const QString& path) {
        const auto fail = [](int line) { qWarning() << "Bone compensation smoke failed" << line; return false; };
        if (!viewport_.open_project(path)) return fail(__LINE__);
        viewport_.set_pose_mode(false);
        auto& project = viewport_.document();
        const auto fixture = project.execute(std::array<ProjectCommand, 4>{
            CreateObject{"Compensation rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Reflected parent", rig_transaction_ref(0), {{-2, 0, 0, 3}, {10, 20}}, {}, BoneDefinition{1}},
            CreateObject{"Child", rig_transaction_ref(1), {{}, {2, 1}}, {}, BoneDefinition{1}},
            CreateObject{"Grandchild", rig_transaction_ref(2), {{}, {1, 0}}, {}, BoneDefinition{1}}});
        if (!fixture || fixture->created_objects.size() != 4) return fail(__LINE__);
        const auto ids = fixture->created_objects;
        viewport_.select_object(ids[2]);
        refresh();
        constexpr std::array<Vector2, 5> expected{{{4, 23}, {13, 21}, {16, 23}, {7, 21}, {7, 19}}};
        const auto near = [](Vector2 a, Vector2 b) { return std::hypot(a.x - b.x, a.y - b.y) < 1e-8; };
        const auto tip = [&](ObjectId id, Vector2 expected_tip) {
            viewport_.prepare_authoring_frame();
            const auto actual = viewport_.inspector_bone_tip(id);
            if (actual && near(*actual, expected_tip)) return true;
            qWarning() << "Compensation expected tip" << expected_tip.x << expected_tip.y
                       << "actual" << bool(actual) << actual.value_or(Vector2{}).x << actual.value_or(Vector2{}).y;
            return false;
        };
        for (unsigned i = 0; i < expected.size(); ++i) {
            refresh();
            const auto* inheritance = qobject_cast<QComboBox*>(row_editor("bone.inheritance"));
            if (!inheritance || !choose_row("bone.inheritance", inheritance->itemText(static_cast<int>(i))))
                return fail(__LINE__);
            if (std::get<BoneDefinition>(project.object(ids[2])->rig).inheritance != static_cast<Inheritance>(i) ||
                !tip(ids[2], expected[i])) return fail(__LINE__);
        }
        viewport_.select_object(ids[1]);
        const auto parent_before = project.object(ids[1]);
        const auto child_before = project.object(ids[2]);
        const auto grandchild_before = project.object(ids[3]);
        const auto child_world = project.world_transform(ids[2]);
        const auto grandchild_world = project.world_transform(ids[3]);
        const auto revision = project.revision();
        const auto history = project.history_usage();
        const auto submit = [&](bool cancel, bool singular, bool identity = false) {
            bool delivered = false;
            QObject callbacks;
            QTimer::singleShot(0, &callbacks, [&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dialog) return;
                auto* x = dialog->findChild<QDoubleSpinBox*>("compensate.x");
                auto* y = dialog->findChild<QDoubleSpinBox*>("compensate.y");
                auto* angle = dialog->findChild<QDoubleSpinBox*>("compensate.angle");
                auto* scale = dialog->findChild<QDoubleSpinBox*>("compensate.sx");
                auto* buttons = dialog->findChild<QDialogButtonBox*>();
                if (!x || !y || !angle || !scale || !buttons) { dialog->reject(); return; }
                if (!identity) {
                    x->setValue(5);
                    y->setValue(-4);
                    angle->setValue(90);
                    scale->setValue(singular ? 0 : 2);
                }
                buttons->button(cancel ? QDialogButtonBox::Cancel : QDialogButtonBox::Ok)->click();
                delivered = cancel || (singular ? dialog->isVisible() : !dialog->isVisible());
                if (dialog->isVisible()) dialog->reject();
            });
            return actions_.invoke("rig.bone_compensate") && delivered;
        };
        if (!submit(true, false) || !submit(false, true) || !submit(false, false, true) || project.revision() != revision ||
            project.history_usage().undo_entries != history.undo_entries ||
            project.history_usage().redo_entries != history.redo_entries || project.object(ids[1]) != parent_before ||
            project.object(ids[2]) != child_before || !submit(false, false)) return fail(__LINE__);
        const auto parent_after = project.object(ids[1]);
        const auto child_after = project.object(ids[2]);
        const auto same_world = [&](ObjectId id, Transform2D expected_world) {
            const auto actual = project.world_transform(id);
            return actual && near(actual->translation, expected_world.translation) &&
                near(actual->linear * Vector2{1, 0}, expected_world.linear * Vector2{1, 0}) &&
                near(actual->linear * Vector2{0, 1}, expected_world.linear * Vector2{0, 1});
        };
        if (!child_world || !grandchild_world || !parent_after || !child_after ||
            !near(parent_after->local.translation, {0, 8}) ||
            !near(parent_after->local.linear * Vector2{1, 0}, {0, 6}) ||
            !near(parent_after->local.linear * Vector2{0, 1}, {2, 0}) ||
            !same_world(ids[2], *child_world) || !same_world(ids[3], *grandchild_world) ||
            !tip(ids[2], expected.back()) || !tip(ids[3], {6, 19}) ||
            project.object(ids[3]) != grandchild_before || project.revision() != revision + 1 ||
            project.history_usage().undo_entries != history.undo_entries + 1 ||
            !actions_.invoke("history.undo") || project.object(ids[1]) != parent_before ||
            project.object(ids[2]) != child_before || !actions_.invoke("history.redo") ||
            project.object(ids[1]) != parent_after || project.object(ids[2]) != child_after ||
            !same_world(ids[2], *child_world)) return fail(__LINE__);
        // The live switch holds the same children while a tool or a number field edits the bone.
        const auto live_child = project.world_transform(ids[2]), live_grandchild = project.world_transform(ids[3]);
        const auto held = [&] { return same_world(ids[2], *live_child) && same_world(ids[3], *live_grandchild); };
        viewport_.select_object(ids[1]);
        viewport_.prepare_authoring_frame();
        refresh();
        if (!actions_.invoke("tool.keep_children") || !viewport_.keeps_children()) return fail(__LINE__);
        const std::array staged{UpdateTransform{ids[1], Transform2D::from_components({3, 17}, 0.7, {1.25, 0.8})}};
        const auto live_before = project.object(ids[1]);
        const auto live_revision = project.revision();
        const auto live_tip = viewport_.inspector_bone_tip(ids[2]);
        const auto moved = [&] {
            const auto now = viewport_.inspector_bone_tip(ids[2]);
            return !now || !live_tip || !near(*now, *live_tip);
        };
        if (!viewport_.preview_numeric_transform(staged, true) || moved() || project.revision() != live_revision)
            return fail(__LINE__);
        // The number fields follow the gesture before it is committed.
        const auto angle_before = numeric_[5]->value();
        refresh();
        if (std::abs(numeric_[0]->value() - 3) > 1e-4 || std::abs(numeric_[5]->value() - angle_before) < 1) return fail(__LINE__);
        viewport_.finish_numeric_transform(false);
        if (project.revision() != live_revision || moved() || !held()) return fail(__LINE__);
        if (!viewport_.preview_numeric_transform(staged, true)) return fail(__LINE__);
        viewport_.finish_numeric_transform(true);
        if (project.revision() != live_revision + 1 || project.object(ids[1])->local != staged.front().local ||
            !held() || moved() || !actions_.invoke("history.undo") || project.object(ids[1]) != live_before || !held())
            return fail(__LINE__);
        refresh();
        numeric_[0]->setValue(41);
        QMetaObject::invokeMethod(numeric_[0], "editingFinished", Qt::DirectConnection);
        if (std::abs(project.object(ids[1])->local.translation.x - 41) > 1e-6 || !held() ||
            !actions_.invoke("history.undo") || project.object(ids[1]) != live_before) return fail(__LINE__);
        if (!actions_.invoke("tool.keep_children") || viewport_.keeps_children()) return fail(__LINE__);
        if (!viewport_.preview_numeric_transform(staged, true)) return fail(__LINE__);
        viewport_.finish_numeric_transform(true);
        if (held() || !actions_.invoke("history.undo") || project.object(ids[1]) != live_before) return fail(__LINE__);
        refresh();
        const auto saved = QFileInfo(path).dir().filePath("compensated.dynamo");
        if (!viewport_.save_project(saved) || !viewport_.open_project(saved) ||
            viewport_.document().object(ids[1]) != parent_after || viewport_.document().object(ids[2]) != child_after ||
            !tip(ids[2], expected.back()) || !tip(ids[3], {6, 19})) return fail(__LINE__);
        qInfo("Native bone compensation and all five inheritance modes verified");
        return true;
    }

    bool exercise_attachment_authoring() {
        const auto fail = [](int line) { qWarning() << "Attachment authoring failed" << line; return false; };
        auto& project = viewport_.document();
        // Recovery leaves loose artwork behind. Root siblings sort by persistent id, and ids allocated after a
        // reopen use a new random scope, so that artwork could otherwise cover this rig in some runs.
        for (const auto id : project.children({}))
            if (!project.execute(DeleteObject{id})) return fail(__LINE__);
        const auto directory = QDir(QFileInfo(viewport_.project_path()).absolutePath());
        const std::array image_names{"fixture-red.png", "fixture-green.png", "fixture-blue.png"};
        for (std::size_t i = 0; i < image_names.size(); ++i) {
            const std::uint32_t width = i == 2 ? 6U : 2U;
            const std::uint32_t height = i == 2 ? 3U : 2U;
            render::Image image{width, height, std::vector<std::uint8_t>(width * height * 4)};
            for (std::size_t pixel = 0; pixel < image.rgba.size(); pixel += 4) {
                std::ranges::fill(std::span(image.rgba).subspan(pixel, 3), 10);
                image.rgba[pixel + i] = 245;
                image.rgba[pixel + 3] = 255;
            }
            const auto png = render::encode_png(image);
            const auto path = QString::fromLatin1(image_names[i]);
            QFile output(directory.filePath(path));
            const auto bytes = static_cast<qint64>(png.size());
            if (png.empty() || !output.open(QIODevice::WriteOnly) ||
                output.write(reinterpret_cast<const char*>(png.data()), bytes) != bytes ||
                !output.flush() || !project.execute(RegisterAsset{path.toStdString(), {}}))
                return fail(__LINE__);
        }
        MeshDefinition mesh;
        const auto bone_ref = rig_transaction_ref(1);
        mesh.vertices = {{{2, 1}, {-32, -32}, {0, 0}, {{bone_ref, 1}}},
                         {{2, 2}, {32, -32}, {1, 0}, {{bone_ref, 1}}},
                         {{2, 3}, {0, 32}, {0.5, 1}, {{bone_ref, 1}}}};
        mesh.triangles = {{{3, 1}, {{{2, 1}, {2, 2}, {2, 3}}}}};
        const auto alternate_bone_ref = rig_transaction_ref(2);
        mesh.bones = {{bone_ref, {}}, {alternate_bone_ref, {}}};
        const std::array<ProjectCommand, 5> fixture{
            CreateObject{"Artwork rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Artwork bone", rig_transaction_ref(0), {}, {}, BoneDefinition{24}},
            CreateObject{"Alternate bone", rig_transaction_ref(0), {}, {}, BoneDefinition{24}},
            CreateObject{"Reusable geometry", rig_transaction_ref(0), {}, {}, mesh},
            CreateObject{"Artwork aim", rig_transaction_ref(0), {}, {},
                ConstraintDefinition{.bone = bone_ref, .target = alternate_bone_ref, .enabled = false}}};
        const auto base = project.execute(fixture);
        if (!base) return fail(__LINE__);
        const auto ids = base->created_objects;
        const auto choose_item = [](QComboBox& combo, const QString& text) {
            for (int i = 0; i < combo.count(); ++i)
                if (combo.itemText(i) == text || combo.itemText(i).startsWith(text + " [")) {
                    combo.setCurrentIndex(i);
                    return true;
                }
            return false;
        };
        const auto add_slot = [&](const QString& name) {
            viewport_.select_object(ids[1]);
            const auto revision = project.revision();
            if (!actions_.invoke("editor.new.new_slot") || QApplication::activeModalWidget() ||
                project.revision() != revision + 1) return ObjectId{};
            const auto slot = viewport_.selected_object();
            return project.object(slot)->name == "Artwork bone slot" && project.object(slot)->parent == ids[1] &&
                project.execute(RenameObject{slot, name.toStdString()}) ? slot : ObjectId{};
        };
        const auto back = add_slot("Back slot"), front = add_slot("Front slot"), auxiliary = add_slot("Auxiliary slot");
        if (!back || !front || !auxiliary) return fail(__LINE__);
        viewport_.select_objects({back, front});
        const auto order_revision = project.revision();
        const auto order_of = [&](ObjectId id) { return std::get<SlotDefinition>(project.object(id)->rig).order; };
        // The Inspector lists every slot of the rig. The arrows and a drag change the order.
        if (!actions_.invoke("rig.draw_order") || QApplication::activeModalWidget() || slot_order_->isHidden() ||
            slot_order_->list().count() != 3 || slot_order_->list().currentRow() != 1 ||
            slot_order_->list().item(0)->text() != "Auxiliary slot" || !slot_order_->add().isHidden() ||
            !slot_order_->remove().isHidden()) return fail(__LINE__);
        // Both selected slots move together in one undo step and stay selected.
        slot_order_->up().click();
        if (project.revision() != order_revision + 1 || order_of(auxiliary) != 0 || order_of(back) != 1 || order_of(front) != 2 ||
            slot_order_->list().selectedItems().size() != 2 || slot_order_->list().currentRow() != 0 ||
            slot_order_->up().isEnabled() || !slot_order_->down().isEnabled() || !project.undo()) return fail(__LINE__);
        refresh();
        // A new selection on the character replaces the one in the list.
        for (const auto id : {back, auxiliary}) {
            viewport_.select_object(id);
            refresh();
            if (slot_order_->list().selectedItems().size() != 1) return fail(__LINE__);
        }
        const auto single_revision = project.revision();
        slot_order_->down().click();
        slot_order_->down().click();
        if (project.revision() != single_revision + 2 || slot_order_->list().currentRow() != 2 || order_of(auxiliary) != 0 ||
            order_of(back) != 1 || order_of(front) != 2 || !project.undo() || !project.undo() || order_of(auxiliary) != 2)
            return fail(__LINE__);
        refresh();
        if (!slot_order_->list().model()->moveRow({}, 2, {}, 0)) return fail(__LINE__);
        QCoreApplication::processEvents();
        if (order_of(front) != 0 || order_of(auxiliary) != 1 || order_of(back) != 2 || !project.undo() || order_of(back) != 0)
            return fail(__LINE__);
        viewport_.select_objects({back, front});
        refresh();
        tree_->setFocus(Qt::OtherFocusReason);
        if (auto* focused = QApplication::focusWidget(); focused && focused != tree_) focused->clearFocus();
        if (!viewport_.status().contains("Artwork rig")) return fail(__LINE__);
        const auto grouped_revision = project.revision();
        QKeyEvent draw_order_up(QEvent::KeyPress, Qt::Key_Equal, Qt::NoModifier, "=");
        QCoreApplication::sendEvent(&viewport_, &draw_order_up);
        const auto slot_order = [&](ObjectId slot) {
            return std::get<SlotDefinition>(project.object(slot)->rig).order;
        };
        if (project.revision() != grouped_revision + 1 ||
            slot_order(auxiliary) != 0 || slot_order(back) != 1 || slot_order(front) != 2 ||
            !project.undo() || slot_order(auxiliary) != 2 ||
            !project.redo() || slot_order(auxiliary) != 0 ||
            !project.undo() || slot_order(auxiliary) != 2)
            return fail(__LINE__);
        viewport_.select_object(front);
        const auto parent_revision = project.revision();
        if (!actions_.invoke("rig.slot_configure") || !choose_row("slot.parent", "Alternate bone") ||
            project.revision() != parent_revision + 1 || project.object(front)->parent != ids[2] ||
            !project.execute(RenameObject{front, "Front artwork"})) return fail(__LINE__);

        const auto image_row = [&](const QString& name) -> QTreeWidgetItem* {
            const auto* folder = images_folder();
            for (int i = 0; folder && i < folder->childCount(); ++i)
                if (folder->child(i)->text(0) == name) return folder->child(i);
            return nullptr;
        };
        // Waits for the picture of the row and makes it current.
        const auto show_image = [&](const QString& name) {
            auto* row = image_row(name);
            QElapsedTimer waiting;
            waiting.start();
            while (row && waiting.elapsed() < 2000 && row->data(0, Qt::DecorationRole).isNull())
                QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
            if (!row || row->data(0, Qt::DecorationRole).isNull()) return false;
            tree_->setCurrentItem(row, 0, QItemSelectionModel::NoUpdate);
            return true;
        };
        // Asks for an image and leaves it current in the Images folder.
        const auto ask = [&](ObjectId slot, const char* action, int image) {
            const auto revision = project.revision();
            viewport_.select_object(slot);
            return actions_.invoke(action) && !QApplication::activeModalWidget() && pick_bar_->asks_image() &&
                images_folder()->isExpanded() && images_folder()->indexOfChild(tree_->currentItem()) == 0 &&
                viewport_.selected_object() == slot && project.revision() == revision &&
                show_image(QFileInfo(QString::fromLatin1(image_names[static_cast<std::size_t>(image)])).completeBaseName());
        };
        const auto press_enter = [&] {
            QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QCoreApplication::sendEvent(tree_, &press);
        };
        const auto add_attachment = [&](ObjectId slot, QString label, int image, bool is_mesh = false) {
            const auto revision = project.revision();
            if (!ask(slot, is_mesh ? "rig.attachment_mesh" : "rig.attachment_region", image)) return ObjectId{};
            press_enter();
            const auto id = viewport_.selected_object();
            const auto added = project.object(id);
            if (!pick_bar_->isHidden() || project.revision() != revision + 1 || !added || added->parent != slot) return ObjectId{};
            if (!is_mesh) {
                // The image has its own size and stands upright on the middle of the bone.
                viewport_.prepare_authoring_frame();
                const auto world = viewport_.bone_world(project.object(slot)->parent);
                const auto shown = *world * added->local;
                const auto middle = *world * Transform2D{{}, {12, 0}};
                if (std::get<RegionDefinition>(added->rig).dimensions != Vector2{2, 2} ||
                    std::hypot(shown.linear.m00 - 1, shown.linear.m11 - 1, shown.linear.m01) > 1e-9 ||
                    std::hypot(shown.translation.x - middle.translation.x, shown.translation.y - middle.translation.y) > 1e-9)
                    return ObjectId{};
                if (!project.execute(std::vector<ProjectCommand>{UpdateRig{id, RegionDefinition{}}, UpdateTransform{id, {}}}))
                    return ObjectId{};
            }
            return project.execute(RenameObject{id, label.toStdString()}) ? id : ObjectId{};
        };
        // Escape, a new selection and Cancel leave the project alone.
        const auto before_images = project.revision();
        if (!ask(back, "rig.attachment_region", 0)) return fail(__LINE__);
        pick_bar_->cancel();
        if (!pick_bar_->isHidden() || viewport_.selected_object() != back || !ask(back, "rig.attachment_region", 0))
            return fail(__LINE__);
        viewport_.select_object(front);
        pick_bar_->sync();
        if (!pick_bar_->isHidden() || viewport_.selected_object() != front || project.revision() != before_images)
            return fail(__LINE__);
        const auto red = add_attachment(back, "Red image", 0);
        const auto green = add_attachment(front, "Green image", 1);
        const auto blue = add_attachment(front, "Blue mesh", 2, true);
        if (!red || !green || !blue || std::get<MeshAttachmentDefinition>(project.object(blue)->rig).mesh != ids[3])
            return fail(__LINE__);

        // With two meshes the bar asks for the mesh first, and an image that uses it can be clicked.
        const auto extra = project.execute(std::vector<ProjectCommand>{
            CreateObject{"Second geometry", ids[0], {}, {}, project.object(ids[3])->rig}, RegisterAsset{"absent.png", {}}});
        viewport_.select_object(back);
        const auto before_mesh = project.revision();
        auto* mesh_choice = pick_bar_->findChild<QComboBox*>("dynamo.pick.choice");
        if (!extra || !actions_.invoke("rig.attachment_mesh") || pick_bar_->isHidden() || mesh_choice->isHidden() ||
            mesh_choice->count() != 3 || pick_bar_->asks_image()) return fail(__LINE__);
        viewport_.select_object(blue);
        pick_bar_->sync();
        if (!pick_bar_->asks_image() || !mesh_choice->isHidden() || viewport_.selected_object() != back)
            return fail(__LINE__);
        // A file that cannot be read stays in the list and cannot be used.
        if (!show_image("absent") || !image_row("absent")->toolTip(0).contains("cannot be read")) return fail(__LINE__);
        press_enter();
        if (!pick_bar_->asks_image() || project.revision() != before_mesh ||
            !pick_bar_->findChild<QLabel*>("dynamo.pick.problem")->text().contains("cannot be read")) return fail(__LINE__);
        pick_bar_->cancel();
        if (!pick_bar_->isHidden() || viewport_.selected_object() != back || !project.undo()) return fail(__LINE__);
        // The first image of each slot is shown, and later ones wait under their own key.
        const auto skins = rig_records<SkinDefinition>(ids[0]);
        if (skins.size() != 1 || std::get<SkinDefinition>(skins[0].rig).entries != std::vector<SkinEntry>{
                {back, "fixture-red", red}, {front, "fixture-green", green}, {front, "fixture-blue", blue}} ||
            std::get<SlotDefinition>(project.object(front)->rig).key != "fixture-green" ||
            !project.execute(DeleteObject{skins[0].id})) return fail(__LINE__);
        const auto add_skin = [&](const std::string& name, bool fallback, std::vector<SkinEntry> entries) {
            const auto revision = project.revision();
            viewport_.select_object(ids[0]);
            if (!actions_.invoke("editor.new.new_skin") || QApplication::activeModalWidget() ||
                project.revision() != revision + 1) return ObjectId{};
            const auto id = viewport_.selected_object();
            const auto skin = project.object(id);
            return skin->name == name && skin->rig == RigDefinition{SkinDefinition{fallback, {}}} &&
                project.execute(UpdateRig{id, SkinDefinition{fallback, std::move(entries)}}) ? id : ObjectId{};
        };
        const auto default_skin = add_skin("Default", true, {{back, "art", red}, {front, "art", green}, {front, "mesh", blue}});
        const auto alternate_skin = add_skin("Skin", false, {{front, "art", blue}});
        if (!default_skin || !alternate_skin) return fail(__LINE__);
        const auto choose_key = [&](ObjectId slot, const QString& key) {
            viewport_.select_object(slot);
            return actions_.invoke("rig.slot_attachment") && choose_row("slot.key", key);
        };
        if (!choose_key(back, "art") || !choose_key(front, "art")) return fail(__LINE__);
        const auto order = [&](ObjectId first, ObjectId second) {
            viewport_.prepare_authoring_frame();
            const auto items = viewport_.rendered_attachments();
            const auto a = std::ranges::find(items, first), b = std::ranges::find(items, second);
            return a != items.end() && b != items.end() && a < b;
        };
        if (!order(red, green)) return fail(__LINE__);

        const auto proof_path = qEnvironmentVariable("DYNAMO_ATTACHMENT_EVIDENCE", directory.absolutePath());
        if (!QDir().mkpath(proof_path)) return fail(__LINE__);
        const auto capture_contains = [&](const QString& file, int component, bool exercise_exposure = false) {
            const auto request = viewport_.reserve_capture_id();
            const auto path = QDir(proof_path).filePath(file);
            struct Result {
                bool finished = false, saved = false, following = false, followup_saved = false;
            };
            const auto result = std::make_shared<Result>();
            QEventLoop wait;
            QPointer<QEventLoop> tracked(&wait);
            QElapsedTimer capture_elapsed;
            capture_elapsed.start();
            QTimer deadline;
            deadline.setSingleShot(true);
            QObject::connect(&deadline, &QTimer::timeout, &wait, &QEventLoop::quit);
            deadline.start(5000);
            const bool trace = qEnvironmentVariableIsSet("DYNAMO_TRACE_CAPTURE");
            if (trace)
                qInfo() << "Attachment capture readiness start" << request << file
                        << "revision" << viewport_.document().revision() << "exposed" << viewport_.isExposed()
                        << "host active" << window_.isActiveWindow()
                        << "application state" << QApplication::applicationState()
                        << "modal open" << (QApplication::activeModalWidget() != nullptr);
            // Modal dismissal can also withdraw exposure after the readiness wait starts.
            const auto activate_host = [&] {
                window_.raise();
                window_.activateWindow();
            };
            struct ExposureLoss final : QObject {
                std::function<void()> lost;
                bool eventFilter(QObject* watched, QEvent* event) override {
                    if (event->type() == QEvent::Expose && !static_cast<QWindow*>(watched)->isExposed())
                        lost();
                    return false;
                }
            } exposure_loss;
            bool presented = false;
            bool activated_after_loss = false;
            int recovery_requests = 0;
            bool injected = false;
            const auto withdraw_exposure = [&] {
                injected = true;
                viewport_.hide();
            };
            exposure_loss.lost = [&] {
                if (activated_after_loss || (exercise_exposure && !injected)) return;
                activated_after_loss = true;
                QTimer::singleShot(0, &wait, [&] {
                    if (presented || !deadline.isActive() || viewport_.isExposed()) return;
                    ++recovery_requests;
                    if (trace || exercise_exposure)
                        qInfo() << "Attachment capture restoring exposure" << request << file;
                    if (exercise_exposure) viewport_.show();
                    activate_host();
                });
            };
            viewport_.installEventFilter(&exposure_loss);
            if (!viewport_.isExposed()) activate_host();
            viewport_.observe_outline_frames([&] {
                if (exercise_exposure && !injected) {
                    withdraw_exposure();
                    return;
                }
                presented = true;
                wait.quit();
            });
            if (exercise_exposure && viewport_.isExposed()) withdraw_exposure();
            viewport_.redraw();
            if (!presented) wait.exec();
            viewport_.removeEventFilter(&exposure_loss);
            if (exercise_exposure && !viewport_.isVisible()) viewport_.show();
            viewport_.observe_outline_frames({});
            if (!presented || !deadline.isActive()) {
                qWarning() << "Attachment capture waiting for a presented frame" << request << file
                           << "exposed" << viewport_.isExposed() << "revision" << viewport_.document().revision()
                           << "elapsed ms" << capture_elapsed.elapsed();
                return false;
            }
            if (exercise_exposure && recovery_requests != 1) {
                qWarning() << "Capture lifecycle activation count" << request << recovery_requests;
                return false;
            }
            if (trace)
                qInfo() << "Attachment capture ready" << request << file << "elapsed ms" << capture_elapsed.elapsed();
            const auto following_path = QDir(proof_path).filePath("replacement-undo-following.png");
            const auto following_request = exercise_exposure ? viewport_.reserve_capture_id() : 0;
            ExposureLoss overlap_exposure;
            const bool inject_overlap_loss = exercise_exposure &&
                qEnvironmentVariableIsSet("DYNAMO_TEST_OVERLAP_EXPOSURE_LOSS");
            bool overlap_loss_injected = false;
            bool overlap_activation_requested = false;
            bool overlap_recovered = false;
            if (exercise_exposure) {
                overlap_exposure.lost = [&] {
                    if (overlap_activation_requested || result->followup_saved ||
                        (inject_overlap_loss && !overlap_loss_injected)) return;
                    overlap_activation_requested = true;
                    QTimer::singleShot(0, &wait, [&] {
                        if (!deadline.isActive() || viewport_.isExposed() || result->followup_saved) return;
                        overlap_recovered = true;
                        if (trace) qInfo() << "Attachment capture restoring overlap exposure" << following_request;
                        if (overlap_loss_injected) viewport_.show();
                        activate_host();
                    });
                };
                viewport_.installEventFilter(&overlap_exposure);
                viewport_.observe_outline_frames([&] {
                    if (result->following) return;
                    result->following = true;
                    viewport_.capture(following_path, [result, tracked](bool okay) {
                        result->followup_saved = okay;
                        if (tracked) tracked->quit();
                    }, following_request);
                    if (inject_overlap_loss) {
                        overlap_loss_injected = true;
                        viewport_.hide();
                    }
                });
            }
            viewport_.capture(path, [result, tracked, exercise_exposure](bool okay) {
                result->finished = true;
                result->saved = okay;
                if (tracked && !exercise_exposure) tracked->quit();
            }, request);
            if (!result->finished || exercise_exposure) wait.exec();
            if (exercise_exposure) {
                viewport_.removeEventFilter(&overlap_exposure);
                viewport_.observe_outline_frames({});
                if (!result->finished || !result->followup_saved || (inject_overlap_loss && !overlap_recovered)) {
                    qWarning() << "Overlapping capture completion failed" << request << following_request
                               << result->finished << result->followup_saved << overlap_recovered;
                    return false;
                }
                qInfo() << "Overlapping capture completions verified" << request;
            }
            if (!result->saved) {
                qWarning() << "Attachment capture did not publish" << request << file << "callback delivered" << result->finished
                           << "elapsed ms" << capture_elapsed.elapsed();
                return false;
            }
            QFile pixels(path);
            if (!pixels.open(QIODevice::ReadOnly)) {
                qWarning() << "Attachment capture PNG open failed" << request << file;
                return false;
            }
            const auto bytes = pixels.readAll();
            const auto image = render::decode_png({reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                                   static_cast<std::size_t>(bytes.size())});
            if (!image) {
                qWarning() << "Attachment capture PNG decode failed" << request << file;
                return false;
            }
            std::size_t count = 0;
            for (std::size_t at = 0; at + 3 < image->rgba.size(); at += 4) {
                if (component == 3) {
                    if (image->rgba[at] > 190 && image->rgba[at + 1] > 190 && image->rgba[at + 2] < 45) ++count;
                } else {
                    const auto primary = static_cast<std::size_t>(component);
                    if (image->rgba[at + primary] > 190 && image->rgba[at + (primary + 1) % 3] < 45 &&
                        image->rgba[at + (primary + 2) % 3] < 45) ++count;
                }
            }
            if (trace || count <= 100)
                qInfo() << "Attachment capture pixel validation" << request << file << count << (count > 100);
            if (exercise_exposure && count > 100)
                qInfo() << "Attachment capture lifecycle verified" << request << recovery_requests;
            return count > 100;
        };
        if (!actions_.invoke("viewport.frame_all") || !capture_contains("green-front.png", 1))
            return fail(__LINE__);
        viewport_.select_object(front);
        refresh();
        if (auto* focused = QApplication::focusWidget()) focused->clearFocus();
        QKeyEvent draw_order_key(QEvent::KeyPress, Qt::Key_Minus, Qt::NoModifier, "-");
        QCoreApplication::sendEvent(&viewport_, &draw_order_key);
        if (!order(green, red) ||
            !capture_contains("red-front.png", 0) || !project.undo() || !order(red, green) ||
            !project.redo() || !order(green, red) || !project.undo()) return fail(__LINE__);
        viewport_.select_object(front);
        if (!viewport_.exercise_attachment_hover(green, true)) return fail(__LINE__);
        const auto skin_revision = project.revision();
        const auto skin_history = project.history_usage();
        const auto skin_dirty = project.dirty();
        const auto default_before_preview = project.object(default_skin);
        const auto alternate_before_preview = project.object(alternate_skin);
        const auto slot_before_preview = project.object(front);
        if (!actions_.invoke("editor.general.previous_skin") || viewport_.active_skin(ids[0]) != alternate_skin ||
            !order(red, blue)) return fail(__LINE__);
        if (viewport_.exercise_attachment_hover(green, false) ||
            !viewport_.exercise_attachment_hover(blue, true)) return fail(__LINE__);
        if (!capture_contains("blue-skin.png", 2) ||
            !actions_.invoke("editor.general.next_skin") || viewport_.active_skin(ids[0]) != default_skin ||
            !order(red, green)) return fail(__LINE__);
        if (project.revision() != skin_revision || project.dirty() != skin_dirty ||
            project.history_usage().undo_entries != skin_history.undo_entries ||
            project.history_usage().redo_entries != skin_history.redo_entries ||
            project.object(default_skin) != default_before_preview ||
            project.object(alternate_skin) != alternate_before_preview ||
            project.object(front) != slot_before_preview) return fail(__LINE__);
        qInfo("Native skin preview and read-only restoration verified");

        viewport_.select_object(green);
        if (!actions_.invoke("rig.attachment_configure") || !choose_row("attachment.image", image_names[2]) || !order(red, green) || !capture_contains("replacement.png", 2) ||
            !project.undo() || !capture_contains("replacement-undo.png", 1, true)) return fail(__LINE__);

        const auto original_region = project.object(green);
        const auto resize_revision = project.revision();
        const auto resize_history = project.history_usage();
        const std::array region_edits{std::pair{"region.width", 58.0}, std::pair{"region.height", 52.0},
            std::pair{"region.pivot_x", 0.25}, std::pair{"region.pivot_y", 0.75}, std::pair{"region.u_min", 0.125},
            std::pair{"region.v_min", 0.25}, std::pair{"region.u_max", 0.875}, std::pair{"region.v_max", 0.75}};
        if (!actions_.invoke("rig.attachment_configure") || !choose_row("attachment.image", image_names[0])) return fail(__LINE__);
        for (const auto& [field, value] : region_edits)
            if (!enter_row_number(QString::fromLatin1(field), value)) return fail(__LINE__);
        const auto resize_steps = project.history_usage().undo_entries - resize_history.undo_entries;
        if (resize_steps != region_edits.size() + 1 || project.revision() != resize_revision + resize_steps)
            return fail(__LINE__);
        const auto repeat = [&](auto step) {
            for (std::size_t i = 0; i < resize_steps; ++i)
                if (!step()) return false;
            return true;
        };
        const auto resized_region = project.object(green);
        if (!resized_region || resized_region->asset == original_region->asset) return fail(__LINE__);
        const auto& adjusted = std::get<RegionDefinition>(resized_region->rig);
        if (adjusted.dimensions != Vector2{58, 52} || adjusted.pivot != Vector2{0.25, 0.75} ||
            adjusted.uv != std::array{0.125, 0.25, 0.875, 0.75} ||
            !capture_contains("replacement-cropped.png", 0) ||
            !repeat([&] { return project.undo().has_value(); }) || project.object(green) != original_region ||
            !repeat([&] { return project.redo().has_value(); }) || project.object(green) != resized_region ||
            !repeat([&] { return project.undo().has_value(); }) || project.object(green) != original_region) return fail(__LINE__);

        constexpr auto missing_path = "fixture-missing-artwork.png";
        constexpr auto invalid_path = "fixture-invalid-artwork.png";
        const QByteArray invalid_png("This file is deliberately not a PNG.");
        QFile invalid_image(directory.filePath(invalid_path));
        if (!invalid_image.open(QIODevice::WriteOnly) ||
            invalid_image.write(invalid_png) != invalid_png.size() || !invalid_image.flush()) return fail(__LINE__);
        invalid_image.close();
        for (const auto* rejected_path : {missing_path, invalid_path}) {
            if (!project.execute(RegisterAsset{rejected_path, {}})) return fail(__LINE__);
            const auto revision = project.revision();
            const auto history = project.history_usage();
            if (!actions_.invoke("rig.attachment_configure") || !choose_row("attachment.image", rejected_path) ||
                !image_rows_->problem().contains("supported PNG") || !image_rows_->problem().contains("missing") ||
                qobject_cast<QComboBox*>(row_editor("attachment.image"))->currentText() == rejected_path ||
                project.revision() != revision || project.history_usage().undo_entries != history.undo_entries ||
                project.history_usage().redo_entries != history.redo_entries ||
                project.object(green) != original_region || !project.undo()) return fail(__LINE__);
        }
        if (!invalid_image.open(QIODevice::ReadOnly) || invalid_image.readAll() != invalid_png) return fail(__LINE__);

        viewport_.select_object(front);
        if (!actions_.invoke("rig.slot_configure") || !choose_row("slot.blend", "Additive") ||
            !capture_contains("overlap-additive.png", 3) ||
            !project.undo() || !capture_contains("overlap-normal.png", 1)) return fail(__LINE__);

        viewport_.select_object(alternate_skin);
        if (!actions_.invoke("rig.skin_configure") || !choose_skin_image("Green image")) return fail(__LINE__);
        viewport_.choose_skin(alternate_skin, ids[0]);
        if (!order(red, green) || !project.undo() || !order(red, blue)) return fail(__LINE__);
        viewport_.choose_skin(default_skin, ids[0]);

        const auto duplicate_selected = [&]() { return actions_.invoke("rig.bone_duplicate") && answer_row_name({}); };
        const auto delete_selected = [&]() { return actions_.invoke("selection.delete"); };
        viewport_.select_object(blue);
        if (!duplicate_selected()) return fail(__LINE__);
        const auto blue_copy = viewport_.selected_object();
        if (blue_copy == blue || !project.object(blue_copy) ||
            std::get<MeshAttachmentDefinition>(project.object(blue_copy)->rig).mesh != ids[3] ||
            !delete_selected() || project.object(blue_copy)) return fail(__LINE__);
        viewport_.select_object(alternate_skin);
        if (!duplicate_selected()) return fail(__LINE__);
        const auto skin_copy = viewport_.selected_object();
        if (skin_copy == alternate_skin || !project.object(skin_copy) ||
            project.object(skin_copy)->rig != project.object(alternate_skin)->rig ||
            !delete_selected() || project.object(skin_copy)) return fail(__LINE__);
        const auto saved_mapping = project.object(default_skin);
        viewport_.select_object(green);
        if (!delete_selected() || project.object(green) || project.object(default_skin) == saved_mapping ||
            !capture_contains("missing-mapping.png", 0) || !project.undo() || project.object(default_skin) != saved_mapping || !order(red, green))
            return fail(__LINE__);

        auto surveyor = CharacterDefinition{ids[0], {}, {}};
        surveyor.regions[green].offset = Transform2D{{}, {12, 0}};
        surveyor.bones[ids[1]].length = 35;
        auto ember = CharacterDefinition{ids[0], {}, {}};
        ember.bones[ids[1]].length = 29;
        const auto character_defs = project.execute(std::array<ProjectCommand, 4>{
            CreateObject{"Beacon", {}, {}, {}, CharacterDefinition{ids[0], {}, {}}},
            CreateObject{"Ember", {}, {}, {}, std::move(ember)},
            CreateObject{"Twilight", {}, {}, {}, CharacterDefinition{ids[0], alternate_skin, {}}},
            CreateObject{"Surveyor", {}, {}, {}, std::move(surveyor)}});
        if (!character_defs) return fail(__LINE__);
        const auto& characters = character_defs->created_objects;
        const auto first = characters[0], second = characters[1];
        const auto third = characters[2], fourth = characters[3];
        const auto twilight_before = project.object(third), surveyor_before = project.object(fourth);
        viewport_.preview_character(third);
        if (!order(red, blue) || !capture_contains("twilight.png", 2)) return fail(__LINE__);
        viewport_.preview_character(fourth);
        if (!order(red, green) || !capture_contains("surveyor.png", 1)) return fail(__LINE__);
        viewport_.preview_character({});
        const auto master = project.object(green), peer = project.object(first);
        viewport_.select_object(second);
        const auto before_change = project.revision();
        if (!actions_.invoke("character.artwork") || QApplication::activeModalWidget() ||
            !open_change(character_sections_->images(), "Green image") || project.revision() != before_change ||
            !choose_character("image", image_names[2]) || !enter_character("offset-x", 1) ||
            project.revision() != before_change + 2) return fail(__LINE__);
        const auto edited = project.object(second);
        const auto& override = std::get<CharacterDefinition>(edited->rig).regions.at(green);
        if (!override.offset || override.offset->translation.x != 1 ||
            !project.undo() || std::get<CharacterDefinition>(project.object(second)->rig).regions.at(green).offset ||
            !project.undo() || !std::get<CharacterDefinition>(project.object(second)->rig).regions.empty() ||
            !project.redo() || !project.redo() || project.object(second) != edited) return fail(__LINE__);
        viewport_.preview_character(second);
        viewport_.select_object(front);
        const auto linked_order_revision = project.revision();
        QKeyEvent linked_order_key(QEvent::KeyPress, Qt::Key_Minus, Qt::NoModifier, "-");
        QCoreApplication::sendEvent(&viewport_, &linked_order_key);
        if (project.revision() != linked_order_revision || slot_order(front) != 1)
            return fail(__LINE__);
        if (!capture_contains("linked-override.png", 2)) return fail(__LINE__);
        viewport_.preview_character(first);
        if (!capture_contains("linked-inherited.png", 1) || master != project.object(green) ||
            peer != project.object(first)) return fail(__LINE__);
        viewport_.preview_character({});

        viewport_.select_object(second);
        const auto original_skin = project.object(default_skin);
        if (!actions_.invoke("character.mesh_attachment") || QApplication::activeModalWidget()) return fail(__LINE__);
        const auto mapping_choice = [&] {
            auto* mapping = character_field<QComboBox>("mapping");
            for (int i = 0; mapping && i < mapping->count(); ++i)
                if (mapping->itemText(i).startsWith("Front artwork") && mapping->itemText(i).endsWith("/ art")) {
                    mapping->setCurrentIndex(i);
                    return true;
                }
            return false;
        };
        const auto mesh_revision = project.revision();
        if (!mapping_choice() || press_character("assign") || !choose_character("mesh", "Blue mesh") ||
            project.revision() != mesh_revision || !press_character("assign") ||
            viewport_.selected_object() != second) return fail(__LINE__);
        const auto assigned = project.object(second);
        const auto& variant = std::get<CharacterDefinition>(assigned->rig);
        const auto variant_record = project.object(variant.skin);
        if (!variant_record || project.revision() != mesh_revision + 1 ||
            variant.regions != std::get<CharacterDefinition>(edited->rig).regions ||
            project.object(default_skin) != original_skin || project.object(first) != peer ||
            project.object(third) != twilight_before || project.object(fourth) != surveyor_before ||
            !project.undo() || project.object(variant.skin) || project.object(second) != edited ||
            !project.redo() || project.object(second) != assigned)
            return fail(__LINE__);
        viewport_.preview_character(second);
        if (!order(red, blue) || !capture_contains("linked-mesh-variant.png", 2))
            return fail(__LINE__);
        viewport_.preview_character({});

        const auto inherited_mesh = project.object(ids[3]);
        const auto weight_revision = project.revision();
        viewport_.preview_character(second);
        viewport_.select_object(blue);
        // The command opens the Weights tab on the shown image and leaves the project alone.
        if (!actions_.invoke("mesh.edit_character_weights") || QApplication::activeModalWidget() ||
            !viewport_.weight_tool_active() || viewport_.selected_object() != blue ||
            project.revision() != weight_revision) return fail(__LINE__);
        auto weight_link = std::get<CharacterDefinition>(assigned->rig);
        weight_link.mesh_weights[ids[3]] = {std::get<MeshDefinition>(inherited_mesh->rig).topology_revision,
                                            {{mesh.vertices.front().id, {{ids[2], 1}}}}};
        if (!project.execute(UpdateRig{second, std::move(weight_link)})) return fail(__LINE__);
        const auto weighted = project.object(second);
        const auto& weights = std::get<CharacterDefinition>(weighted->rig).mesh_weights;
        const auto row = weights.find(ids[3]);
        if (row == weights.end() || row->second.vertices.size() != 1 ||
            !row->second.vertices.contains(mesh.vertices.front().id) ||
            row->second.vertices.at(mesh.vertices.front().id) != std::vector<MeshInfluence>{{ids[2], 1}} ||
            project.object(ids[3]) != inherited_mesh || project.object(first) != peer ||
            project.object(third) != twilight_before || project.object(fourth) != surveyor_before)
            return fail(__LINE__);
        viewport_.select_object(second);
        if (!actions_.invoke("mesh.edit_character_weights") || !press_character("weights-reset") ||
            press_character("weights-reset") || project.object(second) != assigned ||
            !project.undo() || project.object(second) != weighted ||
            !project.redo() || project.object(second) != assigned ||
            !project.undo() || project.object(second) != weighted)
            return fail(__LINE__);
        viewport_.preview_character({});

        const auto bone_tip = [&](ObjectId character) {
            viewport_.preview_character(character);
            viewport_.prepare_authoring_frame();
            return viewport_.inspector_bone_tip(ids[1]);
        };
        std::array<Vector2, 4> inherited_tips;
        for (std::size_t i = 0; i < characters.size(); ++i) {
            const auto tip = bone_tip(characters[i]);
            if (!tip) return fail(__LINE__);
            inherited_tips[i] = *tip;
        }
        if (inherited_tips[3].x - inherited_tips[0].x != 11) return fail(__LINE__);
        viewport_.preview_character({});
        const auto master_bone = project.object(ids[1]);
        auto translated = master_bone->local;
        const Vector2 delta{15, 0};
        translated.translation = translated.translation + delta;
        if (!project.execute(UpdateTransform{ids[1], translated})) return fail(__LINE__);
        for (std::size_t i = 0; i < characters.size(); ++i)
            if (bone_tip(characters[i]) != inherited_tips[i] + delta) return fail(__LINE__);
        if (project.object(second) != weighted || project.object(first) != peer ||
            project.object(third) != twilight_before || project.object(fourth) != surveyor_before ||
            !project.undo() || bone_tip(first) != inherited_tips.front() ||
            !project.redo() || bone_tip(first) != inherited_tips.front() + delta ||
            !project.undo() || project.object(ids[1]) != master_bone) return fail(__LINE__);
        viewport_.preview_character({});

        const auto clip = project.execute(CreateObject{"Slot animation", {}, {}, {},
            AnimationDefinition{.rig = ids[0], .duration = 48000}});
        if (!clip || !property_animation_) return fail(__LINE__);
        const auto clip_id = clip->created_objects.front();
        property_animation_->refresh();
        viewport_.select_object(front);
        if (!actions_.invoke("animation.mode") || !choose_key(front, "mesh") || !order(red, blue)) return fail(__LINE__);
        const auto field = [&](const QString& name, double value) {
            refresh();
            property_selector_->setCurrentText(name);
            if (property_selector_->currentText() != name) return false;
            property_number_->setValue(value);
            QMetaObject::invokeMethod(property_number_, "editingFinished", Qt::DirectConnection);
            return true;
        };
        const auto revision = project.revision();
        if (!field("Tint red", 0.75) || !field("Tint alpha", 0.5)) return fail(__LINE__);
        auto* scrub = property_value_label_;
        const auto pointer = [&](QEvent::Type type, int dx, Qt::MouseButton button, Qt::MouseButtons held) {
            const auto at = scrub->rect().center() + QPoint(dx, 0);
            QMouseEvent event(type, at, scrub->mapToGlobal(at), button, held, {});
            QCoreApplication::sendEvent(scrub, &event);
        };
        pointer(QEvent::MouseButtonPress, 0, Qt::LeftButton, Qt::LeftButton);
        pointer(QEvent::MouseMove, -20, Qt::NoButton, Qt::LeftButton);
        if (!property_scrub_ || property_number_->value() != 0.3 || project.revision() != revision)
            return fail(__LINE__);
        QKeyEvent cancel(QEvent::KeyPress, Qt::Key_Escape, {});
        QCoreApplication::sendEvent(scrub, &cancel);
        if (property_scrub_ || property_number_->value() != 0.5 || !field("Draw order", -1) ||
            project.revision() != revision || !order(blue, red) || !capture_contains("animated-order.png", 0) ||
            !actions_.invoke("animation.key_edited") || project.revision() != revision + 1 ||
            !keyed_here_(front, AnimationChannel::attachment) || !keyed_here_(front, AnimationChannel::draw_order) ||
            !project.undo() || !project.redo()) return fail(__LINE__);
        if (!actions_.invoke("animation.next_frame") || !actions_.invoke("animation.auto_key") ||
            !field("Tint alpha", 0.75) || !keyed_here_(front, AnimationChannel::tint_a) ||
            project.revision() != revision + 4 || !actions_.invoke("animation.mode") || !order(red, green))
            return fail(__LINE__);

        const auto watermark = project.animation_key_watermark(clip_id);
        if (!project.execute(EditAnimationKeys{clip_id, {
                {ids[1], AnimationChannel::translation_x, watermark + 1, AnimationKey{watermark + 1, 0, 0.0}},
                {ids[1], AnimationChannel::translation_x, watermark + 2, AnimationKey{watermark + 2, 24000, 24.0}}}}))
            return fail(__LINE__);
        const auto compiled = compile_animation(project, clip_id);
        if (!compiled) return fail(__LINE__);
        const auto playback_revision = project.revision();
        for (std::size_t i = 0; i < characters.size(); ++i) {
            const auto tick = static_cast<AnimationTick>(i * 6000);
            viewport_.preview_character(characters[i]);
            viewport_.animate_clip(*compiled, tick);
            viewport_.prepare_authoring_frame();
            if (viewport_.inspector_bone_tip(ids[1]) !=
                inherited_tips[i] + Vector2{static_cast<double>(i * 6), 0}) return fail(__LINE__);
        }
        viewport_.preview_character(first);
        viewport_.animate_clip(*compiled, 0);
        viewport_.prepare_authoring_frame();
        if (viewport_.inspector_bone_tip(ids[1]) != inherited_tips[0] ||
            project.revision() != playback_revision) return fail(__LINE__);
        viewport_.animate_clip({}, 0);
        viewport_.preview_character({});

        const auto persisted = std::array{front, back, red, green, blue, default_skin, alternate_skin, ids[3],
                                          clip_id, first, second, third, fourth, variant.skin};
        std::vector<std::optional<ObjectRecord>> records;
        for (auto id : persisted) records.push_back(project.object(id));
        const auto path = viewport_.project_path();
        if (path.isEmpty() || !viewport_.save_project(path)) return fail(__LINE__);
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return fail(__LINE__);
        const auto original = file.readAll();
        file.close();
        viewport_.new_project();
        if (!viewport_.open_project(path) || !order(red, green) || !viewport_.save_project(path) ||
            !file.open(QIODevice::ReadOnly) || file.readAll() != original) return fail(__LINE__);
        for (std::size_t i = 0; i < persisted.size(); ++i)
            if (viewport_.document().object(persisted[i]) != records[i]) return fail(__LINE__);
        viewport_.preview_character(second);
        if (!order(red, blue) || !capture_contains("linked-mesh-reopened.png", 2)) return fail(__LINE__);
        viewport_.preview_character({});
        if (qEnvironmentVariableIsSet("DYNAMO_ATTACHMENT_EVIDENCE")) {
            const QDir preserved(QDir(proof_path).filePath("project"));
            if (!QDir().mkpath(preserved.absolutePath())) return fail(__LINE__);
            const auto write = [&](const QString& name, const QByteArray& bytes) {
                QSaveFile output(preserved.filePath(name));
                return output.open(QIODevice::WriteOnly) && output.write(bytes) == bytes.size() && output.commit();
            };
            if (!write("Four Characters.dynamo", original) || !preserved.mkpath("../source"))
                return fail(__LINE__);
            QFile recovered_image(directory.filePath("../source/source.png"));
            if (!recovered_image.open(QIODevice::ReadOnly) ||
                !write("../source/source.png", recovered_image.readAll())) return fail(__LINE__);
            for (const auto* name : image_names) {
                QFile input(directory.filePath(QString::fromLatin1(name)));
                if (!input.open(QIODevice::ReadOnly) || !write(QString::fromLatin1(name), input.readAll()))
                    return fail(__LINE__);
            }
        }
        auto& reopened = viewport_.document();
        // Exercise the same menu and modal used by desktop authoring.
        auto* rig_menu = window_.findChild<QMenu*>("dynamo.rig-menu");
        if (!rig_menu) return fail(__LINE__);
        const auto menu_action = [&](const QString& id) -> QAction* {
            return ui::find_menu_action(*rig_menu, id);
        };
        auto* duplicate = menu_action(QStringLiteral("rig.duplicate"));
        auto* unique = menu_action(QStringLiteral("character.make_unique"));
        if (!duplicate || !unique) return fail(__LINE__);
        const auto choose_menu_action = [&](QAction* action, const QString& scope, auto interrupt) {
            bool visited = false;
            auto* owner = ui::owning_menu(*rig_menu, action);
            if (!owner) return false;
            owner->popup(window_.mapToGlobal(QPoint(32, 32)));
            if (!action->isEnabled()) {
                owner->hide();
                return false;
            }
            owner->setActiveAction(action);
            QTimer completion;
            QObject::connect(&completion, &QTimer::timeout, &window_, [&] {
                if (auto* dialog = window_.findChild<QInputDialog*>(); dialog && dialog->isVisible()) {
                    completion.stop();
                    visited = dialog->labelText().contains(scope);
                    interrupt();
                    dialog->accept();
                }
            });
            completion.start(1);
            QKeyEvent activate(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QCoreApplication::sendEvent(owner, &activate);
            owner->hide();
            return visited;
        };
        const auto named = [&](const std::string& name) {
            for (const auto id : reopened.traversal())
                if (reopened.object(id)->name == name) return id;
            return ObjectId{};
        };
        const auto originals = reopened.traversal();
        std::vector<ObjectRecord> original_records;
        for (const auto id : originals) original_records.push_back(*reopened.object(id));
        const auto unchanged = [&](ObjectId except = {}) {
            return std::ranges::all_of(original_records, [&](const ObjectRecord& record) {
                return record.id == except || reopened.object(record.id) == record;
            });
        };
        const auto initial_history = reopened.history_usage();
        const auto initial_revision = reopened.revision();
        viewport_.select_object(ids[1]);
        rig_menu->popup(window_.mapToGlobal(QPoint(32, 32)));
        const bool unsupported = !unique->isEnabled() && !duplicate->isEnabled();
        rig_menu->hide();
        if (!unsupported || actions_.invoke("character.make_unique") || actions_.invoke("rig.duplicate"))
            return fail(__LINE__);
        viewport_.select_object(second);
        if (!choose_menu_action(unique, "Linked character: Ember", [&] { viewport_.select_object(first); }) ||
            reopened.revision() != initial_revision || !unchanged() ||
            reopened.history_usage().undo_entries != initial_history.undo_entries ||
            reopened.history_usage().redo_entries != initial_history.redo_entries)
            return fail(__LINE__);

        viewport_.select_object(ids[0]);
        if (!choose_menu_action(duplicate, "4 linked characters", [] {}) ||
            reopened.revision() != initial_revision + 1 || !unchanged()) return fail(__LINE__);
        const auto copied_root = named("Artwork rig Copy");
        if (!copied_root) return fail(__LINE__);
        const auto rig_records = [&](ObjectId root) {
            std::vector<ObjectId> result{root};
            for (std::size_t i = 0; i < result.size(); ++i)
                for (const auto id : reopened.children(result[i])) result.push_back(id);
            return result;
        };
        const auto source_ids = rig_records(ids[0]);
        const auto copied_ids = rig_records(copied_root);
        if (source_ids.size() != copied_ids.size()) return fail(__LINE__);
        std::map<ObjectId, ObjectId> copied;
        for (std::size_t i = 0; i < source_ids.size(); ++i) {
            const auto source = reopened.object(source_ids[i]), copy = reopened.object(copied_ids[i]);
            if (std::ranges::find(originals, copy->id) != originals.end() ||
                source->rig.index() != copy->rig.index() || source->local != copy->local ||
                source->asset != copy->asset ||
                (i && (source->name != copy->name || copied.at(source->parent) != copy->parent)))
                return fail(__LINE__);
            copied.emplace(source->id, copy->id);
        }
        const auto copied_constraint = std::get<ConstraintDefinition>(reopened.object(copied.at(ids[4]))->rig);
        if (copied_constraint.bone != copied.at(ids[1]) || copied_constraint.target != copied.at(ids[2]) ||
            copied_constraint.enabled ||
            std::get<MeshAttachmentDefinition>(reopened.object(copied.at(blue))->rig).mesh != copied.at(ids[3]) ||
            !reopened.undo() || reopened.object(copied_root) || !unchanged() ||
            !reopened.redo() || rig_records(copied_root) != copied_ids) return fail(__LINE__);
        auto edited_copy = reopened.object(copied.at(ids[1]))->local;
        edited_copy.translation.x += 3;
        if (!reopened.execute(std::array<ProjectCommand, 2>{
                UpdateTransform{copied.at(ids[1]), edited_copy},
                OrderObjects{{copied.at(ids[2])}, copied_root, copied.at(ids[1])}}) || !unchanged())
            return fail(__LINE__);

        const auto owner_before = reopened.object(second);
        const auto tip_before = bone_tip(second);
        viewport_.select_object(second);
        const auto unique_revision = reopened.revision();
        if (!choose_menu_action(unique, "Linked character: Ember", [] {}) ||
            reopened.revision() != unique_revision + 1 || !unchanged(second)) return fail(__LINE__);
        const auto owner_after = reopened.object(second);
        const auto& independent = std::get<CharacterDefinition>(owner_after->rig);
        const auto unique_root = independent.skeleton;
        if (unique_root == ids[0] || unique_root == copied_root || !reopened.object(unique_root) ||
            independent != CharacterDefinition{unique_root, {}, {}})
            return fail(__LINE__);
        viewport_.preview_character({});
        viewport_.select_object(unique_root);
        refresh();
        if (inspector_edit_scope_->isHidden() ||
            !inspector_edit_scope_->text().contains("Master rig: Ember Rig"))
            return fail(__LINE__);
        const auto unique_ids = rig_records(unique_root);
        if (unique_ids.size() != source_ids.size()) return fail(__LINE__);
        std::map<ObjectId, ObjectId> remapped;
        for (std::size_t i = 0; i < source_ids.size(); ++i) remapped.emplace(source_ids[i], unique_ids[i]);
        const auto unique_mesh = std::get<MeshDefinition>(reopened.object(remapped.at(ids[3]))->rig);
        const auto& region_override = std::get<CharacterDefinition>(owner_before->rig).regions.at(green);
        const auto unique_region = reopened.object(remapped.at(green));
        if (std::get<BoneDefinition>(reopened.object(remapped.at(ids[1]))->rig).length != 29 ||
            unique_region->asset != region_override.image ||
            unique_region->local != reopened.object(green)->local * *region_override.offset ||
            std::get<MeshAttachmentDefinition>(reopened.object(remapped.at(blue))->rig).mesh != remapped.at(ids[3]) ||
            unique_mesh.vertices.front().influences != std::vector<MeshInfluence>{{remapped.at(ids[2]), 1}} ||
            !reopened.undo() || reopened.object(unique_root) || reopened.object(second) != owner_before ||
            !reopened.redo() || reopened.object(second) != owner_after || rig_records(unique_root) != unique_ids)
            return fail(__LINE__);
        const auto unique_tip = [&] {
            viewport_.preview_character(second);
            viewport_.prepare_authoring_frame();
            return viewport_.inspector_bone_tip(remapped.at(ids[1]));
        };
        if (!tip_before || unique_tip() != tip_before || !capture_contains("unique-rig.png", 2))
            return fail(__LINE__);
        if (!reopened.execute(UpdateTransform{ids[1], translated}) ||
            bone_tip(first) != inherited_tips.front() + delta || unique_tip() != tip_before ||
            !reopened.undo() || !unchanged(second))
            return fail(__LINE__);

        const auto copy_path = directory.filePath("Independent Rigs.dynamo");
        const auto final_ids = reopened.traversal();
        std::vector<ObjectRecord> final_records;
        for (const auto id : final_ids) final_records.push_back(*reopened.object(id));
        QFile saved(copy_path);
        if (!viewport_.save_project(copy_path) || !saved.open(QIODevice::ReadOnly)) return fail(__LINE__);
        const auto copy_bytes = saved.readAll();
        saved.close();
        if (!copy_bytes.contains("\"version\": 6") ||
            !viewport_.open_project(copy_path) || viewport_.document().traversal() != final_ids ||
            !viewport_.save_project(copy_path) || !saved.open(QIODevice::ReadOnly) || saved.readAll() != copy_bytes)
            return fail(__LINE__);
        for (std::size_t i = 0; i < final_ids.size(); ++i)
            if (viewport_.document().object(final_ids[i]) != final_records[i]) return fail(__LINE__);
        if (unique_tip() != tip_before || !capture_contains("unique-rig-reopened.png", 2))
            return fail(__LINE__);
        if (qEnvironmentVariableIsSet("DYNAMO_ATTACHMENT_EVIDENCE") &&
            !QFile::copy(copy_path, QDir(proof_path).filePath("project/Independent Rigs.dynamo")))
            return fail(__LINE__);
        if (!viewport_.open_project(path)) return fail(__LINE__);
        qInfo("Native Duplicate Rig and Make Unique verified ownership, history, Metal pixels and deterministic reopen");

#ifdef FOUNDATION_VIEWPORT_FORMAT
        const auto master_pin = ExternalRigPin{viewport_.document().id(), viewport_.document().revision()};
        const auto external_path = directory.filePath("PinnedArtwork.dynamo");
        if (!QFile::copy(path, external_path)) return fail(__LINE__);
        viewport_.new_project();
        auto& owner = viewport_.document();
        const auto owner_path = directory.filePath("ArtworkOwner.dynamo");
        if (!owner.execute(RegisterAsset{"fixture-blue.png", {}}) || !viewport_.save_project(owner_path))
            return fail(__LINE__);
        auto* external_action = menu_action("character.link_external");
        auto* refresh_action = menu_action("character.refresh");
        if (!external_action || !refresh_action) return fail(__LINE__);
        const auto activate_rig_menu = [&](QAction* action) {
            rig_menu->popup(window_.mapToGlobal(QPoint(32, 32)));
            const bool enabled = action->isEnabled();
            if (enabled) {
                rig_menu->setActiveAction(action);
                QKeyEvent accept(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
                QCoreApplication::sendEvent(rig_menu, &accept);
            }
            rig_menu->hide();
            return enabled;
        };
        bool link_verified = false;
        const auto link_revision = owner.revision();
        const auto link_history = owner.history_usage();
        QTimer link_dialog;
        QObject::connect(&link_dialog, &QTimer::timeout, &window_, [&] {
            auto* dialog = window_.findChild<QDialog*>("dynamo.external-link");
            if (!dialog || !dialog->isVisible()) return;
            link_dialog.stop();
            auto* source = dialog->findChild<QLineEdit*>("external.path");
            auto* label = dialog->findChild<QLineEdit*>("external.name");
            auto* list = dialog->findChild<QComboBox*>("external.rig");
            auto* identity = dialog->findChild<QLabel*>("external.identity");
            auto* problem = dialog->findChild<QLabel*>("rig.problem");
            auto* buttons = dialog->findChild<QDialogButtonBox*>();
            const auto controls = dialog->findChildren<QPushButton*>();
            const auto inspect = std::ranges::find_if(controls, [](const auto* button) {
                return button->text() == QStringLiteral("Load Source");
            });
            if (!source || !label || !list || !identity || !problem || !buttons || inspect == controls.end()) {
                dialog->reject();
                return;
            }
            auto* apply = buttons->button(QDialogButtonBox::Ok);
            source->setText(directory.filePath("Missing.dynamo"));
            (*inspect)->click();
            const bool missing = !apply->isEnabled() && !problem->text().isEmpty();
            source->setText(owner_path);
            (*inspect)->click();
            const bool self = !apply->isEnabled() && problem->text().contains("itself");
            source->setText(external_path);
            (*inspect)->click();
            label->setText("Pinned artwork character");
            if (!missing || !self || !apply->isEnabled() || !choose_item(*list, "Artwork rig") ||
                !identity->text().contains(QString::fromStdString(id_string(master_pin.document))) ||
                owner.revision() != link_revision || owner.history_usage().undo_entries != link_history.undo_entries) {
                dialog->reject();
                return;
            }
            apply->click();
            link_verified = !dialog->isVisible();
            if (!link_verified) {
                qWarning() << problem->text();
                dialog->reject();
            }
        });
        link_dialog.start(1);
        if (!activate_rig_menu(external_action) || !link_verified || owner.revision() != link_revision + 1 ||
            owner.history_usage().undo_entries != link_history.undo_entries + 1)
            return fail(__LINE__);
        const auto external_id = viewport_.selected_object();
        const auto linked_record = owner.object(external_id);
        if (!linked_record || std::get<CharacterDefinition>(linked_record->rig).external != master_pin ||
            owner.asset(linked_record->asset)->path != "PinnedArtwork.dynamo" ||
            !owner.undo() || owner.object(external_id) || owner.asset(linked_record->asset) ||
            !owner.redo() || owner.object(external_id) != linked_record)
            return fail(__LINE__);
        viewport_.preview_character(external_id);
        viewport_.select_object(external_id);
        refresh();
        if (!items_.contains(external_id) || items_.at(external_id)->text(1) != "External character" ||
            !items_.at(external_id)->toolTip(1).contains("PinnedArtwork.dynamo") ||
            !inspector_->text().contains("Pinned external rig") ||
            !inspector_->text().contains(QString::fromStdString(id_string(master_pin.document))))
            return fail(__LINE__);
        const auto trace_character_filter = [&](const char* stage) {
            const auto found = items_.find(external_id);
            const auto* row = found == items_.end() ? nullptr : found->second;
            const auto record = owner.object(external_id);
            const auto* character = record ? std::get_if<CharacterDefinition>(&record->rig) : nullptr;
            const auto stable_id = [](ObjectId id) { return QString::fromStdString(id_string(id)); };
            qInfo() << "Pinned character filter" << stage
                    << "type" << kind_filter_->currentIndex() << kind_filter_->currentText()
                    << "search-empty" << search_->text().trimmed().isEmpty()
                    << "row-id" << (row ? stable_id(item_id(*row)) : QString{})
                    << "expected-id" << stable_id(external_id)
                    << "row-type" << (row ? row->text(1) : QString{})
                    << "model-rows" << tree_->model()->rowCount()
                    << "row-hidden" << (row && row->isHidden())
                    << "parent-hidden" << (row && row->parent() && row->parent()->isHidden())
                    << "match" << (std::ranges::find(search_matches_, external_id) != search_matches_.end())
                    << "pinned" << bool(character && character->external)
                    << "selected" << stable_id(viewport_.selected_object())
                    << "session" << viewport_.project_session() << "revision" << owner.revision()
                    << "window-active" << window_.isActiveWindow() << "viewport-exposed" << viewport_.isExposed();
        };
        const bool trace_filter = qEnvironmentVariableIsSet("DYNAMO_TRACE_CAPTURE");
        if (trace_filter) trace_character_filter("before");
        kind_filter_->setCurrentText("Character");
        if (trace_filter) trace_character_filter("after");
        if (items_.at(external_id)->isHidden()) {
            if (!trace_filter) trace_character_filter("failed");
            return fail(__LINE__);
        }
        kind_filter_->setCurrentIndex(0);
        viewport_.preview_character({});
        viewport_.select_object(external_id);
        if (!actions_.invoke("character.artwork") || viewport_.previewed_character() != external_id ||
            !open_change(character_sections_->images(), "Green image") || !choose_character("image", image_names[2]) ||
            !capture_contains("external-override.png", 2) || !owner.undo() ||
            !capture_contains("external-inherited.png", 1) || !owner.redo())
            return fail(__LINE__);
        const auto peer_link = ProjectFormat::link_rig_dependency(owner, project_file_path(directory.absolutePath()),
            project_file_path(external_path), master_pin, ids[0], "External peer");
        if (!peer_link) return fail(__LINE__);
        const auto external_peer = peer_link->created_objects.front();
        const auto external_peer_record = owner.object(external_peer);
        const auto open_bone = [&](const char* action) {
            viewport_.select_object(external_id);
            return actions_.invoke(action) && !QApplication::activeModalWidget() &&
                open_change(character_sections_->bones(), "Artwork bone");
        };
        const auto inherited_record = owner.object(external_id);
        if (!open_bone("character.length") || !enter_character("length", 30)) return fail(__LINE__);
        const auto length_record = owner.object(external_id);
        if (!open_bone("character.translation") || !enter_character("position-x", 4) ||
            bone_tip(external_id) != inherited_tips.front() + Vector2{10, 0} ||
            bone_tip(external_peer) != inherited_tips.front() ||
            owner.object(external_peer) != external_peer_record ||
            !owner.undo() || owner.object(external_id) != length_record)
            return fail(__LINE__);
        const auto remove_change = [&] {
            if (!open_bone("character.reset_override")) return false;
            character_sections_->bones().remove().click();
            return true;
        };
        if (!remove_change() ||
            owner.object(external_id) != inherited_record ||
            !owner.undo() || owner.object(external_id) != length_record ||
            !owner.redo() || owner.object(external_id) != inherited_record ||
            !owner.undo() || owner.object(external_id) != length_record)
            return fail(__LINE__);
        auto* preview_action = menu_action("character.preview_external_animation");
        const auto playback_revision_before = owner.revision();
        const auto verify_external_playback = [&](ObjectId character, int position, Vector2 expected_tip) {
            if (!preview_action) return false;
            viewport_.select_object(character);
            bool passed = false;
            QTimer check;
            QElapsedTimer elapsed;
            QObject::connect(&check, &QTimer::timeout, &window_, [&] {
                auto* dialog = window_.findChild<QDialog*>("dynamo.external-animation");
                if (!dialog || !dialog->isVisible()) return;
                auto* slider = dialog->findChild<QSlider*>("external.playhead");
                auto* play = dialog->findChild<QPushButton*>("external.play");
                if (!slider || !play) { dialog->reject(); return; }
                if (!elapsed.isValid()) {
                    slider->setValue(position);
                    viewport_.prepare_authoring_frame();
                    if (viewport_.previewed_character() != character ||
                        viewport_.inspector_bone_tip(ids[1]) != expected_tip) {
                        dialog->reject();
                        return;
                    }
                    elapsed.start();
                    play->click();
                    return;
                }
                if (slider->value() != position) {
                    passed = true;
                    dialog->reject();
                } else if (elapsed.elapsed() >= 2000) dialog->reject();
            });
            check.start(10);
            return activate_rig_menu(preview_action) && passed;
        };
        viewport_.preview_character(external_id);
        if (!verify_external_playback(external_id, 5000, inherited_tips.front() + Vector2{30, 0}) ||
            !verify_external_playback(external_peer, 2500, inherited_tips.front() + Vector2{12, 0}) ||
            owner.revision() != playback_revision_before || owner.object(external_peer) != external_peer_record ||
            owner.object(external_id) != length_record)
            return fail(__LINE__);
        viewport_.preview_character(external_id);
        viewport_.select_object(external_id);
        auto weighted_external = std::get<CharacterDefinition>(length_record->rig);
        weighted_external.mesh_weights[ids[3]] = {0, {{{2, 1}, {{ids[2], 1}}}}};
        if (!owner.execute(UpdateRig{external_id, weighted_external})) return fail(__LINE__);
        const auto read_bytes = [](const QString& name) {
            QFile file(name);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
        };
        if (read_bytes(external_path) != original) return fail(__LINE__);
        auto updated_source = ProjectFormat::load(project_file_path(external_path));
        if (!updated_source || !(*updated_source)->execute(UpdateTransform{ids[1], translated}))
            return fail(__LINE__);
        const auto before_stale_source = owner.object(external_id);
        const auto before_stale_revision = owner.revision();
        const auto before_stale_history = owner.history_usage();
        // Checking the pin again on each edit keeps a changed source file from being mixed with older values.
        if (!open_bone("character.length") ||
            !ProjectFormat::save(**updated_source, project_file_path(external_path)) || !enter_character("length", 31) ||
            !character_sections_->problem().contains("pinned source") ||
            owner.object(external_id) != before_stale_source || owner.revision() != before_stale_revision ||
            owner.history_usage().undo_entries != before_stale_history.undo_entries ||
            owner.history_usage().redo_entries != before_stale_history.redo_entries)
            return fail(__LINE__);
        const auto source_bytes = read_bytes(external_path);
        const auto old_link = owner.object(external_id);
        const auto refresh_revision = owner.revision();
        const auto before_history = owner.history_usage();
        if (!activate_rig_menu(refresh_action) || owner.revision() != refresh_revision + 1 ||
            read_bytes(external_path) != source_bytes) return fail(__LINE__);
        auto expected_link = *old_link;
        const auto updated_revision = (*updated_source)->revision();
        std::get<CharacterDefinition>(expected_link.rig).external->revision = updated_revision;
        const auto refreshed = owner.object(external_id);
        viewport_.prepare_authoring_frame();
        refresh();
        if (refreshed != expected_link || !items_.contains(external_id) ||
            !inspector_->text().contains(QStringLiteral("Rig revision %1").arg(updated_revision)) ||
            viewport_.inspector_bone_tip(ids[1]) != inherited_tips.front() + delta + Vector2{6, 0} ||
            owner.object(external_peer) != external_peer_record ||
            owner.history_usage().undo_entries != before_history.undo_entries + 1 ||
            !owner.undo() || owner.object(external_id) != old_link ||
            !owner.redo() || owner.object(external_id) != refreshed ||
            !capture_contains("external-refreshed.png", 2)) return fail(__LINE__);

        const auto backup = directory.filePath("PinnedArtwork.accepted.dynamo");
        if (!QFile::rename(external_path, backup)) return fail(__LINE__);
        Project incompatible;
        if (!ProjectFormat::save(incompatible, project_file_path(external_path))) return fail(__LINE__);
        const auto incompatible_bytes = read_bytes(external_path);
        const auto failed_revision = owner.revision();
        const auto failed_history = owner.history_usage();
        bool diagnosed = false;
        QTimer warning_timer;
        QObject::connect(&warning_timer, &QTimer::timeout, &window_, [&] {
            auto* warning = window_.findChild<QMessageBox*>();
            if (!warning || !warning->isVisible()) return;
            warning_timer.stop();
            diagnosed = warning->text().contains("source identity changed");
            warning->accept();
        });
        warning_timer.start(1);
        if (!activate_rig_menu(refresh_action) || !diagnosed || owner.revision() != failed_revision ||
            owner.object(external_id) != refreshed || owner.history_usage().undo_entries != failed_history.undo_entries ||
            owner.history_usage().redo_entries != failed_history.redo_entries ||
            read_bytes(external_path) != incompatible_bytes ||
            !QFile::remove(external_path) || !QFile::rename(backup, external_path))
            return fail(__LINE__);

        auto source_ember = std::get<CharacterDefinition>((*updated_source)->object(second)->rig);
        source_ember.mesh_weights.clear();
        if (!(*updated_source)->execute(std::array<ProjectCommand, 2>{
                UpdateRig{second, source_ember}, SplitMeshEdge{ids[3], 0, {2, 1}, {2, 2}}}) ||
            !QFile::rename(external_path, backup) ||
            !ProjectFormat::save(**updated_source, project_file_path(external_path)))
            return fail(__LINE__);
        const auto incompatible_mesh = read_bytes(external_path);
        bool topology_diagnosed = false;
        QTimer topology_warning;
        QObject::connect(&topology_warning, &QTimer::timeout, &window_, [&] {
            auto* warning = window_.findChild<QMessageBox*>();
            if (!warning || !warning->isVisible()) return;
            topology_warning.stop();
            topology_diagnosed = warning->text().contains("topology revision") &&
                warning->text().contains(QStringLiteral("pinned revision %1").arg(updated_revision)) &&
                warning->text().contains("pin and overrides were retained");
            warning->accept();
        });
        topology_warning.start(1);
        if (!activate_rig_menu(refresh_action) || !topology_diagnosed ||
            owner.revision() != failed_revision || owner.object(external_id) != refreshed ||
            owner.object(external_peer) != external_peer_record ||
            owner.history_usage().undo_entries != failed_history.undo_entries ||
            owner.history_usage().redo_entries != failed_history.redo_entries ||
            read_bytes(external_path) != incompatible_mesh ||
            !QFile::remove(external_path) || !QFile::rename(backup, external_path))
            return fail(__LINE__);

        if (!owner.execute(DeleteObject{external_peer}) || !directory.mkpath("portable")) return fail(__LINE__);
        const auto portable = directory.filePath("portable/ArtworkOwner.dynamo");
        if (!viewport_.save_project(portable)) return fail(__LINE__);
        const auto portable_bytes = read_bytes(portable);
        if (portable_bytes.isEmpty() || !viewport_.open_project(portable) ||
            viewport_.document().object(external_id) != refreshed ||
            viewport_.document().asset(refreshed->asset)->path != "../PinnedArtwork.dynamo" ||
            !viewport_.save_project(portable) || read_bytes(portable) != portable_bytes ||
            read_bytes(external_path) != source_bytes) return fail(__LINE__);
        viewport_.preview_character(external_id);
        viewport_.select_object(external_id);
        const auto portable_session = viewport_.project_session();
        if (!open_change(character_sections_->bones(), "Artwork bone") || !viewport_.open_project(portable)) return fail(__LINE__);
        // The reopened project replaced the shown one, so the former fields write nothing.
        static_cast<void>(enter_character("length", 77));
        if (viewport_.project_session() == portable_session || viewport_.document().object(external_id) != refreshed ||
            viewport_.document().history_usage().undo_entries != 0 ||
            viewport_.document().history_usage().redo_entries != 0 ||
            read_bytes(external_path) != source_bytes)
            return fail(__LINE__);
        viewport_.preview_character(external_id);
        if (!capture_contains("external-portable.png", 2)) return fail(__LINE__);
        qInfo("External override authoring, inheritance, stale session and topology conflict verified");
        if (qEnvironmentVariableIsSet("DYNAMO_ATTACHMENT_EVIDENCE")) {
            const QDir external_evidence(QDir(proof_path).filePath("external"));
            if (!QDir().mkpath(external_evidence.filePath("portable")) ||
                !QFile::copy(portable, external_evidence.filePath("portable/ArtworkOwner.dynamo")) ||
                !QFile::copy(external_path, external_evidence.filePath("PinnedArtwork.dynamo")))
                return fail(__LINE__);
            for (const auto* image : image_names)
                if (!QFile::copy(directory.filePath(QString::fromLatin1(image)),
                                external_evidence.filePath(QString::fromLatin1(image)))) return fail(__LINE__);
        }
        qInfo("Native external link, compatible refresh, incompatible rejection and portable reopen verified");
#endif
        if (!viewport_.exercise_capture_teardown()) return fail(__LINE__);
        qInfo("Verified native attachment and skin authoring, painter-order Metal pixels, linked artwork isolation, animation and deterministic reopen");
        return true;
    }

    bool exercise_linked_mesh() {
        const auto fail = [](int line) { qWarning() << "Native linked mesh failed" << line; return false; };
        if (!property_animation_) return fail(__LINE__);
        if (animating_() && !actions_.invoke("animation.mode")) return fail(__LINE__);
        QTemporaryDir directory;
        if (!directory.isValid()) return fail(__LINE__);
        viewport_.new_project();
        auto& project = viewport_.document();
        std::array<AssetId, 3> assets;
        const std::array names{"red.png", "green.png", "blue.png"};
        for (std::size_t i = 0; i < names.size(); ++i) {
            std::vector<std::uint8_t> pixels{0, 0, 0, 255};
            pixels[i] = 255;
            const auto png = render::encode_png({1, 1, pixels});
            QFile file(directory.filePath(names[i]));
            if (png.empty() || !file.open(QIODevice::WriteOnly) ||
                file.write(reinterpret_cast<const char*>(png.data()), static_cast<qint64>(png.size())) !=
                    static_cast<qint64>(png.size())) return fail(__LINE__);
            file.close();
            const auto added = project.execute(RegisterAsset{names[i], {}});
            if (!added) return fail(__LINE__);
            assets[i] = added->created_assets.front();
        }
        const auto ref = rig_transaction_ref;
        MeshDefinition geometry;
        geometry.vertices = {{{2, 1}, {-20, -20}, {0, 1}, {{ref(1), 1}}},
                             {{2, 2}, {20, -20}, {1, 1}, {{ref(1), 1}}},
                             {{2, 3}, {20, 20}, {1, 0}, {{ref(1), 1}}},
                             {{2, 4}, {-20, 20}, {0, 0}, {{ref(1), 1}}}};
        geometry.triangles = {{{3, 1}, {{{2, 1}, {2, 2}, {2, 3}}}},
                              {{3, 2}, {{{2, 1}, {2, 3}, {2, 4}}}}};
        geometry.bones = {{ref(1), {}}};
        MeshAttachmentDefinition source{ref(4)};
        source.sequence = {{assets[0], assets[2]}, 0, 2, SequenceMode::hold};
        const auto fixture = project.execute(std::vector<ProjectCommand>{
            CreateObject{"Linked rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Root", ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Source slot", ref(1), {}, {}, SlotDefinition{0, "art"}},
            CreateObject{"Target slot", ref(1), {}, {}, SlotDefinition{1, "art"}},
            CreateObject{"Geometry", ref(0), {}, {}, geometry},
            CreateObject{"Source artwork", ref(2), {{}, {-35, 0}}, assets[0], source},
            CreateObject{"Target artwork", ref(3), {{}, {35, 0}}, assets[1], MeshAttachmentDefinition{ref(4)}},
            CreateObject{"FFD", ref(4), {}, {}, FfdVertexDefinition{{2, 2}, {2, 0}}},
            CreateObject{"Default", ref(0), {}, {}, SkinDefinition{true,
                {{ref(2), "art", ref(5)}, {ref(3), "art", ref(6)}}}},
            CreateObject{"Linked clip", {}, {}, {}, AnimationDefinition{ref(0), 48000, 24, {},
                {{ref(7), AnimationChannel::ffd_x, {{1, 0, 12.}}},
                 {ref(5), AnimationChannel::sequence_index, {{2, 0, 1., Interpolation::stepped}}}}}}});
        const auto path = directory.filePath("Linked.dynamo");
        if (!fixture || !viewport_.save_project(path)) return fail(__LINE__);
        const auto ids = fixture->created_objects;
        const auto original = project.object(ids[6]);
        const auto master = project.object(ids[4]);
        const auto source_record = project.object(ids[5]);
        viewport_.select_object(ids[6]);
        const auto configure = [&](bool ffd, bool sequence) {
            if (!actions_.invoke("rig.attachment_configure") || !choose_row("mesh_attachment.source", "Source artwork"))
                return false;
            const auto check = [&](const char* field, bool value) {
                auto* box = qobject_cast<QCheckBox*>(row_editor(QString::fromLatin1(field)));
                if (box && box->isChecked() != value) box->click();
                return box != nullptr;
            };
            return check("mesh_attachment.inherit_ffd", ffd) && check("mesh_attachment.inherit_sequence", sequence);
        };
        const auto revision = project.revision();
        const auto history = project.history_usage();
        // The source, FFD and sequence choices are one step each.
        if (!configure(false, true) || project.revision() != revision + 3 ||
            project.history_usage().undo_entries != history.undo_entries + 3) return fail(__LINE__);
        const auto repeat = [&](const char* action) {
            return actions_.invoke(QString::fromLatin1(action)) && actions_.invoke(QString::fromLatin1(action)) &&
                actions_.invoke(QString::fromLatin1(action));
        };
        const auto linked = project.object(ids[6]);
        if (!linked) return fail(__LINE__);
        const auto& definition = std::get<MeshAttachmentDefinition>(linked->rig);
        if (definition.source_attachment != ids[5] || definition.inherit_ffd || !definition.inherit_sequence ||
            !repeat("history.undo") || project.object(ids[6]) != original ||
            !repeat("history.redo") || project.object(ids[6]) != linked)
            return fail(__LINE__);
        const auto check_shape = [&](double delta) {
            viewport_.prepare_authoring_frame();
            const auto left = viewport_.evaluated_attachment_vertices(ids[5]);
            const auto right = viewport_.evaluated_attachment_vertices(ids[6]);
            if (left.size() != 4 || right.size() != 4) return false;
            const auto actual = left[1].x - left[0].x - (right[1].x - right[0].x);
            if (std::abs(actual - delta) > 1e-5) qWarning() << "Expected linked FFD difference" << delta << "actual" << actual;
            return std::abs(actual - delta) <= 1e-5;
        };
        if (!check_shape(0) || !property_animation_->exercise_ffd_reopened_clip(ids[9], 0) ||
            !check_shape(10)) return fail(__LINE__);
        viewport_.set_display_preferences({false, false, false});
        if (!actions_.invoke("viewport.frame_all")) return fail(__LINE__);
        const auto pixels = [&] {
            const auto output = directory.filePath("frame.png");
            const auto captured = std::make_shared<bool>();
            QEventLoop wait;
            const QPointer<QEventLoop> loop(&wait);
            viewport_.capture(output, [captured, loop](bool ok) { *captured = ok; if (loop) loop->quit(); });
            QTimer::singleShot(2000, &wait, &QEventLoop::quit);
            if (!*captured) wait.exec();
            QFile file(output);
            std::array<std::size_t, 3> count{};
            if (!*captured || !file.open(QIODevice::ReadOnly)) return count;
            const auto data = file.readAll();
            const auto image = render::decode_png({reinterpret_cast<const std::uint8_t*>(data.constData()),
                                                   static_cast<std::size_t>(data.size())});
            if (!image) return count;
            for (std::size_t i = 0; i < image->rgba.size(); i += 4)
                for (std::size_t c = 0; c < 3; ++c)
                    if (image->rgba[i+c] == 255 && image->rgba[i+(c+1)%3] == 0 &&
                        image->rgba[i+(c+2)%3] == 0) ++count[c];
            return count;
        };
        const auto inherited = pixels();
        if (inherited[0] || inherited[1] || inherited[2] < 100 || viewport_.gpu_deformed_vertices() < 8 ||
            !actions_.invoke("animation.mode")) return fail(__LINE__);
        viewport_.select_object(ids[6]);
        if (!configure(true, false) || !property_animation_->exercise_ffd_reopened_clip(ids[9], 0) ||
            !check_shape(0)) return fail(__LINE__);
        viewport_.set_display_preferences({false, false, false});
        if (!actions_.invoke("viewport.frame_all")) return fail(__LINE__);
        const auto independent = pixels();
        if (independent[0] || independent[1] < 100 || independent[2] < 100 ||
            // Turning FFD on and the sequence off are one step each.
            !actions_.invoke("history.undo") || !actions_.invoke("history.undo") ||
            project.object(ids[6]) != linked || !check_shape(10) ||
            !actions_.invoke("history.redo") || !actions_.invoke("history.redo") || !check_shape(0) ||
            project.object(ids[4]) != master || project.object(ids[5]) != source_record)
            return fail(__LINE__);
        const auto final = project.object(ids[6]);
        if (!viewport_.save_project(path) || !viewport_.open_project(path) ||
            viewport_.document().object(ids[6]) != final || viewport_.document().object(ids[4]) != master ||
            !property_animation_->exercise_ffd_reopened_clip(ids[9], 0) || !check_shape(0)) return fail(__LINE__);
        qInfo() << "Native linked mesh shared geometry, FFD and sequence inheritance, history and reopen verified"
                << inherited[2] << independent[1] << independent[2];
        return true;
    }

    bool exercise_image_sequence() {
        return exercise_image_sequence_attachment(false) && exercise_image_sequence_attachment(true);
    }

    bool exercise_image_sequence_attachment(bool mesh) {
        const auto fail = [mesh](int line) {
            qWarning() << "Native image sequence failed" << line << "mesh" << mesh;
            return false;
        };
        if (!property_animation_) return fail(__LINE__);
        if (animating_() && !actions_.invoke("animation.mode")) return fail(__LINE__);
        QTemporaryDir directory;
        if (!directory.isValid()) return fail(__LINE__);
        viewport_.new_project();
        auto& project = viewport_.document();
        const std::array names{"red.png", "green.png", "blue.png"};
        std::array<AssetId, 3> images;
        for (std::size_t i = 0; i < names.size(); ++i) {
            std::vector<std::uint8_t> bytes{0, 0, 0, 255};
            bytes[i] = 255;
            const auto png = render::encode_png({1, 1, std::move(bytes)});
            QFile file(directory.filePath(names[i]));
            if (png.empty() || !file.open(QIODevice::WriteOnly) ||
                file.write(reinterpret_cast<const char*>(png.data()), static_cast<qint64>(png.size())) !=
                    static_cast<qint64>(png.size())) return fail(__LINE__);
            const auto registered = project.execute(RegisterAsset{names[i], {}});
            if (!registered) return fail(__LINE__);
            images[i] = registered->created_assets.front();
        }
        const auto ref = rig_transaction_ref;
        std::vector<ProjectCommand> commands{
            CreateObject{"Sequence rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Root", ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Sequence slot", ref(1), {}, {}, SlotDefinition{0, "art"}}};
        if (mesh) {
            MeshDefinition geometry;
            geometry.vertices = {{{2, 1}, {-32, -32}, {0, 1}, {{ref(1), 1}}},
                                 {{2, 2}, {32, -32}, {1, 1}, {{ref(1), 1}}},
                                 {{2, 3}, {32, 32}, {1, 0}, {{ref(1), 1}}},
                                 {{2, 4}, {-32, 32}, {0, 0}, {{ref(1), 1}}}};
            geometry.triangles = {{{3, 1}, {{{2, 1}, {2, 2}, {2, 3}}}},
                                  {{3, 2}, {{{2, 1}, {2, 3}, {2, 4}}}}};
            geometry.bones = {{ref(1), {}}};
            commands.emplace_back(CreateObject{"Geometry", ref(0), {}, {}, geometry});
            commands.emplace_back(CreateObject{"Artwork", ref(2), {}, images[0], MeshAttachmentDefinition{ref(3)}});
        } else commands.emplace_back(CreateObject{"Artwork", ref(2), {}, images[0], RegionDefinition{}});
        const auto attachment_index = commands.size() - 1;
        commands.emplace_back(CreateObject{"Default", ref(0), {}, {}, SkinDefinition{true,
            {{ref(2), "art", ref(attachment_index)}}}});
        commands.emplace_back(CreateObject{"Sequence clip", {}, {}, {}, AnimationDefinition{ref(0), 144000}});
        const auto fixture = project.execute(commands);
        const auto path = directory.filePath("Sequence.dynamo");
        if (!fixture || !viewport_.save_project(path)) return fail(__LINE__);
        const auto attachment = fixture->created_objects.at(attachment_index);
        const auto clip = fixture->created_objects.back();
        viewport_.select_object(attachment);
        const auto original = project.object(attachment);
        const auto before_edit = project.revision();
        const auto depth = project.history_usage();
        const auto add_frame = [&](const char* name) {
            auto* menu = sequence_frames_->add().menu();
            QMetaObject::invokeMethod(menu, "aboutToShow", Qt::DirectConnection);
            for (auto* action : menu->actions())
                if (action->text() == name) {
                    action->trigger();
                    return true;
                }
            return false;
        };
        if (!actions_.invoke("rig.image_sequence") || !add_frame(names[0]) || !add_frame(names[2]) ||
            !add_frame(names[1]) || sequence_frames_->list().currentRow() != 2) return fail(__LINE__);
        sequence_frames_->up().click();
        if (project.revision() != before_edit + 4 || project.history_usage().undo_entries != depth.undo_entries + 4)
            return fail(__LINE__);
        const auto repeat = [&](const char* action) {
            for (int i = 0; i < 4; ++i)
                if (!actions_.invoke(QString::fromLatin1(action))) return false;
            return true;
        };
        const auto configured = project.object(attachment);
        if (!configured || image_sequence(configured->rig)->frames != std::vector<AssetId>(images.begin(), images.end()) ||
            !repeat("history.undo") || project.object(attachment) != original ||
            !repeat("history.redo") || project.object(attachment) != configured) return fail(__LINE__);
        const auto prepare = [&] {
            viewport_.set_display_preferences({false, false, false});
            viewport_.prepare_authoring_frame();
            return actions_.invoke("viewport.frame_all");
        };
        const auto color = [&](std::size_t channel) {
            const auto output = directory.filePath("frame.png");
            auto captured = std::make_shared<bool>();
            QEventLoop wait;
            const QPointer<QEventLoop> loop(&wait);
            viewport_.capture(output, [captured, loop](bool ok) { *captured = ok; if (loop) loop->quit(); });
            QTimer::singleShot(2000, &wait, &QEventLoop::quit);
            if (!*captured) wait.exec();
            QFile file(output);
            if (!*captured || !file.open(QIODevice::ReadOnly)) return false;
            const auto data = file.readAll();
            const auto image = render::decode_png({reinterpret_cast<const std::uint8_t*>(data.constData()),
                                                   static_cast<std::size_t>(data.size())});
            if (!image || !image->width || !image->height) return false;
            const auto center = (std::size_t{image->height / 2} * image->width + image->width / 2) * 4;
            for (std::size_t i = 0; i < 3; ++i) {
                if (image->rgba[center + i] != (i == channel ? 255 : 0)) {
                    qWarning() << "Expected color channel" << channel << "actual RGB"
                               << image->rgba[center] << image->rgba[center + 1] << image->rgba[center + 2];
                    return false;
                }
            }
            return true;
        };
        if (!prepare() || !color(0) || !property_animation_->exercise_ffd_reopened_clip(clip, 0) ||
            !prepare()) return fail(__LINE__);
        const auto select_property = [&](const char* title) {
            viewport_.select_object(attachment);
            refresh();
            const auto index = property_selector_->findText(title);
            if (index < 0) return false;
            property_selector_->setCurrentIndex(index);
            return property_input_->isEnabled();
        };
        const auto value = [&](const char* title, double number) {
            if (!select_property(title)) return false;
            property_number_->setValue(number);
            return QMetaObject::invokeMethod(property_number_, "editingFinished", Qt::DirectConnection);
        };
        const auto mode = [&](int index) {
            if (!select_property("Sequence playback")) return false;
            property_choice_->setCurrentIndex(index);
            return QMetaObject::invokeMethod(property_choice_, "activated", Qt::DirectConnection, Q_ARG(int, index));
        };
        const auto prekey = project.object(clip);
        const auto revision = project.revision();
        const auto history = project.history_usage();
        if (!value("Sequence frame index (0-based)", 1) || !value("Sequence frames per second", 2) ||
            !mode(2) || !color(1) || project.revision() != revision ||
            !actions_.invoke("animation.key_edited") || project.revision() != revision + 1 ||
            project.history_usage().undo_entries != history.undo_entries + 1 ||
            project.object(attachment) != configured) return fail(__LINE__);
        const auto loop_clip = project.object(clip);
        const auto& tracks = std::get<AnimationDefinition>(loop_clip->rig).tracks;
        for (const auto& [channel, expected] : std::array{
                std::pair{AnimationChannel::sequence_index, 1.}, std::pair{AnimationChannel::sequence_rate, 2.},
                std::pair{AnimationChannel::sequence_mode, 2.}}) {
            const auto track = std::ranges::find(tracks, channel, &AnimationTrack::channel);
            if (tracks.size() != 3 || track == tracks.end() || track->target != attachment ||
                track->keys.size() != 1 || track->keys[0].time != 0 ||
                track->keys[0].interpolation != Interpolation::stepped ||
                track->keys[0].value != std::variant<double, std::string>{expected}) return fail(__LINE__);
        }
        if (!actions_.invoke("history.undo") || project.object(clip) != prekey || !color(0) ||
            !actions_.invoke("history.redo") || project.object(clip) != loop_clip || !color(1) ||
            !property_animation_->exercise_ffd_reopened_clip(clip, 23999) || !color(1) ||
            !property_animation_->exercise_ffd_reopened_clip(clip, 24000) || !color(2) ||
            !property_animation_->exercise_ffd_reopened_clip(clip, 48000) || !color(0) ||
            !property_animation_->exercise_ffd_reopened_clip(clip, 24000) || !color(2))
            return fail(__LINE__);
        if (!property_animation_->exercise_ffd_reopened_clip(clip, 60000) || !mode(1) ||
            !actions_.invoke("animation.key_edited") || !color(1) ||
            !property_animation_->exercise_ffd_reopened_clip(clip, 144000) || !color(2))
            return fail(__LINE__);
        const auto once_clip = project.object(clip);
        if (!viewport_.save_project(path) || !viewport_.open_project(path) ||
            viewport_.document().object(attachment) != configured || viewport_.document().object(clip) != once_clip ||
            !property_animation_->exercise_ffd_reopened_clip(clip, 144000) || !prepare() || !color(2))
            return fail(__LINE__);
        qInfo() << "Native image sequence frame order, Hold/Once/Loop, stepped keys, Undo/Redo and reopen verified, mesh" << mesh;
        return true;
    }

    QWidget* row_editor(const QString& field) const {
        for (const auto* rows : row_groups())
            if (auto* editor = rows->editor(field)) return editor;
        return nullptr;
    }
    /// Picks a choice in a property row as a pointer or keyboard user would.
    bool choose_row(const QString& field, const QString& text) {
        auto* choice = qobject_cast<QComboBox*>(row_editor(field));
        if (!choice || !choice->isEnabled()) return false;
        for (int i = 0; i < choice->count(); ++i)
            if (choice->itemText(i) == text || choice->itemText(i).startsWith(text + " [")) {
                choice->setCurrentIndex(i);
                return QMetaObject::invokeMethod(choice, "activated", Qt::DirectConnection, Q_ARG(int, i));
            }
        return false;
    }
    /// Adds the choice with this object name, as `Slot / Name [id]` or `Name [id]`.
    template <class Field> Field* character_field(const char* name) const {
        auto* field = character_sections_->findChild<Field*>("dynamo.inspector.character." + QString::fromLatin1(name));
        return field && field->isVisible() ? field : nullptr;
    }
    bool choose_character(const char* name, const QString& text) const {
        auto* combo = character_field<QComboBox>(name);
        if (!combo) return false;
        for (int i = 0; i < combo->count(); ++i) {
            if (combo->itemText(i) != text && !combo->itemText(i).startsWith(text + " [")) continue;
            combo->setCurrentIndex(i);
            return QMetaObject::invokeMethod(combo, "activated", Qt::DirectConnection, Q_ARG(int, i));
        }
        return false;
    }
    bool enter_character(const char* name, double value) const {
        auto* field = character_field<QDoubleSpinBox>(name);
        auto* line = field ? field->findChild<QLineEdit*>() : nullptr;
        if (!line) return false;
        line->setText(field->textFromValue(value));
        line->setModified(true);
        return QMetaObject::invokeMethod(field, "editingFinished", Qt::DirectConnection);
    }
    bool press_character(const char* name) const {
        auto* button = character_field<QAbstractButton>(name);
        if (!button || !button->isEnabled()) return false;
        button->click();
        return true;
    }
    /// Makes one entry of a character list current, adding it when the character does not change it yet.
    static bool open_change(inspector::OrderedList& list, const QString& name) {
        for (int i = 0; i < list.list().count(); ++i) {
            if (!list.list().item(i)->text().startsWith(name + " [")) continue;
            list.list().setCurrentRow(i);
            return true;
        }
        return add_to_list(list, name);
    }
    static bool add_to_list(inspector::OrderedList& list, const QString& name) {
        if (!list.isVisible() || !list.add().isEnabled()) return false;
        auto* menu = list.add().menu();
        QMetaObject::invokeMethod(menu, "aboutToShow", Qt::DirectConnection);
        for (auto* action : menu->actions()) {
            const auto text = action->text().replace("&&", "&").section(" / ", -1);
            if (text != name && !text.startsWith(name + " [")) continue;
            action->trigger();
            return true;
        }
        return false;
    }
    bool enter_skin_key(const QString& key) {
        if (!skin_key_->isVisible()) return false;
        skin_key_->setText(key);
        skin_key_->setModified(true);
        return QMetaObject::invokeMethod(skin_key_, "editingFinished", Qt::DirectConnection);
    }
    bool choose_skin_image(const QString& name) {
        for (int i = 0; skin_image_->isVisible() && i < skin_image_->count(); ++i)
            if (skin_image_->itemText(i).startsWith(name + " [")) {
                skin_image_->setCurrentIndex(i);
                return QMetaObject::invokeMethod(skin_image_, "activated", Qt::DirectConnection, Q_ARG(int, i));
            }
        return false;
    }
    bool enter_row_number(const QString& field, double value) {
        auto* number = dynamic_cast<PropertySpinBox*>(row_editor(field));
        if (!number || !number->isEnabled()) return false;
        number->setValue(value);
        return QMetaObject::invokeMethod(number, "editingFinished", Qt::DirectConnection);
    }
    static bool enter_number(inspector::PropertySpinBox& number, double value) {
        if (!number.isVisible() || !number.isEnabled()) return false;
        number.setValue(value);
        return QMetaObject::invokeMethod(&number, "editingFinished", Qt::DirectConnection);
    }
    /// Covers bounding boxes, clipping shapes, paths and points.
    bool exercise_shape_inspector() {
        const auto fail = [this](int line) {
            qWarning() << "Shape inspector failed" << line << shape_rows_->problem() << shape_problem_->text()
                       << world_values_->text() << QApplication::focusWidget();
            return false;
        };
        using Axis = inspector::PointEditor::Axis;
        viewport_.new_project();
        auto& project = viewport_.document();
        const auto ref = [](std::uint64_t i) { return rig_transaction_ref(i); };
        const double third = 1. / 3;
        const std::vector<Vector2> square{{third, 0}, {8, 0}, {8, 8}, {0, 8}};
        PathAttachmentDefinition curve;
        curve.knots = {{{1, 1}, {{0, 0}}, {{-8, 0}}, {{8, 0}}}, {{1, 5}, {{32, 0}}, {{24, 8}}, {{40, -8}}}};
        const auto fixture = project.execute(std::vector<ProjectCommand>{
            CreateObject{"Shape rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Root", ref(0), {{0, -1, 1, 0}, {10, 20}}, {}, BoneDefinition{}},
            CreateObject{"Tip", ref(1), {{}, {10, 0}}, {}, BoneDefinition{}},
            CreateObject{"Body", ref(1), {}, {}, SlotDefinition{0, "box"}},
            CreateObject{"Hat", ref(1), {}, {}, SlotDefinition{1, ""}},
            CreateObject{"Box", ref(3), {}, {}, BoundingBoxAttachmentDefinition{square}},
            CreateObject{"Spare box", ref(3), {}, {}, BoundingBoxAttachmentDefinition{square}},
            CreateObject{"Mask", ref(3), {}, {}, ClippingAttachmentDefinition{square, ref(4), false}},
            CreateObject{"Rail", ref(3), {}, {}, curve},
            CreateObject{"Muzzle", ref(3), {{}, {2, 3}}, {}, PointAttachmentDefinition{}},
            CreateObject{"Default", ref(0), {}, {}, SkinDefinition{true, {{ref(3), "box", ref(5)}}}},
            CreateObject{"Other rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Other root", ref(11), {}, {}, BoneDefinition{}},
            CreateObject{"Other slot", ref(12), {}, {}, SlotDefinition{0, ""}},
            CreateObject{"Belt", ref(1), {}, {}, SlotDefinition{2, ""}}});
        if (!fixture) {
            qWarning() << QString::fromStdString(fixture.error().detail);
            return fail(__LINE__);
        }
        const auto ids = fixture->created_objects;
        const auto tip = ids[2], hat = ids[4], box = ids[5], spare = ids[6], mask = ids[7], rail = ids[8], muzzle = ids[9];
        const auto belt = ids[14];
        window_.show();
        window_.activateWindow();
        const auto settle = [](int milliseconds) {
            QEventLoop wait;
            QTimer::singleShot(milliseconds, &wait, &QEventLoop::quit);
            wait.exec();
        };
        for (int i = 0; i < 40 && QApplication::activeWindow() != &window_; ++i) settle(25);
        viewport_.set_pose_mode(false);
        const auto show = [&](ObjectId id) {
            viewport_.select_object(id);
            refresh();
        };
        const std::array lists{polygon_points_, path_knots_, path_weights_};
        const auto shown = [&](bool points, bool knots) {
            return polygon_points_->isHidden() == !points && path_knots_->isHidden() == !knots &&
                path_weights_->isHidden() == !knots;
        };
        // Every edit is one undo step that gives exactly the expected definition.
        const auto edits = [&](ObjectId id, auto apply, const RigDefinition& expected) {
            const auto before = project.object(id);
            const auto revision = project.revision();
            const auto depth = project.history_usage().undo_entries;
            if (!apply() || project.revision() != revision + 1 || project.history_usage().undo_entries != depth + 1 ||
                project.object(id)->rig != expected || !shape_problem_->isHidden() || !shape_rows_->problem().isEmpty())
                return false;
            const auto after = project.object(id);
            const bool same = actions_.invoke("history.undo") && project.object(id) == before &&
                actions_.invoke("history.redo") && project.object(id) == after;
            refresh();
            return same;
        };
        const auto press = [](QAbstractButton& button) {
            return [&button] {
                if (!button.isVisible() || !button.isEnabled()) return false;
                button.click();
                return true;
            };
        };
        const auto enter = [](inspector::PointEditor& point, Axis axis, double value) {
            return [&point, axis, value] { return enter_number(point.field(axis), value); };
        };
        // A rejected edit keeps the project, says why and shows the stored value again.
        const auto rejected = [&](auto apply) {
            const auto revision = project.revision();
            return apply() && project.revision() == revision && !shape_problem_->isHidden() && !shape_problem_->text().isEmpty();
        };
        auto* dock = window_.findChild<QDockWidget*>("inspector");
        const auto opens = [&](const char* action, QWidget& focus) {
            dock->hide();
            if (!actions_.invoke(action) || dock->isHidden() || QApplication::activeModalWidget()) return false;
            QCoreApplication::processEvents();
            return actions_.invoke(action) && QApplication::focusWidget() == &focus;
        };
        const auto evidence = qEnvironmentVariable("DYNAMO_INSPECTOR_EVIDENCE");
        const auto fits = [&](const char* kind) {
            dock->setMinimumWidth(320);
            window_.resize(1080, 1000);
            for (int i = 0; i < 4; ++i) QCoreApplication::processEvents();
            for (const auto* area : dock->findChildren<QScrollArea*>())
                if (area->horizontalScrollBar()->maximum() > 0) return false;
            return evidence.isEmpty() || dock->grab().save(
                QString(evidence).replace(".bmp", QStringLiteral("-%1.bmp").arg(QString::fromLatin1(kind))));
        };
        const auto toggle = [](const inspector::OrderedList* list) {
            return list->findChild<QToolButton*>({}, Qt::FindDirectChildrenOnly);
        };
        const auto tabs = [&](std::vector<QWidget*> order) {
            order.front()->setFocus(Qt::TabFocusReason);
            for (std::size_t i = 0; i < order.size(); ++i) {
                if (QApplication::focusWidget() != order[i]) {
                    qWarning() << "Shape focus order" << i << order[i];
                    return false;
                }
                QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, {});
                QCoreApplication::sendEvent(order[i], &tab);
            }
            return true;
        };
        show(ids[1]);
        if (!shown(false, false) || !shape_rows_->isHidden() || !world_values_->isHidden() ||
            actions_.available("rig.hitbox_configure") || actions_.available("rig.clipping_configure") ||
            actions_.available("rig.path_configure") || actions_.available("rig.point_coordinates"))
            return fail(__LINE__);

        // Bounding box
        show(box);
        if (!opens("rig.hitbox_configure", polygon_points_->list()) || !shown(true, false) ||
            polygon_points_->list().count() != 4) return fail(__LINE__);
        auto points = square;
        const auto boxed = [&] { return BoundingBoxAttachmentDefinition{points}; };
        // Changing one axis keeps the full precision of the other.
        points[0].y = -2;
        if (!edits(box, enter(*polygon_point_, Axis::y, -2), boxed())) return fail(__LINE__);
        const auto idle = project.revision();
        if (!enter(*polygon_point_, Axis::x, polygon_point_->field(Axis::x).value())() || project.revision() != idle)
            return fail(__LINE__);
        QWheelEvent wheel({5, 5}, polygon_point_->field(Axis::x).mapToGlobal(QPointF{5, 5}), {}, {0, -120}, {}, {},
                          Qt::NoScrollPhase, false);
        polygon_points_->list().setFocus();
        QCoreApplication::sendEvent(&polygon_point_->field(Axis::x), &wheel);
        if (project.revision() != idle || polygon_point_->field(Axis::x).hasFocus()) return fail(__LINE__);
        // A new point lies halfway to the next one and becomes current. The last point is followed by the first.
        polygon_points_->list().setCurrentRow(1);
        points.insert(points.begin() + 2, {8, 4});
        if (!edits(box, press(polygon_points_->add()), boxed()) || polygon_points_->list().currentRow() != 2 ||
            polygon_point_->field(Axis::x).value() != 8 || polygon_point_->field(Axis::y).value() != 4) return fail(__LINE__);
        points[2].x = 12;
        if (!edits(box, enter(*polygon_point_, Axis::x, 12), boxed()) || polygon_points_->list().currentRow() != 2)
            return fail(__LINE__);
        polygon_points_->list().setCurrentRow(4);
        points.push_back((points[4] + points[0]) * 0.5);
        if (!edits(box, press(polygon_points_->add()), boxed()) || polygon_points_->list().currentRow() != 5) return fail(__LINE__);
        points.pop_back();
        if (!edits(box, press(polygon_points_->remove()), boxed())) return fail(__LINE__);
        // Crossing edges are refused, by a value and by a move.
        polygon_points_->list().setCurrentRow(0);
        if (!rejected(enter(*polygon_point_, Axis::y, 12)) || polygon_point_->field(Axis::y).value() != -2 ||
            !rejected(press(polygon_points_->down())) || polygon_points_->list().currentRow() != 0) return fail(__LINE__);
        if (!fits("box")) return fail(__LINE__);
        points.erase(points.begin() + 2);
        polygon_points_->list().setCurrentRow(2);
        if (!edits(box, press(polygon_points_->remove()), boxed()) || !shape_problem_->isHidden()) return fail(__LINE__);
        points.erase(points.begin() + 3);
        polygon_points_->list().setCurrentRow(3);
        if (!edits(box, press(polygon_points_->remove()), boxed()) || polygon_points_->remove().isEnabled()) return fail(__LINE__);
        // Another shape starts at its first point.
        polygon_points_->list().setCurrentRow(2);
        show(spare);
        if (polygon_points_->list().currentRow() != 0) return fail(__LINE__);
        // World values follow the drawn pose. The slot shows only the first box.
        if (!opens("rig.hitbox_bounds", *world_values_) || world_values_->text() != "Not shown in the current pose.")
            return fail(__LINE__);
        show(box);
        if (!actions_.invoke("rig.hitbox_bounds")) return fail(__LINE__);
        const auto boxes = viewport_.evaluated_hitboxes();
        if (boxes.size() != 1 || boxes.front().id != box || world_values_->text() !=
            QStringLiteral("World min: %1, %2\nWorld max: %3, %4").arg(boxes.front().bounds.minimum.x, 0, 'g', 12)
                .arg(boxes.front().bounds.minimum.y, 0, 'g', 12).arg(boxes.front().bounds.maximum.x, 0, 'g', 12)
                .arg(boxes.front().bounds.maximum.y, 0, 'g', 12)) return fail(__LINE__);
        // An edit reaches the values with the next drawn frame.
        const auto drawn = world_values_->text();
        points[0].y = -5;
        polygon_points_->list().setCurrentRow(0);
        if (!edits(box, enter(*polygon_point_, Axis::y, -5), boxed())) return fail(__LINE__);
        for (int i = 0; i < 40 && world_values_->text() == drawn; ++i) settle(25);
        if (world_values_->text() == drawn) return fail(__LINE__);

        // Point. The next drawn frame updates the values without another command.
        show(muzzle);
        if (!opens("rig.point_coordinates", *world_values_) || !shown(false, false)) return fail(__LINE__);
        const auto reads = [&](Vector2 world) {
            return world_values_->text().startsWith(QStringLiteral("World X: %1\nWorld Y: %2\nWorld heading: ")
                .arg(world.x, 0, 'g', 12).arg(world.y, 0, 'g', 12));
        };
        const auto before = viewport_.evaluated_point(muzzle);
        if (!before || !reads(before->translation)) return fail(__LINE__);
        const auto local = project.object(muzzle)->local;
        if (!project.execute(UpdateTransform{muzzle, {local.linear, {5, 3}}})) return fail(__LINE__);
        for (int i = 0; i < 40 && reads(before->translation); ++i) settle(25);
        const auto after = viewport_.evaluated_point(muzzle);
        if (!after || after->translation == before->translation || !reads(after->translation) || !fits("point"))
            return fail(__LINE__);

        // Clipping
        show(mask);
        if (!opens("rig.clipping_configure", *row_editor("clipping.end_slot")) || !shown(true, false) ||
            !world_values_->isHidden()) return fail(__LINE__);
        ClippingAttachmentDefinition clip{square, hat, false};
        // Its own slot and other rigs cannot end the mask.
        if (choose_row("clipping.end_slot", "Body") || choose_row("clipping.end_slot", "Other slot")) return fail(__LINE__);
        clip.end_slot = belt;
        if (!edits(mask, [&] { return choose_row("clipping.end_slot", "Belt"); }, clip)) return fail(__LINE__);
        clip.inverse = true;
        if (!edits(mask, press(*qobject_cast<QCheckBox*>(row_editor("clipping.inverse"))), clip)) return fail(__LINE__);
        polygon_points_->list().setCurrentRow(2);
        clip.vertices[2] = {8, 10};
        if (!edits(mask, enter(*polygon_point_, Axis::y, 10), clip) || !fits("clipping")) return fail(__LINE__);
        const auto polygon_tabs = [&] {
            auto order = shape_rows_->focus_order();
            for (QWidget* next : std::initializer_list<QWidget*>{toggle(polygon_points_), &polygon_points_->list(),
                     &polygon_points_->add(), &polygon_points_->up(), &polygon_points_->down(), &polygon_points_->remove(),
                     &polygon_point_->field(Axis::x), &polygon_point_->field(Axis::y)}) order.push_back(next);
            return order;
        };
        if (!tabs(polygon_tabs())) return fail(__LINE__);

        // Path
        show(rail);
        if (!opens("rig.path_configure", path_knots_->list()) || !shown(false, true) ||
            inspector_context_->text() != QStringLiteral("Bézier Path") || path_knots_->remove().isEnabled())
            return fail(__LINE__);
        const auto close = press(*qobject_cast<QCheckBox*>(row_editor("path.closed")));
        const auto two_knots = project.revision();
        if (!close() || project.revision() != two_knots || shape_rows_->problem().isEmpty()) return fail(__LINE__);
        // Splitting a curve keeps its shape, and the new knot gets an unused ID.
        path_knots_->list().setCurrentRow(0);
        curve.knots[0].outgoing.position = {4, 0};
        curve.knots[1].incoming.position = {28, 4};
        curve.knots.insert(curve.knots.begin() + 1, PathKnot{{1, 6}, {{16, 3}}, {{10, 2}}, {{22, 4}}});
        if (!edits(rail, press(path_knots_->add()), curve) || path_knots_->list().currentRow() != 1) return fail(__LINE__);
        // Behind an open end the path continues along the last handle.
        path_knots_->list().setCurrentRow(2);
        curve.knots.push_back({{1, 7}, {{56, -24}}, {{48, -16}}, {{64, -32}}});
        if (!edits(rail, press(path_knots_->add()), curve) || path_knots_->list().currentRow() != 3) return fail(__LINE__);
        // Moving a knot keeps its identity.
        std::swap(curve.knots[2], curve.knots[3]);
        if (!edits(rail, press(path_knots_->up()), curve) || path_knots_->list().currentRow() != 2) return fail(__LINE__);
        curve.closed = true;
        if (!edits(rail, close, curve)) return fail(__LINE__);
        curve.knots.erase(curve.knots.begin() + 2);
        if (!edits(rail, press(path_knots_->remove()), curve) || path_knots_->remove().isEnabled()) return fail(__LINE__);
        path_knots_->list().setCurrentRow(1);
        curve.knots[1].position.position.x = 17;
        if (!edits(rail, enter(*path_controls_[0], Axis::x, 17), curve)) return fail(__LINE__);
        curve.knots[1].incoming.position.y = 1.5;
        if (!edits(rail, enter(*path_controls_[1], Axis::y, 1.5), curve)) return fail(__LINE__);
        curve.knots[1].outgoing.position.x = 23;
        if (!edits(rail, enter(*path_controls_[2], Axis::x, 23), curve)) return fail(__LINE__);
        // Weights belong to the chosen part of the current knot.
        if (path_weight_->isEnabled() || add_to_list(*path_weights_, "Other root")) return fail(__LINE__);
        path_part_->setCurrentIndex(1);
        curve.knots[1].incoming.influences = {{tip, 1}};
        if (!edits(rail, [&] { return add_to_list(*path_weights_, "Tip"); }, curve) || path_weight_->value() != 1)
            return fail(__LINE__);
        curve.knots[1].incoming.influences.push_back({ids[1], 1});
        if (!edits(rail, [&] { return add_to_list(*path_weights_, "Root"); }, curve) ||
            path_weights_->list().currentRow() != 1 || path_weights_->add().isEnabled()) return fail(__LINE__);
        curve.knots[1].incoming.influences[1].weight = 0.25;
        if (!edits(rail, [&] { return enter_number(*path_weight_, 0.25); }, curve) ||
            path_weights_->list().currentRow() != 1) return fail(__LINE__);
        // The other parts and knots have no weights.
        path_part_->setCurrentIndex(0);
        if (path_weights_->list().count()) return fail(__LINE__);
        path_part_->setCurrentIndex(1);
        path_knots_->list().setCurrentRow(0);
        if (path_weights_->list().count()) return fail(__LINE__);
        path_knots_->list().setCurrentRow(1);
        if (path_weights_->list().count() != 2) return fail(__LINE__);
        path_weights_->list().setCurrentRow(0);
        curve.knots[1].incoming.influences.erase(curve.knots[1].incoming.influences.begin());
        if (!edits(rail, press(path_weights_->remove()), curve)) return fail(__LINE__);
        // The only bone needs a weight above zero.
        if (!rejected([&] { return enter_number(*path_weight_, 0); }) || path_weight_->value() != 0.25) return fail(__LINE__);
        if (!fits("path")) return fail(__LINE__);
        // An edit prepared for an older revision is dropped.
        const auto kept = project.object(rail);
        if (!project.execute(RenameObject{box, "Renamed"})) return fail(__LINE__);
        const auto current = project.revision();
        path_knots_->add().click();
        static_cast<void>(enter_number(*path_weight_, 0.75));
        static_cast<void>(enter_number(path_controls_[0]->field(Axis::x), 99));
        if (project.revision() != current || project.object(rail) != kept) return fail(__LINE__);
        refresh();
        if (path_controls_[0]->field(Axis::x).value() != 17 || path_weight_->value() != 0.25) return fail(__LINE__);
        curve.closed = false;
        if (!edits(rail, close, curve)) return fail(__LINE__);
        auto order = shape_rows_->focus_order();
        for (QWidget* next : std::initializer_list<QWidget*>{toggle(path_knots_), &path_knots_->list(), &path_knots_->add(),
                 &path_knots_->up(), &path_knots_->down(), &path_knots_->remove()}) order.push_back(next);
        for (const auto* control : path_controls_)
            for (const auto axis : {Axis::x, Axis::y}) order.push_back(&control->field(axis));
        for (QWidget* next : std::initializer_list<QWidget*>{toggle(path_weights_), &path_weights_->list(),
                 &path_weights_->add(), &path_weights_->remove(), path_part_, path_weight_}) order.push_back(next);
        if (!tabs(order)) return fail(__LINE__);

        // Several shapes and Animate do not offer the lists.
        viewport_.select_objects({box, spare});
        refresh();
        if (!shown(false, false) || !world_values_->isHidden() || actions_.available("rig.hitbox_configure")) return fail(__LINE__);
        show(rail);
        if (!shown(false, true) || !actions_.invoke("animation.mode")) return fail(__LINE__);
        refresh();
        if (!std::ranges::all_of(lists, [](const auto* list) { return list->isHidden(); }) || !shape_rows_->isHidden())
            return fail(__LINE__);
        // World values stay available while animating.
        show(muzzle);
        if (world_values_->isHidden() || !actions_.invoke("animation.mode")) return fail(__LINE__);
        qInfo("Shape fields verified for polygons, clipping, paths, weights, world values, history, focus order and rejection");
        return true;
    }
    /// Overlapping images, bones that a constraint turns and the list of bones to paint.
    bool exercise_rig_feedback() {
        const auto fail = [](int line) { qWarning() << "Rig feedback failed" << line; return false; };
        if (animating_() && !actions_.invoke("animation.mode")) return fail(__LINE__);
        QTemporaryDir directory;
        viewport_.new_project();
        auto& project = viewport_.document();
        // An empty history says so, and the next selection takes the text away.
        if (!actions_.invoke("history.undo") || viewport_.status() != QStringLiteral("Nothing to undo") ||
            !actions_.invoke("history.redo") || viewport_.status() != QStringLiteral("Nothing to redo")) return fail(__LINE__);
        const auto png = render::encode_png({1, 1, {255, 0, 0, 255}});
        QFile file(directory.filePath("red.png"));
        if (!directory.isValid() || png.empty() || !file.open(QIODevice::WriteOnly) ||
            file.write(reinterpret_cast<const char*>(png.data()), static_cast<qint64>(png.size())) !=
                static_cast<qint64>(png.size())) return fail(__LINE__);
        file.close();
        const auto asset = project.execute(RegisterAsset{"red.png", {}});
        if (!asset) return fail(__LINE__);
        const auto ref = [](std::uint64_t i) { return rig_transaction_ref(i); };
        const auto rig = [&](const char* name) {
            MeshDefinition geometry;
            const std::vector<MeshInfluence> weights{{ref(1), 1}};
            geometry.vertices = {{{2, 1}, {-32, -32}, {0, 1}, weights}, {{2, 2}, {32, -32}, {1, 1}, weights},
                                 {{2, 3}, {32, 32}, {1, 0}, weights}};
            geometry.triangles = {{{3, 1}, {{{2, 1}, {2, 2}, {2, 3}}}}};
            geometry.bones = {{ref(1), {}}, {ref(2), Transform2D{{}, {-90, 0}}}};
            const auto made = project.execute(std::vector<ProjectCommand>{
                CreateObject{name, {}, {}, {}, SkeletonDefinition{}},
                CreateObject{"Upper", ref(0), {}, {}, BoneDefinition{40}},
                CreateObject{"Lower", ref(1), {{}, {90, 0}}, {}, BoneDefinition{40}},
                CreateObject{"Loose", ref(0), {{}, {0, 120}}, {}, BoneDefinition{40}},
                CreateObject{"Slot", ref(1), {}, {}, SlotDefinition{0, "art"}},
                CreateObject{"Shape", ref(0), {}, {}, geometry},
                CreateObject{"Art", ref(4), {}, asset->created_assets.front(), MeshAttachmentDefinition{ref(5)}},
                CreateObject{"Default", ref(0), {}, {}, SkinDefinition{true, {{ref(4), "art", ref(6)}}}},
                CreateObject{"Turn", ref(0), {}, {}, ConstraintDefinition{ConstraintKind::aim, ref(3), {}, {}, {200, 120}}}});
            if (!made) qWarning() << QString::fromStdString(made.error().detail);
            return made ? made->created_objects : std::vector<ObjectId>{};
        };
        const auto first = rig("First rig"), second = rig("Second rig");
        if (first.empty() || second.empty() || !viewport_.save_project(directory.filePath("Feedback.dynamo")))
            return fail(__LINE__);
        const auto select = [&](ObjectId id) {
            viewport_.select_object(id);
            viewport_.prepare_authoring_frame();
            refresh();
        };
        // The image under the pointer belongs to the selected rig, whichever rig is in front.
        const Vector2 image{24, -26};
        for (const auto* ids : {&first, &second, &first}) {
            select((*ids)[3]);
            if (viewport_.exercise_pick(image) != (*ids)[6]) return fail(__LINE__);
        }
        // Further clicks reach the image of the rig behind and come back.
        if (const auto steps = viewport_.exercise_steps_at(image); steps[0] == steps[1] || steps[0] != steps[2] ||
            std::ranges::any_of(steps, [&](ObjectId id) { return id != first[6] && id != second[6]; })) return fail(__LINE__);
        select(first[3]);
        // A name never takes the click of a handle or bone below it.
        if (!viewport_.exercise_name_clicks({16, 0}, true)) return fail(__LINE__);
        // The light shows what a click takes. A drag from there moves the selected bone.
        if (!viewport_.exercise_image_drag(first[1], first[6])) return fail(__LINE__);
        if (!viewport_.exercise_images_first() || !viewport_.exercise_held_image(first[6])) return fail(__LINE__);
        if (!viewport_.exercise_drag_anywhere(first[1], first[8])) return fail(__LINE__);
        // Three images over each other are reached one after the other by clicks at one place.
        const auto below = Transform2D::from_components({0, 40}, 0, {400, 400}), above = Transform2D::from_components({30, 60}, 0, {400, 400});
        if (!project.execute(std::vector<ProjectCommand>{
                CreateObject{"Middle", {}, below, asset->created_assets.front(), ReferenceImageDefinition{true, true}},
                CreateObject{"Top", {}, above, asset->created_assets.front(), ReferenceImageDefinition{true, true}}})) return fail(__LINE__);
        if (!viewport_.exercise_image_steps() || !project.undo()) return fail(__LINE__);
        viewport_.set_pose_mode(true);
        const bool posed = viewport_.exercise_image_drag(first[1], first[6]) && viewport_.exercise_posed_image(first[6]);
        viewport_.set_pose_mode(false);
        if (!posed) return fail(__LINE__);
        // A bent mesh follows an arrow and lands where the drag showed it.
        const auto straight = project.object(first[1])->local;
        const auto bent = Transform2D::from_components({12, -7}, 0.6);
        if (!project.execute(UpdateTransform{first[1], bent})) return fail(__LINE__);
        select(first[6]);
        if (viewport_.status().contains(QStringLiteral("Nothing to")) || !viewport_.exercise_arrow_drag(first[6]))
            return fail(__LINE__);
        if (!project.execute(UpdateTransform{first[1], straight})) return fail(__LINE__);
        // Rotate says that the target follows, or why a bone that a constraint turns cannot follow the pointer.
        if (!actions_.invoke("tool.rotate")) return fail(__LINE__);
        const auto driven = QStringLiteral("Rotation is set by Turn");
        const auto follows = QStringLiteral("Rotating this bone moves the target of Turn");
        select(first[3]);
        if (!viewport_.status().contains(follows)) return fail(__LINE__);
        auto turn = std::get<ConstraintDefinition>(project.object(first[8])->rig);
        turn.target = first[2];
        if (!project.execute(UpdateRig{first[8], turn})) return fail(__LINE__);
        select(first[3]);
        if (!viewport_.status().contains(driven) || !project.undo()) return fail(__LINE__);
        select(first[1]);
        if (viewport_.status().contains(driven) || viewport_.status().contains(follows)) return fail(__LINE__);
        // The strip names the bone that Paint changes, and leaves a bone that the mesh does not use.
        auto* bones = window_.findChild<QComboBox*>("dynamo.tool.paint-bone");
        if (!bones) return true;
        const auto settle = [&](const auto& ready) {
            for (int i = 0; i < 80 && !ready(); ++i) {
                viewport_.redraw();
                QEventLoop wait;
                QTimer::singleShot(25, &wait, &QEventLoop::quit);
                wait.exec();
            }
            return ready();
        };
        if (!actions_.invoke("workspace.weight_painting")) return fail(__LINE__);
        viewport_.configure_weight_brush(viewport_.weight_brush(), first[3]);
        select(first[6]);
        if (!settle([&] { return bones->isEnabled() && viewport_.weight_bone() == first[1]; }) || bones->count() != 2 ||
            bones->currentText() != "Upper" ||
            !window_.statusBar()->currentMessage().startsWith("Loose is not bound to this mesh")) return fail(__LINE__);
        bones->setCurrentIndex(1);
        QMetaObject::invokeMethod(bones, "activated", Qt::DirectConnection, 1);
        if (viewport_.weight_bone() != first[2]) return fail(__LINE__);
        viewport_.configure_weight_brush(viewport_.weight_brush(), first[1]);
        if (!settle([&] { return bones->currentText() == "Upper"; })) return fail(__LINE__);
        // One vertex follows the other bone, so the colors of the mesh differ.
        const auto shape = std::get<MeshDefinition>(project.object(first[5])->rig);
        if (!project.execute(EditMeshVertices{first[5], shape.topology_revision,
                {{shape.vertices[0].id, {}, {}, std::vector<MeshInfluence>{{first[2], 0.75}, {first[1], 0.25}}}}}) ||
            !viewport_.exercise_weight_colors(first[6], first[1]) || !project.undo()) return fail(__LINE__);
        select(first[6]);
        // A tool ends with the tab that offers it. Mesh points are offered in Mesh and Animate.
        if (!actions_.invoke("tool.weights") || !viewport_.weight_tool_active() || !actions_.invoke("workspace.mesh_editing") ||
            viewport_.weight_tool_active()) return fail(__LINE__);
        if (!actions_.invoke("mesh.viewport_vertices") || !viewport_.vertex_tool_active() ||
            !actions_.invoke("workspace.mesh_editing") || !viewport_.vertex_tool_active() ||
            !actions_.invoke("workspace.weight_painting") || viewport_.vertex_tool_active()) return fail(__LINE__);
        if (!actions_.invoke("tool.weights") || !actions_.invoke("workspace.weight_painting") ||
            !viewport_.weight_tool_active()) return fail(__LINE__);
        // Mesh and Weights select bones without moving them. Test pose and a chosen transform tool still move them.
        const auto revision = project.revision();
        const auto moves = [&](bool expected) {
            select(first[1]);
            if (viewport_.transforms_enabled() != expected || viewport_.exercise_bone_drag(first[1]) != expected) return false;
            if (expected) return true;
            return actions_.invoke("editor.tools.nudge_right") && project.revision() == revision;
        };
        if (!actions_.invoke("workspace.rigging") || !actions_.invoke("tool.rotate") || !moves(true)) return fail(__LINE__);
        for (const auto* tab : {"workspace.mesh_editing", "workspace.weight_painting"}) {
            if (!actions_.invoke(tab) || !moves(false) || actions_.actions().at("tool.rotate").checked()) return fail(__LINE__);
            // A right click runs Last Tool.
            static_cast<void>(actions_.invoke("tool.last"));
            if (!moves(false) || !actions_.invoke("tool.scale") || !moves(true) || !actions_.invoke("tool.rotate")) return fail(__LINE__);
        }
        select(first[6]);
        if (!actions_.invoke("tool.weights") || !viewport_.weight_tool_active() || !actions_.invoke("tool.last") ||
            viewport_.weight_tool_active() || !moves(false)) return fail(__LINE__);
        viewport_.set_pose_mode(true);
        if (!moves(true)) return fail(__LINE__);
        // A bone that is posed to check its weights keeps the mesh, and becomes the bone to paint.
        select(first[6]);
        select(first[2]);
        if (!actions_.available("tool.weights") || viewport_.weight_bone() != first[2] ||
            !settle([&] { return bones->isEnabled() && bones->currentText() == "Lower"; })) return fail(__LINE__);
        if (!actions_.invoke("tool.weights") || !viewport_.weight_tool_active() || !viewport_.weight_target() ||
            viewport_.weight_target()->attachment != first[6]) return fail(__LINE__);
        select(first[1]);
        if (!viewport_.weight_tool_active() || viewport_.weight_bone() != first[1] || !actions_.available("tool.weights"))
            return fail(__LINE__);
        // A bone that no mesh uses leaves the painted bone alone.
        select(first[3]);
        if (viewport_.weight_bone() != first[1]) return fail(__LINE__);
        select(first[1]);
        if (!actions_.invoke("tool.weights") || viewport_.weight_tool_active()) return fail(__LINE__);
        select(second[2]);
        if (!viewport_.weight_target() || viewport_.weight_target()->attachment != second[6]) return fail(__LINE__);
        if (!moves(true)) return fail(__LINE__);
        viewport_.set_pose_mode(false);
        if (!moves(false) || project.revision() != revision) return fail(__LINE__);
        if (!actions_.invoke("workspace.rigging") || !moves(true) || !actions_.actions().at("tool.rotate").checked())
            return fail(__LINE__);
        // Rows of the Add menu that cannot run say what they need.
        if (auto* menu = window_.findChild<QMenu*>("dynamo.hierarchy.add-menu")) {
            const auto current = viewport_.selected_objects();
            const std::vector<ObjectId> kept(current.begin(), current.end());
            const auto shows = [&](const char* id, const char* reason) {
                menu->aboutToShow();
                const auto rows = menu->actions();
                const auto row = std::ranges::find_if(rows, [&](const QAction* item) {
                    return item->data().toString() == QLatin1String(id);
                });
                if (row == rows.end()) return false;
                return (*row)->text().section(QLatin1Char('\t'), 1) == QLatin1String(reason) &&
                    (*row)->isEnabled() == !*reason;
            };
            viewport_.select_objects({});
            const bool explained = !master_setup() ||
                (shows("rig.ik_create", "Select a bone") && shows("rig.attachment_region", "Select a slot") &&
                 shows("mesh.create_rig_control", "Select a skeleton") && shows("rig.create", ""));
            if (!master_setup()) qInfo("The Add menu reasons were not checked");
            viewport_.select_objects(kept);
            if (!explained) return fail(__LINE__);
        }
        // A bar below the viewport takes its height from the bottom, and the artwork keeps its height on the screen.
        if (auto* bar = window_.findChild<QWidget*>("dynamo.pick")) {
            const auto draw = [&] {
                for (int i = 0; i < 4; ++i) {
                    viewport_.redraw();
                    QEventLoop wait;
                    QTimer::singleShot(25, &wait, &QEventLoop::quit);
                    wait.exec();
                }
            };
            const auto still = [&](bool open) {
                draw();
                const auto height = viewport_.height();
                const auto before = viewport_.screen_position(image);
                bar->setVisible(open);
                if (!settle([&] { return viewport_.height() != height; })) return false;
                draw();
                const auto after = viewport_.screen_position(image);
                return (viewport_.height() < height) == open && std::abs(after.y - before.y) < 0.01;
            };
            if (!still(true) || !still(false)) return fail(__LINE__);
        }
        qInfo("Rig feedback verified overlapping images, driven bones, the bone to paint and tools that end with their tab");
        return true;
    }
    /// Covers warps, warp points, FFD vertices and the deformer order of a mesh.
    bool exercise_deform_inspector() {
        const auto fail = [this](int line) {
            qWarning() << "Deform inspector failed" << line << deform_rows_->problem() << shape_problem_->text()
                       << QApplication::focusWidget();
            return false;
        };
        using Axis = inspector::PointEditor::Axis;
        QTemporaryDir directory;
        viewport_.new_project();
        auto& project = viewport_.document();
        const auto png = render::encode_png({1, 1, {255, 0, 0, 255}});
        QFile file(directory.filePath("red.png"));
        if (!directory.isValid() || png.empty() || !file.open(QIODevice::WriteOnly) ||
            file.write(reinterpret_cast<const char*>(png.data()), static_cast<qint64>(png.size())) !=
                static_cast<qint64>(png.size())) return fail(__LINE__);
        file.close();
        const auto asset = project.execute(RegisterAsset{"red.png", {}});
        if (!asset) return fail(__LINE__);
        const auto ref = [](std::uint64_t i) { return rig_transaction_ref(i); };
        MeshDefinition geometry;
        geometry.vertices = {{{2, 1}, {-32, -32}, {0, 1}, {{ref(1), 1}}}, {{2, 2}, {32, -32}, {1, 1}, {{ref(1), 1}}},
                             {{2, 3}, {32, 32}, {1, 0}, {{ref(1), 1}}}};
        geometry.triangles = {{{3, 1}, {{{2, 1}, {2, 2}, {2, 3}}}}};
        geometry.bones = {{ref(1), {}}};
        const double third = 1. / 3;
        const auto fixture = project.execute(std::vector<ProjectCommand>{
            CreateObject{"Deform rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Root", ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Slot", ref(1), {}, {}, SlotDefinition{0, "art"}},
            CreateObject{"Shape", ref(0), {}, {}, geometry},
            CreateObject{"Sleeve & cuff", ref(0), {}, {}, geometry},
            CreateObject{"Art", ref(2), {}, asset->created_assets.front(), MeshAttachmentDefinition{ref(3)}},
            CreateObject{"Default", ref(0), {}, {}, SkinDefinition{true, {{ref(2), "art", ref(5)}}}},
            CreateObject{"Bend", ref(3), {}, {}, WarpDefinition{{{-32, -32}, {32, 32 + third}, 2, 2}}},
            CreateObject{"Corner", ref(3), {}, {}, FfdVertexDefinition{{2, 1}, {0, third}}},
            CreateObject{"Linked", {}, {}, {}, CharacterDefinition{ref(0), {}, {}}},
            CreateObject{"Clip", {}, {}, {}, AnimationDefinition{.rig = ref(0), .duration = 48000}}});
        if (!fixture) {
            qWarning() << QString::fromStdString(fixture.error().detail);
            return fail(__LINE__);
        }
        if (!viewport_.save_project(directory.filePath("Deform.dynamo"))) return fail(__LINE__);
        const auto ids = fixture->created_objects;
        const auto shape = ids[3], sleeve = ids[4], art = ids[5], bend = ids[7], corner = ids[8];
        const auto character = ids[9], clip = ids[10];
        window_.show();
        window_.activateWindow();
        for (int i = 0; i < 40 && QApplication::activeWindow() != &window_; ++i) {
            QEventLoop wait;
            QTimer::singleShot(25, &wait, &QEventLoop::quit);
            wait.exec();
        }
        viewport_.set_pose_mode(false);
        const auto show = [&](ObjectId id) {
            viewport_.select_object(id);
            refresh();
        };
        // Every edit is one undo step that gives exactly the expected definition.
        const auto edits = [&](ObjectId id, auto apply, const RigDefinition& expected) {
            const auto before = project.object(id);
            const auto revision = project.revision();
            const auto depth = project.history_usage().undo_entries;
            if (!apply() || project.revision() != revision + 1 || project.history_usage().undo_entries != depth + 1 ||
                project.object(id)->rig != expected || !shape_problem_->isHidden() || !deform_rows_->problem().isEmpty())
                return false;
            const auto after = project.object(id);
            const bool same = actions_.invoke("history.undo") && project.object(id) == before &&
                actions_.invoke("history.redo") && project.object(id) == after;
            refresh();
            return same;
        };
        const auto press = [](QAbstractButton& button) {
            return [&button] {
                if (!button.isVisible() || !button.isEnabled()) return false;
                button.click();
                return true;
            };
        };
        auto* dock = window_.findChild<QDockWidget*>("inspector");
        const auto opens = [&](const char* action, auto focus) {
            dock->hide();
            if (!actions_.invoke(action) || dock->isHidden() || QApplication::activeModalWidget()) return false;
            QCoreApplication::processEvents();
            return actions_.invoke(action) && QApplication::focusWidget() == focus();
        };
        const auto evidence = qEnvironmentVariable("DYNAMO_INSPECTOR_EVIDENCE");
        const auto fits = [&](const char* kind) {
            dock->setMinimumWidth(320);
            window_.resize(1080, 1000);
            for (int i = 0; i < 4; ++i) QCoreApplication::processEvents();
            for (const auto* area : dock->findChildren<QScrollArea*>())
                if (area->horizontalScrollBar()->maximum() > 0) return false;
            return evidence.isEmpty() || dock->grab().save(
                QString(evidence).replace(".bmp", QStringLiteral("-%1.bmp").arg(QString::fromLatin1(kind))));
        };

        // Warp
        show(bend);
        if (!opens("mesh.edit_deformation", [&] { return row_editor("warp.enabled"); }) || warp_targets_->isHidden() ||
            !deform_stages_->isHidden()) return fail(__LINE__);
        auto warp = std::get<WarpDefinition>(project.object(bend)->rig);
        warp.enabled = false;
        if (!edits(bend, press(*qobject_cast<QCheckBox*>(row_editor("warp.enabled"))), warp)) return fail(__LINE__);
        warp.strength = 0.25;
        if (!edits(bend, [&] { return enter_row_number("warp.strength", 0.25); }, warp)) return fail(__LINE__);
        warp.grid.columns = 4;
        if (!edits(bend, [&] { return enter_row_number("warp.columns", 4); }, warp)) return fail(__LINE__);
        warp.grid.rows = 3;
        if (!edits(bend, [&] { return enter_row_number("warp.rows", 3); }, warp)) return fail(__LINE__);
        warp.grid.interpolation = WarpInterpolation::cubic_bspline;
        if (!edits(bend, [&] { return choose_row("warp.interpolation", "Cubic B-spline"); }, warp)) return fail(__LINE__);
        // The untouched bound keeps its full precision.
        warp.grid.minimum.x = -40;
        if (!edits(bend, [&] { return enter_row_number("warp.min_x", -40); }, warp)) return fail(__LINE__);
        warp.grid.maximum.x = 40;
        if (!edits(bend, [&] { return enter_row_number("warp.max_x", 40); }, warp)) return fail(__LINE__);
        const auto valid = project.revision();
        if (!enter_row_number("warp.max_x", -50) || project.revision() != valid || deform_rows_->problem().isEmpty())
            return fail(__LINE__);
        if (!opens("mesh.warp_targets", [&] { return static_cast<QWidget*>(&warp_targets_->add()); })) return fail(__LINE__);
        warp.additional_meshes = {sleeve};
        if (!edits(bend, [&] { return add_to_list(*warp_targets_, "Sleeve & cuff"); }, warp) ||
            warp_targets_->add().isEnabled() || !fits("warp")) return fail(__LINE__);
        warp.additional_meshes.clear();
        if (!edits(bend, press(warp_targets_->remove()), warp)) return fail(__LINE__);
        // Only a warp directly on a mesh can deform other meshes.
        const auto nesting = project.history_usage().undo_entries;
        if (!actions_.invoke("mesh.create_warp") || QApplication::activeModalWidget() ||
            project.history_usage().undo_entries != nesting + 1) return fail(__LINE__);
        const auto nested = viewport_.selected_object();
        // A warp inside another one starts with the same grid.
        if (project.object(nested)->parent != bend || project.object(nested)->rig != RigDefinition{WarpDefinition{warp.grid}} ||
            QApplication::focusWidget() != row_editor("warp.enabled") || !warp_targets_->isHidden() ||
            !row_editor("warp.columns")->isVisible()) return fail(__LINE__);
        // The grid of a warp with contents keeps its size.
        show(bend);
        const auto occupied = project.revision();
        if (!enter_row_number("warp.columns", 5) || project.revision() != occupied || deform_rows_->problem().isEmpty() ||
            static_cast<PropertySpinBox*>(row_editor("warp.columns"))->value() != 4) return fail(__LINE__);

        // Grid points: choose a cell, then add its point or select the one it has.
        const auto cell = [&](double column, double row, const char* button) {
            show(nested);
            if (!opens("mesh.create_warp_point", [&] { return static_cast<QWidget*>(warp_cell_[0]); })) return false;
            warp_cell_[0]->setValue(column);
            warp_cell_[1]->setValue(row);
            return warp_cell_open_->text() == button;
        };
        const auto empty = project.revision();
        const auto points_depth = project.history_usage().undo_entries;
        if (!cell(2, 1, "Add point") || project.revision() != empty || !fits("grid-points")) return fail(__LINE__);
        warp_cell_open_->click();
        const auto second = viewport_.selected_object();
        WarpPointDefinition point{2, 1, {}};
        if (project.history_usage().undo_entries != points_depth + 1 || project.object(second)->parent != nested ||
            project.object(second)->rig != RigDefinition{point} || QApplication::focusWidget() != row_editor("warp_point.x") ||
            row_editor("warp_point.column")->isEnabled() || row_editor("warp_point.row")->isEnabled()) return fail(__LINE__);
        point.offset.x = 3;
        if (!edits(second, [&] { return enter_row_number("warp_point.x", 3); }, point)) return fail(__LINE__);
        const auto filled = project.revision();
        if (!cell(2, 1, "Select point")) return fail(__LINE__);
        warp_cell_open_->click();
        if (project.revision() != filled || viewport_.selected_object() != second) return fail(__LINE__);
        show(nested);
        if (!opens("mesh.inspect_warp_lattice", [&] { return static_cast<QWidget*>(warp_cell_[0]); })) return fail(__LINE__);
        // A warp opens at its first free cell.
        if (!cell(0, 0, "Add point")) return fail(__LINE__);
        warp_cell_open_->click();
        show(nested);
        if (warp_cell() != std::array<std::uint32_t, 2>{1, 0} || project.revision() != filled + 1) return fail(__LINE__);

        // FFD
        show(corner);
        if (!opens("mesh.edit_deformation", [&] { return row_editor("ffd.x"); })) return fail(__LINE__);
        if (!edits(corner, [&] { return enter_row_number("ffd.x", 5); }, FfdVertexDefinition{{2, 1}, {5, third}}))
            return fail(__LINE__);

        // Deformer order. A mesh without a stack shows the stages that it uses anyway.
        show(art);
        if (!opens("mesh.edit_stack", [&] { return static_cast<QWidget*>(&deform_stages_->list()); }) ||
            deform_stages_->list().count() != 3 || viewport_.selected_stack_stage() !=
                Viewport::StackSelection{shape, 0, DeformerKind::ffd}) return fail(__LINE__);
        const auto unedited = project.revision();
        deform_stages_->list().setCurrentRow(2);
        if (stage_enabled_->isEnabled() || stage_strength_->isEnabled() || !stage_bind_->isHidden() ||
            deform_stages_->up().isEnabled() || deform_stages_->remove().isEnabled()) return fail(__LINE__);
        deform_stages_->list().setCurrentRow(1);
        if (deform_stages_->down().isEnabled() || !deform_stages_->up().isEnabled() || deform_stages_->remove().isEnabled() ||
            stage_affine_[0]->isVisible() || project.revision() != unedited) return fail(__LINE__);
        // A warp that is added here opens its grid on the character.
        if (!project.execute(DeleteObject{bend})) return fail(__LINE__);
        show(art);
        deform_stages_->list().setCurrentRow(0);
        const auto bare = project.revision();
        if (stage_edit_->text() != "Add a warp grid") deform_stages_->list().setCurrentRow(1);
        if (stage_edit_->text() != "Add a warp grid") return fail(__LINE__);
        stage_edit_->click();
        const auto& editing = actions_.actions().at("mesh.viewport_warp");
        if (project.revision() != bare + 1 || !editing.checked() ||
            !std::holds_alternative<WarpDefinition>(project.object(viewport_.selected_object())->rig)) return fail(__LINE__);
        if (!actions_.invoke("mesh.viewport_warp") || !project.undo() || !project.undo() || !project.object(bend)) return fail(__LINE__);
        show(art);
        if (!opens("mesh.edit_stack", [&] { return static_cast<QWidget*>(&deform_stages_->list()); })) return fail(__LINE__);
        auto mesh = std::get<MeshDefinition>(project.object(shape)->rig);
        mesh.stack = {{2, DeformerKind::warp, true, 1, {}}, {1, DeformerKind::ffd, true, 1, {}},
                      {3, DeformerKind::skinning, true, 1, {}}};
        if (!edits(shape, press(deform_stages_->up()), mesh)) return fail(__LINE__);
        deform_stages_->list().setCurrentRow(0);
        mesh.stack[0].strength = 0.5;
        if (!edits(shape, [&] { return enter_number(*stage_strength_, 0.5); }, mesh)) return fail(__LINE__);
        mesh.stack[0].enabled = false;
        if (!edits(shape, press(*stage_enabled_), mesh) || deform_stages_->list().currentItem()->text() != "1. Warp · 0.5 · off")
            return fail(__LINE__);
        mesh.stack.insert(mesh.stack.begin() + 2, {4, DeformerKind::affine, true, 1, {}});
        if (!edits(shape, press(deform_stages_->add()), mesh) || deform_stages_->list().currentRow() != 2 ||
            viewport_.selected_stack_stage() != Viewport::StackSelection{shape, 4}) return fail(__LINE__);
        const auto component = [&](std::size_t editor, Axis axis, double value) {
            return [&, editor, axis, value] { return enter_number(stage_affine_[editor]->field(axis), value); };
        };
        mesh.stack[2].affine.linear.m00 = 2;
        if (!edits(shape, component(0, Axis::x, 2), mesh)) return fail(__LINE__);
        mesh.stack[2].affine.linear.m10 = 0.5;
        if (!edits(shape, component(0, Axis::y, 0.5), mesh)) return fail(__LINE__);
        mesh.stack[2].affine.linear.m01 = 0.25;
        if (!edits(shape, component(1, Axis::x, 0.25), mesh)) return fail(__LINE__);
        mesh.stack[2].affine.linear.m11 = 3;
        if (!edits(shape, component(1, Axis::y, 3), mesh)) return fail(__LINE__);
        mesh.stack[2].affine.translation.x = 7;
        if (!edits(shape, component(2, Axis::x, 7), mesh)) return fail(__LINE__);
        mesh.stack[2].affine.translation.y = -7;
        if (!edits(shape, component(2, Axis::y, -7), mesh)) return fail(__LINE__);
        std::swap(mesh.stack[1], mesh.stack[2]);
        if (!edits(shape, press(deform_stages_->up()), mesh) || deform_stages_->list().currentRow() != 1 ||
            viewport_.selected_stack_stage() != Viewport::StackSelection{shape, 4} || !fits("order")) return fail(__LINE__);
        for (auto* area : dock->findChildren<QScrollArea*>())
            area->verticalScrollBar()->setValue(area->verticalScrollBar()->maximum());
        if (!fits("stage")) return fail(__LINE__);
        // Tab follows the list and the fields of the current stage.
        const auto order = [&] {
            std::vector<QWidget*> result{&deform_stages_->list(), &deform_stages_->add(), &deform_stages_->up(),
                                         &deform_stages_->down(), &deform_stages_->remove(), stage_enabled_, stage_strength_};
            for (const auto* editor : stage_affine_)
                for (const auto axis : {Axis::x, Axis::y}) result.push_back(&editor->field(axis));
            result.push_back(stage_bind_);
            return result;
        }();
        order.front()->setFocus(Qt::TabFocusReason);
        // Focusing the list may end an edit, so the buttons settle first.
        deform_stages_->refresh_buttons();
        for (std::size_t i = 0; i < order.size(); ++i) {
            if (order[i] == &deform_stages_->down() && !deform_stages_->down().isEnabled()) continue;
            if (QApplication::focusWidget() != order[i]) {
                qWarning() << "Deform focus order" << i << order[i];
                return fail(__LINE__);
            }
            QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, {});
            QCoreApplication::sendEvent(order[i], &tab);
        }
        // The exact values of one vertex.
        if (vertex_index_->isVisible() || !opens("mesh.inspect_geometry", [&] { return static_cast<QWidget*>(vertex_index_); }) ||
            vertex_index_->value() != 1 || vertex_index_->text() != "1 of 3") return fail(__LINE__);
        vertex_index_->setValue(2);
        auto moved = std::get<MeshDefinition>(project.object(shape)->rig);
        moved.vertices[1].position.x = 40;
        if (!edits(shape, [&] { return enter_number(vertex_position_->field(Axis::x), 40); }, moved)) return fail(__LINE__);
        moved.vertices[1].uv.y = 0.75;
        if (!edits(shape, [&] { return enter_number(vertex_uv_->field(Axis::y), 0.75); }, moved) ||
            vertex_index_->value() != 2 || !fits("vertex")) return fail(__LINE__);
        mesh.vertices = moved.vertices;
        // The vertex tool and these fields show the same vertex.
        if (viewport_.selected_mesh_vertex(shape) || !actions_.invoke("mesh.viewport_vertices")) return fail(__LINE__);
        vertex_index_->setValue(3);
        if (viewport_.selected_mesh_vertex(shape) != MeshVertexId{2, 3}) return fail(__LINE__);
        viewport_.select_mesh_vertex(shape, {2, 1});
        refresh();
        if (vertex_index_->value() != 1 || !actions_.invoke("tool.translate")) return fail(__LINE__);
        // Two selected objects have no single vertex to show.
        viewport_.select_objects({art, sleeve});
        if (actions_.available("mesh.inspect_geometry") || actions_.available("mesh.show_tools")) return fail(__LINE__);
        show(art);
        if (!viewport_.exercise_setup_vertex_tools(shape)) return fail(__LINE__);
        show(art);
        if (!viewport_.exercise_animated_points(shape, art)) return fail(__LINE__);
        show(art);
        vertex_index_->setValue(1);
        if (viewport_.vertex_tool_active() && !actions_.invoke("tool.translate")) return fail(__LINE__);
        // Each stage reports where it leaves the vertex.
        const auto results = viewport_.inspect_mesh_stages(art);
        if (!opens("mesh.inspect_stages", [&] { return static_cast<QWidget*>(vertex_stages_); }) || !results ||
            vertex_stages_->text().count('\n') != static_cast<qsizetype>(results->size()) ||
            !vertex_stages_->text().endsWith(QStringLiteral("Skinning: %1, %2")
                .arg(results->back().positions[0].x, 0, 'g', 8).arg(results->back().positions[0].y, 0, 'g', 8)))
            return fail(__LINE__);
        // A bound vertex leads to its FFD point. Another vertex gets one.
        if (vertex_ffd_->text() != "Select mesh point" || !press(*vertex_ffd_)() || viewport_.selected_object() != corner)
            return fail(__LINE__);
        show(art);
        vertex_index_->setValue(2);
        const auto points = project.children(shape).size();
        if (vertex_ffd_->text() != "Add mesh point" || !press(*vertex_ffd_)() || project.children(shape).size() != points + 1 ||
            std::get<FfdVertexDefinition>(project.object(viewport_.selected_object())->rig).vertex != MeshVertexId{2, 2} ||
            // The points of a mesh stay together in one folder.
            !is_folder(*items_.at(corner)->parent()) || items_.at(corner)->parent()->text(0) != "Mesh points (2)" ||
            logical_parent(*items_.at(corner)) != shape ||
            !actions_.invoke("history.undo") || project.children(shape).size() != points) return fail(__LINE__);
        show(art);
        // A stage gets one animatable strength.
        if (!opens("mesh.bind_stack_strength", [&] { return static_cast<QWidget*>(stage_bind_); })) return fail(__LINE__);
        const auto children = project.children(shape).size();
        const auto bind_depth = project.history_usage().undo_entries;
        stage_bind_->click();
        if (project.children(shape).size() != children + 1 || project.history_usage().undo_entries != bind_depth + 1 ||
            !strength_bound(shape, 4) || !stage_bind_->isHidden() || viewport_.selected_object() != art) return fail(__LINE__);
        // The engine keeps a stage whose strength is animatable. The reason is shown.
        const auto bound = project.revision();
        if (!press(deform_stages_->remove())() || project.revision() != bound || shape_problem_->isHidden() ||
            deform_stages_->list().count() != 4) return fail(__LINE__);
        if (!actions_.invoke("history.undo")) return fail(__LINE__);
        refresh();
        mesh.stack.erase(mesh.stack.begin() + 1);
        if (!edits(shape, press(deform_stages_->remove()), mesh)) return fail(__LINE__);
        // Binding a stage of a mesh without a stack stores both in one step.
        show(sleeve);
        const auto plain = project.object(sleeve);
        const auto sleeve_depth = project.history_usage().undo_entries;
        if (!actions_.invoke("mesh.bind_stack_strength") || !press(*stage_bind_)() || !strength_bound(sleeve, 1) ||
            project.history_usage().undo_entries != sleeve_depth + 1 || !actions_.invoke("history.undo") ||
            project.object(sleeve) != plain || strength_bound(sleeve, 1)) return fail(__LINE__);
        refresh();
        // An edit prepared for an older revision is dropped.
        show(art);
        const auto kept = project.object(shape);
        if (!project.execute(RenameObject{bend, "Renamed"})) return fail(__LINE__);
        const auto current = project.revision();
        deform_stages_->add().click();
        static_cast<void>(enter_number(*stage_strength_, 0.75));
        if (project.revision() != current || project.object(shape) != kept) return fail(__LINE__);
        refresh();
        // An embedded linked character shows the same rig, so its deformers stay editable.
        viewport_.preview_character(character);
        show(art);
        if (deform_stages_->isHidden()) return fail(__LINE__);
        viewport_.preview_character({});
        const auto stages = deform_stack(*project.object(shape));
        const auto stage = std::ranges::find_if(stages, [](const auto& row) { return row.kind != DeformerKind::skinning; });
        if (stage == stages.end()) return fail(__LINE__);
        const auto binding = project.execute(CreateObject{"Stage strength", shape, {}, {}, StackStrengthDefinition{stage->id}});
        if (!binding) return fail(__LINE__);
        const auto strength = binding->created_objects.front();
        show(strength);
        auto weaker = std::get<MeshDefinition>(project.object(shape)->rig);
        std::ranges::find(weaker.stack, stage->id, &DeformerOperation::id)->strength = 0.4;
        if (!edits(shape, [&] { return enter_row_number("stack.strength", 0.4); }, weaker)) return fail(__LINE__);
        // Animate offers the keyable fields only and stages them without changing Setup.
        if (!property_animation_->exercise_ffd_reopened_clip(clip, 0)) return fail(__LINE__);
        show(art);
        if (!deform_stages_->isHidden()) return fail(__LINE__);
        // Animate shows the vertex, selects FFD points that exist and edits nothing here.
        if (!opens("mesh.inspect_geometry", [&] { return static_cast<QWidget*>(vertex_index_); })) return fail(__LINE__);
        vertex_index_->setValue(2);
        if (vertex_position_->isEnabled() || vertex_uv_->isEnabled() || vertex_ffd_->isEnabled()) return fail(__LINE__);
        vertex_index_->setValue(1);
        if (!vertex_ffd_->isEnabled()) return fail(__LINE__);
        // Opening the tools again keeps the vertex tool on.
        for (int i = 0; i < 2; ++i)
            if (!actions_.invoke("mesh.show_tools") || !viewport_.vertex_tool_active()) return fail(__LINE__);
        // Only an active vertex tool takes a vertex.
        viewport_.select_mesh_vertex(shape, {2, 1});
        if (viewport_.selected_mesh_vertex(shape) != MeshVertexId{2, 1} || !actions_.invoke("tool.translate"))
            return fail(__LINE__);
        show(corner);
        const auto setup = project.object(corner);
        const auto staged = project.revision();
        if (!opens("mesh.edit_deformation", [&] { return row_editor("ffd.x"); }) || !enter_row_number("ffd.x", 9) ||
            project.revision() != staged || !property_animation_->exercise_ffd_pending(corner, AnimationChannel::ffd_x, 9) ||
            !actions_.invoke("animation.key_edited") || project.object(corner) != setup) return fail(__LINE__);
        show(bend);
        if (!opens("mesh.edit_deformation", [&] { return row_editor("warp.strength"); }) || !warp_targets_->isHidden() ||
            row_editor("warp.columns")) return fail(__LINE__);
        // The strength of a bound stage has its own row.
        show(strength);
        const auto unkeyed = project.revision();
        if (!opens("mesh.edit_deformation", [&] { return row_editor("stack.strength"); }) ||
            !enter_row_number("stack.strength", 0.25) || project.revision() != unkeyed ||
            !property_animation_->exercise_ffd_pending(strength, AnimationChannel::stack_strength, 0.25) ||
            !actions_.invoke("animation.key_edited")) return fail(__LINE__);
        // Animate selects existing grid points and never adds one.
        show(nested);
        if (!opens("mesh.inspect_warp_lattice", [&] { return static_cast<QWidget*>(warp_cell_[0]); })) return fail(__LINE__);
        warp_cell_[0]->setValue(1);
        warp_cell_[1]->setValue(1);
        if (warp_cell_open_->isEnabled()) return fail(__LINE__);
        warp_cell_[0]->setValue(2);
        const auto keyed = project.revision();
        warp_cell_open_->click();
        if (viewport_.selected_object() != second || project.revision() != keyed) return fail(__LINE__);
        show(second);
        if (!opens("mesh.edit_deformation", [&] { return row_editor("warp_point.x"); }) ||
            row_editor("warp_point.column") || !actions_.invoke("animation.mode")) return fail(__LINE__);
        qInfo("Deform fields verified for warps, grid points, targets, FFD, order, affine stages, bindings and keying");
        return true;
    }
    bool exercise_bone_inspector() {
        const auto fail = [this](int line) {
            qWarning() << "Bone inspector failed" << line << bone_rows_->problem() << QApplication::focusWidget();
            return false;
        };
        viewport_.new_project();
        auto& project = viewport_.document();
        const auto ref = [](std::uint64_t i) { return rig_transaction_ref(i); };
        const auto fixture = project.execute(std::vector<ProjectCommand>{
            CreateObject{"Bone rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Upper", ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Lower", ref(1), {{}, {40, 0}}, {}, BoneDefinition{25}},
            CreateObject{"Free", ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Reach & hold", ref(0), {}, {},
                ConstraintDefinition{.kind = ConstraintKind::two_bone, .bone = ref(1), .child = ref(2), .position = {50, 20}}},
            CreateObject{"Look", ref(0), {}, {},
                ConstraintDefinition{.kind = ConstraintKind::aim, .bone = ref(2), .position = {50, 20}, .order = 1, .enabled = false}},
            CreateObject{"Slot", ref(1), {}, {}, SlotDefinition{}},
            CreateObject{"Linked", {}, {}, {}, CharacterDefinition{ref(0), {}, {}}},
            CreateObject{"Clip", {}, {}, {}, AnimationDefinition{.rig = ref(0), .duration = 48000}}});
        if (!fixture) {
            qWarning() << QString::fromStdString(fixture.error().detail);
            return fail(__LINE__);
        }
        const auto ids = fixture->created_objects;
        const auto upper = ids[1], lower = ids[2], free = ids[3];
        window_.show();
        window_.activateWindow();
        for (int i = 0; i < 40 && QApplication::activeWindow() != &window_; ++i) {
            QEventLoop wait;
            QTimer::singleShot(25, &wait, &QEventLoop::quit);
            wait.exec();
        }
        const auto bone_of = [&](ObjectId id) { return std::get<BoneDefinition>(project.object(id)->rig); };
        viewport_.set_pose_mode(false);
        viewport_.select_object(ids[6]);
        refresh();
        if (actions_.available("rig.bone_length") || !bone_rows_->isHidden() || !bone_constraints_->isHidden())
            return fail(__LINE__);
        // The former dialog command opens the panel and focuses the field.
        viewport_.select_object(upper);
        auto* dock = window_.findChild<QDockWidget*>("inspector");
        dock->hide();
        if (!actions_.invoke("rig.bone_length") || dock->isHidden() || QApplication::activeModalWidget() ||
            bone_rows_->isHidden() || !slot_rows_->isHidden() || !property_selector_->isHidden() ||
            !numeric_[2]->isHidden()) return fail(__LINE__);
        QCoreApplication::processEvents();
        if (!actions_.invoke("rig.bone_length") || QApplication::focusWidget() != row_editor("bone.length"))
            return fail(__LINE__);
        // Every edit changes only its own value, in one undo step, and undo restores the object exactly.
        const auto edits = [&](auto apply, BoneDefinition expected) {
            const auto before = project.object(upper);
            const auto revision = project.revision();
            const auto depth = project.history_usage().undo_entries;
            if (!apply() || project.revision() != revision + 1 || project.history_usage().undo_entries != depth + 1 ||
                bone_of(upper) != expected || project.object(upper)->local != before->local) return false;
            const auto after = project.object(upper);
            if (!actions_.invoke("history.undo") || project.object(upper) != before ||
                !actions_.invoke("history.redo") || project.object(upper) != after ||
                !actions_.invoke("history.undo")) return false;
            refresh();
            return true;
        };
        if (!edits([&] { return enter_row_number("bone.length", 61.25); }, BoneDefinition{61.25}) ||
            !edits([&] { return enter_row_number("bone.length", 0); }, BoneDefinition{0}) ||
            !edits([&] { return choose_row("bone.inheritance", "No scale"); },
                   BoneDefinition{40, Inheritance::no_scale}) ||
            !edits([&] {
                qobject_cast<QCheckBox*>(row_editor("bone.visible"))->click();
                return true;
            }, BoneDefinition{40, Inheritance::full, false})) return fail(__LINE__);
        // Out of range input stays in range, as in the former dialog.
        if (!edits([&] { return enter_row_number("bone.length", 2e6); }, BoneDefinition{1e6})) return fail(__LINE__);
        const auto idle = project.revision();
        if (!enter_row_number("bone.length", 40) || project.revision() != idle ||
            bone_rows_->reset_button("bone.length") || !enter_row_number("bone.length", 12) ||
            !bone_rows_->reset_button("bone.length")) return fail(__LINE__);
        // A keyboard reset keeps focus on the row. A mouse reset returns it to the viewport for its shortcuts.
        bone_rows_->reset_button("bone.length")->setFocus(Qt::TabFocusReason);
        bone_rows_->reset_button("bone.length")->click();
        if (bone_of(upper).length != 40 || project.revision() != idle + 2 ||
            QApplication::focusWidget() != row_editor("bone.length")) return fail(__LINE__);
        refresh();
        if (!enter_row_number("bone.length", 12)) return fail(__LINE__);
        auto* pointer_reset = bone_rows_->reset_button("bone.length");
        // Only system events move focus on a click, so give the button focus the way a click does.
        pointer_reset->setFocus(Qt::MouseFocusReason);
        pointer_reset->click();
        if (bone_of(upper).length != 40 || bone_rows_->isAncestorOf(QApplication::focusWidget())) return fail(__LINE__);
        refresh();
        // Constraints list only entries that move this bone, with their state.
        const auto labels = [&] {
            QStringList result;
            for (const auto& entry : bone_constraint_entries_) result.append(entry.label);
            return result;
        };
        if (bone_constraints_->isHidden() || labels() != QStringList{"Reach & hold · Two-Bone IK"} ||
            !bone_constraints_empty_->isHidden()) return fail(__LINE__);
        viewport_.select_object(lower);
        refresh();
        if (labels() != QStringList{"Reach & hold · Two-Bone IK", "Look · Aim / One-Bone IK · off"}) return fail(__LINE__);
        // Tab visits fields, links and Add constraint in their visual order.
        auto sequence = bone_rows_->focus_order();
        sequence.push_back(bone_constraints_toggle_);
        sequence.insert(sequence.end(), bone_constraint_links_.begin(), bone_constraint_links_.end());
        sequence.push_back(add_constraint_);
        sequence.front()->setFocus(Qt::TabFocusReason);
        for (std::size_t i = 0; i < sequence.size(); ++i) {
            if (QApplication::focusWidget() != sequence[i]) {
                qWarning() << "Bone focus order" << i << sequence[i];
                return fail(__LINE__);
            }
            QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, {});
            QCoreApplication::sendEvent(sequence[i], &tab);
        }
        // An unrelated edit keeps the links and their focus.
        auto* kept = bone_constraint_links_.back();
        kept->setFocus(Qt::TabFocusReason);
        if (!project.execute(RenameObject{free, "Free bone"})) return fail(__LINE__);
        refresh();
        if (bone_constraint_links_.back() != kept || QApplication::focusWidget() != kept) return fail(__LINE__);
        const auto evidence = qEnvironmentVariable("DYNAMO_INSPECTOR_EVIDENCE");
        if (!evidence.isEmpty()) {
            dock->setMinimumWidth(320);
            window_.resize(1080, 900);
            QCoreApplication::processEvents();
            if (!dock->grab().save(evidence)) return fail(__LINE__);
        }
        const auto link_revision = project.revision();
        kept->click();
        if (viewport_.selected_object() != ids[5] || project.revision() != link_revision ||
            !bone_constraints_->isHidden() || !bone_rows_->isHidden() ||
            QApplication::focusWidget() != constraint_rows_->toggle("Constraint")) return fail(__LINE__);
        viewport_.select_object(free);
        refresh();
        if (!labels().isEmpty() || bone_constraints_empty_->isHidden()) return fail(__LINE__);
        // Add constraint offers the same commands as the other Add menus.
        auto* menu = add_constraint_->menu();
        QMetaObject::invokeMethod(menu, "aboutToShow", Qt::DirectConnection);
        if (menu->actions().size() != static_cast<qsizetype>(std::size(ui::add_constraints)) ||
            !std::ranges::all_of(menu->actions(), &QAction::isEnabled)) return fail(__LINE__);
        // Several bones show mixed values and change in one step. A mixed type selection hides the section.
        viewport_.select_objects({upper, lower});
        refresh();
        const auto pair_revision = project.revision();
        if (!actions_.available("rig.bone_length") || !bone_constraints_->isHidden() ||
            !dynamic_cast<PropertySpinBox*>(row_editor("bone.length"))->prefix().contains("Mixed") ||
            !enter_row_number("bone.length", 33) || project.revision() != pair_revision + 1 ||
            bone_of(upper).length != 33 || bone_of(lower).length != 33 || !project.undo() ||
            bone_of(upper).length != 40 || bone_of(lower).length != 25) return fail(__LINE__);
        viewport_.select_objects({upper, ids[6]});
        refresh();
        if (actions_.available("rig.bone_length") || !bone_rows_->isHidden() || !slot_rows_->isHidden())
            return fail(__LINE__);
        // An edit prepared for an older revision is dropped.
        viewport_.select_object(upper);
        refresh();
        auto* stale = dynamic_cast<PropertySpinBox*>(row_editor("bone.length"));
        if (!project.execute(RenameObject{free, "Free"})) return fail(__LINE__);
        const auto current = project.revision();
        stale->setValue(77);
        QMetaObject::invokeMethod(stale, "editingFinished", Qt::DirectConnection);
        refresh();
        if (project.revision() != current || bone_of(upper).length != 40 || stale->value() != 40) return fail(__LINE__);
        // In a character pose the length belongs to the character and the master stays unchanged.
        const auto master = project.object(upper);
        viewport_.preview_character(ids[7]);
        viewport_.set_pose_mode(true);
        viewport_.select_object(upper);
        refresh();
        const auto override_length = [&]() -> std::optional<double> {
            const auto bones = std::get<CharacterDefinition>(project.object(ids[7])->rig).bones;
            const auto found = bones.find(upper);
            return found == bones.end() ? std::nullopt : found->second.length;
        };
        if (!viewport_.authoring_pose() || actions_.available("rig.bone_length") || row_editor("bone.inheritance") ||
            row_editor("bone.visible") || add_constraint_->isEnabled() || bone_rows_->reset_button("bone.length") ||
            !enter_row_number("bone.length", 55) || override_length() != 55 || project.object(upper) != master)
            return fail(__LINE__);
        refresh();
        if (!bone_rows_->label("bone.length")->text().contains("override") || !bone_rows_->reset_button("bone.length"))
            return fail(__LINE__);
        bone_rows_->reset_button("bone.length")->click();
        if (override_length() || project.object(upper) != master ||
            dynamic_cast<PropertySpinBox*>(row_editor("bone.length"))->value() != 40) return fail(__LINE__);
        viewport_.set_pose_mode(false);
        viewport_.preview_character({});
        // Animate has no keyable bone fields here. The constraint links stay available.
        viewport_.select_object(upper);
        if (!actions_.invoke("animation.mode") || !property_animation_ ||
            !property_animation_->exercise_ffd_reopened_clip(ids[8], 0)) return fail(__LINE__);
        viewport_.select_object(upper);
        refresh();
        if (!bone_rows_->isHidden() || bone_constraints_->isHidden() || bone_constraint_links_.size() != 1 ||
            add_constraint_->isEnabled() || actions_.available("rig.bone_length") || !actions_.invoke("animation.mode"))
            return fail(__LINE__);
        qInfo("Bone fields verified for values, history, focus order, constraint links, mixed selection, stale edits and overrides");
        return true;
    }
    bool exercise_image_inspector() {
        const auto fail = [this](int line) {
            qWarning() << "Image inspector failed" << line << image_rows_->problem() << QApplication::focusWidget();
            return false;
        };
        QTemporaryDir directory;
        if (!directory.isValid()) return fail(__LINE__);
        viewport_.new_project();
        auto& project = viewport_.document();
        const std::array names{"red.png", "green.png", "blue & white.png"};
        std::array<AssetId, 4> images;
        for (std::size_t i = 0; i < images.size(); ++i) {
            const auto name = i < names.size() ? QString::fromLatin1(names[i]) : QStringLiteral("gone.png");
            if (i < names.size()) {
                std::vector<std::uint8_t> bytes{0, 0, 0, 255};
                bytes[i] = 255;
                const auto png = render::encode_png({1, 1, std::move(bytes)});
                QFile file(directory.filePath(name));
                if (png.empty() || !file.open(QIODevice::WriteOnly) ||
                    file.write(reinterpret_cast<const char*>(png.data()), static_cast<qint64>(png.size())) !=
                        static_cast<qint64>(png.size())) return fail(__LINE__);
            }
            const auto registered = project.execute(RegisterAsset{name.toStdString(), {}});
            if (!registered) return fail(__LINE__);
            images[i] = registered->created_assets.front();
        }
        const auto ref = [](std::uint64_t i) { return rig_transaction_ref(i); };
        MeshDefinition geometry;
        geometry.vertices = {{{2, 1}, {-32, -32}, {0, 1}, {{ref(1), 1}}}, {{2, 2}, {32, -32}, {1, 1}, {{ref(1), 1}}},
                             {{2, 3}, {32, 32}, {1, 0}, {{ref(1), 1}}}};
        geometry.triangles = {{{3, 1}, {{{2, 1}, {2, 2}, {2, 3}}}}};
        geometry.bones = {{ref(1), {}}};
        const auto fixture = project.execute(std::vector<ProjectCommand>{
            CreateObject{"Image rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Root", ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Slot", ref(1), {}, {}, SlotDefinition{0, "art"}},
            CreateObject{"Mesh slot", ref(1), {}, {}, SlotDefinition{1, "mesh"}},
            CreateObject{"Shape", ref(0), {}, {}, geometry},
            CreateObject{"Other shape", ref(0), {}, {}, geometry},
            CreateObject{"Region", ref(2), {}, images[0], RegionDefinition{}},
            CreateObject{"Second region", ref(2), {}, images[1], RegionDefinition{.dimensions = {20, 30}}},
            CreateObject{"Origin", ref(3), {}, images[0], MeshAttachmentDefinition{ref(4)}},
            CreateObject{"Copy", ref(3), {}, images[1], MeshAttachmentDefinition{ref(4)}},
            CreateObject{"Default", ref(0), {}, {}, SkinDefinition{true, {{ref(2), "art", ref(6)}, {ref(3), "mesh", ref(9)}}}},
            CreateObject{"Linked", {}, {}, {}, CharacterDefinition{ref(0), {}, {}}},
            CreateObject{"Clip", {}, {}, {}, AnimationDefinition{.rig = ref(0), .duration = 48000}}});
        if (!fixture) {
            qWarning() << QString::fromStdString(fixture.error().detail);
            return fail(__LINE__);
        }
        if (!viewport_.save_project(directory.filePath("Image.dynamo"))) return fail(__LINE__);
        const auto ids = fixture->created_objects;
        const auto region = ids[6], second = ids[7], origin = ids[8], copy = ids[9], character = ids[11];
        window_.show();
        window_.activateWindow();
        for (int i = 0; i < 40 && QApplication::activeWindow() != &window_; ++i) {
            QEventLoop wait;
            QTimer::singleShot(25, &wait, &QEventLoop::quit);
            wait.exec();
        }
        viewport_.set_pose_mode(false);
        const auto show = [&](ObjectId id) {
            viewport_.select_object(id);
            refresh();
        };
        show(ids[1]);
        if (actions_.available("rig.attachment_configure") || actions_.available("rig.image_sequence") ||
            !image_rows_->isHidden() || !sequence_frames_->isHidden()) return fail(__LINE__);
        // The former dialog commands open the panel and focus their fields, without a dialog.
        auto* dock = window_.findChild<QDockWidget*>("inspector");
        const auto opens = [&](const char* action, auto target) {
            dock->hide();
            if (!actions_.invoke(QString::fromLatin1(action)) || dock->isHidden() || QApplication::activeModalWidget())
                return false;
            QCoreApplication::processEvents();
            return actions_.invoke(QString::fromLatin1(action)) && QApplication::focusWidget() == target();
        };
        show(region);
        if (!opens("rig.attachment_configure", [&] { return row_editor("attachment.image"); }) ||
            !opens("rig.image_sequence", [&] { return static_cast<QWidget*>(&sequence_frames_->add()); }) ||
            !property_selector_->isHidden()) return fail(__LINE__);
        show(copy);
        viewport_.prepare_authoring_frame();
        actions_.refresh_availability();
        if (!opens("mesh.attachment_uv", [&] { return row_editor("mesh_attachment.uv_x"); })) return fail(__LINE__);
        // Each type shows only its own fields.
        const auto shown = [&](ObjectId id, const QStringList& prefixes) {
            show(id);
            return std::ranges::all_of(inspector::properties(), [&](const auto& field) {
                if (!field.id.startsWith("region.") && !field.id.startsWith("mesh_attachment.") &&
                    !field.id.startsWith("attachment.") && !field.id.startsWith("sequence.")) return true;
                const bool expected = field.id != "mesh_attachment.inherit_sequence" &&
                    std::ranges::any_of(prefixes, [&](const auto& prefix) { return field.id.startsWith(prefix); });
                if ((row_editor(field.id) != nullptr) == expected) return true;
                qWarning() << "Image field" << field.id;
                return false;
            });
        };
        if (!shown(region, {"attachment.", "region."}) || !shown(copy, {"attachment.", "mesh_attachment."}))
            return fail(__LINE__);
        // Every edit changes only its own value, in one undo step, and undo restores the object exactly.
        const auto edits = [&](ObjectId id, auto apply, auto change) {
            show(id);
            const auto before = project.object(id);
            auto expected = *before;
            change(expected);
            const auto revision = project.revision();
            const auto depth = project.history_usage().undo_entries;
            if (!apply() || project.revision() != revision + 1 || project.history_usage().undo_entries != depth + 1)
                return false;
            const auto after = project.object(id);
            if (after->rig != expected.rig || after->local != expected.local || after->asset != expected.asset ||
                after->parent != expected.parent) return false;
            const bool restored = actions_.invoke("history.undo") && project.object(id) == before &&
                actions_.invoke("history.redo") && project.object(id) == after &&
                actions_.invoke("history.undo") && project.object(id) == before;
            refresh();
            return restored;
        };
        const auto number = [&](ObjectId id, const char* field, double value, auto change) {
            return edits(id, [&] { return enter_row_number(QString::fromLatin1(field), value); }, change);
        };
        const auto check = [&](ObjectId id, const char* field, auto change) {
            return edits(id, [&] {
                auto* box = qobject_cast<QCheckBox*>(row_editor(QString::fromLatin1(field)));
                if (box) box->click();
                return box != nullptr;
            }, change);
        };
        const auto choose = [&](ObjectId id, const char* field, const QString& text, auto change) {
            return edits(id, [&] { return choose_row(QString::fromLatin1(field), text); }, change);
        };
        using R = RegionDefinition;
        using M = MeshAttachmentDefinition;
        using O = ObjectRecord;
        const auto precise = 0.1234567891;
        if (!choose(region, "attachment.image", names[2], [&](O& o) { o.asset = images[2]; }) ||
            !check(region, "region.visible", [](O& o) { std::get<R>(o.rig).visible = false; }) ||
            !number(region, "region.width", 2e6, [](O& o) { std::get<R>(o.rig).dimensions.x = 2e6; }) ||
            !number(region, "region.height", 12.5, [](O& o) { std::get<R>(o.rig).dimensions.y = 12.5; }) ||
            !number(region, "region.pivot_x", precise, [&](O& o) { std::get<R>(o.rig).pivot.x = precise; }) ||
            !number(region, "region.pivot_y", 0.2, [](O& o) { std::get<R>(o.rig).pivot.y = 0.2; }) ||
            !number(region, "region.u_min", 0.1, [](O& o) { std::get<R>(o.rig).uv[0] = 0.1; }) ||
            !number(region, "region.v_min", 0.2, [](O& o) { std::get<R>(o.rig).uv[1] = 0.2; }) ||
            !number(region, "region.u_max", 0.8, [](O& o) { std::get<R>(o.rig).uv[2] = 0.8; }) ||
            !number(region, "region.v_max", 0.9, [](O& o) { std::get<R>(o.rig).uv[3] = 0.9; })) return fail(__LINE__);
        for (const auto id : {region, copy})
            if (!number(id, "attachment.basis_xx", precise, [&](O& o) { o.local.linear.m00 = precise; }) ||
                !number(id, "attachment.basis_xy", 0.5, [](O& o) { o.local.linear.m01 = 0.5; }) ||
                !number(id, "attachment.basis_yx", 0.6, [](O& o) { o.local.linear.m10 = 0.6; }) ||
                !number(id, "attachment.basis_yy", 0.7, [](O& o) { o.local.linear.m11 = 0.7; })) return fail(__LINE__);
        if (!choose(copy, "attachment.image", names[2], [&](O& o) { o.asset = images[2]; }) ||
            !check(copy, "mesh_attachment.visible", [](O& o) { std::get<M>(o.rig).visible = false; }) ||
            !choose(copy, "mesh_attachment.mesh", "Other shape", [&](O& o) { std::get<M>(o.rig).mesh = ids[5]; }) ||
            !choose(copy, "mesh_attachment.source", "Origin", [&](O& o) { std::get<M>(o.rig).source_attachment = origin; }) ||
            !check(copy, "mesh_attachment.inherit_ffd", [](O& o) { std::get<M>(o.rig).inherit_ffd = false; }) ||
            !number(copy, "mesh_attachment.uv_x", 0.1, [](O& o) { std::get<M>(o.rig).uv_transform.translation.x = 0.1; }) ||
            !number(copy, "mesh_attachment.uv_y", 0.2, [](O& o) { std::get<M>(o.rig).uv_transform.translation.y = 0.2; }) ||
            !number(copy, "mesh_attachment.uv_xx", 0.3, [](O& o) { std::get<M>(o.rig).uv_transform.linear.m00 = 0.3; }) ||
            !number(copy, "mesh_attachment.uv_xy", 0.4, [](O& o) { std::get<M>(o.rig).uv_transform.linear.m01 = 0.4; }) ||
            !number(copy, "mesh_attachment.uv_yx", 0.5, [](O& o) { std::get<M>(o.rig).uv_transform.linear.m10 = 0.5; }) ||
            !number(copy, "mesh_attachment.uv_yy", 0.6, [](O& o) { std::get<M>(o.rig).uv_transform.linear.m11 = 0.6; }))
            return fail(__LINE__);
        // Changing the mesh or the source drops links that would no longer be valid, in the same step.
        show(copy);
        if (choose_row("mesh_attachment.source", "Copy") || !choose_row("mesh_attachment.source", "Origin") ||
            !check(copy, "mesh_attachment.inherit_sequence", [](O& o) { std::get<M>(o.rig).inherit_sequence = true; }))
            return fail(__LINE__);
        qobject_cast<QCheckBox*>(row_editor("mesh_attachment.inherit_sequence"))->click();
        const auto unlink = [&](O& o) {
            std::get<M>(o.rig).source_attachment = {};
            std::get<M>(o.rig).inherit_sequence = false;
        };
        if (!choose(copy, "mesh_attachment.source", "None (shared geometry only)", unlink) ||
            !choose(copy, "mesh_attachment.mesh", "Other shape", [&](O& o) { unlink(o); std::get<M>(o.rig).mesh = ids[5]; }) ||
            !project.undo() || !project.undo()) return fail(__LINE__);
        // An unreadable image keeps the project and shows the reason and the former choice.
        show(region);
        const auto idle = project.revision();
        if (!choose_row("attachment.image", "gone.png") || project.revision() != idle ||
            !image_rows_->problem().contains("missing") ||
            qobject_cast<QComboBox*>(row_editor("attachment.image"))->currentText() != names[0]) return fail(__LINE__);
        show(second);
        if (!image_rows_->problem().isEmpty()) return fail(__LINE__);
        // Frames keep their order, may repeat, and removing the last one removes the sequence.
        const auto add_frame = [&](const QString& name) {
            auto* menu = sequence_frames_->add().menu();
            QMetaObject::invokeMethod(menu, "aboutToShow", Qt::DirectConnection);
            for (auto* action : menu->actions())
                if (action->text() == QString(name).replace("&", "&&")) {
                    action->trigger();
                    return true;
                }
            return false;
        };
        const auto frames = [&](ObjectId id, std::vector<AssetId> expected, std::uint32_t index = 0) {
            const auto record = project.object(id);
            const auto* sequence = image_sequence(record->rig);
            return sequence->frames == expected && sequence->index == index;
        };
        for (const auto id : {region, copy}) {
            show(id);
            const auto plain = project.object(id);
            const auto revision = project.revision();
            if (!add_frame("gone.png") || project.revision() != revision || image_rows_->problem().isEmpty())
                return fail(__LINE__);
            if (!add_frame(names[0]) || !add_frame(names[2]) || !add_frame(names[0]) || project.revision() != revision + 3)
                return fail(__LINE__);
            if (!frames(id, {images[0], images[2], images[0]}) || sequence_frames_->list().currentRow() != 2 ||
                sequence_frames_->down().isEnabled()) return fail(__LINE__);
            if (!enter_row_number("sequence.index", 2)) return fail(__LINE__);
            sequence_frames_->up().click();
            if (!frames(id, {images[0], images[0], images[2]}, 2) || sequence_frames_->list().currentRow() != 1)
                return fail(__LINE__);
            sequence_frames_->remove().click();
            if (!frames(id, {images[0], images[2]}, 1) || !choose_row("sequence.mode", "Loop") ||
                !enter_row_number("sequence.rate", 12)) return fail(__LINE__);
            sequence_frames_->remove().click();
            sequence_frames_->remove().click();
            if (project.object(id)->rig != plain->rig || row_editor("sequence.mode") ||
                !sequence_frames_->list().isHidden() || sequence_frames_->remove().isEnabled()) return fail(__LINE__);
        }
        show(region);
        if (!add_frame(names[0]) || !add_frame(names[1])) return fail(__LINE__);
        const auto evidence = qEnvironmentVariable("DYNAMO_INSPECTOR_EVIDENCE");
        const auto capture = [&](ObjectId id, const char* name) {
            dock->setMinimumWidth(320);
            window_.resize(1080, 1000);
            show(id);
            QCoreApplication::processEvents();
            for (const auto* area : dock->findChildren<QScrollArea*>())
                if (area->horizontalScrollBar()->maximum() > 0) {
                    for (const auto* child : area->findChildren<QWidget*>())
                        if (child->isVisible() && child->minimumSizeHint().width() > 60)
                            qWarning() << "Wide" << name << child->minimumSizeHint().width() << child;
                    return false;
                }
            return evidence.isEmpty() ||
                dock->grab().save(QString(evidence).replace(".bmp", QStringLiteral("-%1.bmp").arg(QString::fromLatin1(name))));
        };
        for (const auto* section : {"Crop", "Basis matrix", "Texture mapping"}) image_rows_->toggle(section)->setChecked(false);
        if (!capture(region, "region") || !capture(copy, "mesh")) return fail(__LINE__);
        for (const auto* section : {"Crop", "Basis matrix", "Texture mapping"}) image_rows_->toggle(section)->setChecked(true);
        if (!capture(copy, "open")) return fail(__LINE__);
        // Tab visits the fields and then the frames in their visual order.
        show(region);
        auto sequence = image_rows_->focus_order();
        sequence.push_back(sequence_frames_->findChild<QToolButton*>({}, Qt::FindDirectChildrenOnly));
        sequence.push_back(&sequence_frames_->list());
        sequence.push_back(&sequence_frames_->add());
        sequence.front()->setFocus(Qt::TabFocusReason);
        for (std::size_t i = 0; i < sequence.size(); ++i) {
            if (QApplication::focusWidget() != sequence[i]) {
                qWarning() << "Image focus order" << i << sequence[i];
                return fail(__LINE__);
            }
            QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, {});
            QCoreApplication::sendEvent(sequence[i], &tab);
        }
        // The command scrolls to a field below the visible part of the panel.
        window_.resize(1080, 640);
        show(copy);
        viewport_.prepare_authoring_frame();
        actions_.refresh_availability();
        if (!actions_.invoke("mesh.attachment_uv")) return fail(__LINE__);
        for (int i = 0; i < 4; ++i) QCoreApplication::processEvents();
        if (row_editor("mesh_attachment.uv_x")->visibleRegion().isEmpty()) return fail(__LINE__);
        // Several images show mixed values and change in one step. Images and meshes share the image and basis.
        viewport_.select_objects({region, second});
        refresh();
        const auto pair = project.revision();
        if (!sequence_frames_->isHidden() || actions_.available("rig.image_sequence") ||
            !dynamic_cast<PropertySpinBox*>(row_editor("region.width"))->prefix().contains("Mixed") ||
            !enter_row_number("region.width", 33) || project.revision() != pair + 1 ||
            std::get<R>(project.object(second)->rig).dimensions.x != 33 || !project.undo()) return fail(__LINE__);
        viewport_.select_objects({region, copy});
        refresh();
        if (!row_editor("attachment.image") || row_editor("region.width") || row_editor("mesh_attachment.mesh"))
            return fail(__LINE__);
        // An edit prepared for an older revision is dropped.
        show(region);
        auto* stale = dynamic_cast<PropertySpinBox*>(row_editor("region.width"));
        const auto current_region = project.object(region);
        if (!project.execute(RenameObject{second, "Renamed"})) return fail(__LINE__);
        const auto current = project.revision();
        stale->setValue(77);
        QMetaObject::invokeMethod(stale, "editingFinished", Qt::DirectConnection);
        sequence_frames_->remove().click();
        refresh();
        if (project.revision() != current || project.object(region) != current_region) return fail(__LINE__);
        // A linked character replaces the texture mapping. The master stays unchanged.
        const auto master = project.object(copy);
        const auto link = project.object(character);
        const auto mapping = [&]() -> std::optional<Transform2D> {
            const auto regions = std::get<CharacterDefinition>(project.object(character)->rig).regions;
            const auto found = regions.find(copy);
            return found == regions.end() ? std::nullopt : found->second.uv_transform;
        };
        for (const bool posed : {false, true}) {
            viewport_.preview_character(character);
            viewport_.set_pose_mode(posed);
            show(copy);
            if (!enter_row_number("mesh_attachment.uv_x", 0.25) || !enter_row_number("mesh_attachment.uv_yy", 2) ||
                mapping() != Transform2D{{1, 0, 0, 2}, {0.25, 0}} || project.object(copy) != master ||
                (row_editor("attachment.image") && row_editor("attachment.image")->isEnabled()) ||
                !sequence_frames_->isHidden()) return fail(__LINE__);
            if (!image_rows_->label("mesh_attachment.uv_x")->text().contains("override")) return fail(__LINE__);
            image_rows_->reset_button("mesh_attachment.uv_x")->click();
            if (project.object(character)->rig != link->rig || project.object(copy) != master) return fail(__LINE__);
        }
        viewport_.set_pose_mode(false);
        viewport_.preview_character({});
        // Animate shows only the sequence fields.
        show(region);
        if (!actions_.invoke("animation.mode") || !property_animation_ ||
            !property_animation_->exercise_ffd_reopened_clip(ids[12], 0)) return fail(__LINE__);
        if (!shown(region, {"sequence."}) || !sequence_frames_->isHidden() || !enter_row_number("sequence.index", 1) ||
            !actions_.invoke("animation.key_edited") || !keyed_here_(region, AnimationChannel::sequence_index) ||
            project.object(region) != current_region) return fail(__LINE__);
        refresh();
        if (!image_rows_->label("sequence.index")->text().contains("◆") || !actions_.invoke("animation.mode"))
            return fail(__LINE__);
        qInfo("Image fields verified for regions and meshes, history, frames, focus order, rejection, overrides and keys");
        return true;
    }
    /// Edits the weights of the shown pinned character through the Inspector. The pinned rig is read only.
    bool exercise_pinned_character_weights() {
        const auto fail = [this](int line) {
            qWarning() << "Pinned character weights failed" << line << character_sections_->problem();
            return false;
        };
        auto& project = viewport_.document();
        const auto character = viewport_.previewed_character();
        const auto original = project.object(character);
        const auto* link = original ? std::get_if<CharacterDefinition>(&original->rig) : nullptr;
        if (!link || !link->external) return fail(__LINE__);
        const auto rig = viewport_.preview_rig_records(character);
        const auto source = std::ranges::find_if(rig, [](const auto& row) {
            const auto* mesh = std::get_if<MeshDefinition>(&row.rig);
            return mesh && mesh->bones.size() >= 2 && !mesh->vertices.empty();
        });
        if (source == rig.end()) return fail(__LINE__);
        const auto& mesh = std::get<MeshDefinition>(source->rig);
        auto cleared = *link;
        cleared.mesh_weights.erase(source->id);
        auto changed = cleared;
        changed.mesh_weights[source->id] = {mesh.topology_revision, {{mesh.vertices.front().id, {{mesh.bones[1].id, 1}}}}};
        if (!project.execute(UpdateRig{character, changed})) return fail(__LINE__);
        const auto weighted = project.object(character);
        // From a closed preview the command shows the character, which loads its pinned rig.
        viewport_.preview_character({});
        viewport_.select_object(character);
        refresh();
        show_inspector();
        if (!character_field<QPushButton>("show") || !actions_.invoke("mesh.edit_character_weights") ||
            QApplication::activeModalWidget() || viewport_.previewed_character() != character ||
            character_field<QPushButton>("show") || character_field<QComboBox>("mapping") ||
            !choose_character("weight-mesh", QString::fromStdString(source->name))) return fail(__LINE__);
        const auto revision = project.revision();
        if (!press_character("weights-reset") || project.revision() != revision + 1 ||
            std::get<CharacterDefinition>(project.object(character)->rig) != cleared || !project.undo() ||
            project.object(character) != weighted || !project.redo() ||
            std::get<CharacterDefinition>(project.object(character)->rig) != cleared) return fail(__LINE__);
        refresh();
        const auto before_paint = project.revision();
        if (!press_character("paint") || !viewport_.weight_tool_active() || project.revision() != before_paint ||
            viewport_.preview_rig_records(character) != rig) return fail(__LINE__);
        // Leave the project as it was found.
        if (project.object(character) != original && !project.execute(UpdateRig{character, original->rig})) return fail(__LINE__);
        return true;
    }
    bool exercise_character_inspector() {
        const auto fail = [this](int line) {
            qWarning() << "Character inspector failed" << line << character_sections_->problem() << QApplication::focusWidget();
            return false;
        };
        viewport_.new_project();
        auto& project = viewport_.document();
        const auto ref = [](std::uint64_t i) { return rig_transaction_ref(i); };
        QTemporaryDir directory;
        const auto png = render::encode_png({1, 1, {255, 0, 0, 255}});
        for (const auto* name : {"body.png", "other.png"}) {
            QFile file(directory.filePath(name));
            if (!directory.isValid() || png.empty() || !file.open(QIODevice::WriteOnly) ||
                file.write(reinterpret_cast<const char*>(png.data()), static_cast<qint64>(png.size())) !=
                    static_cast<qint64>(png.size())) return fail(__LINE__);
        }
        const auto assets = project.execute(std::array<ProjectCommand, 3>{
            RegisterAsset{"body.png", {}}, RegisterAsset{"other.png", {}}, RegisterAsset{"missing.png", {}}});
        if (!assets) return fail(__LINE__);
        const auto image = assets->created_assets[0], other = assets->created_assets[1];
        MeshDefinition mesh;
        for (int i = 0; i < 3; ++i)
            mesh.vertices.push_back({{1, static_cast<std::uint64_t>(i + 1)}, {i == 1 ? 40.0 : 0.0, i == 2 ? 40.0 : 0.0},
                                     {i == 1 ? 1.0 : 0.0, i == 2 ? 1.0 : 0.0}, {{ref(1), 1}}});
        mesh.triangles = {{{1, 1}, {mesh.vertices[0].id, mesh.vertices[1].id, mesh.vertices[2].id}}};
        mesh.bones = {{ref(1), {}}, {ref(2), {}}};
        const auto fixture = project.execute(std::vector<ProjectCommand>{
            CreateObject{"Hero rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Root", ref(0), {}, {}, BoneDefinition{.length = 20}},
            CreateObject{"Arm & hand", ref(1), {{}, {10, 5}}, {}, BoneDefinition{.length = 30}},
            CreateObject{"Body", ref(1), {}, {}, SlotDefinition{0, "art"}},
            CreateObject{"Body mesh", ref(0), {}, {}, mesh},
            CreateObject{"Round", ref(3), {}, image, MeshAttachmentDefinition{ref(4)}},
            CreateObject{"Square", ref(3), {}, image, MeshAttachmentDefinition{ref(4)}},
            CreateObject{"Flat", ref(3), {}, image, RegionDefinition{}},
            CreateObject{"Default", ref(0), {}, {}, SkinDefinition{true, {{ref(3), "art", ref(5)}}}},
            CreateObject{"Winter", ref(0), {}, {}, SkinDefinition{}},
            CreateObject{"Hero", {}, {}, {}, CharacterDefinition{ref(0), {}, {}}},
            CreateObject{"Friend", {}, {}, {}, CharacterDefinition{ref(0), {}, {}}}});
        if (!fixture) {
            qWarning() << QString::fromStdString(fixture.error().detail);
            return fail(__LINE__);
        }
        if (!viewport_.save_project(directory.filePath("Hero.dynamo"))) return fail(__LINE__);
        const auto ids = fixture->created_objects;
        const auto root = ids[1], arm = ids[2], body = ids[3], geometry = ids[4], round = ids[5], square = ids[6];
        const auto fallback = ids[8], winter = ids[9], hero = ids[10], peer = ids[11];
        const auto master = [&] {
            std::vector<std::optional<ObjectRecord>> rows;
            for (const auto id : ids) if (id != hero) rows.push_back(project.object(id));
            return rows;
        };
        const auto untouched = master();
        window_.show();
        window_.activateWindow();
        for (int i = 0; i < 40 && QApplication::activeWindow() != &window_; ++i) {
            QEventLoop wait;
            QTimer::singleShot(25, &wait, &QEventLoop::quit);
            wait.exec();
        }
        viewport_.set_pose_mode(false);
        const auto show = [&](ObjectId id) {
            viewport_.select_object(id);
            refresh();
        };
        const auto link = [&] { return std::get<CharacterDefinition>(project.object(hero)->rig); };
        auto& images = character_sections_->images();
        auto& bones = character_sections_->bones();
        show(root);
        if (!character_sections_->isHidden() || actions_.available("character.skin")) return fail(__LINE__);
        show(hero);
        auto* dock = window_.findChild<QDockWidget*>("inspector");
        // Each former dialog command opens the panel at its section, without a dialog.
        const std::array<std::pair<const char*, const char*>, 7> commands{{
            {"character.skin", "skin"}, {"character.artwork", "images.add"}, {"character.mesh_attachment", "mapping"},
            {"character.translation", "bones.add"}, {"character.length", "bones.add"},
            {"character.reset_override", "bones.add"}, {"mesh.edit_character_weights", "weight-mesh"}}};
        for (const auto& [command, field] : commands) {
            dock->hide();
            if (!actions_.invoke(QString::fromLatin1(command)) || dock->isHidden() || QApplication::activeModalWidget())
                return fail(__LINE__);
            QCoreApplication::processEvents();
            if (!actions_.invoke(QString::fromLatin1(command)) || !character_field<QWidget>(field) ||
                QApplication::focusWidget() != character_field<QWidget>(field)) {
                qWarning() << command;
                return fail(__LINE__);
            }
        }
        // Every edit is one undo step that gives exactly the expected character.
        const auto edits = [&](auto apply, const CharacterDefinition& expected) {
            const auto before = project.object(hero);
            const auto revision = project.revision();
            const auto depth = project.history_usage().undo_entries;
            if (!apply() || project.revision() != revision + 1 || project.history_usage().undo_entries != depth + 1 ||
                link() != expected || !character_sections_->problem().isEmpty()) return false;
            const auto after = project.object(hero);
            const bool same = actions_.invoke("history.undo") && project.object(hero) == before &&
                actions_.invoke("history.redo") && project.object(hero) == after;
            refresh();
            return same;
        };
        auto expected = link();
        expected.skin = winter;
        if (!edits([&] { return choose_character("skin", "Winter"); }, expected)) return fail(__LINE__);
        expected.skin = {};
        if (!edits([&] { return choose_character("skin", "Rig default"); }, expected)) return fail(__LINE__);

        // Adding an entry opens its fields. Nothing is written before the first value.
        const auto idle = project.revision();
        if (!open_change(images, "Round") || project.revision() != idle || images.list().count() != 1 ||
            !images.list().currentItem()->text().contains("no change yet") ||
            !character_field<QComboBox>("image") || press_character("offset-reset")) return fail(__LINE__);
        images.remove().click();
        if (project.revision() != idle || images.list().count() != 0 || character_field<QComboBox>("image"))
            return fail(__LINE__);
        if (!open_change(images, "Square")) return fail(__LINE__);
        expected.regions[square].image = other;
        if (!edits([&] { return choose_character("image", "other.png"); }, expected)) return fail(__LINE__);
        expected.regions[square].offset = Transform2D{{}, {4, 0}};
        if (!edits([&] { return enter_character("offset-x", 4); }, expected)) return fail(__LINE__);
        expected.regions[square].offset->translation.y = -2.5;
        if (!edits([&] { return enter_character("offset-y", -2.5); }, expected)) return fail(__LINE__);
        // An unreadable image keeps the project and shows the former one with the reason.
        const auto readable = project.revision();
        if (!choose_character("image", "missing.png") || project.revision() != readable ||
            !character_sections_->problem().contains("supported PNG") ||
            character_field<QComboBox>("image")->currentText() != "other.png") return fail(__LINE__);
        refresh();
        // A second change sorts before the first and stays current.
        if (!open_change(images, "Round") || images.list().currentRow() != 0 || images.list().count() != 2)
            return fail(__LINE__);
        expected.regions[round].offset = Transform2D{{}, {7, 0}};
        if (!edits([&] { return enter_character("offset-x", 7); }, expected) || images.list().currentRow() != 0)
            return fail(__LINE__);
        expected.regions.erase(round);
        // The entry stays open after its last change is reset, so another field can follow.
        if (!edits([&] {
                return press_character("offset-reset") && images.list().count() == 2 &&
                    images.list().currentItem()->text().contains("no change yet");
            }, expected)) return fail(__LINE__);
        if (!open_change(images, "Square")) return fail(__LINE__);
        expected.regions[square].offset.reset();
        if (!edits([&] { return press_character("offset-reset"); }, expected)) return fail(__LINE__);

        if (!open_change(bones, "Arm & hand") || character_field<QDoubleSpinBox>("length")->value() != 30 ||
            character_field<QDoubleSpinBox>("position-x")->value() != 10) return fail(__LINE__);
        const auto unchanged = project.revision();
        if (!enter_character("length", 30) || project.revision() != unchanged) return fail(__LINE__);
        expected.bones[arm].length = 45;
        if (!edits([&] { return enter_character("length", 45); }, expected)) return fail(__LINE__);
        // One axis keeps the rig's value of the other.
        expected.bones[arm].translation = Vector2{10, 12};
        if (!edits([&] { return enter_character("position-y", 12); }, expected)) return fail(__LINE__);
        expected.bones[arm].length.reset();
        if (!edits([&] { return press_character("length-reset"); }, expected)) return fail(__LINE__);
        // Removing the entry clears every change, also those made in Test pose.
        auto posed = link();
        posed.bones[arm].rotation = 0.5;
        if (!project.execute(UpdateRig{hero, posed})) return fail(__LINE__);
        refresh();
        if (!bones.list().currentItem()->text().contains("position, rotation")) return fail(__LINE__);
        expected.bones.erase(arm);
        if (!edits([&] { bones.remove().click(); return true; }, expected)) return fail(__LINE__);

        // Assigning a mesh adds a variant skin and leaves the rig's skins alone.
        const auto skins = rig_records<SkinDefinition>(ids[0]).size();
        const auto before_mesh = project.object(hero);
        if (press_character("assign") || !choose_character("mesh", "Square") || !press_character("assign") ||
            viewport_.selected_object() != hero || rig_records<SkinDefinition>(ids[0]).size() != skins + 1)
            return fail(__LINE__);
        const auto variant = project.object(link().skin);
        if (!variant || std::get<SkinDefinition>(variant->rig).entries != std::vector<SkinEntry>{{body, "art", square}} ||
            project.object(fallback) != untouched[8] || !actions_.invoke("history.undo") ||
            project.object(hero) != before_mesh || rig_records<SkinDefinition>(ids[0]).size() != skins) return fail(__LINE__);
        refresh();

        // An edit against an older state is dropped.
        if (!open_change(bones, "Root")) return fail(__LINE__);
        auto newer = link();
        newer.skin = winter;
        if (!project.execute(UpdateRig{hero, newer})) return fail(__LINE__);
        const auto stale = project.revision();
        if (!enter_character("length", 99) || project.revision() != stale || link() != newer ||
            !project.undo()) return fail(__LINE__);
        refresh();

        auto weighted = link();
        weighted.mesh_weights[geometry] = {std::get<MeshDefinition>(project.object(geometry)->rig).topology_revision,
                                           {{mesh.vertices[0].id, {{arm, 1}}}}};
        if (!project.execute(UpdateRig{hero, weighted})) return fail(__LINE__);
        refresh();
        if (!open_change(bones, "Arm & hand") || !enter_character("position-x", 14)) return fail(__LINE__);
        const auto evidence = qEnvironmentVariable("DYNAMO_INSPECTOR_EVIDENCE");
        dock->setMinimumWidth(320);
        window_.resize(1080, 1100);
        for (int i = 0; i < 4; ++i) QCoreApplication::processEvents();
        for (const auto* area : dock->findChildren<QScrollArea*>())
            if (area->horizontalScrollBar()->maximum() > 0) return fail(__LINE__);
        if (!evidence.isEmpty() && !dock->grab().save(evidence)) return fail(__LINE__);
        // Tab visits the fields in their visual order.
        const auto order = character_sections_->focus_order();
        order.front()->setFocus(Qt::TabFocusReason);
        for (std::size_t i = 0; i < order.size(); ++i) {
            if (QApplication::focusWidget() != order[i]) {
                qWarning() << "Tab order" << i << order[i];
                return fail(__LINE__);
            }
            QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
            QCoreApplication::sendEvent(order[i], &tab);
        }
        // The wheel leaves an unfocused choice alone.
        const auto before_wheel = project.revision();
        auto* skin = character_field<QComboBox>("skin");
        bones.list().setFocus();
        QWheelEvent wheel({5, 5}, skin->mapToGlobal(QPointF{5, 5}), {}, {0, -120}, {}, {}, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(skin, &wheel);
        if (project.revision() != before_wheel) return fail(__LINE__);

        auto cleared = link();
        cleared.mesh_weights.clear();
        if (!edits([&] { return press_character("weights-reset"); }, cleared) || press_character("weights-reset"))
            return fail(__LINE__);
        // Painting shows the character and selects the image that uses the mesh.
        viewport_.preview_character({});
        show(hero);
        const auto before_paint = project.revision();
        if (!press_character("paint") || viewport_.previewed_character() != hero || !viewport_.weight_tool_active() ||
            viewport_.selected_object() != round || project.revision() != before_paint) return fail(__LINE__);
        refresh();
        if (!character_sections_->isHidden() || master() != untouched) return fail(__LINE__);
        show(peer);
        if (images.list().count() != 0 || bones.list().count() != 0) return fail(__LINE__);
        viewport_.preview_character({});
        qInfo("Character sections edit skin, images, meshes, bones and weights as single undo steps");
        return true;
    }
    bool exercise_skin_inspector() {
        const auto fail = [this](int line) {
            qWarning() << "Skin inspector failed" << line << skin_rows_->problem() << QApplication::focusWidget();
            return false;
        };
        viewport_.new_project();
        auto& project = viewport_.document();
        const auto ref = [](std::uint64_t i) { return rig_transaction_ref(i); };
        QTemporaryDir directory;
        const auto png = render::encode_png({1, 1, {255, 0, 0, 255}});
        QFile file(directory.filePath("skin.png"));
        if (!directory.isValid() || png.empty() || !file.open(QIODevice::WriteOnly) ||
            file.write(reinterpret_cast<const char*>(png.data()), static_cast<qint64>(png.size())) !=
                static_cast<qint64>(png.size())) return fail(__LINE__);
        file.close();
        const auto asset = project.execute(RegisterAsset{"skin.png", {}});
        if (!asset) return fail(__LINE__);
        const auto image = asset->created_assets.front();
        const auto fixture = project.execute(std::vector<ProjectCommand>{
            CreateObject{"Skin rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Root", ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Cape & hood", ref(1), {{}, {20, 0}}, {}, BoneDefinition{}},
            CreateObject{"Body", ref(1), {}, {}, SlotDefinition{0, "art"}},
            CreateObject{"Hat", ref(1), {}, {}, SlotDefinition{1, ""}},
            CreateObject{"Red", ref(3), {}, image, RegionDefinition{}},
            CreateObject{"Blue", ref(3), {}, image, RegionDefinition{}},
            CreateObject{"Cap", ref(4), {}, image, RegionDefinition{}},
            CreateObject{"Marker", ref(4), {}, {}, PointAttachmentDefinition{}},
            CreateObject{"Aim", ref(0), {}, {}, ConstraintDefinition{.bone = ref(2), .position = {40, 0}}},
            CreateObject{"Default", ref(0), {}, {}, SkinDefinition{true, {{ref(3), "art", ref(5)}}}},
            CreateObject{"Variant", ref(0), {}, {}, SkinDefinition{}},
            CreateObject{"Linked", {}, {}, {}, CharacterDefinition{ref(0), {}, {}}},
            CreateObject{"Other rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Other root", ref(13), {}, {}, BoneDefinition{}},
            CreateObject{"Other default", ref(13), {}, {}, SkinDefinition{true, {}}}});
        if (!fixture) {
            qWarning() << QString::fromStdString(fixture.error().detail);
            return fail(__LINE__);
        }
        if (!viewport_.save_project(directory.filePath("Skin.dynamo"))) return fail(__LINE__);
        const auto ids = fixture->created_objects;
        const auto bone = ids[2], body = ids[3], hat = ids[4], red = ids[5], blue = ids[6], cap = ids[7], aim = ids[9];
        const auto fallback = ids[10], variant = ids[11], character = ids[12], foreign = ids[15];
        window_.show();
        window_.activateWindow();
        for (int i = 0; i < 40 && QApplication::activeWindow() != &window_; ++i) {
            QEventLoop wait;
            QTimer::singleShot(25, &wait, &QEventLoop::quit);
            wait.exec();
        }
        viewport_.set_pose_mode(false);
        const auto show = [&](ObjectId id) {
            viewport_.select_object(id);
            refresh();
        };
        const auto skin_of = [&](ObjectId id) { return std::get<SkinDefinition>(project.object(id)->rig); };
        const std::array lists{skin_images_, skin_bones_, skin_constraints_};
        const auto lists_hidden = [&] {
            return std::ranges::all_of(lists, [](const auto* list) { return list->isHidden(); });
        };
        show(ids[1]);
        if (actions_.available("rig.skin_configure") || !skin_rows_->isHidden() || !lists_hidden()) return fail(__LINE__);
        // The former dialog command opens the panel and focuses the first field, without a dialog.
        show(variant);
        auto* dock = window_.findChild<QDockWidget*>("inspector");
        dock->hide();
        if (!actions_.invoke("rig.skin_configure") || dock->isHidden() || QApplication::activeModalWidget())
            return fail(__LINE__);
        QCoreApplication::processEvents();
        if (!actions_.invoke("rig.skin_configure") || QApplication::focusWidget() != row_editor("skin.fallback") ||
            !property_selector_->isHidden() || lists_hidden() || !skin_entry_->isHidden() ||
            !skin_images_->up().isHidden() || !skin_images_->down().isHidden()) return fail(__LINE__);
        // Every edit is one undo step that gives exactly the expected skin.
        const auto edits = [&](auto apply, const SkinDefinition& expected) {
            const auto before = project.object(variant);
            const auto revision = project.revision();
            const auto depth = project.history_usage().undo_entries;
            if (!apply() || project.revision() != revision + 1 || project.history_usage().undo_entries != depth + 1 ||
                skin_of(variant) != expected || !skin_rows_->problem().isEmpty()) return false;
            const auto after = project.object(variant);
            const bool same = actions_.invoke("history.undo") && project.object(variant) == before &&
                actions_.invoke("history.redo") && project.object(variant) == after;
            refresh();
            return same;
        };
        const auto pick = [&](int row) { skin_images_->list().setCurrentRow(row); return true; };
        SkinDefinition expected;
        // The slot's key comes first. A used or missing key falls back to the image name.
        expected.entries = {{body, "art", blue}};
        if (!edits([&] { return add_to_list(*skin_images_, "Blue"); }, expected)) return fail(__LINE__);
        expected.entries.push_back({body, "Red", red});
        if (!edits([&] { return add_to_list(*skin_images_, "Red"); }, expected)) return fail(__LINE__);
        if (skin_images_->list().currentRow() != 1 || skin_key_->text() != "Red" ||
            !skin_image_->currentText().startsWith("Red [")) return fail(__LINE__);
        expected.entries.push_back({body, "Red 2", red});
        if (!edits([&] { return add_to_list(*skin_images_, "Red"); }, expected)) return fail(__LINE__);
        expected.entries.push_back({hat, "Cap", cap});
        if (!edits([&] { return add_to_list(*skin_images_, "Cap"); }, expected)) return fail(__LINE__);
        // Points cannot be shown by a skin.
        if (add_to_list(*skin_images_, "Marker") || skin_image_->count() != 1) return fail(__LINE__);
        // Choosing an entry shows its values without an edit.
        const auto idle = project.revision();
        if (!pick(0) || skin_key_->text() != "art" || skin_image_->count() != 2 ||
            !skin_image_->currentText().startsWith("Blue [") || project.revision() != idle) return fail(__LINE__);
        QMetaObject::invokeMethod(skin_key_, "editingFinished", Qt::DirectConnection);
        if (project.revision() != idle) return fail(__LINE__);
        // The wheel scrolls the panel and leaves an unfocused choice alone.
        QWheelEvent wheel({5, 5}, skin_image_->mapToGlobal(QPointF{5, 5}), {}, {0, -120}, {}, {}, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(skin_image_, &wheel);
        if (project.revision() != idle || !skin_image_->currentText().startsWith("Blue [")) return fail(__LINE__);
        // An empty or used key keeps the project, explains why and shows the former key.
        for (const auto* key : {"", "Red"})
            if (!enter_skin_key(key) || project.revision() != idle || skin_rows_->problem().isEmpty() ||
                skin_key_->text() != "art") return fail(__LINE__);
        // The same key may serve another slot.
        pick(3);
        expected.entries[3].key = "art";
        if (!edits([&] { return enter_skin_key("art"); }, expected) || skin_images_->list().currentRow() != 3)
            return fail(__LINE__);
        pick(1);
        expected.entries[1].region = blue;
        if (!edits([&] { return choose_skin_image("Blue"); }, expected)) return fail(__LINE__);
        pick(2);
        expected.entries.erase(expected.entries.begin() + 2);
        if (!edits([&] { skin_images_->remove().click(); return true; }, expected)) return fail(__LINE__);
        // A bone or constraint is offered once, and only from the same rig.
        expected.bones = {bone};
        if (!edits([&] { return add_to_list(*skin_bones_, "Cape & hood"); }, expected)) return fail(__LINE__);
        if (add_to_list(*skin_bones_, "Cape & hood") || add_to_list(*skin_bones_, "Other root")) return fail(__LINE__);
        expected.constraints = {aim};
        if (!edits([&] { return add_to_list(*skin_constraints_, "Aim"); }, expected) ||
            skin_constraints_->add().isEnabled()) return fail(__LINE__);
        const auto evidence = qEnvironmentVariable("DYNAMO_INSPECTOR_EVIDENCE");
        dock->setMinimumWidth(320);
        window_.resize(1080, 1000);
        pick(0);
        for (int i = 0; i < 4; ++i) QCoreApplication::processEvents();
        for (const auto* area : dock->findChildren<QScrollArea*>())
            if (area->horizontalScrollBar()->maximum() > 0) return fail(__LINE__);
        if (!evidence.isEmpty() && !dock->grab().save(evidence)) return fail(__LINE__);
        // Tab visits the sections, lists and entry fields in their visual order.
        const auto toggle = [](const inspector::OrderedList* list) {
            return list->findChild<QToolButton*>({}, Qt::FindDirectChildrenOnly);
        };
        auto order = skin_rows_->focus_order();
        for (QWidget* next : std::initializer_list<QWidget*>{toggle(skin_images_), &skin_images_->list(),
                 &skin_images_->add(), &skin_images_->remove(), skin_key_, skin_image_, toggle(skin_bones_),
                 &skin_bones_->list(), &skin_bones_->add(), &skin_bones_->remove(), toggle(skin_constraints_),
                 &skin_constraints_->list()}) order.push_back(next);
        order.front()->setFocus(Qt::TabFocusReason);
        for (std::size_t i = 0; i < order.size(); ++i) {
            if (QApplication::focusWidget() != order[i]) {
                qWarning() << "Skin focus order" << i << order[i];
                return fail(__LINE__);
            }
            QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, {});
            QCoreApplication::sendEvent(order[i], &tab);
        }
        expected.bones.clear();
        if (!edits([&] { skin_bones_->remove().click(); return true; }, expected)) return fail(__LINE__);
        expected.constraints.clear();
        if (!edits([&] { skin_constraints_->remove().click(); return true; }, expected)) return fail(__LINE__);
        // A new fallback replaces the former one of its rig in the same step. Other rigs keep theirs.
        const auto check = [&] { qobject_cast<QCheckBox*>(row_editor("skin.fallback"))->click(); return true; };
        const auto former = project.object(fallback);
        expected.fallback = true;
        if (!edits(check, expected) || skin_of(fallback).fallback || !skin_of(foreign).fallback ||
            !project.undo() || project.object(fallback) != former) return fail(__LINE__);
        refresh();
        // An edit prepared for an older revision is dropped.
        const auto kept = project.object(variant);
        if (!project.execute(RenameObject{red, "Renamed"})) return fail(__LINE__);
        const auto current = project.revision();
        skin_images_->remove().click();
        static_cast<void>(enter_skin_key("late"));
        if (project.revision() != current || project.object(variant) != kept) return fail(__LINE__);
        refresh();
        // Several skins, a previewed character and Animate do not offer the lists.
        viewport_.select_objects({fallback, variant});
        refresh();
        if (!lists_hidden() || actions_.available("rig.skin_configure")) return fail(__LINE__);
        show(variant);
        if (lists_hidden()) return fail(__LINE__);
        viewport_.preview_character(character);
        refresh();
        if (!lists_hidden() || actions_.available("rig.skin_configure")) return fail(__LINE__);
        viewport_.preview_character({});
        show(variant);
        if (lists_hidden() || !actions_.invoke("animation.mode")) return fail(__LINE__);
        refresh();
        if (!lists_hidden() || !skin_rows_->isHidden() || !actions_.invoke("animation.mode")) return fail(__LINE__);
        qInfo("Skin fields verified for images, keys, members, fallback, history, focus order and rejection");
        return true;
    }
    bool exercise_constraint_inspector() {
        const auto fail = [this](int line) {
            qWarning() << "Constraint inspector failed" << line << constraint_rows_->problem() << QApplication::focusWidget();
            return false;
        };
        viewport_.new_project();
        auto& project = viewport_.document();
        const auto ref = [](std::uint64_t i) { return rig_transaction_ref(i); };
        PathAttachmentDefinition curve;
        curve.knots = {{{1, 1}, {{0, 0}}, {{0, 0}}, {{0, 33}}}, {{1, 2}, {{0, 100}}, {{0, 67}}, {{0, 100}}}};
        const auto fixture = project.execute(std::vector<ProjectCommand>{
            CreateObject{"Constraint rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Upper", ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Lower", ref(1), {{}, {40, 0}}, {}, BoneDefinition{25}},
            CreateObject{"Thigh", ref(0), {{}, {0, 60}}, {}, BoneDefinition{30}},
            CreateObject{"Shin", ref(3), {{}, {30, 0}}, {}, BoneDefinition{30}},
            CreateObject{"Heel", ref(3), {{}, {20, 0}}, {}, BoneDefinition{10}},
            CreateObject{"Goal", ref(0), {{}, {50, 20}}, {}, BoneDefinition{5}},
            CreateObject{"Path slot", ref(6), {}, {}, SlotDefinition{0, "path"}},
            CreateObject{"Rail", ref(7), {}, {}, curve},
            CreateObject{"Second rail", ref(7), {}, {}, curve},
            CreateObject{"Reach", ref(0), {}, {},
                ConstraintDefinition{.kind = ConstraintKind::two_bone, .bone = ref(1), .child = ref(2), .position = {50, 20}}},
            CreateObject{"Look", ref(0), {}, {},
                ConstraintDefinition{.kind = ConstraintKind::aim, .bone = ref(5), .target = ref(6), .order = 1}},
            CreateObject{"Copy", ref(0), {}, {},
                ConstraintDefinition{.kind = ConstraintKind::transform, .bone = ref(4), .target = ref(6), .order = 2}},
            CreateObject{"Follow", ref(0), {}, {},
                ConstraintDefinition{.kind = ConstraintKind::path, .bone = ref(3), .target = ref(8), .order = 3, .path_bones = {ref(3)}}},
            CreateObject{"Swing", ref(0), {}, {},
                ConstraintDefinition{.kind = ConstraintKind::physics, .bone = ref(2), .order = 4}},
            CreateObject{"Linked", {}, {}, {}, CharacterDefinition{ref(0), {}, {}}},
            CreateObject{"Clip", {}, {}, {}, AnimationDefinition{.rig = ref(0), .duration = 48000}}});
        if (!fixture) {
            qWarning() << QString::fromStdString(fixture.error().detail);
            return fail(__LINE__);
        }
        const auto ids = fixture->created_objects;
        const auto upper = ids[1], lower = ids[2], thigh = ids[3], shin = ids[4], heel = ids[5], goal = ids[6];
        const auto reach = ids[10], look = ids[11], copy = ids[12], follow = ids[13], swing = ids[14];
        window_.show();
        window_.activateWindow();
        for (int i = 0; i < 40 && QApplication::activeWindow() != &window_; ++i) {
            QEventLoop wait;
            QTimer::singleShot(25, &wait, &QEventLoop::quit);
            wait.exec();
        }
        viewport_.set_pose_mode(false);
        const auto rig = [&](ObjectId id) { return std::get<ConstraintDefinition>(project.object(id)->rig); };
        const auto show = [&](ObjectId id) {
            viewport_.select_object(id);
            refresh();
        };
        show(upper);
        if (actions_.available("rig.constraint_configure") || !constraint_rows_->isHidden() ||
            !constraint_details_->isHidden() || !path_chain_->isHidden()) return fail(__LINE__);
        // The former dialog command opens the panel and focuses the first field, without a dialog.
        show(reach);
        auto* dock = window_.findChild<QDockWidget*>("inspector");
        dock->hide();
        if (!actions_.invoke("rig.constraint_configure") || dock->isHidden() || QApplication::activeModalWidget() ||
            constraint_rows_->isHidden() || !property_selector_->isHidden() || !numeric_[3]->isHidden())
            return fail(__LINE__);
        QCoreApplication::processEvents();
        if (!actions_.invoke("rig.constraint_configure") || QApplication::focusWidget() != row_editor("constraint.enabled"))
            return fail(__LINE__);
        // Each kind shows only the fields that it uses.
        const QStringList common{"enabled", "mix", "order"};
        const std::pair<ObjectId, QStringList> kinds[]{
            {reach, {"bone", "child", "target", "x", "y", "bend", "stretch", "compress", "softness"}},
            {look, {"bone", "target"}},
            {copy, {"bone", "target", "local", "translation", "rotation", "scale", "shear", "offset_x", "offset_y",
                    "offset_xx", "offset_xy", "offset_yx", "offset_yy"}},
            {follow, {"target", "path_position", "path_position_percent", "path_spacing", "path_spacing_percent",
                      "path_rotation_mix", "path_tangent"}},
            {swing, {"bone", "physics_inertia", "physics_damping", "physics_strength", "physics_force_x", "physics_force_y"}}};
        for (const auto& [id, fields] : kinds) {
            show(id);
            for (const auto& field : inspector::properties()) {
                if (!field.id.startsWith("constraint.")) continue;
                const auto name = field.id.sliced(11);
                if ((row_editor(field.id) != nullptr) != (common.contains(name) || fields.contains(name))) {
                    qWarning() << "Constraint field" << QString::fromStdString(project.object(id)->name) << name;
                    return fail(__LINE__);
                }
            }
            if (path_chain_->isHidden() != (id != follow) || constraint_details_->isHidden()) return fail(__LINE__);
        }
        // Every edit changes only its own value, in one undo step, and undo restores the object exactly.
        const auto edits = [&](ObjectId id, auto apply, auto change) {
            show(id);
            const auto before = project.object(id);
            auto expected = rig(id);
            change(expected);
            const auto revision = project.revision();
            const auto depth = project.history_usage().undo_entries;
            if (!apply() || project.revision() != revision + 1 || project.history_usage().undo_entries != depth + 1 ||
                rig(id) != expected) return false;
            const auto after = project.object(id);
            const bool restored = actions_.invoke("history.undo") && project.object(id) == before &&
                actions_.invoke("history.redo") && project.object(id) == after &&
                actions_.invoke("history.undo") && project.object(id) == before;
            refresh();
            return restored;
        };
        const auto number = [&](ObjectId id, const char* field, double value, auto change) {
            return edits(id, [&] { return enter_row_number(QString::fromLatin1(field), value); }, change);
        };
        const auto check = [&](ObjectId id, const char* field, auto change) {
            return edits(id, [&] {
                auto* box = qobject_cast<QCheckBox*>(row_editor(QString::fromLatin1(field)));
                if (box) box->click();
                return box != nullptr;
            }, change);
        };
        const auto choose = [&](ObjectId id, const char* field, const char* text, auto change) {
            return edits(id, [&] { return choose_row(QString::fromLatin1(field), QString::fromLatin1(text)); }, change);
        };
        using C = ConstraintDefinition;
        if (!check(reach, "constraint.enabled", [](C& c) { c.enabled = false; }) ||
            !number(reach, "constraint.mix", 0.25, [](C& c) { c.mix = 0.25; }) ||
            !number(reach, "constraint.order", -3, [](C& c) { c.order = -3; }) ||
            !number(reach, "constraint.x", 61.5, [](C& c) { c.position.x = 61.5; }) ||
            !number(reach, "constraint.y", -8, [](C& c) { c.position.y = -8; }) ||
            !choose(reach, "constraint.target", "Goal", [&](C& c) { c.target = goal; }) ||
            !choose(reach, "constraint.bend", rig(reach).bend > 0 ? "Negative" : "Positive", [](C& c) { c.bend = -c.bend; }) ||
            !check(reach, "constraint.stretch", [](C& c) { c.stretch = !c.stretch; }) ||
            !check(reach, "constraint.compress", [](C& c) { c.compress = !c.compress; }) ||
            !number(reach, "constraint.softness", 12.5, [](C& c) { c.softness = 12.5; })) return fail(__LINE__);
        // Another bone brings its own first child, so the chain stays valid. Bones without a child are not offered.
        if (!choose(reach, "constraint.bone", "Thigh", [&](C& c) { c.bone = thigh; c.child = shin; }) ||
            choose_row("constraint.bone", "Goal") || choose_row("constraint.child", "Shin")) return fail(__LINE__);
        if (!choose_row("constraint.bone", "Thigh") ||
            !choose(reach, "constraint.child", "Heel", [&](C& c) { c.child = heel; }) || !project.undo())
            return fail(__LINE__);
        // Clearing the target returns to the point.
        if (!choose(look, "constraint.target", "World point", [](C& c) { c.target = {}; })) return fail(__LINE__);
        show(copy);
        if (choose_row("constraint.target", "World point")) return fail(__LINE__);
        const auto precise = 0.7071067812;
        if (!choose(copy, "constraint.target", "Upper", [&](C& c) { c.target = upper; }) ||
            !choose(copy, "constraint.bone", "Heel", [&](C& c) { c.bone = heel; }) ||
            !check(copy, "constraint.local", [](C& c) { c.local = !c.local; }) ||
            !number(copy, "constraint.translation", 0.1, [](C& c) { c.influences[0] = 0.1; }) ||
            !number(copy, "constraint.rotation", 0.2, [](C& c) { c.influences[1] = 0.2; }) ||
            !number(copy, "constraint.scale", 0.3, [](C& c) { c.influences[2] = 0.3; }) ||
            !number(copy, "constraint.shear", 0.4, [](C& c) { c.influences[3] = 0.4; }) ||
            !number(copy, "constraint.offset_x", 3, [](C& c) { c.offset.translation.x = 3; }) ||
            !number(copy, "constraint.offset_y", 4, [](C& c) { c.offset.translation.y = 4; }) ||
            !number(copy, "constraint.offset_xx", precise, [&](C& c) { c.offset.linear.m00 = precise; }) ||
            !number(copy, "constraint.offset_xy", 0.5, [](C& c) { c.offset.linear.m01 = 0.5; }) ||
            !number(copy, "constraint.offset_yx", 0.6, [](C& c) { c.offset.linear.m10 = 0.6; }) ||
            !number(copy, "constraint.offset_yy", 0.7, [](C& c) { c.offset.linear.m11 = 0.7; })) return fail(__LINE__);
        if (!choose(follow, "constraint.target", "Second rail", [&](C& c) { c.target = ids[9]; }) ||
            !number(follow, "constraint.path_position", 25, [](C& c) { c.path_position = 25; }) ||
            !check(follow, "constraint.path_position_percent", [](C& c) { c.path_position_percent = !c.path_position_percent; }) ||
            !number(follow, "constraint.path_spacing", 15, [](C& c) { c.path_spacing = 15; }) ||
            !check(follow, "constraint.path_spacing_percent", [](C& c) { c.path_spacing_percent = !c.path_spacing_percent; }) ||
            !number(follow, "constraint.path_rotation_mix", 0.5, [](C& c) { c.path_rotation_mix = 0.5; }) ||
            !check(follow, "constraint.path_tangent", [](C& c) { c.path_tangent = !c.path_tangent; })) return fail(__LINE__);
        if (!number(swing, "constraint.physics_inertia", 2, [](C& c) { c.physics_inertia = 2; }) ||
            !number(swing, "constraint.physics_damping", 3, [](C& c) { c.physics_damping = 3; }) ||
            !number(swing, "constraint.physics_strength", 4, [](C& c) { c.physics_strength = 4; }) ||
            !number(swing, "constraint.physics_force_x", 5, [](C& c) { c.physics_force.x = 5; }) ||
            !number(swing, "constraint.physics_force_y", 6, [](C& c) { c.physics_force.y = 6; })) return fail(__LINE__);
        // The slider and the number edit one value.
        if (!edits(copy, [&] {
                constraint_rows_->slider("constraint.rotation")->setValue(400);
                return true;
            }, [](C& c) { c.influences[1] = 0.4; })) return fail(__LINE__);
        // The path bones keep their order, stay unique and never run empty.
        const auto add_bone = [&](const char* name) {
            auto* menu = path_chain_->add().menu();
            QMetaObject::invokeMethod(menu, "aboutToShow", Qt::DirectConnection);
            for (auto* action : menu->actions())
                if (action->text().startsWith(QString::fromLatin1(name) + " [")) {
                    action->trigger();
                    return true;
                }
            return false;
        };
        const auto chain = [](std::vector<ObjectId> bones) {
            return [bones = std::move(bones)](C& c) { c.bone = bones.front(); c.path_bones = bones; };
        };
        show(follow);
        if (path_chain_->remove().isEnabled() || path_chain_->up().isEnabled() || path_chain_->down().isEnabled() ||
            add_bone("Thigh") || !edits(follow, [&] { return add_bone("Lower"); }, chain({thigh, lower})) ||
            !add_bone("Lower") || !add_bone("Upper") || rig(follow).path_bones != std::vector{thigh, lower, upper} ||
            path_chain_->list().currentRow() != 2 || path_chain_->down().isEnabled()) return fail(__LINE__);
        if (!edits(follow, [&] { path_chain_->list().setCurrentRow(1); path_chain_->up().click(); return true; },
                   chain({lower, thigh, upper})) ||
            !edits(follow, [&] { path_chain_->list().setCurrentRow(0); path_chain_->down().click(); return true; },
                   chain({lower, thigh, upper})) ||
            !edits(follow, [&] { path_chain_->list().setCurrentRow(0); path_chain_->remove().click(); return true; },
                   chain({lower, upper}))) return fail(__LINE__);
        const auto evidence = qEnvironmentVariable("DYNAMO_INSPECTOR_EVIDENCE");
        const auto capture = [&](ObjectId id, const char* name) {
            dock->setMinimumWidth(320);
            window_.resize(1080, 900);
            show(id);
            QCoreApplication::processEvents();
            // Every kind fits a narrow panel.
            for (const auto* area : dock->findChildren<QScrollArea*>())
                if (area->horizontalScrollBar()->maximum() > 0) return false;
            return evidence.isEmpty() || dock->grab().save(QString(evidence).replace(".bmp", QStringLiteral("-%1.bmp").arg(QString::fromLatin1(name))));
        };
        if (!capture(reach, "ik") || !capture(copy, "transform") || !capture(follow, "path") ||
            !capture(swing, "physics") || !capture(goal, "target")) return fail(__LINE__);
        // Tab visits the fields in their visual order.
        show(copy);
        const auto sequence = constraint_rows_->focus_order();
        sequence.front()->setFocus(Qt::TabFocusReason);
        for (std::size_t i = 0; i < sequence.size(); ++i) {
            if (QApplication::focusWidget() != sequence[i]) {
                qWarning() << "Constraint focus order" << i << sequence[i];
                return fail(__LINE__);
            }
            QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, {});
            QCoreApplication::sendEvent(sequence[i], &tab);
        }
        // A rejected target keeps the project and shows the reason and the former choice.
        show(reach);
        const auto valid = project.object(reach);
        const auto idle = project.revision();
        if (!choose_row("constraint.target", "Lower") || project.revision() != idle || project.object(reach) != valid ||
            constraint_rows_->problem().isEmpty() ||
            !qobject_cast<QComboBox*>(row_editor("constraint.target"))->currentText().startsWith("World point"))
            return fail(__LINE__);
        show(look);
        if (!constraint_rows_->problem().isEmpty()) return fail(__LINE__);
        // Constraints of different kinds share their common fields. References change only within one kind.
        viewport_.select_objects({look, copy});
        refresh();
        if (!row_editor("constraint.mix") || row_editor("constraint.local") || !constraint_details_->isHidden() ||
            row_editor("constraint.target")->isEnabled() || !enter_row_number("constraint.mix", 0.5) ||
            rig(look).mix != 0.5 || rig(copy).mix != 0.5 || !project.undo() || rig(look).mix != 1 || rig(copy).mix != 1)
            return fail(__LINE__);
        // An edit prepared for an older revision is dropped.
        show(follow);
        auto* stale = dynamic_cast<PropertySpinBox*>(row_editor("constraint.path_position"));
        const auto old_chain = rig(follow).path_bones;
        if (!project.execute(RenameObject{goal, "Goal bone"})) return fail(__LINE__);
        const auto current = project.revision();
        stale->setValue(77);
        QMetaObject::invokeMethod(stale, "editingFinished", Qt::DirectConnection);
        path_chain_->remove().click();
        refresh();
        if (project.revision() != current || rig(follow).path_bones != old_chain) return fail(__LINE__);
        // The target bone lists the constraints that aim at it, apart from those that move it.
        const auto labels = [&](bool targets) {
            QStringList result;
            for (const auto& entry : bone_constraint_entries_)
                if (entry.targets == targets) result.append(entry.label);
            return result;
        };
        show(goal);
        if (!labels(false).isEmpty() || bone_constraints_empty_->isHidden() || bone_targets_label_->isHidden() ||
            labels(true) != QStringList{"Look · Aim / One-Bone IK", "Copy · Transform"}) return fail(__LINE__);
        auto order = bone_rows_->focus_order();
        order.push_back(bone_constraints_toggle_);
        order.push_back(add_constraint_);
        order.insert(order.end(), bone_constraint_links_.begin(), bone_constraint_links_.end());
        order.front()->setFocus(Qt::TabFocusReason);
        for (auto* widget : order) {
            if (QApplication::focusWidget() != widget) return fail(__LINE__);
            QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, {});
            QCoreApplication::sendEvent(widget, &tab);
        }
        bone_constraint_links_.back()->click();
        if (viewport_.selected_object() != copy ||
            QApplication::focusWidget() != constraint_rows_->toggle("Constraint")) return fail(__LINE__);
        show(shin);
        if (labels(false) != QStringList{"Copy · Transform"} || !labels(true).isEmpty() || !bone_targets_label_->isHidden())
            return fail(__LINE__);
        // In a character pose only mix and bend belong to the character. The master stays unchanged.
        const auto master = project.object(reach);
        viewport_.preview_character(ids[15]);
        viewport_.set_pose_mode(true);
        show(reach);
        const auto overridden = [&] { return std::get<CharacterDefinition>(project.object(ids[15])->rig).constraints; };
        if (!viewport_.authoring_pose() || actions_.available("rig.constraint_configure") ||
            row_editor("constraint.enabled") || row_editor("constraint.target") || row_editor("constraint.softness") ||
            !row_editor("constraint.bend") || !enter_row_number("constraint.mix", 0.3) ||
            overridden().at(reach).mix != 0.3 || project.object(reach) != master) return fail(__LINE__);
        refresh();
        if (!constraint_rows_->reset_button("constraint.mix")) return fail(__LINE__);
        constraint_rows_->reset_button("constraint.mix")->click();
        if (overridden().contains(reach) || project.object(reach) != master) return fail(__LINE__);
        show(follow);
        if (!path_chain_->isHidden()) return fail(__LINE__);
        viewport_.set_pose_mode(false);
        viewport_.preview_character({});
        // Animate shows the fields that can have keys.
        show(copy);
        if (!actions_.invoke("animation.mode") || !property_animation_ ||
            !property_animation_->exercise_ffd_reopened_clip(ids[16], 0)) return fail(__LINE__);
        show(copy);
        const auto unkeyed = project.object(copy);
        if (row_editor("constraint.enabled") || row_editor("constraint.target") || row_editor("constraint.offset_x") ||
            !row_editor("constraint.shear") || !enter_row_number("constraint.rotation", 0.6) ||
            !actions_.invoke("animation.key_edited") || !keyed_here_(copy, AnimationChannel::constraint_rotation) ||
            project.object(copy) != unkeyed) return fail(__LINE__);
        refresh();
        if (!constraint_rows_->label("constraint.rotation")->text().contains("◆")) return fail(__LINE__);
        show(follow);
        if (!path_chain_->isHidden() || !row_editor("constraint.path_position") || !actions_.invoke("animation.mode"))
            return fail(__LINE__);
        qInfo("Constraint fields verified for all kinds, history, path bones, focus order, rejection, links, overrides and keys");
        return true;
    }
    bool exercise_slot_inspector() {
        const auto fail = [this](int line) {
            qWarning() << "Slot inspector failed" << line << slot_rows_->problem();
            return false;
        };
        QTemporaryDir directory;
        if (!directory.isValid()) return fail(__LINE__);
        viewport_.new_project();
        QFile texture(directory.filePath("art.png"));
        const auto png = render::encode_png({1, 1, {255, 0, 0, 255}});
        if (png.empty() || !texture.open(QIODevice::WriteOnly) ||
            texture.write(reinterpret_cast<const char*>(png.data()), static_cast<qint64>(png.size())) !=
                static_cast<qint64>(png.size())) return fail(__LINE__);
        texture.close();
        auto& project = viewport_.document();
        const auto image_asset = project.execute(RegisterAsset{"art.png", {}});
        if (!image_asset) return fail(__LINE__);
        const auto asset = image_asset->created_assets.front();
        const auto ref = [](std::uint64_t i) { return rig_transaction_ref(i); };
        const auto fixture = project.execute(std::vector<ProjectCommand>{
            CreateObject{"Slot rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Root", ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Other", ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Slot A", ref(1), {}, {}, SlotDefinition{0, "art"}},
            CreateObject{"Slot B", ref(1), {}, {}, SlotDefinition{1, "gone"}},
            CreateObject{"Artwork", ref(3), {}, asset, RegionDefinition{}},
            CreateObject{"Artwork B", ref(4), {}, asset, RegionDefinition{}},
            CreateObject{"Default", ref(0), {}, {}, SkinDefinition{true, {{ref(3), "art", ref(5)}, {ref(4), "art", ref(6)}}}},
            CreateObject{"Clip", {}, {}, {}, AnimationDefinition{.rig = ref(0), .duration = 48000}}});
        if (!fixture) {
            qWarning() << QString::fromStdString(fixture.error().detail);
            return fail(__LINE__);
        }
        if (!viewport_.save_project(directory.filePath("Slots.dynamo"))) return fail(__LINE__);
        const auto ids = fixture->created_objects;
        const auto a = ids[3], b = ids[4];
        window_.show();
        window_.activateWindow();
        const auto slot_of = [&](ObjectId id) { return std::get<SlotDefinition>(project.object(id)->rig); };
        // Every edit changes only its own value, in one undo step, and undo restores the object exactly.
        const auto edits = [&](auto apply, auto matches) {
            const auto before = project.object(a);
            const auto revision = project.revision();
            const auto depth = project.history_usage().undo_entries;
            if (!apply() || project.revision() != revision + 1 ||
                project.history_usage().undo_entries != depth + 1 || !matches(*project.object(a))) return false;
            const auto after = project.object(a);
            if (!actions_.invoke("history.undo") || project.object(a) != before ||
                !actions_.invoke("history.redo") || project.object(a) != after ||
                !actions_.invoke("history.undo")) return false;
            refresh();
            return true;
        };
        viewport_.set_pose_mode(false);
        viewport_.select_object(ids[1]);
        refresh();
        if (actions_.available("rig.slot_configure") || actions_.available("rig.slot_attachment") ||
            !slot_rows_->isHidden() || slot_rows_->editor("slot.blend")) return fail(__LINE__);
        viewport_.select_object(a);
        auto* dock = window_.findChild<QDockWidget*>("inspector");
        dock->hide();
        if (!actions_.invoke("rig.slot_configure") || dock->isHidden() || QApplication::activeModalWidget() ||
            slot_rows_->isHidden() || !property_selector_->isHidden() || !numeric_[4]->isHidden())
            return fail(__LINE__);
        QCoreApplication::processEvents();
        for (int i = 0; i < 40 && QApplication::activeWindow() != &window_; ++i) {
            QEventLoop wait;
            QTimer::singleShot(25, &wait, &QEventLoop::quit);
            wait.exec();
        }
        if (!actions_.invoke("rig.slot_configure") ||
            QApplication::focusWidget() != slot_rows_->editor("slot.parent")) return fail(__LINE__);
        if (!actions_.invoke("rig.slot_attachment") ||
            QApplication::focusWidget() != slot_rows_->editor("slot.key")) return fail(__LINE__);
        const auto with = [&](auto change) {
            return [&, change](const ObjectRecord& record) {
                auto expected = SlotDefinition{0, "art"};
                change(expected);
                return std::get<SlotDefinition>(record.rig) == expected && record.parent == ids[1];
            };
        };
        if (!edits([&] { return choose_row("slot.parent", "Other"); }, [&](const ObjectRecord& record) {
                return record.parent == ids[2] && std::get<SlotDefinition>(record.rig) == SlotDefinition{0, "art"};
            })) return fail(__LINE__);
        if (!edits([&] { return choose_row("slot.key", "Hidden"); },
                   with([](SlotDefinition& slot) { slot.key.clear(); }))) return fail(__LINE__);
        if (!edits([&] { return choose_row("slot.blend", "Screen"); },
                   with([](SlotDefinition& slot) { slot.blend = RigBlend::screen; }))) return fail(__LINE__);
        if (!edits([&] {
                auto* visible = slot_rows_->editor("slot.visible");
                visible->setFocus(Qt::TabFocusReason);
                for (const auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
                    QKeyEvent space(type, Qt::Key_Space, {}, " ");
                    QCoreApplication::sendEvent(visible, &space);
                }
                return true;
            }, with([](SlotDefinition& slot) { slot.visible = false; }))) return fail(__LINE__);
        if (!edits([&] { return enter_row_number("slot.order", 7); },
                   with([](SlotDefinition& slot) { slot.order = 7; }))) return fail(__LINE__);
        const std::array colors{
            std::pair{"slot.red", 0}, std::pair{"slot.green", 1}, std::pair{"slot.blue", 2}, std::pair{"slot.alpha", 3},
            std::pair{"slot.secondary_red", 4}, std::pair{"slot.secondary_green", 5}, std::pair{"slot.secondary_blue", 6}};
        for (const auto& [field, index] : colors)
            if (!edits([&] { return enter_row_number(field, 0.123456); }, with([channel = index](SlotDefinition& slot) {
                    if (channel < 4) slot.tint[static_cast<std::size_t>(channel)] = 0.123456;
                    else slot.secondary_tint[static_cast<std::size_t>(channel - 4)] = 0.123456;
                }))) return fail(__LINE__);
        // Typing through the application reaches the field and Return applies it.
        if (!edits([&] {
                auto* order = slot_rows_->editor("slot.order");
                order->setFocus(Qt::TabFocusReason);
                dynamic_cast<PropertySpinBox*>(order)->selectAll();
                for (const auto& [key, text] : {std::pair{Qt::Key_Minus, "-"}, std::pair{Qt::Key_3, "3"}, std::pair{Qt::Key_Return, "\r"}}) {
                    QKeyEvent press(QEvent::KeyPress, key, {}, text);
                    QCoreApplication::sendEvent(order, &press);
                }
                return true;
            }, with([](SlotDefinition& slot) { slot.order = -3; }))) return fail(__LINE__);
        // An unchanged field adds no history.
        const auto idle = project.revision();
        if (!enter_row_number("slot.order", 0) || !choose_row("slot.blend", "Normal") ||
            project.revision() != idle) return fail(__LINE__);
        // A rejected edit keeps the document, restores the value and shows the reason until the next edit.
        auto* red = dynamic_cast<PropertySpinBox*>(slot_rows_->editor("slot.red"));
        red->setMaximum(5);
        if (!enter_row_number("slot.red", 5) || project.revision() != idle || slot_rows_->problem().isEmpty() ||
            red->value() != 1) return fail(__LINE__);
        red->setMaximum(1);
        if (!enter_row_number("slot.red", 0.5) || !slot_rows_->problem().isEmpty() || !project.undo())
            return fail(__LINE__);
        refresh();
        // The wheel scrolls the panel unless the field has focus.
        slot_rows_->editor("slot.key")->setFocus(Qt::OtherFocusReason);
        const auto scroll_revision = project.revision();
        for (const auto* field : {"slot.blend", "slot.order", "slot.red"}) {
            auto* target = slot_rows_->editor(field);
            const QPointF at(target->rect().center());
            QWheelEvent wheel(at, target->mapToGlobal(at), {}, {0, -120}, Qt::NoButton, {}, Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(target, &wheel);
        }
        if (project.revision() != scroll_revision || slot_of(a) != SlotDefinition{0, "art"} || red->value() != 1 ||
            qobject_cast<QComboBox*>(slot_rows_->editor("slot.blend"))->currentIndex() != 0) return fail(__LINE__);
        // Reset appears only for a changed value.
        if (slot_rows_->reset_button("slot.blend") || !choose_row("slot.blend", "Multiply") ||
            !slot_rows_->reset_button("slot.blend")) return fail(__LINE__);
        slot_rows_->reset_button("slot.blend")->click();
        if (slot_of(a).blend != RigBlend::normal || slot_rows_->reset_button("slot.blend") ||
            project.revision() != scroll_revision + 2) return fail(__LINE__);
        // Dragging a label previews without history. Escape restores and release applies once.
        const auto drag = [&](bool apply) {
            auto* label = slot_rows_->label("slot.alpha");
            const auto pointer = [&](QEvent::Type type, int dx, Qt::MouseButton button, Qt::MouseButtons held) {
                const auto at = label->rect().center() + QPoint(dx, 0);
                QMouseEvent event(type, at, label->mapToGlobal(at), button, held, {});
                QCoreApplication::sendEvent(label, &event);
            };
            const auto revision = project.revision();
            pointer(QEvent::MouseButtonPress, 0, Qt::LeftButton, Qt::LeftButton);
            pointer(QEvent::MouseMove, -20, Qt::NoButton, Qt::LeftButton);
            const auto* alpha = dynamic_cast<PropertySpinBox*>(slot_rows_->editor("slot.alpha"));
            if (!property_scrub_ || std::abs(alpha->value() - 0.8) > 1e-9 || project.revision() != revision) return false;
            if (apply) pointer(QEvent::MouseButtonRelease, -20, Qt::LeftButton, {});
            else {
                QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, {});
                QCoreApplication::sendEvent(label, &escape);
            }
            return !property_scrub_ && project.revision() == revision + (apply ? 1 : 0) &&
                std::abs(alpha->value() - (apply ? 0.8 : 1.0)) < 1e-9;
        };
        if (!drag(false) || !drag(true) || !project.undo()) return fail(__LINE__);
        refresh();
        // Tab visits the fields in their visual order, and every field is named.
        if (slot_rows_->reset_button("slot.key") || !choose_row("slot.blend", "Multiply")) return fail(__LINE__);
        const auto sequence = slot_rows_->focus_order();
        if (sequence.size() != 16 || !std::ranges::contains(sequence, static_cast<QWidget*>(slot_rows_->reset_button("slot.blend"))))
            return fail(__LINE__);
        sequence.front()->setFocus(Qt::TabFocusReason);
        for (std::size_t i = 0; i < sequence.size(); ++i) {
            if (QApplication::focusWidget() != sequence[i] || sequence[i]->accessibleName().isEmpty()) {
                qWarning() << "Slot focus order" << i << sequence[i]->objectName() << QApplication::focusWidget();
                return fail(__LINE__);
            }
            QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, {});
            QCoreApplication::sendEvent(sequence[i], &tab);
        }
        if (!project.undo()) return fail(__LINE__);
        refresh();
        // A changed document drops an edit that was prepared for the previous revision.
        auto* stale = qobject_cast<QComboBox*>(slot_rows_->editor("slot.blend"));
        if (!project.execute(RenameObject{ids[2], "Renamed"})) return fail(__LINE__);
        const auto current = project.revision();
        stale->setCurrentIndex(3);
        QMetaObject::invokeMethod(stale, "activated", Qt::DirectConnection, Q_ARG(int, 3));
        refresh();
        if (project.revision() != current || slot_of(a).blend != RigBlend::normal || stale->currentIndex() != 0)
            return fail(__LINE__);
        // A key outside every skin stays visible and unchanged.
        viewport_.select_object(b);
        refresh();
        auto* image = qobject_cast<QComboBox*>(slot_rows_->editor("slot.key"));
        if (image->currentText() != "gone (not in any skin)" || image->findText("art") < 0) return fail(__LINE__);
        // Several slots show mixed values and change together in one step.
        viewport_.select_objects({a, b});
        refresh();
        const auto pair_revision = project.revision();
        if (!dynamic_cast<PropertySpinBox*>(slot_rows_->editor("slot.order"))->prefix().contains("Mixed") ||
            qobject_cast<QComboBox*>(slot_rows_->editor("slot.key"))->currentIndex() != -1 ||
            !choose_row("slot.blend", "Additive") || project.revision() != pair_revision + 1 ||
            slot_of(a).blend != RigBlend::additive || slot_of(b).blend != RigBlend::additive ||
            !project.undo()) return fail(__LINE__);
        // Other types keep their own fields.
        viewport_.select_objects({a, ids[1]});
        refresh();
        if (!slot_rows_->isHidden()) return fail(__LINE__);
        // Animate offers only keyable fields, stages them and keys them on request.
        const auto setup = project.object(a);
        viewport_.select_object(a);
        if (!actions_.invoke("animation.mode") || !property_animation_ ||
            !property_animation_->exercise_ffd_reopened_clip(ids[8], 0)) return fail(__LINE__);
        viewport_.select_object(a);
        refresh();
        if (slot_rows_->editor("slot.parent") || slot_rows_->editor("slot.blend") || slot_rows_->editor("slot.tint") ||
            slot_rows_->editor("slot.secondary_red") || actions_.available("rig.slot_configure") ||
            slot_rows_->reset_button("slot.key")) return fail(__LINE__);
        const auto staged = project.revision();
        if (!actions_.invoke("rig.slot_attachment") || !choose_row("slot.key", "Hidden") ||
            !enter_row_number("slot.red", 0.25) || project.revision() != staged ||
            !actions_.invoke("animation.key_edited") || project.revision() != staged + 1 || project.object(a) != setup)
            return fail(__LINE__);
        refresh();
        if (!keyed_here_(a, AnimationChannel::attachment) || !keyed_here_(a, AnimationChannel::tint_r) ||
            !slot_rows_->label("slot.red")->text().contains("◆") || slot_rows_->label("slot.green")->text().contains("◆"))
            return fail(__LINE__);
        // The bone shows the same key, and one click on an image stages another one.
        viewport_.select_object(ids[1]);
        refresh();
        if (slot_section_->count() != 2 || !slot_section_->image_marked(0) || slot_section_->image_marked(1) ||
            slot_section_->images(0)[0]->isChecked()) return fail(__LINE__);
        const auto unkeyed = project.revision();
        slot_section_->images(1)[0]->click();
        if (project.revision() != unkeyed || !slot_section_->images(1)[0]->isChecked() || slot_section_->image_marked(1) ||
            !actions_.invoke("animation.key_edited") || project.revision() != unkeyed + 1) return fail(__LINE__);
        refresh();
        if (!slot_section_->image_marked(1) || !actions_.invoke("history.undo")) return fail(__LINE__);
        refresh();
        if (slot_section_->image_marked(1)) return fail(__LINE__);
        viewport_.select_object(a);
        refresh();
        // Moving the playhead updates the shown value and key marker without an edit.
        const auto shown_red = [&] { return dynamic_cast<PropertySpinBox*>(slot_rows_->editor("slot.red"))->value(); };
        if (!property_animation_->exercise_ffd_reopened_clip(ids[8], 24000)) return fail(__LINE__);
        refresh();
        if (slot_rows_->label("slot.red")->text().contains("◆") || !enter_row_number("slot.red", 0.75) ||
            shown_red() != 0.75 || !actions_.invoke("animation.key_edited")) return fail(__LINE__);
        const auto two_keys = project.revision();
        if (!property_animation_->exercise_ffd_reopened_clip(ids[8], 0)) return fail(__LINE__);
        refresh();
        if (shown_red() != 0.25 || !slot_rows_->label("slot.red")->text().contains("◆") ||
            project.revision() != two_keys) return fail(__LINE__);
        if (!actions_.invoke("animation.mode")) return fail(__LINE__);
        const auto evidence = qEnvironmentVariable("DYNAMO_INSPECTOR_EVIDENCE");
        if (!evidence.isEmpty()) {
            viewport_.select_object(a);
            dock->setMinimumWidth(320);
            window_.resize(1080, 900);
            refresh();
            QCoreApplication::processEvents();
            if (!dock->grab().save(evidence)) return fail(__LINE__);
        }
        qInfo("Slot fields verified for values, history, focus order, reset, drag, mixed selection, stale edits and keying");
        return true;
    }
    bool exercise_slot_secondary_tint() {
        return exercise_slot_secondary_tint_attachment(false) && exercise_slot_secondary_tint_attachment(true);
    }

    bool exercise_slot_secondary_tint_attachment(bool mesh) {
        const auto fail = [mesh](int line) { qWarning() << "Native slot secondary tint failed" << line << "mesh" << mesh; return false; };
        QTemporaryDir directory;
        if (!directory.isValid()) return fail(__LINE__);
        viewport_.new_project();
        auto display = viewport_.display_preferences();
        display.overlays = false;
        display.grid = false;
        viewport_.set_display_preferences(display);
        const auto path = directory.filePath("Tint.dynamo");
        QFile texture(directory.filePath("tint.png"));
        const auto png = render::encode_png({1, 1, {0, 0, 0, 128}});
        if (png.empty() || !texture.open(QIODevice::WriteOnly) ||
            texture.write(reinterpret_cast<const char*>(png.data()), static_cast<qint64>(png.size())) !=
                static_cast<qint64>(png.size())) return fail(__LINE__);
        texture.close();
        auto& project = viewport_.document();
        const auto asset = project.execute(RegisterAsset{"tint.png", {}});
        if (!asset) return fail(__LINE__);
        const auto ref = rig_transaction_ref;
        std::vector<ProjectCommand> commands{
            CreateObject{"Tint rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Root", ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Tint slot", ref(1), {}, {}, SlotDefinition{0, "art"}}};
        if (mesh) {
            MeshDefinition geometry;
            geometry.vertices = {{{2, 1}, {-32, -32}, {0, 1}, {{ref(1), 1}}},
                                 {{2, 2}, {32, -32}, {1, 1}, {{ref(1), 1}}},
                                 {{2, 3}, {32, 32}, {1, 0}, {{ref(1), 1}}},
                                 {{2, 4}, {-32, 32}, {0, 0}, {{ref(1), 1}}}};
            geometry.triangles = {{{3, 1}, {{{2, 1}, {2, 2}, {2, 3}}}},
                                  {{3, 2}, {{{2, 1}, {2, 3}, {2, 4}}}}};
            geometry.bones = {{ref(1), {}}};
            commands.emplace_back(CreateObject{"Tint geometry", ref(0), {}, {}, geometry});
            commands.emplace_back(CreateObject{"Tint artwork", ref(2), {}, asset->created_assets.front(),
                                                MeshAttachmentDefinition{ref(3)}});
        } else {
            commands.emplace_back(CreateObject{"Tint artwork", ref(2), {}, asset->created_assets.front(), RegionDefinition{}});
        }
        const auto attachment = ref(commands.size() - 1);
        commands.emplace_back(CreateObject{"Default", ref(0), {}, {}, SkinDefinition{true, {{ref(2), "art", attachment}}}});
        const auto fixture = project.execute(commands);
        if (!fixture || !viewport_.save_project(path) || !actions_.invoke("viewport.frame_all"))
            return fail(__LINE__);
        const auto slot = fixture->created_objects[2];
        const auto capture = [&]() -> std::optional<std::array<int, 3>> {
            viewport_.select_objects({});
            const auto output = directory.filePath("frame.png");
            QEventLoop wait;
            const QPointer<QEventLoop> loop(&wait);
            const auto captured = std::make_shared<bool>(false);
            viewport_.capture(output, [captured, loop](bool ok) {
                *captured = ok;
                if (loop) loop->quit();
            });
            QTimer::singleShot(2000, &wait, &QEventLoop::quit);
            if (!*captured) wait.exec();
            QFile file(output);
            if (!*captured || !file.open(QIODevice::ReadOnly)) return {};
            const auto bytes = file.readAll();
            const auto image = render::decode_png({reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                                  static_cast<std::size_t>(bytes.size())});
            if (!image || !image->width || !image->height) return {};
            const auto center = (static_cast<std::size_t>(image->height / 2) * image->width +
                                 image->width / 2) * 4;
            return std::array<int, 3>{image->rgba[center], image->rgba[center + 1], image->rgba[center + 2]};
        };
        const auto neutral = capture();
        if (!neutral) return fail(__LINE__);
        const auto original = project.object(slot);
        const auto revision = project.revision();
        const auto depth = project.history_usage().undo_entries;
        viewport_.select_object(slot);
        if (!actions_.invoke("rig.slot_configure") || !enter_row_number("slot.secondary_red", 1) ||
            project.revision() != revision + 1 || project.history_usage().undo_entries != depth + 1)
            return fail(__LINE__);
        const auto authored = project.object(slot);
        auto expected = std::get<SlotDefinition>(original->rig);
        expected.secondary_tint[0] = 1;
        if (!authored || std::get<SlotDefinition>(authored->rig) != expected) return fail(__LINE__);
        const auto painted = capture();
        const auto base_red = (*neutral)[0] / 255.0;
        const auto linear_red = base_red <= 0.04045 ? base_red / 12.92 : std::pow((base_red + 0.055) / 1.055, 2.4);
        const auto summed = linear_red + 128.0 / 255;
        const auto expected_red = 255 * (1.055 * std::pow(summed, 1.0 / 2.4) - 0.055);
        if (!painted || std::abs((*painted)[0] - expected_red) > 3 ||
            (*painted)[1] != (*neutral)[1] || (*painted)[2] != (*neutral)[2]) {
            if (painted) qWarning() << "Secondary red, expected and actual" << expected_red << (*painted)[0];
            return fail(__LINE__);
        }
        if (!actions_.invoke("history.undo") || project.object(slot) != original || capture() != neutral ||
            !actions_.invoke("history.redo") || project.object(slot) != authored || capture() != painted ||
            !viewport_.save_project(path) || !viewport_.open_project(path) ||
            viewport_.document().object(slot) != authored || !actions_.invoke("viewport.frame_all") ||
            capture() != painted) return fail(__LINE__);
        qInfo() << "Native Setup secondary slot tint, alpha, exact history and reopen verified, mesh" << mesh;
        return true;
    }

    bool exercise_draw_order_group() {
        const auto fail = [](int line) { qWarning() << "Native draw order group failed" << line; return false; };
        if (!property_animation_) return fail(__LINE__);
        QTemporaryDir directory;
        if (!directory.isValid()) return fail(__LINE__);
        viewport_.new_project();
        auto& project = viewport_.document();
        QFile png(directory.filePath("order.png"));
        const auto pixels = render::encode_png({1, 1, {255, 0, 0, 255}});
        if (pixels.empty() || !png.open(QIODevice::WriteOnly) ||
            png.write(reinterpret_cast<const char*>(pixels.data()), static_cast<qint64>(pixels.size())) !=
                static_cast<qint64>(pixels.size())) return fail(__LINE__);
        png.close();
        const auto asset = project.execute(RegisterAsset{"order.png", {}});
        if (!asset) return fail(__LINE__);
        const auto image = asset->created_assets.front();
        const auto ref = rig_transaction_ref;
        const auto fixture = project.execute(std::array<ProjectCommand, 10>{
            CreateObject{"Order rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Root", ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"A", ref(1), {}, {}, SlotDefinition{0, "art"}},
            CreateObject{"B", ref(1), {}, {}, SlotDefinition{1, "art"}},
            CreateObject{"C", ref(1), {}, {}, SlotDefinition{2, "art"}},
            CreateObject{"A image", ref(2), {}, image, RegionDefinition{}},
            CreateObject{"B image", ref(3), {}, image, RegionDefinition{}},
            CreateObject{"C image", ref(4), {}, image, RegionDefinition{}},
            CreateObject{"Default", ref(0), {}, {}, SkinDefinition{true,
                {{ref(2), "art", ref(5)}, {ref(3), "art", ref(6)}, {ref(4), "art", ref(7)}}}},
            CreateObject{"Order clip", {}, {}, {}, AnimationDefinition{ref(0), 48000}}});
        const auto path = directory.filePath("Order.dynamo");
        if (!fixture || fixture->created_objects.size() != 10 || !viewport_.save_project(path))
            return fail(__LINE__);
        const auto ids = fixture->created_objects;
        const std::vector baseline{ids[5], ids[6], ids[7]}, grouped{ids[6], ids[5], ids[7]};
        const auto order = [&](const auto& expected) {
            viewport_.prepare_authoring_frame();
            const auto actual = viewport_.rendered_attachments();
            if (actual == expected) return true;
            qWarning() << "Unexpected rendered attachment order, size" << actual.size();
            return false;
        };
        const auto clip = project.object(ids[9]);
        const std::array slots{project.object(ids[2]), project.object(ids[3]), project.object(ids[4])};
        viewport_.select_objects({ids[4], ids[2]});
        if (!order(baseline) || !actions_.invoke("selection.store.1") ||
            !actions_.invoke("editor.selection.draw_order_top") || !order(grouped) ||
            !actions_.invoke("history.undo") || !order(baseline)) return fail(__LINE__);
        if (!property_animation_->exercise_ffd_reopened_clip(ids[9], 12000)) return fail(__LINE__);
        viewport_.select_object(ids[3]);
        if (!actions_.invoke("selection.set.1")) return fail(__LINE__);
        const auto revision = project.revision();
        const auto history = project.history_usage();
        if (!actions_.invoke("rig.animate_order_top") || !order(grouped) ||
            project.revision() != revision || project.object(ids[9]) != clip ||
            !actions_.invoke("animation.key_edited") || project.revision() != revision + 1 ||
            project.history_usage().undo_entries != history.undo_entries + 1) return fail(__LINE__);
        const auto keyed = project.object(ids[9]);
        if (!keyed) return fail(__LINE__);
        const auto& tracks = std::get<AnimationDefinition>(keyed->rig).tracks;
        if (tracks.size() != 3) return fail(__LINE__);
        const std::array expected{1., 0., 2.};
        for (std::size_t i = 0; i < expected.size(); ++i) {
            const auto track = std::ranges::find(tracks, ids[i + 2], &AnimationTrack::target);
            if (track == tracks.end() || track->channel != AnimationChannel::draw_order ||
                track->keys.size() != 1 || track->keys.front().time != 12000 ||
                track->keys.front().interpolation != Interpolation::stepped ||
                track->keys.front().value != std::variant<double, std::string>{expected[i]} ||
                project.object(ids[i + 2]) != slots[i]) return fail(__LINE__);
        }
        if (!actions_.invoke("history.undo") || project.object(ids[9]) != clip || !order(baseline) ||
            !actions_.invoke("history.redo") || project.object(ids[9]) != keyed || !order(grouped) ||
            !viewport_.save_project(path) || !viewport_.open_project(path) ||
            viewport_.document().object(ids[9]) != keyed ||
            !property_animation_->exercise_ffd_reopened_clip(ids[9], 12000) || !order(grouped)) return fail(__LINE__);
        qInfo("Native reusable draw order group, stepped key transaction, rendered order and reopen verified");
        return true;
    }

    bool exercise_image_drop() {
        const auto fail = [](int line) { qWarning() << "Image drop failed" << line; return false; };
        QTemporaryDir directory, outside;
        if (!directory.isValid() || !outside.isValid()) return fail(__LINE__);
        viewport_.new_project();
        viewport_.set_pose_mode(false);
        auto& project = viewport_.document();
        const auto write = [](const QString& path, std::uint32_t width, std::uint32_t height, std::uint8_t shade) {
            const auto png = render::encode_png({width, height, std::vector<std::uint8_t>(width * height * 4, shade)});
            QFile file(path);
            return !png.empty() && file.open(QIODevice::WriteOnly) &&
                file.write(reinterpret_cast<const char*>(png.data()), static_cast<qint64>(png.size())) ==
                    static_cast<qint64>(png.size());
        };
        const auto arm = outside.filePath("arm.png"), hat = outside.filePath("hat.png"), broken = outside.filePath("broken.png");
        QFile text(broken);
        if (!write(arm, 30, 10, 255) || !write(hat, 12, 8, 200) || !text.open(QIODevice::WriteOnly) ||
            text.write("no image") != 8) return fail(__LINE__);
        text.close();
        const auto drop = [&](const QStringList& files, Vector2 world, bool accepted = true) {
            QMimeData mime;
            QList<QUrl> urls;
            for (const auto& file : files) urls.push_back(QUrl::fromLocalFile(file));
            mime.setUrls(urls);
            viewport_.prepare_authoring_frame();
            const auto at = viewport_.exercise_screen(world);
            QDragEnterEvent enter(QPoint(static_cast<int>(at.x), static_cast<int>(at.y)), Qt::CopyAction, &mime,
                                  Qt::LeftButton, Qt::NoModifier);
            enter.ignore();
            QCoreApplication::sendEvent(&viewport_, &enter);
            if (enter.isAccepted() != accepted) return false;
            if (!accepted) return true;
            QDropEvent release(QPointF(at.x, at.y), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(&viewport_, &release);
            QCoreApplication::processEvents();
            return release.isAccepted();
        };
        const auto says = [&](const char* message) { return window_.statusBar()->currentMessage().contains(message); };
        // Refused drops change neither the project nor its folder.
        const auto start = project.revision();
        // A project without a file asks for its place. Cancel adds nothing, and saving goes on with the images.
        const auto path = directory.filePath("Drop.dynamo");
        const auto ask = std::exchange(save_first, [] { return false; });
        const bool refused = drop({arm}, {}) && says("save it first") && project.revision() == start;
        save_first = [&] { return viewport_.save_project(path); };
        const bool added = drop({arm}, {}) && project.traversal().size() == 1 && project.undo() && project.traversal().empty();
        save_first = ask;
        if (!ask || !refused || !added || !QFile::remove(directory.filePath("Images/arm.png")) ||
            !QDir(directory.path()).rmdir("Images")) return fail(__LINE__);
        const auto before_drops = project.revision();
        if (!viewport_.save_project(path) || !drop({outside.filePath("notes.txt")}, {}, false) ||
            !drop({arm, broken}, {}) || !says("broken.png is not a readable PNG") || project.revision() != before_drops ||
            QFileInfo::exists(directory.filePath("Images"))) return fail(__LINE__);
        const auto shown_at = [&](ObjectId id, Vector2 world, Vector2 size) {
            viewport_.prepare_authoring_frame();
            const auto record = project.object(id);
            const auto slot = record ? project.object(record->parent) : std::nullopt;
            const auto bone = slot ? viewport_.bone_world(slot->parent) : std::nullopt;
            if (!bone || !std::holds_alternative<RegionDefinition>(record->rig)) return false;
            const auto placed = *bone * record->local;
            return std::get<RegionDefinition>(record->rig).dimensions == size &&
                std::hypot(placed.translation.x - world.x, placed.translation.y - world.y) < 1e-6 &&
                std::hypot(placed.linear.m00 - 1, placed.linear.m11 - 1, placed.linear.m01) < 1e-9 &&
                std::ranges::contains(viewport_.rendered_attachments(), id);
        };
        const auto loose_at = [&](ObjectId id, Vector2 world) {
            viewport_.prepare_authoring_frame();
            const auto record = project.object(id);
            return record && !record->parent && record->rig == RigDefinition{ReferenceImageDefinition{true, true}} &&
                record->local == Transform2D{{}, world} && std::ranges::contains(viewport_.rendered_attachments(), id);
        };
        // A dropped image needs no rig and asks nothing. One undo step removes it.
        if (!drop({arm}, {20, 15}) || project.revision() != before_drops + 1 || !pick_bar_->isHidden()) return fail(__LINE__);
        const auto first = viewport_.selected_object();
        if (!loose_at(first, {20, 15}) || project.children({}).size() != 1 || !says("Drag it onto a bone") ||
            !QFileInfo::exists(directory.filePath("Images/arm.png")) || !project.undo() || !project.children({}).empty() ||
            !project.redo() || !loose_at(first, {20, 15})) return fail(__LINE__);
        const auto rig_made = project.execute(CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}});
        if (!rig_made) return fail(__LINE__);
        const auto rig = rig_made->created_objects.front();
        const auto root_made = project.execute(CreateObject{"Root", rig, {}, {}, BoneDefinition{}});
        if (!root_made) return fail(__LINE__);
        const auto root = root_made->created_objects.front();
        const auto bone = project.execute(CreateObject{"Arm", root, {{0, 1, -1, 0}, {200, 0}}, {}, BoneDefinition{60}});
        if (!bone) return fail(__LINE__);
        const auto turned = bone->created_objects.front();
        const auto on_bone = Vector2{200, -30}, arm_place = on_bone + Vector2{-11, 0}, hat_place = on_bone + Vector2{20, 0};
        const auto slot_of = [&](ObjectId id) { return *project.object(project.object(id)->parent); };
        const auto attach = [&](ObjectId moved, ObjectId target) {
            refresh();
            if (!begin_tree_move(moved)) return false;
            const auto place = hierarchy_drop(target, DropPosition::onto);
            const bool done = place && commit_tree_move(place->first, place->second);
            tree_move_.reset();
            return done;
        };
        // Files dropped on the character stay loose too, above the artwork. The known file is not copied again.
        const auto before = project.revision();
        if (!drop({arm, hat}, on_bone) || project.revision() != before + 1 || viewport_.selected_objects().size() != 2)
            return fail(__LINE__);
        const std::vector<ObjectId> pair(viewport_.selected_objects().begin(), viewport_.selected_objects().end());
        if (!loose_at(pair[0], arm_place) || !loose_at(pair[1], hat_place) || project.asset_ids().size() != 2 ||
            QDir(directory.filePath("Images")).entryList(QDir::Files).size() != 2) return fail(__LINE__);
        refresh();
        if (items_.at(pair[0])->data(0, note_role).toString() != "not attached" || items_.at(pair[0])->text(1) != "Loose image" ||
            !items_.at(turned)->data(0, note_role).toString().isEmpty()) return fail(__LINE__);
        // Both go to the turned bone in one undo step, and nothing moves. A slot takes one image only.
        const auto loose = project.revision();
        if (!attach(pair[0], turned) || project.revision() != loose + 1 || project.object(pair[0]) || project.object(pair[1]) ||
            viewport_.selected_objects().size() != 2) return fail(__LINE__);
        const std::vector<ObjectId> attached(viewport_.selected_objects().begin(), viewport_.selected_objects().end());
        if (!shown_at(attached[0], arm_place, {30, 10}) || !shown_at(attached[1], hat_place, {12, 8}) ||
            slot_of(attached[0]).parent != turned || slot_of(attached[1]).parent != turned ||
            std::get<SlotDefinition>(slot_of(attached[0]).rig).order != 0 ||
            std::get<SlotDefinition>(slot_of(attached[1]).rig).order != 1 || !project.undo() ||
            !loose_at(pair[0], arm_place) || !loose_at(pair[1], hat_place)) return fail(__LINE__);
        viewport_.select_objects(pair);
        if (!attach(pair[0], turned)) return fail(__LINE__);
        const auto arm_slot = slot_of(viewport_.selected_objects().front()).id;
        const auto attached_again = viewport_.selected_objects().back();
        // A turned, scaled and hidden image keeps its shape. In a filled slot it takes the place of the shown image.
        const Transform2D bent{{0, 2, -1, 0}, {-40, 25}};
        const auto extra = project.execute(CreateObject{"arm", {}, bent, project.object(first)->asset,
                                                        ReferenceImageDefinition{false, true}});
        if (!extra) return fail(__LINE__);
        viewport_.select_objects({first, extra->created_objects.front()});
        const auto several = project.revision();
        if (attach(first, arm_slot) || project.revision() != several) return fail(__LINE__);
        viewport_.select_object(extra->created_objects.front());
        if (!attach(extra->created_objects.front(), arm_slot) || !says("showed arm before")) return fail(__LINE__);
        const auto replaced = project.object(viewport_.selected_object());
        viewport_.prepare_authoring_frame();
        const auto placed = *viewport_.bone_world(turned) * replaced->local;
        if (replaced->parent != arm_slot || std::get<SlotDefinition>(project.object(arm_slot)->rig).key != replaced->name ||
            std::get<RegionDefinition>(replaced->rig).visible ||
            std::hypot(placed.translation.x - bent.translation.x, placed.translation.y - bent.translation.y) > 1e-6 ||
            std::hypot(placed.linear.m00 - bent.linear.m00, placed.linear.m01 - bent.linear.m01) > 1e-9 ||
            std::hypot(placed.linear.m10 - bent.linear.m10, placed.linear.m11 - bent.linear.m11) > 1e-9) return fail(__LINE__);
        // An image on a bone that a constraint turns does not jump when a drag starts.
        const auto aim = project.execute(CreateObject{"Aim", rig, {}, {},
            ConstraintDefinition{ConstraintKind::aim, turned, {}, {}, {300, 100}}});
        if (!aim) return fail(__LINE__);
        viewport_.select_object(attached_again);
        viewport_.prepare_authoring_frame();
        const auto drawn = viewport_.evaluated_attachment_vertices(attached_again);
        const std::array hold{UpdateTransform{attached_again, project.object(attached_again)->local}};
        if (drawn.empty() || !viewport_.preview_numeric_transform(hold, true)) return fail(__LINE__);
        const auto held = viewport_.evaluated_attachment_vertices(attached_again);
        viewport_.finish_numeric_transform(false);
        if (!std::ranges::equal(drawn, held, [](Vector2 a, Vector2 b) { return std::hypot(a.x - b.x, a.y - b.y) < 1e-3; }) ||
            !project.undo()) return fail(__LINE__);
        // The command asks for the bone. Cancel changes nothing, and a pick keeps the place.
        viewport_.select_object(first);
        const auto asked = project.revision();
        if (!actions_.invoke("rig.attach_image") || pick_bar_->isHidden() || project.revision() != asked) return fail(__LINE__);
        pick_bar_->cancel();
        if (project.revision() != asked || viewport_.selected_object() != first || !actions_.invoke("rig.attach_image") ||
            pick_bar_->isHidden()) return fail(__LINE__);
        viewport_.select_object(root);
        pick_bar_->sync();
        if (!pick_bar_->isHidden() || project.revision() != asked + 1 || project.object(first) ||
            slot_of(viewport_.selected_object()).parent != root ||
            !shown_at(viewport_.selected_object(), {20, 15}, {30, 10})) return fail(__LINE__);
        // A click on artwork below a loose image takes the loose one, also while the rig is selected.
        if (!drop({hat}, {20, 15}) || !loose_at(viewport_.selected_object(), {20, 15})) return fail(__LINE__);
        const auto top = viewport_.selected_object();
        viewport_.select_object(root);
        if (viewport_.rendered_attachments().back() != top || viewport_.exercise_pick(Vector2{20, 15}) != top)
            return fail(__LINE__);
        // Clips never show it.
        const auto clip = project.execute(CreateObject{"Clip", {}, {}, {}, AnimationDefinition{rig}});
        const auto compiled = clip ? compile_animation(project, clip->created_objects.front()) : std::unexpected(clip.error());
        if (!compiled) return fail(__LINE__);
        viewport_.animate_clip(*compiled, 0);
        viewport_.prepare_authoring_frame();
        const bool in_clip = std::ranges::contains(viewport_.rendered_attachments(), top);
        viewport_.animate_clip(nullptr, 0);
        viewport_.prepare_authoring_frame();
        if (in_clip || !std::ranges::contains(viewport_.rendered_attachments(), top)) return fail(__LINE__);
        // The folder lists both images, closed at first, and follows undo and the search.
        auto* hierarchy = window_.findChild<QDockWidget*>("hierarchy");
        hierarchy->show();
        hierarchy->raise();
        QCoreApplication::processEvents();
        refresh();
        auto* folder = images_folder();
        if (!folder || folder->isExpanded() || folder->text(0) != "Images (2)" || folder->child(0)->text(0) != "arm" ||
            folder->child(1)->text(0) != "hat" || tree_->topLevelItem(tree_->topLevelItemCount() - 1) != folder) return fail(__LINE__);
        search_->setText("hat");
        if (folder->isHidden() || !folder->child(0)->isHidden() || folder->child(1)->isHidden()) return fail(__LINE__);
        search_->clear();
        if (folder->isExpanded() || folder->child(0)->isHidden()) return fail(__LINE__);
        const auto image_mime = [](const QStringList& paths) {
            auto mime = std::make_unique<QMimeData>();
            QList<QUrl> urls;
            for (const auto& file : paths) urls.push_back(QUrl::fromLocalFile(file));
            mime->setUrls(urls);
            return mime;
        };
        const auto drop_on = [&](ObjectId target, const QStringList& paths) {
            refresh();
            tree_->expandAll();
            tree_->scrollToItem(items_.at(target));
            tree_->doItemsLayout();
            const auto at = tree_->visualItemRect(items_.at(target)).center();
            const auto mime = image_mime(paths);
            QDragEnterEvent enter(at, Qt::CopyAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(tree_->viewport(), &enter);
            QDragMoveEvent move(at, Qt::CopyAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
            move.ignore();
            QCoreApplication::sendEvent(tree_->viewport(), &move);
            QDropEvent release(QPointF(at), Qt::CopyAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
            release.ignore();
            QCoreApplication::sendEvent(tree_->viewport(), &release);
            QCoreApplication::processEvents();
            return move.isAccepted() && release.isAccepted();
        };
        // Expand All opens the folder without a signal, and its pictures still load.
        tree_->expandAll();
        QElapsedTimer waiting;
        waiting.start();
        while (waiting.elapsed() < 2000 && folder->child(1)->data(0, Qt::DecorationRole).isNull())
            QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        if (folder->child(1)->data(0, Qt::DecorationRole).isNull()) return fail(__LINE__);
        // On a bone row the image gets a slot at the middle of the bone, and on a slot row it joins the slot.
        const auto listed = directory.filePath("Images/hat.png");
        const auto rows = project.revision();
        if (!drop_on(turned, {listed}) || project.revision() != rows + 1 || slot_of(viewport_.selected_object()).parent != turned ||
            !shown_at(viewport_.selected_object(), on_bone, {12, 8}) || project.asset_ids().size() != 2) return fail(__LINE__);
        const auto filled = slot_of(viewport_.selected_object()).id;
        const auto extra_file = outside.filePath("extra.png");
        if (!write(extra_file, 5, 4, 120) || !drop_on(filled, {extra_file}) || project.revision() != rows + 2 ||
            project.object(viewport_.selected_object())->parent != filled || !says("still shows hat") ||
            project.asset_ids().size() != 3) return fail(__LINE__);
        refresh();
        if (images_folder()->childCount() != 3 || !project.undo()) return fail(__LINE__);
        refresh();
        if (images_folder()->childCount() != 2 || drop_on(filled, {listed, arm}) ||
            drop_on(viewport_.document().children(filled).front(), {listed}) || project.revision() != rows + 3) return fail(__LINE__);
        // A double click uses the selected bone and keeps it selected until the image is added.
        const auto double_click = [&](const QTreeWidgetItem* row) {
            tree_->scrollToItem(row);
            const auto at = tree_->visualItemRect(row).center();
            for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease, QEvent::MouseButtonDblClick}) {
                QMouseEvent event(type, QPointF(at), QPointF(tree_->viewport()->mapToGlobal(at)), Qt::LeftButton,
                                  type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
                QCoreApplication::sendEvent(tree_->viewport(), &event);
                if (type != QEvent::MouseButtonDblClick && viewport_.selected_object() != turned) return false;
            }
            return true;
        };
        viewport_.select_object(turned);
        refresh();
        const auto clicked = project.revision();
        if (!double_click(images_folder()->child(1)) || project.revision() != clicked + 1 ||
            slot_of(viewport_.selected_object()).parent != turned) return fail(__LINE__);
        // Delete and Rename on an image row leave the selected object alone.
        tree_->setFocus(Qt::OtherFocusReason);
        tree_->setCurrentItem(images_folder()->child(0), 0, QItemSelectionModel::NoUpdate);
        const auto kept = project.revision();
        for (const auto* action : {"selection.delete", "selection.rename"})
            if (tree_->hasFocus() && (!actions_.invoke(action) || !says("project image") || QApplication::activeModalWidget() ||
                                      project.revision() != kept)) return fail(__LINE__);
        // Another picture with the same file name gets its own copy.
        if (!write(arm, 6, 6, 90) || !drop({arm}, on_bone) || !loose_at(viewport_.selected_object(), on_bone) ||
            !QFileInfo::exists(directory.filePath("Images/arm 2.png"))) return fail(__LINE__);
        const auto last = viewport_.selected_object();
        const auto saved = project.object(last);
        // Opening replaces the document, so `project` ends here.
        if (!viewport_.save_project(path) || !viewport_.open_project(path) || viewport_.document().object(last) != saved)
            return fail(__LINE__);
        viewport_.prepare_authoring_frame();
        if (!std::ranges::contains(viewport_.rendered_attachments(), last)) return fail(__LINE__);
        qInfo("Dropped images, their place, bones, files, undo and reopening verified");
        return true;
    }

    bool exercise_reference_image() {
        const auto fail = [](int line) { qWarning() << "Native reference image failed" << line; return false; };
        QTemporaryDir directory;
        if (!directory.isValid()) return fail(__LINE__);
        viewport_.new_project();
        viewport_.set_pose_mode(false);
        const auto path = directory.filePath("Reference.dynamo");
        QFile png(directory.filePath("reference.png"));
        render::Image fixture{32, 16, std::vector<std::uint8_t>(32 * 16 * 4, 255)};
        for (std::size_t i = 1; i < fixture.rgba.size(); i += 4) fixture.rgba[i] = 0;
        const auto pixels = render::encode_png(fixture);
        if (pixels.empty() || !png.open(QIODevice::WriteOnly) ||
            png.write(reinterpret_cast<const char*>(pixels.data()), static_cast<qint64>(pixels.size())) !=
                static_cast<qint64>(pixels.size())) return fail(__LINE__);
        png.close();
        auto& project = viewport_.document();
        const auto empty = project.revision();
        if (!actions_.invoke("rig.reference_image") || !pick_bar_->isHidden() || project.revision() != empty ||
            !window_.statusBar()->currentMessage().contains("has no image")) return fail(__LINE__);
        const auto asset = project.execute(RegisterAsset{"reference.png", {}});
        if (!asset || !viewport_.save_project(path)) return fail(__LINE__);
        // The only image of the project is used at once.
        const auto before = project.revision();
        if (!actions_.invoke("rig.reference_image") || QApplication::activeModalWidget() || !pick_bar_->isHidden() ||
            project.revision() != before + 1) return fail(__LINE__);
        const auto id = viewport_.selected_object();
        const auto initial = project.object(id);
        const auto visible = [&] {
            viewport_.prepare_authoring_frame();
            return std::ranges::contains(viewport_.rendered_attachments(), id);
        };
        if (!initial || initial->name != "reference" || !visible()) return fail(__LINE__);
        refresh();
        if (!numeric_[0]->isEnabled()) return fail(__LINE__);
        numeric_[0]->setValue(14);
        QMetaObject::invokeMethod(numeric_[0], "editingFinished", Qt::DirectConnection);
        const auto moved = project.object(id);
        const auto revision = project.revision();
        const std::array preview{UpdateTransform{id, {{}, {28, 0}}}};
        if (!viewport_.preview_numeric_transform(preview, true)) return fail(__LINE__);
        viewport_.finish_numeric_transform(false);
        if (project.revision() != revision || project.object(id) != moved ||
            !viewport_.preview_numeric_transform(preview, true)) return fail(__LINE__);
        viewport_.finish_numeric_transform(true);
        if (project.revision() != revision + 1 || project.object(id)->local.translation != Vector2{28, 0} ||
            !actions_.invoke("history.undo") || project.object(id) != moved) return fail(__LINE__);
        if (!moved || moved->local.translation != Vector2{14, 0} ||
            !actions_.invoke("rig.reference_visibility") || visible() ||
            !actions_.invoke("history.undo") || !visible() || project.object(id) != moved ||
            !actions_.invoke("history.redo") || visible()) return fail(__LINE__);
        const auto hidden = project.object(id);
        if (!viewport_.save_project(path) || !viewport_.open_project(path) ||
            viewport_.document().object(id) != hidden || visible()) return fail(__LINE__);
        const auto runtime = viewport_.document().runtime_snapshot();
        if (!runtime || std::ranges::any_of(runtime->nodes(), [&](const auto& node) { return node.id == id; }))
            return fail(__LINE__);
        viewport_.select_object(id);
        if (!actions_.invoke("rig.reference_visibility") || !visible() || !actions_.invoke("viewport.frame_all"))
            return fail(__LINE__);
        viewport_.select_objects({});
        QEventLoop capture;
        const auto captured = std::make_shared<bool>(false);
        const QPointer<QEventLoop> capture_loop(&capture);
        const auto image_path = directory.filePath("reference-frame.png");
        viewport_.capture(image_path, [captured, capture_loop](bool ok) {
            *captured = ok;
            if (capture_loop) capture_loop->quit();
        });
        QTimer::singleShot(2000, &capture, &QEventLoop::quit);
        capture.exec();
        if (!*captured) { qWarning("Reference framebuffer callback did not succeed"); return fail(__LINE__); }
        QFile captured_png(image_path);
        if (!captured_png.open(QIODevice::ReadOnly)) { qWarning("Reference framebuffer could not be read"); return fail(__LINE__); }
        const auto bytes = captured_png.readAll();
        const auto framebuffer = render::decode_png({reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                                     static_cast<std::size_t>(bytes.size())});
        if (!framebuffer) { qWarning("Reference framebuffer PNG did not decode"); return fail(__LINE__); }
        const auto center = (static_cast<std::size_t>(framebuffer->height / 2) * framebuffer->width +
                             framebuffer->width / 2) * 4;
        if (framebuffer->rgba[center] < 200 || framebuffer->rgba[center + 2] < 200 ||
            framebuffer->rgba[center + 1] > 60) {
            qWarning() << "Reference framebuffer expected magenta at center, observed"
                       << framebuffer->rgba[center] << framebuffer->rgba[center + 1] << framebuffer->rgba[center + 2];
            return fail(__LINE__);
        }
        qInfo("Native reference image transform, visibility, history, framebuffer and reopen verified");
        return exercise_image_drop();
    }

    bool exercise_clipping_attachment() {
        const auto fail = [](int line) { qWarning() << "Native clipping attachment failed" << line; return false; };
        QTemporaryDir directory;
        if (!directory.isValid() || !property_animation_) return fail(__LINE__);
        viewport_.new_project();
        viewport_.set_display_preferences({false, false, false});
        auto& project = viewport_.document();
        const auto save_image = [&](const char* name, render::Image image) {
            const auto png = render::encode_png(image);
            QFile file(directory.filePath(name));
            return !png.empty() && file.open(QIODevice::WriteOnly) &&
                file.write(reinterpret_cast<const char*>(png.data()), static_cast<qint64>(png.size())) ==
                    static_cast<qint64>(png.size());
        };
        if (!save_image("red.png", {1, 1, {255, 0, 0, 255}}) ||
            !save_image("blue.png", {1, 1, {0, 0, 255, 255}})) return fail(__LINE__);
        const auto red = project.execute(RegisterAsset{"red.png", {}});
        const auto blue = project.execute(RegisterAsset{"blue.png", {}});
        if (!red || !blue) return fail(__LINE__);
        const auto ref = rig_transaction_ref;
        const auto rig = project.execute(std::vector<ProjectCommand>{
            CreateObject{"Mask rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Root", ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Mask start", ref(1), {}, {}, SlotDefinition{0, "mask"}},
            CreateObject{"Inclusive end", ref(1), {}, {}, SlotDefinition{1, "red"}},
            CreateObject{"After end", ref(1), {}, {}, SlotDefinition{2, "blue"}},
            CreateObject{"End image", ref(3), {}, red->created_assets.front(), RegionDefinition{}},
            CreateObject{"Later image", ref(4), {{}, {0, 75}}, blue->created_assets.front(), RegionDefinition{}},
            CreateObject{"Default", ref(0), {}, {}, SkinDefinition{true,
                {{ref(3), "red", ref(5)}, {ref(4), "blue", ref(6)}}}},
            CreateObject{"Mask clip", {}, {}, {}, AnimationDefinition{ref(0), 48000}}});
        const auto path = directory.filePath("Clip.dynamo");
        if (!rig || !viewport_.save_project(path)) return fail(__LINE__);
        const auto ids = rig->created_objects;
        viewport_.select_object(ids[2]);
        // The topmost slot has nothing to clip yet and keeps its image.
        viewport_.select_object(ids[4]);
        if (!actions_.invoke("rig.attachment_clipping") ||
            !window_.statusBar()->currentMessage().contains("No slot lies above") ||
            !window_.statusBar()->currentMessage().contains("still shows blue") || !project.undo()) return fail(__LINE__);
        viewport_.select_object(ids[2]);
        const auto mask_revision = project.revision();
        const auto skin_before = project.object(ids[7]);
        if (!actions_.invoke("rig.attachment_clipping") || QApplication::activeModalWidget() ||
            project.revision() != mask_revision + 1) return fail(__LINE__);
        const auto mask = viewport_.selected_object();
        const auto skin_after = project.object(ids[7]);
        // The empty key of the slot shows the mask at once, and one undo step removes all of it.
        if (std::get<SkinDefinition>(skin_after->rig).entries.back() != SkinEntry{ids[2], "mask", mask} ||
            !project.undo() || project.object(mask) || project.object(ids[7]) != skin_before ||
            !project.redo() || project.object(ids[7]) != skin_after) return fail(__LINE__);
        auto half = std::get<ClippingAttachmentDefinition>(project.object(mask)->rig);
        half.vertices = {{-32, -32}, {0, -32}, {0, 32}, {-32, 32}};
        if (!project.execute(UpdateRig{mask, half})) return fail(__LINE__);
        viewport_.select_object(mask);
        const auto normal = project.object(mask);
        if (!normal || normal->parent != ids[2] ||
            std::get<ClippingAttachmentDefinition>(normal->rig).end_slot != ids[3]) return fail(__LINE__);
        // Editing the mask opens the Inspector. Open it first so all frames share one viewport width.
        window_.findChild<QDockWidget*>("inspector")->show();
        QCoreApplication::processEvents();
        viewport_.prepare_authoring_frame();
        if (!actions_.invoke("viewport.frame_all")) return fail(__LINE__);
        struct Sample { std::uint64_t red{}, blue{}, sum_x{}; std::uint32_t width{}, height{}; };
        const auto capture = [&]() -> std::optional<Sample> {
            const auto image_path = directory.filePath("frame.png");
            QEventLoop wait;
            const QPointer<QEventLoop> loop(&wait);
            const auto captured = std::make_shared<bool>();
            viewport_.capture(image_path, [captured, loop](bool ok) { *captured = ok; if (loop) loop->quit(); });
            QTimer::singleShot(2000, &wait, &QEventLoop::quit);
            if (!*captured) wait.exec();
            QFile file(image_path);
            if (!*captured || !file.open(QIODevice::ReadOnly)) return {};
            const auto bytes = file.readAll();
            const auto image = render::decode_png({reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                                   static_cast<std::size_t>(bytes.size())});
            if (!image) return {};
            Sample result{0, 0, 0, image->width, image->height};
            for (std::size_t i = 0; i < image->rgba.size(); i += 4) {
                const auto* pixel = image->rgba.data() + i;
                if (pixel[0] > 240 && pixel[1] < 20 && pixel[2] < 20) {
                    ++result.red;
                    result.sum_x += (i / 4) % image->width;
                }
                if (pixel[0] < 20 && pixel[1] < 20 && pixel[2] > 240) ++result.blue;
            }
            return result;
        };
        const auto left = capture();
        viewport_.select_object(mask);
        const auto history = project.history_usage();
        const auto invert = [&] {
            auto* box = actions_.invoke("rig.clipping_configure")
                ? qobject_cast<QCheckBox*>(row_editor("clipping.inverse")) : nullptr;
            if (box) box->click();
            return box != nullptr;
        };
        if (!left || left->red < 100 || left->blue < 100 || !invert() ||
            project.history_usage().undo_entries != history.undo_entries + 1) return fail(__LINE__);
        const auto inverse = project.object(mask);
        const auto right = capture();
        if (!right || !right->red || left->blue != right->blue ||
            left->sum_x * right->red >= right->sum_x * left->red || !actions_.invoke("history.undo") ||
            project.object(mask) != normal) return fail(__LINE__);
        const auto same_extent = [](const auto& a, const auto& b) {
            return a && b && a->width == b->width && a->height == b->height;
        };
        const auto same = [&](const auto& a, const auto& b) {
            return same_extent(a, b) && a->red == b->red && a->blue == b->blue && a->sum_x == b->sum_x;
        };
        if (!same(capture(), left) || !actions_.invoke("history.redo") ||
            project.object(mask) != inverse || !same(capture(), right)) return fail(__LINE__);
        if (!property_animation_->exercise_ffd_reopened_clip(ids[8], 0)) return fail(__LINE__);
        // Choosing the slot image opens the Inspector. Open it first so both frames share one viewport width.
        window_.findChild<QDockWidget*>("inspector")->show();
        QCoreApplication::processEvents();
        viewport_.set_display_preferences({false, false, false});
        viewport_.prepare_authoring_frame();
        if (!actions_.invoke("viewport.frame_all")) return fail(__LINE__);
        const auto animate_masked = capture();
        if (!animate_masked || !animate_masked->red || !animate_masked->blue ||
            !property_animation_->exercise_ffd_reopened_clip(ids[8], 24000)) return fail(__LINE__);
        viewport_.select_object(ids[2]);
        const auto before_key = project.revision();
        if (!actions_.invoke("rig.slot_attachment") || !choose_row("slot.key", "Hidden") ||
            project.revision() != before_key || !actions_.invoke("animation.key_edited") ||
            project.revision() != before_key + 1) return fail(__LINE__);
        const auto keyed = project.object(ids[8]);
        const auto& tracks = std::get<AnimationDefinition>(keyed->rig).tracks;
        if (tracks.size() != 1 || tracks.front().target != ids[2] ||
            tracks.front().channel != AnimationChannel::attachment || tracks.front().keys.size() != 1 ||
            tracks.front().keys.front().time != 24000 ||
            tracks.front().keys.front().interpolation != Interpolation::stepped ||
            tracks.front().keys.front().value != std::variant<double, std::string>{std::string{}})
            return fail(__LINE__);
        const auto check_half = [&](const auto& masked, const auto& full) {
            // A half-plane splits the red quad. Rounding the two pixel edges can
            // change area by one column; the separate blue quad must be identical and fully framed.
            // The first key can resize the Animation dock, so the viewport height may differ.
            if (masked && full && masked->width == full->width && full->red == full->blue && masked->red && masked->blue && full->red &&
                full->blue == masked->blue && full->red >= masked->red * 19 / 10 &&
                full->red <= masked->red * 21 / 10 &&
                masked->sum_x * full->red > full->sum_x * masked->red) return true;
            if (masked && full) qWarning() << "Masked and full extent, red, blue, X sum"
                << masked->width << masked->height << masked->red << masked->blue << masked->sum_x
                << full->width << full->height << full->red << full->blue << full->sum_x;
            return false;
        };
        const auto unmasked = capture();
        if (!check_half(animate_masked, unmasked)) return fail(__LINE__);
        if (!viewport_.save_project(path) || !viewport_.open_project(path) ||
            viewport_.document().object(mask) != inverse || viewport_.document().object(ids[8]) != keyed ||
            !property_animation_->exercise_ffd_reopened_clip(ids[8], 0)) return fail(__LINE__);
        viewport_.set_display_preferences({false, false, false});
        viewport_.prepare_authoring_frame();
        if (!actions_.invoke("viewport.frame_all")) return fail(__LINE__);
        const auto reopened_masked = capture();
        if (!property_animation_->exercise_ffd_reopened_clip(ids[8], 24000) ||
            !check_half(reopened_masked, capture())) return fail(__LINE__);
        qInfo() << "Native clipping inclusive/inverse/key/history/reopen pixels"
                << left->red << right->red << unmasked->red << left->blue;
        return true;
    }

    bool exercise_physics_constraint() {
        const auto fail = [](int line) { qWarning() << "Native physics constraint failed" << line; return false; };
        viewport_.new_project();
        auto& project = viewport_.document();
        const auto ref = rig_transaction_ref;
        const auto fixture = project.execute(std::vector<ProjectCommand>{
            CreateObject{"Physics rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Follower", ref(0), {}, {}, BoneDefinition{10}},
            CreateObject{"Motion", {}, {}, {}, AnimationDefinition{ref(0), 48000}}});
        if (!fixture || !property_animation_) return fail(__LINE__);
        const auto ids = fixture->created_objects;
        viewport_.select_object(ids[1]);
        const auto revision = project.revision();
        const auto depth = project.history_usage().undo_entries;
        if (!actions_.invoke("rig.physics_constraint_create") || QApplication::activeModalWidget() ||
            project.revision() != revision + 1 || project.history_usage().undo_entries != depth + 1)
            return fail(__LINE__);
        const auto id = viewport_.selected_object();
        const auto added = project.object(id);
        if (!added || !actions_.invoke("history.undo") || project.object(id) ||
            !actions_.invoke("history.redo") || project.object(id) != added) return fail(__LINE__);
        auto settings = std::get<ConstraintDefinition>(added->rig);
        settings.physics_inertia = 1;
        settings.physics_damping = settings.physics_strength = 0;
        settings.physics_force = {3600, 0};
        if (!project.execute(UpdateRig{id, settings})) return fail(__LINE__);
        const auto authored = project.object(id);
        const auto check = [&](AnimationTick tick, double expected) {
            if (!property_animation_->exercise_ffd_reopened_clip(ids[2], tick)) return false;
            viewport_.prepare_authoring_frame();
            const auto tip = viewport_.inspector_bone_tip(ids[1]);
            if (!tip || std::abs(tip->x - expected) > 1e-6 || std::abs(tip->y) > 1e-6) {
                if (tip) qWarning() << "Physics bone tip at tick" << tick << "expected" << expected << "actual" << tip->x << tip->y;
                return false;
            }
            return true;
        };
        if (!check(0, 10) || !check(800, 11) || !check(1600, 13) ||
            !check(800, 11) || !check(0, 10) || !check(1600, 13))
            return fail(__LINE__);
        QTemporaryDir directory;
        const auto path = directory.filePath("Physics.dynamo");
        if (!directory.isValid() || !viewport_.save_project(path) || !viewport_.open_project(path) ||
            viewport_.document().object(id) != authored || !check(1600, 13))
            return fail(__LINE__);
        if (!check(800, 11)) return fail(__LINE__);
        viewport_.select_object(id);
        refresh();
        const auto force_field = property_selector_->findText("Physics force X");
        if (force_field < 0) return fail(__LINE__);
        property_selector_->setCurrentIndex(force_field);
        const auto before_key = viewport_.document().revision();
        property_number_->setValue(7200);
        QMetaObject::invokeMethod(property_number_, "editingFinished", Qt::DirectConnection);
        if (viewport_.document().revision() != before_key) return fail(__LINE__);
        if (!actions_.invoke("animation.key_edited")) return fail(__LINE__);
        if (!keyed_here_(id, AnimationChannel::physics_force_x)) return fail(__LINE__);
        if (!check(800, 12)) return fail(__LINE__);
        if (!check(1600, 16)) return fail(__LINE__);
        viewport_.select_object(id);
        if (!actions_.invoke("animation.auto_key") || !actions_.invoke("animation.physics_reset") ||
            !keyed_here_(id, AnimationChannel::physics_reset) ||
            !check(1600, 10) || !check(2400, 12) ||
            !actions_.invoke("history.undo") || !check(1600, 16) ||
            !actions_.invoke("history.redo") || !check(2400, 12))
            return fail(__LINE__);
        if (!viewport_.save_project(path) || !viewport_.open_project(path) || !check(2400, 12))
            return fail(__LINE__);
        qInfo("Native physics parameter and Reset keying, history and reopen verified");
        qInfo("Native physics constraint authoring, fixed steps, deterministic seek/reset, history and reopen verified");
        return true;
    }

    bool exercise_path_constraint() {
        const auto fail = [](int line) { qWarning() << "Native path constraint failed" << line; return false; };
        viewport_.new_project();
        auto& project = viewport_.document();
        const auto ref = rig_transaction_ref;
        PathAttachmentDefinition path;
        path.knots = {{{1, 1}, {{0, 0}}, {{0, 0}}, {{0, 33}}},
                      {{1, 2}, {{0, 100}}, {{0, 67}}, {{0, 100}}}};
        const auto fixture = project.execute(std::vector<ProjectCommand>{
            CreateObject{"Path rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Path owner", ref(0), {}, {}, BoneDefinition{10}},
            CreateObject{"Follower A", ref(0), {}, {}, BoneDefinition{10}},
            CreateObject{"Follower B", ref(0), {}, {}, BoneDefinition{10}},
            CreateObject{"Path slot", ref(1), {}, {}, SlotDefinition{0, "path"}},
            CreateObject{"Vertical path", ref(4), {}, {}, path},
            CreateObject{"Fallback", ref(0), {}, {}, SkinDefinition{true, {{ref(4), "path", ref(5)}}}}});
        if (!fixture) return fail(__LINE__);
        const auto ids = fixture->created_objects;
        const auto check = [&](Vector2 a, Vector2 b) {
            viewport_.prepare_authoring_frame();
            const auto tip_a = viewport_.inspector_bone_tip(ids[2]);
            const auto tip_b = viewport_.inspector_bone_tip(ids[3]);
            return tip_a && tip_b && std::hypot(tip_a->x - a.x, tip_a->y - a.y) < 0.05 &&
                std::hypot(tip_b->x - b.x, tip_b->y - b.y) < 0.05;
        };
        // One path needs no question. Of two paths, the bar asks for one.
        viewport_.select_objects({ids[3], ids[2]});
        const auto revision = project.revision();
        const auto history = project.history_usage().undo_entries;
        if (!actions_.invoke("rig.path_constraint_create") || !pick_bar_->isHidden() || project.revision() != revision + 1 ||
            project.history_usage().undo_entries != history + 1 || !project.undo()) return fail(__LINE__);
        const auto second = project.execute(CreateObject{"Second path", ids[4], {}, {}, path});
        if (!second) return fail(__LINE__);
        viewport_.select_objects({ids[3], ids[2]});
        if (!actions_.invoke("rig.path_constraint_create") || pick_bar_->isHidden() ||
            pick_bar_->findChild<QComboBox*>("dynamo.pick.choice")->count() != 3) return fail(__LINE__);
        viewport_.select_object(ids[5]);
        pick_bar_->sync();
        const auto constraint = viewport_.selected_object();
        const auto placed = project.object(constraint);
        if (!pick_bar_->isHidden() || !placed || !std::holds_alternative<ConstraintDefinition>(placed->rig)) return fail(__LINE__);
        auto along = std::get<ConstraintDefinition>(placed->rig);
        if (along.target != ids[5]) return fail(__LINE__);
        along.path_position = 25;
        along.path_spacing = 50;
        along.path_position_percent = along.path_spacing_percent = true;
        if (!project.execute(UpdateRig{constraint, along}) || !check({0, 35}, {0, 85})) return fail(__LINE__);
        const auto tangent = project.object(constraint);
        if (!tangent || std::get<ConstraintDefinition>(tangent->rig).path_bones != std::vector{ids[2], ids[3]} ||
            !actions_.invoke("rig.constraint_configure")) return fail(__LINE__);
        qobject_cast<QCheckBox*>(row_editor("constraint.path_tangent"))->click();
        if (!check({10, 25}, {10, 75})) return fail(__LINE__);
        const auto preserved = project.object(constraint);
        if (!actions_.invoke("history.undo") || project.object(constraint) != tangent ||
            !check({0, 35}, {0, 85}) || !actions_.invoke("history.redo") ||
            project.object(constraint) != preserved || !check({10, 25}, {10, 75})) return fail(__LINE__);
        QTemporaryDir directory;
        const auto file = directory.filePath("Constraint.dynamo");
        if (!directory.isValid() || !viewport_.save_project(file) || !viewport_.open_project(file) ||
            viewport_.document().object(constraint) != preserved || !check({10, 25}, {10, 75})) return fail(__LINE__);
        const auto clip = viewport_.document().execute(
            CreateObject{"Path Motion", {}, {}, {}, AnimationDefinition{ids[0], 48000}});
        if (!clip || !property_animation_ ||
            !property_animation_->exercise_ffd_reopened_clip(clip->created_objects.front(), 800))
            return fail(__LINE__);
        viewport_.select_object(constraint);
        refresh();
        const auto position = property_selector_->findText("Path position");
        if (position < 0) return fail(__LINE__);
        property_selector_->setCurrentIndex(position);
        property_number_->setValue(10);
        QMetaObject::invokeMethod(property_number_, "editingFinished", Qt::DirectConnection);
        if (!check({10, 10}, {10, 60}) || !actions_.invoke("animation.key_edited") ||
            !keyed_here_(constraint, AnimationChannel::path_position) ||
            !actions_.invoke("history.undo") || !check({10, 25}, {10, 75}) ||
            !actions_.invoke("history.redo") || !check({10, 10}, {10, 60}))
            return fail(__LINE__);
        qInfo("Native Path position preview, keying and history verified");
        qInfo("Native path constraint percentage positioning, spacing, rotation, history and reopen verified");
        return true;
    }

    bool exercise_path_attachment() {
        const auto fail = [](int line) { qWarning() << "Native Bézier path failed" << line; return false; };
        viewport_.new_project();
        auto& project = viewport_.document();
        const auto ref = rig_transaction_ref;
        const auto fixture = project.execute(std::vector<ProjectCommand>{
            CreateObject{"Path rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Root", ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Control bone", ref(0), {{}, {10, 0}}, {}, BoneDefinition{}},
            CreateObject{"Path slot", ref(1), {}, {}, SlotDefinition{0, "path"}}});
        if (!fixture) return fail(__LINE__);
        const auto ids = fixture->created_objects;
        viewport_.select_object(ids[3]);
        const auto revision = project.revision();
        const auto depth = project.history_usage().undo_entries;
        if (!actions_.invoke("rig.attachment_clipping") || project.revision() != revision ||
            !window_.statusBar()->currentMessage().contains("needs another slot")) return fail(__LINE__);
        if (!actions_.invoke("rig.attachment_path") || QApplication::activeModalWidget() || project.revision() != revision + 1 ||
            project.history_usage().undo_entries != depth + 1) return fail(__LINE__);
        const auto id = viewport_.selected_object();
        // A rig without a skin gets one, so the path is on screen at once.
        const auto shown = [&] {
            viewport_.prepare_authoring_frame();
            return viewport_.evaluated_paths().size() == 1 && viewport_.evaluated_paths()[0].id == id;
        };
        if (!shown() || !project.undo() || project.object(id) || shown() || !project.redo() || !shown()) return fail(__LINE__);
        PathAttachmentDefinition weighted;
        weighted.knots = {{{1, 1}, {{-30, 0}}, {{-40, 0}}, {{-10, 20}}},
                          {{1, 2}, {{30, 0}, {{ids[2], 1}}}, {{10, 20}, {{ids[2], 1}}}, {{40, 0}}},
                          {{1, 3}, {{0, -25}}, {{20, -20}}, {{-20, -20}}}};
        if (!project.execute(UpdateRig{id, weighted})) return fail(__LINE__);
        const auto open = project.object(id);
        if (!open) return fail(__LINE__);
        const auto& knots = std::get<PathAttachmentDefinition>(open->rig).knots;
        if (knots.size() != 3 || knots[1].position.influences != std::vector<MeshInfluence>{{ids[2], 1}})
            return fail(__LINE__);
        viewport_.select_object(id);
        if (!actions_.invoke("rig.path_configure")) return fail(__LINE__);
        qobject_cast<QCheckBox*>(row_editor("path.closed"))->click();
        const auto closed = project.object(id);
        if (!closed || !std::get<PathAttachmentDefinition>(closed->rig).closed ||
            std::get<PathAttachmentDefinition>(closed->rig).knots != knots ||
            !actions_.invoke("history.undo") || project.object(id) != open ||
            !actions_.invoke("history.redo") || project.object(id) != closed) return fail(__LINE__);
        const auto clip = project.execute(CreateObject{"Move weighted control", {}, {}, {},
            AnimationDefinition{ids[0], 48000, 24, {},
                {{ids[2], AnimationChannel::translation_y, {{1, 0, 12.}}}}}});
        if (!clip || !property_animation_) return fail(__LINE__);
        const auto clip_id = clip->created_objects.front();
        const auto evaluated = [&](double y) {
            viewport_.prepare_authoring_frame();
            const auto paths = viewport_.evaluated_paths();
            return paths.size() == 1 && paths[0].id == id && paths[0].closed &&
                paths[0].knots.size() == 3 && paths[0].knots[1].position.position == Vector2{30, y} &&
                paths[0].knots[1].incoming.position == Vector2{10, 20 + y} &&
                paths[0].knots[1].outgoing.position == Vector2{40, 0};
        };
        if (!evaluated(0) || !property_animation_->exercise_ffd_reopened_clip(clip_id, 0) ||
            !evaluated(12)) return fail(__LINE__);
        QTemporaryDir directory;
        const auto path = directory.filePath("Path.dynamo");
        if (!directory.isValid() || !viewport_.save_project(path) || !viewport_.open_project(path) ||
            viewport_.document().object(id) != closed ||
            !property_animation_->exercise_ffd_reopened_clip(clip_id, 0) || !evaluated(12)) return fail(__LINE__);
        viewport_.set_display_preferences({false, true, false});
        if (!actions_.invoke("viewport.frame_all")) return fail(__LINE__);
        const auto output = directory.filePath("frame.png");
        QEventLoop wait;
        const QPointer<QEventLoop> loop(&wait);
        const auto captured = std::make_shared<bool>();
        viewport_.capture(output, [captured, loop](bool ok) { *captured = ok; if (loop) loop->quit(); });
        QTimer::singleShot(2000, &wait, &QEventLoop::quit);
        if (!*captured) wait.exec();
        QFile file(output);
        if (!*captured || !file.open(QIODevice::ReadOnly)) return fail(__LINE__);
        const auto bytes = file.readAll();
        const auto image = render::decode_png({reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                               static_cast<std::size_t>(bytes.size())});
        if (!image) return fail(__LINE__);
        std::size_t curve_pixels = 0;
        for (std::size_t i = 0; i < image->rgba.size(); i += 4)
            if (image->rgba[i] >= 134 && image->rgba[i] <= 140 &&
                image->rgba[i + 1] >= 241 && image->rgba[i + 2] >= 228 && image->rgba[i + 2] <= 234)
                ++curve_pixels;
        if (curve_pixels < 40) { qWarning() << "Bézier overlay pixels" << curve_pixels; return fail(__LINE__); }
        qInfo() << "Native Bézier path, weighted controls, closure, history, reopen and Metal curve pixels verified" << curve_pixels;
        return true;
    }

    bool exercise_skin_membership() {
        const auto fail = [](int line) { qWarning() << "Native skin membership failed" << line; return false; };
        viewport_.new_project();
        auto& project = viewport_.document();
        QTemporaryDir directory;
        if (!directory.isValid()) return fail(__LINE__);
        const auto png = render::encode_png({1, 1, {255, 0, 0, 255}});
        QFile image(directory.filePath("skin.png"));
        if (png.empty() || !image.open(QIODevice::WriteOnly) ||
            image.write(reinterpret_cast<const char*>(png.data()), static_cast<qint64>(png.size())) !=
                static_cast<qint64>(png.size())) return fail(__LINE__);
        image.close();
        const auto asset = project.execute(RegisterAsset{"skin.png", {}});
        if (!asset) return fail(__LINE__);
        const auto ref = rig_transaction_ref;
        const auto created = project.execute(std::vector<ProjectCommand>{
            CreateObject{"Skin rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Root", ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Optional", ref(1), {{}, {20, 0}}, {}, BoneDefinition{}},
            CreateObject{"Descendant", ref(2), {{}, {10, 0}}, {}, BoneDefinition{}},
            CreateObject{"Appearance", ref(3), {}, {}, SlotDefinition{0, "art"}},
            CreateObject{"Artwork", ref(4), {}, asset->created_assets.front(), RegionDefinition{}},
            CreateObject{"Fallback", ref(0), {}, {}, SkinDefinition{true, {{ref(4), "art", ref(5)}}}},
            CreateObject{"Variant", ref(0), {}, {}, SkinDefinition{}}});
        const auto path = directory.filePath("Membership.dynamo");
        if (!created || !viewport_.save_project(path)) return fail(__LINE__);
        const auto ids = created->created_objects;
        const auto visible = [&] {
            viewport_.prepare_authoring_frame();
            return viewport_.inspector_bone_tip(ids[1]).has_value() &&
                viewport_.inspector_bone_tip(ids[2]).has_value() &&
                viewport_.inspector_bone_tip(ids[3]).has_value() &&
                viewport_.rendered_attachments() == std::vector{ids[5]};
        };
        const auto hidden = [&] {
            viewport_.prepare_authoring_frame();
            return viewport_.inspector_bone_tip(ids[1]).has_value() &&
                !viewport_.inspector_bone_tip(ids[2]) && !viewport_.inspector_bone_tip(ids[3]) &&
                viewport_.rendered_attachments().empty();
        };
        if (!visible()) return fail(__LINE__);
        viewport_.select_object(ids[7]);
        const auto original = project.object(ids[7]);
        const auto revision = project.revision();
        const auto depth = project.history_usage().undo_entries;
        if (!actions_.invoke("rig.skin_configure") || !add_to_list(*skin_bones_, "Optional") ||
            project.revision() != revision + 1 || project.history_usage().undo_entries != depth + 1)
            return fail(__LINE__);
        const auto edited = project.object(ids[7]);
        if (!edited || std::get<SkinDefinition>(edited->rig).bones != std::vector{ids[2]} ||
            !hidden() || !actions_.invoke("history.undo") || project.object(ids[7]) != original ||
            !visible() || !actions_.invoke("history.redo") || project.object(ids[7]) != edited ||
            !hidden()) return fail(__LINE__);
        viewport_.choose_skin(ids[7], ids[0]);
        if (!visible()) return fail(__LINE__);
        viewport_.choose_skin({}, ids[0]);
        if (!hidden() || !viewport_.save_project(path) || !viewport_.open_project(path) ||
            viewport_.document().object(ids[7]) != edited || !hidden()) return fail(__LINE__);
        viewport_.choose_skin(ids[7], ids[0]);
        if (!visible()) return fail(__LINE__);
        qInfo("Native skin membership authoring, inactive descendants, fallback artwork, history and reopen verified");
        return true;
    }

    bool exercise_hitbox_attachment() {
        const auto fail = [](int line) { qWarning() << "Native hitbox attachment failed" << line; return false; };
        if (animating_() && !actions_.invoke("animation.mode")) return fail(__LINE__);
        viewport_.new_project();
        viewport_.set_pose_mode(false);
        auto display = viewport_.display_preferences();
        display.grid = false;
        display.bones = false;
        display.overlays = true;
        viewport_.set_display_preferences(display);
        auto& project = viewport_.document();
        const auto ref = rig_transaction_ref;
        const auto fixture = project.execute(std::array<ProjectCommand, 5>{
            CreateObject{"Hitbox rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Rotated bone", ref(0), {{0, -1, 1, 0}, {10, 20}}, {}, BoneDefinition{}},
            CreateObject{"Collision slot", ref(1), {}, {}, SlotDefinition{0, "A"}},
            CreateObject{"Default", ref(0), {}, {}, SkinDefinition{true, {}}},
            CreateObject{"Hitbox clip", {}, {}, {}, AnimationDefinition{ref(0), 48000, 24, {},
                {{ref(1), AnimationChannel::translation_x, {{1, 0, 0.}, {2, 48000, 12.}}}}}}});
        if (!fixture || !property_animation_) return fail(__LINE__);
        const auto ids = fixture->created_objects;
        const auto shape = [&](std::string name, std::vector<Vector2> points) {
            const auto box = viewport_.selected_object();
            return project.execute(std::vector<ProjectCommand>{
                RenameObject{box, std::move(name)}, UpdateRig{box, BoundingBoxAttachmentDefinition{std::move(points)}}}).has_value();
        };
        viewport_.select_object(ids[2]);
        const auto revision = project.revision();
        const auto history = project.history_usage();
        if (!actions_.invoke("rig.attachment_hitbox") || QApplication::activeModalWidget() || project.revision() != revision + 1 ||
            project.history_usage().undo_entries != history.undo_entries + 1 ||
            !shape("A", {{0, 0}, {4, 0}, {4, 2}, {0, 2}})) return fail(__LINE__);
        const auto a = viewport_.selected_object();
        const auto original = project.object(a);
        if (!original || original->parent != ids[2] || original->asset ||
            !actions_.invoke("history.undo") || !actions_.invoke("history.undo") || project.object(a) ||
            !actions_.invoke("history.redo") || !actions_.invoke("history.redo") || project.object(a) != original) return fail(__LINE__);
        viewport_.select_object(a);
        if (!actions_.invoke("rig.hitbox_configure")) return fail(__LINE__);
        for (const int row : {1, 2}) {
            polygon_points_->list().setCurrentRow(row);
            if (!enter_number(polygon_point_->field(inspector::PointEditor::Axis::x), 6)) return fail(__LINE__);
        }
        const auto edited = project.object(a);
        if (!edited || std::get<BoundingBoxAttachmentDefinition>(edited->rig).vertices !=
            std::vector<Vector2>{{0, 0}, {6, 0}, {6, 2}, {0, 2}} ||
            !actions_.invoke("history.undo") || !actions_.invoke("history.undo") || project.object(a) != original ||
            !actions_.invoke("history.redo") || !actions_.invoke("history.redo") || project.object(a) != edited) return fail(__LINE__);
        viewport_.select_object(ids[2]);
        // The slot shows A, so the second box joins the skin under its own key and says so.
        if (!actions_.invoke("rig.attachment_hitbox") || !window_.statusBar()->currentMessage().contains("still shows A") ||
            !shape("B", {{0, 0}, {3, 0}, {0, 3}})) return fail(__LINE__);
        const auto b = viewport_.selected_object();
        viewport_.select_object(ids[3]);
        if (std::get<SkinDefinition>(project.object(ids[3])->rig).entries.size() != 2 || !actions_.invoke("rig.skin_configure")) return fail(__LINE__);
        refresh();
        skin_images_->list().setCurrentRow(1);
        if (!enter_skin_key("B")) return fail(__LINE__);
        const auto matches = [&](ObjectId expected, std::vector<Vector2> points, Vector2 minimum, Vector2 maximum) {
            viewport_.prepare_authoring_frame();
            const auto boxes = viewport_.evaluated_hitboxes();
            if (boxes.size() != 1 || boxes.front().id != expected || boxes.front().vertices != points ||
                boxes.front().bounds.minimum != minimum || boxes.front().bounds.maximum != maximum) {
                qWarning() << "Hitbox oracle mismatch, count" << boxes.size();
                return false;
            }
            return true;
        };
        if (!matches(a, {{10,20},{10,26},{8,26},{8,20}}, {8,20}, {10,26}) ||
            !viewport_.rendered_attachments().empty()) return fail(__LINE__);
        viewport_.select_object(a);
        if (!actions_.invoke("viewport.frame_selection")) return fail(__LINE__);
        QTemporaryDir directory;
        if (!directory.isValid()) return fail(__LINE__);
        const auto capture_color = [&](bool expected) {
            const auto path = directory.filePath("hitbox.png");
            auto captured = std::make_shared<bool>(false);
            QEventLoop wait;
            const QPointer<QEventLoop> loop(&wait);
            viewport_.capture(path, [captured, loop](bool ok) { *captured = ok; if (loop) loop->quit(); });
            QTimer::singleShot(2000, &wait, &QEventLoop::quit);
            if (!*captured) wait.exec();
            QFile file(path);
            if (!*captured || !file.open(QIODevice::ReadOnly)) return false;
            const auto bytes = file.readAll();
            const auto image = render::decode_png({reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                                  static_cast<std::size_t>(bytes.size())});
            if (!image) return false;
            std::size_t orange = 0;
            for (std::size_t i = 0; i < image->rgba.size(); i += 4)
                if (image->rgba[i] > 240 && image->rgba[i+1] > 180 && image->rgba[i+1] < 230 &&
                    image->rgba[i+2] > 90 && image->rgba[i+2] < 150) ++orange;
            qInfo() << "Selected hitbox framebuffer samples" << orange;
            return expected ? orange > 20 : orange == 0;
        };
        if (!capture_color(true)) return fail(__LINE__);
        const auto original_slot = project.object(ids[2]);
        const auto original_clip = project.object(ids[4]);
        if (!property_animation_->exercise_ffd_reopened_clip(ids[4], 24000) ||
            !matches(a, {{16,20},{16,26},{14,26},{14,20}}, {14,20}, {16,26})) return fail(__LINE__);
        viewport_.select_object(ids[2]);
        const auto before_key = project.revision();
        const auto before_history = project.history_usage();
        if (!actions_.invoke("rig.slot_attachment") || !choose_row("slot.key", "B") ||
            !matches(b, {{16,20},{16,23},{13,20}}, {13,20}, {16,23}) ||
            project.revision() != before_key || !actions_.invoke("animation.key_edited") ||
            project.revision() != before_key + 1 ||
            project.history_usage().undo_entries != before_history.undo_entries + 1 ||
            project.object(ids[2]) != original_slot) return fail(__LINE__);
        const auto keyed = project.object(ids[4]);
        if (!keyed || keyed == original_clip) return fail(__LINE__);
        const auto& tracks = std::get<AnimationDefinition>(keyed->rig).tracks;
        const auto track = std::ranges::find(tracks, AnimationChannel::attachment, &AnimationTrack::channel);
        if (track == tracks.end() || track->target != ids[2] || track->keys.size() != 1 ||
            track->keys.front().time != 24000 || track->keys.front().value != std::variant<double, std::string>{"B"} ||
            track->keys.front().interpolation != Interpolation::stepped ||
            !actions_.invoke("history.undo") || project.object(ids[4]) != original_clip ||
            !matches(a, {{16,20},{16,26},{14,26},{14,20}}, {14,20}, {16,26}) ||
            !actions_.invoke("history.redo") || project.object(ids[4]) != keyed ||
            !matches(b, {{16,20},{16,23},{13,20}}, {13,20}, {16,23})) return fail(__LINE__);
        if (!property_animation_->exercise_ffd_reopened_clip(ids[4], 0) ||
            !matches(a, {{10,20},{10,26},{8,26},{8,20}}, {8,20}, {10,26}) ||
            !property_animation_->exercise_ffd_reopened_clip(ids[4], 48000) ||
            !matches(b, {{22,20},{22,23},{19,20}}, {19,20}, {22,23})) return fail(__LINE__);
        const auto path = directory.filePath("Hitbox.dynamo");
        if (!viewport_.save_project(path) || !viewport_.open_project(path) ||
            viewport_.document().object(a) != edited || viewport_.document().object(ids[4]) != keyed ||
            !property_animation_->exercise_ffd_reopened_clip(ids[4], 48000) ||
            !matches(b, {{22,20},{22,23},{19,20}}, {19,20}, {22,23})) return fail(__LINE__);
        qInfo("Native bounding box polygon authoring, skin mapping, evaluated bounds, Metal overlay, attachment keys, history and reopen verified");
        return true;
    }

    bool exercise_point_attachment() {
        const auto fail = [](int line) { qWarning() << "Native point attachment failed" << line; return false; };
        if (animating_() && !actions_.invoke("animation.mode")) return fail(__LINE__);
        viewport_.new_project();
        viewport_.set_pose_mode(false);
        auto& project = viewport_.document();
        const auto ref = rig_transaction_ref;
        const auto fixture = project.execute(std::array<ProjectCommand, 3>{
            CreateObject{"Point rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Rotated parent", ref(0), {{0, -1, 1, 0}, {10, 20}}, {}, BoneDefinition{8}},
            CreateObject{"Marker slot", ref(1), {}, {}, SlotDefinition{}}});
        if (!fixture || fixture->created_objects.size() != 3) return fail(__LINE__);
        const auto ids = fixture->created_objects;
        viewport_.select_object(ids[2]);
        const auto history = project.history_usage();
        const auto revision = project.revision();
        if (!actions_.invoke("rig.attachment_point") || QApplication::activeModalWidget() || project.revision() != revision + 1 ||
            project.history_usage().undo_entries != history.undo_entries + 1) return fail(__LINE__);
        const auto id = viewport_.selected_object();
        const auto point = project.object(id);
        if (!point || point->name != "Point" || point->parent != ids[2] ||
            !std::holds_alternative<PointAttachmentDefinition>(point->rig) ||
            !actions_.invoke("history.undo") || project.object(id) ||
            !actions_.invoke("history.redo") || project.object(id) != point) return fail(__LINE__);
        viewport_.select_object(id);
        for (const auto& [field, value] : std::array{std::pair{0U, 2.}, std::pair{1U, 3.}, std::pair{5U, 90.}}) {
            refresh();
            if (!numeric_[field]->isEnabled()) return fail(__LINE__);
            numeric_[field]->setValue(value);
            QMetaObject::invokeMethod(numeric_[field], "editingFinished", Qt::DirectConnection);
        }
        const auto edited = project.object(id);
        const auto matches = [&](Vector2 world) {
            viewport_.prepare_authoring_frame();
            const auto evaluated = viewport_.evaluated_point(id);
            return evaluated && std::hypot(evaluated->translation.x - world.x, evaluated->translation.y - world.y) < 1e-8 &&
                std::abs(evaluated->linear.m00 + 1) < 1e-8 && std::abs(evaluated->linear.m10) < 1e-8 &&
                !std::ranges::contains(viewport_.rendered_attachments(), id);
        };
        if (!matches({7, 22})) return fail(__LINE__);
        if (!actions_.invoke("rig.point_coordinates") || !world_values_->text().contains("World X: 7") ||
            !world_values_->text().contains("World Y: 22")) return fail(__LINE__);
        const auto clip = project.execute(CreateObject{"Marker animation", {}, {}, {},
            AnimationDefinition{ids[0], 48000, 24, {}, {
                {ids[1], AnimationChannel::translation_x, {{1, 0, 0.}, {2, 48000, 8.}}}}}});
        if (!clip || !property_animation_) return fail(__LINE__);
        const auto clip_id = clip->created_objects.front();
        if (!property_animation_->exercise_ffd_reopened_clip(clip_id, 24000) || !matches({11, 22}) ||
            actions_.invoke("rig.attachment_point") || project.object(id) != edited ||
            !actions_.invoke("animation.mode")) return fail(__LINE__);
        QTemporaryDir saved;
        if (!saved.isValid()) return fail(__LINE__);
        const auto path = saved.filePath("Marker.dynamo");
        if (!viewport_.save_project(path) || !viewport_.open_project(path) ||
            viewport_.document().object(id) != edited || !matches({7, 22}) ||
            !property_animation_->exercise_ffd_reopened_clip(clip_id, 24000) || !matches({11, 22}))
            return fail(__LINE__);
        qInfo("Native point attachment creation, evaluated coordinates, history and reopen verified");
        return true;
    }

    bool exercise_stack_and_drive_inspector() {
        const auto fail = [](int line) { qWarning() << "Stack and drive Inspector smoke failed" << line; return false; };
        auto& project = viewport_.document();
        const auto assets = project.asset_ids();
        if (assets.empty()) return fail(__LINE__);
        const auto image = project.asset(assets.front());
        const auto rig = rig_transaction_ref(0), bone = rig_transaction_ref(1);
        const auto slot = rig_transaction_ref(2), mesh = rig_transaction_ref(3);
        MeshDefinition geometry;
        geometry.vertices = {{{2, 1}, {0, 0}, {0, 0}, {{bone, 1}}},
                             {{2, 2}, {24, 0}, {1, 0}, {{bone, 1}}},
                             {{2, 3}, {0, 24}, {0, 1}, {{bone, 1}}}};
        geometry.triangles = {{{3, 1}, {{{2, 1}, {2, 2}, {2, 3}}}}};
        geometry.bones = {{bone, {}}};
        geometry.stack = {{8, DeformerKind::affine, true, 0.5, {{}, {0, 8}}},
                          {9, DeformerKind::skinning, true, 1, {}}};
        const std::vector<ProjectCommand> fixture{
            CreateObject{"Inspector deformer rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Inspector deformer bone", rig, {}, {}, BoneDefinition{}},
            CreateObject{"Inspector deformer slot", bone, {}, {}, SlotDefinition{0, "mesh"}},
            CreateObject{"Inspector mesh", rig, {}, {}, geometry},
            CreateObject{"Inspector textured mesh", slot, {}, assets.front(), MeshAttachmentDefinition{mesh}},
            CreateObject{"Inspector skin", rig, {}, {}, SkinDefinition{true, {{slot, "mesh", rig_transaction_ref(4)}}}},
            CreateObject{"Inspector drive input", rig, {}, {}, ControlDefinition{}},
            CreateObject{"Inspector drive", rig, {}, {}, DriveDefinition{rig_transaction_ref(6), bone,
                AnimationChannel::translation_x, {{-1, 0}, {1, 0}}}},
            CreateObject{"Inspector stack strength", mesh, {}, {}, StackStrengthDefinition{8}},
            CreateObject{"Inspector FFD", mesh, {}, {}, FfdVertexDefinition{{2, 1}, {}}},
            CreateObject{"Inspector Warp", mesh, {}, {}, WarpDefinition{{{0, 0}, {24, 24}, 2, 2}}},
            CreateObject{"Inspector Warp point", rig_transaction_ref(10), {}, {}, WarpPointDefinition{0, 0, {}}}
        };
        const auto created = project.execute(fixture);
        if (!created) { qWarning().noquote() << QString::fromStdString(created.error().detail); return fail(__LINE__); }
        const auto& ids = created->created_objects;
        for (const auto& [index, title] : std::array{
                 std::pair{0U, "Skeleton"}, std::pair{1U, "Bone"}, std::pair{2U, "Slot"},
                 std::pair{3U, "Mesh"}, std::pair{4U, "Mesh Attachment"}, std::pair{5U, "Skin"},
                 std::pair{6U, "Rig Control"}, std::pair{7U, "Driven Parameter"},
                 std::pair{8U, "Stack Operation"}, std::pair{9U, "FFD Vertex"},
                 std::pair{10U, "Warp"}, std::pair{11U, "Warp Control Point"}}) {
            viewport_.select_object(ids[index]);
            refresh();
            if (inspector_context_->text() != QString::fromLatin1(title)) return fail(__LINE__);
        }
        viewport_.prepare_authoring_frame();
        const auto position = [&]() -> std::optional<Vector2> {
            viewport_.prepare_authoring_frame();
            const auto stages = viewport_.inspect_mesh_stages(ids[4]);
            if (!stages || stages->empty() || stages->back().positions.empty()) return std::nullopt;
            return stages->back().positions.front();
        };
        auto* label = window_.findChild<QLabel*>("dynamo.inspector.property-scrub");
        if (!label) return fail(__LINE__);
        const auto pointer = [&](QEvent::Type type, int dx, Qt::MouseButton button, Qt::MouseButtons held) {
            const auto at = label->rect().center() + QPoint(dx, 0);
            QMouseEvent event(type, at, label->mapToGlobal(at), button, held, {});
            QCoreApplication::sendEvent(label, &event);
        };
        const auto exercise = [&](std::vector<ObjectId> selected, const char* field, int dx, Vector2 delta) {
            const bool mixed = selected.size() > 1;
            viewport_.select_objects(std::move(selected));
            refresh();
            property_selector_->setCurrentText(QString::fromLatin1(field));
            const auto before = position();
            if (!before || property_selector_->currentText() != QString::fromLatin1(field) ||
                (mixed && property_number_->prefix().isEmpty())) return false;
            const auto rev = project.revision();
            const auto drag = [&] {
                pointer(QEvent::MouseButtonPress, 0, Qt::LeftButton, Qt::LeftButton);
                pointer(QEvent::MouseMove, dx, Qt::NoButton, Qt::LeftButton);
                const auto now = position();
                return property_scrub_ && now && *now == *before + delta && project.revision() == rev;
            };
            if (!drag()) return false;
            QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, {});
            QCoreApplication::sendEvent(label, &escape);
            if (position() != before || project.revision() != rev || !drag()) return false;
            pointer(QEvent::MouseButtonRelease, dx, Qt::LeftButton, {});
            const auto accepted = position();
            return accepted && *accepted == *before + delta && project.revision() == rev + 1 &&
                   project.undo() && position() == before && project.redo() && position() == accepted;
        };
        if (!exercise({ids[8]}, "Stack strength", 25, {0, 2})) return fail(__LINE__);
        if (!exercise({ids[7]}, "Driven output offset", 200, {2, 0})) return fail(__LINE__);
        auto additional = std::get<DriveDefinition>(project.object(ids[7])->rig);
        additional.offset = 0.5;
        const auto second_drive = project.execute(CreateObject{"Second Inspector drive", ids[0], {}, {}, additional});
        if (!second_drive) return fail(__LINE__);
        const auto second_drive_id = second_drive->created_objects.front();
        if (!exercise({ids[7], second_drive_id}, "Driven output offset", -100, {-0.5, 0}))
            return fail(__LINE__);
        const auto select_field = [&](ObjectId id, const char* text) {
            viewport_.select_object(id);
            refresh();
            property_selector_->setCurrentText(QString::fromLatin1(text));
            return property_selector_->currentText() == QString::fromLatin1(text);
        };
        const auto set_number = [&](double value) {
            property_number_->setValue(value);
            QMetaObject::invokeMethod(property_number_, "editingFinished", Qt::DirectConnection);
        };
        if (!select_field(ids[2], "Tint alpha")) return fail(__LINE__);
        set_number(0.625);
        const QDir root(QFileInfo(viewport_.project_path()).absolutePath());
        const QString new_image = "inspector-reassigned.png";
        if (!image || !QFile::copy(root.filePath(QString::fromStdString(image->path)), root.filePath(new_image)))
            return fail(__LINE__);
        const auto registration = project.execute(RegisterAsset{new_image.toStdString(), {}});
        if (!registration || !select_field(ids[4], "Image asset")) return fail(__LINE__);
        const auto new_asset = registration->created_assets.front();
        const auto asset_row = std::ranges::find(property_assets_, new_asset);
        if (asset_row == property_assets_.end()) return fail(__LINE__);
        QMetaObject::invokeMethod(property_choice_, "activated", Qt::DirectConnection,
                                  static_cast<int>(asset_row - property_assets_.begin()));
        if (project.object(ids[4])->asset != new_asset) return fail(__LINE__);
        if (!select_field(ids[6], "Control maximum")) return fail(__LINE__);
        const auto invalid_revision = project.revision();
        const auto valid_control = project.object(ids[6]);
        set_number(-2);
        if (project.revision() != invalid_revision || project.object(ids[6]) != valid_control) return fail(__LINE__);

        const auto constraint = project.execute(CreateObject{"Inspector fixture aim", ids[0], {}, {},
            ConstraintDefinition{ConstraintKind::aim, ids[1], {}, {}, {0, 30}}});
        if (!constraint || !select_field(constraint->created_objects.front(), "Constraint mix")) return fail(__LINE__);
        const auto constraint_id = constraint->created_objects.front();
        set_number(0.4);
        const auto linked = project.execute(CreateObject{"Inspector linked instance", {}, {}, {},
            CharacterDefinition{ids[0], {}, {}}});
        if (!linked) return fail(__LINE__);
        const auto linked_id = linked->created_objects.front();
        viewport_.preview_character(linked_id);
        viewport_.set_pose_mode(true);
        viewport_.select_object(ids[1]);
        if (!exercise_inherited_properties()) return fail(__LINE__);
        viewport_.set_pose_mode(false);
        viewport_.preview_character({});
        const auto clip = project.execute(CreateObject{"Inspector channel fixture", {}, {}, {},
            AnimationDefinition{.rig = ids[0], .duration = 48000}});
        if (!clip || !property_animation_) return fail(__LINE__);
        const auto clip_id = clip->created_objects.front();
        property_animation_->refresh();
        if (!actions_.invoke("animation.mode") || !select_field(ids[8], "Stack strength")) return fail(__LINE__);
        const auto before_keys = project.revision();
        set_number(0.25);
        if (project.revision() != before_keys || !select_field(ids[2], "Slot attachment key")) return fail(__LINE__);
        property_text_->setText("mesh");
        property_text_->setModified(true);
        QMetaObject::invokeMethod(property_text_, "editingFinished", Qt::DirectConnection);
        if (!select_field(ids[2], "Tint alpha")) return fail(__LINE__);
        set_number(0.5);
        struct ChannelEdit { ObjectId target; const char* property; AnimationChannel channel; double value; };
        const std::array channel_edits{
            ChannelEdit{ids[2], "Draw order", AnimationChannel::draw_order, 2},
            ChannelEdit{ids[6], "Control value", AnimationChannel::control_value, 0.75},
            ChannelEdit{ids[9], "FFD offset X", AnimationChannel::ffd_x, 2.0},
            ChannelEdit{ids[10], "Warp strength", AnimationChannel::warp_strength, 0.8},
            ChannelEdit{ids[11], "Warp offset Y", AnimationChannel::warp_point_y, 3.0},
        };
        for (const auto& edit : channel_edits) {
            if (!select_field(edit.target, edit.property)) return fail(__LINE__);
            set_number(edit.value);
            if (keyed_here_(edit.target, edit.channel)) return fail(__LINE__);
        }
        if (project.revision() != before_keys || !actions_.invoke("animation.key_edited") ||
            project.revision() != before_keys + 1) return fail(__LINE__);
        const auto clip_after = project.object(clip_id);
        // The key of one mesh point holds its whole mesh, with X and Y of every point.
        const auto shape_id = project.object(ids[9])->parent;
        const auto shape_vertices = std::get<MeshDefinition>(project.object(shape_id)->rig).vertices.size();
        const auto shape_tracks = !clip_after ? 0 : std::ranges::count_if(
            std::get<AnimationDefinition>(clip_after->rig).tracks, [&](const auto& track) {
                return (track.channel == AnimationChannel::ffd_x || track.channel == AnimationChannel::ffd_y) &&
                    project.object(track.target)->parent == shape_id && track.keys.size() == 1;
            });
        if (!clip_after || shape_tracks != static_cast<std::ptrdiff_t>(2 * shape_vertices) ||
            std::get<AnimationDefinition>(clip_after->rig).tracks.size() != 2 + channel_edits.size() + 2 * shape_vertices ||
            !std::ranges::all_of(channel_edits, [&](const auto& edit) {
                return keyed_here_(edit.target, edit.channel);
            }) ||
            !keyed_here_(ids[8], AnimationChannel::stack_strength) || !project.undo() || !project.redo() ||
            project.object(clip_id) != clip_after || !select_field(ids[8], "Stack strength") ||
            !property_value_label_->text().endsWith(QStringLiteral("◆"))) return fail(__LINE__);
        if (!actions_.invoke("animation.next_frame")) return fail(__LINE__);
        refresh();
        if (property_value_label_->text().endsWith(QStringLiteral("◆")) ||
            !actions_.invoke("animation.previous_frame")) return fail(__LINE__);
        refresh();
        if (!property_value_label_->text().endsWith(QStringLiteral("◆")) ||
            !actions_.invoke("animation.mode")) return fail(__LINE__);
        const auto slot_after = project.object(ids[2]);
        const auto constraint_after = project.object(constraint_id);
        const auto character_after = project.object(linked_id);
        const auto expected = position();
        const auto mesh_after = project.object(ids[3]);
        const auto drive_after = project.object(ids[7]);
        const auto second_drive_after = project.object(second_drive_id);
        const auto attachment_after = project.object(ids[4]);
        const auto path = viewport_.project_path();
        if (path.isEmpty() || !viewport_.save_project(path)) return fail(__LINE__);
        viewport_.new_project();
        if (!viewport_.open_project(path)) return fail(__LINE__);
        auto& reopened = viewport_.document();
        if (reopened.object(ids[3]) != mesh_after || reopened.object(ids[7]) != drive_after ||
            reopened.object(second_drive_id) != second_drive_after ||
            reopened.object(ids[4]) != attachment_after || reopened.asset(assets.front()) != image ||
            !reopened.asset(new_asset) || reopened.asset(new_asset)->path != new_image.toStdString() ||
            reopened.object(ids[2]) != slot_after || reopened.object(constraint_id) != constraint_after ||
            reopened.object(linked_id) != character_after || reopened.object(clip_id) != clip_after ||
            position() != expected) return fail(__LINE__);
        qInfo("Inspector stack and driven response verified evaluated mesh, cancel, history and native reopen");
        return true;
    }

    bool exercise_inspector() {
        auto& project = viewport_.document();
        const auto created = project.execute(CreateObject{"Inspector fixture"});
        if (!created) return false;
        const auto id = created->created_objects.front();
        viewport_.select_object(id);
        refresh();
        const auto row = items_.find(id);
        if (row == items_.end() || tree_->currentItem() != row->second || !name_->isEnabled())
            return false;
        const auto* original_row = row->second;
        name_->setText("Renamed fixture");
        QMetaObject::invokeMethod(name_, "editingFinished", Qt::DirectConnection);
        refresh();
        if (project.object(id)->name != "Renamed fixture" || items_.at(id) != original_row)
            return false;
        search_->setText("Renamed");
        if (original_row->isHidden()) return false;
        search_->setText("No such object");
        if (!original_row->isHidden()) return false;
        search_->clear();
        if (!project.undo() || project.object(id)->name != "Inspector fixture" ||
            !project.redo() || project.object(id)->name != "Renamed fixture")
            return false;
        refresh();
        const auto set_number = [&](std::size_t field, double value) {
            if (!numeric_[field]->isEnabled()) return false;
            const auto revision = project.revision();
            numeric_[field]->setValue(value);
            QMetaObject::invokeMethod(numeric_[field], "editingFinished", Qt::DirectConnection);
            refresh();
            return project.revision() == revision + 1;
        };
        if (!set_number(0, 12.75) || project.object(id)->local.translation.x != 12.75 ||
            !project.undo() || project.object(id)->local.translation.x != 0)
            return false;
        const std::array<ProjectCommand, 3> rig{
            CreateObject{"Inspector rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Inspector bone", rig_transaction_ref(0), {}, {}, BoneDefinition{10}},
            CreateObject{"Inspector aim", rig_transaction_ref(0), {}, {},
                ConstraintDefinition{ConstraintKind::aim, rig_transaction_ref(1), {}, {}, {15, 10}}}
        };
        const auto created_rig = project.execute(rig);
        if (!created_rig) return false;
        const auto bone = created_rig->created_objects[1], aim = created_rig->created_objects[2];
        viewport_.select_object(bone);
        refresh();
        if (!enter_row_number("bone.length", 13.5) || std::get<BoneDefinition>(project.object(bone)->rig).length != 13.5)
            return false;
        if (!choose_row("bone.inheritance", "Translation only") ||
            std::get<BoneDefinition>(project.object(bone)->rig).inheritance != Inheritance::translation_only)
            return false;
        viewport_.select_object(aim);
        refresh();
        qobject_cast<QCheckBox*>(row_editor("constraint.enabled"))->click();
        if (std::get<ConstraintDefinition>(project.object(aim)->rig).enabled || !project.undo())
            return false;
        refresh();
        if (!enter_row_number("constraint.mix", 0.45) || std::get<ConstraintDefinition>(project.object(aim)->rig).mix != 0.45 ||
            !project.undo() || std::get<ConstraintDefinition>(project.object(aim)->rig).mix != 1 ||
            !project.redo() || std::get<ConstraintDefinition>(project.object(aim)->rig).mix != 0.45)
            return false;
        const auto other = project.execute(CreateObject{"Inspector parent", created_rig->created_objects[0],
                                                          {{}, {10, 0}}, {}, BoneDefinition{}});
        if (!other) return false;
        const auto world_before = project.world_transform(bone);
        if (!begin_tree_move(bone) || !commit_tree_move(other->created_objects.front()) ||
            project.object(bone)->parent != other->created_objects.front() ||
            !world_before || project.world_transform(bone).value() != *world_before)
            return false;
        const auto unchanged = project.revision();
        if (!begin_tree_move(bone) || commit_tree_move(bone) || project.revision() != unchanged)
            return false;
        tree_move_.reset();
        const auto sibling = other->created_objects.front();
        if (!project.undo() || project.object(bone)->parent != created_rig->created_objects[0]) return false;
        refresh();
        tree_->parentWidget()->parentWidget()->show();
        tree_->expandAll();
        QCoreApplication::processEvents();
        tree_->scrollToItem(items_.at(bone));
        if (const auto handoff = qEnvironmentVariable("DYNAMO_HIERARCHY_DRAG_COORDINATES"); !handoff.isEmpty()) {
            if (!exercise_native_order(handoff, id, created_rig->created_objects[0], bone, sibling))
                return false;
            if (qEnvironmentVariable("DYNAMO_HIERARCHY_DRAG_CASE") == "stale-reopen") return true;
        }
        const auto click = [this](ObjectId object, Qt::KeyboardModifiers modifiers) {
            const auto point = tree_->visualItemRect(items_.at(object)).center();
            auto* surface = tree_->viewport();
            QMouseEvent press(QEvent::MouseButtonPress, point, surface->mapToGlobal(point),
                              Qt::LeftButton, Qt::LeftButton, modifiers);
            QMouseEvent release(QEvent::MouseButtonRelease, point, surface->mapToGlobal(point),
                                Qt::LeftButton, Qt::NoButton, modifiers);
            QCoreApplication::sendEvent(surface, &press);
            QCoreApplication::sendEvent(surface, &release);
        };
        click(bone, Qt::NoModifier);
        click(sibling, Qt::ControlModifier);
        if (viewport_.selected_objects().size() != 2) {
            qWarning() << "Hierarchy click selection size" << viewport_.selected_objects().size();
            return false;
        }
        refresh();
        auto* scrub_label = window_.findChild<QLabel*>("dynamo.transform-scrub.0");
        if (!scrub_label) return false;
        const auto scrub_revision = project.revision();
        const auto initial_x = numeric_[0]->value();
        const auto origin = scrub_label->rect().center();
        const auto send_scrub = [&](QEvent::Type type, QPoint offset, Qt::MouseButton button,
                                    Qt::MouseButtons held) {
            const auto point = origin + offset;
            QMouseEvent event(type, point, scrub_label->mapToGlobal(point), button, held, Qt::NoModifier);
            QCoreApplication::sendEvent(scrub_label, &event);
        };
        const auto preview_scrub = [&] {
            send_scrub(QEvent::MouseButtonPress, {}, Qt::LeftButton, Qt::LeftButton);
            send_scrub(QEvent::MouseMove, {8, 0}, Qt::NoButton, Qt::LeftButton);
            return project.revision() == scrub_revision && numeric_[0]->value() == initial_x + 8;
        };
        if (!preview_scrub()) {
            qWarning() << "Numeric preview failed" << numeric_[0]->value() << initial_x
                       << project.revision() << scrub_revision << numeric_scrub_.has_value();
            return false;
        }
        QKeyEvent cancel_scrub(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(scrub_label, &cancel_scrub);
        if (numeric_[0]->value() != initial_x || project.revision() != scrub_revision ||
            viewport_.selected_objects().size() != 2 || !preview_scrub()) {
            qWarning("Numeric cancellation failed"); return false;
        }
        send_scrub(QEvent::MouseButtonRelease, {8, 0}, Qt::LeftButton, Qt::NoButton);
        if (project.revision() != scrub_revision + 1 ||
            project.object(bone)->local.translation.x != initial_x + 8 ||
            project.object(sibling)->local.translation.x != initial_x + 8 ||
            !project.undo()) { qWarning("Numeric atomic commit failed"); return false; }
        refresh();
        qInfo("Numeric drag verified preview without mutation, Escape and one-step grouped commit");
        auto* length = dynamic_cast<PropertySpinBox*>(row_editor("bone.length"));
        if (!length || length->prefix().isEmpty() || name_->isEnabled()) {
            qWarning() << "Expected mixed bone length and disabled name";
            return false;
        }
        if (const auto capture = qEnvironmentVariable("DYNAMO_SELECTION_CAPTURE"); !capture.isEmpty()) {
            QCoreApplication::processEvents();
            auto* inspector_dock = window_.findChild<QDockWidget*>("inspector");
            inspector_dock->show();
            QCoreApplication::processEvents();
            if (!window_.grab().save(capture, "BMP")) return false;
        }
        std::array<double, 60> samples{};
        QElapsedTimer selection_timer;
        for (std::size_t i = 0; i < samples.size(); ++i) {
            selection_timer.start();
            if (i % 2 == 0) viewport_.select_object(bone);
            else viewport_.select_objects({sibling, bone});
            refresh();
            samples[i] = static_cast<double>(selection_timer.nsecsElapsed()) / 1e6;
        }
        std::ranges::sort(samples);
        qInfo().nospace() << "Selection and Inspector refresh (60 samples): median " << samples[29]
                          << " ms, P95 " << samples[56] << " ms, P99 " << samples[59] << " ms";
        const auto before_batch = project.revision();
        length->selectAll();
        auto* input = length->findChild<QLineEdit*>();
        QKeyEvent digit2(QEvent::KeyPress, Qt::Key_2, Qt::NoModifier, "2");
        QKeyEvent digit3(QEvent::KeyPress, Qt::Key_3, Qt::NoModifier, "3");
        QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(input, &digit2);
        QCoreApplication::sendEvent(input, &digit3);
        QCoreApplication::sendEvent(input, &enter);
        refresh();
        if (project.revision() != before_batch + 1 || !length->prefix().isEmpty() ||
            std::get<BoneDefinition>(project.object(bone)->rig).length != 23 ||
            std::get<BoneDefinition>(project.object(sibling)->rig).length != 23 ||
            !project.undo() || std::get<BoneDefinition>(project.object(bone)->rig).length != 13.5 ||
            std::get<BoneDefinition>(project.object(sibling)->rig).length == 23 ||
            !project.redo() || std::get<BoneDefinition>(project.object(sibling)->rig).length != 23)
            return false;
        viewport_.select_objects({sibling, bone});
        refresh();
        if (tree_->currentItem() != items_.at(sibling) || tree_->selectedItems().size() != 2)
            return false;
        if (!await_hierarchy_focus()) return false;
        search_->setFocus(Qt::OtherFocusReason);
        if (QApplication::focusWidget() != search_) return false;
        QKeyEvent while_searching(QEvent::KeyPress, Qt::Key_Up, input::primary_modifier() | Qt::ShiftModifier);
        QCoreApplication::sendEvent(search_, &while_searching);
        if (viewport_.selected_object() != sibling) return false;
        if (!await_hierarchy_focus()) {
            auto* focus = QApplication::focusWidget();
            qWarning() << "Hierarchy focus did not settle before Parent shortcut"
                       << (focus ? focus->metaObject()->className() : "none")
                       << tree_->hasFocus() << window_.isActiveWindow();
            return false;
        }
        QKeyEvent parent_key(QEvent::KeyPress, Qt::Key_Up, input::primary_modifier() | Qt::ShiftModifier);
        QCoreApplication::sendEvent(tree_, &parent_key);
        if (viewport_.selected_object() != created_rig->created_objects[0]) {
            auto* focus = QApplication::focusWidget();
            qWarning() << "Hierarchy Parent shortcut failed; focus:"
                       << (focus ? focus->metaObject()->className() : "none")
                       << "tree has focus:" << tree_->hasFocus()
                       << "window active:" << window_.isActiveWindow()
                       << "modal:" << QApplication::activeModalWidget()
                       << "selected:" << viewport_.selected_object().sequence;
            return false;
        }
        QKeyEvent child_key(QEvent::KeyPress, Qt::Key_Down, input::primary_modifier() | Qt::ShiftModifier);
        QCoreApplication::sendEvent(tree_, &child_key);
        if (viewport_.selected_object() != bone) { qWarning("Hierarchy Child shortcut failed"); return false; }
        const auto fail_navigation = [](int line) { qWarning() << "Hierarchy navigation workflow failed" << line; return false; };
        const auto send_tree_key = [&](int key, Qt::KeyboardModifiers modifiers = {}) {
            QKeyEvent event(QEvent::KeyPress, key, modifiers);
            QCoreApplication::sendEvent(tree_, &event);
        };
        send_tree_key(Qt::Key_Right, input::primary_modifier() | Qt::ShiftModifier);
        if (viewport_.selected_object() != aim && viewport_.selected_object() != sibling) return fail_navigation(__LINE__);
        send_tree_key(Qt::Key_Left, input::primary_modifier() | Qt::ShiftModifier);
        if (viewport_.selected_object() != bone) return fail_navigation(__LINE__);
        const auto before_rename = project.object(bone)->name;
        send_tree_key(Qt::Key_F2);
        if (!answer_row_name("Native hierarchy bone") || project.object(bone)->name != "Native hierarchy bone" ||
            !project.undo() || project.object(bone)->name != before_rename ||
            !project.redo() || project.object(bone)->name != "Native hierarchy bone" || !project.undo())
            return fail_navigation(__LINE__);
        if (!await_hierarchy_focus()) return fail_navigation(__LINE__);
        send_tree_key(Qt::Key_Return);
        if (!search_->hasFocus()) return fail_navigation(__LINE__);
        search_->setText("Inspector");
        QKeyEvent next_result(QEvent::KeyPress, Qt::Key_F3, Qt::NoModifier);
        QCoreApplication::sendEvent(search_, &next_result);
        if (viewport_.selected_object() == bone) return fail_navigation(__LINE__);
        QKeyEvent previous_result(QEvent::KeyPress, Qt::Key_F3, Qt::ShiftModifier);
        QCoreApplication::sendEvent(search_, &previous_result);
        if (viewport_.selected_object() != bone) return fail_navigation(__LINE__);
        QKeyEvent select_results(QEvent::KeyPress, Qt::Key_Return, input::primary_modifier());
        QCoreApplication::sendEvent(search_, &select_results);
        if (viewport_.selected_objects().size() < 3) return fail_navigation(__LINE__);
        const auto batch_rename = project.revision();
        if (!await_hierarchy_focus()) return fail_navigation(__LINE__);
        QTimer::singleShot(0, &window_, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            for (auto* editor : dialog->findChildren<QLineEdit*>()) {
                if (editor->accessibleName() == "Find name text") editor->setText("Inspector");
                if (editor->accessibleName() == "Replacement name text") editor->setText("Renamed");
            }
            if (auto* buttons = dialog->findChild<QDialogButtonBox*>()) buttons->button(QDialogButtonBox::Ok)->click();
        });
        send_tree_key(Qt::Key_F4);
        if (project.revision() != batch_rename + 1 || project.object(bone)->name != "Renamed bone" ||
            project.object(aim)->name != "Renamed aim" || !project.undo() ||
            project.object(bone)->name != before_rename) return fail_navigation(__LINE__);
        search_->clear();
        viewport_.select_object(bone);
        const auto slot = project.execute(CreateObject{"Inspector slot", bone, {}, {}, SlotDefinition{}});
        if (!slot) return fail_navigation(__LINE__);
        const auto slot_id = slot->created_objects.front();
        viewport_.select_object(slot_id);
        refresh();
        if (!set_number(4, 20) || std::get<SlotDefinition>(project.object(slot_id)->rig).order != 20 ||
            !project.undo() || std::get<SlotDefinition>(project.object(slot_id)->rig).order != 0)
            return fail_navigation(__LINE__);
        const auto second_slot = project.execute(CreateObject{"Inspector slot behind", sibling, {}, {}, SlotDefinition{}});
        if (!second_slot) return fail_navigation(__LINE__);
        const auto second_id = second_slot->created_objects.front();
        const auto rank_before = project.ordered_children(bone);
        const auto order_revision = project.revision();
        if (!actions_.invoke("rig.draw_order") || slot_order_->list().currentRow() != 1) return fail_navigation(__LINE__);
        slot_order_->up().click();
        if (project.revision() != order_revision + 1 ||
            std::get<SlotDefinition>(project.object(slot_id)->rig).order != 1 ||
            std::get<SlotDefinition>(project.object(second_id)->rig).order != 0 ||
            project.ordered_children(bone) != rank_before || !project.undo() || !project.redo() || !project.undo())
            return fail_navigation(__LINE__);
        // The clicked list button has the focus, and lists keep their own keys.
        if (!await_hierarchy_focus()) return fail_navigation(__LINE__);
        QKeyEvent order_key(QEvent::KeyPress, Qt::Key_Equal, {});
        QCoreApplication::sendEvent(&viewport_, &order_key);
        if (std::get<SlotDefinition>(project.object(slot_id)->rig).order != 1 || !project.undo())
            return fail_navigation(__LINE__);
        qInfo("Slot draw order verified through the Inspector, reference key and atomic history");
        const auto group_parent = project.execute(CreateObject{"Group parent", created_rig->created_objects[0],
                                                                 {{}, {13, 6}}, {}, BoneDefinition{}});
        if (!group_parent) return fail_navigation(__LINE__);
        const auto parent_id = group_parent->created_objects.front();
        const auto before_group = project.revision();
        const auto sibling_world = project.world_transform(sibling);
        const auto bone_world = project.world_transform(bone);
        viewport_.select_objects({sibling, bone});
        if (!begin_tree_move(bone)) return fail_navigation(__LINE__);
        viewport_.select_object(sibling);
        if (commit_tree_move(parent_id) || project.revision() != before_group) return false;
        viewport_.select_objects({sibling, bone});
        if (!sibling_world || !bone_world || !begin_tree_move(bone) || !commit_tree_move(parent_id) ||
            project.revision() != before_group + 1 || project.object(sibling)->parent != parent_id ||
            project.object(bone)->parent != parent_id)
            return false;
        const auto new_sibling = project.world_transform(sibling);
        const auto new_bone = project.world_transform(bone);
        if (!new_sibling || !new_bone || *new_sibling != *sibling_world || *new_bone != *bone_world ||
            !project.undo() || !project.redo() || project.object(bone)->parent != parent_id || !project.undo())
            return false;
        tree_move_.reset();
        const auto duplicate_revision = project.revision();
        auto* unaffected = items_.at(parent_id);
        if (!await_hierarchy_focus()) return false;
        QKeyEvent duplicate_key(QEvent::KeyPress, Qt::Key_D, input::primary_modifier(), "d");
        QCoreApplication::sendEvent(tree_, &duplicate_key);
        const auto copies = std::vector<ObjectId>(viewport_.selected_objects().begin(), viewport_.selected_objects().end());
        if (copies.size() != 2 || project.revision() != duplicate_revision + 1 ||
            copies[0] == bone || copies[1] == sibling || items_.at(parent_id) != unaffected ||
            std::ranges::count_if(copies, [&](ObjectId copy) { return !project.children(copy).empty(); }) != 2 ||
            !project.undo() || project.object(copies[0]) || !project.redo() || !project.object(copies[1]) ||
            !project.undo()) return false;
        viewport_.select_objects({sibling, bone});
        const auto visibility_revision = project.revision();
        if (!await_hierarchy_focus()) return false;
        QKeyEvent visibility_key(QEvent::KeyPress, Qt::Key_H, Qt::NoModifier, "h");
        QCoreApplication::sendEvent(tree_, &visibility_key);
        if (project.revision() != visibility_revision + 1 ||
            std::get<BoneDefinition>(project.object(bone)->rig).visible ||
            std::get<BoneDefinition>(project.object(sibling)->rig).visible || !project.undo())
            return false;
        const std::array<ProjectCommand, 2> deletable{CreateObject{"Bulk delete first"},
                                                      CreateObject{"Bulk delete second"}};
        const auto new_rows = project.execute(deletable);
        if (!new_rows) return false;
        viewport_.select_objects(new_rows->created_objects);
        const auto deletion_revision = project.revision();
        if (!actions_.invoke("selection.delete") || project.revision() != deletion_revision + 1 ||
            project.object(new_rows->created_objects[0]) || project.object(new_rows->created_objects[1]) ||
            !project.undo() || !project.object(new_rows->created_objects[0]) ||
            !project.object(new_rows->created_objects[1]))
            return false;
        const auto new_control = project.execute(CreateObject{"Test Rig Control", created_rig->created_objects[0],
                                                                {}, {}, ControlDefinition{}});
        if (!new_control) return false;
        const auto control_id = new_control->created_objects.front();
        refresh();
        if (controls_list_->count() != 1) return false;
        controls_list_->setCurrentRow(0);
        refresh();
        if (viewport_.selected_object() != control_id || tree_->currentItem() != items_.at(control_id) ||
            !inspector_->text().contains("Rig control")) return false;
        viewport_.select_object(bone);
        refresh();
        if (!controls_list_->selectedItems().isEmpty()) return false;
        qInfo("Hierarchy verified keyboard navigation, atomic group reparent, visibility, deletion and control selection");
        viewport_.select_object(aim);
        if (!actions_.invoke("animation.mode")) return false;
        refresh();
        const bool protected_setup = !name_->isEnabled() && !numeric_[3]->isEnabled();
        return actions_.invoke("animation.mode") && protected_setup;
    }

    bool exercise_large_hierarchy() {
        auto& project = viewport_.document();
        constexpr int count = 2048;
        const auto created_root = project.execute(CreateObject{"Scale fixture"});
        if (!created_root) return false;
        const auto root_id = created_root->created_objects.front();
        std::vector<ProjectCommand> fixture;
        fixture.reserve(count + 1);
        fixture.emplace_back(CreateObject{.name = "Destination", .parent = root_id});
        for (int i = 0; i < count; ++i)
            fixture.emplace_back(CreateObject{.name = "Row " + std::to_string(i), .parent = root_id});
        const auto created = project.execute(fixture);
        if (!created) { qWarning().noquote() << QString::fromStdString(created.error().detail); return false; }
        refresh();
        auto ids = created->created_objects;
        ids.insert(ids.begin(), root_id);
        auto* root = items_.at(ids[0]);
        auto* moved = items_.at(ids[2]);
        auto* untouched = items_.at(ids.back());
        const QPersistentModelIndex retained(tree_->model()->index(count, 0,
            tree_->model()->index(tree_->indexOfTopLevelItem(root), 0)));
        if (!retained.isValid()) { qWarning() << "Invalid initial hierarchy index" << root->childCount(); return false; }
        const auto child_branch = project.execute(CreateObject{"Nested branch", ids[2]});
        if (!child_branch) return false;
        const auto branch_id = child_branch->created_objects.front();
        if (!project.execute(CreateObject{"Nested leaf", branch_id})) return false;
        root->setExpanded(true);
        moved->setExpanded(true);
        items_.at(branch_id)->setExpanded(true);
        viewport_.select_object(ids[2]);
        refresh();
        QElapsedTimer timer;
        if (qEnvironmentVariableIsSet("DYNAMO_MEASURE_HIERARCHY_EXPANSION")) {
            std::array<qint64, 60> samples{};
            for (auto& elapsed : samples) {
                root->setExpanded(false);
                timer.start();
                root->setExpanded(true);
                tree_->doItemsLayout();
                elapsed = timer.nsecsElapsed();
                if (!root->isExpanded() || !retained.isValid() || items_.at(ids.back()) != untouched ||
                    !moved->isExpanded() || !items_.at(branch_id)->isExpanded())
                    return false;
            }
            std::ranges::sort(samples);
            qInfo() << "hierarchy_expand_ns" << count << samples.size()
                    << (samples[29] + samples[30]) / 2 << samples[56] << samples[59];
        }
        timer.start();
        const auto renamed = project.execute(RenameObject{ids[2], "Renamed scale row"});
        refresh();
        const auto rename_ms = static_cast<double>(timer.nsecsElapsed()) / 1e6;
        if (!renamed || !retained.isValid() || items_.at(ids.back()) != untouched ||
            items_.at(ids[2]) != moved || moved->text(0) != "Renamed scale row" ||
            viewport_.selected_object() != ids[2]) {
            qWarning() << "Hierarchy fixture mismatch" << retained.isValid()
                       << (items_.at(ids.back()) == untouched) << (items_.at(ids[2]) == moved)
                       << (moved->parent() == items_.at(ids[1])) << root->isExpanded()
                       << viewport_.selected_object().sequence << ids[2].sequence;
            return false;
        }
        timer.restart();
        const auto reparented = project.execute(ReparentObject{ids[2], ids[1], ReparentMode::preserve_world});
        if (!reparented) qWarning().noquote() << QString::fromStdString(reparented.error().detail);
        refresh();
        const auto reparent_ms = static_cast<double>(timer.nsecsElapsed()) / 1e6;
        if (!reparented || !retained.isValid() || items_.at(ids.back()) != untouched ||
            items_.at(ids[2]) != moved || moved->parent() != items_.at(ids[1]) || !root->isExpanded() ||
            !moved->isExpanded() || !items_.at(branch_id)->isExpanded() ||
            viewport_.selected_object() != ids[2]) {
            qWarning() << "Hierarchy fixture mismatch" << retained.isValid()
                       << (items_.at(ids.back()) == untouched) << (items_.at(ids[2]) == moved)
                       << (moved->parent() == items_.at(ids[1])) << root->isExpanded()
                       << viewport_.selected_object().sequence << ids[2].sequence;
            return false;
        }
        timer.restart();
        const auto extra = project.execute(CreateObject{"Inserted scale row", root_id});
        if (!extra) return false;
        refresh();
        const auto insertion_ms = static_cast<double>(timer.nsecsElapsed()) / 1e6;
        const auto extra_id = extra->created_objects.front();
        if (!items_.contains(extra_id) || !retained.isValid()) return false;
        search_->setText("Inserted scale");
        if (items_.at(extra_id)->isHidden() || !untouched->isHidden() || root->isHidden()) return false;
        kind_filter_->setCurrentText("Bone");
        if (!items_.at(extra_id)->isHidden()) return false;
        kind_filter_->setCurrentIndex(0);
        search_->clear();
        if (untouched->isHidden() || !root->isExpanded() || viewport_.selected_object() != ids[2]) return false;
        timer.restart();
        if (!project.execute(DeleteObject{extra_id})) return false;
        refresh();
        const auto removal_ms = static_cast<double>(timer.nsecsElapsed()) / 1e6;
        if (items_.contains(extra_id) || !retained.isValid() || !project.undo() ||
            !items_.contains(extra_id) || !project.redo() || items_.contains(extra_id) || !retained.isValid()) return false;
        qInfo() << "Hierarchy incremental insert/remove milliseconds" << insertion_ms << removal_ms;
        qInfo().noquote() << QString("Hierarchy %1 rows: rename %2 ms, reparent %3 ms; unaffected index retained")
            .arg(count).arg(rename_ms).arg(reparent_ms);
        const auto ordering = project.ordered_children(root_id);
        QTemporaryDir reopened;
        const auto path = reopened.filePath("hierarchy.dynamo");
        if (!reopened.isValid() || !viewport_.save_project(path) || !viewport_.open_project(path)) return false;
        refresh();
        if (viewport_.document().ordered_children(root_id) != ordering || !items_.contains(ids[2]) ||
            items_.at(ids[2])->parent() != items_.at(ids[1])) return false;
        qInfo("Hierarchy scale fixture preserved sibling order and parent IDs after save/reopen");
        return true;
    }

    [[nodiscard]] DeformInspector deform_inspector() {
        return {[this] {
                    refresh();
                    const auto record = viewport_.document().object(viewport_.selected_object());
                    if (!record) return;
                    reveal_field(std::holds_alternative<FfdVertexDefinition>(record->rig) ? "ffd.x"
                        : std::holds_alternative<WarpPointDefinition>(record->rig)
                            ? "warp_point.x"
                        : std::holds_alternative<StackStrengthDefinition>(record->rig) ? "stack.strength"
                        : std::holds_alternative<DriveDefinition>(record->rig) ? "drive.enabled"
                            : animating_() ? "warp.strength" : "warp.enabled");
                },
                [this] { reveal_list(*warp_targets_); },
                [this] {
                    refresh();
                    show_inspector();
                    warp_cell_toggle_->setChecked(true);
                    warp_cell_[0]->setFocus(Qt::ShortcutFocusReason);
                    scroll_to_focus();
                },
                [this] {
                    reveal_list(*deform_stages_);
                    select_deform_stage();
                },
                [this](bool stages) {
                    refresh();
                    show_inspector();
                    vertex_toggle_->setChecked(true);
                    refresh_mesh_vertex();
                    (stages ? static_cast<QWidget*>(vertex_stages_) : vertex_index_)->setFocus(Qt::ShortcutFocusReason);
                    scroll_to_focus();
                },
                [this] { reveal_strength_binding(); },
                [this] { reveal_character(CharacterPart::weights); },
                [this](ObjectId mesh) {
                    if (!open_character_weights(mesh))
                        window_.statusBar()->showMessage("This character does not show the selected mesh.", 5000);
                }};
    }

    /// Receives the context from the same selection and clip refresh that updates the Inspector.
    /// Reports after each change whether the project has no objects.
    void on_empty_project(std::function<void(bool)> callback) {
        empty_changed_ = std::move(callback);
        if (empty_changed_) empty_changed_(items_.empty());
    }
    void on_authoring_context(std::function<void(const QString&)> callback) {
        authoring_context_changed_ = std::move(callback);
        publish_authoring_context(animating_(), viewport_.authoring_pose(),
                                  property_animation_ ? property_animation_->hierarchy_clip() : nullptr);
    }
    void refresh_authoring_context() const {
        publish_authoring_context(animating_(), viewport_.authoring_pose(),
                                  property_animation_ ? property_animation_->hierarchy_clip() : nullptr);
    }

    void refresh() {
        auto& project = viewport_.document();
        const auto id = viewport_.selected_object();
        const QSignalBlocker blocked(tree_);
        if (project.id() != document_ || tree_session_ != viewport_.project_session()) {
            tree_session_ = viewport_.project_session();
            filter_expansion_.reset();
            document_ = project.id();
            subscription_ = project.subscribe([this](const ProjectChange& change) {
                if (change.document != document_ || change.previous_revision != revision_)
                    return;
                auto& document = viewport_.document();
                struct RowMove {
                    QTreeWidgetItem* item;
                    ObjectId destination;
                    std::vector<RowKey> expanded;
                };
                std::vector<RowMove> moves;
                std::map<ObjectId, ObjectRecord> insertions;
                std::set<ObjectId> removals;
                std::set<ObjectId> resequence;
                for (const auto& object : change.objects) {
                    if (object.kind == ChangeKind::deleted) {
                        if (!items_.contains(object.id)) return;
                        removals.insert(object.id);
                        continue;
                    }
                    const auto record = document.object(object.id);
                    if (!record) return;
                    if (object.kind == ChangeKind::created) {
                        insertions.emplace(object.id, *record);
                        continue;
                    }
                    if (!object.hierarchy_changed || object.presentation_only) continue;
                    const auto row = items_.find(object.id);
                    if (row == items_.end()) return;
                    const auto previous_parent = logical_parent(*row->second);
                    if (previous_parent == record->parent) continue;
                    resequence.insert(previous_parent);
                    resequence.insert(record->parent);
                    moves.push_back({row->second, record->parent, expanded_subtree(*row->second)});
                }
                for (const auto& move : moves)
                    if (removals.contains(move.destination) || (move.destination &&
                        !items_.contains(move.destination) && !insertions.contains(move.destination))) return;
                std::map<ObjectId, std::vector<ObjectId>> pending;
                std::vector<ObjectId> parents;
                for (const auto& [inserted, record] : insertions) {
                    if (removals.contains(record.parent) ||
                        (record.parent && !items_.contains(record.parent) && !insertions.contains(record.parent))) return;
                    if (!insertions.contains(record.parent)) parents.push_back(record.parent);
                    pending[record.parent].push_back(inserted);
                }
                std::ranges::sort(parents);
                parents.erase(std::unique(parents.begin(), parents.end()), parents.end());
                const QSignalBlocker blocked_updates(tree_);
                const int top = tree_->verticalScrollBar()->value();
                const auto* top_item = tree_->itemAt(0, 0);
                const auto anchor = top_item ? item_id(*top_item) : ObjectId{};
                for (const auto& move : moves) {
                    if (auto* parent = move.item->parent()) parent->removeChild(move.item);
                    else tree_->takeTopLevelItem(tree_->indexOfTopLevelItem(move.item));
                }
                std::vector<QTreeWidgetItem*> deleted_roots;
                for (const auto id : removals) {
                    auto* item = items_.at(id);
                    if (const auto parent = logical_parent(*item); !parent || !removals.contains(parent))
                        deleted_roots.push_back(item);
                    items_.erase(id);
                    if (const auto control = control_items_.find(id); control != control_items_.end()) {
                        const QSignalBlocker controls_block(controls_list_);
                        delete control->second;
                        control_items_.erase(control);
                    }
                }
                for (auto* item : deleted_roots) delete item;
                std::erase_if(folders_, [&](const auto& folder) { return removals.contains(folder.first.first); });
                for (std::size_t i = 0; i < parents.size(); ++i) {
                    const auto parent = parents[i];
                    const auto group = pending.find(parent);
                    if (group == pending.end()) continue;
                    for (const auto id : group->second) {
                        insert_hierarchy_row(insertions.at(id));
                        parents.push_back(id);
                    }
                    resequence.insert(parent);
                }
                for (const auto& move : moves) {
                    const auto moved = document.object(item_id(*move.item));
                    if (auto* container = moved ? row_container(*moved) : nullptr) container->addChild(move.item);
                    else tree_->addTopLevelItem(move.item);
                }
                for (const auto& move : moves) restore_expansion(move.expanded);
                for (const auto& object : change.objects) {
                    const auto item = items_.find(object.id);
                    const auto record = document.object(object.id);
                    if (record && object.presentation_only) resequence.insert(record->parent);
                    else if (item != items_.end() && record) {
                        update_row(*item->second, *record);
                        if (const auto control = control_items_.find(object.id); control != control_items_.end()) {
                            const QSignalBlocker block_controls(controls_list_);
                            set_control_label(*control->second, *record);
                        }
                    }
                }
                for (const auto id : resequence)
                    if (!id || items_.contains(id)) reorder_rows(id);
                if (!resequence.empty() || !insertions.empty() || !removals.empty()) finish_folders();
                update_row_notes();
                refresh_away();
                if (!resequence.empty() || !insertions.empty() || !removals.empty()) {
                    hierarchy_selection_dirty_ = true;
                    const auto row = items_.find(anchor);
                    bool visible = row != items_.end() && !row->second->isHidden();
                    if (visible)
                        for (auto* parent = row->second->parent(); parent; parent = parent->parent())
                            visible &= parent->isExpanded() && !parent->isHidden();
                    if (visible) tree_->scrollToItem(row->second, QAbstractItemView::PositionAtTop);
                    else tree_->verticalScrollBar()->setValue(top);
                }
                if (!resequence.empty()) inspected_revision_ = 0;
                revision_ = change.revision;
                if (filtering() || (short_list_rig_ && (!resequence.empty() || !insertions.empty() || !removals.empty()))) filter();
            });
            needs_rebuild_ = true;
        }
        const bool rebuilt = needs_rebuild_ || project.revision() != revision_;
        if (rebuilt) {
            std::vector<RowKey> expanded;
            const bool preserve_view = !needs_rebuild_;
            const auto top_position = tree_->verticalScrollBar()->value();
            if (preserve_view)
                for (QTreeWidgetItemIterator row(tree_); *row; ++row)
                    if ((*row)->isExpanded()) expanded.push_back(row_key(**row));
            images_expanded_ = preserve_view && images_folder() && images_folder()->isExpanded();
            tree_->clear();
            items_.clear();
            folders_.clear();
            std::vector<ObjectId> pending;
            const auto enqueue = [&](ObjectId parent) {
                const auto siblings = project.ordered_children(parent);
                pending.insert(pending.end(), siblings.rbegin(), siblings.rend());
            };
            enqueue({});
            while (!pending.empty()) {
                const auto key = pending.back();
                pending.pop_back();
                const auto record = project.object(key);
                if (!record) continue;
                auto* parent = row_container(*record);
                auto* item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(tree_);
                update_row(*item, *record);
                item->setData(0, Qt::UserRole, QVariant::fromValue<qulonglong>(record->id.scope));
                item->setData(0, Qt::UserRole + 1, QVariant::fromValue<qulonglong>(record->id.sequence));
                items_.emplace(key, item);
                enqueue(key);
            }
            finish_folders();
            update_row_notes();
            if (preserve_view) restore_expansion(expanded);
            else {
                tree_->expandToDepth(2);
                // A character opens with its bones in view.
                for (const auto& [key, folder] : folders_) folder->setExpanded(false);
                fold_single_images();
            }
            revision_ = project.revision();
            needs_rebuild_ = false;
            refresh_away();
            filter();
            if (preserve_view) tree_->verticalScrollBar()->setValue(top_position);
        }
        refresh_images(rebuilt);
        refresh_control_selection(project, rebuilt);
        refresh_tree_keys(rebuilt);
        update_short_list();
        follow_pointer();
        const auto animate = animating_();
        const auto stack_selection = viewport_.selected_stack_stage();
        const bool posed = viewport_.authoring_pose();
        const auto tick = viewport_.authoring_tick();
        const auto clip = animate && property_animation_ ? property_animation_->hierarchy_clip() : nullptr;
        const auto character = viewport_.previewed_character();
        const auto selected_ids = viewport_.selected_objects();
        const auto* track = clip && id == clip->id() ? property_animation_->current_channel(id) : nullptr;
        const auto channel = track ? std::optional{std::pair{track->target, track->channel}} : std::nullopt;
        const bool selection_changed = !std::ranges::equal(selected_ids, inspected_objects_);
        const bool context_changed = rebuilt || selection_changed || stack_selection != inspected_stage_ ||
            clip != inspector_clip_ || character != inspector_character_ ||
            inspector_animate_ != animate || inspector_pose_ != posed;
        if (!context_changed && !hierarchy_selection_dirty_ && inspected_revision_ == project.revision() &&
            channel == inspector_channel_ && (!animate || inspected_tick_ == tick)) {
            follow_displayed_transform();
            // The World switch, a posed parent and playback change the world position without a local change.
            if (displayed_world_positions() != published_positions_ || displayed_target() != published_target_)
                publish_transform_state();
            // The frame that shows an edit is drawn after the edit refreshed this panel.
            if (!world_values_->isHidden()) refresh_world_values();
            follow_mesh_vertex();
            // Another skin on the character shows other images under the same keys.
            if (!slot_section_->slots().empty() && viewport_.active_skin(slot_rig_) != slot_skin_) refresh_slot_section();
            return;
        }
        if (property_scrub_) {
            property_scrub_.reset();
            viewport_.preview_inspector_values({});
        }
        if (numeric_scrub_) {
            numeric_scrub_.reset();
            viewport_.finish_numeric_transform(false);
        }
        const QScopedValueRollback updating(refreshing_, true);
        const bool refresh_layout = context_changed || property_revision_ != project.revision();
        inspected_stage_ = stack_selection;
        inspector_clip_ = clip;
        inspector_channel_ = channel;
        inspector_character_ = character;
        inspector_pose_ = posed;
        inspector_animate_ = animate;
        inspected_tick_ = tick;
        if (rebuilt || hierarchy_selection_dirty_ || selection_changed) {
            hierarchy_selection_dirty_ = false;
            follow_selected_image(selected_ids);
            tree_->clearSelection();
            // A row that the short list leaves out must not open its parents.
            const auto current = items_.find(id);
            const bool listed = current != items_.end() && (filtering() || in_short_list(*current->second));
            tree_->setCurrentItem(listed ? current->second : nullptr, 0, QItemSelectionModel::NoUpdate);
            for (const auto selected_id : selected_ids)
                if (const auto row = items_.find(selected_id); row != items_.end())
                    row->second->setSelected(true);
            if (std::exchange(restore_full_scroll_, false)) tree_->verticalScrollBar()->setValue(full_list_scroll_);
        }
        update_selection_visibility();
        inspected_objects_.assign(selected_ids.begin(), selected_ids.end());
        property_revision_ = project.revision();
        property_session_ = viewport_.project_session();
        if (context_changed) {
            for (auto* rows : row_groups()) rows->set_problem({});
            shape_problem_->hide();
        }
        if (refresh_layout) {
            if (empty_changed_) empty_changed_(items_.empty());
            publish_authoring_context(animate, posed, clip);
            auto scopes = QStringList{};
            if (!animate) {
                if (posed && character) scopes.append(rig_edit_scope(character));
                else scopes = rig_edit_scopes(selected_ids);
            }
            const auto scope = scopes.join(QStringLiteral("\n"));
            inspector_edit_scope_->setText(scope);
            inspector_edit_scope_->setVisible(!scope.isEmpty());
            viewport_.set_edit_scope_status(scopes.join(QStringLiteral("  •  ")));
            inspector_local_selection_ = std::ranges::all_of(inspected_objects_, [&](ObjectId object) {
                return project.object(object).has_value();
            });
            refresh_properties(animate, posed);
        } else {
            // Playhead moves, staged keys and rejected edits change values without a new revision.
            refresh_constraint_details();
            refresh_world_values();
            follow_mesh_vertex();
            refresh_slot_values();
            if (property_rows_shown_)
                for (auto* rows : row_groups()) rows->refresh();
            display_property();
        }
        refresh_key_state(animate);
        if (inspected_objects_.size() > 1) {
            refresh_multiple(project, animate);
            if (refresh_layout) update_inspector_sections(nullptr);
            inspected_ = id;
            inspected_revision_ = project.revision();
            inspector_animate_ = animate;
            publish_transform_state();
            return;
        }
        inspected_ = id;
        inspected_revision_ = project.revision();
        inspector_animate_ = animate;
        const auto record = viewport_.inspector_source(id);
        const bool local_record = inspector_local_selection_;
        name_->setEnabled(local_record && !animate && !posed);
        name_->setText(record ? QString::fromStdString(record->name) : QString{});
        for (std::size_t i = 0; i < numeric_.size(); ++i) {
            const QSignalBlocker block(numeric_[i]);
            const auto value = record ? displayed_property(*record, i, animate || posed) : std::nullopt;
            numeric_[i]->setEnabled(local_record && value && *value >= numeric_[i]->minimum() &&
                                    *value <= numeric_[i]->maximum());
            numeric_[i]->setPrefix({});
            numeric_[i]->setSpecialValueText(value ? QString{} : QStringLiteral("—"));
            numeric_[i]->setValue(value.value_or(numeric_[i]->minimum()));
            displayed_numbers_[i] = numeric_[i]->value();
            numeric_[i]->clear_modified();
        }
        if (record) {
            QString description;
            if (const auto* motion = std::get_if<AnimationDefinition>(&record->rig)) {
                description = QStringLiteral("%1 s · %2 fps · %3 channels")
                    .arg(static_cast<double>(motion->duration) / 48000, 0, 'f', 2)
                    .arg(motion->frames_per_second).arg(motion->tracks.size());
                if (clip && clip->id() == id) description.prepend(QStringLiteral("Active clip\n"));
                if (track) {
                    const auto target = project.object(track->target);
                    description += QStringLiteral("\n%1 · %2 · %3 keys")
                        .arg(target ? QString::fromStdString(target->name) : QString{},
                             QString::fromLatin1(animation_channel_info(track->channel).label))
                        .arg(track->keys.size());
                    if (keyed_here_(track->target, track->channel)) description += QStringLiteral(" ◆");
                }
            }

            if (stack_selection && stack_selection->mesh == record->id)
                description += QStringLiteral("\nDeformer stage %1").arg(stack_selection->operation);
            if (const auto* control = std::get_if<ControlDefinition>(&record->rig))
                description += QStringLiteral("\nRig control %1 %2").arg(control->value).arg(QString::fromStdString(control->unit));
            if (const auto link = std::get_if<CharacterDefinition>(&record->rig)) {
                const auto source = project.object(link->skeleton);
                description +=
                    QStringLiteral("\n%1 · %2\nBone overrides: %3 · Artwork/offset: %4 · Weight meshes: %5")
                        .arg(link->external ? QStringLiteral("Pinned external rig") : QStringLiteral("Linked master rig"),
                             source ? QString::fromStdString(source->name) : QStringLiteral("Rig %1").arg(link->skeleton.sequence))
                        .arg(link->bones.size()).arg(link->regions.size()).arg(link->mesh_weights.size());
                const auto revision = link->external ? std::optional{link->external->revision} : project.rig_revision(link->skeleton);
                if (revision) description += QStringLiteral("\nRig revision %1").arg(*revision);
                if (link->external) description += QStringLiteral("\n") + external_source_summary(*record);
            }
            auto owner = record;
            while (owner && owner->parent && !std::holds_alternative<SkeletonDefinition>(owner->rig))
                owner = project.object(owner->parent);
            if (owner && std::holds_alternative<SkeletonDefinition>(owner->rig)) {
                const auto dependents = project.rig_dependents(owner->id).size();
                const auto revision = project.rig_revision(owner->id);
                // The revision only matters to the characters that use the rig.
                if (revision && dependents)
                    description.prepend(QStringLiteral("Master rig revision %1").arg(*revision) + linked_character_note(dependents) +
                                        QStringLiteral("\n\n"));
            }
            if (const auto scope = project.object(character); scope && character != record->id)
                description.prepend(QStringLiteral("%1 · %2\n")
                    .arg(posed && !animate ? QStringLiteral("Character overrides") : QStringLiteral("Preview character"),
                         QString::fromStdString(scope->name)));
            inspector_->setText(description.trimmed());
        } else
            inspector_->setText("Select an object to inspect its properties.");
        if (refresh_layout) update_inspector_sections(record ? &*record : nullptr);
        publish_transform_state();
    }

  private:
    bool measure_context_inspector(ObjectId rig, ObjectId control) {
        std::vector<ProjectCommand> commands;
        for (int i = 0; i < 24; ++i)
            commands.emplace_back(CreateObject{"Inspector sample " + std::to_string(i), rig,
                {{}, {static_cast<double>(i), 0}}, {}, BoneDefinition{}});
        const auto group = viewport_.document().execute(commands);
        if (!group) return false;
        std::array<qint64, 60> refresh_times{}, preview_times{};
        QElapsedTimer timer;
        auto* label = scrub_labels_[0];
        const auto send = [&](QEvent::Type type, int dx, Qt::MouseButton button, Qt::MouseButtons buttons) {
            const auto point = label->rect().center() + QPoint(dx, 0);
            QMouseEvent event(type, point, label->mapToGlobal(point), button, buttons, {});
            QCoreApplication::sendEvent(label, &event);
        };
        const auto revision = viewport_.document().revision();
        for (std::size_t i = 0; i < refresh_times.size(); ++i) {
            viewport_.select_object(control);
            refresh();
            viewport_.select_objects(group->created_objects);
            timer.start();
            refresh();
            refresh_times[i] = timer.nsecsElapsed();
            send(QEvent::MouseButtonPress, 0, Qt::LeftButton, Qt::LeftButton);
            if (!numeric_scrub_) return false;
            timer.start();
            send(QEvent::MouseMove, 5, Qt::NoButton, Qt::LeftButton);
            preview_times[i] = timer.nsecsElapsed();
            QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, {});
            QCoreApplication::sendEvent(label, &escape);
            if (numeric_scrub_ || viewport_.document().revision() != revision) return false;
        }
        const auto report = [](const char* label_text, auto samples) {
            std::ranges::sort(samples);
            qInfo("%s (24 selected bones, 60 samples): median %.4f ms, P95 %.4f ms, P99 %.4f ms", label_text,
                  static_cast<double>(samples[29]) / 1e6, static_cast<double>(samples[56]) / 1e6,
                  static_cast<double>(samples[59]) / 1e6);
        };
        report("Contextual Inspector refresh", refresh_times);
        report("Numeric drag preview", preview_times);
        return true;
    }

    void update_inspector_sections(const ObjectRecord* record) {
        static constexpr std::array titles{
            "Object", "Skeleton", "Bone", "Slot", "Region Attachment", "Skin", "Constraint",
            "Linked Character", "Animation Clip", "Mesh", "Mesh Attachment", "FFD Vertex",
            "Warp", "Warp Control Point", "Rig Control", "Driven Parameter", "Stack Operation", "Point Attachment", "Reference Image", "Bounding Box Attachment", "Clipping Attachment", "Bézier Path"};
        const auto* image = record ? std::get_if<ReferenceImageDefinition>(&record->rig) : nullptr;
        const bool loose = image && image->loose;
        const auto context = inspected_objects_.size() > 1 ? QStringLiteral("Shared Properties") :
            loose ? QStringLiteral("Loose Image") :
            record ? QString::fromUtf8(titles.at(record->rig.index())) : QStringLiteral("Properties");
        const auto title = inspected_stage_ ? QStringLiteral("Deformation Stack") : context;
        inspector_context_->setText(title);
        inspector_context_->setVisible(record || !inspected_objects_.empty());
        property_group_->setTitle(inspector_animate_ ? "Keyable Properties" : "Setup Properties");
        property_group_->setAccessibleName(title);
        name_->setVisible(record != nullptr);
        transform_group_->setTitle(inspector_animate_ || inspector_pose_ ? "Pose Transform" : "Setup Transform");
        bool transforms = false;
        bool contextual = property_selector_->count() > 0;
        for (std::size_t i = 0; i < numeric_.size(); ++i) {
            const bool applicable = numeric_[i]->isEnabled();
            if (transform_field(i)) {
                transform_fields_->setRowVisible(numeric_[i], applicable);
                transforms |= applicable;
            } else {
                property_fields_->setRowVisible(numeric_[i], applicable);
                contextual |= applicable;
            }
        }
        transform_group_->setVisible(transforms);
        property_fields_->setRowVisible(property_selector_, property_selector_->count() > 0);
        property_fields_->setRowVisible(property_input_, property_selector_->count() > 0);
        property_fields_->setRowVisible(property_reset_, property_reset_->isEnabled());
        if (property_rows_shown_) {
            // The rows show the same fields in place.
            property_fields_->setRowVisible(property_selector_, false);
            property_fields_->setRowVisible(property_input_, false);
            property_fields_->setRowVisible(property_reset_, false);
            property_fields_->setRowVisible(numeric_[2], false);
            property_fields_->setRowVisible(numeric_[3], false);
            property_fields_->setRowVisible(numeric_[4], false);
            contextual = false;
        }
        property_group_->setVisible(contextual || !key_edited_->isHidden());
    }

    const inspector::Property* active_property() const {
        const auto index = property_selector_->currentIndex();
        if (index < 0) return nullptr;
        return &inspector::properties().at(static_cast<std::size_t>(property_selector_->currentData().toInt()));
    }
    struct StackProperty {
        ObjectId mesh, binding;
        std::uint64_t operation{};
        double strength{};
    };
    std::optional<StackProperty> stack_property(const ObjectRecord& record, bool find_binding) const {
        StackProperty result;
        if (const auto* binding = std::get_if<StackStrengthDefinition>(&record.rig)) {
            result.mesh = record.parent;
            result.binding = record.id;
            result.operation = binding->operation;
        } else if (const auto stage = viewport_.selected_stack_stage(); stage && stage->mesh == record.id) {
            result.mesh = stage->mesh;
            result.operation = stage->operation;
        } else return std::nullopt;
        const auto owner = viewport_.document().object(result.mesh);
        const auto* mesh = owner ? std::get_if<MeshDefinition>(&owner->rig) : nullptr;
        if (!mesh) return std::nullopt;
        const auto op = std::ranges::find(mesh->stack, result.operation, &DeformerOperation::id);
        if (op == mesh->stack.end() || op->kind == DeformerKind::skinning) return std::nullopt;
        result.strength = op->strength;
        if (!result.binding && find_binding) {
            for (const auto id : viewport_.document().children(result.mesh)) {
                const auto child = viewport_.document().object(id);
                const auto* binding = child ? std::get_if<StackStrengthDefinition>(&child->rig) : nullptr;
                if (binding && binding->operation == result.operation) { result.binding = id; break; }
            }
        }
        return result;
    }
    std::optional<inspector::Value> read_property(const inspector::Property& field, const ObjectRecord& record) const {
        if (!field.stack_owner) {
            if (field.id == "constraint.local") {
                const auto* constraint = std::get_if<ConstraintDefinition>(&record.rig);
                if (!constraint || constraint->kind != ConstraintKind::transform) return std::nullopt;
            }
            if (field.channel && !animation_target_matches(*field.channel, record.rig)) return std::nullopt;
            return field.read(record);
        }
        const auto stack = stack_property(record, animating_());
        if (stack && (!animating_() || stack->binding)) return stack->strength;
        return std::nullopt;
    }
    void refresh_properties(bool animate, bool posed) {
        const auto previous = property_selector_->currentData();
        const QSignalBlocker block(property_selector_);
        property_selector_->clear();
        std::vector<ObjectRecord> records;
        records.reserve(inspected_objects_.size());
        for (const auto id : inspected_objects_)
            if (auto record = viewport_.inspector_source(id)) records.push_back(std::move(*record));
        if (!records.empty() && records.size() == inspected_objects_.size()) {
            const auto& fields = inspector::properties();
            for (std::size_t i = 0; i < fields.size(); ++i)
                if (!fields[i].rows_only && property_applies(fields[i], records, animate, posed))
                    property_selector_->addItem(fields[i].label, static_cast<int>(i));
        }
        if (const auto index = property_selector_->findData(previous); index >= 0)
            property_selector_->setCurrentIndex(index);
        row_options_.clear();
        // Every group refreshes, so a previous type's rows hide.
        property_rows_shown_ = false;
        for (auto* rows : row_groups()) property_rows_shown_ |= rows->refresh();
        refresh_slot_section();
        refresh_slot_order();
        refresh_bone_constraints();
        refresh_constraint();
        refresh_sequence_frames();
        refresh_deform();
        refresh_skin();
        refresh_shape();
        refresh_character();
        display_property();
    }
    bool property_applies(const inspector::Property& field, std::span<const ObjectRecord> records, bool animate,
                          bool posed) const {
        if (animate && (!field.channel || !property_animation_)) return false;
        if (!animate && !posed && viewport_.previewed_character() && field.id.startsWith("constraint.")) return false;
        const bool uv = field.id.startsWith("mesh_attachment.uv_");
        if (uv && viewport_.previewed_character()) {
            // A linked character replaces the texture mapping of its own rig. A pinned one cannot.
            const auto character = uv_character();
            if (!character) return false;
            const auto skeleton = std::get<CharacterDefinition>(character->rig).skeleton;
            if (!std::ranges::all_of(records, [&](const auto& record) { return skeleton_owner(record.id) == skeleton; }))
                return false;
        }
        if (posed && !animate && !uv && field.id != "bone.length" && field.id != "constraint.mix" &&
            field.id != "constraint.bend" && field.id != "control.value") return false;
        return std::ranges::all_of(records, [&](const auto& record) {
            if (!read_property(field, record)) return false;
            if (!animate) return true;
            const auto target = field.stack_owner ? stack_property(record, true)->binding : record.id;
            return property_animation_->can_edit_inspector_channel(target, *field.channel);
        });
    }

    // Bone and slot sections. Their rows replace the matching dialogs.
    void build_property_rows(QWidget& parent, QVBoxLayout& layout) {
        static constexpr inspector::RowSpec bone[] = {
            {"bone.length", "Length"}, {"bone.inheritance", "Inheritance"}, {"bone.visible", "Visible"}};
        static constexpr inspector::SectionSpec bone_sections[] = {{"Bone", bone}};
        bone_rows_ = make_property_rows("bone", bone_sections, parent);
        layout.addWidget(bone_rows_);
        build_bone_constraints(parent, layout);
        static constexpr inspector::RowSpec slot[] = {
            {"slot.parent", "Bone"}, {"slot.key", "Image"}, {"slot.blend", "Blend"}, {"slot.visible", "Visible"},
            {"slot.order", "Draw order"}, {"slot.tint", "Tint"}};
        static constexpr inspector::RowSpec color[] = {
            {"slot.red", "Tint red"}, {"slot.green", "Tint green"}, {"slot.blue", "Tint blue"},
            {"slot.alpha", "Tint alpha"}, {"slot.secondary_red", "Secondary red"},
            {"slot.secondary_green", "Secondary green"}, {"slot.secondary_blue", "Secondary blue"}};
        static constexpr inspector::SectionSpec sections[] = {{"Slot", slot}, {"Color", color}};
        slot_rows_ = make_property_rows("slot", sections, parent);
        layout.addWidget(slot_rows_);
        build_constraint_rows(parent, layout);
        build_image_rows(parent, layout);
        build_slot_order(parent, layout);
        build_deform_rows(parent, layout);
        build_skin_rows(parent, layout);
        build_shape_rows(parent, layout);
        build_character_sections(parent, layout);
    }
    std::array<inspector::PropertyRows*, 7> row_groups() const {
        return {bone_rows_, slot_rows_, constraint_rows_, image_rows_, deform_rows_, skin_rows_, shape_rows_};
    }
    // Warps, FFD vertices and the order in which a mesh is deformed.
    void build_deform_rows(QWidget& parent, QVBoxLayout& layout) {
        static constexpr inspector::RowSpec warp[] = {{"warp.enabled", "Enabled"}, {"warp.strength", "Strength", true}};
        static constexpr inspector::RowSpec grid[] = {
            {"warp.columns", "Columns"}, {"warp.rows", "Rows"}, {"warp.interpolation", "Interpolation"},
            {"warp.min_x", "Minimum X"}, {"warp.min_y", "Minimum Y"}, {"warp.max_x", "Maximum X"}, {"warp.max_y", "Maximum Y"}};
        static constexpr inspector::RowSpec point[] = {
            {"warp_point.column", "Column"}, {"warp_point.row", "Row"}, {"warp_point.x", "Offset X"}, {"warp_point.y", "Offset Y"}};
        static constexpr inspector::RowSpec ffd[] = {{"ffd.x", "Offset X"}, {"ffd.y", "Offset Y"}};
        static constexpr inspector::RowSpec stage[] = {{"stack.strength", "Strength", true}};
        static constexpr inspector::RowSpec drive[] = {
            {"drive.enabled", "Enabled"}, {"drive.combination", "Contribution"}, {"drive.interpolation", "Interpolation"},
            {"drive.scale", "Scale"}, {"drive.offset", "Output offset"}};
        static constexpr inspector::SectionSpec sections[] = {
            {"Warp", warp}, {"Grid", grid}, {"Warp point", point}, {"FFD point", ffd}, {"Stage", stage},
            {"Driven parameter", drive}};
        deform_rows_ = make_property_rows("deform", sections, parent);
        layout.addWidget(deform_rows_);
        response_ = new inspector::ResponseEditor(
            [this](std::vector<ResponseKey> keys) {
                const auto record = inspected_drive();
                if (!record || !inspector_current()) return;
                auto edited = std::get<DriveDefinition>(record->rig);
                edited.response = std::move(keys);
                if (RigDefinition{edited} != record->rig) submit_deform(*record, std::move(edited));
            }, [this](const QString& problem) { show_deform_problem(problem); }, &parent);
        layout.addWidget(response_);
        warp_targets_ = new inspector::OrderedList("dynamo.inspector.warp.targets",
            {.title = "Other meshes", .add = "Add mesh", .item = "mesh",
             .hint = "This warp also deforms these meshes.", .unique = true, .ordered = false},
            [this](std::vector<inspector::Value> meshes) {
                const auto record = inspected_warp();
                if (!record || !inspector_current()) return;
                auto edited = std::get<WarpDefinition>(record->rig);
                edited.additional_meshes.clear();
                for (const auto& mesh : meshes) edited.additional_meshes.push_back(std::get<ObjectId>(mesh));
                submit_deform(*record, std::move(edited));
            }, &parent);
        layout.addWidget(warp_targets_);
        build_warp_cell(parent, layout);
        deform_stages_ = new inspector::OrderedList("dynamo.inspector.deform.stages",
            {.title = "Deform", .add = "Add affine", .item = "stage",
             .hint = "The mesh is deformed in this order. Skinning stays last. Turn a stage off to skip it.",
             .create = [this] { add_affine_stage(); },
             .movable = [this](int row, int distance) {
                 // Skinning stays last.
                 const auto last = deform_stages_->list().count() - 1;
                 return row != last && row + distance != last;
             },
             .removable = [this](int row) {
                 const auto mesh = inspected_mesh();
                 return mesh && deform_stack(*mesh).at(static_cast<std::size_t>(row)).kind == DeformerKind::affine;
             }},
            [this](std::vector<inspector::Value> order) {
                edit_deform_stack([&](auto& stack) { stack = reordered(stack, order); });
            }, &parent);
        layout.addWidget(deform_stages_);
        auto* fields = new QWidget;
        stage_form_ = new QFormLayout(fields);
        stage_form_->setContentsMargins(0, 0, 0, 0);
        stage_form_->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
        deform_stages_->append(*fields);
        stage_enabled_ = new QCheckBox;
        stage_enabled_->setObjectName("dynamo.inspector.deform.enabled");
        stage_enabled_->setAccessibleName("Stage enabled");
        stage_enabled_->setFocusPolicy(Qt::StrongFocus);
        stage_form_->addRow("Enabled", stage_enabled_);
        stage_strength_ = new PropertySpinBox;
        stage_strength_->setObjectName("dynamo.inspector.deform.strength");
        stage_strength_->setAccessibleName("Stage strength");
        stage_strength_->setKeyboardTracking(false);
        stage_strength_->setProperty("dynamo.localInput", true);
        stage_strength_->setDecimals(10);
        stage_strength_->setRange(0, 1);
        stage_strength_->setSingleStep(0.05);
        stage_strength_->setMinimumWidth(56);
        stage_strength_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        stage_strength_->setFocusPolicy(Qt::StrongFocus);
        inspector::guard_wheel(*stage_strength_);
        stage_form_->addRow("Strength", stage_strength_);
        using Axis = inspector::PointEditor::Axis;
        static constexpr std::array affine{"Basis X", "Basis Y", "Move"};
        for (std::size_t i = 0; i < affine.size(); ++i) {
            stage_affine_[i] = new inspector::PointEditor("dynamo.inspector.deform." + QString(affine[i]).toLower().replace(' ', '-'),
                affine[i], [this, i](Axis axis, double value) {
                    edit_deform_stage([&](DeformerOperation& stage) {
                        auto& m = stage.affine.linear;
                        auto& t = stage.affine.translation;
                        const bool x = axis == Axis::x;
                        // Each basis row holds what one local axis turns into.
                        (i == 0 ? (x ? m.m00 : m.m10) : i == 1 ? (x ? m.m01 : m.m11) : (x ? t.x : t.y)) = value;
                    });
                }, nullptr);
            stage_form_->addRow(affine[i], stage_affine_[i]);
        }
        stage_edit_ = new QPushButton;
        stage_edit_->setObjectName("dynamo.inspector.deform.edit");
        stage_edit_->setFocusPolicy(Qt::StrongFocus);
        stage_form_->addRow(stage_edit_);
        QObject::connect(stage_edit_, &QPushButton::clicked, &connection_context_, [this] {
            if (!inspector_current()) return;
            select_deform_stage();
            const auto action = stage_edit_->property("actionId").toString();
            if (!actions_.invoke(action) || action != "mesh.create_warp") return;
            // A new grid opens at once, as a new mesh does with its points.
            viewport_.prepare_authoring_frame();
            actions_.refresh_availability();
            static_cast<void>(actions_.invoke("mesh.viewport_warp"));
        });
        stage_bind_ = new QPushButton("Animate strength");
        stage_bind_->setObjectName("dynamo.inspector.deform.bind");
        stage_bind_->setToolTip("Lets clips key the strength of this stage.");
        stage_bind_->setFocusPolicy(Qt::StrongFocus);
        stage_form_->addRow(stage_bind_);
        QWidget* last = &deform_stages_->remove();
        for (QWidget* next : std::initializer_list<QWidget*>{stage_enabled_, stage_strength_,
                 &stage_affine_[0]->field(Axis::x), &stage_affine_[0]->field(Axis::y), &stage_affine_[1]->field(Axis::x),
                 &stage_affine_[1]->field(Axis::y), &stage_affine_[2]->field(Axis::x), &stage_affine_[2]->field(Axis::y),
                 stage_edit_, stage_bind_}) {
            QWidget::setTabOrder(last, next);
            last = next;
        }
        QObject::connect(&deform_stages_->list(), &QListWidget::currentRowChanged, &connection_context_, [this] {
            show_deform_stage();
            select_deform_stage();
        });
        QObject::connect(stage_enabled_, &QCheckBox::clicked, &connection_context_, [this](bool enabled) {
            edit_deform_stage([enabled](DeformerOperation& stage) { stage.enabled = enabled; });
        });
        QObject::connect(stage_strength_, &QDoubleSpinBox::editingFinished, &connection_context_, [this] {
            if (stage_strength_->value() == stage_strength_shown_) return;
            stage_strength_shown_ = stage_strength_->value();
            edit_deform_stage([this](DeformerOperation& stage) { stage.strength = stage_strength_->value(); });
        });
        QObject::connect(stage_bind_, &QPushButton::clicked, &connection_context_, [this] { bind_stage_strength(); });
        build_mesh_vertex(parent, layout);
    }
    /// The exact values of one mesh vertex and its position after each deformation stage.
    void build_mesh_vertex(QWidget& parent, QVBoxLayout& layout) {
        vertices_ = new QWidget(&parent);
        vertices_->setObjectName("dynamo.inspector.mesh.vertex");
        auto* column = new QVBoxLayout(vertices_);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(4);
        auto* body = new QWidget(vertices_);
        vertex_toggle_ = inspector::section_toggle("Vertex", *body, *vertices_);
        column->addWidget(vertex_toggle_);
        column->addWidget(body);
        auto* form = new QFormLayout(body);
        form->setContentsMargins(12, 0, 0, 2);
        form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
        vertex_index_ = new inspector::PropertySpinBox;
        vertex_index_->setObjectName("dynamo.inspector.mesh.vertex.number");
        vertex_index_->setAccessibleName("Vertex number");
        vertex_index_->setToolTip("The vertex that these fields show. A vertex selected in the viewport appears here.");
        vertex_index_->setProperty("dynamo.localInput", true);
        vertex_index_->setDecimals(0);
        vertex_index_->setMinimumWidth(56);
        vertex_index_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        vertex_index_->setFocusPolicy(Qt::StrongFocus);
        inspector::guard_wheel(*vertex_index_);
        form->addRow("Vertex", vertex_index_);
        QObject::connect(vertex_index_, &QDoubleSpinBox::valueChanged, &connection_context_, [this] {
            const auto mesh = shown_mesh();
            const auto* vertex = mesh ? mesh_vertex(*mesh) : nullptr;
            if (!vertex) return;
            shown_vertex_ = vertex->id;
            viewport_.select_mesh_vertex(mesh->id, vertex->id);
            refresh_mesh_vertex();
        });
        using Axis = inspector::PointEditor::Axis;
        const auto point = [&](const char* name, const QString& label, bool uv) {
            auto* editor = new inspector::PointEditor(name, label, [this, uv](Axis axis, double value) {
                const auto mesh = inspected_mesh();
                const auto* vertex = mesh ? mesh_vertex(*mesh) : nullptr;
                if (!vertex || !inspector_current()) return;
                auto changed = uv ? vertex->uv : vertex->position;
                (axis == Axis::x ? changed.x : changed.y) = value;
                MeshVertexEdit edit{vertex->id};
                (uv ? edit.uv : edit.position) = changed;
                submit_deform({EditMeshVertices{mesh->id, std::get<MeshDefinition>(mesh->rig).topology_revision, {edit}}});
            }, nullptr);
            form->addRow(uv ? "U, V" : "X, Y", editor);
            return editor;
        };
        vertex_position_ = point("dynamo.inspector.mesh.vertex.position", "Vertex", false);
        vertex_uv_ = point("dynamo.inspector.mesh.vertex.uv", "Texture", true);
        vertex_ffd_ = new QPushButton("Add mesh point");
        vertex_ffd_->setObjectName("dynamo.inspector.mesh.vertex.ffd");
        vertex_ffd_->setFocusPolicy(Qt::StrongFocus);
        form->addRow(vertex_ffd_);
        QObject::connect(vertex_ffd_, &QPushButton::clicked, &connection_context_, [this] { open_vertex_ffd(); });
        vertex_stages_ = new QLabel;
        vertex_stages_->setObjectName("dynamo.inspector.mesh.vertex.stages");
        vertex_stages_->setAccessibleName("Vertex position after each deformation stage");
        vertex_stages_->setToolTip("The position after each stage in the current pose.");
        vertex_stages_->setTextFormat(Qt::PlainText);
        vertex_stages_->setWordWrap(true);
        vertex_stages_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        vertex_stages_->setProperty("dynamo.localInput", true);
        vertex_stages_->setFocusPolicy(Qt::StrongFocus);
        form->addRow(vertex_stages_);
        QObject::connect(vertex_toggle_, &QToolButton::toggled, &connection_context_, [this] { show_vertex_stages(); });
        // Most edits happen in the viewport, so the exact values start closed.
        vertex_toggle_->setChecked(false);
        vertices_->hide();
        layout.addWidget(vertices_);
    }
    /// The mesh of the one inspected mesh or mesh attachment, in setup and while animating.
    std::optional<ObjectRecord> shown_mesh() const {
        if (inspected_objects_.size() != 1) return std::nullopt;
        auto record = viewport_.document().object(inspected_objects_.front());
        if (const auto* attachment = record ? std::get_if<MeshAttachmentDefinition>(&record->rig) : nullptr)
            record = viewport_.document().object(attachment->mesh);
        return record && std::holds_alternative<MeshDefinition>(record->rig) ? std::move(record) : std::nullopt;
    }
    std::size_t vertex_row() const { return static_cast<std::size_t>(std::max(1., vertex_index_->value())) - 1; }
    const MeshVertex* mesh_vertex(const ObjectRecord& mesh) const {
        const auto& vertices = std::get<MeshDefinition>(mesh.rig).vertices;
        return vertex_row() < vertices.size() ? &vertices[vertex_row()] : nullptr;
    }
    ObjectId ffd_point_at(ObjectId mesh, MeshVertexId vertex) const {
        for (const auto id : viewport_.document().children(mesh)) {
            const auto child = viewport_.document().object(id);
            const auto* point = child ? std::get_if<FfdVertexDefinition>(&child->rig) : nullptr;
            if (point && point->vertex == vertex) return id;
        }
        return {};
    }
    void refresh_mesh_vertex() {
        const auto mesh = shown_mesh();
        const bool filled = mesh && !std::get<MeshDefinition>(mesh->rig).vertices.empty();
        vertices_->setVisible(filled);
        if (!filled) return;
        const auto& vertices = std::get<MeshDefinition>(mesh->rig).vertices;
        // Another mesh starts at its first vertex. Topology edits keep the same vertex.
        if (std::exchange(vertex_mesh_, mesh->id) != mesh->id) shown_vertex_ = vertices.front().id;
        if (const auto selected = viewport_.selected_mesh_vertex(mesh->id)) shown_vertex_ = *selected;
        auto found = std::ranges::find(vertices, shown_vertex_, &MeshVertex::id);
        if (found == vertices.end()) found = vertices.begin() + static_cast<std::ptrdiff_t>(
            std::min(vertex_row(), vertices.size() - 1));
        shown_vertex_ = found->id;
        const QSignalBlocker blocked(vertex_index_);
        vertex_index_->setRange(1, static_cast<double>(vertices.size()));
        vertex_index_->setSuffix(QStringLiteral(" of %1").arg(vertices.size()));
        vertex_index_->setValue(static_cast<double>(found - vertices.begin()) + 1);
        const bool setup = rig_setup(mesh->id);
        vertex_position_->set(found->position);
        vertex_uv_->set(found->uv);
        vertex_position_->setEnabled(setup);
        vertex_uv_->setEnabled(setup);
        const bool bound = static_cast<bool>(ffd_point_at(mesh->id, found->id));
        vertex_ffd_->setText(bound || !setup ? "Select mesh point" : "Add mesh point");
        vertex_ffd_->setEnabled(bound || setup);
        vertex_ffd_->setToolTip(bound ? "Selects the point that moves this vertex."
            : setup ? "Adds a point that moves this vertex and can be animated."
                    : "This vertex has not moved yet. Drag it on the character to move it.");
        show_vertex_stages();
    }
    /// Follows a vertex picked in the viewport and the current pose.
    void follow_mesh_vertex() {
        if (!vertex_stages_->isVisible()) return;
        const auto selected = viewport_.selected_mesh_vertex(vertex_mesh_);
        if (selected && *selected != shown_vertex_) refresh_mesh_vertex();
        else show_vertex_stages();
    }
    void show_vertex_stages() {
        if (!vertex_stages_->isVisible()) return;
        const auto row = vertex_row();
        // Reading the stages evaluates the rig, so an unchanged pose keeps the shown text.
        const auto shown = std::tuple{viewport_.project_session(), viewport_.pose_generation(), inspected_objects_.front(), row};
        if (vertex_stages_shown_ == shown) return;
        vertex_stages_shown_ = shown;
        const auto stages = viewport_.inspect_mesh_stages(inspected_objects_.front());
        QStringList lines;
        if (stages) for (const auto& stage : *stages) {
            if (row >= stage.positions.size()) continue;
            const auto point = stage.positions[row];
            lines.push_back(QStringLiteral("%1%2: %3, %4").arg(stage_name(stage.kind),
                stage.enabled ? QString{} : QStringLiteral(" (off)")).arg(point.x, 0, 'g', 8).arg(point.y, 0, 'g', 8));
        }
        const auto text = lines.isEmpty() ? QStringLiteral("Not shown in the current pose.")
                                          : QStringLiteral("After each stage\n") + lines.join('\n');
        // Setting the same text would drop a selection that is about to be copied.
        if (vertex_stages_->text() != text) vertex_stages_->setText(text);
    }
    /// Selects the FFD point of the shown vertex. Adds it first when the vertex has none.
    void open_vertex_ffd() {
        const auto mesh = shown_mesh();
        const auto* vertex = mesh ? mesh_vertex(*mesh) : nullptr;
        if (!vertex || !inspector_current()) return;
        const auto id = vertex->id;
        if (!ffd_point_at(mesh->id, id) && rig_setup(mesh->id))
            submit_deform(std::vector<ProjectCommand>{
                CreateObject{"FFD Vertex", mesh->id, {}, {}, FfdVertexDefinition{id, {}}}});
        if (const auto point = ffd_point_at(mesh->id, id)) {
            viewport_.select_object(point);
            reveal_field("ffd.x");
        }
    }
    /// A warp point keeps its cell for good, so the cell is chosen before the point exists.
    void build_warp_cell(QWidget& parent, QVBoxLayout& layout) {
        warp_cells_ = new QWidget(&parent);
        warp_cells_->setObjectName("dynamo.inspector.warp.cell");
        auto* column = new QVBoxLayout(warp_cells_);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(4);
        auto* body = new QWidget(warp_cells_);
        warp_cell_toggle_ = inspector::section_toggle("Grid points", *body, *warp_cells_);
        column->addWidget(warp_cell_toggle_);
        column->addWidget(body);
        auto* form = new QFormLayout(body);
        form->setContentsMargins(12, 0, 0, 2);
        form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
        static constexpr std::array names{"Column", "Row"};
        for (std::size_t i = 0; i < warp_cell_.size(); ++i) {
            auto* number = warp_cell_[i] = new inspector::PropertySpinBox;
            number->setObjectName("dynamo.inspector.warp.cell." + QString(names[i]).toLower());
            number->setAccessibleName("Grid point " + QString(names[i]).toLower());
            number->setProperty("dynamo.localInput", true);
            number->setDecimals(0);
            number->setMinimumWidth(56);
            number->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            number->setFocusPolicy(Qt::StrongFocus);
            inspector::guard_wheel(*number);
            form->addRow(names[i], number);
            QObject::connect(number, &QDoubleSpinBox::valueChanged, &connection_context_, [this] { show_warp_cell(); });
        }
        auto* grid = new QPushButton("Edit grid on the character");
        grid->setObjectName("dynamo.inspector.warp.edit");
        grid->setFocusPolicy(Qt::StrongFocus);
        column->insertWidget(0, grid);
        QObject::connect(grid, &QPushButton::clicked, &connection_context_, [this] {
            if (inspector_current()) static_cast<void>(actions_.invoke("mesh.viewport_warp"));
        });
        warp_cell_open_ = new QPushButton("Add point");
        warp_cell_open_->setObjectName("dynamo.inspector.warp.cell.open");
        warp_cell_open_->setFocusPolicy(Qt::StrongFocus);
        form->addRow(warp_cell_open_);
        QObject::connect(warp_cell_open_, &QPushButton::clicked, &connection_context_, [this] { open_warp_cell(); });
        layout.addWidget(warp_cells_);
    }
    /// The one inspected warp, on a mesh or inside another warp.
    std::optional<ObjectRecord> gridded_warp() const {
        if (inspected_objects_.size() != 1) return std::nullopt;
        auto record = viewport_.document().object(inspected_objects_.front());
        return record && std::holds_alternative<WarpDefinition>(record->rig) ? std::move(record) : std::nullopt;
    }
    /// The point that already uses a cell of the warp.
    ObjectId warp_point_at(ObjectId warp, std::uint32_t column, std::uint32_t row) const {
        for (const auto id : viewport_.document().children(warp)) {
            const auto child = viewport_.document().object(id);
            const auto* point = child ? std::get_if<WarpPointDefinition>(&child->rig) : nullptr;
            if (point && point->column == column && point->row == row) return id;
        }
        return {};
    }
    std::array<std::uint32_t, 2> warp_cell() const {
        return {static_cast<std::uint32_t>(warp_cell_[0]->value()), static_cast<std::uint32_t>(warp_cell_[1]->value())};
    }
    void refresh_warp_cell() {
        const auto warp = gridded_warp();
        warp_cells_->setVisible(warp.has_value());
        const bool other = std::exchange(shown_warp_, warp ? warp->id : ObjectId{}) != shown_warp_;
        if (!warp) return;
        const auto& grid = std::get<WarpDefinition>(warp->rig).grid;
        {
            const QSignalBlocker column(warp_cell_[0]), row(warp_cell_[1]);
            warp_cell_[0]->setRange(0, grid.columns - 1);
            warp_cell_[1]->setRange(0, grid.rows - 1);
            if (other) {
                // A newly shown warp starts at its first free cell.
                std::set<std::pair<std::uint32_t, std::uint32_t>> used;
                for (const auto id : viewport_.document().children(warp->id)) {
                    const auto child = viewport_.document().object(id);
                    if (const auto* point = child ? std::get_if<WarpPointDefinition>(&child->rig) : nullptr)
                        used.emplace(point->row, point->column);
                }
                std::uint32_t cell = 0;
                const auto cells = grid.columns * grid.rows;
                while (cell < cells && used.contains({cell / grid.columns, cell % grid.columns})) ++cell;
                if (cell == cells) cell = 0;
                warp_cell_[0]->setValue(cell % grid.columns);
                warp_cell_[1]->setValue(cell / grid.columns);
            }
        }
        show_warp_cell();
    }
    void show_warp_cell() {
        const auto [column, row] = warp_cell();
        const bool exists = shown_warp_ && warp_point_at(shown_warp_, column, row);
        const bool setup = shown_warp_ && rig_setup(shown_warp_);
        warp_cell_open_->setText(exists || !setup ? "Select point" : "Add point");
        warp_cell_open_->setEnabled(exists || setup);
        warp_cell_open_->setToolTip(exists ? "Selects the point of this cell."
            : setup ? "Adds a point that bends the grid here." : "This cell has no point. Add points in the Mesh tab.");
    }
    /// Selects the point of the chosen cell. Adds it first when the cell is free.
    void open_warp_cell() {
        const auto warp = gridded_warp();
        if (!warp || !inspector_current()) return;
        const auto [column, row] = warp_cell();
        if (!warp_point_at(warp->id, column, row) && rig_setup(warp->id))
            submit_deform(std::vector<ProjectCommand>{
                CreateObject{"Warp Control Point", warp->id, {}, {}, WarpPointDefinition{column, row, {}}}});
        if (const auto point = warp_point_at(warp->id, column, row)) {
            viewport_.select_object(point);
            reveal_field("warp_point.x");
        }
    }
    /// Setup of the rig that owns `id`. An embedded linked character shows the same rig, so it may stay previewed.
    bool rig_setup(ObjectId id) const {
        if (animating_() || viewport_.authoring_pose()) return false;
        const auto character = viewport_.document().object(viewport_.previewed_character());
        const auto* link = character ? std::get_if<CharacterDefinition>(&character->rig) : nullptr;
        return !viewport_.previewed_character() || (link && !link->external && link->skeleton == skeleton_owner(id));
    }
    /// The one inspected warp that belongs directly to a mesh. Only such a warp can deform other meshes.
    std::optional<ObjectRecord> inspected_warp() const {
        if (inspected_objects_.size() != 1) return std::nullopt;
        auto record = viewport_.document().object(inspected_objects_.front());
        if (!record || !std::holds_alternative<WarpDefinition>(record->rig) || !rig_setup(record->id)) return std::nullopt;
        const auto parent = viewport_.document().object(record->parent);
        return parent && std::holds_alternative<MeshDefinition>(parent->rig) ? std::move(record) : std::nullopt;
    }
    /// The one inspected driven parameter while its rig can be edited.
    std::optional<ObjectRecord> inspected_drive() const {
        if (inspected_objects_.size() != 1) return std::nullopt;
        auto record = viewport_.document().object(inspected_objects_.front());
        return record && std::holds_alternative<DriveDefinition>(record->rig) && rig_setup(record->id) ? std::move(record)
                                                                                                      : std::nullopt;
    }
    void refresh_drive() {
        const auto record = inspected_drive();
        response_->setVisible(record.has_value());
        const bool other = std::exchange(shown_drive_, record ? record->id : ObjectId{}) != shown_drive_;
        if (!record) return;
        const auto& drive = std::get<DriveDefinition>(record->rig);
        const auto name = [&](ObjectId id) {
            const auto object = viewport_.document().object(id);
            return object ? rig_item_name(*object) : QStringLiteral("Missing object");
        };
        response_->set(drive, QStringLiteral("%1 drives %2 · %3").arg(name(drive.source), name(drive.target),
            QString::fromLatin1(animation_channel_info(drive.property).label)), other);
    }
    /// The mesh of the one inspected mesh or mesh attachment while its rig can be edited.
    std::optional<ObjectRecord> inspected_mesh() const {
        if (inspected_objects_.size() != 1) return std::nullopt;
        auto record = viewport_.document().object(inspected_objects_.front());
        if (const auto* attachment = record ? std::get_if<MeshAttachmentDefinition>(&record->rig) : nullptr)
            record = viewport_.document().object(attachment->mesh);
        return record && std::holds_alternative<MeshDefinition>(record->rig) && rig_setup(record->id)
            ? std::move(record) : std::nullopt;
    }
    /// A mesh without its own stack uses these stages. The first edit stores them.
    static std::vector<DeformerOperation> deform_stack(const ObjectRecord& mesh) {
        auto stack = std::get<MeshDefinition>(mesh.rig).stack;
        if (stack.empty())
            stack = {{1, DeformerKind::ffd, true, 1, {}}, {2, DeformerKind::warp, true, 1, {}},
                     {3, DeformerKind::skinning, true, 1, {}}};
        return stack;
    }
    bool strength_bound(ObjectId mesh, std::uint64_t operation) const {
        return std::ranges::any_of(viewport_.document().children(mesh), [&](ObjectId id) {
            const auto child = viewport_.document().object(id);
            const auto* binding = child ? std::get_if<StackStrengthDefinition>(&child->rig) : nullptr;
            return binding && binding->operation == operation;
        });
    }
    static QString stage_name(DeformerKind kind) {
        static constexpr std::array names{"FFD", "Warp", "Affine", "Skinning"};
        return QString::fromLatin1(names.at(static_cast<std::size_t>(kind)));
    }
    void refresh_deform() {
        const auto warp = inspected_warp();
        std::vector<inspector::OrderedList::Entry> choices, targets;
        if (warp) {
            for (const auto& mesh : rig_records<MeshDefinition>(skeleton_owner(warp->id)))
                if (mesh.id != warp->parent) choices.emplace_back(rig_item_name(mesh), mesh.id);
            for (const auto id : std::get<WarpDefinition>(warp->rig).additional_meshes)
                if (const auto mesh = viewport_.document().object(id)) targets.emplace_back(rig_item_name(*mesh), id);
        }
        refresh_warp_cell();
        refresh_drive();
        refresh_mesh_vertex();
        warp_targets_->setVisible(warp && !choices.empty());
        if (warp) warp_targets_->set(std::move(choices), std::move(targets));
        const auto mesh = inspected_mesh();
        deform_stages_->setVisible(mesh.has_value());
        if (!mesh) return;
        const auto stack = deform_stack(*mesh);
        std::vector<inspector::OrderedList::Entry> stages;
        for (const auto& stage : stack)
            stages.emplace_back(QStringLiteral("%1 · %2%3").arg(stage_name(stage.kind)).arg(stage.strength, 0, 'g', 6)
                .arg(stage.enabled ? QString{} : QStringLiteral(" · off")), static_cast<int>(stages.size()));
        const bool other = std::exchange(shown_mesh_, mesh->id) != mesh->id;
        deform_stages_->set({}, std::move(stages));
        // Another command or panel may have chosen the stage.
        const auto selected = viewport_.selected_stack_stage();
        const auto found = selected && selected->mesh == mesh->id
            ? std::ranges::find_if(stack, [&](const auto& stage) {
                  return selected->implicit_kind ? stage.kind == *selected->implicit_kind : stage.id == selected->operation;
              }) : stack.end();
        if (found != stack.end() || other) {
            const QSignalBlocker blocked(deform_stages_->list());
            deform_stages_->list().setCurrentRow(found == stack.end() ? 0 : static_cast<int>(found - stack.begin()));
        }
        deform_stages_->refresh_buttons();
        show_deform_stage();
    }
    void show_deform_stage() {
        const auto mesh = inspected_mesh();
        if (!mesh) return;
        const auto stack = deform_stack(*mesh);
        const auto row = current_row(*deform_stages_);
        if (row >= stack.size()) return;
        const auto& stage = stack[row];
        const bool editable = stage.kind != DeformerKind::skinning;
        const QSignalBlocker enabled(stage_enabled_), strength(stage_strength_);
        stage_enabled_->setEnabled(editable);
        stage_enabled_->setChecked(stage.enabled);
        stage_strength_->setEnabled(editable);
        stage_strength_->setValue(stage.strength);
        stage_strength_shown_ = stage_strength_->value();
        stage_strength_->clear_modified();
        const auto& m = stage.affine.linear;
        const std::array values{Vector2{m.m00, m.m10}, Vector2{m.m01, m.m11}, stage.affine.translation};
        for (std::size_t i = 0; i < stage_affine_.size(); ++i) {
            stage_affine_[i]->set(values[i]);
            stage_form_->setRowVisible(stage_affine_[i], stage.kind == DeformerKind::affine);
        }
        const bool warp = stage.kind == DeformerKind::warp;
        const bool with_warp = warp && std::ranges::any_of(viewport_.document().children(mesh->id), [this](ObjectId id) {
            const auto child = viewport_.document().object(id);
            return child && std::holds_alternative<WarpDefinition>(child->rig);
        });
        stage_edit_->setProperty("actionId", !warp ? "ffd.edit_offsets" : with_warp ? "mesh.stack_viewport_controls" : "mesh.create_warp");
        stage_edit_->setText(!warp ? "Edit offsets on the character" : with_warp ? "Edit grid on the character" : "Add a warp grid");
        const bool drawable = warp || stage.kind == DeformerKind::ffd;
        if (!drawable && stage_edit_->hasFocus()) deform_stages_->list().setFocus(Qt::OtherFocusReason);
        stage_form_->setRowVisible(stage_edit_, drawable);
        const bool bindable = editable && !strength_bound(mesh->id, stage.id);
        // Keyboard focus stays in this section when the button goes away.
        if (!bindable && stage_bind_->hasFocus()) deform_stages_->list().setFocus(Qt::OtherFocusReason);
        stage_form_->setRowVisible(stage_bind_, bindable);
    }
    /// Lets the viewport stage commands work on the current entry.
    void select_deform_stage() {
        const auto mesh = inspected_mesh();
        if (!mesh || refreshing_) return;
        const auto stack = deform_stack(*mesh);
        const auto row = current_row(*deform_stages_);
        if (row >= stack.size()) return;
        if (std::get<MeshDefinition>(mesh->rig).stack.empty())
            viewport_.select_stack_stage({mesh->id, 0, stack[row].kind});
        else viewport_.select_stack_stage({mesh->id, stack[row].id});
    }
    template <class Change>
    void edit_deform_stack(Change change) {
        const auto mesh = inspected_mesh();
        if (!mesh || !inspector_current()) return;
        auto edited = std::get<MeshDefinition>(mesh->rig);
        auto stack = deform_stack(*mesh);
        change(stack);
        if (stack == deform_stack(*mesh)) return;
        edited.stack = std::move(stack);
        submit_deform(*mesh, std::move(edited));
    }
    template <class Change>
    void edit_deform_stage(Change change) {
        edit_deform_stack([&](auto& stack) { change(stack.at(current_row(*deform_stages_))); });
    }
    void add_affine_stage() {
        bool added = false;
        edit_deform_stack([&](auto& stack) {
            const auto last = std::ranges::max(stack, {}, &DeformerOperation::id).id;
            if (last == std::numeric_limits<std::uint64_t>::max()) {
                show_deform_problem("Cannot add an affine stage: no stage IDs remain.");
                return;
            }
            stack.insert(std::prev(stack.end()), {last + 1, DeformerKind::affine, true, 1, {}});
            added = true;
        });
        if (added) deform_stages_->list().setCurrentRow(deform_stages_->list().count() - 2);
    }
    void submit_deform(const ObjectRecord& record, RigDefinition definition) {
        submit_deform(std::vector<ProjectCommand>{UpdateRig{record.id, std::move(definition)}});
    }
    void submit_deform(const std::vector<ProjectCommand>& commands) {
        property_problem_.clear();
        // The problem of an earlier field edit no longer applies.
        deform_rows_->set_problem({});
        const bool done = edit_batch(commands, {viewport_.document().id(), property_revision_});
        inspected_revision_ = 0;
        refresh();
        // A rejected edit changes no revision, so the fields still show what was typed.
        if (done) select_deform_stage();
        else refresh_deform();
        show_deform_problem(property_problem_);
    }
    void show_deform_problem(const QString& text) {
        shape_problem_->setText(text);
        shape_problem_->setVisible(!text.isEmpty());
    }
    void bind_stage_strength() {
        const auto mesh = inspected_mesh();
        if (!mesh || !inspector_current()) return;
        const auto stack = deform_stack(*mesh);
        const auto& stage = stack.at(current_row(*deform_stages_));
        if (stage.kind == DeformerKind::skinning || strength_bound(mesh->id, stage.id)) return;
        std::vector<ProjectCommand> commands;
        auto edited = std::get<MeshDefinition>(mesh->rig);
        if (edited.stack.empty()) {
            edited.stack = stack;
            commands.emplace_back(UpdateRig{mesh->id, std::move(edited)});
        }
        commands.emplace_back(CreateObject{QStringLiteral("%1 (%2)").arg(stage_name(stage.kind)).arg(stage.id).toStdString(),
                                           mesh->id, {}, {}, StackStrengthDefinition{stage.id}});
        submit_deform(commands);
    }
    /// Focuses the button on the current stage, or on the first stage that is not animatable yet.
    void reveal_strength_binding() {
        reveal_list(*deform_stages_);
        const auto mesh = inspected_mesh();
        if (!mesh) return;
        const auto stack = deform_stack(*mesh);
        const auto free = [&](const DeformerOperation& stage) {
            return stage.kind != DeformerKind::skinning && !strength_bound(mesh->id, stage.id);
        };
        if (const auto row = current_row(*deform_stages_); row >= stack.size() || !free(stack[row])) {
            const auto next = std::ranges::find_if(stack, free);
            if (next == stack.end()) return;
            deform_stages_->list().setCurrentRow(static_cast<int>(next - stack.begin()));
        }
        select_deform_stage();
        stage_bind_->setFocus(Qt::ShortcutFocusReason);
    }
    // Bounding boxes, clipping shapes, paths and points.
    void build_shape_rows(QWidget& parent, QVBoxLayout& layout) {
        world_values_ = new QLabel(&parent);
        world_values_->setObjectName("dynamo.inspector.world-values");
        world_values_->setAccessibleName("World values in the current pose");
        world_values_->setTextFormat(Qt::PlainText);
        world_values_->setWordWrap(true);
        world_values_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        // Selecting and copying text must not run editor shortcuts.
        world_values_->setProperty("dynamo.localInput", true);
        world_values_->setFocusPolicy(Qt::StrongFocus);
        world_values_->hide();
        layout.addWidget(world_values_);
        static constexpr inspector::RowSpec clipping[] = {
            {"clipping.end_slot", "Clip through"}, {"clipping.inverse", "Inverse"}};
        static constexpr inspector::RowSpec path[] = {{"path.closed", "Closed"}};
        static constexpr inspector::SectionSpec sections[] = {{"Clipping", clipping}, {"Path", path}};
        shape_rows_ = make_property_rows("shape", sections, parent);
        layout.addWidget(shape_rows_);
        const auto form_in = [](inspector::OrderedList& list) {
            auto* fields = new QWidget;
            auto* form = new QFormLayout(fields);
            form->setContentsMargins(0, 0, 0, 0);
            form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
            list.append(*fields);
            return form;
        };
        polygon_points_ = new inspector::OrderedList("dynamo.inspector.polygon.points",
            {.title = "Points", .add = "Add point", .item = "point",
             .hint = "The outline visits the points in this order. Its edges must not cross.", .minimum = 3, .maximum = 256,
             .create = [this] {
                 edit_polygon([this](auto& points) {
                     points = inspector::insert_polygon_point(std::move(points), current_row(*polygon_points_));
                 });
             }},
            [this](std::vector<inspector::Value> order) {
                edit_polygon([&](auto& points) { points = reordered(points, order); });
            }, &parent);
        layout.addWidget(polygon_points_);
        using Axis = inspector::PointEditor::Axis;
        const auto assign = [](Vector2& point, Axis axis, double value) { (axis == Axis::x ? point.x : point.y) = value; };
        polygon_point_ = new inspector::PointEditor("dynamo.inspector.polygon.point", "Point", [this, assign](Axis axis, double value) {
            edit_polygon([&](auto& points) { assign(points.at(current_row(*polygon_points_)), axis, value); });
        }, nullptr);
        form_in(*polygon_points_)->addRow("X, Y", polygon_point_);
        path_knots_ = new inspector::OrderedList("dynamo.inspector.path.knots",
            {.title = "Knots", .add = "Add knot", .item = "knot",
             .hint = "The curve visits the knots in this order. A new knot follows the current one.", .minimum = 2,
             .maximum = 256,
             .create = [this] {
                 edit_path([this](auto& edited) {
                     edited = inspector::insert_path_knot(std::move(edited), current_row(*path_knots_));
                 });
             }},
            [this](std::vector<inspector::Value> order) {
                edit_path([&](auto& edited) { edited.knots = reordered(edited.knots, order); });
            }, &parent);
        layout.addWidget(path_knots_);
        auto* knot = form_in(*path_knots_);
        static constexpr std::array labels{"Knot", "Handle in", "Handle out"};
        for (std::size_t i = 0; i < labels.size(); ++i) {
            const auto label = QString::fromLatin1(labels[i]);
            path_controls_[i] = new inspector::PointEditor("dynamo.inspector.path." + QString(label).toLower().replace(' ', '-'),
                label, [this, assign, i](Axis axis, double value) {
                    edit_path([&](auto& edited) {
                        assign(path_control(edited.knots.at(current_row(*path_knots_)), i).position, axis, value);
                    });
                }, nullptr);
            knot->addRow(label, path_controls_[i]);
        }
        path_weights_ = new inspector::OrderedList("dynamo.inspector.path.weights",
            {.title = "Knot weights", .add = "Add bone", .item = "bone",
             .hint = "These bones move the chosen part of the current knot. Without bones it follows the slot.",
             .unique = true, .ordered = false},
            [this](std::vector<inspector::Value> bones) { edit_path_bones(bones); }, &parent);
        layout.addWidget(path_weights_);
        auto* weights = form_in(*path_weights_);
        path_part_ = new QComboBox;
        path_part_->setObjectName("dynamo.inspector.path.part");
        path_part_->setAccessibleName("Part of the knot that the weights move");
        path_part_->setFocusPolicy(Qt::StrongFocus);
        path_part_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        for (const auto* label : labels) path_part_->addItem(label);
        inspector::guard_wheel(*path_part_);
        weights->addRow("Weights of", path_part_);
        path_weight_ = new PropertySpinBox;
        path_weight_->setObjectName("dynamo.inspector.path.weight");
        path_weight_->setAccessibleName("Weight of the current bone");
        path_weight_->setToolTip("Weights are relative. Their sum does not have to be 1.");
        path_weight_->setKeyboardTracking(false);
        path_weight_->setProperty("dynamo.localInput", true);
        path_weight_->setDecimals(10);
        path_weight_->setRange(0, 1e12);
        path_weight_->setSingleStep(0.05);
        path_weight_->setMinimumWidth(56);
        path_weight_->setFocusPolicy(Qt::StrongFocus);
        inspector::guard_wheel(*path_weight_);
        weights->addRow("Weight", path_weight_);
        shape_problem_ = new QLabel(&parent);
        shape_problem_->setObjectName("dynamo.inspector.shape.problem");
        shape_problem_->setTextFormat(Qt::PlainText);
        shape_problem_->setWordWrap(true);
        shape_problem_->hide();
        layout.addWidget(shape_problem_);
        // The shared lists put their own fields last.
        const auto chain = [](QWidget* last, std::initializer_list<QWidget*> widgets) {
            for (auto* next : widgets) {
                QWidget::setTabOrder(last, next);
                last = next;
            }
        };
        const auto axes = [](const inspector::PointEditor* point) {
            return std::array<QWidget*, 2>{&point->field(Axis::x), &point->field(Axis::y)};
        };
        const auto point = axes(polygon_point_);
        chain(&polygon_points_->remove(), {point[0], point[1]});
        const auto a = axes(path_controls_[0]), b = axes(path_controls_[1]), c = axes(path_controls_[2]);
        chain(&path_knots_->remove(), {a[0], a[1], b[0], b[1], c[0], c[1]});
        chain(&path_weights_->remove(), {path_part_, path_weight_});
        QObject::connect(&polygon_points_->list(), &QListWidget::currentRowChanged, &connection_context_, [this] { show_shape_entry(); });
        QObject::connect(&path_knots_->list(), &QListWidget::currentRowChanged, &connection_context_, [this] { show_shape_entry(); });
        QObject::connect(path_part_, &QComboBox::currentIndexChanged, &connection_context_, [this] { show_shape_entry(); });
        QObject::connect(&path_weights_->list(), &QListWidget::currentRowChanged, &connection_context_, [this] { show_path_weight(); });
        QObject::connect(path_weight_, &QDoubleSpinBox::editingFinished, &connection_context_, [this] {
            if (path_weight_->value() == path_weight_shown_) return;
            path_weight_shown_ = path_weight_->value();
            edit_path([this](auto& edited) {
                path_control(edited.knots.at(current_row(*path_knots_)), current_part())
                    .influences.at(current_row(*path_weights_)).weight = path_weight_->value();
            });
        });
    }
    static std::size_t current_row(const inspector::OrderedList& list) {
        return static_cast<std::size_t>(std::max(0, list.list().currentRow()));
    }
    std::size_t current_part() const { return static_cast<std::size_t>(std::max(0, path_part_->currentIndex())); }
    template <class Knot>
    static auto& path_control(Knot& knot, std::size_t part) {
        return part == 0 ? knot.position : part == 1 ? knot.incoming : knot.outgoing;
    }
    /// The entries that a list kept, in its new order. List values are positions in `before`.
    template <class Item>
    static std::vector<Item> reordered(const std::vector<Item>& before, const std::vector<inspector::Value>& order) {
        std::vector<Item> result;
        for (const auto& index : order) result.push_back(before.at(static_cast<std::size_t>(std::get<int>(index))));
        return result;
    }
    static const std::vector<Vector2>* polygon(const RigDefinition& rig) {
        if (const auto* box = std::get_if<BoundingBoxAttachmentDefinition>(&rig)) return &box->vertices;
        if (const auto* mask = std::get_if<ClippingAttachmentDefinition>(&rig)) return &mask->vertices;
        return nullptr;
    }
    /// The one inspected polygon or path while its rig can be edited.
    std::optional<ObjectRecord> inspected_shape() const {
        if (inspected_objects_.size() != 1 || !master_setup()) return std::nullopt;
        auto record = viewport_.document().object(inspected_objects_.front());
        return record && (polygon(record->rig) || std::holds_alternative<PathAttachmentDefinition>(record->rig))
            ? std::move(record) : std::nullopt;
    }
    void refresh_shape() {
        refresh_world_values();
        const auto record = inspected_shape();
        const auto* points = record ? polygon(record->rig) : nullptr;
        const auto* path = record ? std::get_if<PathAttachmentDefinition>(&record->rig) : nullptr;
        polygon_points_->setVisible(points != nullptr);
        path_knots_->setVisible(path != nullptr);
        path_weights_->setVisible(path != nullptr);
        if (!record) return;
        // Another shape starts at its first entry.
        if (std::exchange(shown_shape_, record->id) != record->id)
            for (auto* list : {polygon_points_, path_knots_}) {
                const QSignalBlocker blocked(list->list());
                list->list().setCurrentRow(list->list().count() ? 0 : -1);
            }
        std::vector<inspector::OrderedList::Entry> entries;
        const auto add = [&](Vector2 point) {
            entries.emplace_back(QStringLiteral("%1, %2").arg(point.x, 0, 'g', 6).arg(point.y, 0, 'g', 6),
                                 static_cast<int>(entries.size()));
        };
        if (points) for (const auto point : *points) add(point);
        else {
            for (const auto& knot : path->knots) add(knot.position.position);
            path_knots_->set_minimum(path->closed ? 3 : 2);
        }
        (points ? polygon_points_ : path_knots_)->set({}, std::move(entries));
        show_shape_entry();
    }
    /// Shows the values of the current point or knot.
    void show_shape_entry() {
        const auto record = inspected_shape();
        if (!record) return;
        if (const auto* points = polygon(record->rig)) {
            if (const auto row = current_row(*polygon_points_); row < points->size()) polygon_point_->set((*points)[row]);
            return;
        }
        const auto& knots = std::get<PathAttachmentDefinition>(record->rig).knots;
        const auto row = current_row(*path_knots_);
        if (row >= knots.size()) return;
        for (std::size_t i = 0; i < path_controls_.size(); ++i) path_controls_[i]->set(path_control(knots[row], i).position);
        std::vector<inspector::OrderedList::Entry> bones, weights;
        for (const auto& bone : rig_records<BoneDefinition>(skeleton_owner(record->id)))
            bones.emplace_back(rig_item_name(bone), bone.id);
        for (const auto& influence : path_control(knots[row], current_part()).influences) {
            const auto bone = viewport_.document().object(influence.bone);
            weights.emplace_back(QStringLiteral("%1 · %2").arg(bone ? rig_item_name(*bone) : QStringLiteral("Missing"))
                .arg(influence.weight, 0, 'g', 6), influence.bone);
        }
        path_weights_->set(std::move(bones), std::move(weights));
        show_path_weight();
    }
    void show_path_weight() {
        const auto record = inspected_shape();
        const auto* path = record ? std::get_if<PathAttachmentDefinition>(&record->rig) : nullptr;
        const auto knot = current_row(*path_knots_), row = current_row(*path_weights_);
        const auto* influences = path && knot < path->knots.size()
            ? &path_control(path->knots[knot], current_part()).influences : nullptr;
        const bool shown = influences && row < influences->size();
        path_weight_->setEnabled(shown);
        const QSignalBlocker blocked(path_weight_);
        path_weight_->setValue(shown ? (*influences)[row].weight : 0);
        path_weight_shown_ = path_weight_->value();
        path_weight_->clear_modified();
    }
    template <class Change>
    void edit_polygon(Change change) {
        const auto record = inspected_shape();
        if (!record || !inspector_current()) return;
        auto definition = record->rig;
        if (auto* box = std::get_if<BoundingBoxAttachmentDefinition>(&definition)) change(box->vertices);
        else if (auto* mask = std::get_if<ClippingAttachmentDefinition>(&definition)) change(mask->vertices);
        else return;
        submit_shape(*record, std::move(definition));
    }
    template <class Change>
    void edit_path(Change change) {
        const auto record = inspected_shape();
        if (!record || !inspector_current() || !std::holds_alternative<PathAttachmentDefinition>(record->rig)) return;
        auto edited = std::get<PathAttachmentDefinition>(record->rig);
        change(edited);
        submit_shape(*record, std::move(edited));
    }
    /// Kept bones keep their weight. An added bone starts at 1.
    void edit_path_bones(const std::vector<inspector::Value>& bones) {
        edit_path([&](auto& edited) {
            auto& influences = path_control(edited.knots.at(current_row(*path_knots_)), current_part()).influences;
            const auto before = std::exchange(influences, {});
            for (const auto& value : bones) {
                const auto bone = std::get<ObjectId>(value);
                const auto kept = std::ranges::find(before, bone, &MeshInfluence::bone);
                influences.push_back(kept == before.end() ? MeshInfluence{bone, 1} : *kept);
            }
        });
    }
    void submit_shape(const ObjectRecord& record, RigDefinition definition) {
        if (definition == record.rig) return;
        submit_definition(record.id, std::move(definition), *shape_rows_);
        // A rejected edit changes no revision, so the fields still show what was typed.
        show_shape_entry();
        show_shape_problem();
    }
    /// Bounding boxes have no rows, so list problems appear below the lists.
    void show_shape_problem() {
        shape_problem_->setText(property_problem_);
        shape_problem_->setVisible(!property_problem_.isEmpty());
        if (!property_problem_.isEmpty()) shape_rows_->set_problem({});
    }
    /// Shows where the pose puts a point or bounding box.
    void refresh_world_values() {
        const auto record = inspected_objects_.size() == 1 ? viewport_.inspector_source(inspected_objects_.front()) : std::nullopt;
        const bool point = record && std::holds_alternative<PointAttachmentDefinition>(record->rig);
        const bool box = record && std::holds_alternative<BoundingBoxAttachmentDefinition>(record->rig);
        world_values_->setVisible(point || box);
        if (!point && !box) return;
        const auto number = [](double value) { return QString::number(value, 'g', 12); };
        QStringList lines;
        if (point) {
            if (const auto world = viewport_.evaluated_point(record->id)) {
                const auto axis = world->linear * Vector2{1, 0};
                lines << "World X: " + number(world->translation.x) << "World Y: " + number(world->translation.y)
                      << "World heading: " + number(std::atan2(axis.y, axis.x) * 180 / std::numbers::pi) + "°";
            }
        } else
            for (const auto& bounds : viewport_.evaluated_hitboxes())
                if (bounds.id == record->id)
                    lines << QStringLiteral("World min: %1, %2").arg(number(bounds.bounds.minimum.x), number(bounds.bounds.minimum.y))
                          << QStringLiteral("World max: %1, %2").arg(number(bounds.bounds.maximum.x), number(bounds.bounds.maximum.y));
        const auto text = lines.empty() ? QStringLiteral("Not shown in the current pose.") : lines.join("\n");
        // Setting the same text again would clear a text selection.
        if (world_values_->text() != text) world_values_->setText(text);
    }
    void reveal_world_values() {
        viewport_.prepare_authoring_frame();
        refresh();
        show_inspector();
        world_values_->setFocus(Qt::ShortcutFocusReason);
        scroll_to_focus();
    }
    void build_skin_rows(QWidget& parent, QVBoxLayout& layout) {
        static constexpr inspector::RowSpec skin[] = {{"skin.fallback", "Use as fallback"}};
        static constexpr inspector::SectionSpec sections[] = {{"Skin", skin}};
        skin_rows_ = make_property_rows("skin", sections, parent);
        layout.addWidget(skin_rows_);
        skin_images_ = new inspector::OrderedList("dynamo.inspector.skin.images",
            {.title = "Skin images", .add = "Add image", .item = "image",
             .hint = "Each entry gives a slot one image under a key. The slot shows the image of its current key.",
             .ordered = false},
            [this](std::vector<inspector::Value> values) { edit_skin_images(values); }, &parent);
        layout.addWidget(skin_images_);
        skin_entry_ = new QWidget;
        auto* form = new QFormLayout(skin_entry_);
        form->setContentsMargins(0, 0, 0, 0);
        form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
        skin_key_ = new QLineEdit(skin_entry_);
        skin_key_->setObjectName("dynamo.inspector.skin.key");
        skin_key_->setAccessibleName("Key of the current image");
        skin_key_->setToolTip("Skins that use the same key for a slot can replace each other's image.");
        skin_image_ = new QComboBox(skin_entry_);
        skin_image_->setObjectName("dynamo.inspector.skin.image");
        skin_image_->setAccessibleName("Image for the current key");
        skin_image_->setFocusPolicy(Qt::StrongFocus);
        // Long names must not widen the panel.
        skin_image_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        skin_image_->setMinimumContentsLength(8);
        skin_image_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        inspector::guard_wheel(*skin_image_);
        form->addRow("Key", skin_key_);
        form->addRow("Image", skin_image_);
        skin_images_->append(*skin_entry_);
        QWidget::setTabOrder(&skin_images_->remove(), skin_key_);
        QWidget::setTabOrder(skin_key_, skin_image_);
        QObject::connect(&skin_images_->list(), &QListWidget::currentRowChanged, &connection_context_,
                         [this] { show_skin_entry(); });
        QObject::connect(skin_key_, &QLineEdit::editingFinished, &connection_context_, [this] {
            if (!skin_key_->isModified()) return;
            skin_key_->setModified(false);
            edit_skin_entry([key = skin_key_->text().toStdString()](SkinEntry& entry) { entry.key = key; });
        });
        QObject::connect(skin_image_, &QComboBox::activated, &connection_context_, [this](int index) {
            if (index < 0 || static_cast<std::size_t>(index) >= skin_image_choices_.size()) return;
            edit_skin_entry([image = skin_image_choices_[static_cast<std::size_t>(index)]](SkinEntry& entry) {
                entry.region = image;
            });
        });
        const auto members = [&](const char* name, const char* title, const char* add, const char* item, const char* hint,
                                 std::vector<ObjectId> SkinDefinition::*field) {
            auto* list = new inspector::OrderedList(QString::fromLatin1(name),
                {.title = title, .add = add, .item = item, .hint = hint, .unique = true, .ordered = false},
                [this, field](std::vector<inspector::Value> values) { edit_skin_members(values, field); }, &parent);
            layout.addWidget(list);
            return list;
        };
        skin_bones_ = members("dynamo.inspector.skin.bones", "Skin bones", "Add bone", "bone",
            "These bones work only while a skin that lists them is in use.", &SkinDefinition::bones);
        skin_constraints_ = members("dynamo.inspector.skin.constraints", "Skin constraints", "Add constraint", "constraint",
            "These constraints work only while a skin that lists them is in use.", &SkinDefinition::constraints);
    }
    /// Whether a skin can show this object in a slot.
    static bool skin_attachment(const RigDefinition& rig) {
        return std::holds_alternative<RegionDefinition>(rig) || std::holds_alternative<MeshAttachmentDefinition>(rig) ||
            std::holds_alternative<BoundingBoxAttachmentDefinition>(rig) ||
            std::holds_alternative<ClippingAttachmentDefinition>(rig) || std::holds_alternative<PathAttachmentDefinition>(rig);
    }
    std::vector<ObjectRecord> slot_attachments(ObjectId slot) const {
        std::vector<ObjectRecord> result;
        for (const auto id : viewport_.document().ordered_children(slot))
            if (auto record = viewport_.document().object(id); record && skin_attachment(record->rig))
                result.push_back(std::move(*record));
        return result;
    }
    /// The one inspected skin while its rig can be edited.
    std::optional<ObjectRecord> inspected_skin() const {
        if (inspected_objects_.size() != 1 || !master_setup()) return std::nullopt;
        auto record = viewport_.document().object(inspected_objects_.front());
        return record && std::holds_alternative<SkinDefinition>(record->rig) ? std::move(record) : std::nullopt;
    }
    void refresh_skin() {
        const auto record = inspected_skin();
        for (auto* list : {skin_images_, skin_bones_, skin_constraints_}) list->setVisible(record.has_value());
        if (!record) return;
        const auto& project = viewport_.document();
        const auto& skin = std::get<SkinDefinition>(record->rig);
        const auto name = [&](ObjectId id) {
            const auto object = project.object(id);
            return object ? rig_item_name(*object) : QStringLiteral("Missing");
        };
        std::vector<inspector::OrderedList::Entry> choices, images;
        for (const auto& slot : rig_records<SlotDefinition>(record->parent))
            for (const auto& attachment : slot_attachments(slot.id))
                choices.emplace_back(QString::fromStdString(slot.name) + " / " + rig_item_name(attachment), attachment.id);
        for (std::size_t i = 0; i < skin.entries.size(); ++i) {
            const auto& entry = skin.entries[i];
            const auto slot = project.object(entry.slot);
            images.emplace_back(QStringLiteral("%1 / %2 → %3")
                .arg(slot ? QString::fromStdString(slot->name) : QStringLiteral("Missing"),
                     QString::fromStdString(entry.key), name(entry.region)), static_cast<int>(i));
        }
        skin_images_->set(std::move(choices), std::move(images));
        show_skin_entry();
        const auto fill = [&](inspector::OrderedList& list, const std::vector<ObjectRecord>& records,
                              const std::vector<ObjectId>& ids) {
            std::vector<inspector::OrderedList::Entry> all, members;
            for (const auto& member : records) all.emplace_back(rig_item_name(member), member.id);
            for (const auto id : ids) members.emplace_back(name(id), id);
            list.set(std::move(all), std::move(members));
        };
        fill(*skin_bones_, rig_records<BoneDefinition>(record->parent), skin.bones);
        fill(*skin_constraints_, rig_records<ConstraintDefinition>(record->parent), skin.constraints);
    }
    /// Shows the key and image of the current list entry.
    void show_skin_entry() {
        const auto record = inspected_skin();
        const auto row = skin_images_->list().currentRow();
        const auto* skin = record ? std::get_if<SkinDefinition>(&record->rig) : nullptr;
        const bool shown = skin && row >= 0 && static_cast<std::size_t>(row) < skin->entries.size();
        skin_entry_->setVisible(shown);
        skin_image_choices_.clear();
        skin_image_->clear();
        if (!shown) return;
        const auto& entry = skin->entries[static_cast<std::size_t>(row)];
        skin_key_->setText(QString::fromStdString(entry.key));
        for (const auto& attachment : slot_attachments(entry.slot)) {
            skin_image_choices_.push_back(attachment.id);
            skin_image_->addItem(rig_item_name(attachment));
        }
        const auto current = std::ranges::find(skin_image_choices_, entry.region);
        skin_image_->setCurrentIndex(current == skin_image_choices_.end() ? -1
            : static_cast<int>(current - skin_image_choices_.begin()));
    }
    void edit_skin_entry(const std::function<void(SkinEntry&)>& change) {
        const auto record = inspected_skin();
        const auto row = skin_images_->list().currentRow();
        if (!record || !inspector_current() || row < 0) return;
        auto skin = std::get<SkinDefinition>(record->rig);
        if (static_cast<std::size_t>(row) >= skin.entries.size()) return;
        auto& entry = skin.entries[static_cast<std::size_t>(row)];
        const auto before = entry;
        change(entry);
        if (entry == before) return;
        const auto same = std::ranges::count_if(skin.entries, [&](const auto& other) {
            return other.slot == entry.slot && other.key == entry.key;
        });
        if (entry.key.empty() || same > 1) {
            skin_rows_->set_problem(entry.key.empty() ? "Enter a key for this image."
                                                      : "This slot already uses that key in the skin.");
            show_skin_entry();
            return;
        }
        submit_definition(record->id, std::move(skin), *skin_rows_);
    }
    /// Kept entries arrive as their index and an added image as its object.
    void edit_skin_images(const std::vector<inspector::Value>& values) {
        const auto record = inspected_skin();
        if (!record || !inspector_current()) return;
        auto skin = std::get<SkinDefinition>(record->rig);
        const auto before = std::exchange(skin.entries, {});
        for (const auto& value : values) {
            if (const auto* index = std::get_if<int>(&value)) {
                skin.entries.push_back(before.at(static_cast<std::size_t>(*index)));
                continue;
            }
            const auto attachment = viewport_.document().object(std::get<ObjectId>(value));
            const auto slot = attachment ? viewport_.document().object(attachment->parent) : std::nullopt;
            if (!slot || !std::holds_alternative<SlotDefinition>(slot->rig)) return;
            const auto used = [&](const std::string& key) {
                return key.empty() || std::ranges::any_of(skin.entries, [&](const auto& entry) {
                    return entry.slot == slot->id && entry.key == key;
                });
            };
            // The slot's own key makes the image visible at once. Further images start with their name.
            auto key = std::get<SlotDefinition>(slot->rig).key;
            const auto base = attachment->name.empty() ? std::string("image") : attachment->name;
            if (used(key)) key = base;
            for (int number = 2; used(key); ++number) key = base + " " + std::to_string(number);
            skin.entries.push_back({slot->id, std::move(key), attachment->id});
        }
        submit_definition(record->id, std::move(skin), *skin_rows_);
    }
    void edit_skin_members(const std::vector<inspector::Value>& values, std::vector<ObjectId> SkinDefinition::*field) {
        const auto record = inspected_skin();
        if (!record || !inspector_current()) return;
        auto skin = std::get<SkinDefinition>(record->rig);
        (skin.*field).clear();
        for (const auto& value : values) (skin.*field).push_back(std::get<ObjectId>(value));
        submit_definition(record->id, std::move(skin), *skin_rows_);
    }
    void build_image_rows(QWidget& parent, QVBoxLayout& layout) {
        static constexpr inspector::RowSpec image[] = {
            {"attachment.image", "Image"}, {"region.visible", "Visible"}, {"mesh_attachment.visible", "Visible"},
            {"region.tint", "Tint"}, {"mesh_attachment.tint", "Tint"}};
        static constexpr inspector::RowSpec mesh[] = {
            {"mesh_attachment.mesh", "Mesh"}, {"mesh_attachment.source", "Source"},
            {"mesh_attachment.inherit_ffd", "Inherit FFD"}, {"mesh_attachment.inherit_sequence", "Inherit sequence"}};
        static constexpr inspector::RowSpec size[] = {
            {"region.width", "Width"}, {"region.height", "Height"}, {"region.pivot_x", "Pivot X"},
            {"region.pivot_y", "Pivot Y"}};
        static constexpr inspector::RowSpec crop[] = {
            {"region.u_min", "U min"}, {"region.v_min", "V min"}, {"region.u_max", "U max"}, {"region.v_max", "V max"}};
        static constexpr inspector::RowSpec basis[] = {
            {"attachment.basis_xx", "XX"}, {"attachment.basis_xy", "XY"}, {"attachment.basis_yx", "YX"},
            {"attachment.basis_yy", "YY"}};
        static constexpr inspector::RowSpec uv[] = {
            {"mesh_attachment.uv_x", "U"}, {"mesh_attachment.uv_y", "V"}, {"mesh_attachment.uv_xx", "Basis UU"},
            {"mesh_attachment.uv_xy", "Basis UV"}, {"mesh_attachment.uv_yx", "Basis VU"},
            {"mesh_attachment.uv_yy", "Basis VV"}};
        static constexpr inspector::RowSpec sequence[] = {
            {"sequence.index", "Frame"}, {"sequence.rate", "Rate (fps)"}, {"sequence.mode", "Playback"}};
        static constexpr inspector::SectionSpec sections[] = {
            {"Image", image}, {"Mesh", mesh}, {"Size", size}, {"Crop", crop, false}, {"Basis matrix", basis, false},
            {"Texture mapping", uv, false}, {"Sequence", sequence}};
        image_rows_ = make_property_rows("image", sections, parent);
        layout.addWidget(image_rows_);
        sequence_frames_ = new inspector::OrderedList("dynamo.inspector.image.frames",
            {.title = "Sequence frames", .add = "Add frame", .item = "frame",
             .hint = "Frames play in this order. Removing the last frame removes the sequence.", .maximum = 1024},
            [this](std::vector<inspector::Value> frames) { edit_sequence_frames(frames); }, &parent);
        layout.addWidget(sequence_frames_);
    }
    /// The one inspected image or mesh attachment while its rig can be edited.
    std::optional<ObjectRecord> inspected_image() const {
        if (inspected_objects_.size() != 1 || !master_setup()) return std::nullopt;
        auto record = viewport_.document().object(inspected_objects_.front());
        return record && image_sequence(record->rig) ? std::move(record) : std::nullopt;
    }
    void refresh_sequence_frames() {
        const auto record = inspected_image();
        sequence_frames_->setVisible(record.has_value());
        if (!record) return;
        const auto& project = viewport_.document();
        std::vector<inspector::OrderedList::Entry> choices, frames;
        for (const auto id : project.asset_ids())
            if (const auto path = QString::fromStdString(project.asset(id)->path);
                path.endsWith(".png", Qt::CaseInsensitive)) choices.emplace_back(path, id);
        for (const auto id : image_sequence(record->rig)->frames) {
            const auto asset = project.asset(id);
            frames.emplace_back(asset ? QString::fromStdString(asset->path) : QStringLiteral("Missing frame"), id);
        }
        sequence_frames_->set(std::move(choices), std::move(frames));
    }
    void edit_sequence_frames(const std::vector<inspector::Value>& values) {
        const auto record = inspected_image();
        if (!record || !inspector_current()) return;
        auto definition = record->rig;
        auto& sequence = std::holds_alternative<RegionDefinition>(definition)
            ? std::get<RegionDefinition>(definition).sequence : std::get<MeshAttachmentDefinition>(definition).sequence;
        std::vector<AssetId> frames;
        for (const auto& value : values) frames.push_back(std::get<AssetId>(value));
        if (frames.size() > sequence.frames.size() && !viewport_.can_load_artwork(frames.back())) {
            image_rows_->set_problem("Save the project and select an accessible PNG image.");
            return;
        }
        if (frames.empty()) sequence = {};
        else {
            sequence.index = std::min(sequence.index, static_cast<std::uint32_t>(frames.size() - 1));
            sequence.frames = std::move(frames);
        }
        submit_definition(record->id, std::move(definition), *image_rows_);
    }
    /// Commits one whole definition from a list editor as one undo step.
    // Values that a linked character changes from its rig.
    using CharacterPart = inspector::CharacterSections::Part;
    void build_character_sections(QWidget& parent, QVBoxLayout& layout) {
        character_sections_ = new inspector::CharacterSections({
            [this](CharacterDefinition next) { submit_character(std::move(next)); },
            [this](const inspector::CharacterView::Mapping& mapping, ObjectId mesh) { assign_character_mesh(mapping, mesh); },
            [this](ObjectId mesh) { paint_character_weights(mesh); },
            [this] { show_character(); }}, &parent);
        layout.addWidget(character_sections_);
    }
    /// The one inspected character while Setup values can be edited.
    std::optional<ObjectRecord> inspected_character() const {
        if (inspected_objects_.size() != 1 || animating_()) return std::nullopt;
        auto record = viewport_.document().object(inspected_objects_.front());
        return record && std::holds_alternative<CharacterDefinition>(record->rig) ? std::move(record) : std::nullopt;
    }
    /// Every object below a rig of this project.
    std::vector<ObjectRecord> rig_tree(ObjectId rig) const {
        const auto& project = viewport_.document();
        std::vector<ObjectRecord> result;
        auto pending = project.ordered_children(rig);
        for (std::size_t i = 0; i < pending.size(); ++i) {
            auto record = project.object(pending[i]);
            if (!record) continue;
            const auto children = project.ordered_children(record->id);
            pending.insert(pending.end(), children.begin(), children.end());
            result.push_back(std::move(*record));
        }
        return result;
    }
    void refresh_character() {
        const auto record = inspected_character();
        if (!record) {
            character_sections_->set(std::nullopt);
            return;
        }
        const auto& project = viewport_.document();
        inspector::CharacterView view{.id = record->id, .link = std::get<CharacterDefinition>(record->rig)};
        const bool external = view.link.external.has_value();
        const bool shown = viewport_.previewed_character() == record->id;
        // A pinned rig lives in another file, which is read while its character is shown.
        auto records = !external ? rig_tree(view.link.skeleton)
                       : shown   ? viewport_.preview_rig_records(record->id) : std::vector<ObjectRecord>{};
        if (external && records.empty()) {
            view.can_show = !shown;
            view.unavailable = shown ? "The pinned rig cannot be read. Check its source file."
                                     : "Show this character to change its skin, images, bones or weights.";
            character_sections_->set(std::move(view));
            return;
        }
        for (auto& row : records) {
            if (std::holds_alternative<SkinDefinition>(row.rig)) view.skins.push_back(std::move(row));
            else if (std::holds_alternative<BoneDefinition>(row.rig)) view.bones.push_back(std::move(row));
            else if (std::holds_alternative<RegionDefinition>(row.rig) ||
                     std::holds_alternative<MeshAttachmentDefinition>(row.rig)) view.attachments.push_back(std::move(row));
            else if (const auto* mesh = std::get_if<MeshDefinition>(&row.rig); mesh && !mesh->bones.empty())
                view.meshes.push_back(std::move(row));
        }
        for (const auto id : project.asset_ids())
            view.images.emplace_back(QString::fromStdString(project.asset(id)->path), id);
        if (!external) {
            for (auto& entry : character_skin_entries(view.link)) {
                inspector::CharacterView::Mapping mapping{{}, entry.slot, entry.region, entry.key, {}};
                for (const auto id : project.ordered_children(entry.slot))
                    if (const auto row = project.object(id); row && std::holds_alternative<MeshAttachmentDefinition>(row->rig))
                        mapping.meshes.emplace_back(rig_item_name(*row), id);
                const auto slot = project.object(entry.slot);
                if (mapping.meshes.empty() || !slot) continue;
                mapping.label = QStringLiteral("%1 / %2").arg(rig_item_name(*slot), QString::fromStdString(entry.key));
                view.mappings.push_back(std::move(mapping));
            }
        }
        character_sections_->set(std::move(view));
    }
    /// The slot images of a linked character: those of the fallback skin, replaced by those of its own skin.
    std::vector<SkinEntry> character_skin_entries(const CharacterDefinition& link) const {
        std::vector<SkinEntry> entries;
        for (const auto& row : rig_records<SkinDefinition>(link.skeleton))
            if (const auto& skin = std::get<SkinDefinition>(row.rig); skin.fallback) entries = skin.entries;
        if (const auto source = viewport_.document().object(link.skin))
            for (const auto& row : std::get<SkinDefinition>(source->rig).entries) replace_skin_entry(entries, row);
        return entries;
    }
    static void replace_skin_entry(std::vector<SkinEntry>& entries, const SkinEntry& row) {
        const auto existing = std::ranges::find_if(entries, [&](const auto& entry) {
            return entry.slot == row.slot && entry.key == row.key;
        });
        if (existing == entries.end()) entries.push_back(row);
        else *existing = row;
    }
    void submit_character(CharacterDefinition next) {
        const auto record = inspected_character();
        if (!record || !inspector_current()) return;
        const auto& before = std::get<CharacterDefinition>(record->rig);
        const bool unreadable = std::ranges::any_of(next.regions, [&](const auto& entry) {
            const auto prior = before.regions.find(entry.first);
            return entry.second.image && (prior == before.regions.end() || prior->second.image != entry.second.image) &&
                !viewport_.can_load_artwork(entry.second.image);
        });
        property_problem_ = unreadable ? QStringLiteral("The selected artwork is missing, inaccessible, or not a supported PNG.")
                                       : pinned_source_problem(*record);
        if (property_problem_.isEmpty()) {
            const ProjectCommand command = UpdateRig{record->id, std::move(next)};
            static_cast<void>(edit_batch(std::span{&command, 1}, {viewport_.document().id(), property_revision_}));
        }
        finish_character_edit();
    }
    void finish_character_edit() {
        inspected_revision_ = 0;
        refresh();
        // A rejected edit leaves the revision alone, so the fields must return to the stored values here.
        if (!property_problem_.isEmpty()) refresh_character();
        character_sections_->set_problem(property_problem_);
    }
    /// Explains why the file of a pinned rig no longer matches its pin, or returns nothing.
    QString pinned_source_problem(const ObjectRecord& character) const {
#ifdef FOUNDATION_VIEWPORT_FORMAT
        if (std::get<CharacterDefinition>(character.rig).external) {
            const auto source = ProjectFormat::load_rig_dependency(viewport_.document(), character.id,
                project_file_path(QFileInfo(viewport_.project_path()).absolutePath()));
            if (!source)
                return QStringLiteral("The pinned source cannot be verified. %1")
                    .arg(QString::fromStdString(source.error().detail));
        }
#else
        static_cast<void>(character);
#endif
        return {};
    }
    /// Creates a skin variant for this character. Existing skins stay as they are.
    void assign_character_mesh(const inspector::CharacterView::Mapping& mapping, ObjectId mesh) {
        const auto record = inspected_character();
        if (!record || !inspector_current() || mesh == mapping.current) return;
        auto link = std::get<CharacterDefinition>(record->rig);
        if (link.external) return;
        SkinDefinition variant;
        if (const auto source = viewport_.document().object(link.skin))
            variant.entries = std::get<SkinDefinition>(source->rig).entries;
        replace_skin_entry(variant.entries, {mapping.slot, mapping.key, mesh});
        const auto rig = link.skeleton;
        link.skin = rig_transaction_ref(0);
        property_problem_.clear();
        const std::array<ProjectCommand, 2> commands{
            CreateObject{record->name + " Mesh Variant", rig, {}, {}, std::move(variant)},
            UpdateRig{record->id, std::move(link)}};
        static_cast<void>(edit_batch(commands, {viewport_.document().id(), property_revision_}));
        finish_character_edit();
    }
    void show_character() {
        const auto record = inspected_character();
        if (!record) return;
        viewport_.preview_character(record->id);
        viewport_.prepare_authoring_frame();
        inspected_revision_ = 0;
        refresh();
        viewport_.redraw();
    }
    /// Opens the Weights tab on a visible image of the mesh.
    void paint_character_weights(ObjectId mesh) {
        const auto record = inspected_character();
        if (!record || !inspector_current()) return;
        if (viewport_.previewed_character() != record->id) show_character();
        if (open_character_weights(mesh)) return;
        refresh();
        character_sections_->set_problem("This character does not show the mesh. Choose a skin or image that uses it first.");
    }
    bool open_character_weights(ObjectId mesh) {
        const auto before = viewport_.selected_object();
        for (const auto id : viewport_.rendered_attachments()) {
            const auto attachment = viewport_.weight_source_record(id);
            const auto* shown = attachment ? std::get_if<MeshAttachmentDefinition>(&attachment->rig) : nullptr;
            if (!shown || shown->mesh != mesh) continue;
            viewport_.select_object(id);
            viewport_.prepare_authoring_frame();
            if (actions_.invoke("mesh.show_weights")) return true;
            viewport_.select_object(before);
            break;
        }
        return false;
    }
    void reveal_character(CharacterPart part) {
        const auto record = selected();
        const auto* link = record ? std::get_if<CharacterDefinition>(&record->rig) : nullptr;
        if (!link || animating_()) return;
        refresh();
        if (link->external && viewport_.previewed_character() != record->id) show_character();
        show_inspector();
        character_sections_->reveal(part);
        scroll_to_focus();
    }
    void submit_definition(ObjectId id, RigDefinition definition, inspector::PropertyRows& rows) {
        property_problem_.clear();
        const ProjectCommand command = UpdateRig{id, std::move(definition)};
        static_cast<void>(edit_batch(std::span{&command, 1}, {viewport_.document().id(), property_revision_}));
        inspected_revision_ = 0;
        refresh();
        rows.set_problem(property_problem_);
    }
    void build_constraint_rows(QWidget& parent, QVBoxLayout& layout) {
        constraint_details_ = new QLabel(&parent);
        constraint_details_->setObjectName("dynamo.inspector.constraint.details");
        constraint_details_->setTextFormat(Qt::PlainText);
        constraint_details_->setWordWrap(true);
        constraint_details_->hide();
        layout.addWidget(constraint_details_);
        static constexpr inspector::RowSpec general[] = {
            {"constraint.enabled", "Enabled"}, {"constraint.bone", "Bone"}, {"constraint.child", "Child bone"},
            {"constraint.target", "Target"}, {"constraint.x", "Point X"}, {"constraint.y", "Point Y"},
            {"constraint.mix", "Mix", true}, {"constraint.order", "Order"}};
        static constexpr inspector::RowSpec ik[] = {
            {"constraint.bend", "Bend"}, {"constraint.stretch", "Stretch"}, {"constraint.compress", "Compress"},
            {"constraint.softness", "Softness"}};
        static constexpr inspector::RowSpec influence[] = {
            {"constraint.translation", "Translation", true}, {"constraint.rotation", "Rotation", true},
            {"constraint.scale", "Scale", true}, {"constraint.shear", "Shear", true},
            {"constraint.local", "Local coordinates"}};
        static constexpr inspector::RowSpec offset[] = {
            {"constraint.offset_x", "X"}, {"constraint.offset_y", "Y"}, {"constraint.offset_xx", "Basis XX"},
            {"constraint.offset_xy", "Basis XY"}, {"constraint.offset_yx", "Basis YX"},
            {"constraint.offset_yy", "Basis YY"}};
        static constexpr inspector::RowSpec path[] = {
            {"constraint.path_position", "Position"}, {"constraint.path_position_percent", "Position in percent"},
            {"constraint.path_spacing", "Spacing"}, {"constraint.path_spacing_percent", "Spacing in percent"},
            {"constraint.path_rotation_mix", "Rotation mix", true}, {"constraint.path_tangent", "Follow tangent"}};
        static constexpr inspector::RowSpec physics[] = {
            {"constraint.physics_inertia", "Inertia"}, {"constraint.physics_damping", "Damping"},
            {"constraint.physics_strength", "Strength"}, {"constraint.physics_force_x", "Force X"},
            {"constraint.physics_force_y", "Force Y"}};
        static constexpr inspector::SectionSpec sections[] = {
            {"Constraint", general}, {"IK", ik}, {"Influence", influence}, {"Offset", offset, false},
            {"Path", path}, {"Physics", physics}};
        constraint_rows_ = make_property_rows("constraint", sections, parent);
        layout.addWidget(constraint_rows_);
        path_chain_ = new inspector::OrderedList("dynamo.inspector.constraint.chain",
            {.title = "Path bones", .add = "Add bone", .item = "bone",
             .hint = "The first bone starts at the path position. Each next bone follows at the spacing.",
             .minimum = 1, .unique = true},
            [this](std::vector<inspector::Value> bones) { edit_path_chain(bones); }, &parent);
        layout.addWidget(path_chain_);
    }
    /// The one inspected constraint, or nothing for other selections.
    std::optional<ObjectRecord> inspected_constraint() const {
        if (inspected_objects_.size() != 1) return std::nullopt;
        auto record = viewport_.inspector_source(inspected_objects_.front());
        return record && std::holds_alternative<ConstraintDefinition>(record->rig) ? std::move(record) : std::nullopt;
    }
    /// Names the kind and references, which stay readable where only some values can be edited, and reports problems.
    void refresh_constraint_details() {
        const auto record = inspected_constraint();
        constraint_details_->setVisible(record.has_value());
        if (!record) return;
        auto details = describe_constraint(std::get<ConstraintDefinition>(record->rig));
        if (const auto overlay = viewport_.inspect_constraint_overlay(record->id);
            overlay && !overlay->diagnostic.isEmpty())
            details += "\n" + overlay->diagnostic;
        constraint_details_->setText(details);
    }
    void refresh_constraint() {
        refresh_constraint_details();
        const auto record = inspected_constraint();
        const auto* path = record ? std::get_if<ConstraintDefinition>(&record->rig) : nullptr;
        const bool shown = path && path->kind == ConstraintKind::path && master_setup();
        path_chain_->setVisible(shown);
        if (!shown) return;
        std::vector<inspector::OrderedList::Entry> bones, chain;
        for (const auto& bone : rig_records<BoneDefinition>(record->parent)) bones.emplace_back(rig_item_name(bone), bone.id);
        for (const auto id : path->path_bones)
            if (const auto bone = viewport_.document().object(id)) chain.emplace_back(rig_item_name(*bone), id);
        path_chain_->set(std::move(bones), std::move(chain));
    }
    void edit_path_chain(const std::vector<inspector::Value>& bones) {
        const auto record = inspected_constraint();
        if (!record || bones.empty() || !inspector_current() || !master_setup()) return;
        auto edited = std::get<ConstraintDefinition>(record->rig);
        edited.path_bones.clear();
        for (const auto& bone : bones) edited.path_bones.push_back(std::get<ObjectId>(bone));
        edited.bone = edited.path_bones.front();
        submit_definition(record->id, std::move(edited), *constraint_rows_);
    }
    inspector::PropertyRows* make_property_rows(const QString& name, std::span<const inspector::SectionSpec> sections,
                                                QWidget& parent) {
        const auto report = [this](auto apply) {
            property_problem_.clear();
            apply();
            for (auto* rows : row_groups()) rows->set_problem(property_problem_);
            shape_problem_->hide();
        };
        return new inspector::PropertyRows(name, sections, {
            [this](const inspector::Property& field) { return row_state(field); },
            [this, report](const inspector::Property& field, const inspector::Value& value) {
                if (const auto* image = std::get_if<AssetId>(&value); image && !viewport_.can_load_artwork(*image)) {
                    const QString problem = "The selected artwork is missing, inaccessible, or not a supported PNG.";
                    for (auto* rows : row_groups()) {
                        rows->refresh();
                        rows->set_problem(problem);
                    }
                    return;
                }
                report([&] { apply_property(field, value); });
            },
            [this, report](const inspector::Property& field) {
                const auto state = row_state(field);
                if (!state) return;
                if (state->overridden) report([&] { apply_property(field, state->value, true); });
                else if (const auto initial = field.default_value ? field.default_value() : std::nullopt)
                    report([&] { apply_property(field, *initial); });
            },
            [this](const inspector::Property& field) {
                const auto state = row_state(field);
                if (const auto* current = state ? std::get_if<QColor>(&state->value) : nullptr)
                    pick_color(field, *current);
            },
            [this](const inspector::Property& field) {
                const auto index = property_selector_->findText(field.label);
                if (index < 0) return false;
                property_selector_->setCurrentIndex(index);
                return begin_property_scrub();
            },
            [this](double distance) {
                preview_property_scrub(distance);
                return property_scrub_ ? std::optional{property_scrub_->value} : std::nullopt;
            },
            [this](bool apply) { finish_property_scrub(apply); }}, &parent);
    }
    // Lists the constraints that move the selected bone, then those that aim at it. Each entry selects its constraint.
    void build_bone_constraints(QWidget& parent, QVBoxLayout& layout) {
        bone_constraints_ = new QWidget(&parent);
        bone_constraints_->setObjectName("dynamo.inspector.bone.constraints");
        auto* column = new QVBoxLayout(bone_constraints_);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(4);
        auto* body = new QWidget(bone_constraints_);
        bone_constraints_toggle_ = inspector::section_toggle("Constraints", *body, *bone_constraints_);
        column->addWidget(bone_constraints_toggle_);
        column->addWidget(body);
        bone_constraint_rows_ = new QVBoxLayout(body);
        bone_constraint_rows_->setContentsMargins(12, 0, 0, 2);
        bone_constraints_empty_ = new QLabel("No constraint moves this bone.", body);
        bone_constraints_empty_->setWordWrap(true);
        bone_constraint_rows_->addWidget(bone_constraints_empty_);
        add_constraint_ = new QPushButton("Add constraint", body);
        add_constraint_->setObjectName("dynamo.inspector.bone.add-constraint");
        add_constraint_->setFocusPolicy(Qt::StrongFocus);
        auto* menu = new QMenu(add_constraint_);
        menu->setToolTipsVisible(true);
        QObject::connect(menu, &QMenu::aboutToShow, &connection_context_, [this, menu] {
            menu->clear();
            ui::add_commands(*menu, actions_, ui::add_constraints);
        });
        add_constraint_->setMenu(menu);
        bone_constraint_rows_->addWidget(add_constraint_);
        bone_targets_label_ = new QLabel("Constraints that target this bone", body);
        bone_targets_label_->setWordWrap(true);
        bone_targets_label_->setObjectName("dynamo.inspector.bone.targeted-by");
        bone_constraint_rows_->addWidget(bone_targets_label_);
        bone_constraints_->hide();
        layout.addWidget(bone_constraints_);
    }
    void refresh_bone_constraints() {
        static constexpr std::array kinds{"Aim / One-Bone IK", "Two-Bone IK", "Transform", "Path", "Physics"};
        const auto bone = inspected_objects_.size() == 1 ? viewport_.document().object(inspected_objects_.front())
                                                         : std::nullopt;
        const bool shown = bone && std::holds_alternative<BoneDefinition>(bone->rig);
        bone_constraints_->setVisible(shown);
        if (!shown) return;
        add_constraint_->setEnabled(master_setup());
        std::vector<BoneConstraint> entries, targeting;
        for (const auto& record : rig_records<ConstraintDefinition>(skeleton_owner(bone->id))) {
            const auto& constraint = std::get<ConstraintDefinition>(record.rig);
            const auto entry = [&](bool targets) {
                return BoneConstraint{record.id,
                    QStringLiteral("%1 · %2%3").arg(QString::fromStdString(record.name),
                        QString::fromLatin1(kinds.at(static_cast<std::size_t>(constraint.kind))),
                        constraint.enabled ? QString{} : QStringLiteral(" · off")),
                    describe_constraint(constraint), targets};
            };
            if (constraint.bone == bone->id || constraint.child == bone->id ||
                std::ranges::contains(constraint.path_bones, bone->id)) entries.push_back(entry(false));
            if (constraint.target == bone->id) targeting.push_back(entry(true));
        }
        bone_constraints_empty_->setVisible(entries.empty());
        bone_targets_label_->setVisible(!targeting.empty());
        entries.insert(entries.end(), targeting.begin(), targeting.end());
        // Keep the buttons, and keyboard focus with them, while the list stays the same.
        if (entries == bone_constraint_entries_) return;
        bone_constraint_entries_ = std::move(entries);
        for (auto* button : bone_constraint_links_) {
            button->hide();
            button->deleteLater();
        }
        bone_constraint_links_.clear();
        QWidget* last = bone_constraints_toggle_;
        const auto follow = [&last](QWidget* next) {
            QWidget::setTabOrder(last, next);
            last = next;
        };
        bool targets = false;
        for (const auto& entry : bone_constraint_entries_) {
            if (entry.targets && !std::exchange(targets, true)) follow(add_constraint_);
            auto* link = new QPushButton(add_constraint_->parentWidget());
            // A name may contain an ampersand, which would otherwise mark a mnemonic.
            link->setText(QString(entry.label).replace("&", "&&"));
            link->setAccessibleName("Select constraint " + entry.label);
            link->setToolTip(entry.detail);
            link->setFocusPolicy(Qt::StrongFocus);
            // A long name must not widen the panel.
            link->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            QObject::connect(link, &QPushButton::clicked, &connection_context_, [this, id = entry.id] {
                if (!viewport_.document().object(id)) return;
                viewport_.select_object(id);
                refresh();
                if (const auto order = constraint_rows_->focus_order(); !order.empty())
                    order.front()->setFocus(Qt::OtherFocusReason);
            });
            bone_constraint_rows_->insertWidget(targets ? bone_constraint_rows_->count()
                                                        : bone_constraint_rows_->indexOf(add_constraint_), link);
            link->show();
            follow(link);
            bone_constraint_links_.push_back(link);
        }
        if (!targets) follow(add_constraint_);
    }
    void reveal_field(const QString& field) {
        refresh();
        show_inspector();
        for (auto* rows : row_groups())
            if (rows->reveal(field)) break;
        scroll_to_focus();
    }
    void reveal_list(inspector::OrderedList& list) {
        refresh();
        show_inspector();
        list.reveal();
        scroll_to_focus();
    }
    void show_inspector() {
        auto* dock = window_.findChild<QDockWidget*>("inspector");
        dock->show();
        dock->raise();
    }
    /// Scrolls the panel to the focused field once a newly opened section has its size.
    void scroll_to_focus() {
        QTimer::singleShot(0, &connection_context_, [this] {
            auto* focused = QApplication::focusWidget();
            auto* dock = window_.findChild<QDockWidget*>("inspector");
            if (!focused || !dock->isAncestorOf(focused)) return;
            for (auto* area : dock->findChildren<QScrollArea*>())
                if (area->isAncestorOf(focused)) area->ensureWidgetVisible(focused);
        });
    }
    std::optional<inspector::FieldState> row_state(const inspector::Property& field) const {
        std::vector<ObjectRecord> records;
        for (const auto id : inspected_objects_) {
            auto record = viewport_.inspector_source(id);
            if (!record) return std::nullopt;
            records.push_back(std::move(*record));
        }
        const auto animate = animating_();
        if (records.empty() || !property_applies(field, records, animate, viewport_.authoring_pose())) return std::nullopt;
        // In setup the Deform section of the mesh already holds the strength of its stages.
        if (field.stack_owner && !animate && !std::holds_alternative<StackStrengthDefinition>(records.front().rig))
            return std::nullopt;
        if (field.id.startsWith("drive.") && !rig_setup(records.front().id)) return std::nullopt;
        const auto current = evaluate_property(field);
        if (!current) return std::nullopt;
        inspector::FieldState state;
        state.value = current->value;
        state.mixed = current->mixed;
        state.keys = current->keys;
        state.objects = records.size();
        const bool posed = viewport_.authoring_pose() && !animate;
        const bool character = (posed && viewport_.previewed_character()) ||
            (field.id.startsWith("mesh_attachment.uv_") && uv_character());
        state.writable = (field.write || field.stack_owner) && (character || (inspector_local_selection_ && !posed));
        const auto initial = field.default_value ? field.default_value() : std::nullopt;
        state.overridden = current->overridden > 0;
        state.resettable = character ? state.overridden
                                     : !animate && initial && (state.mixed || *initial != state.value);
        if (field.id == "attachment.image") {
            auto [cached, added] = row_options_.try_emplace(field.id);
            if (added)
                for (const auto id : viewport_.document().asset_ids())
                    cached->second.emplace_back(QString::fromStdString(viewport_.document().asset(id)->path), id);
            state.options = cached->second;
            state.writable = state.writable && master_setup();
        } else if (field.id == "mesh_attachment.mesh" || field.id == "mesh_attachment.source") {
            const auto& first = std::get<MeshAttachmentDefinition>(records.front().rig);
            const auto owner = skeleton_owner(records.front().id);
            // Several attachments share meshes only within one rig, and sources only of one mesh.
            state.writable = state.writable && master_setup() && owner && std::ranges::all_of(records, [&](const auto& record) {
                return skeleton_owner(record.id) == owner && (field.id == "mesh_attachment.mesh" ||
                    std::get<MeshAttachmentDefinition>(record.rig).mesh == first.mesh);
            });
            auto [cached, added] = row_options_.try_emplace(field.id);
            if (added && owner) cached->second = mesh_choices(field.id, owner, first.mesh);
            state.options = cached->second;
        } else if (field.id.startsWith("attachment.basis_") || field.id.startsWith("mesh_attachment.inherit_")) {
            state.writable = state.writable && master_setup();
        } else if (field.id == "warp_point.column" || field.id == "warp_point.row") {
            // Keys and bindings follow the cell, so a point keeps it.
            state.writable = state.resettable = false;
        } else if (field.id == "constraint.bend") {
            state.options = {{"Negative", -1}, {"Positive", 1}};
        } else if (field.id == "constraint.bone" || field.id == "constraint.child" || field.id == "constraint.target") {
            const auto& first = std::get<ConstraintDefinition>(records.front().rig);
            // Several constraints share choices only within one rig and kind, and children only of one bone.
            state.writable = state.writable && master_setup() && std::ranges::all_of(records, [&](const auto& record) {
                const auto& other = std::get<ConstraintDefinition>(record.rig);
                return record.parent == records.front().parent && other.kind == first.kind &&
                    (field.id != "constraint.child" || other.bone == first.bone);
            });
            auto [cached, added] = row_options_.try_emplace(field.id);
            if (added) cached->second = constraint_choices(field.id, records.front().parent, first);
            state.options = cached->second;
        } else if (field.id == "clipping.inverse" || field.id == "path.closed") {
            state.writable = state.writable && master_setup();
        } else if (field.id == "clipping.end_slot") {
            const auto owner = skeleton_owner(records.front().id);
            state.writable = state.writable && master_setup() && owner &&
                std::ranges::all_of(records, [&](const auto& record) { return skeleton_owner(record.id) == owner; });
            auto [cached, added] = row_options_.try_emplace(field.id);
            // A mask cannot end at its own slot.
            if (added && owner)
                for (const auto& slot : rig_records<SlotDefinition>(owner))
                    if (!std::ranges::contains(records, slot.id, &ObjectRecord::parent))
                        cached->second.emplace_back(rig_item_name(slot), slot.id);
            state.options = cached->second;
        } else if (field.id == "slot.parent") {
            const auto owner = skeleton_owner(records.front().id);
            state.writable = state.writable && master_setup() && owner &&
                std::ranges::all_of(records, [&](const auto& record) { return skeleton_owner(record.id) == owner; });
            auto [cached, added] = row_options_.try_emplace(field.id);
            if (added && owner)
                for (const auto& bone : rig_records<BoneDefinition>(owner))
                    cached->second.emplace_back(rig_item_name(bone), bone.id);
            state.options = cached->second;
        } else if (field.id == "slot.key") {
            // The default hides the slot. Hidden is an explicit choice in the list instead.
            state.resettable = false;
            // A slot can use the keys that skins map for it. Several slots share only common keys.
            auto [cached, added] = row_options_.try_emplace(field.id);
            if (added) {
                std::map<std::string, std::size_t> keys;
                for (const auto& record : records) {
                    std::set<std::string> own;
                    for (const auto& skin : rig_records<SkinDefinition>(skeleton_owner(record.id)))
                        for (const auto& entry : std::get<SkinDefinition>(skin.rig).entries)
                            if (entry.slot == record.id) own.insert(entry.key);
                    for (const auto& key : own) ++keys[key];
                }
                cached->second.emplace_back("Hidden", QString{});
                for (const auto& [key, count] : keys)
                    if (count == records.size() && !key.empty())
                        cached->second.emplace_back(QString::fromStdString(key), QString::fromStdString(key));
            }
            state.options = cached->second;
            const auto& key = std::get<QString>(state.value);
            if (!state.mixed && !std::ranges::contains(state.options, state.value, &std::pair<QString, inspector::Value>::second))
                state.options.emplace_back(key + " (not in any skin)", key);
        }
        return state;
    }
    std::vector<std::pair<QString, inspector::Value>> constraint_choices(const QString& field, ObjectId rig,
                                                                       const ConstraintDefinition& constraint) const {
        std::vector<std::pair<QString, inspector::Value>> choices;
        const auto add = [&](const ObjectRecord& record) { choices.emplace_back(rig_item_name(record), record.id); };
        if (field == "constraint.target" && constraint.kind == ConstraintKind::path) {
            for (const auto& slot : rig_records<SlotDefinition>(rig))
                for (const auto id : viewport_.document().ordered_children(slot.id))
                    if (const auto path = viewport_.document().object(id);
                        path && std::holds_alternative<PathAttachmentDefinition>(path->rig)) add(*path);
            return choices;
        }
        if (field == "constraint.child") {
            for (const auto id : child_bones(constraint.bone)) add(*viewport_.document().object(id));
            return choices;
        }
        const bool target = field == "constraint.target";
        if (target && constraint.kind != ConstraintKind::transform) choices.emplace_back("World point", ObjectId{});
        for (const auto& bone : rig_records<BoneDefinition>(rig))
            // Two-bone IK needs a bone that has a child.
            if (target || constraint.kind != ConstraintKind::two_bone || !child_bones(bone.id).empty()) add(bone);
        return choices;
    }
    std::vector<std::pair<QString, inspector::Value>> mesh_choices(const QString& field, ObjectId rig, ObjectId mesh) const {
        std::vector<std::pair<QString, inspector::Value>> choices;
        if (field == "mesh_attachment.mesh") {
            for (const auto& record : rig_records<MeshDefinition>(rig)) choices.emplace_back(rig_item_name(record), record.id);
            return choices;
        }
        choices.emplace_back("None (shared geometry only)", ObjectId{});
        for (const auto& slot : rig_records<SlotDefinition>(rig))
            for (const auto id : viewport_.document().ordered_children(slot.id)) {
                const auto record = viewport_.document().object(id);
                const auto* attachment = record ? std::get_if<MeshAttachmentDefinition>(&record->rig) : nullptr;
                if (attachment && !std::ranges::contains(inspected_objects_, id) && attachment->mesh == mesh &&
                    !attachment->source_attachment) choices.emplace_back(rig_item_name(*record), id);
            }
        return choices;
    }
    /// The previewed linked character that receives texture mapping edits, or nothing when the master does.
    std::optional<ObjectRecord> uv_character() const {
        if (animating_() || !viewport_.previewed_character()) return std::nullopt;
        auto record = viewport_.document().object(viewport_.previewed_character());
        const auto* link = record ? std::get_if<CharacterDefinition>(&record->rig) : nullptr;
        return link && !link->external ? std::move(record) : std::nullopt;
    }
    std::vector<ObjectId> child_bones(ObjectId parent) const {
        std::vector<ObjectId> bones;
        for (const auto id : viewport_.document().ordered_children(parent))
            if (const auto record = viewport_.document().object(id);
                record && std::holds_alternative<BoneDefinition>(record->rig)) bones.push_back(id);
        return bones;
    }
    void pick_color(const inspector::Property& field, const QColor& current) {
        const auto session = property_session_;
        const auto revision = property_revision_;
        const auto selection = inspected_objects_;
        const auto options = QColorDialog::ShowAlphaChannel;
        const auto color = QColorDialog::getColor(current, &window_, "Property Color",
            QApplication::testAttribute(Qt::AA_DontUseNativeDialogs)
                ? options | QColorDialog::DontUseNativeDialog : QColorDialog::ColorDialogOptions(options));
        if (color.isValid() && session == property_session_ && revision == property_revision_ &&
            selection == inspected_objects_) apply_property(field, color);
    }
    struct EvaluatedProperty {
        inspector::Value value;
        bool mixed = false;
        std::size_t keys = 0, overridden = 0;
    };
    /// Reads a field across the inspected objects, including character overrides and the animated pose.
    std::optional<EvaluatedProperty> evaluate_property(const inspector::Property& field) const {
        const auto linked = viewport_.authoring_pose() && !animating_() ? viewport_.document().object(viewport_.previewed_character())
                                                       : std::nullopt;
        const auto* character = linked ? std::get_if<CharacterDefinition>(&linked->rig) : nullptr;
        std::optional<inspector::Value> first;
        bool mixed = false;
        std::size_t keys = 0, overridden = 0;
        const auto mapped = field.id.startsWith("mesh_attachment.uv_") ? uv_character() : std::nullopt;
        for (const auto id : inspected_objects_) {
            auto record = viewport_.inspector_source(id);
            if (!record) return std::nullopt;
            if (mapped)
                if (const auto& regions = std::get<CharacterDefinition>(mapped->rig).regions;
                    regions.contains(id) && regions.at(id).uv_transform)
                    if (auto* attachment = std::get_if<MeshAttachmentDefinition>(&record->rig)) {
                        attachment->uv_transform = *regions.at(id).uv_transform;
                        ++overridden;
                    }
            auto value = read_property(field, *record);
            if (!value) return std::nullopt;
            if (character) {
                if (field.id == "bone.length") {
                    const auto found = character->bones.find(id);
                    if (found != character->bones.end() && found->second.length) { value = *found->second.length; ++overridden; }
                } else if (field.id == "constraint.mix") {
                    const auto found = character->constraints.find(id);
                    if (found != character->constraints.end() && found->second.mix) { value = *found->second.mix; ++overridden; }
                } else if (field.id == "constraint.bend") {
                    const auto found = character->constraints.find(id);
                    if (found != character->constraints.end() && found->second.bend) { value = *found->second.bend; ++overridden; }
                } else if (field.id == "control.value") {
                    const auto found = character->controls.find(id);
                    if (found != character->controls.end()) { value = found->second; ++overridden; }
                }
            }
            if (animating_() && field.channel && property_animation_) {
                const auto target = field.stack_owner ? stack_property(*record, true)->binding : id;
                if (keyed_here_(target, *field.channel)) ++keys;
                if (const auto* number = std::get_if<double>(&*value))
                    value = property_animation_->deformation_value(target, *field.channel, *number);
                else if (const auto* integer = std::get_if<int>(&*value))
                    value = static_cast<int>(property_animation_->deformation_value(target, *field.channel, *integer));
                else if (const auto* text = std::get_if<QString>(&*value); text && *field.channel == AnimationChannel::attachment)
                    value = QString::fromStdString(property_animation_->inspector_attachment(target, text->toStdString()));
            }
            mixed |= first && *first != *value;
            if (!first) first = std::move(value);
        }
        if (!first) return std::nullopt;
        return EvaluatedProperty{std::move(*first), mixed, keys, overridden};
    }
    void display_property() {
        const auto* field = active_property();
        property_input_->setEnabled(field != nullptr);
        const auto linked = viewport_.authoring_pose() && !animating_() ? viewport_.document().object(viewport_.previewed_character())
                                                       : std::nullopt;
        const auto* character = linked ? std::get_if<CharacterDefinition>(&linked->rig) : nullptr;
        property_reset_->setText(character ? "Reset to Inherited" : "Reset Property");
        const bool writable = field && (field->write || field->stack_owner) &&
                              (character || (inspector_local_selection_ && (!viewport_.authoring_pose() || animating_())));
        property_reset_->setEnabled(writable && (character || field->default_value) && !animating_());
        property_fields_->setRowVisible(property_reset_, property_reset_->isEnabled());
        property_input_->setEnabled(writable);
        property_value_label_->setText("Value");
        if (!field) return;
        const auto evaluated = evaluate_property(*field);
        if (!evaluated) return;
        const auto* first = &evaluated->value;
        const auto [mixed, keys, overridden] = std::tuple{evaluated->mixed, evaluated->keys, evaluated->overridden};
        current_value_ = *first;
        if (keys) property_value_label_->setText(keys == inspected_objects_.size() ? "Value ◆" : "Value ◇");
        else if (character) property_value_label_->setText(overridden == 0 ? "Inherited"
            : overridden == inspected_objects_.size() ? "Override" : "Mixed inheritance");
        property_input_->setToolTip(keys ? QString("%1 selected objects keyed here").arg(keys) : QString{});
        const QSignalBlocker numbers(property_number_), choices(property_choice_), text(property_text_);
        const auto display_number = [&](double value, int precision) {
            property_number_->setDecimals(precision);
            property_number_->setRange(field->minimum, field->maximum);
            property_number_->setSuffix(field->unit);
            property_number_->setPrefix(mixed ? "Mixed · " : "");
            property_number_->setValue(value);
            initial_property_number_ = property_number_->value();
            property_number_->clear_modified();
            property_input_->setCurrentWidget(property_number_);
        };
        if (const auto* number = std::get_if<double>(&*first)) display_number(*number, 6);
        else if (const auto* integer = std::get_if<int>(&*first); integer && field->choices.empty())
            display_number(*integer, 0);
        else if (const auto* str = std::get_if<QString>(&*first)) {
            property_text_->setPlaceholderText(mixed ? "Mixed values" : "");
            property_text_->setText(mixed ? QString{} : *str);
            property_text_->setModified(false);
            property_input_->setCurrentWidget(property_text_);
        } else if (const auto* color = std::get_if<QColor>(&*first)) {
            property_color_->setText(mixed ? QStringLiteral("Mixed colors…") : color->name(QColor::HexArgb));
            property_input_->setCurrentWidget(property_color_);
        } else {
            property_choice_->clear();
            property_choice_->setPlaceholderText("Mixed values");
            int chosen = -1;
            if (const auto* asset = std::get_if<AssetId>(&*first)) {
                auto& project = viewport_.document();
                property_assets_ = project.asset_ids();
                for (const auto id : property_assets_) {
                    if (id == *asset) chosen = property_choice_->count();
                    property_choice_->addItem(QString::fromStdString(project.asset(id)->path));
                }
            } else if (const auto* checked = std::get_if<bool>(&*first)) {
                property_choice_->addItem("Off", false);
                property_choice_->addItem("On", true);
                chosen = *checked ? 1 : 0;
            } else {
                for (qsizetype i = 0; i < field->choices.size(); ++i)
                    property_choice_->addItem(field->choices[i], static_cast<int>(i));
                chosen = std::get<int>(*first);
            }
            property_choice_->setCurrentIndex(mixed ? -1 : chosen);
            property_input_->setCurrentWidget(property_choice_);
        }
    }
    bool begin_property_scrub() {
        const auto* field = active_property();
        if (!field || !property_input_->isEnabled() ||
            (!field->channel && field->id != "drive.scale" && field->id != "drive.offset" &&
                       field->id != "bone.length" && !field->id.startsWith("region.")) ||
            property_input_->currentWidget() != property_number_ || property_scrub_ || numeric_scrub_ || property_revision_ != viewport_.document().revision() ||
            !std::ranges::equal(viewport_.selected_objects(), inspected_objects_)) return false;
        if (animating_() && property_animation_) property_animation_->pause_deformation_playback();
        const auto initial = property_number_->value();
        property_scrub_ = PropertyScrub{field->channel, initial, initial};
        return true;
    }
    void preview_property_scrub(double dx) {
        if (!property_scrub_) return;
        auto& gesture = *property_scrub_;
        const auto delta = std::holds_alternative<int>(current_value_) ? std::round(dx / 10) : dx * 0.01;
        gesture.value = std::clamp(gesture.start + delta, property_number_->minimum(), property_number_->maximum());
        std::vector<AnimationPreviewValue> values;
        ViewportScene::InspectorPreview setup;
        if (dx != 0) {
            const auto* field = active_property();
            for (const auto id : inspected_objects_) {
                if (field && field->stack_owner) {
                    const auto record = viewport_.document().object(id);
                    const auto stage = record ? stack_property(*record, true) : std::nullopt;
                    if (!stage) continue;
                    if (stage->binding) values.push_back({stage->binding, *gesture.channel, gesture.value});
                    else setup.stack[{stage->mesh, stage->operation}] = gesture.value;
                } else if (gesture.channel) values.push_back({id, *gesture.channel, gesture.value});
                else if (field && field->id == "bone.length") setup.lengths.emplace(id, gesture.value);
                else if (field) {
                    auto record = viewport_.inspector_source(id);
                    if (!record) continue;
                    if (const auto* drive = std::get_if<DriveDefinition>(&record->rig)) {
                        auto params = RigPose::DriveParameters{drive->scale, drive->offset};
                        (field->id == "drive.scale" ? params.scale : params.offset) = gesture.value;
                        setup.drives.emplace(id, params);
                    } else if (std::holds_alternative<RegionDefinition>(record->rig)) {
                        field->write(*record, gesture.value);
                        setup.regions.emplace(id, std::get<RegionDefinition>(std::move(record->rig)));
                    }
                }
            }
        }
        viewport_.preview_inspector_values(values, std::move(setup));
        const QSignalBlocker block(property_number_);
        property_number_->setValue(gesture.value);
    }
    void finish_property_scrub(bool commit) {
        if (!property_scrub_) return;
        const auto gesture = *std::exchange(property_scrub_, std::nullopt);
        viewport_.preview_inspector_values({});
        if (commit && gesture.start != gesture.value) {
            if (std::holds_alternative<int>(current_value_)) edit_property(static_cast<int>(gesture.value));
            else edit_property(gesture.value);
        } else display_property();
    }
    void edit_property(const inspector::Value& value, bool inherited = false) {
        const auto* field = active_property();
        if (field && property_input_->isEnabled() && value.index() == current_value_.index())
            apply_property(*field, value, inherited);
    }
    /// Whether the shown values still belong to the current selection, revision, mode and playhead.
    bool inspector_current() const {
        return !refreshing_ && property_revision_ == viewport_.document().revision() &&
            property_session_ == viewport_.project_session() && animating_() == inspector_animate_ &&
            viewport_.authoring_pose() == inspector_pose_ &&
            (!animating_() || viewport_.authoring_tick() == inspected_tick_) &&
            std::ranges::equal(viewport_.selected_objects(), inspected_objects_) &&
            viewport_.previewed_character() == inspector_character_ &&
            (!animating_() || !property_animation_ || property_animation_->hierarchy_clip() == inspector_clip_);
    }
    /// Writes one field of every inspected object as one undo step, or stages it for keying in Animate.
    /// An edit made against an outdated selection, revision or playhead is dropped.
    void apply_property(const inspector::Property& target, const inspector::Value& value, bool inherited = false) {
        auto& project = viewport_.document();
        const auto* field = &target;
        if (!inspector_current()) return;
        if (const auto character = field->id.startsWith("mesh_attachment.uv_") ? uv_character() : std::nullopt) {
            auto edited = std::get<CharacterDefinition>(character->rig);
            for (const auto id : inspected_objects_) {
                auto record = project.object(id);
                if (!record || !std::holds_alternative<MeshAttachmentDefinition>(record->rig)) return;
                auto& attachment = std::get<MeshAttachmentDefinition>(record->rig);
                auto& appearance = edited.regions[id];
                if (inherited) appearance.uv_transform.reset();
                else {
                    if (appearance.uv_transform) attachment.uv_transform = *appearance.uv_transform;
                    field->write(*record, value);
                    appearance.uv_transform = attachment.uv_transform;
                }
                if (appearance == CharacterRegionOverride{}) edited.regions.erase(id);
            }
            if (edited != std::get<CharacterDefinition>(character->rig)) {
                const ProjectCommand command = UpdateRig{character->id, std::move(edited)};
                static_cast<void>(edit_batch(std::span{&command, 1}, {project.id(), property_revision_}));
            }
            inspected_revision_ = 0;
            refresh();
            return;
        }
        if (viewport_.authoring_pose() && !animating_()) {
            const auto character = project.object(viewport_.previewed_character());
            const auto* existing = character ? std::get_if<CharacterDefinition>(&character->rig) : nullptr;
            if (!existing || (!std::holds_alternative<double>(value) && field->id != "constraint.bend")) return;
            if (existing->external && !std::ranges::all_of(inspected_objects_, [this](ObjectId id) {
                    return !viewport_.document().object(id) && viewport_.inspector_source(id).has_value();
                })) return;
            auto edited = *existing;
            for (const auto id : inspected_objects_) {
                if (field->id == "bone.length") {
                    auto& bone = edited.bones[id];
                    bone.length = inherited ? std::nullopt : std::optional{std::get<double>(value)};
                    if (bone == CharacterBoneOverride{}) edited.bones.erase(id);
                } else if (field->id == "constraint.mix") {
                    auto& constraint = edited.constraints[id];
                    constraint.mix = inherited ? std::nullopt : std::optional{std::get<double>(value)};
                    if (constraint == CharacterConstraintOverride{}) edited.constraints.erase(id);
                } else if (field->id == "constraint.bend") {
                    auto& constraint = edited.constraints[id];
                    constraint.bend = inherited ? std::nullopt : std::optional{std::get<int>(value)};
                    if (constraint == CharacterConstraintOverride{}) edited.constraints.erase(id);
                } else if (field->id == "control.value") {
                    if (inherited) edited.controls.erase(id);
                    else edited.controls.insert_or_assign(id, std::get<double>(value));
                }
            }
            if (edited != *existing) {
                const ProjectCommand command = UpdateRig{character->id, std::move(edited)};
                static_cast<void>(edit_batch(std::span{&command, 1}, {project.id(), property_revision_}));
            }
            inspected_revision_ = 0;
            refresh();
            return;
        }
        std::vector<ProjectCommand> commands;
        std::vector<AnimationPreviewValue> keys;
        std::map<ObjectId, MeshDefinition> stack_edits;
        for (const auto id : inspected_objects_) {
            auto record = project.object(id);
            if (!record) return;
            const auto old = read_property(*field, *record);
            if (!old) return;
            if (field->stack_owner) {
                const auto stage = stack_property(*record, animating_());
                if (!stage) return;
                const auto strength = std::get<double>(value);
                if (animating_()) keys.push_back({stage->binding, AnimationChannel::stack_strength, strength});
                else if (strength != stage->strength) {
                    if (!stack_edits.contains(stage->mesh))
                        stack_edits.emplace(stage->mesh, std::get<MeshDefinition>(project.object(stage->mesh)->rig));
                    auto& operations = stack_edits.at(stage->mesh).stack;
                    std::ranges::find(operations, stage->operation, &DeformerOperation::id)->strength = strength;
                }
            } else if (animating_()) {
                if (!field->channel || !property_animation_) return;
                const auto* number = std::get_if<double>(&value);
                if (const auto* text = std::get_if<QString>(&value))
                    keys.push_back({id, *field->channel, 0, text->toStdString()});
                else keys.push_back({id, *field->channel, number ? *number : std::get<int>(value)});
            } else if (*old != value) {
                const auto asset = record->asset;
                const auto parent = record->parent;
                const auto local = record->local;
                field->write(*record, value);
                if (field->id == "constraint.bone")
                    if (auto& constraint = std::get<ConstraintDefinition>(record->rig);
                        constraint.kind == ConstraintKind::two_bone) {
                        // The chain needs a direct child, so another bone brings its first child along.
                        const auto children = child_bones(constraint.bone);
                        constraint.child = children.empty() ? ObjectId{} : children.front();
                    }
                if (auto* attachment = std::get_if<MeshAttachmentDefinition>(&record->rig)) {
                    // A source must share the mesh, and only a source can supply a sequence.
                    if (field->id == "mesh_attachment.mesh") attachment->source_attachment = {};
                    if (!attachment->source_attachment) attachment->inherit_sequence = false;
                }
                if (record->local != local) commands.emplace_back(UpdateTransform{id, record->local});
                else if (record->parent != parent) commands.emplace_back(ReparentObject{id, record->parent});
                else if (record->asset != asset) commands.emplace_back(AssignAsset{id, record->asset});
                else commands.emplace_back(UpdateRig{id, std::move(record->rig)});
            }
        }
        for (auto& [id, mesh] : stack_edits) commands.emplace_back(UpdateRig{id, std::move(mesh)});
        if (field->id == "skin.fallback" && value == inspector::Value{true} && !commands.empty()) {
            // A rig has one fallback skin, so the new one replaces the former one in the same step.
            std::vector<ProjectCommand> cleared;
            std::set<ObjectId> rigs;
            for (const auto id : inspected_objects_) rigs.insert(skeleton_owner(id));
            for (const auto rig : rigs)
                for (const auto& skin : rig_records<SkinDefinition>(rig)) {
                    auto former = std::get<SkinDefinition>(skin.rig);
                    if (!former.fallback || std::ranges::contains(inspected_objects_, skin.id)) continue;
                    former.fallback = false;
                    cleared.emplace_back(UpdateRig{skin.id, std::move(former)});
                }
            commands.insert(commands.begin(), cleared.begin(), cleared.end());
        }
        if (!keys.empty() && property_animation_) property_animation_->stage_inspector_values(keys);
        if (!commands.empty() && keep_children(commands))
            static_cast<void>(edit_batch(commands, {project.id(), property_revision_}));
        inspected_revision_ = 0;
        refresh();
    }

    using TransformScrubLabel = inspector::ScrubLabel;
    using PropertySpinBox = inspector::PropertySpinBox;

    struct NumericScrub {
        std::size_t field;
        double start;
        std::vector<UpdateTransform> original;
    };
    bool begin_numeric_scrub(std::size_t field) {
        const auto& project = viewport_.document();
        if (numeric_scrub_ || inspected_objects_.empty() || !numeric_[field]->isEnabled() || project.revision() != inspected_revision_ ||
            project.id() != document_ || animating_() != inspector_animate_ ||
            viewport_.authoring_pose() != inspector_pose_ ||
            (inspector_animate_ && viewport_.authoring_tick() != inspected_tick_) ||
            !std::ranges::equal(viewport_.selected_objects(), inspected_objects_))
            return false;
        viewport_.prepare_authoring_frame();
        const auto primary = project.object(inspected_objects_.front());
        const auto displayed = primary ? displayed_property(*primary, field, inspector_animate_ || inspector_pose_)
                                       : std::nullopt;
        if (!displayed) return false;
        NumericScrub scrub{field, *displayed, {}};
        for (const auto id : inspected_objects_) {
            const auto object = project.object(id);
            if (!object || !std::holds_alternative<BoneDefinition>(object->rig)) return false;
            const auto local = inspector_animate_ || inspector_pose_
                ? viewport_.authoring_transform(id) : std::optional{object->local};
            if (!local) return false;
            scrub.original.push_back({id, *local});
        }
        if (!viewport_.preview_numeric_transform(scrub.original, true)) return false;
        numeric_scrub_ = std::move(scrub);
        return true;
    }
    void preview_numeric_scrub(double dx) {
        if (!numeric_scrub_) return;
        const auto& scrub = *numeric_scrub_;
        auto* editor = numeric_[scrub.field];
        auto edits = scrub.original;
        const auto delta = dx * (scrub.field >= 6 ? 0.01 : 1.0);
        const auto value = std::clamp(scrub.start + delta, editor->minimum(), editor->maximum());
        for (auto& edit : edits) {
            if (dx == 0) continue;
            if (scrub.field < 2) {
                (scrub.field == 0 ? edit.local.translation.x : edit.local.translation.y) = value;
                continue;
            }
            auto axes = editable_linear_transform(edit.local.linear);
            if (!axes) return;
            switch (scrub.field) {
            case 5: axes->rotation = value * std::numbers::pi / 180; break;
            case 6: axes->scale.x = value; break;
            case 7: if (value == 0) return; axes->scale.y = value; break;
            case 8: axes->shear = value; break;
            default: return;
            }
            edit.local.linear = Transform2D::from_components({}, axes->rotation, axes->scale, {axes->shear, 0}).linear;
        }
        if (!viewport_.preview_numeric_transform(edits, false)) {
            finish_numeric_scrub(false);
            return;
        }
        const QSignalBlocker blocked(editor);
        editor->setPrefix({});
        editor->setValue(value);
        publish_transform_state();
    }
    void finish_numeric_scrub(bool commit) {
        if (!numeric_scrub_) return;
        numeric_scrub_.reset();
        viewport_.finish_numeric_transform(commit);
        inspected_revision_ = 0;
        refresh();
    }
    std::optional<NumericScrub> numeric_scrub_;

    // One entry for each numeric Inspector field. Only the transform fields use it.
    static constexpr std::array transform_channels{
        AnimationChannel::translation_x, AnimationChannel::translation_y,
        AnimationChannel::translation_x, AnimationChannel::translation_x, AnimationChannel::draw_order,
        AnimationChannel::rotation, AnimationChannel::scale_x, AnimationChannel::scale_y,
        AnimationChannel::shear_x};
    static constexpr std::size_t transform_numeric(TransformField field) {
        const auto index = static_cast<std::size_t>(field);
        return index < 2 ? index : index + 3;
    }
    static constexpr AnimationChannel target_channel(TransformField field) {
        return field == TransformField::y ? AnimationChannel::constraint_y : AnimationChannel::constraint_x;
    }
    /// The world position of the one inspected constraint target, when it can be moved.
    std::optional<Vector2> displayed_target() const {
        return inspected_objects_.size() == 1 ? viewport_.movable_target(inspected_objects_.front()) : std::nullopt;
    }
    struct WorldPosition {
        ObjectId object;
        Transform2D parent, local;
        Vector2 position;
        bool operator==(const WorldPosition&) const = default;
    };
    /// World positions of the inspected objects while the World axes are chosen. Empty when a selected object has no
    /// single position of its own, such as a bone whose parent is selected too. The strip shows local values then.
    std::vector<WorldPosition> displayed_world_positions() const {
        std::vector<WorldPosition> result;
        if (!viewport_.world_axes() || !numeric_[0]->isEnabled()) return result;
        for (const auto id : inspected_objects_) {
            const auto parent = viewport_.transform_parent(id);
            const auto local = viewport_.displayed_transform(id, inspector_animate_ || inspector_pose_);
            if (!parent || !local) return {};
            result.push_back({id, *parent, *local, parent->local_to_world(local->translation)});
        }
        return result;
    }
    /// Moves every selected object to one world X or Y in one undo step. Its parent and the other axis stay.
    void edit_world_position(TransformField field, double value, std::span<const WorldPosition> before) {
        auto& project = viewport_.document();
        const bool pose = animating_() || viewport_.authoring_pose();
        if (refreshing_ || project.id() != document_ || project.revision() != inspected_revision_ ||
            animating_() != inspector_animate_ || viewport_.authoring_pose() != inspector_pose_ ||
            viewport_.previewed_character() != inspector_character_ ||
            (animating_() && viewport_.authoring_tick() != inspected_tick_) ||
            !std::ranges::equal(viewport_.selected_objects(), inspected_objects_)) return;
        std::vector<UpdateTransform> moves;
        for (const auto& object : before) {
            auto position = object.position;
            (field == TransformField::x ? position.x : position.y) = value;
            const auto inverse = object.parent.inverse();
            if (!inverse) return;
            if (position == object.position) continue;
            auto local = object.local;
            local.translation = inverse->local_to_world(position);
            moves.push_back({object.object, local});
        }
        if (moves.empty()) return;
        if (pose) {
            if (!viewport_.apply_authoring_transforms(moves))
                window_.statusBar()->showMessage("The selected pose changed before the edit could be applied.", 4000);
        } else {
            std::vector<ProjectCommand> commands(moves.begin(), moves.end());
            if (!keep_children(commands)) return;
            if (const auto result = project.execute(commands, {document_, inspected_revision_}); !result)
                window_.statusBar()->showMessage(QString::fromStdString(result.error().detail), 4000);
        }
        inspected_revision_ = 0;
        refresh();
        viewport_.redraw();
    }
    void publish_transform_state() {
        if (!transform_state_changed_) return;
        const bool animate = animating_();
        TransformState state;
        published_target_ = displayed_target();
        if (published_target_) {
            published_positions_.clear();
            state.world = state.position_only = true;
            for (const auto field : {TransformField::x, TransformField::y}) {
                auto& value = state.values[static_cast<std::size_t>(field)];
                value.enabled = true;
                value.value = field == TransformField::x ? published_target_->x : published_target_->y;
                if (animate && keyed_here_(inspected_objects_.front(), target_channel(field)))
                    value.keys = TransformValue::Keys::all;
            }
            transform_state_changed_(state);
            return;
        }
        published_positions_ = displayed_world_positions();
        state.world = !published_positions_.empty();
        for (std::size_t i = 0; i < transform_field_count; ++i) {
            const auto index = transform_numeric(static_cast<TransformField>(i));
            const auto* field = numeric_[index];
            auto& value = state.values[i];
            value.enabled = field->isEnabled() && !inspected_objects_.empty();
            if (!value.enabled) continue;
            value.value = field->value();
            value.mixed = !field->prefix().isEmpty();
            if (state.world && i < 2) {
                const auto axis = [i](const WorldPosition& at) { return i == 0 ? at.position.x : at.position.y; };
                value.value = axis(published_positions_.front());
                value.mixed = std::ranges::any_of(published_positions_, [&](const auto& at) {
                    return std::abs(axis(at) - value.value) > 1e-9;
                });
            }
            if (!animate) continue;
            const auto keys = std::ranges::count_if(inspected_objects_, [&](ObjectId object) {
                return keyed_here_(object, transform_channels[index]);
            });
            value.keys = keys == 0 ? TransformValue::Keys::none
                : std::cmp_equal(keys, inspected_objects_.size()) ? TransformValue::Keys::all : TransformValue::Keys::some;
        }
        transform_state_changed_(state);
    }

    /// Dragging and unkeyed poses change the transform on screen without a new revision.
    void follow_displayed_transform() {
        if (inspected_objects_.size() != 1 || numeric_scrub_ || property_scrub_) return;
        const bool pose = inspector_animate_ || inspector_pose_;
        auto record = viewport_.document().object(inspected_objects_.front());
        const auto local = record ? viewport_.displayed_transform(record->id, pose) : std::nullopt;
        if (!local) return;
        record->local = *local;
        bool changed = false;
        for (std::size_t i = 0; i < transform_field_count; ++i) {
            const auto index = transform_numeric(static_cast<TransformField>(i));
            auto* field = numeric_[index];
            const auto value = field->isEnabled() ? property_number(*record, index) : std::nullopt;
            // A number that is being typed stays.
            if (!value || field->modified() || std::abs(*value - displayed_numbers_[index]) < 1e-6) continue;
            const QSignalBlocker blocked(field);
            field->setValue(*value);
            displayed_numbers_[index] = field->value();
            field->clear_modified();
            changed = true;
        }
        if (changed) publish_transform_state();
    }

    void refresh_key_state(bool animate) {
        key_edited_->setVisible(animate && !inspected_objects_.empty());
        for (std::size_t i = 0; i < scrub_labels_.size(); ++i) {
            auto* label = scrub_labels_[i];
            if (!label) continue;
            const auto count = animate ? std::ranges::count_if(inspected_objects_, [&](ObjectId object) {
                return keyed_here_(object, transform_channels[i]);
            }) : 0;
            const auto name = numeric_[i]->accessibleName();
            label->setText(count == 0 ? name : name + (std::cmp_equal(count, inspected_objects_.size())
                                                        ? QStringLiteral(" ◆") : QStringLiteral(" ◇")));
            label->setAccessibleDescription(count == 0 ? QString{} : tr_key_count(count));
        }
    }
    QString tr_key_count(std::ptrdiff_t count) const {
        return QString("%1 of %2 selected objects have a key at the playhead")
            .arg(count).arg(inspected_objects_.size());
    }

    static bool transform_field(std::size_t field) { return field < 2 || field >= 5; }
    std::optional<double> displayed_property(ObjectRecord record, std::size_t field, bool pose) const {
        if (pose && transform_field(field)) {
            const auto local = viewport_.authoring_transform(record.id);
            if (!local) return std::nullopt;
            record.local = *local;
        } else if (pose) return std::nullopt;
        return property_number(record, field);
    }
    static std::optional<double> property_number(const ObjectRecord& record, std::size_t field) {
        const bool transformable = record.rig.index() <= 2 || std::holds_alternative<RegionDefinition>(record.rig) ||
                                   std::holds_alternative<MeshAttachmentDefinition>(record.rig) ||
                                   std::holds_alternative<PointAttachmentDefinition>(record.rig) ||
                                   std::holds_alternative<BoundingBoxAttachmentDefinition>(record.rig) ||
                                   std::holds_alternative<ClippingAttachmentDefinition>(record.rig) ||
                                   std::holds_alternative<ReferenceImageDefinition>(record.rig);
        if (field >= 5 && transformable) {
            const auto components = editable_linear_transform(record.local.linear);
            if (!components) return std::nullopt;
            switch (field) {
            case 5: return components->rotation * 180 / std::numbers::pi;
            case 6: return components->scale.x;
            case 7: return components->scale.y;
            case 8: return components->shear;
            default: return std::nullopt;
            }
        }
        if (field < 2 && transformable)
            return field == 0 ? record.local.translation.x : record.local.translation.y;
        if (field == 2)
            if (const auto* bone = std::get_if<BoneDefinition>(&record.rig)) return bone->length;
        if (field == 3)
            if (const auto* constraint = std::get_if<ConstraintDefinition>(&record.rig)) return constraint->mix;
        if (field == 4)
            if (const auto* slot = std::get_if<SlotDefinition>(&record.rig)) return slot->order;
        return std::nullopt;
    }
    void refresh_multiple(const Project& project, bool animate) {
        name_->clear();
        name_->setEnabled(false);
        for (std::size_t field = 0; field < numeric_.size(); ++field) {
            auto* editor = numeric_[field];
            const QSignalBlocker block(editor);
            std::optional<double> first;
            bool mixed = false;
            bool available = true;
            for (const auto id : inspected_objects_) {
                const auto item = project.object(id);
                const auto value = item ? displayed_property(*item, field, animate || viewport_.authoring_pose()) : std::nullopt;
                if (!value || *value < editor->minimum() || *value > editor->maximum()) {
                    available = false;
                    break;
                }
                if (!first) first = value;
                mixed = mixed || *first != *value;
            }
            editor->setEnabled(available);
            editor->setPrefix(available && mixed ? QStringLiteral("Mixed · ") : QString{});
            editor->setSpecialValueText(available ? QString{} : QStringLiteral("—"));
            editor->setValue(available ? *first : editor->minimum());
            displayed_numbers_[field] = editor->value();
            editor->clear_modified();
        }
        inspector_->setText(QStringLiteral("%1 objects selected").arg(inspected_objects_.size()));
    }

    enum class DropPosition { above, onto, below };
    /// The tree has the name, the hidden type and the eye, which is drawn first.
    static constexpr int eye_column = 2;
    /// A short dim text at the end of a hierarchy row.
    static constexpr int note_role = Qt::UserRole + 6;
    /// 2 on the row of an object that was put away, 1 on the rows it took along.
    static constexpr int away_role = Qt::UserRole + 7;
    static constexpr int note_gap = 8;
    /// Escape empties a search field. In an empty field the key keeps its usual meaning.
    class EscapeClears final : public QObject {
      public:
        explicit EscapeClears(QLineEdit& field) : QObject(&field), field_(field) {}
        bool eventFilter(QObject*, QEvent* event) override {
            if (event->type() != QEvent::KeyPress && event->type() != QEvent::ShortcutOverride) return false;
            const auto* key = static_cast<QKeyEvent*>(event);
            if (key->key() != Qt::Key_Escape || key->modifiers() != Qt::NoModifier || field_.text().isEmpty()) return false;
            if (event->type() == QEvent::KeyPress) field_.clear();
            event->accept();
            return true;
        }

      private:
        QLineEdit& field_;
    };
    /// The type filter of the hierarchy: a menu with one checked type. The first entry shows every type.
    class KindFilter final : public QMenu {
      public:
        explicit KindFilter(QWidget* parent) : QMenu(parent), group_(this) {
            QObject::connect(&group_, &QActionGroup::triggered, this, [this](QAction* action) {
                setCurrentIndex(static_cast<int>(group_.actions().indexOf(action)));
            });
        }
        void add(const QString& text, const QIcon& icon) {
            auto* action = addAction(icon, text);
            action->setCheckable(true);
            action->setChecked(group_.actions().isEmpty());
            group_.addAction(action);
        }
        [[nodiscard]] int currentIndex() const { return index_; }
        [[nodiscard]] QString currentText() const { return group_.actions().at(index_)->text(); }
        [[nodiscard]] QIcon currentIcon() const { return group_.actions().at(index_)->icon(); }
        void setCurrentIndex(int index) {
            group_.actions().at(index)->setChecked(true);
            if (std::exchange(index_, index) != index && changed) changed();
        }
        void setCurrentText(const QString& text) {
            const auto actions = group_.actions();
            for (qsizetype i = 0; i < actions.size(); ++i)
                if (actions[i]->text() == text) return setCurrentIndex(static_cast<int>(i));
        }
        std::function<void()> changed;

      private:
        QActionGroup group_;
        int index_{};
    };
    /// The name field that lies on a hierarchy row.
    class RowName final : public QLineEdit {
      public:
        RowName(QWidget* parent, const QString& name, std::function<void(const QString&)> commit)
            : QLineEdit(name, parent), before_(QApplication::focusWidget()), commit_(std::move(commit)) {
            setObjectName("dynamo.hierarchy.name");
            setAccessibleName("Object name");
        }
        void finish(bool keep) {
            if (!commit_) return;
            const auto commit = std::exchange(commit_, {});
            hide();
            deleteLater();
            if (keep) commit(text());
        }
        /// False once the name is taken or left. The field itself goes away a little later.
        [[nodiscard]] bool is_open() const { return static_cast<bool>(commit_); }

      protected:
        void keyPressEvent(QKeyEvent* event) override {
            const bool enter = event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter;
            if (!enter && event->key() != Qt::Key_Escape) return QLineEdit::keyPressEvent(event);
            // The hierarchy below would open the search with Enter.
            event->accept();
            const auto before = before_;
            finish(enter);
            if (before) before->setFocus(Qt::OtherFocusReason);
        }
        void focusOutEvent(QFocusEvent* event) override {
            QLineEdit::focusOutEvent(event);
            if (event->reason() != Qt::ActiveWindowFocusReason && event->reason() != Qt::PopupFocusReason) finish(true);
        }

      private:
        QPointer<QWidget> before_;
        std::function<void(const QString&)> commit_;
    };
    class HierarchyTree final : public QTreeWidget {
      public:
        explicit HierarchyTree(QWidget* parent) : QTreeWidget(parent) {
            setDragEnabled(true);
            setAcceptDrops(true);
            setDragDropMode(QAbstractItemView::DragDrop);
        }
        std::function<bool(ObjectId)> begin;
        std::function<bool(ObjectId, DropPosition)> accepts, commit;
        /// Whether the dragged rows can only go onto this row, not beside it.
        std::function<bool(ObjectId)> whole_row;
        std::function<QString()> scope;
        std::function<void()> end, leave;
        std::function<void(ObjectId)> toggle_visibility;
        /// The file of an image row, or an empty text when it cannot be dragged.
        std::function<QString(AssetId)> image_file;
        /// Whether that many image files can be dropped onto the row of an object.
        std::function<bool(ObjectId, qsizetype)> accepts_images;
        std::function<void(ObjectId, const QStringList&)> drop_images;
        std::function<void(AssetId)> use_image;
        std::function<void()> painted;
        std::function<void(ObjectId)> bring_back;
        /// The row under the pointer changed. Without a row, the item is null.
        std::function<void(const QTreeWidgetItem*)> hovered;
        /// Lights the row of the part under the pointer in the viewport.
        void light(const QTreeWidgetItem* item) {
            const auto index = item ? indexFromItem(item) : QModelIndex{};
            if (index == lit_) return;
            lit_ = index;
            viewport()->update();
        }
        bool is_lit(const QModelIndex& index) const { return lit_.isValid() && index.siblingAtColumn(0) == lit_; }
        /// The grey text after a name: what tells it apart, and whether it is away.
        static QString row_note(const QModelIndex& index) {
            const auto note = index.data(note_role).toString();
            if (index.data(away_role).toInt() != 2) return note;
            return note.isEmpty() ? QStringLiteral("away") : note + QStringLiteral("  away");
        }
        /// Where the word "away" stands in a row, or an empty rectangle.
        QRect away_rect(const QModelIndex& index) const {
            if (!index.isValid() || index.data(away_role).toInt() != 2) return {};
            const auto note = row_note(index);
            const auto cell = visualRect(index);
            const auto name = short_name(index, note, cell.width(), selectionModel()->isSelected(index));
            const auto right = cell.left() + iconSize().width() + 8 + name_metrics(index).horizontalAdvance(name) + note_gap +
                             fontMetrics().horizontalAdvance(note);
            const auto width = fontMetrics().horizontalAdvance(QStringLiteral("away"));
            return QRect(right - width - 3, cell.top(), width + 6, cell.height());
        }
        /// The names of rigs are bolder, and so wider, than the others.
        QFontMetrics name_metrics(const QModelIndex& index) const {
            const auto own = index.data(Qt::FontRole);
            return own.isValid() ? QFontMetrics(qvariant_cast<QFont>(own).resolve(font())) : fontMetrics();
        }
        /// The name as it fits beside its note. A long name is cut first, so the note that tells rows apart stays.
        QString short_name(const QModelIndex& index, const QString& note, int width, bool selected) const {
            const auto metrics = name_metrics(index);
            // The right end of a selected row belongs to its item menu.
            const auto room = width - iconSize().width() - 8 - note_gap - fontMetrics().horizontalAdvance(note) - (selected ? 28 : 2);
            return metrics.elidedText(index.data().toString(), Qt::ElideRight, std::max(room, metrics.horizontalAdvance(QStringLiteral("MM…"))));
        }

      protected:
        bool viewportEvent(QEvent* event) override {
            if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverMove)
                hovered(itemAt(static_cast<QHoverEvent*>(event)->position().toPoint()));
            else if (event->type() == QEvent::HoverLeave || event->type() == QEvent::Leave || event->type() == QEvent::Hide || event->type() == QEvent::DragEnter)
                hovered(nullptr);
            return QTreeWidget::viewportEvent(event);
        }
        void resizeEvent(QResizeEvent* event) override {
            // A tab with less room for the list keeps the selected row in it.
            const auto* item = currentItem();
            const auto before = item ? visualItemRect(item) : QRect{};
            const bool shown = before.isValid() && before.top() >= 0 && before.top() < event->oldSize().height();
            QTreeWidget::resizeEvent(event);
            if (shown && before.bottom() >= event->size().height()) scrollToItem(item);
        }
        void mousePressEvent(QMouseEvent* event) override {
            const auto at = event->position().toPoint();
            auto* item = itemAt(at);
            image_press_.reset();
            if (event->button() == Qt::LeftButton && item && image_id(*item)) {
                // An image is not an object. The selection stays, because it can be the target.
                setCurrentItem(item, 0, QItemSelectionModel::NoUpdate);
                image_press_ = at;
                event->accept();
                return;
            }
            if (event->button() == Qt::LeftButton && item && away_rect(indexFromItem(item, 0)).contains(at)) {
                bring_back(item_id(*item));
                event->accept();
                return;
            }
            if (event->button() == Qt::LeftButton && item && columnAt(at.x()) == eye_column) {
                // The eye never changes the selection.
                if (item->data(eye_column, Qt::UserRole).toInt()) toggle_visibility(item_id(*item));
                event->accept();
                return;
            }
            QTreeWidget::mousePressEvent(event);
        }
        void mouseMoveEvent(QMouseEvent* event) override {
            if (!image_press_) return QTreeWidget::mouseMoveEvent(event);
            if ((event->position().toPoint() - *image_press_).manhattanLength() < QApplication::startDragDistance()) return;
            image_press_.reset();
            drag_image();
        }
        void mouseReleaseEvent(QMouseEvent* event) override {
            if (image_press_) image_press_.reset();
            else QTreeWidget::mouseReleaseEvent(event);
        }
        void keyPressEvent(QKeyEvent* event) override {
            const auto* item = currentItem();
            const bool up = event->key() == Qt::Key_Up;
            if (item && image_id(*item) && (up || event->key() == Qt::Key_Down)) {
                // Moving through the images keeps the selected object, like a click does.
                auto* next = up ? itemAbove(item) : itemBelow(item);
                if (!next || image_id(*next)) {
                    if (next) setCurrentItem(next, 0, QItemSelectionModel::NoUpdate);
                    event->accept();
                    return;
                }
            }
            QTreeWidget::keyPressEvent(event);
        }
        void mouseDoubleClickEvent(QMouseEvent* event) override {
            image_press_.reset();
            if (const auto* item = itemAt(event->position().toPoint()); item && image_id(*item)) {
                if (event->button() == Qt::LeftButton) use_image(image_id(*item));
                event->accept();
                return;
            }
            if (columnAt(event->position().toPoint().x()) == eye_column) mousePressEvent(event);
            else QTreeWidget::mouseDoubleClickEvent(event);
        }
        void startDrag(Qt::DropActions) override {
            const auto* current = currentItem();
            if (!current || is_folder(*current) || !begin(item_id(*current))) return;
            auto* drag = new QDrag(this);
            auto* mime = new QMimeData;
            mime->setData("application/x-dynamo-hierarchy-item", {});
            drag->setMimeData(mime);
            const auto description = scope();
            if (!description.isEmpty()) {
                QLabel caption(description);
                caption.setAutoFillBackground(true);
                caption.setMargin(6);
                caption.adjustSize();
                drag->setPixmap(caption.grab());
                drag->setHotSpot(QPoint(-12, -12));
            }
            drag->exec(Qt::CopyAction);
            drag->deleteLater();
            clear_indicator();
            end();
        }
        void dragEnterEvent(QDragEnterEvent* event) override {
            if (event->source() == this && event->mimeData()->hasFormat("application/x-dynamo-hierarchy-item"))
                event->acceptProposedAction();
            else if (!Viewport::image_files(*event->mimeData()).empty())
                event->accept();
            else
                event->ignore();
        }
        void dragMoveEvent(QDragMoveEvent* event) override {
            const auto point = event->position().toPoint();
            const auto* item = object_at(point);
            if (const auto files = Viewport::image_files(*event->mimeData()); !files.empty()) {
                clear_indicator();
                if (item && accepts_images(item_id(*item), files.size())) {
                    indicator_ = {visualItemRect(item), DropPosition::onto};
                    viewport()->update();
                    event->setDropAction(Qt::CopyAction);
                    event->accept();
                } else {
                    event->ignore();
                }
                return;
            }
            const auto position = drop_position(item, point);
            if (event->source() == this && item && accepts(item_id(*item), position)) {
                indicator_ = {visualItemRect(item), position};
                viewport()->update();
                event->acceptProposedAction();
            } else {
                clear_indicator();
                if (event->source() != this || !item) leave();
                event->ignore();
            }
        }
        void dragLeaveEvent(QDragLeaveEvent* event) override {
            clear_indicator();
            leave();
            event->accept();
        }
        void dropEvent(QDropEvent* event) override {
            const auto point = event->position().toPoint();
            const auto* item = object_at(point);
            clear_indicator();
            if (const auto files = Viewport::image_files(*event->mimeData()); !files.empty()) {
                const auto target = item ? item_id(*item) : ObjectId{};
                if (!target || !accepts_images(target, files.size())) return event->ignore();
                event->setDropAction(Qt::CopyAction);
                event->accept();
                // The drag ends first, because the other application waits for this event.
                QTimer::singleShot(0, this, [this, target, files] { drop_images(target, files); });
                return;
            }
            if (event->source() == this && item && commit(item_id(*item), drop_position(item, point)))
                event->acceptProposedAction();
            else
                event->ignore();
        }
        void drawRow(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
            if (is_lit(index)) painter->fillRect(option.rect, QColor(0x2e, 0x36, 0x42));
            // An image is never selected as an object, but its row shows that it was clicked.
            if (const auto* item = itemFromIndex(index); item && item == currentItem() && image_id(*item)) {
                auto color = palette().highlight().color();
                color.setAlpha(110);
                painter->fillRect(option.rect, color);
            }
            QTreeWidget::drawRow(painter, option, index);
            const auto note = row_note(index.siblingAtColumn(0));
            if (note.isEmpty()) return;
            const auto cell = visualRect(index.siblingAtColumn(0));
            const auto name = short_name(index.siblingAtColumn(0), note, cell.width(), selectionModel()->isSelected(index));
            const auto left = iconSize().width() + 8 + name_metrics(index.siblingAtColumn(0)).horizontalAdvance(name) + note_gap;
            painter->save();
            painter->setPen(QColor(0x94, 0xa0, 0xaf));
            painter->drawText(cell.adjusted(left, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, note);
            painter->restore();
        }
        void paintEvent(QPaintEvent* event) override {
            QTreeWidget::paintEvent(event);
            painted();
            if (!indicator_) return;
            const auto& [rect, position] = *indicator_;
            QPainter painter(viewport());
            painter.setPen(QPen(palette().highlight().color().lighter(150), 2));
            if (position == DropPosition::onto) painter.drawRect(rect.adjusted(1, 1, -2, -2));
            else {
                const auto y = position == DropPosition::above ? rect.top() + 1 : rect.bottom() - 1;
                painter.drawLine(rect.left(), y, rect.right(), y);
            }
        }

      private:
        QPersistentModelIndex lit_;
        void drag_image() {
            const auto* item = currentItem();
            const auto file = item ? image_file(image_id(*item)) : QString{};
            if (file.isEmpty()) return;
            auto* drag = new QDrag(this);
            auto* mime = new QMimeData;
            mime->setUrls({QUrl::fromLocalFile(file)});
            drag->setMimeData(mime);
            if (const auto picture = item->data(0, Qt::DecorationRole).value<QPixmap>(); !picture.isNull()) {
                drag->setPixmap(picture);
                drag->setHotSpot(QPoint(-12, -12));
            }
            drag->exec(Qt::CopyAction);
            drag->deleteLater();
            clear_indicator();
        }
        const QTreeWidgetItem* object_at(QPoint point) const {
            const auto* item = itemAt(point);
            return item && is_folder(*item) ? nullptr : item;
        }
        DropPosition drop_position(const QTreeWidgetItem* item, QPoint point) const {
            if (!item || whole_row(item_id(*item))) return DropPosition::onto;
            const auto row = visualItemRect(item);
            if (point.y() - row.top() < row.height() / 4) return DropPosition::above;
            if (row.bottom() - point.y() < row.height() / 4) return DropPosition::below;
            return DropPosition::onto;
        }
        void clear_indicator() {
            if (!indicator_) return;
            indicator_.reset();
            viewport()->update();
        }
        std::optional<std::pair<QRect, DropPosition>> indicator_;
        std::optional<QPoint> image_press_;

    };
    /// Draws the rows calmly: type icons are dim until the pointer or the selection reaches them, and an open eye shows
    /// only there. A crossed eye always shows.
    class QuietRows final : public QStyledItemDelegate {
      public:
        QuietRows(HierarchyTree& tree, std::function<bool()> animating)
            : QStyledItemDelegate(&tree), tree_(tree), animating_(std::move(animating)) {}

      protected:
        void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override {
            QStyledItemDelegate::initStyleOption(option, index);
            const bool lit = option->state & (QStyle::State_MouseOver | QStyle::State_Selected);
            const bool bright = lit || tree_.is_lit(index);
            if (index.column() == eye_column) {
                // Animate cannot change the setup, so it only tells what is hidden there.
                if (index.data(Qt::UserRole).toInt() != 2 && (!lit || animating_())) option->icon = {};
                return;
            }
            if (index.column() != 0) return;
            if (index.data(away_role).toInt()) {
                option->palette.setColor(QPalette::Text, QColor(0x7d, 0x89, 0x98));
                option->palette.setColor(QPalette::HighlightedText, QColor(0xb6, 0xc0, 0xcd));
            }
            if (const auto note = HierarchyTree::row_note(index); !note.isEmpty())
                option->text = tree_.short_name(index, note, option->rect.width(), option->state & QStyle::State_Selected);
            // A picture of an image is no type icon.
            if (!bright && index.data(Qt::DecorationRole).typeId() == QMetaType::QIcon) option->icon = dim(option->icon);
        }

      private:
        QIcon dim(const QIcon& icon) const {
            auto& result = dim_[icon.cacheKey()];
            if (!result.isNull()) return result;
            const auto full = icon.pixmap(QSize(16, 16), 3.0);
            QPixmap quiet(full.size());
            quiet.setDevicePixelRatio(full.devicePixelRatio());
            quiet.fill(Qt::transparent);
            QPainter painter(&quiet);
            painter.setOpacity(0.6);
            painter.drawPixmap(0, 0, full);
            painter.end();
            return result = QIcon(quiet);
        }
        HierarchyTree& tree_;
        std::function<bool()> animating_;
        mutable std::map<qint64, QIcon> dim_;
    };

    /// Times the hierarchy with 400 bones, 400 slots with an image and 40 constraints, and a clip that keys every bone.
    bool measure_large_rig() {
        constexpr std::size_t bones = 400, chain = 8, rules = 40, stride = 3;
        viewport_.new_project();
        auto& project = viewport_.document();
        const auto picture = project.execute(RegisterAsset{"one.png", {}});
        if (!picture) return false;
        const auto ref = [](std::size_t index) { return rig_transaction_ref(index); };
        std::vector<ProjectCommand> commands;
        commands.reserve(1 + bones * stride + rules);
        commands.emplace_back(CreateObject{"Large rig", {}, {}, {}, SkeletonDefinition{}});
        for (std::size_t i = 0; i < bones; ++i) {
            const auto name = std::to_string(i);
            const auto bone = commands.size();
            Transform2D place;
            place.translation = i % chain ? Vector2{12, 0} : Vector2{static_cast<double>(i / chain % 5) * 110 - 270, static_cast<double>(i / chain / 5) * 24 - 110};
            commands.emplace_back(CreateObject{"Bone " + name, i % chain ? ref(bone - stride) : ref(0), place, {}, BoneDefinition{.length = 12}});
            commands.emplace_back(CreateObject{"Slot " + name, ref(bone), {}, {}, SlotDefinition{.key = "art"}});
            commands.emplace_back(CreateObject{"Art " + name, ref(bone + 1), {}, picture->created_assets[0], RegionDefinition{.dimensions = {12, 12}}});
        }
        for (std::size_t i = 0; i < rules; ++i)
            commands.emplace_back(CreateObject{"Rule " + std::to_string(i), ref(0), {}, {},
                ConstraintDefinition{.kind = ConstraintKind::transform, .bone = ref(1 + (i * chain + chain - 1) * stride), .target = ref(1 + ((i + 1) * chain) * stride)}});
        const auto made = project.execute(commands);
        if (!made) { qWarning().noquote() << QString::fromStdString(made.error().detail); return false; }
        const auto& ids = made->created_objects;
        AnimationDefinition clip{ids.front(), 128000, 24};
        for (std::size_t i = 0; i < bones; ++i)
            clip.tracks.push_back({ids[1 + i * stride], AnimationChannel::rotation, {{2 * i + 1, 0, 0.0}, {2 * i + 2, 64000, 0.2}}});
        if (!project.execute(CreateObject{"Large clip", {}, {}, {}, std::move(clip)})) return false;
        property_animation_->refresh();
        refresh();
        tree_->expandAll();
        tree_->doItemsLayout();
        const auto time = [](const char* what, std::size_t count, const std::function<bool(std::size_t)>& step) {
            std::vector<qint64> samples(count);
            QElapsedTimer timer;
            for (std::size_t i = 0; i < count; ++i) {
                timer.start();
                if (!step(i)) return false;
                samples[i] = timer.nsecsElapsed();
            }
            std::ranges::sort(samples);
            const auto ms = [&](std::size_t percent) { return static_cast<double>(samples[(count - 1) * percent / 100]) / 1e6; };
            qInfo("Large rig, %s: median %.3f ms, P95 %.3f ms, longest %.3f ms", what, ms(50), ms(95), ms(100));
            return true;
        };
        const auto bone = [&](std::size_t i) { return ids[1 + i * 37 % bones * stride]; };
        std::size_t hits = 0;
        const auto every = [&](const char* mode) {
            const auto name = [&](const char* what) { return std::string(mode) + ", " + what; };
            return time(name("idle refresh").c_str(), 60, [&](std::size_t) { refresh(); return true; }) &&
                time(name("row under the pointer").c_str(), 60, [&](std::size_t i) {
                    point_at_row(items_.at(bone(i)));
                    point_delay_->stop();
                    viewport_.point_at(parts_of(pointed_row_));
                    viewport_.build_outlines();
                    return viewport_.pointed_at() == std::vector{bone(i)};
                }) &&
                time(name("light of a row").c_str(), 60, [&](std::size_t i) {
                    static_cast<HierarchyTree*>(tree_)->light(shown_row(bone(i)));
                    tree_->viewport()->repaint();
                    return true;
                }) &&
                time(name("pointer on the character").c_str(), 60, [&](std::size_t i) {
                    const QPointF at(static_cast<double>(i * 13 % 60) * viewport_.width() / 60.0, static_cast<double>(i) * viewport_.height() / 60.0);
                    QMouseEvent event(QEvent::MouseMove, at, at, Qt::NoButton, {}, {});
                    QCoreApplication::sendEvent(&viewport_, &event);
                    follow_pointer();
                    hits += viewport_.hovered_object() ? 1 : 0;
                    return true;
                }) &&
                time(name("selection").c_str(), 60, [&](std::size_t i) {
                    viewport_.select_object(bone(i));
                    refresh();
                    return true;
                });
        };
        if (!every("Rig")) return false;
        const auto hidden = [&] { return items_.at(ids[2])->isHidden(); };
        if (!time("tab change with its painting", 20, [&](std::size_t i) {
                if (!actions_.invoke("animation.mode")) return false;
                refresh();
                QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
                return hidden() == (i % 2 == 0);
            })) return false;
        if (!actions_.invoke("animation.mode") || !every("Animate")) return false;
        qInfo("Large rig: the pointer met a part in %zu of 120 places", hits);
        if (!hits) return false;
        return actions_.invoke("animation.mode");
    }

    bool measure_tree_keys() {
        constexpr std::size_t rows = 1600, tracks = 400;
        viewport_.new_project();
        auto& project = viewport_.document();
        std::vector<ProjectCommand> commands;
        commands.reserve(rows + 1);
        commands.emplace_back(CreateObject{"Tree timing rig", {}, {}, {}, SkeletonDefinition{}});
        for (std::size_t i = 0; i < rows; ++i)
            commands.emplace_back(CreateObject{"Bone " + std::to_string(i), rig_transaction_ref(0), {}, {}, BoneDefinition{}});
        const auto objects = project.execute(commands);
        if (!objects) return false;
        AnimationDefinition clip{objects->created_objects.front(), 128000, 24};
        for (std::size_t i = 0; i < tracks; ++i) {
            const auto tick = static_cast<AnimationTick>(i % 60 + 1) * 2000;
            clip.tracks.push_back({objects->created_objects[i + 1], AnimationChannel::translation_x,
                {{2*i + 1, 0, 0.0}, {2*i + 2, tick, 1.0}}});
        }
        if (!project.execute(CreateObject{"Tree timing clip", {}, {}, {}, std::move(clip)})) return false;
        property_animation_->refresh();
        refresh();
        if (!actions_.invoke("animation.mode")) return false;
        refresh_tree_keys(false);
        std::array<qint64, 60> samples{};
        QElapsedTimer timer;
        for (auto& sample : samples) {
            if (!actions_.invoke("animation.next_frame")) return false;
            timer.start();
            refresh_tree_keys(false);
            sample = timer.nsecsElapsed();
        }
        std::ranges::sort(samples);
        qInfo("Tree key notifications (1600 bones, 400 tracks, 60 ticks): median %.4f ms, P95 %.4f ms, P99 %.4f ms",
              static_cast<double>(samples[29]) / 1e6, static_cast<double>(samples[56]) / 1e6,
              static_cast<double>(samples[59]) / 1e6);
        return actions_.invoke("animation.mode");
    }

    /// Marks the keyed controls in the Rig Controls list. The Animation panel shows the keys of everything else.
    void refresh_tree_keys(bool rebuilt) {
        const bool animate = animating_();
        auto clip = property_animation_ ? property_animation_->hierarchy_clip() : nullptr;
        const auto tick = viewport_.authoring_tick();
        const auto update = [&](ObjectId id, const TreeKeyState::Channels* authored,
                                const TreeKeyState::Channels* keyed) {
            if (const auto control = control_items_.find(id); control != control_items_.end()) {
                const auto has_value = [](const TreeKeyState::Channels* channels) {
                    return channels && std::ranges::find(*channels, AnimationChannel::control_value) != channels->end();
                };
                const int state = animate && has_value(keyed) ? 2 : animate && has_value(authored) ? 1 : 0;
                control->second->setData(Qt::UserRole + 3, state);
                update_control_key_label(*control->second);
            }
        };
        if (rebuilt || clip != tree_clip_) {
            auto previous = std::move(tree_keys_);
            tree_clip_ = std::move(clip);
            tree_keys_.assign(tree_clip_ ? &tree_clip_->clip() : nullptr);
            for (const auto& [id, channels] : previous.authored()) {
                static_cast<void>(channels);
                if (!tree_keys_.authored().contains(id)) update(id, nullptr, nullptr);
            }
            const auto& keyed = tree_keys_.at(tick);
            for (const auto& [id, channels] : tree_keys_.authored()) {
                const auto here = keyed.find(id);
                update(id, &channels, here == keyed.end() ? nullptr : &here->second);
            }
        } else if (tick != tree_key_tick_) {
            const auto& keyed = tree_keys_.at(tick);
            for (const auto& [id, channels] : tree_keys_.at(tree_key_tick_)) {
                static_cast<void>(channels);
                if (!keyed.contains(id)) update(id, &tree_keys_.authored().at(id), nullptr);
            }
            for (const auto& [id, channels] : keyed)
                update(id, &tree_keys_.authored().at(id), &channels);
        }
        tree_key_tick_ = tick;
    }

    static QString control_label(const ObjectRecord& record) {
        const auto name = QString::fromStdString(record.name);
        const auto* control = std::get_if<ControlDefinition>(&record.rig);
        return control && !control->group.empty()
            ? QStringLiteral("%1 / %2").arg(QString::fromStdString(control->group), name) : name;
    }

    static void update_control_key_label(QListWidgetItem& item) {
        const auto name = item.data(Qt::UserRole + 2).toString();
        const auto state = item.data(Qt::UserRole + 3).toInt();
        item.setText(name + (state == 2 ? QStringLiteral("  ◆") : state == 1 ? QStringLiteral("  ◇") : QString{}));
        const auto detail = state == 2 ? QStringLiteral("Key at playhead") :
            state == 1 ? QStringLiteral("Keys on other frames") : QString{};
        item.setToolTip(detail);
        item.setData(Qt::AccessibleTextRole, detail.isEmpty() ? name : name + QStringLiteral(", ") + detail);
    }

    static void set_control_label(QListWidgetItem& item, const ObjectRecord& record) {
        item.setData(Qt::UserRole + 2, control_label(record));
        update_control_key_label(item);
    }

    void refresh_control_selection(const Project& project, bool rebuilt) {
        const auto selection = viewport_.selected_objects();
        if (!rebuilt && std::ranges::equal(selection, controls_selection_)) return;
        const QSignalBlocker blocker(controls_list_);
        if (rebuilt) {
            controls_list_->clear();
            control_items_.clear();
            for (const auto id : project.traversal()) {
                const auto record = project.object(id);
                if (!record || !std::holds_alternative<ControlDefinition>(record->rig)) continue;
                auto* row = new QListWidgetItem(controls_list_);
                set_control_label(*row, *record);
                row->setData(Qt::UserRole, QVariant::fromValue<qulonglong>(id.scope));
                row->setData(Qt::UserRole + 1, QVariant::fromValue<qulonglong>(id.sequence));
                control_items_.emplace(id, row);
            }
        }
        controls_selection_.assign(selection.begin(), selection.end());
        for (int i = 0; i < controls_list_->count(); ++i) {
            auto* row = controls_list_->item(i);
            const ObjectId id{row->data(Qt::UserRole).toULongLong(), row->data(Qt::UserRole + 1).toULongLong()};
            row->setSelected(std::ranges::find(selection, id) != selection.end());
        }
    }
    static bool* visibility(RigDefinition& definition) {
        return std::visit([](auto& value) -> bool* {
            if constexpr (requires { value.visible; }) {
                return &value.visible;
            } else {
                return nullptr;
            }
        }, definition);
    }
    std::vector<ObjectId> selection_roots(std::span<const ObjectId> ids) const {
        const auto& document = viewport_.document();
        std::set<ObjectId> selected(ids.begin(), ids.end());
        std::vector<ObjectId> roots;
        for (const auto id : selected) {
            auto record = document.object(id);
            if (!record) continue;
            while (record->parent && !selected.contains(record->parent)) {
                record = document.object(record->parent);
                if (!record) break;
            }
            if (!record || !record->parent) roots.push_back(id);
        }
        return roots;
    }
    bool edit_batch(std::span<const ProjectCommand> commands, EditContext context) {
        const auto result = viewport_.document().execute(commands, context);
        if (!result) {
            property_problem_ = QString::fromStdString(result.error().detail);
            window_.statusBar()->showMessage(property_problem_, 4000);
            return false;
        }
        viewport_.redraw();
        return true;
    }
    bool exercise_native_order(const QString& handoff, ObjectId other_root, ObjectId rig,
                               ObjectId bone, ObjectId sibling) {
        auto& project = viewport_.document();
        const auto scenario = qEnvironmentVariable("DYNAMO_HIERARCHY_DRAG_CASE", "onto");
        auto source_id = scenario == "above" ? sibling : bone;
        const bool interrupted = scenario.startsWith("stale-");
        const bool reopen = scenario == "stale-reopen";
        const auto save_path = QFileInfo(handoff).dir().filePath("Staged Drag.dynamo");
        if (reopen && !viewport_.save_project(save_path)) return false;
        const bool rejected_drop = interrupted || scenario == "invalid" || scenario == "cross-master";
        ObjectId interrupt_character;
        if (scenario == "stale-character") {
            const auto link = project.execute(CreateObject{"Drag interruption character", {}, {}, {},
                                                            CharacterDefinition{rig, {}, {}}});
            if (!link) return false;
            interrupt_character = link->created_objects.front();
        }
        ObjectId target_id = scenario == "above" ? bone : sibling;
        ObjectId destination = scenario == "above" || scenario == "below" ? rig : sibling;
        if (scenario == "cross" || scenario == "invalid") {
            const auto marker = project.execute(CreateObject{"Insertion anchor", sibling, {}, {}, BoneDefinition{}});
            if (!marker) return false;
            target_id = marker->created_objects.front();
        }
        if (scenario == "linked-root") {
            const auto links = project.execute(std::array<ProjectCommand, 2>{
                CreateObject{"Scope character A", {}, {}, {}, CharacterDefinition{rig, {}, {}}},
                CreateObject{"Scope character B", {}, {}, {}, CharacterDefinition{rig, {}, {}}}});
            if (!links) return false;
            source_id = links->created_objects[0];
            target_id = links->created_objects[1];
            destination = {};
        }
        if (scenario == "cross-master") {
            const auto master = project.execute(CreateObject{"Other master", {}, {}, {}, SkeletonDefinition{}});
            if (!master) return false;
            target_id = master->created_objects.front();
        }
        const auto original_world = project.world_transform(source_id);
        const auto original_record = project.object(source_id);
        if (!original_world || !original_record) return false;
        if (scenario == "group") {
            const auto marker = project.execute(CreateObject{"Group destination", rig, {}, {}, BoneDefinition{}});
            if (!marker) return false;
            target_id = destination = marker->created_objects.front();
            viewport_.select_objects({bone, sibling});
        } else {
            viewport_.select_object(source_id);
        }
        refresh();
        window_.raise();
        window_.activateWindow();
        tree_->expandAll();
        QCoreApplication::processEvents();
        if (scenario == "linked-root" || scenario == "cross-master") {
            tree_->scrollToItem(items_.at(target_id), QAbstractItemView::PositionAtCenter);
            QCoreApplication::processEvents();
        }
        const auto point = [this](ObjectId object, int edge) {
            const auto rect = tree_->visualItemRect(items_.at(object));
            auto position = rect.center();
            if (edge < 0) position.setY(rect.top() + std::max(1, rect.height() / 6));
            if (edge > 0) position.setY(rect.bottom() - 1);
            return tree_->viewport()->mapToGlobal(position);
        };
        const int edge = scenario == "above" || scenario == "cross" ? -1 : (scenario == "below" || scenario == "linked-root") ? 1 : 0;
        if (scenario == "invalid") target_id = other_root;
        auto* surface = static_cast<HierarchyTree*>(tree_);
        auto* scope_label = window_.findChild<QLabel*>("dynamo.tree-drop-scope");
        if (!scope_label) return false;
        const auto source_scope = surface->scope;
        const auto accepts = surface->accepts;
        const auto commit = surface->commit;
        bool interruption_verified = false;
        bool source_observed = false, target_observed = false;
        QScopedValueRollback source_hook(surface->scope, std::function<QString()>{[&] {
            const auto shown = source_scope();
            const auto expected = rig_edit_scope(scenario == "group" ? rig : source_id);
            source_observed |= !expected.isEmpty() && shown.contains(expected);
            return shown;
        }});
        QScopedValueRollback target_hook(surface->accepts, std::function<bool(ObjectId, DropPosition)>{[&](ObjectId id, DropPosition position) {
            const bool accepted = accepts(id, position);
            if (id == target_id) {
                const auto expected = rig_edit_scope(id);
                const auto row = project.object(id);
                const auto name = expected.isEmpty() && row ? QString::fromStdString(row->name) : expected;
                target_observed |= !name.isEmpty() && !scope_label->isHidden() && scope_label->text().contains(name);
            }
            return accepted;
        }});
        QScopedValueRollback commit_hook(surface->commit, std::function<bool(ObjectId, DropPosition)>{
            [&](ObjectId id, DropPosition position) {
                if (!interrupted || id != target_id) return commit(id, position);
                if (!tree_move_is_current() || !hierarchy_drop(id, position)) return false;
                if (reopen) {
                    const auto session = viewport_.project_session();
                    if (!viewport_.open_project(save_path) || viewport_.project_session() == session) return false;
                    auto& replacement = viewport_.document();
                    viewport_.select_object(source_id);
                    const auto revision = replacement.revision();
                    const auto history = replacement.history_usage();
                    const bool accepted = commit(id, position);
                    const auto after = replacement.history_usage();
                    const auto world = replacement.world_transform(source_id);
                    interruption_verified = !accepted && world && *world == *original_world &&
                        replacement.object(source_id) == original_record && replacement.revision() == revision &&
                        history.undo_entries == after.undo_entries && history.redo_entries == after.redo_entries;
                    return accepted;
                }
                bool edited = false;
                if (scenario == "stale-selection") {
                    viewport_.select_object(sibling);
                } else if (scenario == "stale-character") {
                    viewport_.preview_character(interrupt_character);
                    viewport_.select_object(source_id);
                } else if (scenario == "stale-session") {
                    // Replacing the document here would invalidate this fixture's project reference.
                    ++tree_move_->session;
                } else {
                    const auto changed = scenario == "stale-master" ? rig
                        : scenario == "stale-destination" ? id : other_root;
                    const auto edit = project.execute(RenameObject{changed, "Changed during native drag"});
                    if (!edit) return false;
                    edited = true;
                }
                const auto revision = project.revision();
                const auto history = project.history_usage();
                const auto accepted = commit(id, position);
                const auto after = project.history_usage();
                const auto world = project.world_transform(source_id);
                interruption_verified = !accepted && world && *world == *original_world && project.revision() == revision &&
                    history.undo_entries == after.undo_entries && history.redo_entries == after.redo_entries &&
                    project.object(source_id) == original_record;
                if (edited && !project.undo()) interruption_verified = false;
                return accepted;
            }});
        const auto source = point(source_id, 0), target = point(target_id, edge);
        const auto coordinates = QString("%1 %2 %3 %4\n").arg(source.x()).arg(source.y())
                                     .arg(target.x()).arg(target.y()).toUtf8();
        QSaveFile file(handoff);
        if (!file.open(QIODevice::WriteOnly) || file.write(coordinates) != coordinates.size() || !file.commit())
            return false;
        QEventLoop wait_for_drop;
        const auto previous = project.revision();
        const auto before = project.ordered_children(destination);
        const auto after_drop = project.subscribe([&](const ProjectChange& change) {
            if (!interrupted && change.previous_revision == previous)
                QTimer::singleShot(0, &wait_for_drop, &QEventLoop::quit);
        });
        QTimer::singleShot(rejected_drop ? 3000 : 10000, &wait_for_drop, &QEventLoop::quit);
        wait_for_drop.exec();
        if (!source_observed || !target_observed) {
            qWarning() << "Native drag scope not observed" << scenario << source_observed << target_observed;
            return false;
        }
        qInfo() << "Native drag source and target scope verified" << scenario;
        if (interrupted) {
            if (interrupt_character) viewport_.preview_character({});
            qInfo() << "Native interrupted hierarchy drop verified" << scenario << interruption_verified;
            return interruption_verified;
        }
        if (rejected_drop) {
            const bool rejected = project.revision() == previous && project.object(source_id) == original_record;
            qInfo() << "OS-mediated invalid hierarchy drop rejected" << scenario << rejected;
            return rejected;
        }
        const auto moved = project.object(source_id);
        const auto after = project.ordered_children(destination);
        const auto actual_world = project.world_transform(source_id);
        if (!moved || moved->parent != destination || project.revision() != previous + 1 ||
            !actual_world || *actual_world != *original_world ||
            (scenario == "above" && after.front() != sibling) ||
            (scenario == "below" && after.back() != bone) ||
            (scenario == "cross" && after.front() != bone) ||
            (scenario == "group" && after != std::vector{bone, sibling}) ||
            (scenario == "linked-root" && (after.back() != source_id || moved->rig != original_record->rig))) {
            QStringList order_names;
            for (const auto id : after) order_names.push_back(QString::fromStdString(project.object(id)->name));
            qWarning() << "OS-mediated hierarchy drag failed" << scenario << project.revision() << previous
                       << (moved ? moved->parent.sequence : 0) << destination.sequence << order_names;
            return false;
        }
        refresh();
        const auto proof = qEnvironmentVariable("DYNAMO_ORDER_CAPTURE");
        if (!proof.isEmpty() && !window_.grab().save(proof, "BMP")) return false;
        if (!project.undo() || project.ordered_children(destination) != before ||
            !project.redo() || project.ordered_children(destination) != after || !project.undo())
            return false;
        qInfo() << "OS-mediated hierarchy drag preserved world transform and supported undo/redo" << scenario;
        refresh();
        return true;
    }
    struct DrawOrder {
        EditContext context;
        std::vector<ObjectRecord> slots;
        std::set<ObjectId> selected;
    };
    std::optional<DrawOrder> draw_order(bool animate = false) const {
        if (animate ? (!animating_() || !property_animation_ ||
            !property_animation_->hierarchy_clip() || property_animation_->transition_active()) : !master_setup()) return std::nullopt;
        auto& project = viewport_.document();
        DrawOrder result{{project.id(), project.revision()}, {}, {}};
        ObjectId rig{};
        for (const auto id : viewport_.selected_objects()) {
            auto record = project.object(id);
            if (record && (std::holds_alternative<RegionDefinition>(record->rig) ||
                           std::holds_alternative<MeshAttachmentDefinition>(record->rig)))
                record = project.object(record->parent);
            if (!record || !std::holds_alternative<SlotDefinition>(record->rig)) return std::nullopt;
            result.selected.insert(record->id);
            while (record && !std::holds_alternative<SkeletonDefinition>(record->rig))
                record = project.object(record->parent);
            if (!record || (rig && rig != record->id)) return std::nullopt;
            rig = record->id;
        }
        if (!rig) return std::nullopt;
        auto pending = project.children(rig);
        for (std::size_t i = 0; i < pending.size(); ++i) {
            const auto record = project.object(pending[i]);
            if (!record) continue;
            if (std::holds_alternative<SlotDefinition>(record->rig)) result.slots.push_back(*record);
            else if (std::holds_alternative<BoneDefinition>(record->rig)) {
                const auto children = project.children(record->id);
                pending.insert(pending.end(), children.begin(), children.end());
            }
        }
        if (animate) {
            if (property_animation_->hierarchy_clip()->clip().rig != rig) return std::nullopt;
            for (const auto id : project.children(rig)) {
                const auto row = project.object(id);
                const auto* drive = row ? std::get_if<DriveDefinition>(&row->rig) : nullptr;
                if (drive && drive->enabled && drive->property == AnimationChannel::draw_order)
                    return std::nullopt;
            }
        }
        std::ranges::sort(result.slots, {}, [&](const auto& object) {
            const auto setup = std::get<SlotDefinition>(object.rig).order;
            const auto order = animate ?
                property_animation_->deformation_value(object.id, AnimationChannel::draw_order, setup) : setup;
            return std::pair{order, object.id};
        });
        return result;
    }
    void commit_draw_order(const DrawOrder& draft, const std::vector<ObjectId>& ids) {
        if (ids.size() != draft.slots.size() || std::ranges::equal(draft.slots, ids, {}, &ObjectRecord::id))
            return;
        std::map<ObjectId, SlotDefinition> remaining;
        for (const auto& record : draft.slots)
            remaining.emplace(record.id, std::get<SlotDefinition>(record.rig));
        std::vector<ProjectCommand> commands;
        for (std::size_t i = 0; i < ids.size(); ++i) {
            auto slot = remaining.extract(ids[i]);
            if (slot.empty()) return;
            if (slot.mapped().order == static_cast<int>(i)) continue;
            slot.mapped().order = static_cast<int>(i);
            commands.emplace_back(UpdateRig{ids[i], std::move(slot.mapped())});
        }
        if (commands.empty()) return;
        auto context = draft.context;
        context.description = "Change Draw Order";
        static_cast<void>(edit_batch(commands, context));
    }
    void move_draw_order(int delta, bool animate = false) {
        const auto draft = draw_order(animate);
        if (!draft) return;
        std::vector<ObjectId> ids;
        for (const auto& slot : draft->slots) ids.push_back(slot.id);
        const auto member = [&](ObjectId id) { return draft->selected.contains(id); };
        if (delta == std::numeric_limits<int>::min() || delta == std::numeric_limits<int>::max()) {
            const bool back = delta > 0;
            std::stable_partition(ids.begin(), ids.end(), [&](ObjectId id) { return member(id) != back; });
        } else {
            for (int i = 0; i < std::abs(delta); ++i) {
                if (delta < 0) {
                    for (std::size_t j = 1; j < ids.size(); ++j)
                        if (member(ids[j]) && !member(ids[j - 1])) std::swap(ids[j], ids[j - 1]);
                } else {
                    for (auto j = ids.size(); j > 1; --j)
                        if (member(ids[j - 2]) && !member(ids[j - 1])) std::swap(ids[j - 2], ids[j - 1]);
                }
            }
        }
        if (!animate) {
            commit_draw_order(*draft, ids);
            return;
        }
        if (std::ranges::equal(draft->slots, ids, {}, &ObjectRecord::id)) return;
        std::vector<AnimationPreviewValue> values;
        values.reserve(ids.size());
        for (std::size_t index = 0; index < ids.size(); ++index)
            values.push_back({ids[index], AnimationChannel::draw_order, static_cast<double>(index)});
        property_animation_->pause_deformation_playback();
        property_animation_->stage_inspector_values(values, true);
    }
    /// The slots of the selected bone, or the slot of the selected artwork. A selected slot already shows all its fields.
    std::vector<inspector::SlotView> slot_views() {
        if (inspected_objects_.size() != 1 || !inspector_local_selection_) return {};
        const auto& project = viewport_.document();
        const auto record = project.object(inspected_objects_.front());
        if (!record) return {};
        std::vector<ObjectRecord> slots;
        const auto add = [&](ObjectId id) {
            if (auto slot = project.object(id); slot && std::holds_alternative<SlotDefinition>(slot->rig))
                slots.push_back(std::move(*slot));
        };
        if (std::holds_alternative<BoneDefinition>(record->rig))
            for (const auto id : project.ordered_children(record->id)) add(id);
        else add(record->parent);
        if (slots.empty()) return {};
        const bool animate = animating_();
        const auto& image = inspector::find_property("slot.key");
        const auto& order = inspector::find_property("slot.order");
        // The skin on the character decides which image a key shows, then the fallback skin.
        const auto owner = skeleton_owner(record->id);
        auto skins = rig_records<SkinDefinition>(owner);
        // A previewed character wears its own skin.
        const auto character = viewport_.document().object(viewport_.previewed_character());
        const auto* link = character ? std::get_if<CharacterDefinition>(&character->rig) : nullptr;
        slot_rig_ = link && link->skeleton == owner ? character->id : owner;
        const auto active = slot_skin_ = viewport_.active_skin(slot_rig_);
        std::ranges::stable_sort(skins, {}, [&](const ObjectRecord& skin) {
            return skin.id == active ? 0 : std::get<SkinDefinition>(skin.rig).fallback ? 1 : 2;
        });
        std::vector<inspector::SlotView> views;
        for (const auto& record_of_slot : slots) {
            const std::span one{&record_of_slot, 1};
            if (!property_applies(image, one, animate, viewport_.authoring_pose()) ||
                !property_applies(order, one, animate, viewport_.authoring_pose())) continue;
            const auto id = record_of_slot.id;
            auto& view = views.emplace_back();
            view.id = id;
            view.name = QString::fromStdString(record_of_slot.name);
            if (const auto row = items_.find(id); row != items_.end()) view.note = row->second->data(0, note_role).toString();
            std::map<std::string, inspector::SlotView::Picture> pictures;
            for (const auto& skin : skins)
                for (const auto& entry : std::get<SkinDefinition>(skin.rig).entries) {
                    if (entry.slot != id || entry.key.empty() || pictures.contains(entry.key)) continue;
                    auto& picture = pictures[entry.key];
                    picture.key = QString::fromStdString(entry.key);
                    if (skins.size() > 1) picture.skin = QString::fromStdString(skin.name);
                    const auto artwork = project.object(entry.region);
                    if (!artwork) continue;
                    picture.asset = artwork->asset;
                    if (const auto* attachment = std::get_if<MeshAttachmentDefinition>(&artwork->rig); attachment && !picture.asset)
                        if (const auto mesh = project.object(attachment->mesh)) picture.asset = mesh->asset;
                }
            for (auto& [key, picture] : pictures) view.pictures.push_back(std::move(picture));
            read_slot_values(view, std::get<SlotDefinition>(record_of_slot.rig));
        }
        return views;
    }
    /// The values of the current frame. The images and names of the view stay.
    void read_slot_values(inspector::SlotView& view, const SlotDefinition& slot) const {
        const auto id = view.id;
        auto key = slot.key;
        view.order = slot.order;
        auto alpha = slot.tint[3];
        QStringList state;
        if (animating_() && property_animation_) {
            key = property_animation_->inspector_attachment(id, key);
            view.order = static_cast<int>(property_animation_->deformation_value(id, AnimationChannel::draw_order, slot.order));
            alpha = property_animation_->deformation_value(id, AnimationChannel::tint_a, alpha);
            view.image_keyed = keyed_here_(id, AnimationChannel::attachment);
            view.order_keyed = keyed_here_(id, AnimationChannel::draw_order);
        }
        view.shown = QString::fromStdString(key);
        // Several images have a "None" button that says the same.
        if (key.empty() && view.pictures.size() < 2) state.append("No image");
        else if (!key.empty() && !std::ranges::contains(view.pictures, view.shown, &inspector::SlotView::Picture::key))
            state.append(QStringLiteral("%1 is not in any skin").arg(view.shown));
        if (!slot.visible) state.append("Hidden in Setup");
        if (alpha <= 0) state.append("Transparent");
        view.state = state.join(QStringLiteral(" · "));
    }
    void show_slots(std::vector<inspector::SlotView> views) {
        const auto title = views.size() == 1 ? QStringLiteral("Slot") : QStringLiteral("Slots");
        slot_section_->set(title, std::move(views));
    }
    void refresh_slot_section() { show_slots(slot_views()); }
    /// Follows the playhead. The slots and their images cannot change with it, so the rig is not read again.
    void refresh_slot_values() {
        if (slot_section_->slots().empty()) return;
        auto views = slot_section_->slots();
        for (auto& view : views) {
            const auto record = viewport_.document().object(view.id);
            const auto* slot = record ? std::get_if<SlotDefinition>(&record->rig) : nullptr;
            if (!slot) return refresh_slot_section();
            read_slot_values(view, *slot);
        }
        show_slots(std::move(views));
    }
    /// Writes one field of a slot that the selection shows, as one undo step, or stages it for keying in Animate.
    void edit_slot(ObjectId id, const QString& name, const inspector::Value& value) {
        if (!inspector_current()) return;
        const auto& field = inspector::find_property(name);
        auto record = viewport_.document().object(id);
        const auto old = record ? field.read(*record) : std::nullopt;
        if (!old) return;
        property_problem_.clear();
        if (animating_()) {
            if (!property_animation_) return;
            const auto* text = std::get_if<QString>(&value);
            const std::array keys{text ? AnimationPreviewValue{id, *field.channel, 0, text->toStdString()}
                                       : AnimationPreviewValue{id, *field.channel, static_cast<double>(std::get<int>(value))}};
            property_animation_->stage_inspector_values(keys);
        } else if (*old != value) {
            field.write(*record, value);
            const ProjectCommand command = UpdateRig{id, std::move(record->rig)};
            static_cast<void>(edit_batch(std::span{&command, 1}, {viewport_.document().id(), property_revision_}));
        }
        for (auto* rows : row_groups()) rows->set_problem(property_problem_);
        inspected_revision_ = 0;
        refresh();
    }

    /// All slots of the rig of the selected slot or image. The front slot is the first row, as in layer lists, while the
    /// project counts from the back.
    void build_slot_order(QWidget& parent, QVBoxLayout& layout) {
        slot_order_ = new inspector::OrderedList("dynamo.inspector.slot.order",
            {.title = "Slots, front to back", .add = {}, .item = "slot",
             .hint = "The first slot is drawn in front. Drag the selected slots, or move them with the arrows.",
             .unique = true, .arrange_only = true},
            [this](std::vector<inspector::Value> slots) {
                const auto draft = draw_order();
                if (!draft || !inspector_current()) return;
                std::vector<ObjectId> ids;
                for (const auto& slot : std::views::reverse(slots)) ids.push_back(std::get<ObjectId>(slot));
                commit_draw_order(*draft, ids);
                refresh();
            }, &parent);
        layout.addWidget(slot_order_);
    }
    /// The name with the note that tells it apart in the Hierarchy, such as "Hand  Back".
    QString noted_name(const ObjectRecord& record) const {
        const auto name = QString::fromStdString(record.name);
        const auto row = items_.find(record.id);
        const auto note = row == items_.end() ? QString{} : row->second->data(0, note_role).toString();
        return note.isEmpty() ? name : name + QStringLiteral("  ") + note;
    }
    void refresh_slot_order() {
        const auto draft = draw_order();
        slot_order_->setVisible(draft.has_value());
        if (!draft) {
            ordered_selection_.clear();
            return;
        }
        std::vector<inspector::OrderedList::Entry> slots;
        for (const auto& slot : std::views::reverse(draft->slots))
            slots.emplace_back(noted_name(slot), slot.id);
        slot_order_->set({}, std::move(slots));
        // A new selection shows its place. Later the current row stays with the user.
        if (ordered_selection_ == draft->selected) return;
        ordered_selection_ = draft->selected;
        std::vector<inspector::Value> chosen;
        for (const auto& slot : std::views::reverse(draft->slots))
            if (draft->selected.contains(slot.id)) chosen.emplace_back(slot.id);
        slot_order_->select(chosen);
    }

    // Folders group rows by type. They exist only in the tree and are not project objects.
    struct Folder {
        const char* name;
        std::array<std::size_t, 2> kinds;
    };
    static constexpr std::size_t no_kind = std::numeric_limits<std::size_t>::max();
    static constexpr std::array folder_types{Folder{"Constraints", {6, 6}}, Folder{"Controls", {14, 15}},
                                             Folder{"Skins", {5, 5}}, Folder{"Meshes", {9, 9}},
                                             Folder{"Animations", {8, 8}}, Folder{"Mesh points", {11, 11}},
                                             Folder{"Images", {no_kind, no_kind}}};
    /// The images of the project are assets and not objects, so no object belongs to their folder.
    static constexpr int images_type = static_cast<int>(folder_types.size()) - 1;
    /// A row and, for folders, the index of its type. Object rows use no_folder.
    using RowKey = std::pair<ObjectId, int>;
    static constexpr int no_folder = -1;

    /// True for every row that is not an object: the folders and the images.
    static bool is_folder(const QTreeWidgetItem& item) { return item.data(0, Qt::UserRole + 2).isValid(); }
    static int folder_type(const RigDefinition& rig) {
        for (std::size_t i = 0; i < folder_types.size(); ++i)
            if (std::ranges::find(folder_types[i].kinds, rig.index()) != folder_types[i].kinds.end())
                return static_cast<int>(i);
        return no_folder;
    }
    /// The project parent of a row, seen through its folder.
    static ObjectId logical_parent(const QTreeWidgetItem& item) {
        const auto* parent = item.parent();
        if (parent && is_folder(*parent)) parent = parent->parent();
        return parent ? item_id(*parent) : ObjectId{};
    }
    static RowKey row_key(const QTreeWidgetItem& item) {
        return is_folder(item) ? RowKey{logical_parent(item), item.data(0, Qt::UserRole + 2).toInt()}
                               : RowKey{item_id(item), no_folder};
    }
    /// The item that holds this object's row, or null for the top level. Creates the folder when needed.
    QTreeWidgetItem* row_container(const ObjectRecord& record) {
        const auto found = items_.find(record.parent);
        auto* parent = found == items_.end() ? nullptr : found->second;
        const auto type = folder_type(record.rig);
        if (type == no_folder) return parent;
        const auto owner = std::holds_alternative<FfdVertexDefinition>(record.rig) ? QLatin1String("Mesh") : QLatin1String("Skeleton");
        if (parent && parent->text(1) != owner) return parent;
        auto& folder = folders_[{parent ? record.parent : ObjectId{}, type}];
        if (!folder) {
            folder = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(tree_);
            folder->setData(0, Qt::UserRole + 2, type);
            folder->setFlags(Qt::ItemIsEnabled);
            folder->setIcon(0, ui::hierarchy_folder_icon());
        }
        return folder;
    }
    static AssetId image_id(const QTreeWidgetItem& item) {
        return {item.data(0, Qt::UserRole + 3).toULongLong(), item.data(0, Qt::UserRole + 4).toULongLong()};
    }
    QTreeWidgetItem* images_folder() const {
        const auto folder = folders_.find({ObjectId{}, images_type});
        return folder == folders_.end() ? nullptr : folder->second;
    }
    /// The image whose row has the keyboard focus. The selected objects do not show that focus.
    AssetId focused_image() const {
        const auto* item = tree_->hasFocus() ? tree_->currentItem() : nullptr;
        return item ? image_id(*item) : AssetId{};
    }
    /// Delete and Rename must not reach the selected object while an image row looks current.
    bool refuse_on_image() {
        if (!focused_image()) return false;
        say(QStringLiteral("This row is a project image. Click the object that you want to change."));
        return true;
    }
    /// The PNG files of the project, sorted by name.
    std::vector<std::pair<AssetId, QString>> project_images() const {
        std::vector<std::pair<AssetId, QString>> images;
        const auto& project = viewport_.document();
        for (const auto id : project.asset_ids())
            if (const auto path = QString::fromStdString(project.asset(id)->path); path.endsWith(".png", Qt::CaseInsensitive))
                images.emplace_back(id, path);
        std::ranges::stable_sort(images, [](const auto& a, const auto& b) {
            return QFileInfo(a.second).completeBaseName().localeAwareCompare(QFileInfo(b.second).completeBaseName()) < 0;
        });
        return images;
    }
    /// Lists the project images after a rebuilt tree or a change of the assets.
    void refresh_images(bool rebuilt) {
        const auto revision = viewport_.document().revision();
        if (!rebuilt && images_revision_ == revision) return;
        images_revision_ = revision;
        auto images = project_images();
        if (!rebuilt && images == images_) return;
        images_ = std::move(images);
        const QSignalBlocker blocked(tree_);
        auto* folder = images_folder();
        const bool expanded = folder ? folder->isExpanded() : images_expanded_;
        if (folder) qDeleteAll(folder->takeChildren());
        if (!images_.empty() && !folder) {
            folder = new QTreeWidgetItem(tree_);
            folder->setData(0, Qt::UserRole + 2, images_type);
            folder->setFlags(Qt::ItemIsEnabled);
            folder->setIcon(0, ui::hierarchy_folder_icon());
            folders_[{ObjectId{}, images_type}] = folder;
        }
        for (const auto& [id, path] : images_) {
            auto* row = new QTreeWidgetItem(folder);
            row->setText(0, QFileInfo(path).completeBaseName());
            row->setToolTip(0, path);
            row->setData(0, Qt::UserRole + 2, images_type);
            row->setData(0, Qt::UserRole + 3, QVariant::fromValue<qulonglong>(id.scope));
            row->setData(0, Qt::UserRole + 4, QVariant::fromValue<qulonglong>(id.sequence));
            row->setFlags(Qt::ItemIsEnabled);
            row->setSizeHint(0, {0, picture_size.height() + 4});
        }
        finish_folders();
        if (folder && !images_.empty()) {
            folder->setExpanded(expanded);
            pictures_pending_ = true;
        }
        if (filtering() || short_list_rig_) filter();
    }
    /// Pictures load one at a time and only for an open folder, so many images do not hold up the editor.
    void load_next_picture() {
        auto* folder = images_folder();
        if (!folder || !folder->isExpanded()) return image_loader_->stop();
        for (int i = 0; i < folder->childCount(); ++i) {
            auto* row = folder->child(i);
            if (row->data(0, Qt::UserRole + 5).toBool()) continue;
            const QSignalBlocker blocked(tree_);
            row->setData(0, Qt::UserRole + 5, true);
            const auto ratio = tree_->devicePixelRatioF();
            const auto picture = viewport_.artwork_thumbnail(image_id(*row), picture_size * ratio);
            QPixmap canvas(picture_size * ratio);
            canvas.fill(Qt::transparent);
            if (picture.isNull()) {
                row->setForeground(0, tree_->palette().brush(QPalette::Disabled, QPalette::Text));
                row->setToolTip(0, QStringLiteral("%1 cannot be read").arg(images_[static_cast<std::size_t>(i)].second));
            } else {
                row->setData(0, Qt::ForegroundRole, {});
                row->setToolTip(0, images_[static_cast<std::size_t>(i)].second);
                QPainter(&canvas).drawImage((canvas.width() - picture.width()) / 2, (canvas.height() - picture.height()) / 2, picture);
            }
            canvas.setDevicePixelRatio(ratio);
            row->setData(0, Qt::DecorationRole, canvas);
            tree_->viewport()->update();
            return;
        }
        pictures_pending_ = false;
        image_loader_->stop();
    }
    /// Removes empty folders, updates their counts and keeps them after the other rows.
    void finish_folders() {
        std::map<ObjectId, std::vector<QTreeWidgetItem*>> groups;
        for (auto folder = folders_.begin(); folder != folders_.end();) {
            auto* item = folder->second;
            if (!item->childCount()) {
                delete item;
                folder = folders_.erase(folder);
                continue;
            }
            const auto name = QStringLiteral("%1 (%2)")
                .arg(QString::fromLatin1(folder_types[static_cast<std::size_t>(folder->first.second)].name))
                .arg(item->childCount());
            if (item->text(0) != name) item->setText(0, name);
            groups[folder->first.first].push_back(item);
            ++folder;
        }
        for (const auto& [owner, folders] : groups) {
            auto* parent = folders.front()->parent();
            const auto child = [&](int index) { return parent ? parent->child(index) : tree_->topLevelItem(index); };
            const int first = (parent ? parent->childCount() : tree_->topLevelItemCount()) - static_cast<int>(folders.size());
            bool placed = true;
            for (std::size_t i = 0; i < folders.size(); ++i) placed &= child(first + static_cast<int>(i)) == folders[i];
            if (placed) continue;
            for (auto* folder : folders) {
                const auto expanded = expanded_subtree(*folder);
                if (parent) parent->addChild(parent->takeChild(parent->indexOfChild(folder)));
                else tree_->addTopLevelItem(tree_->takeTopLevelItem(tree_->indexOfTopLevelItem(folder)));
                restore_expansion(expanded);
            }
        }
    }
    /// Shows or hides one object without selecting it. Setup only, like the menu command.
    void toggle_row_visibility(ObjectId object) {
        const auto& project = viewport_.document();
        const auto record = project.object(object);
        if (!record || animating_()) {
            window_.statusBar()->showMessage("Visibility belongs to the setup. Open Rig, Mesh or Weights to change it.", 5000);
            return;
        }
        auto definition = record->rig;
        auto* visible = visibility(definition);
        if (!visible) return;
        *visible = !*visible;
        const std::array<ProjectCommand, 1> commands{UpdateRig{object, std::move(definition)}};
        static_cast<void>(edit_batch(commands, {project.id(), project.revision()}));
        refresh();
    }

    /// True for the row of a slot that holds one image and nothing else. It stands for both.
    static bool holds_single_image(const QTreeWidgetItem& item) {
        if (item.text(1) != QLatin1String("Slot") || item.childCount() != 1) return false;
        const auto* image = item.child(0);
        return !image->childCount() &&
            (image->text(1) == QLatin1String("Region") || image->text(1) == QLatin1String("Mesh attachment"));
    }
    void fold_single_images() {
        opened_slot_ = {};
        for (const auto& [id, item] : items_)
            if (holds_single_image(*item)) item->setExpanded(false);
    }
    /// Opens the slot of a selected single image, and closes it again when the selection leaves it.
    void follow_selected_image(std::span<const ObjectId> selection) {
        const auto selected = [&](const QTreeWidgetItem& item) {
            return std::ranges::find(selection, item_id(item)) != selection.end();
        };
        // Rows do not move under a pointer that works in the list, and a search keeps its own open rows.
        if (opened_slot_ && !tree_->hasFocus() && !filter_expansion_) {
            const auto row = items_.find(opened_slot_);
            if (row == items_.end() || !holds_single_image(*row->second)) opened_slot_ = {};
            else if (!selected(*row->second) && !selected(*row->second->child(0))) {
                row->second->setExpanded(false);
                opened_slot_ = {};
            }
        }
        const auto image = selection.empty() ? items_.end() : items_.find(selection.front());
        auto* slot = image == items_.end() ? nullptr : image->second->parent();
        if (!slot || !holds_single_image(*slot) || slot->isExpanded()) return;
        slot->setExpanded(true);
        opened_slot_ = item_id(*slot);
    }

    void insert_hierarchy_row(const ObjectRecord& record) {
        auto* container = row_container(record);
        auto* item = container ? new QTreeWidgetItem(container) : new QTreeWidgetItem(tree_);
        update_row(*item, record);
        item->setData(0, Qt::UserRole, QVariant::fromValue<qulonglong>(record.id.scope));
        item->setData(0, Qt::UserRole + 1, QVariant::fromValue<qulonglong>(record.id.sequence));
        items_.emplace(record.id, item);
        if (!std::holds_alternative<ControlDefinition>(record.rig)) return;
        const QSignalBlocker blocked(controls_list_);
        auto* control = new QListWidgetItem(controls_list_);
        set_control_label(*control, record);
        control->setData(Qt::UserRole, item->data(0, Qt::UserRole));
        control->setData(Qt::UserRole + 1, item->data(0, Qt::UserRole + 1));
        control->setSelected(std::ranges::find(viewport_.selected_objects(), record.id) != viewport_.selected_objects().end());
        control_items_.emplace(record.id, control);
    }

    static std::vector<RowKey> expanded_subtree(QTreeWidgetItem& root) {
        std::vector<RowKey> expanded;
        std::vector<QTreeWidgetItem*> pending{&root};
        while (!pending.empty()) {
            auto* item = pending.back();
            pending.pop_back();
            if (item->isExpanded()) expanded.push_back(row_key(*item));
            for (int i = 0; i < item->childCount(); ++i) pending.push_back(item->child(i));
        }
        return expanded;
    }

    void restore_expansion(std::span<const RowKey> keys) {
        for (const auto& key : keys) {
            if (key.second != no_folder) {
                if (const auto folder = folders_.find(key); folder != folders_.end()) folder->second->setExpanded(true);
            } else if (const auto row = items_.find(key.first); row != items_.end()) row->second->setExpanded(true);
        }
    }

    void reorder_rows(ObjectId parent) {
        const auto siblings = viewport_.document().ordered_children(parent);
        std::map<QTreeWidgetItem*, int> next;
        for (const auto sibling : siblings) {
            auto* item = items_.at(sibling);
            auto* container = item->parent();
            const int desired = next[container]++;
            if ((container ? container->child(desired) : tree_->topLevelItem(desired)) == item) continue;
            const int current = container ? container->indexOfChild(item) : tree_->indexOfTopLevelItem(item);
            if (current < 0) continue;
            const auto expanded = expanded_subtree(*item);
            if (container) container->insertChild(desired, container->takeChild(current));
            else tree_->insertTopLevelItem(desired, tree_->takeTopLevelItem(current));
            restore_expansion(expanded);
        }
    }
    bool begin_tree_move(ObjectId object) {
        tree_move_.reset();
        if (animating_()) return false;
        const auto& project = viewport_.document();
        const auto selection = viewport_.selected_objects();
        const bool member = std::ranges::find(selection, object) != selection.end();
        const auto ids = member ? selection : std::span<const ObjectId>{&object, 1};
        auto roots = selection_roots(ids);
        if (roots.empty()) return false;
        std::vector<ObjectId> ordered;
        for (QTreeWidgetItemIterator row(tree_); *row; ++row) {
            const auto id = item_id(**row);
            if (std::ranges::binary_search(roots, id)) ordered.push_back(id);
        }
        if (ordered.size() != roots.size()) return false;
        tree_move_ = TreeMove{std::move(ordered), {project.id(), project.revision()},
                              {selection.begin(), selection.end()}, viewport_.project_session(),
                              viewport_.previewed_character()};
        return true;
    }
    bool tree_move_is_current() const {
        return tree_move_ && !animating_() && tree_move_->session == viewport_.project_session() &&
               tree_move_->character == viewport_.previewed_character() &&
               std::ranges::equal(tree_move_->selection, viewport_.selected_objects()) &&
               tree_move_->context.document == viewport_.document().id() &&
               tree_move_->context.revision == viewport_.document().revision();
    }
    std::optional<std::pair<ObjectId, ObjectId>> hierarchy_drop(ObjectId target, DropPosition position) const {
        if (!tree_move_is_current()) return std::nullopt;
        const auto& project = viewport_.document();
        const auto record = project.object(target);
        if (!record) return std::nullopt;
        const auto moving = [&](ObjectId id) { return std::ranges::find(tree_move_->objects, id) != tree_move_->objects.end(); };
        if (moving(target)) return std::nullopt;
        if (position == DropPosition::onto && attaches_images(target)) {
            const bool slot = std::holds_alternative<SlotDefinition>(record->rig);
            if (!master_setup() || (slot && tree_move_->objects.size() > 1)) return std::nullopt;
            return std::pair{target, ObjectId{}};
        }
        const auto parent = position == DropPosition::onto ? target : record->parent;
        const auto owner = project.object(parent);
        for (const auto id : tree_move_->objects) {
            const auto value = project.object(id);
            if (!value) return std::nullopt;
            if (parent != value->parent) {
                const bool bone = std::holds_alternative<BoneDefinition>(value->rig);
                const bool slot = std::holds_alternative<SlotDefinition>(value->rig);
                const bool bone_parent = owner && std::holds_alternative<BoneDefinition>(owner->rig);
                const bool rig_parent = owner && std::holds_alternative<SkeletonDefinition>(owner->rig);
                if ((bone || slot) && skeleton_owner(id) != skeleton_owner(parent)) return std::nullopt;
                if (!(value->rig.index() == 0 || (bone && (bone_parent || rig_parent)) || (slot && bone_parent)))
                    return std::nullopt;
            }
        }
        for (auto ancestor = owner; ancestor; ancestor = project.object(ancestor->parent))
            if (moving(ancestor->id)) return std::nullopt;
        if (position == DropPosition::onto) return std::pair{parent, ObjectId{}};
        if (position == DropPosition::above) return std::pair{parent, target};
        const auto siblings = project.ordered_children(parent);
        auto next = std::ranges::find(siblings, target);
        if (next != siblings.end())
            next = std::find_if(std::next(next), siblings.end(), [&](ObjectId id) { return !moving(id); });
        return std::pair{parent, next == siblings.end() ? ObjectId{} : *next};
    }
    bool is_reference(ObjectId id) const {
        const auto record = viewport_.document().object(id);
        return record && std::holds_alternative<ReferenceImageDefinition>(record->rig);
    }
    /// Whether the dragged rows are images without a bone, and the target can carry them.
    bool attaches_images(ObjectId target) const {
        const auto record = viewport_.document().object(target);
        return tree_move_ && record &&
            (std::holds_alternative<BoneDefinition>(record->rig) || std::holds_alternative<SlotDefinition>(record->rig)) &&
            std::ranges::all_of(tree_move_->objects, [this](ObjectId id) { return is_reference(id); });
    }
    bool commit_tree_move(ObjectId parent, ObjectId before = {}) {
        if (!tree_move_is_current()) return false;
        if (attaches_images(parent)) {
            const auto problem = attach_images(tree_move_->objects, parent);
            if (!problem.isEmpty()) say(problem);
            return problem.isEmpty();
        }
        const std::array<ProjectCommand, 1> commands{
            OrderObjects{tree_move_->objects, parent, before, ReparentMode::preserve_world}};
        return edit_batch(commands, tree_move_->context);
    }

    std::optional<ObjectRecord> property_record() const {
        const auto& project = viewport_.document();
        if (refreshing_ || animating_() || viewport_.authoring_pose() || inspected_objects_.size() != 1 || viewport_.selected_object() != inspected_ ||
            project.id() != document_ || project.revision() != inspected_revision_)
            return std::nullopt;
        return project.object(inspected_);
    }
    void submit_property(const ProjectCommand& command) {
        const auto result = viewport_.document().execute(command, {document_, inspected_revision_});
        if (!result) {
            window_.statusBar()->showMessage(QString::fromStdString(result.error().detail), 4000);
            inspected_ = {};
            refresh();
        }
        viewport_.redraw();
    }
    void edit_number(std::size_t field, bool typed = false) {
        // A typed -205 is the same turn as 155, which is how a pose shows it.
        if (field == 5 && std::abs(numeric_[field]->value()) > 180) {
            const QSignalBlocker block(numeric_[field]);
            numeric_[field]->setValue(std::remainder(numeric_[field]->value(), 360));
            typed = true;
        }
        const auto value = numeric_[field]->value();
        auto& project = viewport_.document();
        const bool animate = animating_();
        const bool pose = animate || viewport_.authoring_pose();
        if ((field == 3 && (pose || viewport_.previewed_character())) ||
            !numeric_[field]->isEnabled() || refreshing_ || project.id() != document_ ||
            animate != inspector_animate_ || viewport_.authoring_pose() != inspector_pose_ ||
            viewport_.previewed_character() != inspector_character_ ||
            (animate && (viewport_.authoring_tick() != inspected_tick_ ||
                         (property_animation_ && property_animation_->hierarchy_clip() != inspector_clip_))) ||
            project.revision() != inspected_revision_ ||
            !std::ranges::equal(viewport_.selected_objects(), inspected_objects_) ||
            (value == displayed_numbers_[field] && !typed && !numeric_[field]->modified()))
            return;
        std::vector<ProjectCommand> commands;
        commands.reserve(inspected_objects_.size());
        std::vector<UpdateTransform> poses;
        for (const auto id : inspected_objects_) {
            const auto record = project.object(id);
            if (!record) return;
            const auto previous = displayed_property(*record, field, pose);
            if (!previous) return;
            if (*previous == value) continue;
            if (transform_field(field)) {
                auto affine = pose ? *viewport_.authoring_transform(id) : record->local;
                if (field < 2)
                    (field == 0 ? affine.translation.x : affine.translation.y) = value;
                else {
                    auto components = editable_linear_transform(affine.linear);
                    if (!components) return;
                    switch (field) {
                    case 5: components->rotation = value * std::numbers::pi / 180; break;
                    case 6: components->scale.x = value; break;
                    case 7: components->scale.y = value; break;
                    case 8: components->shear = value; break;
                    default: return;
                    }
                    if (components->scale.y == 0) {
                        window_.statusBar()->showMessage("Scale Y must be nonzero.", 4000);
                        inspected_revision_ = 0;
                        refresh();
                        return;
                    }
                    affine = Transform2D::from_components(affine.translation, components->rotation,
                                                          components->scale, {components->shear, 0});
                }
                if (pose) poses.push_back({id, affine});
                else commands.emplace_back(UpdateTransform{id, affine});
            } else {
                auto definition = record->rig;
                if (field == 2) std::get<BoneDefinition>(definition).length = value;
                else if (field == 3) std::get<ConstraintDefinition>(definition).mix = value;
                else std::get<SlotDefinition>(definition).order = static_cast<int>(value);
                commands.emplace_back(UpdateRig{id, std::move(definition)});
            }
        }
        if (!poses.empty()) {
            if (!viewport_.apply_authoring_transforms(poses))
                window_.statusBar()->showMessage("The selected pose changed before the edit could be applied.", 4000);
            inspected_revision_ = 0;
            refresh();
            return;
        }
        if (commands.empty() || !keep_children(commands)) return;
        const auto result = project.execute(commands, {document_, inspected_revision_});
        if (!result) {
            window_.statusBar()->showMessage(QString::fromStdString(result.error().detail), 4000);
            inspected_revision_ = 0;
            refresh();
        }
        viewport_.redraw();
    }
    QString describe_constraint(const ConstraintDefinition& constraint) const {
        const auto name = [this](ObjectId id) {
            const auto object = viewport_.inspector_source(id);
            return object ? QString::fromStdString(object->name) : QStringLiteral("Unavailable bone");
        };
        const auto target = constraint.target ? name(constraint.target)
            : QStringLiteral("Point (%1, %2)").arg(constraint.position.x).arg(constraint.position.y);
        QStringList chain{name(constraint.bone)};
        if (constraint.child) chain.append(name(constraint.child));
        for (std::size_t i = 1; i < constraint.path_bones.size(); ++i) chain.append(name(constraint.path_bones[i]));
        // Physics moves its bone without a target.
        if (constraint.kind != ConstraintKind::physics) chain.append(target);
        const std::array kinds{"Aim / One-Bone IK", "Two-Bone IK", "Transform", "Path", "Physics"};
        return QStringLiteral("%1 · Order %2\n%3")
            .arg(QString::fromLatin1(kinds.at(static_cast<std::size_t>(constraint.kind))))
            .arg(constraint.order).arg(chain.join(QStringLiteral(" → ")));
    }
    QString external_source_summary(const ObjectRecord& record) const {
#ifdef FOUNDATION_VIEWPORT_FORMAT
        const auto* link = std::get_if<CharacterDefinition>(&record.rig);
        if (link && link->external) {
            const auto asset = viewport_.document().asset(record.asset);
            return QStringLiteral("Read-only source: %1\nDocument %2 · Rig %3 · Pinned revision %4")
                .arg(asset ? QString::fromStdString(asset->path) : QStringLiteral("Missing registration"),
                     QString::fromStdString(id_string(link->external->document)),
                     QString::fromStdString(id_string(link->skeleton)))
                .arg(link->external->revision);
        }
#else
        static_cast<void>(record);
#endif
        return {};
    }
    void update_row(QTreeWidgetItem& item, const ObjectRecord& record) {
            constexpr std::array kinds{"Object", "Skeleton", "Bone",       "Slot",
                                       "Region", "Skin",     "Constraint", "Character", "Animation",
                                       "Mesh", "Mesh attachment", "FFD vertex", "Warp", "Warp point",
                                       "Rig control", "Driven parameter", "Stack strength", "Point attachment", "Reference image", "Bounding box attachment", "Clipping attachment", "Bézier path"};
            static_assert(kinds.size() == std::variant_size_v<RigDefinition>);
        item.setText(0, QString::fromStdString(record.name));
        item.setText(1, QString::fromLatin1(kinds[record.rig.index()]));
        const auto* constraint = std::get_if<ConstraintDefinition>(&record.rig);
        const auto* link = std::get_if<CharacterDefinition>(&record.rig);
        const auto source = external_source_summary(record);
        if (link && link->external) item.setText(1, QStringLiteral("External character"));
        const auto* image = std::get_if<ReferenceImageDefinition>(&record.rig);
        const bool loose = image && image->loose;
        if (loose) item.setText(1, QStringLiteral("Loose image"));
        const bool can_repeat = std::holds_alternative<BoneDefinition>(record.rig) || std::holds_alternative<SlotDefinition>(record.rig);
        if (!can_repeat) item.setData(0, note_role, loose ? QStringLiteral("not attached") : QString{});
        const auto details = constraint ? describe_constraint(*constraint)
            : loose ? QStringLiteral("Drag it onto a bone or slot. Until then no clip or export contains it.") : source;
        item.setToolTip(1, details);
        item.setToolTip(0, item.text(1) + QStringLiteral(" · ") + item.text(0) +
                               (details.isEmpty() ? QString{} : QLatin1Char('\n') + details));
        speak_row(item);
        auto font = item.font(0);
        font.setWeight(std::holds_alternative<SkeletonDefinition>(record.rig) ? QFont::DemiBold : QFont::Normal);
        item.setFont(0, font);
        const auto* bone = std::get_if<BoneDefinition>(&record.rig);
        item.setIcon(0, ui::hierarchy_icon(record.rig.index(), bone ? bone->display_rgb : 0));
        auto definition = record.rig;
        const auto* visible = visibility(definition);
        item.setData(eye_column, Qt::UserRole, visible ? *visible ? 1 : 2 : 0);
        item.setIcon(eye_column, visible ? ui::hierarchy_eye_icon(*visible, true) : QIcon{});
        item.setData(eye_column, Qt::AccessibleTextRole, visible ? *visible ? "Visible" : "Hidden" : "");
        item.setToolTip(eye_column, visible ? *visible ? "Hide" : "Show" : "");
        item.setForeground(0, visible && !*visible ? QBrush(QColor(0x7d, 0x89, 0x98)) : QBrush{});
    }
    /// What Put Away acts on: the selected bones, slots, objects and rigs. Artwork stands for its slot, so that a later
    /// image of the slot stays away too.
    std::vector<ObjectId> away_targets() const {
        const auto& project = viewport_.document();
        std::vector<ObjectId> result;
        for (auto id : viewport_.selected_objects()) {
            auto record = project.object(id);
            if (record && record->parent) {
                const auto parent = project.object(record->parent);
                if (parent && std::holds_alternative<SlotDefinition>(parent->rig)) {
                    id = record->parent;
                    record = parent;
                }
            }
            if (!record || !can_put_away(*record)) return {};
            if (!std::ranges::contains(result, id)) result.push_back(id);
        }
        return result;
    }
    static bool can_put_away(const ObjectRecord& record) {
        return std::holds_alternative<std::monostate>(record.rig) || std::holds_alternative<SkeletonDefinition>(record.rig) ||
            std::holds_alternative<BoneDefinition>(record.rig) || std::holds_alternative<SlotDefinition>(record.rig) ||
            std::holds_alternative<ReferenceImageDefinition>(record.rig);
    }
    /// The object that was put away and took this one along, or an empty ID.
    ObjectId away_root(ObjectId id) const {
        const auto& roots = viewport_.put_away_roots();
        while (id && !roots.contains(id)) {
            const auto record = viewport_.document().object(id);
            id = record ? record->parent : ObjectId{};
        }
        return id;
    }
    bool all_away(std::span<const ObjectId> ids) const {
        return std::ranges::all_of(ids, [this](ObjectId id) { return static_cast<bool>(away_root(id)); });
    }
    /// The put away objects that still exist and lie below no other one.
    std::vector<ObjectId> away_rows() const {
        std::vector<ObjectId> result;
        for (const auto id : viewport_.put_away_roots()) {
            const auto record = viewport_.document().object(id);
            if (record && !away_root(record->parent)) result.push_back(id);
        }
        return result;
    }
    void set_put_away(std::set<ObjectId> roots) {
        viewport_.put_away(std::move(roots));
        refresh_away();
    }
    void toggle_put_away() {
        const auto targets = away_targets();
        if (targets.empty()) return;
        auto roots = viewport_.put_away_roots();
        const auto name = targets.size() == 1 ? object_name(targets.front()) : QStringLiteral("%1 parts").arg(targets.size());
        if (all_away(targets)) {
            for (const auto id : targets)
                for (auto root = away_root(id); root; root = away_root(id)) {
                    if (!roots.erase(root)) break;
                    viewport_.put_away(roots);
                }
            set_put_away(std::move(roots));
            say(targets.size() == 1 ? QStringLiteral("%1 is back.").arg(name) : QStringLiteral("%1 are back.").arg(name));
            return;
        }
        roots.insert(targets.begin(), targets.end());
        set_put_away(std::move(roots));
        say(targets.size() == 1 ? QStringLiteral("%1 is away. It still animates, and the project is unchanged.").arg(name)
                                : QStringLiteral("%1 are away. They still animate, and the project is unchanged.").arg(name));
    }
    /// Leaves the selected parts, the parents they hang on and the targets that move them.
    void put_away_others() {
        const auto targets = away_targets();
        if (targets.empty()) return;
        const auto& project = viewport_.document();
        std::set<ObjectId> kept, above;
        std::vector<ObjectId> pending(targets.begin(), targets.end());
        const auto keep = [&] {
            while (!pending.empty()) {
                const auto id = pending.back();
                pending.pop_back();
                if (!kept.insert(id).second) continue;
                const auto children = project.children(id);
                pending.insert(pending.end(), children.begin(), children.end());
            }
        };
        keep();
        for (const auto id : project.traversal()) {
            const auto record = project.object(id);
            const auto* constraint = record ? std::get_if<ConstraintDefinition>(&record->rig) : nullptr;
            if (constraint && constraint->target && (kept.contains(constraint->bone) || kept.contains(constraint->child)))
                pending.push_back(constraint->target);
        }
        keep();
        for (const auto id : kept)
            for (auto record = project.object(id); record && record->parent && above.insert(record->parent).second;)
                record = project.object(record->parent);
        std::set<ObjectId> roots;
        pending = project.ordered_children({});
        while (!pending.empty()) {
            const auto id = pending.back();
            pending.pop_back();
            const auto record = project.object(id);
            if (!record || kept.contains(id) || !can_put_away(*record)) continue;
            if (!above.contains(id)) {
                roots.insert(id);
                continue;
            }
            const auto children = project.ordered_children(id);
            pending.insert(pending.end(), children.begin(), children.end());
        }
        const auto count = roots.size();
        set_put_away(std::move(roots));
        say(count ? QStringLiteral("Everything else is away. Bring All Back returns it.") : QStringLiteral("There is nothing else to put away."));
    }
    /// Marks the rows of what is away and says so above the list.
    void refresh_away() {
        const auto& parts = viewport_.put_away_parts();
        const auto rows = away_rows();
        for (const auto& [id, item] : items_) {
            const int state = std::ranges::contains(rows, id) ? 2 : parts.contains(id) ? 1 : 0;
            const auto before = item->data(0, away_role).toInt();
            if (before == state) continue;
            item->setData(0, away_role, state);
            speak_row(*item);
            if (state == 2) {
                if (item->isExpanded()) away_open_.insert(id);
                item->setExpanded(false);
            } else if (before == 2 && away_open_.erase(id)) item->setExpanded(true);
        }
        if (rows.empty()) away_open_.clear();
        away_text_->setText(rows.size() == 1 ? QStringLiteral("%1 is away").arg(object_name(rows.front()))
                                             : QStringLiteral("%1 parts are away").arg(rows.size()));
        away_notice_->setVisible(!rows.empty());
    }
    static void speak_row(QTreeWidgetItem& item) {
        const auto note = item.data(0, note_role).toString();
        item.setData(0, Qt::AccessibleTextRole, item.text(0) + QStringLiteral(", ") + item.text(1) +
                                                    (note.isEmpty() ? QString{} : QStringLiteral(", ") + note) +
                                                    (item.data(0, away_role).toInt() ? QStringLiteral(", away") : QString{}));
    }
    /// Tells bones and slots with the same name apart inside each rig.
    void update_row_notes() {
        std::map<std::pair<QString, QString>, std::vector<QTreeWidgetItem*>> names;
        for (const auto& [id, item] : items_)
            if (const auto kind = item->text(1); kind == QLatin1String("Bone") || kind == QLatin1String("Slot"))
                names[{kind, item->text(0)}].push_back(item);
        const auto set_note = [](QTreeWidgetItem& item, const QString& note) {
            if (item.data(0, note_role).toString() == note) return;
            item.setData(0, note_role, note);
            speak_row(item);
        };
        for (const auto& [name, rows] : names) {
            if (rows.size() == 1) {
                set_note(*rows.front(), {});
                continue;
            }
            std::map<const QTreeWidgetItem*, std::vector<std::pair<QTreeWidgetItem*, std::vector<std::string>>>> rigs;
            for (auto* row : rows) {
                std::vector<std::string> path;
                const auto* parent = row->parent();
                for (; parent && parent->text(1) != QLatin1String("Skeleton"); parent = parent->parent())
                    if (!is_folder(*parent)) path.push_back(parent->text(0).toStdString());
                std::ranges::reverse(path);
                rigs[parent].emplace_back(row, std::move(path));
            }
            for (const auto& [rig, members] : rigs) {
                std::vector<ui::RowPath> paths;
                for (const auto& member : members) paths.emplace_back(member.second.begin(), member.second.end());
                const auto notes = ui::duplicate_row_notes(paths);
                for (std::size_t i = 0; i < members.size(); ++i) set_note(*members[i].first, QString::fromStdString(notes[i]));
            }
        }
    }
    /// The bones and images that a row stands for on the character. A constraint shows the bones it works with.
    std::vector<ObjectId> parts_of(ObjectId id) const {
        const auto record = id ? viewport_.document().object(id) : std::nullopt;
        if (!record) return {};
        if (std::holds_alternative<SlotDefinition>(record->rig)) return viewport_.document().children(id);
        if (const auto* constraint = std::get_if<ConstraintDefinition>(&record->rig)) {
            auto parts = constraint->path_bones;
            for (const auto part : {constraint->bone, constraint->child, constraint->target})
                if (part) parts.push_back(part);
            return parts;
        }
        return {id};
    }
    /// Highlights the parts of a row on the character. A short wait keeps the character still while the pointer crosses the list.
    void point_at_row(const QTreeWidgetItem* item) {
        const auto id = item && !is_folder(*item) && !image_id(*item) ? item_id(*item) : ObjectId{};
        if (id == pointed_row_) return;
        pointed_row_ = id;
        if (id && viewport_.pointed_at().empty()) return point_delay_->start();
        point_delay_->stop();
        viewport_.point_at(parts_of(id));
    }
    /// The row that shows an object without opening or scrolling anything: its own, or the closed row above it.
    const QTreeWidgetItem* shown_row(ObjectId id) const {
        const auto found = items_.find(id);
        if (!id || found == items_.end()) return nullptr;
        const QTreeWidgetItem* shown = found->second;
        for (const auto* row = shown; row; row = row->parent()) {
            if (row->isHidden()) shown = row->parent();
            else if (row->parent() && !row->parent()->isExpanded()) shown = row->parent();
        }
        return shown && !is_folder(*shown) ? shown : nullptr;
    }
    void follow_pointer() { static_cast<HierarchyTree*>(tree_)->light(shown_row(viewport_.hovered_object())); }
    /// Whether a search or a type filter chooses the rows. Both look through the whole project, in every tab.
    bool filtering() const { return kind_filter_->currentIndex() || !search_->text().trimmed().isEmpty(); }
    /// Animate lists only what an animator picks: the rig of the open clip with its bones, constraints and controls. Slots
    /// and images are at the top of the Inspector, and other tabs list the whole project.
    bool in_short_list(const QTreeWidgetItem& item) const {
        const auto rig = items_.find(short_list_rig_);
        if (!short_list_rig_ || rig == items_.end()) return true;
        for (const auto* row = rig->second; row; row = row->parent())
            if (row == &item) return true;
        if (image_id(item)) return false;
        for (const auto* parent = item.parent(); parent != rig->second; parent = parent->parent())
            if (!parent) return false;
        if (is_folder(item)) {
            const auto kind = folder_types[static_cast<std::size_t>(item.data(0, Qt::UserRole + 2).toInt())].name;
            return kind == std::string_view{"Constraints"} || kind == std::string_view{"Controls"};
        }
        const auto kind = item.text(1);
        return kind == QLatin1String("Bone") || kind == QLatin1String("Constraint") || kind == QLatin1String("Rig control") ||
            kind == QLatin1String("Driven parameter");
    }
    /// Follows the open clip. The list is complete again outside Animate and while the editor asks for an object or image.
    void update_short_list() {
        const auto clip = animating_() && property_animation_ && pick_bar_->isHidden() ? property_animation_->hierarchy_clip() : nullptr;
        const auto rig = clip ? clip->clip().rig : ObjectId{};
        if (rig == short_list_rig_) return;
        short_list_rig_ = rig;
        if (!filtering()) {
            filter();
            tree_->doItemsLayout();
            // The same selection finds the list where it was. Another one is brought into view.
            restore_full_scroll_ = !animating_() && std::ranges::equal(viewport_.selected_objects(), full_list_selection_);
            if (restore_full_scroll_) tree_->verticalScrollBar()->setValue(full_list_scroll_);
        }
        hierarchy_selection_dirty_ = true;
    }
    void update_selection_visibility() {
        const auto selection = viewport_.selected_objects();
        const auto hidden = std::ranges::count_if(selection, [&](ObjectId id) {
            const auto item = items_.find(id);
            return item != items_.end() && item->second->isHidden() && in_short_list(*item->second);
        });
        const auto count = static_cast<qlonglong>(selection.size());
        const auto summary = selection.size() == 1 ? QStringLiteral("1 object selected")
            : QStringLiteral("%1 objects selected").arg(static_cast<qulonglong>(selection.size()));
        const auto text = summary + QStringLiteral(" · %1 hidden by filters").arg(hidden);
        if (selection_visibility_->accessibleName() != text) {
            selection_visibility_->setAccessibleName(text);
            selection_visibility_->setToolTip(text);
            selection_visibility_->setText(hidden == count ? QStringLiteral("Selection not in list")
                                                           : QStringLiteral("%1 of %2 selected not in list").arg(hidden).arg(count));
        }
        selection_notice_->setVisible(hidden > 0);
    }

    void reveal_selection() {
        const QSignalBlocker block_search(search_);
        const QSignalBlocker block_tree(tree_);
        search_->clear();
        kind_filter_->setCurrentIndex(0);
        filter();
        for (const auto id : viewport_.selected_objects()) {
            if (const auto row = items_.find(id); row != items_.end())
                for (auto* parent = row->second->parent(); parent; parent = parent->parent())
                    parent->setExpanded(true);
        }
        if (const auto primary = items_.find(viewport_.selected_object()); primary != items_.end()) {
            tree_->setCurrentItem(primary->second, 0, QItemSelectionModel::NoUpdate);
            tree_->scrollToItem(primary->second);
            tree_->setFocus(Qt::OtherFocusReason);
        }
        update_selection_visibility();
    }

    void filter() {
        const QSignalBlocker blocked(tree_);
        const auto update_visibility = qScopeGuard([&] { update_selection_visibility(); });
        const auto query = search_->text().trimmed();
        const auto kind = kind_filter_->currentIndex();
        const bool active = !query.isEmpty() || kind != 0;
        if (active && !filter_expansion_) {
            filter_expansion_.emplace();
            filter_scroll_ = tree_->verticalScrollBar()->value();
            for (QTreeWidgetItemIterator it(tree_); *it; ++it)
                if ((*it)->isExpanded()) filter_expansion_->insert(row_key(**it));
        }
        search_matches_.clear();
        if (!active) {
            for (QTreeWidgetItemIterator it(tree_); *it; ++it) {
                if (const bool hidden = !in_short_list(**it); hidden != (*it)->isHidden()) (*it)->setHidden(hidden);
                if (filter_expansion_) (*it)->setExpanded(filter_expansion_->contains(row_key(**it)));
            }
            if (filter_expansion_) tree_->verticalScrollBar()->setValue(filter_scroll_);
            filter_expansion_.reset();
            return;
        }
        std::vector<QTreeWidgetItem*> rows;
        rows.reserve(items_.size());
        for (QTreeWidgetItemIterator it(tree_); *it; ++it) rows.push_back(*it);
        for (auto* item : std::views::reverse(rows)) {
            if (image_id(*item)) {
                item->setHidden(kind || !item->text(0).contains(query, Qt::CaseInsensitive));
                continue;
            }
            if (is_folder(*item)) {
                bool shown = false;
                for (int i = 0; i < item->childCount(); ++i) shown |= !item->child(i)->isHidden();
                item->setHidden(!shown);
                if (shown) item->setExpanded(true);
                continue;
            }
            const auto type = item->text(1);
            const auto filter_type = kind_filter_->currentText();
            const bool match_type = !kind || type == filter_type ||
                (filter_type == "Character" && type == "External character") ||
                (filter_type == "Attachments" && (type == "Region" || type == "Mesh attachment"));
            const bool match_query = item->text(0).contains(query, Qt::CaseInsensitive) ||
                                     item->text(1).contains(query, Qt::CaseInsensitive);
            bool matching_child = false;
            for (int i = 0; i < item->childCount(); ++i)
                matching_child |= !item->child(i)->isHidden();
            if (match_type && match_query) search_matches_.push_back(item_id(*item));
            item->setHidden(!(matching_child || (match_type && match_query)));
            if (matching_child) item->setExpanded(true);
        }
        std::ranges::reverse(search_matches_);
    }
    void select_search_match(int direction) {
        if (search_matches_.empty()) return;
        const auto found = std::ranges::find(search_matches_, viewport_.selected_object());
        const auto count = static_cast<std::ptrdiff_t>(search_matches_.size());
        const auto index = found == search_matches_.end() ? (direction > 0 ? 0 : count - 1)
            : ((found - search_matches_.begin()) + direction + count) % count;
        viewport_.select_object(search_matches_[static_cast<std::size_t>(index)]);
        refresh();
        tree_->scrollToItem(items_.at(viewport_.selected_object()));
    }
    bool await_hierarchy_focus() {
        // This fixture sends Qt key events directly. Give the fixture's actual
        // top-level widget Qt activation even when macOS has another app in front.
        auto* host = tree_->window();
        const auto ready = [this, host] {
            return QApplication::activeWindow() == host && QApplication::focusWidget() == tree_;
        };
        QEventLoop loop;
        QObject::connect(qApp, &QApplication::focusChanged, &loop, [&] {
            if (ready()) loop.quit();
        });
        QT_WARNING_PUSH
        QT_WARNING_DISABLE_DEPRECATED
        QApplication::setActiveWindow(host);
        QT_WARNING_POP
        tree_->setFocus(Qt::OtherFocusReason);
        if (ready()) return true;
        QTimer::singleShot(2000, &loop, &QEventLoop::quit);
        loop.exec();
        return ready();
    }
    void replace_hierarchy_names() {
        if (animating_() || viewport_.authoring_pose()) return;
        auto& project = viewport_.document();
        const EditContext context{project.id(), project.revision()};
        const auto session = viewport_.project_session();
        const auto selected = viewport_.selected_objects();
        const auto candidates = selected.empty() ? project.traversal()
            : std::vector<ObjectId>(selected.begin(), selected.end());
        QDialog dialog(&window_);
        dialog.setWindowTitle("Replace Hierarchy Names");
        QFormLayout form(&dialog);
        QLineEdit find(&dialog), replacement(&dialog);
        find.setAccessibleName("Find name text");
        replacement.setAccessibleName("Replacement name text");
        QCheckBox match_case("Match case", &dialog);
        QListWidget preview(&dialog);
        preview.setAccessibleName("Rename preview");
        QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        form.addRow("Find", &find);
        form.addRow("Replace with", &replacement);
        form.addRow(&match_case);
        form.addRow(&preview);
        form.addRow(&buttons);
        std::vector<ProjectCommand> commands;
        const auto update = [&] {
            preview.clear();
            commands.clear();
            if (!find.text().isEmpty() && viewport_.project_session() == session &&
                viewport_.document().revision() == context.revision) {
                for (const auto id : candidates) {
                    const auto record = viewport_.document().object(id);
                    if (!record) continue;
                    const auto before = QString::fromStdString(record->name);
                    auto after = before;
                    after.replace(find.text(), replacement.text(),
                                  match_case.isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive);
                    if (after == before) continue;
                    preview.addItem(before + QStringLiteral(" → ") + after);
                    commands.emplace_back(RenameObject{id, after.toStdString()});
                }
            }
            buttons.button(QDialogButtonBox::Ok)->setEnabled(!commands.empty());
        };
        QObject::connect(&find, &QLineEdit::textChanged, &dialog, update);
        QObject::connect(&replacement, &QLineEdit::textChanged, &dialog, update);
        QObject::connect(&match_case, &QCheckBox::toggled, &dialog, update);
        QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        update();
        if (dialog.exec() == QDialog::Accepted && viewport_.project_session() == session &&
            !animating_() && !viewport_.authoring_pose())
            static_cast<void>(edit_batch(commands, context));
    }
    void register_tree_navigation() {
        const auto add_action = [this](const char* id, const char* name, auto handler, bool search_navigation = false) {
            actions_.add({QStringLiteral("editor.tree.") + QString::fromLatin1(id), QString::fromLatin1(name),
                          "Tree", QString::fromLatin1(name), input::InputContext::tree, false, false,
                          [handler](input::Trigger) { handler(); },
                          [this, search_navigation] { return tree_->hasFocus() || (search_navigation && search_->hasFocus()); }});
        };
        using Item = QTreeWidgetItem;
        const auto select_row = [this](Item* row) {
            if (!row || row->isHidden()) return;
            tree_->setCurrentItem(row, 0, image_id(*row) ? QItemSelectionModel::NoUpdate : QItemSelectionModel::ClearAndSelect);
            tree_->scrollToItem(row);
        };
        const auto related = [this](int direction, bool bones) -> Item* {
            auto* row = tree_->currentItem();
            if (!row) return nullptr;
            const auto valid = [bones](const Item* item) {
                return item && !item->isHidden() && (!bones || item->text(1) == "Bone");
            };
            if (direction == 0) {
                for (auto* parent = row->parent(); parent; parent = parent->parent())
                    if (valid(parent)) return parent;
                return nullptr;
            }
            if (direction == 1) {
                for (int i = 0; i < row->childCount(); ++i)
                    if (valid(row->child(i))) return row->child(i);
                return nullptr;
            }
            auto* parent = row->parent();
            const auto index = parent ? parent->indexOfChild(row) : tree_->indexOfTopLevelItem(row);
            const auto count = parent ? parent->childCount() : tree_->topLevelItemCount();
            const int step = direction == 2 ? -1 : 1;
            for (int i = index + step; i >= 0 && i < count; i += step) {
                auto* result = parent ? parent->child(i) : tree_->topLevelItem(i);
                if (valid(result)) return result;
            }
            return nullptr;
        };
        constexpr std::array ids{"parent", "child", "previous_sibling", "next_sibling"};
        constexpr std::array names{"Parent", "Child", "Previous Sibling", "Next Sibling"};
        for (std::size_t i = 0; i < ids.size(); ++i) {
            add_action(ids[i], names[i], [related, select_row, i] { select_row(related(static_cast<int>(i), false)); });
            const auto id = QByteArray(ids[i]) + "_bone";
            const auto name = QByteArray(names[i]) + " Bone";
            add_action(id.constData(), name.constData(),
                       [related, select_row, i] { select_row(related(static_cast<int>(i), true)); });
        }
        add_action("tree_up", "Tree Up", [this, select_row] {
            if (auto* current = tree_->currentItem()) select_row(tree_->itemAbove(current));
        });
        add_action("tree_down", "Tree Down", [this, select_row] {
            if (auto* current = tree_->currentItem()) select_row(tree_->itemBelow(current));
        });
        add_action("expand", "Expand", [this] {
            if (auto* row = tree_->currentItem()) row->setExpanded(true);
        });
        add_action("collapse", "Collapse", [this] {
            if (auto* row = tree_->currentItem()) row->setExpanded(false);
        });
        add_action("expand_collapse", "Expand/Collapse", [this] {
            if (auto* row = tree_->currentItem()) row->setExpanded(!row->isExpanded());
        });
        add_action("scroll_to_selection", "Scroll To Selection", [this] {
            if (auto* row = tree_->currentItem()) tree_->scrollToItem(row);
        });
        add_action("replace", "Replace", [this] { replace_hierarchy_names(); });
        add_action("search", "Search", [this] {
            // Enter belongs to the search in the hierarchy, except on an image, which it uses.
            if (const auto image = focused_image()) return use_image(image);
            search_->setFocus();
            search_->selectAll();
        });
        add_action("search_next", "Search - Next", [this] { select_search_match(1); }, true);
        add_action("search_previous", "Search - Previous", [this] { select_search_match(-1); }, true);
        add_action("search_select_all", "Search - Select All", [this] {
            if (search_matches_.empty()) return;
            viewport_.select_objects(search_matches_);
            refresh();
        }, true);
        add_action("search_clear", "Search - Clear", [this] { search_->clear(); });
        add_action("tree_filter", "Tree Filter", [this] {
            kind_filter_->popup(filter_button_->mapToGlobal(QPoint(0, filter_button_->height())));
        });
        add_action("tree_filter_bones", "Tree Filter - Bones", [this] { kind_filter_->setCurrentText("Bone"); });
        add_action("tree_filter_slots", "Tree Filter - Slots", [this] { kind_filter_->setCurrentText("Slot"); });
        add_action("tree_filter_attachments", "Tree Filter - Attachments",
                   [this] { kind_filter_->setCurrentText("Attachments"); });

    }
    static ObjectId item_id(const QTreeWidgetItem& item) {
        return {item.data(0, Qt::UserRole).toULongLong(), item.data(0, Qt::UserRole + 1).toULongLong()};
    }
    void publish_authoring_context(bool animate, bool posed,
                                   const std::shared_ptr<const CompiledAnimation>& clip) const {
        if (!authoring_context_changed_) return;
        const auto& project = viewport_.document();
        const auto preview = project.object(viewport_.previewed_character());
        const auto* link = preview ? std::get_if<CharacterDefinition>(&preview->rig) : nullptr;
        QString preview_context;
        if (link) {
            const auto format = !animate && posed ? QStringLiteral("Character: %1") : QStringLiteral("Preview: %1");
            preview_context = format.arg(QString::fromStdString(preview->name));
            if (link->external)
                preview_context += QStringLiteral(" (external read-only source)");
        }

        std::set<ObjectId> owners;
        for (const auto id : viewport_.selected_objects()) {
            const auto record = project.object(id);
            auto owner = ObjectId{};
            if (const auto* animation = record ? std::get_if<AnimationDefinition>(&record->rig) : nullptr)
                owner = animation->rig;
            else if (const auto* character = record ? std::get_if<CharacterDefinition>(&record->rig) : nullptr)
                owner = character->skeleton;
            else
                owner = skeleton_owner(id);
            if (owner) owners.insert(owner);
        }
        QStringList selected_rigs;
        for (const auto owner : owners)
            if (const auto rig = viewport_.inspector_source(owner))
                selected_rigs.append(QString::fromStdString(rig->name));

        const auto selection_context = selected_rigs.isEmpty() ? QStringLiteral("No rig selected")
            : selected_rigs.size() == 1 ? QStringLiteral("Rig: %1").arg(selected_rigs.front())
            : QStringLiteral("Multiple rigs: %1").arg(selected_rigs.join(QStringLiteral(", ")));
        QStringList context;
        if (animate) {
            const auto record = clip ? project.object(clip->id()) : std::nullopt;
            const auto rig = clip ? project.object(clip->clip().rig) : std::nullopt;
            if (record && rig) {
                context.append(QStringLiteral("%1 · %2").arg(QString::fromStdString(rig->name),
                                                             QString::fromStdString(record->name)));
                if (link && !link->external && link->skeleton != clip->clip().rig)
                    context.append(QStringLiteral("Clip cannot animate preview"));
                if (!selected_rigs.isEmpty() && (owners.size() != 1 || !owners.contains(rig->id)))
                    context.append(QStringLiteral("Selection: %1").arg(selected_rigs.join(QStringLiteral(", "))));
            } else {
                context.append(QStringLiteral("No active clip"));
                context.append(selection_context);
            }
        } else if (!posed || !link) {
            if (viewport_.previews_clip_in_setup()) context.append(QStringLiteral("Clip preview, setup unchanged"));
            else if (posed) context.append(viewport_.weight_tool_active() ? QStringLiteral("Test pose, painting weights")
                                                                  : QStringLiteral("Test pose, setup unchanged"));
            context.append(selection_context);
        }
        if (!preview_context.isEmpty()) context.append(preview_context);
        authoring_context_changed_(context.join(QStringLiteral(" · ")));
    }

    QString rig_edit_scope(ObjectId target) const {
        const auto& project = viewport_.document();
        const auto row = project.object(target);
        if (!row) return {};
        const auto name = QString::fromStdString(row->name);
        if (std::holds_alternative<CharacterDefinition>(row->rig))
            return QStringLiteral("Linked character: %1").arg(name);
        const auto owner = project.object(skeleton_owner(target));
        if (!owner) return {};
        return QStringLiteral("Master rig: %1 · Target: %2").arg(QString::fromStdString(owner->name), name) +
            linked_character_note(project.rig_dependents(owner->id).size());
    }
    QStringList rig_edit_scopes(std::span<const ObjectId> selection) const {
        QStringList scopes;
        std::set<ObjectId> owners;
        for (const auto id : selection) {
            const auto owner = selection.size() == 1 ? id : skeleton_owner(id);
            if (owners.insert(owner ? owner : id).second) {
                const auto scope = rig_edit_scope(owner ? owner : id);
                if (!scope.isEmpty()) scopes.append(scope);
            }
        }
        return scopes;
    }
    void open_hierarchy_menu(const QPoint& point) {
        QMenu context(tree_);
        populate_hierarchy_menu(context);
        context.exec(point);
    }
    // Commands for one selected object. Configure commands stay here until Properties holds their fields.
    void populate_type_menu(QMenu& context, const ObjectRecord& row) {
        const auto add_all = [&](std::initializer_list<const char*> ids) {
            context.addSeparator();
            ui::add_commands(context, actions_, std::span{ids.begin(), ids.size()});
        };
        const auto add_submenu = [&](const char* title, std::span<const char* const> ids) {
            auto* menu = context.addMenu(QString::fromLatin1(title));
            menu->setToolTipsVisible(true);
            ui::add_commands(*menu, actions_, ids);
        };
        const auto is = [&]<class Definition>(std::type_identity<Definition>) {
            return std::holds_alternative<Definition>(row.rig);
        };
        if (is(std::type_identity<SkeletonDefinition>{})) {
            add_all({"rig.bone_create", "rig.duplicate", "editor.new.new_skin"});
        } else if (is(std::type_identity<BoneDefinition>{})) {
            add_all({"rig.bone_create", "editor.new.new_slot"});
            add_submenu("Add Constraint", ui::add_constraints);
            add_all({"rig.reparent", "rig.bone_length", "rig.bone_compensate", "character.reset_transform",
                     "animation.copy_bone_pose"});
        } else if (is(std::type_identity<SlotDefinition>{})) {
            add_submenu("Add Attachment", std::span{ui::add_artwork}.subspan(1, 6));
            add_submenu("Move in Draw Order", ui::draw_order_steps);
            add_all({"rig.slot_attachment", "rig.slot_configure", "rig.draw_order", "rig.animate_order_top",
                     "rig.animate_order_bottom"});
        } else if (is(std::type_identity<RegionDefinition>{})) {
            add_all({"rig.attachment_configure", "rig.image_sequence", "mesh.from_region"});
        } else if (is(std::type_identity<MeshAttachmentDefinition>{})) {
            add_all({"rig.attachment_configure", "rig.image_sequence", "mesh.edit_stack"});
        } else if (is(std::type_identity<ConstraintDefinition>{})) {
            add_all({"rig.constraint_configure"});
        } else if (is(std::type_identity<SkinDefinition>{})) {
            add_all({"rig.skin_select", "rig.skin_configure", "rig.skin_default"});
        } else if (is(std::type_identity<PathAttachmentDefinition>{})) {
            add_all({"rig.path_configure"});
        } else if (is(std::type_identity<BoundingBoxAttachmentDefinition>{})) {
            add_all({"rig.hitbox_configure", "rig.hitbox_bounds"});
        } else if (is(std::type_identity<ClippingAttachmentDefinition>{})) {
            add_all({"rig.clipping_configure"});
        } else if (is(std::type_identity<PointAttachmentDefinition>{})) {
            add_all({"rig.point_coordinates"});
        } else if (is(std::type_identity<ReferenceImageDefinition>{})) {
            add_all({"rig.attach_image", "rig.reference_visibility"});
        } else if (is(std::type_identity<WarpDefinition>{})) {
            add_all({"mesh.edit_warp_lattice", "mesh.inspect_warp_lattice", "mesh.warp_targets"});
        } else if (is(std::type_identity<ControlDefinition>{})) {
            add_all({"rig.edit_control", "rig.reset_control", "rig.animate_control"});
        } else if (const auto* link = std::get_if<CharacterDefinition>(&row.rig); link && !link->external) {
            add_all({"character.preview", "character.skin", "character.artwork", "character.mesh_attachment",
                     "character.length", "character.translation", "character.reset_override",
                     "character.make_unique"});
        }
    }
    void populate_hierarchy_menu(QMenu& context) {
        for (const auto& scope : rig_edit_scopes(viewport_.selected_objects())) context.addSection(scope);
        context.setToolTipsVisible(true);
        const auto add_action = [&](const char* id) { ui::add_commands(context, actions_, std::array{id}); };
        for (const auto* id : {"selection.rename", "rig.bone_duplicate", "selection.put_away", "selection.put_away_others",
                               "rig.bone_visibility", "selection.delete"})
            add_action(id);
        // These two take back what they did, so they say which way they go.
        const auto away = away_targets();
        const auto ids = viewport_.selected_objects();
        for (auto* item : context.actions()) {
            if (item->data().toString() == QLatin1String("selection.put_away") && !away.empty() && all_away(away))
                item->setText(QStringLiteral("Bring Back"));
            if (item->data().toString() == QLatin1String("rig.bone_visibility") && std::ranges::any_of(ids, [this](ObjectId id) {
                    auto record = viewport_.document().object(id);
                    const auto* visible = record ? visibility(record->rig) : nullptr;
                    return visible && !*visible;
                })) item->setText(QStringLiteral("Show in Setup"));
        }
        const auto row = selected();
        if (row && (std::holds_alternative<MeshAttachmentDefinition>(row->rig) ||
                    std::holds_alternative<MeshDefinition>(row->rig))) {
            context.addSeparator();
            for (const auto* id : {"mesh.viewport_vertices", "mesh.viewport_edges"})
                add_action(id);
        }
        const auto* link = row ? std::get_if<CharacterDefinition>(&row->rig) : nullptr;
        if (has_selected_character() && link && link->external) {
            context.addSeparator();
            for (const auto* id : {"character.refresh", "character.preview_external_animation",
                                   "character.skin", "character.artwork", "character.length",
                                   "character.translation", "character.reset_override", "character.make_unique"})
                add_action(id);
        }
        if (viewport_.selected_objects().size() == 1 && row) populate_type_menu(context, *row);
        context.addSeparator();
        auto* selection = context.addMenu("Selection");
        selection->setToolTipsVisible(true);
        ui::add_commands(*selection, actions_, ui::selection_commands);
    }
    template<class Definition> bool has_rig_type() const {
        const auto& project = viewport_.document();
        return std::ranges::any_of(project.traversal(), [&](ObjectId id) {
            const auto row = project.object(id);
            return row && std::holds_alternative<Definition>(row->rig);
        });
    }
    bool has_selected_character() const {
        const auto row = selected();
        return viewport_.selected_objects().size() == 1 && row &&
            std::holds_alternative<CharacterDefinition>(row->rig);
    }
    std::optional<ObjectRecord> selected() const {
        return viewport_.document().object(viewport_.selected_object());
    }
    template <typename Callback>
    void add(QMenu* menu, QString id, QString category, QString reference, QString title, Callback callback,
             std::optional<input::EditorMode> required_mode = input::EditorMode::setup,
             std::function<bool()> available = {}) {
        actions_.menu(*menu, {std::move(id), std::move(title), std::move(category), std::move(reference),
                              input::InputContext::global, false, false,
                              [callback = std::move(callback)](input::Trigger) { callback(); }, std::move(available), required_mode});
    }
    template <typename Callback> void name(const QString& label, const QString& initial, Callback callback) {
        bool ok = false;
        const auto value =
            QInputDialog::getText(&window_, QStringLiteral("Rig"), label, QLineEdit::Normal, initial, &ok);
        if (ok && !value.isEmpty())
            callback(value.toStdString());
    }
    /// Lets the user type a name in the hierarchy row of an object. Enter or a click elsewhere keeps it, Escape does not.
    void name_in_row(ObjectId id) {
        const auto record = viewport_.document().object(id);
        if (!record) return;
        if (row_name_) row_name_->finish(true);
        for (auto* parent = tree_->parentWidget(); parent; parent = parent->parentWidget())
            if (auto* dock = qobject_cast<QDockWidget*>(parent)) {
                dock->show();
                dock->raise();
                break;
            }
        refresh();
        const auto row = items_.find(id);
        if (row == items_.end()) return;
        if (row->second->isHidden()) {
            search_->clear();
            kind_filter_->setCurrentIndex(0);
        }
        tree_->scrollToItem(row->second);
        named_row_ = id;
        const auto name = QString::fromStdString(record->name);
        const auto session = viewport_.project_session();
        row_name_ = new RowName(tree_->viewport(), name, [this, id, session](const QString& text) {
            const auto current = viewport_.document().object(id);
            if (!current || session != viewport_.project_session() || animating_() || text.trimmed().isEmpty() ||
                text.toStdString() == current->name) return;
            auto& project = viewport_.document();
            if (const auto result = project.execute(RenameObject{id, text.toStdString()}, {project.id(), project.revision()}); !result)
                say(QString::fromStdString(result.error().detail));
            viewport_.redraw();
        });
        place_row_name();
        row_name_->show();
        row_name_->setFocus(Qt::OtherFocusReason);
        row_name_->selectAll();
    }
    /// Keeps the name field on its row when the rows change or scroll.
    void place_row_name() {
        if (!row_name_ || !row_name_->is_open()) return;
        const auto row = items_.find(named_row_);
        if (row == items_.end() || !viewport_.document().object(named_row_)) return row_name_->finish(false);
        auto area = tree_->visualRect(tree_->indexFromItem(row->second, 0));
        if (area.isEmpty()) return;
        area.setLeft(area.left() + tree_->iconSize().width() + 4);
        if (row_name_->geometry() != area) row_name_->setGeometry(area);
    }
    /// Types a name into the open field, or leaves it with Escape when the text is null. For tests.
    bool answer_row_name(const QString& text) {
        if (!row_name_ || !row_name_->is_open() || QApplication::activeModalWidget()) return false;
        const QPointer<RowName> field = row_name_;
        if (!text.isNull()) field->setText(text);
        QKeyEvent key(QEvent::KeyPress, text.isNull() ? Qt::Key_Escape : Qt::Key_Return, {});
        QCoreApplication::sendEvent(field, &key);
        refresh();
        return !field || !field->is_open();
    }
    template <typename Callback> void rig_copy_name(ObjectId target, const QString& suffix, Callback callback) {
        const auto record = viewport_.document().object(target);
        if (!record) return;
        const auto session = viewport_.project_session();
        const auto revision = viewport_.document().revision();
        const auto character = viewport_.previewed_character();
        name(rig_edit_scope(target) + QStringLiteral("\nNew Rig Name"),
             QString::fromStdString(record->name) + suffix, [&](std::string value) {
            if (session != viewport_.project_session() || revision != viewport_.document().revision() ||
                character != viewport_.previewed_character() || animating_() ||
                viewport_.selected_objects().size() != 1 || target != viewport_.selected_object())
                return;
            callback(std::move(value));
        });
    }
    ObjectId choose(const QString& title, std::initializer_list<std::size_t> types) {
        QStringList names;
        std::vector<ObjectId> ids;
        for (const auto id : viewport_.document().traversal()) {
            const auto record = viewport_.document().object(id);
            if (record && std::ranges::find(types, record->rig.index()) != types.end()) {
                ids.push_back(id);
                names.push_back(
                    QStringLiteral("%1. %2").arg(ids.size()).arg(QString::fromStdString(record->name)));
            }
        }
        if (names.empty())
            return {};
        bool ok = false;
        const auto result = QInputDialog::getItem(&window_, title, title, names, 0, false, &ok);
        const auto index = names.indexOf(result);
        return ok && index >= 0 ? ids[static_cast<std::size_t>(index)] : ObjectId{};
    }
    void edit(ProjectCommand command, bool select_new = false) {
        auto& project = viewport_.document();
        const auto result = project.execute(command, {project.id(), project.revision()});
        if (!result) {
            QMessageBox::warning(&window_, QStringLiteral("Rig Command"),
                                 QString::fromStdString(result.error().detail));
            return;
        }
        if (select_new && !result->created_objects.empty())
            viewport_.select_object(result->created_objects.front());
        viewport_.redraw();
    }
#ifdef FOUNDATION_VIEWPORT_FORMAT
    static std::filesystem::path project_file_path(const QString& value) {
        const auto bytes = value.toUtf8();
        return std::filesystem::path(std::u8string(bytes.cbegin(), bytes.cend()));
    }

    void preview_external_animation() {
        const auto record = selected();
        const auto* link = record ? std::get_if<CharacterDefinition>(&record->rig) : nullptr;
        if (!link || !link->external) return;
        auto source = ProjectFormat::load_rig_dependency(viewport_.document(), record->id,
            project_file_path(QFileInfo(viewport_.project_path()).absolutePath()));
        if (!source) {
            QMessageBox::warning(&window_, QStringLiteral("External Animation"),
                                 QString::fromStdString(source.error().detail));
            return;
        }
        QDialog dialog(&window_);
        dialog.setObjectName(QStringLiteral("dynamo.external-animation"));
        dialog.setWindowTitle(QStringLiteral("Read-only External Animation"));
        QFormLayout form(&dialog);
        QComboBox clips;
        clips.setObjectName(QStringLiteral("external.clip"));
        std::vector<ObjectId> ids;
        for (const auto id : (*source)->children()) {
            const auto candidate = (*source)->object(id);
            const auto* clip = candidate ? std::get_if<AnimationDefinition>(&candidate->rig) : nullptr;
            if (clip && clip->rig == link->skeleton) {
                clips.addItem(rig_item_name(*candidate));
                ids.push_back(id);
            }
        }
        if (ids.empty()) {
            QMessageBox::information(&window_, QStringLiteral("External Animation"),
                                     QStringLiteral("The pinned master has no animation clips."));
            return;
        }
        QLabel scope(rig_edit_scope(record->id) + QStringLiteral("\n") + external_source_summary(*record));
        scope.setTextFormat(Qt::PlainText);
        scope.setWordWrap(true);
        QSlider playhead(Qt::Horizontal);
        playhead.setObjectName(QStringLiteral("external.playhead"));
        constexpr int scrub_steps = 10000;
        playhead.setRange(0, scrub_steps);
        QPushButton play(QStringLiteral("Play"));
        play.setCheckable(true);
        play.setObjectName(QStringLiteral("external.play"));
        QDialogButtonBox buttons(QDialogButtonBox::Close);
        form.addRow(&scope);
        form.addRow(QStringLiteral("Pinned clip"), &clips);
        form.addRow(QStringLiteral("Playhead"), &playhead);
        form.addRow(&play);
        form.addRow(&buttons);

        const auto session = viewport_.project_session();
        const auto previous_preview = viewport_.previewed_character();
        viewport_.preview_character(record->id);
        std::shared_ptr<const CompiledAnimation> animation;
        AnimationPlayback playback;
        QTimer timer;
        QElapsedTimer elapsed;
        std::vector<AnimationEvent> events;
        const auto render_preview = [&] {
            if (viewport_.project_session() != session || viewport_.selected_object() != record->id ||
                viewport_.previewed_character() != record->id || viewport_.document().object(record->id) != record) {
                dialog.reject();
                return;
            }
            viewport_.animate_clip(animation, playback.time());
            viewport_.redraw();
        };
        const auto load_clip = [&] {
            auto compiled = compile_animation(**source, ids.at(static_cast<std::size_t>(clips.currentIndex())));
            animation = compiled ? *compiled : nullptr;
            playback.bind(animation);
            playback.repeat(true);
            play.setChecked(false);
            play.setEnabled(animation && animation->clip().duration > 0);
            playhead.setEnabled(bool(animation));
            playhead.setValue(0);
            render_preview();
        };
        QObject::connect(&clips, &QComboBox::currentIndexChanged, &dialog, [&](int) { load_clip(); });
        QObject::connect(&playhead, &QSlider::valueChanged, &dialog, [&](int value) {
            if (!animation) return;
            const auto duration = animation->clip().duration;
            playback.seek(duration / scrub_steps * value + duration % scrub_steps * value / scrub_steps);
            render_preview();
        });
        QObject::connect(&play, &QPushButton::toggled, &dialog, [&](bool playing) {
            play.setText(playing ? QStringLiteral("Pause") : QStringLiteral("Play"));
            if (playing) {
                playback.play();
                elapsed.start();
                timer.start(16);
            } else {
                timer.stop();
                playback.pause();
            }
        });
        QObject::connect(&timer, &QTimer::timeout, &dialog, [&] {
            static_cast<void>(playback.advance(elapsed.restart() * animation_ticks_per_second / 1000, events));
            const QSignalBlocker silent(&playhead);
            playhead.setValue(static_cast<int>(static_cast<double>(playback.time()) * scrub_steps /
                                               static_cast<double>(animation->clip().duration)));
            render_preview();
        });
        QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        load_clip();
        dialog.exec();
        if (viewport_.project_session() == session) {
            viewport_.animate_clip({}, 0);
            if (viewport_.previewed_character() == record->id) viewport_.preview_character(previous_preview);
            viewport_.redraw();
        }
    }

    void link_external_character() {
        const auto owner_path = viewport_.project_path();
        const auto session = viewport_.project_session();
        const EditContext context{viewport_.document().id(), viewport_.document().revision()};
        QDialog dialog(&window_);
        dialog.setWindowTitle(QStringLiteral("Link External Character"));
        dialog.setObjectName(QStringLiteral("dynamo.external-link"));
        QFormLayout form(&dialog);
        QLineEdit path;
        path.setObjectName(QStringLiteral("external.path"));
        QPushButton browse(QStringLiteral("Browse…"));
        QPushButton inspect(QStringLiteral("Load Source"));
        QComboBox rigs;
        rigs.setObjectName(QStringLiteral("external.rig"));
        QLineEdit name(QStringLiteral("Character"));
        name.setObjectName(QStringLiteral("external.name"));
        QLabel identity, problem;
        identity.setObjectName(QStringLiteral("external.identity"));
        problem.setObjectName(QStringLiteral("rig.problem"));
        identity.setWordWrap(true);
        problem.setWordWrap(true);
        identity.setTextFormat(Qt::PlainText);
        problem.setTextFormat(Qt::PlainText);
        QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        auto* accept = buttons.button(QDialogButtonBox::Ok);
        accept->setEnabled(false);
        form.addRow(QStringLiteral("Source project"), &path);
        form.addRow(&browse, &inspect);
        form.addRow(&identity);
        form.addRow(QStringLiteral("Master rig"), &rigs);
        form.addRow(QStringLiteral("Character name"), &name);
        form.addRow(&problem);
        form.addRow(&buttons);
        std::vector<ObjectId> roots;
        ExternalRigPin pin{};
        QObject::connect(&path, &QLineEdit::textChanged, &dialog, [&] {
            roots.clear();
            rigs.clear();
            identity.clear();
            problem.clear();
            accept->setEnabled(false);
        });
        QObject::connect(&browse, &QPushButton::clicked, &dialog, [&] {
            const auto file = QFileDialog::getOpenFileName(&dialog, QStringLiteral("Select External Project"),
                QFileInfo(owner_path).absolutePath(), QStringLiteral("DynaMo Projects (*.dynamo);;All Files (*)"));
            if (!file.isEmpty()) {
                path.setText(file);
                inspect.click();
            }
        });
        QObject::connect(&inspect, &QPushButton::clicked, &dialog, [&] {
            roots.clear();
            rigs.clear();
            identity.clear();
            accept->setEnabled(false);
            auto source = ProjectFormat::load(project_file_path(path.text()));
            if (!source) {
                problem.setText(QString::fromStdString(source.error().detail));
                return;
            }
            if ((*source)->id() == context.document) {
                problem.setText(QStringLiteral("A project cannot link to itself."));
                return;
            }
            pin = {(*source)->id(), (*source)->revision()};
            for (const auto id : (*source)->children()) {
                const auto record = (*source)->object(id);
                if (!record || !std::holds_alternative<SkeletonDefinition>(record->rig)) continue;
                roots.push_back(id);
                rigs.addItem(rig_item_name(*record));
            }
            identity.setText(QStringLiteral("Read-only source: %1\nDocument %2 · Revision %3")
                .arg(QFileInfo(path.text()).fileName(), QString::fromStdString(id_string(pin.document)))
                .arg(pin.revision));
            problem.setText(roots.empty() ? QStringLiteral("The source has no master rigs.") : QString{});
            accept->setEnabled(!roots.empty());
        });
        QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
            if (session != viewport_.project_session() || animating_() || viewport_.project_path() != owner_path) {
                problem.setText(QStringLiteral("The consuming project changed. Reopen the link dialog."));
                return;
            }
            if (rigs.currentIndex() < 0) return;
            auto result = ProjectFormat::link_rig_dependency(viewport_.document(),
                project_file_path(QFileInfo(owner_path).absolutePath()), project_file_path(path.text()), pin,
                roots.at(static_cast<std::size_t>(rigs.currentIndex())), name.text().toStdString(), context);
            if (!result) {
                problem.setText(QString::fromStdString(result.error().detail));
                return;
            }
            const auto id = result->created_objects.front();
            viewport_.preview_character(id);
            viewport_.select_object(id);
            dialog.accept();
        });
        dialog.exec();
    }
#endif
    bool master_setup() const {
        return !animating_() && !viewport_.authoring_pose() && !viewport_.previewed_character();
    }
    ObjectId skeleton_owner(ObjectId id) const {
        auto record = viewport_.inspector_source(id);
        while (record && record->parent) record = viewport_.inspector_source(record->parent);
        return record && std::holds_alternative<SkeletonDefinition>(record->rig) ? record->id : ObjectId{};
    }
    template <class Definition>
    std::vector<ObjectRecord> rig_records(ObjectId owner) const {
        std::vector<ObjectRecord> result;
        auto& project = viewport_.document();
        auto pending = project.ordered_children(owner);
        for (std::size_t i = 0; i < pending.size(); ++i) {
            auto record = project.object(pending[i]);
            if (!record) continue;
            if (std::holds_alternative<Definition>(record->rig)) result.push_back(*record);
            if (std::holds_alternative<BoneDefinition>(record->rig)) {
                const auto children = project.ordered_children(record->id);
                pending.insert(pending.end(), children.begin(), children.end());
            }
        }
        return result;
    }
    static QString rig_item_name(const ObjectRecord& record) {
        return QStringLiteral("%1 [%2]").arg(QString::fromStdString(record.name)).arg(record.id.sequence);
    }
    void cycle_skin(int step) {
        const auto character = viewport_.previewed_character();
        auto owner = character ? character : skeleton_owner(viewport_.selected_object());
        std::vector<ObjectRecord> skins;
        if (character) {
            skins = viewport_.preview_rig_records(character);
            std::erase_if(skins, [](const auto& record) { return !std::holds_alternative<SkinDefinition>(record.rig); });
        } else {
            if (!owner) {
                const auto roots = viewport_.document().children();
                for (const auto id : roots)
                    if (std::holds_alternative<SkeletonDefinition>(viewport_.document().object(id)->rig)) {
                        if (owner) return;
                        owner = id;
                    }
            }
            if (owner) skins = rig_records<SkinDefinition>(owner);
        }
        if (skins.empty()) return;
        const auto found = std::ranges::find(skins, viewport_.active_skin(owner), &ObjectRecord::id);
        const auto size = static_cast<int>(skins.size());
        const auto current = found == skins.end() ? (step > 0 ? -1 : 0)
                                                  : static_cast<int>(found - skins.begin());
        viewport_.choose_skin(skins[static_cast<std::size_t>((current + step + size) % size)].id, owner);
    }
    /// Adds the child transforms for "Don't move". False when the children cannot be kept; nothing is edited then.
    bool keep_children(std::vector<ProjectCommand>& commands) {
        if (!viewport_.keeps_children()) return true;
        std::vector<UpdateTransform> edits;
        for (const auto& command : commands)
            if (const auto* edit = std::get_if<UpdateTransform>(&command)) edits.push_back(*edit);
        auto kept = viewport_.kept_children(edits);
        if (!kept) {
            window_.statusBar()->showMessage(QString::fromStdString(kept.error().detail), 5000);
            inspected_revision_ = 0;
            refresh();
            return false;
        }
        for (auto& child : *kept) commands.emplace_back(std::move(child));
        return true;
    }
    void compensate_bone() {
        const auto record = selected();
        if (!master_setup() || viewport_.selected_objects().size() != 1 || !record ||
            !std::holds_alternative<BoneDefinition>(record->rig)) return;
        auto& project = viewport_.document();
        const auto world = project.world_transform(record->id);
        if (!world) return;
        const auto context = EditContext{project.id(), project.revision()};
        const auto session = viewport_.project_session();
        QDialog dialog(&window_);
        dialog.setWindowTitle("Compensated Bone Transform");
        QFormLayout form(&dialog);
        QDoubleSpinBox x, y, angle, sx, sy;
        const auto field = [&](QDoubleSpinBox& input, const char* id, const char* label, double initial) {
            input.setObjectName(QString::fromLatin1(id));
            input.setRange(-1000000, 1000000);
            input.setDecimals(5);
            input.setValue(initial);
            form.addRow(QString::fromLatin1(label), &input);
        };
        field(x, "compensate.x", "Local X offset", 0);
        field(y, "compensate.y", "Local Y offset", 0);
        field(angle, "compensate.angle", "Local rotation (degrees)", 0);
        field(sx, "compensate.sx", "Local X scale factor", 1);
        field(sy, "compensate.sy", "Local Y scale factor", 1);
        QLabel scope(rig_edit_scope(record->id) + QStringLiteral("\nPreserves direct child bone rest transforms and their descendants. Constraints continue to evaluate normally."));
        scope.setWordWrap(true);
        scope.setTextFormat(Qt::PlainText);
        form.addRow(&scope);
        QLabel problem;
        problem.setWordWrap(true);
        form.addRow(&problem);
        QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        form.addRow(&buttons);
        QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
            if (!master_setup() || viewport_.selected_objects().size() != 1 || viewport_.project_session() != session ||
                viewport_.selected_object() != record->id || viewport_.document().id() != context.document || viewport_.document().revision() != context.revision) {
                problem.setText("The edit context changed. Reopen the dialog.");
                return;
            }
            const auto delta = Transform2D::from_components({x.value(), y.value()},
                angle.value() * std::numbers::pi / 180, {sx.value(), sy.value()});
            if (delta == Transform2D{}) { dialog.accept(); return; }
            if (!delta.inverse()) {
                problem.setText("The compensated transform must be invertible.");
                return;
            }
            const auto next_world = *world * delta;
            std::vector<ProjectCommand> commands{UpdateTransform{record->id, record->local * delta}};
            for (const auto child : project.children(record->id)) {
                const auto row = project.object(child);
                const auto* bone = row ? std::get_if<BoneDefinition>(&row->rig) : nullptr;
                if (!bone) continue;
                const auto old_world = project.world_transform(child);
                const auto inverse = inherited_transform(next_world, bone->inheritance).inverse();
                if (!old_world || !inverse) {
                    problem.setText("A child inheritance frame cannot be inverted.");
                    return;
                }
                commands.emplace_back(UpdateTransform{child, *inverse * *old_world});
            }
            const auto result = project.execute(commands, context);
            if (!result) {
                problem.setText(QString::fromStdString(result.error().detail));
                return;
            }
            viewport_.redraw();
            dialog.accept();
        });
        dialog.exec();
    }
    /// Runs the commands as one undo step and selects the first new object. Returns the problem, or an empty text.
    QString place_objects(std::span<const ProjectCommand> commands) {
        const auto result = viewport_.document().execute(commands);
        if (!result) return QString::fromStdString(result.error().detail);
        viewport_.select_object(result->created_objects.front());
        viewport_.redraw();
        return {};
    }
    /// The draw order above every slot of the rig.
    int top_order(ObjectId rig) const {
        int result = 0;
        for (const auto& slot : rig_records<SlotDefinition>(rig))
            if (const auto order = std::get<SlotDefinition>(slot.rig).order; order < std::numeric_limits<int>::max())
                result = std::max(result, order + 1);
        return result;
    }
    void create_slot() {
        const auto record = selected();
        if (!master_setup() || !record || !std::holds_alternative<BoneDefinition>(record->rig)) return;
        SlotDefinition value;
        value.order = top_order(skeleton_owner(record->id));
        const auto name = record->name + " slot";
        const std::array<ProjectCommand, 1> command{CreateObject{name, record->id, {}, {}, value}};
        const auto problem = place_objects(command);
        say(problem.isEmpty() ? QStringLiteral("%1 added").arg(QString::fromStdString(name)) : problem);
    }
    /// The text, or the text with the first free number.
    static std::string numbered_name(const std::string& text, const std::function<bool(const std::string&)>& used) {
        auto result = text;
        for (int number = 2; used(result); ++number) result = text + " " + std::to_string(number);
        return result;
    }
    /// Adds an attachment to the slot as one undo step and shows it there when the slot is empty. Returns the
    /// problem, or an empty text. An attachment that replaces a loose image is always shown, so that it does not vanish.
    QString add_to_slot(const ObjectRecord& slot, const std::string& base, const Transform2D& local, AssetId image,
                        RigDefinition definition, QString note = {}, const std::string& new_image = {},
                        ObjectId replaced = {}) {
        const auto owner = skeleton_owner(slot.id);
        const auto& project = viewport_.document();
        const bool point = std::holds_alternative<PointAttachmentDefinition>(definition);
        const auto skins = rig_records<SkinDefinition>(owner);
        auto slot_value = std::get<SlotDefinition>(slot.rig);
        const auto key_used = [&](const std::string& key) {
            return std::ranges::any_of(skins, [&](const auto& skin) {
                return std::ranges::any_of(std::get<SkinDefinition>(skin.rig).entries, [&](const SkinEntry& entry) {
                    return entry.slot == slot.id && entry.key == key;
                });
            });
        };
        const auto name = numbered_name(base, [&](const std::string& text) {
            return key_used(text) || std::ranges::any_of(project.children(slot.id), [&](ObjectId id) {
                return project.object(id)->name == text;
            });
        });
        std::vector<ProjectCommand> commands;
        CreateObject attachment{name, slot.id, local, image, std::move(definition)};
        if (!new_image.empty()) {
            commands.emplace_back(RegisterAsset{new_image, {}});
            attachment.asset_command = 0;
        }
        commands.emplace_back(std::move(attachment));
        const auto created = rig_transaction_ref(commands.size() - 1);
        // A point always has a position. The others need a key in a skin before the slot can show them.
        if (!point) {
            const bool occupied = !slot_value.key.empty() && key_used(slot_value.key);
            const SkinEntry entry{slot.id, occupied || slot_value.key.empty() ? name : slot_value.key, created};
            const auto fallback = std::ranges::find_if(skins, [](const auto& skin) {
                return std::get<SkinDefinition>(skin.rig).fallback;
            });
            if (fallback == skins.end()) {
                commands.emplace_back(CreateObject{"Default", owner, {}, {}, SkinDefinition{true, {entry}}});
            } else {
                auto skin = std::get<SkinDefinition>(fallback->rig);
                skin.entries.push_back(entry);
                commands.emplace_back(UpdateRig{fallback->id, std::move(skin)});
            }
            if (occupied && replaced) {
                note = QStringLiteral("The slot showed %1 before.").arg(QString::fromStdString(slot_value.key));
                slot_value.key.clear();
            }
            if (slot_value.key.empty()) {
                slot_value.key = name;
                commands.emplace_back(UpdateRig{slot.id, slot_value});
            } else if (occupied) {
                if (!note.isEmpty()) note += ' ';
                note += QStringLiteral("The slot still shows %1. Choose %2 as its Slot Image to show it.")
                    .arg(QString::fromStdString(slot_value.key), QString::fromStdString(name));
            }
        }
        if (replaced) commands.emplace_back(DeleteObject{replaced});
        if (const auto problem = place_objects(commands); !problem.isEmpty()) return problem;
        const auto added = (replaced ? QStringLiteral("%1 attached") : QStringLiteral("%1 added")).arg(QString::fromStdString(name));
        say(note.isEmpty() ? added : added + QStringLiteral(". ") + note);
        return {};
    }

    enum class SlotShape { clipping, box, path, point };
    /// Adds a shape, path or point to the selected slot and shows it there when the slot is empty.
    void create_slot_shape(SlotShape shape) {
        const auto slot = selected();
        if (!master_setup() || viewport_.selected_objects().size() != 1 || !slot ||
            !std::holds_alternative<SlotDefinition>(slot->rig)) return;
        const auto owner = skeleton_owner(slot->id);
        QString note;
        // The slot shares the space of its bone, so the shape can follow the limb.
        const auto length = bone_length(slot->parent);
        const double start = length > 0 ? 0 : -20, end = length > 0 ? length : 20;
        const double half = length > 0 ? length / 4 : 20;
        const std::vector<Vector2> outline{{start, -half}, {end, -half}, {end, half}, {start, half}};
        std::string base;
        RigDefinition definition;
        if (shape == SlotShape::clipping) {
            base = "Mask";
            // The slot that is drawn next, or the topmost other slot.
            // Slots with the same order are drawn by ID.
            const auto place = [](const ObjectRecord& record) {
                return std::pair{std::get<SlotDefinition>(record.rig).order, record.id};
            };
            std::optional<std::pair<int, ObjectId>> above, below;
            for (const auto& candidate : rig_records<SlotDefinition>(owner)) {
                if (candidate.id == slot->id) continue;
                if (place(candidate) > place(*slot)) above = above ? std::min(*above, place(candidate)) : place(candidate);
                else below = below ? std::max(*below, place(candidate)) : place(candidate);
            }
            if (!above && !below) return say(QStringLiteral("A clipping shape needs another slot to clip. Add a slot first."));
            if (!above) note = QStringLiteral("No slot lies above this one. Move it down in the draw order to clip.");
            const auto last = above ? above->second : below->second;
            definition = ClippingAttachmentDefinition{outline, last};
        } else if (shape == SlotShape::box) {
            base = "Box";
            definition = BoundingBoxAttachmentDefinition{outline};
        } else if (shape == SlotShape::path) {
            base = "Path";
            // An arc beside the bone stays visible and leaves the handles free to grab.
            const auto reach = (end - start) / 4;
            PathAttachmentDefinition path;
            path.knots = {{{1, 1}, {{start, 0}}, {{start - reach, -reach}}, {{start + reach, reach}}},
                          {{1, 2}, {{end, 0}}, {{end - reach, reach}}, {{end + reach, -reach}}}};
            definition = std::move(path);
        } else {
            base = "Point";
            definition = PointAttachmentDefinition{};
        }
        if (const auto problem = add_to_slot(*slot, base, {}, {}, std::move(definition), note); !problem.isEmpty())
            say(problem);
    }
    /// Asks for a project image in the hierarchy. A single image is used at once.
    void ask_image(const QString& request, std::function<QString(AssetId)> use) {
        refresh();
        if (images_.empty())
            return say(QStringLiteral("This project has no image. Drag a PNG file into the viewport."));
        const auto pick = [this, use = std::move(use)](AssetId image) {
            return viewport_.can_load_artwork(image) ? use(image)
                : QStringLiteral("This image cannot be read. Relink it in Browse Project Assets.");
        };
        if (images_.size() == 1) {
            if (const auto problem = pick(images_.front().first); !problem.isEmpty()) say(problem);
            return;
        }
        pick_bar_->open_image(request + QStringLiteral(" Double-click it in the Images folder."), pick);
        search_->clear();
        kind_filter_->setCurrentIndex(0);
        update_short_list();
        if (auto* dock = window_.findChild<QDockWidget*>("hierarchy")) {
            dock->show();
            dock->raise();
        }
        auto* folder = images_folder();
        folder->setExpanded(true);
        tree_->setCurrentItem(folder->child(0), 0, QItemSelectionModel::NoUpdate);
        tree_->scrollToItem(folder, QAbstractItemView::PositionAtTop);
        tree_->setFocus(Qt::OtherFocusReason);
    }
    QString image_path(AssetId image) const {
        const auto asset = viewport_.document().asset(image);
        return asset ? QFileInfo(QDir(QFileInfo(viewport_.project_path()).absolutePath())
            .filePath(QString::fromStdString(asset->path))).canonicalFilePath() : QString{};
    }
    std::string image_name(AssetId image) const {
        return QFileInfo(QString::fromStdString(viewport_.document().asset(image)->path)).completeBaseName().toStdString();
    }
    /// A double click on an image in the hierarchy: answers a question, or adds it to the selected bone or slot.
    void use_image(AssetId image) {
        if (pick_bar_->asks_image()) return pick_bar_->take_image(image);
        const auto record = selected();
        if (!record || (!std::holds_alternative<BoneDefinition>(record->rig) && !std::holds_alternative<SlotDefinition>(record->rig)))
            return say(QStringLiteral("Select a bone or slot for this image, or drag it into the viewport."));
        if (!viewport_.can_load_artwork(image))
            return say(QStringLiteral("This image cannot be read. Relink it in Browse Project Assets."));
        drop_on_row(record->id, {image_path(image)});
    }
    struct DroppedImage {
        QString file;
        QByteArray bytes;
        Vector2 size;
    };
    /// Reads the files. Returns nothing and says why when one of them cannot be added.
    std::vector<DroppedImage> read_images(const QStringList& files) {
        std::vector<DroppedImage> images;
        if (!master_setup()) {
            say(QStringLiteral("Images are added to the setup. Open Rig and end Test pose or the character preview."));
            return {};
        }
        // Images are kept beside the project, so a new project needs its place first.
        if (viewport_.project_path().isEmpty() && save_first) static_cast<void>(save_first());
        if (viewport_.project_path().isEmpty()) {
            say(QStringLiteral("No images were added. They are kept beside the project, so save it first."));
            return {};
        }
        for (const auto& file : files) {
            QFile input(file);
            constexpr qint64 limit = 64 * 1024 * 1024;
            const auto bytes = input.open(QIODevice::ReadOnly) && input.size() <= limit ? input.readAll() : QByteArray{};
            const auto image = render::decode_png({reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                                   static_cast<std::size_t>(bytes.size())});
            if (!image) {
                say(QStringLiteral("%1 is not a readable PNG.").arg(QFileInfo(file).fileName()));
                return {};
            }
            images.push_back({file, bytes, {static_cast<double>(image->width), static_cast<double>(image->height)}});
        }
        return images;
    }
    /// Adds images to a bone, each in its own slot, or one image to a slot.
    void drop_on_row(ObjectId target, const QStringList& files) {
        const auto record = viewport_.document().object(target);
        if (!record) return;
        const auto images = read_images(files);
        if (images.empty()) return;
        QString problem;
        if (const auto* slot = std::get_if<SlotDefinition>(&record->rig); slot && images.size() == 1) {
            std::vector<QString> copies;
            const auto source = image_source(images.front(), copies);
            problem = source ? add_region(*record, *source, images.front().size)
                             : QStringLiteral("The image cannot be copied to the project folder.");
            if (!problem.isEmpty()) for (const auto& copy : copies) QFile::remove(copy);
        } else if (std::holds_alternative<BoneDefinition>(record->rig)) {
            viewport_.prepare_authoring_frame();
            const auto world = viewport_.bone_world(target);
            problem = world ? place_images(images, (*world * Transform2D{{}, {bone_length(target) / 2, 0}}).translation, target)
                            : QStringLiteral("Show this bone before you add an image.");
        }
        if (!problem.isEmpty()) say(problem);
    }
    /// An image of the project, or the path of a file that still has to be registered.
    struct ImageSource {
        AssetId image;
        std::string path;
        std::string name;
    };
    /// Finds the file among the project images, or copies it into the project folder first when it lies elsewhere.
    std::optional<ImageSource> image_source(const DroppedImage& image, std::vector<QString>& copies) const {
        const auto known = [this](const QString& file) {
            for (const auto& [id, path] : project_images())
                if (!file.isEmpty() && image_path(id) == file) return id;
            return AssetId{};
        };
        const auto name = QFileInfo(image.file).completeBaseName().toStdString();
        if (const auto id = known(QFileInfo(image.file).canonicalFilePath())) return ImageSource{id, {}, name};
        const auto path = project_image(image, copies);
        if (path.isEmpty()) return std::nullopt;
        const QDir root(QFileInfo(viewport_.project_path()).absolutePath());
        return ImageSource{known(QFileInfo(root.filePath(path)).canonicalFilePath()), path.toStdString(), name};
    }
    /// Adds the image to the slot, upright on the middle of its bone, as it was drawn.
    QString add_region(const ObjectRecord& slot, const ImageSource& source, Vector2 size) {
        RegionDefinition region;
        region.dimensions = size;
        Transform2D local{{}, {bone_length(slot.parent) / 2, 0}};
        viewport_.prepare_authoring_frame();
        if (const auto world = viewport_.bone_world(slot.parent))
            if (const auto inverse = world->inverse()) local.linear = inverse->linear;
        return add_to_slot(slot, source.name, local, source.image, region, {}, source.image ? std::string{} : source.path);
    }
    /// The commands that add images. A file is registered once, and copied files are removed when nothing uses them.
    struct ImageEdit {
        std::vector<ProjectCommand> commands;
        std::map<std::string, std::size_t> registered;
        std::vector<QString> copies;
    };
    /// Describes a new object for each image, and registers the images that the project does not know. Returns nothing
    /// and sets the problem when a file cannot be copied.
    std::vector<CreateObject> image_objects(const std::vector<DroppedImage>& images, ImageEdit& edit, QString& problem) const {
        std::vector<CreateObject> objects;
        for (const auto& image : images) {
            const auto source = image_source(image, edit.copies);
            if (!source) {
                problem = QStringLiteral("%1 cannot be copied to the project folder.").arg(QFileInfo(image.file).fileName());
                for (const auto& copy : edit.copies) QFile::remove(copy);
                return {};
            }
            CreateObject object{source->name, {}, {}, source->image, {}};
            if (!source->image) {
                const auto [entry, added] = edit.registered.emplace(source->path, edit.commands.size());
                if (added) edit.commands.emplace_back(RegisterAsset{source->path, {}});
                object.asset_command = entry->second;
            }
            objects.push_back(std::move(object));
        }
        return objects;
    }
    /// Several images lie side by side around the place of the drop, so that each one can be seen and grabbed.
    static std::vector<Vector2> spread(const std::vector<DroppedImage>& images) {
        std::vector<Vector2> sizes;
        for (const auto& image : images) sizes.push_back(image.size);
        return arrange_in_rows(sizes, 10);
    }
    /// Places PNG files where they were dropped into the viewport. They stay loose until they are attached to a bone.
    void drop_images(const QStringList& files, Vector2 place) {
        const auto images = read_images(files);
        if (images.empty()) return;
        ImageEdit edit;
        QString problem;
        auto objects = image_objects(images, edit, problem);
        if (objects.empty()) return say(problem);
        const auto offsets = spread(images);
        for (std::size_t i = 0; i < objects.size(); ++i) {
            objects[i].local.translation = place + offsets[i];
            objects[i].rig = ReferenceImageDefinition{true, true};
            edit.commands.emplace_back(std::move(objects[i]));
        }
        const auto result = viewport_.document().execute(edit.commands);
        if (!result) {
            for (const auto& copy : edit.copies) QFile::remove(copy);
            return say(QString::fromStdString(result.error().detail));
        }
        viewport_.select_objects(result->created_objects);
        viewport_.redraw();
        say(images.size() == 1
                ? QStringLiteral("%1 added. Drag it onto a bone or slot in the hierarchy to attach it.").arg(QFileInfo(files.front()).completeBaseName())
                : QStringLiteral("%1 images added. Drag them onto a bone in the hierarchy to attach them.").arg(images.size()));
    }
    /// Creates one slot on the bone for each image. Returns the problem, or an empty text.
    QString place_images(const std::vector<DroppedImage>& images, Vector2 place, ObjectId bone) {
        ImageEdit edit;
        QString problem;
        auto objects = image_objects(images, edit, problem);
        if (objects.empty()) return problem;
        const auto offsets = spread(images);
        for (std::size_t i = 0; i < objects.size(); ++i) {
            objects[i].local.translation = place + offsets[i];
            objects[i].rig = image_region(images[i].size);
        }
        problem = add_slots(std::move(edit.commands), std::move(objects), bone);
        if (!problem.isEmpty()) for (const auto& copy : edit.copies) QFile::remove(copy);
        else say(images.size() == 1 ? QStringLiteral("%1 added").arg(QFileInfo(images.front().file).completeBaseName())
                                    : QStringLiteral("%1 images added").arg(images.size()));
        return problem;
    }
    static RegionDefinition image_region(Vector2 size, bool visible = true) {
        RegionDefinition region;
        region.dimensions = size;
        region.visible = visible;
        return region;
    }
    /// Creates each region in its own new slot on the bone, on top of the draw order, as one undo step. The regions keep
    /// their place in the world. Returns the problem, or an empty text.
    QString add_slots(std::vector<ProjectCommand> commands, std::vector<CreateObject> regions, ObjectId bone,
                      std::span<const ObjectId> replaced = {}) {
        viewport_.prepare_authoring_frame();
        const auto world = viewport_.bone_world(bone);
        const auto inverse = world ? world->inverse() : std::nullopt;
        if (!inverse) return QStringLiteral("This bone is hidden or its scale is zero. Choose another one.");
        const auto rig = skeleton_owner(bone);
        int order = top_order(rig);
        std::optional<ObjectRecord> fallback;
        for (const auto& skin : rig_records<SkinDefinition>(rig))
            if (std::get<SkinDefinition>(skin.rig).fallback) fallback = skin;
        auto skin = fallback ? std::get<SkinDefinition>(fallback->rig) : SkinDefinition{true, {}};
        const auto count = regions.size();
        for (auto& region : regions) {
            const auto name = region.name;
            commands.emplace_back(CreateObject{name, bone, {}, {}, SlotDefinition{order, name}});
            if (order < std::numeric_limits<int>::max()) ++order;
            const auto slot = rig_transaction_ref(commands.size() - 1);
            region.parent = slot;
            region.local = *inverse * region.local;
            commands.emplace_back(std::move(region));
            skin.entries.push_back({slot, name, rig_transaction_ref(commands.size() - 1)});
        }
        if (fallback) commands.emplace_back(UpdateRig{fallback->id, std::move(skin)});
        else commands.emplace_back(CreateObject{"Default", rig, {}, {}, std::move(skin)});
        for (const auto id : replaced) commands.emplace_back(DeleteObject{id});
        const auto result = viewport_.document().execute(commands);
        if (!result) return QString::fromStdString(result.error().detail);
        // The result lists each slot before its region.
        std::vector<ObjectId> added;
        for (std::size_t i = 0; i < count; ++i) added.push_back(result->created_objects[2 * i + 1]);
        viewport_.select_objects(added);
        viewport_.redraw();
        return {};
    }
    /// The selected images without a bone, in draw order. Empty when something else is selected too.
    std::vector<ObjectId> selected_references() const {
        const auto selection = viewport_.selected_objects();
        if (!std::ranges::all_of(selection, [this](ObjectId id) { return is_reference(id); })) return {};
        auto images = viewport_.document().ordered_children({});
        std::erase_if(images, [&](ObjectId id) { return !std::ranges::contains(selection, id); });
        return images;
    }
    /// Turns images without a bone into regions of a slot, or into regions with a new slot each on a bone. They stay in
    /// place. Returns the problem, or an empty text.
    QString attach_images(const std::vector<ObjectId>& images, ObjectId target) {
        const auto& project = viewport_.document();
        const auto owner = project.object(target);
        if (!owner || images.empty()) return QStringLiteral("This bone or slot no longer exists.");
        std::vector<CreateObject> regions;
        for (const auto id : images) {
            const auto image = project.object(id);
            if (!image || !viewport_.can_load_artwork(image->asset))
                return QStringLiteral("This image cannot be read. Relink it in Browse Project Assets.");
            const auto size = viewport_.artwork_size(image->asset);
            regions.push_back({image->name, {}, image->local, image->asset,
                               image_region({static_cast<double>(size.width()), static_cast<double>(size.height())},
                                            std::get<ReferenceImageDefinition>(image->rig).visible)});
        }
        const auto name = QString::fromStdString(regions.front().name);
        if (std::holds_alternative<BoneDefinition>(owner->rig)) {
            const auto count = regions.size();
            const auto problem = add_slots({}, std::move(regions), target, images);
            if (problem.isEmpty())
                say((count == 1 ? QStringLiteral("%1 attached to %2").arg(name) : QStringLiteral("%1 images attached to %2").arg(count))
                        .arg(QString::fromStdString(owner->name)));
            return problem;
        }
        viewport_.prepare_authoring_frame();
        const auto world = viewport_.bone_world(owner->parent);
        const auto inverse = world ? world->inverse() : std::nullopt;
        if (!inverse) return QStringLiteral("The bone of this slot is hidden or its scale is zero.");
        const auto& region = regions.front();
        return add_to_slot(*owner, region.name, *inverse * region.local, region.asset, region.rig, {}, {}, images.front());
    }
    /// Asks for the bone that should carry the selected images. A single bone is used at once.
    void ask_bone_for_images() {
        const auto images = selected_references();
        if (!master_setup() || images.empty()) return;
        std::vector<std::pair<ObjectId, QString>> bones;
        for (const auto& root : viewport_.document().ordered_children({})) {
            if (skeleton_owner(root) != root) continue;
            for (const auto& bone : rig_records<BoneDefinition>(root)) bones.emplace_back(bone.id, rig_item_name(bone));
        }
        if (bones.empty()) return say(QStringLiteral("This project has no bone. Draw one first."));
        const auto use = [this, images](ObjectId bone) { return attach_images(images, bone); };
        if (bones.size() == 1) {
            if (const auto problem = use(bones.front().first); !problem.isEmpty()) say(problem);
            return;
        }
        pick_bar_->open(images.size() == 1 ? QStringLiteral("Click the bone that should carry %1.").arg(object_name(images.front()))
                                           : QStringLiteral("Click the bone that should carry the %1 images.").arg(images.size()),
                        std::move(bones), use);
    }
    /// The path of the image inside the project folder. A file from elsewhere is copied there, and an equal copy is
    /// used again. Returns an empty text when the copy fails.
    QString project_image(const DroppedImage& image, std::vector<QString>& copies) const {
        const QDir root(QFileInfo(QFileInfo(viewport_.project_path()).absolutePath()).canonicalFilePath());
        const auto source = QFileInfo(image.file).canonicalFilePath();
        if (source.startsWith(root.path() + '/')) return root.relativeFilePath(source);
        const auto folder = QStringLiteral("Images");
        if (!root.mkpath(folder) || !QFileInfo(root.filePath(folder)).canonicalFilePath().startsWith(root.path() + '/')) return {};
        const auto base = QFileInfo(image.file).completeBaseName();
        for (int number = 1;; ++number) {
            const auto path = folder + '/' + (number == 1 ? base : QStringLiteral("%1 %2").arg(base).arg(number)) + ".png";
            const auto target = root.filePath(path);
            if (QFileInfo::exists(target) || QFileInfo(target).isSymLink()) {
                QFile other(target);
                if (!QFileInfo(target).isSymLink() && other.size() == image.bytes.size() &&
                    other.open(QIODevice::ReadOnly) && other.readAll() == image.bytes) return path;
                continue;
            }
            QSaveFile output(target);
            if (!output.open(QIODevice::WriteOnly) || output.write(image.bytes) != image.bytes.size() || !output.commit())
                return {};
            copies.push_back(target);
            return path;
        }
    }
    void create_reference_image() {
        if (!master_setup()) return;
        ask_image(QStringLiteral("Choose the reference image."), [this](AssetId image) {
            const auto name = image_name(image);
            const std::array<ProjectCommand, 1> command{CreateObject{name, {}, {}, image, ReferenceImageDefinition{}}};
            const auto problem = place_objects(command);
            if (problem.isEmpty()) say(QStringLiteral("%1 added").arg(QString::fromStdString(name)));
            return problem;
        });
    }
    void create_region() {
        const auto slot = selected();
        if (!master_setup() || !slot || !std::holds_alternative<SlotDefinition>(slot->rig)) return;
        ask_image(QStringLiteral("Choose the image for %1.").arg(QString::fromStdString(slot->name)),
                  [this, slot = *slot](AssetId image) {
            const auto size = viewport_.artwork_size(image);
            return add_region(slot, {image, {}, image_name(image)},
                              {static_cast<double>(size.width()), static_cast<double>(size.height())});
        });
    }
    void create_mesh_attachment() {
        const auto slot = selected();
        if (!master_setup() || !slot || !std::holds_alternative<SlotDefinition>(slot->rig)) return;
        std::vector<std::pair<ObjectId, QString>> meshes;
        for (const auto& mesh : rig_records<MeshDefinition>(skeleton_owner(slot->id)))
            meshes.emplace_back(mesh.id, rig_item_name(mesh));
        if (meshes.empty()) return say(QStringLiteral("This rig has no mesh. Create one from an image in the Mesh tab first."));
        const auto use = [this, slot = *slot](ObjectId mesh) {
            // A click on a mesh changed the selection, and Cancel returns to the slot.
            viewport_.select_object(slot.id);
            ask_image(QStringLiteral("Choose the image for %1.").arg(object_name(mesh)), [this, slot, mesh](AssetId image) {
                MeshAttachmentDefinition value;
                value.mesh = mesh;
                return add_to_slot(slot, image_name(image), {}, image, value);
            });
            return QString{};
        };
        if (meshes.size() == 1) return static_cast<void>(use(meshes.front().first));
        pick_bar_->open(QStringLiteral("Click the mesh to use in %1.").arg(QString::fromStdString(slot->name)),
                        std::move(meshes), use);
    }
    void create_skin() {
        const auto owner = skeleton_owner(viewport_.selected_object());
        if (!master_setup() || !owner) return;
        const auto skins = rig_records<SkinDefinition>(owner);
        SkinDefinition skin;
        skin.fallback = std::ranges::none_of(skins, [](const auto& other) {
            return std::get<SkinDefinition>(other.rig).fallback;
        });
        const auto name = numbered_name(skins.empty() ? "Default" : "Skin", [&](const std::string& text) {
            return std::ranges::contains(skins, text, &ObjectRecord::name);
        });
        const std::array<ProjectCommand, 1> command{CreateObject{name, owner, {}, {}, skin}};
        const auto problem = place_objects(command);
        say(problem.isEmpty() ? QStringLiteral("%1 added. Add its images in the Inspector.").arg(QString::fromStdString(name))
                              : problem);
    }
    std::vector<ProjectCommand> delete_rig_nodes(const std::vector<ObjectId>& roots) const {
        auto& project = viewport_.document();
        std::set<ObjectId> removed;
        std::set<ObjectId> rigs;
        auto pending = roots;
        while (!pending.empty()) {
            const auto id = pending.back();
            pending.pop_back();
            removed.insert(id);
            const auto record = project.object(id);
            if (record && (std::holds_alternative<SlotDefinition>(record->rig) ||
                           std::holds_alternative<RegionDefinition>(record->rig) ||
                           std::holds_alternative<MeshAttachmentDefinition>(record->rig) ||
                           std::holds_alternative<BoundingBoxAttachmentDefinition>(record->rig) ||
                           std::holds_alternative<ClippingAttachmentDefinition>(record->rig) ||
                           std::holds_alternative<PathAttachmentDefinition>(record->rig)))
                rigs.insert(skeleton_owner(id));
            const auto children = project.children(id);
            pending.insert(pending.end(), children.begin(), children.end());
        }
        std::vector<ProjectCommand> commands;
        for (const auto rig : rigs)
            if (rig && !removed.contains(rig))
                for (const auto& skin : rig_records<SkinDefinition>(rig)) {
                    if (removed.contains(skin.id)) continue;
                    auto updated = std::get<SkinDefinition>(skin.rig);
                    if (std::erase_if(updated.entries, [&](const auto& entry) {
                            return removed.contains(entry.slot) || removed.contains(entry.region);
                        }))
                        commands.emplace_back(UpdateRig{skin.id, std::move(updated)});
                }
        for (const auto id : roots) commands.emplace_back(DeleteObject{id});
        return commands;
    }
    void say(const QString& text) {
        // Frame statistics leave the notice in place until this time.
        window_.statusBar()->setProperty("dynamo.noticeUntil", QDateTime::currentMSecsSinceEpoch() + 5000);
        window_.statusBar()->showMessage(text, 5000);
    }
    QString object_name(ObjectId id) const {
        const auto record = viewport_.document().object(id);
        return record ? QString::fromStdString(record->name) : QString{};
    }
    double bone_length(ObjectId id) const {
        const auto record = viewport_.document().object(id);
        const auto* bone = record ? std::get_if<BoneDefinition>(&record->rig) : nullptr;
        return bone ? bone->length : 0;
    }
    /// The two bones of an IK chain for the selection, or empty IDs. IK needs a length for both.
    std::pair<ObjectId, ObjectId> ik_chain(ObjectId bone) const {
        const auto parent_bone = [this](ObjectId id) {
            const auto parent = viewport_.document().object(viewport_.document().object(id)->parent);
            return parent && std::holds_alternative<BoneDefinition>(parent->rig) ? parent->id : ObjectId{};
        };
        const auto selected_ids = viewport_.selected_objects();
        if (selected_ids.size() == 2)
            for (const auto& [first, second] : {std::pair{selected_ids[0], selected_ids[1]}, std::pair{selected_ids[1], selected_ids[0]}})
                if (viewport_.document().object(second) && parent_bone(second) == first && bone_length(second) > 0)
                    return {first, second};
        // Of several child bones, the one at the tip continues the limb.
        ObjectId child;
        double nearest = std::numeric_limits<double>::infinity();
        const auto tip = viewport_.inspector_bone_tip(bone);
        for (const auto id : child_bones(bone)) {
            const auto world = viewport_.bone_world(id);
            if (!tip || !world || bone_length(id) <= 0) continue;
            const auto gap = std::hypot(world->translation.x - tip->x, world->translation.y - tip->y);
            if (gap < nearest) {
                nearest = gap;
                child = id;
            }
        }
        if (child) return {bone, child};
        const auto parent = parent_bone(bone);
        return parent && bone_length(bone) > 0 ? std::pair{parent, bone} : std::pair<ObjectId, ObjectId>{};
    }
    /// Creates the constraint as one undo step and selects it. Returns the problem, or an empty text.
    QString place_constraint(const QString& name, ConstraintDefinition value) {
        const auto rig = skeleton_owner(value.bone);
        for (const auto& existing : rig_records<ConstraintDefinition>(rig)) {
            const auto order = std::get<ConstraintDefinition>(existing.rig).order;
            if (order < std::numeric_limits<int>::max()) value.order = std::max(value.order, order + 1);
        }
        const std::array<ProjectCommand, 1> command{CreateObject{name.toStdString(), rig, {}, {}, std::move(value)}};
        const auto problem = place_objects(command);
        if (problem.isEmpty()) say(QStringLiteral("%1 added").arg(name));
        return problem;
    }
    void add_constraint(ConstraintKind kind) {
        const auto record = selected();
        if (!master_setup() || !record || !std::holds_alternative<BoneDefinition>(record->rig)) return;
        viewport_.prepare_authoring_frame();
        const auto bone = record->id;
        const auto name = QString::fromStdString(record->name);
        const auto world = viewport_.bone_world(bone);
        if (!world) return say(QStringLiteral("Show the rig of this bone before you add a constraint."));
        ConstraintDefinition value;
        value.kind = kind;
        value.bone = bone;
        const auto place = [this](const QString& label, const ConstraintDefinition& definition) {
            if (const auto problem = place_constraint(label, definition); !problem.isEmpty()) say(problem);
        };
        if (kind == ConstraintKind::physics) return place(name + QStringLiteral(" Physics"), value);
        if (kind == ConstraintKind::aim) {
            const auto axis = world->linear * Vector2{1, 0};
            const auto size = std::hypot(axis.x, axis.y);
            if (size == 0) return say(QStringLiteral("This bone has no direction. Its scale is zero."));
            // In front of the tip, clear of the joint of a child bone.
            const auto length = bone_length(bone);
            value.position = world->translation + axis * (length > 0 ? 1.5 * length : 50 / size);
            return place(name + QStringLiteral(" Aim"), value);
        }
        if (kind == ConstraintKind::two_bone) {
            std::tie(value.bone, value.child) = ik_chain(bone);
            const auto root = value.bone ? viewport_.bone_world(value.bone) : std::nullopt;
            const auto joint = value.child ? viewport_.bone_world(value.child) : std::nullopt;
            const auto tip = viewport_.inspector_bone_tip(value.child);
            if (!root || !joint || !tip) return say(QStringLiteral("IK needs a bone and a child bone with a length."));
            value.position = *tip;
            const auto reach = *tip - root->translation, link = joint->translation - root->translation;
            // The solver turns in the space of the parent, which a negative scale mirrors.
            const auto mirrored = root->linear.determinant() *
                viewport_.document().object(value.bone)->local.linear.determinant() < 0;
            const auto side = (reach.x * link.y - reach.y * link.x) * (mirrored ? -1 : 1);
            value.bend = side < 0 ? -1 : 1;
            return place(object_name(value.child) + QStringLiteral(" IK"), value);
        }
        const auto rig = skeleton_owner(bone);
        std::vector<std::pair<ObjectId, QString>> choices;
        if (kind == ConstraintKind::path) {
            for (const auto& slot : rig_records<SlotDefinition>(rig))
                for (const auto id : viewport_.document().ordered_children(slot.id))
                    if (const auto path = viewport_.document().object(id);
                        path && std::holds_alternative<PathAttachmentDefinition>(path->rig))
                        choices.emplace_back(id, rig_item_name(*path));
            if (choices.empty()) return say(QStringLiteral("This rig has no path. Add a path to one of its slots first."));
            const auto ids = viewport_.selected_objects();
            for (const auto& candidate : rig_records<BoneDefinition>(rig))
                if (std::ranges::find(ids, candidate.id) != ids.end()) value.path_bones.push_back(candidate.id);
            if (value.path_bones.empty()) return;
            value.bone = value.path_bones.front();
            const auto label = object_name(value.bone) + QStringLiteral(" Path");
            const auto follow = [this, value, label](ObjectId path) {
                auto definition = value;
                definition.target = path;
                return place_constraint(label, definition);
            };
            if (choices.size() > 1)
                return pick_bar_->open(QStringLiteral("Click the path that %1 should follow.").arg(object_name(value.bone)),
                                       std::move(choices), follow);
            if (const auto problem = follow(choices.front().first); !problem.isEmpty()) say(problem);
            return;
        }
        // A bone cannot follow the bones that it moves itself.
        std::set<ObjectId> moved{bone};
        for (const auto& candidate : rig_records<BoneDefinition>(rig))
            if (moved.contains(candidate.parent)) moved.insert(candidate.id);
            else if (!moved.contains(candidate.id)) choices.emplace_back(candidate.id, rig_item_name(candidate));
        if (choices.empty()) return say(QStringLiteral("This rig has no other bone to follow."));
        pick_bar_->open(QStringLiteral("Click the bone that %1 should follow.").arg(name), std::move(choices),
                        [this, value, name](ObjectId target) -> QString {
            auto definition = value;
            definition.target = target;
            viewport_.prepare_authoring_frame();
            const auto here = viewport_.bone_world(definition.bone), there = viewport_.bone_world(target);
            const auto inverse = there ? there->inverse() : std::nullopt;
            if (!here || !inverse) return QStringLiteral("The scale of this bone is zero. Choose another one.");
            // The bone stays where it is and follows from there.
            definition.offset = *inverse * *here;
            return place_constraint(name + QStringLiteral(" Transform"), definition);
        });
    }
    QMainWindow& window_;
    Viewport& viewport_;
    input::ActionRegistry& actions_;
    /// Asks for the bone or path of a new constraint. The window owns it.
    PickBar* pick_bar_ = new PickBar(&window_, viewport_);
    static constexpr QSize picture_size{40, 28};
    std::vector<std::pair<AssetId, QString>> images_;
    Revision images_revision_{};
    bool images_expanded_ = false, pictures_pending_ = false;
    QTimer* image_loader_{};
    std::function<bool()> animating_;
    std::function<bool(ObjectId, AnimationChannel)> keyed_here_;
    Project::Subscription subscription_;
    QAction* pose_action_{};
    bool needs_rebuild_ = true, inspector_animate_ = false, refreshing_ = false;
    std::array<PropertySpinBox*, 9> numeric_{};
    std::array<QLabel*, 9> scrub_labels_{};
    QPushButton *key_edited_{};
    QLabel* constraint_details_{};
    std::vector<ObjectId> inspected_objects_;
    std::optional<Viewport::StackSelection> inspected_stage_;
    AnimationTick inspected_tick_{};
    bool inspector_pose_ = false;
    bool inspector_local_selection_ = false;
    ObjectId inspector_character_;
    std::shared_ptr<const CompiledAnimation> inspector_clip_;
    std::optional<std::pair<ObjectId, AnimationChannel>> inspector_channel_;
    std::array<double, 9> displayed_numbers_{};
    ObjectId inspected_;
    Revision inspected_revision_ = 0;
    struct TreeMove {
        std::vector<ObjectId> objects;
        EditContext context;
        std::vector<ObjectId> selection;
        std::uint64_t session;
        ObjectId character;
    };
    std::optional<TreeMove> tree_move_;
    QToolButton* filter_button_{};
    KindFilter* kind_filter_{};
    QWidget* selection_notice_{};
    QWidget* away_notice_{};
    QLabel* away_text_{};
    /// Rows that were open before they were put away.
    std::set<ObjectId> away_open_;
    QLabel* selection_visibility_{};
    QPushButton* reveal_selection_{};
    std::optional<std::set<RowKey>> filter_expansion_;
    int filter_scroll_{};
    std::vector<ObjectId> search_matches_;
    QLineEdit* search_ = nullptr;
    QLineEdit* name_ = nullptr;
    QTreeWidget* tree_ = nullptr;
    QPointer<QTreeWidget> listening_tree_;
    QMetaObject::Connection scroll_follow_;
    QListWidget* controls_list_ = nullptr;
    std::map<ObjectId, QListWidgetItem*> control_items_;
    std::vector<ObjectId> controls_selection_;
    inspector::PropertyRows *bone_rows_{}, *slot_rows_{}, *constraint_rows_{}, *image_rows_{}, *deform_rows_{}, *skin_rows_{}, *shape_rows_{};
    inspector::CharacterSections* character_sections_{};
    inspector::OrderedList *path_chain_{}, *sequence_frames_{};
    inspector::OrderedList* slot_order_{};
    inspector::SlotSection* slot_section_{};
    /// The rig or character, and its skin, whose images the slot section shows.
    ObjectId slot_rig_{}, slot_skin_{};
    std::set<ObjectId> ordered_selection_;
    inspector::OrderedList *skin_images_{}, *skin_bones_{}, *skin_constraints_{};
    /// Key and image of the current skin entry.
    QWidget* skin_entry_{};
    QLineEdit* skin_key_{};
    QComboBox* skin_image_{};
    std::vector<ObjectId> skin_image_choices_;
    inspector::OrderedList *warp_targets_{}, *deform_stages_{};
    inspector::ResponseEditor* response_{};
    QWidget* vertices_{};
    QToolButton* vertex_toggle_{};
    inspector::PropertySpinBox* vertex_index_{};
    inspector::PointEditor *vertex_position_{}, *vertex_uv_{};
    QPushButton* vertex_ffd_{};
    QLabel* vertex_stages_{};
    ObjectId vertex_mesh_{};
    MeshVertexId shown_vertex_{};
    std::optional<std::tuple<std::uint64_t, std::uint64_t, ObjectId, std::size_t>> vertex_stages_shown_;
    ObjectId shown_drive_{};
    QFormLayout* stage_form_{};
    QCheckBox* stage_enabled_{};
    PropertySpinBox* stage_strength_{};
    double stage_strength_shown_{};
    /// The two basis vectors and the translation of an affine stage.
    std::array<inspector::PointEditor*, 3> stage_affine_{};
    QPushButton* stage_edit_{};
    QPushButton* stage_bind_{};
    ObjectId shown_mesh_{};
    QWidget* warp_cells_{};
    QToolButton* warp_cell_toggle_{};
    /// Column and row of the cell for a new warp point.
    std::array<inspector::PropertySpinBox*, 2> warp_cell_{};
    QPushButton* warp_cell_open_{};
    ObjectId shown_warp_{};
    inspector::OrderedList *polygon_points_{}, *path_knots_{}, *path_weights_{};
    inspector::PointEditor* polygon_point_{};
    /// The knot, its incoming handle and its outgoing handle.
    std::array<inspector::PointEditor*, 3> path_controls_{};
    QComboBox* path_part_{};
    PropertySpinBox* path_weight_{};
    double path_weight_shown_{};
    QLabel *shape_problem_{}, *world_values_{};
    ObjectId shown_shape_{};
    bool property_rows_shown_ = false;
    struct BoneConstraint {
        ObjectId id;
        QString label, detail;
        /// The constraint aims at the bone instead of moving it.
        bool targets = false;
        bool operator==(const BoneConstraint&) const = default;
    };
    std::vector<BoneConstraint> bone_constraint_entries_;
    std::vector<QPushButton*> bone_constraint_links_;
    QWidget* bone_constraints_{};
    QToolButton* bone_constraints_toggle_{};
    QVBoxLayout* bone_constraint_rows_{};
    QLabel *bone_constraints_empty_{}, *bone_targets_label_{};
    QPushButton* add_constraint_{};
    /// Project choices for the shown slot fields, read once per revision and selection.
    mutable std::map<QString, std::vector<std::pair<QString, inspector::Value>>> row_options_;
    QString property_problem_;
    QLabel* property_value_label_{};
    QComboBox* property_selector_{};
    QStackedWidget* property_input_{};
    struct PropertyScrub { std::optional<AnimationChannel> channel; double start, value; };
    std::optional<PropertyScrub> property_scrub_;
    double initial_property_number_{};
    PropertySpinBox* property_number_{};
    QLineEdit* property_text_{};
    QComboBox* property_choice_{};
    QPushButton *property_color_{}, *property_reset_{};
    inspector::Value current_value_{0.0};
    std::vector<AssetId> property_assets_;
    Revision property_revision_{};
    std::uint64_t property_session_{};
    AnimationPanel* property_animation_{};
    std::function<void(const QString&)> authoring_context_changed_;
    std::function<void(const TransformState&)> transform_state_changed_;
    std::vector<WorldPosition> published_positions_;
    std::optional<Vector2> published_target_;
    QLabel *inspector_ = nullptr, *inspector_context_ = nullptr, *inspector_edit_scope_ = nullptr;
    QGroupBox *transform_group_{}, *property_group_{};
    QFormLayout *transform_fields_{}, *property_fields_{};
    DocumentId document_;
    std::uint64_t tree_session_{};
    Revision revision_ = 0;
    std::map<ObjectId, QTreeWidgetItem*> items_;
    std::function<void(bool)> empty_changed_;
    QPointer<RowName> row_name_;
    ObjectId named_row_;
    std::map<RowKey, QTreeWidgetItem*> folders_;
    TreeKeyState tree_keys_;
    std::shared_ptr<const CompiledAnimation> tree_clip_;
    AnimationTick tree_key_tick_{};
    bool hierarchy_selection_dirty_{};
    /// The rig that the list is limited to in Animate, and where the complete list was scrolled to.
    ObjectId short_list_rig_{};
    /// The row under the pointer and the wait before the character shows it.
    ObjectId pointed_row_{};
    QTimer* point_delay_{};
    int full_list_scroll_{};
    std::vector<ObjectId> full_list_selection_;
    bool restore_full_scroll_{};
    /// The single-image slot that a selection opened, not the user.
    ObjectId opened_slot_;
    QObject connection_context_;
};
} // namespace foundation
