#include <foundation/deformation.hpp>
#include <foundation/skeleton.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace foundation {
namespace {

std::unexpected<ProjectError> invalid(ProjectErrorCode code, const char* detail) {
    return std::unexpected(ProjectError{code, detail});
}

bool finite(Vector2 p) { return std::isfinite(p.x) && std::isfinite(p.y); }

struct Segment {
    ObjectId bone;
    Vector2 origin, direction;
    double length;

    [[nodiscard]] double distance(Vector2 point) const {
        const auto offset = point - origin;
        const auto square = length * length;
        const auto t = square > 0
            ? std::clamp((offset.x * direction.x + offset.y * direction.y) / square, 0.0, 1.0) : 0.0;
        const auto away = offset - direction * t;
        return std::hypot(away.x, away.y);
    }
};

/// The bones of the bind palette as lines in bind space.
ProjectResult<std::vector<Segment>> bind_segments(const MeshDefinition& geometry, const CompiledRig& rig) {
    std::vector<Segment> segments;
    for (const auto& bound : geometry.bones) {
        const auto bone = std::ranges::find(rig.bones(), bound.id, &CompiledRig::Bone::id);
        if (bone == rig.bones().end())
            return invalid(ProjectErrorCode::invalid_reference, "A bind bone is missing from the rig");
        const auto direction = bound.world.linear * Vector2{bone->definition.length, 0};
        const auto length = std::hypot(direction.x, direction.y);
        if (!finite(bound.world.translation) || !std::isfinite(length))
            return invalid(ProjectErrorCode::malformed, "A bind bone has no finite position");
        segments.push_back({bound.id, bound.world.translation, direction, length});
    }
    return segments;
}

} // namespace

ProjectResult<EditMeshVertices> plan_smooth_weights(ObjectId mesh, const MeshDefinition& geometry,
                                                    const CompiledRig& rig, Transform2D placement,
                                                    std::span<const MeshVertexId> selection, double blend,
                                                    std::span<const ObjectId> locked) {
    if (!mesh || !std::isfinite(blend) || blend < 0 || blend > 1)
        return invalid(ProjectErrorCode::malformed, "Invalid automatic weight options");
    const auto segments = bind_segments(geometry, rig);
    if (!segments) return std::unexpected(segments.error());
    const std::set<ObjectId> locks(locked.begin(), locked.end());
    if (std::ranges::all_of(*segments, [&](const auto& segment) { return locks.contains(segment.bone); }))
        return invalid(ProjectErrorCode::invalid_reference, "Automatic weights need an unlocked bind bone");
    double width = 0;
    for (const auto& segment : *segments) width += segment.length;
    width *= blend / static_cast<double>(segments->size());
    const auto to_bind = geometry.mesh_to_bind * placement;
    EditMeshVertices edit{mesh, geometry.topology_revision, {}};
    std::map<MeshVertexId, const MeshVertex*> vertices;
    for (const auto& vertex : geometry.vertices) vertices.emplace(vertex.id, &vertex);
    for (const auto id : std::set<MeshVertexId>(selection.begin(), selection.end())) {
        const auto vertex = vertices.find(id);
        if (!id || vertex == vertices.end())
            return invalid(ProjectErrorCode::invalid_reference, "Automatic weight vertex is missing");
        const auto& original = vertex->second->influences;
        const auto point = to_bind.local_to_world(vertex->second->position);
        if (!finite(point)) return invalid(ProjectErrorCode::malformed, "Automatic weights need finite vertices");
        double available = 1;
        for (const auto& influence : original)
            if (locks.contains(influence.bone)) available -= influence.weight;
        if (!std::isfinite(available) || available < 0)
            return invalid(ProjectErrorCode::malformed, "Locked influences exceed the full weight");
        double nearest = std::numeric_limits<double>::infinity();
        for (const auto& segment : *segments)
            if (!locks.contains(segment.bone)) nearest = std::min(nearest, segment.distance(point));
        // The share falls smoothly from the nearest bone to `width` beyond it, so a joint bends in a curve.
        std::map<ObjectId, double> shares;
        double total = 0;
        for (const auto& segment : *segments) {
            if (locks.contains(segment.bone)) continue;
            const auto beyond = segment.distance(point) - nearest;
            const auto t = width > 0 ? std::max(0.0, 1 - beyond / width) : beyond == 0 ? 1.0 : 0.0;
            const auto share = t * t * (3 - 2 * t);
            if (share <= 0) continue;
            shares.emplace(segment.bone, share);
            total += share;
        }
        std::vector<MeshInfluence> row;
        for (const auto& bone : geometry.bones) {
            if (locks.contains(bone.id)) {
                const auto kept = std::ranges::find(original, bone.id, &MeshInfluence::bone);
                if (kept != original.end()) row.push_back(*kept);
            } else if (const auto share = shares.find(bone.id); share != shares.end() && available > 0) {
                row.push_back({bone.id, share->second / total * available});
            }
        }
        const auto same = [&] {
            return row.size() == original.size() && std::ranges::all_of(row, [&](const auto& influence) {
                return std::ranges::find(original, influence) != original.end();
            });
        };
        if (!same()) edit.edits.push_back({id, {}, {}, std::move(row)});
    }
    return edit;
}

