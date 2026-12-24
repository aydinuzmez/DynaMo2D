#include "project_internal.hpp"
#include "foundation/skeleton.hpp"
#include <foundation/deformation.hpp>

#include <algorithm>
#include <limits>
#include <random>
#include <system_error>

namespace foundation {
namespace project_detail {

bool finite(Transform2D value) noexcept {
    const auto [a, b, c, d] = value.linear;
    const auto [x, y] = value.translation;
    return std::isfinite(a) && std::isfinite(b) && std::isfinite(c) &&
           std::isfinite(d) && std::isfinite(x) && std::isfinite(y);
}

bool valid_text(std::string_view value) noexcept {
    // Reject control bytes and malformed UTF-8, including overlong encodings and surrogate code points.
    for (std::size_t i = 0; i < value.size();) {
        const auto lead = static_cast<unsigned char>(value[i++]);
        if (lead < 0x20 || lead == 0x7f) {
            return false;
        }
        if (lead < 0x80) {
            continue;
        }
        if (lead < 0xc2 || lead > 0xf4) {
            return false;
        }
        const std::size_t count = lead < 0xe0 ? 1U : lead < 0xf0 ? 2U : 3U;
        if (count > value.size() - i) {
            return false;
        }
        const auto next = static_cast<unsigned char>(value[i]);
        if ((lead == 0xe0 && next < 0xa0) || (lead == 0xed && next >= 0xa0) ||
            (lead == 0xf0 && next < 0x90) || (lead == 0xf4 && next >= 0x90)) {
            return false;
        }
        for (std::size_t j = 0; j < count; ++j) {
            if ((static_cast<unsigned char>(value[i++]) & 0xc0) != 0x80) {
                return false;
            }
        }
    }
    return true;
}

bool valid_properties(const Properties& properties) noexcept {
    return std::ranges::all_of(properties, [](const auto& pair) {
        return !pair.first.empty() && valid_text(pair.first) && valid_text(pair.second);
    });
}

bool valid_asset_path(std::string_view path, bool linked) noexcept {
    if (linked)
        while (path.starts_with("../")) path.remove_prefix(3);
    if (!valid_text(path) || path.find_first_of("\\:<>|\"?*") != std::string_view::npos) {
        return false;
    }
    while (true) {
        const auto split = path.find('/');
        const auto part = path.substr(0, split);
        if (part.empty() || part == "." || part == ".." || part.back() == '.' || part.back() == ' ') {
            return false;
        }
        if (split == std::string_view::npos) {
            return true;
        }
        path.remove_prefix(split + 1);
    }
}

std::unexpected<ProjectError> fail(ProjectErrorCode code, std::string detail) {
    return std::unexpected(ProjectError{code, std::move(detail)});
}

} // namespace project_detail

namespace {

using namespace project_detail;
using enum ProjectErrorCode;

std::uint64_t random_scope() {
    std::random_device source;
    std::uniform_int_distribution<std::uint64_t> values(1);
    return values(source);
}

template <typename Map>
const typename Map::mapped_type* lookup(const Map& map, const typename Map::key_type& key) {
    const auto found = map.find(key);
    return found == map.end() ? nullptr : &found->second;
}

template <typename Record, typename Id>
const Record* staged(const std::map<Id, Record>& base, const std::map<Id, Delta<Record>>& delta, Id id) {
    const auto change = lookup(delta, id);
    return change ? (change->after ? &*change->after : nullptr) : lookup(base, id);
}

template <typename Record, typename Id>
void set_record(const std::map<Id, Record>& base, std::map<Id, Delta<Record>>& delta,
                Id id, std::optional<Record> record) {
    auto [entry, inserted] = delta.try_emplace(id);
    if (inserted) {
        if (const auto original = lookup(base, id)) {
            entry->second.before = *original;
        }
    }
    entry->second.after = std::move(record);
    if (entry->second.before == entry->second.after) {
        delta.erase(entry);
    }
}

template <typename Fn>
void each_child(const Edges& edges, ObjectId parent, Fn&& fn) {
    for (auto it = edges.lower_bound({parent, {}}); it != edges.end() && it->first == parent; ++it) {
        fn(*it);
    }
}

template <typename Id>
bool valid_optional_id(Id id) {
    return id == Id{} || static_cast<bool>(id);
}

bool valid_name_value(std::string_view name) {
    return !name.empty() && valid_text(name);
}

std::size_t size_of(const Properties& properties) {
    std::size_t total = 0;
    for (const auto& [key, value] : properties) {
        total += sizeof(Properties::value_type) + 3 * sizeof(void*) + key.capacity() + value.capacity();
    }
    return total;
}

std::size_t key_bytes(const std::vector<AnimationKey>& keys) {
    auto bytes = keys.capacity() * sizeof(AnimationKey);
    for (const auto& key : keys)
        if (const auto value = std::get_if<std::string>(&key.value)) bytes += value->capacity();
    return bytes;
}

std::size_t event_bytes(const std::vector<AnimationEvent>& events) {
    auto bytes = events.capacity() * sizeof(AnimationEvent);
    for (const auto& event : events) {
        bytes += event.name.capacity();
        if (const auto payload = std::get_if<std::string>(&event.payload)) bytes += payload->capacity();
    }
    return bytes;
}

std::size_t clip_bytes(const ClipDelta& clip) {
    auto bytes = clip.before.name.capacity() + clip.after.name.capacity() +
                 clip.changed.capacity() * sizeof(ClipDelta::Keys) +
                 (clip.removed.capacity() + clip.added.capacity()) * sizeof(ClipDelta::Track) +
                 event_bytes(clip.events.before) + event_bytes(clip.events.after);
    for (const auto& track : clip.changed) bytes += key_bytes(track.keys.before) + key_bytes(track.keys.after);
    for (const auto* tracks : {&clip.removed, &clip.added})
        for (const auto& track : *tracks) bytes += key_bytes(track.value.keys);
    return bytes;
}

std::size_t rig_bytes(const RigDefinition& definition) {
    if (const auto drive = std::get_if<DriveDefinition>(&definition))
        return drive->response.capacity() * sizeof(ResponseKey);
    if (const auto control = std::get_if<ControlDefinition>(&definition))
        return control->description.capacity() + control->unit.capacity() + control->group.capacity();
    if (const auto mesh = std::get_if<MeshDefinition>(&definition)) {
        auto bytes = mesh->vertices.capacity() * sizeof(MeshVertex) +
                     mesh->triangles.capacity() * sizeof(MeshTriangle) +
                     mesh->bones.capacity() * sizeof(MeshBindBone) + size_of(mesh->metadata) +
                     mesh->stack.capacity() * sizeof(DeformerOperation) +
                     mesh->edges.capacity() * sizeof(std::array<MeshVertexId, 2>);
        for (const auto& vertex : mesh->vertices)
            bytes += vertex.influences.capacity() * sizeof(MeshInfluence);
        return bytes;
    }
    if (const auto* sequence = image_sequence(definition))
        return sequence->frames.capacity() * sizeof(AssetId);
    if (const auto path = std::get_if<PathAttachmentDefinition>(&definition)) {
        auto bytes = path->knots.capacity() * sizeof(PathKnot);
        for (const auto& knot : path->knots)
            for (const auto* point : {&knot.position, &knot.incoming, &knot.outgoing})
                bytes += point->influences.capacity() * sizeof(MeshInfluence);
        return bytes;
    }
    if (const auto mask = std::get_if<ClippingAttachmentDefinition>(&definition))
        return mask->vertices.capacity() * sizeof(Vector2);
    if (const auto box = std::get_if<BoundingBoxAttachmentDefinition>(&definition))
        return box->vertices.capacity() * sizeof(Vector2);
    if (const auto slot=std::get_if<SlotDefinition>(&definition)) return slot->key.capacity();
    if (const auto* constraint = std::get_if<ConstraintDefinition>(&definition))
        return constraint->path_bones.capacity() * sizeof(ObjectId);
    if (const auto skin=std::get_if<SkinDefinition>(&definition)) {
        auto bytes=skin->entries.capacity()*sizeof(SkinEntry) +
            (skin->bones.capacity() + skin->constraints.capacity()) * sizeof(ObjectId);
        for (const auto& entry:skin->entries) bytes+=entry.key.capacity();
        return bytes;
    }
    if (const auto clip = std::get_if<AnimationDefinition>(&definition)) {
        auto bytes = clip->tracks.capacity() * sizeof(AnimationTrack) + event_bytes(clip->events);
        for (const auto& track : clip->tracks) bytes += key_bytes(track.keys);
        return bytes;
    }
    if (const auto character=std::get_if<CharacterDefinition>(&definition)) {
        const auto map_bytes = [](const auto& map) {
            return map.size() * (sizeof(typename std::remove_cvref_t<decltype(map)>::value_type) + 3 * sizeof(void*));
        };
        auto bytes = map_bytes(character->bones) + map_bytes(character->regions) +
                     map_bytes(character->constraints) + map_bytes(character->controls) +
                     map_bytes(character->mesh_weights);
        for (const auto& [mesh, weights] : character->mesh_weights) {
            static_cast<void>(mesh);
            bytes += map_bytes(weights.vertices);
            for (const auto& [vertex, influences] : weights.vertices) {
                static_cast<void>(vertex);
                bytes += influences.capacity() * sizeof(MeshInfluence);
            }
        }
        return bytes;
    }
    return 0;
}

std::size_t journal_bytes(const Journal& journal) {
    std::size_t total = sizeof(Journal) + 2 * sizeof(void*) + journal.description.capacity();
    for (const auto& entry : journal.objects) {
        const auto& change = entry.second;
        total += sizeof(entry) + 3 * sizeof(void*);
        if (change.before) total += change.before->name.capacity()+rig_bytes(change.before->rig);
        if (change.after) total += change.after->name.capacity()+rig_bytes(change.after->rig);
    }
    for (const auto& entry : journal.clips) total += sizeof(entry) + 3 * sizeof(void*) + clip_bytes(entry.second);
    for (const auto& entry : journal.assets) {
        const auto& change = entry.second;
        total += sizeof(entry) + 3 * sizeof(void*);
        if (change.before) total += change.before->path.capacity() + size_of(change.before->metadata);
        if (change.after) total += change.after->path.capacity() + size_of(change.after->metadata);
    }
    if (journal.metadata) {
        const auto& [before, after] = *journal.metadata;
        total += before.name.capacity() + after.name.capacity() + size_of(before.fields) + size_of(after.fields);
    }
    if (journal.settings) {
        total += size_of(journal.settings->first) + size_of(journal.settings->second);
    }
    return total;
}

/// Drops the whole records of the clips that `clips` describes.
void drop_whole_clips(Journal& journal) noexcept {
    for (const auto& entry : journal.clips) journal.objects.erase(entry.first);
}

/// The kind of an object as step names show it, for one object and for several.
std::pair<std::string_view, std::string_view> kind_names(const RigDefinition& rig) {
    constexpr std::array<std::pair<std::string_view, std::string_view>, std::variant_size_v<RigDefinition>> names{{
        {"Object", "Objects"}, {"Skeleton", "Skeletons"}, {"Bone", "Bones"}, {"Slot", "Slots"}, {"Image", "Images"},
        {"Skin", "Skins"}, {"Constraint", "Constraints"}, {"Character", "Characters"}, {"Animation", "Animations"},
        {"Mesh", "Meshes"}, {"Mesh", "Meshes"}, {"FFD Point", "FFD Points"}, {"Warp", "Warps"},
        {"Warp Point", "Warp Points"}, {"Rig Control", "Rig Controls"}, {"Driven Parameter", "Driven Parameters"},
        {"Deformer Strength", "Deformer Strengths"}, {"Point", "Points"}, {"Reference Image", "Reference Images"},
        {"Bounding Box", "Bounding Boxes"}, {"Clipping Attachment", "Clipping Attachments"}, {"Path", "Paths"}}};
    return names[rig.index()];
}

/// Names a step after its commands and the kind of the objects that they name, such as "Edit Slot" or "Delete Bones".
std::string step_name(std::span<const ProjectCommand> commands, const Journal& journal) {
    constexpr std::array<std::string_view, std::variant_size_v<ProjectCommand>> descriptions{
        "Create", "Delete", "Rename", "Transform", "Reparent",
        "Reorder Objects", "Edit Project Metadata", "Edit Project Settings", "Register Asset", "Remove Asset",
        "Assign Asset", "Edit", "Duplicate Bone", "Duplicate Rig", "Duplicate Hierarchy",
        "Make Character Unique", "Edit Animation Keys", "Duplicate Animation", "Edit Mesh Vertices",
        "Split Mesh Edge", "Flip Mesh Edge", "Add Mesh Vertex", "Add Mesh Face", "Remove Mesh Elements",
        "Triangulate Mesh", "Weld Mesh Boundary", "Relink Asset", "Add Mesh Point", "Reshape Mesh", "Edit Mesh Edges"};
    const auto joined = [](std::string_view verb, std::string_view noun) {
        return std::string(verb) + ' ' + std::string(noun);
    };
    std::set<ObjectId> ids;
    std::set<std::string_view> kinds;
    std::string_view plural;
    const auto add_kind = [&](const RigDefinition& rig) {
        const auto names = kind_names(rig);
        kinds.insert(names.first);
        plural = names.second;
    };
    const auto add_object = [&](ObjectId id) {
        const auto* change = lookup(journal.objects, id);
        if (change && ids.insert(id).second) add_kind(change->after ? change->after->rig : change->before->rig);
    };
    const auto noun = [&](std::size_t count) {
        return kinds.size() != 1 ? (count == 1 ? std::string_view{"Object"} : std::string_view{"Objects"})
                                 : count == 1 ? *kinds.begin() : plural;
    };
    const auto type = commands.front().index();
    if (std::ranges::all_of(commands, [type](const auto& command) { return command.index() == type; })) {
        std::size_t created = 0;
        bool named = false;
        for (const auto& command : commands)
            std::visit([&]<typename Command>(const Command& value) {
                if constexpr (std::is_same_v<Command, CreateObject>) {
                    named = true;
                    ++created;
                    add_kind(value.rig);
                } else if constexpr (std::is_same_v<Command, DeleteObject> || std::is_same_v<Command, RenameObject> ||
                                     std::is_same_v<Command, UpdateTransform> || std::is_same_v<Command, ReparentObject> ||
                                     std::is_same_v<Command, UpdateRig>) {
                    named = true;
                    add_object(value.id);
                }
            }, command);
        return named ? joined(descriptions[type], noun(created + ids.size())) : std::string(descriptions[type]);
    }
    // Commands of several types. New objects name the step, or else the one kind that all changed objects have.
    const auto first = std::ranges::find_if(commands, [](const auto& command) {
        return std::holds_alternative<CreateObject>(command); });
    const bool deletes = std::ranges::any_of(commands, [](const auto& command) {
        return std::holds_alternative<DeleteObject>(command); });
    if (first != commands.end() && !deletes)
        return joined("Create", kind_names(std::get<CreateObject>(*first).rig).first);
    if (first == commands.end() && !journal.metadata && !journal.settings) {
        for (const auto& [id, change] : journal.objects) {
            static_cast<void>(change);
            add_object(id);
        }
        if (kinds.size() == 1) return joined("Edit", noun(ids.size()));
    }
    return "Edit Project";
}

Transform2D effective_parent(Transform2D parent,const ObjectRecord& record) {
    if (const auto bone=std::get_if<BoneDefinition>(&record.rig)) return inherited_transform(parent,bone->inheritance);
    return parent;
}

template <typename Read>
ProjectResult<Transform2D> world_for(ObjectId id, Read read, std::map<ObjectId, Transform2D>* cache = nullptr) {
    const auto requested = read(id);
    if (!id || !requested) {
        return fail(invalid_id, "Object does not exist");
    }
    if (cache) {
        if (const auto ready = lookup(*cache, id)) return *ready;
        const auto parent = lookup(*cache, requested->parent);
        if (!requested->parent || parent) {
            const auto result = parent ? effective_parent(*parent,*requested) * requested->local : requested->local;
            if (!finite(result)) return fail(invalid_transform, "World transform is out of range");
            cache->emplace(id, result);
            return result;
        }
    }
    std::vector<const ObjectRecord*> chain;
    Transform2D world;
    while (id) {
        if (cache) {
            if (const auto ready = lookup(*cache, id)) {
                world = *ready;
                break;
            }
        }
        const auto record = read(id);
        chain.push_back(record);
        id = record->parent;
    }
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        world = (*it)->parent ? effective_parent(world,**it) * (*it)->local : (*it)->local;
        if (!finite(world)) {
            return fail(invalid_transform, "World transform is out of range");
        }
        if (cache) {
            cache->emplace((*it)->id, world);
        }
    }
    return world;
}

} // namespace

