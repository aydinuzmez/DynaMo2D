#include "foundation/project_format.hpp"
#include "foundation/skeleton.hpp"

#include <algorithm>
#include <fstream>
#include <gtest/gtest.h>
#include <random>

namespace foundation {
namespace {

class ProjectFile : public testing::Test {
protected:
    void SetUp() override {
        const auto root = std::filesystem::temp_directory_path();
        std::random_device random;
        for (int attempt = 0; attempt < 16; ++attempt) {
            const auto candidate = root / ("foundation-test-" + std::to_string(random()));
            if (std::filesystem::create_directory(candidate)) {
                directory = candidate;
                return;
            }
        }
        FAIL() << "Could not reserve test output directory";
    }

    void TearDown() override {
        if (!directory.empty()) {
            std::error_code ignored;
            std::filesystem::remove_all(directory, ignored);
        }
    }
    std::filesystem::path directory;
};

TEST_F(ProjectFile, DeterministicRoundTripAndAtomicReplacement) {
    Project model;
    ASSERT_TRUE(model.execute(UpdateMetadata{{"Studio\xC3\xA9", {{"artist", "Example"}}}}));
    ASSERT_TRUE(model.execute(UpdateSettings{{{"unit", "pixel"}}}));
    const auto texture = model.execute(RegisterAsset{"image.png", {{"role", "reference"}}})->created_assets.at(0);
    const auto root = model.execute(CreateObject{"Root"})->created_objects.at(0);
    const auto transform = Transform2D::from_components({5, -2}, radians(22), {-2, 1}, {0.5, 0});
    const auto child = model.execute(CreateObject{"Child", root, transform, texture})->created_objects.at(0);
    const auto path = directory / "project.json";
    ASSERT_TRUE(ProjectFormat::save(model, path));
    EXPECT_FALSE(model.dirty());
    const auto baseline = ProjectFormat::encode(model).value();
    const auto loaded = ProjectFormat::load(path);
    ASSERT_TRUE(loaded);
    const auto& copy = **loaded;
    EXPECT_FALSE(copy.dirty());
    EXPECT_EQ(copy.id(), model.id());
    EXPECT_EQ(copy.revision(), model.revision());
    EXPECT_EQ(copy.metadata(), model.metadata());
    EXPECT_EQ(copy.settings(), model.settings());
    EXPECT_EQ(copy.traversal(), (std::vector{root, child}));
    EXPECT_EQ(copy.object(child)->local, transform);
    EXPECT_EQ(copy.object(child)->asset, texture);
    EXPECT_EQ(copy.asset(texture)->metadata.at("role"), "reference");
    EXPECT_EQ(ProjectFormat::encode(copy).value(), baseline);
    ASSERT_TRUE(model.execute(RenameObject{child, "Updated"}));
    EXPECT_TRUE(model.dirty());
    ASSERT_TRUE(model.undo());
    EXPECT_FALSE(model.dirty());
    ASSERT_TRUE(model.redo());
    EXPECT_TRUE(model.dirty());
    EXPECT_FALSE(ProjectFormat::save(model, directory / "unavailable" / "project.json"));
    EXPECT_TRUE(model.dirty());
    EXPECT_EQ(ProjectFormat::encode(**ProjectFormat::load(path)).value(), baseline);
    ASSERT_TRUE(ProjectFormat::save(model, path));
    EXPECT_EQ((*ProjectFormat::load(path))->object(child)->name, "Updated");
    std::ofstream(directory / "image.png") << "Asset registry does not decode texture content.";
    EXPECT_TRUE(model.missing_assets(directory)->empty());
}

TEST_F(ProjectFile, ExternalRigPinRefreshAndPortableSaveAs) {
    const auto from = directory / "source";
    const auto to = directory / "elsewhere";
    ASSERT_TRUE(std::filesystem::create_directory(from));
    ASSERT_TRUE(std::filesystem::create_directory(to));
    Project source, owner;
    const auto rig = source.execute(CreateObject{"External rig", {}, {}, {}, SkeletonDefinition{}})
                         .value().created_objects.front();
    const auto bone = source.execute(CreateObject{"Pivot", rig, {}, {}, BoneDefinition{}})
                          .value().created_objects.front();
    ASSERT_TRUE(ProjectFormat::save(source, from / "rig.dynamo"));
    const auto asset = owner.execute(RegisterAsset{"rig.dynamo", {}}).value().created_assets.front();
    CharacterDefinition pin{rig, {}, {{bone, {std::nullopt, 55}}}, ExternalRigPin{source.id(), source.revision()}};
    const auto id = owner.execute(CreateObject{"Linked", {}, {}, asset, pin}).value().created_objects.front();
    auto loaded = ProjectFormat::load_rig_dependency(owner, id, from);
    ASSERT_TRUE(loaded);
    CharacterRigCache cache;
    const auto old = cache.resolve(owner, id, loaded->get()).value();
    ASSERT_TRUE(source.execute(RenameObject{bone, "Updated pivot"}));
    ASSERT_TRUE(ProjectFormat::save(source, from / "rig.dynamo"));
    EXPECT_FALSE(ProjectFormat::load_rig_dependency(owner, id, from));
    ASSERT_TRUE(ProjectFormat::refresh_rig_dependency(owner, id, from));
    loaded = ProjectFormat::load_rig_dependency(owner, id, from);
    ASSERT_TRUE(loaded);
    EXPECT_EQ(cache.resolve(owner, id, loaded->get())->definition->bones().front().definition.length, 55);
    EXPECT_EQ(old.definition->bones().front().name, "Pivot");
    const auto copy = ProjectFormat::save_as(owner, from, to / "relocated.dynamo");
    ASSERT_TRUE(copy);
    EXPECT_EQ((*copy)->asset(asset)->path, "../source/rig.dynamo");
    EXPECT_EQ(owner.asset(asset)->path, "rig.dynamo");
    EXPECT_TRUE(ProjectFormat::load_rig_dependency(**copy, id, to));
    const auto materialized = ProjectFormat::make_external_unique(**copy, id, "Independent", to);
    ASSERT_TRUE(materialized);
    const auto unique = std::get<CharacterDefinition>((*copy)->object(id)->rig);
    EXPECT_FALSE(unique.external);
    EXPECT_NE(unique.skeleton, rig);
    EXPECT_EQ(cache.resolve(**copy, id)->definition->bones().front().definition.length, 55);
    ASSERT_TRUE((*copy)->undo());
    EXPECT_TRUE(ProjectFormat::load_rig_dependency(**copy, id, to));
    ASSERT_TRUE((*copy)->redo());
    EXPECT_FALSE(ProjectFormat::save_as(owner, from, to / "absent" / "bad.dynamo"));
    ASSERT_TRUE(source.execute(DeleteObject{bone}));
    ASSERT_TRUE(ProjectFormat::save(source, from / "rig.dynamo"));
    const auto before = owner.revision();
    EXPECT_FALSE(ProjectFormat::refresh_rig_dependency(owner, id, from));
    EXPECT_EQ(owner.revision(), before);
    ASSERT_TRUE(std::filesystem::remove(from / "rig.dynamo"));
    EXPECT_FALSE(ProjectFormat::load_rig_dependency(owner, id, from));
    EXPECT_FALSE(ProjectFormat::save_as(owner, from, to / "missing.dynamo"));
    EXPECT_FALSE(std::filesystem::exists(to / "missing.dynamo"));
}

TEST(ProjectFormat, RejectsMalformedUnsupportedAndDuplicate) {
    EXPECT_EQ(ProjectFormat::decode("{invalid").error().code, ProjectErrorCode::malformed);
    const auto future = R"({"format":"foundation-project","version":)" +
        std::to_string(ProjectFormat::version + 1) + "}";
    EXPECT_EQ(ProjectFormat::decode(future).error().code, ProjectErrorCode::unsupported_version);
    EXPECT_EQ(ProjectFormat::decode(R"({"format":"foundation-project","version":1,"version":2})").error().code,
              ProjectErrorCode::malformed);
    EXPECT_EQ(ProjectFormat::decode(std::string(90, '[')).error().code, ProjectErrorCode::malformed);
    Project model;
    const auto id = model.execute(CreateObject{"Fixture"})->created_objects.at(0);
    const auto data = ProjectFormat::encode(model).value();
    auto cyclic = data;
    const auto parent = cyclic.find("\"parent\": null");
    ASSERT_NE(parent, std::string::npos);
    cyclic.replace(parent, 14, "\"parent\": \"" + id_string(id) + "\"");
    EXPECT_EQ(ProjectFormat::decode(cyclic).error().code, ProjectErrorCode::cycle);
    auto invalid = cyclic;
    const auto own_parent = invalid.find("\"parent\": \"" + id_string(id));
    ASSERT_NE(own_parent, std::string::npos);
    invalid.replace(own_parent + 11, 32, "11111111111111110000000000000001");
    EXPECT_EQ(ProjectFormat::decode(invalid).error().code, ProjectErrorCode::invalid_reference);
    auto duplicate_record = data;
    const auto array_start = data.find('[', data.find("\"objects\""));
    const auto object_start = data.find('{', array_start);
    const auto object_end = data.find('}', object_start);
    duplicate_record.insert(object_end + 1, "," + data.substr(object_start, object_end - object_start + 1));
    EXPECT_EQ(ProjectFormat::decode(duplicate_record).error().code, ProjectErrorCode::duplicate);
}

TEST_F(ProjectFile, SiblingOrderingRoundTripsWithoutChangingRigEvaluationOrder) {
    Project project;
    const auto rig = project.execute(CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}})->created_objects.front();
    const auto left = project.execute(CreateObject{"Left", rig, {{}, {4, 2}}, {}, BoneDefinition{}})->created_objects.front();
    const auto right = project.execute(CreateObject{"Right", rig, {{}, {-8, 3}}, {}, BoneDefinition{}})->created_objects.front();
    const auto first = project.execute(CreateObject{"First slot", left, {}, {}, SlotDefinition{.order=8, .key={}}})->created_objects.front();
    const auto second = project.execute(CreateObject{"Second slot", left, {}, {}, SlotDefinition{.order=2, .key={}}})->created_objects.front();
    const auto third = project.execute(CreateObject{"Third slot", left, {}, {}, SlotDefinition{.order=4, .key={}}})->created_objects.front();
    const auto earlier = ProjectFormat::encode(project);
    ASSERT_TRUE(earlier);
    EXPECT_EQ(ProjectFormat::decode(*earlier).value()->ordered_children(left), (std::vector{first, second, third}));
    const auto stamp = project.rig_revision(rig);
    std::vector<ProjectChange> events;
    const auto observer = project.subscribe([&](const ProjectChange& change) { events.push_back(change); });
    const auto prior = compile_rig(project, rig);
    ASSERT_TRUE(prior);
    ASSERT_TRUE(project.execute(OrderObjects{{third, second}, left, first}));
    EXPECT_EQ(project.ordered_children(left), (std::vector{third, second, first}));
    EXPECT_EQ(project.children(left), (std::vector{first, second, third}));
    EXPECT_EQ(project.rig_revision(rig), stamp);
    ASSERT_EQ(events.size(), 1);
    EXPECT_TRUE(events.back().changed_rigs.empty());
    for (const auto& change : events.back().objects)
        EXPECT_TRUE(change.hierarchy_changed && change.presentation_only);
    const auto reordered = compile_rig(project, rig);
    ASSERT_TRUE(reordered);
    for (std::size_t i = 0; i < (*prior)->slots().size(); ++i)
        EXPECT_EQ((*prior)->slots()[i].id, (*reordered)->slots()[i].id);
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(project.ordered_children(left), (std::vector{first, second, third}));
    ASSERT_TRUE(project.redo());
    EXPECT_EQ(project.ordered_children(left), (std::vector{third, second, first}));
    const auto world = project.world_transform(third);
    ASSERT_TRUE(world);
    const auto anchor = project.execute(CreateObject{"Anchor", right, {}, {}, SlotDefinition{}})->created_objects.front();
    const auto revision = project.revision();
    ASSERT_TRUE(project.execute(OrderObjects{{third, second}, right, anchor}));
    EXPECT_EQ(project.revision(), revision + 1);
    EXPECT_EQ(project.ordered_children(right), (std::vector{third, second, anchor}));
    EXPECT_EQ(project.world_transform(third).value(), *world);
    EXPECT_FALSE(project.execute(OrderObjects{{right}, right}));
    EXPECT_FALSE(project.execute(OrderObjects{{right, anchor}, left}));
    EXPECT_FALSE(project.execute(OrderObjects{{second}, right, first}));
    EXPECT_EQ(project.revision(), revision + 1);
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(project.ordered_children(left), (std::vector{third, second, first}));
    ASSERT_TRUE(project.redo());
    const auto file = directory / "ordered.dynamo";
    ASSERT_TRUE(ProjectFormat::save(project, file));
    auto reopened = ProjectFormat::load(file);
    ASSERT_TRUE(reopened);
    EXPECT_EQ((*reopened)->ordered_children(right), (std::vector{third, second, anchor}));
    EXPECT_EQ((*reopened)->traversal(), project.traversal());
    EXPECT_EQ(ProjectFormat::encode(**reopened).value(), ProjectFormat::encode(project).value());
}

