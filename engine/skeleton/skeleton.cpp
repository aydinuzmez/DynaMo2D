#include <foundation/deformation.hpp>
#include "foundation/skeleton.hpp"
#include "foundation/animation.hpp"

#include <algorithm>
#include <numeric>
#include <set>
#include <tuple>

namespace foundation {
namespace project_detail {
bool valid_text(std::string_view value) noexcept;
}
namespace {
using enum ProjectErrorCode;
std::unexpected<ProjectError> error(ProjectErrorCode code, std::string detail) {
    return std::unexpected(ProjectError{code, std::move(detail)});
}

ProjectResult<std::vector<std::size_t>> ordered_drives(std::span<const ObjectRecord> drives) {
    struct Node {
        std::size_t incoming = 0;
        std::vector<std::size_t> outgoing;
    };
    std::map<ObjectId, Node> nodes;
    for (std::size_t i = 0; i < drives.size(); ++i) {
        const auto& binding = std::get<DriveDefinition>(drives[i].rig);
        if (!binding.enabled)
            continue;
        nodes[binding.source].outgoing.push_back(i);
        if (binding.property == AnimationChannel::control_value)
            ++nodes[binding.target].incoming;
    }
    std::set<ObjectId> ready;
    for (const auto& [id, node] : nodes)
        if (!node.incoming) ready.insert(id);
    std::vector<std::size_t> order;
    std::size_t visited = 0;
    while (!ready.empty()) {
        const auto source = *ready.begin();
        ready.erase(ready.begin());
        ++visited;
        auto& edges = nodes.at(source).outgoing;
        std::ranges::sort(edges, {}, [&](std::size_t index) { return drives[index].id; });
        for (const auto index : edges) {
            order.push_back(index);
            const auto& binding = std::get<DriveDefinition>(drives[index].rig);
            if (binding.property == AnimationChannel::control_value && !--nodes.at(binding.target).incoming)
                ready.insert(binding.target);
        }
    }
    if (visited != nodes.size()) {
        const auto cycle = std::ranges::find_if(nodes, [](const auto& node) { return node.second.incoming > 0; });
        return error(ProjectErrorCode::cycle, "Driven control cycle near control sequence " +
                                              std::to_string(cycle->first.sequence));
    }
    return order;
}

double control_value_for(const ControlDefinition& definition, double value) {
    if (definition.clamp)
        value = std::clamp(value, definition.minimum, definition.maximum);
    if (definition.kind == ControlValueKind::boolean)
        return value >= 0.5 ? 1.0 : 0.0;
    return definition.kind == ControlValueKind::discrete ? std::round(value) : value;
}


bool finite(Vector2 p) { return std::isfinite(p.x) && std::isfinite(p.y); }
bool finite(Transform2D t) {
    const auto [a, b, c, d] = t.linear;
    return finite(t.translation) && std::isfinite(a) && std::isfinite(b) && std::isfinite(c) &&
           std::isfinite(d);
}
auto triangulate_attachment(std::span<const Vector2> polygon) {
    std::vector<MeshVertex> vertices;
    std::vector<MeshVertexId> boundary;
    for (const auto point : polygon) {
        const MeshVertexId id{1, vertices.size() + 1};
        vertices.push_back({id, point, {}, {}});
        boundary.push_back(id);
    }
    return triangulate_mesh_boundary(vertices, boundary);
}
bool unit(double v) { return v >= 0 && v <= 1; }
bool color(const std::array<double, 4>& c) { return std::ranges::all_of(c, unit); }
Matrix2 rotation(double angle) { return Transform2D::from_components({}, angle).linear; }
double angle(Vector2 v) { return std::atan2(v.y, v.x); }
double length(Vector2 v) { return std::hypot(v.x, v.y); }
struct Components {
    double angle, sx, sy, shear;
};
std::optional<Components> decompose(Matrix2 m) {
    const auto sx = std::hypot(m.m00, m.m10);
    if (sx == 0 || !std::isfinite(sx))
        return {};
    const auto x = m.m00 / sx, y = m.m10 / sx;
    const auto sy = -y * m.m01 + x * m.m11, shear = x * m.m01 + y * m.m11;
    if (sy == 0 || !std::isfinite(sy) || !std::isfinite(shear))
        return {};
    return Components{std::atan2(y, x), sx, sy, shear};
}
bool similarity(Matrix2 m) {
    const auto decomposition = decompose(m);
    return decomposition && std::abs(std::abs(decomposition->sy) / decomposition->sx - 1) < 1e-9 &&
           std::abs(decomposition->shear / decomposition->sx) < 1e-9;
}
} // namespace

double sample_drive_response(const DriveDefinition& binding, double input) {
    const auto next = std::ranges::upper_bound(binding.response, input, {}, &ResponseKey::input);
    if (next == binding.response.begin())
        return binding.response.front().output;
    const auto& first = *std::prev(next);
    if (next == binding.response.end() || binding.interpolation == ResponseInterpolation::stepped)
        return first.output;
    auto t = (input - first.input) / (next->input - first.input);
    if (binding.interpolation == ResponseInterpolation::smooth)
        t = t * t * (3 - 2 * t);
    return std::lerp(first.output, next->output, t);
}


ProjectResult<Transform2D> character_setup(Transform2D base, const CharacterBoneOverride& value) {
    auto result = value.setup.value_or(base);
    if (value.translation)
        result.translation = *value.translation;
    if (value.rotation || value.scale) {
        const auto linear = result.linear;
        const auto width = std::hypot(linear.m00, linear.m10);
        const auto alpha =
            width != 0 ? std::atan2(linear.m10, linear.m00) : std::atan2(-linear.m01, linear.m11);
        const auto basis = rotation(alpha);
        const Matrix2 inverse_basis{basis.m00, basis.m10, basis.m01, basis.m11};
        auto stretch = inverse_basis * linear;
        if (value.scale) {
            stretch.m00 = value.scale->x;
            stretch.m11 = value.scale->y;
        }
        stretch.m10 = 0;
        result.linear = rotation(value.rotation.value_or(alpha)) * stretch;
    }
    if (!finite(result))
        return error(invalid_transform, "Character setup exceeds finite range");
    return result;
}

Transform2D inherited_transform(Transform2D parent, Inheritance mode) noexcept {
    if (mode == Inheritance::full)
        return parent;
    if (mode == Inheritance::translation_only)
        return {{}, parent.translation};
    const auto& m = parent.linear;
    const auto width = std::hypot(m.m00, m.m10);
    const auto height = std::hypot(m.m01, m.m11);
    const auto theta = width > 0 ? std::atan2(m.m10, m.m00) : height > 0 ? std::atan2(-m.m01, m.m11) : 0;
    const auto basis = rotation(theta);
    const Matrix2 transposed{basis.m00, basis.m10, basis.m01, basis.m11};
    const auto upper = transposed * m;
    if (mode == Inheritance::no_rotation_or_reflection)
        return {{width, upper.m01, 0, std::abs(upper.m11)}, parent.translation};
    if (mode == Inheritance::no_scale && upper.m11 < 0)
        return {basis * Matrix2{1, 0, 0, -1}, parent.translation};
    return {basis, parent.translation};
}

ProjectResult<std::vector<UpdateTransform>> keep_children_in_place(const Project& project,
                                                                   std::span<const UpdateTransform> edits,
                                                                   const std::map<ObjectId, BoneFrames>& posed) {
    std::map<ObjectId, Transform2D> locals;
    for (const auto& edit : edits) locals.insert_or_assign(edit.id, edit.local);
    std::vector<UpdateTransform> kept;
    // World transform with the edits and the children kept so far.
    const auto world = [&](this const auto& self, ObjectId id) -> Transform2D {
        const auto record = project.object(id);
        if (!record) return {};
        const auto parent = record->parent ? self(record->parent) : Transform2D{};
        const auto* bone = std::get_if<BoneDefinition>(&record->rig);
        const auto found = locals.find(id);
        return (bone ? inherited_transform(parent, bone->inheritance) : parent) *
               (found == locals.end() ? record->local : found->second);
    };
    // The child keeps its place when its local transform absorbs the change of its parent frame.
    const auto keep = [&](const ObjectRecord& child, Transform2D before, Transform2D after) -> ProjectResult<void> {
        if (locals.contains(child.id)) return {};
        const auto inverse = after.inverse();
        if (!inverse)
            return std::unexpected(ProjectError{ProjectErrorCode::singular_parent,
                                                "The children cannot stay in place with this scale."});
        const auto change = *inverse * before;
        const auto still = [&](Vector2 point) {
            const auto moved = change.local_to_world(point) - point;
            return std::hypot(moved.x, moved.y) <= 1e-9;
        };
        if (still({0, 0}) && still({1, 0}) && still({0, 1})) return {};
        const auto local = change * child.local;
        locals.emplace(child.id, local);
        kept.push_back({child.id, local});
        return {};
    };
    const auto is_image = [&](const ObjectRecord& record) {
        if (std::holds_alternative<RegionDefinition>(record.rig)) return true;
        const auto* attachment = std::get_if<MeshAttachmentDefinition>(&record.rig);
        const auto mesh = attachment ? project.object(attachment->mesh) : std::nullopt;
        const auto* geometry = mesh ? std::get_if<MeshDefinition>(&mesh->rig) : nullptr;
        return geometry && geometry->bones.empty();
    };
    // Parents first, because an edited child sees the edited parent.
    std::vector<ObjectId> bones;
    for (const auto id : project.traversal())
        if (std::ranges::contains(edits, id, &UpdateTransform::id)) bones.push_back(id);
    for (const auto id : bones) {
        const auto record = project.object(id);
        if (!record || !std::holds_alternative<BoneDefinition>(record->rig)) continue;
        BoneFrames frame;
        if (const auto found = posed.find(id); found != posed.end()) frame = found->second;
        else {
            const auto before = project.world_transform(id);
            if (!before) return std::unexpected(before.error());
            frame = {*before, world(id)};
        }
        for (const auto child : project.children(id)) {
            const auto row = project.object(child);
            if (!row) continue;
            if (const auto* bone = std::get_if<BoneDefinition>(&row->rig)) {
                if (auto result = keep(*row, inherited_transform(frame.before, bone->inheritance),
                                       inherited_transform(frame.after, bone->inheritance)); !result)
                    return std::unexpected(result.error());
            } else if (std::holds_alternative<SlotDefinition>(row->rig)) {
                for (const auto image : project.children(child)) {
                    const auto item = project.object(image);
                    if (!item || !is_image(*item)) continue;
                    if (auto result = keep(*item, frame.before * row->local, frame.after * row->local); !result)
                        return std::unexpected(result.error());
                }
            }
        }
    }
    return kept;
}

ProjectResult<void> validate_rig(std::span<const ObjectRecord> records) {
    std::map<ObjectId, const ObjectRecord*> nodes;
    bool has_rig = false;
    for (const auto& record : records) {
        nodes.emplace(record.id, &record);
        has_rig |= record.rig.index() != 0;
    }
    if (!has_rig)
        return {};
    const auto get = [&](ObjectId id) -> const ObjectRecord* {
        const auto found = nodes.find(id);
        return found == nodes.end() ? nullptr : found->second;
    };
    const auto kind = [&](ObjectId id) {
        const auto node = get(id);
        return node ? node->rig.index() : std::size_t{0};
    };
    std::map<ObjectId, ObjectId> owners;
    const auto owner = [&](ObjectId id) {
        std::vector<ObjectId> chain;
        while (id && !owners.contains(id)) {
            const auto node = get(id);
            if (!node || chain.size() > records.size())
                return ObjectId{};
            chain.push_back(id);
            if (node->rig.index() == 1) {
                for (const auto member : chain)
                    owners.emplace(member, id);
                return id;
            }
            id = node->parent;
        }
        const auto root = id ? owners.at(id) : ObjectId{};
        for (const auto member : chain)
            owners.emplace(member, root);
        return root;
    };
    std::map<ObjectId, Transform2D> path_bind_cache;
    const auto path_bind = [&](ObjectId bone) -> std::optional<Transform2D> {
        std::vector<const ObjectRecord*> chain;
        auto current = bone;
        while (kind(current) == 2 && !path_bind_cache.contains(current)) {
            if (chain.size() >= records.size()) return {};
            const auto* record = get(current);
            chain.push_back(record);
            current = record->parent;
        }
        Transform2D world;
        if (const auto cached = path_bind_cache.find(current); cached != path_bind_cache.end())
            world = cached->second;
        else if (kind(current) == 1) world = get(current)->local;
        else return {};
        for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
            const auto* record = *it;
            world = inherited_transform(world, std::get<BoneDefinition>(record->rig).inheritance) * record->local;
            path_bind_cache.emplace(record->id, world);
        }
        return world;
    };
    const auto descendant = [&](ObjectId node, ObjectId ancestor) {
        for (std::size_t hop = 0; node && hop <= records.size(); ++hop) {
            if (node == ancestor)
                return true;
            const auto record = get(node);
            node = record ? record->parent : ObjectId{};
        }
        return false;
    };
    std::set<ObjectId> fallback;
    std::vector<ObjectRecord> drive_records;
    std::set<std::pair<ObjectId, std::uint64_t>> stack_strengths;
    std::set<std::pair<ObjectId, MeshVertexId>> ffd_bindings;
    std::set<std::tuple<ObjectId, std::uint32_t, std::uint32_t>> warp_bindings;
    std::map<DocumentId, AssetId> external_sources;
    std::map<ObjectId, std::vector<const ObjectRecord*>> constraints;
    for (const auto& r : records) {
        const auto parent_kind = kind(r.parent);
        if (const auto* sequence = image_sequence(r.rig)) {
            if (sequence->frames.empty() ? *sequence != ImageSequence{} :
                sequence->frames.size() > max_sequence_frames || sequence->index >= sequence->frames.size() ||
                !std::isfinite(sequence->rate) || sequence->rate < 0 || sequence->rate > max_sequence_rate ||
                static_cast<unsigned>(sequence->mode) > static_cast<unsigned>(SequenceMode::loop) ||
                std::ranges::any_of(sequence->frames, [](AssetId asset_id) { return !asset_id; }))
                return error(malformed, "Invalid image sequence settings");
        }
        switch (r.rig.index()) {
        case 0:
            if (parent_kind)
                return error(invalid_reference, "Generic nodes cannot be children of rig nodes");
            break;
        case 1:
            if (r.parent)
                return error(invalid_reference, "Skeletons must be project roots");
            break;
        case 2: {
            const auto& bone = std::get<BoneDefinition>(r.rig);
            if (parent_kind != 1 && parent_kind != 2)
                return error(invalid_reference, "Bone needs a skeleton or bone parent");
            if (!(bone.length >= 0) || !std::isfinite(bone.length) || bone.display_rgb > 0xffffff ||
                static_cast<unsigned>(bone.inheritance) > 4)
                return error(malformed, "Invalid bone properties");
            break;
        }
        case 3: {
            const auto& slot = std::get<SlotDefinition>(r.rig);
            if (parent_kind != 2)
                return error(invalid_reference, "Slot needs a bone parent");
            if (!project_detail::valid_text(slot.key) || !color(slot.tint) ||
                !std::ranges::all_of(slot.secondary_tint, unit) ||
                static_cast<unsigned>(slot.blend) > 3)
                return error(malformed, "Invalid slot material");
            break;
        }
        case 4: {
            const auto& region = std::get<RegionDefinition>(r.rig);
            if (parent_kind != 3 || !r.asset)
                return error(invalid_reference, "Region needs a slot parent and image asset");
            if (!finite(region.dimensions) || !(region.dimensions.x > 0 && region.dimensions.y > 0) ||
                !unit(region.pivot.x) || !unit(region.pivot.y) || !color(region.uv) || !color(region.tint))
                return error(malformed, "Invalid region dimensions, pivot, UV or tint");
            break;
        }
        case 5: {
            const auto& skin = std::get<SkinDefinition>(r.rig);
            if (parent_kind != 1)
                return error(invalid_reference, "Skin needs a skeleton parent");
            if (skin.fallback && !fallback.insert(r.parent).second)
                return error(duplicate, "Multiple fallback skins");
            const auto valid_members = [&](const auto& members, std::size_t expected_kind) {
                std::set<ObjectId> unique;
                return std::ranges::all_of(members, [&](ObjectId member) {
                    return kind(member) == expected_kind && owner(member) == r.parent && unique.insert(member).second;
                });
            };
            if (!valid_members(skin.bones, 2) || !valid_members(skin.constraints, 6))
                return error(invalid_reference, "Skin members must be unique bones or constraints in the same rig");
            std::set<std::pair<ObjectId, std::string>> keys;
            for (const auto& entry : skin.entries) {
                if (kind(entry.slot) != 3 || (kind(entry.region) != 4 && kind(entry.region) != 10 && kind(entry.region) != 19 && kind(entry.region) != 20 && kind(entry.region) != 21) ||
                    get(entry.region)->parent != entry.slot || owner(entry.slot) != r.parent)
                    return error(invalid_reference, "Invalid skin mapping reference");
                if (entry.key.empty() || !project_detail::valid_text(entry.key))
                    return error(malformed, "Invalid skin mapping key");
                if (!keys.emplace(entry.slot, entry.key).second)
                    return error(duplicate, "Duplicate skin mapping key");
            }
            break;
        }
        case 6: {
            const auto& c = std::get<ConstraintDefinition>(r.rig);
            if (parent_kind != 1 || kind(c.bone) != 2 || owner(c.bone) != r.parent ||
                (c.target && (kind(c.target) != (c.kind == ConstraintKind::path ? 21U : 2U) || owner(c.target) != r.parent)))
                return error(invalid_reference, "Constraint references must belong to this skeleton");
            if (c.kind == ConstraintKind::two_bone && (kind(c.child) != 2 || get(c.child)->parent != c.bone))
                return error(invalid_reference, "Two-bone IK requires a direct child");
            if (c.kind != ConstraintKind::two_bone && c.child)
                return error(invalid_reference, "Only two-bone IK uses a child bone");
            if (c.kind == ConstraintKind::transform && !c.target)
                return error(invalid_reference, "Transform constraint needs a target bone");
            if (static_cast<unsigned>(c.kind) > 4 || !unit(c.mix) || (c.bend != 1 && c.bend != -1) ||
                !finite(c.position) || !finite(c.offset) || !color(c.influences) ||
                !std::isfinite(c.softness) || c.softness < 0 ||
                (c.kind != ConstraintKind::two_bone && (c.compress || c.stretch || c.softness != 0)))
                return error(malformed, "Invalid constraint values");
            if (c.kind == ConstraintKind::physics) {
                const auto parameter = [](double value) { return value >= 0 && value <= 1000; };
                if (c.target || !parameter(c.physics_inertia) || !parameter(c.physics_damping) ||
                    !parameter(c.physics_strength) || !finite(c.physics_force) ||
                    std::abs(c.physics_force.x) > 1e6 || std::abs(c.physics_force.y) > 1e6)
                    return error(malformed, "Invalid physics constraint settings");
            }
            if (c.kind == ConstraintKind::path) {
                if (!c.target || c.path_bones.empty() || c.path_bones.front() != c.bone ||
                    !std::isfinite(c.path_position) || !std::isfinite(c.path_spacing) ||
                    !unit(c.path_rotation_mix))
                    return error(malformed, "Invalid path constraint settings");
                std::set<ObjectId> chain;
                for (std::size_t i = 0; i < c.path_bones.size(); ++i) {
                    const auto bone = c.path_bones[i];
                    if (kind(bone) != 2 || owner(bone) != r.parent ||
                        !chain.insert(bone).second)
                        return error(invalid_reference, "Path constraint needs unique same-rig bones");
                }
            } else if (!c.path_bones.empty()) return error(malformed, "Only path constraints have a path chain");
            if (c.enabled)
                constraints[r.parent].push_back(&r);
            break;
        }
        case 7: {
            const auto& character = std::get<CharacterDefinition>(r.rig);
            if (r.parent || !character.skeleton ||
                (character.external ? !r.asset || !character.external->document
                                    : r.asset || kind(character.skeleton) != 1))
                return error(invalid_reference, "Character needs a valid rig reference and must be a root");
            if (character.skin != ObjectId{} && !character.skin)
                return error(invalid_reference, "Invalid character skin identity");
            if (character.external) {
                const auto [known, inserted] =
                    external_sources.emplace(character.external->document, r.asset);
                if (!inserted && known->second != r.asset)
                    return error(duplicate, "External rig document identity occurs at distinct asset paths");
            }
            if (!character.external && character.skin &&
                (kind(character.skin) != 5 || owner(character.skin) != character.skeleton))
                return error(invalid_reference, "Character skin must belong to its referenced rig");
            for (const auto& [id, change] : character.bones) {
                if (!id || (!character.external && (kind(id) != 2 || owner(id) != character.skeleton)))
                    return error(invalid_reference, "Missing rig bone for character " + r.name);
                if ((!change.setup && !change.length && !change.translation && !change.rotation &&
                     !change.scale) ||
                    (change.setup && !finite(*change.setup)) ||
                    (change.translation && !finite(*change.translation)) ||
                    (change.rotation && !std::isfinite(*change.rotation)) ||
                    (change.scale && !finite(*change.scale)) ||
                    (change.length && (!std::isfinite(*change.length) || *change.length < 0)))
                    return error(malformed, "Invalid character bone override");
                if (!character.external && !character_setup(get(id)->local, change))
                    return error(invalid_transform, "Character bone setup is outside the finite range");
            }
            for (const auto& [id, change] : character.regions) {
                if (!id || (!character.external && ((kind(id) != 4 && kind(id) != 10) || owner(id) != character.skeleton)))
                    return error(invalid_reference,
                                 "Character appearance must reference a region in its rig");
                if ((!change.image && !change.offset && !change.uv_transform) || (change.offset && !finite(*change.offset)) ||
                    (change.uv_transform && (!finite(*change.uv_transform) || (!character.external && kind(id) != 10))))
                    return error(malformed, "Invalid character region override");
            }
            for (const auto& [id, change] : character.constraints) {
                if (!id || (!character.external && (kind(id) != 6 || owner(id) != character.skeleton)))
                    return error(invalid_reference,
                                 "Character override must reference a constraint in its rig");
                if ((!change.mix && !change.bend) || (change.mix && !unit(*change.mix)) ||
                    (change.bend && *change.bend != 1 && *change.bend != -1))
                    return error(malformed, "Invalid character constraint override");
            }
            for (const auto& [id, value] : character.controls) {
                if (!id || (!character.external && (kind(id) != 14 || owner(id) != character.skeleton)))
                    return error(invalid_reference, "Missing rig control for character " + r.name);
                if (!std::isfinite(value) || (!character.external &&
                    value != control_value_for(std::get<ControlDefinition>(get(id)->rig), value)))
                    return error(malformed, "Invalid character control setup value");
            }
            for (const auto& [id, weights] : character.mesh_weights) {
                if (!id || (!character.external && (kind(id) != 9 || owner(id) != character.skeleton)))
                    return error(invalid_reference, "Character weight override references a missing mesh");
                const auto* mesh = character.external ? nullptr : &std::get<MeshDefinition>(get(id)->rig);
                if (weights.vertices.empty())
                    return error(malformed, "Character mesh override must contain at least one vertex");
                if (mesh && mesh->topology_revision != weights.topology_revision)
                    return error(invalid_reference, "Character weight override topology revision is incompatible");
                for (const auto& [vertex, influences] : weights.vertices) {
                    if (!vertex || (mesh && std::ranges::find(mesh->vertices, vertex, &MeshVertex::id) == mesh->vertices.end()))
                        return error(invalid_reference, "Character weight override references a missing vertex");
                    std::set<ObjectId> seen;
                    double total = 0;
                    for (const auto& influence : influences) {
                        const auto bind = mesh ? std::ranges::find(mesh->bones, influence.bone, &MeshBindBone::id)
                                               : std::vector<MeshBindBone>::const_iterator{};
                        if (!influence.bone || (mesh && (bind == mesh->bones.end() || !bind->world.inverse())))
                            return error(invalid_reference, "Character weight override references an unbound bone");
                        if (!seen.insert(influence.bone).second || !std::isfinite(influence.weight) || influence.weight < 0)
                            return error(malformed, "Invalid or duplicate character influence");
                        total += influence.weight;
                    }
                    if (!influences.empty() && (!std::isfinite(total) || total <= 0))
                        return error(malformed, "Character influences need a finite positive sum");
                }
            }
            break;
        }
        case 8: {
            const auto& clip = std::get<AnimationDefinition>(r.rig);
            if (r.parent || kind(clip.rig) != 1)
                return error(invalid_reference, "Animation must reference an embedded rig");
            for (const auto& track : clip.tracks) {
                const auto* target = get(track.target);
                if (!target || owner(track.target) != clip.rig || !animation_target_matches(track.channel, target->rig))
                    return error(invalid_reference, "Missing or incompatible animation channel target in clip " + r.name);
                if (track.channel == AnimationChannel::sequence_index)
                    for (const auto& key : track.keys) {
                        const auto* value = std::get_if<double>(&key.value);
                        if (!value || !(*value >= 0 && *value < static_cast<double>(image_sequence(target->rig)->frames.size())))
                            return error(malformed, "Sequence key index exceeds the frame list");
                    }
                if (animation_channel_info(track.channel).target == AnimationTarget::control) {
                    const auto& control = std::get<ControlDefinition>(get(track.target)->rig);
                    if (control.kind != ControlValueKind::scalar)
                        for (const auto& key : track.keys) {
                            const auto value = std::get_if<double>(&key.value);
                            if (!value || !std::isfinite(*value) || key.interpolation != Interpolation::stepped ||
                                *value != control_value_for(control, *value))
                                return error(malformed, "Discrete control tracks require valid stepped values");
                        }
                }
            }
            if (auto checked = validate_animation(clip); !checked)
                return checked;
            break;
        }
        case 9: {
            const auto& mesh = std::get<MeshDefinition>(r.rig);
            if (parent_kind != 1 || r.asset)
                return error(invalid_reference, "Mesh assets need a skeleton parent");
            if (mesh.vertices.size() < 3 || mesh.triangles.empty())
                return error(malformed, "A mesh asset needs at least one face");
            for (const auto& [key, value] : mesh.metadata)
                if (key.empty() || !project_detail::valid_text(key) || !project_detail::valid_text(value))
                    return error(malformed, "Invalid mesh metadata");
            for (const auto& bone : mesh.bones)
                if (kind(bone.id) != 2 || owner(bone.id) != r.parent)
                    return error(invalid_reference, "Mesh bind bones must belong to the same skeleton");
            std::set<std::array<MeshVertexId, 2>> edges;
            for (const auto& edge : mesh.edges)
                if (!(edge[0] < edge[1]) || !edges.insert(edge).second || std::ranges::any_of(edge, [&](MeshVertexId id) {
                        return std::ranges::find(mesh.vertices, id, &MeshVertex::id) == mesh.vertices.end();
                    }))
                    return error(malformed, "Invalid mesh edge");
            std::set<std::uint64_t> operations;
            std::set<DeformerKind> unique;
            for (const auto& operation : mesh.stack) {
                if (!operation.id || !operations.insert(operation.id).second ||
                    static_cast<unsigned>(operation.kind) > static_cast<unsigned>(DeformerKind::skinning) ||
                    !unit(operation.strength) || !finite(operation.affine))
                    return error(malformed, "Invalid deformation stack operation");
                if (operation.kind != DeformerKind::affine && !unique.insert(operation.kind).second)
                    return error(duplicate, "Deformation stack repeats a single-instance stage");
                if (operation.kind == DeformerKind::skinning &&
                    (!operation.enabled || operation.strength != 1 || &operation != &mesh.stack.back()))
                    return error(invalid_reference, "Skinning must be an enabled terminal operation at full strength");
            }
            if (!mesh.stack.empty() && !unique.contains(DeformerKind::skinning))
                return error(invalid_reference, "An explicit deformation stack must end with skinning");
            const auto compiled = compile_mesh({r.id, mesh.topology_revision, mesh.vertices, mesh.triangles},
                                               mesh.mesh_to_bind, mesh.bones);
            if (!compiled)
                return std::unexpected(compiled.error());
            break;
        }
        case 10: {
            const auto& attachment = std::get<MeshAttachmentDefinition>(r.rig);
            if (parent_kind != 3 || !r.asset || kind(attachment.mesh) != 9 ||
                owner(attachment.mesh) != owner(r.id))
                return error(invalid_reference, "Mesh attachments need a slot, an image and a mesh in the same skeleton");
            if (attachment.inherit_sequence && !attachment.source_attachment)
                return error(invalid_reference, "Sequence inheritance requires a source attachment");
            if (attachment.source_attachment) {
                if (attachment.source_attachment == r.id || kind(attachment.source_attachment) != 10 ||
                    owner(attachment.source_attachment) != owner(r.id))
                    return error(invalid_reference, "Linked mesh source must be a different attachment in the same skeleton");
                const auto& source = std::get<MeshAttachmentDefinition>(get(attachment.source_attachment)->rig);
                if (source.mesh != attachment.mesh || source.source_attachment)
                    return error(invalid_reference, "Linked mesh source must directly reference the same mesh");
            }
            if (!color(attachment.tint) || !finite(attachment.uv_transform))
                return error(malformed, "Invalid mesh attachment tint or UV transform");
            break;
        }
        case 11: {
            const auto& binding = std::get<FfdVertexDefinition>(r.rig);
            if (parent_kind != 9 || r.asset)
                return error(invalid_reference, "FFD vertex properties need a mesh asset parent");
            const auto& mesh = std::get<MeshDefinition>(get(r.parent)->rig);
            if (std::ranges::find(mesh.vertices, binding.vertex, &MeshVertex::id) == mesh.vertices.end())
                return error(invalid_reference, "FFD property references a missing mesh vertex");
            if (!finite(binding.offset))
                return error(malformed, "FFD setup offset is not finite");
            if (!ffd_bindings.emplace(r.parent, binding.vertex).second)
                return error(duplicate, "Mesh vertex has more than one FFD property");
            break;
        }
        case 12: {
            const auto& warp = std::get<WarpDefinition>(r.rig);
            if ((parent_kind != 9 && parent_kind != 12) || r.asset)
                return error(invalid_reference, "A warp needs a mesh asset or warp parent");
            if (!warp.additional_meshes.empty() && parent_kind != 9)
                return error(invalid_reference, "Only a root warp can target additional meshes");
            std::set<ObjectId> targets{r.parent};
            for (const auto target : warp.additional_meshes)
                if (kind(target) != 9 || owner(target) != owner(r.id) || !targets.insert(target).second)
                    return error(invalid_reference, "Warp targets must be distinct meshes in the same skeleton");
            if (!unit(warp.strength))
                return error(malformed, "Warp strength must be in [0, 1]");
            if (const auto checked = compile_warp(warp.grid, {}); !checked)
                return std::unexpected(checked.error());
            break;
        }
        case 13: {
            const auto& point = std::get<WarpPointDefinition>(r.rig);
            if (parent_kind != 12 || r.asset)
                return error(invalid_reference, "A warp point needs a lattice parent");
            const auto& grid = std::get<WarpDefinition>(get(r.parent)->rig).grid;
            if (point.column >= grid.columns || point.row >= grid.rows || !finite(point.offset))
                return error(malformed, "Warp point lies outside the control grid or has an invalid offset");
            if (!warp_bindings.emplace(r.parent, point.column, point.row).second)
                return error(duplicate, "More than one property refers to the same warp cell");
            break;
        }
        case 14: {
            const auto& control = std::get<ControlDefinition>(r.rig);
            if (parent_kind != 1 || r.asset)
                return error(invalid_reference, "A control needs a skeleton parent");
            if (!std::isfinite(control.value) || !std::isfinite(control.minimum) || !std::isfinite(control.maximum) ||
                control.minimum > control.maximum || control.value != control_value_for(control, control.value) ||
                static_cast<unsigned>(control.kind) > static_cast<unsigned>(ControlValueKind::discrete) ||
                !project_detail::valid_text(control.description) || !project_detail::valid_text(control.unit) ||
                !project_detail::valid_text(control.group) ||
                (control.kind == ControlValueKind::boolean && (control.minimum != 0 || control.maximum != 1)) ||
                (control.kind == ControlValueKind::discrete &&
                 (std::trunc(control.minimum) != control.minimum || std::trunc(control.maximum) != control.maximum)))
                return error(malformed, "Invalid rig control values, metadata or range");
            break;
        }
        case 15: {
            const auto& drive = std::get<DriveDefinition>(r.rig);
            const auto* destination = get(drive.target);
            if (parent_kind != 1 || r.asset || kind(drive.source) != 14 || !destination ||
                !animation_target_matches(drive.property, destination->rig) ||
                animation_channel_info(drive.property).target == AnimationTarget::sequence ||
                drive.property >= AnimationChannel::path_position ||
                owner(drive.source) != r.parent || owner(drive.target) != r.parent)
                return error(invalid_reference, "Driven parameters need supported targets in the same skeleton");
            using enum AnimationChannel;
            if (drive.property == attachment) {
                if (drive.attachment_choices.empty() || drive.combination != DriveCombination::override_value ||
                    drive.interpolation != ResponseInterpolation::stepped)
                    return error(malformed, "Driven attachment selection requires choices and stepped overrides");
                std::set<std::string> keys;
                for (const auto& key : drive.attachment_choices)
                    if (!project_detail::valid_text(key) || !keys.insert(key).second)
                        return error(malformed, "Driven attachment choices must be unique valid strings");
            } else if (!drive.attachment_choices.empty()) {
                return error(malformed, "Only attachment selection uses choices");
            }
            if ((drive.property == draw_order || drive.property == ik_bend) &&
                (drive.interpolation != ResponseInterpolation::stepped ||
                 drive.combination != DriveCombination::override_value))
                return error(malformed, "Discrete driven properties require stepped overrides");
            if (drive.response.empty() || !std::isfinite(drive.scale) || !std::isfinite(drive.offset) ||
                static_cast<unsigned>(drive.combination) > static_cast<unsigned>(DriveCombination::multiply) ||
                static_cast<unsigned>(drive.interpolation) > static_cast<unsigned>(ResponseInterpolation::smooth))
                return error(malformed, "Invalid driven parameter curve or combination");
            double previous = -std::numeric_limits<double>::infinity();
            for (const auto& key : drive.response) {
                if (!std::isfinite(key.input) || !std::isfinite(key.output) || !(key.input > previous))
                    return error(malformed, "Driven curve needs increasing finite response keys");
                previous = key.input;
            }
            drive_records.push_back(r);
            break;
        }
        case 16: {
            const auto& binding = std::get<StackStrengthDefinition>(r.rig);
            if (parent_kind != 9 || r.asset)
                return error(invalid_reference, "Stack properties require a mesh parent");
            const auto& operations = std::get<MeshDefinition>(get(r.parent)->rig).stack;
            const auto operation = std::ranges::find(operations, binding.operation, &DeformerOperation::id);
            if (operation == operations.end() || operation->kind == DeformerKind::skinning ||
                !stack_strengths.emplace(r.parent, binding.operation).second)
                return error(invalid_reference, "Stack strength property needs a unique compatible operation");
            break;
        }
        case 17:
            if (parent_kind != 3 || r.asset)
                return error(invalid_reference, "A point attachment requires a slot and cannot reference an image");
            if (!r.local.inverse())
                return error(invalid_transform, "Point attachment orientation must be invertible");
            break;
        case 18:
            if (r.parent || !r.asset)
                return error(invalid_reference, "Reference images must be project roots with an asset");
            break;
        case 19:
        case 20: {
            const auto* mask = std::get_if<ClippingAttachmentDefinition>(&r.rig);
            const auto& polygon = mask ? mask->vertices : std::get<BoundingBoxAttachmentDefinition>(r.rig).vertices;
            if (mask && (kind(mask->end_slot) != 3 || mask->end_slot == r.parent ||
                         owner(mask->end_slot) != owner(r.parent)))
                return error(invalid_reference, "Clipping requires a distinct end slot in the same rig");
            if (parent_kind != 3 || r.asset)
                return error(invalid_reference, "A polygon attachment requires a slot and cannot reference an image");
            if (!r.local.inverse())
                return error(invalid_transform, "Polygon attachment transform must be invertible");
            if (polygon.size() < 3 || polygon.size() > 256)
                return error(malformed, "A polygon attachment requires 3–256 vertices");
            if (const auto triangles = triangulate_attachment(polygon); !triangles)
                return std::unexpected(triangles.error());
            break;
        }
        case 21: {
            const auto& path = std::get<PathAttachmentDefinition>(r.rig);
            if (parent_kind != 3 || r.asset)
                return error(invalid_reference, "A path requires a slot parent and no image");
            if (path.knots.size() < (path.closed ? 3U : 2U) || path.knots.size() > 256)
                return error(malformed, "A path requires 2–256 knots, at least three when closed");
            std::set<MeshVertexId> ids;
            for (const auto& knot : path.knots) {
                if (!knot.id || !ids.insert(knot.id).second)
                    return error(malformed, "Path knots require unique stable IDs");
                for (const auto* point : {&knot.position, &knot.incoming, &knot.outgoing}) {
                    std::set<ObjectId> bones;
                    double sum = 0;
                    if (!finite(point->position))
                        return error(malformed, "Path controls must be finite");
                    for (const auto& influence : point->influences) {
                        if (kind(influence.bone) != 2 || owner(influence.bone) != owner(r.id) ||
                            !bones.insert(influence.bone).second || !std::isfinite(influence.weight) ||
                            influence.weight < 0)
                            return error(malformed, "Path weights require unique same-rig bones and finite nonnegative weights");
                        if (influence.weight > 0) {
                            const auto bind = path_bind(influence.bone);
                            if (!bind || !bind->inverse())
                                return error(invalid_transform, "Weighted path bone has a singular rest transform");
                        }
                        sum += influence.weight;
                    }
                    if (!point->influences.empty() && (!(sum > 0) || !std::isfinite(sum)))
                        return error(malformed, "Weighted path controls require a positive finite weight sum");
                }
            }
            break;
        }
        default:
            return error(malformed, "Unknown rig node");
        }
    }
    std::map<ObjectId, std::vector<const SkinDefinition*>> skins_by_rig;
    std::map<ObjectId, std::set<ObjectId>> gated_by_rig;
    for (const auto& record : records)
        if (const auto* skin = std::get_if<SkinDefinition>(&record.rig)) {
            skins_by_rig[record.parent].push_back(skin);
            if (!skin->bones.empty()) gated_by_rig[record.parent].insert(skin->bones.begin(), skin->bones.end());
        }
    for (const auto& [rig, gated] : gated_by_rig) {
        auto choices = skins_by_rig.at(rig);
        const auto fallback_skin = std::ranges::find_if(choices, [](const auto* skin) { return skin->fallback; });
        const auto* default_skin = fallback_skin == choices.end() ? nullptr : *fallback_skin;
        choices.push_back(nullptr);
        for (const auto* selected : choices) {
            const auto active = [&](ObjectId bone) {
                for (; kind(bone) == 2; bone = get(bone)->parent)
                    if (gated.contains(bone) && (!selected ||
                        std::ranges::find(selected->bones, bone) == selected->bones.end())) return false;
                return true;
            };
            std::map<std::pair<ObjectId, std::string_view>, ObjectId> mappings;
            const auto collect = [&](const SkinDefinition* skin) {
                if (!skin) return;
                for (const auto& entry : skin->entries)
                    mappings.try_emplace({entry.slot, entry.key}, entry.region);
            };
            collect(selected);
            collect(default_skin);
            for (const auto& [slot_key, attachment_id] : mappings) {
                const auto* slot = get(slot_key.first);
                if (!std::get<SlotDefinition>(slot->rig).visible || !active(slot->parent)) continue;
                const auto* attachment = std::get_if<MeshAttachmentDefinition>(&get(attachment_id)->rig);
                if (!attachment || !attachment->visible) continue;
                const auto& mesh = std::get<MeshDefinition>(get(attachment->mesh)->rig);
                const auto valid_row = [&](const auto& influences) {
                    return std::ranges::all_of(influences, [&](const MeshInfluence& influence) {
                        return influence.weight <= 0 || active(influence.bone);
                    });
                };
                if (!std::ranges::all_of(mesh.vertices, [&](const auto& vertex) { return valid_row(vertex.influences); }))
                    return error(invalid_reference, "Visible skin mesh depends on an inactive weighted bone");
                for (const auto& record : records) {
                    const auto* character = std::get_if<CharacterDefinition>(&record.rig);
                    if (!character || character->external || character->skeleton != rig) continue;
                    const auto override = character->mesh_weights.find(attachment->mesh);
                    if (override != character->mesh_weights.end() &&
                        !std::ranges::all_of(override->second.vertices, [&](const auto& row) { return valid_row(row.second); }))
                        return error(invalid_reference, "Visible skin mesh override depends on an inactive weighted bone");
                }
            }
        }
    }
    if (const auto order = ordered_drives(drive_records); !order)
        return std::unexpected(order.error());
    for (auto& [root, group] : constraints) {
        static_cast<void>(root);
        std::ranges::sort(group, {}, [](const auto* r) {
            return std::pair{std::get<ConstraintDefinition>(r->rig).order, r->id};
        });
        for (std::size_t i = 0; i < group.size(); ++i) {
            const auto& reader = std::get<ConstraintDefinition>(group[i]->rig);
            if (!reader.target)
                continue;
            for (std::size_t j = i; j < group.size(); ++j) {
                const auto& writer = std::get<ConstraintDefinition>(group[j]->rig);
                const auto written = [&](ObjectId bone) {
                    const auto depends = [&](ObjectId writer_root) { return bone == writer_root || descendant(bone, writer_root); };
                    return depends(writer.bone) || std::ranges::any_of(writer.path_bones, depends);
                };
                bool reads_written_path_bone = false;
                if (reader.kind == ConstraintKind::path) {
                    const auto* path = get(reader.target);
                    const auto* slot = get(path->parent);
                    reads_written_path_bone = written(slot->parent);
                    for (const auto& knot : std::get<PathAttachmentDefinition>(path->rig).knots)
                        for (const auto* control : {&knot.position, &knot.incoming, &knot.outgoing})
                            for (const auto& influence : control->influences)
                                if (influence.weight > 0 && written(influence.bone)) reads_written_path_bone = true;
                }
                if (reads_written_path_bone || written(reader.target))
                    return error(cycle, "Constraint reads a target in its own or a later writer's subtree");
            }
        }
    }
    return {};
}