namespace {
/// Ranked siblings come first. Others, and equal ranks, follow the order of creation: random allocation scopes
/// do not sort by age, so their issue position decides. A scope without a position belongs to this session.
void sort_sibling_order(std::vector<ObjectId>& ids, const std::map<std::uint64_t, std::size_t>& scopes, const auto& read) {
    const auto rank = [&](ObjectId id) {
        const auto& order = read(id)->sibling_order;
        const auto* age = lookup(scopes, id.scope);
        return std::tuple{!order.has_value(), order.value_or(0), age ? *age : scopes.size(), id};
    };
    std::ranges::sort(ids, {}, rank);
}
bool only_sibling_order_changed(const ObjectRecord& before, const ObjectRecord& after) {
    return before.sibling_order != after.sibling_order && before.parent == after.parent &&
           before.name == after.name && before.local == after.local &&
           before.asset == after.asset && before.rig == after.rig;
}
} // namespace

struct Project::State::Draft {
    explicit Draft(const State& source) : base(source), next(source.next_id) {}

    const State& base;
    std::uint64_t next;
    Journal journal;
    Edges added;
    Edges removed;
    std::map<std::string, std::optional<AssetId>, std::less<>> paths;
    std::map<AssetId, std::size_t> uses;

    [[nodiscard]] const ObjectRecord* object(ObjectId id) const { return staged(base.objects, journal.objects, id); }
    [[nodiscard]] const AssetRecord* asset(AssetId id) const { return staged(base.assets, journal.assets, id); }

    [[nodiscard]] std::vector<ObjectId> children(ObjectId parent) const {
        std::vector<ObjectId> result;
        each_child(base.edges, parent, [&](auto edge) { if (!removed.contains(edge)) result.push_back(edge.second); });
        each_child(added, parent, [&](auto edge) { result.push_back(edge.second); });
        std::ranges::sort(result);
        return result;
    }

    [[nodiscard]] std::size_t use_count(AssetId id) const {
        if (const auto value = lookup(uses, id)) return *value;
        if (const auto value = lookup(base.asset_uses, id)) return *value;
        return 0;
    }

    void set_edge(ObjectId parent, ObjectId id, bool present) {
        const auto edge = std::pair{parent, id};
        if (base.edges.contains(edge)) {
            if (present) removed.erase(edge);
            else removed.insert(edge);
        } else if (present) {
            added.insert(edge);
        } else {
            added.erase(edge);
        }
    }

    void index_object(ObjectId id, const ObjectRecord* before, const ObjectRecord* value) {
        const AssetId previous = before ? before->asset : AssetId{};
        const AssetId after = value ? value->asset : AssetId{};
        if (previous != after) {
            if (previous) uses.insert_or_assign(previous, use_count(previous) - 1);
            if (after) uses.insert_or_assign(after, use_count(after) + 1);
        }
        const auto* before_frames = before ? image_sequence(before->rig) : nullptr;
        const auto* after_frames = value ? image_sequence(value->rig) : nullptr;
        if ((!before_frames || !after_frames || before_frames->frames != after_frames->frames)) {
            if (before_frames)
                for (auto frame : before_frames->frames)
                    uses.insert_or_assign(frame, use_count(frame) - 1);
            if (after_frames)
                for (auto frame : after_frames->frames)
                    uses.insert_or_assign(frame, use_count(frame) + 1);
        }
        if (before && (!value || before->parent != value->parent)) set_edge(before->parent, id, false);
        if (value && (!before || before->parent != value->parent)) set_edge(value->parent, id, true);
    }

    void put(ObjectId id, std::optional<ObjectRecord> value) {
        index_object(id, object(id), value ? &*value : nullptr);
        set_record(base.objects, journal.objects, id, std::move(value));
    }

    void put(AssetId id, std::optional<AssetRecord> value) {
        if (const auto before = asset(id)) paths.insert_or_assign(before->path, std::nullopt);
        if (value) paths.insert_or_assign(value->path, id);
        set_record(base.assets, journal.assets, id, std::move(value));
    }

    std::map<std::size_t,ObjectId> created;
    std::map<std::size_t, AssetId> registered_assets;
    std::size_t command_index=0;
    bool rig_check=false;

    bool resolve(ObjectId& id) const {
        if (id.scope!=0 || id.sequence==0) return true;
        const auto found=created.find(static_cast<std::size_t>(id.sequence-1));
        if (found==created.end()) return false;
        id=found->second;
        return true;
    }

    bool resolve(RigDefinition& definition) const {
        if (auto skin=std::get_if<SkinDefinition>(&definition)) {
            for (auto& bone : skin->bones) if (!resolve(bone)) return false;
            for (auto& constraint : skin->constraints) if (!resolve(constraint)) return false;
            for (auto& entry:skin->entries) {
                if (!resolve(entry.slot)||!resolve(entry.region)) return false;
            }
        }
        if (auto constraint=std::get_if<ConstraintDefinition>(&definition)) {
            for (auto& bone : constraint->path_bones) if (!resolve(bone)) return false;
            return resolve(constraint->bone)&&resolve(constraint->child)&&resolve(constraint->target);
        }
        if (auto clip = std::get_if<AnimationDefinition>(&definition)) {
            if (!resolve(clip->rig)) return false;
            for (auto& track : clip->tracks)
                if (!resolve(track.target)) return false;
        }
        if (auto mesh = std::get_if<MeshDefinition>(&definition)) {
            for (auto& bone : mesh->bones)
                if (!resolve(bone.id)) return false;
            for (auto& vertex : mesh->vertices)
                for (auto& influence : vertex.influences)
                    if (!resolve(influence.bone)) return false;
        }
        if (auto warp = std::get_if<WarpDefinition>(&definition))
            for (auto& mesh : warp->additional_meshes)
                if (!resolve(mesh)) return false;
        if (auto drive = std::get_if<DriveDefinition>(&definition))
            return resolve(drive->source) && resolve(drive->target);
        if (auto path = std::get_if<PathAttachmentDefinition>(&definition))
            for (auto& knot : path->knots)
                for (auto* point : {&knot.position, &knot.incoming, &knot.outgoing})
                    for (auto& influence : point->influences)
                        if (!resolve(influence.bone)) return false;
        if (auto mask = std::get_if<ClippingAttachmentDefinition>(&definition))
            return resolve(mask->end_slot);
        if (auto attachment = std::get_if<MeshAttachmentDefinition>(&definition))
            return resolve(attachment->mesh) && resolve(attachment->source_attachment);
        if (auto character=std::get_if<CharacterDefinition>(&definition)) {
            if (!resolve(character->skeleton) || !resolve(character->skin)) return false;
            std::map<ObjectId, CharacterBoneOverride> resolved;
            for (auto [id, value] : character->bones) {
                auto bone = id;
                if (!resolve(bone) || !resolved.emplace(bone, value).second) return false;
            }
            character->bones = std::move(resolved);
            std::map<ObjectId, CharacterRegionOverride> regions;
            for (const auto& [id, value] : character->regions) {
                auto region = id;
                if (!resolve(region) || !regions.emplace(region, value).second) return false;
            }
            character->regions = std::move(regions);
            std::map<ObjectId, CharacterConstraintOverride> constraints;
            for (const auto& [id, value] : character->constraints) {
                auto constraint = id;
                if (!resolve(constraint) || !constraints.emplace(constraint, value).second) return false;
            }
            character->constraints = std::move(constraints);
            std::map<ObjectId, double> controls;
            for (auto [id, value] : character->controls) {
                auto control = id;
                if (!resolve(control) || !controls.emplace(control, value).second) return false;
            }
            character->controls = std::move(controls);
            std::map<ObjectId, CharacterMeshWeights> meshes;
            for (auto& [mesh_id, weights] : character->mesh_weights) {
                auto resolved_mesh = mesh_id;
                for (auto& [vertex, influences] : weights.vertices) {
                    static_cast<void>(vertex);
                    for (auto& influence : influences)
                        if (!resolve(influence.bone)) return false;
                }
                if (!resolve(resolved_mesh) || !meshes.emplace(resolved_mesh, std::move(weights)).second)
                    return false;
            }
            character->mesh_weights = std::move(meshes);
        }
        return true;
    }

    [[nodiscard]] ProjectResult<void> prepare_animation_identities(
        ObjectId id, AnimationDefinition& clip, const AnimationDefinition* before = nullptr) const {
        std::set<std::uint64_t> existing;
        auto each_identity = [](const AnimationDefinition& value, const auto& consume) {
            for (const auto& track : value.tracks)
                for (const auto& key : track.keys) consume(key.id);
            for (const auto& event : value.events) consume(event.id);
        };
        const auto known = lookup(base.animation_identities, id);
        auto issued = known ? *known : 0;
        if (before) {
            issued = std::max(issued, before->last_identity);
            each_identity(*before, [&](std::uint64_t identity) { existing.insert(identity); });
        }
        bool reissued = false;
        each_identity(clip, [&](std::uint64_t identity) {
            if (identity <= issued && !existing.contains(identity)) reissued = true;
            clip.last_identity = std::max(clip.last_identity, identity);
        });
        if (reissued) return fail(invalid_id, "Animation key or marker identity was already retired");
        clip.last_identity = std::max(clip.last_identity, issued);
        return {};
    }

    [[nodiscard]] ProjectResult<void> apply(CreateObject command) {
        if (command.parent_command) {
            if (command.parent) return fail(invalid_reference,"Use a parent ID or a transaction reference");
            command.parent=rig_transaction_ref(*command.parent_command);
        }
        if (command.asset_command) {
            const auto registered = registered_assets.find(*command.asset_command);
            if (command.asset || registered == registered_assets.end())
                return fail(invalid_reference, "Expected an earlier asset registration in this transaction");
            command.asset = registered->second;
        }
        if (!resolve(command.parent) || !resolve(command.rig))
            return fail(invalid_reference,"Unknown transaction reference");
        if (!valid_name_value(command.name)) return fail(invalid_name, "Expected a nonempty UTF-8 object name");
        if (!finite(command.local)) return fail(invalid_transform, "Local transform must be finite");
        if (!valid_optional_id(command.parent) || (command.parent && !object(command.parent))) {
            return fail(invalid_reference, "Parent does not exist");
        }
        if (!valid_optional_id(command.asset) || (command.asset && !asset(command.asset))) {
            return fail(invalid_reference, "Asset does not exist");
        }
        if (next == std::numeric_limits<std::uint64_t>::max()) return fail(exhausted, "Identity space exhausted");
        const ObjectId id{base.identity_scope, next++};
        if (object(id)) return fail(duplicate, "Object identity collision");
        if (auto clip = std::get_if<AnimationDefinition>(&command.rig))
            if (auto prepared = prepare_animation_identities(id, *clip); !prepared) return prepared;
        rig_check|=command.rig.index()!=0 || (command.parent && object(command.parent)->rig.index()!=0);
        put(id, ObjectRecord{id, command.name, command.parent, command.local, command.asset,std::move(command.rig)});
        if (rig_check) created.emplace(command_index,id);
        return {};
    }

    [[nodiscard]] ProjectResult<void> apply(const DeleteObject& command) {
        if (!object(command.id)) return fail(invalid_id, "Object does not exist");
        std::vector<ObjectId> pending{command.id};
        while (!pending.empty()) {
            const auto id = pending.back();
            pending.pop_back();
            rig_check|=object(id)->rig.index()!=0;
            const auto descendants = children(id);
            pending.insert(pending.end(), descendants.begin(), descendants.end());
            put(id, std::nullopt);
        }
        return {};
    }

    [[nodiscard]] ProjectResult<void> apply(const RenameObject& command) {
        const auto before = object(command.id);
        if (!before) return fail(invalid_id, "Object does not exist");
        if (!valid_name_value(command.name)) return fail(invalid_name, "Expected a nonempty UTF-8 object name");
        auto value = *before;
        value.name = command.name;
        put(command.id, std::move(value));
        return {};
    }

    [[nodiscard]] ProjectResult<void> apply(const UpdateTransform& command) {
        const auto before = object(command.id);
        if (!before) return fail(invalid_id, "Object does not exist");
        if (!finite(command.local)) return fail(invalid_transform, "Local transform must be finite");
        if ((std::holds_alternative<PointAttachmentDefinition>(before->rig) ||
             std::holds_alternative<BoundingBoxAttachmentDefinition>(before->rig) ||
             std::holds_alternative<ClippingAttachmentDefinition>(before->rig)) && !command.local.inverse())
            return fail(invalid_transform, "Attachment transform must be invertible");
        auto value = *before;
        value.local = command.local;
        const bool bone = std::holds_alternative<BoneDefinition>(value.rig);
        rig_check |= (base.character_count != 0 && bone) ||
            (base.path_count != 0 && (bone || std::holds_alternative<SkeletonDefinition>(value.rig)));
        put(command.id, std::move(value));
        return {};
    }

