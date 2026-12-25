# Editor layout and command placement

Status: owner-approved target design (2026-12-22). Slices 1 (menus) and 2 (viewport tools) are implemented
locally with partial macOS verification under issues [#312](https://github.com/aydinuzmez/DynaMo2D/issues/312) and
[#313](https://github.com/aydinuzmez/DynaMo2D/issues/313). Slice 3 (Properties) is implemented locally
with partial macOS verification under
[#314](https://github.com/aydinuzmez/DynaMo2D/issues/314): 0 of 29 dialogs remain. Slice 4 (Animation panel)
is implemented locally with partial macOS verification under [#315](https://github.com/aydinuzmez/DynaMo2D/issues/315). The current editor is described by [the visual system](EDITOR_VISUAL_SYSTEM.md), [the UX model](EDITOR_UX.md) and
[the UI inventory](UI_INVENTORY.md). Those documents stay authoritative for shipped behavior until each
slice below lands and passes its checks.

The design changes placement and presentation only. Action ids, the Command API, undo and redo, mode
rules and the project format stay as they are. DynaMo uses its own icons, colors and assets.

## Problems addressed

- 109 of the 304 actions mapped at design time open a dialog, including 29 that only edit properties of the selected object.
- Mesh, weight and deformation tools are registered in the View menu, and some FFD commands appear in both
  View and Mesh.
- Preview, apply and cancel are separate commands for weight cleanup, weight copy, weight projection and
  boundary weld.
- Six workspace presets and a separate Setup/Animate switch describe overlapping states.

## Placement rule

A command lives beside the thing it affects. Each command has one primary home. Search reaches all of them.

| Home | Contents | Actions | Dialogs today |
|---|---|---:|---:|
| Top bar | Save, Undo, Redo and the four workspace tabs | 8 | 0 |
| Project menu | Project, import, export, scripting and settings, opened from the logo | 17 | 16 |
| Add button | Everything that creates an object | 22 | 22 |
| Hierarchy row menu | Commands on the selected object | 23 | 11 |
| Properties | Values and settings of the selected object | 29 | 29 |
| Controls panel | Rig control sliders | 4 | 3 |
| Viewport tools | Tools for the active tab | 54 | 12 |
| View button | Display switches and camera commands | 20 | 1 |
| Animation panel | Playback, keys, curves, clips and audio | 64 | 12 |
| Panels menu | Panel visibility, saved layouts and the Weights panel's own commands | 29 | 3 |
| Shortcut only | Keyboard variants, listed in Shortcut Settings | 35 | 0 |
| **Total** | | **304** | **109** |

The [appendix](#command-map) lists every inventoried action id and four registered actions that the inventory
tool currently misses. New actions need a home before implementation.

## Window layout

| Area | Default panel | Notes |
|---|---|---|
| Top | Project bar | Fixed, outside the dock layout |
| Left | Hierarchy | |
| Center | Viewport | Tool panel in a strip directly below the viewport |
| Right | Properties, Controls and Agent as tabs | Properties replaces the Inspector title |
| Bottom | Animation | Spans the full window width by default |

Panels can be resized, tabbed together, moved to another area, hidden and restored. The Panels menu lists
every panel, Python Console, Diagnostics, saved layouts and Restore Default Layout. In setup tabs the
Animation panel shrinks to a slim bar that offers a switch to Animate.

### Project bar

From left to right: logo menu, Save, Undo, Redo, document name with unsaved marker, workspace tabs, Export,
Panels, command search. New, Open and Save As move from the quick buttons into the logo menu.

The logo menu groups commands under Project, Import, Export, Automation and Settings. Until slices 3 and 4 land,
**More Commands** holds Edit & Tools, Rig, Mesh and Animation, and Workspace stays in the logo menu.

### Workspace tabs

The tabs are **Rig, Mesh, Weights, Animate**, in the order an author normally works. Rig, Mesh and Weights
edit the setup. Animate edits the active clip. The tab decides the mode, so the viewport has no separate
Setup/Animate switch. The status line states what an edit affects.

The editor starts in Rig with Move, so that a click shows the handles at once. A custom layout opens again as it was left.

The other two presets are absorbed:

- **Deformation:** Animate offers Edit: Bones, Mesh points or Warp grid. Deformers are added and edited in Properties.
- **Rig Controls:** the Controls panel, available in every tab.

## Feature map

Every object type in the engine has the same four places: created in + Add or its owner's Properties, found in
Hierarchy, edited in Properties or the viewport, and keyed in Animation when it has an animation channel.

| Feature | Find in Hierarchy | Edit | Key |
|---|---|---|---|
| IK, Aim, Transform, Path and Physics constraints | Constraints folder. The constrained bone's Properties links to it. | Properties | Mix, IK bend, target, transform influences, path values, physics values |
| Mesh points (FFD) | In the **Mesh points** folder of their mesh | Animate, Edit: Mesh points | One key per mesh holds its whole shape |
| Warp grid | Under its image | Setup grid in Mesh. Motion in Animate, Edit: Warp grid. | Strength and grid points |
| Deformation order | Image Properties, Deform | FFD, warp and affine stages can be ordered. Weights always run last. | Stage strength |
| Mesh | Under its slot | Mesh tab | Through FFD and warp |
| Weights | Image Properties | Weights tab | Not keyed |
| Slot color, image and draw order | Slot and Draw order folder | Properties | Tint, attachment, draw order |
| Image sequence | Image Properties | Properties | Frame, rate, mode |
| Path, bounding box, clipping shape, point | Under their slot | Properties and viewport | Not keyed directly |
| Skins | Skins folder | Properties | Not keyed |
| Rig controls and drives | Controls panel | Controls and Properties | Control value |
| Events | Events folder and event row | Animation | Frame markers |
| Linked characters | Hierarchy | Properties | Through their clips |

## Data flow from code to UI

The interface reads the feature set from code. Panels do not keep separate hand-written lists.

| Interface | Source in code |
|---|---|
| Menus, + Add, row menu, search | `ActionRegistry` id, label, mode and availability |
| Hierarchy icon and folder | Object type in `RigDefinition` |
| Properties fields | The property table in `inspector_properties.hpp` |
| Key buttons and Animation rows | `AnimationChannel` of the property |

`editor/input/command_catalog.cpp` stores one home per action id and supplies the unavailable reason. The UI
inventory test fails when a registered action has no home. Later slices add the same check for each
object type, constraint kind or animation channel. Some fields, including clipping settings, are not in the
property table yet and are added in slice 3.

## Hierarchy

A tree with colored type icons for bones, slots, images, constraints, draw order, skins, events, animations
and audio. Icons differ in shape as well as color. One line above the rows holds search and **+ Add**. The type
filter, Expand All and Collapse All open from the button inside the search field. The selected row shows a **⋯**
button that opens the same menu as right click.

The list stays calm, so names carry it:

- Type icons are dim until the pointer or the selection reaches their row.
- An open eye shows only on the row under the pointer and on selected rows. A crossed eye always shows. Animate shows only
  crossed eyes, because it cannot change the setup.
- Bones and slots with the same name in one rig get a short grey note from the parents where their paths split. Only the
  odd one out is marked: "Hand" and "Hand Back". When space is short the name is cut before the note.
- There is no count and no column title. "Selection not in list" with **Reveal** shows only while a search or filter keeps
  selected objects out of the list.
- The list scrolls to what is selected on the character, and a tab with less room keeps the selected row in view.
- Escape empties the search.

The list and the character point at each other, without a click:

- A row under the pointer highlights its bone or outlines its image after a short wait. A slot outlines its image, and a
  constraint shows the bones it works with.
- A part under the pointer lights its row, or the closed row above it. The list never opens or scrolls for it, and the
  selection stays.

**Put Away** (Shift+H, `selection.put_away`) takes the selected bones, slots, objects or rigs and everything below them off
the screen, in every tab. They are not drawn and cannot be clicked or dragged, but still animate. Constraints that move only
these parts go too, with a target bone that nothing else uses. The part stays selected. Its row turns grey, closes and ends
in "away". The key, **Bring Back** in the row menu or a click on "away" returns it. One line above the list names the part, or
counts several, and its × brings all back. **Put Away Others** keeps only the selected parts, their parents and their targets.
**Bring All Back** is in the View menu. While the editor asks for a target, everything shows.

This is a view state. It is never saved, exported or undoable, and another project starts without it. H is a different command,
**Hide in Setup**, which changes the project.

### Animate

Animate lists only what an animator picks: the rig of the open clip with its bones, constraints and controls. Slots and
images are at the top of Properties, and the Animation panel marks the selected part and shows its keys, so the list has no
key counts. A selected slot or image has no row here, and its closed bone stays closed.

- Search and the type filter still look through the whole project.
- Another clip lists its own rig. Without a clip, or while the editor asks for an object or image, the list is complete.
- Other tabs list the whole project and return to their scroll position.

The Rig Controls list still marks controls with keys. This completes the calm hierarchy that an animator and a designer
agreed on after using the editor.

Implemented under [#313](https://github.com/aydinuzmez/DynaMo2D/issues/313): colored type icons
(`hierarchy_icons.cpp`), an eye per row for Setup visibility, collapse and expand commands, and folders for
constraints, controls, skins, meshes, animations and project images. A folder groups rows in the panel only; it is not
an object and is not saved. The type filter is a list with icons. Draw order, events and audio are not objects and have
no folder. The calm list above is implemented too.

A slot that holds one image and nothing else takes one row. It starts closed, and Expand all leaves it closed. Its arrow
opens it. Selecting the image on the character opens it too, and it closes when a selection outside the list leaves it.
Slots with several images, or with an image that has deformers, behave like other rows.

**+ Add** groups: Bones, Artwork, Constraints, Character, Motion.

## Properties

Sections depend on the selected object. Fields edit in place and replace the matching dialogs.

| Selection | Sections |
|---|---|
| Bone | Slots, Transform, Bone, Constraints with Add constraint |
| Slot | Slot, Image |
| Image | Its slot, Transform, Image, Mesh, slot order, Deform in stack order with Add deformer |
| Constraint, FFD, warp grid, slot attachment, skin, animation | Fields of that type, see [feature map](#feature-map) |

**Slots** comes first for a bone and for artwork. A bone shows all its slots and artwork shows its own. Each slot has its
name, its draw order and its images as small pictures. One click shows an image, and **None** shows no image where a slot
has several. The bone or artwork stays selected, so a mouth and eyes change side by side. In Animate the same clicks make
keys, and ◆ marks an image or order with a key on this frame. The pictures follow the skin on the character. The name
opens the slot with all its fields. A line below appears only for a slot that shows no image, is hidden in setup, is
transparent, or uses a key that no skin has.

## Viewport

Bones are filled, tapered shapes with a dark edge and a joint ring. The bone under the pointer lights up and shows
its name. Move, Rotate, Scale and Shear have different handles. Bones fade while a mesh or weight tool is active.
Where rigs overlap, a click in Animate selects the rig of the current clip and a click in Rig stays on the selected
rig.

The tool panel changes with the tab. Every tool shows an icon and a text label. A chevron hides the panel and
leaves a small Tools button. When space is short, tools wrap to more rows and labels stay. The panel sits below
the viewport and never covers the artwork.

| Tab | Groups |
|---|---|
| Rig | Tools (Create bone, Test pose), Transform values, Axes, Don't move |
| Mesh | For an image: Make mesh, Trace. For a mesh: Points, Edges, Fill, Trace, Reset. For a warp in use: its tools |
| Weights | Bones (Bind bones, Auto weights), Brush (Add, Subtract, Replace, Smooth), Bone, Size and Strength, Check (Test pose, Fix weights) |
| Animate | Edit (Bones, Mesh points, Warp grid), Transform values with key buttons, Axes for bones or Shape (Soft select, Reset, More) for points |

- The Mesh row is being replaced step by step. The accepted design is in [Mesh tab design](MESH_TAB.md).
- **Points** works on the artwork, not in a dialog. See [Shape a mesh with points](EDITOR_UX.md#shape-a-mesh-with-points).
- **Test pose** uses the existing temporary Pose Mode (`character.pose_mode`). The viewport shows
  "Test pose, setup unchanged" while it is active, and "Test pose, painting weights" while Paint is on.
  In Weights a selected bone keeps the mesh that was painted or selected last, and becomes the bone to paint when
  the mesh uses it.
- In Weights the selected mesh wears its weight colors, except in Test pose while Paint is off. See
  [See the weights of a mesh](EDITOR_UX.md#see-the-weights-of-a-mesh).
- **Don't move** (`tool.keep_children`) is a switch. While it is on, direct child bones, their descendants and the
  images of the edited bone stay in place. It applies to the viewport tools and the number fields. A weighted mesh
  still follows its bones. `rig.bone_compensate` keeps the dialog for exact offsets in the bone's menu.
- A mesh, weight or bone creation tool ends when a tab without it opens. Mesh points and Warp grid stay active between
  Mesh and Animate.
- Mesh and Weights select objects but do not move them. Handles are hidden, and drags and arrow keys leave objects in
  place. Test pose turns moving on. So does a transform shortcut, until a mesh tool or another tab is chosen. Last Tool
  and a right click only end the mesh tool there. Rig and Animate return to the last transform tool.
- **Bone** names the bone being painted and lists the bones of the mesh. Selecting an unbound bone keeps the current
  one and shows a message.
- **Bind bones** opens a bar in the same place. A click on a bone of the character binds it to the mesh, and a second
  click removes it. The bound bones are highlighted, and a list in the bar does the same from the keyboard. Apply writes
  one undo step. A mesh that followed one bone gets automatic weights at once. A painted mesh keeps its weights, unless
  **Set automatic weights** is on. A linked character shares the bones of its rig, so bones are bound in the rig.
- **Auto weights** gives each point to its nearest bone and blends into the neighbors around a joint. **Blend** sets the
  width, and the mesh shows the result while it changes. It covers the selected points, or the whole mesh.
- **Fix weights** offers Clean up and Copy from image. Each opens a bar between the viewport and the tools. The mesh
  shows the result while the settings change. Apply writes one undo step. Cancel, Escape or leaving the tool drops
  the preview. The fix covers the selected points, or the whole mesh when none is selected.
  Both commands stay available in Setup. Without a selected mesh the bar lists the visible ones and starts when one is chosen.
- **Trace** opens a bar in the same place and draws the new mesh on the character, above other
  artwork. Alpha and Detail each have a slider and a number. **Fill** uses the same bar with Detail only, and **Reset** of a mesh without settings. The bar
  shows the point and triangle counts and the affected rig. Apply or Enter writes one undo step and selects the mesh.
  Cancel, Escape or another tab drops it. Selecting another image previews that one.
  A selected slot stands for the image that it shows.
- The Mesh tab draws the edges of the selected mesh while no mesh tool is on. The outline is teal, like
  the outline of a selected image, and the inner edges use the color of the Trace preview.
- The Mesh tools reserve no empty row. The row of a warp grid opens with its tool, and the artwork keeps its place.
- Slots, clipping shapes, bounding boxes, paths, points and constraints are added without a dialog and their settings are in the Inspector. A transform constraint, and a path
  constraint in a rig with several paths, open a bar in the same place that asks for the bone or path to follow.
- Project images live in the hierarchy, in the **Images** folder, and are dragged into the viewport or onto a row. A
  drop into the viewport asks nothing and leaves the image loose until it is attached in the hierarchy. The bar never
  lists images. It only says what an image is for, or asks for the bone of **Attach to Bone…**.
- The fields of selected animation keys, or of a selected event, are the first section of the Inspector. They need no
  window.
- Settings of a temporary operation belong in this bar. Lasting properties belong in the Inspector.
- Opening or closing this bar leaves the artwork at the same height on the screen. The bar covers the lowest part instead.
- Copying single points by ID and boundary welding stay in the Weights panel, with their own preview and apply commands.
- **Transform values** follow the active tool: X and Y for Move and Scale, the angle for Rotate and X for Shear. They
  show and edit the same local values as the Inspector, except that X and Y for Move are the world position while the
  World axes are chosen. When a parent and its child are selected together, X and Y stay local. ≠ marks objects with different values. In Animate the key
  button keys the shown values (`animation.key_transform`).
- The **View** button holds display switches, camera commands and image reload. A command with a visible button has no row
  there, by owner decision on 2026-12-24. This leaves out the icons beside **View**, and Use World Axes, which **Local** and
  **World** show. Rows that belong to one kind of work show
  only in its tab: the ghost options at the top in Animate, the reference image in Rig, and the mesh checks in
  Mesh and with the point and warp tools of Animate. The rows of every tab keep their order. A row that is only
  unavailable for the moment, such as Frame Selection, stays visible. Each row shows its shortcut.
- In the Weights tab **Add**, **Subtract**, **Replace** and **Smooth** form one joined bar, because exactly one kind of
  brush is always chosen. Choosing a kind also starts painting, and only **Paint** ends it. The chosen kind stays marked
  while painting is off. **Paint** and the kinds stay available while painting is on, also after Escape clears the
  selection. A kind starts painting only in the Weights tab.
- Icon buttons stand at the left of **View**: **Show Bones** in every tab, and before it **Motion Path** and **Ghost
  Skeleton Poses** in Animate. They are filled while the display is on and stay when the tools are hidden. A right click on
  the ghosts opens Ghost Skeleton Options. They are the only viewport buttons without a text label, by owner decision on
  2026-12-24. A tab has at most three, so another one replaces one of them. They are not on the image, where they would
  cover the character and take its clicks.

## Animation panel

- The header row starts at the left with Auto Key, Key, clip, New, frame, length and frame rate. Playback sits
  above the channel list. The ruler, event row and keys sit on the right.
- The **All Keys** row carries the channel filter and Expand All beside its label.
- Each channel row shows its value at the playhead and a key button. The value is the one the keys store, relative to
  the setup pose for bones. Click it to type. Enter, Tab or leaving the field accepts, Escape drops the text. The result
  is an unkeyed change, or a key with Auto Key. The button is filled when the row has a key at the playhead and
  amber for an unkeyed change. It adds, updates or removes that key. Image rows have the button only.
- Dragging a numeric row right raises its value and dragging left lowers it. The pointer shows this over the row.
- X and Y of one property share a group row in the Dopesheet when both have a track. Its button covers both. Graph
  keeps one row per curve with the same controls. A narrow channel list hides the values first.
- All points of a mesh share one **Mesh points** row in the Dopesheet. One diamond stands for the whole shape. Graph lists
  the curve of each point.
- Every second row has a slightly lighter background that runs from the channel list through the keys. The active
  channel keeps its own color.
- The footer switches Dopesheet and Graph and sets Stepped, Linear or Bezier between keys. It also holds zoom,
  the time scroll bar and Options.
- **Reduce Keys** in the Keys menu and in Options opens a bar below the viewport. It thins out the selected keys, or the
  whole clip when no key is selected. **Points may move** sets how far a bone end or mesh point may be from the original
  on any frame, in project units, and starts at half a percent of the size of the rig. The character shows the result and plays it, keys that
  will go are dim in the Dopesheet and Graph, and Graph draws the new active curve in amber over the old one. The bar tells the counts and the
  largest change. Apply is one undo step. Cancel, Escape in the bar or the viewport, another clip or another tab leaves the clip as it was. The pose cannot be edited meanwhile, because it is not
  the pose of the clip.
- **Options** holds Repeat, Speed, Loop range, Snap to frames, Lock channel selection, Move later keys too,
  Sync with graph, selected-key operations, Duration, Crossfade and Audio. A footer button names active modes
  that would otherwise stay hidden in the menu.
- Repeat stays beside the playback buttons as well, because its state affects every playback.
- In Rig, Mesh and Weights a slim bar replaces the closed panel. It names the current clip and opens Animate. It
  hides while the Animation panel is open and while the viewport fills the window.
- In Weights the bar also has Play, Pause, Stop and Repeat. The clip shows its pose only: the brush keeps working, transform
  tools refuse to edit, no key is written and the status line reads "Clip preview, setup unchanged". Pause holds the
  frame. Stop, or another tab, returns to the setup pose.

### Owner decisions for slice 4

Approved on 2026-12-22 after a first-use test by an animator role. These change earlier timeline behavior.

1. **Playhead.** Clicking or scrubbing the ruler and pausing playback land on whole frames. Hold Shift or turn off
   Snap to Frames for exact positions.
2. **Summary diamonds.** The diamonds in the All Keys row and in group rows select and move every key behind them.
3. **Double-click.** Double-clicking a key opens its settings. Delete and the menu remove keys.

## Agent panel

The panel hosts a proposal preview and Apply or Discard. The conversation stays in the connected program, such as
Claude or Codex, by owner decision on 2026-12-23. An applied proposal is one undo step
through the Command API. The panel is a tab beside Properties and Controls, closed by default. A bar below the viewport
names the previewed proposal. The panel is outside the slices below. The [design](AGENT_PANEL.md) lists what is
implemented and what awaits owner review.

## Command search

Search lists actions with their current location and active shortcut. Unavailable actions stay in the list and
explain why. Held keys, and commands that need keyboard focus in the tree, Dopesheet or Graph, are left out
because the search dialog takes that focus. They remain in the shortcut settings.

Open it from the project bar, the logo menu or `cmd + K`.

## Owner decisions for slice 2

Approved on 2026-12-22.

1. **Tool panel position.** A thin strip directly below the viewport.
2. **Shortcuts.** `cmd + K` opens command search. `cmd + E` is a second Setup/Animate binding beside `cmd + TAB`.
   `F5` to `F8` open Rig, Mesh, Weights and Animate. Saved custom shortcut profiles keep their own bindings.
3. **Placement rule.** The active tab's tools live in the viewport tool panel, and display and camera controls live
   in the View button. `AGENTS.md` and the agent workflow carry the same sentence.
4. **Custom layouts.** Saved layouts move to `workspace/v3/` automatically. The `workspace/v1/` and `workspace/v2/`
   keys stay unchanged as the backup. Edited Deformation and Rig Controls layouts become custom layouts.

## Implementation slices

Each slice needs a tracked issue, automated tests, a UI and UX review, and separate native evidence for macOS
and Windows.

| Slice | Scope | Acceptance |
|---|---|---|
| 1. Menus | Logo menu groups, + Add, row menu, Panels menu, command search | Every action id is reachable from its mapped home or search. Command identity, availability and shortcuts are unchanged. |
| 2. Viewport tools | Tabs, per-tab tool panel, Test pose, View button | All tools fit at 1080 × 640 with labels. Keyboard, focus and accessible names are covered. Presets and saved layouts migrate. |
| 3. Properties | Move 29 property dialogs into sections, one object type at a time | Same values, validation and undo steps as the replaced dialog. |
| 4. Animation panel | Full-width default, footer, Options | Existing timeline, graph, keyboard and rendering tests pass. |

Slice 3 is the largest. Progress by type:

| Type | Actions | State |
|---|---|---|
| Slot | `rig.slot_configure`, `rig.slot_attachment` | Implemented |
| Bone, with Constraints links and Add constraint | `rig.bone_length` | Implemented |
| Constraint, all five kinds | `rig.constraint_configure` | Implemented |
| Image and mesh attachments | `rig.attachment_configure`, `rig.image_sequence`, `mesh.attachment_uv` | Implemented |
| Skin | `rig.skin_configure` | Implemented |
| Slot attachments: bounding box, clipping, path, point | `rig.hitbox_configure`, `rig.hitbox_bounds`, `rig.clipping_configure`, `rig.path_configure`, `rig.point_coordinates` | Implemented |
| Warp, FFD point and deformer order | `mesh.create_warp`, `mesh.warp_targets`, `mesh.create_warp_point`, `mesh.edit_stack`, `mesh.bind_stack_strength` | Implemented |
| Warp point values. Move, Rotate and Scale are viewport tools | `mesh.inspect_warp_lattice` | Implemented |
| Driven parameter with its response curve, and stage strength | `mesh.edit_deformation` | Implemented |
| Vertex values, FFD point and position after each stage | `mesh.inspect_geometry`, `mesh.inspect_stages` | Implemented |
| Characters | `character.skin`, `character.artwork`, `character.mesh_attachment`, `character.length`, `character.translation`, `character.reset_override`, `mesh.edit_character_weights` | Implemented |

## Evidence and limits

The layout was tried in an interactive mockup at 1440 × 900 and 1080 × 640. The mockup shows placement and does
not run editor code. Slices 1 to 4 have partial native macOS evidence. Windows, screen reader and
performance evidence does not exist for this design.

## Command map

Generated from the 304 actions listed in `ui-inventory.json` at design time. Slice 1 found 39 more registered
actions that the inventory had missed: the four window-level actions below, 24 hierarchy navigation actions
(`editor.tree.*`), five draw order steps and six Dopesheet and Graph interpolation shortcuts. The tree
and interpolation groups are Shortcut only, and the draw order steps are in the slot's item menu. It also added `editor.command_search`. The inventory now lists 369, including the later `warp.translate`,
`warp.rotate`, `warp.scale`, `ffd.edit_offsets`, `mesh.drag_vertex_uv`,
`animation.key_transform`, `tool.keep_children`, `mesh.clean_weights`, `mesh.copy_weights`, `rig.attach_image`, `mesh.bind_bones`, `mesh.auto_weights`, `animation.smooth_loop`, `animation.paste_opposite`, `project.runtime_export`, `animation.key_pose`, `animation.rename_clip`, `animation.duplicate_clip`,
`animation.delete_clip`, `animation.paste_mirrored`, `selection.put_away`, `selection.put_away_others`, `selection.bring_back_all` and `animation.reduce_keys`. The counts in this document exclude those 64.

| Action | Home |
|---|---|
| `settings.editor` | Project menu, Settings |
| `editor.command_search` | Project menu and project bar |
| `editor.main_menu` | Shortcut only (opens the logo menu) |
| `editor.about` | macOS application menu, and the logo menu on other platforms |
| `editor.quit` | macOS application menu, and the logo menu on other platforms |

`editor.about` and `editor.quit` are registered on macOS only today.

### Top bar (8)

`animation.mode`, `history.redo`, `history.undo`, `project.save`, `workspace.animation`, `workspace.mesh_editing`, `workspace.rigging`, `workspace.weight_painting`

### Project menu (17)

`project.atlas`, `project.browse_assets`, `project.merge`, `project.new`, `project.open`, `project.open_browse`, `project.open_recent`, `project.png_export`, `project.psd_import`, `project.psd_reimport`, `project.python_console`, `project.recover`, `project.runtime_preview`, `project.save_as`, `project.welcome`, `settings.shortcuts`, `settings.viewport`

### Add button (22)

`animation.audio_import`, `animation.create`, `animation.events`, `character.link`, `character.link_external`, `editor.new.new_skin`, `editor.new.new_slot`, `mesh.create_rig_control`, `rig.aim_create`, `rig.attachment_clipping`, `rig.attachment_hitbox`, `rig.attachment_mesh`, `rig.attachment_path`, `rig.attachment_point`, `rig.attachment_region`, `rig.bone_create`, `rig.constraint_create`, `rig.create`, `rig.ik_create`, `rig.path_constraint_create`, `rig.physics_constraint_create`, `rig.reference_image`

### Hierarchy row menu (24)

`animation.copy_bone_pose`, `character.make_unique`, `character.preview`, `character.preview_external_animation`, `character.refresh`, `character.reset_transform`, `editor.selection.draw_order_down`, `rig.animate_order_bottom`, `rig.animate_order_top`, `rig.attach_image`, `rig.bone_duplicate`, `rig.bone_visibility`, `rig.draw_order`, `rig.duplicate`, `rig.reparent`, `rig.skin_default`, `rig.skin_select`, `selection.all`, `selection.clear`, `selection.delete`, `selection.manage_groups`, `selection.next`, `selection.previous`, `selection.rename`

### Properties (29)

`character.artwork`, `character.length`, `character.mesh_attachment`, `character.reset_override`, `character.skin`, `character.translation`, `mesh.attachment_uv`, `mesh.bind_stack_strength`, `mesh.create_warp`, `mesh.create_warp_point`, `mesh.edit_character_weights`, `mesh.edit_deformation`, `mesh.edit_stack`, `mesh.inspect_geometry`, `mesh.inspect_stages`, `mesh.inspect_warp_lattice`, `mesh.warp_targets`, `rig.attachment_configure`, `rig.bone_length`, `rig.clipping_configure`, `rig.constraint_configure`, `rig.hitbox_bounds`, `rig.hitbox_configure`, `rig.image_sequence`, `rig.path_configure`, `rig.point_coordinates`, `rig.skin_configure`, `rig.slot_attachment`, `rig.slot_configure`

### Controls panel (4)

`mesh.create_drive`, `rig.animate_control`, `rig.edit_control`, `rig.reset_control`

### Viewport tools (54)

`character.commit_pose`, `character.pose_mode`, `character.reset_pose`, `editor.tools.local_axes`, `editor.tools.world_axes`, `ffd.clear_offsets`, `ffd.copy_pose`, `ffd.paste_pose`, `ffd.reset_to_setup`, `ffd.rotate`, `ffd.scale`, `ffd.scale_x`, `ffd.scale_y`, `ffd.soft.exponent`, `ffd.soft.radius`, `ffd.soft.toggle`, `ffd.translate`, `mesh.drag_attachment_uv`, `mesh.edit`, `mesh.edit_warp_lattice`, `mesh.from_region`, `mesh.generate_hull`, `mesh.stack_viewport_controls`, `mesh.trace_image`, `mesh.viewport_add_face`, `mesh.viewport_delete`, `mesh.viewport_edges`, `mesh.viewport_faces`, `mesh.viewport_flip`, `mesh.viewport_insert`, `mesh.viewport_select_boundary_loop`, `mesh.viewport_split`, `mesh.viewport_triangulate`, `mesh.viewport_triangulate_outline`, `mesh.viewport_uv`, `mesh.viewport_vertices`, `mesh.viewport_warp`, `mesh.viewport_weight_add`, `mesh.viewport_weight_bone`, `mesh.viewport_weight_replace`, `mesh.viewport_weight_smooth`, `mesh.viewport_weight_subtract`, `rig.bone_compensate`, `tool.create`, `tool.rotate`, `tool.scale`, `tool.shear`, `tool.translate`, `tool.weights`, `warp.clear_offsets`, `warp.reset_to_setup`, `warp.soft.exponent`, `warp.soft.radius`, `warp.soft.toggle`

### View button (20)

`animation.ghost_options`, `animation.ghosting`, `editor.options.bone_names`, `editor.options.show_bones`, `ffd.foldover_overlay`, `mesh.stack_preview`, `mesh.viewport_bind_overlay`, `rig.reference_visibility`, `viewport.background`, `viewport.filter`, `viewport.flip_horizontal`, `viewport.frame_all`, `viewport.frame_selection`, `viewport.grid`, `viewport.motion_path`, `viewport.overlays`, `viewport.reload_images`, `viewport.wireframe`, `viewport.world_axes`, `viewport.zoom_100`

### Animation panel (64)

`animation.add_property`, `animation.audio_export`, `animation.audio_offset`, `animation.audio_remove`, `animation.auto_key`, `animation.collapse_all`, `animation.copy_keys`, `animation.curve`, `animation.curve_frame`, `animation.curve_visibility`, `animation.cut_keys`, `animation.delete_keys`, `animation.duplicate_keys`, `animation.duration`, `animation.expand_all`, `animation.first_key`, `animation.focus_playhead`, `animation.frame_rate`, `animation.interpolation.bezier`, `animation.interpolation.linear`, `animation.interpolation.stepped`, `animation.key`, `animation.key_active`, `animation.key_display_options`, `animation.key_edited`, `animation.key_selected`, `animation.key_shown`, `animation.key_tracks`, `animation.key_visibility`, `animation.last_key`, `animation.lock_channels`, `animation.loop_end`, `animation.loop_start`, `animation.mix_preview`, `animation.next_frame`, `animation.next_key`, `animation.offset_time`, `animation.paste_hold`, `animation.paste_keys`, `animation.pause`, `animation.physics_reset`, `animation.play_forward`, `animation.play_reverse`, `animation.playback_speed`, `animation.previous_frame`, `animation.previous_key`, `animation.remove_track`, `animation.repeat`, `animation.restart`, `animation.reverse_time`, `animation.scale_time`, `animation.seek_end`, `animation.seek_start`, `animation.select_channel_target`, `animation.show_dopesheet`, `animation.show_graph`, `animation.snap`, `animation.stop`, `animation.sync_time_views`, `animation.timing_adjust`, `animation.timing_offset`, `animation.timing_shift`, `animation.track`, `animation.transition`

### Panels menu (30)

`animation.show_timeline`, `character.show_rigs`, `diagnostics.panel`, `mesh.apply_boundary_weld`, `mesh.apply_weight_cleanup`, `mesh.apply_weight_copy`, `mesh.apply_weight_projection`, `mesh.cancel_boundary_weld`, `mesh.preview_boundary_weld`, `mesh.preview_weight_cleanup`, `mesh.preview_weight_copy`, `mesh.preview_weight_projection`, `mesh.show_stack`, `mesh.show_tools`, `mesh.show_weights`, `view.agent`, `view.animations`, `view.inspector`, `view.playback`, `view.rig_controls`, `view.slot_color`, `view.tools`, `view.tree`, `view.viewport_display`, `workspace.deformation`, `workspace.open_custom`, `workspace.rename_custom`, `workspace.reset`, `workspace.rig_controls`, `workspace.save_as`

### Shortcut only (35)

`animation.back_10`, `animation.cancel.dopesheet`, `animation.cancel.graph`, `animation.copy.dopesheet`, `animation.copy.graph`, `animation.cut.dopesheet`, `animation.cut.graph`, `animation.delete.dopesheet`, `animation.delete.graph`, `animation.forward_10`, `animation.next_clip`, `animation.paste.dopesheet`, `animation.paste.graph`, `animation.previous_clip`, `animation.refresh_tracks`, `animation.select_all.dopesheet`, `animation.select_all.graph`, `editor.general.next_skin`, `editor.general.previous_skin`, `editor.tools.nudge_down`, `editor.tools.nudge_down_10`, `editor.tools.nudge_left`, `editor.tools.nudge_left_10`, `editor.tools.nudge_right`, `editor.tools.nudge_right_10`, `editor.tools.nudge_up`, `editor.tools.nudge_up_10`, `selection.add.<n>`, `selection.set.<n>`, `selection.store.<n>`, `tool.last`, `viewport.demo`, `viewport.pan_drag`, `viewport.zoom_drag`, `workspace.maximize_viewport`
