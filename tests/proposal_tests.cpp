#include "foundation/project_format.hpp"
#include "foundation/proposals.hpp"

#include <gtest/gtest.h>

namespace foundation {
namespace {

struct Rig {
    Project project;
    ObjectId skeleton, arm, hand, clip;
};

void build(Rig& rig) {
    auto& project = rig.project;
    const auto made = project.execute(std::array<ProjectCommand, 3>{
        CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Arm", rig_transaction_ref(0), {}, {}, BoneDefinition{48}},
        CreateObject{"Hand", rig_transaction_ref(1), {}, {}, BoneDefinition{20}}});
    ASSERT_TRUE(made);
    rig.skeleton = made->created_objects[0];
    rig.arm = made->created_objects[1];
    rig.hand = made->created_objects[2];
    AnimationDefinition clip{rig.skeleton, 48'000};
    clip.tracks = {{rig.arm, AnimationChannel::rotation, {{1, 0, 0.0}, {2, 24'000, 0.5}}},
                   {rig.hand, AnimationChannel::rotation, {{3, 0, 0.0}}}};
    clip.last_identity = 3;
    const auto walk = project.execute(CreateObject{"Walk", {}, {}, {}, clip});
    ASSERT_TRUE(walk);
    rig.clip = walk->created_objects[0];
}

ProposalRequest request(std::string title, std::vector<ProjectCommand> commands) {
    return {std::move(title), "Test", {}, std::move(commands)};
}

TEST(Proposals, ApplyIsOneNamedUndoStepAndNothingChangesBefore) {
    Rig rig;
    build(rig);
    auto& project = rig.project;
    const auto before = ProjectFormat::encode(project).value();
    const auto revision = project.revision();
    const auto history = project.history_usage().undo_entries;
    ProposalList list;
    const auto id = list.add(project, request("Rename the arm and add a finger",
        {RenameObject{rig.arm, "Upper Arm"}, CreateObject{"Finger", rig.hand, {}, {}, BoneDefinition{6}}}));
    ASSERT_TRUE(id);
    EXPECT_EQ(project.revision(), revision);
    EXPECT_EQ(ProjectFormat::encode(project).value(), before);

    const auto preview = list.preview(project, *id);
    ASSERT_TRUE(preview);
    EXPECT_EQ(ProjectFormat::encode(project).value(), before);
    EXPECT_EQ(preview->project->object(rig.arm)->name, "Upper Arm");
    ASSERT_EQ(preview->created.size(), 1U);
    EXPECT_EQ(preview->project->object(preview->created[0])->name, "Finger");
    // The copy only shows the result. Neither an edit nor its history can change it.
    EXPECT_EQ(preview->project->execute(RenameObject{rig.arm, "Lost"}).error().code, ProjectErrorCode::read_only);
    EXPECT_EQ(preview->project->undo().error().code, ProjectErrorCode::read_only);

    const auto applied = list.apply(project, *id);
    ASSERT_TRUE(applied);
    ASSERT_EQ(applied->created_objects.size(), 1U);
    EXPECT_EQ(project.object(applied->created_objects[0])->name, "Finger");
    EXPECT_EQ(project.history_usage().undo_entries, history + 1);
    EXPECT_EQ(project.undo_description(), "Rename the arm and add a finger");
    EXPECT_TRUE(list.items().empty());
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(project.object(rig.arm)->name, "Arm");
    EXPECT_EQ(project.children(rig.hand).size(), 0U);
    EXPECT_EQ(project.redo_description(), "Rename the arm and add a finger");
}

TEST(Proposals, StaleOnesAreRefusedAlsoAfterUndo) {
    Rig rig;
    build(rig);
    auto& project = rig.project;
    ProposalList list;
    const auto first = list.add(project, request("Rename", {RenameObject{rig.arm, "Upper Arm"}}));
    const auto second = list.add(project, request("Rename the hand", {RenameObject{rig.hand, "Palm"}}));
    ASSERT_TRUE(first && second);
    ASSERT_TRUE(list.apply(project, *first));
    const auto revision = project.revision();
    EXPECT_FALSE(ProposalList::current(project, *list.find(*second)));
    EXPECT_EQ(list.apply(project, *second).error().code, ProjectErrorCode::stale_revision);
    EXPECT_EQ(list.preview(project, *second).error().code, ProjectErrorCode::stale_revision);
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(list.apply(project, *second).error().code, ProjectErrorCode::stale_revision);
    EXPECT_EQ(project.revision(), revision + 1);
    EXPECT_EQ(list.items().size(), 1U);
    EXPECT_TRUE(list.discard(*second));
    EXPECT_FALSE(list.discard(*second));
    EXPECT_EQ(list.apply(project, *second).error().code, ProjectErrorCode::invalid_id);
}

TEST(Proposals, ListsDeletedObjectsFirstAndTheTargetsOfChangedKeys) {
    Rig rig;
    build(rig);
    auto& project = rig.project;
    ProposalList list;
    auto clip = std::get<AnimationDefinition>(project.object(rig.clip)->rig);
    clip.tracks[0].keys[1].value = 0.25;
    const auto keys = list.add(project, request("Swing less", {UpdateRig{rig.clip, clip}}));
    ASSERT_TRUE(keys);
    EXPECT_EQ(list.find(*keys)->changes, (std::vector<ProposalChange>{
        {rig.clip, "Walk", ProposalEffect::modified}, {rig.arm, "Arm", ProposalEffect::keys}}));
    const auto removal = list.add(project, request("Remove the walk",
        {RenameObject{rig.arm, "Upper Arm"}, DeleteObject{rig.clip}}));
    ASSERT_TRUE(removal);
    EXPECT_EQ(list.find(*removal)->changes, (std::vector<ProposalChange>{
        {rig.clip, "Walk", ProposalEffect::deleted}, {rig.arm, "Upper Arm", ProposalEffect::modified}}));
}

TEST(Proposals, RefusesWhatCannotBeAppliedOrChangesNothing) {
    Rig rig;
    build(rig);
    auto& project = rig.project;
    ProposalList list;
    EXPECT_EQ(list.add(project, request("  ", {RenameObject{rig.arm, "A"}})).error().code, ProjectErrorCode::invalid_name);
    EXPECT_EQ(list.add(project, request("Empty", {})).error().code, ProjectErrorCode::empty_transaction);
    EXPECT_EQ(list.add(project, request("Same", {RenameObject{rig.arm, "Arm"}})).error().code,
              ProjectErrorCode::empty_transaction);
    EXPECT_FALSE(list.add(project, request("Missing", {RenameObject{ObjectId{9, 9}, "A"}})));
    EXPECT_TRUE(list.items().empty());
    for (std::size_t i = 0; i < ProposalList::max_proposals; ++i)
        ASSERT_TRUE(list.add(project, request("Rename", {RenameObject{rig.arm, "Arm " + std::to_string(i)}})));
    EXPECT_EQ(list.add(project, request("Rename", {RenameObject{rig.arm, "B"}})).error().code, ProjectErrorCode::exhausted);
}

} // namespace
} // namespace foundation