    [[nodiscard]] ProjectResult<void> apply(const ReparentObject& command) {
        const auto before = object(command.id);
        if (!before) return fail(invalid_id, "Object does not exist");
        if (!valid_optional_id(command.parent) || (command.parent && !object(command.parent))) {
            return fail(invalid_reference, "Parent does not exist");
        }
        for (auto ancestor = command.parent; ancestor; ancestor = object(ancestor)->parent) {
            if (ancestor == command.id) return fail(cycle, "Reparenting would create a cycle");
        }
        if (before->parent == command.parent) return {};
        if (std::holds_alternative<FfdVertexDefinition>(before->rig) ||
            std::holds_alternative<WarpPointDefinition>(before->rig) ||
            std::holds_alternative<StackStrengthDefinition>(before->rig))
            return fail(invalid_reference, "A stable deformation property cannot be reparented without migration");
        auto value = *before;
        if (command.mode == ReparentMode::preserve_world) {
            const auto read = [this](ObjectId id) { return object(id); };
            const auto world = world_for(command.id, read);
            if (!world) return std::unexpected(world.error());
            if (command.parent) {
                const auto parent_world = world_for(command.parent, read);
                if (!parent_world) return std::unexpected(parent_world.error());
                const auto inverted = effective_parent(*parent_world,*before).inverse();
                if (!inverted) return fail(singular_parent, "New parent world transform cannot be inverted");
                value.local = *inverted * *world;
            } else {
                value.local = *world;
            }
            if (!finite(value.local)) return fail(invalid_transform, "Reparented local transform is out of range");
        }
        rig_check|=before->rig.index()!=0 || (command.parent && object(command.parent)->rig.index()!=0);
        value.parent = command.parent;
        value.sibling_order.reset();
        put(command.id, std::move(value));
        return {};
    }

    [[nodiscard]] ProjectResult<void> apply(const OrderObjects& command) {
        if (!valid_optional_id(command.parent) || (command.parent && !object(command.parent)))
            return fail(invalid_reference, "Destination parent does not exist");
        if (command.ids.empty())
            return fail(invalid_id, "Expected at least one object to order");
        const std::set<ObjectId> moving(command.ids.begin(), command.ids.end());
        if (moving.size() != command.ids.size())
            return fail(duplicate, "Object occurs more than once in the order command");
        if (!valid_optional_id(command.before) ||
            (command.before && (!object(command.before) || object(command.before)->parent != command.parent ||
                                moving.contains(command.before))))
            return fail(invalid_reference, "Insertion anchor must be an unmoved destination sibling");
        for (const auto id : command.ids) {
            const auto* value = object(id);
            if (!value) return fail(invalid_id, "Object does not exist");
            for (auto ancestor = value->parent; ancestor; ancestor = object(ancestor)->parent)
                if (moving.contains(ancestor))
                    return fail(invalid_reference, "Order only the selected roots of a group");
            for (auto ancestor = command.parent; ancestor; ancestor = object(ancestor)->parent)
                if (ancestor == id) return fail(cycle, "Reparenting would create a cycle");
        }
        for (const auto id : command.ids) {
            if (auto moved = apply(ReparentObject{id, command.parent, command.mode}); !moved)
                return moved;
        }
        auto prior = children(command.parent);
        sort_sibling_order(prior, base.issued_scopes, [this](ObjectId id) { return object(id); });
        auto order = prior;
        std::erase_if(order, [&](ObjectId id) { return moving.contains(id); });
        const auto position = command.before ? std::ranges::find(order, command.before) : order.end();
        order.insert(position, command.ids.begin(), command.ids.end());
        if (prior == order) return {};
        for (std::size_t i = 0; i < order.size(); ++i) {
            const auto* existing = object(order[i]);
            if (existing->sibling_order == i) continue;
            auto value = *existing;
            value.sibling_order = i;
            put(value.id, std::move(value));
        }
        return {};
    }

    [[nodiscard]] ProjectResult<void> apply(const UpdateMetadata& command) {
        if (!valid_name_value(command.value.name) || !valid_properties(command.value.fields)) {
            return fail(invalid_name, "Invalid metadata");
        }
        journal.metadata = std::pair{base.metadata, command.value};
        if (base.metadata == command.value) journal.metadata.reset();
        return {};
    }

    [[nodiscard]] ProjectResult<void> apply(const UpdateSettings& command) {
        if (!valid_properties(command.value)) return fail(invalid_name, "Invalid project settings");
        journal.settings = std::pair{base.settings, command.value};
        if (base.settings == command.value) journal.settings.reset();
        return {};
    }

    [[nodiscard]] ProjectResult<void> apply(const RegisterAsset& command) {
        if (!valid_asset_path(command.path, command.linked)) return fail(invalid_path, "Expected a normalized project-relative path");
        if (!valid_properties(command.metadata)) return fail(invalid_name, "Invalid asset metadata");
        const auto path = lookup(paths, command.path);
        if ((path && *path) || (!path && base.asset_paths.contains(command.path))) {
            return fail(duplicate, "An asset already uses this path");
        }
        if (next == std::numeric_limits<std::uint64_t>::max()) return fail(exhausted, "Identity space exhausted");
        const AssetId id{base.identity_scope, next++};
        if (asset(id)) return fail(duplicate, "Asset identity collision");
        put(id, AssetRecord{id, command.path, command.metadata, command.linked});
        registered_assets.emplace(command_index, id);
        return {};
    }

    [[nodiscard]] ProjectResult<void> apply(const RelinkAsset& command) {
        auto record = asset(command.id);
        if (!record) return fail(invalid_id, "Asset does not exist");
        const auto is_rig_dependency = [&](const ObjectRecord* value) {
            const auto character = value ? std::get_if<CharacterDefinition>(&value->rig) : nullptr;
            return character && character->external && value->asset == command.id;
        };
        for (const auto& [id, value] : base.objects) {
            static_cast<void>(value);
            if (is_rig_dependency(object(id))) return fail(invalid_reference, "Refresh external rig references separately");
        }
        for (const auto& [id, change] : journal.objects) {
            static_cast<void>(id);
            if (change.after && is_rig_dependency(&*change.after))
                return fail(invalid_reference, "Refresh external rig references separately");
        }
        if (!valid_asset_path(command.path, false)) return fail(invalid_path, "Expected a normalized project-relative path");
        if (command.metadata && !valid_properties(*command.metadata)) return fail(invalid_name, "Invalid asset metadata");
        if (record->path == command.path && (!command.metadata || *command.metadata == record->metadata)) return {};
        const auto path = lookup(paths, command.path);
        if (record->path != command.path && ((path && *path) || (!path && base.asset_paths.contains(command.path))))
            return fail(duplicate, "An asset already uses this path");
        auto replacement = *record;
        replacement.path = command.path;
        replacement.linked = false;
        if (command.metadata) replacement.metadata = *command.metadata;
        put(command.id, std::move(replacement));
        return {};
    }

    [[nodiscard]] ProjectResult<void> apply(const RemoveAsset& command) {
        if (!asset(command.id)) return fail(invalid_id, "Asset does not exist");
        if (use_count(command.id) != 0) return fail(invalid_reference, "Asset still has object references");
        rig_check = true;
        put(command.id, std::nullopt);
        return {};
    }

