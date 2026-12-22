# Mode-Aware Editor & Workspace System

This is the current behavior reference for Phase 07 work package `DYN-P07-MODE-WORKSPACE`. Issues #267–274 passed within their documented native macOS ARM64 scope. [Parent #222](https://github.com/aydinuzmez/DynaMo2D/issues/222) and [integration #276](https://github.com/aydinuzmez/DynaMo2D/issues/276) are Done / PASS within the tested macOS ARM64 scope. The combined fixture and full sanitizer regression gate passed after the attachment capture reliability fix. The individual fixtures exercise DynaMo through Qt and Dawn on Metal. Platform and reference limits are recorded below. [Current verification](../development/PHASE_07_VERIFICATION.md#mode-aware-editor-and-workspace-checkpoint)

## Work item 1

Setup and Animate share the document, selection and undo journal. Switching modes cancels active gestures, restores the destination layout and does not advance the document revision. The Rig, Mesh, Weights and Animate tabs set the mode. The `animation.mode` action switches between Animate and the last setup tab. The DynaMo Default profile assigns Command+E and Command+Tab. macOS may reserve Command+Tab for app switching. Physical delivery of both chords is unverified.

The ActionRegistry checks mode and context for bound menus, toolbars, hierarchy context actions, shortcut dispatch and direct invocation. New Skeleton (`rig.create`) can create a root with no selection, while New Bone (`rig.bone_create`) and viewport Create have distinct parent requirements. Animate blocks Setup structural operations. [Native mode and linked-context evidence](../development/PHASE_07_VERIFICATION.md#mode-action-availability-and-linked-context)

## Work item 2

| View | Setup | Animate | Action and DynaMo Default shortcut |
| --- | --- | --- | --- |
| Tree, Inspector, Rig Controls, Metrics and Diagnostics | Toggle existing docks, including with an empty document. | Same docks. | `view.tree`, `view.inspector`, `view.rig_controls`, `diagnostics.panel`. |
| Skins and Preview Character | Open the existing pickers when the project contains the corresponding records. | Same picker prerequisites. | `rig.skin_select`, `character.preview`. |
| Slot Color | For one slot in the source authoring context, focus the existing Tint editor. | Requires one slot and a compatible active clip with a keyable tint channel. | `view.slot_color`. |
| Outline and Selection Overlays | Toggle viewport overlays. | Same. | `viewport.overlays`. |
| Mesh Tools, Weights | Require a selected local mesh or mesh attachment. | Mesh Tools opens the existing deformation controls. Weights is disabled. | `mesh.show_tools` (Option+E), `mesh.show_weights` (Option+W). |
| Dopesheet, Timeline, Graph and Curves | Open the selected tab on request. Dopesheet and Timeline share one tab. Graph and Curves share the other. | Same tabs, with working controls determined by clip and selection. | `animation.show_dopesheet` (Option+D), `animation.show_timeline` (Option+L), `animation.show_graph` (Option+G). |
| Animations, Playback Controls, Ghosting | Animate-only entries are hidden. | Animations toggles the Animation dock, Playback Controls focuses Play, and Ghosting toggles skeleton ghosting. | `view.animations`, `view.playback`, `animation.ghosting`. |
| Audio | Unavailable. | Unavailable. | No Audio view. |

Native macOS evidence covers view checkmarks, empty and populated documents, Slot Color availability, Graph shortcut dispatch, and floating or hidden dock restoration. The action column gives shortcuts only where the bundled profile assigns them. [Views verification](../development/PHASE_07_VERIFICATION.md#mode-aware-views)

## Work item 3

Setup shows Name and Kind. Animate adds Keys for the active clip. It reports channels keyed at the exact playhead and total channels with authored keys. Tooltips identify channels and key state. The active clip row is marked Active. During blending, Keys still describes the active clip. Compatible linked-character previews resolve channels using source object IDs.

Both modes reuse the same hierarchy and stable IDs. Native macOS tests cover primary and parent/child multi-selection, selected rows outside the filter, expansion, clip switching, key edits, history and incremental row changes. Headless coverage checks the key index against compiled clip data. Tree presentation does not enter the project journal or file. [Tree verification](../development/PHASE_07_VERIFICATION.md#mode-aware-tree)

## Work item 4

The same Inspector follows viewport and Tree selection. In Setup the current entity and authoring scope determine the available structural, transform and typed property controls. Animate exposes supported channels for the active clip and displays exact-time key feedback. Multiple selection exposes shared fields with mixed-value feedback. Playhead updates refresh values and key markers while retaining the property selector model.

Live numeric previews are temporary. Escape, focus loss and stale context cancel supported scrubs. Linked Setup fields show inheritance or sparse overrides when supported. Animate commits valid fields to the clip, including when entered from a linked-character context. See the keying actions under [Work item 9](#work-item-9) and the [native Inspector evidence](../development/PHASE_07_VERIFICATION.md#contextual-inspector).

## Work item 5

Direct vertices, edges, faces and warp lattice editing use the evaluated textured viewport. In Setup, edits to positions and topology belong to the authored rig. In Animate, mesh gestures edit existing FFD bindings and warp gestures edit existing lattice points through the animation panel, with Auto Key or explicit keying. A stroke on an embedded linked character writes sparse weight overrides for that character. Pinned external character weights use **Edit Character Weights**. That editor can select a source mesh and save overrides in the referencing document.

| Reference control | DynaMo behavior and selection prerequisites | Default input | Setup / Animate |
| --- | --- | --- | --- |
| Modify | Main Viewport Vertices, Edges and Faces require a selected mesh or visible mesh attachment. Warp requires a warp with a visible owning mesh. The geometry values dialog supports positions and UVs in Setup and bound FFD in Animate. | Menu, toolbar where present, or pointer drag. Alt+E opens Mesh Tools. | Rest positions and warp setup offsets / existing FFD bindings and authored warp points. |
| Create | Insert Vertex, Create Face, Split Edge and Flip Edge use the registered main viewport actions. Create Face needs three selected vertices and edge operations need one selected edge. Mesh Geometry Values also supports FFD binding. | Viewport menu, mesh Tree context menu and applicable toolbar actions. | Setup only. |
| Delete | Delete Selection removes selected vertices, a selected face, or incident faces of the selected edge after confirmation and validation. | Viewport menu or mesh Tree context menu. | Setup only. |
| New | Create Mesh from Region converts a local rig region attachment using its slot, bind bone and UV mapping. | Mesh menu. | Setup only. |
| Reset | Reset Selected FFD requires selected bound vertices. Auto Weights / Reset needs a bound mesh. Character weight reset removes selected or all sparse overrides. | Dialog buttons. | FFD reset works in both modes. Weight reset is Setup only. |
| Generate | Triangulate accepts an ordered boundary. Triangulate Mesh Outline rebuilds faces from existing mesh contours, preserving interior vertices and selected edges. Generate Image Hull builds a convex mesh from sampled alpha on a visible local region. | Viewport menu or mesh Tree context menu with ordered vertex input. | Setup only. |
| Trace | Trace Image Alpha samples the visible local region, previews the textured mesh and commits accepted coverage through the region conversion transaction. Pinned sources and character-local replacement artwork are excluded. | Viewport menu. | Setup only. |
| Triangles | Faces selects and displays the evaluated triangle geometry during viewport editing. The geometry dialog also shows topology. | Mesh or viewport menu and pointer. | Editable faces in Setup; Animate edits applicable bound vertices. No independent triangles toggle. |
| Dim | No dedicated mesh dim control. | Unassigned. | Unavailable. |
| Isolate | No dedicated mesh isolation toggle. | Unassigned. | Unavailable. |
| Deformed | The main viewport shows evaluated geometry during mesh and lattice edits including active skinning and deformation stacks. | Automatic on tool activation and during playback. | Evaluated preview in both modes. No separate deformed toggle. |

Viewport actions are `mesh.viewport_vertices`, `mesh.viewport_edges`, `mesh.viewport_faces` and `mesh.viewport_warp`. `mesh.edit` opens the vertex tool. `mesh.from_region` converts a region in Setup. `mesh.inspect_geometry` opens the numeric editor, and `mesh.edit_character_weights` opens the Setup character-weight workflow. The default viewport weight shortcut is G in a valid Setup mesh context. Alt+W opens Weights for a selected local mesh in Setup. The mesh topology buttons remain in the geometry dialog and use the same validated commands and history as the viewport. See [native mesh verification](../development/PHASE_07_VERIFICATION.md#mode-aware-mesh-editing).

## Work item 6

| Tool | Default input and entry points | Setup | Animate |
| --- | --- | --- | --- |
| Translate (`tool.translate`) | V, View menu, authoring toolbar | Eligible authored transforms or active pose context. World and primary-object local axes. | Eligible bones in the active clip. |
| Rotate (`tool.rotate`) | C, View menu, authoring toolbar | Shared pivot and rotation ring. | Eligible bones in the active clip. |
| Scale (`tool.scale`) | X, View menu, authoring toolbar | Axis and uniform handles around the shared pivot. | Eligible bones in the active clip. |
| Shear (`tool.shear`) | Z, View menu, authoring toolbar | Existing local or world shear around the shared pivot. | Eligible bones in the active clip. |
| Pose (`character.pose_mode`) | Rig menu, no default shortcut | Toggles Setup pose editing. Linked edits belong to the active character. Master pose commit is available in an unlinked Setup pose. | The Setup pose toggle, reset and commit are unavailable. Animate bone edits use the clip and existing key controls. |
| Weights (`tool.weights`) | G, View menu, applicable authoring toolbar | Requires an eligible bound mesh. | Unavailable. |
| Create (`tool.create`) | N, View menu, authoring toolbar | Requires a single eligible skeleton or bone and an invertible parent frame in the source authoring context. | Unavailable, including Last Tool and viewport gestures. |

Local and World Axes are the menu actions `editor.tools.local_axes` and `editor.tools.world_axes`, with no default keys. Tool selection remains independent of whether the current selection can be dragged. The viewport only starts a transaction for a valid editable target. Transform tool activation exits an active mesh tool and cancels its uncommitted gesture. Contextual transform fields and key indicators continue to use the existing Inspector rules. See [native evidence](../development/PHASE_07_VERIFICATION.md#mode-aware-transform-tools).

## Work item 7

The constraint Inspector edits applicable fields in place in collapsible groups. Multi-selection keeps the shared field intersection and mixed values. Issue #314 replaced the original groups and the configuration dialog with the sections below.

| Group | Source rig in Setup | Animate with an eligible clip |
| --- | --- | --- |
| Constraint | Enabled, affected bone, chain child, target, overall mix and evaluation order. Each reference change is a validated transaction. World-point X/Y apply to untargeted Aim and IK. | Read-only reference summary. Mix is keyable. World-point X/Y are keyable on untargeted Aim and IK. |
| Offset | Transform constraints expose translation X/Y and four affine basis components. | Setup-only offsets are hidden. |
| Influence | Translation, rotation, scale and shear influences and local coordinates for Transform. Numeric input, bounded sliders and live value-label scrubbing. | Influence channels support Auto Key, Key Edited and current-time key feedback. |
| IK | Bend direction, stretch, compress and softness for two-bone IK. | Bend is keyable. |
| Path | Position, spacing, rotation mix, percent modes, tangent following and the ordered path bones. | Position, spacing and rotation mix are keyable. |
| Physics | Inertia, damping, strength and force. | All are keyable. |

An embedded or pinned linked character in Setup Pose Mode exposes sparse mix and applicable bend replacements with Reset to Inherited. Constraint Properties (`rig.constraint_configure`) opens the sections and requires master Setup and local constraints. A linked preview outside Pose Mode shows constraint context without exposing master edits. Match, coupled influence sliders, additive mode and solver clamp controls have no corresponding authoring operation in the current model. Existing bounded domains and solver behavior still apply. See [native verification](../development/PHASE_07_VERIFICATION.md#mode-aware-constraint-inspector).

## Work item 8

Setup defaults to the Rigging workspace and Animate defaults to Animation. Both arrange the shared viewport and docks. Rigging shows Tree and Inspector. Animate's default workspace also shows the Animation dock. Workspace actions include `workspace.rigging`, `workspace.animation`, `workspace.save_as`, `workspace.open_custom` and `workspace.reset`. Each mode retains its own layout preferences, including dock visibility and floating state.

The editor opens in Setup after restart. The native two-process macOS test restores the saved Setup layout, then verifies the separate Animate layout after switching. Tree expansion and scroll are verified across repeated switches in the restarted session. That evidence does not establish persistence of arbitrary Tree expansion or scroll across application launches. [Cold-restart evidence](../development/PHASE_07_VERIFICATION.md#mode-aware-editor-and-workspace-checkpoint-2)

## Work item 9

### Shared actions, linked characters and persistence

| Behavior | Setup | Animate | Action and evidence |
| --- | --- | --- | --- |
| Explicit and automatic keying | Unavailable. | Auto Key commits eligible edits to the active clip. With Auto Key off, Key Edited commits pending supported values. | `animation.auto_key` (Command+Shift+A), `animation.key_edited` (K). [Native transform keying](../development/PHASE_07_VERIFICATION.md#mode-aware-transform-tools) |
| Linked characters | Master edits affect the shared rig. Linked pose editing writes supported sparse overrides to the active character. Pinned external sources stay immutable. | Preview can retain a linked context. Eligible edits author clip keys. | `character.preview`, `character.pose_mode`, `character.reset_transform`. [Linked-context evidence](../development/PHASE_07_VERIFICATION.md#mode-action-availability-and-linked-context) and [pinned constraint evidence](../development/PHASE_07_VERIFICATION.md#mode-aware-constraint-inspector) |
| Cancel and history | Successful persistent gestures use the existing journal. Escape cancels active supported gestures. | Pose and key edits use the same journal. Pending previews remain temporary. | `selection.clear` (Escape or Space), `history.undo` (Command+Z), `history.redo` (Command+Shift+Z or Command+Y). [Native transform evidence](../development/PHASE_07_VERIFICATION.md#mode-aware-transform-tools) |
| Save and reopen | Saves authored data, including supported overrides, in the existing project format. | Same document path, including committed animation keys. | `project.save` (Command+S), `project.save_as` (Command+Shift+S), `project.open` (Command+O). [Native persistence evidence](../development/PHASE_07_VERIFICATION.md#mode-aware-constraint-inspector) |

### Verification boundaries

[DynaMo Default](../../editor/input/dynamo-default.json) is the authoritative baseline. User profiles can change assignments. Legacy action IDs and external workflow names remain identifiers and reference material. The linked fixtures establish DynaMo behavior on macOS ARM64 with generated Qt events and Metal. Windows x64, Direct3D 12, physical input and physical display scanout remain unverified. Historical reference editor 4.3.00 parity requires direct version-specific evidence and remains unverified. Evidence from a different version applies to that version only. [Editor input architecture](../architecture/EDITOR_INPUT.md) · [DynaMo input coverage audit](INPUT_COMPATIBILITY.md)

## Work item 10

The native integration fixture uses the existing four-character deformation demo. In one editor process it creates and transforms a bone, configures a constraint, authors mesh topology and then keys FFD, a bone transform and constraint mix in Animate. It switches skins, characters, clips and playhead positions, checks the Tree, Inspector and Views, and saves the authored document. A second editor process opens that document, checks the persisted pose key and restores independent custom Setup and Animate layouts. The existing dedicated fixtures retain coverage of empty and stale contexts, input surfaces, grouped constraint kinds and the protected pinned-source workflow. [Package integration evidence](../development/PHASE_07_VERIFICATION.md#mode-aware-package-integration)
