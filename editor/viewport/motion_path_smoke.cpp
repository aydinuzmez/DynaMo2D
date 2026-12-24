#include "viewport_scene.hpp"

#include <QDebug>

namespace foundation {
namespace {

struct Fixture {
    std::unique_ptr<Project> project = std::make_unique<Project>();
    std::uint64_t key = 0;

    ObjectId add(std::string name, ObjectId parent, RigDefinition rig, Transform2D local = {}) {
        const auto receipt = project->execute(CreateObject{std::move(name), parent, local, {}, std::move(rig)});
        return receipt ? receipt->created_objects.front() : ObjectId{};
    }
    /// Swings between two values, with a key every half second.
    AnimationTrack swing(ObjectId target, AnimationChannel channel, double size, AnimationTick duration) {
        AnimationTrack track{target, channel, {}};
        for (AnimationTick time = 0; time <= duration; time += 24000)
            track.keys.push_back({++key, time, time / 24000 % 2 ? size : -size});
        return track;
    }
};

bool same_place(Vector2 a, Vector2 b) { return std::hypot(a.x - b.x, a.y - b.y) < 1e-6; }

/// The tip of the shown bone lies on its path at every frame, and a ghost lies on the path at its own time.
bool follows(ViewportScene& scene, const std::shared_ptr<const CompiledAnimation>& clip, ObjectId bone, const char* name) {
    scene.animate_clip(clip, 0);
    const auto path = scene.motion_path(bone);
    const auto frames = clip->clip().duration * clip->clip().frames_per_second / animation_ticks_per_second;
    bool good = path.bone == bone && path.points.size() == static_cast<std::size_t>(frames) + 1, moves = false, ghosts = false;
    for (const auto& point : path.points) {
        scene.animate_clip(clip, point.time);
        const auto shown = std::ranges::find(scene.bones, bone, &ViewportScene::BoneOverlay::id);
        good = good && shown != scene.bones.end() && same_place(shown->tip, point.position);
        moves = moves || !same_place(point.position, path.points.front().position);
        for (const auto& ghost : scene.ghosts) {
            ghosts = true;
            // The fixtures hold one or two bones, and one of the ghosts of a time is that of this bone.
            good = good && std::ranges::any_of(scene.ghosts, [&](const auto& other) {
                return other.time == ghost.time && same_place(other.tip, path.at(other.time));
            });
        }
    }
    if (!good || !moves || !ghosts) qWarning() << "Motion path failed for" << name << good << moves << ghosts;
    return good && moves && ghosts;
}

bool physics() {
    Fixture f;
    constexpr AnimationTick duration = 10 * animation_ticks_per_second;
    const auto rig = f.add("Rig", {}, SkeletonDefinition{});
    const auto arm = f.add("Arm", rig, BoneDefinition{100});
    const auto tail = f.add("Tail", arm, BoneDefinition{40}, {{}, {100, 0}});
    ConstraintDefinition sway;
    sway.kind = ConstraintKind::physics;
    sway.bone = tail;
    f.add("Sway", rig, sway);
    const auto id = f.add("Clip", {}, AnimationDefinition{rig, duration, 30, {},
        {f.swing(arm, AnimationChannel::rotation, 0.8, duration)}, {}, 1000});
    const auto clip = compile_animation(*f.project, id);
    if (!clip) return false;
    ViewportScene scene(std::move(f.project), {});
    scene.prepare();
    scene.ghosting(true);
    return follows(scene, *clip, arm, "a keyed bone beside physics") && follows(scene, *clip, tail, "a bone with physics") &&
        scene.motion_path(arm).keys.size() == 21;
}

bool variants() {
    Fixture f;
    constexpr AnimationTick duration = animation_ticks_per_second;
    const auto rig = f.add("Rig", {}, SkeletonDefinition{});
    const auto arm = f.add("Arm", rig, BoneDefinition{100});
    const auto target = f.add("Target", rig, BoneDefinition{}, {{}, {0, 100}});
    ConstraintDefinition aim;
    aim.bone = arm;
    aim.target = target;
    const auto constraint = f.add("Aim", rig, aim);
    const auto skin = f.add("Aiming", rig, SkinDefinition{false, {}, {}, {constraint}});
    const auto lean = f.add("Lean", rig, ControlDefinition{});
    f.add("Drive", rig, DriveDefinition{lean, arm, AnimationChannel::rotation, {{0, 0}, {1, 1}}});
    const auto id = f.add("Clip", {}, AnimationDefinition{rig, duration, 30, {},
        {f.swing(arm, AnimationChannel::rotation, 0.4, duration),
         f.swing(target, AnimationChannel::translation_x, 80, duration)}, {}, 1000});
    CharacterDefinition plain;
    plain.skeleton = rig;
    auto leaning = plain, aiming = plain;
    leaning.controls = {{lean, 1.0}};
    aiming.skin = skin;
    const std::array characters{f.add("Plain", {}, plain), f.add("Leaning", {}, leaning), f.add("Skinned", {}, aiming)};
    const auto clip = compile_animation(*f.project, id);
    if (!clip || std::ranges::contains(characters, ObjectId{})) return false;
    ViewportScene scene(std::move(f.project), {});
    scene.prepare();
    scene.ghosting(true);
    if (!follows(scene, *clip, arm, "the rig")) return false;
    const auto before = scene.motion_path(arm).points;
    scene.skin(skin, rig);
    if (!follows(scene, *clip, arm, "another shown skin") || scene.motion_path(arm).points == before) return false;
    std::vector<std::vector<ViewportScene::MotionPath::Point>> paths;
    for (const auto character : characters) {
        scene.preview_character(character);
        scene.prepare();
        if (!follows(scene, *clip, arm, "a linked character")) return false;
        paths.push_back(scene.motion_path(arm).points);
    }
    // The three characters share one rig and still move in their own ways.
    if (paths[0] == paths[1] || paths[0] == paths[2] || paths[1] == paths[2]) {
        qWarning() << "Motion path mixes up characters";
        return false;
    }
    return true;
}

bool limb_keys() {
    Fixture f;
    constexpr AnimationTick duration = animation_ticks_per_second;
    const auto rig = f.add("Rig", {}, SkeletonDefinition{});
    const auto upper = f.add("Upper", rig, BoneDefinition{100});
    const auto lower = f.add("Lower", upper, BoneDefinition{100}, {{}, {100, 0}});
    const auto hand = f.add("Hand", lower, BoneDefinition{20}, {{}, {100, 0}});
    const auto target = f.add("Target", rig, BoneDefinition{}, {{}, {120, 40}});
    ConstraintDefinition ik;
    ik.kind = ConstraintKind::two_bone;
    ik.bone = upper;
    ik.child = lower;
    ik.target = target;
    const auto limb = f.add("Limb", rig, ik);
    const auto id = f.add("Clip", {}, AnimationDefinition{rig, duration, 30, {},
        {f.swing(target, AnimationChannel::translation_x, 40, duration)}, {}, 1000});
    const auto clip = compile_animation(*f.project, id);
    if (!clip) return false;
    ViewportScene scene(std::move(f.project), {});
    scene.prepare();
    scene.animate_clip(*clip, 0);
    const std::vector<AnimationTick> expected{0, 24000, 48000};
    for (const auto part : {limb, lower, hand, upper, target})
        if (scene.motion_path(part).keys != expected) {
            qWarning() << "Motion path misses the keys of the limb";
            return false;
        }
    return scene.motion_path(limb).bone == lower;
}

} // namespace

int run_motion_path_smoke() {
    if (!physics() || !variants() || !limb_keys()) return 1;
    qInfo("Motion paths and ghosts follow physics, skins, linked characters and IK limbs");
    return 0;
}

} // namespace foundation
