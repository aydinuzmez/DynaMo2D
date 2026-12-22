#!/usr/bin/env python3
"""UI design intake for the DynaMo editor.

``inventory`` derives the editor action table from the ``ActionRegistry`` registration
sites. ``capture`` runs the editor's own workspace capture driver
(``foundation_editor --capture-workspaces DIR``) in an authorized desktop session.
``findings`` turns the layout facts and captures into draft design findings.
``run`` does all three. The tool never edits product sources, user preferences or
published state, and it does not call a model.

Codex roles (docs/development/AGENT_WORKFLOW.md) work read-only, so the Lead runs this
tool and hands the written documents to the ``dynamo_ui_designer`` role.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
INVENTORY_MD = Path("docs/design/UI_INVENTORY.md")
INVENTORY_JSON = Path("docs/design/ui-inventory.json")
DATA_DIR = Path("docs/design/ui-designer")

PRESETS = (
    ("Rigging", "rigging"),
    ("Animation", "animation"),
    ("Mesh Editing", "mesh_editing"),
    ("Weight Painting", "weight_painting"),
    ("Deformation", "deformation"),
    ("Rig Controls", "rig_controls"),
)

# Registration entry points, relative to the repository root. Each entry point owns one
# menu variable and its own literal action objects. Other functions re-add an action to
# a dialog-local menu and do not define a home.
ENTRY_POINTS = (
    ("editor/application/rig_controls.hpp", "RigControls", "Rig",
     r"RigControls\s*\([^;{}]*\)\s*(?=\s*:)", "ctor"),
    ("editor/application/mesh_editor.cpp", "register_mesh_editor", "Mesh",
     r"void\s+register_mesh_editor\s*\([^)]*\)\s*\{", "register"),
    ("editor/application/animation_panel.cpp", "AnimationPanel", "Animation",
     r"AnimationPanel::AnimationPanel\s*\([^)]*\)\s*:[^;]*?\{", "ctor"),
    ("editor/application/animation_panel.cpp", "register_views", "Views",
     r"register_views\s*\(", "register"),
    ("editor/viewport/viewport.cpp", "register_input", "View",
     r"void\s+Viewport::register_input\s*\([^)]*\)\s*\{", "register"),
    ("editor/application/main.cpp", "setup_files", "File",
     r"void\s+setup_files\s*\([^)]*\)\s*\{", "register"),
    ("editor/application/main.cpp", "register_display_settings", "Settings",
     r"void\s+register_display_settings\s*\((?:.|\n)*?\)\s*\{", "register"),
    ("editor/application/main.cpp", "register_editor_preferences", "Settings",
     r"void\s+register_editor_preferences\s*\((?:.|\n)*?\)\s*\{", "register"),
    ("editor/application/shortcut_settings.cpp", "register_shortcut_settings", "Settings",
     r"QMenu&\s+register_shortcut_settings\s*\((?:.|\n)*?\)\s*\{", "register"),
    ("editor/application/workspaces.cpp", "Workspaces", "Workspace",
     r"Workspaces::Workspaces\s*\([^)]*\)\s*:[^{]*\{", "ctor"),
)

TOOLBAR_IDS = (
    "animation.mode", "tool.translate", "tool.rotate", "tool.scale", "tool.shear", "tool.create",
    "mesh.viewport_vertices", "mesh.viewport_edges", "mesh.viewport_faces", "mesh.viewport_uv",
    "mesh.viewport_split", "tool.weights", "mesh.viewport_warp", "animation.play_forward",
    "workspace.maximize_viewport",
)
TOOLBAR_LABELS = {
    "animation.mode": "Setup", "tool.translate": "Move", "tool.rotate": "Rotate", "tool.scale": "Scale",
    "tool.shear": "Shear", "tool.create": "Create", "mesh.viewport_vertices": "Vertices",
    "mesh.viewport_edges": "Edges", "mesh.viewport_faces": "Faces", "mesh.viewport_uv": "UV",
    "mesh.viewport_split": "Split Edge", "tool.weights": "Weights", "mesh.viewport_warp": "Warp",
    "animation.play_forward": "Play", "workspace.maximize_viewport": "Focus View",
}
TOOL_PANEL_SECTIONS = (
    ("Mode", ("animation.mode",)),
    ("Transform", ("tool.translate", "tool.rotate", "tool.scale", "tool.shear", "tool.create")),
    ("Mesh", ("mesh.viewport_vertices", "mesh.viewport_edges", "mesh.viewport_faces", "mesh.viewport_uv",
              "mesh.viewport_split", "mesh.viewport_warp")),
    ("Paint", ("tool.weights",)),
    ("View", ("animation.play_forward", "workspace.maximize_viewport")),
)
VIEWPORT_PANEL_DISPLAY = (
    ("grid", "viewport.grid"), ("overlays", "viewport.overlays"), ("bones", "editor.options.show_bones"),
    ("bone_names", "editor.options.bone_names"), ("wireframe", "viewport.wireframe"),
    ("nearest", "viewport.filter"), ("light_background", "viewport.background"),
)
VIEWPORT_PANEL_VIEW = (
    ("viewport.frame_all", "Zoom To Fit"), ("viewport.zoom_100", "100%"),
    ("viewport.frame_selection", "Frame Selection"), ("viewport.flip_horizontal", "Flip Horizontally"),
    ("viewport.reload_images", "Reload Images"),
)
VIEWPORT_PANEL_IDS = (tuple(entry[1] for entry in VIEWPORT_PANEL_DISPLAY) +
                      tuple(entry[0] for entry in VIEWPORT_PANEL_VIEW))

# Fixed view toggles registered in a loop in main.cpp (views menu).
VIEW_LOOP = (
    ("editor/application/main.cpp", "try_views", "Views"),
    ("editor/viewport/viewport.cpp", "register_views", "Views"),
)

DOCKS = (
    ("hierarchy", "Rig hierarchy", "Shared tree: project objects and, in Animate, key state"),
    ("inspector", "Inspector", "Typed properties of the current selection"),
    ("toolsPanel", "Tools", "Persistent mode, transform, mesh, paint and view tool groups bound to the ActionRegistry"),
    ("viewportPanel", "Viewport", "Display preferences and quick view commands for the active viewport"),
    ("animation", "Animation", "Dope sheet and graph tabs on one dock"),
    ("rigControls", "Rig controls", "Custom control selection; tabbed with Viewport Display"),
    ("diagnostics", "Metrics and Diagnostics", "Status and metrics"),
    ("pythonConsole", "Python Console", "Trusted Python authoring; tabbed with Animation when enabled"),
)
LAYOUT_FACTS = (
    "Initial window 1280 x 800 (`main.cpp` window.resize); the first layout activation applies a preset.",
    "Stable dock identity: Tools above Hierarchy on the left (280 px wide), Inspector above Viewport on the "
    "right (320 px wide) with Rig Controls tabbed with Viewport, and Animation, Console and Diagnostics on "
    "the bottom.",
    "Presets change visibility and the active tab only. Hierarchy, Inspector, Tools and Viewport stay visible "
    "in every preset; Weight Painting keeps the hierarchy for weight-focused object selection.",
    "Animation opens in Animation and Deformation; Rig Controls opens and raises Rig Controls. Animation "
    "timeline height hint is 220 px in Setup and 240 px in Animate.",
    "The former top authoring toolbar is the dockable Tools panel with the same actions and per-preset "
    "visibility; Viewport display checkboxes and quick view actions live in the Viewport panel.",
    "The Tools panel Mode row is followed by a read-only, non-focusable single-line context label "
    "(`dynamo.authoring-context`) that identifies the selected rig, preview character, active clip and "
    "compatibility feedback; full text is retained in its tooltip and accessible metadata.",
    "Panel-owned tool and display actions are registered on the ActionRegistry without duplicate menu items; "
    "shortcuts and Shortcut Settings keep them reachable. Menus keep one-shot commands and Views panel toggles.",
    "One top-level Settings menu holds Keyboard Shortcuts, Editor Preferences and Viewport Preferences; "
    "shortcut_settings.cpp creates or reuses the menu and main.cpp adds editor and display settings.",
)
# Primary sections for grouped top-level menus. The first action list is the menu's root entries.
MENU_GROUPS = {
    "Animation": (
        ("Playback", "dynamo.animation-menu.playback", (
            "animation.play_reverse", "animation.pause", "animation.restart", "animation.stop", "animation.repeat", None,
            "animation.focus_playhead", "animation.seek_start", "animation.seek_end", None,
            "animation.first_key", "animation.previous_key", "animation.next_key", "animation.last_key", None,
            "animation.previous_frame", "animation.next_frame", "animation.back_10", "animation.forward_10", None,
            "animation.snap", "animation.loop_start", "animation.loop_end", None,
            "animation.playback_speed")),
        ("Keying", "dynamo.animation-menu.keying", (
            "animation.auto_key", "animation.key_edited", "animation.key", None,
            "animation.key_active", "animation.key_selected", "animation.key_tracks", "animation.key_shown", None,
            "animation.physics_reset", "animation.add_property", "animation.copy_bone_pose")),
        ("Keys", "dynamo.animation-menu.keys", (
            "animation.copy_keys", "animation.cut_keys", "animation.paste_keys", "animation.paste_hold",
            "animation.duplicate_keys", "animation.delete_keys", None,
            "animation.offset_time", "animation.scale_time", "animation.reverse_time", None,
            "animation.curve", "animation.interpolation.stepped", "animation.interpolation.linear",
            "animation.interpolation.bezier")),
        ("Clip", "dynamo.animation-menu.clip", (
            "animation.duration", "animation.events", None,
            "animation.track", "animation.remove_track", None,
            "animation.transition", "animation.mix_preview", None,
            "animation.previous_clip", "animation.next_clip", None,
            "animation.ghosting", "animation.ghost_options")),
        ("Audio", "dynamo.animation-menu.audio", (
            "animation.audio_import", "animation.audio_offset", "animation.audio_remove", "animation.audio_export")),
        ("Timeline", "dynamo.animation-menu.timeline", (
            "animation.show_dopesheet", "animation.show_graph", "animation.show_timeline", None,
            "animation.expand_all", "animation.collapse_all", "animation.refresh_tracks", None,
            "animation.sync_time_views", "animation.lock_channels", "animation.select_channel_target", None,
            "animation.timing_shift", "animation.timing_adjust", "animation.timing_offset", None,
            "animation.key_visibility", "animation.key_display_options", "animation.curve_visibility",
            "animation.curve_frame")),
    ),
    "File": (
        ("Project", "dynamo.file-menu.project", (
            "project.open_browse", "project.browse_assets", "project.recover")),
        ("Recent and Welcome", "dynamo.file-menu.recent", (
            "project.welcome", "project.open_recent")),
        ("Import and Merge", "dynamo.file-menu.import", (
            "project.psd_import", "project.psd_reimport", "project.merge")),
        ("Export and Preview", "dynamo.file-menu.export", (
            "project.png_export", "project.atlas", "project.runtime_preview")),
        ("Scripting", "dynamo.file-menu.scripting", (
            "project.python_console",)),
    ),
    "View": (
        ("Selection", "dynamo.view-menu.selection", (
            "selection.all", "selection.clear", None,
            "selection.previous", "selection.next", None,
            "selection.manage_groups")),
        ("Tools", "dynamo.view-menu.tools", (
            "tool.last", None,
            "editor.tools.nudge_up", "editor.tools.nudge_down", "editor.tools.nudge_left", "editor.tools.nudge_right",
            None,
            "editor.tools.nudge_up_10", "editor.tools.nudge_down_10", "editor.tools.nudge_left_10",
            "editor.tools.nudge_right_10")),
        ("Mesh", "dynamo.view-menu.mesh", (
            "mesh.stack_viewport_controls", "mesh.stack_preview", None,
            "mesh.viewport_insert", "mesh.viewport_add_face", "mesh.viewport_delete", "mesh.viewport_flip",
            "mesh.viewport_triangulate", "mesh.viewport_triangulate_outline", None,
            "mesh.viewport_select_boundary_loop", "mesh.viewport_bind_overlay", None,
            "mesh.drag_attachment_uv", "mesh.attachment_uv", "mesh.trace_image", "mesh.generate_hull")),
        ("Deformation", "dynamo.view-menu.deformation", (
            "ffd.translate", "ffd.rotate", "ffd.scale", "ffd.scale_x", "ffd.scale_y", None,
            "ffd.copy_pose", "ffd.paste_pose", "ffd.clear_offsets", "ffd.reset_to_setup", None,
            "ffd.soft.toggle", "ffd.soft.radius", "ffd.soft.exponent", "ffd.foldover_overlay", None,
            "warp.clear_offsets", "warp.reset_to_setup", None,
            "warp.soft.toggle", "warp.soft.radius", "warp.soft.exponent")),
        ("Weights", "dynamo.view-menu.weights", (
            "mesh.viewport_weight_bone", None,
            "mesh.viewport_weight_add", "mesh.viewport_weight_subtract", "mesh.viewport_weight_replace",
            "mesh.viewport_weight_smooth")),
        ("Viewport", "dynamo.view-menu.viewport", (
            "editor.tools.local_axes", "editor.tools.world_axes", "viewport.world_axes", None,
            "viewport.demo")),
    ),
    "Rig": (
        ("Bones and Objects", "dynamo.rig-menu.bones", (
            "rig.bone_duplicate", "selection.rename", "rig.bone_length", "rig.bone_visibility", None,
            "rig.reparent", "rig.bone_compensate", "character.reset_transform", None,
            "selection.delete")),
        ("Constraints", "dynamo.rig-menu.constraints", (
            "rig.aim_create", "rig.ik_create", "rig.constraint_create", "rig.physics_constraint_create",
            "rig.path_constraint_create", None,
            "rig.constraint_configure")),
        ("Slots", "dynamo.rig-menu.slots", (
            "editor.new.new_slot", "rig.slot_configure", "rig.slot_attachment", None,
            "rig.draw_order", "rig.animate_order_top", "rig.animate_order_bottom", None,
            "rig.duplicate")),
        ("Attachments", "dynamo.rig-menu.attachments", (
            "rig.attachment_region", "rig.attachment_mesh", "rig.attachment_path", "rig.attachment_hitbox",
            "rig.attachment_clipping", "rig.attachment_point", None,
            "rig.attachment_configure", "rig.path_configure", "rig.hitbox_configure", "rig.clipping_configure",
            "rig.point_coordinates", "rig.hitbox_bounds", "rig.image_sequence", None,
            "rig.reference_image", "rig.reference_visibility")),
        ("Skins", "dynamo.rig-menu.skins", (
            "editor.new.new_skin", "rig.skin_configure", "rig.skin_select", "rig.skin_default",
            "editor.general.next_skin", "editor.general.previous_skin")),
        ("Characters", "dynamo.rig-menu.characters", (
            "character.link", "character.link_external", "character.preview", "character.show_rigs", None,
            "character.preview_external_animation", "character.refresh", None,
            "character.skin", "character.artwork", "character.mesh_attachment", None,
            "character.translation", "character.length", "character.reset_override",
            "character.make_unique")),
        ("Pose", "dynamo.rig-menu.pose", (
            "character.pose_mode", "character.reset_pose", "character.commit_pose")),
    ),
    "Mesh": (
        ("Geometry", "dynamo.mesh-menu.geometry", (
            "mesh.from_region", None,
            "mesh.inspect_geometry", None,
            "mesh.show_weights", "mesh.show_tools")),
        ("Deformation and Controls", "dynamo.mesh-menu.deformation", (
            "mesh.edit_deformation", "mesh.edit_stack", None,
            "mesh.inspect_stages", None,
            "mesh.stack_viewport_controls", "mesh.stack_preview", None,
            "mesh.show_stack", "mesh.bind_stack_strength", None,
            "mesh.create_drive", "mesh.create_rig_control", "rig.edit_control", None,
            "rig.reset_control", "rig.animate_control")),
        ("Warp", "dynamo.mesh-menu.warp", (
            "mesh.create_warp", "mesh.warp_targets", "mesh.create_warp_point", "mesh.edit_warp_lattice", None,
            "mesh.inspect_warp_lattice")),
        ("FFD", "dynamo.mesh-menu.ffd", (
            "ffd.translate", "ffd.rotate", "ffd.scale", "ffd.scale_x", "ffd.scale_y", None,
            "ffd.copy_pose", "ffd.paste_pose", "ffd.clear_offsets", "ffd.reset_to_setup", None,
            "ffd.soft.toggle", "ffd.soft.radius", "ffd.soft.exponent", "ffd.foldover_overlay")),
    ),
    "Workspace": (
        ("Presets", "dynamo.workspace-menu.presets", (
            "workspace.rigging", "workspace.animation", "workspace.mesh_editing", "workspace.weight_painting",
            "workspace.deformation", "workspace.rig_controls")),
        ("Custom", "dynamo.workspace-menu.custom", (
            "workspace.open_custom", "workspace.save_as", "workspace.rename_custom", "workspace.reset")),
    ),
    "Views": (
        ("Docks", "dynamo.views.docks", (
            "view.tree", "view.inspector", "view.tools", "view.viewport_display", "view.rig_controls",
            "diagnostics.panel")),
        ("Panels", "dynamo.views.panels", (
            "mesh.show_tools", "mesh.show_weights", "rig.skin_select", "view.slot_color", "character.preview")),
        ("Animation", "dynamo.views.animation", (
            "view.animations", "view.playback", "animation.ghosting", None, "animation.show_dopesheet",
            "animation.show_timeline", "animation.show_graph")),
    ),
}
MENU_TOP_LEVEL = {
    "Animation": ("animation.create",),
    "File": ("project.new", "project.open", "project.save", "project.save_as"),
    "View": ("history.undo", "history.redo"),
    "Rig": ("rig.create", "rig.bone_create"),
    "Mesh": ("mesh.edit", "mesh.edit_character_weights"),
    "Workspace": (),
    "Views": (),
}
# Nested submenus built directly in source rather than from registry action ids.
MENU_PREBUILT = {
    "Workspace": (
        ("Animation Dock Width", "dynamo.workspace-menu.animation-dock-width",
         ("Full window", "Under viewport")),
    ),
}

DYNAMIC_GROUPS = (
    ("editor/application/animation_panel.cpp", r"action \+ QString::fromLatin1\(view\)",
     "animation.<interpolation>", "Animation", "Interpolation choices for the selected keys; one id per mode."),
    ("editor/application/animation_panel.cpp", r"\"animation\.(cancel|copy|cut|paste|select_all|delete)\.\" \+ group",
     "animation.<command>.<context>", "Animation", "Key selection commands generated per animation view context."),
    ("editor/viewport/viewport.cpp", r"\(append \? \"selection\.add\.\" : \"selection\.set\.\"\) \+ number",
     "selection.<set|add>.<n>", "View", "Stored selection slots recalled by number in the viewport."),
)
ACTION_ID = re.compile(r"^[a-z][a-z0-9_]*(?:\.[a-z0-9_]+)+$")
recorded_dynamic: dict[str, list[str]] = {}


class InventoryError(RuntimeError):
    pass


def surface_owner(action_id: str, label: str) -> str:
    """Adopted target surface for an action (docs/design/EDITOR_VISUAL_SYSTEM.md)."""
    if action_id in TOOLBAR_IDS:
        return "tools-panel"
    if action_id in VIEWPORT_PANEL_IDS:
        return "viewport-panel"
    if "…" in label:
        return "dialog"
    return "menu"


@dataclass(frozen=True)
class Registration:
    id: str
    label: str
    home: str
    source: str
    line: int
    through: str
    mode: dict | None
    availability: bool

    def to_json(self) -> dict:
        owner = surface_owner(self.id, self.label)
        return {
            "id": self.id,
            "label": self.label,
            "home": self.home,
            "status": "existing",
            "toolbar": self.id in TOOLBAR_IDS,
            "mode": self.mode,
            "availability": self.availability,
            "source": f"{self.source}:{self.line}",
            "registered_through": self.through,
            "ui_owner": owner,
            "menu_entry": owner not in {"tools-panel", "viewport-panel"},
        }


def menu_section(home: str, action_id: str) -> str | None:
    """Grouped menu section that contains an action, if the menu has been organized.

    Some action ids are registered in one home and mirrored in another menu (for example
    `view.slot_color` in Rig Controls and Views > Panels). Prefer the action's own home first,
    then fall back to any grouped menu that directly binds the id.
    """
    for title, _object, entries in MENU_GROUPS.get(home, ()):
        if action_id in entries:
            return title
    if action_id in MENU_TOP_LEVEL.get(home, ()):
        return "Top level"
    for sections in MENU_GROUPS.values():
        for title, _object, entries in sections:
            if action_id in entries:
                return title
    return None


def clean_menu(name: str) -> str:
    """Drop Qt menu accelerators (&) so homes compare as plain names."""
    return name.replace("&", "")


def read(relative: Path | str) -> str:
    """Read a repository text file as UTF-8."""
    return (ROOT / relative).read_text(encoding="utf-8")


def line_at(text: str, offset: int) -> int:
    """1-based line number of a character offset."""
    return text.count("\n", 0, offset) + 1


def mask(text: str) -> str:
    """Blank comments and string contents; offsets and newlines are preserved."""
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if text.startswith("//", i):
            while i < n and text[i] != "\n":
                out.append(" ")
                i += 1
        elif text.startswith("/*", i):
            end = text.find("*/", i + 2)
            end = n if end < 0 else end + 2
            out.extend("\n" if ch == "\n" else " " for ch in text[i:end])
            i = end
        elif c in "\"'":
            out.append(c)
            i += 1
            while i < n and text[i] != c:
                if text[i] == "\\" and i + 1 < n:
                    out.extend("  " if text[i + 1] != "\n" else " \n")
                    i += 2
                    continue
                out.append("\n" if text[i] == "\n" else " ")
                i += 1
            if i < n:
                out.append(c)
                i += 1
        elif c == "R" and text.startswith('R"', i) and (i == 0 or not (text[i - 1].isalnum() or text[i - 1] == "_")):
            start = text.find("(", i + 2)
            if start < 0:
                raise InventoryError("unterminated raw string")
            closing = ")" + text[i + 2:start] + '"'
            end = text.find(closing, start + 1)
            end = n if end < 0 else end + len(closing)
            out.extend("\n" if ch == "\n" else " " for ch in text[i:end])
            i = end
        else:
            out.append(c)
            i += 1
    return "".join(out)


def balanced(masked: str, open_at: int) -> int:
    """Index of the bracket closing masked[open_at]."""
    pairs = {"(": ")", "{": "}", "[": "]", "<": ">"}
    opener, closer = masked[open_at], pairs[masked[open_at]]
    depth = 0
    for i in range(open_at, len(masked)):
        if masked[i] == opener:
            depth += 1
        elif masked[i] == closer:
            depth -= 1
            if depth == 0:
                return i
    raise InventoryError(f"unbalanced {opener} at offset {open_at}")


def split_args(text: str, masked: str, open_at: int) -> list[tuple[int, str, str]]:
    """Top-level comma-separated call arguments as (offset, original, masked) triples."""
    end = balanced(masked, open_at)
    parts, depth, start = [], 0, open_at + 1
    for i in range(open_at + 1, end):
        c = masked[i]
        if c in "({[":
            depth += 1
        elif c in ")}]":
            depth -= 1
        elif c == "," and depth == 0:
            parts.append((start, text[start:i], masked[start:i]))
            start = i + 1
    parts.append((start, text[start:end], masked[start:end]))
    return [p for p in parts if p[1].strip()]


def string_value(raw: str) -> str | None:
    """Decode a literal or QStringLiteral("...") / QString::fromLatin1("...") wrapper."""
    raw = raw.strip()
    for wrapper in ("QStringLiteral(", "QString::fromLatin1(", "QStringLiteral(QStringLiteral("):
        if raw.startswith(wrapper) and raw.endswith(")"):
            inner = string_value(raw[len(wrapper):-1])
            if inner is not None:
                return inner
    i, n, value = 0, len(raw), []
    while i < n:
        if raw[i] != '"':
            return None
        j = i + 1
        while j < n and raw[j] != '"':
            j += 2 if raw[j] == "\\" else 1
        value.append(raw[i + 1:j].replace('\\"', '"').replace("\\\\", "\\"))
        i = j + 1
        while i < n and raw[i] in " \t\r\n":
            i += 1
    return "".join(value)


def object_open(masked: str, start: int) -> int:
    """Offset of the '{' that starts the action object argument at ``start``."""
    i = start
    while i < len(masked) and masked[i] in " \t\r\n":
        i += 1
    return i if i < len(masked) and masked[i] == "{" else -1


def predicates(call: str) -> tuple[dict | None, bool]:
    if "EditorMode::setup" in call:
        mode: dict | None = {"setup": True, "animate": False, "basis": "literal"}
    elif "EditorMode::animate" in call:
        mode = {"setup": False, "animate": True, "basis": "literal"}
    elif "EditorMode::" in call:
        mode = {"setup": True, "animate": True, "basis": "dynamic"}
    else:
        mode = None
    return mode, ("available" in call or "accepts(" in call)


def known_ids() -> set[str]:
    """All action ids the editor registers, used to validate menu targets."""
    pattern = re.compile(r'"([a-z][a-z0-9_]*(?:\.[a-z0-9_]+)+)"')
    ids: set[str] = set(TOOLBAR_IDS)
    for path in sorted((ROOT / "editor").rglob("*")):
        if path.suffix in {".cpp", ".hpp", ".mm"}:
            ids.update(pattern.findall(path.read_text(encoding="utf-8", errors="replace")))
    return ids


def entry_body(masked: str, pattern: str) -> tuple[int, int] | None:
    """Span of the body braces of the entry point matched by ``pattern``.

    Constructor patterns end at the member initializer colon; their body follows the
    initializer list.
    """
    m = re.search(pattern, masked)
    if not m:
        return None
    if masked[m.end() - 1:m.end()] == ":":
        i, depth = m.end(), 0
        while i < len(masked):
            c = masked[i]
            if c in "([":
                depth += 1
            elif c in ")]":
                depth -= 1
            elif c == "{" and depth == 0:
                break
            elif c == ";" and depth == 0 and re.match(r"\s*;\s*([{}=,)]|$)", masked[i:i + 6] + " "):
                pass
            i += 1
        open_at = i
    else:
        open_at = masked.find("{", m.end() - 1)
    if open_at < 0 or masked[open_at] != "{":
        return None
    return open_at, balanced(masked, open_at)


def action_from_object(text: str, masked: str, open_at: int) -> tuple[str, str] | None:
    """Literal (id, label) from a `{id, label, ...}` action object, or None when dynamic."""
    items = split_args(text, masked, open_at)
    if not items:
        return None
    action_id = string_value(items[0][1])
    if action_id is None or not ACTION_ID.match(action_id):
        return None
    label = string_value(items[1][1]) if len(items) > 1 else ""
    return action_id, label if label is not None else ""


def menu_name(text: str, masked: str, open_at: int, entry_open: int) -> str | None:
    """Resolve the menu variable used by a call at ``open_at`` to the addMenu name."""
    prefix_end = masked.find("(", open_at)
    prefix = masked[open_at:prefix_end]
    if "->addMenu(" in prefix:
        inline = re.search(r'->addMenu\(\s*(?:QStringLiteral\()?"([^"]+)"', prefix)
        return clean_menu(inline.group(1)) if inline else None
    variable = None
    m = re.search(r"\*\s*([A-Za-z_]\w*)\s*,\s*$", prefix)
    if m:
        variable = m.group(1)
    else:
        m = re.search(r"\(\s*([A-Za-z_]\w*)\s*,\s*$", prefix)
        if m:
            variable = m.group(1)
    if variable is None:
        return None
    # menu variables declared inside the entry point: `auto* X = <expr>->addMenu("Name"...)`
    region = masked[entry_open:open_at]
    text_region = text[entry_open:open_at]
    created = list(re.finditer(rf"\b{re.escape(variable)}\s*=\s*[^;]*?addMenu\(\s*(?:QStringLiteral\()?\"([^\"]+)\"", text_region))
    if created:
        return created[-1].group(1)
    # parameters forwarded by an inner lambda: `[..](QMenu* M, ...)` or `[.., &M]`
    lam = None
    for lm in re.finditer(r"\[([^\[\]]*)\]\s*\(([^()]*)\)\s*(?:->[^{]+)?\{", region):
        body_open = entry_open + lm.end() - 1
        if body_open <= open_at and balanced(masked, body_open) >= open_at:
            lam = (lm.group(1), lm.group(2))
    if lam:
        captures, params = lam
        if re.search(rf"\b{re.escape(variable)}\b", params) or re.search(rf"[&,]\s*{re.escape(variable)}\b|\b{re.escape(variable)}\s*[,&]\]", captures + "]") or \
                re.match(rf"\s*{re.escape(variable)}\s*(,|\])", captures):
            # the variable comes from an outer lambda or the entry point; resolve there
            outer = [m for m in re.finditer(rf"\*\s*{re.escape(variable)}\s*,\s*|\(\s*{re.escape(variable)}\s*,\s*", text_region)]
            # find the parameter name of the outer lambda and its addMenu variable
            for lm2 in re.finditer(r"\[([^\[\]]*)\]\s*\(([^()]*)\)\s*(?:->[^{]+)?\{", region):
                pass
    # enclosing lambda parameter whose name is the menu variable created by an outer lambda
    for lm in re.finditer(r"\[([^\[\]]*)\]\s*\(([^()]*)\)\s*(?:->[^{]+)?\{", region):
        body_open = entry_open + lm.end() - 1
        if not (body_open <= open_at <= balanced(masked, body_open)):
            continue
        params = text_region[lm.start(2):lm.end(2)]
        if re.search(rf"\b{re.escape(variable)}\b", params):
            continue
        # lambda captures the outer parameter by reference/name: [&outerMenu, ...]
        outer_name = None
        for cap in re.split(r"\s*,\s*", lm.group(1)):
            cap = cap.strip()
            if cap.startswith("&"):
                outer_name = cap[1:].split("=")[0].strip()
                break
        if outer_name is None:
            continue
        for outer in re.finditer(r"\[([^\[\]]*)\]\s*\(([^()]*)\)\s*(?:->[^{]+)?\{", region[:lm.start()]):
            outer_body = entry_open + outer.end() - 1
            if outer_body <= entry_open + lm.start() <= balanced(masked, outer_body):
                for param in text_region[outer.start(2):outer.end(2)].split(","):
                    names = re.findall(r"[A-Za-z_]\w*", param)
                    if names and names[-1] == outer_name:
                        continue
        # most common shape: the entry lambda takes `QMenu& view_menu` / `QMenu& menu` and the
        # capture refers to it; the created menu is the entry's menu variable
        for created_menu in re.finditer(r"addMenu\(\s*(?:QStringLiteral\()?\"([^\"]+)\"", text_region[:lm.start()]):
            last = created_menu.group(1)
        else:
            last = None
        if last:
            return last
    return None


def iterated_literal(region: str, offset: int, variable: str) -> list[list[str]] | None:
    """Entries of a fixed std::array{std::tuple{...}} loop that binds ``variable`` as a
    action id: ("key", "Label", ...)."""
    position = region.rfind("for (const auto& [" + variable, 0, offset)
    if position < 0:
        return None
    open_at = region.find("std::array", position)
    if open_at < 0 or open_at > offset:
        return None
    open_brace = region.find("{", open_at)
    close_brace = balanced(region, open_brace)
    body = region[open_at:close_brace]
    entries: list[list[str]] = []
    cursor = 0
    while True:
        start = body.find("std::tuple{", cursor)
        if start < 0:
            break
        fields, end = [], start + len("std::tuple{")
        while True:
            q = body.find('"', end)
            if q < 0:
                break
            r = body.find('"', q + 1)
            fields.append(body[q + 1:r])
            end = body.find(",", r)
            if end < 0:
                break
            end += 1
        entries.append(fields)
        cursor = max(end, start + 1)
    return entries if entries else None


def items_id(text: str, offset: int) -> tuple[str, list[tuple[str, str, str]]] | None:
    """Detect a literal id (or a prefix plus loop variable) from a fixed tuple list.

    Returns (prefix, [(id, label, category)]). For a mixed id/label loop the category is
    the menu where each id is registered; for prefix loops the id is prefix + key.
    """
    tail = text[offset:offset + 260]
    call = tail.find("QString::fromLatin1(")
    prefix_call = tail.rfind("QStringLiteral(", 0, call) if call >= 0 else -1
    if call >= 0 and prefix_call >= 0:
        prefix = tail[prefix_call + len("QStringLiteral("):tail.find(")", prefix_call)]
        variable = tail[call + len("QString::fromLatin1("):tail.find(")", call)]
        if len(prefix) >= 3 and prefix[0] == '"' and prefix[-1] == '"' and variable.isidentifier() and prefix[1:-1].endswith("."):
            entries = iterated_literal(text, offset, variable)
            if entries:
                return prefix[1:-1], [(prefix[1:-1] + fields[0], fields[1], "") for fields in entries]
    return None


def mixed_id(text: str, offset: int) -> tuple[str, list[tuple[str, str, str]]] | None:
    """A literal registry.menu(*menu, {id, label, edit ? "Rig" : "Mesh", ...}) whose id and
    label come from a preceding std::tuple list with a per-entry category."""
    head = text[offset:offset + 120]
    brace = head.find("{")
    if brace < 0 or not head[brace + 1:].lstrip().startswith("id,"):
        return None
    position = text.rfind("for (const auto& [id, label", 0, offset)
    if position < 0:
        return None
    open_at = text.find("std::array", position)
    if open_at < 0 or open_at > offset:
        return None
    open_brace = text.find("{", open_at)
    depth, i = 0, open_brace
    while i < len(text):
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            depth -= 1
            if depth == 0:
                break
        i += 1
    body = text[open_at:i]
    entries = []
    for m in re.finditer(r'std::tuple\{"([a-z][a-z0-9_]*(?:\.[a-z0-9_]+)+)"\s*,\s*"([^"]+)"(?:\s*,\s*"([^"]+)")?', body):
        action_id, label, icon = m.group(1), m.group(2), m.group(3) or ""
        category = "Rig" if action_id.startswith("rig.") else "Mesh" if action_id.startswith("mesh.") else ""
        entries.append((action_id, label, category))
    return ("tuple", entries) if entries else None


def interpolation_id(text: str, offset: int) -> tuple[str, list[tuple[str, str, str]]] | None:
    """Key interpolation commands: a fixed label/suffix loop times the dopesheet and graph views."""
    head = text[offset:offset + 140]
    brace = head.find("{")
    if brace < 0:
        return None
    first = head[brace + 1:].lstrip()
    if not first.startswith("action"):
        return None
    loop = text.rfind("for (const auto& [label, suffix", 0, offset)
    if loop < 0:
        return None
    open_at = text.find("{", loop)
    if open_at < 0 or open_at > offset:
        return None
    prefix = text.rfind('QStringLiteral("', loop, offset)
    if prefix < 0:
        return None
    prefix_end = text.find('"', prefix + len('QStringLiteral("'))
    key_prefix = text[prefix + len('QStringLiteral("'):prefix_end]
    action_prefix = "action" in head[:brace] and "QStringLiteral(" in text[prefix:offset]
    body = text[open_at:offset]
    suffixes = re.findall(r'(?:std::tuple)?\{\s*"[^"]+"\s*,\s*"([a-z]+)"', body) or re.findall(r'std::tuple\{"[^"]+"\s*,\s*"([a-z]+)"', body)
    if not suffixes:
        return None
    # the registered action name may be "animation.interpolation." + suffix or prefix + suffix
    id_base = key_prefix if key_prefix.endswith(".") else "animation.interpolation."
    views = ("." + view if action_prefix else "") and (".graph", ".dopesheet")
    entries = []
    for suffix in suffixes:
        base = id_base + suffix
        entries.append((base, suffix.capitalize(), ""))
        for view in views:
            entries.append((base + view, suffix.capitalize(), ""))
    return id_base, entries


def views_command_id(text: str, offset: int) -> tuple[str, list[tuple[str, str, str]]] | None:
    """Key selection commands generated once per animation view (dopesheet, graph)."""
    head = text[offset:offset + 120]
    brace = head.find("{")
    if brace < 0 or not head[brace + 1:].lstrip().startswith('"animation.'):
        return None
    tail = text[offset:offset + 130]
    q = tail.find('"')
    r = tail.find('"', q + 1)
    expr = tail[q + 1:r]
    if not expr.endswith(".") or "+ group" not in tail[r:r + 40]:
        return None
    loop = text.rfind("for (const auto context : {input::InputContext::dopesheet, input::InputContext::graph})", 0, offset)
    if loop < 0 or text.find("}", loop) > offset:
        # the loop body may be nested; require the loop header shortly before the call
        if offset - loop > 4000:
            return None
    entries = []
    for view in ("dopesheet", "graph"):
        entries.append((expr + view, expr.rstrip(".").split(".")[-1].replace("_", " ").title() + " (" + view + ")", ""))
    return expr, entries


def nudge_id(text: str, offset: int) -> tuple[str, list[tuple[str, str, str]]] | None:
    """Nudge commands generated from direction tuples at distances 1 and 10."""
    head = text[offset:offset + 80]
    if not head.lstrip("{").startswith("action_id"):
        return None
    loop = text.rfind("for (const auto& [id, label, offset] : std::array{", 0, offset)
    if loop < 0 or offset - loop > 3000:
        return None
    body = text[loop:offset]
    prefix_m = re.search(r'auto action_id = QStringLiteral\("([a-z0-9_.]+_)\"\) \+ QString::fromLatin1\(id\)', body)
    if not prefix_m:
        return None
    prefix = prefix_m.group(1)
    entries = []
    for direction, label in re.findall(r'std::tuple\{"([a-z]+)"\s*,\s*"([^"]+)"', body):
        entries.append((prefix + direction, label, ""))
        entries.append((prefix + direction + "_10", label + " (10)", ""))
    return (prefix, entries) if entries else None


def stored_selection_id(text: str, offset: int) -> tuple[str, list[tuple[str, str, str]]] | None:
    """Selection store/add/set slots generated from the saved selection groups.

    The group count is session data, not source, so one representative id per family is
    recorded and the families are reported as dynamic groups.
    """
    head = text[offset:offset + 120]
    if not (head.lstrip("{").startswith('"selection.store."') or head.lstrip("{").startswith("(append ? \"selection.add.\"")):
        return None
    return ("selection.<set|add>.<n>", [("selection.store.<n>", "Store Selection <n>", ""),
                                        ("selection.add.<n>", "Add Selection <n>", ""),
                                        ("selection.set.<n>", "Set Selection <n>", "")])


def scan_entry(source: str, span: tuple[int, int], home: str, ids: set[str]) -> list[Registration]:
    """Registrations in one entry-point body, including fixed loops and helper calls."""
    text = read(source)
    masked = mask(text)
    entry_open, entry_close = span
    region = masked[entry_open:entry_close + 1]
    found: list[Registration] = []

    def record(action_id: str, label: str, offset: int, through: str, call: str, menu: str | None) -> None:
        if action_id not in ids:
            raise InventoryError(f"Unknown action id {action_id!r} at {source}:{line_at(text, offset)}")
        mode, availability = predicates(call)
        found.append(Registration(action_id, label, menu or home, source, line_at(text, offset), through, mode, availability))

    # name of the menu created in the entry point itself
    own = re.search(r"addMenu\(\s*(?:QStringLiteral\()?\"([^\"]+)\"", text[entry_open:entry_close + 1])
    own_menu = clean_menu(own.group(1)) if own else home

    for m in re.finditer(r"\b(?:registry|actions|actions_)\s*\.\s*(menu|add)\s*\(", region):
        offset = entry_open + m.start()
        open_paren = masked.find("(", offset)
        close_paren = balanced(masked, open_paren)
        call = masked[offset:close_paren + 1]
        args = split_args(text, masked, open_paren)
        if not args:
            continue
        kind = m.group(1)
        if kind == "menu":
            if len(args) < 2:
                continue
            spec = args[1]
            menu = menu_name(text, masked, offset, entry_open) or own_menu
        else:
            spec = args[0]
            menu = own_menu
        open_obj = object_open(masked, spec[0])
        if kind == "menu" and spec[1].lstrip().startswith("{id,"):
            # helper lambda taking (QMenu& menu <default>, const char* id, const char* label, ...)
            helper_name = None
            for candidate in re.finditer(r"const\s+auto\s+(\w+)\s*=\s*\[&\]\s*\(([^)]*)\)", text[:offset]):
                params = [p.strip() for p in candidate.group(2).split(",")]
                if any(re.search(r"\bid\b", p) for p in params) and any(re.search(r"\blabel\b", p) for p in params):
                    helper_name = candidate
            if helper_name:
                for call in re.finditer(rf"(?<![\w:.>]){helper_name.group(1)}\(\s*\"([a-z][a-z0-9_]*(?:\.[a-z0-9_]+)+)\"\s*,\s*\"([^\"]+)\"", text):
                    found.append(Registration(call.group(1), call.group(2), own_menu, source,
                                              line_at(text, call.start()), f"helper {helper_name.group(1)}", None, False))
            continue
        if open_obj < 0:
            if kind == "menu" and spec[1].lstrip().startswith("{id,"):
                # helper lambda taking (QMenu& menu <default>, const char* id, const char* label, ...)
                helper_name = None
                for candidate in re.finditer(r"const\s+auto\s+(\w+)\s*=\s*\[&\]\s*\(([^)]*)\)", text[:offset]):
                    params = [p.strip() for p in candidate.group(2).split(",")]
                    if any(re.search(r"\bid\b", p) for p in params) and any(re.search(r"\blabel\b", p) for p in params):
                        helper_name = candidate
                if helper_name:
                    for call in re.finditer(rf"(?<![\w:.>]){helper_name.group(1)}\(\s*\"([a-z][a-z0-9_]*(?:\.[a-z0-9_]+)+)\"\s*,\s*\"([^\"]+)\"", text):
                        call_open = text.find("(", call.start())
                        end = balanced(mask(text[call_open:call_open + 4000]), 0) + call_open
                        mode, availability = predicates(mask(text[call.start():end + 1]))
                        found.append(Registration(call.group(1), call.group(2), own_menu, source,
                                                  line_at(text, call.start()), f"helper {helper_name.group(1)}", mode, availability))
                continue
            continue  # other helper forwarding std::move(id) or a dynamic loop variable
        parsed = action_from_object(text, masked, open_obj)
        if parsed is None:
            if re.search(r"std::move\(\s*id\s*\)", spec[1]):
                continue
            # dynamic id built from a loop variable or expression, e.g. a fixed tuple list
            dynamic_id = items_id(text, open_obj)
            if dynamic_id is None:
                dynamic_id = mixed_id(text, open_obj)
            if dynamic_id is None:
                dynamic_id = interpolation_id(text, open_obj)
            if dynamic_id is None:
                dynamic_id = views_command_id(text, open_obj)
            if dynamic_id is None:
                dynamic_id = nudge_id(text, open_obj)
            if dynamic_id is None:
                dynamic_id = stored_selection_id(text, open_obj)
            if dynamic_id is None:
                raise InventoryError(f"Non-literal action at {source}:{line_at(text, offset)}")
            tuple_prefix, tuple_ids = dynamic_id
            recorded_dynamic.setdefault(tuple_prefix, []).extend(entry_id for entry_id, _, _ in tuple_ids)
            for entry_id, entry_label, category in tuple_ids:
                mode, availability = predicates(call)
                found.append(Registration(entry_id, entry_label, category or menu, source, line_at(text, offset),
                                          f"registry.{kind} ({tuple_prefix})", mode, availability))
            continue
        record(parsed[0], parsed[1], offset, f"registry.{kind}", call, menu)

    for helper in ("add", "action"):
        # helpers declared in this entry point: `const auto add = [&](QString id, ...)`
        helper_decl = re.search(rf"const\s+auto\s+{helper}\s*=\s*\[&\]\s*\(", region) or \
            re.search(rf"void\s+{helper}\s*\(\s*QMenu\s*\*\s*menu", read(source))
        for m in re.finditer(rf"(?<![\w:.>]){helper}\s*\(", region):
            offset = entry_open + m.start()
            before = masked[offset - 1] if offset else " "
            if before in ":.>":
                continue
            open_paren = masked.find("(", offset)
            close_paren = balanced(masked, open_paren)
            # skip the helper declaration itself
            if re.match(r"const\s+auto\s+$", masked[max(entry_open, offset - 13):offset]):
                continue
            args = split_args(text, masked, open_paren)
            if len(args) >= 5 and args[0][1].strip() == "menu":
                # member helpers pass the menu explicitly: add(menu, id, category, reference, title, ...)
                action_id = string_value(args[1][1])
                title = string_value(args[4][1])
                label = title if title is not None else ""
            elif len(args) >= 2:
                action_id = string_value(args[0][1])
                label = string_value(args[1][1])
            else:
                continue
            if action_id is None:
                continue
            if action_id is None or label is None or not ACTION_ID.match(action_id):
                continue
            record(action_id, label, offset, f"helper {helper}", masked[offset:close_paren + 1], own_menu)

    # view toggles registered from a fixed tuple list in a loop
    for m in re.finditer(r"for\s*\(\s*const\s+auto&\s*\[\s*id\s*,\s*label(?:\s*,\s*\w+)*\s*\]\s*:\s*std::array\{", region):
        open_at = entry_open + m.end() - 1
        end = balanced(masked, open_at)
        for t in re.finditer(r'std::tuple\{"([a-z][a-z0-9_]*(?:\.[a-z0-9_]+)+)"\s*,\s*"([^"]+)"', text[open_at:end]):
            record(t.group(1), t.group(2), entry_open + m.start(), "registry.add (loop)", masked[open_at:end], own_menu)
    return found


def loop_actions() -> list[Registration]:
    """Actions registered from fixed arrays where the menu comes from the variable."""
    found: list[Registration] = []
    text = read("editor/application/workspaces.cpp")
    masked = mask(text)
    region = masked.find("for (const auto& name : presets)")
    if region >= 0:
        end = balanced(masked, masked.find("{", region))
        if "workspace." in text[region:end]:
            for title, slug in PRESETS:
                found.append(Registration("workspace." + slug, title, "Workspace", "editor/application/workspaces.cpp",
                                          line_at(text, region), "registry.menu (loop)", None, False))
        # Short helper: add("id", "Label", ...) inside the constructor.
        ctor = masked.find("Workspaces::Workspaces")
        if ctor >= 0:
            # The member initializer list contains braces: docks_{...}. Its body opens at the
            # first "} {" after the constructor name, on the line that closes the initializers.
            anchor = re.search(r"\}\s*\{", masked[ctor:ctor + 800])
            body = ctor + anchor.end() - 1 if anchor else masked.find("{", ctor)
            body_end = balanced(masked, body)
            region = text[ctor:body_end]
            for m in re.finditer(r'(?<![\w:.>])add\(\s*"([a-z][a-z0-9_.]+)"\s*,\s*"([^"]+)"', region):
                if m.group(1).startswith("workspace.") and "presets" not in m.group(2):
                    found.append(Registration(m.group(1), m.group(2), "Workspace", "editor/application/workspaces.cpp",
                                              line_at(text, ctor + m.start()), "helper add", None, False))
    return found


def view_loop_actions() -> list[Registration]:
    """Dock toggles created in the Views menu loop in `main.cpp`."""
    source = "editor/application/main.cpp"
    text = read(source)
    masked = mask(text)
    loop = masked.find('for (const auto& [id, label, name] : std::array{')
    if loop < 0:
        return []
    array_open = masked.find("{", masked.find("std::array", loop))
    array_end = balanced(masked, array_open)
    found = []
    for match in re.finditer(r'std::tuple\{"(view\.[a-z0-9_]+)"\s*,\s*"([^"]+)"', text[array_open:array_end + 1]):
        found.append(Registration(match.group(1), match.group(2), "Views", source,
                                  line_at(text, array_open + match.start()), "registry.add (loop)", None, False))
    return found


def application_actions() -> list[Registration]:
    """Window-level actions registered directly in `run_editor`."""
    source = "editor/application/main.cpp"
    text = read(source)
    masked = mask(text)
    found = []
    for match in re.finditer(r'\bactions\.add\(\{"(editor\.[a-z0-9_]+)"\s*,\s*"([^"]+)"', text):
        call = masked[match.start():balanced(masked, masked.find("(", match.start())) + 1]
        mode, availability = predicates(call)
        found.append(Registration(match.group(1), match.group(2), "Application", source,
                                  line_at(text, match.start()), "registry.add", mode, availability))
    return found


def tree_actions() -> list[Registration]:
    """Hierarchy navigation registered by `register_tree_navigation`; available with tree focus."""
    source = "editor/application/rig_controls.hpp"
    text = read(source)
    masked = mask(text)
    span = entry_body(masked, r"void\s+register_tree_navigation\s*\(\)\s*\{")
    if span is None:
        raise InventoryError(f"register_tree_navigation not found in {source}")
    body = text[span[0]:span[1]]

    def row(suffix: str, label: str, offset: int) -> Registration:
        return Registration("editor.tree." + suffix, label, "Hierarchy", source,
                            line_at(text, span[0] + offset), "helper add_action", None, True)

    found = [row(m.group(1), m.group(2), m.start())
             for m in re.finditer(r'add_action\("([a-z0-9_]+)"\s*,\s*"([^"]+)"', body)]
    loop = re.search(r"std::array ids\{([^}]*)\};\s*constexpr std::array names\{([^}]*)\};", body)
    if loop is None:
        raise InventoryError(f"Tree relation actions not found in {source}")
    for suffix, label in zip(re.findall(r'"([^"]+)"', loop.group(1)), re.findall(r'"([^"]+)"', loop.group(2)),
                             strict=True):
        found.append(row(suffix, label, loop.start()))
        found.append(row(suffix + "_bone", label + " Bone", loop.start()))
    return found


def registrations() -> list[Registration]:
    """Every scanned registration, validated against menu targets and known ids."""
    ids = known_ids()
    found: list[Registration] = []
    found.extend(loop_actions())
    found.extend(view_loop_actions())
    found.extend(application_actions())
    found.extend(tree_actions())
    recorded_dynamic.clear()
    for source, name, home, pattern, _kind in ENTRY_POINTS:
        masked = mask(read(source))
        span = entry_body(masked, pattern)
        if span is None:
            raise InventoryError(f"Entry point {name} not found in {source}")
        found.extend(scan_entry(source, span, home, ids))
    return found


def dynamic_groups() -> list[dict]:
    """Run-time generated action families reported as dynamic groups."""
    representatives = {
        "selection.<set|add>.<n>": ["selection.store.<n>", "selection.add.<n>", "selection.set.<n>"],
    }
    groups = []
    for source, pattern, sample, home, detail in DYNAMIC_GROUPS:
        if re.search(pattern, read(source)):
            group = {"id": sample, "home": home, "source": source, "detail": detail,
                     "status": "dynamic", "ui_owner": "menu"}
            if sample in representatives:
                group["representative_ids"] = representatives[sample]
            groups.append(group)
    return groups


def inventory_snapshot() -> dict:
    """Merged inventory JSON snapshot, deterministic for the same sources."""
    merged: dict[str, Registration] = {}
    for item in sorted(registrations(), key=lambda r: (r.source, r.line)):
        if item.id in merged:
            previous = merged[item.id]
            if previous.home != item.home:
                raise InventoryError(
                    f"Action {item.id} has two homes: {previous.home} ({previous.source}:{previous.line}) and "
                    f"{item.home} ({item.source}:{item.line})")
            if previous.mode is None and item.mode is not None:
                merged[item.id] = item
            continue
        merged[item.id] = item
    actions = []
    for registration in sorted(merged.values(), key=lambda a: a.id):
        item = registration.to_json()
        section = menu_section(item["home"], item["id"])
        if section:
            item["menu_section"] = section
        actions.append(item)
    return {
        "schema": "dynamo.ui-inventory/1",
        "generated_by": "tools/dynamo_ui_designer.py",
        "actions": actions,
        "dynamic_actions": dynamic_groups(),
        "menus": sorted({a.home for a in merged.values()}),
        "menu_groups": {home: [
            {"title": title, "object_name": object_name,
             "entries": [{"action": entry, "separator": entry is None} for entry in entries]}
            for title, object_name, entries in sections
        ] for home, sections in MENU_GROUPS.items()},
        "menu_prebuilt": {home: [
            {"title": title, "object_name": object_name, "options": list(options)}
            for title, object_name, options in sections
        ] for home, sections in MENU_PREBUILT.items()},
        "toolbar": [{"id": i, "label": TOOLBAR_LABELS[i], "section": section}
                    for section, ids in TOOL_PANEL_SECTIONS for i in ids],
        "viewport_panel": {
            "display": [{"preference": p, "action": i} for p, i in VIEWPORT_PANEL_DISPLAY],
            "view": [{"action": i, "label": label} for i, label in VIEWPORT_PANEL_VIEW],
        },
        "docks": [{"id": i, "title": t, "purpose": p} for i, t, p in DOCKS],
        "layout_facts": list(LAYOUT_FACTS),
    }


def render_markdown(snapshot: dict) -> str:
    """Render docs/design/UI_INVENTORY.md from the snapshot."""
    actions = snapshot["actions"]
    homes: dict[str, list[dict]] = {}
    for action in actions:
        homes.setdefault(action["home"], []).append(action)
    lines = [
        "# Editor UI inventory",
        "",
        "Generated by `tools/dynamo_ui_designer.py` from the editor `ActionRegistry` registration sites.",
        "Regenerate after adding, moving or renaming an editor action; edit prose outside the generated blocks only.",
        "",
        "Each row is one registered action with its registration menu home and its adopted `ui_owner` surface from",
        "[the editor visual system](EDITOR_VISUAL_SYSTEM.md). `menu_entry` marks whether the current UI keeps a",
        "menu item for the action: panel-owned tool and display controls stay on the ActionRegistry and shortcuts",
        "without repeating in a top menu, while menus keep one-shot commands and panel toggles. Mode marks are",
        "explicit only where the registration literal names one mode; `dynamic` means the predicate is computed at run time.",
        "",
        "## Panel and surface placement rule",
        "",
        "| Surface | Hosts | Examples |",
        "|---|---|---|",
        "| Tools panel | Persistent tool, mode, mesh, paint and focus controls an author switches repeatedly. | Move, Rotate, Create, Vertices, Weights, Setup/Animate |",
        "| Viewport panel | Viewport display switches and quick framing commands. | Grid, Bones, Wireframe, Zoom To Fit, 100% |",
        "| Side dock panel | Document structure and typed properties: hierarchy, selection, deformer stack, rig controls, timeline. | Hierarchy, Inspector, Animation, Rig Controls |",
        "| Viewport | Object and gesture state rendered over the textured character: gizmos, pivot, lattice and warp points, UV handles, weight brush radius and falloff, selection outlines, bone names, ghosting. | Transform handles, FFD lattice |",
        "| Menu and shortcut | One-shot commands and preferences that do not hold persistent state. | File, Workspace, Settings |",
        "",
        "Every input has one primary home. Menus keep one-shot commands and panel toggles; routine tool and",
        "display controls are not repeated in top menus. Long menus group one-shot commands into task submenus.",
        "All persistent edits stay on the Command API and every action stays on the ActionRegistry.",
        "",
        f"## Existing docks ({len(snapshot['docks'])})",
        "",
        "| Dock object | Title | Purpose |",
        "|---|---|---|",
    ]
    lines += [f"| `{d['id']}` | {d['title']} | {d['purpose']} |" for d in snapshot["docks"]]
    lines += ["", "### Layout facts", ""] + [f"- {fact}" for fact in snapshot["layout_facts"]]
    lines += ["", "## Tools panel", "",
              "Docked left above Hierarchy in `Workspaces`; visibility changes per workspace preset while",
              "the section labels hide when all their tools are hidden.", "",
              "| Section | Action | Button label |", "|---|---|---|"]
    lines += [f"| {t['section']} | `{t['id']}` | {t['label']} |" for t in snapshot["toolbar"]]
    lines += ["",
              "The Mode control is followed by a non-focusable, plain-text, right-elided authoring context",
              "label (`dynamo.authoring-context`). Its tooltip and accessible name retain the full context.",
              "", "## Viewport panel", "",
              "Docked right below Inspector, tabbed with Rig Controls. Display checkboxes mirror the viewport",
              "preference callback and persist to QSettings; quick view commands are momentary actions.", "",
              "| Group | Preference or action | Label |", "|---|---|---|"]
    lines += [f"| Display | `{d['preference']}` | `{d['action']}` |" for d in snapshot["viewport_panel"]["display"]]
    lines += [f"| View | `{v['action']}` | {v['label']} |" for v in snapshot["viewport_panel"]["view"]]
    if snapshot.get("menu_groups"):
        lines += ["", "## Grouped menus", "",
                  "Menus with many one-shot commands open submenus by task. Submenu object names and order are",
                  "checked by `exercise_panels` in the workspace smoke run; separators inside a section split",
                  "related command runs.", ""]
        for home, sections in snapshot["menu_groups"].items():
            entries = sum(1 for s in sections for entry in s["entries"] if not entry["separator"])
            lines += [f"### {home}", "",
                      f"{len(sections)} submenus, {entries} actions in sections.", "",
                      "| Submenu | Object name | Entries |", "|---|---|---|"]
            for s in sections:
                cells = []
                for entry in s["entries"]:
                    if entry["separator"]:
                        if cells and cells[-1] != "—":
                            cells.append("—")
                    else:
                        cells.append(f"`{entry['action']}`")
                if cells and cells[-1] == "—":
                    cells.pop()
                lines.append(f"| {s['title']} | `{s['object_name']}` | {' '.join(cells)} |")
            for extra in snapshot.get("menu_prebuilt", {}).get(home, []):
                lines += ["", f"Pre-built nested submenu **{extra['title']}** (`{extra['object_name']}`): "
                          + ", ".join(extra["options"]) + "."]
            lines.append("")
    lines += ["## Existing action homes", "",
              f"Total: **{len(actions)}** registered actions across **{len(homes)}** menus or groups.", "",
              "| Menu | Actions | Setup only | Animate only | Dynamic mode | Availability predicate |",
              "|---|---:|---:|---:|---:|---:|"]
    for home in sorted(homes):
        rows = homes[home]
        setup = sum(1 for r in rows if r["mode"] == {"setup": True, "animate": False, "basis": "literal"})
        animate = sum(1 for r in rows if r["mode"] == {"setup": False, "animate": True, "basis": "literal"})
        dynamic = sum(1 for r in rows if r["mode"] and r["mode"]["basis"] == "dynamic")
        avail = sum(1 for r in rows if r["availability"])
        lines.append(f"| {home} | {len(rows)} | {setup} | {animate} | {dynamic} | {avail} |")
    lines += ["", "### Actions by home", ""]
    for home in sorted(homes):
        lines += [f"#### {home}", "", "| Action id | Label | Status | Menu entry | Tools panel | Menu section | Mode | Availability | Source | ui_owner |",
                  "|---|---|---|---|---|---|---|---|---|---|"]
        for r in homes[home]:
            if not r["mode"]:
                mode = ""
            elif r["mode"]["basis"] == "dynamic":
                mode = "dynamic"
            elif r["mode"]["setup"] and not r["mode"]["animate"]:
                mode = "Setup"
            elif r["mode"]["animate"] and not r["mode"]["setup"]:
                mode = "Animate"
            else:
                mode = "Setup + Animate"
            section = r.get("menu_section", "")
            if section == "Top level":
                section = ""
            lines.append(
                f"| `{r['id']}` | {r['label'].replace('|', '\\|')} | {r['status']} | "
                f"{'yes' if r['menu_entry'] else 'no'} | {'yes' if r['toolbar'] else ''} | "
                f"{section} | {mode} | {'yes' if r['availability'] else ''} | `{r['source']}` | {r['ui_owner']} |")
        lines.append("")
    lines += ["## Dynamic action groups", "", "| Sample id | Home | Detail | Source | Status | ui_owner |", "|---|---|---|---|---|---|"]
    lines += [f"| `{g['id']}` | {g['home']} | {g['detail']} | `{g['source']}` | {g['status']} | {g['ui_owner']} |"
              for g in snapshot["dynamic_actions"]]
    lines += [
        "",
        "## Adopted decisions",
        "",
        "- [x] Persistent tool, mode and focus switches live in the dockable Tools panel; no duplicate top-menu items remain.",
        "- [x] Viewport display switches and quick framing commands live in the Viewport panel; no duplicate top-menu items remain.",
        "- [x] Dock roles keep a stable spatial identity across presets: Tools/Hierarchy left, Inspector/Viewport/Rig Controls right, Animation/Console/Diagnostics bottom.",
        "- [x] Presets change visibility and the active tab only; Weight Painting keeps Hierarchy visible.",
        "- [x] Visual tokens, spacing, component rules and focus styling are specified in `docs/design/EDITOR_VISUAL_SYSTEM.md`.",
        "- [x] One top-level Settings menu holds Keyboard Shortcuts, Editor Preferences and Viewport Preferences.",
        "- [x] Long top-level menus keep root commands at the top and organize the remaining actions into task submenus: Animation, File, View, Rig, Mesh, Workspace and Views; all action ids and shortcuts stay unchanged.",
        "- [x] The Diagnostics dock toggle lives in Views > Docks instead of a duplicate one-item top-level menu.",
        "- [x] UX flows, explicit focus order, accessible names/states, profile-refreshed shortcut hints and Restore Defaults feedback are recorded in `docs/design/EDITOR_UX.md` and covered by `exercise_panels`.",
        "- [x] The Tools panel Mode row is followed by a read-only, non-focusable elided context label with full tooltip and accessible text; `editor.authoring-context` covers its refresh and metadata.",
        "- [ ] Moving dialog-driven property editors into Inspector sections remains a future UI follow-up.",
        "",
        "## Sources",
        "",
        "- `editor/input/input.hpp` — `ActionRegistry`, `ShortcutManager`, `InputRouter`, `Action` fields.",
        "- `docs/architecture/EDITOR_PRESENTATION.md`, `docs/architecture/EDITOR_INPUT.md`.",
        "- `docs/design/EDITOR_VISUAL_SYSTEM.md` — accepted visual system and surface map.",
        "- `docs/design/EDITOR_UX.md` — accepted panel/menu UX model, accessibility and feedback decisions.",
        "- `editor/application/workspaces.cpp` — presets, panels, `apply_default`, capture driver.",
        "- `editor/application/display_settings.hpp` — shared display option and QSettings definitions.",
        "- `editor/application/editor_style.cpp` — palette and panel stylesheet.",
        "- `editor/application/menu_organizer.hpp` — shared task-submenu organizer and recursive action lookup.",
        "",
    ]
    return "\n".join(lines)


def write_inventory() -> dict:
    """Regenerate the inventory Markdown and JSON and return the snapshot."""
    snapshot = inventory_snapshot()
    (ROOT / INVENTORY_MD).write_text(render_markdown(snapshot), encoding="utf-8")
    (ROOT / INVENTORY_JSON).write_text(json.dumps(snapshot, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
    return snapshot


def default_editor() -> Path | None:
    """Locate a built foundation_editor under build/, if present."""
    for pattern in ("**/foundation_editor.app/Contents/MacOS/foundation_editor", "**/foundation_editor"):
        for candidate in sorted((ROOT / "build").glob(pattern)):
            if candidate.is_file() and "sanitizers" not in str(candidate):
                return candidate
    return None


def capture(editor: Path, output: Path, timeout: int) -> int:
    """Run the editor's workspace capture driver in the desktop session."""
    output.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ)
    env.pop("QT_QPA_PLATFORM", None)  # a window server is required
    command = [str(editor), "--capture-workspaces", str(output)]
    try:
        run = subprocess.run(command, env=env, timeout=timeout, capture_output=True, text=True)
    except subprocess.TimeoutExpired:
        return 124
    (output / "capture.log").write_text((run.stdout or "") + (run.stderr or ""), encoding="utf-8")
    return run.returncode


