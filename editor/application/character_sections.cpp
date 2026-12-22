#include "character_sections.hpp"

#include "ordered_list.hpp"
#include "property_rows.hpp"

#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

namespace foundation::inspector {
namespace {

QString item_name(const ObjectRecord& record) {
    return QStringLiteral("%1 [%2]").arg(QString::fromStdString(record.name)).arg(record.id.sequence);
}

const ObjectRecord* find_record(const std::vector<ObjectRecord>& records, ObjectId id) {
    const auto found = std::ranges::find(records, id, &ObjectRecord::id);
    return found == records.end() ? nullptr : &*found;
}

QString changes(std::initializer_list<std::pair<const char*, bool>> parts) {
    QStringList names;
    for (const auto& [name, changed] : parts)
        if (changed) names.append(QString::fromLatin1(name));
    return names.isEmpty() ? QStringLiteral("no change yet") : names.join(", ");
}

/// Fills a list with the changed records in rig order and keeps the current entry.
template <class Overrides, class Describe>
void fill(OrderedList& list, const std::vector<ObjectRecord>& records, const Overrides& overrides, ObjectId& added,
          ObjectId& current, Describe describe) {
    std::vector<OrderedList::Entry> choices, items;
    if (overrides.contains(added) || !find_record(records, added)) added = {};
    for (const auto& record : records) {
        choices.emplace_back(item_name(record), record.id);
        const auto found = overrides.find(record.id);
        if (found == overrides.end() && record.id != added) continue;
        const auto value = found == overrides.end() ? typename Overrides::mapped_type{} : found->second;
        items.emplace_back(item_name(record) + QStringLiteral(" · ") + describe(value), record.id);
    }
    const auto row = std::ranges::find(items, Value{current}, &OrderedList::Entry::second);
    const auto index = row == items.end() ? 0 : static_cast<int>(row - items.begin());
    current = items.empty() ? ObjectId{} : std::get<ObjectId>(items[static_cast<std::size_t>(index)].second);
    list.set(std::move(choices), std::move(items));
    const QSignalBlocker blocked(list.list());
    if (list.list().count() > 0) list.list().setCurrentRow(index);
    list.refresh_buttons();
}

} // namespace

CharacterSections::CharacterSections(Callbacks callbacks, QWidget* parent)
    : QWidget(parent), callbacks_(std::move(callbacks)) {
    setObjectName("dynamo.inspector.character");
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(4);
    unavailable_ = new QLabel(this);
    unavailable_->setWordWrap(true);
    unavailable_->setTextFormat(Qt::PlainText);
    show_ = new QPushButton("Show character", this);
    show_->setObjectName("dynamo.inspector.character.show");
    show_->setFocusPolicy(Qt::StrongFocus);
    connect(show_, &QPushButton::clicked, this, [this] { callbacks_.show_character(); });
    column->addWidget(unavailable_);
    column->addWidget(show_);
    sections_ = new QWidget(this);
    auto* sections = new QVBoxLayout(sections_);
    sections->setContentsMargins(0, 0, 0, 0);
    sections->setSpacing(4);
    column->addWidget(sections_);
    problem_ = new QLabel(this);
    problem_->setObjectName("dynamo.inspector.character.problem");
    problem_->setWordWrap(true);
    problem_->setTextFormat(Qt::PlainText);
    problem_->hide();
    column->addWidget(problem_);

    skin_section_ = section("Character", "character");
    skin_ = choice(*skin_section_.body, "skin", "Skin of this character");
    skin_section_.form->addRow("Skin", skin_);
    connect(skin_, &QComboBox::activated, this, [this](int index) {
        if (!view_ || index < 0) return;
        auto next = view_->link;
        next.skin = index == 0 ? ObjectId{} : view_->skins.at(static_cast<std::size_t>(index) - 1).id;
        commit(std::move(next));
    });
    build_images();
    build_meshes();
    build_bones();
    build_weights();

    for (auto* list : {images_, bones_}) list->show();
    const auto list_controls = [](OrderedList& list) {
        return std::vector<QWidget*>{list.findChild<QToolButton*>({}, Qt::FindDirectChildrenOnly), &list.list(),
                                     &list.add(), &list.remove()};
    };
    order_ = {show_, skin_section_.toggle, skin_};
    const auto append = [this](const std::vector<QWidget*>& widgets) {
        order_.insert(order_.end(), widgets.begin(), widgets.end());
    };
    append(list_controls(*images_));
    append({asset_, offset_x_, offset_y_, offset_reset_, mesh_section_.toggle, mapping_, mesh_, assign_});
    append(list_controls(*bones_));
    append({length_, length_reset_, position_x_, position_y_, position_reset_, weight_section_.toggle, weighted_,
            paint_, weights_reset_});
    for (std::size_t i = 1; i < order_.size(); ++i) setTabOrder(order_[i - 1], order_[i]);
    hide();
}

CharacterSections::Section CharacterSections::section(const char* title, const char* name) {
    Section result;
    result.body = new QWidget(sections_);
    result.toggle = section_toggle(QString::fromLatin1(title), *result.body, *sections_);
    result.toggle->setObjectName(objectName() + "." + QString::fromLatin1(name) + ".toggle");
    result.form = new QFormLayout(result.body);
    result.form->setContentsMargins(12, 0, 0, 2);
    result.form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    sections_->layout()->addWidget(result.toggle);
    sections_->layout()->addWidget(result.body);
    return result;
}

QComboBox* CharacterSections::choice(QWidget& parent, const char* name, const char* label) {
    auto* combo = new QComboBox(&parent);
    combo->setObjectName(objectName() + "." + QString::fromLatin1(name));
    combo->setAccessibleName(QString::fromLatin1(label));
    combo->setFocusPolicy(Qt::StrongFocus);
    // Long names must not widen the panel.
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    combo->setMinimumContentsLength(8);
    combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    guard_wheel(*combo);
    return combo;
}

PropertySpinBox* CharacterSections::number(QWidget& parent, const char* name, const char* label, double minimum,
                                          double maximum) {
    auto* field = new PropertySpinBox(&parent);
    field->setObjectName(objectName() + "." + QString::fromLatin1(name));
    field->setAccessibleName(QString::fromLatin1(label));
    field->setDecimals(10);
    field->setRange(minimum, maximum);
    field->setFocusPolicy(Qt::StrongFocus);
    field->setMinimumWidth(60);
    field->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    guard_wheel(*field);
    return field;
}

QToolButton* CharacterSections::reset(QWidget& parent, const char* name, const char* label) {
    auto* button = new QToolButton(&parent);
    button->setText(QStringLiteral("↺"));
    button->setObjectName(objectName() + "." + QString::fromLatin1(name));
    button->setAccessibleName(QString::fromLatin1(label));
    button->setToolTip(QString::fromLatin1(label));
    button->setFocusPolicy(Qt::StrongFocus);
    return button;
}

void CharacterSections::build_images() {
    images_ = new OrderedList(objectName() + ".images",
        {.title = "Character images", .add = "Change image", .item = "image change",
         .hint = "Images that this character shows differently from its rig. All others follow the rig.",
         .unique = true, .ordered = false},
        [this](std::vector<Value> values) {
            if (!view_) return;
            auto next = view_->link;
            const auto kept = [&](ObjectId id) { return std::ranges::contains(values, Value{id}); };
            for (const auto& value : values)
                if (const auto id = std::get<ObjectId>(value); id != new_image_ && !next.regions.contains(id))
                    image_ = new_image_ = id;
            if (!kept(new_image_)) new_image_ = {};
            std::erase_if(next.regions, [&](const auto& entry) { return !kept(entry.first); });
            if (next == view_->link) show_images();
            else commit(std::move(next));
        }, sections_);
    sections_->layout()->addWidget(images_);
    image_fields_ = new QWidget;
    auto* form = new QFormLayout(image_fields_);
    form->setContentsMargins(0, 0, 0, 0);
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    asset_ = choice(*image_fields_, "image", "Image that this character shows");
    offset_x_ = number(*image_fields_, "offset-x", "Image offset X", -1e9, 1e9);
    offset_y_ = number(*image_fields_, "offset-y", "Image offset Y", -1e9, 1e9);
    offset_reset_ = reset(*image_fields_, "offset-reset", "Use the rig's image position");
    form->addRow("Image", asset_);
    form->addRow("Offset X", offset_x_);
    auto* last = new QHBoxLayout;
    last->addWidget(offset_y_, 1);
    last->addWidget(offset_reset_);
    form->addRow("Offset Y", last);
    images_->append(*image_fields_);
    connect(&images_->list(), &QListWidget::currentRowChanged, this, [this](int row) {
        std::vector<ObjectId> shown;
        if (view_)
            for (const auto& record : view_->attachments)
                if (record.id == new_image_ || view_->link.regions.contains(record.id)) shown.push_back(record.id);
        image_ = row >= 0 && static_cast<std::size_t>(row) < shown.size() ? shown[static_cast<std::size_t>(row)]
                                                                         : ObjectId{};
        show_image();
    });
    connect(asset_, &QComboBox::activated, this, [this](int index) {
        if (!view_ || index < 0) return;
        const auto image = index == 0 ? AssetId{} : view_->images.at(static_cast<std::size_t>(index) - 1).second;
        edit_image([image](CharacterRegionOverride& change) { change.image = image; });
    });
    for (auto* field : {offset_x_, offset_y_})
        connect(field, &QDoubleSpinBox::editingFinished, this, [this, field] {
            if (!field->modified()) return;
            field->clear_modified();
            edit_image([value = field->value(), horizontal = field == offset_x_](CharacterRegionOverride& change) {
                // The offset also holds a rotation and scale, which this field leaves alone.
                auto offset = change.offset.value_or(Transform2D{});
                auto& axis = horizontal ? offset.translation.x : offset.translation.y;
                if (axis == value) return;
                axis = value;
                change.offset = offset;
            });
        });
    connect(offset_reset_, &QToolButton::clicked, this, [this] {
        edit_image([](CharacterRegionOverride& change) { change.offset.reset(); });
    });
}

void CharacterSections::build_meshes() {
    mesh_section_ = section("Character meshes", "meshes");
    mapping_ = choice(*mesh_section_.body, "mapping", "Slot and key that show the mesh");
    mesh_ = choice(*mesh_section_.body, "mesh", "Mesh for this character");
    assign_ = new QPushButton("Assign mesh", mesh_section_.body);
    assign_->setObjectName(objectName() + ".assign");
    assign_->setFocusPolicy(Qt::StrongFocus);
    assign_->setToolTip("Creates a skin variant for this character. Existing meshes and skins stay as they are.");
    mesh_section_.form->addRow("Slot and key", mapping_);
    mesh_section_.form->addRow("Mesh", mesh_);
    mesh_section_.form->addRow(assign_);
    connect(mapping_, &QComboBox::currentIndexChanged, this, [this] { show_mesh_choices(); });
    const auto update = [this] {
        const auto slot = mapping_->currentIndex(), row = mesh_->currentIndex();
        assign_->setEnabled(view_ && slot >= 0 && row >= 0 &&
            view_->mappings.at(static_cast<std::size_t>(slot)).meshes.at(static_cast<std::size_t>(row)).second !=
                view_->mappings.at(static_cast<std::size_t>(slot)).current);
    };
    connect(mesh_, &QComboBox::currentIndexChanged, this, update);
    connect(assign_, &QPushButton::clicked, this, [this] {
        const auto slot = mapping_->currentIndex(), row = mesh_->currentIndex();
        if (!view_ || slot < 0 || row < 0) return;
        const auto mapping = view_->mappings.at(static_cast<std::size_t>(slot));
        callbacks_.assign_mesh(mapping, mapping.meshes.at(static_cast<std::size_t>(row)).second);
    });
}

void CharacterSections::build_bones() {
    bones_ = new OrderedList(objectName() + ".bones",
        {.title = "Character bones", .add = "Change bone", .item = "bone change",
         .hint = "Bones that differ from the rig in this character. All others follow the rig.",
         .unique = true, .ordered = false},
        [this](std::vector<Value> values) {
            if (!view_) return;
            auto next = view_->link;
            const auto kept = [&](ObjectId id) { return std::ranges::contains(values, Value{id}); };
            for (const auto& value : values)
                if (const auto id = std::get<ObjectId>(value); id != new_bone_ && !next.bones.contains(id))
                    bone_ = new_bone_ = id;
            if (!kept(new_bone_)) new_bone_ = {};
            std::erase_if(next.bones, [&](const auto& entry) { return !kept(entry.first); });
            if (next == view_->link) show_bones();
            else commit(std::move(next));
        }, sections_);
    sections_->layout()->addWidget(bones_);
    bone_fields_ = new QWidget;
    auto* form = new QFormLayout(bone_fields_);
    form->setContentsMargins(0, 0, 0, 0);
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    const auto row = [&](const char* label, PropertySpinBox* field, QToolButton* button) {
        auto* line = new QHBoxLayout;
        line->addWidget(field, 1);
        line->addWidget(button);
        form->addRow(QString::fromLatin1(label), line);
    };
    length_ = number(*bone_fields_, "length", "Bone length", 0, 1e6);
    length_reset_ = reset(*bone_fields_, "length-reset", "Use the rig's bone length");
    position_x_ = number(*bone_fields_, "position-x", "Bone position X", -1e6, 1e6);
    position_y_ = number(*bone_fields_, "position-y", "Bone position Y", -1e6, 1e6);
    position_reset_ = reset(*bone_fields_, "position-reset", "Use the rig's bone position");
    row("Length", length_, length_reset_);
    form->addRow("Position X", position_x_);
    row("Position Y", position_y_, position_reset_);
    bone_note_ = new QLabel(bone_fields_);
    bone_note_->setWordWrap(true);
    form->addRow(bone_note_);
    bones_->append(*bone_fields_);
    connect(&bones_->list(), &QListWidget::currentRowChanged, this, [this](int index) {
        std::vector<ObjectId> shown;
        if (view_)
            for (const auto& record : view_->bones)
                if (record.id == new_bone_ || view_->link.bones.contains(record.id)) shown.push_back(record.id);
        bone_ = index >= 0 && static_cast<std::size_t>(index) < shown.size() ? shown[static_cast<std::size_t>(index)]
                                                                            : ObjectId{};
        show_bone();
    });
    connect(length_, &QDoubleSpinBox::editingFinished, this, [this] {
        if (!length_->modified()) return;
        length_->clear_modified();
        const auto* record = current_bone();
        if (!record) return;
        edit_bone([value = length_->value(), inherited = std::get<BoneDefinition>(record->rig).length](
                      CharacterBoneOverride& change) {
            if (change.length.value_or(inherited) != value) change.length = value;
        });
    });
    for (auto* field : {position_x_, position_y_})
        connect(field, &QDoubleSpinBox::editingFinished, this, [this, field] {
            if (!field->modified()) return;
            field->clear_modified();
            const auto* record = current_bone();
            if (!record) return;
            edit_bone([value = field->value(), horizontal = field == position_x_, local = record->local](
                          CharacterBoneOverride& change) {
                auto position = change.translation.value_or(change.setup.value_or(local).translation);
                auto& axis = horizontal ? position.x : position.y;
                if (axis == value) return;
                axis = value;
                change.translation = position;
            });
        });
    connect(length_reset_, &QToolButton::clicked, this, [this] {
        edit_bone([](CharacterBoneOverride& change) { change.length.reset(); });
    });
    connect(position_reset_, &QToolButton::clicked, this, [this] {
        edit_bone([](CharacterBoneOverride& change) { change.translation.reset(); });
    });
}

void CharacterSections::build_weights() {
    weight_section_ = section("Character weights", "weights");
    weighted_ = choice(*weight_section_.body, "weight-mesh", "Mesh whose weights to edit");
    weight_note_ = new QLabel(weight_section_.body);
    weight_note_->setWordWrap(true);
    paint_ = new QPushButton("Paint weights", weight_section_.body);
    paint_->setObjectName(objectName() + ".paint");
    paint_->setToolTip("Shows this character and opens the Weights tab for the mesh.");
    paint_->setFocusPolicy(Qt::StrongFocus);
    weights_reset_ = new QPushButton("Use rig weights", weight_section_.body);
    weights_reset_->setObjectName(objectName() + ".weights-reset");
    weights_reset_->setToolTip("Removes every weight change that this character makes to the mesh.");
    weights_reset_->setFocusPolicy(Qt::StrongFocus);
    weight_section_.form->addRow("Mesh", weighted_);
    weight_section_.form->addRow(weight_note_);
    weight_section_.form->addRow(paint_);
    weight_section_.form->addRow(weights_reset_);
    connect(weighted_, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (view_ && index >= 0) weight_mesh_ = view_->meshes.at(static_cast<std::size_t>(index)).id;
        show_weights();
    });
    connect(paint_, &QPushButton::clicked, this, [this] {
        if (weight_mesh_) callbacks_.paint_weights(weight_mesh_);
    });
    connect(weights_reset_, &QPushButton::clicked, this, [this] {
        if (!view_) return;
        auto next = view_->link;
        next.mesh_weights.erase(weight_mesh_);
        commit(std::move(next));
    });
}