TEST(ProjectFormat, NewSiblingsStayLastAfterReopening) {
    ObjectId rig;
    std::vector<ObjectId> bones;
    std::string text;
    bool before = false, after = false;
    // Each project and each load takes a random scope, so the new identity sorts on either side of the old ones. A new
    // project in every round keeps both sides equally likely.
    for (int round = 0; round < 64 && !(before && after); ++round) {
        Project original;
        rig = original.execute(CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}})->created_objects.front();
        bones.clear();
        for (const auto* name : {"One", "Two", "Three"})
            bones.push_back(original.execute(CreateObject{name, rig, {}, {}, BoneDefinition{}})->created_objects.front());
        text = ProjectFormat::encode(original).value();
        const auto loaded = ProjectFormat::decode(text);
        ASSERT_TRUE(loaded);
        auto& project = **loaded;
        const auto older = project.object(bones.front());
        auto expected = bones;
        for (const auto* name : {"Four", "Five"}) {
            expected.push_back(project.execute(CreateObject{name, rig, {}, {}, BoneDefinition{}})->created_objects.front());
            EXPECT_EQ(project.ordered_children(rig), expected);
        }
        (expected.back() < bones.front() ? before : after) = true;
        // The older siblings keep their records.
        EXPECT_EQ(project.object(bones.front()), older);
        const auto saved = ProjectFormat::encode(project).value();
        const auto reopened = ProjectFormat::decode(saved).value();
        EXPECT_EQ(reopened->ordered_children(rig), expected);
        EXPECT_EQ(ProjectFormat::encode(*reopened).value(), saved);
        ASSERT_TRUE(project.undo() && project.undo());
        EXPECT_EQ(project.ordered_children(rig), bones);
        ASSERT_TRUE(project.redo() && project.redo());
        EXPECT_EQ(project.ordered_children(rig), expected);
    }
    EXPECT_TRUE(before && after);
    // Every later session appends to the order that the earlier ones left.
    auto project = ProjectFormat::decode(text).value();
    auto expected = bones;
    for (int session = 0; session < 12; ++session) {
        expected.push_back(project->execute(CreateObject{"Next", rig, {}, {}, BoneDefinition{}})->created_objects.front());
        EXPECT_EQ(project->ordered_children(rig), expected);
        project = ProjectFormat::decode(ProjectFormat::encode(*project).value()).value();
    }
    EXPECT_EQ(project->ordered_children(rig), expected);
}