ProjectResult<MeshDefinition> bind_mesh_bones(const MeshDefinition& geometry,
                                              const std::shared_ptr<const CompiledRig>& definition,
                                              std::span<const ObjectId> bones) {
    if (!definition) return invalid(ProjectErrorCode::invalid_reference, "Binding needs a rig");
    const auto& rig = *definition;
    if (bones.empty()) return invalid(ProjectErrorCode::invalid_reference, "A mesh needs at least one bone");
    const RigPose pose(definition);
    const auto setup = [&](ObjectId id) -> std::optional<Transform2D> {
        const auto bone = std::ranges::find(rig.bones(), id, &CompiledRig::Bone::id);
        if (bone == rig.bones().end()) return std::nullopt;
        return pose.world()[static_cast<std::size_t>(bone - rig.bones().begin())];
    };
    // The setup pose can have moved since the mesh was bound. A bone that is bound already places the new ones.
    std::optional<Transform2D> moved;
    for (const bool kept : {true, false})
        for (const auto& bound : geometry.bones) {
            if (moved || std::ranges::contains(bones, bound.id) != kept) continue;
            const auto world = setup(bound.id);
            const auto inverse = world ? world->inverse() : std::nullopt;
            if (!inverse) continue;
            moved = *world == bound.world ? Transform2D{} : bound.world * *inverse;
        }
    auto result = geometry;
    result.bones.clear();
    for (const auto id : bones) {
        if (std::ranges::contains(result.bones, id, &MeshBindBone::id))
            return invalid(ProjectErrorCode::invalid_reference, "A bone can be bound only once");
        const auto bound = std::ranges::find(geometry.bones, id, &MeshBindBone::id);
        if (bound != geometry.bones.end()) {
            result.bones.push_back(*bound);
            continue;
        }
        const auto world = setup(id);
        if (!world) return invalid(ProjectErrorCode::invalid_reference, "The bone belongs to another rig");
        const auto bind = moved && *moved != Transform2D{} ? *moved * *world : *world;
        if (!bind.inverse()) return invalid(ProjectErrorCode::malformed, "A flattened bone cannot carry a mesh");
        result.bones.push_back({id, bind});
    }
    const auto keeps = [&](ObjectId id) { return std::ranges::contains(result.bones, id, &MeshBindBone::id); };
    std::vector<MeshVertexId> bare;
    for (auto& vertex : result.vertices) {
        if (vertex.influences.empty() ||
            std::ranges::all_of(vertex.influences, [&](const auto& influence) { return keeps(influence.bone); })) continue;
        std::erase_if(vertex.influences, [&](const auto& influence) { return !keeps(influence.bone); });
        double total = 0;
        for (const auto& influence : vertex.influences) total += influence.weight;
        if (total > 0)
            for (auto& influence : vertex.influences) influence.weight /= total;
        else bare.push_back(vertex.id);
    }
    if (bare.empty()) return result;
    // These points lost every bone. They follow the nearest one that is left.
    for (auto& vertex : result.vertices)
        if (std::ranges::contains(bare, vertex.id)) vertex.influences.clear();
    const auto rows = plan_smooth_weights({1, 1}, result, rig, {}, bare, 0);
    if (!rows) return std::unexpected(rows.error());
    for (const auto& row : rows->edits)
        std::ranges::find(result.vertices, row.vertex, &MeshVertex::id)->influences = *row.influences;
    return result;
}

} // namespace foundation
