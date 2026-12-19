#pragma once

#include "project_json.hpp"

namespace foundation::runtime_v1 {
using project_json::Json;

// The runtime v1 wire schema is frozen independently of the authoring codec.
inline Json pair(Vector2 value) { return Json::array({value.x, value.y}); }
inline Json id(ObjectId value) { return value ? Json(id_string(value)) : Json(nullptr); }
inline Json transform(Transform2D value) {
    const auto [a, b, c, d] = value.linear;
    return Json::array({a, b, c, d, value.translation.x, value.translation.y});
}

inline void write_sequence(Json& parent, const ImageSequence& sequence_value) {
    if (sequence_value.frames.empty()) return;
    auto frames = Json::array();
    for (auto frame : sequence_value.frames) frames.push_back(id_string(frame));
    parent["sequence"] = {{"frames", std::move(frames)}, {"index", sequence_value.index},
                           {"rate", sequence_value.rate}, {"mode", static_cast<unsigned>(sequence_value.mode)}};
}

inline Json rig_definition(const RigDefinition& definition) {
    if (std::holds_alternative<SkeletonDefinition>(definition))
        return {{"kind", "skeleton"}};
    if (const auto b = std::get_if<BoneDefinition>(&definition))
        return {{"kind", "bone"},
                {"length", b->length},
                {"inheritance", static_cast<unsigned>(b->inheritance)},
                {"visible", b->visible},
                {"display_rgb", b->display_rgb}};
    if (const auto s = std::get_if<SlotDefinition>(&definition)) {
        Json result {{"kind", "slot"},        {"order", s->order}, {"key", s->key},
                {"visible", s->visible}, {"tint", s->tint},   {"blend", static_cast<unsigned>(s->blend)}};
        if (s->secondary_tint != std::array<double, 3>{}) result["secondary_tint"] = s->secondary_tint;
        return result;
    }
    if (const auto r = std::get_if<RegionDefinition>(&definition)) {
        Json result = {{"kind", "region"},        {"dimensions", pair(r->dimensions)},
                {"pivot", pair(r->pivot)}, {"uv", r->uv},
                {"tint", r->tint},         {"visible", r->visible}};
        write_sequence(result, r->sequence);
        return result;
    }
    if (const auto mesh = std::get_if<MeshDefinition>(&definition)) {
        auto vertices = Json::array();
        for (const auto& vertex : mesh->vertices) {
            auto influences = Json::array();
            for (const auto& influence : vertex.influences)
                influences.push_back({{"bone", id(influence.bone)}, {"weight", influence.weight}});
            vertices.push_back({{"id", id({vertex.id.scope, vertex.id.sequence})},
                                {"position", pair(vertex.position)}, {"uv", pair(vertex.uv)},
                                {"influences", std::move(influences)}});
        }
        auto triangles = Json::array();
        for (const auto& triangle : mesh->triangles) {
            auto corners = Json::array();
            for (const auto corner : triangle.vertices)
                corners.push_back(id({corner.scope, corner.sequence}));
            triangles.push_back({{"id", id({triangle.id.scope, triangle.id.sequence})}, {"vertices", std::move(corners)}});
        }
        auto bones = Json::array();
        for (const auto& bone : mesh->bones)
            bones.push_back({{"bone", id(bone.id)}, {"world", transform(bone.world)}});
        Json result{{"kind", "mesh"}, {"topology_revision", mesh->topology_revision},
                    {"vertices", std::move(vertices)}, {"triangles", std::move(triangles)},
                    {"bones", std::move(bones)}, {"mesh_to_bind", transform(mesh->mesh_to_bind)},
                    {"metadata", mesh->metadata}};
        if (!mesh->stack.empty()) {
            auto operations = Json::array();
            for (const auto& operation : mesh->stack)
                operations.push_back({{"id", operation.id}, {"operation", static_cast<unsigned>(operation.kind)},
                                      {"enabled", operation.enabled}, {"strength", operation.strength},
                                      {"affine", transform(operation.affine)}});
            result["stack"] = std::move(operations);
        }
        return result;
    }
    if (const auto* path = std::get_if<PathAttachmentDefinition>(&definition)) {
        const auto control = [](const PathControl& point) {
            auto influences = Json::array();
            for (const auto& influence : point.influences)
                influences.push_back({{"bone", id(influence.bone)}, {"weight", influence.weight}});
            return Json{{"position", pair(point.position)}, {"influences", std::move(influences)}};
        };
        auto knots = Json::array();
        for (const auto& knot : path->knots)
            knots.push_back({{"id", id(ObjectId{knot.id.scope, knot.id.sequence})},
                             {"position", control(knot.position)}, {"incoming", control(knot.incoming)},
                             {"outgoing", control(knot.outgoing)}});
        return {{"kind", "path_attachment"}, {"closed", path->closed}, {"knots", std::move(knots)}};
    }
    if (const auto* mask = std::get_if<ClippingAttachmentDefinition>(&definition)) {
        auto vertices = Json::array();
        for (auto point : mask->vertices) vertices.push_back(pair(point));
        return {{"kind", "clipping_attachment"}, {"vertices", std::move(vertices)},
                {"end_slot", id(mask->end_slot)}, {"inverse", mask->inverse}};
    }
    if (const auto* box = std::get_if<BoundingBoxAttachmentDefinition>(&definition)) {
        auto vertices = Json::array();
        for (auto point : box->vertices) vertices.push_back(pair(point));
        return {{"kind", "bounding_box_attachment"}, {"vertices", std::move(vertices)}};
    }
    if (std::holds_alternative<PointAttachmentDefinition>(definition))
        return {{"kind", "point_attachment"}};
    if (const auto stack = std::get_if<StackStrengthDefinition>(&definition))
        return {{"kind", "stack_strength"}, {"operation", stack->operation}};
    if (const auto control = std::get_if<ControlDefinition>(&definition))
        return {{"kind", "control"}, {"value_kind", static_cast<unsigned>(control->kind)},
                {"value", control->value}, {"minimum", control->minimum}, {"maximum", control->maximum},
                {"clamp", control->clamp}, {"description", control->description}, {"unit", control->unit},
                {"group", control->group}, {"order", control->order}};
    if (const auto drive = std::get_if<DriveDefinition>(&definition)) {
        auto response = Json::array();
        for (const auto& key : drive->response)
            response.push_back(Json::array({key.input, key.output}));
        Json result{{"kind", "drive"}, {"source", id(drive->source)}, {"target", id(drive->target)},
                {"property", static_cast<unsigned>(drive->property)}, {"response", std::move(response)},
                {"combination", static_cast<unsigned>(drive->combination)},
                {"interpolation", static_cast<unsigned>(drive->interpolation)}, {"scale", drive->scale},
                {"offset", drive->offset}, {"enabled", drive->enabled}};
        if (!drive->attachment_choices.empty())
            result["attachment_choices"] = drive->attachment_choices;
        return result;
    }
    if (const auto warp = std::get_if<WarpDefinition>(&definition)) {
        Json result {{"kind", "warp"}, {"minimum", pair(warp->grid.minimum)}, {"maximum", pair(warp->grid.maximum)},
                {"columns", warp->grid.columns}, {"rows", warp->grid.rows}, {"strength", warp->strength},
                {"enabled", warp->enabled}, {"interpolation", static_cast<unsigned>(warp->grid.interpolation)}};
        if (!warp->additional_meshes.empty()) {
            auto targets = Json::array();
            for (const auto target : warp->additional_meshes)
                targets.push_back(id(target));
            result["additional_meshes"] = std::move(targets);
        }
        return result;
    }
    if (const auto point = std::get_if<WarpPointDefinition>(&definition))
        return {{"kind", "warp_point"}, {"column", point->column}, {"row", point->row},
                {"offset", pair(point->offset)}};
    if (const auto ffd = std::get_if<FfdVertexDefinition>(&definition))
        return {{"kind", "ffd_vertex"}, {"vertex", id({ffd->vertex.scope, ffd->vertex.sequence})},
                {"offset", pair(ffd->offset)}};
    if (const auto attachment = std::get_if<MeshAttachmentDefinition>(&definition)) {
        Json result = {{"kind", "mesh_attachment"}, {"mesh", id(attachment->mesh)},
                       {"tint", attachment->tint}, {"visible", attachment->visible}};
        write_sequence(result, attachment->sequence);
        if (attachment->source_attachment) result["source_attachment"] = id(attachment->source_attachment);
        if (!attachment->inherit_ffd) result["inherit_ffd"] = false;
        if (attachment->inherit_sequence) result["inherit_sequence"] = true;
        if (attachment->uv_transform != Transform2D{})
            result["uv_transform"] = transform(attachment->uv_transform);
        return result;
    }
    if (const auto s = std::get_if<SkinDefinition>(&definition)) {
        auto entries = Json::array();
        for (const auto& e : s->entries)
            entries.push_back({{"slot", id(e.slot)}, {"key", e.key}, {"region", id(e.region)}});
        Json result{{"kind", "skin"}, {"fallback", s->fallback}, {"entries", std::move(entries)}};
        const auto write_members = [&](const char* field, const auto& members) {
            if (members.empty()) return;
            auto encoded = Json::array();
            for (auto member : members) encoded.push_back(id(member));
            result[field] = std::move(encoded);
        };
        write_members("bones", s->bones);
        write_members("constraints", s->constraints);
        return result;
    }
    if (const auto c = std::get_if<ConstraintDefinition>(&definition)) {
        Json result{{"kind", "constraint"},
                {"solver", static_cast<unsigned>(c->kind)},
                {"bone", id(c->bone)},
                {"child", id(c->child)},
                {"target", id(c->target)},
                {"position", pair(c->position)},
                {"order", c->order},
                {"enabled", c->enabled},
                {"mix", c->mix},
                {"bend", c->bend},
                {"local", c->local},
                {"offset", transform(c->offset)},
                {"influences", c->influences}};
        if (c->kind == ConstraintKind::path) {
            auto bones = Json::array();
            for (auto bone : c->path_bones) bones.push_back(id(bone));
            result["path"] = {{"bones", std::move(bones)}, {"position", c->path_position},
                {"spacing", c->path_spacing}, {"rotation_mix", c->path_rotation_mix},
                {"position_percent", c->path_position_percent}, {"spacing_percent", c->path_spacing_percent},
                {"tangent", c->path_tangent}};
        }
        if (c->kind == ConstraintKind::physics)
            result["physics"] = {{"inertia", c->physics_inertia}, {"damping", c->physics_damping},
                {"strength", c->physics_strength}, {"force", pair(c->physics_force)}};
        if (c->compress) result["compress"] = true;
        if (c->stretch) result["stretch"] = true;
        if (c->softness != 0) result["softness"] = c->softness;
        return result;
    }
    if (const auto clip = std::get_if<AnimationDefinition>(&definition)) {
        auto tracks = Json::array();
        for (const auto& track : clip->tracks) {
            auto keys = Json::array();
            for (const auto& key : track.keys)
                keys.push_back(
                    {{"id", key.id},
                     {"time", key.time},
                     {"value", std::visit([](const auto& value) { return Json(value); }, key.value)},
                     {"interpolation", static_cast<unsigned>(key.interpolation)},
                     {"handles", key.handles}});
            tracks.push_back({{"target", id(track.target)},
                              {"channel", static_cast<unsigned>(track.channel)},
                              {"keys", std::move(keys)}});
        }
        auto events = Json::array();
        for (const auto& event : clip->events) {
            auto payload = std::visit(
                [](const auto& value) -> Json {
                    if constexpr (std::is_same_v<std::decay_t<decltype(value)>, std::monostate>)
                        return nullptr;
                    else
                        return Json(value);
                },
                event.payload);
            events.push_back({{"id", event.id},
                              {"time", event.time},
                              {"name", event.name},
                              {"payload", std::move(payload)}});
        }
        Json result = {{"kind", "animation"},
                {"rig", id(clip->rig)},
                {"duration", clip->duration},
                {"fps", clip->frames_per_second},
                {"loop", clip->loop ? Json::array({clip->loop->first, clip->loop->second}) : Json(nullptr)},
                {"tracks", std::move(tracks)},
                {"events", std::move(events)},
                {"last_identity", clip->last_identity}};
        return result;
    }
    return nullptr;
}

} // namespace foundation::runtime_v1
