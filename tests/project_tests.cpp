#include "foundation/project.hpp"
#include <gtest/gtest.h>

namespace foundation {
namespace {

ObjectId add(Project& project, std::string name, ObjectId parent = {}, Transform2D local = {}) {
    return project.execute(CreateObject{std::move(name), parent, local}).value().created_objects.at(0);
}

TEST(Project, IdentityAndSubtreeUndo) {
    Project project;
    const auto root = add(project, "Root");
    const auto child = add(project, "Child", root);
    ASSERT_TRUE(project.execute(RenameObject{child, "Renamed"}));
    EXPECT_EQ(project.object(child)->id, child);
    const auto snapshot = project.runtime_snapshot().value();
    const auto handle = snapshot.handle(1);
    EXPECT_EQ(snapshot.resolve(handle)->id, child);
    ASSERT_TRUE(project.execute(DeleteObject{root}));
    EXPECT_FALSE(project.object(root));
    EXPECT_FALSE(project.object(child));
    EXPECT_FALSE(project.runtime_snapshot()->resolve(handle));
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(project.children(root), (std::vector{child}));
    EXPECT_EQ(project.object(child)->name, "Renamed");
    ASSERT_TRUE(project.redo());
    EXPECT_NE(add(project, "New"), root);
    EXPECT_FALSE(project.object(child));
}

TEST(Project, AtomicGroupAndOptimisticContext) {
    Project project;
    EXPECT_TRUE(project.undo_description().empty());
    EXPECT_TRUE(project.redo_description().empty());
    const auto id = add(project, "Original");
    EXPECT_EQ(project.undo_description(), "Create Object");
    const auto revision = project.revision();
    const auto usage = project.history_usage();
    const auto context = EditContext{project.id(), revision};
    const std::vector<ProjectCommand> broken{RenameObject{id, "Lost"}, ReparentObject{id, id}};
    const auto failure = project.execute(broken, context);
    ASSERT_FALSE(failure);
    EXPECT_EQ(failure.error().code, ProjectErrorCode::cycle);
    EXPECT_EQ(failure.error().command_index, 1);
    EXPECT_EQ(project.history_usage().undo_entries, usage.undo_entries);
    EXPECT_EQ(project.revision(), revision);
    EXPECT_EQ(project.object(id)->name, "Original");
    EXPECT_EQ(project.undo_description(), "Create Object");
    ASSERT_TRUE(project.execute(RenameObject{id, "Original"}, context));
    EXPECT_EQ(project.revision(), revision);
    EXPECT_EQ(project.undo_description(), "Create Object");
    const std::vector<ProjectCommand> group{
        RenameObject{id, "One group"}, UpdateSettings{{{"units", "pixels"}}}};
    ASSERT_TRUE(project.execute(group, context));
    EXPECT_EQ(project.undo_description(), "Edit Project");
    EXPECT_EQ(project.revision(), revision + 1);
    EXPECT_EQ(project.execute(DeleteObject{id}, context).error().code, ProjectErrorCode::stale_revision);
    Project other;
    EXPECT_EQ(project.undo({other.id(), {}}).error().code, ProjectErrorCode::wrong_document);
    ASSERT_TRUE(project.undo());
    EXPECT_TRUE(project.settings().empty());
    EXPECT_EQ(project.redo_description(), "Edit Project");
    EXPECT_EQ(project.object(id)->name, "Original");
    ASSERT_TRUE(project.redo());
    EXPECT_EQ(project.settings().at("units"), "pixels");
    EXPECT_EQ(project.undo_description(), "Edit Project");
    EXPECT_TRUE(project.redo_description().empty());
    ASSERT_TRUE(project.undo());
    ASSERT_TRUE(project.execute(RenameObject{id, "New branch"}));
    EXPECT_EQ(project.undo_description(), "Rename Object");
    EXPECT_TRUE(project.redo_description().empty());
    EXPECT_EQ(project.redo().error().code, ProjectErrorCode::no_history);
}

TEST(Project, ReparentWorldAndInvalidateDescendants) {
    Project project;
    const auto a = add(project, "A", {}, Transform2D::from_components({5, 1}, 0));
    const auto b = add(project, "B", {}, Transform2D::from_components({0, 3}, 0, {-2, 2}, {0.5, 0}));
    const auto leaf = add(project, "Leaf", a, Transform2D::from_components({1, 2}, 0));
    const auto tip = add(project, "Tip", leaf);
    const auto previous = project.world_transform(tip).value();
    ASSERT_TRUE(project.execute(ReparentObject{leaf, b, ReparentMode::preserve_world}));
    EXPECT_EQ(project.world_transform(tip).value(), previous);
    EXPECT_EQ(project.traversal(), (std::vector{a, b, leaf, tip}));
    ASSERT_TRUE(project.execute(UpdateTransform{b, Transform2D::from_components({10, 3}, 0, {-2, 2}, {0.5, 0})}));
    EXPECT_NE(project.world_transform(tip).value(), previous);
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(project.world_transform(tip).value(), previous);
    const auto singular = add(project, "Singular", {}, Transform2D::from_components({}, 0, {0, 1}));
    EXPECT_EQ(project.execute(ReparentObject{leaf, singular, ReparentMode::preserve_world}).error().code,
              ProjectErrorCode::singular_parent);
    EXPECT_EQ(project.execute(ReparentObject{leaf, ObjectId{999, 999}}).error().code,
              ProjectErrorCode::invalid_reference);
    ASSERT_TRUE(project.execute(ReparentObject{leaf, a, ReparentMode::preserve_local}));
    EXPECT_NE(project.world_transform(tip).value(), previous);
}

TEST(Project, NotificationsAreCommittedGroupedAndNonReentrant) {
    Project project;
    std::vector<EditKind> kinds;
    const auto listener = project.subscribe([&](const ProjectChange& event) {
        EXPECT_EQ(event.revision, event.previous_revision + 1);
        EXPECT_EQ(project.revision(), event.revision);
        EXPECT_EQ(event.objects.size(), 2U);
        EXPECT_TRUE(event.objects[0].id < event.objects[1].id);
        EXPECT_EQ(project.execute(CreateObject{"Reentrant"}).error().code, ProjectErrorCode::reentrant_edit);
        kinds.push_back(event.kind);
    });
    const std::vector<ProjectCommand> items{CreateObject{"First"}, CreateObject{"Second"}};
    ASSERT_TRUE(project.execute(items));
    ASSERT_TRUE(project.undo());
    ASSERT_TRUE(project.redo());
    EXPECT_EQ(kinds, (std::vector{EditKind::transaction, EditKind::undo, EditKind::redo}));
}

TEST(Project, AssetValidationAndHistoryBudget) {
    Project project({2, 8192});
    EXPECT_EQ(project.execute(RegisterAsset{"../escape", {}}).error().code, ProjectErrorCode::invalid_path);
    EXPECT_EQ(project.execute(RegisterAsset{"C:/escape", {}}).error().code, ProjectErrorCode::invalid_path);
    const auto asset = project.execute(RegisterAsset{"images/example.png", {}}).value().created_assets.at(0);
    EXPECT_EQ(project.execute(RegisterAsset{"images/example.png", {}}).error().code, ProjectErrorCode::duplicate);
    const auto object = add(project, "Sprite");
    ASSERT_TRUE(project.execute(AssignAsset{object, asset}));
    EXPECT_EQ(project.execute(RemoveAsset{asset}).error().code, ProjectErrorCode::invalid_reference);
    const auto missing = project.missing_assets(std::filesystem::temp_directory_path() / "foundation-absent-root");
    ASSERT_TRUE(missing);
    EXPECT_EQ(*missing, (std::vector{asset}));
    const std::vector<ProjectCommand> group{AssignAsset{object, {}}, RemoveAsset{asset},
                                             RegisterAsset{"images/example.png", {}}};
    ASSERT_TRUE(project.execute(group));
    ASSERT_TRUE(project.undo());
    EXPECT_TRUE(project.asset(asset));
    EXPECT_EQ(project.object(object)->asset, asset);
    const auto usage = project.history_usage();
    EXPECT_LE(usage.undo_entries + usage.redo_entries, 2U);
    EXPECT_GT(usage.estimated_bytes, 0U);
    EXPECT_LE(usage.estimated_bytes, 8192U);
    EXPECT_TRUE(project.validate());
}

TEST(Project, StepNamesSayWhatChanged) {
    Project project;
    const auto run = [&](const std::vector<ProjectCommand>& commands) {
        const auto result = project.execute(commands);
        EXPECT_TRUE(result) << result.error().detail;
        return result ? result->created_objects : std::vector<ObjectId>{};
    };
    const auto ids = run({CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Arm", rig_transaction_ref(0), {}, {}, BoneDefinition{}},
        CreateObject{"Hand", rig_transaction_ref(1), {}, {}, BoneDefinition{}}});
    ASSERT_EQ(ids.size(), 3U);
    EXPECT_EQ(project.undo_description(), "Create Objects");
    const auto slots = run({CreateObject{"Back", ids[1], {}, {}, SlotDefinition{}},
                            CreateObject{"Front", ids[1], {}, {}, SlotDefinition{}}});
    ASSERT_EQ(slots.size(), 2U);
    EXPECT_EQ(project.undo_description(), "Create Slots");
    run({UpdateRig{slots[0], SlotDefinition{.order = 3}}});
    EXPECT_EQ(project.undo_description(), "Edit Slot");
    run({UpdateTransform{ids[1], {{}, {1, 0}}}, UpdateTransform{ids[2], {{}, {2, 0}}}});
    EXPECT_EQ(project.undo_description(), "Transform Bones");
    run({UpdateTransform{ids[1], {{}, {3, 0}}}, RenameObject{ids[1], "Upper arm"}});
    EXPECT_EQ(project.undo_description(), "Edit Bone");
    run({UpdateTransform{ids[1], {{}, {4, 0}}}, CreateObject{"Finger", ids[2], {}, {}, BoneDefinition{}}});
    EXPECT_EQ(project.undo_description(), "Create Bone");
    run({RenameObject{ids[1], "Arm"}, RenameObject{slots[0], "Behind"}});
    EXPECT_EQ(project.undo_description(), "Rename Objects");
    run({DeleteObject{slots[1]}});
    EXPECT_EQ(project.undo_description(), "Delete Slot");
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(project.redo_description(), "Delete Slot");
    EXPECT_EQ(project.undo_description(), "Rename Objects");
    ASSERT_TRUE(project.execute(RenameObject{slots[0], "Named"}, {project.id(), project.revision(), "Own name"}));
    EXPECT_EQ(project.undo_description(), "Own name");
}

TEST(Project, DefaultHistoryKeepsAThousandEditsAndForgetsTheOldest) {
    Project project;
    const auto object = add(project, "Start");
    for (int edit = 1; edit <= 1005; ++edit)
        ASSERT_TRUE(project.execute(RenameObject{object, "Name " + std::to_string(edit)}));
    EXPECT_EQ(project.history_usage().undo_entries, 1000U);
    EXPECT_EQ(project.history_usage().position, 1006U);
    EXPECT_LE(project.history_usage().estimated_bytes, HistoryLimits{}.estimated_bytes);
    for (int step = 0; step < 1000; ++step) ASSERT_TRUE(project.undo());
    EXPECT_EQ(project.object(object)->name, "Name 5");
    EXPECT_EQ(project.undo().error().code, ProjectErrorCode::no_history);
    for (int step = 0; step < 1000; ++step) ASSERT_TRUE(project.redo());
    EXPECT_EQ(project.object(object)->name, "Name 1005");
    EXPECT_TRUE(project.validate());
}

TEST(Project, BoundaryWeldRollsBackWithLaterFailureAndBranchesAtFreshTopology) {
    Project project;
    const MeshVertexId a{2, 1}, b{2, 2}, c{2, 3}, d{2, 4}, e{2, 5}, f{2, 6};
    MeshDefinition geometry;
    geometry.vertices = {{a, {0, 0}, {}, {}}, {b, {1, 0}, {}, {}}, {c, {1, 1}, {}, {}},
                         {d, {1, 0}, {}, {}}, {e, {2, 0}, {}, {}}, {f, {1, 1}, {}, {}}};
    geometry.triangles = {{{3, 1}, {a, b, c}}, {{3, 2}, {d, e, f}}};
    const auto created = project.execute(std::array<ProjectCommand, 2>{
        CreateObject{"Master", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Mesh", rig_transaction_ref(0), {}, {}, geometry}});
    ASSERT_TRUE(created) << created.error().detail;
    const auto rig = created->created_objects[0], mesh = created->created_objects[1];
    const auto record = project.object(mesh);
    const auto context = EditContext{project.id(), project.revision()};
    const auto dirty = project.dirty();
    const auto history = project.history_usage();
    const WeldMeshBoundary weld{rig, mesh, 0, {{b, d}, {c, f}}};
    const auto rolled_back = project.execute(std::array<ProjectCommand, 2>{weld, weld}, context);
    ASSERT_FALSE(rolled_back);
    EXPECT_EQ(rolled_back.error().command_index, 1U);
    EXPECT_EQ(rolled_back.error().code, ProjectErrorCode::stale_revision);
    EXPECT_EQ(project.object(mesh), record);
    EXPECT_EQ(project.revision(), context.revision);
    EXPECT_EQ(project.dirty(), dirty);
    EXPECT_EQ(project.history_usage().undo_entries, history.undo_entries);
    EXPECT_EQ(project.history_usage().redo_entries, history.redo_entries);

    ASSERT_TRUE(project.execute(weld, context));
    const auto first = std::get<MeshDefinition>(project.object(mesh)->rig).topology_revision;
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(project.object(mesh), record);
    EXPECT_FALSE(project.preview_mesh_weld(weld, context));
    EXPECT_FALSE(project.execute(weld, context));
    EXPECT_EQ(project.history_usage().redo_entries, 1U);
    ASSERT_TRUE(project.execute(weld, {project.id(), project.revision()}));
    EXPECT_GT(std::get<MeshDefinition>(project.object(mesh)->rig).topology_revision, first);
    EXPECT_EQ(project.history_usage().redo_entries, 0U);
}


TEST(Project, NamesNewBonesAfterTheirPlace) {
    Project project;
    const auto rig = project.execute(CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}}).value().created_objects.front();
    const auto add = [&](ObjectId parent, std::string name = {}) {
        if (name.empty()) name = new_bone_name(project, parent);
        return project.execute(CreateObject{name, parent, {}, {}, BoneDefinition{}}).value().created_objects.front();
    };
    const auto named = [&](ObjectId id) { return project.object(id)->name; };
    const auto root = add(rig);
    EXPECT_EQ(named(root), "Root");
    EXPECT_EQ(named(add(root)), "Bone");
    EXPECT_EQ(named(add(root)), "Bone 2");
    const auto arm = add(root, "Arm L");
    const auto second = add(arm);
    EXPECT_EQ(named(second), "Arm L 2");
    EXPECT_EQ(named(add(second)), "Arm L 3");
    EXPECT_EQ(named(add(add(root, "007"))), "007 2");
    EXPECT_EQ(named(add(rig)), "Bone 3");
    // Another rig starts again.
    const auto other = project.execute(CreateObject{"Other", {}, {}, {}, SkeletonDefinition{}}).value().created_objects.front();
    EXPECT_EQ(new_bone_name(project, other), "Root");
}

TEST(Project, HistoryPositionKeepsCountingWhenTheHistoryIsFull) {
    Project project({100, HistoryLimits{}.estimated_bytes});
    const auto object = project.execute(CreateObject{"Object"}).value().created_objects.front();
    for (int i = 0; i < 150; ++i) ASSERT_TRUE(project.execute(RenameObject{object, "Name " + std::to_string(i)}));
    const auto full = project.history_usage();
    EXPECT_EQ(full.undo_entries, 100U);
    EXPECT_EQ(full.position, 151U);
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(project.history_usage().position, 150U);
    ASSERT_TRUE(project.redo());
    EXPECT_EQ(project.history_usage().position, 151U);
    ASSERT_TRUE(project.undo());
    ASSERT_TRUE(project.execute(RenameObject{object, "Other"}));
    EXPECT_EQ(project.history_usage().position, 151U);
}

} // namespace
} // namespace foundation
