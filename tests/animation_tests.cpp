#include <algorithm>
#include <array>
#include "foundation/animation.hpp"
#include "../editor/application/tree_key_state.hpp"
#include "../editor/application/row_notes.hpp"

#include <gtest/gtest.h>
#include <numbers>
#include <random>

namespace foundation {
namespace {

struct Fixture {
    Project project;
    ObjectId rig, bone, clip, left, right;
    Fixture() {
        AnimationDefinition motion{rig_transaction_ref(0), 48000, 24,
                                   std::pair<AnimationTick, AnimationTick>{0, 48000}};
        motion.tracks = {
            {rig_transaction_ref(1), AnimationChannel::translation_x, {{1, 0, 0.0}, {2, 48000, 20.0}}},
            {rig_transaction_ref(1),
             AnimationChannel::rotation,
             {{3, 0, 0.0}, {4, 48000, 4 * std::numbers::pi}}},
            {rig_transaction_ref(1), AnimationChannel::scale_x, {{5, 0, 1.0}, {6, 48000, -2.0}}},
        };
        motion.events = {{7, 0, "Start", {}}, {8, 24000, "Middle", true}, {9, 48000, "End", 42.0}};
        CharacterDefinition first{rig_transaction_ref(0), {}, {}};
        CharacterDefinition second = first;
        second.bones[rig_transaction_ref(1)] = {Transform2D{{}, {0, 50}}, 60};
        const std::vector<ProjectCommand> group{
            CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Pivot", rig_transaction_ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Clip", {}, {}, {}, motion}, CreateObject{"First", {}, {}, {}, first},
            CreateObject{"Second", {}, {}, {}, second}};
        const auto receipt = project.execute(group).value();
        rig = receipt.created_objects[0];
        bone = receipt.created_objects[1];
        clip = receipt.created_objects[2];
        left = receipt.created_objects[3];
        right = receipt.created_objects[4];
    }
};
TEST(Animation, HistoryRestoresEveryStateOfAClipExactly) {
    Fixture fixture;
    auto& project = fixture.project;
    std::vector<ObjectId> bones{fixture.bone};
    for (int i = 0; i < 5; ++i)
        bones.push_back(project.execute(CreateObject{"Bone", fixture.rig, {}, {}, BoneDefinition{}}).value().created_objects[0]);
    constexpr std::array channels{AnimationChannel::rotation, AnimationChannel::translation_x,
                                  AnimationChannel::translation_y, AnimationChannel::scale_x};
    std::mt19937 random(7);
    const auto pick = [&](std::size_t count) { return static_cast<std::size_t>(random() % count); };
    std::vector<ObjectRecord> states{*project.object(fixture.clip)};
    std::array<int, 8> applied{};
    for (int step = 0; step < 600; ++step) {
        auto next = states.back();
        auto& clip = std::get<AnimationDefinition>(next.rig);
        std::vector<ProjectCommand> commands;
        const auto kind = pick(8);
        switch (kind) {
        case 0: // A new track at any place.
        case 1: {
            AnimationTrack track{bones[pick(bones.size())], channels[pick(channels.size())], {}};
            if (std::ranges::any_of(clip.tracks, [&](const auto& other) {
                    return other.target == track.target && other.channel == track.channel; })) continue;
            for (std::size_t key = 0; key <= pick(6); ++key)
                track.keys.push_back({++clip.last_identity, static_cast<AnimationTick>(key * 1000), 1.0 + static_cast<double>(pick(9))});
            clip.tracks.insert(clip.tracks.begin() + static_cast<std::ptrdiff_t>(pick(clip.tracks.size() + 1)), std::move(track));
            break;
        }
        case 2: // Several tracks go at once.
            std::erase_if(clip.tracks, [&](const auto&) { return pick(4) == 0; });
            break;
        case 3: // Values change in several tracks.
            for (auto& track : clip.tracks)
                if (pick(2) == 0) track.keys[pick(track.keys.size())].value = 1.0 + static_cast<double>(pick(90));
            break;
        case 4: // A key goes and the rest moves up.
            for (auto& track : clip.tracks)
                if (track.keys.size() > 1 && pick(3) == 0)
                    track.keys.erase(track.keys.begin() + static_cast<std::ptrdiff_t>(pick(track.keys.size())));
            break;
        case 5: // The same tracks in another order.
            std::ranges::shuffle(clip.tracks, random);
            break;
        case 6: // Events, clip settings and the name.
            if (!clip.events.empty() && pick(2) == 0) clip.events.erase(clip.events.begin());
            clip.events.push_back({++clip.last_identity, 48000, "Event " + std::to_string(step), std::string("payload")});
            clip.frames_per_second = 12 + static_cast<unsigned>(pick(40));
            clip.loop = pick(2) == 0 ? std::nullopt : std::optional{std::pair<AnimationTick, AnimationTick>{0, 24000}};
            commands.push_back(RenameObject{fixture.clip, "Clip " + std::to_string(step)});
            break;
        default: // A bone moves in the same step.
            if (clip.tracks.empty()) continue;
            clip.tracks.front().keys.front().value = 1.0 + static_cast<double>(step);
            commands.push_back(UpdateTransform{bones[1], {{}, {static_cast<double>(step), 1}}});
        }
        commands.push_back(UpdateRig{fixture.clip, clip});
        const auto revision = project.revision();
        const auto edited = project.execute(commands);
        ASSERT_TRUE(edited) << kind << ": " << edited.error().detail;
        if (project.revision() == revision) continue;
        ++applied[kind];
        states.push_back(*project.object(fixture.clip));
    }
    for (std::size_t kind = 0; kind < applied.size(); ++kind) EXPECT_GT(applied[kind], 10) << kind;
    for (int round = 0; round < 2; ++round) {
        for (auto state = states.size() - 1; state > 0; --state) {
            ASSERT_TRUE(project.undo());
            ASSERT_EQ(*project.object(fixture.clip), states[state - 1]) << state;
        }
        for (std::size_t state = 1; state < states.size(); ++state) {
            ASSERT_TRUE(project.redo());
            ASSERT_EQ(*project.object(fixture.clip), states[state]) << state;
        }
    }
    EXPECT_TRUE(project.validate());
}

TEST(Animation, OneKeyEditKeepsOnlyThatKeyInTheHistory) {
    Fixture fixture;
    auto clip = std::get<AnimationDefinition>(fixture.project.object(fixture.clip)->rig);
    for (int key = 2; key < 5000; ++key)
        clip.tracks[1].keys.push_back({static_cast<std::uint64_t>(key + 100), key * 48000, static_cast<double>(key)});
    clip.duration = 5000 * 48000;
    clip.last_identity = 6000;
    ASSERT_TRUE(fixture.project.execute(UpdateRig{fixture.clip, clip}));
    const auto before = fixture.project.history_usage().estimated_bytes;
    ASSERT_TRUE(fixture.project.execute(EditAnimationKeys{fixture.clip,
        {{fixture.bone, AnimationChannel::rotation, 3, AnimationKey{3, 0, 0.5}}}}));
    EXPECT_LT(fixture.project.history_usage().estimated_bytes - before, 4096U);
    ASSERT_TRUE(fixture.project.undo());
    EXPECT_EQ(std::get<AnimationDefinition>(fixture.project.object(fixture.clip)->rig), clip);
}

TEST(Animation, SmoothHandlesEaseEndsAndPassThroughKeys) {
    const auto near = [](const std::array<double, 4>& actual, const std::array<double, 4>& expected) {
        for (std::size_t i = 0; i < 4; ++i) EXPECT_NEAR(actual[i], expected[i], 1e-12) << i;
    };
    AnimationTrack track{{}, AnimationChannel::translation_x, {{1, 0, 0.0}, {2, 100, 10.0}}};
    near(smooth_handles(track, 0), {1.0/3, 0, 2.0/3, 1});
    // An even run passes through the middle key at full speed.
    track.keys = {{1, 0, 0.0}, {2, 100, 10.0}, {3, 200, 20.0}};
    near(smooth_handles(track, 0), {1.0/3, 0, 2.0/3, 2.0/3});
    near(smooth_handles(track, 1), {1.0/3, 1.0/3, 2.0/3, 1});
    // The curve is level where the direction turns, for falling values too.
    track.keys = {{1, 0, 0.0}, {2, 100, 10.0}, {3, 200, -10.0}};
    near(smooth_handles(track, 0), {1.0/3, 0, 2.0/3, 1});
    near(smooth_handles(track, 1), {1.0/3, 0, 2.0/3, 1});
    // Uneven speeds meet without overshoot.
    track.keys = {{1, 0, 0.0}, {2, 100, 1.0}, {3, 200, 1000.0}};
    for (std::size_t key = 0; key < 2; ++key)
        for (const auto value : smooth_handles(track, key)) {
            EXPECT_GE(value, 0);
            EXPECT_LE(value, 1);
        }
    // Without a numeric change there is nothing to ease.
    track.keys = {{1, 0, 5.0}, {2, 100, 5.0}};
    EXPECT_EQ(smooth_handles(track, 0), AnimationKey{}.handles);
    EXPECT_EQ(smooth_handles(track, 1), AnimationKey{}.handles);
    track.keys = {{1, 0, std::string{"a"}}, {2, 100, std::string{"b"}}};
    EXPECT_EQ(smooth_handles(track, 0), AnimationKey{}.handles);
}
TEST(Animation, OppositeSideNamesFollowWordsAndKeepTheirCase) {
    using Names = std::vector<std::string>;
    EXPECT_EQ(opposite_side_names("Left arm"), Names{"Right arm"});
    EXPECT_EQ(opposite_side_names("hand_L"), Names{"hand_R"});
    EXPECT_EQ(opposite_side_names("r.foot"), Names{"l.foot"});
    EXPECT_EQ(opposite_side_names("armLeft2"), Names{"armRight2"});
    EXPECT_EQ(opposite_side_names("RIGHT LEG"), Names{"LEFT LEG"});
    EXPECT_EQ(opposite_side_names("front-thigh"), (Names{"rear-thigh", "back-thigh"}));
    EXPECT_EQ(opposite_side_names("Rear thigh"), Names{"Front thigh"});
    for (const auto* name : {"Torso", "Cleft", "Bright eye", "Leftover", "Lower arm", "Background", "HandL", ""})
        EXPECT_TRUE(opposite_side_names(name).empty()) << name;
}
TEST(Animation, SwappingSidesMovesKeysBetweenMatchingParts) {
    Project project;
    const auto root = rig_transaction_ref(0);
    const auto ids = project.execute(std::vector<ProjectCommand>{
        CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}}, CreateObject{"Torso", root, {}, {}, BoneDefinition{}},
        CreateObject{"Left arm", rig_transaction_ref(1), {}, {}, BoneDefinition{}},
        CreateObject{"Right arm", rig_transaction_ref(1), {}, {}, BoneDefinition{}},
        CreateObject{"Left ear", root, {}, {}, BoneDefinition{}},
        CreateObject{"Left leg", root, {}, {}, BoneDefinition{}}, CreateObject{"Right leg", root, {}, {}, BoneDefinition{}},
        CreateObject{"Right leg", root, {}, {}, BoneDefinition{}},
        CreateObject{"Left arm", rig_transaction_ref(2), {}, {}, SlotDefinition{}},
        CreateObject{"Other", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Right ear", rig_transaction_ref(9), {}, {}, BoneDefinition{}}}).value().created_objects;
    constexpr auto turn = AnimationChannel::rotation;
    const auto key = [](ObjectId target, AnimationChannel channel, double value) {
        return AnimationKeyEdit{target, channel, 1, AnimationKey{1, 0, value}};
    };
    const std::vector<AnimationKeyEdit> keys{key(ids[1], turn, 1), key(ids[2], turn, 2), key(ids[3], turn, 3),
        key(ids[4], turn, 4), key(ids[6], turn, 5), key(ids[7], turn, 6),
        {ids[8], AnimationChannel::attachment, 1, AnimationKey{1, 0, std::string{"hand"}}}};
    const auto swapped = swap_sides(project, ids[0], keys);
    ASSERT_EQ(swapped.keys.size(), 6u);
    const std::array expected{ids[1], ids[3], ids[2], ids[4], ids[6], ids[7]};
    for (std::size_t i = 0; i < expected.size(); ++i) {
        EXPECT_EQ(swapped.keys[i].target, expected[i]) << i;
        EXPECT_EQ(swapped.keys[i].value, keys[i].value) << i;
    }
    // An ear of another rig and one of two legs with the same name are no match.
    EXPECT_EQ(swapped.unmatched, (std::vector<ObjectId>{ids[4], ids[6], ids[7]}));
    EXPECT_EQ(swapped.skipped, 1u);
}
TEST(Animation, SmoothLoopKeepsAnEvenSpeedAcrossItsEnds) {
    constexpr auto smooth = Interpolation::bezier;
    // The last interval and the first one both rise by 10.
    AnimationTrack track{{1, 1}, AnimationChannel::translation_x,
                         {{1, 0, 0.0, smooth}, {2, 100, 10.0, smooth}, {3, 200, -10.0, smooth}, {4, 300, 0.0, smooth}}};
    const AnimationLoop loop{{0, 300}};
    EXPECT_EQ(smooth_handles(track, 0)[1], 0);
    EXPECT_NEAR(smooth_handles(track, 0, loop)[1], 1.0 / 3, 1e-12);
    EXPECT_NEAR(smooth_handles(track, 2, loop)[3], 2.0 / 3, 1e-12);
    // The turn in the middle stays level.
    EXPECT_NEAR(smooth_handles(track, 0, loop)[3], 1, 1e-12);

    AnimationDefinition clip;
    clip.duration = 300;
    // Keys that ease to a stop at both ends.
    for (auto& key : track.keys) key.handles = {1.0/3, 0, 2.0/3, 1};
    clip.tracks = {track};
    auto plan = smooth_loop(clip);
    EXPECT_EQ(plan.open, 0u);
    ASSERT_EQ(plan.edits.size(), 2u);
    // Only the outer handles change.
    EXPECT_EQ(plan.edits[0].value->handles[2], track.keys[0].handles[2]);
    EXPECT_EQ(plan.edits[1].value->handles[0], track.keys[2].handles[0]);
    for (const auto& edit : plan.edits)
        *std::ranges::find(clip.tracks[0].keys, edit.id, &AnimationKey::id) = *edit.value;
    EXPECT_TRUE(smooth_loop(clip).edits.empty());
    // Both sides of the seam have the same speed.
    const auto step = [&](AnimationTick a, AnimationTick b) {
        return *sample_animation_number(clip.tracks[0], b) - *sample_animation_number(clip.tracks[0], a);
    };
    EXPECT_NEAR(step(0, 1), step(299, 300), 1e-2);

    clip.tracks[0].keys.back().value = 5.0;
    plan = smooth_loop(clip);
    EXPECT_TRUE(plan.edits.empty());
    EXPECT_EQ(plan.open, 1u);
    // A wheel that turns once ends where it started.
    clip.tracks = {{{1, 1}, AnimationChannel::rotation,
                    {{1, 0, 0.0, smooth, {1.0/3, 0, 2.0/3, 1}}, {2, 300, 2 * std::numbers::pi, smooth, {1.0/3, 0, 2.0/3, 1}}}}};
    plan = smooth_loop(clip);
    ASSERT_EQ(plan.edits.size(), 1u);
    EXPECT_NEAR(plan.edits[0].value->handles[1], 1.0 / 3, 1e-12);
    EXPECT_NEAR(plan.edits[0].value->handles[3], 2.0 / 3, 1e-12);
    clip.tracks[0].keys[0].interpolation = clip.tracks[0].keys[1].interpolation = Interpolation::linear;
    EXPECT_TRUE(smooth_loop(clip).edits.empty());
}
TEST(Animation, PasteReplacesOccupiedFramesAndKeepsTheirIdentity) {
    const ObjectId bone{1, 1}, other{1, 2};
    constexpr auto x = AnimationChannel::translation_x;
    AnimationDefinition clip;
    clip.duration = 400;
    clip.tracks = {{bone, x, {{1, 0, 1.0}, {2, 100, 2.0}, {3, 300, 3.0}}}};
    const std::vector<AnimationKeyEdit> keys{{bone, x, 1, AnimationKey{1, 0, 9.0, Interpolation::bezier}},
                                             {bone, x, 2, AnimationKey{2, 100, 8.0}},
                                             {other, x, 5, AnimationKey{5, 0, 7.0}}};
    const auto plan = plan_key_paste(clip, keys, 300, 5);
    EXPECT_EQ(plan.replaced, 1u);
    EXPECT_EQ(plan.keys, (std::set<std::uint64_t>{3, 6, 7}));
    ASSERT_EQ(plan.edits.size(), 3u);
    EXPECT_EQ(*plan.edits[0].value, (AnimationKey{3, 300, 9.0, Interpolation::bezier}));
    EXPECT_EQ(*plan.edits[1].value, (AnimationKey{6, 400, 8.0}));
    EXPECT_EQ(plan.edits[2].target, other);
    // Pasting onto the same keys changes nothing but still reports them.
    const std::vector<AnimationKeyEdit> same{{bone, x, 1, clip.tracks[0].keys[0]}};
    const auto unchanged = plan_key_paste(clip, same, 0, 5);
    EXPECT_TRUE(unchanged.edits.empty());
    EXPECT_EQ(unchanged.keys, (std::set<std::uint64_t>{1}));
}
TEST(HierarchyRows, NotesTellRepeatedNamesApart) {
    using Notes = std::vector<std::string>;
    const auto notes = [](std::vector<ui::RowPath> paths) { return ui::duplicate_row_notes(paths); };
    // Only the odd one out gets a note.
    EXPECT_EQ(notes({{"Root", "Upper Arm", "Lower Arm"}, {"Root", "Upper Arm Back", "Lower Arm"}}), (Notes{"", "Back"}));
    EXPECT_EQ(notes({{"Root", "arm_left"}, {"Root", "arm_right"}}), (Notes{"left", "right"}));
    // No shared word leaves the names of the parents.
    EXPECT_EQ(notes({{"Root", "Head"}, {"Root", "Tail"}}), (Notes{"Head", "Tail"}));
    EXPECT_EQ(notes({{"A B"}, {"B A"}}), (Notes{"A B", "B A"}));
    // A parent that only one row has, and rows that nothing tells apart.
    EXPECT_EQ(notes({{"Root"}, {"Root", "Arm Back"}}), (Notes{"", "Arm Back"}));
    EXPECT_EQ(notes({{"Root", "Hand"}, {"Root", "Hand"}}), (Notes{"", ""}));
    EXPECT_EQ(notes({{"Root", "Hand"}, {"Root", "Hand"}, {"Root", "Hand Back"}}), (Notes{"", "", "Back"}));
    // Several splits add up.
    EXPECT_EQ(notes({{"Arm", "Thumb"}, {"Arm", "Index"}, {"Arm Back", "Thumb"}, {"Arm Back", "Index"}}),
              (Notes{"Thumb", "Index", "Back Thumb", "Back Index"}));
    EXPECT_EQ(notes({{"Root"}}), Notes{""});
    EXPECT_TRUE(notes({}).empty());
}
TEST(Animation, HierarchyKeyIndexFollowsAuthoredEditsAndHistory) {
    Fixture f;
    TreeKeyState state;
    const auto rebuild = [&] {
        const auto clip = compile_animation(f.project, f.clip).value();
        state.assign(&clip->clip());
    };
    rebuild();
    EXPECT_EQ(state.authored().at(f.bone).size(), 3U);
    EXPECT_EQ(state.at(0).at(f.bone).size(), 3U);
    EXPECT_TRUE(state.at(2000).empty());
    ASSERT_TRUE(f.project.execute(EditAnimationKeys{f.clip, {
        {f.bone, AnimationChannel::translation_x, 1, AnimationKey{1, 2000, 4.0}},
        {f.bone, AnimationChannel::rotation, 3, std::nullopt}
    }}));
    rebuild();
    EXPECT_EQ(state.at(2000).at(f.bone), TreeKeyState::Channels{AnimationChannel::translation_x});
    EXPECT_EQ(state.at(0).at(f.bone), TreeKeyState::Channels{AnimationChannel::scale_x});
    ASSERT_TRUE(f.project.undo());
    rebuild();
    EXPECT_EQ(state.at(0).at(f.bone).size(), 3U);
    ASSERT_TRUE(f.project.redo());
    rebuild();
    EXPECT_EQ(state.at(0).at(f.bone).size(), 1U);
    state.assign(nullptr);
    EXPECT_TRUE(state.authored().empty());
    EXPECT_TRUE(state.at(2000).empty());
}
TEST(Animation, InspectorConstraintPreviewUsesPoseWithoutChangingSetup) {
    Fixture fixture;
    ConstraintDefinition aim{ConstraintKind::aim, fixture.bone, {}, {}, {0, 100}};
    const auto result = fixture.project.execute(CreateObject{"Aim", fixture.rig, {}, {}, aim});
    ASSERT_TRUE(result);
    RigPose pose(compile_rig(fixture.project, fixture.rig).value());
    AnimationMixer mixer;
    ASSERT_TRUE(mixer.sample(pose, {}));
    const auto solved = pose.world().front();
    const auto revision = fixture.project.revision();
    const auto target = result->created_objects.front();
    const AnimationPreviewValue pending{target, AnimationChannel::constraint_mix, 0};
    ASSERT_TRUE(mixer.sample(pose, {}, nullptr, std::span{&pending, 1}));
    EXPECT_NE(pose.world().front(), solved);
    EXPECT_EQ(pose.world().front(), fixture.project.object(fixture.bone)->local);
    EXPECT_EQ(fixture.project.revision(), revision);
    EXPECT_EQ(std::get<ConstraintDefinition>(fixture.project.object(target)->rig), aim);
    ASSERT_TRUE(mixer.sample(pose, {}));
    EXPECT_EQ(pose.world().front(), solved);
    const auto clip_before = fixture.project.object(fixture.clip);
    const auto invalid = fixture.project.execute(EditAnimationKeys{fixture.clip, {
        {target, AnimationChannel::constraint_mix, 10, AnimationKey{10, 2000, 0.25}},
        {target, AnimationChannel::constraint_translation, 11, AnimationKey{11, 2000, 0.5}}
    }});
    EXPECT_FALSE(invalid);
    EXPECT_EQ(fixture.project.revision(), revision);
    EXPECT_EQ(fixture.project.object(fixture.clip), clip_before);
}
TEST(Animation, CurvesAndFrameConversion) {
    EXPECT_EQ(animation_time(0.5, 24), 1000);
    EXPECT_EQ(animation_time(1.0 / 4000, 24), 1);
    EXPECT_FALSE(animation_time(1, 0));
    AnimationTrack track{{1, 1}, AnimationChannel::rotation, {{1, 0, 0.0}, {2, 100, 100.0}}};
    EXPECT_FALSE(sample_animation_number(track, -1));
    EXPECT_EQ(sample_animation_number(track, 50), 50);
    track.keys.front().interpolation = Interpolation::stepped;
    EXPECT_EQ(sample_animation_number(track, 99), 0);
    EXPECT_EQ(sample_animation_number(track, 100), 100);
    track.keys.front().interpolation = Interpolation::bezier;
    track.keys.front().handles = {0, 3, 1, 3};
    EXPECT_GT(*sample_animation_number(track, 50), 100);
    EXPECT_EQ(sample_animation_number(track, 1000), 100);
}
TEST(Animation, SharedClipPreservesCharacterSetupAndSupportsLayering) {
    Fixture fixture;
    CharacterRigCache cache;
    const auto first = cache.resolve(fixture.project, fixture.left).value();
    const auto second = cache.resolve(fixture.project, fixture.right).value();
    const auto clip = compile_animation(fixture.project, fixture.clip).value();
    const auto source_revision = fixture.project.revision();
    RigPose one(first.definition), other(second.definition);
    AnimationMixer mixer;
    const AnimationLayer a{clip.get(), 6000};
    const AnimationLayer b{clip.get(), 24000};
    ASSERT_TRUE(mixer.sample(one, std::span{&a, 1U}));
    ASSERT_TRUE(mixer.sample(other, std::span{&b, 1U}));
    EXPECT_DOUBLE_EQ(one.world()[0].translation.x, 2.5);
    EXPECT_DOUBLE_EQ(other.world()[0].translation.x, 10);
    EXPECT_DOUBLE_EQ(other.world()[0].translation.y, 50);
    EXPECT_NEAR(one.world()[0].linear.m01, -1, 1e-12);
    EXPECT_NEAR(other.world()[0].linear.m00, -0.5, 1e-12);
    const std::array layers{b, AnimationLayer{clip.get(), 48000, 0.5, AnimationBlend::additive}};
    EXPECT_TRUE(mixer.sample(other, layers));
    EXPECT_DOUBLE_EQ(other.world()[0].translation.x, 20);
    EXPECT_TRUE(mixer.sample(other, layers));
    EXPECT_DOUBLE_EQ(other.world()[0].translation.x, 20);
    EXPECT_EQ(fixture.project.revision(), source_revision);
    EXPECT_TRUE(mixer.sample(other, {}));
    EXPECT_DOUBLE_EQ(other.world()[0].translation.y, 50);
    EXPECT_DOUBLE_EQ(other.world()[0].translation.x, 0);
}
TEST(Animation, KeyTransactionAndIncompatibleRigEdits) {
    Fixture fixture;
    const auto baseline = fixture.project.revision();
    const EditAnimationKeys colliding{
        fixture.clip, {{fixture.bone, AnimationChannel::translation_x, 10, AnimationKey{10, 48000, 4.0}}}};
    EXPECT_FALSE(fixture.project.execute(colliding));
    EXPECT_EQ(fixture.project.revision(), baseline);
    EXPECT_FALSE(fixture.project.execute(DeleteObject{fixture.bone}));
    ASSERT_TRUE(fixture.project.execute(EditAnimationKeys{
        fixture.clip, {{fixture.bone, AnimationChannel::translation_x, 2, AnimationKey{2, 12000, 4.0}}}}));
    EXPECT_EQ(compile_animation(fixture.project, fixture.clip).value()->key_times()[1], 12000);
    ASSERT_TRUE(fixture.project.undo());
    EXPECT_EQ(compile_animation(fixture.project, fixture.clip).value()->key_times().size(), 2U);
    ASSERT_TRUE(fixture.project.redo());
    EXPECT_EQ(compile_animation(fixture.project, fixture.clip).value()->key_times()[1], 12000);
    const auto copy = fixture.project.execute(DuplicateAnimation{fixture.clip, "Independent clip"}).value();
    const auto duplicate = copy.created_objects.front();
    ASSERT_TRUE(fixture.project.execute(EditAnimationKeys{
        duplicate, {{fixture.bone, AnimationChannel::translation_x, 2, AnimationKey{2, 14000, 77.0}}}}));
    const auto original_clip = compile_animation(fixture.project, fixture.clip).value();
    const auto duplicate_clip = compile_animation(fixture.project, duplicate).value();
    EXPECT_EQ(original_clip->clip().tracks.front().keys.back().time, 12000);
    EXPECT_EQ(duplicate_clip->clip().tracks.front().keys.back().time, 14000);
    EXPECT_NE(copy.created_objects.front(), fixture.clip);
    ASSERT_TRUE(fixture.project.execute(MakeUnique{fixture.right, "Independent rig"}));
    CharacterRigCache cache;
    const auto resolved = cache.resolve(fixture.project, fixture.right).value();
    RigPose pose(resolved.definition);
    const auto clip = compile_animation(fixture.project, fixture.clip).value();
    const AnimationLayer layer{clip.get(), 0};
    AnimationMixer mixer;
    EXPECT_FALSE(mixer.sample(pose, std::span{&layer, 1U}));
}
TEST(Animation, DiscreteAttachmentsAndContinuousTint) {
    Project project;
    const auto first = project.execute(RegisterAsset{"first.png", {}}).value().created_assets.front();
    const auto second = project.execute(RegisterAsset{"second.png", {}}).value().created_assets.front();
    AnimationDefinition animation{rig_transaction_ref(0), 48000, 24};
    animation.tracks = {
        {rig_transaction_ref(2),
         AnimationChannel::attachment,
         {{1, 0, std::string{"first"}, Interpolation::stepped},
          {2, 24000, std::string{"second"}, Interpolation::stepped}}},
        {rig_transaction_ref(2), AnimationChannel::tint_a, {{3, 0, 1.0}, {4, 48000, 0.0}}},
    };
    const std::vector<ProjectCommand> edits{
        CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Bone", rig_transaction_ref(0), {}, {}, BoneDefinition{}},
        CreateObject{"Slot", rig_transaction_ref(1), {}, {}, SlotDefinition{0, "first"}},
        CreateObject{"First", rig_transaction_ref(2), {}, first, RegionDefinition{}},
        CreateObject{"Second", rig_transaction_ref(2), {}, second, RegionDefinition{}},
        CreateObject{"Skin",
                     rig_transaction_ref(0),
                     {},
                     {},
                     SkinDefinition{true,
                                    {{rig_transaction_ref(2), "first", rig_transaction_ref(3)},
                                     {rig_transaction_ref(2), "second", rig_transaction_ref(4)}}}},
        CreateObject{"Clip", {}, {}, {}, animation},
    };
    const auto result = project.execute(edits);
    ASSERT_TRUE(result);
    const auto clip = compile_animation(project, result->created_objects.back()).value();
    RigPose pose(compile_rig(project, result->created_objects.front()).value());
    AnimationMixer mixer;
    const AnimationLayer layer{clip.get(), 24000};
    ASSERT_TRUE(mixer.sample(pose, std::span{&layer, 1U}));
    ASSERT_EQ(pose.regions().size(), 1U);
    EXPECT_EQ(pose.regions().front().asset, second);
    EXPECT_DOUBLE_EQ(pose.regions().front().material.tint[3], 0.5);
    ASSERT_TRUE(mixer.sample(pose, {}));
    EXPECT_EQ(pose.regions().front().asset, first);
    EXPECT_DOUBLE_EQ(pose.regions().front().material.tint[3], 1);
}
TEST(Animation, KeyIdentityIsRetiredAcrossUndo) {
    Fixture fixture;
    const auto first = fixture.project.animation_key_watermark(fixture.clip);
    const EditAnimationKeys add{
        fixture.clip,
        {{fixture.bone, AnimationChannel::translation_x, first + 1, AnimationKey{first + 1, 12000, 0.0}}}};
    ASSERT_TRUE(fixture.project.execute(add));
    ASSERT_TRUE(fixture.project.undo());
    EXPECT_EQ(fixture.project.animation_key_watermark(fixture.clip), first + 1);
    EXPECT_FALSE(fixture.project.execute(add));
    ASSERT_TRUE(fixture.project.redo());
    ASSERT_TRUE(fixture.project.execute(
        EditAnimationKeys{fixture.clip, {{fixture.bone, AnimationChannel::translation_x, first + 1, {}}}}));
    EXPECT_FALSE(fixture.project.execute(add));
}

TEST(Animation, PlaybackMarkersLoopReverseAndIndependentClocks) {
    Fixture fixture;
    const auto clip = compile_animation(fixture.project, fixture.clip).value();
    AnimationPlayback first, second;
    first.bind(clip);
    second.bind(clip);
    first.repeat(true);
    first.play();
    std::vector<AnimationEvent> events;
    ASSERT_TRUE(first.advance(48000, events));
    ASSERT_EQ(events.size(), 2U);
    EXPECT_EQ(events.back().name, "End");
    ASSERT_TRUE(first.advance(1, events));
    ASSERT_EQ(events.size(), 1U);
    EXPECT_EQ(events[0].name, "Start");
    EXPECT_EQ(first.time(), 1);
    EXPECT_EQ(second.time(), 0);
    second.seek(48000);
    second.play(true);
    ASSERT_TRUE(second.advance(24000, events));
    ASSERT_EQ(events.size(), 1U);
    EXPECT_EQ(events[0].name, "Middle");
    ASSERT_TRUE(second.advance(24000, events));
    ASSERT_EQ(events.size(), 1U);
    EXPECT_EQ(events[0].name, "Start");
    ASSERT_TRUE(second.advance(24000, events));
    EXPECT_TRUE(events.empty());
    first.seek(0);
    EXPECT_FALSE(first.advance(200000, events, 2));
    EXPECT_EQ(events.size(), 2U);
    EXPECT_EQ(first.time(), 8000);
}

TEST(Animation, LoopSmoothingSaysWhyAChannelStaysOpen) {
    AnimationDefinition clip{{}, 48};
    const auto track = [](std::vector<AnimationKey> keys) { return AnimationTrack{{}, AnimationChannel::translation_x, std::move(keys)}; };
    const auto key = [](std::uint64_t id, AnimationTick time, double value, Interpolation kind) {
        AnimationKey result{id, time, value};
        result.interpolation = kind;
        return result;
    };
    using enum Interpolation;
    clip.tracks = {track({key(1, 0, 0, linear), key(2, 24, 5, bezier), key(3, 48, 0, bezier)}),
                   track({key(4, 0, 0, bezier), key(5, 24, 5, bezier)}),
                   track({key(6, 0, 0, bezier), key(7, 48, 5, bezier)}),
                   track({key(8, 0, 0, linear), key(9, 48, 0, linear)})};
    const auto result = smooth_loop(clip);
    EXPECT_EQ(result.linear, 1U);
    EXPECT_EQ(result.missing, 1U);
    EXPECT_EQ(result.open, 1U);
}

TEST(Animation, MirroredKeysReflectThePoseLeftToRight) {
    Project project;
    const auto ref = rig_transaction_ref;
    ConstraintDefinition reach{.kind = ConstraintKind::two_bone, .bone = ref(3), .child = ref(4), .position = {-30, 10}};
    auto other = reach;
    other.bone = ref(5);
    other.child = ref(6);
    other.position = {34, 10};
    const auto made = project.execute(std::vector<ProjectCommand>{
        CreateObject{"Rig", {}, Transform2D{{}, {100, 50}}, {}, SkeletonDefinition{}},
        CreateObject{"Hip", ref(0), {}, {}, BoneDefinition{10}},
        CreateObject{"Spine", ref(1), Transform2D::from_components({0, 5}, std::numbers::pi / 2), {}, BoneDefinition{40}},
        CreateObject{"Arm L", ref(2), Transform2D::from_components({40, 8}, 2), {}, BoneDefinition{20}},
        CreateObject{"Hand L", ref(3), {{}, {20, 0}}, {}, BoneDefinition{10}},
        CreateObject{"Arm R", ref(2), Transform2D::from_components({40, -8}, -2), {}, BoneDefinition{20}},
        CreateObject{"Hand R", ref(5), {{}, {20, 0}}, {}, BoneDefinition{10}},
        CreateObject{"Reach L", ref(0), {}, {}, reach}, CreateObject{"Reach R", ref(0), {}, {}, other},
        CreateObject{"Tail L", ref(1), {}, {}, BoneDefinition{10}}});
    ASSERT_TRUE(made) << made.error().detail;
    const auto& ids = made->created_objects;
    using enum AnimationChannel;
    std::uint64_t next = 0;
    const auto key = [&](std::size_t object, AnimationChannel channel, double value) {
        return AnimationKeyEdit{ids[object], channel, ++next, AnimationKey{next, 10, value}};
    };
    const std::vector<AnimationKeyEdit> keys{
        key(3, rotation, 0.3), key(3, translation_x, 1), key(3, translation_y, 2), key(3, scale_x, 1.5), key(3, shear_x, 0.1),
        key(1, translation_x, 4), key(1, translation_y, 6), key(2, rotation, -0.2), key(1, scale_y, 1),
        key(7, constraint_x, -25), key(7, constraint_y, 12), key(7, ik_bend, 1), key(9, rotation, 0.7)};
    const auto mirrored = swap_sides(project, ids[0], keys, SideValues::mirror);
    ASSERT_EQ(mirrored.keys.size(), keys.size());
    const auto value = [&](std::size_t index) { return std::get<double>(mirrored.keys[index].value->value); };
    EXPECT_EQ(mirrored.keys[0].target, ids[5]);
    EXPECT_DOUBLE_EQ(value(0), -0.3);
    EXPECT_NEAR(value(1), 1, 1e-12);
    EXPECT_NEAR(value(2), -2, 1e-12);
    EXPECT_EQ(value(3), 1.5);
    EXPECT_EQ(value(4), -0.1);
    // Parts without a side lean and move the other way.
    EXPECT_EQ(mirrored.keys[7].target, ids[2]);
    EXPECT_EQ(value(7), 0.2);
    EXPECT_NEAR(value(6), 6, 1e-12);
    // The setup targets lie at -30 and 34, so 5 to the right of one is 5 to the left of the other.
    EXPECT_EQ(mirrored.keys[9].target, ids[8]);
    EXPECT_EQ(value(9), 29);
    EXPECT_EQ(value(10), 12);
    EXPECT_EQ(value(11), -1);
    // A part without its counterpart stays as it is.
    EXPECT_EQ(value(12), 0.7);
    EXPECT_EQ(mirrored.unmatched, std::vector<ObjectId>{ids[9]});
    // Twice gives the first pose again.
    const auto back = swap_sides(project, ids[0], std::vector(mirrored.keys.begin(), mirrored.keys.begin() + 5), SideValues::mirror);
    for (std::size_t i = 0; i < 5; ++i) {
        EXPECT_EQ(back.keys[i].target, keys[i].target);
        EXPECT_NEAR(std::get<double>(back.keys[i].value->value), std::get<double>(keys[i].value->value), 1e-12);
    }
}

TEST(AnimationReduction, FindsTheKeysBehindABakedCurve) {
    const auto always = [](const AnimationKey&) { return true; };
    const auto never = [](const AnimationKey&) { return false; };
    constexpr AnimationTick frame = animation_ticks_per_second / 24;
    AnimationTrack sparse{{1, 1}, AnimationChannel::rotation, {}};
    std::uint64_t id = 0;
    for (const auto& [at, value] : std::vector<std::pair<int, double>>{{0, 0}, {10, 40}, {20, -10}, {30, -30}, {40, 0}})
        sparse.keys.push_back({++id, at * frame, value, Interpolation::bezier});
    for (std::size_t i = 0; i < sparse.keys.size(); ++i) sparse.keys[i].handles = smooth_handles(sparse, i);
    AnimationTrack baked{sparse.target, sparse.channel, {}};
    for (int at = 0; at <= 40; ++at)
        baked.keys.push_back({++id, at * frame, *sample_animation_number(sparse, at * frame), Interpolation::linear});
    const auto far = [&](const AnimationTrack& a, const AnimationTrack& b) {
        double distance = 0;
        for (AnimationTick time = 0; time <= 40 * frame; time += frame / 4)
            distance = std::max(distance, std::abs(*sample_animation_number(a, time) - *sample_animation_number(b, time)));
        return distance;
    };
    const auto reduced = reduce_keys(baked, 0.3, frame, always, never);
    EXPECT_LE(reduced.keys.size(), 7u);
    EXPECT_LE(far(reduced, baked), 0.31);
    EXPECT_EQ(reduced.keys.front().id, baked.keys.front().id);
    EXPECT_EQ(reduced.keys.back(), baked.keys.back());
    // Clean curves stay as they are, and a second pass finds nothing more.
    EXPECT_EQ(reduce_keys(sparse, 0.3, frame, always, never), sparse);
    EXPECT_EQ(reduce_keys(reduced, 1e-9, frame, always, never), reduced);
    // A pose that the animator holds on to stays, and so do keys of someone else.
    const auto kept = reduce_keys(baked, 0.3, frame, always, [&](const AnimationKey& key) { return key.time == 15 * frame; });
    EXPECT_TRUE(std::ranges::contains(kept.keys, 15 * frame, &AnimationKey::time));
    EXPECT_EQ(reduce_keys(baked, 0.3, frame, never, never), baked);
}
TEST(AnimationReduction, KeepsAFallAndASwitch) {
    const auto always = [](const AnimationKey&) { return true; };
    const auto never = [](const AnimationKey&) { return false; };
    constexpr AnimationTick frame = animation_ticks_per_second / 24;
    // Rise and fall with a key on every second frame become two curves that meet level at the top.
    AnimationTrack jump{{1, 1}, AnimationChannel::translation_y, {}};
    for (int at = 0; at <= 16; at += 2) {
        const auto x = (at - 8) / 8.0;
        jump.keys.push_back({static_cast<std::uint64_t>(at + 1), at * frame, 90 * (1 - x * x), Interpolation::linear});
    }
    const auto keep_top = [&](const AnimationKey& key) { return key.time == 8 * frame; };
    const auto fall = reduce_keys(jump, 1.5, frame, always, keep_top);
    ASSERT_EQ(fall.keys.size(), 3u);
    EXPECT_NEAR(*sample_animation_number(fall, 4 * frame), 67.5, 1.5);

    AnimationTrack look{{1, 1}, AnimationChannel::attachment, {
        {1, 0, std::string("open"), Interpolation::stepped}, {2, 5 * frame, std::string("open"), Interpolation::stepped},
        {3, 8 * frame, std::string("shut"), Interpolation::stepped}, {4, 9 * frame, std::string("open"), Interpolation::stepped}}};
    const auto switched = reduce_keys(look, 1e9, frame, always, never);
    ASSERT_EQ(switched.keys.size(), 3u);
    EXPECT_EQ(switched.keys[1].id, 3u);
}
TEST(AnimationReduction, KeepsTheMovementOfAWholeClipWithinTheLimit) {
    constexpr AnimationTick frame = animation_ticks_per_second / 24;
    Project project;
    const auto arm = Transform2D::from_components({50, 0}, 0, {1, 1});
    const auto made = project.execute(std::array<ProjectCommand, 3>{
        CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Upper", rig_transaction_ref(0), {}, {}, BoneDefinition{.length = 50}},
        CreateObject{"Lower", rig_transaction_ref(1), arm, {}, BoneDefinition{.length = 50}}});
    ASSERT_TRUE(made);
    AnimationDefinition clip{made->created_objects[0], 48 * frame, 24};
    clip.loop = std::pair{12 * frame, 36 * frame};
    std::uint64_t id = 0;
    for (const auto bone : {made->created_objects[1], made->created_objects[2]}) {
        AnimationTrack track{bone, AnimationChannel::rotation, {}};
        for (int at = 0; at <= 48; ++at) track.keys.push_back({++id, at * frame, std::sin(at / 48.0 * 6.283185307179586), Interpolation::linear});
        clip.tracks.push_back(std::move(track));
    }
    const auto always = [](const AnimationKey&) { return true; };
    const auto never = [](const AnimationKey&) { return false; };
    const auto suggested = suggested_key_movement(project, clip.rig);
    ASSERT_TRUE(suggested);
    EXPECT_NEAR(*suggested, 0.5, 1e-9);
    const auto revision = project.revision();
    const auto reduced = reduce_clip_keys(project, clip, *suggested, always, never);
    ASSERT_TRUE(reduced);
    EXPECT_EQ(reduced->before, 98u);
    EXPECT_LT(reduced->after, 30u);
    EXPECT_GT(reduced->largest_change, 0);
    EXPECT_LE(reduced->largest_change, 0.5);
    for (const auto& track : reduced->clip.tracks) {
        EXPECT_TRUE(std::ranges::contains(track.keys, 12 * frame, &AnimationKey::time));
        EXPECT_TRUE(std::ranges::contains(track.keys, 36 * frame, &AnimationKey::time));
    }
    // More room needs no more keys, and keys of someone else stay.
    const auto rough = reduce_clip_keys(project, clip, 5, always, never);
    ASSERT_TRUE(rough);
    EXPECT_LE(rough->after, reduced->after);
    const auto upper = reduce_clip_keys(project, clip, 0.5, [](const AnimationKey& key) { return key.id <= 49; }, never);
    ASSERT_TRUE(upper);
    EXPECT_LT(upper->clip.tracks[0].keys.size(), 49u);
    EXPECT_EQ(upper->clip.tracks[1], clip.tracks[1]);
    EXPECT_FALSE(reduce_clip_keys(project, clip, 0, always, never));
    int asked = 0;
    EXPECT_FALSE(reduce_clip_keys(project, clip, 0.5, always, never, [&] { return ++asked == 2; }));
    EXPECT_EQ(asked, 2);
    EXPECT_EQ(project.revision(), revision);
    // The edits turn one version into the other as one step.
    const auto added = project.execute(CreateObject{"Clip", {}, {}, {}, clip});
    ASSERT_TRUE(added);
    ASSERT_TRUE(project.execute(EditAnimationKeys{added->created_objects[0], key_changes(clip, reduced->clip)}));
    EXPECT_EQ(std::get<AnimationDefinition>(project.object(added->created_objects[0])->rig).tracks, reduced->clip.tracks);
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(std::get<AnimationDefinition>(project.object(added->created_objects[0])->rig).tracks, clip.tracks);
}

} // namespace
} // namespace foundation