void CharacterSections::set(std::optional<CharacterView> view) {
    if (!view || !view_ || view->id != view_->id) image_ = new_image_ = bone_ = new_bone_ = weight_mesh_ = {};
    view_ = std::move(view);
    set_problem({});
    setVisible(view_.has_value());
    if (!view_) return;
    const bool readable = view_->unavailable.isEmpty();
    unavailable_->setText(view_->unavailable);
    unavailable_->setVisible(!readable);
    show_->setVisible(!readable && view_->can_show);
    sections_->setVisible(readable);
    if (!readable) return;

    skin_->clear();
    skin_->addItem("Rig default");
    for (const auto& skin : view_->skins) {
        skin_->addItem(item_name(skin));
        if (skin.id == view_->link.skin) skin_->setCurrentIndex(skin_->count() - 1);
    }
    show_images();
    show_bones();
    {
        const QSignalBlocker blocked(mapping_);
        const auto previous = mapping_->currentIndex();
        mapping_->clear();
        for (const auto& mapping : view_->mappings) mapping_->addItem(mapping.label);
        if (mapping_->count() > 0) mapping_->setCurrentIndex(std::clamp(previous, 0, mapping_->count() - 1));
    }
    show_mesh_choices();
    mesh_section_.toggle->setVisible(!view_->mappings.empty());
    mesh_section_.body->setVisible(!view_->mappings.empty() && mesh_section_.toggle->isChecked());
    {
        const QSignalBlocker blocked(weighted_);
        weighted_->clear();
        int current = 0;
        for (const auto& mesh : view_->meshes) {
            if (mesh.id == weight_mesh_) current = weighted_->count();
            weighted_->addItem(item_name(mesh));
        }
        if (!view_->meshes.empty()) {
            weighted_->setCurrentIndex(current);
            weight_mesh_ = view_->meshes[static_cast<std::size_t>(current)].id;
        }
    }
    show_weights();
    weight_section_.toggle->setVisible(!view_->meshes.empty());
    weight_section_.body->setVisible(!view_->meshes.empty() && weight_section_.toggle->isChecked());
}

