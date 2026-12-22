#include "../editor/input/command_catalog.hpp"
#include "../editor/input/tool_layout.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <set>

using namespace foundation::input;
namespace {
Action action(const char* id, const char* label, std::optional<EditorMode> mode = {},
              std::function<bool()> available = {}, InputContext context = InputContext::global,
              bool momentary = false) {
    Action result;
    result.id = id;
    result.label = label;
    result.category = "Test";
    result.context = context;
    result.momentary = momentary;
    result.run = [](Trigger) {};
    result.available = std::move(available);
    result.required_mode = mode;
    return result;
}
ShortcutProfile empty_profile() {
    return {};
}
QStringList ids(const std::vector<CommandMatch>& matches) {
    QStringList result;
    for (const auto& match : matches) result.append(match.id);
    return result;
}

TEST(CommandCatalog, PlacesCommandsAndReportsUnplacedOnes) {
    EXPECT_EQ(command_home("rig.ik_create"), CommandHome::add);
    EXPECT_EQ(command_home("project.save"), CommandHome::project_bar);
    EXPECT_EQ(command_home("selection.set.7"), CommandHome::shortcut);
    EXPECT_EQ(command_home("editor.tree.parent"), CommandHome::shortcut);
    EXPECT_FALSE(command_home("rig.not_registered"));
    EXPECT_TRUE(command_location("rig.not_registered").isEmpty());
    EXPECT_EQ(command_location("tool.rotate"), "Viewport tools, Rig");
    EXPECT_EQ(command_location("mesh.viewport_split"), "Viewport tools, Mesh");
    EXPECT_EQ(command_location("viewport.grid"), "View button");
    EXPECT_EQ(command_location("rig.ik_create"), "Hierarchy, Add");
}

TEST(CommandCatalog, ToolTablesUseTheirHomes) {
    // Weights opens a panel. Its menu entry in the strip is a shortcut to that home.
    const std::set<QString> elsewhere{"mesh.show_weights"};
    for (const auto& group : tool_groups) {
        EXPECT_FALSE(group.buttons.empty());
        EXPECT_EQ(group.menu_title == nullptr, group.menu.empty()) << group.title;
        for (const auto& item : group.buttons) {
            ASSERT_TRUE(item.id && item.label);
            EXPECT_EQ(command_home(item.id), CommandHome::viewport_tools) << item.id;
        }
        for (const auto& item : group.menu)
            if (item.id && !elsewhere.contains(item.id))
                EXPECT_EQ(command_home(item.id), CommandHome::viewport_tools) << item.id;
    }
    std::set<QString> seen;
    for (const auto& item : view_items) {
        if (!item.id) continue;
        EXPECT_EQ(command_home(item.id), CommandHome::view) << item.id;
        EXPECT_TRUE(seen.insert(item.id).second) << item.id;
    }
    for (std::size_t index = 0; index < editor_tabs.size(); ++index) {
        EXPECT_EQ(static_cast<std::size_t>(editor_tabs[index].tab), index);
        EXPECT_EQ(command_home(editor_tabs[index].action), CommandHome::project_bar);
    }
}

TEST(CommandCatalog, ExplainsUnavailableCommands) {
    ActionRegistry registry;
    registry.add(action("rig.ik_create", "New IK", EditorMode::setup, [] { return false; }));
    registry.add(action("rig.attachment_mesh", "New Mesh", EditorMode::setup, [] { return false; }));
    registry.add(action("animation.key", "Key", EditorMode::animate));
    registry.add(action("project.save", "Save"));
    registry.set_mode(EditorMode::setup);
    EXPECT_EQ(unavailable_reason(registry, "rig.ik_create"), "Select a bone");
    EXPECT_EQ(unavailable_reason(registry, "rig.attachment_mesh"), "Select a slot");
    EXPECT_EQ(unavailable_reason(registry, "animation.key"), "Switch to Animate");
    EXPECT_TRUE(unavailable_reason(registry, "project.save").isEmpty());
    EXPECT_EQ(unavailable_reason(registry, "missing.command"), "Not part of this build");
    registry.set_mode(EditorMode::animate);
    EXPECT_EQ(unavailable_reason(registry, "rig.ik_create"), "Switch to Setup");
}

TEST(CommandCatalog, FindsAndRanksCommands) {
    ActionRegistry registry;
    registry.add(action("rig.ik_create", "New IK Constraint", EditorMode::setup));
    registry.add(action("rig.constraint_configure", "Configure Constraint", {}, [] { return false; }));
    registry.add(action("rig.physics_constraint_create", "Constraint for Physics", EditorMode::setup));
    registry.add(action("project.save", "Save"));
    registry.add(action("view.hold", "Hold Constraint", {}, {}, InputContext::global, true));
    registry.add(action("animation.copy.graph", "Copy Constraint", {}, {}, InputContext::graph));
    registry.add(action("editor.tree.search", "Search Constraint", {}, {}, InputContext::tree));
    registry.add(action("editor.command_search", "Search Constraint Commands"));
    registry.set_mode(EditorMode::setup);
    const ShortcutManager shortcuts(registry, empty_profile());

    EXPECT_EQ(ids(find_commands(registry, shortcuts, "constraint")),
              (QStringList{"rig.physics_constraint_create", "rig.ik_create", "rig.constraint_configure"}));
    EXPECT_EQ(ids(find_commands(registry, shortcuts, "CONSTRAINT ik")), QStringList{"rig.ik_create"});
    EXPECT_EQ(ids(find_commands(registry, shortcuts, "project bar")), QStringList{"project.save"});
    EXPECT_TRUE(find_commands(registry, shortcuts, "nothing").empty());
    EXPECT_EQ(find_commands(registry, shortcuts, "").size(), 4U);
    const auto unavailable = find_commands(registry, shortcuts, "configure");
    ASSERT_EQ(unavailable.size(), 1U);
    EXPECT_FALSE(unavailable.front().unavailable.isEmpty());
}
} // namespace