    [[nodiscard]] ProjectResult<void> apply(UpdateRig command, bool mesh_topology_edit = false) {
        if (!resolve(command.id)||!resolve(command.definition)) return fail(invalid_reference,"Unknown transaction reference");
        const auto before=object(command.id);
        if (!before) return fail(invalid_id,"Rig node does not exist");
        if (!before->rig.index() || before->rig.index()!=command.definition.index())
            return fail(invalid_reference,"Rig node type is immutable");
        auto value=*before;
        if (auto clip = std::get_if<AnimationDefinition>(&command.definition))
            if (auto prepared = prepare_animation_identities(command.id,*clip,
                    std::get_if<AnimationDefinition>(&before->rig)); !prepared) return prepared;
        if (auto mesh = std::get_if<MeshDefinition>(&command.definition)) {
            const auto& previous = std::get<MeshDefinition>(before->rig);
            keep_inner_edges(*mesh);
            const bool topology_changed = mesh->triangles != previous.triangles || mesh->edges != previous.edges ||
                !std::ranges::equal(mesh->vertices, previous.vertices, {}, &MeshVertex::id, &MeshVertex::id);
            if (topology_changed && !mesh_topology_edit)
                return fail(invalid_reference, "Mesh topology changes require a typed mesh command");
            if (topology_changed && std::max(base.revision, previous.topology_revision) == std::numeric_limits<Revision>::max())
                return fail(exhausted, "Mesh topology revision space exhausted");
            mesh->topology_revision = topology_changed ? std::max(base.revision, previous.topology_revision) + 1
                                                       : previous.topology_revision;
        }
        if (const auto strength = std::get_if<StackStrengthDefinition>(&command.definition);
            strength && *strength != std::get<StackStrengthDefinition>(before->rig))
            return fail(invalid_reference, "A stack strength property cannot be retargeted without migration");
        if (const auto ffd = std::get_if<FfdVertexDefinition>(&command.definition);
            ffd && ffd->vertex != std::get<FfdVertexDefinition>(before->rig).vertex)
            return fail(invalid_reference, "An FFD property cannot be retargeted without migration");
        if (const auto point = std::get_if<WarpPointDefinition>(&command.definition)) {
            const auto& previous = std::get<WarpPointDefinition>(before->rig);
            if (point->column != previous.column || point->row != previous.row)
                return fail(invalid_reference, "A warp control identity cannot change cells without migration");
        }
        if (const auto warp = std::get_if<WarpDefinition>(&command.definition)) {
            const auto& previous = std::get<WarpDefinition>(before->rig);
            if ((warp->grid.rows != previous.grid.rows || warp->grid.columns != previous.grid.columns) &&
                !children(command.id).empty())
                return fail(invalid_reference, "Warp grid resolution change requires removing or remapping its controls");
        }
        value.rig=std::move(command.definition);
        rig_check=true;
        put(value.id,std::move(value));
        return {};
    }
    [[nodiscard]] ProjectResult<void> apply(const EditMeshVertices& command) {
        const auto record = object(command.mesh);
        const auto source = record ? std::get_if<MeshDefinition>(&record->rig) : nullptr;
        if (!source)
            return fail(invalid_reference, "Expected a mesh asset");
        if (source->topology_revision != command.topology_revision)
            return fail(stale_revision, "Mesh topology has changed");
        if (command.edits.empty())
            return fail(empty_transaction, "Mesh edit batch is empty");

        auto updated = *source;
        std::map<MeshVertexId, MeshVertex*> vertices;
        for (auto& vertex : updated.vertices)
            vertices.emplace(vertex.id, &vertex);
        std::set<MeshVertexId> edited;
        for (const auto& edit : command.edits) {
            const auto found = vertices.find(edit.vertex);
            if (found == vertices.end())
                return fail(invalid_reference, "Mesh vertex has been removed or does not exist");
            if (!edited.insert(edit.vertex).second)
                return fail(duplicate, "Mesh edit batch repeats a vertex");
            if (edit.position) found->second->position = *edit.position;
            if (edit.uv) found->second->uv = *edit.uv;
            if (edit.influences) found->second->influences = *edit.influences;
        }
        if (!command.refresh) return apply(UpdateRig{command.mesh, std::move(updated)});
        if (auto refreshed = refresh_faces(updated, *source); !refreshed) return refreshed;
        if (auto applied = apply(UpdateRig{command.mesh, std::move(updated)}, true); !applied) return applied;
        return follow_character_weights(command.mesh);
    }
    /// Fits the triangles to the vertices of a mesh that changed since `before`.
    [[nodiscard]] ProjectResult<void> refresh_faces(MeshDefinition& mesh, const MeshDefinition& before) {
        std::erase_if(mesh.edges, [&](const auto& edge) {
            return std::ranges::any_of(edge, [&](MeshVertexId id) {
                return std::ranges::find(mesh.vertices, id, &MeshVertex::id) == mesh.vertices.end();
            });
        });
        const auto rebuilt = refresh_mesh_triangles(before.vertices, before.triangles, mesh.vertices, mesh.edges);
        if (!rebuilt) return std::unexpected(rebuilt.error());
        return replace_faces(mesh, *rebuilt);
    }
    [[nodiscard]] static std::vector<std::array<MeshVertexId, 3>> corners_of(std::span<const MeshTriangle> faces) {
        std::vector<std::array<MeshVertexId, 3>> result;
        for (const auto& face : faces) result.push_back(face.vertices);
        return result;
    }
    /// Drops the own edges that no longer lie between two faces.
    static void keep_inner_edges(MeshDefinition& mesh) {
        if (!mesh.edges.empty()) mesh.edges = inner_mesh_edges(corners_of(mesh.triangles), mesh.edges);
    }
    /// Gives a mesh other faces. A face with the same corners as before keeps its identity and place.
    [[nodiscard]] ProjectResult<void> replace_faces(MeshDefinition& mesh, std::span<const std::array<MeshVertexId, 3>> faces) {
        const auto unordered = [](std::array<MeshVertexId, 3> corners) {
            std::ranges::sort(corners);
            return corners;
        };
        std::map<std::array<MeshVertexId, 3>, std::array<MeshVertexId, 3>> wanted;
        for (const auto& corners : faces) wanted.emplace(unordered(corners), corners);
        auto previous = std::exchange(mesh.triangles, {});
        for (auto& face : previous) {
            const auto found = wanted.find(unordered(face.vertices));
            if (found == wanted.end()) continue;
            // A point that moved across the opposite side leaves the same corners in the other direction.
            const auto [a, b, c] = found->second;
            if (face.vertices != std::array{b, c, a} && face.vertices != std::array{c, a, b}) face.vertices = found->second;
            wanted.erase(found);
            mesh.triangles.push_back(face);
        }
        for (const auto& corners : faces) {
            if (!wanted.contains(unordered(corners))) continue;
            const auto id = next_mesh_identity(mesh);
            if (!id) return fail(exhausted, "Mesh identity space exhausted");
            mesh.triangles.push_back({{base.identity_scope, *id}, corners});
        }
        return {};
    }
    /// Keeps the own weights of linked characters on a mesh whose topology changed. Weights of removed vertices go away.
    [[nodiscard]] ProjectResult<void> follow_character_weights(ObjectId mesh) {
        const auto record = object(mesh);
        const auto& definition = std::get<MeshDefinition>(record->rig);
        for (const auto id : children({})) {
            const auto* link = std::get_if<CharacterDefinition>(&object(id)->rig);
            if (!link || link->external || link->skeleton != record->parent || !link->mesh_weights.contains(mesh)) continue;
            auto character = *link;
            auto& weights = character.mesh_weights.at(mesh);
            weights.topology_revision = definition.topology_revision;
            std::erase_if(weights.vertices, [&](const auto& row) {
                return std::ranges::find(definition.vertices, row.first, &MeshVertex::id) == definition.vertices.end();
            });
            if (weights.vertices.empty()) character.mesh_weights.erase(mesh);
            if (auto updated = apply(UpdateRig{id, std::move(character)}); !updated) return updated;
        }
        return {};
    }
    /// Deletes the FFD bindings of removed vertices together with their keys.
    [[nodiscard]] ProjectResult<void> remove_ffd_bindings(ObjectId mesh, const std::set<MeshVertexId>& vertices) {
        std::set<ObjectId> bindings;
        for (const auto id : children(mesh)) {
            const auto* binding = std::get_if<FfdVertexDefinition>(&object(id)->rig);
            if (binding && vertices.contains(binding->vertex)) bindings.insert(id);
        }
        if (bindings.empty()) return {};
        std::set<ObjectId> clips;
        const auto collect = [&](ObjectId id) {
            const auto* record = object(id);
            const auto* clip = record ? std::get_if<AnimationDefinition>(&record->rig) : nullptr;
            if (clip && std::ranges::any_of(clip->tracks, [&](const auto& track) { return bindings.contains(track.target); }))
                clips.insert(id);
        };
        for (const auto& [id, value] : base.objects) collect(id);
        for (const auto& [id, change] : journal.objects) collect(id);
        for (const auto id : clips) {
            auto clip = std::get<AnimationDefinition>(object(id)->rig);
            std::erase_if(clip.tracks, [&](const auto& track) { return bindings.contains(track.target); });
            if (auto updated = apply(UpdateRig{id, std::move(clip)}); !updated) return updated;
        }
        for (const auto id : bindings)
            if (auto deleted = apply(DeleteObject{id}); !deleted) return deleted;
        return {};
    }
    std::optional<std::uint64_t> next_mesh_identity(const MeshDefinition& mesh) {
        while (next < std::numeric_limits<std::uint64_t>::max()) {
            const auto candidate = next++;
            const bool used_vertex = std::ranges::any_of(mesh.vertices, [&](const MeshVertex& vertex) {
                return vertex.id == MeshVertexId{base.identity_scope, candidate};
            });
            const bool used_face = std::ranges::any_of(mesh.triangles, [&](const MeshTriangle& face) {
                return face.id == MeshFaceId{base.identity_scope, candidate};
            });
            if (!used_vertex && !used_face)
                return candidate;
        }
        return {};
    }
    template <typename Command>
    [[nodiscard]] ProjectResult<MeshDefinition> editable_mesh(const Command& command) const {
        const auto record = object(command.mesh);
        const auto source = record ? std::get_if<MeshDefinition>(&record->rig) : nullptr;
        if (!source)
            return fail(invalid_reference, "Expected a mesh asset");
        if (source->topology_revision != command.topology_revision)
            return fail(stale_revision, "Mesh topology has changed");
        return *source;
    }
    [[nodiscard]] ProjectResult<void> apply(const AddMeshVertex& command) {
        auto mesh = editable_mesh(command);
        if (!mesh) return std::unexpected(mesh.error());
        const auto id = next_mesh_identity(*mesh);
        if (!id) return fail(exhausted, "Mesh identity space exhausted");
        mesh->vertices.push_back({{base.identity_scope, *id}, command.position, command.uv, {}});
        return apply(UpdateRig{command.mesh, std::move(*mesh)}, true);
    }
    [[nodiscard]] ProjectResult<void> apply(const AddMeshFace& command) {
        auto mesh = editable_mesh(command);
        if (!mesh) return std::unexpected(mesh.error());
        const auto id = next_mesh_identity(*mesh);
        if (!id) return fail(exhausted, "Mesh identity space exhausted");
        mesh->triangles.push_back({{base.identity_scope, *id}, command.vertices});
        return apply(UpdateRig{command.mesh, std::move(*mesh)}, true);
    }
    [[nodiscard]] ProjectResult<void> apply(const RemoveMeshElements& command) {
        auto mesh = editable_mesh(command);
        if (!mesh) return std::unexpected(mesh.error());
        const std::set<MeshVertexId> vertices(command.vertices.begin(), command.vertices.end());
        const std::set<MeshFaceId> faces(command.faces.begin(), command.faces.end());
        for (const auto id : vertices)
            if (std::ranges::find(mesh->vertices, id, &MeshVertex::id) == mesh->vertices.end())
                return fail(invalid_reference, "Mesh vertex to remove does not exist");
        for (const auto id : faces)
            if (std::ranges::find(mesh->triangles, id, &MeshTriangle::id) == mesh->triangles.end())
                return fail(invalid_reference, "Mesh face to remove does not exist");
        if (command.refresh) {
            if (vertices.empty() || !faces.empty()) return fail(malformed, "Closing the gap needs vertices and no faces");
            const auto before = *mesh;
            std::erase_if(mesh->vertices, [&](const auto& vertex) { return vertices.contains(vertex.id); });
            if (auto refreshed = refresh_faces(*mesh, before); !refreshed) return refreshed;
            if (auto cleared = remove_ffd_bindings(command.mesh, vertices); !cleared) return cleared;
            if (auto applied = apply(UpdateRig{command.mesh, std::move(*mesh)}, true); !applied) return applied;
            return follow_character_weights(command.mesh);
        }
        std::erase_if(mesh->vertices, [&](const auto& vertex) { return vertices.contains(vertex.id); });
        std::erase_if(mesh->triangles, [&](const auto& face) {
            return faces.contains(face.id) ||
                std::ranges::any_of(face.vertices, [&](const auto vertex) { return vertices.contains(vertex); });
        });
        return apply(UpdateRig{command.mesh, std::move(*mesh)}, true);
    }
    [[nodiscard]] ProjectResult<void> apply(const WeldMeshBoundary& command) {
        const auto record = object(command.mesh);
        const auto owner = object(command.owner);
        if (!record || record->parent != command.owner || !owner ||
            !std::holds_alternative<SkeletonDefinition>(owner->rig))
            return fail(invalid_reference, "Boundary welding requires a writable local master mesh");
        auto mesh = editable_mesh(command);
        if (!mesh) return std::unexpected(mesh.error());
        for (const auto id : children(command.mesh)) {
            const auto* binding = std::get_if<FfdVertexDefinition>(&object(id)->rig);
            if (binding && std::ranges::any_of(command.pairs, [&](const auto& pair) {
                    return binding->vertex == pair.survivor || binding->vertex == pair.retired;
                }))
                return fail(invalid_reference, "A weld endpoint has an FFD binding");
        }
        for (const auto id : children({})) {
            const auto* character = std::get_if<CharacterDefinition>(&object(id)->rig);
            if (character && !character->external && character->skeleton == command.owner &&
                character->mesh_weights.contains(command.mesh))
                return fail(invalid_reference, "A linked character has sparse weights on this mesh");
        }
        // The candidate preserves exact rest, UV and authored weights at each corner.
        // With no endpoint FFD or sparse overrides, validated warp and affine stages
        // sample identical inputs and parameters on both endpoints in every attachment.
        auto welded = weld_mesh_boundary(command.mesh, *mesh, command.pairs);
        if (!welded) return std::unexpected(welded.error());
        for (auto& edge : welded->edges)
            for (auto& end : edge)
                if (const auto pair = std::ranges::find(command.pairs, end, &MeshWeldPair::retired); pair != command.pairs.end())
                    end = pair->survivor;
        return apply(UpdateRig{command.mesh, std::move(*welded)}, true);
    }
    [[nodiscard]] ProjectResult<void> apply(const TriangulateMesh& command) {
        auto mesh = editable_mesh(command);
        if (!mesh) return std::unexpected(mesh.error());
        if (!command.boundary.empty() && (!command.contours.empty() || !command.constraints.empty()))
            return fail(malformed, "Choose an ordered boundary or constrained contours");
        auto result = command.contours.empty() && command.constraints.empty()
            ? triangulate_mesh_boundary(mesh->vertices, command.boundary)
            : triangulate_mesh_contours(mesh->vertices, command.contours, command.constraints);
        if (!result) return std::unexpected(result.error());
        *result = fit_mesh_edges(mesh->vertices, std::move(*result), command.constraints, mesh->edges);
        std::vector<MeshTriangle> refreshed;
        refreshed.reserve(result->size());
        const auto unordered = [](auto corners) {
            std::ranges::sort(corners);
            return corners;
        };
        for (const auto& corners : *result) {
            const auto match = std::ranges::find(mesh->triangles, unordered(corners),
                [&](const MeshTriangle& face) { return unordered(face.vertices); });
            if (match != mesh->triangles.end()) {
                refreshed.push_back({match->id, corners});
            } else {
                const auto id = next_mesh_identity(*mesh);
                if (!id) return fail(exhausted, "Mesh identity space exhausted");
                refreshed.push_back({{base.identity_scope, *id}, corners});
            }
        }
        mesh->triangles = std::move(refreshed);
        return apply(UpdateRig{command.mesh, std::move(*mesh)}, true);
    }
    /// Position, UV and normalized weights between the corners. The shares add up to one.
    [[nodiscard]] static ProjectResult<MeshVertex> blended_vertex(
        std::span<const std::pair<const MeshVertex*, double>> corners) {
        MeshVertex result;
        std::map<ObjectId, double> weights;
        for (const auto& [vertex, share] : corners) {
            if (vertex->influences.empty() != corners.front().first->influences.empty())
                return fail(invalid_reference, "Cannot preserve weights between rigid and weighted vertices");
            result.position = result.position + vertex->position * share;
            result.uv = result.uv + vertex->uv * share;
            double sum = 0;
            for (const auto& influence : vertex->influences)
                sum += influence.weight;
            if (!vertex->influences.empty() && (!std::isfinite(sum) || sum <= 0))
                return fail(malformed, "Cannot interpolate invalid corner weights");
            for (const auto& influence : vertex->influences)
                weights[influence.bone] += share * (influence.weight / sum);
        }
        for (const auto& [bone, weight] : weights)
            result.influences.push_back({bone, weight});
        return result;
    }
    /// Gives a new vertex its share of the FFD offsets of the corners, so the drawn shape stays in place.
    [[nodiscard]] ProjectResult<void> blend_ffd_offset(
        ObjectId mesh, MeshVertexId vertex, std::span<const std::pair<MeshVertexId, double>> corners) {
        Vector2 offset;
        for (const auto id : children(mesh)) {
            const auto record = object(id);
            const auto* binding = std::get_if<FfdVertexDefinition>(&record->rig);
            if (!binding) continue;
            for (const auto& [corner, share] : corners)
                if (binding->vertex == corner) offset = offset + binding->offset * share;
        }
        if (offset == Vector2{}) return {};
        return apply(CreateObject{"FFD Vertex", mesh, {}, {}, FfdVertexDefinition{vertex, offset}});
    }
    /// Moves the own weights of the linked characters to a mesh that got one new vertex. The new vertex takes its share of the
    /// weights that each character shows at the corners. Without own weights there, the character keeps following the mesh.
    using NewVertex = std::pair<MeshVertexId, std::vector<std::pair<MeshVertexId, double>>>;
    [[nodiscard]] ProjectResult<void> blend_character_weights(
        ObjectId mesh, MeshVertexId vertex, std::span<const std::pair<MeshVertexId, double>> corners) {
        const NewVertex point{vertex, {corners.begin(), corners.end()}};
        return blend_character_weights(mesh, std::span{&point, 1});
    }
    /// Gives new vertices their share of the own weights that linked characters have on the corners around them.
    [[nodiscard]] ProjectResult<void> blend_character_weights(ObjectId mesh, std::span<const NewVertex> points) {
        const auto record = object(mesh);
        const auto& definition = std::get<MeshDefinition>(record->rig);
        for (const auto id : children({})) {
            const auto owner = object(id);
            const auto* link = std::get_if<CharacterDefinition>(&owner->rig);
            if (!link || link->external || link->skeleton != record->parent || !link->mesh_weights.contains(mesh)) continue;
            auto character = *link;
            auto& weights = character.mesh_weights.at(mesh);
            weights.topology_revision = definition.topology_revision;
            for (const auto& [vertex, corners] : points) {
                if (std::ranges::none_of(corners, [&](const auto& corner) { return weights.vertices.contains(corner.first); }))
                    continue;
                std::vector<MeshVertex> shown;
                for (const auto& [corner, share] : corners) {
                    shown.push_back(*std::ranges::find(definition.vertices, corner, &MeshVertex::id));
                    if (const auto own = weights.vertices.find(corner); own != weights.vertices.end())
                        shown.back().influences = own->second;
                }
                std::vector<std::pair<const MeshVertex*, double>> blend;
                for (std::size_t i = 0; i < shown.size(); ++i) blend.emplace_back(&shown[i], corners[i].second);
                auto point = blended_vertex(blend);
                if (!point)
                    return fail(point.error().code, "The own weights of the linked character \"" + owner->name +
                                                        "\" do not allow a point here: " + point.error().detail);
                weights.vertices.insert_or_assign(vertex, std::move(point->influences));
            }
            if (auto updated = apply(UpdateRig{id, std::move(character)}); !updated) return updated;
        }
        return {};
    }
    [[nodiscard]] ProjectResult<void> apply(const SplitMeshFace& command) {
        auto mesh = editable_mesh(command);
        if (!mesh) return std::unexpected(mesh.error());
        const auto face = std::ranges::find(mesh->triangles, command.face, &MeshTriangle::id);
        if (face == mesh->triangles.end()) return fail(invalid_reference, "Mesh face to split does not exist");
        const auto ids = face->vertices;
        std::array<const MeshVertex*, 3> vertices{};
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const auto found = std::ranges::find(mesh->vertices, ids[i], &MeshVertex::id);
            if (found == mesh->vertices.end()) return fail(invalid_reference, "Mesh face has an unknown vertex");
            vertices[i] = &*found;
        }
        const auto area = [](Vector2 a, Vector2 b, Vector2 c) {
            const auto one = b - a, two = c - a;
            return one.x * two.y - one.y * two.x;
        };
        const auto a = vertices[0]->position, b = vertices[1]->position, c = vertices[2]->position;
        const auto whole = area(a, b, c);
        const std::array shares{area(command.position, b, c) / whole, area(a, command.position, c) / whole,
                                area(a, b, command.position) / whole};
        if (!std::ranges::all_of(shares, [](double share) { return std::isfinite(share) && share > 0; }))
            return fail(malformed, "The new point lies outside the mesh face");
        const std::array corners{std::pair{vertices[0], shares[0]}, std::pair{vertices[1], shares[1]},
                                 std::pair{vertices[2], shares[2]}};
        auto point = blended_vertex(corners);
        if (!point) return std::unexpected(point.error());
        const auto vertex = next_mesh_identity(*mesh), second = next_mesh_identity(*mesh), third = next_mesh_identity(*mesh);
        if (!vertex || !second || !third) return fail(exhausted, "Mesh identity space exhausted");
        point->id = {base.identity_scope, *vertex};
        point->position = command.position;
        face->vertices = {ids[0], ids[1], point->id};
        mesh->triangles.push_back({{base.identity_scope, *second}, {ids[1], ids[2], point->id}});
        mesh->triangles.push_back({{base.identity_scope, *third}, {ids[2], ids[0], point->id}});
        const auto new_vertex = point->id;
        mesh->vertices.push_back(std::move(*point));
        if (command.refresh)
            if (auto refreshed = refresh_faces(*mesh, MeshDefinition{*mesh}); !refreshed) return refreshed;
        if (auto updated = apply(UpdateRig{command.mesh, std::move(*mesh)}, true); !updated) return updated;
        const std::array offsets{std::pair{ids[0], shares[0]}, std::pair{ids[1], shares[1]}, std::pair{ids[2], shares[2]}};
        if (auto kept = blend_character_weights(command.mesh, new_vertex, offsets); !kept) return kept;
        return blend_ffd_offset(command.mesh, new_vertex, offsets);
    }
    [[nodiscard]] ProjectResult<void> apply(const ReshapeMesh& command) {
        auto mesh = editable_mesh(command);
        if (!mesh) return std::unexpected(mesh.error());
        const auto before = *mesh;
        std::set<MeshVertexId> kept;
        std::vector<MeshVertexId> ids;
        std::vector<NewVertex> fresh;
        for (const auto& point : command.points) {
            if (point.keep) {
                if (std::ranges::find(before.vertices, point.keep, &MeshVertex::id) == before.vertices.end())
                    return fail(invalid_reference, "Mesh vertex to keep does not exist");
                if (!kept.insert(point.keep).second) return fail(duplicate, "The mesh shape repeats a vertex");
                ids.push_back(point.keep);
                continue;
            }
            if (!std::isfinite(point.position.x) || !std::isfinite(point.position.y))
                return fail(malformed, "A point has no valid position");
            const auto map = mesh_uv_map(before.vertices, before.triangles, point.position);
            const auto shares = mesh_shares(before.vertices, before.triangles, point.position);
            if (!map || !shares) return fail(malformed, "The mesh has no faces to take the new points from");
            std::vector<std::pair<MeshVertexId, double>> corners;
            std::vector<std::pair<const MeshVertex*, double>> blend;
            for (const auto& [corner, share] : *shares) {
                if (share <= 0) continue;
                corners.emplace_back(corner, share);
                blend.emplace_back(&*std::ranges::find(before.vertices, corner, &MeshVertex::id), share);
            }
            auto vertex = blended_vertex(blend);
            if (!vertex) return std::unexpected(vertex.error());
            const auto id = next_mesh_identity(*mesh);
            if (!id) return fail(exhausted, "Mesh identity space exhausted");
            vertex->id = {base.identity_scope, *id};
            vertex->position = point.position;
            vertex->uv = map->local_to_world(point.position);
            ids.push_back(vertex->id);
            fresh.emplace_back(vertex->id, std::move(corners));
            mesh->vertices.push_back(std::move(*vertex));
        }
        std::vector<std::array<MeshVertexId, 3>> faces;
        for (const auto& triangle : command.triangles) {
            if (std::ranges::any_of(triangle, [&](std::size_t corner) { return corner >= ids.size(); }))
                return fail(invalid_reference, "A face of the mesh shape uses an unknown point");
            faces.push_back({ids[triangle[0]], ids[triangle[1]], ids[triangle[2]]});
        }
        if (faces.empty()) return fail(malformed, "A mesh shape needs a face");
        if (auto replaced = replace_faces(*mesh, faces); !replaced) return replaced;
        // New points on an own edge divide it.
        if (!mesh->edges.empty()) {
            const auto whole = inner_mesh_edges(faces, mesh->edges);
            std::erase_if(mesh->edges, [&](const auto& edge) { return std::ranges::contains(whole, edge); });
            mesh->edges = split_mesh_edges(mesh->vertices, mesh->edges);
            mesh->edges.insert(mesh->edges.end(), whole.begin(), whole.end());
        }
        // The former vertices stay until the new ones have taken their share of everything that depends on them.
        if (auto updated = apply(UpdateRig{command.mesh, std::move(*mesh)}, true); !updated) return updated;
        if (auto shared = blend_character_weights(command.mesh, fresh); !shared) return shared;
        for (const auto& [vertex, corners] : fresh) {
            if (auto shared = blend_ffd_offset(command.mesh, vertex, corners); !shared) return shared;
        }
        std::set<MeshVertexId> dropped;
        for (const auto& vertex : before.vertices)
            if (!kept.contains(vertex.id)) dropped.insert(vertex.id);
        if (!dropped.empty()) {
            if (auto cleared = remove_ffd_bindings(command.mesh, dropped); !cleared) return cleared;
            auto rest = std::get<MeshDefinition>(object(command.mesh)->rig);
            std::erase_if(rest.vertices, [&](const MeshVertex& vertex) { return dropped.contains(vertex.id); });
            if (auto updated = apply(UpdateRig{command.mesh, std::move(rest)}, true); !updated) return updated;
        }
        return follow_character_weights(command.mesh);
    }
    [[nodiscard]] ProjectResult<void> apply(const EditMeshEdges& command) {
        auto mesh = editable_mesh(command);
        if (!mesh) return std::unexpected(mesh.error());
        if (command.add.empty() && command.remove.empty()) return fail(empty_transaction, "Mesh edge edit is empty");
        const auto sorted = [](std::array<MeshVertexId, 2> edge) {
            std::ranges::sort(edge);
            return edge;
        };
        for (const auto& edge : command.remove)
            if (!std::erase(mesh->edges, sorted(edge))) return fail(invalid_reference, "Mesh edge to remove does not exist");
        for (const auto& edge : command.add) {
            for (const auto id : edge)
                if (std::ranges::find(mesh->vertices, id, &MeshVertex::id) == mesh->vertices.end())
                    return fail(invalid_reference, "Mesh edge endpoints are invalid");
            if (edge[0] == edge[1]) return fail(invalid_reference, "Mesh edge endpoints are invalid");
            if (std::ranges::contains(mesh->edges, sorted(edge))) return fail(duplicate, "This edge is already there");
            const auto sides = std::ranges::count_if(mesh->triangles, [&](const MeshTriangle& face) {
                return std::ranges::contains(face.vertices, edge[0]) && std::ranges::contains(face.vertices, edge[1]);
            });
            if (sides == 1) return fail(duplicate, "This edge is part of the outline");
            mesh->edges.push_back(sorted(edge));
        }
        if (auto refreshed = refresh_faces(*mesh, MeshDefinition{*mesh}); !refreshed) return refreshed;
        if (auto applied = apply(UpdateRig{command.mesh, std::move(*mesh)}, true); !applied) return applied;
        return follow_character_weights(command.mesh);
    }
    [[nodiscard]] ProjectResult<void> apply(const SplitMeshEdge& command) {
        const auto record = object(command.mesh);
        const auto source = record ? std::get_if<MeshDefinition>(&record->rig) : nullptr;
        if (!source)
            return fail(invalid_reference, "Expected a mesh asset");
        if (source->topology_revision != command.topology_revision)
            return fail(stale_revision, "Mesh topology has changed");
        const auto first = std::ranges::find(source->vertices, command.first, &MeshVertex::id);
        const auto second = std::ranges::find(source->vertices, command.second, &MeshVertex::id);
        if (first == source->vertices.end() || second == source->vertices.end() || first == second)
            return fail(invalid_reference, "Mesh edge endpoints are invalid");
        if (!std::isfinite(command.fraction) || command.fraction <= 0 || command.fraction >= 1)
            return fail(malformed, "A mesh edge is split between its endpoints");
        const std::array corners{std::pair{&*first, 1 - command.fraction}, std::pair{&*second, command.fraction}};
        auto point = blended_vertex(corners);
        if (!point) return std::unexpected(point.error());

        auto updated = *source;
        const auto vertex_sequence = next_mesh_identity(updated);
        if (!vertex_sequence)
            return fail(exhausted, "Mesh identity space exhausted");
        const MeshVertexId midpoint{base.identity_scope, *vertex_sequence};
        point->id = midpoint;
        updated.vertices.push_back(std::move(*point));

        std::vector<MeshTriangle> new_faces;
        for (auto& face : updated.triangles) {
            for (std::size_t i = 0; i < 3; ++i) {
                const auto a = face.vertices[i];
                const auto b = face.vertices[(i + 1) % 3];
                if (!((a == command.first && b == command.second) ||
                      (a == command.second && b == command.first)))
                    continue;
                if (new_faces.size() == 2)
                    return fail(malformed, "Cannot split a non-manifold edge");
                const auto face_sequence = next_mesh_identity(updated);
                if (!face_sequence)
                    return fail(exhausted, "Mesh identity space exhausted");
                const auto c = face.vertices[(i + 2) % 3];
                face.vertices = {a, midpoint, c};
                new_faces.push_back({{base.identity_scope, *face_sequence}, {midpoint, b, c}});
                break;
            }
        }
        if (new_faces.empty())
            return fail(invalid_reference, "No face contains the requested mesh edge");
        updated.triangles.insert(updated.triangles.end(), new_faces.begin(), new_faces.end());
        // Both halves of an own edge stay own edges.
        const auto own = std::ranges::find_if(updated.edges, [&](const auto& edge) {
            return edge == std::array{command.first, command.second} || edge == std::array{command.second, command.first};
        });
        if (own != updated.edges.end()) {
            *own = {command.first, midpoint};
            updated.edges.push_back({command.second, midpoint});
        }
        if (command.refresh)
            if (auto refreshed = refresh_faces(updated, MeshDefinition{updated}); !refreshed) return refreshed;
        if (auto applied = apply(UpdateRig{command.mesh, std::move(updated)}, true); !applied) return applied;
        const std::array offsets{std::pair{command.first, 1 - command.fraction}, std::pair{command.second, command.fraction}};
        if (auto kept = blend_character_weights(command.mesh, midpoint, offsets); !kept) return kept;
        return blend_ffd_offset(command.mesh, midpoint, offsets);
    }
    [[nodiscard]] ProjectResult<void> apply(const FlipMeshEdge& command) {
        const auto record = object(command.mesh);
        const auto source = record ? std::get_if<MeshDefinition>(&record->rig) : nullptr;
        if (!source)
            return fail(invalid_reference, "Expected a mesh asset");
        if (source->topology_revision != command.topology_revision)
            return fail(stale_revision, "Mesh topology has changed");
        if (!command.first || !command.second || command.first == command.second)
            return fail(invalid_reference, "Mesh edge endpoints are invalid");
        auto updated = *source;
        std::optional<std::pair<std::size_t, MeshVertexId>> forward, backward;
        for (std::size_t face = 0; face < updated.triangles.size(); ++face) {
            const auto& vertices = updated.triangles[face].vertices;
            for (std::size_t i = 0; i < vertices.size(); ++i) {
                const auto a = vertices[i];
                const auto b = vertices[(i + 1) % 3];
                const bool opposite = a == command.second && b == command.first;
                if (!opposite && !(a == command.first && b == command.second))
                    continue;
                auto& side = opposite ? backward : forward;
                if (side)
                    return fail(malformed, "Cannot flip an inconsistently wound or non-manifold edge");
                side = std::pair{face, vertices[(i + 2) % 3]};
            }
        }
        if (!forward || !backward)
            return fail(invalid_reference, "Edge flip requires two adjacent faces");
        const auto c = forward->second;
        const auto d = backward->second;
        for (const auto id : {command.first, command.second, c, d})
            if (std::ranges::find(updated.vertices, id, &MeshVertex::id) == updated.vertices.end())
                return fail(invalid_reference, "Adjacent faces reference an unknown vertex");
        const auto position = [&](MeshVertexId id) {
            return std::ranges::find(updated.vertices, id, &MeshVertex::id)->position;
        };
        const auto area = [&](MeshVertexId a, MeshVertexId b, MeshVertexId corner) {
            const auto one = position(b) - position(a);
            const auto two = position(corner) - position(a);
            return one.x * two.y - one.y * two.x;
        };
        const auto winding = area(command.first, command.second, c);
        const auto first_area = area(c, d, command.second);
        const auto second_area = area(d, c, command.first);
        const auto consistent = [&](double value) {
            return std::isfinite(value) && value != 0 && std::signbit(value) == std::signbit(winding);
        };
        if (c == d || !consistent(first_area) || !consistent(second_area))
            return fail(malformed, "Flipped edge would create a concave or invalid face");
        for (std::size_t face = 0; face < updated.triangles.size(); ++face) {
            if (face == forward->first || face == backward->first)
                continue;
            const auto& vertices = updated.triangles[face].vertices;
            if (std::ranges::find(vertices, c) != vertices.end() && std::ranges::find(vertices, d) != vertices.end())
                return fail(duplicate, "Flipped edge already belongs to another face");
        }
        updated.triangles[forward->first].vertices = {c, d, command.second};
        updated.triangles[backward->first].vertices = {d, c, command.first};
        // An own edge stays one in its new direction.
        const auto [low, high] = std::minmax(command.first, command.second);
        if (const auto own = std::ranges::find(updated.edges, std::array{low, high}); own != updated.edges.end()) *own = {c, d};
        return apply(UpdateRig{command.mesh, std::move(updated)}, true);
    }
    [[nodiscard]] ProjectResult<void> apply(const EditAnimationKeys& command) {
        const auto record = object(command.clip);
        const auto* source = record ? std::get_if<AnimationDefinition>(&record->rig) : nullptr;
        if (!source || command.edits.empty()) return fail(invalid_reference, "Expected a clip and key edits");
        auto clip = *source;
        for (const auto& edit : command.edits) {
            auto track = std::ranges::find_if(clip.tracks, [&](const AnimationTrack& entry) {
                return entry.target == edit.target && entry.channel == edit.channel;
            });
            if (track == clip.tracks.end()) {
                if (!edit.value) return fail(invalid_reference, "Animation track is missing");
                clip.tracks.push_back({edit.target, edit.channel, {}});
                track = std::prev(clip.tracks.end());
            }
            const auto key = std::ranges::find(track->keys, edit.id, &AnimationKey::id);
            if (edit.value) {
                if (edit.value->id != edit.id) return fail(invalid_id, "Animation key identity cannot change");
                if (key == track->keys.end()) track->keys.push_back(*edit.value);
                else *key = *edit.value;
            } else {
                if (key == track->keys.end()) return fail(invalid_reference, "Animation key is missing");
                track->keys.erase(key);
            }
        }
        for (auto& track : clip.tracks) std::ranges::sort(track.keys, {}, &AnimationKey::time);
        return apply(UpdateRig{command.clip, std::move(clip)});
    }

    [[nodiscard]] ProjectResult<void> apply(const DuplicateAnimation& command) {
        const auto source = object(command.clip);
        if (!source || !std::holds_alternative<AnimationDefinition>(source->rig))
            return fail(invalid_reference, "Expected an animation to duplicate");
        return apply(CreateObject{command.name, {}, {}, source->asset, source->rig});
    }
    [[nodiscard]] ProjectResult<void> apply(const DuplicateBone& command) {
        const auto record=object(command.id);
        if (!record || !std::holds_alternative<BoneDefinition>(record->rig))
            return fail(invalid_reference,"Expected a bone to duplicate");
        return apply(CreateObject{command.name,record->parent,record->local,record->asset,record->rig});
    }
    /// Gives copied bones, slots and constraints a name that no other object of the same kind has in the rig. Names of
    /// the first `keep` records stay as they are. The records still have the identities of their sources.
    void name_copies(std::vector<ObjectRecord>& records, std::size_t keep) const {
        const auto named = [](const ObjectRecord& record) {
            return std::holds_alternative<BoneDefinition>(record.rig) || std::holds_alternative<SlotDefinition>(record.rig) ||
                   std::holds_alternative<ConstraintDefinition>(record.rig);
        };
        std::set<ObjectId> rigs;
        for (const auto& record : records) {
            auto top = record.id;
            while (const auto parent = object(top)->parent) top = parent;
            rigs.insert(top);
        }
        std::set<std::pair<std::size_t, std::string>> used;
        std::vector<ObjectId> pending(rigs.begin(), rigs.end());
        while (!pending.empty()) {
            const auto id = pending.back();
            pending.pop_back();
            if (const auto record = object(id); named(*record)) used.emplace(record->rig.index(), record->name);
            const auto below = children(id);
            pending.insert(pending.end(), below.begin(), below.end());
        }
        for (std::size_t i = 0; i < records.size(); ++i) {
            auto& record = records[i];
            if (!named(record)) continue;
            const auto kind = record.rig.index();
            if (i < keep || used.emplace(kind, record.name).second) {
                used.emplace(kind, record.name);
                continue;
            }
            auto stem = record.name;
            const auto digits = stem.find_last_not_of("0123456789");
            if (digits != stem.npos && digits > 0 && digits + 1 < stem.size() && stem[digits] == ' ') stem.resize(digits);
            int number = 2;
            while (!used.emplace(kind, stem + ' ' + std::to_string(number)).second) ++number;
            record.name = stem + ' ' + std::to_string(number);
        }
    }

    [[nodiscard]] ProjectResult<ObjectId> duplicate_rig(
        ObjectId source, const std::string& name, const CharacterDefinition* character,
        const ExternalRigCopy* external = nullptr, const DuplicateHierarchy* hierarchy = nullptr,
        ObjectId* selected_skin = nullptr) {
        if (auto valid = validate_pending_rig(); !valid) return std::unexpected(valid.error());
        if (!valid_name_value(name)) return fail(invalid_name, "Invalid rig name");
        std::vector<ObjectRecord> records;
        if (hierarchy) {
            std::set<ObjectId> roots;
            for (const auto id : hierarchy->roots) {
                const auto record = object(id);
                if (!record || !roots.insert(id).second)
                    return fail(invalid_reference, "Expected distinct hierarchy roots");
                if (std::holds_alternative<FfdVertexDefinition>(record->rig) ||
                    std::holds_alternative<WarpPointDefinition>(record->rig) ||
                    std::holds_alternative<StackStrengthDefinition>(record->rig))
                    return fail(invalid_reference, "Duplicate the owning mesh or warp to copy these properties");
                records.push_back(*record);
            }
            for (const auto& record : records)
                for (auto parent = record.parent; parent; parent = object(parent)->parent)
                    if (roots.contains(parent))
                        return fail(invalid_reference, "Remove selected descendants from the copy roots");
            for (std::size_t i = 0; i < records.size(); ++i)
                for (const auto id : children(records[i].id))
                    records.push_back(*object(id));
        } else if (external) {
            records = external->records;
            if (records.empty() || records.front().id != source ||
                !std::holds_alternative<SkeletonDefinition>(records.front().rig))
                return fail(invalid_reference, "External rig snapshot does not match the character");
            if (records.front().parent ||
                std::ranges::any_of(std::span(records).subspan(1), [](const ObjectRecord& record) {
                    return !record.id || !record.parent || record.rig.index() < 2 ||
                           (record.rig.index() > 6 && !std::holds_alternative<MeshDefinition>(record.rig) &&
                            !std::holds_alternative<MeshAttachmentDefinition>(record.rig) &&
                            !std::holds_alternative<FfdVertexDefinition>(record.rig) &&
                            !std::holds_alternative<WarpDefinition>(record.rig) &&
                            !std::holds_alternative<WarpPointDefinition>(record.rig) &&
                            !std::holds_alternative<ControlDefinition>(record.rig) &&
                            !std::holds_alternative<DriveDefinition>(record.rig) &&
                            !std::holds_alternative<StackStrengthDefinition>(record.rig) &&
                            !std::holds_alternative<BoundingBoxAttachmentDefinition>(record.rig) &&
                            !std::holds_alternative<ClippingAttachmentDefinition>(record.rig) &&
                            !std::holds_alternative<PathAttachmentDefinition>(record.rig));
                }))
                return fail(invalid_reference, "Invalid external skeleton subtree");
            std::set<ObjectId> visited{source};
            for (const auto& record : std::span(records).subspan(1)) {
                if (!visited.contains(record.parent) || !visited.insert(record.id).second)
                    return fail(invalid_reference, "External records must form a parent-first skeleton subtree");
            }
            auto standalone = *character;
            standalone.external.reset();
            records.push_back({ObjectId{0, 1}, "Character", {}, {}, {}, std::move(standalone)});
            if (auto valid = validate_rig(records); !valid) return std::unexpected(valid.error());
            records.pop_back();
            const auto rebase_image = [&](AssetId& id) -> ProjectResult<void> {
                if (!id) return {};
                const auto image = lookup(external->images, id);
                if (!image || !valid_asset_path(image->path, image->linked) || !valid_properties(image->metadata))
                    return fail(invalid_path, "External rig image path is invalid");
                const auto staged_path = lookup(paths, image->path);
                auto used = staged_path ? staged_path->value_or(AssetId{}) : AssetId{};
                if (!staged_path)
                    if (const auto existing = lookup(base.asset_paths, image->path)) used = *existing;
                if (!used) {
                    if (next == std::numeric_limits<std::uint64_t>::max())
                        return fail(exhausted, "Identity space exhausted");
                    used = {base.identity_scope, next++};
                    if (asset(used)) return fail(duplicate, "Asset identity collision");
                    put(used, AssetRecord{used, image->path, image->metadata, image->linked});
                }
                id = used;
                return {};
            };
            for (auto& record : records) {
                if (auto result = rebase_image(record.asset); !result) return std::unexpected(result.error());
                const auto rebase_frames = [&](ImageSequence& settings) -> ProjectResult<void> {
                    for (auto& frame : settings.frames)
                        if (auto result = rebase_image(frame); !result) return result;
                    return {};
                };
                if (auto* region = std::get_if<RegionDefinition>(&record.rig)) {
                    if (auto result = rebase_frames(region->sequence); !result) return std::unexpected(result.error());
                } else if (auto* mesh = std::get_if<MeshAttachmentDefinition>(&record.rig)) {
                    if (auto result = rebase_frames(mesh->sequence); !result) return std::unexpected(result.error());
                }
            }
        } else {
            const auto root = object(source);
            if (!root || !std::holds_alternative<SkeletonDefinition>(root->rig))
                return fail(invalid_reference, "Expected a skeleton to duplicate");
            records.push_back(*root);
            for (std::size_t i = 0; i < records.size(); ++i)
                for (const auto id : children(records[i].id))
                    records.push_back(*object(id));
        }
        std::map<ObjectId, ObjectId> remap;
        for (const auto& record : records) {
            if (next == std::numeric_limits<std::uint64_t>::max())
                return fail(exhausted, "Identity space exhausted");
            if (!remap.emplace(record.id, ObjectId{base.identity_scope, next++}).second)
                return fail(duplicate, "Duplicate source object identity");
        }
        const auto mapped = [&](ObjectId id) {
            if (!id) return ObjectId{};
            if (hierarchy && !remap.contains(id)) return id;
            return remap.at(id);
        };
        const auto new_root = mapped(source);
        if (hierarchy) {
            for (auto& root : std::span(records).first(hierarchy->roots.size())) {
                root.name = hierarchy->name.value_or(root.name + " Copy");
                if (auto* skin = std::get_if<SkinDefinition>(&root.rig)) skin->fallback = false;
                if (auto* constraint = std::get_if<ConstraintDefinition>(&root.rig)) constraint->enabled = false;
            }
            name_copies(records, hierarchy->name ? hierarchy->roots.size() : 0);
        } else records.front().name = name;
        const bool preserve_selection = character && character->skin &&
            std::ranges::any_of(records, [](const auto& node) {
                const auto* skin = std::get_if<SkinDefinition>(&node.rig);
                return skin && (!skin->bones.empty() || !skin->constraints.empty());
            });
        if (selected_skin && preserve_selection) *selected_skin = mapped(character->skin);
        if (character && character->skin && !preserve_selection) {
            auto selected = std::ranges::find(records, character->skin, &ObjectRecord::id);
            auto& chosen = std::get<SkinDefinition>(selected->rig);
            for (const auto& record : records) {
                const auto fallback = std::get_if<SkinDefinition>(&record.rig);
                if (!fallback || !fallback->fallback || record.id == character->skin) continue;
                std::set<std::pair<ObjectId, std::string>> keys;
                for (const auto& entry : chosen.entries) keys.emplace(entry.slot, entry.key);
                for (const auto& entry : fallback->entries)
                    if (keys.emplace(entry.slot, entry.key).second) chosen.entries.push_back(entry);
                break;
            }
        }
        for (auto& record : records) {
            if (character) {
                if (const auto change = lookup(character->bones, record.id)) {
                    const auto setup = character_setup(record.local, *change);
                    if (!setup) return std::unexpected(setup.error());
                    record.local = *setup;
                    if (change->length) std::get<BoneDefinition>(record.rig).length = *change->length;
                }
            }
            if (character) {
                if (const auto change = lookup(character->regions, record.id)) {
                    if (change->image) {
                        record.asset = change->image;
                        if (auto* region = std::get_if<RegionDefinition>(&record.rig)) region->sequence = {};
                        if (auto* mesh = std::get_if<MeshAttachmentDefinition>(&record.rig)) mesh->sequence = {};
                    }
                    if (change->offset) record.local = record.local * *change->offset;
                    if (change->uv_transform) {
                        auto* attachment = std::get_if<MeshAttachmentDefinition>(&record.rig);
                        if (!attachment) return fail(invalid_reference, "UV adjustment requires a mesh attachment");
                        attachment->uv_transform = *change->uv_transform;
                    }
                    if (!finite(record.local)) return fail(invalid_transform, "Region offset exceeds finite range");
                }
            }
            if (auto skin = std::get_if<SkinDefinition>(&record.rig)) {
                if (character && character->skin && !preserve_selection) skin->fallback = record.id == character->skin;
                for (auto& bone : skin->bones) bone = mapped(bone);
                for (auto& constraint : skin->constraints) constraint = mapped(constraint);
                for (auto& entry : skin->entries) {
                    entry.slot = mapped(entry.slot);
                    entry.region = mapped(entry.region);
                }
            }
            if (auto c = std::get_if<ConstraintDefinition>(&record.rig)) {
                if (character) {
                    if (const auto change = lookup(character->constraints, record.id)) {
                        if (change->mix) c->mix = *change->mix;
                        if (change->bend) c->bend = *change->bend;
                    }
                }
                for (auto& bone : c->path_bones) bone = mapped(bone);
                c->bone = mapped(c->bone);
                c->child = mapped(c->child);
                c->target = mapped(c->target);
            }
            if (auto mesh = std::get_if<MeshDefinition>(&record.rig)) {
                if (character)
                    if (const auto weights = lookup(character->mesh_weights, record.id))
                        for (auto& vertex : mesh->vertices)
                            if (const auto influences = lookup(weights->vertices, vertex.id))
                                vertex.influences = *influences;
                for (auto& bone : mesh->bones)
                    bone.id = mapped(bone.id);
                for (auto& vertex : mesh->vertices)
                    for (auto& influence : vertex.influences)
                        influence.bone = mapped(influence.bone);
            }
            if (character)
                if (const auto change = lookup(character->controls, record.id))
                    std::get<ControlDefinition>(record.rig).value = *change;
            if (auto warp = std::get_if<WarpDefinition>(&record.rig))
                for (auto& mesh : warp->additional_meshes)
                    mesh = mapped(mesh);
            if (auto drive = std::get_if<DriveDefinition>(&record.rig)) {
                drive->source = mapped(drive->source);
                drive->target = mapped(drive->target);
            }
            if (auto path = std::get_if<PathAttachmentDefinition>(&record.rig))
                for (auto& knot : path->knots)
                    for (auto* point : {&knot.position, &knot.incoming, &knot.outgoing})
                        for (auto& influence : point->influences)
                            influence.bone = mapped(influence.bone);
            if (auto mask = std::get_if<ClippingAttachmentDefinition>(&record.rig))
                mask->end_slot = mapped(mask->end_slot);
            if (auto attachment = std::get_if<MeshAttachmentDefinition>(&record.rig)) {
                attachment->mesh = mapped(attachment->mesh);
                attachment->source_attachment = mapped(attachment->source_attachment);
            }
            if (auto* clip = std::get_if<AnimationDefinition>(&record.rig)) {
                clip->rig = mapped(clip->rig);
                for (auto& track : clip->tracks) track.target = mapped(track.target);
            }
            if (auto* link = std::get_if<CharacterDefinition>(&record.rig); link && !link->external) {
                link->skeleton = mapped(link->skeleton);
                link->skin = mapped(link->skin);
                const auto remap_overrides = [&](auto& overrides) {
                    std::remove_reference_t<decltype(overrides)> copied;
                    for (auto& [id, value] : overrides)
                        copied.emplace(mapped(id), std::move(value));
                    overrides = std::move(copied);
                };
                remap_overrides(link->bones);
                remap_overrides(link->regions);
                remap_overrides(link->constraints);
                remap_overrides(link->controls);
                remap_overrides(link->mesh_weights);
                for (auto& [mesh, weights] : link->mesh_weights) {
                    static_cast<void>(mesh);
                    for (auto& [vertex, influences] : weights.vertices) {
                        static_cast<void>(vertex);
                        for (auto& influence : influences) influence.bone = mapped(influence.bone);
                    }
                }
            }
            record.id = mapped(record.id);
            record.parent = mapped(record.parent);
            if (!valid_name_value(record.name) || !finite(record.local))
                return fail(malformed, "Invalid copied rig record");
            if (object(record.id)) return fail(duplicate, "Object identity collision");
            put(record.id, std::move(record));
        }
        // A copied slot finds its artwork through the skins of its rig, so skins outside the copy list the copies too.
        if (hierarchy) {
            std::set<ObjectId> rigs;
            for (const auto id : hierarchy->roots) {
                auto top = object(id);
                while (top && top->parent) top = object(top->parent);
                if (top && !remap.contains(top->id)) rigs.insert(top->id);
            }
            for (const auto rig : rigs)
                for (const auto id : children(rig)) {
                    const auto* record = object(id);
                    const auto* skin = record ? std::get_if<SkinDefinition>(&record->rig) : nullptr;
                    if (!skin) continue;
                    auto listed = *skin;
                    for (const auto& entry : skin->entries)
                        if (remap.contains(entry.slot) && remap.contains(entry.region))
                            listed.entries.push_back({mapped(entry.slot), entry.key, mapped(entry.region)});
                    for (const auto bone : skin->bones)
                        if (remap.contains(bone)) listed.bones.push_back(mapped(bone));
                    for (const auto constraint : skin->constraints)
                        if (remap.contains(constraint)) listed.constraints.push_back(mapped(constraint));
                    if (listed == *skin) continue;
                    auto changed = *record;
                    changed.rig = std::move(listed);
                    put(id, std::move(changed));
                }
        }
        rig_check = true;
        created.emplace(command_index, new_root);
        return new_root;
    }

    [[nodiscard]] ProjectResult<void> apply(const DuplicateRig& command) {
        const auto result = duplicate_rig(command.id, command.name, nullptr);
        if (!result) return std::unexpected(result.error());
        return {};
    }

    [[nodiscard]] ProjectResult<void> apply(const DuplicateHierarchy& command) {
        if (command.roots.empty() || (command.name && command.roots.size() != 1))
            return fail(invalid_reference, "Supply copy roots and an optional name for a single root");
        const auto result = duplicate_rig(command.roots.front(), command.name.value_or("Copy"),
                                          nullptr, nullptr, &command);
        if (!result) return std::unexpected(result.error());
        return {};
    }

    [[nodiscard]] ProjectResult<void> apply(const MakeUnique& command) {
        const auto record = object(command.character);
        const auto* linked = record ? std::get_if<CharacterDefinition>(&record->rig) : nullptr;
        if (!linked) return fail(invalid_reference, "Expected a linked character");
        if (bool(linked->external) != bool(command.external) ||
            (command.external && command.external->pin != *linked->external))
            return fail(invalid_reference, "Make Unique requires the current pinned rig snapshot");
        auto replacement = *record;
        ObjectId selected_skin;
        const auto result = duplicate_rig(linked->skeleton, command.name, linked,
                                          command.external ? &*command.external : nullptr, nullptr, &selected_skin);
        if (!result) return std::unexpected(result.error());
        replacement.asset = {};
        replacement.rig = CharacterDefinition{*result, selected_skin, {}};
        put(replacement.id, std::move(replacement));
        return {};
    }

    [[nodiscard]] ProjectResult<void> validate_pending_rig() const {
        if (!rig_check) return {};
        std::vector<ObjectRecord> view;
        view.reserve(base.objects.size()+journal.objects.size());
        for (const auto& [id, record]:base.objects) if (!journal.objects.contains(id)) view.push_back(record);
        for (const auto& [id, change]:journal.objects) {
            static_cast<void>(id);
            if (change.after) view.push_back(*change.after);
        }
        for (const auto& record : view) {
            if (const auto* sequence = image_sequence(record.rig))
                for (auto frame : sequence->frames)
                    if (!asset(frame)) return fail(invalid_reference, "Sequence frame asset does not exist");
            if (const auto link = std::get_if<CharacterDefinition>(&record.rig))
                for (const auto& [region, change] : link->regions) {
                    static_cast<void>(region);
                    if (!valid_optional_id(change.image) || (change.image && !asset(change.image)))
                        return fail(invalid_reference, "Character appearance references an unknown asset");
                }
        }
        return validate_rig(view);
    }

    [[nodiscard]] ProjectResult<void> apply(AssignAsset command) {
        if (command.asset_command) {
            const auto registered = registered_assets.find(*command.asset_command);
            if (command.asset || registered == registered_assets.end())
                return fail(invalid_reference, "Unknown asset transaction reference");
            command.asset = registered->second;
        }
        const auto before = object(command.id);
        if (!before) return fail(invalid_id, "Object does not exist");
        if (!valid_optional_id(command.asset) || (command.asset && !asset(command.asset))) {
            return fail(invalid_reference, "Asset does not exist");
        }
        auto value = *before;
        value.asset = command.asset;
        rig_check|=value.rig.index()!=0;
        put(command.id, std::move(value));
        return {};
    }
};