void CharacterSections::reveal(Part part) {
    if (!view_) return;
    if (sections_->isHidden()) {
        show_->setFocus(Qt::ShortcutFocusReason);
        return;
    }
    const auto open = [](const Section& section, QWidget& field) {
        if (section.toggle->isHidden()) return;
        section.toggle->setChecked(true);
        field.setFocus(Qt::ShortcutFocusReason);
    };
    switch (part) {
    case Part::skin: open(skin_section_, *skin_); break;
    case Part::images: images_->reveal(); break;
    case Part::meshes: open(mesh_section_, *mapping_); break;
    case Part::bones: bones_->reveal(); break;
    case Part::weights: open(weight_section_, *weighted_); break;
    }
}

void CharacterSections::set_problem(const QString& text) {
    problem_->setText(text);
    problem_->setVisible(!text.isEmpty());
}

QString CharacterSections::problem() const { return problem_->text(); }

std::vector<QWidget*> CharacterSections::focus_order() const {
    std::vector<QWidget*> result;
    for (auto* widget : order_)
        if (widget->isVisible() && widget->isEnabled()) result.push_back(widget);
    return result;
}

void CharacterSections::show_images() {
    fill(*images_, view_->attachments, view_->link.regions, new_image_, image_, [](const CharacterRegionOverride& change) {
        return changes({{"image", bool(change.image)}, {"offset", change.offset.has_value()},
                        {"texture mapping", change.uv_transform.has_value()}});
    });
    show_image();
}

