#include "dock_tab_header.hpp"
#include "mesh_editor.hpp"

#include "animation_panel.hpp"
#include "menu_organizer.hpp"
#include "image_trace_bar.hpp"
#include "uv_panel.hpp"
#include "weight_fix_bar.hpp"
#include "renderer/png.hpp"
#include <foundation/deformation.hpp>
#include <foundation/skeleton.hpp>
#include <foundation/project_format.hpp>
#include <QCheckBox>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDockWidget>
#include <QDialogButtonBox>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QEventLoop>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QHBoxLayout>
#include <QMainWindow>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <QTimer>
#include <QTemporaryDir>
#include <QToolButton>
#include <QSlider>
#include <algorithm>

namespace foundation {
namespace {

class PropertyDialog {
  public:
    PropertyDialog(QMainWindow& owner, QString title) : dialog_(&owner), form_(&dialog_) {
        dialog_.setWindowTitle(std::move(title));
    }
    QDoubleSpinBox* number(QString label, double value, double minimum = -1000000, double maximum = 1000000) {
        auto* field = new QDoubleSpinBox(&dialog_);
        field->setDecimals(5);
        field->setRange(minimum, maximum);
        field->setValue(value);
        form_.addRow(std::move(label), field);
        return field;
    }
    QSpinBox* integer(QString label, int value, int minimum, int maximum) {
        auto* field = new QSpinBox(&dialog_);
        field->setRange(minimum, maximum);
        field->setValue(value);
        form_.addRow(std::move(label), field);
        return field;
    }
    QCheckBox* check(QString label, bool value) {
        auto* field = new QCheckBox(&dialog_);
        field->setChecked(value);
        form_.addRow(std::move(label), field);
        return field;
    }
    QComboBox* options(QString label, QStringList values, int index) {
        auto* field = new QComboBox(&dialog_);
        field->addItems(values);
        field->setCurrentIndex(index);
        form_.addRow(std::move(label), field);
        return field;
    }
    QLineEdit* text(QString label, QString value) {
        auto* field = new QLineEdit(std::move(value), &dialog_);
        form_.addRow(std::move(label), field);
        return field;
    }
    void add(QWidget* widget) { form_.addRow(widget); }
    void show_row(QWidget* widget, bool visible) { form_.setRowVisible(widget, visible); }
    [[nodiscard]] bool accept() {
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog_);
        QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog_, &QDialog::accept);
        QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog_, &QDialog::reject);
        form_.addRow(buttons);
        return dialog_.exec() == QDialog::Accepted;
    }

  private:
    QDialog dialog_;
    QFormLayout form_;
};

bool apply_property(QMainWindow& window, Viewport& viewport, ProjectCommand command, EditContext context) {
    const auto result = viewport.document().execute(command, context);
    if (!result)
        QMessageBox::warning(&window, QStringLiteral("Deformation"), QString::fromStdString(result.error().detail));
    else {
        if (!result->created_objects.empty())
            viewport.select_object(result->created_objects.front());
        viewport.redraw();
    }
    return result.has_value();
}

std::optional<ObjectId> control_owner(Viewport& viewport, bool edit) {
    if (viewport.authoring_pose() || viewport.selected_objects().size() != 1) return {};
    const auto& project = viewport.document();
    const auto selected = project.object(viewport.selected_object());
    if (!selected) return {};
    const bool control = std::holds_alternative<ControlDefinition>(selected->rig);
    if (!control && (edit || !std::holds_alternative<SkeletonDefinition>(selected->rig))) return {};
    const auto owner = control ? selected->parent : selected->id;
    const auto actor = project.object(viewport.previewed_character());
    const auto* link = actor ? std::get_if<CharacterDefinition>(&actor->rig) : nullptr;
    if (link && (link->external || link->skeleton != owner)) return {};
    return owner;
}

void author_control(QMainWindow& window, Viewport& viewport, const input::ActionRegistry& registry, bool edit) {
    const auto owner = control_owner(viewport, edit);
    if (!owner) return;
    const auto selected = viewport.document().object(viewport.selected_object());
    auto definition = edit ? std::get<ControlDefinition>(selected->rig) : ControlDefinition{};
    const auto original_kind = definition.kind;
    const auto session = viewport.project_session();
    const auto character = viewport.previewed_character();
    const EditContext context{viewport.document().id(), viewport.document().revision()};
    PropertyDialog fields(window, edit ? QStringLiteral("Edit Rig Control") : QStringLiteral("Add Rig Control"));
    const auto original_name = edit ? QString::fromStdString(selected->name) : QString{};
    const auto original_group = QString::fromStdString(definition.group);
    auto* name = fields.text("Name", original_name);
    auto* group = fields.text("Group", original_group);
    auto* type = fields.options("Type", {"Scalar", "Boolean", "Discrete"}, static_cast<int>(definition.kind));
    const int pair_index = type->count();
    if (!edit) type->addItem(QStringLiteral("2D Vector (paired scalars)"));
    auto* value = fields.number("Setup value / X", definition.value);
    auto* value_y = fields.number("Setup Y", 0);
    value_y->setObjectName("rig.control.vector-y");
    auto* toggle = fields.check("Setup value", definition.value >= 0.5);
    auto* minimum = fields.number("Minimum", definition.minimum);
    auto* maximum = fields.number("Maximum", definition.maximum);
    auto* clamp = fields.check("Clamp", definition.clamp);
    name->setObjectName("rig.control.name");
    group->setObjectName("rig.control.group");
    type->setObjectName("rig.control.kind");
    value->setObjectName("rig.control.value");
    toggle->setObjectName("rig.control.boolean");
    minimum->setObjectName("rig.control.minimum");
    maximum->setObjectName("rig.control.maximum");
    const auto update_type = [&] {
        const auto index = type->currentIndex();
        const bool boolean = index == static_cast<int>(ControlValueKind::boolean);
        fields.show_row(value_y, index == pair_index);
        fields.show_row(toggle, boolean);
        for (auto* field : {value, minimum, maximum}) {
            fields.show_row(field, !boolean);
            field->setDecimals(index == static_cast<int>(ControlValueKind::discrete) ? 0 : 5);
        }
        fields.show_row(clamp, !boolean);
    };
    update_type();
    const std::array displayed{value->value(), minimum->value(), maximum->value()};
    QObject::connect(type, &QComboBox::currentIndexChanged, type, update_type);
    if (!fields.accept() || registry.mode() != input::EditorMode::setup || viewport.project_session() != session ||
        viewport.previewed_character() != character || viewport.selected_object() != selected->id ||
        control_owner(viewport, edit) != owner) return;

    const auto authored_name = edit && name->text() == original_name ? selected->name : name->text().trimmed().toStdString();
    if (authored_name.empty()) {
        QMessageBox::warning(&window, QStringLiteral("Rig Controls"), QStringLiteral("Enter a control name."));
        return;
    }
    if (group->text() != original_group) definition.group = group->text().trimmed().toStdString();
    const bool pair = type->currentIndex() == pair_index;
    definition.kind = pair ? ControlValueKind::scalar : static_cast<ControlValueKind>(type->currentIndex());
    if (definition.kind == ControlValueKind::boolean) {
        definition.value = toggle->isChecked() ? 1 : 0;
        definition.minimum = 0;
        definition.maximum = 1;
    } else {
        const auto field_value = [&](const QDoubleSpinBox& field, std::size_t index, double original) {
            return definition.kind == original_kind && displayed[index] == field.value() ? original : field.value();
        };
        definition.value = field_value(*value, 0, definition.value);
        definition.minimum = field_value(*minimum, 1, definition.minimum);
        definition.maximum = field_value(*maximum, 2, definition.maximum);
        definition.clamp = clamp->isChecked();
    }
    if (pair) {
        auto y = definition;
        y.value = value_y->value();
        const std::array<ProjectCommand, 2> commands{
            CreateObject{authored_name + " X", *owner, {}, {}, definition},
            CreateObject{authored_name + " Y", *owner, {}, {}, y}};
        const auto result = viewport.document().execute(commands, context);
        if (!result)
            QMessageBox::warning(&window, QStringLiteral("Rig Controls"), QString::fromStdString(result.error().detail));
        else {
            viewport.select_object(result->created_objects.front());
            viewport.redraw();
        }
        return;
    }
    if (!edit) {
        apply_property(window, viewport, CreateObject{authored_name, *owner, {}, {}, std::move(definition)}, context);
        return;
    }
    std::vector<ProjectCommand> commands;
    if (authored_name != selected->name) commands.emplace_back(RenameObject{selected->id, authored_name});
    if (RigDefinition{definition} != selected->rig) commands.emplace_back(UpdateRig{selected->id, std::move(definition)});
    if (commands.empty()) return;
    const auto result = viewport.document().execute(commands, context);
    if (!result)
        QMessageBox::warning(&window, QStringLiteral("Rig Controls"), QString::fromStdString(result.error().detail));
    else
        viewport.redraw();
}

class DeformerStackDock final : public QDockWidget {
  public:
    DeformerStackDock(QMainWindow& owner, Viewport& viewport, input::ActionRegistry& actions)
        : QDockWidget(QStringLiteral("Deformer Stack"), &owner), viewport_(viewport), actions_(actions) {
        setObjectName(QStringLiteral("dynamo.deformer-stack"));
        setTitleBarWidget(new DockTabHeader(owner, *this));
        auto* content = new QWidget(this);
        auto* layout = new QVBoxLayout(content);
        mesh_label_ = new QLabel(content);
        mesh_label_->setTextFormat(Qt::PlainText);
        layout->addWidget(mesh_label_);
        stages_ = new QListWidget(content);
        stages_->setObjectName(QStringLiteral("stack.stages"));
        stages_->setAccessibleName(QStringLiteral("Deformer stages in evaluation order"));
        layout->addWidget(stages_);
        properties_ = new QLabel(content);
        properties_->setTextFormat(Qt::PlainText);
        properties_->setWordWrap(true);
        layout->addWidget(properties_);
        auto* fields = new QFormLayout;
        enabled_ = new QCheckBox(content);
        enabled_->setObjectName(QStringLiteral("stack.enabled"));
        strength_ = new QDoubleSpinBox(content);
        strength_->setObjectName(QStringLiteral("stack.strength"));
        strength_->setRange(0, 1);
        strength_->setDecimals(6);
        fields->addRow(QStringLiteral("Enabled"), enabled_);
        fields->addRow(QStringLiteral("Strength"), strength_);
        layout->addLayout(fields);
        apply_ = add_button(*layout, "Apply Stage", "stack.apply", [this] { apply(); });
        ffd_fields_ = new QWidget(content);
        auto* ffd_form = new QFormLayout(ffd_fields_);
        ffd_binding_ = new QComboBox(ffd_fields_);
        ffd_binding_->setObjectName(QStringLiteral("stack.ffd.binding"));
        ffd_form->addRow(QStringLiteral("Setup FFD Vertex"), ffd_binding_);
        for (const auto& [field, axis, name] : {
                 std::tuple{&ffd_x_, "Offset X", "stack.ffd.x"},
                 std::tuple{&ffd_y_, "Offset Y", "stack.ffd.y"}}) {
            *field = new QDoubleSpinBox(ffd_fields_);
            (*field)->setObjectName(QString::fromLatin1(name));
            (*field)->setRange(-1e6, 1e6);
            (*field)->setDecimals(6);
            ffd_form->addRow(QString::fromLatin1(axis), *field);
            QObject::connect(*field, &QDoubleSpinBox::valueChanged, this, [this] { update_actions(); });
        }
        auto* ffd_buttons = new QVBoxLayout;
        ffd_apply_ = add_button(*ffd_buttons, "Apply Setup Offset", "stack.ffd.apply", [this] { apply_ffd(); });
        ffd_form->addRow(ffd_buttons);
        layout->addWidget(ffd_fields_);
        QObject::connect(ffd_binding_, &QComboBox::currentIndexChanged, this, [this] { load_ffd(); });
        arrange_ = add_button(*layout, "Edit in Inspector", "stack.arrange", [this] {
            if (editable()) {
                viewport_.select_object(record_->id);
                static_cast<void>(actions_.invoke("mesh.edit_stack"));
            }
            refresh();
        });
        controls_ = add_button(*layout, "Edit Viewport Controls", "stack.controls", [this] {
            run_selected("mesh.stack_viewport_controls");
        });
        preview_ = add_button(*layout, "Toggle Viewport Result", "stack.preview", [this] {
            run_selected("mesh.stack_preview");
        });
        status_ = new QLabel(content);
        status_->setWordWrap(true);
        status_->setObjectName(QStringLiteral("stack.status"));
        layout->addWidget(status_);
        setWidget(content);
        owner.addDockWidget(Qt::RightDockWidgetArea, this);
        hide();
        QObject::connect(stages_, &QListWidget::currentRowChanged, this, [this] {
            if (!context_current()) return;
            const auto selection = row_selection();
            if (!selection) return;
            status_->clear();
            viewport_.select_stack_stage(*selection);
            refresh();
        });
        const auto update_apply = [this] { update_actions(); };
        QObject::connect(enabled_, &QCheckBox::toggled, this, update_apply);
        QObject::connect(strength_, &QDoubleSpinBox::valueChanged, this, update_apply);
        timer_.setInterval(150);
        QObject::connect(&timer_, &QTimer::timeout, this, [this] { refresh(); });
        QObject::connect(this, &QDockWidget::visibilityChanged, this, [this](bool shown) {
            if (shown) { refresh(); timer_.start(); }
            else timer_.stop();
        });
    }

  private:
    template<class Callback>
    QPushButton* add_button(QVBoxLayout& layout, const char* title, const char* name, Callback callback) {
        auto* button = new QPushButton(QString::fromUtf8(title), this);
        button->setObjectName(QString::fromLatin1(name));
        QObject::connect(button, &QPushButton::clicked, this, std::move(callback));
        layout.addWidget(button);
        return button;
    }

    std::optional<ObjectRecord> selected_mesh() const {
        const auto& project = viewport_.document();
        if (viewport_.selected_objects().size() != 1) return {};
        auto record = project.object(viewport_.selected_object());
        if (const auto* attachment = record ? std::get_if<MeshAttachmentDefinition>(&record->rig) : nullptr)
            record = project.object(attachment->mesh);
        while (record && (std::holds_alternative<WarpDefinition>(record->rig) ||
                          std::holds_alternative<WarpPointDefinition>(record->rig) ||
                          std::holds_alternative<FfdVertexDefinition>(record->rig)))
            record = project.object(record->parent);
        if (record && std::holds_alternative<MeshDefinition>(record->rig)) return record;
        return {};
    }

    bool writable(const ObjectRecord& mesh) const {
        const auto actor = viewport_.document().object(viewport_.previewed_character());
        const auto* link = actor ? std::get_if<CharacterDefinition>(&actor->rig) : nullptr;
        return !link || (!link->external && link->skeleton == mesh.parent);
    }