Project::State::State(HistoryLimits configured)
    : document{random_scope(), random_scope()}, identity_scope(random_scope()), limits(configured) {}

std::string_view error_name(ProjectErrorCode code) noexcept {
    switch (code) {
    case invalid_id: return "invalid_id";
    case invalid_name: return "invalid_name";
    case invalid_transform: return "invalid_transform";
    case invalid_reference: return "invalid_reference";
    case cycle: return "cycle";
    case singular_parent: return "singular_parent";
    case invalid_path: return "invalid_path";
    case duplicate: return "duplicate";
    case stale_revision: return "stale_revision";
    case wrong_document: return "wrong_document";
    case empty_transaction: return "empty_transaction";
    case no_history: return "no_history";
    case reentrant_edit: return "reentrant_edit";
    case exhausted: return "exhausted";
    case malformed: return "malformed";
    case unsupported_version: return "unsupported_version";
    case io: return "io";
    case read_only: return "read_only";
    }
    return "unknown";
}

ProjectResult<void> Project::State::check_context(EditContext context) const {
    if (notifying) return fail(reentrant_edit, "Cannot edit while delivering a change notification");
    if (read_only_reason) return fail(ProjectErrorCode::read_only, *read_only_reason);
    if (context.document && *context.document != document) return fail(wrong_document, "Document identity mismatch");
    if (context.revision && *context.revision != revision) return fail(stale_revision, "Expected revision is stale");
    if (revision == std::numeric_limits<Revision>::max()) return fail(exhausted, "Revision space exhausted");
    return {};
}

