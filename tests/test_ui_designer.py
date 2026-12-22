"""Tests for tools/dynamo_ui_designer.py (deterministic UI design intake)."""

from __future__ import annotations

import sys
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))

import dynamo_ui_designer as designer  # noqa: E402


class StringValueTests(unittest.TestCase):
    def test_plain_and_adjacent_literals(self):
        self.assertEqual(designer.string_value('"Plain"'), "Plain")
        self.assertEqual(designer.string_value('"a" "b"'), "ab")

    def test_qt_wrappers(self):
        self.assertEqual(designer.string_value('QStringLiteral("New Bone…")'), "New Bone…")
        self.assertEqual(designer.string_value('QString::fromLatin1("Move")'), "Move")

    def test_non_literal(self):
        self.assertIsNone(designer.string_value("id"))
        self.assertIsNone(designer.string_value('QStringLiteral(id)'))


class MaskTests(unittest.TestCase):
    def test_preserves_length_and_blanks_string_content(self):
        text = 'a = "hello \\"q\\""; b = R"tag(raw)tag"; // c "\nd'
        masked = designer.mask(text)
        self.assertEqual(len(masked), len(text))
        self.assertNotIn("hello", masked)
        self.assertNotIn("raw", masked)
        self.assertNotIn("// c", masked)
        self.assertTrue(masked.startswith("a = "))
        self.assertTrue(masked.endswith("d"))


class BalancedTests(unittest.TestCase):
    def test_nested_calls(self):
        text = 'f(a, g(b, c), d)'
        self.assertEqual(designer.balanced(text, 1), len(text) - 1)


class ExpansionTests(unittest.TestCase):
    def test_items_id_uses_fixed_prefix_and_loop_variable(self):
        text = ('for (const auto& [id, name, delta] : std::array{std::tuple{"draw_order_down", "Draw Order Down", -1}}) {\n'
                '  actions_.add({QStringLiteral("editor.selection.") + QString::fromLatin1(id), '
                'QString::fromLatin1(name), "Selection"});\n}')
        start = text.index("{QStringLiteral")
        expanded = designer.items_id(text, start)
        self.assertIsNotNone(expanded)
        prefix, entries = expanded
        self.assertEqual(prefix, "editor.selection.")
        self.assertEqual([(e[0], e[1]) for e in entries],
                         [("editor.selection.draw_order_down", "Draw Order Down")])

    def test_mixed_id_expands_tuple_list(self):
        text = ('for (const auto& [id, label, menu] : std::array{std::tuple{"mesh.x", "X", "Rig"},\n'
                '                                                     std::tuple{"mesh.y", "Y", "Mesh"}}) {\n'
                '  registry.menu(*menu, {id, label, edit ? "Rig" : "Mesh"});\n}')
        start = text.index("{id, label")
        expanded = designer.mixed_id(text, start)
        self.assertIsNotNone(expanded)
        prefix, entries = expanded
        self.assertEqual([(e[0], e[1]) for e in entries],
                         [("mesh.x", "X"), ("mesh.y", "Y")])