    bool context_current() const {
        return record_ && session_ == viewport_.project_session() && revision_ == viewport_.document().revision() &&
            character_ == viewport_.previewed_character() && selected_mesh() == record_;
    }

    const std::vector<DeformerOperation>& stack() const {
        return std::get<MeshDefinition>(record_->rig).stack;
    }

    static constexpr std::array implicit_kinds{DeformerKind::ffd, DeformerKind::warp, DeformerKind::skinning};

    std::optional<Viewport::StackSelection> row_selection() const {
        const auto row = stages_->currentRow();
        if (!record_ || row < 0) return {};
        if (const auto* operation = stage()) return Viewport::StackSelection{record_->id, operation->id};
        if (!stack().empty() || static_cast<std::size_t>(row) >= implicit_kinds.size()) return {};
        return Viewport::StackSelection{record_->id, 0, implicit_kinds[static_cast<std::size_t>(row)]};
    }

    const DeformerOperation* stage() const {
        const auto row = stages_->currentRow();
        return record_ && row >= 0 && static_cast<std::size_t>(row) < stack().size()
            ? &stack()[static_cast<std::size_t>(row)] : nullptr;
    }

    bool editable() const {
        return actions_.mode() == input::EditorMode::setup && context_current() && writable(*record_);
    }

    const ObjectRecord* ffd_binding() const {
        const auto row = ffd_binding_->currentIndex();
        return row >= 0 && static_cast<std::size_t>(row) < ffd_bindings_.size()
            ? &ffd_bindings_[static_cast<std::size_t>(row)] : nullptr;
    }

    void load_ffd() {
        const QSignalBlocker x_signals(ffd_x_), y_signals(ffd_y_);
        const auto* binding = ffd_binding();
        const auto offset = binding ? std::get<FfdVertexDefinition>(binding->rig).offset : Vector2{};
        ffd_x_->setValue(offset.x);
        ffd_y_->setValue(offset.y);
        displayed_ffd_offset_ = {ffd_x_->value(), ffd_y_->value()};
        update_actions();
    }

    Vector2 edited_ffd_offset(const FfdVertexDefinition& binding) const {
        return {ffd_x_->value() == displayed_ffd_offset_.x ? binding.offset.x : ffd_x_->value(),
                ffd_y_->value() == displayed_ffd_offset_.y ? binding.offset.y : ffd_y_->value()};
    }

    void apply_ffd() {
        const auto selection = row_selection();
        const auto* binding = ffd_binding();
        if (!selection || !editable() || !binding || viewport_.selected_stack_stage() != selection ||
            viewport_.document().object(binding->id) != *binding) { refresh(); return; }
        const auto* operation = stage();
        if ((operation ? std::optional{operation->kind} : selection->implicit_kind) != DeformerKind::ffd) return;
        auto definition = std::get<FfdVertexDefinition>(binding->rig);
        const auto offset = edited_ffd_offset(definition);
        if (offset == definition.offset) return;
        definition.offset = offset;
        auto& project = viewport_.document();
        const auto result = project.execute(UpdateRig{binding->id, definition}, {project.id(), revision_});
        if (result) viewport_.redraw();
        refresh();
        status_->setText(result ? QStringLiteral("Setup offset updated") : QString::fromStdString(result.error().detail));
    }

    void update_actions() {
        const auto* operation = stage();
        const bool can_edit = editable() && operation && operation->kind != DeformerKind::skinning;
        const bool strength_edited = operation && std::abs(operation->strength - strength_->value()) >= 0.5e-6;
        enabled_->setEnabled(can_edit);
        strength_->setEnabled(can_edit);
        apply_->setEnabled(can_edit && (enabled_->isChecked() != operation->enabled || strength_edited));
        arrange_->setEnabled(editable());
        const auto selection = row_selection();
        const bool current = selection && context_current();
        const auto kind = operation ? std::optional{operation->kind} : selection ? selection->implicit_kind : std::nullopt;
        controls_->setEnabled(current && (kind == DeformerKind::warp ||
            (kind == DeformerKind::ffd && mode_ == input::EditorMode::animate)));
        preview_->setEnabled(current);
        const auto* binding = ffd_binding();
        const bool setup_ffd = current && mode_ == input::EditorMode::setup && kind == DeformerKind::ffd &&
            viewport_.selected_stack_stage() == selection;
        ffd_fields_->setVisible(setup_ffd);
        const bool edit_offset = setup_ffd && editable() && binding;
        ffd_x_->setEnabled(edit_offset);
        ffd_y_->setEnabled(edit_offset);
        ffd_apply_->setEnabled(edit_offset && [&] {
            const auto& definition = std::get<FfdVertexDefinition>(binding->rig);
            return edited_ffd_offset(definition) != definition.offset;
        }());

    }

    void run_selected(const char* action) {
        const auto selection = row_selection();
        if (!selection || !context_current()) { refresh(); return; }
        viewport_.select_stack_stage(*selection);
        static_cast<void>(actions_.invoke(QString::fromLatin1(action)));
        refresh();
    }

    void apply() {
        const auto* operation = stage();
        if (!operation || operation->kind == DeformerKind::skinning || !editable()) { refresh(); return; }
        const auto stage_id = operation->id;
        auto mesh = std::get<MeshDefinition>(record_->rig);
        auto& update = mesh.stack[static_cast<std::size_t>(stages_->currentRow())];
        update.enabled = enabled_->isChecked();
        if (std::abs(update.strength - strength_->value()) >= 0.5e-6)
            update.strength = strength_->value();
        auto& project = viewport_.document();
        const auto result = project.execute(UpdateRig{record_->id, std::move(mesh)}, {project.id(), revision_});
        if (result) {
            viewport_.select_stack_stage({record_->id, stage_id});
            viewport_.redraw();
        }
        refresh();
        status_->setText(result ? QStringLiteral("Stage updated") : QString::fromStdString(result.error().detail));
    }

    void refresh() {
        const auto mesh = selected_mesh();
        const auto selected = viewport_.selected_stack_stage();
        const auto session = viewport_.project_session();
        const auto revision = viewport_.document().revision();
        const auto character = viewport_.previewed_character();
        const auto mode = actions_.mode();
        const bool rebuild = mesh != record_ || session != session_ || revision != revision_ ||
            character != character_ || mode != mode_;
        if (rebuild || selected != selection_) {
            status_->clear();
            record_ = mesh;
            session_ = session;
            revision_ = revision;
            character_ = character;
            selection_ = selected;
            mode_ = mode;
            const QSignalBlocker list_signals(stages_), enabled_signals(enabled_), strength_signals(strength_);
            stages_->clear();
            properties_->clear();
            mesh_label_->setText(mesh ? QString::fromStdString(mesh->name) : QStringLiteral("Select a mesh or mesh attachment"));
            const std::array names{"FFD", "Warp", "Affine", "Skinning"};
            if (mesh) {
                int row = 0;
                for (const auto& operation : stack()) {
                    stages_->addItem(QStringLiteral("%1. %2 · %3 · %4").arg(row + 1)
                        .arg(QString::fromLatin1(names[static_cast<unsigned>(operation.kind)]),
                             operation.enabled ? QStringLiteral("Enabled") : QStringLiteral("Disabled"),
                             QString::number(operation.strength, 'g', 8)));
                    if (selected && selected->mesh == mesh->id && selected->operation == operation.id)
                        stages_->setCurrentRow(row);
                    ++row;
                }
                if (stack().empty()) {
                    // The evaluator applies FFD, then Warp, then Skinning at full strength.
                    for (const auto kind : implicit_kinds) {
                        stages_->addItem(QStringLiteral("%1. %2 · Enabled · 1 · Implicit").arg(row + 1)
                            .arg(QString::fromLatin1(names[static_cast<unsigned>(kind)])));
                        if (selected == Viewport::StackSelection{mesh->id, 0, kind})
                            stages_->setCurrentRow(row);
                        ++row;
                    }
                    properties_->setText(QStringLiteral("Implicit stage settings are read-only. Edit stages to configure an explicit stack."));
                }
            }
            const auto* operation = stage();
            const auto row = row_selection();
            const auto kind = operation ? std::optional{operation->kind} : row ? row->implicit_kind : std::nullopt;
            const auto* prior_binding = ffd_binding();
            const auto prior_id = prior_binding ? prior_binding->id : ObjectId{};
            const QSignalBlocker binding_signals(ffd_binding_);
            ffd_bindings_.clear();
            ffd_binding_->clear();
            if (kind == DeformerKind::ffd && mode == input::EditorMode::setup) {
                const auto& project = viewport_.document();
                for (auto id : project.ordered_children(mesh->id)) {
                    const auto child = project.object(id);
                    const auto* binding = child ? std::get_if<FfdVertexDefinition>(&child->rig) : nullptr;
                    if (!binding) continue;
                    ffd_binding_->addItem(QStringLiteral("%1 · Vertex %2:%3")
                        .arg(QString::fromStdString(child->name)).arg(binding->vertex.scope).arg(binding->vertex.sequence));
                    ffd_bindings_.push_back(*child);
                    if (id == prior_id) ffd_binding_->setCurrentIndex(ffd_binding_->count() - 1);
                }
            }
            load_ffd();
            enabled_->setChecked(operation && operation->enabled);
            strength_->setValue(operation ? operation->strength : 0);
            if (operation && operation->kind == DeformerKind::affine) {
                const auto& m = operation->affine.linear;
                const auto t = operation->affine.translation;
                properties_->setText(QStringLiteral("Matrix: %1, %2 / %3, %4 · Translation: %5, %6")
                    .arg(m.m00).arg(m.m01).arg(m.m10).arg(m.m11).arg(t.x).arg(t.y));
            } else if (kind == DeformerKind::warp) {
                QStringList relationships;
                const auto& project = viewport_.document();
                auto pending = project.ordered_children(mesh->id);
                for (std::size_t index = 0; index < pending.size(); ++index) {
                    const auto warp = project.object(pending[index]);
                    if (!warp || !std::holds_alternative<WarpDefinition>(warp->rig)) continue;
                    const auto parent = project.object(warp->parent);
                    if (parent) relationships.append(QStringLiteral("%1 → %2")
                        .arg(QString::fromStdString(parent->name), QString::fromStdString(warp->name)));
                    const auto children = project.ordered_children(warp->id);
                    pending.insert(pending.end(), children.begin(), children.end());
                }
                properties_->setText(relationships.join(QLatin1Char('\n')));
            }
        }
        update_actions();
    }

    Viewport& viewport_;
    input::ActionRegistry& actions_;
    QTimer timer_;
    std::optional<ObjectRecord> record_;
    std::optional<Viewport::StackSelection> selection_;
    ObjectId character_;
    std::uint64_t session_{};
    Revision revision_{};
    input::EditorMode mode_{};
    QLabel *mesh_label_, *properties_, *status_;
    QListWidget* stages_;
    QCheckBox* enabled_;
    QDoubleSpinBox* strength_;
    QPushButton *apply_, *arrange_, *controls_, *preview_;
    QWidget* ffd_fields_;
    QComboBox* ffd_binding_;
    QDoubleSpinBox *ffd_x_, *ffd_y_;
    QPushButton* ffd_apply_;
    std::vector<ObjectRecord> ffd_bindings_;
    Vector2 displayed_ffd_offset_;

};

} // namespace

