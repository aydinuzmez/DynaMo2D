#pragma once

#include "foundation/project.hpp"
#include <QColor>
#include <QStringList>
#include <functional>

namespace foundation::inspector {

using Value = std::variant<double, int, bool, QString, QColor, AssetId, ObjectId>;

/// Stable field IDs, applicability, presentation and authoring mapping.
struct Property {
    QString id, label, unit;
    double minimum = -1e9, maximum = 1e9;
    QStringList choices;
    std::optional<AnimationChannel> channel;
    std::function<std::optional<Value>(const ObjectRecord&)> read;
    std::function<void(ObjectRecord&, const Value&)> write;
    std::function<std::optional<Value>()> default_value;
    bool stack_owner = false;
    /// Choices come from the project instead of `choices`.
    bool dynamic_options = false;
    /// Edited only through Inspector rows, not the property selector.
    bool rows_only = false;
    int decimals = 6;
};

template <typename Definition, typename Member>
Property member(QString id, QString label, Member Definition::*field, double minimum = -1e9,
                double maximum = 1e9, QString unit = {}, QStringList choices = {},
                std::optional<AnimationChannel> channel = {}) {
    const auto to_value = [](Member value) -> Value {
        if constexpr (std::is_enum_v<Member> || std::is_same_v<Member, unsigned>) return static_cast<int>(value);
        else if constexpr (std::is_same_v<Member, std::string>) return QString::fromStdString(value);
        else return value;
    };
    return {std::move(id), std::move(label), std::move(unit), minimum, maximum, std::move(choices), channel,
            [field, to_value](const ObjectRecord& record) -> std::optional<Value> {
                const auto* definition = std::get_if<Definition>(&record.rig);
                return definition ? std::optional{to_value(definition->*field)} : std::nullopt;
            },
            [field](ObjectRecord& record, const Value& value) {
                auto& definition = std::get<Definition>(record.rig);
                if constexpr (std::is_enum_v<Member> || std::is_same_v<Member, unsigned>)
                    definition.*field = static_cast<Member>(std::get<int>(value));
                else if constexpr (std::is_same_v<Member, std::string>)
                    definition.*field = std::get<QString>(value).toStdString();
                else definition.*field = std::get<Member>(value);
            },
            [field, to_value] { return std::optional{to_value(Definition{}.*field)}; }};
}

template <typename Definition>
Property tint(QString id) {
    return {std::move(id), "Tint", {}, 0, 1, {}, {},
        [](const ObjectRecord& record) -> std::optional<Value> {
            const auto* d = std::get_if<Definition>(&record.rig);
            if (!d) return std::nullopt;
            return QColor::fromRgbF(static_cast<float>(d->tint[0]), static_cast<float>(d->tint[1]),
                                    static_cast<float>(d->tint[2]), static_cast<float>(d->tint[3]));
        },
        [](ObjectRecord& record, const Value& value) {
            const auto c = std::get<QColor>(value);
            std::get<Definition>(record.rig).tint = {c.redF(), c.greenF(), c.blueF(), c.alphaF()};
        },
        [] { return std::optional<Value>{QColor(Qt::white)}; }};
}

template <typename Definition, typename Group>
Property component(QString id, QString label, Group Definition::*group, double Group::*axis,
                   double minimum, double maximum, QString unit = {}, std::optional<AnimationChannel> channel = {}) {
    return {std::move(id), std::move(label), std::move(unit), minimum, maximum, {}, channel,
        [group, axis](const ObjectRecord& record) -> std::optional<Value> {
            const auto* source = std::get_if<Definition>(&record.rig);
            if (!source) return std::nullopt;
            return (source->*group).*axis;
        },
        [group, axis](ObjectRecord& record, const Value& value) {
            (std::get<Definition>(record.rig).*group).*axis = std::get<double>(value);
        }, [group, axis] { return std::optional<Value>{(Definition{}.*group).*axis}; }};
}

template <typename Definition, std::size_t Count>
Property array_field(QString id, QString label, std::array<double, Count> Definition::*field,
                     std::size_t index, std::optional<AnimationChannel> channel = {}) {
    return {std::move(id), std::move(label), {}, 0, 1, {}, channel,
        [field, index](const ObjectRecord& record) -> std::optional<Value> {
            const auto* definition = std::get_if<Definition>(&record.rig);
            if (!definition) return std::nullopt;
            return (definition->*field)[index];
        },
        [field, index](ObjectRecord& record, const Value& value) {
            (std::get<Definition>(record.rig).*field)[index] = std::get<double>(value);
        },
        [field, index] { return std::optional<Value>{(Definition{}.*field)[index]}; }};
}

template <typename Group>
Property constraint_offset(QString id, QString label, Group Transform2D::*group, double Group::*axis) {
    return {std::move(id), std::move(label), {}, -1e12, 1e12, {}, {},
        [group, axis](const ObjectRecord& record) -> std::optional<Value> {
            const auto* constraint = std::get_if<ConstraintDefinition>(&record.rig);
            if (!constraint || constraint->kind != ConstraintKind::transform) return std::nullopt;
            return (constraint->offset.*group).*axis;
        },
        [group, axis](ObjectRecord& record, const Value& value) {
            (std::get<ConstraintDefinition>(record.rig).offset.*group).*axis = std::get<double>(value);
        }, [group, axis] { return std::optional<Value>{(Transform2D{}.*group).*axis}; }};
}

/// Shows a constraint field only for the kinds that use it.
inline Property for_kinds(Property field, std::initializer_list<ConstraintKind> kinds) {
    field.read = [read = std::move(field.read), kinds = std::vector(kinds)](const ObjectRecord& record)
        -> std::optional<Value> {
        const auto* constraint = std::get_if<ConstraintDefinition>(&record.rig);
        return constraint && std::ranges::contains(kinds, constraint->kind) ? read(record) : std::nullopt;
    };
    return field;
}

/// The point that an aim or IK constraint reaches for when it has no target bone.
inline Property target_point(Property field) {
    field = for_kinds(std::move(field), {ConstraintKind::aim, ConstraintKind::two_bone});
    field.read = [read = std::move(field.read)](const ObjectRecord& record) -> std::optional<Value> {
        const auto* constraint = std::get_if<ConstraintDefinition>(&record.rig);
        return constraint && !constraint->target ? read(record) : std::nullopt;
    };
    return field;
}

inline Property with_decimals(Property field, int decimals) {
    field.decimals = decimals;
    return field;
}

/// An object that a definition refers to. The choices come from its rig, and the row has no neutral value to reset to.
template <typename Definition>
Property object_reference(QString id, QString label, ObjectId Definition::*reference) {
    return {std::move(id), std::move(label), {}, 0, 0, {}, {},
        [reference](const ObjectRecord& record) -> std::optional<Value> {
            const auto* definition = std::get_if<Definition>(&record.rig);
            return definition ? std::optional<Value>{definition->*reference} : std::nullopt;
        },
        [reference](ObjectRecord& record, const Value& value) {
            std::get<Definition>(record.rig).*reference = std::get<ObjectId>(value);
        },
        {}, false, true, true};
}

/// One component of an affine transform stored in a definition.
template <typename Definition, typename Group>
Property transform_component(QString id, QString label, Transform2D Definition::*transform,
                             Group Transform2D::*group, double Group::*axis) {
    return {std::move(id), std::move(label), {}, -1e6, 1e6, {}, {},
        [transform, group, axis](const ObjectRecord& record) -> std::optional<Value> {
            const auto* definition = std::get_if<Definition>(&record.rig);
            return definition ? std::optional<Value>{((definition->*transform).*group).*axis} : std::nullopt;
        },
        [transform, group, axis](ObjectRecord& record, const Value& value) {
            ((std::get<Definition>(record.rig).*transform).*group).*axis = std::get<double>(value);
        }, [group, axis] { return std::optional<Value>{(Transform2D{}.*group).*axis}; }, false, false, true, 10};
}

/// One value of the exact placement matrix of an image or mesh attachment in its slot. The Transform group edits
/// its position, rotation, scale and shear.
inline Property attachment_basis(QString id, QString label, double Matrix2::*axis) {
    return {std::move(id), std::move(label), {}, -1e12, 1e12, {}, {},
        [axis](const ObjectRecord& record) -> std::optional<Value> {
            if (!std::holds_alternative<RegionDefinition>(record.rig) &&
                !std::holds_alternative<MeshAttachmentDefinition>(record.rig)) return std::nullopt;
            return record.local.linear.*axis;
        },
        [axis](ObjectRecord& record, const Value& value) { record.local.linear.*axis = std::get<double>(value); },
        [axis] { return std::optional<Value>{Matrix2{}.*axis}; }, false, false, true, 10};
}

/// A project object that a mesh attachment refers to. The choices come from its rig.
inline Property mesh_reference(QString id, QString label, ObjectId MeshAttachmentDefinition::*reference) {
    return {std::move(id), std::move(label), {}, 0, 0, {}, {},
        [reference](const ObjectRecord& record) -> std::optional<Value> {
            const auto* attachment = std::get_if<MeshAttachmentDefinition>(&record.rig);
            return attachment ? std::optional<Value>{attachment->*reference} : std::nullopt;
        },
        [reference](ObjectRecord& record, const Value& value) {
            std::get<MeshAttachmentDefinition>(record.rig).*reference = std::get<ObjectId>(value);
        },
        {}, false, true, true};
}

/// One component of the control grid of a warp.
template <typename Access>
Property warp_grid(QString id, QString label, double minimum, double maximum, QStringList choices, Access access) {
    using Member = std::remove_cvref_t<decltype(access(std::declval<WarpGrid&>()))>;
    return {std::move(id), std::move(label), {}, minimum, maximum, std::move(choices), {},
        [access](const ObjectRecord& record) -> std::optional<Value> {
            const auto* warp = std::get_if<WarpDefinition>(&record.rig);
            if (!warp) return std::nullopt;
            auto grid = warp->grid;
            if constexpr (std::is_same_v<Member, double>) return access(grid);
            else return static_cast<int>(access(grid));
        },
        [access](ObjectRecord& record, const Value& value) {
            auto& member = access(std::get<WarpDefinition>(record.rig).grid);
            if constexpr (std::is_same_v<Member, double>) member = std::get<double>(value);
            else member = static_cast<Member>(std::get<int>(value));
        },
        // The default also marks a whole number. Bounds depend on the mesh, so they have none.
        [access]() -> std::optional<Value> {
            WarpGrid grid{{}, {}, 3, 3};
            const auto value = access(grid);
            return std::is_same_v<Member, double> ? std::nullopt : std::optional<Value>{static_cast<int>(value)};
        }, false, false, true, 10};
}

/// Sequence inheritance needs a source attachment.
inline Property with_source(Property field) {
    field.read = [read = std::move(field.read)](const ObjectRecord& record) -> std::optional<Value> {
        const auto* attachment = std::get_if<MeshAttachmentDefinition>(&record.rig);
        return attachment && attachment->source_attachment ? read(record) : std::nullopt;
    };
    return field;
}

template <typename Member>
Property sequence_property(QString id, QString label, Member ImageSequence::*field, double maximum,
                           AnimationChannel channel, QStringList choices = {}) {
    const auto value_of = [](Member value) -> Value {
        if constexpr (std::is_same_v<Member, double>) return value;
        else return static_cast<int>(value);
    };
    return {std::move(id), std::move(label), {}, 0, maximum, std::move(choices), channel,
        [field, value_of](const ObjectRecord& record) -> std::optional<Value> {
            const auto sequence = image_sequence(record.rig);
            return sequence && !sequence->frames.empty() ?
                std::optional<Value>{value_of(sequence->*field)} : std::nullopt;
        },
        [field](ObjectRecord& record, const Value& value) {
            auto assign = [&](ImageSequence& sequence) {
                if constexpr (std::is_same_v<Member, double>) sequence.*field = std::get<double>(value);
                else sequence.*field = static_cast<Member>(std::get<int>(value));
            };
            if (auto* region = std::get_if<RegionDefinition>(&record.rig)) assign(region->sequence);
            else if (auto* mesh = std::get_if<MeshAttachmentDefinition>(&record.rig)) assign(mesh->sequence);
        }, [field, value_of] { return std::optional<Value>{value_of(ImageSequence{}.*field)}; }};
}

/// The bone that holds a slot. Reparenting keeps the slot's object ID.
inline Property slot_parent() {
    return {"slot.parent", "Slot bone", {}, 0, 0, {}, {},
        [](const ObjectRecord& record) -> std::optional<Value> {
            return std::holds_alternative<SlotDefinition>(record.rig) ? std::optional<Value>{record.parent} : std::nullopt;
        },
        [](ObjectRecord& record, const Value& value) { record.parent = std::get<ObjectId>(value); },
        {}, false, true, true};
}

inline Property rows_only(Property field) {
    field.rows_only = true;
    return field;
}

inline Property with_options(Property field) {
    field.dynamic_options = true;
    return field;
}

inline const std::vector<Property>& properties() {
    using enum AnimationChannel;
    using enum ConstraintKind;
    static const std::vector<Property> rows{
        member("bone.length", "Bone length", &BoneDefinition::length, 0, 1e6, " units"),
        member("bone.inheritance", "Bone inheritance", &BoneDefinition::inheritance, 0, 4, {},
               {"Full", "Translation only", "No rotation or reflection", "No scale", "No scale or reflection"}),
        member("bone.visible", "Bone visibility", &BoneDefinition::visible),
        member("slot.visible", "Slot visibility", &SlotDefinition::visible),
        member("slot.blend", "Slot blend", &SlotDefinition::blend, 0, 3, {}, {"Normal", "Additive", "Multiply", "Screen"}),
        slot_parent(),
        with_options(member("slot.key", "Slot attachment key", &SlotDefinition::key, 0, 0, {}, {}, attachment)),
        member("slot.order", "Draw order", &SlotDefinition::order, -2147483648.0, 2147483647.0, {}, {}, draw_order),
        array_field("slot.red", "Tint red", &SlotDefinition::tint, 0, tint_r),
        array_field("slot.green", "Tint green", &SlotDefinition::tint, 1, tint_g),
        array_field("slot.blue", "Tint blue", &SlotDefinition::tint, 2, tint_b),
        array_field("slot.alpha", "Tint alpha", &SlotDefinition::tint, 3, tint_a),
        array_field("slot.secondary_red", "Secondary tint red", &SlotDefinition::secondary_tint, 0),
        array_field("slot.secondary_green", "Secondary tint green", &SlotDefinition::secondary_tint, 1),
        array_field("slot.secondary_blue", "Secondary tint blue", &SlotDefinition::secondary_tint, 2),
        tint<SlotDefinition>("slot.tint"),
        tint<RegionDefinition>("region.tint"),
        tint<MeshAttachmentDefinition>("mesh_attachment.tint"),
        sequence_property("sequence.index", "Sequence frame index (0-based)", &ImageSequence::index, 1023,
                          sequence_index),
        sequence_property("sequence.rate", "Sequence frames per second", &ImageSequence::rate, 1000,
                          sequence_rate),
        sequence_property("sequence.mode", "Sequence playback", &ImageSequence::mode, 2,
                          sequence_mode, {"Hold", "Once", "Loop"}),
        member("region.visible", "Region visibility", &RegionDefinition::visible),
        member("mesh_attachment.visible", "Mesh attachment visibility", &MeshAttachmentDefinition::visible),
        member("skin.fallback", "Fallback skin", &SkinDefinition::fallback),
        object_reference("clipping.end_slot", "Clipping end slot", &ClippingAttachmentDefinition::end_slot),
        member("clipping.inverse", "Inverse clipping", &ClippingAttachmentDefinition::inverse),
        member("path.closed", "Closed path", &PathAttachmentDefinition::closed),
        with_decimals(member("constraint.mix", "Constraint mix", &ConstraintDefinition::mix, 0, 1, {}, {}, constraint_mix), 10),
        member("constraint.enabled", "Constraint enabled", &ConstraintDefinition::enabled),
        for_kinds(object_reference("constraint.bone", "Constrained bone", &ConstraintDefinition::bone),
                  {aim, two_bone, transform, physics}),
        for_kinds(object_reference("constraint.child", "Chain child", &ConstraintDefinition::child), {two_bone}),
        for_kinds(object_reference("constraint.target", "Constraint target", &ConstraintDefinition::target),
                  {aim, two_bone, transform, path}),
        for_kinds(member("constraint.local", "Local coordinates", &ConstraintDefinition::local), {transform}),
        member("constraint.order", "Evaluation order", &ConstraintDefinition::order, -2147483648.0, 2147483647.0),
        with_decimals(constraint_offset("constraint.offset_x", "Offset X", &Transform2D::translation, &Vector2::x), 10),
        with_decimals(constraint_offset("constraint.offset_y", "Offset Y", &Transform2D::translation, &Vector2::y), 10),
        with_decimals(constraint_offset("constraint.offset_xx", "Offset XX", &Transform2D::linear, &Matrix2::m00), 10),
        with_decimals(constraint_offset("constraint.offset_xy", "Offset XY", &Transform2D::linear, &Matrix2::m01), 10),
        with_decimals(constraint_offset("constraint.offset_yx", "Offset YX", &Transform2D::linear, &Matrix2::m10), 10),
        with_decimals(constraint_offset("constraint.offset_yy", "Offset YY", &Transform2D::linear, &Matrix2::m11), 10),
        for_kinds(with_options(member("constraint.bend", "IK bend", &ConstraintDefinition::bend, -1, 1, {}, {}, ik_bend)),
                  {two_bone}),
        for_kinds(member("constraint.stretch", "IK stretch", &ConstraintDefinition::stretch), {two_bone}),
        for_kinds(member("constraint.compress", "IK compress", &ConstraintDefinition::compress), {two_bone}),
        for_kinds(with_decimals(member("constraint.softness", "IK softness", &ConstraintDefinition::softness, 0, 1e12, " units"), 10),
                  {two_bone}),
        target_point(with_decimals(component("constraint.x", "Target X", &ConstraintDefinition::position, &Vector2::x, -1e12, 1e12, " units", constraint_x), 10)),
        target_point(with_decimals(component("constraint.y", "Target Y", &ConstraintDefinition::position, &Vector2::y, -1e12, 1e12, " units", constraint_y), 10)),
        for_kinds(with_decimals(array_field("constraint.translation", "Translation influence", &ConstraintDefinition::influences, 0, constraint_translation), 10), {transform}),
        for_kinds(with_decimals(array_field("constraint.rotation", "Rotation influence", &ConstraintDefinition::influences, 1, constraint_rotation), 10), {transform}),
        for_kinds(with_decimals(array_field("constraint.scale", "Scale influence", &ConstraintDefinition::influences, 2, constraint_scale), 10), {transform}),
        for_kinds(with_decimals(array_field("constraint.shear", "Shear influence", &ConstraintDefinition::influences, 3, constraint_shear), 10), {transform}),
        for_kinds(member("constraint.path_position", "Path position", &ConstraintDefinition::path_position, -1e12, 1e12, {}, {}, path_position), {path}),
        for_kinds(member("constraint.path_position_percent", "Path position in percent", &ConstraintDefinition::path_position_percent), {path}),
        for_kinds(member("constraint.path_spacing", "Path spacing", &ConstraintDefinition::path_spacing, -1e12, 1e12, {}, {}, path_spacing), {path}),
        for_kinds(member("constraint.path_spacing_percent", "Path spacing in percent", &ConstraintDefinition::path_spacing_percent), {path}),
        for_kinds(member("constraint.path_tangent", "Follow path tangent", &ConstraintDefinition::path_tangent), {path}),
        for_kinds(member("constraint.path_rotation_mix", "Path rotation mix", &ConstraintDefinition::path_rotation_mix, 0, 1, {}, {}, path_rotation_mix), {path}),
        for_kinds(member("constraint.physics_inertia", "Physics inertia", &ConstraintDefinition::physics_inertia, 0, 1000, {}, {}, physics_inertia), {physics}),
        for_kinds(member("constraint.physics_damping", "Physics damping", &ConstraintDefinition::physics_damping, 0, 1000, {}, {}, physics_damping), {physics}),
        for_kinds(member("constraint.physics_strength", "Physics strength", &ConstraintDefinition::physics_strength, 0, 1000, {}, {}, physics_strength), {physics}),
        for_kinds(component("constraint.physics_force_x", "Physics force X", &ConstraintDefinition::physics_force, &Vector2::x, -1e6, 1e6, {}, physics_force_x), {physics}),
        for_kinds(component("constraint.physics_force_y", "Physics force Y", &ConstraintDefinition::physics_force, &Vector2::y, -1e6, 1e6, {}, physics_force_y), {physics}),
        with_decimals(component("region.width", "Region width", &RegionDefinition::dimensions, &Vector2::x, 1e-10, 1e12, " units"), 10),
        with_decimals(component("region.height", "Region height", &RegionDefinition::dimensions, &Vector2::y, 1e-10, 1e12, " units"), 10),
        with_decimals(component("region.pivot_x", "Pivot X", &RegionDefinition::pivot, &Vector2::x, 0, 1), 10),
        with_decimals(component("region.pivot_y", "Pivot Y", &RegionDefinition::pivot, &Vector2::y, 0, 1), 10),
        with_decimals(array_field("region.u_min", "Crop U min", &RegionDefinition::uv, 0), 10),
        with_decimals(array_field("region.v_min", "Crop V min", &RegionDefinition::uv, 1), 10),
        with_decimals(array_field("region.u_max", "Crop U max", &RegionDefinition::uv, 2), 10),
        with_decimals(array_field("region.v_max", "Crop V max", &RegionDefinition::uv, 3), 10),
        attachment_basis("attachment.basis_xx", "Attachment basis XX", &Matrix2::m00),
        attachment_basis("attachment.basis_xy", "Attachment basis XY", &Matrix2::m01),
        attachment_basis("attachment.basis_yx", "Attachment basis YX", &Matrix2::m10),
        attachment_basis("attachment.basis_yy", "Attachment basis YY", &Matrix2::m11),
        mesh_reference("mesh_attachment.mesh", "Mesh", &MeshAttachmentDefinition::mesh),
        mesh_reference("mesh_attachment.source", "Source attachment", &MeshAttachmentDefinition::source_attachment),
        member("mesh_attachment.inherit_ffd", "Inherit animated FFD", &MeshAttachmentDefinition::inherit_ffd),
        with_source(member("mesh_attachment.inherit_sequence", "Inherit image sequence", &MeshAttachmentDefinition::inherit_sequence)),
        transform_component("mesh_attachment.uv_x", "UV offset U", &MeshAttachmentDefinition::uv_transform, &Transform2D::translation, &Vector2::x),
        transform_component("mesh_attachment.uv_y", "UV offset V", &MeshAttachmentDefinition::uv_transform, &Transform2D::translation, &Vector2::y),
        transform_component("mesh_attachment.uv_xx", "UV basis UU", &MeshAttachmentDefinition::uv_transform, &Transform2D::linear, &Matrix2::m00),
        transform_component("mesh_attachment.uv_xy", "UV basis UV", &MeshAttachmentDefinition::uv_transform, &Transform2D::linear, &Matrix2::m01),
        transform_component("mesh_attachment.uv_yx", "UV basis VU", &MeshAttachmentDefinition::uv_transform, &Transform2D::linear, &Matrix2::m10),
        transform_component("mesh_attachment.uv_yy", "UV basis VV", &MeshAttachmentDefinition::uv_transform, &Transform2D::linear, &Matrix2::m11),
        {"mesh.vertices", "Mesh vertex count", {}, 0, 100000000, {}, {},
         [](const ObjectRecord& r) -> std::optional<Value> {
             if (const auto* mesh = std::get_if<MeshDefinition>(&r.rig))
                 return static_cast<int>(mesh->vertices.size());
             return std::nullopt;
         }, {}, {}},
        {"mesh.faces", "Mesh triangle count", {}, 0, 100000000, {}, {},
         [](const ObjectRecord& r) -> std::optional<Value> {
             if (const auto* mesh = std::get_if<MeshDefinition>(&r.rig))
                 return static_cast<int>(mesh->triangles.size());
             return std::nullopt;
         }, {}, {}},
        {"stack.strength", "Stack strength", {}, 0, 1, {}, stack_strength, {}, {},
         [] { return std::optional<Value>{1.0}; }, true},
        member("warp.strength", "Warp strength", &WarpDefinition::strength, 0, 1, {}, {}, warp_strength),
        member("warp.enabled", "Warp enabled", &WarpDefinition::enabled),
        warp_grid("warp.columns", "Warp columns", 2, 256, {}, [](WarpGrid& grid) -> auto& { return grid.columns; }),
        warp_grid("warp.rows", "Warp rows", 2, 256, {}, [](WarpGrid& grid) -> auto& { return grid.rows; }),
        warp_grid("warp.interpolation", "Warp interpolation", 0, 1, {"Bilinear", "Cubic B-spline"},
                  [](WarpGrid& grid) -> auto& { return grid.interpolation; }),
        warp_grid("warp.min_x", "Warp minimum X", -1e12, 1e12, {}, [](WarpGrid& grid) -> auto& { return grid.minimum.x; }),
        warp_grid("warp.min_y", "Warp minimum Y", -1e12, 1e12, {}, [](WarpGrid& grid) -> auto& { return grid.minimum.y; }),
        warp_grid("warp.max_x", "Warp maximum X", -1e12, 1e12, {}, [](WarpGrid& grid) -> auto& { return grid.maximum.x; }),
        warp_grid("warp.max_y", "Warp maximum Y", -1e12, 1e12, {}, [](WarpGrid& grid) -> auto& { return grid.maximum.y; }),
        rows_only(member("warp_point.column", "Warp point column", &WarpPointDefinition::column, 0, 255)),
        rows_only(member("warp_point.row", "Warp point row", &WarpPointDefinition::row, 0, 255)),
        component("ffd.x", "FFD offset X", &FfdVertexDefinition::offset, &Vector2::x, -1e6, 1e6, " units", ffd_x),
        component("ffd.y", "FFD offset Y", &FfdVertexDefinition::offset, &Vector2::y, -1e6, 1e6, " units", ffd_y),
        component("warp_point.x", "Warp offset X", &WarpPointDefinition::offset, &Vector2::x, -1e6, 1e6, " units", warp_point_x),
        component("warp_point.y", "Warp offset Y", &WarpPointDefinition::offset, &Vector2::y, -1e6, 1e6, " units", warp_point_y),
        member("animation.fps", "Frames per second", &AnimationDefinition::frames_per_second, 1, 1000, " fps"),
        member("control.value", "Control value", &ControlDefinition::value, -1e9, 1e9, {}, {}, control_value),
        member("control.minimum", "Control minimum", &ControlDefinition::minimum),
        member("control.maximum", "Control maximum", &ControlDefinition::maximum),
        member("control.clamp", "Clamp control", &ControlDefinition::clamp),
        member("control.unit", "Control unit", &ControlDefinition::unit),
        member("drive.enabled", "Driven parameter enabled", &DriveDefinition::enabled),
        member("drive.scale", "Driven output scale", &DriveDefinition::scale),
        member("drive.offset", "Driven output offset", &DriveDefinition::offset),
        member("drive.combination", "Drive combination", &DriveDefinition::combination, 0, 2, {}, {"Override", "Add", "Multiply"}),
        member("drive.interpolation", "Response interpolation", &DriveDefinition::interpolation, 0, 2, {}, {"Stepped", "Linear", "Smooth"}),
        with_options({"attachment.image", "Image asset", {}, 0, 0, {}, {},
         [](const ObjectRecord& r) -> std::optional<Value> {
             if (std::holds_alternative<RegionDefinition>(r.rig) || std::holds_alternative<MeshAttachmentDefinition>(r.rig))
                 return r.asset;
             return std::nullopt;
         }, [](ObjectRecord& r, const Value& v) { r.asset = std::get<AssetId>(v); }, {}}),
    };
    return rows;
}

/// The field with this ID, which must exist.
inline const Property& find_property(const QString& id) {
    const auto& rows = properties();
    const auto found = std::ranges::find(rows, id, &Property::id);
    Q_ASSERT(found != rows.end());
    return *found;
}

} // namespace foundation::inspector
