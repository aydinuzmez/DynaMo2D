#include "project_json.hpp"

#include <foundation/deformation.hpp>

#include <limits>

namespace foundation::project_json {
namespace {
double number(const Json& j) {
    if (!j.is_number())
        throw BadInput{"Expected a rig number"};
    return j.get<double>();
}
int integer(const Json& j) {
    if (j.is_number_unsigned()) {
        const auto value = j.get<std::uint64_t>();
        if (value <= static_cast<std::uint64_t>(std::numeric_limits<int>::max()))
            return static_cast<int>(value);
    } else if (j.is_number_integer()) {
        const auto value = j.get<std::int64_t>();
        if (value >= std::numeric_limits<int>::min() && value <= std::numeric_limits<int>::max())
            return static_cast<int>(value);
    }
    throw BadInput{"Rig integer out of range"};
}
template <std::size_t N> std::array<double, N> vector(const Json& j) {
    if (!j.is_array() || j.size() != N)
        throw BadInput{"Wrong rig vector length"};
    std::array<double, N> result{};
    for (std::size_t i = 0; i < N; ++i)
        result[i] = number(j.at(i));
    return result;
}
Vector2 pair(const Json& j) {
    const auto [x, y] = vector<2>(j);
    return {x, y};
}
Json pair(Vector2 value) { return Json::array({value.x, value.y}); }
Json id(ObjectId value) { return rig_reference(value); }
template <typename Enum> Enum enumeration(const Json& j, int maximum) {
    const auto value = integer(j);
    if (value < 0 || value > maximum)
        throw BadInput{"Invalid rig enum"};
    return static_cast<Enum>(value);
}
ImageSequence sequence(const Json& parent) {
    if (!parent.contains("sequence")) return {};
    const auto& value = parent.at("sequence");
    fields(value, {"frames", "index", "rate", "mode"});
    const auto& frames = value.at("frames");
    const auto index = unsigned_number(value.at("index"));
    if (!frames.is_array() || frames.empty() || frames.size() > max_sequence_frames || index >= frames.size())
        throw BadInput{"Invalid image sequence frames or index"};
    ImageSequence result;
    for (const auto& frame : frames) result.frames.push_back(identifier<AssetId>(frame, parse_asset_id));
    result.index = static_cast<std::uint32_t>(index);
    result.rate = number(value.at("rate"));
    result.mode = enumeration<SequenceMode>(value.at("mode"), 2);
    return result;
}
void write_sequence(Json& parent, const ImageSequence& sequence_value) {
    if (sequence_value.frames.empty()) return;
    auto frames = Json::array();
    for (auto frame : sequence_value.frames) frames.push_back(id_string(frame));
    parent["sequence"] = {{"frames", std::move(frames)}, {"index", sequence_value.index},
                           {"rate", sequence_value.rate}, {"mode", static_cast<unsigned>(sequence_value.mode)}};
}
} // namespace

Json rig_reference(ObjectId value) {
    if (value) return id_string(value);
    // A reference to an earlier create command of the same group. It never occurs in a stored project.
    if (value.scope == 0 && value.sequence != 0) return {{"created", value.sequence - 1}};
    return nullptr;
}

ObjectId rig_id(const Json& j, bool aliases, bool optional) {
    if (aliases && j.is_object()) {
        fields(j, {"created"});
        const auto index = unsigned_number(j.at("created"));
        if (index >= std::numeric_limits<std::size_t>::max())
            throw BadInput{"Rig transaction index too large"};
        return rig_transaction_ref(static_cast<std::size_t>(index));
    }
    return identifier<ObjectId>(j, parse_object_id, optional);
}

RigDefinition rig_definition(const Json& j, bool aliases) {
    const auto type = j.at("kind").get<std::string>();
    if (type == "skeleton") {
        fields(j, {"kind"});
        return SkeletonDefinition{};
    }
    if (type == "bone") {
        fields(j, {"kind", "length", "inheritance", "visible", "display_rgb"});
        const auto rgb = unsigned_number(j.at("display_rgb"));
        if (rgb > 0xffffff)
            throw BadInput{"Invalid bone RGB"};
        return BoneDefinition{number(j.at("length")), enumeration<Inheritance>(j.at("inheritance"), 4),
                              j.at("visible").get<bool>(), static_cast<std::uint32_t>(rgb)};
    }
    if (type == "slot") {
        fields(j, {"kind", "order", "key", "visible", "tint", "blend"}, {"secondary_tint"});
        return SlotDefinition{integer(j.at("order")), j.at("key").get<std::string>(),
                              j.at("visible").get<bool>(), vector<4>(j.at("tint")),
                              enumeration<RigBlend>(j.at("blend"), 3),
                              j.contains("secondary_tint") ? vector<3>(j.at("secondary_tint")) : std::array<double, 3>{}};
    }
    if (type == "region") {
        fields(j, {"kind", "dimensions", "pivot", "uv", "tint", "visible"}, {"sequence"});
        return RegionDefinition{pair(j.at("dimensions")), pair(j.at("pivot")), vector<4>(j.at("uv")),
                                vector<4>(j.at("tint")), j.at("visible").get<bool>(), sequence(j)};
    }
    if (type == "mesh") {
        fields(j, {"kind", "topology_revision", "vertices", "triangles", "mesh_to_bind", "bones", "metadata"}, {"stack", "edges"});
        MeshDefinition mesh;
        mesh.topology_revision = unsigned_number(j.at("topology_revision"));
        mesh.mesh_to_bind = transform(j.at("mesh_to_bind"));
        mesh.metadata = properties(j.at("metadata"));
        const auto array = [](const Json& value) -> const Json& {
            if (!value.is_array()) throw BadInput{"Expected a mesh array"};
            return value;
        };
        const auto vertex_id = [](const Json& value) {
            const auto decoded = rig_id(value, false, false);
            return MeshVertexId{decoded.scope, decoded.sequence};
        };
        for (const auto& vertex : array(j.at("vertices"))) {
            fields(vertex, {"id", "position", "uv", "influences"});
            MeshVertex entry{vertex_id(vertex.at("id")), pair(vertex.at("position")), pair(vertex.at("uv")), {}};
            for (const auto& influence : array(vertex.at("influences"))) {
                fields(influence, {"bone", "weight"});
                entry.influences.push_back({rig_id(influence.at("bone"), aliases, false), number(influence.at("weight"))});
            }
            mesh.vertices.push_back(std::move(entry));
        }
        for (const auto& triangle : array(j.at("triangles"))) {
            fields(triangle, {"id", "vertices"});
            const auto face = rig_id(triangle.at("id"), false, false);
            const auto& corners = array(triangle.at("vertices"));
            if (corners.size() != 3) throw BadInput{"Expected three mesh face corners"};
            mesh.triangles.push_back({{face.scope, face.sequence},
                                      {vertex_id(corners[0]), vertex_id(corners[1]), vertex_id(corners[2])}});
        }
        for (const auto& bone : array(j.at("bones"))) {
            fields(bone, {"bone", "world"});
            mesh.bones.push_back({rig_id(bone.at("bone"), aliases, false), transform(bone.at("world"))});
        }
        if (j.contains("edges"))
            for (const auto& edge : array(j.at("edges"))) {
                if (!edge.is_array() || edge.size() != 2) throw BadInput{"Expected two mesh edge endpoints"};
                mesh.edges.push_back({vertex_id(edge[0]), vertex_id(edge[1])});
            }
        if (!mesh.edges.empty()) {
            // Every edit keeps own edges between two faces. One that lies elsewhere in a file would block the next edit.
            std::vector<std::array<MeshVertexId, 3>> corners;
            for (const auto& triangle : mesh.triangles) corners.push_back(triangle.vertices);
            std::erase_if(mesh.edges, [&](const auto& edge) {
                return edge[0] < edge[1] && std::ranges::contains(mesh.vertices, edge[0], &MeshVertex::id) &&
                    std::ranges::contains(mesh.vertices, edge[1], &MeshVertex::id) &&
                    inner_mesh_edges(corners, std::array<std::array<MeshVertexId, 2>, 1>{edge}).empty();
            });
        }
        if (j.contains("stack"))
            for (const auto& operation : array(j.at("stack"))) {
                fields(operation, {"id", "operation", "enabled", "strength", "affine"});
                mesh.stack.push_back({unsigned_number(operation.at("id")),
                                      enumeration<DeformerKind>(operation.at("operation"), 3),
                                      operation.at("enabled").get<bool>(), number(operation.at("strength")),
                                      transform(operation.at("affine"))});
            }
        return mesh;
    }
    if (type == "control") {
        fields(j, {"kind", "value_kind", "value", "minimum", "maximum", "clamp", "description", "unit", "group", "order"});
        return ControlDefinition{enumeration<ControlValueKind>(j.at("value_kind"), 2), number(j.at("value")),
            number(j.at("minimum")), number(j.at("maximum")), j.at("clamp").get<bool>(),
            j.at("description").get<std::string>(), j.at("unit").get<std::string>(), j.at("group").get<std::string>(),
            integer(j.at("order"))};
    }
    if (type == "drive") {
        fields(j, {"kind", "source", "target", "property", "response", "combination", "interpolation", "scale", "offset", "enabled"}, {"attachment_choices"});
        DriveDefinition drive{rig_id(j.at("source"), aliases, false), rig_id(j.at("target"), aliases, false),
            enumeration<AnimationChannel>(j.at("property"), 27), {},
            enumeration<DriveCombination>(j.at("combination"), 2), enumeration<ResponseInterpolation>(j.at("interpolation"), 2),
            number(j.at("scale")), number(j.at("offset")), j.at("enabled").get<bool>()};
        if (!j.at("response").is_array()) throw BadInput{"Expected a driven response array"};
        for (const auto& key : j.at("response")) {
            const auto values = vector<2>(key);
            drive.response.push_back({values[0], values[1]});
        }
        if (j.contains("attachment_choices")) {
            if (!j.at("attachment_choices").is_array()) throw BadInput{"Expected an attachment choices array"};
            for (const auto& choice : j.at("attachment_choices"))
                drive.attachment_choices.push_back(choice.get<std::string>());
        }
        return drive;
    }
    if (type == "warp") {
        fields(j, {"kind", "minimum", "maximum", "columns", "rows", "interpolation", "strength", "enabled"}, {"additional_meshes"});
        const auto columns = unsigned_number(j.at("columns"));
        const auto rows = unsigned_number(j.at("rows"));
        if (columns > 256 || rows > 256) throw BadInput{"Warp grid dimensions exceed 256"};
        WarpDefinition warp{{pair(j.at("minimum")), pair(j.at("maximum")),
                               static_cast<std::uint32_t>(columns), static_cast<std::uint32_t>(rows),
                               enumeration<WarpInterpolation>(j.at("interpolation"), 1)},
                              number(j.at("strength")), j.at("enabled").get<bool>()};
        if (j.contains("additional_meshes")) {
            if (!j.at("additional_meshes").is_array()) throw BadInput{"Expected a warp target mesh array"};
            for (const auto& target : j.at("additional_meshes"))
                warp.additional_meshes.push_back(rig_id(target, aliases, false));
        }
        return warp;
    }
    if (type == "warp_point") {
        fields(j, {"kind", "column", "row", "offset"});
        const auto column = unsigned_number(j.at("column"));
        const auto row = unsigned_number(j.at("row"));
        if (column >= 256 || row >= 256) throw BadInput{"Warp point index exceeds grid limit"};
        return WarpPointDefinition{static_cast<std::uint32_t>(column), static_cast<std::uint32_t>(row),
                                   pair(j.at("offset"))};
    }
    if (type == "ffd_vertex") {
        fields(j, {"kind", "vertex", "offset"});
        const auto vertex = rig_id(j.at("vertex"), false, false);
        return FfdVertexDefinition{{vertex.scope, vertex.sequence}, pair(j.at("offset"))};
    }
    if (type == "reference_image") {
        fields(j, {"kind", "visible"}, {"loose"});
        return ReferenceImageDefinition{j.at("visible").get<bool>(), j.contains("loose") && j.at("loose").get<bool>()};
    }
    if (type == "path_attachment") {
        fields(j, {"kind", "knots", "closed"});
        const auto& knots = j.at("knots");
        if (!knots.is_array() || knots.size() > 256) throw BadInput{"Invalid path knot array"};
        const auto control = [&](const Json& value) {
            fields(value, {"position", "influences"});
            PathControl result{pair(value.at("position"))};
            const auto& influences = value.at("influences");
            if (!influences.is_array()) throw BadInput{"Expected path influence array"};
            for (const auto& influence : influences) {
                fields(influence, {"bone", "weight"});
                result.influences.push_back({rig_id(influence.at("bone"), aliases, false), number(influence.at("weight"))});
            }
            return result;
        };
        PathAttachmentDefinition path{{}, j.at("closed").get<bool>()};
        for (const auto& knot : knots) {
            fields(knot, {"id", "position", "incoming", "outgoing"});
            const auto key = rig_id(knot.at("id"), false, false);
            path.knots.push_back({{key.scope, key.sequence}, control(knot.at("position")),
                                  control(knot.at("incoming")), control(knot.at("outgoing"))});
        }
        return path;
    }
    if (type == "clipping_attachment") {
        fields(j, {"kind", "vertices", "end_slot", "inverse"});
        const auto& points = j.at("vertices");
        if (!points.is_array() || points.size() < 3 || points.size() > 256)
            throw BadInput{"A clipping mask requires 3–256 vertices"};
        ClippingAttachmentDefinition mask{{}, rig_id(j.at("end_slot"), aliases, false), j.at("inverse").get<bool>()};
        for (const auto& point : points) mask.vertices.push_back(pair(point));
        return mask;
    }
    if (type == "bounding_box_attachment") {
        fields(j, {"kind", "vertices"});
        const auto& points = j.at("vertices");
        if (!points.is_array() || points.size() < 3 || points.size() > 256)
            throw BadInput{"A hitbox requires 3–256 vertices"};
        BoundingBoxAttachmentDefinition box;
        for (const auto& point : points) box.vertices.push_back(pair(point));
        return box;
    }
    if (type == "point_attachment") {
        fields(j, {"kind"});
        return PointAttachmentDefinition{};
    }
    if (type == "stack_strength") {
        fields(j, {"kind", "operation"});
        return StackStrengthDefinition{unsigned_number(j.at("operation"))};
    }
    if (type == "mesh_attachment") {
        fields(j, {"kind", "mesh", "tint", "visible"}, {"uv_transform", "sequence", "source_attachment", "inherit_ffd", "inherit_sequence"});
        return MeshAttachmentDefinition{rig_id(j.at("mesh"), aliases, false), vector<4>(j.at("tint")),
                                        j.at("visible").get<bool>(), j.contains("uv_transform") ?
                                            transform(j.at("uv_transform")) : Transform2D{}, sequence(j),
                                        j.contains("source_attachment") ? rig_id(j.at("source_attachment"), aliases, false) : ObjectId{},
                                        j.value("inherit_ffd", true), j.value("inherit_sequence", false)};
    }
    if (type == "skin") {
        fields(j, {"kind", "fallback", "entries"}, {"bones", "constraints"});
        SkinDefinition skin{j.at("fallback").get<bool>(), {}};
        if (!j.at("entries").is_array())
            throw BadInput{"Expected skin entry array"};
        for (const auto& entry : j.at("entries")) {
            fields(entry, {"slot", "key", "region"});
            skin.entries.push_back({rig_id(entry.at("slot"), aliases, false),
                                    entry.at("key").get<std::string>(),
                                    rig_id(entry.at("region"), aliases, false)});
        }
        const auto read_members = [&](const char* field, auto& members) {
            if (!j.contains(field)) return;
            const auto& encoded = j.at(field);
            if (!encoded.is_array()) throw BadInput{"Expected skin membership array"};
            for (const auto& member : encoded) members.push_back(rig_id(member, aliases, false));
        };
        read_members("bones", skin.bones);
        read_members("constraints", skin.constraints);
        return skin;
    }
    if (type == "constraint") {
        fields(j, {"kind", "solver", "bone", "child", "target", "position", "order", "enabled", "mix", "bend",
                   "local", "offset", "influences"}, {"compress", "stretch", "softness", "path", "physics"});
        ConstraintDefinition c{enumeration<ConstraintKind>(j.at("solver"), 4),
                                    rig_id(j.at("bone"), aliases, false),
                                    rig_id(j.at("child"), aliases, true),
                                    rig_id(j.at("target"), aliases, true),
                                    pair(j.at("position")),
                                    integer(j.at("order")),
                                    j.at("enabled").get<bool>(),
                                    number(j.at("mix")),
                                    integer(j.at("bend")),
                                    j.at("local").get<bool>(),
                                    transform(j.at("offset")),
                                    vector<4>(j.at("influences")),
                                    j.value("compress", false), j.value("stretch", false),
                                    j.contains("softness") ? number(j.at("softness")) : 0};
        if (j.contains("path")) {
            const auto& path = j.at("path");
            fields(path, {"bones", "position", "spacing", "rotation_mix", "position_percent", "spacing_percent", "tangent"});
            if (!path.at("bones").is_array()) throw BadInput{"Expected path bone array"};
            for (const auto& bone : path.at("bones")) c.path_bones.push_back(rig_id(bone, aliases, false));
            c.path_position = number(path.at("position"));
            c.path_spacing = number(path.at("spacing"));
            c.path_rotation_mix = number(path.at("rotation_mix"));
            c.path_position_percent = path.at("position_percent").get<bool>();
            c.path_spacing_percent = path.at("spacing_percent").get<bool>();
            c.path_tangent = path.at("tangent").get<bool>();
        }
        if (j.contains("physics")) {
            const auto& physics = j.at("physics");
            fields(physics, {"inertia", "damping", "strength", "force"});
            if (c.kind != ConstraintKind::physics) throw BadInput{"Unexpected physics settings"};
            c.physics_inertia = number(physics.at("inertia"));
            c.physics_damping = number(physics.at("damping"));
            c.physics_strength = number(physics.at("strength"));
            c.physics_force = pair(physics.at("force"));
        } else if (c.kind == ConstraintKind::physics) throw BadInput{"Missing physics settings"};
        return c;
    }
    if (type == "character") {
        fields(j, {"kind", "skeleton", "skin", "bones"}, {"external", "regions", "constraints", "controls", "mesh_weights"});
        CharacterDefinition character{
            rig_id(j.at("skeleton"), aliases, false), rig_id(j.at("skin"), aliases, true), {}};
        if (!j.at("bones").is_array())
            throw BadInput{"Expected a bone override array"};
        for (const auto& entry : j.at("bones")) {
            fields(entry, {"bone"}, {"setup", "length", "translation", "rotation", "scale"});
            CharacterBoneOverride change;
            if (entry.contains("setup"))
                change.setup = transform(entry.at("setup"));
            if (entry.contains("length"))
                change.length = number(entry.at("length"));
            if (entry.contains("translation"))
                change.translation = pair(entry.at("translation"));
            if (entry.contains("rotation"))
                change.rotation = number(entry.at("rotation"));
            if (entry.contains("scale"))
                change.scale = pair(entry.at("scale"));
            if (!character.bones.emplace(rig_id(entry.at("bone"), aliases, false), change).second)
                throw BadInput{"Duplicate bone override"};
        }
        if (j.contains("regions")) {
            if (!j.at("regions").is_array())
                throw BadInput{"Expected a region override array"};
            for (const auto& entry : j.at("regions")) {
                fields(entry, {"region"}, {"image", "offset", "uv_transform"});
                CharacterRegionOverride change;
                if (entry.contains("image"))
                    change.image = identifier<AssetId>(entry.at("image"), parse_asset_id);
                if (entry.contains("offset"))
                    change.offset = transform(entry.at("offset"));
                if (entry.contains("uv_transform"))
                    change.uv_transform = transform(entry.at("uv_transform"));
                if (!character.regions.emplace(rig_id(entry.at("region"), aliases, false), change).second)
                    throw BadInput{"Duplicate region override"};
            }
        }
        if (j.contains("constraints")) {
            if (!j.at("constraints").is_array())
                throw BadInput{"Expected a constraint override array"};
            for (const auto& entry : j.at("constraints")) {
                fields(entry, {"constraint"}, {"mix", "bend"});
                CharacterConstraintOverride change;
                if (entry.contains("mix"))
                    change.mix = number(entry.at("mix"));
                if (entry.contains("bend"))
                    change.bend = integer(entry.at("bend"));
                if (!character.constraints.emplace(rig_id(entry.at("constraint"), aliases, false), change)
                         .second)
                    throw BadInput{"Duplicate constraint override"};
            }
        }
        if (j.contains("controls")) {
            if (!j.at("controls").is_array()) throw BadInput{"Expected a control override array"};
            for (const auto& entry : j.at("controls")) {
                fields(entry, {"control", "value"});
                if (!character.controls.emplace(rig_id(entry.at("control"), aliases, false), number(entry.at("value"))).second)
                    throw BadInput{"Duplicate control override"};
            }
        }
        if (j.contains("mesh_weights")) {
            if (!j.at("mesh_weights").is_array()) throw BadInput{"Expected a mesh weight override array"};
            for (const auto& entry : j.at("mesh_weights")) {
                fields(entry, {"mesh", "topology_revision", "vertices"});
                CharacterMeshWeights weights{unsigned_number(entry.at("topology_revision")), {}};
                if (!entry.at("vertices").is_array()) throw BadInput{"Expected a vertex override array"};
                for (const auto& row : entry.at("vertices")) {
                    fields(row, {"vertex", "influences"});
                    const auto vertex = rig_id(row.at("vertex"), false, false);
                    std::vector<MeshInfluence> influences;
                    if (!row.at("influences").is_array()) throw BadInput{"Expected an influence array"};
                    for (const auto& influence : row.at("influences")) {
                        fields(influence, {"bone", "weight"});
                        influences.push_back({rig_id(influence.at("bone"), aliases, false), number(influence.at("weight"))});
                    }
                    if (!weights.vertices.emplace(MeshVertexId{vertex.scope, vertex.sequence}, std::move(influences)).second)
                        throw BadInput{"Duplicate vertex weight override"};
                }
                if (!character.mesh_weights.emplace(rig_id(entry.at("mesh"), aliases, false), std::move(weights)).second)
                    throw BadInput{"Duplicate mesh weight override"};
            }
        }
        if (j.contains("external")) {
            const auto& pin = j.at("external");
            fields(pin, {"document", "revision"});
            character.external = ExternalRigPin{identifier<DocumentId>(pin.at("document"), parse_document_id),
                                                unsigned_number(pin.at("revision"))};
        }
        return character;
    }
    if (type == "animation") {
        fields(j, {"kind", "rig", "duration", "fps", "loop", "tracks", "events"}, {"last_identity", "audio_offset"});
        const auto tick = [](const Json& value) {
            const auto parsed = unsigned_number(value);
            if (parsed > static_cast<std::uint64_t>(max_animation_tick))
                throw BadInput{"Animation time out of range"};
            return static_cast<AnimationTick>(parsed);
        };
        const auto fps = unsigned_number(j.at("fps"));
        if (fps > 1000)
            throw BadInput{"Invalid animation frame rate"};
        AnimationDefinition clip{rig_id(j.at("rig"), aliases, false), tick(j.at("duration")),
                                 static_cast<unsigned>(fps)};
        if (j.contains("audio_offset")) {
            const auto& offset = j.at("audio_offset");
            if (!offset.is_number_integer() || offset.get<double>() < -max_animation_tick || offset.get<double>() > max_animation_tick)
                throw BadInput{"Invalid audio offset"};
            clip.audio_offset = offset.get<AnimationTick>();
        }
        const auto& loop = j.at("loop");
        if (!loop.is_null()) {
            if (!loop.is_array() || loop.size() != 2)
                throw BadInput{"Invalid loop range"};
            clip.loop = std::pair{tick(loop[0]), tick(loop[1])};
        }
        if (!j.at("tracks").is_array() || !j.at("events").is_array())
            throw BadInput{"Expected animation track and event arrays"};
        for (const auto& item : j.at("tracks")) {
            fields(item, {"target", "channel", "keys"});
            AnimationTrack track{rig_id(item.at("target"), aliases, false),
                                 enumeration<AnimationChannel>(item.at("channel"), static_cast<int>(AnimationChannel::physics_reset)),
                                 {}};
            if (!item.at("keys").is_array())
                throw BadInput{"Expected key array"};
            for (const auto& key : item.at("keys")) {
                fields(key, {"id", "time", "value", "interpolation", "handles"});
                AnimationKey value{unsigned_number(key.at("id")), tick(key.at("time"))};
                if (key.at("value").is_string())
                    value.value = key.at("value").get<std::string>();
                else
                    value.value = number(key.at("value"));
                value.interpolation = enumeration<Interpolation>(key.at("interpolation"), 2);
                value.handles = vector<4>(key.at("handles"));
                clip.last_identity = std::max(clip.last_identity, value.id);
                track.keys.push_back(std::move(value));
            }
            clip.tracks.push_back(std::move(track));
        }
        for (const auto& item : j.at("events")) {
            fields(item, {"id", "time", "name", "payload"});
            AnimationEvent event{unsigned_number(item.at("id")),
                                 tick(item.at("time")),
                                 item.at("name").get<std::string>(),
                                 {}};
            const auto& payload = item.at("payload");
            if (payload.is_boolean())
                event.payload = payload.get<bool>();
            else if (payload.is_string())
                event.payload = payload.get<std::string>();
            else if (!payload.is_null())
                event.payload = number(payload);
            clip.last_identity = std::max(clip.last_identity, event.id);
            clip.events.push_back(std::move(event));
        }
        if (j.contains("last_identity"))
            clip.last_identity = std::max(clip.last_identity, unsigned_number(j.at("last_identity")));
        return clip;
    }
    throw BadInput{"Unknown rig node kind"};
}

Json rig_definition(const RigDefinition& definition) {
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
        if (!mesh->edges.empty()) {
            auto edges = Json::array();
            for (const auto& [first, second] : mesh->edges)
                edges.push_back(Json::array({id({first.scope, first.sequence}), id({second.scope, second.sequence})}));
            result["edges"] = std::move(edges);
        }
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
    if (const auto* image = std::get_if<ReferenceImageDefinition>(&definition)) {
        Json result{{"kind", "reference_image"}, {"visible", image->visible}};
        if (image->loose) result["loose"] = true;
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
    if (const auto c = std::get_if<CharacterDefinition>(&definition)) {
        auto bones = Json::array();
        for (const auto& [bone, change] : c->bones) {
            Json entry = {{"bone", id(bone)}};
            if (change.setup)
                entry["setup"] = transform(*change.setup);
            if (change.length)
                entry["length"] = *change.length;
            if (change.translation)
                entry["translation"] = pair(*change.translation);
            if (change.rotation)
                entry["rotation"] = *change.rotation;
            if (change.scale)
                entry["scale"] = pair(*change.scale);
            bones.push_back(std::move(entry));
        }
        Json result = {{"kind", "character"},
                       {"skeleton", id(c->skeleton)},
                       {"skin", id(c->skin)},
                       {"bones", std::move(bones)}};
        if (!c->regions.empty()) {
            auto regions = Json::array();
            for (const auto& [region, change] : c->regions) {
                Json entry = {{"region", id(region)}};
                if (change.image)
                    entry["image"] = id_string(change.image);
                if (change.offset)
                    entry["offset"] = transform(*change.offset);
                if (change.uv_transform)
                    entry["uv_transform"] = transform(*change.uv_transform);
                regions.push_back(std::move(entry));
            }
            result["regions"] = std::move(regions);
        }
        if (!c->constraints.empty()) {
            auto constraints = Json::array();
            for (const auto& [constraint, change] : c->constraints) {
                Json entry = {{"constraint", id(constraint)}};
                if (change.mix)
                    entry["mix"] = *change.mix;
                if (change.bend)
                    entry["bend"] = *change.bend;
                constraints.push_back(std::move(entry));
            }
            result["constraints"] = std::move(constraints);
        }
        if (!c->controls.empty()) {
            auto controls = Json::array();
            for (const auto& [control, value] : c->controls)
                controls.push_back({{"control", id(control)}, {"value", value}});
            result["controls"] = std::move(controls);
        }
        if (!c->mesh_weights.empty()) {
            auto meshes = Json::array();
            for (const auto& [mesh, weights] : c->mesh_weights) {
                auto vertices = Json::array();
                for (const auto& [vertex, influences] : weights.vertices) {
                    auto encoded = Json::array();
                    for (const auto& influence : influences)
                        encoded.push_back({{"bone", id(influence.bone)}, {"weight", influence.weight}});
                    vertices.push_back({{"vertex", id(ObjectId{vertex.scope, vertex.sequence})},
                                        {"influences", std::move(encoded)}});
                }
                meshes.push_back({{"mesh", id(mesh)}, {"topology_revision", weights.topology_revision},
                                  {"vertices", std::move(vertices)}});
            }
            result["mesh_weights"] = std::move(meshes);
        }
        if (c->external)
            result["external"] = {{"document", id_string(c->external->document)},
                                  {"revision", c->external->revision}};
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
        if (clip->audio_offset != 0) result["audio_offset"] = clip->audio_offset;
        return result;
    }
    return nullptr;
}
} // namespace foundation::project_json