bool exercise_rig_control_authoring(QMainWindow& window, Viewport& viewport, AnimationPanel& animation,
                                     input::ActionRegistry& registry) {
    const auto fail = [](int line) {
        qWarning() << "Native Rig Controls authoring failed at line" << line;
        return false;
    };
    if (!registry.invoke("project.new")) return fail(__LINE__);
    auto& project = viewport.document();
    const auto created_rig = project.execute(CreateObject{"Control Fixture Rig", {}, {}, {}, SkeletonDefinition{}});
    if (!created_rig || created_rig->created_objects.size() != 1) return fail(__LINE__);
    const auto rig = created_rig->created_objects.front();
    viewport.select_object(rig);
    auto* dock = window.findChild<QDockWidget*>("rigControls");
    auto* add = dock ? dock->findChild<QToolButton*>("rig.controls.add") : nullptr;
    auto* edit = dock ? dock->findChild<QToolButton*>("rig.controls.edit") : nullptr;
    auto* list = dock ? dock->findChild<QListWidget*>("rig.controls.list") : nullptr;
    if (!dock || !add || !edit || !list || !registry.invoke("view.rig_controls") ||
        !dock->isVisible() || !add->isEnabled() || edit->isEnabled()) return fail(__LINE__);

    const auto submit = [&](QToolButton& button, const char* name, const char* group, ControlValueKind kind,
                            double value, double minimum, double maximum, bool accept = true) {
        QObject callbacks;
        bool delivered = false;
        QTimer::singleShot(0, &callbacks, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* field_name = dialog->findChild<QLineEdit*>("rig.control.name");
            auto* field_group = dialog->findChild<QLineEdit*>("rig.control.group");
            auto* type = dialog->findChild<QComboBox*>("rig.control.kind");
            auto* number = dialog->findChild<QDoubleSpinBox*>("rig.control.value");
            auto* toggle = dialog->findChild<QCheckBox*>("rig.control.boolean");
            auto* low = dialog->findChild<QDoubleSpinBox*>("rig.control.minimum");
            auto* high = dialog->findChild<QDoubleSpinBox*>("rig.control.maximum");
            auto* box = dialog->findChild<QDialogButtonBox*>();
            if (!field_name || !field_group || !type || !number || !toggle || !low || !high || !box) {
                dialog->reject();
                return;
            }
            field_name->setText(QString::fromLatin1(name));
            field_group->setText(QString::fromLatin1(group));
            type->setCurrentIndex(static_cast<int>(kind));
            const bool boolean = kind == ControlValueKind::boolean;
            if (toggle->isVisible() != boolean || number->isVisible() == boolean ||
                low->isVisible() == boolean || high->isVisible() == boolean ||
                (!boolean && number->decimals() != (kind == ControlValueKind::discrete ? 0 : 5))) {
                dialog->reject();
                return;
            }
            if (boolean) toggle->setChecked(value != 0);
            else {
                number->setValue(value);
                low->setValue(minimum);
                high->setValue(maximum);
            }
            delivered = true;
            box->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
        });
        button.click();
        return delivered;
    };
    const auto check = [&](ObjectId id, const char* name, const char* group, ControlValueKind kind,
                           double value, double minimum, double maximum) {
        const auto record = project.object(id);
        const auto* definition = record ? std::get_if<ControlDefinition>(&record->rig) : nullptr;
        return definition && record->parent == rig && record->name == name && definition->group == group &&
               definition->kind == kind && definition->value == value &&
               definition->minimum == minimum && definition->maximum == maximum;
    };
    const auto create = [&](const char* name, ControlValueKind kind, double value, double minimum, double maximum) {
        const auto revision = project.revision();
        const auto history = project.history_usage();
        if (!submit(*add, name, "Face", kind, value, minimum, maximum)) return false;
        const auto id = viewport.selected_object();
        if (!check(id, name, "Face", kind, value, minimum, maximum) ||
            project.revision() != revision + 1 || project.history_usage().undo_entries != history.undo_entries + 1 ||
            !registry.invoke("history.undo") || project.object(id) || !registry.invoke("history.redo") ||
            !check(id, name, "Face", kind, value, minimum, maximum)) return false;
        viewport.select_object(id);
        return true;
    };
    if (!create("Head Tilt", ControlValueKind::scalar, 0.25, -2, 2)) return fail(__LINE__);
    const auto scalar = viewport.selected_object();
    if (!create("Eye Blink", ControlValueKind::boolean, 1, 0, 1)) return fail(__LINE__);
    const auto boolean = viewport.selected_object();
    if (!create("Mouth Shape", ControlValueKind::discrete, 2, 0, 4)) return fail(__LINE__);
    const auto discrete = viewport.selected_object();
    const auto find_label = [&] {
        for (int i = 0; i < list->count(); ++i)
            if (list->item(i)->text() == "Face / Head Tilt") return i;
        return -1;
    };
    const auto row = find_label();
    if (row < 0) return fail(__LINE__);
    list->clearSelection();
    list->setCurrentRow(row);
    if (viewport.selected_object() != scalar || !edit->isEnabled()) return fail(__LINE__);
    const auto before = project.object(scalar);
    const auto revision = project.revision();
    const auto history = project.history_usage();
    if (!submit(*edit, "Discarded", "Unused", ControlValueKind::scalar, 1, -3, 3, false) ||
        project.object(scalar) != before || project.revision() != revision ||
        project.history_usage().undo_entries != history.undo_entries ||
        project.history_usage().redo_entries != history.redo_entries) return fail(__LINE__);
    if (!submit(*edit, "Head Turn", "Pose", ControlValueKind::scalar, 0.75, -3, 3) ||
        !check(scalar, "Head Turn", "Pose", ControlValueKind::scalar, 0.75, -3, 3) ||
        project.revision() != revision + 1 || project.history_usage().undo_entries != history.undo_entries + 1 ||
        !registry.invoke("history.undo") || project.object(scalar) != before ||
        !registry.invoke("history.redo") ||
        !check(scalar, "Head Turn", "Pose", ControlValueKind::scalar, 0.75, -3, 3)) return fail(__LINE__);
    const auto change_value = [&](ObjectId id, const char* name, ControlValueKind kind,
                                  double value, double minimum, double maximum) {
        viewport.select_object(id);
        const auto original = project.object(id);
        const auto edit_revision = project.revision();
        return submit(*edit, name, "Face", kind, value, minimum, maximum) &&
            check(id, name, "Face", kind, value, minimum, maximum) && project.revision() == edit_revision + 1 &&
            registry.invoke("history.undo") && project.object(id) == original &&
            registry.invoke("history.redo") && check(id, name, "Face", kind, value, minimum, maximum);
    };
    if (!change_value(boolean, "Eye Blink", ControlValueKind::boolean, 0, 0, 1) ||
        !change_value(discrete, "Mouth Shape", ControlValueKind::discrete, 3, 0, 5)) return fail(__LINE__);
    if (!registry.invoke("animation.mode") || add->isEnabled() || edit->isEnabled() ||
        !registry.invoke("animation.mode")) return fail(__LINE__);
    auto* reset = dock->findChild<QToolButton*>("rig.controls.reset");
    if (!reset || reset->isEnabled()) return fail(__LINE__);
    const auto setup_record = project.object(scalar);
    const auto clip = project.execute(CreateObject{"Control Reset Clip", {}, {}, {},
        AnimationDefinition{rig, 48000, 24, {}, {{scalar, AnimationChannel::control_value,
            {{1, 0, -0.5}, {2, 48000, 0.125}}}}}});
    if (!clip || clip->created_objects.size() != 1) return fail(__LINE__);
    const auto clip_id = clip->created_objects.front();
    if (!animation.exercise_ffd_reopened_clip(clip_id, 0)) return fail(__LINE__);
    viewport.select_object(scalar);
    registry.refresh_availability();
    if (!reset->isEnabled()) return fail(__LINE__);
    const auto original_clip = project.object(clip_id);
    const auto reset_revision = project.revision();
    const auto reset_history = project.history_usage();
    reset->click();
    if (!animation.exercise_ffd_pending(scalar, AnimationChannel::control_value, 0.75) ||
        project.object(clip_id) != original_clip || project.revision() != reset_revision ||
        !registry.invoke("animation.key_edited")) return fail(__LINE__);
    auto expected_clip = *original_clip;
    std::get<AnimationDefinition>(expected_clip.rig).tracks.front().keys.front().value = 0.75;
    if (project.object(clip_id) != expected_clip || project.object(scalar) != setup_record ||
        project.revision() != reset_revision + 1 ||
        project.history_usage().undo_entries != reset_history.undo_entries + 1 ||
        !registry.invoke("history.undo") || project.object(clip_id) != original_clip ||
        !registry.invoke("history.redo") || project.object(clip_id) != expected_clip) return fail(__LINE__);
    const auto no_op_revision = project.revision();
    reset->click();
    if (project.revision() != no_op_revision || !animation.exercise_pending_snapshot().second.empty())
        return fail(__LINE__);
    if (!registry.invoke("history.undo") || project.object(clip_id) != original_clip) return fail(__LINE__);
    const std::array other_edit{AnimationPreviewValue{boolean, AnimationChannel::control_value, 1}};
    animation.stage_inspector_values(other_edit);
    if (!animation.exercise_ffd_pending(boolean, AnimationChannel::control_value, 1) ||
        !registry.invoke("animation.auto_key")) return fail(__LINE__);
    const auto auto_revision = project.revision();
    reset->click();
    if (project.revision() != auto_revision + 1 || project.object(clip_id) != expected_clip ||
        project.object(scalar) != setup_record ||
        !animation.exercise_ffd_pending(boolean, AnimationChannel::control_value, 1) ||
        !registry.invoke("animation.auto_key") ||
        !registry.invoke("history.undo") || project.object(clip_id) != original_clip ||
        !registry.invoke("history.redo") || project.object(clip_id) != expected_clip) return fail(__LINE__);
    qInfo("Native Rig Controls Reset to Setup, Key Edited, Auto Key and Undo/Redo verified");
    const auto indicator = [&](ObjectId target_id, const QString& suffix, const QString& description) {
        QEventLoop loop;
        bool matched = false;
        const auto check_row = [&] {
            for (int row_index = 0; row_index < list->count(); ++row_index) {
                const auto* item = list->item(row_index);
                if (ObjectId{item->data(Qt::UserRole).toULongLong(), item->data(Qt::UserRole + 1).toULongLong()} != target_id)
                    continue;
                matched = item->text() == QStringLiteral("Pose / Head Turn") + suffix &&
                    item->toolTip() == description;
                if (matched) loop.quit();
                return;
            }
        };
        QTimer observe;
        QObject::connect(&observe, &QTimer::timeout, &loop, check_row);
        QTimer::singleShot(1000, &loop, &QEventLoop::quit);
        viewport.redraw();
        check_row();
        if (!matched) {
            observe.start(10);
            loop.exec();
        }
        return matched;
    };
    const auto empty_clip = project.execute(CreateObject{"Unkeyed Controls", {}, {}, {},
        AnimationDefinition{rig, 48000, 24, {}, {}}});
    if (!empty_clip || !animation.exercise_ffd_reopened_clip(clip_id, 0)) return fail(__LINE__);
    const auto indicator_revision = project.revision();
    const auto indicator_history = project.history_usage();
    if (!indicator(scalar, QStringLiteral("  ◆"), QStringLiteral("Key at playhead")) ||
        !animation.exercise_ffd_reopened_clip(clip_id, 24000) ||
        !indicator(scalar, QStringLiteral("  ◇"), QStringLiteral("Keys on other frames")) ||
        !animation.exercise_ffd_reopened_clip(empty_clip->created_objects.front(), 0) ||
        !indicator(scalar, {}, {}) ||
        !animation.exercise_ffd_reopened_clip(clip_id, 48000) ||
        !indicator(scalar, QStringLiteral("  ◆"), QStringLiteral("Key at playhead")) ||
        !registry.invoke("animation.mode") || !indicator(scalar, {}, {}) ||
        project.revision() != indicator_revision ||
        project.history_usage().undo_entries != indicator_history.undo_entries ||
        project.history_usage().redo_entries != indicator_history.redo_entries) return fail(__LINE__);
    qInfo("Native Rig Controls key indicators follow the playhead, clip and editor mode");
    auto* animate_value = dock->findChild<QToolButton*>("rig.controls.animate");
    auto* key_edited = dock->findChild<QToolButton*>("rig.controls.key");
    if (!animate_value || !key_edited || animate_value->isEnabled() || key_edited->isEnabled() ||
        !animation.exercise_ffd_reopened_clip(clip_id, 0)) return fail(__LINE__);
    viewport.select_object(scalar);
    registry.refresh_availability();
    if (!animate_value->isEnabled() || !key_edited->isEnabled()) return fail(__LINE__);
    const auto animate_with_slider = [&](int position, double expected, bool accept) {
        QObject callbacks;
        bool delivered = false;
        QTimer::singleShot(0, &callbacks, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* slider = dialog->findChild<QSlider*>("rig.controls.animated-slider");
            auto* number = dialog->findChild<QDoubleSpinBox*>("rig.controls.animated-value");
            auto* buttons = dialog->findChild<QDialogButtonBox*>();
            if (!slider || !number || !buttons) { dialog->reject(); return; }
            slider->setValue(position);
            delivered = number->value() == expected;
            buttons->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
        });
        animate_value->click();
        return delivered;
    };
    const auto animate_revision = project.revision();
    const auto animate_history = project.history_usage();
    if (!animate_with_slider(750, 1.5, false) || project.revision() != animate_revision ||
        !animation.exercise_pending_snapshot().second.empty() ||
        !animate_with_slider(750, 1.5, true) ||
        !animation.exercise_ffd_pending(scalar, AnimationChannel::control_value, 1.5) ||
        project.object(clip_id) != expected_clip || project.revision() != animate_revision) return fail(__LINE__);
    key_edited->click();
    auto manual_value = expected_clip;
    std::get<AnimationDefinition>(manual_value.rig).tracks.front().keys.front().value = 1.5;
    if (project.object(clip_id) != manual_value || project.object(scalar) != setup_record ||
        project.revision() != animate_revision + 1 ||
        project.history_usage().undo_entries != animate_history.undo_entries + 1 ||
        !registry.invoke("history.undo") || project.object(clip_id) != expected_clip ||
        !registry.invoke("history.redo") || project.object(clip_id) != manual_value ||
        !registry.invoke("animation.auto_key") || !animate_with_slider(250, -1.5, true)) return fail(__LINE__);
    auto automatic_value = manual_value;
    std::get<AnimationDefinition>(automatic_value.rig).tracks.front().keys.front().value = -1.5;
    if (project.object(clip_id) != automatic_value || project.object(scalar) != setup_record ||
        !registry.invoke("animation.auto_key") ||
        !registry.invoke("history.undo") || project.object(clip_id) != manual_value ||
        !registry.invoke("history.redo") || project.object(clip_id) != automatic_value) return fail(__LINE__);
    qInfo("Native Rig Controls Animate Value, slider, Key Edited and Auto Key verified");
    const auto verify_stepped = [&](ObjectId id, bool is_boolean, double initial, double manual, double automatic) {
        const auto setup = project.object(id);
        const auto created = project.execute(CreateObject{"Stepped Control Clip", {}, {}, {},
            AnimationDefinition{rig, 48000, 24, {}, {{id, AnimationChannel::control_value,
                {{1, 0, initial, Interpolation::stepped}, {2, 48000, initial, Interpolation::stepped}}}}}});
        if (!created) {
            qWarning() << "Could not create stepped control clip:" << QString::fromStdString(created.error().detail);
            return false;
        }
        if (!setup || created->created_objects.size() != 1) return false;
        const auto stepped_clip_id = created->created_objects.front();
        if (!animation.exercise_ffd_reopened_clip(stepped_clip_id, 0)) return false;
        viewport.select_object(id);
        registry.refresh_availability();
        if (!animate_value->isEnabled() || !key_edited->isEnabled()) return false;
        const auto submit_value = [&](double before, double value) {
            QObject callbacks;
            bool delivered = false;
            QTimer::singleShot(0, &callbacks, [&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dialog) return;
                auto* checkbox = dialog->findChild<QCheckBox*>("rig.controls.animated-boolean");
                auto* number = dialog->findChild<QDoubleSpinBox*>("rig.controls.animated-value");
                auto* box = dialog->findChild<QDialogButtonBox*>();
                if (!box || dialog->findChild<QSlider*>("rig.controls.animated-slider") ||
                    (is_boolean ? (!checkbox || number || checkbox->isChecked() != (before != 0)) :
                     (checkbox || !number || number->decimals() != 0 || number->minimum() != 0 ||
                      number->maximum() != 5 || number->value() != before))) {
                    dialog->reject();
                    return;
                }
                if (checkbox) checkbox->setChecked(value != 0);
                else number->setValue(value);
                delivered = true;
                box->button(QDialogButtonBox::Ok)->click();
            });
            animate_value->click();
            return delivered;
        };
        const auto original = project.object(stepped_clip_id);
        const auto manual_revision = project.revision();
        const auto manual_history = project.history_usage();
        if (!original || !submit_value(initial, manual) ||
            !animation.exercise_ffd_pending(id, AnimationChannel::control_value, manual) ||
            project.object(stepped_clip_id) != original || project.revision() != manual_revision ||
            project.history_usage().undo_entries != manual_history.undo_entries) return false;
        key_edited->click();
        auto expected_manual = *original;
        std::get<AnimationDefinition>(expected_manual.rig).tracks.front().keys.front().value = manual;
        if (project.object(stepped_clip_id) != expected_manual || project.object(id) != setup ||
            project.revision() != manual_revision + 1 ||
            project.history_usage().undo_entries != manual_history.undo_entries + 1 ||
            !registry.invoke("history.undo") || project.object(stepped_clip_id) != original ||
            !registry.invoke("history.redo") || project.object(stepped_clip_id) != expected_manual) return false;

        const auto automatic_revision = project.revision();
        const auto automatic_history = project.history_usage();
        if (!registry.invoke("animation.auto_key") || !submit_value(manual, automatic) ||
            !registry.invoke("animation.auto_key")) return false;
        auto expected_automatic = expected_manual;
        std::get<AnimationDefinition>(expected_automatic.rig).tracks.front().keys.front().value = automatic;
        return project.object(stepped_clip_id) == expected_automatic && project.object(id) == setup &&
            project.revision() == automatic_revision + 1 &&
            project.history_usage().undo_entries == automatic_history.undo_entries + 1 &&
            animation.exercise_pending_snapshot().second.empty() &&
            registry.invoke("history.undo") && project.object(stepped_clip_id) == expected_manual &&
            registry.invoke("history.redo") && project.object(stepped_clip_id) == expected_automatic;
    };
    if (!verify_stepped(boolean, true, 0, 1, 0)) return fail(__LINE__);
    if (!verify_stepped(discrete, false, 1, 4, 2)) return fail(__LINE__);
    qInfo("Native Rig Controls Boolean and Discrete Animate Key Edited, Auto Key and Undo/Redo verified");
    if (!registry.invoke("animation.mode")) return fail(__LINE__);
    viewport.select_object(rig);
    bool pair_delivered = false;
    QObject pair_callbacks;
    QTimer::singleShot(0, &pair_callbacks, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        auto* name = dialog->findChild<QLineEdit*>("rig.control.name");
        auto* group = dialog->findChild<QLineEdit*>("rig.control.group");
        auto* type = dialog->findChild<QComboBox*>("rig.control.kind");
        auto* x = dialog->findChild<QDoubleSpinBox*>("rig.control.value");
        auto* y = dialog->findChild<QDoubleSpinBox*>("rig.control.vector-y");
        auto* low = dialog->findChild<QDoubleSpinBox*>("rig.control.minimum");
        auto* high = dialog->findChild<QDoubleSpinBox*>("rig.control.maximum");
        auto* box = dialog->findChild<QDialogButtonBox*>();
        if (!name || !group || !type || !x || !y || !low || !high || !box) { dialog->reject(); return; }
        const auto choice = type->findText("2D Vector (paired scalars)");
        if (choice < 0) { dialog->reject(); return; }
        type->setCurrentIndex(choice);
        if (!y->isVisible()) { dialog->reject(); return; }
        name->setText("Aim");
        group->setText("Direction");
        x->setValue(0.25);
        y->setValue(-0.5);
        low->setValue(-3);
        high->setValue(3);
        pair_delivered = true;
        box->button(QDialogButtonBox::Ok)->click();
    });
    const auto pair_revision = project.revision();
    const auto pair_history = project.history_usage();
    add->click();
    const auto x_id = viewport.selected_object();
    const auto children = project.children(rig);
    const auto y_row = std::ranges::find_if(children, [&](ObjectId id) {
        return check(id, "Aim Y", "Direction", ControlValueKind::scalar, -0.5, -3, 3);
    });
    if (!pair_delivered || y_row == children.end() ||
        !check(x_id, "Aim X", "Direction", ControlValueKind::scalar, 0.25, -3, 3) ||
        project.revision() != pair_revision + 1 ||
        project.history_usage().undo_entries != pair_history.undo_entries + 1) return fail(__LINE__);
    const auto y_id = *y_row;
    const auto x_setup = project.object(x_id), y_setup = project.object(y_id);
    if (!registry.invoke("history.undo") || project.object(x_id) || project.object(y_id) ||
        !registry.invoke("history.redo") || project.object(x_id) != x_setup || project.object(y_id) != y_setup)
        return fail(__LINE__);
    const auto pair_clip = project.execute(CreateObject{"Aim Clip", {}, {}, {},
        AnimationDefinition{rig, 48000, 24, {}, {
            {x_id, AnimationChannel::control_value, {{1, 0, 0.25}}},
            {y_id, AnimationChannel::control_value, {{2, 0, -0.5}}}}}});
    if (!pair_clip || pair_clip->created_objects.size() != 1) return fail(__LINE__);
    const auto pair_clip_id = pair_clip->created_objects.front();
    if (!animation.exercise_ffd_reopened_clip(pair_clip_id, 0)) return fail(__LINE__);
    const auto original_pair = project.object(pair_clip_id);
    auto keyed_pair = *original_pair;
    for (auto& track : std::get<AnimationDefinition>(keyed_pair.rig).tracks)
        track.keys.front().value = track.target == x_id ? 1.5 : -1.5;
    viewport.select_object(x_id);
    if (!animate_with_slider(750, 1.5, true) || project.object(pair_clip_id) != original_pair) return fail(__LINE__);
    viewport.select_object(y_id);
    if (!animate_with_slider(250, -1.5, true) || project.object(pair_clip_id) != original_pair) return fail(__LINE__);
    key_edited->click();
    if (project.object(pair_clip_id) != keyed_pair ||
        !registry.invoke("history.undo") || project.object(pair_clip_id) != original_pair ||
        !registry.invoke("history.redo") || project.object(pair_clip_id) != keyed_pair ||
        project.object(x_id) != x_setup || project.object(y_id) != y_setup) return fail(__LINE__);
    qInfo("Native Rig Controls paired scalar vector creation, keying and Undo/Redo verified");
    if (!registry.invoke("animation.mode")) return fail(__LINE__);
    const auto create_drive = [&](ObjectId source, const QString& target, bool cycle = false) {
        viewport.select_object(source);
        const auto revision = project.revision();
        QObject callbacks;
        bool delivered = false, rejected = false;
        QTimer::singleShot(0, &callbacks, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* choice = dialog->findChild<QComboBox*>("drive.target");
            auto* low = dialog->findChild<QDoubleSpinBox*>("drive.output-min");
            auto* high = dialog->findChild<QDoubleSpinBox*>("drive.output-max");
            auto* box = dialog->findChild<QDialogButtonBox*>();
            const auto row = choice ? choice->findText(target) : -1;
            if (row < 0 || !low || !high || !box) { dialog->reject(); return; }
            choice->setCurrentIndex(row);
            low->setValue(0);
            high->setValue(1);
            delivered = true;
            if (cycle) QTimer::singleShot(0, &callbacks, [&] {
                if (auto* warning = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    rejected = warning->text().contains("Driven control cycle");
                    warning->accept();
                }
            });
            box->button(QDialogButtonBox::Ok)->click();
        });
        if (!registry.invoke("mesh.create_drive") || !delivered) return false;
        return cycle ? rejected && project.revision() == revision : project.revision() == revision + 1;
    };
    if (!create_drive(x_id, "Head Turn · Rig control")) return fail(__LINE__);
    const auto drive_id = viewport.selected_object();
    if (!create_drive(x_id, "Aim Y · Rig control") ||
        !create_drive(y_id, "Head Turn · Rig control") ||
        !create_drive(scalar, "Aim X · Rig control", true)) return fail(__LINE__);
    const auto original_drive = project.object(drive_id);
    if (!original_drive || !std::holds_alternative<DriveDefinition>(original_drive->rig)) return fail(__LINE__);
    viewport.select_object(drive_id);
    const auto drive_field = [&]<class Widget>(std::type_identity<Widget>, const char* name) {
        auto* field = window.findChild<Widget*>(QString::fromLatin1(name));
        return field && field->isVisible() ? field : nullptr;
    };
    const auto opens_drive = [&] {
        auto* flag = window.findChild<QCheckBox*>("dynamo.property.drive.enabled");
        const bool open = registry.invoke("mesh.edit_deformation") && !QApplication::activeModalWidget();
        QCoreApplication::processEvents();
        return open && flag && flag->isVisible();
    };
    if (!opens_drive()) return fail(__LINE__);
    auto* response_keys = drive_field(std::type_identity<QListWidget>{}, "dynamo.inspector.response.keys.list");
    auto* response_output = drive_field(std::type_identity<QDoubleSpinBox>{}, "dynamo.inspector.response.output");
    auto* response_input = drive_field(std::type_identity<QDoubleSpinBox>{}, "dynamo.inspector.response.input");
    auto* response_probe = drive_field(std::type_identity<QDoubleSpinBox>{}, "dynamo.inspector.response.probe");
    auto* response_result = drive_field(std::type_identity<QLabel>{}, "dynamo.inspector.response.result");
    auto* response_add = drive_field(std::type_identity<QPushButton>{}, "dynamo.inspector.response.keys.add");
    if (!response_keys || !response_output || !response_input || !response_probe || !response_result || !response_add ||
        response_keys->count() != 2) return fail(__LINE__);
    const auto enter = [](QDoubleSpinBox& field, double value) {
        field.setValue(value);
        Q_EMIT field.editingFinished();
    };
    // The test input never changes the project.
    const auto probing = project.revision();
    response_probe->setValue(0);
    if (project.revision() != probing || response_result->text() != "Output: 0.5") return fail(__LINE__);
    const auto graph_revision = project.revision();
    const auto graph_history = project.history_usage();
    response_keys->setCurrentRow(1);
    enter(*response_output, 2);
    if (response_result->text() != "Output: 1" || response_keys->currentRow() != 1) return fail(__LINE__);
    auto expected_drive = *original_drive;
    std::get<DriveDefinition>(expected_drive.rig).response.back().output = 2;
    if (project.object(drive_id) != expected_drive || project.revision() != graph_revision + 1 ||
        project.history_usage().undo_entries != graph_history.undo_entries + 1 ||
        !registry.invoke("history.undo") || project.object(drive_id) != original_drive ||
        !registry.invoke("history.redo") || project.object(drive_id) != expected_drive) return fail(__LINE__);
    const auto evaluated_control = [&](const Project& source, double expected) {
        const auto compiled = compile_rig(source, rig);
        if (!compiled) return false;
        RigPose pose(*compiled);
        pose.evaluate();
        const auto value = pose.control_value(scalar);
        return value && std::abs(*value - expected) < 1e-10;
    };
    // X is 1/4. Its first response contributes 13/12. Its Y
    // response contributes 13/24, so Y is 1/24 and contributes 73/144.
    constexpr double driven = 337.0 / 144;
    constexpr double bypassed = 181.0 / 144;
    if (!evaluated_control(project, driven)) return fail(__LINE__);

    // Keys: add one on the curve, move it past the last one, refuse a used input, then remove it.
    {
        const auto response = [&] { return std::get<DriveDefinition>(project.object(drive_id)->rig).response; };
        const auto keys = response();
        if (!opens_drive()) return fail(__LINE__);
        response_keys->setCurrentRow(0);
        response_add->click();
        const ResponseKey middle{(keys[0].input + keys[1].input) / 2, (keys[0].output + keys[1].output) / 2};
        if (response() != std::vector{keys[0], middle, keys[1]} || response_keys->currentRow() != 1) return fail(__LINE__);
        const auto valid = project.revision();
        enter(*response_input, keys[1].input);
        if (project.revision() != valid || response_input->value() != middle.input) return fail(__LINE__);
        enter(*response_input, keys[1].input + 5);
        if (response() != std::vector{keys[0], keys[1], ResponseKey{keys[1].input + 5, middle.output}} ||
            response_keys->currentRow() != 2) return fail(__LINE__);
        auto* remove = drive_field(std::type_identity<QToolButton>{}, "dynamo.inspector.response.keys.remove");
        if (!remove) return fail(__LINE__);
        remove->click();
        if (response() != keys || !registry.invoke("history.undo") || !registry.invoke("history.undo") ||
            !registry.invoke("history.undo") || project.object(drive_id) != expected_drive) return fail(__LINE__);
    }

    viewport.select_object(drive_id);
    if (!opens_drive()) return fail(__LINE__);
    auto* drive_enabled = window.findChild<QCheckBox*>("dynamo.property.drive.enabled");
    drive_enabled->click();
    if (!evaluated_control(project, bypassed) || !response_result->text().startsWith("Output while off: ") ||
        !registry.invoke("history.undo") || project.object(drive_id) != expected_drive || !evaluated_control(project, driven))
        return fail(__LINE__);
    if (!registry.invoke("selection.delete") || project.object(drive_id) || !evaluated_control(project, bypassed) ||
        !registry.invoke("history.undo") || project.object(drive_id) != expected_drive || !evaluated_control(project, driven))
        return fail(__LINE__);
    const auto bone = project.execute(CreateObject{"Driver Test Bone", rig, {}, {}, BoneDefinition{}});
    if (!bone || bone->created_objects.size() != 1 ||
        !project.execute(CreateObject{"Driver Test Slot", bone->created_objects.front(), {}, {},
                                      SlotDefinition{0, "test"}}) ||
        !create_drive(x_id, "Driver Test Slot · Draw order")) return fail(__LINE__);
    const auto discrete_drive_id = viewport.selected_object();
    const auto discrete_drive = project.object(discrete_drive_id);
    const auto invalid_revision = project.revision();
    const auto invalid_history = project.history_usage();
    const bool invalid_dirty = project.dirty();
    if (!opens_drive()) return fail(__LINE__);
    auto* combination = drive_field(std::type_identity<QComboBox>{}, "dynamo.property.drive.combination");
    if (!combination) return fail(__LINE__);
    combination->setCurrentIndex(static_cast<int>(DriveCombination::add));
    Q_EMIT combination->activated(combination->currentIndex());
    auto* problem = drive_field(std::type_identity<QLabel>{}, "dynamo.inspector.deform.problem");
    if (!problem || !problem->text().contains("Discrete driven properties require stepped overrides") ||
        project.object(discrete_drive_id) != discrete_drive || project.revision() != invalid_revision ||
        project.dirty() != invalid_dirty || project.history_usage().undo_entries != invalid_history.undo_entries ||
        project.history_usage().redo_entries != invalid_history.redo_entries) return fail(__LINE__);

    const auto driven_bone = project.execute(CreateObject{"Slider Pose Bone", rig, {}, {}, BoneDefinition{.length = 2}});
    if (!driven_bone || driven_bone->created_objects.size() != 1) return fail(__LINE__);
    const auto bone_id = driven_bone->created_objects.front();
    const auto bone_setup = project.object(bone_id);
    if (!create_drive(x_id, "Slider Pose Bone · Translate X")) return fail(__LINE__);
    const auto x_drive = project.object(viewport.selected_object());
    if (!create_drive(x_id, "Slider Pose Bone · Translate Y")) return fail(__LINE__);
    const auto y_drive = project.object(viewport.selected_object());
    if (!x_drive || !y_drive) return fail(__LINE__);
    const auto pose_clip = project.execute(CreateObject{"Slider Pose Clip", {}, {}, {},
        AnimationDefinition{rig, 48000, 24, {}, {
            {x_id, AnimationChannel::control_value, {{1, 0, -1.5}, {2, 48000, -1.5}}},
            {bone_id, AnimationChannel::translation_x, {{3, 0, 10.}, {4, 48000, 14.}}},
            {bone_id, AnimationChannel::translation_y, {{5, 0, 20.}, {6, 48000, 24.}}}}}});
    if (!pose_clip || pose_clip->created_objects.size() != 1) return fail(__LINE__);
    const auto pose_clip_id = pose_clip->created_objects.front();
    if (!animation.exercise_ffd_reopened_clip(pose_clip_id, 0)) return fail(__LINE__);
    viewport.select_object(x_id);
    const auto original_pose_clip = project.object(pose_clip_id);
    auto keyed_pose_clip = *original_pose_clip;
    std::get<AnimationDefinition>(keyed_pose_clip.rig).tracks.front().keys.front().value = 1.5;
    const auto pose_matches = [&](Vector2 expected) {
        viewport.prepare_authoring_frame();
        const auto actual = viewport.inspector_bone_tip(bone_id);
        if (!actual || std::hypot(actual->x - expected.x, actual->y - expected.y) > 1e-9) {
            qWarning() << "Driven slider bone tip expected" << expected.x << expected.y
                       << "actual" << bool(actual) << actual.value_or(Vector2{}).x << actual.value_or(Vector2{}).y;
            return false;
        }
        return true;
    };
    // The two response curves add (slider + 3) / 6 to independent keyed X/Y tracks.
    // The horizontal bone adds another two units to the displayed tip X.
    const auto pose_revision = project.revision();
    const auto pose_history = project.history_usage();
    if (!pose_matches({12.25, 20.25}) ||
        !animate_with_slider(750, 1.5, false) || !pose_matches({12.25, 20.25}) ||
        !animate_with_slider(750, 1.5, true) || !pose_matches({12.75, 20.75}) ||
        project.object(pose_clip_id) != original_pose_clip || project.revision() != pose_revision ||
        project.history_usage().undo_entries != pose_history.undo_entries ||
        project.history_usage().redo_entries != pose_history.redo_entries) return fail(__LINE__);
    key_edited->click();
    if (project.object(pose_clip_id) != keyed_pose_clip || project.revision() != pose_revision + 1 ||
        project.history_usage().undo_entries != pose_history.undo_entries + 1 ||
        !pose_matches({12.75, 20.75}) || !registry.invoke("history.undo") ||
        project.object(pose_clip_id) != original_pose_clip || !pose_matches({12.25, 20.25}) ||
        !registry.invoke("history.redo") || project.object(pose_clip_id) != keyed_pose_clip ||
        !pose_matches({12.75, 20.75}) ||
        !animation.exercise_ffd_reopened_clip(pose_clip_id, 24000) || !pose_matches({14.5, 22.5}) ||
        project.object(bone_id) != bone_setup || project.object(x_id) != x_setup ||
        project.object(x_drive->id) != x_drive || project.object(y_drive->id) != y_drive) return fail(__LINE__);