ProjectResult<std::shared_ptr<const CompiledRig>> compile_rig(const Project& project, ObjectId skeleton) {
    const auto root = project.object(skeleton);
    if (!root || !std::holds_alternative<SkeletonDefinition>(root->rig))
        return error(invalid_reference, "Expected a skeleton root");
    auto rig = std::make_shared<CompiledRig>();
    rig->origin_ = root->local;
    rig->document_ = project.id();
    rig->revision_ = project.revision();
    rig->skeleton_ = skeleton;
    rig->content_revision_ = project.rig_revision(skeleton).value();
    struct Visit {
        ObjectId id;
        std::optional<std::size_t> exit;
    };
    std::vector<Visit> stack;
    const auto descend = [&](ObjectId id) {
        const auto children = project.children(id);
        for (auto i = children.rbegin(); i != children.rend(); ++i)
            stack.push_back({*i, {}});
    };
    std::vector<ObjectRecord> mesh_records, ffd_records, warp_records, warp_point_records, drive_records, stack_records;
    descend(skeleton);
    while (!stack.empty()) {
        const auto step = stack.back();
        stack.pop_back();
        if (step.exit) {
            rig->bones_[*step.exit].subtree_end = rig->bones_.size();
            continue;
        }
        const auto value = project.object(step.id);
        if (!value)
            continue;
        const auto& r = *value;
        if (const auto bone = std::get_if<BoneDefinition>(&r.rig)) {
            const auto index = rig->bones_.size();
            rig->indices_.emplace(r.id, index);
            rig->bones_.push_back(
                {r.id, r.name,
                 r.parent == skeleton ? std::nullopt : std::optional{rig->indices_.at(r.parent)}, r.local,
                 *bone, index + 1});
            stack.push_back({{}, index});
            descend(r.id);
        } else if (const auto slot = std::get_if<SlotDefinition>(&r.rig)) {
            rig->slots_.push_back({r.id, rig->indices_.at(r.parent), *slot});
            descend(r.id);
        } else if (const auto region = std::get_if<RegionDefinition>(&r.rig)) {
            rig->regions_.emplace(r.id, CompiledRig::Region{r.id, r.parent, r.asset, r.local, *region});
        } else if (const auto path = std::get_if<PathAttachmentDefinition>(&r.rig)) {
            rig->path_attachments_.emplace(r.id, CompiledRig::PathAttachment{r.local, {}, *path, {}});
        } else if (const auto mask = std::get_if<ClippingAttachmentDefinition>(&r.rig)) {
            const auto triangles = triangulate_attachment(mask->vertices);
            if (!triangles) return std::unexpected(triangles.error());
            std::vector<std::uint32_t> indices;
            for (const auto& triangle : *triangles)
                for (auto vertex : triangle) indices.push_back(static_cast<std::uint32_t>(vertex.sequence - 1));
            rig->clip_attachments_.emplace(r.id, CompiledRig::ClipAttachment{r.local, *mask, std::move(indices)});
        } else if (const auto box = std::get_if<BoundingBoxAttachmentDefinition>(&r.rig)) {
            rig->hitbox_attachments_.emplace(r.id, CompiledRig::HitboxAttachment{r.local, *box});
        } else if (std::holds_alternative<PointAttachmentDefinition>(r.rig)) {
            const auto point_slot = project.object(r.parent);
            rig->point_attachments_.emplace(r.id, CompiledRig::PointAttachment{
                rig->indices_.at(point_slot->parent), r.local});
        } else if (std::holds_alternative<MeshDefinition>(r.rig)) {
            mesh_records.push_back(r);
            descend(r.id);
        } else if (std::holds_alternative<FfdVertexDefinition>(r.rig)) {
            ffd_records.push_back(r);
        } else if (const auto attachment = std::get_if<MeshAttachmentDefinition>(&r.rig)) {
            rig->mesh_attachments_.emplace(r.id, CompiledRig::MeshAttachment{r.asset, r.local, *attachment});
        } else if (std::holds_alternative<WarpDefinition>(r.rig)) {
            warp_records.push_back(r);
            descend(r.id);
        } else if (std::holds_alternative<WarpPointDefinition>(r.rig)) {
            warp_point_records.push_back(r);
        } else if (std::holds_alternative<StackStrengthDefinition>(r.rig)) {
            stack_records.push_back(r);
        } else if (std::holds_alternative<ControlDefinition>(r.rig)) {
            rig->controls_.push_back(r);
        } else if (std::holds_alternative<DriveDefinition>(r.rig)) {
            drive_records.push_back(r);
        } else if (std::holds_alternative<SkinDefinition>(r.rig)) {
            rig->skins_.push_back(r);
            auto& entries = std::get<SkinDefinition>(rig->skins_.back().rig).entries;
            std::ranges::sort(entries, {},
                              [](const SkinEntry& e) { return std::pair{e.slot, std::string_view{e.key}}; });
        } else if (std::holds_alternative<ConstraintDefinition>(r.rig))
            rig->constraints_.push_back(r);
    }
    std::vector<Transform2D> path_bind_world;
    if (!rig->path_attachments_.empty()) {
        path_bind_world.reserve(rig->bones_.size());
        for (const auto& bone : rig->bones_) {
            const auto parent = bone.parent ? path_bind_world[*bone.parent] : rig->origin_;
            path_bind_world.push_back(inherited_transform(parent, bone.definition.inheritance) * bone.setup);
        }
        for (auto& [id, path] : rig->path_attachments_) {
            const auto attachment = project.object(id);
            const auto slot = project.object(attachment->parent);
            path.bind = path_bind_world[rig->indices_.at(slot->parent)] * path.local;
            for (const auto& knot : path.definition.knots)
                for (const auto* point : {&knot.position, &knot.incoming, &knot.outgoing})
                    for (const auto& weight : point->influences) {
                        if (weight.weight == 0 || path.inverse_binds.contains(weight.bone)) continue;
                        const auto inverse = path_bind_world[rig->indices_.at(weight.bone)].inverse();
                        if (!inverse) return error(invalid_transform, "Weighted path bone has a singular rest transform");
                        path.inverse_binds.emplace(weight.bone, *inverse);
                    }
        }
    }
    for (const auto& record : mesh_records) {
        const auto& geometry = std::get<MeshDefinition>(record.rig);
        std::vector<MeshBindBone> palette;
        palette.reserve(rig->bones_.size());
        for (const auto& bone : rig->bones_)
            palette.push_back({bone.id, {}});
        for (const auto& bind : geometry.bones) {
            palette[rig->indices_.at(bind.id)] = bind;
            if (const auto inverse = bind.world.inverse())
                rig->mesh_bind_inverses_[record.id].emplace(bind.id, *inverse * geometry.mesh_to_bind);
        }
        const auto compiled = compile_mesh({record.id, geometry.topology_revision, geometry.vertices, geometry.triangles},
                                           geometry.mesh_to_bind, palette);
        if (!compiled)
            return std::unexpected(compiled.error());
        rig->meshes_.emplace(record.id, *compiled);
        if (!geometry.stack.empty())
            rig->mesh_stacks_.emplace(record.id, geometry.stack);
    }
    for (const auto& record : ffd_records) {
        const auto& binding = std::get<FfdVertexDefinition>(record.rig);
        const auto vertices = rig->meshes_.at(record.parent)->vertices();
        const auto vertex = std::ranges::find(vertices, binding.vertex, &CompiledMesh::Vertex::id);
        if (vertex == vertices.end())
            return error(invalid_reference, "Cannot compile a missing FFD vertex");
        rig->mesh_ffd_[record.parent].push_back(rig->ffd_vertices_.size());
        rig->ffd_vertices_.push_back({record.id, static_cast<std::size_t>(vertex - vertices.begin()), binding.offset});
    }
    struct WarpBinding {
        std::vector<std::pair<ObjectId, std::size_t>> targets;
        std::uint32_t columns;
    };
    std::map<ObjectId, WarpBinding> warp_indices;
    for (const auto& record : warp_records) {
        const auto& warp = std::get<WarpDefinition>(record.rig);
        const auto ancestor = warp_indices.find(record.parent);
        WarpBinding binding{{}, warp.grid.columns};
        const auto strength_source = rig->warps_.size();
        const auto add = [&](ObjectId mesh, std::optional<std::size_t> parent) -> ProjectResult<void> {
            const auto vertices = rig->meshes_.at(mesh)->vertices();
            std::vector<Vector2> rest;
            rest.reserve(vertices.size());
            std::ranges::transform(vertices, std::back_inserter(rest), &CompiledMesh::Vertex::rest);
            auto mapping = compile_warp(warp.grid, rest);
            if (!mapping)
                return std::unexpected(mapping.error());
            const auto index = rig->warps_.size();
            binding.targets.emplace_back(mesh, index);
            rig->mesh_warps_[mesh].push_back(index);
            rig->warps_.push_back({record.id, std::make_shared<const CompiledWarp>(std::move(*mapping)),
                                   warp.strength, warp.enabled, parent, strength_source, {}});
            return {};
        };
        if (ancestor == warp_indices.end()) {
            if (const auto primary = add(record.parent, {}); !primary)
                return std::unexpected(primary.error());
            for (const auto mesh : warp.additional_meshes)
                if (const auto target = add(mesh, {}); !target)
                    return std::unexpected(target.error());
        } else {
            for (const auto& [mesh, parent] : ancestor->second.targets)
                if (const auto target = add(mesh, parent); !target)
                    return std::unexpected(target.error());
        }
        warp_indices.emplace(record.id, std::move(binding));
    }
    for (const auto& record : warp_point_records) {
        const auto& point = std::get<WarpPointDefinition>(record.rig);
        const auto& binding = warp_indices.at(record.parent);
        for (const auto& target : binding.targets)
            rig->warps_[target.second].points.emplace_back(
                static_cast<std::size_t>(point.row) * binding.columns + point.column, rig->warp_points_.size());
        rig->warp_points_.push_back({record.id, point.offset});
    }
    std::ranges::sort(rig->slots_, {},
                      [](const auto& slot) { return std::pair{slot.definition.order, slot.id}; });
    std::ranges::sort(rig->constraints_, {}, [](const auto& r) {
        return std::pair{std::get<ConstraintDefinition>(r.rig).order, r.id};
    });
    rig->ordered_constraints_ = std::ranges::any_of(rig->constraints_, [](const auto& record) {
        const auto kind = std::get<ConstraintDefinition>(record.rig).kind;
        return kind == ConstraintKind::path || kind == ConstraintKind::physics;
    });
    if (!rig->constraints_.empty() && !rig->ordered_constraints_) {
        using Operation = CompiledRig::PoseOperation;
        constexpr auto none = CompiledRig::no_transform;
        const auto count = rig->bones_.size();
        std::vector<std::vector<std::size_t>> subscribers_by_value(count);
        std::vector<std::size_t> locals(count), final_worlds;
        std::iota(locals.begin(), locals.end(), 0);
        struct WorldVersion {
            std::size_t parent = none, local = none, output = none;
        };
        std::vector<WorldVersion> worlds(count);
        std::set<std::size_t> current_worlds;
        std::vector<std::size_t> path;
        const auto value = [&] {
            const auto index = subscribers_by_value.size();
            subscribers_by_value.emplace_back();
            return index;
        };
        const auto append = [&](const Operation& operation) {
            const auto index = rig->pose_operations_.size();
            rig->pose_operations_.push_back(operation);
            for (const auto input : {operation.parent, operation.local, operation.child, operation.target})
                if (input != none) {
                    auto& subscribers = subscribers_by_value[input];
                    if (subscribers.empty() || subscribers.back() != index)
                        subscribers.push_back(index);
                }
            return index;
        };
        // Materialize only the world versions read by a constraint or exposed as final outputs.
        const auto world_at = [&](std::size_t bone) {
            path.clear();
            auto current = std::optional{bone};
            while (current && !current_worlds.contains(*current)) {
                path.push_back(*current);
                current = rig->bones_[*current].parent;
            }
            auto parent = current ? worlds[*current].output : none;
            for (auto it = path.rbegin(); it != path.rend(); ++it) {
                const auto index = *it;
                const auto local = locals[index];
                auto& version = worlds[index];
                if (version.output == none || version.parent != parent || version.local != local) {
                    version = {parent, local, value()};
                    append({Operation::Kind::fk, index, parent, local, none, none, version.output, none});
                    ++rig->pose_fk_operations_;
                }
                parent = version.output;
                current_worlds.insert(index);
            }
            return parent;
        };
        for (std::size_t i = 0; i < rig->constraints_.size(); ++i) {
            const auto& c = std::get<ConstraintDefinition>(rig->constraints_[i].rig);
            const auto bone = rig->indices_.at(c.bone);
            const auto child = c.kind == ConstraintKind::two_bone ? rig->indices_.at(c.child) : none;
            const auto parent = rig->bones_[bone].parent;
            const auto parent_world = parent ? world_at(*parent) : none;
            auto target = none;
            if (c.target) {
                const auto target_bone = rig->indices_.at(c.target);
                target = c.kind == ConstraintKind::transform && c.local ? locals[target_bone]
                                                                         : world_at(target_bone);
            }
            const auto output = value();
            const auto child_output = child == none ? none : value();
            rig->constraint_operations_.push_back(append({Operation::Kind::constraint, i, parent_world,
                locals[bone], child == none ? none : locals[child],
                target, output, child_output}));
            locals[bone] = output;
            if (child != none)
                locals[child] = child_output;
            current_worlds.erase(current_worlds.lower_bound(bone),
                                 current_worlds.lower_bound(rig->bones_[bone].subtree_end));
        }
        final_worlds.reserve(count);
        for (std::size_t bone = 0; bone < count; ++bone)
            final_worlds.push_back(world_at(bone));
        rig->published_pose_values_.assign(subscribers_by_value.size(), none);
        for (std::size_t bone = 0; bone < count; ++bone) {
            rig->published_pose_values_[locals[bone]] = bone * 2;
            rig->published_pose_values_[final_worlds[bone]] = bone * 2 + 1;
        }
        rig->pose_edge_offsets_.reserve(subscribers_by_value.size() + 1);
        for (const auto& subscribers : subscribers_by_value) {
            rig->pose_edge_offsets_.push_back(rig->pose_edges_.size());
            rig->pose_edges_.insert(rig->pose_edges_.end(), subscribers.begin(), subscribers.end());
        }
        rig->pose_edge_offsets_.push_back(rig->pose_edges_.size());
    }
    for (const auto& record : stack_records) {
        const auto local_id = std::get<StackStrengthDefinition>(record.rig).operation;
        const auto& operations = rig->mesh_stacks_.at(record.parent);
        const auto operation = std::ranges::find(operations, local_id, &DeformerOperation::id);
        rig->stack_index_.emplace(std::pair{record.parent, local_id}, rig->stack_strengths_.size());
        rig->stack_strengths_.push_back({record.id, operation->strength});
    }
    const auto drive_order = ordered_drives(drive_records);
    if (!drive_order)
        return std::unexpected(drive_order.error());
    const auto position = [](const auto& records, ObjectId id, auto member) {
        return static_cast<std::size_t>(std::ranges::find(records, id, member) - records.begin());
    };
    for (const auto index : *drive_order) {
        const auto& drive = std::get<DriveDefinition>(drive_records[index].rig);
        const auto source = position(rig->controls_, drive.source, &ObjectRecord::id);
        std::size_t target = 0;
        switch (animation_channel_info(drive.property).target) {
        case AnimationTarget::bone: target = rig->indices_.at(drive.target); break;
        case AnimationTarget::slot: target = position(rig->slots_, drive.target, &CompiledRig::Slot::id); break;
        case AnimationTarget::constraint: target = position(rig->constraints_, drive.target, &ObjectRecord::id); break;
        case AnimationTarget::ffd: target = position(rig->ffd_vertices_, drive.target, &CompiledRig::FfdVertex::id); break;
        case AnimationTarget::warp: target = position(rig->warps_, drive.target, &CompiledRig::Warp::id); break;
        case AnimationTarget::warp_point: target = position(rig->warp_points_, drive.target, &CompiledRig::WarpPoint::id); break;
        case AnimationTarget::control: target = position(rig->controls_, drive.target, &ObjectRecord::id); break;
        case AnimationTarget::stack: target = position(rig->stack_strengths_, drive.target, &CompiledRig::StackStrength::id); break;
        case AnimationTarget::sequence:
        case AnimationTarget::invalid: return error(invalid_reference, "Invalid compiled drive target");
        }
        rig->drives_.push_back({drive_records[index].id, source, target, drive});
    }
    std::map<std::pair<ObjectId, AnimationChannel>, std::vector<std::size_t>> contributors;
    for (std::size_t i = 0; i < rig->drives_.size(); ++i) {
        const auto& binding = rig->drives_[i].binding;
        contributors[{binding.target, binding.property}].push_back(i);
    }
    for (auto& [property, indices] : contributors)
        rig->drive_groups_.push_back({property.first, property.second, std::move(indices)});
    // The last incoming control edge precedes every outgoing edge of that control.
    // Non-control properties have no dependents in the drive graph and can run afterward.
    std::ranges::sort(rig->drive_groups_, {}, [](const CompiledRig::DriveGroup& group) {
        return std::pair{group.property != AnimationChannel::control_value, group.contributors.back()};
    });
    rig->control_subscribers_.resize(rig->controls_.size());
    rig->driven_control_.resize(rig->controls_.size());
    for (std::size_t group_index = 0; group_index < rig->drive_groups_.size(); ++group_index) {
        const auto& group = rig->drive_groups_[group_index];
        if (group.property == AnimationChannel::control_value)
            rig->driven_control_[rig->drives_[group.contributors.front()].target] = true;
        for (const auto edge : group.contributors) {
            auto& subscribers = rig->control_subscribers_[rig->drives_[edge].source];
            if (subscribers.empty() || subscribers.back() != group_index)
                subscribers.push_back(group_index);
        }
    }
    return rig;
}