ProjectChange Project::State::publish(const Journal& journal, EditKind kind) {
    const bool reverse = kind == EditKind::undo;
    Draft patch(*this);
    ProjectChange event{document, revision, revision + 1, kind, {}, {}, bool(journal.metadata), bool(journal.settings)};
    event.objects.reserve(journal.objects.size());
    event.assets.reserve(journal.assets.size());
    std::map<ObjectId, ObjectRecord> replacements;
    std::map<ObjectId, std::uint64_t> new_animation_identities;
    std::map<AssetId, AssetRecord> asset_replacements;
    std::set<ObjectId> invalidated;
    std::vector<ObjectId> pending;

    for (const auto& [id, change] : journal.objects) {
        const auto& before = reverse ? change.after : change.before;
        const auto& after = reverse ? change.before : change.after;
        const bool hierarchy = !before || !after || before->parent != after->parent;
        event.objects.push_back({id, !before ? ChangeKind::created : !after ? ChangeKind::deleted : ChangeKind::modified,
                                 hierarchy || (before && after && before->sibling_order != after->sibling_order),
                                 before && after && only_sibling_order_changed(*before, *after)});
        patch.index_object(id, before ? &*before : nullptr, after ? &*after : nullptr);
        if (after) {
            replacements.emplace(id, *after);
            if (const auto clip = std::get_if<AnimationDefinition>(&after->rig)) {
                const auto issued = lookup(animation_identities, id);
                new_animation_identities.emplace(id, std::max(clip->last_identity, issued ? *issued : 0));
            }
        }
        if (!after || (before && (hierarchy || before->local != after->local || before->rig != after->rig))) pending.push_back(id);
    }
    std::map<ObjectId, Revision> rig_changes;
    std::map<ObjectId, ObjectId> old_owners, new_owners;
    const auto visit_rig = [&](const ObjectRecord& record, auto&& read, auto& owners) {
        if (!record.rig.index() || std::holds_alternative<CharacterDefinition>(record.rig) ||
            std::holds_alternative<AnimationDefinition>(record.rig)) return;
        std::vector<ObjectId> chain;
        const ObjectRecord* node = &record;
        ObjectId root;
        while (node) {
            if (const auto existing = lookup(owners, node->id)) {
                root = *existing;
                break;
            }
            if (std::holds_alternative<SkeletonDefinition>(node->rig)) {
                root = node->id;
                break;
            }
            chain.push_back(node->id);
            node = read(node->parent);
        }
        for (const auto id : chain) owners.emplace(id, root);
        if (root) rig_changes.insert_or_assign(root, event.revision);
    };
    for (const auto& [id, change] : journal.objects) {
        static_cast<void>(id);
        const auto old_parent = [&](ObjectId parent) { return lookup(objects, parent); };
        const auto new_parent = [&](ObjectId parent) {
            const auto found = journal.objects.find(parent);
            if (found == journal.objects.end()) return lookup(objects, parent);
            const auto& value = reverse ? found->second.before : found->second.after;
            return value ? &*value : static_cast<const ObjectRecord*>(nullptr);
        };
        const auto& before = reverse ? change.after : change.before;
        const auto& after = reverse ? change.before : change.after;
        if (before && after && only_sibling_order_changed(*before, *after)) continue;
        if (before) visit_rig(*before, old_parent, old_owners);
        if (after) visit_rig(*after, new_parent, new_owners);
    }
    event.changed_rigs.reserve(rig_changes.size());
    for (const auto& [id, stamp] : rig_changes) {
        static_cast<void>(stamp);
        event.changed_rigs.push_back(id);
    }
    // Remove all old paths first. A group can replace an asset with a new ID at the same path.
    for (const auto& entry : journal.assets) {
        const auto& change = entry.second;
        const auto& before = reverse ? change.after : change.before;
        if (before) patch.paths.insert_or_assign(before->path, std::nullopt);
    }
    for (const auto& [id, change] : journal.assets) {
        const auto& before = reverse ? change.after : change.before;
        const auto& after = reverse ? change.before : change.after;
        event.assets.push_back({id, !before ? ChangeKind::created : !after ? ChangeKind::deleted : ChangeKind::modified});
        if (after) {
            patch.paths.insert_or_assign(after->path, id);
            asset_replacements.emplace(id, *after);
        }
    }
    while (!pending.empty()) {
        const auto id = pending.back();
        pending.pop_back();
        if (!invalidated.insert(id).second) continue;
        const auto descendants = patch.children(id);
        pending.insert(pending.end(), descendants.begin(), descendants.end());
    }
    std::map<std::string, AssetId, std::less<>> path_replacements;
    for (const auto& [path, value] : patch.paths) {
        if (value) path_replacements.emplace(path, *value);
    }
    auto new_metadata = journal.metadata
        ? std::optional{reverse ? journal.metadata->first : journal.metadata->second} : std::nullopt;
    auto new_settings = journal.settings
        ? std::optional{reverse ? journal.settings->first : journal.settings->second} : std::nullopt;

    // All allocation and copying is complete. Transfer prepared nodes and publish the revision.
    for (const auto& [id, change] : journal.objects) {
        const auto& before = reverse ? change.after : change.before;
        const auto& after = reverse ? change.before : change.after;
        if (before && std::holds_alternative<CharacterDefinition>(before->rig)) --character_count;
        if (after && std::holds_alternative<CharacterDefinition>(after->rig)) ++character_count;
        if (before && std::holds_alternative<PathAttachmentDefinition>(before->rig)) --path_count;
        if (after && std::holds_alternative<PathAttachmentDefinition>(after->rig)) ++path_count;
        objects.erase(id);
    }
    objects.merge(replacements);
    for (const auto& [id, issued] : new_animation_identities) {
        static_cast<void>(issued);
        animation_identities.erase(id);
    }
    animation_identities.merge(new_animation_identities);
    for (const auto id : event.changed_rigs) {
        rig_revisions.erase(id);
        if (!objects.contains(id)) rig_changes.erase(id);
    }
    rig_revisions.merge(rig_changes);
    for (const auto& [id, change] : journal.assets) {
        static_cast<void>(change);
        assets.erase(id);
    }
    assets.merge(asset_replacements);
    for (const auto& [path, value] : patch.paths) {
        static_cast<void>(value);
        asset_paths.erase(path);
    }
    asset_paths.merge(path_replacements);
    for (auto it = patch.uses.begin(); it != patch.uses.end();) {
        auto value = patch.uses.extract(it++);
        asset_uses.erase(value.key());
        if (value.mapped() != 0) asset_uses.insert(std::move(value));
    }
    for (const auto& edge : patch.removed) edges.erase(edge);
    edges.merge(patch.added);
    for (const auto id : invalidated) world_cache.erase(id);
    if (new_metadata) std::swap(metadata, *new_metadata);
    if (new_settings) settings.swap(*new_settings);
    token = reverse ? journal.before_token : journal.after_token;
    revision = event.revision;
    return event;
}