const ObjectRecord* CharacterSections::current_image() const {
    return view_ ? find_record(view_->attachments, image_) : nullptr;
}

const ObjectRecord* CharacterSections::current_bone() const {
    return view_ ? find_record(view_->bones, bone_) : nullptr;
}

void CharacterSections::show_image() {
    const auto* record = current_image();
    image_fields_->setVisible(record);
    if (!record) return;
    const auto found = view_->link.regions.find(record->id);
    const auto change = found == view_->link.regions.end() ? CharacterRegionOverride{} : found->second;
    asset_->clear();
    asset_->addItem("Rig image");
    for (const auto& [path, id] : view_->images) {
        asset_->addItem(path);
        if (id == change.image) asset_->setCurrentIndex(asset_->count() - 1);
    }
    const auto offset = change.offset.value_or(Transform2D{}).translation;
    offset_x_->setValue(offset.x);
    offset_y_->setValue(offset.y);
    for (auto* field : {offset_x_, offset_y_}) field->clear_modified();
    offset_reset_->setEnabled(change.offset.has_value());
}

void CharacterSections::show_bones() {
    fill(*bones_, view_->bones, view_->link.bones, new_bone_, bone_, [](const CharacterBoneOverride& change) {
        return changes({{"length", change.length.has_value()}, {"position", change.translation.has_value()},
                        {"rotation", change.rotation.has_value()}, {"scale", change.scale.has_value()},
                        {"pose", change.setup.has_value()}});
    });
    show_bone();
}