class SurfaceInventoryTests(unittest.TestCase):
    def test_inventory_snapshot_shape(self):
        snapshot = designer.inventory_snapshot()
        self.assertEqual(snapshot["schema"], "dynamo.ui-inventory/1")
        actions = snapshot["actions"]
        ids = [a["id"] for a in actions]
        self.assertEqual(len(ids), len(set(ids)), "action ids must be unique")
        self.assertEqual(len(snapshot["docks"]), 8)
        self.assertEqual(len(snapshot["toolbar"]), 15)
        self.assertEqual(len(snapshot["viewport_panel"]["display"]), 7)
        self.assertEqual(len(snapshot["viewport_panel"]["view"]), 5)
        homes = set(snapshot["menus"])
        self.assertEqual(homes, {a["home"] for a in actions})
        for action in actions:
            dynamic = [d["id"] for d in snapshot["dynamic_actions"] if action["id"] in d.get("representative_ids", [])]
            if not dynamic:
                self.assertTrue(designer.ACTION_ID.match(action["id"]), action["id"])
            self.assertTrue(action["label"], action["id"])
            self.assertIn(action["home"], homes)
            self.assertIn(action["ui_owner"], {"tools-panel", "viewport-panel", "dialog", "menu"})
        self.assertEqual(sum(a["ui_owner"] == "tools-panel" for a in actions), 15)
        self.assertEqual(sum(a["ui_owner"] == "viewport-panel" for a in actions), 12)
        self.assertEqual(sum(not a["menu_entry"] for a in actions), 27)
        for action in actions:
            self.assertEqual(action["menu_entry"],
                             action["ui_owner"] not in {"tools-panel", "viewport-panel"}, action["id"])

    def test_every_action_has_one_home(self):
        catalog = designer.read("editor/input/command_catalog.cpp")
        homes = re.findall(r'\{"([a-z0-9_.]+)", CommandHome::([a-z_]+)\}', catalog)
        placed = [action_id for action_id, _ in homes]
        self.assertEqual(len(placed), len(set(placed)), "an action has two homes")
        prefixes = tuple(re.findall(r'"([a-z.]+\.)"', catalog[catalog.index("Numbered selection groups"):]
                                    .split("return CommandHome::shortcut", 1)[0]))
        self.assertIn("editor.tree.", prefixes)
        ids = {a["id"] for a in designer.inventory_snapshot()["actions"]}
        self.assertEqual(sorted(i for i in ids - set(placed) if not i.startswith(prefixes)), [],
                         "registered actions without a home")
        self.assertEqual(sorted(set(placed) - ids), [], "homes for actions that no longer exist")

    def test_add_and_item_menus_hold_their_commands(self):
        catalog = designer.read("editor/input/command_catalog.cpp")
        menus = designer.read("editor/application/hierarchy_menus.hpp")
        controls = designer.read("editor/application/rig_controls.hpp")
        item_menu = controls[controls.index("void populate_type_menu("):controls.index("void add(QMenu* menu, QString id")]
        for home, source in (("add", menus), ("item_menu", item_menu + menus)):
            ids = re.findall(r'\{"([a-z0-9_.]+)", CommandHome::' + home + r"\}", catalog)
            self.assertTrue(ids)
            self.assertEqual([i for i in ids if f'"{i}"' not in source], [], home)

    def test_window_and_tree_actions_are_listed(self):
        by_id = {a["id"]: a for a in designer.inventory_snapshot()["actions"]}
        self.assertEqual(by_id["settings.editor"]["home"], "Settings")
        for action_id in ("editor.about", "editor.quit", "editor.main_menu", "editor.command_search"):
            self.assertEqual(by_id[action_id]["home"], "Application")
        for action_id in ("editor.tree.search_next", "editor.tree.parent", "editor.tree.next_sibling_bone"):
            self.assertEqual(by_id[action_id]["home"], "Hierarchy")
        for action_id in ("editor.selection.draw_order_top", "animation.interpolation.bezier.graph"):
            self.assertIn(action_id, by_id)

    def test_every_toolbar_action_has_a_row(self):
        snapshot = designer.inventory_snapshot()
        ids = {a["id"] for a in snapshot["actions"]}
        missing = [t["id"] for t in snapshot["toolbar"] if t["id"] not in ids]
        self.assertEqual(missing, [])

    def test_known_registration_sites(self):
        by_id = {a["id"]: a for a in designer.inventory_snapshot()["actions"]}
        self.assertEqual(by_id["character.pose_mode"]["home"], "Rig")
        self.assertEqual(by_id["character.pose_mode"]["mode"],
                         {"setup": True, "animate": False, "basis": "literal"})
        self.assertEqual(by_id["history.undo"]["home"], "View")
        self.assertEqual(by_id["rig.create"]["label"], "New Skeleton…")
        self.assertEqual(by_id["rig.create"]["home"], "Rig")
        self.assertIn("animation.", by_id["animation.mode"]["id"])
        self.assertIn("workspace.rigging", by_id)
        self.assertEqual(by_id["view.tree"]["home"], "Views")
        self.assertEqual(by_id["view.tools"]["home"], "Views")
        self.assertEqual(by_id["view.viewport_display"]["label"], "Viewport Display")
        self.assertEqual(by_id["viewport.grid"]["ui_owner"], "viewport-panel")
        self.assertEqual(by_id["settings.viewport"]["ui_owner"], "dialog")
        self.assertEqual(by_id["tool.translate"]["home"], "View")
        self.assertEqual(by_id["tool.translate"]["ui_owner"], "tools-panel")
        self.assertFalse(by_id["tool.translate"]["menu_entry"])
        self.assertFalse(by_id["viewport.grid"]["menu_entry"])
        self.assertFalse(by_id["animation.mode"]["menu_entry"])
        self.assertTrue(by_id["view.tools"]["menu_entry"])
        self.assertTrue(by_id["settings.shortcuts"]["menu_entry"])

    def test_animation_menu_groups_cover_registered_actions(self):
        snapshot = designer.inventory_snapshot()
        by_id = {a["id"]: a for a in snapshot["actions"]}
        sections = snapshot["menu_groups"]["Animation"]
        self.assertEqual([s["title"] for s in sections],
                         ["Playback", "Keying", "Keys", "Clip", "Audio", "Timeline"])
        seen = []
        for section in sections:
            self.assertTrue(section["object_name"].startswith("dynamo.animation-menu."))
            for entry in section["entries"]:
                if entry["separator"]:
                    continue
                action_id = entry["action"]
                seen.append(action_id)
                self.assertEqual(by_id[action_id]["home"], "Animation")
                self.assertTrue(by_id[action_id]["menu_entry"])
                self.assertEqual(by_id[action_id]["menu_section"], section["title"])
        self.assertEqual(len(seen), 73)
        self.assertEqual(len(seen), len(set(seen)))

    def test_all_grouped_menus_match_designed_sections(self):
        snapshot = designer.inventory_snapshot()
        by_id = {a["id"]: a for a in snapshot["actions"]}
        expected = {
            "Animation": ["Playback", "Keying", "Keys", "Clip", "Audio", "Timeline"],
            "File": ["Project", "Recent and Welcome", "Import and Merge", "Export and Preview", "Scripting"],
            "View": ["Selection", "Tools", "Mesh", "Deformation", "Weights", "Viewport"],
            "Rig": ["Bones and Objects", "Constraints", "Slots", "Attachments", "Skins", "Characters", "Pose"],
            "Mesh": ["Geometry", "Deformation and Controls", "Warp", "FFD"],
            "Workspace": ["Presets", "Custom"],
            "Views": ["Docks", "Panels", "Animation"],
        }
        counts = {"Animation": 73, "File": 12, "View": 55, "Rig": 58, "Mesh": 34, "Workspace": 10, "Views": 17}
        self.assertEqual(list(snapshot["menu_groups"]), list(expected))
        object_names = []
        for home, titles in expected.items():
            sections = snapshot["menu_groups"][home]
            self.assertEqual([s["title"] for s in sections], titles)
            seen = []
            for section in sections:
                self.assertTrue(section["object_name"].startswith("dynamo."))
                object_names.append(section["object_name"])
                self.assertTrue(any(not e["separator"] for e in section["entries"]))
                for entry in section["entries"]:
                    if entry["separator"]:
                        continue
                    action_id = entry["action"]
                    self.assertIn(action_id, by_id)
                    self.assertTrue(by_id[action_id]["menu_entry"], action_id)
                    seen.append(action_id)
            self.assertEqual(len(seen), counts[home], home)
            self.assertEqual(len(seen), len(set(seen)), home)
        self.assertEqual(len(object_names), len(set(object_names)))
        self.assertEqual(snapshot["menu_prebuilt"]["Workspace"], [{
            "title": "Animation Dock Width",
            "object_name": "dynamo.workspace-menu.animation-dock-width",
            "options": ["Full window", "Under viewport"],
        }])
        for action_id, section in {
            "view.slot_color": "Panels",
            "diagnostics.panel": "Docks",
            "mesh.show_tools": "Geometry",
            "selection.manage_groups": "Selection",
            "character.pose_mode": "Pose",
        }.items():
            self.assertEqual(by_id[action_id]["menu_section"], section, action_id)

    def test_markdown_render_is_deterministic(self):
        snapshot = designer.inventory_snapshot()
        first = designer.render_markdown(snapshot)
        second = designer.render_markdown(designer.inventory_snapshot())
        self.assertEqual(first, second)
        self.assertIn("## Panel and surface placement rule", first)
        self.assertIn("| Tools panel |", first)
        self.assertIn("| Viewport panel |", first)
        self.assertIn("| Side dock panel |", first)
        self.assertIn("| Viewport |", first)
        self.assertIn("| Menu and shortcut |", first)
        self.assertIn("## Tools panel", first)
        self.assertIn("## Viewport panel", first)
        self.assertIn("## Grouped menus", first)
        self.assertIn("### Animation", first)
        self.assertIn("`dynamo.animation-menu.playback`", first)
        self.assertIn("### View", first)
        self.assertIn("Pre-built nested submenu **Animation Dock Width**", first)
        self.assertIn("## Adopted decisions", first)
        self.assertIn("| Menu entry |", first)
        for action in snapshot["actions"]:
            self.assertIn(f"`{action['id']}`", first)


class FindingsTests(unittest.TestCase):
    def test_findings_are_deterministic_and_mark_drafts(self):
        import tempfile
        snapshot = designer.inventory_snapshot()
        with tempfile.TemporaryDirectory() as tmp:
            first = designer.findings(snapshot, {"captures": [], "available": False}, Path(tmp))
            second = designer.findings(snapshot, {"captures": [], "available": False}, Path(tmp))
        self.assertEqual(first, second)
        self.assertIn("Accepted surface and visual decisions live in `docs/design/EDITOR_VISUAL_SYSTEM.md`", first)
        self.assertIn("No capture present", first)


if __name__ == "__main__":
    unittest.main()
