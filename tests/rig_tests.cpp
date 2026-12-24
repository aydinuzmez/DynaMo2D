#include "foundation/skeleton.hpp"
#include "foundation/animation.hpp"
#include <gtest/gtest.h>
#include <algorithm>
#include <random>
#include <numbers>

namespace foundation {
namespace {
ObjectId add(Project& p, std::string name, ObjectId parent, RigDefinition definition,
             Transform2D transform = {}, AssetId asset = {}) {
    return p.execute(CreateObject{std::move(name), parent, transform, asset, std::move(definition)})
        .value()
        .created_objects.front();
}
void near(Vector2 actual, Vector2 expected, double tolerance = 1e-8) {
    EXPECT_NEAR(actual.x, expected.x, tolerance);
    EXPECT_NEAR(actual.y, expected.y, tolerance);
}
TEST(KeepChildren, HoldsChildBonesAndImagesForEveryInheritance) {
    const auto close = [](Transform2D a, Transform2D b) {
        for (const auto point : {Vector2{0, 0}, Vector2{10, 0}, Vector2{0, 10}}) {
            const auto p = a.local_to_world(point), q = b.local_to_world(point);
            EXPECT_NEAR(p.x, q.x, 1e-9);
            EXPECT_NEAR(p.y, q.y, 1e-9);
        }
    };
    for (const auto inheritance : {Inheritance::full, Inheritance::translation_only, Inheritance::no_rotation_or_reflection,
                                   Inheritance::no_scale, Inheritance::no_scale_or_reflection}) {
        Project project;
        BoneDefinition inherited;
        inherited.inheritance = inheritance;
        const auto art = project.execute(RegisterAsset{"image.png", {}}).value().created_assets.front();
        const auto made = project.execute(std::vector<ProjectCommand>{
            CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Bone", rig_transaction_ref(0), Transform2D::from_components({4, 3}, 0.2, {1, 1}), {}, BoneDefinition{}},
            CreateObject{"Child", rig_transaction_ref(1), Transform2D::from_components({30, 5}, 0.4, {1, 2}), {}, inherited},
            CreateObject{"Grandchild", rig_transaction_ref(2), {{}, {12, 0}}, {}, BoneDefinition{}},
            CreateObject{"Slot", rig_transaction_ref(1), {}, {}, SlotDefinition{}},
            CreateObject{"Image", rig_transaction_ref(4), {{}, {7, -2}}, art, RegionDefinition{}}});
        ASSERT_TRUE(made) << made.error().detail;
        const auto& ids = made->created_objects;
        std::map<ObjectId, Transform2D> before;
        for (const auto id : {ids[2], ids[3], ids[5]}) before.emplace(id, project.world_transform(id).value());
        const std::array edits{UpdateTransform{ids[1], Transform2D::from_components({-20, 9}, 1.1, {1.5, 0.75})}};
        const auto kept = keep_children_in_place(project, edits);
        ASSERT_TRUE(kept) << kept.error().detail;
        ASSERT_EQ(kept->size(), 2U);
        std::vector<ProjectCommand> commands{edits.front()};
        for (const auto& child : *kept) commands.emplace_back(child);
        ASSERT_TRUE(project.execute(commands));
        for (const auto& [id, world] : before) close(project.world_transform(id).value(), world);
        ASSERT_TRUE(project.undo());
        // A child that is edited in the same step keeps its own value, and an edit of another type holds nothing.
        const std::array both{edits.front(), UpdateTransform{ids[2], Transform2D{}}};
        EXPECT_EQ(keep_children_in_place(project, both)->size(), 2U);
        EXPECT_TRUE(keep_children_in_place(project, std::array{UpdateTransform{ids[5], Transform2D{}}})->empty());
        // A constraint can hold the edited bone. Its posed frame does not change, so its children need no change.
        const auto still = project.world_transform(ids[1]).value();
        EXPECT_TRUE(keep_children_in_place(project, edits, {{ids[1], {still, still}}})->empty());
        if (inheritance == Inheritance::full) {
            const std::array flat{UpdateTransform{ids[1], Transform2D::from_components({}, 0, {0, 1})}};
            ASSERT_FALSE(keep_children_in_place(project, flat));
            EXPECT_EQ(keep_children_in_place(project, flat).error().code, ProjectErrorCode::singular_parent);
        }
    }
}

TEST(Rig, SampleTimesEqualsSingleSamples) {
    Project project;
    const auto rig = add(project, "Rig", {}, SkeletonDefinition{});
    const auto arm = add(project, "Arm", rig, BoneDefinition{100});
    const auto tail = add(project, "Tail", arm, BoneDefinition{40});
    ConstraintDefinition settings;
    settings.kind = ConstraintKind::physics;
    settings.bone = tail;
    settings.physics_force = {300, -200};
    const auto physics = add(project, "Physics", rig, settings);
    // The resets lie on and between the fixed steps of 800 ticks.
    const auto clip = add(project, "Clip", {}, AnimationDefinition{rig, 48000, 24, {},
        {{arm, AnimationChannel::rotation, {{1, 0, 0.}, {2, 20000, 2.}, {3, 48000, -1.}}},
         {physics, AnimationChannel::physics_reset,
          {{4, 0, 1., Interpolation::stepped}, {5, 8000, 1., Interpolation::stepped}, {6, 21300, 1., Interpolation::stepped}}}}});
    for (const bool enabled : {true, false}) {
        settings.enabled = enabled;
        ASSERT_TRUE(project.execute(UpdateRig{physics, settings}));
        const auto compiled = compile_rig(project, rig);
        const auto animation = compile_animation(project, clip);
        ASSERT_TRUE(compiled);
        ASSERT_TRUE(animation);
        RigPose replayed(*compiled), single(*compiled);
        AnimationMixer mixer, reference;
        const std::vector<AnimationTick> times{0, 0, 1, 799, 800, 2000, 2000, 7999, 8000, 8001, 21299, 21300, 21301, 30000, 48000, 50000};
        std::size_t visited = 0;
        const auto result = mixer.sample_times(replayed, **animation, times, [&](std::size_t i) {
            EXPECT_EQ(i, visited++);
            const AnimationLayer layer{animation->get(), times[i]};
            ASSERT_TRUE(reference.sample(single, std::span{&layer, 1}));
            for (std::size_t bone = 0; bone < 2; ++bone) {
                EXPECT_EQ(replayed.world()[bone].translation, single.world()[bone].translation) << times[i];
                EXPECT_EQ(replayed.world()[bone].local_to_world({40, 0}), single.world()[bone].local_to_world({40, 0})) << times[i];
            }
        });
        EXPECT_TRUE(result);
        EXPECT_EQ(visited, times.size());
        const std::array<AnimationTick, 2> backward{800, 0};
        EXPECT_FALSE(mixer.sample_times(replayed, **animation, backward, [](std::size_t) {}));
    }
    // Physics replays at most ten minutes. The times before the limit are still visited.
    settings.enabled = true;
    ASSERT_TRUE(project.execute(UpdateRig{physics, settings}));
    const auto lengthy = add(project, "Long", {}, AnimationDefinition{rig, 700 * 48000, 24});
    const auto compiled = compile_rig(project, rig);
    const auto animation = compile_animation(project, lengthy);
    ASSERT_TRUE(compiled);
    ASSERT_TRUE(animation);
    RigPose pose(*compiled);
    AnimationMixer mixer;
    const std::array<AnimationTick, 3> times{0, 48000, 700 * 48000};
    std::size_t visited = 0;
    EXPECT_FALSE(mixer.sample_times(pose, **animation, times, [&](std::size_t) { ++visited; }));
    EXPECT_EQ(visited, 2U);
}

TEST(Rig, KeyedPhysicsResetUsesExactTickAndLayerWeight) {
    Project project;
    const auto rig = add(project, "Rig", {}, SkeletonDefinition{});
    const auto bone = add(project, "Bone", rig, BoneDefinition{});
    ConstraintDefinition settings;
    settings.kind = ConstraintKind::physics;
    settings.bone = bone;
    settings.physics_damping = settings.physics_strength = 0;
    const auto physics = add(project, "Physics", rig, settings);
    const auto peer = add(project, "Peer", rig, BoneDefinition{});
    auto peer_settings = settings;
    peer_settings.bone = peer;
    peer_settings.order = 1;
    peer_settings.physics_force = {3600, 0};
    const auto peer_physics = add(project, "Peer physics", rig, peer_settings);

    const auto driver = add(project, "Force", {}, AnimationDefinition{rig, 2400, 60, {},
        {{physics, AnimationChannel::physics_force_x, {{1, 0, 3600.}}},
         {physics, AnimationChannel::physics_force_y, {{2, 0, 7200.}}},
         {peer_physics, AnimationChannel::physics_inertia,
          {{3, 0, 1.}, {4, 800, 1.}, {5, 1200, 0.}, {6, 1600, 1.}}}}});
    const auto reset = add(project, "Reset", {}, AnimationDefinition{rig, 2400, 60, {},
        {{physics, AnimationChannel::physics_reset, {{1, 1200, 1., Interpolation::stepped}}}}});
    const auto compiled = compile_rig(project, rig);
    const auto force_clip = compile_animation(project, driver);
    const auto reset_clip = compile_animation(project, reset);
    ASSERT_TRUE(compiled);
    ASSERT_TRUE(force_clip);
    ASSERT_TRUE(reset_clip);
    RigPose pose(*compiled);
    AnimationMixer mixer;
    std::array layers{AnimationLayer{force_clip->get(), 1600},
                      AnimationLayer{reset_clip->get(), 1600, 0.01},
                      AnimationLayer{reset_clip->get(), 1600, 0.25}};
    // Reset at 1200 erases position and velocity. The next 400-tick step
    // contributes acceleration times (400/48000)^2 on each axis.
    ASSERT_TRUE(mixer.sample(pose, layers));
    near(pose.world()[0].translation, {0.25, 0.5});
    near(pose.world()[1].translation, {3, 0});
    layers[0].time = layers[1].time = layers[2].time = 1200;
    ASSERT_TRUE(mixer.sample(pose, layers));
    near(pose.world()[0].translation, {0, 0});
    layers[0].time = layers[1].time = layers[2].time = 1600;
    ASSERT_TRUE(mixer.sample(pose, layers));
    near(pose.world()[0].translation, {0.25, 0.5});
    layers[1].weight = layers[2].weight = 0;
    ASSERT_TRUE(mixer.sample(pose, layers));
    near(pose.world()[0].translation, {3, 6});
    const AnimationPreviewValue pending{physics, AnimationChannel::physics_reset, 1.};
    ASSERT_TRUE(mixer.sample(pose, layers, nullptr, std::span{&pending, 1}));
    near(pose.world()[0].translation, {0, 0});
    ASSERT_TRUE(mixer.sample(pose, layers));
    near(pose.world()[0].translation, {3, 6});

}

TEST(Rig, KeyedPhysicsParametersInterpolate) {
    Project project;
    const auto rig = add(project, "Rig", {}, SkeletonDefinition{});
    const auto bone = add(project, "Bone", rig, BoneDefinition{});
    ConstraintDefinition settings;
    settings.kind = ConstraintKind::physics;
    settings.bone = bone;
    const auto physics = add(project, "Physics", rig, settings);
    const auto id = add(project, "Clip", {}, AnimationDefinition{rig, 1600, 60, {},
        {{physics, AnimationChannel::physics_inertia, {{1, 0, 1.}, {2, 1600, 3.}}},
         {physics, AnimationChannel::physics_damping, {{3, 0, 0.}, {4, 1600, 120.}}},
         {physics, AnimationChannel::physics_strength, {{5, 0, 0.}, {6, 1600, 900.}}},
         {physics, AnimationChannel::physics_force_x, {{7, 0, 0.}, {8, 1600, 7200.}}},
         {physics, AnimationChannel::physics_force_y, {{9, 0, 0.}, {10, 1600, -3600.}}}}});
    const auto compiled = compile_rig(project, rig);
    const auto clip = compile_animation(project, id);
    ASSERT_TRUE(compiled);
    ASSERT_TRUE(clip);
    RigPose pose(*compiled);
    AnimationMixer mixer;
    constexpr double dt = 1.0 / 60;
    const AnimationLayer layer{clip->get(), 800};
    ASSERT_TRUE(mixer.sample(pose, std::span{&layer, 1}));
    // Midpoint parameters: mass 2, damping 60, stiffness 450, force (3600,-1800).
    // Initial position equals target and initial velocity is zero.
    const double scale = dt * dt / (2 + dt * 60 + dt * dt * 450);
    near(pose.world()[0].translation, {3600 * scale, -1800 * scale});
}

TEST(Rig, PhysicsConstraintFixedStepAnimatedTargetSeekAndReset) {
    Project project;
    const auto rig = add(project, "Rig", {}, SkeletonDefinition{});
    const auto bone = add(project, "Bone", rig, BoneDefinition{});
    const auto child = add(project, "Child", bone, BoneDefinition{}, {{}, {2, 0}});
    ConstraintDefinition settings;
    settings.kind = ConstraintKind::physics;
    settings.bone = bone;
    settings.physics_inertia = 1;
    settings.physics_damping = 15;
    settings.physics_strength = 900;
    settings.physics_force = {3600, 0};
    const auto constraint = add(project, "Spring", rig, settings);
    const auto clip = add(project, "Movement", {}, AnimationDefinition{rig, 1600, 60, {},
        {{bone, AnimationChannel::translation_x, {{1, 0, 0.}, {2, 1600, 4.}}}}});
    const auto compiled = compile_rig(project, rig);
    ASSERT_TRUE(compiled);
    const auto animation = compile_animation(project, clip);
    ASSERT_TRUE(animation);
    RigPose pose(*compiled);
    AnimationMixer mixer;
    AnimationLayer layer{animation->get(), 800};
    ASSERT_TRUE(mixer.sample(pose, std::span{&layer, 1}));
    // dt=1/60; target=2, force=3600, spring=900, damping=15, mass=1.
    // Velocity=90/1.5=60 and displacement=1.
    near(pose.world()[0].translation, {1, 0});
    near(pose.world()[1].translation, {3, 0});
    layer.time = 1600;
    ASSERT_TRUE(mixer.sample(pose, std::span{&layer, 1}));
    // Second step target=4, prior position=1 and velocity=60.
    // Velocity=(60+105)/1.5=110 and position=1+110/60.
    near(pose.world()[0].translation, {17.0 / 6.0, 0});
    RigPose fresh(*compiled);
    ASSERT_TRUE(mixer.sample(fresh, std::span{&layer, 1}));
    EXPECT_EQ(pose.world()[0], fresh.world()[0]);
    pose.evaluate();
    EXPECT_EQ(pose.world()[0], fresh.world()[0]);
    layer.time = 800;
    ASSERT_TRUE(mixer.sample(pose, std::span{&layer, 1}));
    near(pose.world()[0].translation, {1, 0});
    pose.reset();
    near(pose.world()[0].translation, {0, 0});
    EXPECT_FALSE(pose.override_target(constraint, {1, 2}));
    const auto revision = project.revision();
    settings.physics_damping = -1;
    EXPECT_FALSE(project.execute(UpdateRig{constraint, settings}));
    EXPECT_EQ(project.revision(), revision);
    EXPECT_TRUE(project.object(child));
}

TEST(Rig, PhysicsConstraintZeroMixPreservesExactLocalTransform) {
    Project project;
    const auto rig = add(project, "Rig", {}, SkeletonDefinition{});
    const auto root = add(project, "Root", rig, BoneDefinition{}, {{}, {1e16, 0}});
    const Transform2D authored{{}, {1, 3}};
    const auto child = add(project, "Child", root, BoneDefinition{}, authored);
    ConstraintDefinition settings;
    settings.kind = ConstraintKind::physics;
    settings.bone = child;
    settings.mix = 0;
    settings.physics_force = {3600, 3600};
    const auto constraint = add(project, "Spring", rig, settings);
    const auto clip = add(project, "Clip", {}, AnimationDefinition{rig, 800, 60});
    const auto compiled = compile_rig(project, rig);
    ASSERT_TRUE(compiled);
    const auto animation = compile_animation(project, clip);
    ASSERT_TRUE(animation);
    RigPose pose(*compiled);
    AnimationMixer mixer;
    const AnimationLayer layer{animation->get(), 800};
    ASSERT_TRUE(mixer.sample(pose, std::span{&layer, 1}));
    EXPECT_EQ(pose.local()[1], authored);
    EXPECT_TRUE(std::ranges::find(pose.recomputed_constraints(), constraint) == pose.recomputed_constraints().end());
}

TEST(Rig, PhysicsConstraintOrderAndReplayBudget) {
    Project project;
    const auto rig = add(project, "Rig", {}, SkeletonDefinition{});
    const auto root = add(project, "Root", rig, BoneDefinition{});
    const auto child = add(project, "Child", root, BoneDefinition{}, {{}, {2, 0}});
    ConstraintDefinition driver;
    driver.kind = ConstraintKind::physics;
    driver.bone = root;
    driver.physics_damping = 0;
    driver.physics_strength = 0;
    driver.physics_force = {3600, 0};
    const auto root_constraint = add(project, "Driver", rig, driver);
    auto follower = driver;
    follower.bone = child;
    follower.order = 1;
    follower.physics_strength = 900;
    follower.physics_force = {};
    add(project, "Follower", rig, follower);
    constexpr auto outside_budget = AnimationTick{600} * animation_ticks_per_second + 1;
    const auto clip = add(project, "Clip", {}, AnimationDefinition{rig, outside_budget, 60});
    const auto check = [&](double child_x) {
        const auto compiled = compile_rig(project, rig);
        ASSERT_TRUE(compiled);
        const auto animation = compile_animation(project, clip);
        ASSERT_TRUE(animation);
        RigPose pose(*compiled);
        AnimationMixer mixer;
        AnimationLayer layer{animation->get(), 800};
        ASSERT_TRUE(mixer.sample(pose, std::span{&layer, 1}));
        near(pose.world()[0].translation, {1, 0});
        near(pose.world()[1].translation, {child_x, 0});
        const auto previous = pose.world()[1];
        layer.time = outside_budget;
        EXPECT_FALSE(mixer.sample(pose, std::span{&layer, 1}));
        EXPECT_EQ(pose.world()[1], previous);
        pose.evaluate();
        EXPECT_EQ(pose.world()[1], previous);
    };
    // The first writer shifts the child's target to 3. A quarter-mass spring
    // contribution yields 2 + (3 - 2) * 0.25 / 1.25 at the first step.
    check(2.2);
    driver.order = 2;
    ASSERT_TRUE(project.execute(UpdateRig{root_constraint, driver}));
    // The child starts at its equilibrium, then receives the parent's movement.
    check(3);
}

TEST(Rig, OrderedPathAndPhysicsMix) {
    Project project;
    const auto rig = add(project, "Rig", {}, SkeletonDefinition{});
    const auto owner = add(project, "Path owner", rig, BoneDefinition{});
    const auto follower = add(project, "Follower", rig, BoneDefinition{});
    const auto slot = add(project, "Path slot", owner, SlotDefinition{0, "path"});
    PathAttachmentDefinition path;
    path.knots = {{{1, 1}, {{0, 0}}, {{0, 0}}, {{0, 33}}},
                  {{1, 2}, {{0, 100}}, {{0, 67}}, {{0, 100}}}};
    const auto target = add(project, "Path", slot, path);
    add(project, "Fallback", rig, SkinDefinition{true, {{slot, "path", target}}});
    ConstraintDefinition follow;
    follow.kind = ConstraintKind::path;
    follow.bone = follower;
    follow.target = target;
    follow.path_bones = {follower};
    follow.path_tangent = false;
    follow.mix = 0.5;
    const auto follow_id = add(project, "Follow", rig, follow);
    ConstraintDefinition physics;
    physics.kind = ConstraintKind::physics;
    physics.bone = follower;
    physics.order = 1;
    physics.mix = 0.5;
    physics.physics_damping = 0;
    physics.physics_strength = 0;
    physics.physics_force = {3600, 0};
    add(project, "Physics", rig, physics);
    const auto clip = add(project, "Clip", {}, AnimationDefinition{rig, 48000, 60});
    const auto check = [&](double x) {
        const auto compiled = compile_rig(project, rig);
        ASSERT_TRUE(compiled);
        const auto animation = compile_animation(project, clip);
        ASSERT_TRUE(animation);
        RigPose pose(*compiled);
        AnimationMixer mixer;
        AnimationLayer layer{animation->get(), 800};
        ASSERT_TRUE(mixer.sample(pose, std::span{&layer, 1}));
        near(pose.world()[1].translation, {x, 0});
    };
    // Unit mass and a 1/60-second step yield a unit displacement.
    // Physics contributes one half; a subsequent path mix halves it again.
    check(0.5);
    follow.order = 2;
    ASSERT_TRUE(project.execute(UpdateRig{follow_id, follow}));
    check(0.25);
}

TEST(Rig, PathConstraintDistanceRotationAndCycle) {
    Project project;
    const auto rig = add(project, "Rig", {}, SkeletonDefinition{});
    const auto root = add(project, "Path owner", rig, BoneDefinition{});
    const auto a = add(project, "A", rig, BoneDefinition{});
    const auto b = add(project, "B", rig, BoneDefinition{});
    const auto slot = add(project, "Path slot", root, SlotDefinition{0, "path"});
    PathAttachmentDefinition path;
    path.knots = {{{1, 1}, {{0, 0}}, {{0, 0}}, {{0, 33}}},
                  {{1, 2}, {{0, 100}}, {{0, 67}}, {{0, 100}}}};
    const auto target = add(project, "Path", slot, path);
    add(project, "Fallback", rig, SkinDefinition{true, {{slot, "path", target}}});
    ConstraintDefinition c;
    c.kind = ConstraintKind::path;
    c.bone = a;
    c.target = target;
    c.path_bones = {a, b};
    c.path_position = 25;
    c.path_spacing = 50;
    c.path_position_percent = c.path_spacing_percent = true;
    const auto id = add(project, "Follow", rig, c);
    const auto compare = [&](Vector2 one, Vector2 two, Vector2 direction) {
        auto compiled = compile_rig(project, rig);
        ASSERT_TRUE(compiled);
        RigPose pose(*compiled);
        EXPECT_FALSE(pose.override_target(id, {1, 2}));
        near(pose.world()[1].translation, one);
        near(pose.world()[2].translation, two);
        near(pose.world()[1].linear * Vector2{1, 0}, direction);
    };
    compare({0,25}, {0,75}, {0,1});
    const auto clip_id = add(project, "Path animation", {}, AnimationDefinition{rig, 2400, 60, {},
        {{id, AnimationChannel::path_position, {{1, 0, 10.}, {2, 2400, 30.}}},
         {id, AnimationChannel::path_spacing, {{3, 0, 10.}, {4, 2400, 30.}}},
         {id, AnimationChannel::path_rotation_mix, {{5, 0, 0.}, {6, 2400, 1.}}}}});
    const auto compiled = compile_rig(project, rig);
    const auto clip = compile_animation(project, clip_id);
    ASSERT_TRUE(compiled);
    ASSERT_TRUE(clip);
    RigPose animated(*compiled);
    AnimationMixer mixer;
    const AnimationLayer layer{clip->get(), 1200};
    ASSERT_TRUE(mixer.sample(animated, std::span{&layer, 1}));
    near(animated.world()[1].translation, {0, 20});
    near(animated.world()[2].translation, {0, 40});
    near(animated.world()[1].linear * Vector2{1, 0}, {std::sqrt(0.5), std::sqrt(0.5)});

    c.path_tangent = false;
    c.path_position_percent = c.path_spacing_percent = false;
    c.path_position = 90;
    c.path_spacing = 50;
    c.mix = 0.5;
    ASSERT_TRUE(project.execute(UpdateRig{id, c}));
    compare({0,45}, {0,50}, {1,0});
    c.mix = 1;
    path.closed = true;
    path.knots.push_back({{1, 3}, {{0, 50}}, {{0, 70}}, {{0, 30}}});
    ASSERT_TRUE(project.execute(UpdateRig{target, path}));
    c.path_position = 210;
    c.path_spacing = 20;
    ASSERT_TRUE(project.execute(UpdateRig{id, c}));
    compare({0,10}, {0,30}, {1,0});
    const auto revision = project.revision();
    path.knots[0].position.influences = {{b, 1}};
    EXPECT_FALSE(project.execute(UpdateRig{target, path}));
    EXPECT_EQ(project.revision(), revision);
}

TEST(Rig, WeightedBezierPathEvaluatesControlsAndRejectsInvalidEdits) {
    Project project;
    const auto rig = add(project, "Rig", {}, SkeletonDefinition{});
    const auto root = add(project, "Root", rig, BoneDefinition{});
    const auto control = add(project, "Control", rig, BoneDefinition{}, {{}, {10, 0}});
    const auto slot = add(project, "Slot", root, SlotDefinition{0, "path"});
    const PathAttachmentDefinition definition{{
        {{1, 1}, {{0, 0}}, {{0, 0}}, {{4, 2}, {{root, 1}, {control, 3}}}},
        {{1, 2}, {{10, 0}, {{control, 1}}}, {{7, 2}}, {{10, 0}}}}};
    const auto path = add(project, "Path", slot, definition);
    add(project, "Fallback", rig, SkinDefinition{true, {{slot, "path", path}}});
    const auto clip = add(project, "Move", {}, AnimationDefinition{rig, 48000, 24, {},
        {{control, AnimationChannel::translation_x, {{1, 0, 8.}}}}});
    const auto compiled = compile_rig(project, rig);
    ASSERT_TRUE(compiled);
    const auto animation = compile_animation(project, clip);
    ASSERT_TRUE(animation);
    RigPose pose(*compiled);
    ASSERT_EQ(pose.paths().size(), 1);
    EXPECT_EQ(pose.paths().front().knots[0].outgoing.position, (Vector2{4, 2}));
    AnimationMixer mixer;
    ASSERT_TRUE(mixer.sample(pose, std::array{AnimationLayer{animation->get(), 0}}));
    ASSERT_EQ(pose.paths().size(), 1);
    EXPECT_EQ(pose.paths().front().knots[0].outgoing.position, (Vector2{10, 2}));
    EXPECT_EQ(pose.paths().front().knots[1].position.position, (Vector2{18, 0}));
    EXPECT_EQ(pose.paths().front().knots[1].incoming.position, (Vector2{7, 2}));
    const auto revision = project.revision();
    const auto original = project.object(path);
    const Transform2D singular{{0, 0, 0, 1}, {}};
    EXPECT_FALSE(project.execute(UpdateTransform{control, singular}));
    EXPECT_FALSE(project.execute(UpdateTransform{rig, singular}));
    EXPECT_EQ(project.revision(), revision);
    const auto singular_bone = add(project, "Singular", rig, BoneDefinition{}, singular);
    const auto after_bone = project.revision();
    auto invalid_bind = definition;
    invalid_bind.knots[0].position.influences = {{singular_bone, 1}};
    EXPECT_FALSE(project.execute(CreateObject{"Invalid path", slot, {}, {}, invalid_bind}));
    EXPECT_EQ(project.revision(), after_bone);
    auto invalid = definition;
    invalid.knots.back().id = invalid.knots.front().id;
    EXPECT_FALSE(project.execute(UpdateRig{path, invalid}));
    EXPECT_EQ(project.revision(), after_bone);
    EXPECT_EQ(project.object(path), original);
}

TEST(Rig, SkinMembershipSwitchesDependenciesAndRejectsInvalidWeights) {
    Project project;
    const auto rig = add(project, "Rig", {}, SkeletonDefinition{});
    const auto root = add(project, "Root", rig, BoneDefinition{});
    const auto target = add(project, "Target", rig, BoneDefinition{}, {{}, {0, 10}});
    const auto child = add(project, "Child", target, BoneDefinition{});
    const auto slot = add(project, "Slot", root, SlotDefinition{0, "art"});
    ConstraintDefinition aim;
    aim.bone = root;
    aim.target = target;
    const auto constraint = add(project, "Aim", rig, aim);
    const auto members = add(project, "Members", rig, SkinDefinition{false, {}, {target}, {constraint}});
    const auto empty = add(project, "Empty", rig, SkinDefinition{});
    const auto asset = project.execute(RegisterAsset{"art.png", {}}).value().created_assets.front();
    MeshDefinition geometry;
    geometry.bones = {{target, {{}, {0, -10}}}};
    geometry.vertices = {{{2,1},{0,0},{},{{target,1}}}, {{2,2},{1,0},{},{{target,1}}},
                         {{2,3},{0,1},{},{{target,1}}}};
    geometry.triangles = {{{3,1},{{{2,1},{2,2},{2,3}}}}};
    const auto mesh = add(project, "Mesh", rig, geometry);
    const auto attachment = add(project, "Mesh attachment", slot, MeshAttachmentDefinition{mesh}, {}, asset);
    ASSERT_TRUE(project.execute(UpdateRig{members, SkinDefinition{false, {{slot, "art", attachment}}, {target}, {constraint}}}));
    const auto revision = project.revision();
    const auto history = project.history_usage();
    EXPECT_FALSE(project.execute(UpdateRig{empty, SkinDefinition{false, {{slot, "art", attachment}}}}));
    EXPECT_FALSE(project.execute(UpdateRig{empty, SkinDefinition{false, {}, {slot}, {}}}));
    EXPECT_EQ(project.revision(), revision);
    EXPECT_EQ(project.history_usage().undo_entries, history.undo_entries);
    EXPECT_EQ(project.history_usage().redo_entries, history.redo_entries);
    const auto compiled = compile_rig(project, rig);
    ASSERT_TRUE(compiled);
    RigPose pose(*compiled);
    const auto index = [&](ObjectId id) {
        const auto bones = (*compiled)->bones();
        return static_cast<std::size_t>(std::ranges::find(bones, id, &CompiledRig::Bone::id) - bones.begin());
    };
    EXPECT_FALSE(pose.bone_active(index(target)));
    EXPECT_FALSE(pose.bone_active(index(child)));
    EXPECT_TRUE(pose.bone_active(index(root)));
    EXPECT_FALSE(pose.constraint_active(0));
    near(pose.world()[index(root)].linear * Vector2{1, 0}, {1, 0});
    ASSERT_TRUE(pose.select_skin(members));
    pose.evaluate();
    EXPECT_TRUE(pose.bone_active(index(target)));
    EXPECT_TRUE(pose.bone_active(index(child)));
    EXPECT_TRUE(pose.constraint_active(0));
    EXPECT_EQ(pose.meshes().size(), 1);
    near(pose.world()[index(root)].linear * Vector2{1, 0}, {0, 1});
    ASSERT_TRUE(pose.select_skin(empty));
    pose.evaluate();
    EXPECT_FALSE(pose.bone_active(index(child)));
    EXPECT_FALSE(pose.constraint_active(0));
    EXPECT_TRUE(pose.meshes().empty());
    near(pose.world()[index(root)].linear * Vector2{1, 0}, {1, 0});

    const auto character = add(project, "Local character", {}, CharacterDefinition{rig, members, {}});
    ASSERT_TRUE(project.execute(MakeUnique{character, "Independent"}));
    const auto unique = std::get<CharacterDefinition>(project.object(character)->rig);
    ASSERT_TRUE(unique.skin);
    EXPECT_NE(unique.skin, members);
    CharacterRigCache cache;
    const auto resolved = cache.resolve(project, character);
    ASSERT_TRUE(resolved);
    RigPose cloned(resolved->definition, resolved->skin);
    EXPECT_EQ(cloned.meshes().size(), 1);
    EXPECT_TRUE(cloned.constraint_active(0));

    geometry.bones.push_back({root, {}});
    for (auto& vertex : geometry.vertices) vertex.influences = {{root, 1}};
    const auto other_mesh = add(project, "Ungated mesh", rig, geometry);
    const auto other_attachment = add(project, "Ungated attachment", slot, MeshAttachmentDefinition{other_mesh}, {}, asset);
    ASSERT_TRUE(project.execute(UpdateRig{empty, SkinDefinition{false, {{slot, "art", other_attachment}}}}));
    Project consumer;
    const auto external_asset = consumer.execute(RegisterAsset{"source.dynamo", {}}).value().created_assets.front();
    CharacterDefinition pinned{rig, empty, {}, ExternalRigPin{project.id(), project.revision()}};
    const auto other_geometry = std::get<MeshDefinition>(project.object(other_mesh)->rig);
    pinned.mesh_weights.emplace(other_mesh, CharacterMeshWeights{
        other_geometry.topology_revision, {{{2,1}, {{target, 1}}}}});
    const auto pinned_id = add(consumer, "Pinned", {}, pinned, {}, external_asset);
    const auto invalid_resolve = cache.resolve(consumer, pinned_id, &project);
    ASSERT_FALSE(invalid_resolve);
    EXPECT_NE(invalid_resolve.error().detail.find("inactive weighted bone"), std::string::npos);

}

TEST(Rig, LinkedMeshInheritancePreservesSetupAndSourceSequence) {
    Project project;
    auto image = [&](const char* name) { return project.execute(RegisterAsset{name, {}}).value().created_assets.front(); };
    const auto a = image("a.png"), b = image("b.png"), c = image("c.png");
    const auto rig = add(project, "Rig", {}, SkeletonDefinition{});
    const auto bone = add(project, "Bone", rig, BoneDefinition{});
    MeshDefinition geometry;
    geometry.bones = {{bone, {}}};
    geometry.vertices = {{{2, 1}, {0, 0}, {0, 0}, {{bone, 1}}},
                         {{2, 2}, {10, 0}, {1, 0}, {{bone, 1}}},
                         {{2, 3}, {0, 10}, {0, 1}, {{bone, 1}}}};
    geometry.triangles = {{{3, 1}, {{{2, 1}, {2, 2}, {2, 3}}}}};
    const auto mesh = add(project, "Mesh", rig, geometry);
    const auto ffd = add(project, "Offset", mesh, FfdVertexDefinition{{2, 1}, {2, 0}});
    const auto first_slot = add(project, "Source slot", bone, SlotDefinition{0, "art"});
    const auto second_slot = add(project, "Linked slot", bone, SlotDefinition{1, "art"});
    MeshAttachmentDefinition source{mesh};
    source.sequence = {{a, b}, 0, 2, SequenceMode::hold};
    const auto first = add(project, "Source", first_slot, source, {}, a);
    MeshAttachmentDefinition linked{mesh};
    linked.source_attachment = first;
    linked.inherit_ffd = false;
    linked.inherit_sequence = true;
    const auto second = add(project, "Linked", second_slot, linked, {}, c);
    add(project, "Default", rig, SkinDefinition{true, {{first_slot, "art", first}, {second_slot, "art", second}}});
    const auto clip = add(project, "Clip", {}, AnimationDefinition{rig, 48000, 24, {},
        {{ffd, AnimationChannel::ffd_x, {{1, 0, 5.}}},
         {first, AnimationChannel::sequence_index, {{2, 0, 1., Interpolation::stepped}}},
         {bone, AnimationChannel::translation_x, {{3, 0, 3.}}}}});
    const auto original = project.object(first);
    const auto revision = project.revision();
    auto cycle = source;
    cycle.source_attachment = second;
    EXPECT_FALSE(project.execute(UpdateRig{first, cycle}));
    EXPECT_EQ(project.object(first), original);
    EXPECT_EQ(project.revision(), revision);
    const auto compiled = compile_rig(project, rig);
    const auto animation = compile_animation(project, clip);
    ASSERT_TRUE(compiled);
    ASSERT_TRUE(animation);
    AnimationMixer mixer;
    RigPose pose(*compiled);
    ASSERT_TRUE(mixer.sample(pose, std::array{AnimationLayer{animation->get(), 0}}));
    ASSERT_EQ(pose.meshes().size(), 2);
    EXPECT_EQ(pose.meshes()[0].asset, b);
    EXPECT_EQ(pose.meshes()[1].asset, b);
    ASSERT_EQ(pose.mesh_positions(first).size(), 3);
    ASSERT_EQ(pose.mesh_positions(second).size(), 3);
    EXPECT_EQ(pose.mesh_positions(first)[0], (Vector2{8, 0}));
    EXPECT_EQ(pose.mesh_positions(second)[0], (Vector2{5, 0}));
    CharacterRegionOverride change;
    change.image = c;
    RigPose override_pose(*compiled, {}, {{second, change}});
    ASSERT_TRUE(mixer.sample(override_pose, std::array{AnimationLayer{animation->get(), 0}}));
    EXPECT_EQ(override_pose.meshes()[1].asset, c);
}

TEST(Rig, ImageSequenceModesAndKeyAnchorsAreDeterministic) {
    Project project;
    const auto register_image = [&](const char* path) {
        return project.execute(RegisterAsset{path, {}}).value().created_assets.front();
    };
    const auto a = register_image("a.png"), b = register_image("b.png"), c = register_image("c.png");
    const auto rig = add(project, "Rig", {}, SkeletonDefinition{});
    const auto bone = add(project, "Bone", rig, BoneDefinition{});
    const auto slot = add(project, "Slot", bone, SlotDefinition{0, "image"});
    RegionDefinition definition;
    definition.sequence = {{a, b, c}, 0, 4, SequenceMode::loop};
    const auto region = add(project, "Region", slot, definition, {}, a);
    add(project, "Default", rig, SkinDefinition{true, {{slot, "image", region}}});
    const auto clip = add(project, "Sequence", {}, AnimationDefinition{rig, 96000, 24, {},
        {{region, AnimationChannel::sequence_index, {{1, 12000, 1., Interpolation::stepped}}},
         {region, AnimationChannel::sequence_rate, {{2, 24000, 8., Interpolation::stepped}}},
         {region, AnimationChannel::sequence_mode, {{3, 36000, 1., Interpolation::stepped},
             {4, 60000, 0., Interpolation::stepped}}}}});
    const auto revision = project.revision();
    auto invalid = definition;
    invalid.sequence.frames.resize(1);
    EXPECT_FALSE(project.execute(UpdateRig{region, invalid}));
    EXPECT_FALSE(project.execute(RemoveAsset{c}));
    EXPECT_EQ(project.revision(), revision);
    const auto runtime = compile_rig(project, rig);
    ASSERT_TRUE(runtime);
    const auto animation = compile_animation(project, clip);
    ASSERT_TRUE(animation);
    RigPose pose(*runtime);
    CharacterRegionOverride change;
    change.image = c;
    RigPose override_pose(*runtime, {}, {{region, change}});
    AnimationMixer mixer;
    for (const auto& [tick, expected] : std::array<std::pair<AnimationTick, AssetId>, 12>{
             {{0, a}, {11999, a}, {12000, b}, {23999, b}, {24000, b}, {30000, c},
              {36000, b}, {42000, c}, {54000, c}, {60000, b}, {96000, b}, {30000, c}}}) {
        const std::array layers{AnimationLayer{animation->get(), tick}};
        ASSERT_TRUE(mixer.sample(pose, layers));
        ASSERT_EQ(pose.regions().size(), 1);
        EXPECT_EQ(pose.regions().front().asset, expected) << "tick " << tick;
        ASSERT_TRUE(mixer.sample(override_pose, layers));
        ASSERT_EQ(override_pose.regions().size(), 1);
        EXPECT_EQ(override_pose.regions().front().asset, c);
    }
    pose.clear_animation();
    pose.evaluate();
    ASSERT_EQ(pose.regions().size(), 1);
    EXPECT_EQ(pose.regions().front().asset, a);
}

TEST(Rig, ClippingResolvesInclusiveEmptyEndOverlapAndAnimatedOrder) {
    Project project;
    const auto rig = add(project, "Rig", {}, SkeletonDefinition{});
    const auto bone = add(project, "Bone", rig, BoneDefinition{}, {{0, -1, 1, 0}, {10, 20}});
    const auto start = add(project, "Start", bone, SlotDefinition{0, "mask"});
    const auto overlap = add(project, "Overlap", bone, SlotDefinition{1, "mask"});
    const auto end = add(project, "Empty end", bone, SlotDefinition{2, ""});
    const auto last = add(project, "Last", bone, SlotDefinition{3, ""});
    const std::vector<Vector2> triangle{{0, 0}, {4, 0}, {0, 3}};
    const auto first = add(project, "First", start, ClippingAttachmentDefinition{triangle, end, false});
    const auto second = add(project, "Second", overlap, ClippingAttachmentDefinition{triangle, last, true});
    add(project, "Default", rig, SkinDefinition{true, {{start, "mask", first}, {overlap, "mask", second}}});
    const auto clip = add(project, "Order", {}, AnimationDefinition{rig, 48000, 24, {},
        {{start, AnimationChannel::draw_order, {{1, 0, 0., Interpolation::stepped},
            {2, 12000, 4., Interpolation::stepped}, {3, 24000, 0., Interpolation::stepped}}},
         {overlap, AnimationChannel::draw_order, {{4, 0, 1., Interpolation::stepped},
            {5, 24000, 3., Interpolation::stepped}}},
         {last, AnimationChannel::draw_order, {{6, 0, 3., Interpolation::stepped},
            {7, 24000, 4., Interpolation::stepped}}}}});
    const auto original = project.object(first);
    const auto rev = project.revision();
    EXPECT_FALSE(project.execute(UpdateRig{first, ClippingAttachmentDefinition{triangle, start, false}}));
    EXPECT_EQ(project.object(first), original);
    EXPECT_EQ(project.revision(), rev);
    const auto compiled = compile_rig(project, rig);
    ASSERT_TRUE(compiled);
    const auto animation = compile_animation(project, clip);
    ASSERT_TRUE(animation);
    RigPose pose(*compiled);
    AnimationMixer mixer;
    const auto sample = [&](AnimationTick tick) {
        return mixer.sample(pose, std::array{AnimationLayer{animation->get(), tick}});
    };
    ASSERT_TRUE(sample(0));
    ASSERT_EQ(pose.clipping_masks().size(), 1);
    EXPECT_EQ(pose.clipping_masks().front().id, first);
    EXPECT_EQ(pose.clipping_masks().front().vertices, (std::vector<Vector2>{{10,20},{10,24},{7,20}}));
    EXPECT_EQ(pose.painter_slots()[2], end);
    ASSERT_TRUE(sample(12000));
    ASSERT_EQ(pose.clipping_masks().size(), 1);
    EXPECT_EQ(pose.clipping_masks().front().id, second);
    ASSERT_TRUE(sample(24000));
    ASSERT_EQ(pose.clipping_masks().size(), 2);
    EXPECT_EQ(pose.clipping_masks()[0].id, first);
    EXPECT_EQ(pose.clipping_masks()[1].id, second);
    EXPECT_EQ(pose.painter_slots()[1], end);
    EXPECT_EQ(project.revision(), rev);
}

TEST(Rig, PointAttachmentEvaluatesAndRejectsInvalidWrites) {
    Project project;
    const auto rig = add(project, "Rig", {}, SkeletonDefinition{});
    const auto bone = add(project, "Bone", rig, BoneDefinition{}, {{0, -1, 1, 0}, {10, 20}});
    const auto slot = add(project, "Slot", bone, SlotDefinition{});
    const auto point = add(project, "Point", slot, PointAttachmentDefinition{}, {{0, -1, 1, 0}, {2, 3}});
    const auto compiled = compile_rig(project, rig);
    ASSERT_TRUE(compiled);
    RigPose pose(*compiled);
    const auto evaluated = pose.point_attachment_transform(point);
    ASSERT_TRUE(evaluated);
    EXPECT_EQ(evaluated->translation, (Vector2{7, 22}));
    EXPECT_EQ((evaluated->linear * Vector2{1, 0}), (Vector2{-1, 0}));
    EXPECT_FALSE(pose.point_attachment_transform(slot));
    EXPECT_TRUE(pose.regions().empty());
    const auto original = project.object(point);
    const auto revision = project.revision();
    const auto history = project.history_usage();
    EXPECT_FALSE(project.execute(UpdateTransform{point, {{1, 0, 0, 0}, {2, 3}}}));
    EXPECT_FALSE(project.execute(ReparentObject{point, bone}));
    EXPECT_EQ(project.object(point), original);
    EXPECT_EQ(project.revision(), revision);
    EXPECT_EQ(project.history_usage().undo_entries, history.undo_entries);
    EXPECT_EQ(project.history_usage().redo_entries, history.redo_entries);
}

TEST(Rig, AtomicHierarchyDuplicateDeleteAndUndo) {
    Project p;
    const std::vector<ProjectCommand> cmds{
        CreateObject{"Skeleton", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Root", rig_transaction_ref(0), {}, {}, BoneDefinition{}},
        CreateObject{"Child", rig_transaction_ref(1), {{}, {30, 0}}, {}, BoneDefinition{}},
        CreateObject{"Independent root", rig_transaction_ref(0), {}, {}, BoneDefinition{0}}};
    const auto result = p.execute(cmds);
    ASSERT_TRUE(result);
    ASSERT_EQ(result->created_objects.size(), 4U);
    const auto root = result->created_objects[1], child = result->created_objects[2];
    const auto duplicate = p.execute(DuplicateBone{child, "Copy"});
    ASSERT_TRUE(duplicate);
    const auto id = duplicate->created_objects.front();
    EXPECT_EQ(p.object(id)->parent, root);
    EXPECT_NE(id, child);
    EXPECT_EQ(p.execute(ReparentObject{root, child}).error().code, ProjectErrorCode::cycle);
    EXPECT_EQ(p.execute(ReparentObject{child, {}}).error().code, ProjectErrorCode::invalid_reference);
    ASSERT_TRUE(p.execute(ReparentObject{child, result->created_objects[0], ReparentMode::preserve_world}));
    near(p.world_transform(child)->translation, {30, 0});
    EXPECT_TRUE(p.undo());
    EXPECT_EQ(p.object(child)->parent, root);
    ASSERT_TRUE(p.execute(DeleteObject{root}));
    EXPECT_FALSE(p.object(child));
    ASSERT_TRUE(p.undo());
    EXPECT_TRUE(p.object(child));
    EXPECT_EQ(p.object(child)->parent, root);
    const auto previous = p.revision();
    const std::vector<ProjectCommand> broken{RenameObject{child, "Rolled back"},
                                             UpdateRig{child, BoneDefinition{-2}}};
    EXPECT_FALSE(p.execute(broken));
    EXPECT_EQ(p.revision(), previous);
    EXPECT_EQ(p.object(child)->name, "Child");
}
TEST(Rig, AffineInheritanceAndSeparatePoses) {
    Project p;
    const auto root = add(p, "Skeleton", {}, SkeletonDefinition{});
    const auto parent_transform = Transform2D::from_components({10, -2}, radians(30), {2, -3}, {0.5, 0});
    const auto parent = add(p, "Parent", root, BoneDefinition{}, parent_transform);
    for (const auto mode :
         {Inheritance::full, Inheritance::translation_only, Inheritance::no_rotation_or_reflection,
          Inheritance::no_scale, Inheritance::no_scale_or_reflection}) {
        const auto id = add(p, "Bone", parent, BoneDefinition{20, mode}, {{}, {7, 5}});
        near(p.world_transform(id)->translation,
             inherited_transform(parent_transform, mode).local_to_world({7, 5}));
    }
    const auto no_scale = inherited_transform(parent_transform, Inheritance::no_scale);
    EXPECT_NEAR(no_scale.linear.determinant(), -1, 1e-12);
    const auto no_reflection = inherited_transform(parent_transform, Inheritance::no_scale_or_reflection);
    EXPECT_NEAR(no_reflection.linear.determinant(), 1, 1e-12);
    const auto no_rotation = inherited_transform(parent_transform, Inheritance::no_rotation_or_reflection);
    near(no_rotation.linear * Vector2{1, 0}, {2, 0});
    EXPECT_NEAR(no_rotation.linear.m01, -1.5, 1e-12);
    const auto compiled = compile_rig(p, root);
    ASSERT_TRUE(compiled);
    RigPose a(*compiled), b(*compiled);
    ASSERT_TRUE(a.override_bone(parent, {{}, {200, 100}}));
    a.evaluate();
    near(b.world()[0].translation, {10, -2});
    near(a.world()[0].translation, {200, 100});
    EXPECT_EQ(p.object(parent)->local, parent_transform);
    ASSERT_TRUE(a.commit_overrides(p));
    EXPECT_EQ(p.object(parent)->local.translation, (Vector2{200, 100}));
    EXPECT_FALSE(a.commit_overrides(p));
    a.reset();
    near(a.world()[0].translation, {10, -2});
}
struct Limb {
    Project project;
    ObjectId root, upper, lower;
    explicit Limb(Transform2D placement = {}, Transform2D setup = {}) {
        root = add(project, "Skeleton", {}, SkeletonDefinition{}, placement);
        upper = add(project, "Upper", root, BoneDefinition{30}, setup);
        lower = add(project, "Lower", upper, BoneDefinition{20}, {{}, {30, 0}});
    }
};
TEST(Rig, AnalyticIKAcrossRandomTargetsAndReflectedParent) {
    const auto parent = Transform2D::from_components({4, 5}, 0.4, {-2, 3}, {0.3, 0});
    Limb fixture(parent);
    ConstraintDefinition c{
        ConstraintKind::two_bone, fixture.upper, fixture.lower, {}, parent.local_to_world({28, 17})};
    const auto handle = add(fixture.project, "IK", fixture.root, c);
    const auto second_root = add(fixture.project, "Independent", fixture.root, BoneDefinition{10});
    ConstraintDefinition independent{ConstraintKind::aim, second_root, {}, {}, parent.local_to_world({10, 8})};
    independent.order = 1;
    const auto second_handle = add(fixture.project, "Independent Aim", fixture.root, independent);
    const auto compiled = compile_rig(fixture.project, fixture.root).value();
    RigPose pose(compiled);
    RigPose full(compiled);
    near(pose.world()[1].local_to_world({20, 0}), c.position);
    std::mt19937 engine(9);
    std::uniform_real_distribution<double> angle(-3, 3), radius(11, 49);
    for (int i = 0; i < 80; ++i) {
        const auto r = radius(engine), t = angle(engine);
        const auto target = parent.local_to_world({r * std::cos(t), r * std::sin(t)});
        ASSERT_TRUE(pose.override_target(handle, target));
        pose.evaluate();
        near(pose.world()[1].local_to_world({20, 0}), target, 1e-7);
        ASSERT_TRUE(full.override_target(handle, target));
        full.reevaluate_full();
        EXPECT_TRUE(std::ranges::equal(pose.world(), full.world()));
        ASSERT_EQ(pose.recomputed_constraints().size(), 1U);
        EXPECT_EQ(pose.recomputed_constraints().front(), handle);
        ASSERT_EQ(pose.reused_constraints().size(), 1U);
        EXPECT_EQ(pose.reused_constraints().front(), second_handle);
        EXPECT_TRUE(std::ranges::find(pose.recomputed_bones(), second_root) == pose.recomputed_bones().end());
    }
    ASSERT_TRUE(pose.override_target(handle, parent.local_to_world({80, 0})));
    pose.evaluate();
    near(pose.world()[1].local_to_world({20, 0}), parent.local_to_world({50, 0}));
    ASSERT_TRUE(pose.override_target(handle, parent.translation));
    pose.evaluate();
    EXPECT_EQ(pose.diagnostics().size(), 1U);
    EXPECT_EQ(fixture.project.object(fixture.upper)->local, Transform2D{});
}
TEST(Rig, OrderedConstraintsSkipUntouchedBranchesWithinOneRoot) {
    Project project;
    const auto skeleton = add(project, "Rig", {}, SkeletonDefinition{});
    const auto root = add(project, "Root", skeleton, BoneDefinition{},
                          Transform2D::from_components({9, 7}, 0.2, {-1.4, 1.2}, {0.25, 0}));
    const auto a = add(project, "Driven", root, BoneDefinition{10});
    const auto a_tip = add(project, "Driven tip", a, BoneDefinition{}, {{}, {10, 0}});
    const auto guide = add(project, "Guide", root, BoneDefinition{}, {{}, {14, 12}});
    const auto follower = add(project, "Follower", root, BoneDefinition{}, {{}, {5, -3}});
    const auto idle = add(project, "Independent", root, BoneDefinition{8}, {{}, {20, 0}});
    const auto idle_tip = add(project, "Independent tip", idle, BoneDefinition{}, {{}, {8, 0}});
    const auto aim = add(project, "Aim", skeleton, ConstraintDefinition{ConstraintKind::aim, a, {}, guide});
    const auto copy = add(project, "Follow the solved tip", skeleton,
                          ConstraintDefinition{ConstraintKind::transform, follower, {}, a_tip, {}, 1});
    const auto independent = add(project, "Independent aim", skeleton,
                                 ConstraintDefinition{ConstraintKind::aim, idle, {}, {}, {11, 5}, 2});
    const auto control = add(project, "Blend", skeleton, ControlDefinition{});
    add(project, "Drive aim mix", skeleton,
        DriveDefinition{control, aim, AnimationChannel::constraint_mix, {{0, 0.25}, {1, 1}},
                        DriveCombination::override_value});
    const auto clip_id = add(project, "Animated blend", {}, AnimationDefinition{skeleton, 48, 24, {},
        {{control, AnimationChannel::control_value, {{1, 0, 0.0}, {2, 48, 1.0}}}}});

    const auto compiled = compile_rig(project, skeleton).value();
    const auto clip = compile_animation(project, clip_id).value();
    RigPose pose(compiled), full(compiled), other(compiled);
    const auto other_world = std::vector<Transform2D>(other.world().begin(), other.world().end());
    const auto skipped = [&](ObjectId id) {
        return std::ranges::find(pose.recomputed_bones(), id) == pose.recomputed_bones().end();
    };
    ASSERT_TRUE(pose.override_bone(guide, {{}, {11, 19}}));
    ASSERT_TRUE(full.override_bone(guide, {{}, {11, 19}}));
    pose.evaluate();
    full.reevaluate_full();
    EXPECT_TRUE(std::ranges::equal(pose.world(), full.world()));
    EXPECT_TRUE(std::ranges::equal(pose.local(), full.local()));
    EXPECT_TRUE(std::ranges::equal(pose.recomputed_constraints(), std::array{aim, copy}));
    EXPECT_TRUE(std::ranges::equal(pose.reused_constraints(), std::array{independent}));
    EXPECT_TRUE(skipped(root));
    EXPECT_TRUE(skipped(idle));
    EXPECT_TRUE(skipped(idle_tip));
    EXPECT_GT(pose.skipped_fk_versions(), 0U);

    const auto guide_affine = Transform2D::from_components({11, 19}, 0.25, {-1, 2}, {0.3, 0});
    ASSERT_TRUE(pose.override_bone(guide, guide_affine));
    pose.evaluate();
    EXPECT_TRUE(pose.recomputed_constraints().empty());
    EXPECT_TRUE(std::ranges::equal(pose.recomputed_bones(), std::array{guide}));

    std::mt19937 random(93);
    AnimationMixer mixer;
    for (int frame = 0; frame < 128; ++frame) {
        const auto tick = static_cast<AnimationTick>(random() % 49);
        const auto x = 8 + static_cast<double>(random() % 30) / 3;
        const auto y = 7 + static_cast<double>(random() % 36) / 3;
        const auto value = frame % 3 == 0 ? std::optional{static_cast<double>(random() % 100) / 100} : std::nullopt;
        for (auto* instance : {&pose, &full}) {
            ASSERT_TRUE(instance->override_bone(guide, {{}, {x, y}}));
            ASSERT_TRUE(instance->override_control(control, value));
            ASSERT_TRUE(mixer.sample(*instance, std::array{AnimationLayer{clip.get(), tick}}));
        }
        full.reevaluate_full();
        EXPECT_TRUE(std::ranges::equal(pose.world(), full.world()));
        EXPECT_TRUE(std::ranges::equal(pose.local(), full.local()));
        EXPECT_EQ(pose.diagnostics().size(), full.diagnostics().size());
        EXPECT_TRUE(skipped(root));
        EXPECT_TRUE(skipped(idle));
        EXPECT_TRUE(skipped(idle_tip));
        EXPECT_TRUE(std::ranges::find(pose.recomputed_constraints(), independent) == pose.recomputed_constraints().end());
        EXPECT_TRUE(std::ranges::equal(other.world(), other_world));
    }
}

TEST(Rig, TransformConstraintComponentMappingAndSpaces) {
    Project project;
    const auto rig = add(project, "Rig", {}, SkeletonDefinition{});
    const auto parent = add(project, "Follower parent", rig, BoneDefinition{}, {{}, {10, 20}});
    const auto follower = add(project, "Follower", parent, BoneDefinition{}, {{}, {2, 4}});
    const auto source_parent = add(project, "Source parent", rig, BoneDefinition{}, {{}, {100, 200}});
    const auto source = add(project, "Source", source_parent, BoneDefinition{}, {{0, -4, 3, 2}, {6, 8}});
    ConstraintDefinition mapping{.kind = ConstraintKind::transform, .bone = follower, .target = source,
        .mix = 0.5, .local = true, .offset = {{}, {1, 0}}, .influences = {0, 0, 0, 0}};
    const auto constraint = add(project, "Mapping", rig, mapping);
    const auto verify = [&](Vector2 origin, Vector2 x, Vector2 y, ObjectId clip_id = {}) {
        const auto compiled = compile_rig(project, rig);
        ASSERT_TRUE(compiled);
        RigPose pose(*compiled);
        if (clip_id) {
            const auto clip = compile_animation(project, clip_id);
            ASSERT_TRUE(clip);
            AnimationMixer mixer;
            ASSERT_TRUE(mixer.sample(pose, std::array{
                AnimationLayer{clip->get(), 24000, 1, AnimationBlend::additive}}));
        } else {
            pose.evaluate();
        }
        const auto bones = (*compiled)->bones();
        const auto found = std::ranges::find_if(bones, [&](const auto& bone) { return bone.id == follower; });
        ASSERT_NE(found, bones.end());
        const auto world = pose.world()[static_cast<std::size_t>(found - bones.begin())];
        near(world.translation, origin);
        near(world.linear * Vector2{1, 0}, x);
        near(world.linear * Vector2{0, 1}, y);
    };
    constexpr double h = 0.7071067811865475244;
    // The source has a quarter-turn, scales 3 and 4, and upper shear 2.
    for (std::size_t component = 0; component < 4; ++component) {
        mapping.influences = {};
        mapping.influences[component] = 1;
        ASSERT_TRUE(project.execute(UpdateRig{constraint, mapping}));
        switch (component) {
        case 0: verify({14, 27.5}, {1, 0}, {0, 1}); break;
        case 1: verify({12, 24}, {h, h}, {-h, h}); break;
        case 2: verify({12, 24}, {2, 0}, {0, 2.5}); break;
        case 3: verify({12, 24}, {1, 0}, {1, 1}); break;
        }
    }
    mapping.local = false;
    mapping.influences = {1, 0, 0, 0};
    ASSERT_TRUE(project.execute(UpdateRig{constraint, mapping}));
    verify({59, 117.5}, {1, 0}, {0, 1});
    const auto before = project.object(constraint);
    const auto revision = project.revision();
    mapping.influences[0] = 1.25;
    EXPECT_FALSE(project.execute(UpdateRig{constraint, mapping}));
    EXPECT_EQ(project.revision(), revision);
    EXPECT_EQ(project.object(constraint), before);

    mapping.local = true;
    mapping.influences[0] = 0.75;
    ASSERT_TRUE(project.execute(UpdateRig{constraint, mapping}));
    // The curve interpolates beyond one. Additive sampling must clamp
    // the final influence to one before applying the half-strength mix.
    const auto clip = add(project, "Clamp mapping", {}, AnimationDefinition{rig, 48000, 24, {}, {
        {constraint, AnimationChannel::constraint_translation,
         {{1, 0, 0.75, Interpolation::bezier, {0.25, 3, 0.75, 3}}, {2, 48000, 1.0}}}}});
    verify({14, 27.5}, {1, 0}, {0, 1}, clip);

}

TEST(Rig, OrderedWritersStopPropagationWhenTheFinalTransformIsUnchanged) {
    Project project;
    const auto skeleton = add(project, "Rig", {}, SkeletonDefinition{});
    const auto root = add(project, "Root", skeleton, BoneDefinition{});
    const auto bone = add(project, "Written twice", root, BoneDefinition{10});
    const auto tip = add(project, "Tip", bone, BoneDefinition{}, {{}, {10, 0}});
    const auto guide = add(project, "Guide", root, BoneDefinition{}, {{}, {12, 4}});
    const auto driver = add(project, "Driver", root, BoneDefinition{}, {{}, {3, 16}});
    const auto first = add(project, "Copy guide", skeleton,
        ConstraintDefinition{.kind = ConstraintKind::transform, .bone = bone, .target = guide,
                             .influences = {1, 0, 0, 0}});
    const auto second = add(project, "Override translation", skeleton,
        ConstraintDefinition{.kind = ConstraintKind::transform, .bone = bone, .target = driver, .order = 1,
                             .influences = {1, 0, 0, 0}});
    auto definition = compile_rig(project, skeleton).value();
    RigPose pose(definition), full(definition);
    const auto previous = std::vector<Transform2D>(pose.world().begin(), pose.world().end());
    ASSERT_TRUE(pose.override_bone(guide, {{}, {8, 17}}));
    ASSERT_TRUE(full.override_bone(guide, {{}, {8, 17}}));
    pose.evaluate();
    full.reevaluate_full();
    EXPECT_TRUE(std::ranges::equal(pose.world(), full.world()));
    EXPECT_EQ(pose.world()[1], previous[1]);
    near(pose.world()[1].translation, {3, 16});
    EXPECT_TRUE(std::ranges::equal(pose.recomputed_constraints(), std::array{first, second}));
    EXPECT_TRUE(std::ranges::find(pose.recomputed_bones(), bone) == pose.recomputed_bones().end());
    EXPECT_TRUE(std::ranges::find(pose.recomputed_bones(), tip) == pose.recomputed_bones().end());
}

TEST(Rig, TwoBoneReachControlsPreserveDefaultsAndMix) {
    Limb limb;
    ConstraintDefinition settings{ConstraintKind::two_bone, limb.upper, limb.lower, {}, {60, 0}};
    const auto id = add(limb.project, "IK", limb.root, settings);
    const auto verify = [&](double expected) {
        ASSERT_TRUE(limb.project.execute(UpdateRig{id, settings}));
        const auto compiled = compile_rig(limb.project, limb.root);
        ASSERT_TRUE(compiled);
        RigPose pose(*compiled);
        EXPECT_TRUE(pose.diagnostics().empty());
        near(pose.world()[1].local_to_world({20, 0}), {expected, 0});
        EXPECT_NEAR(std::hypot(pose.world()[1].linear.m01, pose.world()[1].linear.m11), 1, 1e-8);
    };
    verify(50);
    settings.stretch = true;
    verify(60);
    settings.mix = 0.5;
    verify(55);
    settings.stretch = false;
    settings.mix = 1;
    settings.position = {5, 0};
    verify(10);
    settings.compress = true;
    verify(5);
    settings.compress = false;
    settings.position = {50, 0};
    settings.softness = 10;
    verify(50 - 10 / std::numbers::e);
    settings.stretch = true;
    verify(50);
    settings.position = {50.001, 0};
    verify(50.001);
    settings.position = {49.999, 0};
    verify(49.999);
    settings.stretch = false;
    settings.position = {40, 0};
    verify(40);
    const auto revision = limb.project.revision();
    settings.softness = -1;
    EXPECT_FALSE(limb.project.execute(UpdateRig{id, settings}));
    EXPECT_EQ(limb.project.revision(), revision);

    const auto parent = add(limb.project, "Scaled parent", limb.root, BoneDefinition{}, {{2, 0, 0, 2}, {}});
    ASSERT_TRUE(limb.project.execute(ReparentObject{limb.upper, parent}));
    settings.position = {100, 0};
    settings.softness = 10;
    ASSERT_TRUE(limb.project.execute(UpdateRig{id, settings}));
    const auto compiled = compile_rig(limb.project, limb.root);
    ASSERT_TRUE(compiled);
    RigPose scaled(*compiled);
    const auto bones = (*compiled)->bones();
    const auto child = std::ranges::find_if(bones, [&](const auto& bone) { return bone.id == limb.lower; });
    ASSERT_NE(child, bones.end());
    near(scaled.world()[static_cast<std::size_t>(child - bones.begin())].local_to_world({20, 0}),
         {100 - 10 / std::numbers::e, 0});
}

TEST(Rig, BendMixAndUnsupportedTwoBoneAffine) {
    Limb fixture;
    ConstraintDefinition c{ConstraintKind::two_bone, fixture.upper, fixture.lower, {}, {34, 0}};
    const auto id = add(fixture.project, "IK", fixture.root, c);
    RigPose positive(compile_rig(fixture.project, fixture.root).value());
    EXPECT_GT(positive.world()[1].translation.y, 0);
    c.bend = -1;
    ASSERT_TRUE(fixture.project.execute(UpdateRig{id, c}));
    RigPose negative(compile_rig(fixture.project, fixture.root).value());
    EXPECT_LT(negative.world()[1].translation.y, 0);
    c.mix = 0.5;
    ASSERT_TRUE(fixture.project.execute(UpdateRig{id, c}));
    RigPose partial(compile_rig(fixture.project, fixture.root).value());
    EXPECT_GT(partial.world()[1].translation.y, negative.world()[1].translation.y);
    EXPECT_LT(partial.world()[1].translation.y, 0);
    ASSERT_TRUE(
        fixture.project.execute(UpdateTransform{fixture.upper, Transform2D::from_components({}, 0, {3, 1})}));
    RigPose unsupported(compile_rig(fixture.project, fixture.root).value());
    EXPECT_EQ(unsupported.diagnostics().size(), 1U);
}
TEST(Rig, OrderedTwoBoneAndTransformMix) {
    Limb limb;
    const auto follower = add(limb.project, "Follower", limb.root, BoneDefinition{});
    ConstraintDefinition ik{ConstraintKind::two_bone, limb.upper, limb.lower, {}, {20, 30}};
    ik.bend = 1;
    const auto ik_id = add(limb.project, "IK", limb.root, ik);
    ConstraintDefinition copy{ConstraintKind::transform, follower, {}, limb.lower};
    copy.order = 1;
    copy.mix = 0.5;
    add(limb.project, "Copy", limb.root, copy);
    const auto check = [&](Vector2 expected) {
        const auto compiled = compile_rig(limb.project, limb.root);
        ASSERT_TRUE(compiled);
        RigPose pose(*compiled);
        ASSERT_TRUE(pose.diagnostics().empty());
        near(pose.world()[1].translation, {0, 30});
        near(pose.world()[2].translation, expected);
    };
    // The 30-by-20 right triangle places the positive-bend elbow at (0, 30).
    // The writer must precede any constraint reading its resulting elbow.
    check({0, 15});
    const auto revision = limb.project.revision();
    ik.order = 2;
    EXPECT_FALSE(limb.project.execute(UpdateRig{ik_id, ik}));
    EXPECT_EQ(limb.project.revision(), revision);
    check({0, 15});
}

TEST(Rig, OrderedAimAndTransformMix) {
    Project project;
    const auto rig = add(project, "Rig", {}, SkeletonDefinition{});
    const auto aimed = add(project, "Aimed", rig, BoneDefinition{});
    const auto follower = add(project, "Follower", rig, BoneDefinition{});
    const auto guide = add(project, "Guide", rig, BoneDefinition{}, {{}, {0, 10}});
    ConstraintDefinition aim{ConstraintKind::aim, aimed, {}, guide};
    const auto aim_id = add(project, "Aim", rig, aim);
    ConstraintDefinition copy{ConstraintKind::transform, follower, {}, aimed};
    copy.order = 1;
    copy.mix = 0.5;
    add(project, "Copy", rig, copy);
    const auto check = [&] {
        const auto compiled = compile_rig(project, rig);
        ASSERT_TRUE(compiled);
        RigPose pose(*compiled);
        ASSERT_TRUE(pose.diagnostics().empty());
        near(pose.world()[0].linear * Vector2{1, 0}, {0, 1});
        // Half of the quarter turn from +X toward +Y is 45 degrees.
        near(pose.world()[1].linear * Vector2{1, 0},
             {std::sqrt(0.5), std::sqrt(0.5)});
    };
    check();
    const auto revision = project.revision();
    aim.order = 2;
    EXPECT_FALSE(project.execute(UpdateRig{aim_id, aim}));
    EXPECT_EQ(project.revision(), revision);
    check();
}

TEST(Rig, AimTransformOrderingAndDependencyRejection) {
    Limb fixture;
    const auto guide = add(fixture.project, "Guide", fixture.root, BoneDefinition{0},
                           Transform2D::from_components({8, 17}, radians(90)));
    ConstraintDefinition aim{ConstraintKind::aim, fixture.upper, {}, guide};
    const auto aim_id = add(fixture.project, "Aim", fixture.root, aim);
    RigPose aimed(compile_rig(fixture.project, fixture.root).value());
    near(aimed.world()[0].linear * Vector2{1, 0}, Vector2{8, 17} * (1 / std::hypot(8, 17)));
    ConstraintDefinition copy{ConstraintKind::transform, fixture.lower, {}, guide};
    copy.order = 1;
    const auto follower = add(fixture.project, "Follow", fixture.root, copy);
    RigPose pose(compile_rig(fixture.project, fixture.root).value());
    near(pose.world()[1].translation, {8, 17});
    near(pose.world()[1].linear * Vector2{1, 0}, {0, 1});
    const auto revision = fixture.project.revision();
    aim.target = fixture.lower;
    EXPECT_EQ(fixture.project.execute(UpdateRig{aim_id, aim}).error().code, ProjectErrorCode::cycle);
    EXPECT_EQ(fixture.project.revision(), revision);
    EXPECT_FALSE(fixture.project.execute(DeleteObject{guide}));
    const std::vector<ProjectCommand> remove{DeleteObject{follower}, DeleteObject{aim_id},
                                             DeleteObject{guide}};
    EXPECT_TRUE(fixture.project.execute(remove));
}
TEST(Rig, OrderedSlotsAndSkinFallback) {
    Project p;
    const auto root = add(p, "Skeleton", {}, SkeletonDefinition{});
    const auto bone = add(p, "Root", root, BoneDefinition{}, {{}, {40, 70}});
    const auto asset = p.execute(RegisterAsset{"part.png", {}})->created_assets.front();
    const auto a = add(p, "Front", bone, SlotDefinition{20, "normal"});
    const auto b = add(p, "Back", bone, SlotDefinition{10, "normal"});
    const auto back = add(p, "Back Image", b, RegionDefinition{}, {{}, {2, 5}}, asset);
    const auto front = add(p, "Front Image", a, RegionDefinition{}, {}, asset);
    const auto alt = add(p, "Alt Image", a, RegionDefinition{}, {}, asset);
    add(p, "Default", root, SkinDefinition{true, {{a, "normal", front}, {b, "normal", back}}});
    const auto skin = add(p, "Alt", root, SkinDefinition{false, {{a, "normal", alt}}});
    RigPose pose(compile_rig(p, root).value());
    ASSERT_EQ(pose.regions().size(), 2U);
    EXPECT_EQ(pose.regions()[0].id, back);
    near(pose.regions()[0].world.translation, {42, 75});
    EXPECT_EQ(pose.regions()[1].id, front);
    ASSERT_TRUE(pose.select_skin(skin));
    pose.evaluate();
    EXPECT_EQ(pose.regions()[0].id, back);
    EXPECT_EQ(pose.regions()[1].id, alt);
    ASSERT_TRUE(pose.override_slot(a, "unmapped"));
    pose.evaluate();
    EXPECT_EQ(pose.regions().size(), 1U);
    EXPECT_FALSE(p.execute(DeleteObject{front}));
}
} // namespace
} // namespace foundation