def capture_basename(title: str) -> str:
    """File stem the editor's capture driver writes for a preset or mode."""
    return title.lower().replace(" ", "-")


def capture_report() -> dict:
    """List captured preset images with content hashes."""
    root = ROOT / DATA_DIR / "captures"
    facts = []
    for title, _ in PRESETS:
        png = root / f"{capture_basename(title)}.png"
        if png.exists():
            facts.append({"preset": title, "file": png.relative_to(ROOT).as_posix(),
                          "sha256": hashlib.sha256(png.read_bytes()).hexdigest()})
    extras = []
    for title in ("Setup Mode", "Animate Mode"):
        for suffix in ("", "-views"):
            png = root / f"{capture_basename(title)}{suffix}.png"
            if png.exists():
                extras.append({"name": title + (" views menu" if suffix else ""),
                               "file": png.relative_to(ROOT).as_posix(),
                               "sha256": hashlib.sha256(png.read_bytes()).hexdigest()})
    return {"captures": facts, "extras": extras, "available": len(facts) == len(PRESETS)}


CANDIDATE_FINDINGS = (
    ("Property editing is dialog-driven for many entities (warp, deformation stage, mesh geometry, weights, constraints) while the Inspector shows flat groups.",
     "Inventory `mesh.inspect_*`, `rig.*_configure`; title strings in `rig_controls.hpp`",
     "Which dialogs become Inspector sections or typed panels, and which stay modal?"),
    ("Dynamic action groups (interpolation choices, per-view key commands, stored selections) have no static home row.",
     "`dynamic_actions` in the JSON snapshot",
     "Which panel or shortcut-only layer should host these repeatable commands?"),
    ("Tools and Viewport panel buttons use text-only labels; there is no icon set yet.",
     "`workspaces.cpp` `build_panels`; `editor_style.cpp` panel rules",
     "What icon roles and 16/20 px assets should accompany the labels in a later visual pass?"),
    ("Menu items do not display active shortcut chords, and menu-bar mnemonics are not yet audited consistently across platforms.",
     "`menu_organizer.hpp`; grouped menu titles in `main.cpp`, `animation_panel.cpp`, `rig_controls.hpp`, `mesh_editor.cpp`, `workspaces.cpp`; `docs/design/EDITOR_UX.md`",
     "Should menus expose read-only active chord hints and a consistent mnemonic scheme while keeping `InputRouter` as the sole dispatcher?"),
    ("Native macOS smoke checks assert Qt accessible properties and synthetic focus traversal, but an independent screen-reader announcement audit and Windows native keyboard verification remain open.",
     "`docs/design/EDITOR_UX.md` verification limits; `exercise_panels` UX checks",
     "Which VoiceOver/Narrator and Windows native keyboard checks should gate a later accessibility release gate?"),
)