#ifdef FOUNDATION_VIEWPORT_FORMAT
    QTemporaryDir saved;
    if (!saved.isValid()) return fail(__LINE__);
    const auto path = saved.filePath("controls.dynamo").toStdU16String();
    const std::filesystem::path file(path);
    if (!ProjectFormat::save(project, file)) return fail(__LINE__);
    const auto reopened = ProjectFormat::load(file);
    if (!reopened || (*reopened)->dirty() || (*reopened)->history_usage().undo_entries != 0 ||
        (*reopened)->history_usage().redo_entries != 0 || (*reopened)->object(drive_id) != expected_drive ||
        (*reopened)->object(discrete_drive_id) != discrete_drive ||
        (*reopened)->object(pair_clip_id) != keyed_pair ||
        (*reopened)->object(pose_clip_id) != keyed_pose_clip || (*reopened)->object(bone_id) != bone_setup ||
        (*reopened)->object(x_drive->id) != x_drive || (*reopened)->object(y_drive->id) != y_drive || !evaluated_control(**reopened, driven))
        return fail(__LINE__);
    const auto before_reopen = ProjectFormat::encode(project);
    const auto after_reopen = ProjectFormat::encode(**reopened);
    if (!before_reopen || !after_reopen || *before_reopen != *after_reopen) return fail(__LINE__);
    qInfo("Native Driven Parameters target selection, fan-out, fan-in, cycle rejection and curve preview verified");
    qInfo("Native Driven Parameters bypass, removal, invalid target diagnostics and persistence verified");