ProjectResult<ResolvedCharacter> CharacterRigCache::resolve(const Project& project, ObjectId id,
                                                            const Project* external) {
    const auto record = project.object(id);
    const auto* character = record ? std::get_if<CharacterDefinition>(&record->rig) : nullptr;
    if (!character)
        return error(invalid_reference, "Expected a linked character");
    if (character->external && (!external || external->id() != character->external->document ||
                                external->revision() != character->external->revision))
        return error(invalid_reference, "Missing or incompatible external rig snapshot");
    const auto& source = character->external ? *external : project;
    if (document_ != project.id()) {
        rigs_.clear();
        document_ = project.id();
    }
    const auto revision = source.rig_revision(character->skeleton);
    if (!revision)
        return error(invalid_reference, "The referenced rig root is missing");
    const auto key = std::tuple{source.id(), *revision, character->skeleton};
    std::erase_if(rigs_, [&](const auto& entry) {
        const auto& [doc, stamp, rig] = entry.first;
        return doc == source.id() && rig == character->skeleton && stamp != *revision;
    });
    auto& variants = rigs_[key];
    if (variants.empty()) {
        auto definition = compile_rig(source, character->skeleton);
        if (!definition)
            return std::unexpected(definition.error());
        auto preview = std::make_shared<CompiledRig>(**definition);
        preview->authoring_ = false;
        variants.push_back({{}, {}, std::move(preview)});
    }
    const auto& base = variants.front().definition;
    if (character->skin &&
        std::ranges::find(base->skins_, character->skin, &ObjectRecord::id) == base->skins_.end())
        return error(invalid_reference, "Character skin is missing from its source rig");
    for (const auto& [region, change] : character->regions) {
        if (change.uv_transform && !base->mesh_attachments_.contains(region))
            return error(invalid_reference, "Character UV adjustments require a mesh attachment");
        if (!base->regions_.contains(region) && !base->mesh_attachments_.contains(region))
            return error(invalid_reference, "Character override region is missing from its source rig");
    }
    auto effective = character->bones;
    for (auto i = effective.begin(); i != effective.end();) {
        const auto found = base->indices_.find(i->first);
        if (found == base->indices_.end())
            return error(invalid_reference, "Character override bone is missing from its source rig");
        const auto& bone = base->bones_[found->second];
        const auto setup = character_setup(bone.setup, i->second);
        if (!setup)
            return std::unexpected(setup.error());
        i->second.setup = *setup;
        i->second.translation.reset();
        i->second.rotation.reset();
        i->second.scale.reset();
        if (*setup == bone.setup)
            i->second.setup.reset();
        if (i->second.length == bone.definition.length)
            i->second.length.reset();
        if (!i->second.setup && !i->second.length)
            i = effective.erase(i);
        else
            ++i;
    }
    for (const auto& [control_id, value] : character->controls) {
        const auto at = std::ranges::find(base->controls_, control_id, &ObjectRecord::id);
        if (at == base->controls_.end() || value != control_value_for(std::get<ControlDefinition>(at->rig), value))
            return error(invalid_reference, "Character control override is incompatible with its source rig");
    }
    for (const auto& [mesh, weights] : character->mesh_weights) {
        const auto found = base->meshes_.find(mesh);
        if (found == base->meshes_.end() || found->second->topology_revision() != weights.topology_revision)
            return error(invalid_reference, "Character weight override topology revision is incompatible with its source");
        for (const auto& [vertex, influences] : weights.vertices) {
            if (std::ranges::none_of(found->second->vertices(), [&](const auto& v) { return v.id == vertex; }))
                return error(invalid_reference, "Character weight override references a missing source vertex");
            const auto palette = base->mesh_bind_inverses_.find(mesh);
            for (const auto& influence : influences)
                if (palette == base->mesh_bind_inverses_.end() || !palette->second.contains(influence.bone))
                    return error(invalid_reference, "Character weight override references an unbound source bone");
        }
    }
    if (character->external && !character->mesh_weights.empty() &&
        std::ranges::any_of(base->skins_, [](const auto& row) {
            return !std::get<SkinDefinition>(row.rig).bones.empty();
        })) {
        std::vector<ObjectRecord> records;
        std::vector<ObjectId> pending{character->skeleton};
        for (std::size_t i = 0; i < pending.size(); ++i) {
            const auto children = source.children(pending[i]);
            pending.insert(pending.end(), children.begin(), children.end());
            records.push_back(*source.object(pending[i]));
        }
        auto local = *character;
        local.external.reset();
        records.push_back({{}, "Character", {}, {}, {}, std::move(local)});
        if (const auto valid = validate_rig(records); !valid) return std::unexpected(valid.error());
    }
    auto constraints = character->constraints;
    for (auto i = constraints.begin(); i != constraints.end();) {
        const auto at = std::ranges::find(base->constraints_, i->first, &ObjectRecord::id);
        if (at == base->constraints_.end())
            return error(invalid_reference, "Character override constraint is missing from its source rig");
        const auto& c = std::get<ConstraintDefinition>(at->rig);
        if (i->second.mix == c.mix)
            i->second.mix.reset();
        if (i->second.bend == c.bend)
            i->second.bend.reset();
        if (!i->second.mix && !i->second.bend)
            i = constraints.erase(i);
        else
            ++i;
    }
    const auto match = std::ranges::find_if(variants, [&](const Variant& variant) {
        return effective == variant.bones && constraints == variant.constraints;
    });
    if (match != variants.end())
        return ResolvedCharacter{match->definition, character->skin, character->regions, character->controls, character->mesh_weights};
    auto compiled = std::make_shared<CompiledRig>(*base);
    for (const auto& [bone_id, change] : effective) {
        auto& bone = compiled->bones_[compiled->indices_.at(bone_id)];
        if (change.setup)
            bone.setup = *change.setup;
        if (change.length)
            bone.definition.length = *change.length;
    }
    for (auto& constraint_record : compiled->constraints_) {
        const auto found = constraints.find(constraint_record.id);
        if (found == constraints.end())
            continue;
        auto& c = std::get<ConstraintDefinition>(constraint_record.rig);
        if (found->second.mix)
            c.mix = *found->second.mix;
        if (found->second.bend)
            c.bend = *found->second.bend;
    }
    variants.push_back({std::move(effective), std::move(constraints), compiled});
    return ResolvedCharacter{std::move(compiled), character->skin, character->regions, character->controls, character->mesh_weights};
}