void Project::State::notify(const ProjectChange& event) noexcept {
    notifying = true;
    for (const auto& weak : listeners) {
        if (const auto listener = weak.lock()) {
            try { (*listener)(event); } catch (...) { /* The commit is already complete. */ }
        }
    }
    notifying = false;
    std::erase_if(listeners, [](const auto& weak) { return weak.expired(); });
}

void Project::State::trim_history() noexcept {
    while (!undo_entries.empty() &&
           (undo_entries.size() > limits.entries || history_bytes > limits.estimated_bytes)) {
        history_bytes -= undo_entries.front().bytes;
        undo_entries.pop_front();
        ++trimmed_entries;
    }
}

ProjectResult<EditReceipt> Project::State::replay(EditKind kind, EditContext context) {
    if (const auto valid = check_context(context); !valid) return std::unexpected(valid.error());
    auto& source = kind == EditKind::undo ? undo_entries : redo_entries;
    auto& destination = kind == EditKind::undo ? redo_entries : undo_entries;
    if (source.empty()) return fail(no_history, "No entry is available");
    auto& journal = source.back();
    const bool reverse = kind == EditKind::undo;
    std::map<ObjectId, Delta<ObjectRecord>> whole;
    for (const auto& [id, clip] : journal.clips) {
        const auto& current = objects.at(id);
        auto other = clip.apply(current, reverse);
        whole.emplace(id, reverse ? Delta<ObjectRecord>{std::move(other), current}
                                  : Delta<ObjectRecord>{current, std::move(other)});
    }
    struct Restore {
        Journal& journal;
        ~Restore() { drop_whole_clips(journal); }
    } restore{journal};
    journal.objects.merge(whole);
    const auto event = publish(journal, kind);
    destination.splice(destination.end(), source, std::prev(source.end()));
    notify(event);
    return EditReceipt{event.revision, {}, {}};
}