void CharacterSections::show_bone() {
    const auto* record = current_bone();
    bone_fields_->setVisible(record);
    if (!record) return;
    const auto found = view_->link.bones.find(record->id);
    const auto change = found == view_->link.bones.end() ? CharacterBoneOverride{} : found->second;
    const auto position = change.translation.value_or(change.setup.value_or(record->local).translation);
    length_->setValue(change.length.value_or(std::get<BoneDefinition>(record->rig).length));
    position_x_->setValue(position.x);
    position_y_->setValue(position.y);
    for (auto* field : {length_, position_x_, position_y_}) field->clear_modified();
    length_reset_->setEnabled(change.length.has_value());
    position_reset_->setEnabled(change.translation.has_value());
    const auto length = std::get<BoneDefinition>(record->rig).length;
    auto note = QStringLiteral("Rig: length %1, position %2, %3")
        .arg(length).arg(record->local.translation.x).arg(record->local.translation.y);
    if (change.setup || change.rotation || change.scale)
        note += QStringLiteral("\nThis character also poses the bone. Removing the change clears that pose.");
    bone_note_->setText(note);
}

void CharacterSections::show_mesh_choices() {
    mesh_->clear();
    const auto slot = mapping_->currentIndex();
    if (!view_ || slot < 0) return;
    const auto& mapping = view_->mappings.at(static_cast<std::size_t>(slot));
    // The shown image may be a region, which is no mesh. The field then starts without a choice.
    for (const auto& [name, id] : mapping.meshes) mesh_->addItem(name);
    const auto current = std::ranges::find(mapping.meshes, mapping.current, &std::pair<QString, ObjectId>::second);
    mesh_->setCurrentIndex(current == mapping.meshes.end() ? -1 : static_cast<int>(current - mapping.meshes.begin()));
    assign_->setEnabled(false);
}