RigPose::RigPose(std::shared_ptr<const CompiledRig> definition, ObjectId skin,
                 std::map<ObjectId, CharacterRegionOverride> regions, std::map<ObjectId, double> controls,
                 std::map<ObjectId, CharacterMeshWeights> weights)
    : definition_(std::move(definition)), local_(definition_->bones_.size()), world_(local_.size()),
      bone_stamps_(local_.size()), overrides_(local_.size()),
      targets_(definition_->constraints_.size()), appearance_(std::move(regions)),
      weights_(std::move(weights)),
      default_skin_(skin), active_skin_(skin), last_dirty_(local_.size()) {
    for (const auto& [mesh, change] : weights_) {
        std::set<std::size_t> indices;
        for (const auto& [vertex, influences] : change.vertices) {
            static_cast<void>(vertex);
            for (const auto& influence : influences)
                if (const auto bone = definition_->indices_.find(influence.bone); bone != definition_->indices_.end())
                    indices.insert(bone->second);
        }
        weight_bones_.emplace(mesh, std::vector<std::size_t>(indices.begin(), indices.end()));
    }
    regions_.reserve(definition_->slots_.size());
    diagnostics_.reserve(definition_->constraints_.size());
    recomputed_constraints_.reserve(definition_->constraints_.size());
    recomputed_bones_.reserve(local_.size());
    if (!definition_->constraints_.empty()) {
        constraint_inputs_.resize(targets_.size());
        previous_targets_.resize(targets_.size());
        previous_constraint_settings_.resize(targets_.size());
        constraint_failed_.resize(targets_.size());
        constraint_ran_.resize(targets_.size());
        pose_values_.resize(definition_->published_pose_values_.size());
        pose_queued_.resize(definition_->pose_operations_.size());
        pose_queue_.reserve(definition_->pose_operations_.size());
    }
    reused_constraints_.reserve(definition_->constraints_.size());
    control_overrides_.resize(definition_->controls_.size());
    control_setup_.reserve(definition_->controls_.size());
    for (const auto& record : definition_->controls_) {
        const auto& control = std::get<ControlDefinition>(record.rig);
        const auto setup = controls.find(record.id);
        control_setup_.push_back(setup == controls.end() || !std::isfinite(setup->second) ? control.value
                                                                                        : control_value_for(control, setup->second));
    }
    update_skin_membership();
    evaluate();
}
std::optional<Transform2D> RigPose::bone_override(ObjectId id) const {
    const auto it = definition_->indices_.find(id);
    return it == definition_->indices_.end() ? std::nullopt : overrides_[it->second];
}
void RigPose::clear_override(ObjectId id) {
    const auto it = definition_->indices_.find(id);
    if (it == definition_->indices_.end())
        return;
    overrides_[it->second].reset();
    first_dirty_ = std::min(first_dirty_, it->second);
    const auto end = definition_->constraints_.empty() ? definition_->bones_[it->second].subtree_end : it->second + 1;
    last_dirty_ = std::max(last_dirty_, end);
}
void RigPose::preview_lengths(const LengthPreview& lengths) {
    if (lengths == length_preview_) return;
    length_preview_ = lengths;
    pose_graph_valid_ = false;
}
double RigPose::bone_length(std::size_t index) const {
    const auto& bone = definition_->bones_[index];
    if (!length_preview_.empty()) {
        const auto preview = length_preview_.find(bone.id);
        if (preview != length_preview_.end()) return preview->second;
    }
    return bone.definition.length;
}
void RigPose::preview_drives(const DrivePreview& values) {
    if (values == drive_preview_) return;
    for (std::size_t group = 0; group < definition_->drive_groups_.size(); ++group) {
        for (const auto index : definition_->drive_groups_[group].contributors) {
            const auto id = definition_->drives_[index].id;
            const auto before = drive_preview_.find(id);
            const auto after = values.find(id);
            if (before == drive_preview_.end() && after == values.end()) continue;
            if (before != drive_preview_.end() && after != values.end() && before->second == after->second) continue;
            if (index < drive_response_cache_.size()) drive_response_cache_[index].reset();
            if (group < drive_group_cache_.size()) drive_group_cache_[group].valid = false;
            drives_valid_ = false;
        }
    }
    drive_preview_ = values;
}
bool RigPose::override_bone(ObjectId id, Transform2D value) {
    const auto found = definition_->indices_.find(id);
    if (found == definition_->indices_.end() || !finite(value))
        return false;
    const auto index = found->second;
    overrides_[index] = value;
    first_dirty_ = std::min(first_dirty_, index);
    const auto end = definition_->constraints_.empty() ? definition_->bones_[index].subtree_end : index + 1;
    last_dirty_ = std::max(last_dirty_, end);
    return true;
}
void RigPose::clear_target(ObjectId id) {
    const auto it = std::ranges::find(definition_->constraints_, id, &ObjectRecord::id);
    if (it == definition_->constraints_.end())
        return;
    targets_[static_cast<std::size_t>(it - definition_->constraints_.begin())].reset();
    constraint_inputs_dirty_ = true;
}
bool RigPose::override_target(ObjectId id, Vector2 p) {
    if (!finite(p))
        return false;
    const auto it = std::ranges::find(definition_->constraints_, id, &ObjectRecord::id);
    if (it == definition_->constraints_.end() ||
        (std::get<ConstraintDefinition>(it->rig).kind == ConstraintKind::transform ||
         std::get<ConstraintDefinition>(it->rig).kind == ConstraintKind::path ||
         std::get<ConstraintDefinition>(it->rig).kind == ConstraintKind::physics))
        return false;
    targets_[static_cast<std::size_t>(it - definition_->constraints_.begin())] = p;
    constraint_inputs_dirty_ = true;
    return true;
}
void RigPose::clear_slot_override(ObjectId slot) { slot_overrides_.erase(slot); }