RuntimeSnapshot::RuntimeSnapshot(Revision revision, std::vector<Node> nodes)
    : revision_(revision), nodes_(std::make_shared<const std::vector<Node>>(std::move(nodes))) {}

RuntimeSnapshot::Handle RuntimeSnapshot::handle(std::size_t index) const noexcept {
    return nodes_ && index < nodes_->size() ? Handle{nodes_, index} : Handle{};
}

std::optional<RuntimeSnapshot::Node> RuntimeSnapshot::resolve(const Handle& handle_value) const noexcept {
    const auto owner = handle_value.owner_.lock();
    if (!owner || owner != nodes_ || handle_value.index_ >= owner->size()) return std::nullopt;
    return (*owner)[handle_value.index_];
}

Project::Project(HistoryLimits limits) : state_(std::make_unique<State>(limits)) {}
Project::~Project() = default;
DocumentId Project::id() const noexcept { return state_->document; }
Revision Project::revision() const noexcept { return state_->revision; }
std::optional<Revision> Project::rig_revision(ObjectId skeleton) const {
    const auto record = lookup(state_->objects, skeleton);
    if (!record || !std::holds_alternative<SkeletonDefinition>(record->rig)) return std::nullopt;
    const auto stamp = lookup(state_->rig_revisions, skeleton);
    return stamp ? *stamp : state_->revision;
}
std::uint64_t Project::animation_key_watermark(ObjectId clip) const {
    const auto watermark = lookup(state_->animation_identities, clip);
    return watermark ? *watermark : 0;
}
std::vector<ObjectId> Project::rig_dependents(ObjectId skeleton) const {
    std::vector<ObjectId> result;
    for (const auto& [id, record] : state_->objects) {
        const auto link = std::get_if<CharacterDefinition>(&record.rig);
        if (link && !link->external && link->skeleton == skeleton) result.push_back(id);
    }
    return result;
}
bool Project::dirty() const noexcept {
    return state_->token != state_->saved_token || state_->issued_scopes.size() != state_->saved_scope_count;
}
ProjectMetadata Project::metadata() const { return state_->metadata; }
Properties Project::settings() const { return state_->settings; }

std::optional<ObjectRecord> Project::object(ObjectId id) const {
    const auto record = lookup(state_->objects, id);
    return record ? std::optional{*record} : std::nullopt;
}

ProjectStructureUsage Project::structure_usage() const noexcept {
    ProjectStructureUsage usage{state_->objects.size(), 0, 0, 0, 0, 0, state_->assets.size()};
    for (const auto& [id, record] : state_->objects) {
        static_cast<void>(id);
        usage.rigs += std::holds_alternative<SkeletonDefinition>(record.rig);
        usage.bones += std::holds_alternative<BoneDefinition>(record.rig);
        usage.meshes += std::holds_alternative<MeshDefinition>(record.rig);
        usage.regions += std::holds_alternative<RegionDefinition>(record.rig);
        usage.characters += std::holds_alternative<CharacterDefinition>(record.rig);
    }
    return usage;
}

std::vector<AssetId> Project::asset_ids() const {
    std::vector<AssetId> ids;
    ids.reserve(state_->assets.size());
    for (const auto& [id, asset] : state_->assets) {
        static_cast<void>(asset);
        ids.push_back(id);
    }
    return ids;
}

std::optional<AssetRecord> Project::asset(AssetId id) const {
    const auto record = lookup(state_->assets, id);
    return record ? std::optional{*record} : std::nullopt;
}

std::vector<ObjectId> Project::children(ObjectId parent) const {
    std::vector<ObjectId> result;
    each_child(state_->edges, parent, [&](auto edge) { result.push_back(edge.second); });
    return result;
}

std::vector<ObjectId> Project::ordered_children(ObjectId parent) const {
    auto result = children(parent);
    sort_sibling_order(result, state_->issued_scopes, [&](ObjectId id) { return lookup(state_->objects, id); });
    return result;
}

std::vector<ObjectId> Project::traversal() const {
    std::vector<ObjectId> result;
    std::vector<ObjectId> pending;
    result.reserve(state_->objects.size());
    auto append = [&](ObjectId parent) {
        const auto start = pending.size();
        each_child(state_->edges, parent, [&](auto edge) { pending.push_back(edge.second); });
        std::reverse(pending.begin() + static_cast<std::ptrdiff_t>(start), pending.end());
    };
    append({});
    while (!pending.empty()) {
        const auto id = pending.back();
        pending.pop_back();
        result.push_back(id);
        append(id);
    }
    return result;
}

ProjectResult<Transform2D> Project::world_transform(ObjectId id) const {
    return world_for(id, [&](ObjectId key) { return lookup(state_->objects, key); }, &state_->world_cache);
}

ProjectResult<RuntimeSnapshot> Project::runtime_snapshot() const {
    std::vector<RuntimeSnapshot::Node> nodes;
    nodes.reserve(state_->objects.size());
    for (const auto id : traversal()) {
        if (std::holds_alternative<ReferenceImageDefinition>(state_->objects.at(id).rig)) continue;
        const auto world = world_transform(id);
        if (!world) return std::unexpected(world.error());
        nodes.push_back({id, *world});
    }
    return RuntimeSnapshot{revision(), std::move(nodes)};
}

ProjectResult<void> Project::validate() const {
    if (!state_->document || !valid_name_value(state_->metadata.name) ||
        !valid_properties(state_->metadata.fields) || !valid_properties(state_->settings)) {
        return fail(malformed, "Invalid document identity, metadata or settings");
    }
    for (const auto& [id, record] : state_->objects) {
        if (!id || id != record.id || !state_->issued_scopes.contains(id.scope)) {
            return fail(invalid_id, "Invalid object ID or unrecorded allocation scope");
        }
        if (!valid_name_value(record.name)) return fail(invalid_name, "Invalid object name");
        if (!finite(record.local)) return fail(invalid_transform, "Local transform must be finite");
        if (!valid_optional_id(record.parent) || (record.parent && !state_->objects.contains(record.parent))) {
            return fail(invalid_reference, "Parent does not exist");
        }
        if (const auto* sequence = image_sequence(record.rig))
            for (auto frame : sequence->frames)
                if (!state_->assets.contains(frame)) return fail(invalid_reference, "Sequence frame asset does not exist");
        if (!valid_optional_id(record.asset) || (record.asset && !state_->assets.contains(record.asset))) {
            return fail(invalid_reference, "Asset does not exist");
        }
    }
    for (const auto& [id, record] : state_->objects) {
        static_cast<void>(id);
        if (const auto link = std::get_if<CharacterDefinition>(&record.rig))
            for (const auto& [region, change] : link->regions) {
                static_cast<void>(region);
                if (!valid_optional_id(change.image) || (change.image && !state_->assets.contains(change.image)))
                    return fail(invalid_reference, "Character appearance references an unknown asset");
            }
    }
    if (traversal().size() != state_->objects.size()) return fail(cycle, "Hierarchy contains a cycle");
    for (const auto& [id, record] : state_->assets) {
        if (!id || id != record.id || !state_->issued_scopes.contains(id.scope)) {
            return fail(invalid_id, "Invalid asset ID or unrecorded allocation scope");
        }
        if (!valid_asset_path(record.path, record.linked)) return fail(invalid_path, "Invalid asset path");
        if (!valid_properties(record.metadata)) return fail(invalid_name, "Invalid asset metadata");
    }
    if (std::ranges::any_of(state_->objects,[](const auto& pair){return pair.second.rig.index()!=0;})) {
        std::vector<ObjectRecord> records;
        records.reserve(state_->objects.size());
        for (const auto& pair:state_->objects) records.push_back(pair.second);
        return validate_rig(records);
    }
    return {};
}

ProjectResult<std::vector<AssetId>> Project::missing_assets(const std::filesystem::path& root) const {
    std::vector<AssetId> missing;
    for (const auto& [id, asset_value] : state_->assets) {
        const auto& path = asset_value.path;
        const std::u8string utf8(path.begin(), path.end());
        std::error_code error;
        if (!std::filesystem::is_regular_file(root / utf8, error)) {
            if (error && error != std::errc::no_such_file_or_directory && error != std::errc::not_a_directory) {
                return fail(io, "Could not inspect asset reference: " + path);
            }
            missing.push_back(id);
        }
    }
    return missing;
}

ProjectResult<void> Project::preview_mesh_weld(const WeldMeshBoundary& command, EditContext context) const {
    if (auto valid = state_->check_context(context); !valid) return valid;
    State::Draft draft(*state_);
    if (auto staged = draft.apply(command); !staged) return staged;
    return draft.validate_pending_rig();
}

ProjectResult<EditReceipt> Project::execute(const ProjectCommand& command, EditContext context) {
    return execute(std::span{&command, std::size_t{1}}, context);
}

ProjectResult<EditReceipt> Project::execute(std::span<const ProjectCommand> commands, EditContext context) {
    auto& state = *state_;
    if (const auto valid = state.check_context(context); !valid) return std::unexpected(valid.error());
    if (commands.empty()) return fail(empty_transaction, "A transaction needs at least one command");
    State::Draft draft(state);
    for (std::size_t index = 0; index < commands.size(); ++index) {
        draft.command_index=index;
        auto result = std::visit([&](const auto& command) { return draft.apply(command); }, commands[index]);
        if (!result) {
            result.error().command_index = index;
            return std::unexpected(std::move(result.error()));
        }
    }
    if (auto valid=draft.validate_pending_rig(); !valid) return std::unexpected(std::move(valid.error()));
    auto& journal = draft.journal;
    EditReceipt receipt{state.revision, {}, {}};
    if (journal.objects.empty() && journal.assets.empty() && !journal.settings && !journal.metadata) return receipt;
    for (const auto& [id, change] : journal.objects) if (!change.before) receipt.created_objects.push_back(id);
    for (const auto& [id, change] : journal.assets) if (!change.before) receipt.created_assets.push_back(id);
    journal.description = !context.description.empty() ? std::move(context.description) : step_name(commands, journal);
    journal.before_token = state.token;
    journal.after_token = state.revision + 1;
    for (const auto& [id, change] : journal.objects)
        if (change.before && change.after && std::holds_alternative<AnimationDefinition>(change.before->rig) &&
            std::holds_alternative<AnimationDefinition>(change.after->rig))
            journal.clips.try_emplace(id, *change.before, *change.after);
    std::list<Journal> prepared;
    prepared.push_back(std::move(journal));
    std::map<std::uint64_t, std::size_t> scopes;
    if (draft.next != state.next_id && !state.issued_scopes.contains(state.identity_scope)) {
        scopes.emplace(state.identity_scope, state.issued_scopes.size());
    }
    const auto event = state.publish(prepared.back(), EditKind::transaction);
    drop_whole_clips(prepared.back());
    prepared.back().bytes = journal_bytes(prepared.back());
    state.issued_scopes.merge(scopes);
    state.next_id = draft.next;
    for (const auto& entry : state.redo_entries) state.history_bytes -= entry.bytes;
    state.redo_entries.clear();
    state.history_bytes += prepared.back().bytes;
    state.undo_entries.splice(state.undo_entries.end(), prepared);
    state.trim_history();
    receipt.revision = event.revision;
    state.notify(event);
    return receipt;
}

ProjectResult<EditReceipt> Project::undo(EditContext context) { return state_->replay(EditKind::undo, context); }
ProjectResult<EditReceipt> Project::redo(EditContext context) { return state_->replay(EditKind::redo, context); }

std::string_view Project::undo_description() const noexcept {
    return state_->undo_entries.empty() ? std::string_view{} : state_->undo_entries.back().description;
}

std::string_view Project::redo_description() const noexcept {
    return state_->redo_entries.empty() ? std::string_view{} : state_->redo_entries.back().description;
}

void Project::make_read_only(std::string reason) { state_->read_only_reason = std::move(reason); }
bool Project::read_only() const noexcept { return state_->read_only_reason.has_value(); }

HistoryUsage Project::history_usage() const noexcept {
    return {state_->undo_entries.size(), state_->redo_entries.size(), state_->history_bytes,
            state_->trimmed_entries + state_->undo_entries.size()};
}

Project::Subscription Project::subscribe(Listener listener) {
    if (state_->notifying || !listener) return {};
    std::erase_if(state_->listeners, [](const auto& weak) { return weak.expired(); });
    auto strong = std::make_shared<const Listener>(std::move(listener));
    state_->listeners.push_back(strong);
    return strong;
}

std::string new_bone_name(const Project& project, ObjectId parent) {
    const auto is_bone = [](const std::optional<ObjectRecord>& record) {
        return record && std::holds_alternative<BoneDefinition>(record->rig);
    };
    const auto above = project.object(parent);
    auto rig = above;
    while (is_bone(rig)) rig = project.object(rig->parent);
    std::set<std::string> used;
    std::vector<ObjectId> pending;
    if (rig) pending = project.children(rig->id);
    while (!pending.empty()) {
        const auto record = project.object(pending.back());
        pending.pop_back();
        if (!is_bone(record)) continue;
        used.insert(record->name);
        const auto below = project.children(record->id);
        pending.insert(pending.end(), below.begin(), below.end());
    }
    if (used.empty()) return "Root";
    std::string base = "Bone";
    if (is_bone(above) && is_bone(project.object(above->parent))) {
        base = above->name;
        const auto digits = base.find_last_not_of("0123456789");
        if (digits != base.npos && digits + 1 < base.size() && digits > 0 && base[digits] == ' ') base.resize(digits);
    }
    if (!used.contains(base)) return base;
    int number = 2;
    while (used.contains(base + ' ' + std::to_string(number))) ++number;
    return base + ' ' + std::to_string(number);
}

} // namespace foundation
