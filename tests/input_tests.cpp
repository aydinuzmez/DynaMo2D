#include "../editor/input/input.hpp"
#include <QApplication>
#include <QDialog>
#include <QElapsedTimer>
#include <QFile>
#include <QLineEdit>
#include <QMenu>
#include <QWidget>
#include <gtest/gtest.h>
#include <iostream>

using namespace foundation::input;
namespace {
ShortcutProfile built_in_profile() {
    QFile resource(QStringLiteral(":/shortcuts/dynamo-default.json"));
    if (!resource.open(QIODevice::ReadOnly))
        return {};
    return ShortcutProfile::deserialize(resource.readAll()).value();
}
const ReferenceAction& find(const ShortcutProfile& profile, const char* label) {
    const auto it = std::ranges::find_if(profile.actions, [=](const auto& row) { return row.name == label; });
    if (it == profile.actions.end())
        throw std::runtime_error(label);
    return *it;
}
TEST(Input, BuiltInProfileAndRoundTrip) {
    const auto profile = built_in_profile();
    EXPECT_TRUE(profile.diagnostics.empty());
    EXPECT_EQ(profile.name, "DynaMo Default");
    EXPECT_EQ(find(profile, "Redo").bindings.size(), 2U);
    EXPECT_EQ(find(profile, "Deselect").bindings.size(), 2U);
    EXPECT_EQ(find(profile, "Setup/Animate Mode").original, (QStringList{"cmd + TAB", "cmd + E"}));
    EXPECT_EQ(find(profile, "editor.command_search").original, QStringList{"cmd + K"});
    EXPECT_EQ(find(profile, "Motion Path").original, QStringList{"M"});
    EXPECT_EQ(find(profile, "Frame Selection").original, QStringList{"B"});
    EXPECT_EQ(find(profile, "Ghosting").original, QStringList{"O"});
    EXPECT_TRUE(find(profile, "Local Axes").bindings.empty());
    EXPECT_EQ(find(profile, "Local Axes").original, QStringList{});
    const auto copy = ShortcutProfile::deserialize(profile.serialize());
    ASSERT_TRUE(copy);
    EXPECT_EQ(copy->serialize(), profile.serialize());
    const auto unknown = ShortcutProfile::import_text("--- Future ---\nFresh: SPACE\nOther: invalid\n");
    EXPECT_EQ(unknown.actions.size(), 2U);
    EXPECT_EQ(unknown.diagnostics.size(), 1U);
    EXPECT_EQ(unknown.diagnostics.front().line, 3);
}
TEST(Input, CaseQuotedPunctuationAndNumpad) {
    const auto profile = built_in_profile();
    const QKeyEvent lower(QEvent::KeyPress, Qt::Key_R, {}, "r");
    const QKeyEvent upper(QEvent::KeyPress, Qt::Key_R, Qt::ShiftModifier, "R");
    EXPECT_TRUE(find(profile, "Next Frame").bindings.front().matches(lower));
    EXPECT_FALSE(find(profile, "Next Frame").bindings.front().matches(upper));
    EXPECT_TRUE(find(profile, "Next Frame (10)").bindings.front().matches(upper));
    const QKeyEvent quote(QEvent::KeyPress, Qt::Key_QuoteDbl, Qt::ShiftModifier, "\"");
    const auto literal = ShortcutProfile::import_text("--- Test ---\nQuoted: '\"'\n");
    ASSERT_TRUE(literal.diagnostics.empty());
    ASSERT_EQ(find(literal, "Quoted").bindings.size(), 1U);
    EXPECT_TRUE(find(literal, "Quoted").bindings.front().matches(quote));
    const QKeyEvent backspace(QEvent::KeyPress, Qt::Key_Backspace, {});
    EXPECT_TRUE(find(profile, "Delete").bindings.back().matches(backspace));
    const QKeyEvent regular(QEvent::KeyPress, Qt::Key_Return, {});
    const QKeyEvent keypad(QEvent::KeyPress, Qt::Key_Enter, Qt::KeypadModifier);
    EXPECT_TRUE(find(profile, "Search").bindings.front().matches(regular));
    EXPECT_FALSE(find(profile, "Search").bindings.front().matches(keypad));
    EXPECT_TRUE(find(profile, "Search").bindings.back().matches(keypad));
}
TEST(Input, CustomRowsAndOverlappingLiteralBindings) {
    auto profile = ShortcutProfile::import_text("--- DynaMo ---\nphysical: A\nliteral: 'a'\n");
    profile.actions.push_back({"Future", "Unassigned", {}, {}});
    const auto roundtrip = ShortcutProfile::deserialize(profile.serialize());
    ASSERT_TRUE(roundtrip);
    EXPECT_EQ(roundtrip->serialize(), profile.serialize());
    ActionRegistry actions;
    const auto no_op = [](Trigger) {};
    EXPECT_TRUE(actions.add({"physical", "Physical", {}, {}, InputContext::viewport, false, false, no_op}));
    EXPECT_TRUE(actions.add({"literal", "Literal", {}, {}, InputContext::viewport, false, false, no_op}));
    const ShortcutManager manager(actions, *roundtrip);
    ASSERT_EQ(manager.conflicts().size(), 1);
    EXPECT_TRUE(manager.conflicts().front().startsWith("Viewport:"));
    const QKeyEvent key(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, "a");
    EXPECT_EQ(manager.match(key, InputContext::viewport), nullptr);
}
TEST(Input, ExactShiftTakesPrecedenceOverPlusAlias) {
    ActionRegistry actions;
    const auto no_op = [](Trigger) {};
    ASSERT_TRUE(actions.add({"up", "Up", {}, {}, InputContext::viewport, false, false, no_op}));
    ASSERT_TRUE(actions.add({"up5", "Up 5", {}, {}, InputContext::viewport, false, false, no_op}));
    const auto profile = ShortcutProfile::import_text("--- DynaMo ---\nup: PLUS\nup5: shift + PLUS\n");
    const ShortcutManager shortcuts(actions, profile);
    const QKeyEvent plain(QEvent::KeyPress, Qt::Key_Plus, {}, "+");
    const QKeyEvent shifted(QEvent::KeyPress, Qt::Key_Plus, Qt::ShiftModifier, "+");
    ASSERT_TRUE(shortcuts.match(plain, InputContext::viewport));
    ASSERT_TRUE(shortcuts.match(shifted, InputContext::viewport));
    EXPECT_EQ(shortcuts.match(plain, InputContext::viewport)->id, "up");
    EXPECT_EQ(shortcuts.match(shifted, InputContext::viewport)->id, "up5");
    EXPECT_TRUE(shortcuts.conflicts().isEmpty());
}
TEST(Input, ModeAvailabilityAcrossBoundActionsAndShortcuts) {
    ActionRegistry actions;
    QMenu menu;
    QAction toolbar;
    int setup_presses = 0, releases = 0, animate_presses = 0;
    auto* create = actions.menu(menu, {"setup.create", "Create", {}, {}, InputContext::viewport, false, true,
        [&](Trigger trigger) { trigger == Trigger::press ? ++setup_presses : ++releases; }, {}, EditorMode::setup});
    ASSERT_TRUE(create);
    actions.bind(toolbar, "setup.create");
    ASSERT_TRUE(actions.add({"animate.key", "Key", {}, {}, InputContext::viewport, false, false,
        [&](Trigger) { ++animate_presses; }, {}, EditorMode::animate}));
    const auto profile = ShortcutProfile::import_text("--- DynaMo ---\nsetup.create: A\nanimate.key: A\n");
    const ShortcutManager shortcuts(actions, profile);
    const QKeyEvent key(QEvent::KeyPress, Qt::Key_A, {}, "a");
    EXPECT_TRUE(shortcuts.conflicts().isEmpty());
    ASSERT_TRUE(shortcuts.match(key, InputContext::viewport));
    EXPECT_EQ(shortcuts.match(key, InputContext::viewport)->id, "setup.create");
    create->trigger();
    toolbar.trigger();
    EXPECT_EQ(setup_presses, 2);
    actions.set_mode(EditorMode::animate);
    EXPECT_FALSE(create->isEnabled());
    EXPECT_FALSE(toolbar.isEnabled());
    EXPECT_FALSE(actions.invoke("setup.create"));
    EXPECT_TRUE(actions.invoke("setup.create", Trigger::release));
    EXPECT_EQ(releases, 1);
    ASSERT_TRUE(shortcuts.match(key, InputContext::viewport));
    EXPECT_EQ(shortcuts.match(key, InputContext::viewport)->id, "animate.key");
    EXPECT_TRUE(actions.invoke("animate.key"));
    EXPECT_EQ(animate_presses, 1);
    actions.set_mode(EditorMode::setup);
    EXPECT_TRUE(create->isEnabled());
    EXPECT_TRUE(toolbar.isEnabled());
    EXPECT_FALSE(actions.invoke("animate.key"));
}
TEST(Input, BoundMarksFollowEveryWayToChangeAState) {
    ActionRegistry actions;
    bool world = true;
    QAction local_button, world_button, toggle_row;
    ASSERT_TRUE(actions.add({"axes.local", "Local", {}, {}, InputContext::viewport, false, false,
        [&](Trigger) { world = false; }, {}, {}, [&] { return !world; }}));
    ASSERT_TRUE(actions.add({"axes.world", "World", {}, {}, InputContext::viewport, false, false,
        [&](Trigger) { world = true; }, {}, {}, [&] { return world; }}));
    ASSERT_TRUE(actions.add({"axes.toggle", "Use World", {}, {}, InputContext::viewport, false, false,
        [&](Trigger) { world = !world; }, {}, {}, [&] { return world; }}));
    actions.bind(local_button, "axes.local");
    actions.bind(world_button, "axes.world");
    actions.bind(toggle_row, "axes.toggle");
    const auto shows = [&](bool expected) {
        return world == expected && world_button.isChecked() == expected && toggle_row.isChecked() == expected &&
            local_button.isChecked() != expected;
    };
    EXPECT_TRUE(shows(true));
    // A key and the search call invoke. A button and a menu trigger their own control.
    EXPECT_TRUE(actions.invoke("axes.local"));
    EXPECT_TRUE(shows(false));
    toggle_row.trigger();
    EXPECT_TRUE(shows(true));
    local_button.trigger();
    EXPECT_TRUE(shows(false));
    // The chosen one stays chosen when it is pressed again.
    local_button.trigger();
    EXPECT_TRUE(shows(false));
}
TEST(Input, ContextConflictsAndReset) {
    ActionRegistry actions;
    const auto no_op = [](Trigger) {};
    EXPECT_TRUE(
        actions.add({"global", "Undo", "General", "Undo", InputContext::global, false, false, no_op}));
    EXPECT_FALSE(
        actions.add({"global", "Again", "General", "Undo", InputContext::global, false, false, no_op}));
    EXPECT_TRUE(
        actions.add({"local", "Undo", "General", "Undo", InputContext::viewport, false, false, no_op}));
    ShortcutManager shortcuts(actions, built_in_profile());
    const QKeyEvent key(QEvent::KeyPress, Qt::Key_Z, primary_modifier(), "z");
    ASSERT_TRUE(shortcuts.match(key, InputContext::viewport));
    EXPECT_EQ(shortcuts.match(key, InputContext::viewport)->id, "local");
    EXPECT_EQ(shortcuts.match(key, InputContext::tree)->id, "global");
    EXPECT_EQ(shortcuts.match(key, InputContext::text), nullptr);
    EXPECT_TRUE(
        actions.add({"other", "Other", "General", "Undo", InputContext::viewport, false, false, no_op}));
    shortcuts.reset();
    EXPECT_EQ(shortcuts.conflicts().size(), 1);
    EXPECT_EQ(shortcuts.match(key, InputContext::viewport), nullptr);
    const auto legacy = ShortcutProfile::deserialize(
        R"({"version":1,"name":"Imported Profile","actions":[
            {"category":"General","action":"Undo","bindings":["cmd + D"]},
            {"category":"Future","action":"Local Extension","bindings":[]}
        ]})");
    ASSERT_TRUE(legacy);
    EXPECT_EQ(legacy->name, "Imported Profile");
    EXPECT_EQ(legacy->actions.size(), 2U);
    shortcuts.use_profile(*legacy);
    EXPECT_EQ(shortcuts.match(key, InputContext::global), nullptr);
    const QKeyEvent reassigned(QEvent::KeyPress, Qt::Key_D, primary_modifier(), "d");
    ASSERT_TRUE(shortcuts.match(reassigned, InputContext::global));
    EXPECT_EQ(shortcuts.match(reassigned, InputContext::global)->id, "global");
    shortcuts.reset();
    EXPECT_TRUE(shortcuts.match(key, InputContext::global));
}
TEST(Input, MenuNavigationProtectsTextAndAltChords) {
    QWidget root, viewport(&root);
    QLineEdit text(&root);
    int opened = 0;
    ActionRegistry actions;
    actions.add({"editor.main_menu", "DynaMo Main Menu", "Menu", {}, InputContext::global, false, false,
                 [&](Trigger) { ++opened; }});
    ShortcutManager shortcuts(actions, built_in_profile());
    InputRouter router(actions, shortcuts, root, viewport, [] {});
    QKeyEvent f10(QEvent::KeyPress, Qt::Key_F10, {});
    QKeyEvent alt(QEvent::KeyPress, Qt::Key_Alt, Qt::AltModifier);
    QKeyEvent release(QEvent::KeyRelease, Qt::Key_Alt, {});
    QKeyEvent chord(QEvent::KeyPress, Qt::Key_X, Qt::AltModifier);
    EXPECT_FALSE(router.eventFilter(&viewport, &f10));
    router.enable_menu_navigation(true);
    EXPECT_FALSE(router.eventFilter(&text, &f10));
    EXPECT_TRUE(router.eventFilter(&viewport, &f10));
    router.eventFilter(&viewport, &alt);
    router.eventFilter(&viewport, &chord);
    router.eventFilter(&viewport, &release);
    EXPECT_EQ(opened, 1);
    router.eventFilter(&viewport, &alt);
    EXPECT_TRUE(router.eventFilter(&viewport, &release));
    EXPECT_EQ(opened, 2);
}