bool RigPose::override_slot(ObjectId slot, std::string key) {
    if (std::ranges::find(definition_->slots_, slot, &CompiledRig::Slot::id) == definition_->slots_.end())
        return false;
    slot_overrides_.insert_or_assign(slot, std::move(key));
    return true;
}
bool RigPose::select_skin(ObjectId id) {
    if (id && std::ranges::find(definition_->skins_, id, &ObjectRecord::id) == definition_->skins_.end())
        return false;
    if (active_skin_ != id) {
        active_skin_ = id;
        update_skin_membership();
    }
    return true;
}
void RigPose::update_skin_membership() {
    std::set<ObjectId> gated_bones, gated_constraints;
    const SkinDefinition* selected = nullptr;
    for (const auto& record : definition_->skins_) {
        const auto& skin = std::get<SkinDefinition>(record.rig);
        gated_bones.insert(skin.bones.begin(), skin.bones.end());
        gated_constraints.insert(skin.constraints.begin(), skin.constraints.end());
        if (record.id == active_skin_) selected = &skin;
    }
    active_bones_.resize(definition_->bones_.size());
    for (std::size_t i = 0; i < active_bones_.size(); ++i) {
        const auto& bone = definition_->bones_[i];
        active_bones_[i] = (!bone.parent || active_bones_[*bone.parent]) &&
            (!gated_bones.contains(bone.id) ||
             (selected && std::ranges::find(selected->bones, bone.id) != selected->bones.end()));
    }
    const auto active = [&](ObjectId id) { return !id || bone_active(definition_->indices_.at(id)); };
    active_constraints_.resize(definition_->constraints_.size());
    for (std::size_t i = 0; i < active_constraints_.size(); ++i) {
        const auto& record = definition_->constraints_[i];
        const auto& c = std::get<ConstraintDefinition>(record.rig);
        active_constraints_[i] = active(c.bone) && active(c.child) &&
            (c.kind == ConstraintKind::path ? std::ranges::all_of(c.path_bones, active) : active(c.target)) &&
            (!gated_constraints.contains(record.id) ||
             (selected && std::ranges::find(selected->constraints, record.id) != selected->constraints.end()));
    }
    first_dirty_ = 0;
    last_dirty_ = local_.size();
    constraint_inputs_dirty_ = true;
}

std::optional<Vector2> RigPose::animated_position(ObjectId id) const {
    const auto& constraints = driven_constraints_.empty() ? animated_constraints_ : driven_constraints_;
    if (constraints.empty())
        return {};
    const auto found = std::ranges::find(definition_->constraints_, id, &ObjectRecord::id);
    if (found == definition_->constraints_.end())
        return {};
    return constraints[static_cast<std::size_t>(found - definition_->constraints_.begin())]
        .position;
}
AssetId RigPose::sequence_asset(ObjectId attachment, AssetId fallback, const ImageSequence& settings) const {
    if (settings.frames.empty()) return fallback;
    const auto found = animated_sequences_.find(attachment);
    const auto index = found == animated_sequences_.end() ? settings.index : found->second.index.value_or(settings.index);
    const auto rate = found == animated_sequences_.end() ? settings.rate : found->second.rate.value_or(settings.rate);
    const auto mode = found == animated_sequences_.end() ? settings.mode : found->second.mode.value_or(settings.mode);
    const auto elapsed = found == animated_sequences_.end() ? sequence_elapsed_ : found->second.elapsed;
    const auto count = settings.frames.size();
    const auto base = std::min<std::size_t>(index, count - 1);
    if (mode == SequenceMode::hold) return settings.frames[base];
    const auto steps = std::floor((static_cast<double>(elapsed) / static_cast<double>(animation_ticks_per_second)) * rate);
    if (mode == SequenceMode::once) {
        const auto remaining = count - 1 - base;
        return settings.frames[base + static_cast<std::size_t>(std::min(steps, static_cast<double>(remaining)))];
    }
    const auto wrapped = static_cast<std::size_t>(std::fmod(steps, static_cast<double>(count)));
    return settings.frames[(base + wrapped) % count];
}

void RigPose::clear_animation() {
    animated_sequences_.clear();
    sequence_elapsed_ = 0;
    physics_states_.clear();
    physics_tick_ = 0;
    physics_integrate_ = false;
    physics_reset_targets_.clear();
    physics_active_ = false;
    if (animated_bones_.empty() && animated_slots_.empty() && animated_constraints_.empty() && animated_controls_.empty())
        return;
    animated_bones_.clear();
    animated_slots_.clear();
    animated_constraints_.clear();
    animated_ffd_.clear();
    animated_warp_strengths_.clear();
    animated_warp_points_.clear();
    animated_controls_.clear();
    animated_stack_strengths_.clear();
    animated_order_ = false;
    first_dirty_ = 0;
    last_dirty_ = local_.size();
}
void RigPose::reset() {
    clear_animation();
    std::ranges::fill(overrides_, std::nullopt);
    std::ranges::fill(targets_, std::nullopt);
    std::ranges::fill(control_overrides_, std::nullopt);
    slot_overrides_.clear();
    active_skin_ = default_skin_;
    update_skin_membership();
    first_dirty_ = 0;
    last_dirty_ = local_.size();
    evaluate();
}
void RigPose::fk(std::size_t first, std::size_t last, bool force) {
    for (auto i = first; i < last; ++i) {
        const auto& bone = definition_->bones_[i];
        const auto parent = bone.parent ? world_[*bone.parent] : definition_->origin_;
        const BoneInputs inputs{parent, local_[i]};
        if (!force && bone_stamps_[i] == inputs)
            continue;
        bone_stamps_[i] = inputs;
        world_[i] = inherited_transform(parent, bone.definition.inheritance) * local_[i];
        recomputed_bones_.push_back(bone.id);
    }
}
bool RigPose::solve_constraint(const ConstraintDefinition& c, Transform2D parent, Transform2D transform_target,
                               Vector2 target, Transform2D& first, Transform2D& second) const {
    const auto inverse = parent.inverse();
    if (!inverse)
        return false;
    if (c.kind == ConstraintKind::transform) {
        const auto desired = (c.local ? transform_target : *inverse * transform_target) * c.offset;
        first.translation = lerp(first.translation, desired.translation, c.influences[0] * c.mix);
        if (c.influences[1] > 0 || c.influences[2] > 0 || c.influences[3] > 0) {
            const auto a = decompose(first.linear), b = decompose(desired.linear);
            if (!a || !b)
                return false;
            const auto r = a->angle + wrap_angle(b->angle - a->angle) * c.influences[1] * c.mix;
            first.linear = rotation(r) * Matrix2{std::lerp(a->sx, b->sx, c.influences[2] * c.mix),
                                                 std::lerp(a->shear, b->shear, c.influences[3] * c.mix), 0,
                                                 std::lerp(a->sy, b->sy, c.influences[2] * c.mix)};
        }
        if (!finite(first))
            return false;
    } else {
        const auto relative = inverse->local_to_world(target) - first.translation;
        if (!finite(relative))
            return false;
        if (c.kind == ConstraintKind::aim) {
            const auto axis = first.linear * Vector2{1, 0};
            if (length(axis) == 0 || length(relative) == 0)
                return false;
            first.linear = rotation(wrap_angle(angle(relative) - angle(axis)) * c.mix) * first.linear;
            } else {
            const auto j = definition_->indices_.at(c.child);
            const auto& child = definition_->bones_[j];
            if (child.definition.inheritance != Inheritance::full || !similarity(first.linear) ||
                !similarity(second.linear))
                return false;
            const auto first_link = first.linear * second.translation;
            const auto second_axis = second.linear * Vector2{bone_length(j), 0};
            const auto a = length(first_link), b = length(first.linear * second_axis), d = length(relative);
            const auto magnitude = std::max({a, b, d});
            if (a == 0 || b == 0 || d == 0 || !std::isfinite(magnitude))
                return false;
            const auto x = a / magnitude, y = b / magnitude;
            const auto minimum = std::abs(x - y);
            const auto maximum = x + y;
            const auto distance = d / magnitude;
            double reach = std::clamp(distance, minimum, maximum);
            if (c.softness > 0) {
                const auto rig_inverse = definition_->origin_.inverse();
                if (!rig_inverse) return false;
                const auto direction = relative * (1 / d);
                const auto rig_units = length(rig_inverse->linear * (parent.linear * direction));
                if (!(rig_units > 0) || !std::isfinite(rig_units)) return false;
                const auto width = std::min((c.softness / rig_units) / magnitude, maximum - minimum);
                const auto start = maximum - width;
                if (width > 0 && distance > start)
                    reach = start - width * std::expm1(-(distance - start) / width);
            }
            if (reach == 0 || x == 0 || y == 0)
                return false;
            // Softness eases the elbow into its limit. If stretching is
            // enabled, axial extension supplies the remaining distance.
            const auto factor = (c.compress && distance < minimum) || (c.stretch && distance > reach)
                ? distance / reach : 1.0;
            const auto bend =
                std::acos(std::clamp((x * x + reach * reach - y * y) / (2 * x * reach), -1.0, 1.0));
            const auto heading = angle(relative) + bend * static_cast<double>(c.bend);
            const auto delta = wrap_angle(heading - angle(first_link));
            const auto solved = rotation(delta) * first.linear;
            const auto solved_inverse = solved.inverse();
            if (!solved_inverse)
                return false;
            const auto direction = relative * (reach / (d / magnitude)) - solved * second.translation;
            const auto child_delta = wrap_angle(angle(*solved_inverse * direction) - angle(second_axis));
            first.linear = rotation(delta * c.mix) * first.linear;
            second.linear = rotation(child_delta * c.mix) * second.linear;
            if (factor != 1 && c.mix > 0) {
                // Scale the first link along its rest direction. Counteract that
                // axial scale in the child, then scale the child's own X axis.
                const auto scale = std::lerp(1.0, factor, c.mix);
                const auto axis = second.translation * (1 / length(second.translation));
                const auto offset = scale - 1;
                const Matrix2 axial{1 + offset * axis.x * axis.x, offset * axis.x * axis.y,
                                    offset * axis.x * axis.y, 1 + offset * axis.y * axis.y};
                const auto undo_axial = Transform2D{axial, {}}.inverse();
                if (!undo_axial) return false;
                first.linear = first.linear * axial;
                second.linear = undo_axial->linear * second.linear * Matrix2{scale, 0, 0, 1};
            }
            if (!finite(first) || !finite(second))
                return false;
            }
    }
    return true;
}
std::optional<Vector2> RigPose::sample_mesh_weight_preview(const EvaluatedMesh& attachment,
    std::size_t vertex, std::span<const MeshInfluence> influences) const {
    const auto mesh = definition_->meshes_.find(attachment.definition->id());
    if (mesh == definition_->meshes_.end() || mesh->second.get() != attachment.definition ||
        vertex >= attachment.definition->vertices().size())
        return {};
    const auto offsets = mesh_skin_offsets(attachment.id);
    const auto rest = attachment.attachment_local.local_to_world(attachment.definition->vertices()[vertex].rest +
                                                           (offsets.empty() ? Vector2{} : offsets[vertex]));
    if (influences.empty())
        return attachment.definition->mesh_to_bind().local_to_world(rest);
    const auto palette = definition_->mesh_bind_inverses_.find(mesh->first);
    if (palette == definition_->mesh_bind_inverses_.end())
        return {};
    Vector2 position{};
    double sum = 0;
    for (const auto& influence : influences) {
        const auto bone = palette->second.find(influence.bone);
        if (!std::isfinite(influence.weight) || influence.weight < 0 || bone == palette->second.end())
            return {};
        position = position + world_[definition_->indices_.at(influence.bone)].local_to_world(
            bone->second.local_to_world(rest)) * influence.weight;
        sum += influence.weight;
    }
    if (!std::isfinite(sum) || sum <= 0)
        return {};
    position = position * (1 / sum);
    return finite(position) ? std::optional{position} : std::nullopt;
}
std::span<const Vector2> RigPose::mesh_positions(ObjectId attachment) const noexcept {
    if (std::ranges::find(meshes_, attachment, &EvaluatedMesh::id) == meshes_.end())
        return {};
    return mesh_positions_.at(attachment);
}
std::span<const Vector2> RigPose::mesh_skin_offsets(ObjectId attachment) const {
    const auto found = mesh_skin_offsets_.find(attachment);
    return found == mesh_skin_offsets_.end() ? std::span<const Vector2>{} : std::span<const Vector2>{found->second};
}
double RigPose::mesh_stage_strength(ObjectId mesh, const DeformerOperation& operation) const {
    const auto at = definition_->stack_index_.find({mesh, operation.id});
    if (at == definition_->stack_index_.end()) {
        const auto preview = preview_stack_.find({mesh, operation.id});
        return preview == preview_stack_.end() ? operation.strength : preview->second;
    }
    const auto index = at->second;
    return !driven_stack_strengths_.empty() ? driven_stack_strengths_[index] :
        animated_stack_strengths_.empty() ? operation.strength : animated_stack_strengths_[index];
}

bool RigPose::mesh_uniform_reflection(const EvaluatedMesh& attachment) const {
    const auto& mesh = *attachment.definition;
    const auto stack = definition_->mesh_stacks_.find(mesh.id());
    bool reflected = false;
    bool skin = stack == definition_->mesh_stacks_.end();
    if (stack != definition_->mesh_stacks_.end()) {
        for (const auto& operation : stack->second) {
            if (!operation.enabled) continue;
            const auto strength = mesh_stage_strength(mesh.id(), operation);
            if (operation.kind == DeformerKind::skinning) skin = strength > 0;
            if (operation.kind != DeformerKind::affine) continue;
            const auto& m = operation.affine.linear;
            const Matrix2 affine{std::lerp(1., m.m00, strength), m.m01 * strength,
                                 m.m10 * strength, std::lerp(1., m.m11, strength)};
            if (affine.determinant() < 0) reflected = !reflected;
        }
    }
    // A shared skinning transform applies to the entire mesh. Differing maps
    // can change winding locally and must remain part of the diagnosis.
    if (!skin || attachment.sparse_weights || mesh.used_bones().empty()) return reflected;
    const auto transform = [&](std::size_t bone) {
        return world_[bone] * mesh.mesh_to_bone()[bone];
    };
    const auto shared = transform(mesh.used_bones().front());
    if ((shared.linear.determinant() < 0) == (mesh.mesh_to_bind().linear.determinant() < 0) ||
        !std::ranges::all_of(mesh.used_bones(), [&](auto bone) { return transform(bone) == shared; }))
        return reflected;
    for (std::size_t i = 0; i < mesh.vertices().size(); ++i)
        if (mesh.influences(i).empty()) return reflected;
    return !reflected;
}