void CharacterSections::show_weights() {
    if (!view_) return;
    const auto found = view_->link.mesh_weights.find(weight_mesh_);
    const auto count = found == view_->link.mesh_weights.end() ? 0 : found->second.vertices.size();
    weight_note_->setText(count == 0 ? QStringLiteral("Uses the rig's weights.")
        : count == 1 ? QStringLiteral("1 vertex differs from the rig.")
                     : QStringLiteral("%1 vertices differ from the rig.").arg(count));
    weights_reset_->setEnabled(found != view_->link.mesh_weights.end());
}

void CharacterSections::edit_image(const std::function<void(CharacterRegionOverride&)>& change) {
    if (!current_image()) return;
    auto next = view_->link;
    auto& override = next.regions[image_];
    change(override);
    if (override == CharacterRegionOverride{}) {
        next.regions.erase(image_);
        // Keep the entry, so another field can follow.
        new_image_ = image_;
    }
    commit(std::move(next));
}

void CharacterSections::edit_bone(const std::function<void(CharacterBoneOverride&)>& change) {
    if (!current_bone()) return;
    auto next = view_->link;
    auto& override = next.bones[bone_];
    change(override);
    if (override == CharacterBoneOverride{}) {
        next.bones.erase(bone_);
        new_bone_ = bone_;
    }
    commit(std::move(next));
}

void CharacterSections::commit(CharacterDefinition next) {
    if (view_ && next != view_->link) callbacks_.commit(std::move(next));
}

} // namespace foundation::inspector