TEST(Input, RouterIsolatesTextAndModalAndRestoresHeldAction) {
    QWidget root, viewport(&root);
    QLineEdit text(&root);
    int presses = 0, releases = 0, cancellations = 0, saves = 0;
    ActionRegistry actions;
    actions.add({"pan", "Pan", "General", "Pan Drag", InputContext::viewport, false, true, [&](Trigger t) {
                     if (t == Trigger::press)
                         ++presses;
                     else
                         ++releases;
                 }});
    actions.add({"save", "Save", "Menu", "Save Project", InputContext::global, false, false,
                 [&](Trigger) { ++saves; }});
    ShortcutManager shortcuts(actions, built_in_profile());
    InputRouter router(actions, shortcuts, root, viewport, [&] { ++cancellations; });
    QKeyEvent press(QEvent::KeyPress, Qt::Key_J, {}, "j");
    QKeyEvent repeat(QEvent::KeyPress, Qt::Key_J, {}, "j", true);
    QKeyEvent release(QEvent::KeyRelease, Qt::Key_J, {}, "j");
    QKeyEvent save(QEvent::KeyPress, Qt::Key_S, primary_modifier(), "s");
    EXPECT_FALSE(router.eventFilter(&text, &save));
    EXPECT_EQ(saves, 0);
    EXPECT_TRUE(router.eventFilter(&viewport, &press));
    EXPECT_TRUE(router.eventFilter(&viewport, &repeat));
    EXPECT_TRUE(router.eventFilter(&viewport, &release));
    EXPECT_EQ(presses, 1);
    EXPECT_EQ(releases, 1);
    EXPECT_TRUE(router.eventFilter(&viewport, &press));
    QFocusEvent focus(QEvent::FocusOut);
    EXPECT_FALSE(router.eventFilter(&viewport, &focus));
    EXPECT_EQ(releases, 2);
    EXPECT_EQ(cancellations, 1);
    QDialog dialog(&root);
    dialog.setModal(true);
    dialog.show();
    EXPECT_FALSE(router.eventFilter(&viewport, &save));
    dialog.hide();
    EXPECT_TRUE(router.eventFilter(&viewport, &save));
    EXPECT_EQ(saves, 1);
}
TEST(Input, ShortcutHintMatchesReferenceAndUpdatesWithProfile) {
    ActionRegistry actions;
    const auto no_op = [](Trigger) {};
    ASSERT_TRUE(actions.add({"tool.translate", "Translate", "Tools", "Translate Tool", InputContext::viewport,
                             false, false, no_op}));
    ASSERT_TRUE(actions.add({"history.undo", "Undo", "General", "Undo", InputContext::global, false, false, no_op}));
    ASSERT_TRUE(actions.add({"viewport.flip_horizontal", "Flip View Horizontally", "General", "",
                             InputContext::viewport, false, false, no_op}));
    ShortcutManager shortcuts(actions, built_in_profile());
    EXPECT_EQ(shortcuts.binding_text("tool.translate"), QStringLiteral("V"));
    EXPECT_EQ(shortcuts.binding_text("history.undo"), QStringLiteral("cmd + Z"));
    EXPECT_TRUE(shortcuts.binding_text("viewport.flip_horizontal").isEmpty());
    EXPECT_TRUE(shortcuts.binding_text("missing.action").isEmpty());
    const auto imported = ShortcutProfile::import_text("--- Tools ---\nTranslate Tool: shift + V\n");
    ASSERT_TRUE(imported.diagnostics.empty());
    shortcuts.use_profile(imported);
    EXPECT_EQ(shortcuts.binding_text("tool.translate"), QStringLiteral("shift + V"));
    shortcuts.reset();
    EXPECT_EQ(shortcuts.binding_text("tool.translate"), QStringLiteral("V"));
}
TEST(Input, PointerGestureClassification) {
    EXPECT_EQ(gesture(Qt::RightButton, false, false, false, false, false), GestureBinding::last_tool);
    EXPECT_EQ(gesture(Qt::RightButton, false, false, false, true, false), GestureBinding::pan);
    EXPECT_EQ(gesture(Qt::RightButton, true, false, false, true, false), GestureBinding::zoom);
    EXPECT_EQ(gesture(Qt::MiddleButton, false, false, false, true, false), GestureBinding::box);
    EXPECT_EQ(gesture(Qt::LeftButton, true, false, false, false, false), GestureBinding::select);
    EXPECT_EQ(gesture(Qt::LeftButton, true, false, false, true, false), GestureBinding::box);
    EXPECT_EQ(gesture(Qt::LeftButton, false, true, false, true, false), GestureBinding::pan);
    EXPECT_EQ(gesture(Qt::LeftButton, false, false, true, true, false), GestureBinding::zoom);
}
} // namespace
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    if (app.arguments().contains(QStringLiteral("--measure-dispatch"))) {
        ActionRegistry actions;
        actions.add({"redo", "Redo", "General", "Redo", InputContext::global, false, false, [](Trigger) {}});
        actions.add({"selection.clear", "Deselect", "Selection", "Deselect", InputContext::viewport, false,
                     false, [](Trigger) {}});
        ShortcutManager shortcuts(actions, built_in_profile());
        QKeyEvent matched(QEvent::KeyPress, Qt::Key_Y, primary_modifier(), "y");
        QKeyEvent missed(QEvent::KeyPress, Qt::Key_A, {}, "a");
        constexpr int samples = 1'000'000;
        for (const auto context : {InputContext::viewport, InputContext::text}) {
            for (const auto* key : {&matched, &missed}) {
                int count = 0;
                QElapsedTimer time;
                time.start();
                for (int i = 0; i < samples; ++i)
                    count += shortcuts.match(*key, context) != nullptr;
                std::cout << (context == InputContext::viewport ? "viewport" : "text") << ' '
                          << (key == &matched ? "bound" : "unbound") << ' '
                          << static_cast<double>(time.nsecsElapsed()) / samples << " ns per lookup, " << count
                          << " matches\n";
            }
        }
        return 0;
    }
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