MeshDeformationInput RigPose::mesh_deformation(ObjectId attachment) const {
    const auto found = mesh_warp_state_.find(attachment);
    if (found == mesh_warp_state_.end() || found->second.warps.empty())
        return {mesh_skin_offsets(attachment), {}, {}, {}};
    const auto& stage = found->second;
    return {stage.offsets, stage.warps, stage.controls, stage.linear};
}
ProjectResult<std::vector<MeshStageResult>> RigPose::inspect_mesh_stages(ObjectId attachment) const {
    if (std::ranges::find(meshes_, attachment, &EvaluatedMesh::id) == meshes_.end())
        return error(invalid_reference, "Mesh attachment is not active in this pose");
    auto snapshot = *this;
    snapshot.inspected_attachment_ = attachment;
    snapshot.mesh_stamps_[attachment].valid = false;
    snapshot.attachments();
    if (snapshot.inspected_stages_.empty() || !snapshot.inspected_stages_.back().posed_space)
        return error(invalid_transform, "Could not evaluate the requested mesh stages");
    return std::move(snapshot.inspected_stages_);
}
void RigPose::preview_mesh_rest(ObjectId mesh, const RestPositions& positions) {
    rest_preview_mesh_ = mesh;
    rest_preview_positions_ = positions;
}
void RigPose::attachments() {
    recomputed_warp_stages_.clear();
    recomputed_stack_stages_.clear();
    clipping_masks_.clear();
    paths_.clear();
    if (!definition_->clip_attachments_.empty())
        std::erase_if(diagnostics_, [](const auto& item) { return item.code == "invalid_clipping_range" ||
                                                               item.code == "overlapping_clipping_mask"; });
    painter_slots_.clear();
    hitboxes_.clear();
    regions_.clear();
    meshes_.clear();
    recomputed_meshes_ = reused_stack_stages_ = reused_warp_stages_ = 0;
    if (!definition_->mesh_attachments_.empty())
        std::erase_if(diagnostics_, [](const RigDiagnostic& value) { return value.code == "invalid_mesh_pose"; });
    const SkinDefinition* active = nullptr;
    const SkinDefinition* fallback = nullptr;
    for (const auto& item : definition_->skins_) {
        const auto& skin = std::get<SkinDefinition>(item.rig);
        if (item.id == active_skin_)
            active = &skin;
        if (skin.fallback)
            fallback = &skin;
    }
    for (std::size_t i = 0; i < definition_->slots_.size(); ++i) {
        const auto& slot = definition_->slots_[i];
        const auto& slots = driven_slots_.empty() ? animated_slots_ : driven_slots_;
        const auto animated = slots.empty() ? nullptr : &slots[i];
        if (!slot.definition.visible || !bone_active(slot.bone))
            continue;
        const auto override_key = slot_overrides_.find(slot.id);
        const auto& key = override_key != slot_overrides_.end() ? override_key->second
                          : animated && animated->key           ? *animated->key
                                                                : slot.definition.key;
        const auto region_id = [&](const SkinDefinition* skin) {
            if (!skin || key.empty())
                return ObjectId{};
            const auto entry = std::ranges::lower_bound(
                skin->entries, std::pair{slot.id, std::string_view{key}}, {},
                [](const SkinEntry& e) { return std::pair{e.slot, std::string_view{e.key}}; });
            return entry != skin->entries.end() && entry->slot == slot.id && entry->key == key ? entry->region
                                                                                               : ObjectId{};
        };
        auto id = region_id(active);
        if (!id)
            id = region_id(fallback);
        if (!id)
            continue;
        if (const auto found = definition_->path_attachments_.find(id); found != definition_->path_attachments_.end()) {
            const auto& path = found->second;
            EvaluatedPath evaluated{id, slot.id, {}, path.definition.closed};
            const auto point = [&](const PathControl& control) {
                if (control.influences.empty())
                    return (world_[slot.bone] * path.local).local_to_world(control.position);
                double total = 0;
                for (const auto& influence : control.influences)
                    total += influence.weight;
                const auto rest = path.bind.local_to_world(control.position);
                Vector2 world{};
                for (const auto& influence : control.influences) {
                    if (influence.weight == 0) continue;
                    const auto index = definition_->indices_.at(influence.bone);
                    if (!bone_active(index)) return Vector2{std::numeric_limits<double>::quiet_NaN(), 0};
                    world = world + world_[index].local_to_world(
                        path.inverse_binds.at(influence.bone).local_to_world(rest)) * (influence.weight / total);
                }
                return world;
            };
            for (const auto& knot : path.definition.knots) {
                const auto p = point(knot.position), a = point(knot.incoming), b = point(knot.outgoing);
                if (!finite(p) || !finite(a) || !finite(b)) { evaluated.knots.clear(); break; }
                evaluated.knots.push_back({knot.id, {p}, {a}, {b}});
            }
            if (!evaluated.knots.empty()) paths_.push_back(std::move(evaluated));
            continue;
        }
        if (const auto found = definition_->clip_attachments_.find(id); found != definition_->clip_attachments_.end()) {
            const auto& mask = found->second;
            const auto transform = world_[slot.bone] * mask.local;
            if (!transform.inverse()) continue;
            EvaluatedClippingMask output{id, slot.id, mask.definition.end_slot, {}, mask.definition.inverse, mask.indices};
            for (auto vertex : mask.definition.vertices)
                output.vertices.push_back(transform.local_to_world(vertex));
            if (std::ranges::all_of(output.vertices, [](Vector2 point) { return finite(point); }))
                clipping_masks_.push_back(std::move(output));
            continue;
        }
        if (const auto found = definition_->hitbox_attachments_.find(id); found != definition_->hitbox_attachments_.end()) {
            EvaluatedHitbox hitbox{id, slot.id, {}, {}};
            const auto transform = world_[slot.bone] * found->second.local;
            for (const auto vertex : found->second.definition.vertices) {
                const auto point = transform.local_to_world(vertex);
                if (!finite(point)) { hitbox.vertices.clear(); break; }
                hitbox.vertices.push_back(point);
                hitbox.bounds.expand(point);
            }
            if (!hitbox.vertices.empty()) hitboxes_.push_back(std::move(hitbox));
            continue;
        }
        if (const auto found = definition_->mesh_attachments_.find(id); found != definition_->mesh_attachments_.end()) {
            const auto& attachment = found->second;
            if (!attachment.definition.visible)
                continue;
            const auto& mesh = *definition_->meshes_.at(attachment.definition.mesh);
            const auto appearance = appearance_.find(id);
            const auto change = appearance == appearance_.end() ? nullptr : &appearance->second;
            const auto placed = mesh_placements_.find(id);
            const auto& placement = placed == mesh_placements_.end() ? attachment.local : placed->second;
            const auto local = change && change->offset ? placement * *change->offset : placement;
            const auto* source = attachment.definition.inherit_sequence
                ? &definition_->mesh_attachments_.at(attachment.definition.source_attachment) : &attachment;
            const auto sequence_target = attachment.definition.inherit_sequence ? attachment.definition.source_attachment : id;
            const auto image = change && change->image ? change->image :
                sequence_asset(sequence_target, attachment.asset, source->definition.sequence);
            const auto uv = change && change->uv_transform ? *change->uv_transform : attachment.definition.uv_transform;
            const auto evaluated_ffd = [&](std::size_t index) {
                if (!attachment.definition.inherit_ffd) return definition_->ffd_vertices_[index].setup;
                if (!driven_ffd_.empty())
                    return driven_ffd_[index];
                if (!preview_ffd_points_.empty())
                    if (const auto preview = preview_ffd_points_.find(definition_->ffd_vertices_[index].id);
                        preview != preview_ffd_points_.end())
                        return preview->second;
                return animated_ffd_.empty() ? definition_->ffd_vertices_[index].setup : animated_ffd_[index];
            };
            const RestPositions no_offsets;
            const auto& loose_ffd = attachment.definition.inherit_ffd && preview_ffd_mesh_ == mesh.id()
                ? preview_ffd_vertices_ : no_offsets;
            const bool has_ffd = definition_->mesh_ffd_.contains(attachment.definition.mesh) || !loose_ffd.empty();
            const auto evaluated_warp_strength = [&](std::size_t index) {
                const auto source = definition_->warps_[index].strength_source;
                return !driven_warp_strengths_.empty() ? driven_warp_strengths_[source] :
                    animated_warp_strengths_.empty() ? definition_->warps_[source].strength : animated_warp_strengths_[source];
            };
            const auto evaluated_point = [&](std::size_t index) {
                if (!driven_warp_points_.empty())
                    return driven_warp_points_[index];
                if (!preview_warp_points_.empty())
                    if (const auto preview = preview_warp_points_.find(definition_->warp_points_[index].id);
                        preview != preview_warp_points_.end())
                        return preview->second;
                return animated_warp_points_.empty() ? definition_->warp_points_[index].setup : animated_warp_points_[index];
            };
            const auto preview_cells = [&](const CompiledRig::Warp& warp) {
                return std::ranges::subrange(preview_warp_cells_.lower_bound({warp.id, 0}),
                    preview_warp_cells_.upper_bound({warp.id, std::numeric_limits<std::size_t>::max()}));
            };
            const auto weights = weights_.find(mesh.id());
            const bool sparse = weights != weights_.end() && weights->second.topology_revision == mesh.topology_revision();
            const auto emit = [&] {
                auto tint = animated ? animated->tint : slot.definition.tint;
                for (std::size_t component = 0; component < tint.size(); ++component)
                    tint[component] *= attachment.definition.tint[component];
                meshes_.push_back({id, slot.id, image, &mesh, tint, slot.definition.blend,
                                   (animated_order_ || driven_order_) ? animated->order : slot.definition.order, local, sparse, uv, slot.definition.secondary_tint});
            };
            const auto stack = definition_->mesh_stacks_.find(attachment.definition.mesh);
            const auto stack_strength_value = [&](const DeformerOperation& operation) {
                return mesh_stage_strength(attachment.definition.mesh, operation);
            };
            const auto enabled = [&](DeformerKind kind) {
                return stack == definition_->mesh_stacks_.end() ||
                    std::ranges::any_of(stack->second, [&](const DeformerOperation& op) {
                        return op.kind == kind && op.enabled && stack_strength_value(op) > 0;
                    });
            };
            palette_stamp_.clear();
            for (const auto bone : mesh.used_bones())
                palette_stamp_.push_back(world_[bone]);
            if (sparse)
                for (const auto bone : weight_bones_.at(mesh.id()))
                    palette_stamp_.push_back(world_[bone]);
            property_stamp_.clear();
            warp_cell_stamp_.clear();
            std::size_t active_stack = 1, active_warps = 0;
            if (stack != definition_->mesh_stacks_.end()) {
                for (const auto& operation : stack->second)
                    if (operation.enabled) {
                        const auto strength = stack_strength_value(operation);
                        property_stamp_.push_back({strength, 0});
                        if (strength > 0 && operation.kind != DeformerKind::skinning &&
                            (operation.kind != DeformerKind::ffd || has_ffd))
                            ++active_stack;
                    }
            } else {
                active_stack += has_ffd;
                active_stack += definition_->mesh_warps_.contains(attachment.definition.mesh);
            }
            if (enabled(DeformerKind::ffd)) {
                if (const auto bindings = definition_->mesh_ffd_.find(attachment.definition.mesh);
                    bindings != definition_->mesh_ffd_.end())
                    for (const auto index : bindings->second)
                        property_stamp_.push_back(evaluated_ffd(index));
                for (const auto& [vertex, offset] : loose_ffd) {
                    property_stamp_.push_back({static_cast<double>(vertex.scope), static_cast<double>(vertex.sequence)});
                    property_stamp_.push_back(offset);
                }
            }
            if (enabled(DeformerKind::warp))
                if (const auto group = definition_->mesh_warps_.find(attachment.definition.mesh);
                    group != definition_->mesh_warps_.end())
                    for (const auto index : group->second) {
                        const auto& stage = definition_->warps_[index];
                        if (!stage.enabled) continue;
                        const auto cells = preview_cells(stage);
                        if (stage.points.empty() && cells.empty()) continue;
                        const auto strength = evaluated_warp_strength(index);
                        property_stamp_.push_back({strength, 0});
                        if (strength > 0) {
                            ++active_warps;
                            for (const auto& binding : stage.points)
                                property_stamp_.push_back(evaluated_point(binding.second));
                            warp_cell_stamp_.insert(cells.begin(), cells.end());
                        }
                    }
            const RestPositions empty_preview;
            const auto& rest_preview = rest_preview_mesh_ == mesh.id() ? rest_preview_positions_ : empty_preview;
            auto& stamp = mesh_stamps_[id];
            const bool reuse_stages = stamp.valid && stamp.properties == property_stamp_ &&
                                      stamp.virtual_cells == warp_cell_stamp_ && stamp.rest_preview == rest_preview;
            if (reuse_stages && stamp.local == local && stamp.palette == palette_stamp_) {
                reused_stack_stages_ += active_stack;
                reused_warp_stages_ += active_warps;
                emit();
                continue;
            }
            stamp.valid = false;
            const auto initial_stack_count = recomputed_stack_stages_.size();
            const auto initial_warp_count = recomputed_warp_stages_.size();
            ++recomputed_meshes_;
            auto& positions = mesh_positions_[id];
            positions.resize(mesh.vertices().size());
            std::span<const Vector2> offsets = reuse_stages ? mesh_skin_offsets(id) : std::span<const Vector2>{};
            if (!reuse_stages && !rest_preview.empty()) {
                rest_preview_offsets_.assign(positions.size(), {});
                for (std::size_t v = 0; v < positions.size(); ++v)
                    if (const auto replacement = rest_preview.find(mesh.vertices()[v].id); replacement != rest_preview.end())
                        rest_preview_offsets_[v] = replacement->second - mesh.vertices()[v].rest;
                mesh_offset_scratch_ = rest_preview_offsets_;
                offsets = mesh_offset_scratch_;
            }
            MeshWarpState* gpu_warps = nullptr;
            if (!reuse_stages)
                if (auto previous = mesh_warp_state_.find(id); previous != mesh_warp_state_.end()) {
                    previous->second.warps.clear();
                    previous->second.controls.clear();
                }
            const bool inspect = inspected_attachment_ == id;
            const auto inspect_stage = [&](DeformerKind kind, std::uint64_t operation, bool active_stage) {
                if (!inspect)
                    return;
                MeshStageResult snapshot{kind, operation, active_stage, false, {}};
                snapshot.positions.reserve(mesh.vertices().size());
                for (std::size_t v = 0; v < mesh.vertices().size(); ++v)
                    snapshot.positions.push_back(mesh.vertices()[v].rest + (offsets.empty() ? Vector2{} : offsets[v]));
                inspected_stages_.push_back(std::move(snapshot));
            };
            const auto reuse_offset_stage = [&](MeshOffsetStageCache& cache, double strength,
                                                std::span<const Vector2> parameters) {
                if (cache.valid && cache.strength == strength && std::ranges::equal(cache.input, offsets) &&
                    std::ranges::equal(cache.parameters, parameters)) {
                    mesh_offset_scratch_ = cache.output;
                    offsets = mesh_offset_scratch_;
                    return true;
                }
                cache.input.assign(offsets.begin(), offsets.end());
                cache.parameters.assign(parameters.begin(), parameters.end());
                cache.strength = strength;
                return false;
            };
            const auto save_offset_stage = [&](MeshOffsetStageCache& cache) {
                offsets = mesh_offset_scratch_;
                cache.output = mesh_offset_scratch_;
                cache.valid = true;
            };
            const auto apply_ffd = [&](double strength, std::uint64_t operation) {
                if (!has_ffd) return;
                const auto found = definition_->mesh_ffd_.find(attachment.definition.mesh);
                const auto bindings = found == definition_->mesh_ffd_.end() ? std::span<const std::size_t>{}
                                                                           : std::span<const std::size_t>{found->second};
                ffd_parameter_scratch_.clear();
                for (const auto index : bindings)
                    ffd_parameter_scratch_.push_back(evaluated_ffd(index));
                for (const auto& [vertex, offset] : loose_ffd) {
                    ffd_parameter_scratch_.push_back({static_cast<double>(vertex.scope), static_cast<double>(vertex.sequence)});
                    ffd_parameter_scratch_.push_back(offset);
                }
                auto& cache = mesh_offset_stage_cache_[id][operation];
                if (reuse_offset_stage(cache, strength, ffd_parameter_scratch_))
                    return;
                recomputed_stack_stages_.push_back({id, DeformerKind::ffd, operation});
                if (offsets.empty())
                    mesh_offset_scratch_.assign(positions.size(), {});
                for (std::size_t v = 0; v < bindings.size(); ++v) {
                    auto& offset = mesh_offset_scratch_[definition_->ffd_vertices_[bindings[v]].dense_vertex];
                    offset = offset + ffd_parameter_scratch_[v] * strength;
                }
                for (const auto& [vertex, moved] : loose_ffd) {
                    const auto dense = std::ranges::find(mesh.vertices(), vertex, &CompiledMesh::Vertex::id);
                    if (dense == mesh.vertices().end()) continue;
                    auto& offset = mesh_offset_scratch_[static_cast<std::size_t>(dense - mesh.vertices().begin())];
                    offset = offset + moved * strength;
                }
                save_offset_stage(cache);
            };
            const auto apply_warps = [&](double influence) {
                if (const auto group = definition_->mesh_warps_.find(attachment.definition.mesh);
                    group != definition_->mesh_warps_.end()) {
                    constexpr std::size_t gpu_warp_limit = 8;
                    if (rest_preview.empty() && group->second.size() <= gpu_warp_limit) {
                        gpu_warps = &mesh_warp_state_[id];
                        gpu_warps->root_displacement.assign(positions.size(), {});
                        gpu_warps->linear = {influence, 0, 0, influence};
                        for (auto it = group->second.rbegin(); it != group->second.rend(); ++it) {
                            const auto& stage = definition_->warps_[*it];
                            const auto parent = stage.parent ? static_cast<std::size_t>(
                                std::ranges::find(group->second.rbegin(), group->second.rend(), *stage.parent) -
                                group->second.rbegin()) : PoseWarp::root;
                            gpu_warps->warps.push_back({stage.mapping->grid(), 0, parent, 0});
                        }
                    }
                    nested_warp_inputs_.resize(definition_->warps_.size());
                    for (const auto index : group->second)
                        nested_warp_inputs_[index].clear();
                    for (auto child_first = group->second.rbegin(); child_first != group->second.rend(); ++child_first) {
                        const auto index = *child_first;
                        const auto& warp = definition_->warps_[index];
                        const auto strength = evaluated_warp_strength(index);
                        const auto& input = nested_warp_inputs_[index];
                        const auto cells = preview_cells(warp);
                        const bool warp_active = warp.enabled && strength > 0 && (!warp.points.empty() || !cells.empty());
                        if (!warp_active && input.empty())
                            continue;
                        std::span<const Vector2> warped;
                        if (warp_active) {
                            warp_controls_scratch_.assign(warp.mapping->control_count(), {});
                            for (const auto& [cell, point] : warp.points)
                                warp_controls_scratch_[cell] = evaluated_point(point);
                            for (const auto& [cell_identity, value] : cells)
                                if (cell_identity.second < warp_controls_scratch_.size())
                                    warp_controls_scratch_[cell_identity.second] = value;
                            if (gpu_warps) {
                                auto& stage = gpu_warps->warps[static_cast<std::size_t>(child_first - group->second.rbegin())];
                                stage.first_control = gpu_warps->controls.size();
                                stage.strength = strength;
                                gpu_warps->controls.insert(gpu_warps->controls.end(), warp_controls_scratch_.begin(),
                                                           warp_controls_scratch_.end());
                            }
                            const auto* warp_input = &input;
                            if (!rest_preview.empty()) {
                                warp_preview_input_ = rest_preview_offsets_;
                                if (!input.empty())
                                    for (std::size_t v = 0; v < positions.size(); ++v)
                                        warp_preview_input_[v] = warp_preview_input_[v] + input[v];
                                warp_input = &warp_preview_input_;
                            }
                            auto& cache = warp_stage_cache_[id][index];
                            if (!cache.valid || cache.strength != strength || cache.controls != warp_controls_scratch_ ||
                                cache.child_input != *warp_input) {
                                cache.valid = false;
                                cache.positions.resize(positions.size());
                                const auto applied = warp_input->empty()
                                    ? warp.mapping->evaluate(warp_controls_scratch_, strength, cache.positions)
                                    : warp.mapping->evaluate_shifted(warp_controls_scratch_, strength, *warp_input, cache.positions);
                                if (!applied)
                                    return false;
                                cache.strength = strength;
                                cache.controls = warp_controls_scratch_;
                                cache.child_input = *warp_input;
                                cache.valid = true;
                                recomputed_warp_stages_.emplace_back(id, warp.id);
                            }
                            warped = cache.positions;
                        }
                        auto& contribution = warp.parent ? nested_warp_inputs_[*warp.parent] : mesh_offset_scratch_;
                        if (contribution.empty() || (!warp.parent && offsets.empty()))
                            contribution.assign(positions.size(), {});
                        for (std::size_t v = 0; v < positions.size(); ++v) {
                            const auto rest = mesh.vertices()[v].rest +
                                (rest_preview.empty() ? Vector2{} : rest_preview_offsets_[v]);
                            const auto displacement = warp_active ? warped[v] - rest : input[v];
                            contribution[v] = contribution[v] + displacement * (warp.parent ? 1 : influence);
                            if (!warp.parent && gpu_warps)
                                gpu_warps->root_displacement[v] = gpu_warps->root_displacement[v] + displacement;
                        }
                        if (!warp.parent)
                            offsets = mesh_offset_scratch_;
                    }
                }
                return true;
            };
            bool warp_failed = false;
            std::uint64_t skinning_operation = 0;
            if (reuse_stages) {
                if (stack != definition_->mesh_stacks_.end())
                    skinning_operation = stack->second.back().id;
            } else if (stack != definition_->mesh_stacks_.end()) {
                for (const auto& operation : stack->second) {
                    const auto strength = stack_strength_value(operation);
                    if (!operation.enabled || strength == 0) {
                        inspect_stage(operation.kind, operation.id, false);
                        continue;
                    }
                    switch (operation.kind) {
                    case DeformerKind::warp:
                        recomputed_stack_stages_.push_back({id, DeformerKind::warp, operation.id});
                        warp_failed = !apply_warps(strength);
                        break;
                    case DeformerKind::ffd:
                        apply_ffd(strength, operation.id);
                        break;
                    case DeformerKind::affine: {
                        if (gpu_warps) {
                            const auto& m = operation.affine.linear;
                            const auto t = strength;
                            const Matrix2 affine{std::lerp(1.0, m.m00, t), m.m01 * t,
                                                 m.m10 * t, std::lerp(1.0, m.m11, t)};
                            gpu_warps->linear = affine * gpu_warps->linear;
                        }
                        auto& cache = mesh_offset_stage_cache_[id][operation.id];
                        if (reuse_offset_stage(cache, strength, {}))
                            break;
                        recomputed_stack_stages_.push_back({id, DeformerKind::affine, operation.id});
                        if (offsets.empty())
                            mesh_offset_scratch_.assign(positions.size(), {});
                        for (std::size_t v = 0; v < positions.size(); ++v) {
                            const auto rest = mesh.vertices()[v].rest;
                            auto& offset = mesh_offset_scratch_[v];
                            const auto point = rest + offset;
                            offset = lerp(point, operation.affine.local_to_world(point), strength) - rest;
                        }
                        save_offset_stage(cache);
                        break;
                    }
                    case DeformerKind::skinning:
                        skinning_operation = operation.id;
                        break;
                    }
                    if (warp_failed)
                        break;
                    if (operation.kind != DeformerKind::skinning)
                        inspect_stage(operation.kind, operation.id, true);
                }
            } else {
                apply_ffd(1, 0);
                inspect_stage(DeformerKind::ffd, 0, true);
                if (definition_->mesh_warps_.contains(attachment.definition.mesh))
                    recomputed_stack_stages_.push_back({id, DeformerKind::warp, 0});
                warp_failed = !apply_warps(1);
                if (!warp_failed)
                    inspect_stage(DeformerKind::warp, 0, true);
            }
            if (!warp_failed)
                recomputed_stack_stages_.push_back({id, DeformerKind::skinning, skinning_operation});
            if (warp_failed || !mesh.skin(world_, positions, offsets, local)) {
                diagnostics_.push_back({id, "invalid_mesh_pose"});
                continue;
            }
            if (!reuse_stages && (!offsets.empty() || mesh_skin_offsets_.contains(id))) {
                auto& saved = mesh_skin_offsets_[id];
                saved.assign(offsets.begin(), offsets.end());
            }
            if (sparse) {
                const EvaluatedMesh input{id, slot.id, image, &mesh, {}, slot.definition.blend, 0, local, true};
                for (std::size_t v = 0; v < positions.size(); ++v)
                    if (const auto row = weights->second.vertices.find(mesh.vertices()[v].id);
                        row != weights->second.vertices.end())
                        if (auto position = sample_mesh_weight_preview(input, v, row->second))
                            positions[v] = *position;
            }
            if (inspect)
                inspected_stages_.push_back({DeformerKind::skinning, skinning_operation, true, true, positions});
            if (gpu_warps) {
                if (gpu_warps->controls.empty() || offsets.empty())
                    gpu_warps->warps.clear();
                else {
                    gpu_warps->offsets.resize(positions.size());
                    for (std::size_t v = 0; v < positions.size(); ++v)
                        gpu_warps->offsets[v] = offsets[v] - gpu_warps->linear * gpu_warps->root_displacement[v];
                }
            }
            stamp.local = local;
            stamp.palette.swap(palette_stamp_);
            stamp.properties.swap(property_stamp_);
            stamp.virtual_cells.swap(warp_cell_stamp_);
            stamp.rest_preview = rest_preview;
            stamp.valid = true;
            reused_stack_stages_ += active_stack - (recomputed_stack_stages_.size() - initial_stack_count);
            reused_warp_stages_ += active_warps - (recomputed_warp_stages_.size() - initial_warp_count);
            emit();
            continue;
        }
        const auto& region = definition_->regions_.at(id);
        if (!region.definition.visible)
            continue;
        const auto adjustment = appearance_.find(id);
        const auto* change = adjustment == appearance_.end() ? nullptr : &adjustment->second;
        const auto image = change && change->image ? change->image : sequence_asset(id, region.asset, region.definition.sequence);
        const auto local = change && change->offset ? region.local * *change->offset : region.local;
        regions_.push_back({id,
                            slot.id,
                            image,
                            world_[slot.bone] * local,
                            region.definition,
                            {animated ? animated->tint : slot.definition.tint, slot.definition.blend,
                             slot.definition.secondary_tint},
                            (animated_order_ || driven_order_) ? animated->order : slot.definition.order});
    }
    if (!clipping_masks_.empty()) {
        std::vector<std::pair<int, ObjectId>> order;
        const auto& slots = driven_slots_.empty() ? animated_slots_ : driven_slots_;
        for (std::size_t i = 0; i < definition_->slots_.size(); ++i) {
            const auto& slot = definition_->slots_[i];
            order.emplace_back(animated_order_ || driven_order_ ? slots[i].order : slot.definition.order, slot.id);
        }
        std::ranges::sort(order);
        for (const auto& [rank, id] : order) {
            static_cast<void>(rank);
            painter_slots_.push_back(id);
        }
        std::map<ObjectId, std::size_t> ranks;
        for (std::size_t i = 0; i < painter_slots_.size(); ++i) ranks.emplace(painter_slots_[i], i);
        std::ranges::sort(clipping_masks_, {}, [&](const auto& mask) { return ranks.at(mask.slot); });
        std::optional<std::size_t> active_end;
        std::erase_if(clipping_masks_, [&](const auto& mask) {
            const auto start = ranks.at(mask.slot), end = ranks.at(mask.end_slot);
            if (end <= start) {
                diagnostics_.push_back({mask.id, "invalid_clipping_range"});
                return true;
            }
            if (active_end && start <= *active_end) {
                diagnostics_.push_back({mask.id, "overlapping_clipping_mask"});
                return true;
            }
            active_end = end;
            return false;
        });
    }
    if (animated_order_ || driven_order_)
        std::ranges::sort(regions_, {}, [](const EvaluatedRegion& region) {
            return std::pair{region.order, region.slot};
        });
}
bool RigPose::override_control(ObjectId id, std::optional<double> value) {
    const auto found = std::ranges::find(definition_->controls_, id, &ObjectRecord::id);
    if (found == definition_->controls_.end() || (value && !std::isfinite(*value)))
        return false;
    control_overrides_[static_cast<std::size_t>(found - definition_->controls_.begin())] = value;
    return true;
}
std::optional<double> RigPose::control_value(ObjectId id) const {
    const auto found = std::ranges::find(definition_->controls_, id, &ObjectRecord::id);
    if (found == definition_->controls_.end())
        return {};
    return evaluated_controls_[static_cast<std::size_t>(found - definition_->controls_.begin())];
}
void RigPose::evaluate_drives() {
    recomputed_drive_curves_ = 0;
    recomputed_driven_properties_.clear();
    if (definition_->controls_.empty())
        return;
    drive_controls_.resize(definition_->controls_.size());
    for (std::size_t i = 0; i < drive_controls_.size(); ++i) {
        const auto& control = std::get<ControlDefinition>(definition_->controls_[i].rig);
        drive_controls_[i] = control_value_for(control, control_overrides_[i].value_or(
            animated_controls_.empty() ? control_setup_[i] : animated_controls_[i]));
    }
    if (definition_->drives_.empty()) {
        evaluated_controls_ = drive_controls_;
        return;
    }

    if (drives_valid_ && drive_controls_ == last_drive_controls_ && control_overrides_ == last_drive_overrides_ &&
        animated_ffd_ == last_drive_ffd_ && animated_warp_strengths_ == last_drive_strengths_ &&
        animated_warp_points_ == last_drive_warp_points_ && animated_slots_ == last_drive_slots_ &&
        animated_constraints_ == last_drive_constraints_ && animated_stack_strengths_ == last_drive_stack_strengths_)
        return;
    drive_controls_.swap(last_drive_controls_);
    last_drive_overrides_ = control_overrides_;
    last_drive_ffd_ = animated_ffd_;
    last_drive_strengths_ = animated_warp_strengths_;
    last_drive_warp_points_ = animated_warp_points_;
    last_drive_slots_ = animated_slots_;
    last_drive_constraints_ = animated_constraints_;
    last_drive_stack_strengths_ = animated_stack_strengths_;
    driven_order_ = false;
    driven_slots_.resize(definition_->slots_.size());
    for (std::size_t i = 0; i < driven_slots_.size(); ++i) {
        const auto& slot = definition_->slots_[i].definition;
        driven_slots_[i] = animated_slots_.empty() ? AnimatedSlot{{}, slot.tint, slot.order} : animated_slots_[i];
    }
    previous_driven_constraints_.swap(driven_constraints_);
    driven_constraints_.resize(definition_->constraints_.size());
    for (std::size_t i = 0; i < driven_constraints_.size(); ++i) {
        const auto& c = std::get<ConstraintDefinition>(definition_->constraints_[i].rig);
        driven_constraints_[i] = animated_constraints_.empty() ? AnimatedConstraint{c}
                                                               : animated_constraints_[i];
    }
    previous_evaluated_controls_.swap(evaluated_controls_);
    evaluated_controls_ = last_drive_controls_;
    drives_valid_ = true;
    drive_response_cache_.resize(definition_->drives_.size());

    previous_driven_bones_.swap(driven_bones_);
    driven_bones_.assign(local_.size(), {0, 0, 0, 1, 1, 0, 0});
    driven_stack_strengths_.resize(definition_->stack_strengths_.size());
    for (std::size_t i = 0; i < driven_stack_strengths_.size(); ++i)
        driven_stack_strengths_[i] = animated_stack_strengths_.empty() ? definition_->stack_strengths_[i].setup
                                                                      : animated_stack_strengths_[i];
    driven_ffd_.resize(definition_->ffd_vertices_.size());
    driven_warp_strengths_.resize(definition_->warps_.size());
    driven_warp_points_.resize(definition_->warp_points_.size());
    for (std::size_t i = 0; i < driven_ffd_.size(); ++i)
        driven_ffd_[i] = animated_ffd_.empty() ? definition_->ffd_vertices_[i].setup : animated_ffd_[i];
    for (std::size_t i = 0; i < driven_warp_strengths_.size(); ++i)
        driven_warp_strengths_[i] = animated_warp_strengths_.empty() ? definition_->warps_[i].strength
                                                                    : animated_warp_strengths_[i];
    for (std::size_t i = 0; i < driven_warp_points_.size(); ++i)
        driven_warp_points_[i] = animated_warp_points_.empty() ? definition_->warp_points_[i].setup
                                                              : animated_warp_points_[i];
    if (!preview_ffd_points_.empty())
        for (std::size_t i = 0; i < driven_ffd_.size(); ++i)
            if (const auto input = preview_ffd_points_.find(definition_->ffd_vertices_[i].id);
                input != preview_ffd_points_.end())
                driven_ffd_[i] = input->second;
    if (!preview_warp_points_.empty())
        for (std::size_t i = 0; i < driven_warp_points_.size(); ++i)
            if (const auto input = preview_warp_points_.find(definition_->warp_points_[i].id);
                input != preview_warp_points_.end())
                driven_warp_points_[i] = input->second;
    drive_group_cache_.resize(definition_->drive_groups_.size());
    dirty_drive_groups_.assign(definition_->drive_groups_.size(), false);
    const auto publish_control = [&](std::size_t control) {
        if (previous_evaluated_controls_.size() != evaluated_controls_.size() ||
            previous_evaluated_controls_[control] != evaluated_controls_[control])
            for (const auto group : definition_->control_subscribers_[control])
                dirty_drive_groups_[group] = true;
    };
    for (std::size_t control = 0; control < evaluated_controls_.size(); ++control)
        if (!definition_->driven_control_[control] || control_overrides_[control])
            publish_control(control);

    using enum AnimationChannel;
    for (std::size_t group_index = 0; group_index < definition_->drive_groups_.size(); ++group_index) {
        const auto& group = definition_->drive_groups_[group_index];
        const auto property = group.property;
        const auto target = definition_->drives_[group.contributors.front()].target;
        if (property == control_value && control_overrides_[target]) {
            drive_group_cache_[group_index].valid = false;
            continue;
        }
        double* scalar = nullptr;
        int* integer = nullptr;
        std::optional<std::string>* key = nullptr;
        bool unit_value = false;
        if (property <= shear_y)
            scalar = &driven_bones_[target][static_cast<unsigned>(property)];
        else if (property <= tint_a) {
            scalar = &driven_slots_[target].tint[static_cast<unsigned>(property) - static_cast<unsigned>(tint_r)];
            unit_value = true;
        } else if (property == attachment)
            key = &driven_slots_[target].key;
        else if (property == draw_order)
            integer = &driven_slots_[target].order;
        else if (property <= constraint_shear) {
            auto& constraint = driven_constraints_[target];
            if (property == ik_bend)
                integer = &constraint.bend;
            else if (property == constraint_x || property == constraint_y)
                scalar = property == constraint_x ? &constraint.position.x : &constraint.position.y;
            else {
                scalar = property == constraint_mix ? &constraint.mix :
                    &constraint.influences[static_cast<unsigned>(property) - static_cast<unsigned>(constraint_translation)];
                unit_value = true;
            }
        } else if (property == ffd_x || property == ffd_y)
            scalar = property == ffd_x ? &driven_ffd_[target].x : &driven_ffd_[target].y;
        else if (property == warp_point_x || property == warp_point_y)
            scalar = property == warp_point_x ? &driven_warp_points_[target].x : &driven_warp_points_[target].y;
        else if (property == warp_strength || property == stack_strength) {
            scalar = property == warp_strength ? &driven_warp_strengths_[target] : &driven_stack_strengths_[target];
            unit_value = true;
        } else
            scalar = &evaluated_controls_[target];

        auto& group_cache = drive_group_cache_[group_index];
        const DrivenValue base = scalar ? DrivenValue{*scalar} : integer ? DrivenValue{*integer} : DrivenValue{*key};
        const bool cached_group = group_cache.valid && group_cache.base == base && !dirty_drive_groups_[group_index];
        if (cached_group) {
            if (scalar) *scalar = std::get<double>(group_cache.output);
            else if (integer) *integer = std::get<int>(group_cache.output);
            else *key = std::get<std::optional<std::string>>(group_cache.output);
            driven_order_ = driven_order_ || group_cache.writes_order;
            if (property == control_value) publish_control(target);
            continue;
        }

        recomputed_driven_properties_.emplace_back(group.target, property);
        group_cache.base = base;
        group_cache.writes_order = false;
        for (const auto index : group.contributors) {
            const auto& drive = definition_->drives_[index];
            const auto& binding = drive.binding;
            const auto input = evaluated_controls_[drive.source];
            auto& cached = drive_response_cache_[index];
            if (!cached || cached->first != input) {
                const auto preview = drive_preview_.find(drive.id);
                const auto parameters = preview == drive_preview_.end()
                    ? DriveParameters{binding.scale, binding.offset} : preview->second;
                cached = std::pair{input, sample_drive_response(binding, input) * parameters.scale + parameters.offset};
                ++recomputed_drive_curves_;
            }
            const auto value = cached->second;
            if (scalar) {
                double next = value;
                if (binding.combination == DriveCombination::add)
                    next += *scalar;
                else if (binding.combination == DriveCombination::multiply)
                    next *= *scalar;
                if (std::isfinite(next))
                    *scalar = next;
                if (unit_value)
                    *scalar = std::clamp(*scalar, 0.0, 1.0);
                if (property == control_value)
                    *scalar = control_value_for(std::get<ControlDefinition>(definition_->controls_[target].rig),
                                                *scalar);
            } else if (std::isfinite(value)) {
                if (key) {
                    const auto choice = std::clamp(std::round(value), 0.0,
                        static_cast<double>(binding.attachment_choices.size() - 1));
                    *key = binding.attachment_choices[static_cast<std::size_t>(choice)];
                } else if (property == ik_bend) {
                    *integer = value >= 0 ? 1 : -1;
                } else {
                    *integer = static_cast<int>(std::clamp(std::round(value),
                        static_cast<double>(std::numeric_limits<int>::min()),
                        static_cast<double>(std::numeric_limits<int>::max())));
                    group_cache.writes_order = true;
                }
            }
        }
        group_cache.output = scalar ? DrivenValue{*scalar} : integer ? DrivenValue{*integer} : DrivenValue{*key};
        group_cache.valid = true;
        driven_order_ = driven_order_ || group_cache.writes_order;
        if (property == control_value) publish_control(target);
    }
    constraint_inputs_dirty_ = constraint_inputs_dirty_ || driven_constraints_ != previous_driven_constraints_;
    for (std::size_t i = 0; i < driven_bones_.size(); ++i)
        if (previous_driven_bones_.empty() || driven_bones_[i] != previous_driven_bones_[i]) {
            first_dirty_ = std::min(first_dirty_, i);
            const auto end = definition_->constraints_.empty() ? definition_->bones_[i].subtree_end : i + 1;
            last_dirty_ = std::max(last_dirty_, end);
        }
}

