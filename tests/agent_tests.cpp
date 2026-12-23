#include "agent_commands.hpp"
#include "foundation/project_format.hpp"
#include "local_socket.hpp"
#include "mcp_animation.hpp"
#include "skills.hpp"

#include <gtest/gtest.h>

#include <fstream>

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace foundation {
namespace {

std::string state(const Project& project) {
    // Projects have their own identities, so compare names, values and keys only.
    std::string text;
    for (const auto id : project.traversal()) {
        const auto object = *project.object(id);
        text += object.name + ' ' + std::to_string(object.rig.index()) + ' ' + std::to_string(object.local.translation.x) + '\n';
        if (const auto* clip = std::get_if<AnimationDefinition>(&object.rig))
            for (const auto& track : clip->tracks) {
                text += project.object(track.target)->name + ' ' + std::to_string(static_cast<int>(track.channel));
                for (const auto& key : track.keys)
                    text += ' ' + std::to_string(key.id) + '@' + std::to_string(key.time) + '=' + std::to_string(std::get<double>(key.value)) +
                            '~' + std::to_string(key.handles[1]);
                text += '\n';
            }
    }
    return text;
}

/// A group that creates a rig and animates it in the same step.
std::vector<ProjectCommand> whole_rig() {
    AnimationDefinition clip{rig_transaction_ref(0), 48'000};
    clip.tracks = {{rig_transaction_ref(1), AnimationChannel::rotation,
                    {{1, 0, 0.0}, {2, 24'000, -0.5, Interpolation::bezier, {0.25, 0.1, 0.75, 0.9}}}}};
    clip.last_identity = 2;
    return {CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Arm", rig_transaction_ref(0), {{}, {12.5, -3}}, {}, BoneDefinition{48}},
            CreateObject{"Walk", {}, {}, {}, clip}};
}

TEST(AgentCommands, KeepReferencesInsideAGroup) {
    const auto commands = whole_rig();
    const auto text = encode_agent_commands(commands);
    ASSERT_TRUE(text) << text.error().detail;
    const auto read = decode_agent_commands(*text);
    ASSERT_TRUE(read) << read.error().detail;
    Project direct, sent;
    ASSERT_TRUE(direct.execute(commands));
    const auto done = sent.execute(*read);
    ASSERT_TRUE(done) << done.error().detail;
    EXPECT_EQ(state(sent), state(direct));
    EXPECT_NE(state(sent).find("Arm 2 1"), std::string::npos) << state(sent);
}

TEST(AgentCommands, KeepKeysNamesAndRigParts) {
    Project project;
    const auto made = project.execute(whole_rig());
    ASSERT_TRUE(made);
    const auto arm = made->created_objects[1], walk = made->created_objects[2];
    const std::vector<ProjectCommand> commands{
        EditAnimationKeys{walk, {{arm, AnimationChannel::rotation, 1, {}},
                                 {arm, AnimationChannel::rotation, 2, AnimationKey{2, 12'000, 0.125, Interpolation::stepped}},
                                 {arm, AnimationChannel::translation_x, 3, AnimationKey{3, 0, 7.0}}}},
        RenameObject{arm, "{\"created\":0}"}, UpdateRig{arm, BoneDefinition{50}}};
    const auto text = encode_agent_commands(commands);
    ASSERT_TRUE(text) << text.error().detail;
    const auto read = decode_agent_commands(*text);
    ASSERT_TRUE(read) << read.error().detail;
    const auto encoded = ProjectFormat::encode(project).value();
    auto direct = ProjectFormat::decode(encoded).value(), sent = ProjectFormat::decode(encoded).value();
    ASSERT_TRUE(direct->execute(commands));
    ASSERT_TRUE(sent->execute(*read));
    EXPECT_EQ(ProjectFormat::encode(*sent).value(), ProjectFormat::encode(*direct).value());
}

TEST(AgentCommands, CarryAWarpWithItsControls) {
    Project project;
    const auto file = project.execute(RegisterAsset{"arm.png", {}});
    ASSERT_TRUE(file) << file.error().detail;
    SlotDefinition slot;
    slot.key = "open";
    RegionDefinition image;
    image.dimensions = {40, 20};
    SkinDefinition look;
    look.fallback = true;
    look.entries = {{rig_transaction_ref(2), "open", rig_transaction_ref(3)}};
    const auto made = project.execute(std::vector<ProjectCommand>{
        CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Arm", rig_transaction_ref(0), {}, {}, BoneDefinition{48}},
        CreateObject{"Slot", rig_transaction_ref(1), {}, {}, slot},
        CreateObject{"Image", rig_transaction_ref(2), {}, file->created_assets[0], image}, CreateObject{"Look", rig_transaction_ref(0), {}, {}, look}});
    ASSERT_TRUE(made) << made.error().detail;
    const auto plan = [&] {
        try {
            return mcp::plan_warp(project, {{"image", id_string(made->created_objects[3])},
                {"controls", {{{"name", "Squash"}, {"points", {{{"at", "top"}, {"y", -4}}}}}}}});
        } catch (const mcp::Refusal& refusal) {
            ADD_FAILURE() << refusal.text;
            return mcp::WarpPlan{};
        }
    }();
    ASSERT_GT(plan.commands.size(), 3U);
    const auto text = encode_agent_commands(plan.commands);
    ASSERT_TRUE(text) << text.error().detail;
    const auto read = decode_agent_commands(*text);
    ASSERT_TRUE(read) << read.error().detail;
    ASSERT_EQ(read->size(), plan.commands.size());
    for (std::size_t i = 0; i < read->size(); ++i) {
        ASSERT_EQ((*read)[i].index(), plan.commands[i].index()) << i;
        if (const auto* create = std::get_if<CreateObject>(&(*read)[i])) {
            EXPECT_TRUE(create->rig == std::get<CreateObject>(plan.commands[i]).rig) << i << ' ' << create->name;
            EXPECT_EQ(create->parent, std::get<CreateObject>(plan.commands[i]).parent) << i;
        } else if (const auto* update = std::get_if<UpdateRig>(&(*read)[i])) {
            EXPECT_TRUE(update->definition == std::get<UpdateRig>(plan.commands[i]).definition) << i;
        }
    }
    const auto done = project.execute(*read);
    EXPECT_TRUE(done) << done.error().detail;
}

TEST(AgentCommands, RefuseEverythingElse) {
    Project project;
    const auto made = project.execute(whole_rig());
    ASSERT_TRUE(made);
    const auto arm = made->created_objects[1];
    // An agent cannot delete or move objects, and cannot write files or settings.
    for (const ProjectCommand& command : {ProjectCommand{DeleteObject{arm}}, ProjectCommand{UpdateTransform{arm, {}}},
                                          ProjectCommand{RegisterAsset{}}, ProjectCommand{UpdateSettings{}}, ProjectCommand{UpdateMetadata{}}})
        EXPECT_FALSE(encode_agent_commands(std::span(&command, 1)));
    const auto id = id_string(arm);
    for (const auto& text : {
             std::string("{}"), std::string("[]"), std::string("nonsense"), std::string("[{\"type\":\"delete\",\"id\":\"" + id + "\"}]"),
             std::string("[{\"type\":\"rename\",\"id\":\"" + id + "\"}]"),
             std::string("[{\"type\":\"rename\",\"id\":\"" + id + "\",\"name\":\"A\",\"path\":\"/\"}]"),
             std::string("[{\"type\":\"rename\",\"id\":4,\"name\":\"A\"}]"),
             std::string("[{\"type\":\"keys\",\"clip\":\"" + id + "\",\"edits\":4}]"),
             std::string("[{\"type\":\"register_asset\",\"path\":\"a.png\"}]")})
        EXPECT_FALSE(decode_agent_commands(text)) << text;
    std::string many = "[";
    for (std::size_t i = 0; i <= max_agent_commands; ++i)
        many += (i ? "," : "") + std::string("{\"type\":\"rename\",\"id\":\"") + id + "\",\"name\":\"A\"}";
    EXPECT_FALSE(decode_agent_commands(many + "]"));
}

TEST(Skills, NeedTheirVersionsAndNoCircles) {
    const auto shipped = read_shipped_skills();
    ASSERT_EQ(shipped.size(), 3U);
    EXPECT_EQ(usable_skills(shipped), shipped);
    auto chosen = shipped;
    chosen.at("animation-principles").version = "2";
    EXPECT_EQ(usable_skills(chosen).size(), 2U);
    chosen.erase("animation-analysis");
    EXPECT_TRUE(usable_skills(chosen).empty());
    Skills circle;
    ASSERT_TRUE(add_skill(circle, R"({"name":"a","version":"1","prompt":"A","dependencies":{"b":"1"}})"));
    ASSERT_TRUE(add_skill(circle, R"({"name":"b","version":"1","prompt":["B","C"],"dependencies":{"a":"1"}})"));
    EXPECT_EQ(circle.at("b").prompt, "B\nC\n");
    EXPECT_TRUE(usable_skills(circle).empty());
    EXPECT_FALSE(add_skill(circle, R"({"name":"a","version":"1","prompt":"Again"})"));
    for (const auto* text : {"", "[]", R"({"name":"","version":"1","prompt":"A"})", R"({"name":"c","version":1,"prompt":"A"})",
                             R"({"name":"c","version":"1"})", R"({"name":"c","version":"1","prompt":[1]})"})
        EXPECT_FALSE(add_skill(circle, text)) << text;
}

#ifndef _WIN32
struct Folder {
    std::filesystem::path path = std::filesystem::temp_directory_path() / ("dynamo-link-" + std::to_string(getpid()));
    ~Folder() { std::filesystem::remove_all(path); }
};

TEST(Skills, ReadPlainFilesOfTheProjectFolderOnly) {
    const Folder project;
    const auto folder = project.path / ".dynamo-skills";
    ASSERT_TRUE(std::filesystem::create_directory(project.path));
    EXPECT_TRUE(project_skill_files(project.path)->empty());
    ASSERT_TRUE(std::filesystem::create_directory(folder));
    std::ofstream(folder / "b.json") << "B";
    std::ofstream(folder / "a.json") << std::string(64 * 1024 + 1, 'a');
    std::ofstream(folder / "note.txt") << "No skill";
    const auto files = project_skill_files(project.path);
    ASSERT_TRUE(files);
    ASSERT_EQ(files->size(), 2U);
    EXPECT_FALSE(read_skill_file(files->at(0)));
    EXPECT_EQ(read_skill_file(files->at(1)), "B");
    std::filesystem::create_symlink(folder / "b.json", folder / "c.json");
    EXPECT_FALSE(project_skill_files(project.path));
}

TEST(LocalSocket, ConnectsInAPrivateFolderOnly) {
    const Folder folder;
    EXPECT_TRUE(connect_local(folder.path).empty());
    {
        auto listener = LocalListener::open(folder.path);
        ASSERT_TRUE(listener) << listener.error();
        struct stat info {};
        ASSERT_EQ(lstat(folder.path.c_str(), &info), 0);
        EXPECT_EQ(info.st_mode & 0777, 0700U);
        EXPECT_FALSE(listener->accept());
        auto found = connect_local(folder.path);
        ASSERT_EQ(found.size(), 1U);
        auto server = listener->accept();
        ASSERT_TRUE(server);
        std::array<char, 8> text{};
        EXPECT_EQ(server.read(text), 0U);
        EXPECT_EQ(found[0].write("hello"), 5U);
        ASSERT_TRUE(server.wait(false, std::chrono::seconds(2)));
        EXPECT_EQ(server.read(text), 5U);
        EXPECT_EQ(std::string_view(text.data(), 5), "hello");
        found.clear();
        ASSERT_TRUE(server.wait(false, std::chrono::seconds(2)));
        EXPECT_FALSE(server.read(text));
        // The other end is gone. Writing reports it and does not end the process.
        EXPECT_FALSE(server.write("lost"));
    }
    EXPECT_TRUE(std::filesystem::is_empty(folder.path));
    ASSERT_EQ(chmod(folder.path.c_str(), 0755), 0);
    EXPECT_FALSE(LocalListener::open(folder.path));
    EXPECT_TRUE(connect_local(folder.path).empty());
}
#endif

} // namespace
} // namespace foundation