#endif
    qInfo("Native scalar slider preview, additive two-channel pose, keying and history verified");
    qInfo("Native Rig Controls dock creation, metadata, cancellation and atomic history verified");
    return true;
}

void register_mesh_editor(QMainWindow& window, Viewport& viewport, AnimationPanel& animation, input::ActionRegistry& registry,
                          DeformInspector inspector) {
    auto* menu = window.menuBar()->addMenu(QStringLiteral("Mesh"));
    menu->setObjectName(QStringLiteral("dynamo.mesh-menu"));
    const auto action = [&](QString id, QString label, auto accepts, auto handler) {
        registry.menu(*menu, {std::move(id), std::move(label), "Mesh", {}, input::InputContext::global,
                              false, false, [&viewport, handler](input::Trigger) {
            auto& project = viewport.document();
            if (const auto selected = project.object(viewport.selected_object()))
                handler(*selected, EditContext{project.id(), project.revision()});
        }, [&viewport, accepts] {
            const auto row = viewport.document().object(viewport.selected_object());
            return row && accepts(row->rig);
        }, input::EditorMode::setup});
    };
    registry.menu(*menu, {"mesh.edit_deformation", "Edit Deformation Properties", "Mesh", {},
        input::InputContext::global, false, false, [&viewport, &registry, inspector](input::Trigger) {
            const auto selected = viewport.document().object(viewport.selected_object());
            if (!selected)
                return;
            if (std::holds_alternative<ControlDefinition>(selected->rig))
                static_cast<void>(registry.invoke(registry.mode() == input::EditorMode::animate ? "rig.animate_control"
                                                                                                : "rig.edit_control"));
            else inspector.properties();
        }, [&viewport, &registry] {
            const auto row = viewport.document().object(viewport.selected_object());
            return row && (std::holds_alternative<WarpDefinition>(row->rig) ||
                           std::holds_alternative<WarpPointDefinition>(row->rig) ||
                           std::holds_alternative<FfdVertexDefinition>(row->rig) ||
                           // A driven parameter belongs to the rig, so only setup edits it.
                           (std::holds_alternative<DriveDefinition>(row->rig) && !viewport.authoring_pose() &&
                            registry.mode() != input::EditorMode::animate) ||
                           std::holds_alternative<StackStrengthDefinition>(row->rig) ||
                           std::holds_alternative<ControlDefinition>(row->rig));
        }});
    registry.menu(*menu, {"mesh.edit_warp_lattice", "Edit Warp Lattice in Viewport", "Mesh", {},
        input::InputContext::global, false, false, [&registry](input::Trigger) {
            static_cast<void>(registry.invoke(QStringLiteral("mesh.viewport_warp")));
        }, [&registry] { return registry.available(QStringLiteral("mesh.viewport_warp")); }});
    registry.menu(*menu, {"mesh.inspect_warp_lattice", "Warp Point Values", "Mesh", {},
        input::InputContext::global, false, false, [inspector](input::Trigger) { inspector.warp_point(); }, [&viewport] {
            const auto row = viewport.document().object(viewport.selected_object());
            return row && viewport.selected_objects().size() == 1 && std::holds_alternative<WarpDefinition>(row->rig);
        }});
    const auto warp_parent = [&viewport]() -> std::optional<ObjectRecord> {
        const auto& project = viewport.document();
        auto parent = project.object(viewport.selected_object());
        if (!parent) return std::nullopt;
        if (const auto* attachment = std::get_if<MeshAttachmentDefinition>(&parent->rig))
            parent = project.object(attachment->mesh);
        if (!parent || (!std::holds_alternative<MeshDefinition>(parent->rig) &&
                        !std::holds_alternative<WarpDefinition>(parent->rig))) return std::nullopt;
        const auto actor = project.object(viewport.previewed_character());
        if (const auto* link = actor ? std::get_if<CharacterDefinition>(&actor->rig) : nullptr) {
            auto owner = parent;
            while (owner && std::holds_alternative<WarpDefinition>(owner->rig))
                owner = project.object(owner->parent);
            if (link->external || !owner || owner->parent != link->skeleton) return std::nullopt;
        }
        return parent;
    };
    registry.menu(*menu, {"mesh.create_warp", "Add Warp", "Mesh", {}, input::InputContext::global,
        false, false, [&window, &viewport, warp_parent, inspector](input::Trigger) {
            const auto parent = warp_parent();
            if (!parent) return;
            WarpGrid grid{{-64, -64}, {64, 64}, 3, 3};
            if (const auto* mesh = std::get_if<MeshDefinition>(&parent->rig)) {
                BoundingBox2D bounds;
                for (const auto& vertex : mesh->vertices)
                    bounds.expand(vertex.position);
                grid.minimum = bounds.minimum;
                grid.maximum = bounds.maximum;
            } else {
                grid = std::get<WarpDefinition>(parent->rig).grid;
            }
            const auto& project = viewport.document();
            if (apply_property(window, viewport, CreateObject{"Warp", parent->id, {}, {}, WarpDefinition{grid}},
                               {project.id(), project.revision()}))
                inspector.properties();
        }, [warp_parent] { return warp_parent().has_value(); }, input::EditorMode::setup});
    action("mesh.warp_targets", "Warp Targets", [](const RigDefinition& rig) {
        return std::holds_alternative<WarpDefinition>(rig);
    }, [inspector](const auto&, EditContext) { inspector.warp_targets(); });
    action("mesh.create_warp_point", "Add Warp Control Point", [](const RigDefinition& rig) {
        return std::holds_alternative<WarpDefinition>(rig);
    }, [inspector](const auto&, EditContext) { inspector.warp_point(); });
    action("mesh.edit_stack", "Deformer Order", [](const RigDefinition& rig) {
        return std::holds_alternative<MeshDefinition>(rig) || std::holds_alternative<MeshAttachmentDefinition>(rig);
    }, [inspector](const auto&, EditContext) { inspector.stack(); });
    auto* stage_controls = menu->addAction(QStringLiteral("Edit Selected Stage Controls in Viewport"));
    registry.bind(*stage_controls, QStringLiteral("mesh.stack_viewport_controls"));
    auto* stage_preview = menu->addAction(QStringLiteral("Toggle Selected Stage Result in Viewport"));
    registry.bind(*stage_preview, QStringLiteral("mesh.stack_preview"));
    const auto mesh_selected = [&viewport] {
        const auto row = viewport.document().object(viewport.selected_object());
        return row && viewport.selected_objects().size() == 1 &&
            (std::holds_alternative<MeshDefinition>(row->rig) || std::holds_alternative<MeshAttachmentDefinition>(row->rig));
    };
    auto* stack_dock = new DeformerStackDock(window, viewport, registry);
    registry.menu(*menu, {"mesh.show_stack", "Deformer Stack", "Views", {}, input::InputContext::global,
        false, false, [stack_dock](input::Trigger) { stack_dock->show(); stack_dock->raise(); }});
    registry.menu(*menu, {"mesh.inspect_stages", "Deformation Stage Values", "Mesh", {},
        input::InputContext::global, false, false, [inspector](input::Trigger) { inspector.vertex(true); }, mesh_selected});
    action("mesh.bind_stack_strength", "Animate Stage Strength", [](const RigDefinition& rig) {
        return std::holds_alternative<MeshDefinition>(rig) || std::holds_alternative<MeshAttachmentDefinition>(rig);
    }, [inspector](const auto&, EditContext) { inspector.bind_strength(); });
    action("mesh.create_drive", "Add Driven Parameter…", [](const RigDefinition& rig) {
        const auto* control = std::get_if<ControlDefinition>(&rig); return control && control->minimum != control->maximum;
    }, [&window, &viewport, &registry](const auto& selected, EditContext context) {
        const auto control = std::get_if<ControlDefinition>(&selected.rig);
        if (!control || control->minimum == control->maximum || control_owner(viewport, true) != selected.parent) return;
        const auto session = viewport.project_session();
        const auto character = viewport.previewed_character();
        PropertyDialog fields(window, QStringLiteral("New Driven Parameter"));
        std::vector<std::pair<ObjectId, AnimationChannel>> properties;
        QStringList names;
        const auto add = [&](const ObjectRecord& target, AnimationChannel property, QString label) {
            properties.emplace_back(target.id, property);
            names.push_back(QStringLiteral("%1 · %2").arg(QString::fromStdString(target.name), label));
        };
        auto& project = viewport.document();
        for (const auto id : project.traversal()) {
            const auto target = project.object(id);
            if (!target || target->id == selected.id) continue;
            auto owner = target;
            while (owner && !std::holds_alternative<SkeletonDefinition>(owner->rig))
                owner = project.object(owner->parent);
            if (!owner || owner->id != selected.parent) continue;
            for (unsigned index = 0; index <= static_cast<unsigned>(AnimationChannel::stack_strength); ++index) {
                const auto channel = static_cast<AnimationChannel>(index);
                if (animation_target_matches(channel, target->rig))
                    add(*target, channel, QString::fromLatin1(animation_channel_info(channel).label));
            }
        }
        if (properties.empty()) return;
        auto* target_choice = fields.options("Target", names, 0);
        target_choice->setObjectName("drive.target");
        auto* first = fields.number("Output at minimum", 0);
        auto* last = fields.number("Output at maximum", 1);
        first->setObjectName("drive.output-min");
        last->setObjectName("drive.output-max");
        if (fields.accept() && viewport.project_session() == session && viewport.previewed_character() == character &&
            viewport.document().revision() == context.revision && viewport.selected_object() == selected.id &&
            registry.mode() == input::EditorMode::setup && control_owner(viewport, true) == selected.parent) {
            const auto [target, property] = properties[static_cast<std::size_t>(target_choice->currentIndex())];
            DriveDefinition drive{selected.id, target, property,
                                  {{control->minimum, first->value()}, {control->maximum, last->value()}}};
            using enum AnimationChannel;
            if (property == attachment || property == ik_bend || property == draw_order) {
                drive.combination = DriveCombination::override_value;
                drive.interpolation = ResponseInterpolation::stepped;
            }
            if (property == attachment) {
                std::set<std::string> keys{""};
                for (const auto neighbor : project.children(selected.parent)) {
                    const auto candidate = project.object(neighbor);
                    if (const auto* skin = candidate ? std::get_if<SkinDefinition>(&candidate->rig) : nullptr)
                        for (const auto& entry : skin->entries)
                            if (entry.slot == target)
                                keys.insert(entry.key);
                }
                drive.attachment_choices.assign(keys.begin(), keys.end());
            }
            apply_property(window, viewport, CreateObject{"Driven Parameter", selected.parent, {}, {}, std::move(drive)}, context);
        }
    });
    for (const auto& [id, label, button, edit] : std::array{
             std::tuple{"mesh.create_rig_control", "Add Rig Control…", "rig.controls.add", false},
             std::tuple{"rig.edit_control", "Edit Rig Control…", "rig.controls.edit", true}}) {
        auto* menu_action = registry.menu(*menu, {id, label, edit ? "Rig" : "Mesh", {}, input::InputContext::global,
            false, false, [&window, &viewport, &registry, edit](input::Trigger) {
                author_control(window, viewport, registry, edit);
            }, [&viewport, edit] { return control_owner(viewport, edit).has_value(); }, input::EditorMode::setup});
        if (auto* control_button = window.findChild<QToolButton*>(QString::fromLatin1(button)))
            control_button->setDefaultAction(menu_action);
    }
    const auto animated_control_target = [&viewport, &animation]() -> std::optional<ObjectRecord> {
        if (viewport.selected_objects().size() != 1 ||
            !animation.can_edit_inspector_channel(viewport.selected_object(), AnimationChannel::control_value))
            return {};
        const auto record = viewport.document().object(viewport.selected_object());
        if (!record || !std::holds_alternative<ControlDefinition>(record->rig)) return {};
        const auto actor = viewport.document().object(viewport.previewed_character());
        const auto* link = actor ? std::get_if<CharacterDefinition>(&actor->rig) : nullptr;
        if (link && (link->external || link->skeleton != record->parent)) return {};
        return record;
    };
    auto* reset = registry.menu(*menu, {"rig.reset_control", "Reset Rig Control to Setup", "Rig", {},
        input::InputContext::global, false, false, [&animation, animated_control_target](input::Trigger) {
            const auto record = animated_control_target();
            if (!record) return;
            const auto setup = std::get<ControlDefinition>(record->rig).value;
            if (animation.deformation_value(record->id, AnimationChannel::control_value, setup) == setup) return;
            animation.pause_deformation_playback();
            const std::array values{AnimationPreviewValue{record->id, AnimationChannel::control_value, setup}};
            animation.stage_inspector_values(values, true);
        }, [animated_control_target] { return animated_control_target().has_value(); }, input::EditorMode::animate});
    if (auto* button = window.findChild<QToolButton*>("rig.controls.reset")) {
        button->setDefaultAction(reset);
        button->setText("Reset to Setup");
    }
    auto* animate_value = registry.menu(*menu, {"rig.animate_control", "Animate Rig Control Value…", "Rig", {},
        input::InputContext::global, false, false,
        [&window, &viewport, &animation, animated_control_target](input::Trigger) {
            const auto record = animated_control_target();
            if (!record) return;
            animation.pause_deformation_playback();
            const auto session = viewport.project_session();
            const auto revision = viewport.document().revision();
            const auto character = viewport.previewed_character();
            const auto clip = animation.hierarchy_clip();
            const auto tick = viewport.authoring_tick();
            const auto& control = std::get<ControlDefinition>(record->rig);
            const auto current = animation.deformation_value(record->id, AnimationChannel::control_value, control.value);
            PropertyDialog fields(window, QStringLiteral("Animate Rig Control"));
            QCheckBox* toggle = nullptr;
            QDoubleSpinBox* number = nullptr;
            if (control.kind == ControlValueKind::boolean) {
                toggle = fields.check("Value", current >= 0.5);
                toggle->setObjectName("rig.controls.animated-boolean");
            } else {
                const auto low = control.clamp ? control.minimum : std::min(-1e6, current);
                const auto high = control.clamp ? control.maximum : std::max(1e6, current);
                number = fields.number("Value", current, low, high);
                number->setObjectName("rig.controls.animated-value");
                number->setDecimals(control.kind == ControlValueKind::discrete ? 0 : 6);
                if (control.kind == ControlValueKind::scalar && control.clamp && high > low && std::isfinite(high - low)) {
                    auto* slider = new QSlider(Qt::Horizontal);
                    slider->setAccessibleName("Rig control value");
                    slider->setObjectName("rig.controls.animated-slider");
                    slider->setRange(0, 1000);
                    const auto sync = [slider, low, high](double value) {
                        const QSignalBlocker blocked(slider);
                        slider->setValue(static_cast<int>(std::lround(std::clamp((value - low) / (high - low), 0.0, 1.0) * 1000)));
                    };
                    sync(number->value());
                    QObject::connect(number, &QDoubleSpinBox::valueChanged, slider, sync);
                    QObject::connect(slider, &QSlider::valueChanged, number, [number, low, high](int value) {
                        number->setValue(std::lerp(low, high, value / 1000.0));
                    });
                    fields.add(slider);
                }
            }
            const auto read = [&] { return toggle ? (toggle->isChecked() ? 1.0 : 0.0) : number->value(); };
            const auto displayed = read();
            if (!fields.accept() || read() == displayed || viewport.project_session() != session ||
                viewport.document().revision() != revision || viewport.previewed_character() != character ||
                animation.hierarchy_clip() != clip || viewport.authoring_tick() != tick ||
                animated_control_target() != record) return;
            const std::array values{AnimationPreviewValue{record->id, AnimationChannel::control_value, read()}};
            animation.stage_inspector_values(values, true);
        }, [animated_control_target] { return animated_control_target().has_value(); }, input::EditorMode::animate});
    if (auto* button = window.findChild<QToolButton*>("rig.controls.animate")) {
        button->setDefaultAction(animate_value);
        button->setText("Animate Value…");
    }
    if (auto* button = window.findChild<QToolButton*>("rig.controls.key")) {
        // Key Edited uses Timeline semantics for all pending edits at this playhead.
        auto* key = new QAction(QStringLiteral("Key Edited"), button);
        key->setToolTip("Key the active clip's pending edits");
        registry.bind(*key, "animation.key_edited");
        button->setDefaultAction(key);
    }
    registry.menu(*menu, {"mesh.from_region", "Create Mesh from Region…", "Mesh", {},
        input::InputContext::global, false, false, [&window, &viewport](input::Trigger) {
            auto& project = viewport.document();
            const auto commands = mesh_from_region(project, viewport.selected_object());
            if (!commands) {
                QMessageBox::warning(&window, QStringLiteral("Create Mesh"), QString::fromStdString(commands.error().detail));
                return;
            }
            const auto created = project.execute(*commands, {project.id(), project.revision()});
            if (!created)
                QMessageBox::warning(&window, QStringLiteral("Create Mesh"), QString::fromStdString(created.error().detail));
            else {
                viewport.select_object(created->created_objects.front());
                viewport.redraw();
            }
        }, [&viewport] {
            const auto row = viewport.document().object(viewport.selected_object());
            return row && std::holds_alternative<RegionDefinition>(row->rig);
        }, input::EditorMode::setup});
    const auto character_mesh = [&viewport]() -> ObjectId {
        const auto character = viewport.document().object(viewport.previewed_character());
        const auto* link = character ? std::get_if<CharacterDefinition>(&character->rig) : nullptr;
        const auto selected = link && viewport.selected_objects().size() == 1
            ? viewport.weight_source_record(viewport.selected_object()) : std::nullopt;
        if (!selected) return {};
        const auto* attachment = std::get_if<MeshAttachmentDefinition>(&selected->rig);
        const auto mesh = attachment ? viewport.weight_source_record(attachment->mesh) : selected;
        return mesh && mesh->parent == link->skeleton && std::holds_alternative<MeshDefinition>(mesh->rig) ? mesh->id
                                                                                                          : ObjectId{};
    };
    const auto character_selected = [&viewport] {
        const auto selected = viewport.document().object(viewport.selected_object());
        return selected && viewport.selected_objects().size() == 1 &&
            std::holds_alternative<CharacterDefinition>(selected->rig);
    };
    registry.menu(*menu, {"mesh.edit_character_weights", "Edit Character Weights", "Mesh", {},
        input::InputContext::global, false, false, [inspector, character_mesh, character_selected](input::Trigger) {
            if (character_selected()) inspector.character_weights();
            else if (const auto mesh = character_mesh()) inspector.paint_character_weights(mesh);
        }, [character_mesh, character_selected] { return character_selected() || character_mesh(); },
        input::EditorMode::setup});
    registry.menu(*menu, {"mesh.edit", "Edit Mesh in Viewport", "Attachments", "Mesh - Edit Mesh",
        input::InputContext::global, false, false, [&registry](input::Trigger) {
            static_cast<void>(registry.invoke(QStringLiteral("mesh.viewport_vertices")));
        }, [&registry] { return registry.available(QStringLiteral("mesh.viewport_vertices")); }});
    for (const auto& [id, label] : std::array{
             std::pair{"ffd.edit_offsets", "Edit FFD Offsets in Viewport"},
             std::pair{"ffd.translate", "FFD Translate"}, std::pair{"ffd.rotate", "FFD Rotate"},
             std::pair{"ffd.scale", "FFD Uniform Scale"}, std::pair{"ffd.scale_x", "FFD Scale World X"},
             std::pair{"ffd.scale_y", "FFD Scale World Y"},
             std::pair{"ffd.clear_offsets", "Clear Selected FFD Offsets"},
             std::pair{"ffd.reset_to_setup", "Reset Selected FFD to Setup"},
             std::pair{"ffd.copy_pose", "Copy FFD Pose"}, std::pair{"ffd.paste_pose", "Paste FFD Pose"},
             std::pair{"ffd.foldover_overlay", "Toggle FFD Foldover Diagnostics"},
             std::pair{"ffd.soft.toggle", "Toggle FFD Soft Selection"},
             std::pair{"ffd.soft.radius", "FFD Soft Selection Radius…"},
             std::pair{"ffd.soft.exponent", "FFD Soft Selection Falloff…"}}) {
        auto* ffd_item = menu->addAction(QString::fromUtf8(label));
        registry.bind(*ffd_item, QString::fromUtf8(id));
    }
    registry.menu(*menu, {"mesh.inspect_geometry", "Mesh Vertex Values", "Mesh", {},
        input::InputContext::global, false, false, [inspector](input::Trigger) { inspector.vertex(false); }, mesh_selected});
    // Setup shows the values of a vertex. Animate moves FFD points in the viewport.
    registry.menu(*menu, {"mesh.show_tools", "Mesh Tools", "Views", "Mesh Tools View",
        input::InputContext::global, false, false, [&viewport, &registry, inspector](input::Trigger) {
            if (registry.mode() != input::EditorMode::animate) inspector.vertex(false);
            else if (!viewport.vertex_tool_active())
                static_cast<void>(registry.invoke("mesh.viewport_vertices"));
        }, [&registry, mesh_selected] {
            return mesh_selected() && (registry.mode() != input::EditorMode::animate ||
                                       registry.available("mesh.viewport_vertices"));
        }});
    auto* weights_dock = new QDockWidget(QStringLiteral("Viewport Weights"), &window);
    weights_dock->setObjectName(QStringLiteral("dynamo.viewport-weights"));
    weights_dock->setTitleBarWidget(new DockTabHeader(window, *weights_dock));
    auto* controls = new QWidget(weights_dock);
    auto* weights_form = new QFormLayout(controls);
    weights_dock->setWidget(controls);
    window.addDockWidget(Qt::RightDockWidgetArea, weights_dock);
    weights_dock->hide();
    auto* influence_list = new QComboBox(controls);
    influence_list->setObjectName(QStringLiteral("weights.influence"));
    auto* lock_influence = new QCheckBox(QStringLiteral("Lock active influence"), controls);
    lock_influence->setObjectName(QStringLiteral("weights.lock"));
    auto* brush_mode = new QComboBox(controls);
    brush_mode->setObjectName(QStringLiteral("weights.mode"));
    brush_mode->addItems({QStringLiteral("Add"), QStringLiteral("Subtract"),
                          QStringLiteral("Replace"), QStringLiteral("Smooth")});
    const auto number = [&](const QString& label, double minimum, double maximum, double initial) {
        auto* field = new QDoubleSpinBox(controls);
        field->setDecimals(4);
        field->setRange(minimum, maximum);
        field->setValue(initial);
        weights_form->addRow(label, field);
        return field;
    };
    weights_form->addRow(QStringLiteral("Active bone"), influence_list);
    weights_form->addRow(lock_influence);
    weights_form->addRow(QStringLiteral("Brush mode"), brush_mode);
    auto* radius = number(QStringLiteral("Radius (px)"), 1, 512, viewport.weight_brush().radius);
    radius->setObjectName(QStringLiteral("weights.radius"));
    auto* strength = number(QStringLiteral("Strength"), 0, 1, viewport.weight_brush().strength);
    strength->setObjectName(QStringLiteral("weights.strength"));
    auto* falloff = number(QStringLiteral("Falloff"), 0.1, 10, viewport.weight_brush().falloff);
    falloff->setObjectName(QStringLiteral("weights.falloff"));
    auto* picking = new QCheckBox(QStringLiteral("Select vertices in viewport"), controls);
    picking->setObjectName(QStringLiteral("weights.select_vertices"));
    weights_form->addRow(picking);
    auto* inspected = new QLabel(controls);
    inspected->setObjectName(QStringLiteral("weights.inspected"));
    weights_form->addRow(QStringLiteral("Selected weight"), inspected);
    auto* numeric = number(QStringLiteral("Set selected weight"), 0, 1, 1);
    numeric->setObjectName(QStringLiteral("weights.numeric"));
    auto* status = new QLabel(controls);
    status->setObjectName(QStringLiteral("weights.status"));
    status->setWordWrap(true);
    const auto command_button = [&](const QString& text, Viewport::WeightAssignment operation) {
        auto* button = new QPushButton(text, controls);
        weights_form->addRow(button);
        QObject::connect(button, &QPushButton::clicked, controls, [&viewport, status, numeric, operation] {
            const auto error = viewport.assign_viewport_weights(operation, numeric->value());
            status->setText(error.isEmpty() ? QStringLiteral("Weights updated.") : error);
        });
        return button;
    };
    auto* assign = command_button(QStringLiteral("Assign Selected"), Viewport::WeightAssignment::numeric);
    assign->setObjectName(QStringLiteral("weights.assign"));
    auto* automatic = command_button(QStringLiteral("Assign to Nearest Bone Start"), Viewport::WeightAssignment::automatic);
    automatic->setObjectName(QStringLiteral("weights.automatic"));
    auto* inherit = command_button(QStringLiteral("Reset to Inherited"), Viewport::WeightAssignment::inherit);
    inherit->setObjectName(QStringLiteral("weights.inherit"));
    weights_form->addRow(status);
    auto* cleanup_toggle = new QCheckBox(QStringLiteral("Weight cleanup"), controls);
    cleanup_toggle->setObjectName(QStringLiteral("weights.cleanup"));
    weights_form->addRow(cleanup_toggle);
    auto* cleanup_panel = new QWidget(controls);
    auto* cleanup_form = new QFormLayout(cleanup_panel);
    cleanup_form->setContentsMargins(0, 0, 0, 0);
    weights_form->addRow(cleanup_panel);
    cleanup_panel->hide();
    auto* prune_enabled = new QCheckBox(QStringLiteral("Prune small influences"), cleanup_panel);
    prune_enabled->setObjectName(QStringLiteral("weights.cleanup.prune"));
    cleanup_form->addRow(prune_enabled);
    auto* threshold = new QDoubleSpinBox(cleanup_panel);
    threshold->setRange(0, 1);
    threshold->setDecimals(6);
    threshold->setSingleStep(0.01);
    threshold->setEnabled(false);
    threshold->setObjectName(QStringLiteral("weights.cleanup.threshold"));
    cleanup_form->addRow(QStringLiteral("Normalized threshold"), threshold);
    auto* limit = new QSpinBox(cleanup_panel);
    limit->setSpecialValueText(QStringLiteral("Unlimited"));
    limit->setRange(0, 0);
    limit->setObjectName(QStringLiteral("weights.cleanup.limit"));
    cleanup_form->addRow(QStringLiteral("Maximum influences"), limit);
    auto* preview_cleanup = new QPushButton(QStringLiteral("Preview Selected"), cleanup_panel);
    preview_cleanup->setObjectName(QStringLiteral("weights.cleanup.preview"));
    auto* apply_cleanup = new QPushButton(QStringLiteral("Apply"), cleanup_panel);
    apply_cleanup->setObjectName(QStringLiteral("weights.cleanup.apply"));
    apply_cleanup->setEnabled(false);
    cleanup_form->addRow(preview_cleanup, apply_cleanup);
    const auto invalidate_cleanup = [&viewport, apply_cleanup, status] {
        viewport.cancel_weight_cleanup();
        apply_cleanup->setEnabled(false);
        status->clear();
    };
    QObject::connect(cleanup_toggle, &QCheckBox::toggled, cleanup_panel,
        [cleanup_panel, invalidate_cleanup](bool enabled) {
            cleanup_panel->setVisible(enabled);
            invalidate_cleanup();
        });
    QObject::connect(prune_enabled, &QCheckBox::toggled, cleanup_panel, [threshold, invalidate_cleanup](bool enabled) {
        threshold->setEnabled(enabled);
        invalidate_cleanup();
    });
    QObject::connect(threshold, &QDoubleSpinBox::valueChanged, cleanup_panel, invalidate_cleanup);
    QObject::connect(limit, &QSpinBox::valueChanged, cleanup_panel, invalidate_cleanup);
    registry.add({"mesh.preview_weight_cleanup", "Preview Selected Weight Cleanup", "Mesh", {},
        input::InputContext::global, false, false,
        [&viewport, status, prune_enabled, threshold, limit, apply_cleanup](input::Trigger) {
            WeightCleanupOptions options;
            if (prune_enabled->isChecked()) options.threshold = threshold->value();
            options.maximum_influences = static_cast<std::size_t>(limit->value());
            status->setText(viewport.stage_weight_cleanup(options));
            apply_cleanup->setEnabled(viewport.weight_cleanup_ready());
        }, [&viewport, cleanup_panel] { return cleanup_panel->isVisible() && viewport.weight_tool_active(); },
        input::EditorMode::setup});
    registry.add({"mesh.apply_weight_cleanup", "Apply Weight Cleanup", "Mesh", {},
        input::InputContext::global, false, false,
        [&viewport, status, apply_cleanup](input::Trigger) {
            const auto error = viewport.apply_weight_cleanup();
            status->setText(error.isEmpty() ? QStringLiteral("Weight cleanup applied.") : error);
            apply_cleanup->setEnabled(false);
        }, [&viewport, cleanup_panel] { return cleanup_panel->isVisible() && viewport.weight_cleanup_ready(); },
        input::EditorMode::setup});
    QObject::connect(preview_cleanup, &QPushButton::clicked, cleanup_panel, [&registry] {
        static_cast<void>(registry.invoke("mesh.preview_weight_cleanup"));
    });
    QObject::connect(apply_cleanup, &QPushButton::clicked, cleanup_panel, [&registry] {
        static_cast<void>(registry.invoke("mesh.apply_weight_cleanup"));
    });
    auto* copy_toggle = new QCheckBox(QStringLiteral("Weight transfer"), controls);
    copy_toggle->setObjectName(QStringLiteral("weights.copy"));
    weights_form->addRow(copy_toggle);
    auto* copy_panel = new QWidget(controls);
    auto* copy_form = new QFormLayout(copy_panel);
    copy_form->setContentsMargins(0, 0, 0, 0);
    weights_form->addRow(copy_panel);
    copy_panel->hide();
    auto* transfer = new QComboBox(copy_panel);
    transfer->setObjectName(QStringLiteral("weights.transfer.method"));
    transfer->addItems({QStringLiteral("Explicit Copy"), QStringLiteral("Projection")});
    copy_form->addRow(QStringLiteral("Method"), transfer);
    const auto projecting = [transfer] { return transfer->currentIndex() == 1; };
    auto* copy_source = new QComboBox(copy_panel);
    copy_source->setObjectName(QStringLiteral("weights.copy.source"));
    copy_source->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    copy_form->addRow(QStringLiteral("Source attachment"), copy_source);
    const auto copy_text = [copy_panel](const QString& label, bool read_only, int lines) {
        auto* field = new QPlainTextEdit(copy_panel);
        field->setObjectName(label);
        field->setReadOnly(read_only);
        field->setLineWrapMode(QPlainTextEdit::NoWrap);
        field->setFixedHeight(lines * field->fontMetrics().lineSpacing() + 12);
        return field;
    };
    auto* source_ids = copy_text(QStringLiteral("weights.copy.source_ids"), true, 2);
    auto* target_ids = copy_text(QStringLiteral("weights.copy.target_ids"), true, 2);
    copy_form->addRow(QStringLiteral("Source vertex IDs"), source_ids);
    copy_form->addRow(QStringLiteral("Selected target IDs"), target_ids);
    auto* mapping = copy_text(QStringLiteral("weights.copy.pairs"), false, 3);
    mapping->setPlaceholderText(QStringLiteral("One source ID = target ID per line"));
    copy_form->addRow(QStringLiteral("Vertex pairs"), mapping);
    auto* copy_status = copy_text(QStringLiteral("weights.copy.status"), true, 4);
    copy_status->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    copy_form->addRow(copy_status);
    auto* preview_copy = new QPushButton(QStringLiteral("Preview Copy"), copy_panel);
    preview_copy->setObjectName(QStringLiteral("weights.copy.preview"));
    auto* apply_copy = new QPushButton(QStringLiteral("Apply Copy"), copy_panel);
    apply_copy->setObjectName(QStringLiteral("weights.copy.apply"));
    apply_copy->setEnabled(false);
    copy_form->addRow(preview_copy, apply_copy);
    const auto source_id = [copy_source] {
        return parse_object_id(copy_source->currentData().toString().toStdString());
    };
    const auto invalidate_copy = [&viewport, apply_copy, copy_status] {
        viewport.cancel_weight_copy();
        apply_copy->setEnabled(false);
        copy_status->clear();
    };
    QObject::connect(mapping, &QPlainTextEdit::textChanged, copy_panel, [projecting, invalidate_copy] {
        if (!projecting()) invalidate_copy();
    });
    QObject::connect(transfer, &QComboBox::currentIndexChanged, copy_panel,
        [copy_form, source_ids, mapping, preview_copy, apply_copy, projecting, invalidate_copy] {
            const bool project = projecting();
            copy_form->setRowVisible(source_ids, !project);
            copy_form->setRowVisible(mapping, !project);
            preview_copy->setText(project ? QStringLiteral("Preview Projection") : QStringLiteral("Preview Copy"));
            apply_copy->setText(project ? QStringLiteral("Apply Projection") : QStringLiteral("Apply Copy"));
            invalidate_copy();
        });
    QObject::connect(copy_source, &QComboBox::currentIndexChanged, copy_panel,
        [&viewport, source_id, source_ids, invalidate_copy] {
            invalidate_copy();
            const auto id = source_id();
            source_ids->setPlainText(id ? viewport.weight_copy_vertex_ids(id) : QString{});
        });
    registry.add({"mesh.preview_weight_copy", "Preview Explicit Weight Copy", "Mesh", {},
        input::InputContext::global, false, false,
        [&viewport, source_id, mapping, copy_status, apply_copy, invalidate_copy](input::Trigger) {
            invalidate_copy();
            std::vector<WeightCopyPair> pairs;
            for (const auto& line : mapping->toPlainText().split(u'\n')) {
                if (line.trimmed().isEmpty()) continue;
                const auto fields = line.split(u'=');
                const auto read = [](const QString& field) {
                    const auto id = parse_object_id(field.trimmed().toStdString());
                    return MeshVertexId{id.scope, id.sequence};
                };
                if (fields.size() != 2 || !read(fields[0]) || !read(fields[1])) {
                    copy_status->setPlainText(QStringLiteral("Enter one source ID = target ID per line."));
                    return;
                }
                pairs.push_back({read(fields[0]), read(fields[1])});
            }
            copy_status->setPlainText(viewport.stage_weight_copy(source_id(), pairs));
            apply_copy->setEnabled(viewport.weight_copy_ready());
        }, [&viewport, copy_panel, projecting] {
            return copy_panel->isVisible() && !projecting() && viewport.weight_tool_active();
        }, input::EditorMode::setup});
    registry.add({"mesh.preview_weight_projection", "Preview Weight Projection", "Mesh", {},
        input::InputContext::global, false, false,
        [&viewport, source_id, copy_status, apply_copy, invalidate_copy](input::Trigger) {
            invalidate_copy();
            copy_status->setPlainText(viewport.stage_weight_projection(source_id()));
            apply_copy->setEnabled(viewport.weight_copy_ready());
        }, [&viewport, copy_panel, projecting] {
            return copy_panel->isVisible() && projecting() && viewport.weight_tool_active();
        }, input::EditorMode::setup});
    const auto apply_transfer = [&viewport, copy_status, apply_copy, projecting](input::Trigger) {
        const auto error = viewport.apply_weight_copy();
        const auto success = projecting() ? QStringLiteral("Weight projection applied.") : QStringLiteral("Weight copy applied.");
        copy_status->setPlainText(error.isEmpty() ? success : error);
        apply_copy->setEnabled(false);
    };
    registry.add({"mesh.apply_weight_copy", "Apply Explicit Weight Copy", "Mesh", {},
        input::InputContext::global, false, false, apply_transfer,
        [&viewport, copy_panel, projecting] {
            return copy_panel->isVisible() && !projecting() && viewport.weight_copy_ready();
        }, input::EditorMode::setup});
    registry.add({"mesh.apply_weight_projection", "Apply Weight Projection", "Mesh", {},
        input::InputContext::global, false, false, apply_transfer,
        [&viewport, copy_panel, projecting] {
            return copy_panel->isVisible() && projecting() && viewport.weight_copy_ready();
        }, input::EditorMode::setup});
    QObject::connect(preview_copy, &QPushButton::clicked, copy_panel, [&registry, projecting] {
        static_cast<void>(registry.invoke(projecting() ? "mesh.preview_weight_projection" : "mesh.preview_weight_copy"));
    });
    QObject::connect(apply_copy, &QPushButton::clicked, copy_panel, [&registry, projecting] {
        static_cast<void>(registry.invoke(projecting() ? "mesh.apply_weight_projection" : "mesh.apply_weight_copy"));
    });
    using CopyContext = std::tuple<std::uint64_t, Revision, ObjectId, ObjectId>;
    auto copy_context = std::make_shared<std::optional<CopyContext>>();
    const auto refresh_copy = [&viewport, copy_panel, source_id, copy_source, source_ids, target_ids,
                               mapping, copy_context, apply_copy, copy_status, projecting](const Viewport::WeightTarget* target) {
        if (!copy_panel->isVisible()) return;
        const bool ready = viewport.weight_copy_ready();
        if (!ready && apply_copy->isEnabled()) {
            apply_copy->setEnabled(false);
            copy_status->setPlainText(projecting() ? QStringLiteral("Weight projection context changed. Preview again.")
                                                   : QStringLiteral("Weight copy context changed. Preview again."));
        }
        if (!target) {
            apply_copy->setEnabled(false);
            return;
        }
        const CopyContext context{viewport.project_session(), viewport.document().revision(),
                                  target->attachment, target->character};
        if (*copy_context != context) {
            const auto previous_id = source_id();
            const QSignalBlocker blocker(copy_source);
            copy_source->clear();
            copy_source->addItem(QStringLiteral("Choose an attachment"));
            for (const auto& [id, label] : viewport.weight_copy_sources()) {
                copy_source->addItem(label, QString::fromStdString(id_string(id)));
                if (id == previous_id) copy_source->setCurrentIndex(copy_source->count() - 1);
            }
            const auto id = source_id();
            source_ids->setPlainText(id ? viewport.weight_copy_vertex_ids(id) : QString{});
            if (!*copy_context || std::get<0>(**copy_context) != std::get<0>(context) ||
                std::get<2>(**copy_context) != target->attachment ||
                std::get<3>(**copy_context) != target->character || id != previous_id)
                mapping->clear();
            *copy_context = context;
        }
        const auto text = viewport.weight_copy_vertex_ids();
        if (target_ids->toPlainText() != text) target_ids->setPlainText(text);
    };
    QObject::connect(copy_toggle, &QCheckBox::toggled, copy_panel,
        [&viewport, copy_panel, refresh_copy, invalidate_copy](bool enabled) {
            copy_panel->setVisible(enabled);
            invalidate_copy();
            const auto target = viewport.weight_target();
            refresh_copy(target ? &*target : nullptr);
        });
    auto* weld_toggle = new QCheckBox(QStringLiteral("Boundary welding"), controls);
    weld_toggle->setObjectName(QStringLiteral("weights.weld"));
    weights_form->addRow(weld_toggle);
    auto* weld_panel = new QWidget(controls);
    auto* weld_form = new QFormLayout(weld_panel);
    weld_form->setContentsMargins(0, 0, 0, 0);
    weights_form->addRow(weld_panel);
    weld_panel->hide();
    const auto weld_text = [weld_panel](const QString& id, bool read_only, int lines) {
        auto* field = new QPlainTextEdit(weld_panel);
        field->setObjectName(id);
        field->setReadOnly(read_only);
        field->setFixedHeight(lines * field->fontMetrics().lineSpacing() + 12);
        return field;
    };
    auto* weld_ids = weld_text(QStringLiteral("weights.weld.ids"), true, 2);
    weld_ids->setLineWrapMode(QPlainTextEdit::NoWrap);
    weld_form->addRow(QStringLiteral("Boundary IDs"), weld_ids);
    auto* weld_pairs = weld_text(QStringLiteral("weights.weld.pairs"), false, 3);
    weld_pairs->setPlaceholderText(QStringLiteral("One survivor ID = retired ID per line, in chain order"));
    weld_pairs->setLineWrapMode(QPlainTextEdit::NoWrap);
    weld_form->addRow(QStringLiteral("Ordered pairs"), weld_pairs);
    auto* weld_status = weld_text(QStringLiteral("weights.weld.status"), true, 5);
    weld_form->addRow(weld_status);
    auto* weld_buttons = new QWidget(weld_panel);
    auto* weld_buttons_layout = new QHBoxLayout(weld_buttons);
    weld_buttons_layout->setContentsMargins(0, 0, 0, 0);
    const auto weld_button = [&](const QString& id, const QString& label) {
        auto* button = new QPushButton(label, weld_buttons);
        button->setObjectName(id);
        weld_buttons_layout->addWidget(button);
        return button;
    };
    auto* preview_weld = weld_button(QStringLiteral("weights.weld.preview"), QStringLiteral("Preview Weld"));
    auto* apply_weld = weld_button(QStringLiteral("weights.weld.apply"), QStringLiteral("Apply Weld"));
    auto* cancel_weld = weld_button(QStringLiteral("weights.weld.cancel"), QStringLiteral("Cancel"));
    weld_form->addRow(weld_buttons);
    const auto invalidate_weld = [&viewport, weld_status, apply_weld, cancel_weld] {
        viewport.cancel_boundary_weld();
        weld_status->clear();
        apply_weld->setEnabled(false);
        cancel_weld->setEnabled(false);
    };
    invalidate_weld();
    registry.add({"mesh.preview_boundary_weld", "Preview Boundary Weld", "Mesh", {},
        input::InputContext::global, false, false,
        [&viewport, weld_pairs, weld_status, apply_weld, cancel_weld, invalidate_weld](input::Trigger) {
            invalidate_weld();
            std::vector<MeshWeldPair> pairs;
            for (const auto& line : weld_pairs->toPlainText().split(u'\n')) {
                if (line.trimmed().isEmpty()) continue;
                const auto fields = line.split(u'=');
                MeshWeldPair pair;
                if (fields.size() == 2) {
                    const auto survivor = parse_object_id(fields[0].trimmed().toStdString());
                    const auto retired = parse_object_id(fields[1].trimmed().toStdString());
                    pair = {{survivor.scope, survivor.sequence}, {retired.scope, retired.sequence}};
                }
                if (!pair.survivor || !pair.retired) {
                    weld_status->setPlainText(QStringLiteral("Enter one survivor ID = retired ID per line, in chain order."));
                    return;
                }
                pairs.push_back(pair);
            }
            weld_status->setPlainText(viewport.stage_boundary_weld(std::move(pairs)));
            apply_weld->setEnabled(viewport.boundary_weld_ready());
            cancel_weld->setEnabled(viewport.boundary_weld_ready());
        }, [&viewport, weld_panel] { return weld_panel->isVisible() && viewport.weight_tool_active(); },
        input::EditorMode::setup});
    const auto weld_ready = [&viewport, weld_panel] { return weld_panel->isVisible() && viewport.boundary_weld_ready(); };
    registry.add({"mesh.apply_boundary_weld", "Apply Boundary Weld", "Mesh", {},
        input::InputContext::global, false, false,
        [&viewport, weld_status, apply_weld, cancel_weld](input::Trigger) {
            const auto error = viewport.apply_boundary_weld();
            weld_status->setPlainText(error.isEmpty() ? QStringLiteral("Boundary weld applied.") : error);
            apply_weld->setEnabled(false);
            cancel_weld->setEnabled(false);
        }, weld_ready, input::EditorMode::setup});
    registry.add({"mesh.cancel_boundary_weld", "Cancel Boundary Weld", "Mesh", {},
        input::InputContext::global, false, false, [invalidate_weld](input::Trigger) { invalidate_weld(); },
        weld_ready, input::EditorMode::setup});
    for (const auto& [button, action_id] : std::array{
             std::pair{preview_weld, "mesh.preview_boundary_weld"}, std::pair{apply_weld, "mesh.apply_boundary_weld"},
             std::pair{cancel_weld, "mesh.cancel_boundary_weld"}})
        QObject::connect(button, &QPushButton::clicked, weld_panel, [&registry, action_id] {
            static_cast<void>(registry.invoke(action_id));
        });
    QObject::connect(weld_pairs, &QPlainTextEdit::textChanged, weld_panel, invalidate_weld);
    QObject::connect(qApp, &QApplication::focusChanged, weights_dock,
        [weights_dock, &viewport](QWidget* old, QWidget* now) {
            if (old && weights_dock->isAncestorOf(old) && (!now || !weights_dock->isAncestorOf(now)))
                viewport.cancel_boundary_weld();
        });
    using WeldContext = std::tuple<std::uint64_t, ObjectId, ObjectId, Revision>;
    auto weld_context = std::make_shared<std::optional<WeldContext>>();
    auto weld_revision = std::make_shared<Revision>();
    const auto refresh_weld = [&viewport, weld_panel, weld_ids, weld_pairs, weld_status, apply_weld, cancel_weld,
                               weld_context, weld_revision](const Viewport::WeightTarget* target) {
        if (!weld_panel->isVisible()) return;
        if (apply_weld->isEnabled() && !viewport.boundary_weld_ready()) {
            apply_weld->setEnabled(false);
            cancel_weld->setEnabled(false);
            weld_status->setPlainText(QStringLiteral("Boundary weld context changed. Preview again."));
        }
        const WeldContext context{viewport.project_session(), target ? target->attachment : ObjectId{},
                                 target ? target->character : ObjectId{}, target ? target->geometry.topology_revision : 0};
        const auto revision = viewport.document().revision();
        if (*weld_context != context || *weld_revision != revision)
            weld_ids->setPlainText(target ? viewport.boundary_weld_vertex_ids() : QString{});
        if (*weld_context != context) {
            const QSignalBlocker blocked(weld_pairs);
            weld_pairs->clear();
        }
        *weld_context = context;
        *weld_revision = revision;
    };
    QObject::connect(weld_toggle, &QCheckBox::toggled, weld_panel,
        [&viewport, weld_panel, refresh_weld, invalidate_weld](bool shown) {
            weld_panel->setVisible(shown);
            invalidate_weld();
            const auto target = viewport.weight_target();
            refresh_weld(target && viewport.weight_tool_active() ? &*target : nullptr);
        });
    auto ids = std::make_shared<std::vector<ObjectId>>();
    const auto apply_brush = [&viewport, ids, influence_list, brush_mode, radius, strength, falloff](bool lock) {
        const auto index = influence_list->currentIndex();
        if (index < 0 || static_cast<std::size_t>(index) >= ids->size()) return;
        const auto bone = (*ids)[static_cast<std::size_t>(index)];
        auto brush = viewport.weight_brush();
        brush.radius = radius->value();
        brush.strength = strength->value();
        brush.falloff = falloff->value();
        brush.mode = static_cast<WeightPaintMode>(brush_mode->currentIndex());
        std::erase(brush.locked, bone);
        if (lock) brush.locked.push_back(bone);
        viewport.configure_weight_brush(std::move(brush), bone);
    };
    QObject::connect(lock_influence, &QCheckBox::toggled, controls, apply_brush);
    QObject::connect(influence_list, &QComboBox::currentIndexChanged, controls,
        [&viewport, ids, lock_influence, apply_brush](int index) {
            if (index < 0 || static_cast<std::size_t>(index) >= ids->size()) return;
            const auto id = (*ids)[static_cast<std::size_t>(index)];
            const auto& locks = viewport.weight_brush().locked;
            const bool locked = std::ranges::find(locks, id) != locks.end();
            const QSignalBlocker signal(lock_influence);
            lock_influence->setChecked(locked);
            apply_brush(locked);
        });
    for (auto* field : {radius, strength, falloff})
        QObject::connect(field, &QDoubleSpinBox::valueChanged, controls,
                        [apply_brush, lock_influence] { apply_brush(lock_influence->isChecked()); });
    QObject::connect(brush_mode, &QComboBox::currentIndexChanged, controls,
                     [apply_brush, lock_influence] { apply_brush(lock_influence->isChecked()); });
    QObject::connect(picking, &QCheckBox::toggled, controls, [&viewport](bool enabled) {
        viewport.select_weight_vertices(enabled);
    });
    const auto refresh_weights = [&viewport, &registry, controls, ids, influence_list, brush_mode, lock_influence,
                                  picking, inspected, assign, automatic, inherit, limit, apply_cleanup, status, refresh_copy,
                                  refresh_weld] {
        const auto target = viewport.weight_target();
        const bool active = target && viewport.weight_tool_active() && registry.mode() == input::EditorMode::setup;
        refresh_copy(active ? &*target : nullptr);
        refresh_weld(active ? &*target : nullptr);
        controls->setEnabled(active);
        if (apply_cleanup->isEnabled() && !viewport.weight_cleanup_ready()) {
            apply_cleanup->setEnabled(false);
            status->setText(QStringLiteral("Weight cleanup context changed. Preview again."));
        }
        if (!active) return;
        limit->setMaximum(static_cast<int>(std::min<std::size_t>(target->geometry.bones.size(),
                                                                std::numeric_limits<int>::max())));
        std::vector<ObjectId> bones;
        for (const auto& bind : target->geometry.bones) bones.push_back(bind.id);
        const QSignalBlocker influence_blocker(influence_list), mode_blocker(brush_mode),
            lock_blocker(lock_influence), picking_blocker(picking);
        if (*ids != bones) {
            influence_list->clear();
            *ids = std::move(bones);
            for (const auto id : *ids) influence_list->addItem(viewport.weight_influence_name(id));
        }
        const auto current = std::ranges::find(*ids, viewport.weight_bone());
        const auto index = current == ids->end() ? (ids->empty() ? -1 : 0) : static_cast<int>(current - ids->begin());
        influence_list->setCurrentIndex(index);
        if (current == ids->end() && index >= 0)
            viewport.configure_weight_brush(viewport.weight_brush(), ids->front());
        const auto& brush = viewport.weight_brush();
        brush_mode->setCurrentIndex(static_cast<int>(brush.mode));
        lock_influence->setChecked(std::ranges::find(brush.locked, viewport.weight_bone()) != brush.locked.end());
        picking->setChecked(viewport.weight_vertex_selection());
        inspected->setText(viewport.inspect_weight_selection());
        assign->setEnabled(index >= 0);
        automatic->setEnabled(index >= 0);
        inherit->setVisible(bool(target->character));
    };
    auto* refresh_timer = new QTimer(weights_dock);
    refresh_timer->setInterval(150);
    QObject::connect(refresh_timer, &QTimer::timeout, controls, refresh_weights);
    QObject::connect(weights_dock, &QDockWidget::visibilityChanged, controls,
        [refresh_timer, refresh_weights, invalidate_cleanup, invalidate_copy, invalidate_weld](bool shown) {
        if (shown) {
            refresh_weights();
            refresh_timer->start();
        } else {
            refresh_timer->stop();
            invalidate_cleanup();
            invalidate_copy();
            invalidate_weld();
        }
    });
    registry.menu(*menu, {"mesh.show_weights", "Weights", "Views", "Weights View",
        input::InputContext::global, false, false, [&viewport, &registry, weights_dock](input::Trigger) {
            if (viewport.weight_tool_active() || registry.invoke("tool.weights")) weights_dock->show();
        }, [&viewport, &registry] {
            return viewport.weight_tool_active() || registry.available("tool.weights");
        }, input::EditorMode::setup});
    // The window places the bar between the viewport and its tools.
    auto* fix_bar = new WeightFixBar(&window, viewport, [&viewport, &registry] {
        return registry.available("tool.weights") && registry.invoke("tool.weights") && viewport.weight_tool_active();
    });
    const auto open_fix = [weights_dock, fix_bar](WeightFixBar::Fix fix) {
        // The panel previews the same weights, so only one of them stays open.
        weights_dock->hide();
        fix_bar->open(fix);
    };
    registry.add({"mesh.bind_bones", "Bind Bones to Mesh…", "Mesh", {}, input::InputContext::global, false, false,
        [open_fix](input::Trigger) { open_fix(WeightFixBar::Fix::bind); }, {}, input::EditorMode::setup});
    registry.add({"mesh.auto_weights", "Automatic Weights…", "Mesh", {}, input::InputContext::global, false, false,
        [open_fix](input::Trigger) { open_fix(WeightFixBar::Fix::automatic); }, {}, input::EditorMode::setup});
    registry.add({"mesh.clean_weights", "Clean Up Weights…", "Mesh", {}, input::InputContext::global, false, false,
        [open_fix](input::Trigger) { open_fix(WeightFixBar::Fix::clean); }, {}, input::EditorMode::setup});
    registry.add({"mesh.copy_weights", "Copy Weights from Image…", "Mesh", {}, input::InputContext::global, false, false,
        [open_fix](input::Trigger) { open_fix(WeightFixBar::Fix::copy); }, {}, input::EditorMode::setup});
    QObject::connect(weights_dock, &QDockWidget::visibilityChanged, fix_bar, [fix_bar](bool shown) {
        if (shown) fix_bar->cancel();
    });
    auto* trace_bar = new ImageTraceBar(&window, viewport);
    auto* uv_panel = new UvPanel(&window, viewport);
    viewport.on_uv_edit([uv_panel](const QString& help, QWidget* canvas, std::function<void()> apply, std::function<void()> refuse) {
        uv_panel->open(help, canvas, std::move(apply), std::move(refuse));
    });
    viewport.on_image_trace([trace_bar](bool hull) { trace_bar->open(hull); });
    static constexpr const char* mesh_root[] = {"mesh.edit", "mesh.edit_character_weights"};
    static constexpr const char* geometry[] = {
        "mesh.from_region", nullptr,
        "mesh.inspect_geometry", nullptr,
        "mesh.show_weights", "mesh.show_tools"};
    static constexpr const char* deformation[] = {
        "mesh.edit_deformation", "mesh.edit_stack", nullptr,
        "mesh.inspect_stages", nullptr,
        "mesh.stack_viewport_controls", "mesh.stack_preview", nullptr,
        "mesh.show_stack", "mesh.bind_stack_strength", nullptr,
        "mesh.create_drive", "mesh.create_rig_control", "rig.edit_control", nullptr,
        "rig.reset_control", "rig.animate_control"};
    static constexpr const char* warp[] = {
        "mesh.create_warp", "mesh.warp_targets", "mesh.create_warp_point", "mesh.edit_warp_lattice", nullptr,
        "mesh.inspect_warp_lattice"};
    static constexpr const char* ffd[] = {
        "ffd.edit_offsets", "ffd.translate", "ffd.rotate", "ffd.scale", "ffd.scale_x", "ffd.scale_y", nullptr,
        "ffd.copy_pose", "ffd.paste_pose", "ffd.clear_offsets", "ffd.reset_to_setup", nullptr,
        "ffd.soft.toggle", "ffd.soft.radius", "ffd.soft.exponent", "ffd.foldover_overlay"};
    const std::array sections{
        ui::MenuSection{"Geometry", "dynamo.mesh-menu.geometry", geometry},
        ui::MenuSection{"Deformation and Controls", "dynamo.mesh-menu.deformation", deformation},
        ui::MenuSection{"Warp", "dynamo.mesh-menu.warp", warp},
        ui::MenuSection{"FFD", "dynamo.mesh-menu.ffd", ffd}};
    ui::organize_menu(*menu, std::span{mesh_root}, std::span{sections});

}

} // namespace foundation