void RigPose::reevaluate_full() {
    warp_stage_cache_.clear();
    mesh_offset_stage_cache_.clear();
    std::ranges::fill(bone_stamps_, std::nullopt);
    pose_graph_valid_ = false;
    drives_valid_ = false;
    drive_response_cache_.clear();
    drive_group_cache_.clear();
    first_dirty_ = 0;
    last_dirty_ = local_.size();
    for (auto& [attachment, stamp] : mesh_stamps_) {
        static_cast<void>(attachment);
        stamp.valid = false;
    }
    evaluate_impl(true);
}

Transform2D RigPose::authored_local(std::size_t index) const noexcept {
    return overrides_[index].value_or(animated_bones_.empty() ? definition_->bones_[index].setup
                                                               : animated_bones_[index]);
}

Transform2D RigPose::input_local(std::size_t index) const {
    auto transform = authored_local(index);
    if (!driven_bones_.empty()) {
        const auto& [x, y, angle_value, sx, sy, hx, hy] = driven_bones_[index];
        auto value = transform;
        value.translation = value.translation + Vector2{x, y};
        value.linear = value.linear * Transform2D::from_components({}, angle_value, {sx, sy}, {hx, hy}).linear;
        if (finite(value))
            transform = value;
    }
    return transform;
}

ConstraintDefinition RigPose::constraint_settings(std::size_t index) const {
    auto c = std::get<ConstraintDefinition>(definition_->constraints_[index].rig);
    c.enabled = c.enabled && constraint_active(index);
    const auto& constraints = driven_constraints_.empty() ? animated_constraints_ : driven_constraints_;
    if (!constraints.empty()) {
        c.mix = constraints[index].mix;
        c.bend = constraints[index].bend;
        c.position = constraints[index].position;
        c.influences = constraints[index].influences;
        c.path_position = constraints[index].path_position;
        c.path_spacing = constraints[index].path_spacing;
        c.path_rotation_mix = constraints[index].path_rotation_mix;
        c.physics_inertia = constraints[index].physics_inertia;
        c.physics_damping = constraints[index].physics_damping;
        c.physics_strength = constraints[index].physics_strength;
        c.physics_force = constraints[index].physics_force;
    }
    return c;
}