TEST(ProjectFormat, CopiesFollowTheirSourceAfterReopening) {
    Project original;
    const auto rig = original.execute(CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}})->created_objects.front();
    std::vector<ObjectId> bones;
    for (const auto* name : {"One", "Two", "Three"})
        bones.push_back(original.execute(CreateObject{name, rig, {}, {}, BoneDefinition{}})->created_objects.front());
    const auto plain = ProjectFormat::encode(original).value();
    ASSERT_TRUE(original.execute(OrderObjects{{bones[2]}, rig, bones[0]}));
    const auto ranked = ProjectFormat::encode(original).value();
    for (int round = 0; round < 16; ++round) {
        // A copy of an unranked bone goes last. A copy of a ranked bone comes right after its source.
        for (const bool order : {false, true}) {
            const auto project = ProjectFormat::decode(order ? ranked : plain).value();
            const auto before = project->ordered_children(rig);
            const auto made = project->execute(DuplicateHierarchy{{bones[0]}});
            ASSERT_TRUE(made);
            const auto now = project->ordered_children(rig);
            ASSERT_EQ(now.size(), 4U);
            const auto copy = std::ranges::find_if(now, [&](ObjectId id) { return !std::ranges::contains(bones, id); });
            EXPECT_EQ(copy - now.begin(), order ? 2 : 3);
            ASSERT_TRUE(project->undo());
            EXPECT_EQ(project->ordered_children(rig), before);
        }
    }
}

TEST(ProjectFormat, AllocationAfterLoadingKeepsExistingIdentity) {
    Project original;
    const auto id = original.execute(CreateObject{"One"})->created_objects.at(0);
    const auto text = ProjectFormat::encode(original).value();
    const auto restored = ProjectFormat::decode(text);
    ASSERT_TRUE(restored);
    ASSERT_TRUE((*restored)->execute(DeleteObject{id}));
    const auto after = (*restored)->execute(CreateObject{"Two"})->created_objects.at(0);
    EXPECT_NE(id, after);
    EXPECT_FALSE((*restored)->object(id));
    EXPECT_EQ(parse_object_id(id_string(after)), after);
    EXPECT_FALSE(parse_object_id("00000000000000000000000000000000"));
    ASSERT_TRUE(original.execute(DeleteObject{id}));
    const auto empty_reopened = ProjectFormat::decode(ProjectFormat::encode(original).value());
    ASSERT_TRUE(empty_reopened);
    const auto new_id = (*empty_reopened)->execute(CreateObject{"New"})->created_objects.at(0);
    EXPECT_NE(new_id.scope, id.scope);
}

} // namespace
} // namespace foundation