def findings(snapshot: dict, report: dict, output: Path) -> str:
    """Write the draft design findings Markdown and capture report."""
    lines = [
        "# Draft UI design findings",
        "",
        "Generated by `tools/dynamo_ui_designer.py findings` from the inventory and preset captures.",
        "Accepted surface and visual decisions live in `docs/design/EDITOR_VISUAL_SYSTEM.md`, and UX",
        "decisions live in `docs/design/EDITOR_UX.md`; the questions below are remaining follow-ups",
        "for later UI and UX passes.",
        "",
        "## Inputs",
        "",
        f"- Action inventory: `{INVENTORY_MD}` ({len(snapshot['actions'])} actions, {len(snapshot['menus'])} homes).",
        f"- Preset captures: {len(report['captures'])} of {len(PRESETS)} present.",
        "- Layout code: `editor/application/workspaces.cpp` (`apply_default`, `update_toolbar`) and",
        "  `editor/application/editor_style.cpp` (`apply_editor_style`).",
        "",
        "## Current state",
        "",
        "- Menu homes still carry dialog and one-shot commands: " + ", ".join(f"`{m}`" for m in snapshot["menus"]) + ".",
        f"- The Tools panel hosts {len(snapshot['toolbar'])} actions in Mode, Transform, Mesh, Paint and View sections; visibility is per preset.",
        "- The Mode row is followed by a read-only, non-focusable authoring context label for the selected rig, preview character and active clip.",
        "- The Viewport panel hosts seven display checkboxes and five quick view commands, synced with viewport preferences.",
        f"- {sum(not a['menu_entry'] for a in snapshot['actions'])} panel-owned actions are registered on the ActionRegistry without duplicate menu items.",
        "- One Settings menu holds Keyboard Shortcuts, Editor Preferences and Viewport Preferences.",
        "- Long top-level menus group one-shot commands into task submenus: Animation, File, View, Rig, Mesh, "
        "Workspace and Views; root commands stay at the top and action ids and shortcuts are unchanged.",
        "- The Diagnostics dock toggle lives in Views > Docks instead of a duplicate one-item top-level menu.",
        "- Presets share one stable dock map; diagnostics and console stay tabbed with the animation dock.",
        "",
        "## Remaining follow-up questions",
        "",
        "| # | Finding | Evidence | Design question |",
        "|---:|---|---|---|",
    ]
    lines += [f"| {n} | {f} | {e} | {q} |" for n, (f, e, q) in enumerate(CANDIDATE_FINDINGS, 1)]
    lines += ["", "## Capture files", ""]
    if report["captures"] or report.get("extras"):
        lines += [f"- `{c['file']}` — {c['preset']} (sha256 `{c['sha256'][:16]}…`)" for c in report["captures"]]
        lines += [f"- `{c['file']}` — {c['name']} (sha256 `{c['sha256'][:16]}…`)" for c in report.get("extras", [])]
    else:
        lines.append("- No capture present. Run `python3 tools/dynamo_ui_designer.py capture` in an authorized desktop session.")
    lines += [
        "",
        "## Next steps for the role",
        "",
        "1. Review the remaining follow-up questions in later UI and UX passes.",
        "2. Keep `ui_owner` and captured preset evidence synchronized when surfaces change.",
        "3. Update `docs/design/EDITOR_VISUAL_SYSTEM.md` before a later UI pass changes tokens or docking.",
        "",
    ]
    text = "\n".join(lines)
    output.mkdir(parents=True, exist_ok=True)
    (output / "findings.md").write_text(text, encoding="utf-8")
    (output / "capture.json").write_text(json.dumps(report, indent=1) + "\n", encoding="utf-8")
    return text