void RigPose::evaluate_constraint_graph() {
    using Kind = CompiledRig::PoseOperation::Kind;
    constexpr auto none = CompiledRig::no_transform;
    const bool initialize = !pose_graph_valid_;
    const auto later = std::greater<std::size_t>{};
    const auto enqueue = [&](std::size_t index) {
        if (pose_queued_[index]) return;
        pose_queued_[index] = true;
        pose_queue_.push_back(index);
        std::push_heap(pose_queue_.begin(), pose_queue_.end(), later);
    };
    const auto store = [&](std::size_t slot, Transform2D transform) {
        if (!initialize && pose_values_[slot] == transform) return;
        pose_values_[slot] = transform;
        if (const auto output = definition_->published_pose_values_[slot]; output != none) {
            auto& buffer = output % 2 == 0 ? local_ : world_;
            buffer[output / 2] = transform;
        }
        if (!initialize) {
            const auto start = definition_->pose_edge_offsets_[slot];
            const auto end = definition_->pose_edge_offsets_[slot + 1];
            for (auto edge = start; edge < end; ++edge)
                enqueue(definition_->pose_edges_[edge]);
        }
    };
    const auto read = [&](std::size_t slot, Transform2D fallback = {}) {
        return slot == none ? fallback : pose_values_[slot];
    };
    for (auto i = first_dirty_; i < last_dirty_; ++i)
        store(i, input_local(i));
    std::fill(constraint_ran_.begin(), constraint_ran_.end(), false);
    for (std::size_t i = 0; i < targets_.size(); ++i) {
        const auto settings = constraint_settings(i);
        if (initialize || settings != previous_constraint_settings_[i] || targets_[i] != previous_targets_[i]) {
            previous_constraint_settings_[i] = settings;
            previous_targets_[i] = targets_[i];
            if (!initialize)
                enqueue(definition_->constraint_operations_[i]);
        }
    }
    const auto execute = [&](std::size_t index) {
        const auto& op = definition_->pose_operations_[index];
        const auto parent = read(op.parent, definition_->origin_);
        if (op.kind == Kind::fk) {
            const auto& bone = definition_->bones_[op.index];
            store(op.output, inherited_transform(parent, bone.definition.inheritance) * read(op.local));
            recomputed_bones_.push_back(bone.id);
            return;
        }
        const auto& c = previous_constraint_settings_[op.index];
        if (!c.enabled || c.mix == 0) {
            constraint_inputs_[op.index].reset();
            constraint_failed_[op.index] = false;
            store(op.output, read(op.local));
            if (op.child_output != none)
                store(op.child_output, read(op.child));
            return;
        }
        const auto& bone = definition_->bones_[definition_->indices_.at(c.bone)];
        const auto inherited = inherited_transform(parent, bone.definition.inheritance);
        const auto target = c.kind == ConstraintKind::transform ? Vector2{} :
            targets_[op.index].value_or(op.target == none ? c.position : read(op.target).translation);
        const ConstraintInputs inputs{c, inherited, read(op.local), read(op.child),
            c.kind == ConstraintKind::transform ? read(op.target) : Transform2D{}, target};
        auto& last = constraint_inputs_[op.index];
        if (!initialize && last == inputs)
            return;
        last = inputs;
        auto first = inputs.bone, second = inputs.child;
        const bool solved = solve_constraint(c, inherited, inputs.transform_target, target, first, second);
        constraint_ran_[op.index] = true;
        constraint_failed_[op.index] = !solved;
        store(op.output, solved ? first : inputs.bone);
        if (op.child_output != none)
            store(op.child_output, solved ? second : inputs.child);
    };
    if (initialize) {
        for (std::size_t i = 0; i < definition_->pose_operations_.size(); ++i)
            execute(i);
    } else {
        while (!pose_queue_.empty()) {
            std::pop_heap(pose_queue_.begin(), pose_queue_.end(), later);
            const auto index = pose_queue_.back();
            pose_queue_.pop_back();
            pose_queued_[index] = false;
            execute(index);
        }
    }
    pose_graph_valid_ = true;
    skipped_fk_versions_ -= recomputed_bones_.size();
    for (std::size_t i = 0; i < targets_.size(); ++i) {
        const auto id = definition_->constraints_[i].id;
        if (constraint_ran_[i])
            recomputed_constraints_.push_back(id);
        else if (previous_constraint_settings_[i].enabled && previous_constraint_settings_[i].mix != 0)
            reused_constraints_.push_back(id);
        if (constraint_failed_[i])
            diagnostics_.push_back({id, "unsupported_or_degenerate_transform"});
    }
}

std::optional<Transform2D> RigPose::point_attachment_transform(ObjectId id) const {
    const auto found = definition_->point_attachments_.find(id);
    if (found == definition_->point_attachments_.end() || !bone_active(found->second.bone)) return std::nullopt;
    return world_[found->second.bone] * found->second.local;
}

void RigPose::evaluate() { evaluate_impl(false); }

void RigPose::evaluate_path_constraint(const ConstraintDefinition& c) {
    attachments();
    const auto found = std::ranges::find(paths_, c.target, &EvaluatedPath::id);
    if (found == paths_.end() || found->knots.size() < 2) return;
    // Sample the evaluated cubic into a deterministic arc-length table.
    struct Sample { Vector2 point; double length; };
    std::vector<Sample> samples{{found->knots.front().position.position, 0}};
    const auto count = found->knots.size() - (found->closed ? 0 : 1);
    for (std::size_t i = 0; i < count; ++i) {
        const auto& from = found->knots[i];
        const auto& to = found->knots[(i + 1) % found->knots.size()];
        for (int step = 1; step <= 128; ++step) {
            const double t = step / 128.0;
            const auto a = lerp(from.position.position, from.outgoing.position, t);
            const auto b = lerp(from.outgoing.position, to.incoming.position, t);
            const auto d = lerp(to.incoming.position, to.position.position, t);
            const auto point = lerp(lerp(a, b, t), lerp(b, d, t), t);
            const auto length = std::hypot(point.x - samples.back().point.x, point.y - samples.back().point.y);
            if (length > 0 && std::isfinite(length)) samples.push_back({point, samples.back().length + length});
        }
    }
    const auto length = samples.back().length;
    if (!(length > 0 && std::isfinite(length))) return;
    const auto distance = [&](double value, bool percent) { return percent ? value / 100 * length : value; };
    const auto start = distance(c.path_position, c.path_position_percent);
    const auto spacing = distance(c.path_spacing, c.path_spacing_percent);
    if (!std::isfinite(start) || !std::isfinite(spacing)) return;
    for (std::size_t i = 0; i < c.path_bones.size(); ++i)
        if (!std::isfinite(start + static_cast<double>(i) * spacing)) return;
    for (std::size_t i = 0; i < c.path_bones.size(); ++i) {
        auto at = start + static_cast<double>(i) * spacing;
        if (found->closed) { at = std::fmod(at, length); if (at < 0) at += length; }
        else at = std::clamp(at, 0., length);
        auto hi = std::ranges::lower_bound(samples, at, {}, &Sample::length);
        if (hi == samples.begin()) ++hi;
        if (hi == samples.end()) --hi;
        const auto lo = std::prev(hi);
        const auto tangent = hi->point - lo->point;
        const auto position = lerp(lo->point, hi->point, (at - lo->length) / (hi->length - lo->length));
        const auto index = definition_->indices_.at(c.path_bones[i]);
        const auto& bone = definition_->bones_[index];
        const auto parent = inherited_transform(bone.parent ? world_[*bone.parent] : definition_->origin_,
                                                bone.definition.inheritance);
        const auto inverse = parent.inverse();
        if (!inverse) continue;
        auto& local = local_[index];
        local.translation = lerp(local.translation, inverse->local_to_world(position), c.mix);
        if (c.path_tangent) {
            const auto relative = inverse->linear * tangent;
            const auto axis = local.linear * Vector2{1, 0};
            if (std::hypot(axis.x, axis.y) > 0)
                local.linear = rotation(wrap_angle(angle(relative) - angle(axis)) * c.path_rotation_mix) * local.linear;
        }
        fk(index, bone.subtree_end, true);
    }
}

void RigPose::evaluate_impl(bool reference) {
    if (definition_->ordered_constraints_) {
        reference = true;
        first_dirty_ = 0;
        last_dirty_ = local_.size();
    }
    recomputed_bones_.clear();
    skipped_fk_versions_ = reference ? 0 : definition_->pose_fk_operations_;
    recomputed_constraints_.clear();
    reused_constraints_.clear();
    evaluate_drives();
    if (first_dirty_ < last_dirty_ || constraint_inputs_dirty_ || (!reference && !definition_->constraints_.empty() && !pose_graph_valid_)) {
        diagnostics_.clear();
        if (!reference && !definition_->constraints_.empty()) {
            if (!pose_graph_valid_) {
                first_dirty_ = 0;
                last_dirty_ = local_.size();
            }
            evaluate_constraint_graph();
        } else {
            for (auto i = first_dirty_; i < last_dirty_; ++i)
                local_[i] = input_local(i);
            fk(first_dirty_, last_dirty_, reference);
            for (std::size_t i = 0; i < definition_->constraints_.size(); ++i) {
                const auto c = constraint_settings(i);
                if (c.kind == ConstraintKind::physics) {
                    const auto id = definition_->constraints_[i].id;
                    const bool advance = physics_integrate_ || physics_reset_targets_.contains(id);
                    if (!physics_active_ || (advance && (!c.enabled || c.physics_inertia == 0))) {
                        physics_states_.erase(id);
                        continue;
                    }
                    if (!advance && !physics_states_.contains(id)) continue;
                    const auto index = definition_->indices_.at(c.bone);
                    const auto target = world_[index].translation;
                    auto [state, fresh] = physics_states_.try_emplace(id, PhysicsState{target, {}, physics_tick_});
                    if (fresh) continue;
                    const auto dt = physics_integrate_ ?
                        static_cast<double>(physics_tick_ - state->second.tick) / animation_ticks_per_second : 0.0;
                    const auto& previous = state->second;
                    const auto denominator = c.physics_inertia + dt * c.physics_damping + dt * dt * c.physics_strength;
                    const auto numerator = previous.velocity * c.physics_inertia +
                        ((target - previous.position) * c.physics_strength + c.physics_force) * dt;
                    const auto velocity = dt == 0 ? previous.velocity :
                        Vector2{numerator.x / denominator, numerator.y / denominator};
                    const auto position = previous.position + velocity * dt;
                    if (!finite(position) || !finite(velocity)) {
                        diagnostics_.push_back({id, "nonfinite_physics_response"});
                        continue;
                    }
                    if (physics_integrate_) state->second = {position, velocity, physics_tick_};
                    if (c.mix == 0) continue;
                    const auto& bone = definition_->bones_[index];
                    const auto parent = inherited_transform(bone.parent ? world_[*bone.parent] : definition_->origin_,
                                                            bone.definition.inheritance);
                    if (const auto inverse = parent.inverse()) {
                        local_[index].translation = inverse->local_to_world(lerp(target, position, c.mix));
                        fk(index, bone.subtree_end, true);
                        recomputed_constraints_.push_back(id);
                    } else diagnostics_.push_back({id, "unsupported_or_degenerate_transform"});
                    continue;
                }
                if (!c.enabled) continue;
                if (c.kind == ConstraintKind::path) {
                    evaluate_path_constraint(c);
                    continue;
                }
                if (c.mix == 0) continue;
                const auto bone_index = definition_->indices_.at(c.bone);
                const auto& bone = definition_->bones_[bone_index];
                const auto parent = inherited_transform(bone.parent ? world_[*bone.parent] : definition_->origin_,
                                                        bone.definition.inheritance);
                const auto target_index = c.target ? definition_->indices_.at(c.target) : 0;
                const auto target = targets_[i].value_or(c.target ? world_[target_index].translation : c.position);
                const auto transform_target = c.local ? local_[target_index] : world_[target_index];
                const auto child = c.kind == ConstraintKind::two_bone ? definition_->indices_.at(c.child) : bone_index;
                auto first = local_[bone_index], second = local_[child];
                const auto id = definition_->constraints_[i].id;
                recomputed_constraints_.push_back(id);
                if (solve_constraint(c, parent, transform_target, target, first, second)) {
                    local_[bone_index] = first;
                    if (child != bone_index) local_[child] = second;
                    fk(bone_index, bone.subtree_end, reference);
                } else {
                    diagnostics_.push_back({id, "unsupported_or_degenerate_transform"});
                }
            }
        }
        first_dirty_ = local_.size();
        last_dirty_ = 0;
        constraint_inputs_dirty_ = false;
    } else {
        for (std::size_t i = 0; i < previous_constraint_settings_.size(); ++i)
            if (previous_constraint_settings_[i].enabled && previous_constraint_settings_[i].mix != 0)
                reused_constraints_.push_back(definition_->constraints_[i].id);
    }
    attachments();
}
ProjectResult<EditReceipt> RigPose::commit_overrides(Project& project) const {
    if (!definition_->authoring_)
        return error(invalid_reference, "Character poses require explicit authoring overrides");
    std::vector<ProjectCommand> edits;
    for (std::size_t i = 0; i < overrides_.size(); ++i)
        if (overrides_[i])
            edits.push_back(UpdateTransform{definition_->bones_[i].id, *overrides_[i]});
    return project.execute(edits, {definition_->document_, definition_->revision_});
}
} // namespace foundation