def main(argv: list[str]) -> int:
    """CLI entry point for inventory, capture, findings and run."""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    sub.add_parser("inventory")
    cap = sub.add_parser("capture")
    cap.add_argument("--editor")
    cap.add_argument("--output", default=str(ROOT / DATA_DIR / "captures"))
    cap.add_argument("--timeout", type=int, default=240)
    sub.add_parser("findings")
    run = sub.add_parser("run")
    run.add_argument("--editor")
    run.add_argument("--skip-capture", action="store_true")
    args = parser.parse_args(argv)
    if args.command in {"inventory", "run"}:
        snapshot = write_inventory()
        print(f"inventory: {len(snapshot['actions'])} actions, {len(snapshot['menus'])} homes, "
              f"{len(snapshot['dynamic_actions'])} dynamic groups")
    if args.command == "capture" or (args.command == "run" and not args.skip_capture):
        editor = Path(args.editor) if args.editor else default_editor()
        if editor is None:
            print("capture: no built foundation_editor found; build the mac-arm64-editor-release preset first",
                  file=sys.stderr)
            if args.command == "capture":
                return 2
        else:
            code = capture(editor, Path(args.output), args.timeout)
            print(f"capture: exit {code}")
            if code != 0:
                print("capture: the editor did not finish; run it in an authorized desktop session "
                      "and check capture.log", file=sys.stderr)
                return code if args.command == "capture" else 0
    if args.command in {"findings", "run"}:
        text = findings(inventory_snapshot(), capture_report(), ROOT / DATA_DIR)
        print(f"findings: {len(text.splitlines())} lines")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main(sys.argv[1:]))
    except InventoryError as error:
        print(f"inventory error: {error}", file=sys.stderr)
        raise SystemExit(1)
