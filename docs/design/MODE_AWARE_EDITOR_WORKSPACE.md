# Mode-Aware Editor & Workspace System

Phase 07 work package `DYN-P07-MODE-WORKSPACE`, High priority. Current native evidence covers workspace persistence, shared selection, Setup creation, Animate editing and linked-character overrides. Historical Spine Editor 4.3.00 equivalence remains unverified. No approved reference screenshots were available for this planning pass. Request the specific Setup and Animate captures if measuring reference parity, and keep them private unless cleared for publication. Preserve DynaMo's visual identity. [Editor architecture](../architecture/EDITOR_PRESENTATION.md) · [Phase 07 evidence](../development/PHASE_07_VERIFICATION.md)

## Implementation checkpoint

Issue [#222](https://github.com/aydinuzmez/DynaMo2D/issues/222) is **Testing / PARTIAL**. [#267](https://github.com/aydinuzmez/DynaMo2D/issues/267) is **Done / PASS** within the macOS ARM64 scope. [#274](https://github.com/aydinuzmez/DynaMo2D/issues/274) is **Done / PASS** in the macOS ARM64 scope. The native editor shares one mode policy, gates Setup authoring actions, cancels active gestures on a mode switch and restores separate Setup and Animate layouts. Other subtasks remain open.

| Action family | Setup behavior | Animate behavior |
| --- | --- | --- |
| Main Create and structural rig menu actions | Enabled by the shared mode and context policy. Viewport Create requires one eligible skeleton or bone. New Skeleton creates a root and needs no selection. | Unavailable in bound menus, toolbar, hierarchy context menu and shortcut dispatch. |
| Weight painting and character weight editing | Available through the existing tools. | Setup weight edits are unavailable. |
| Mesh creation and structural Mesh menu commands | Available in their existing selection contexts. | Unavailable. |
| Edit Mesh, warp, skin preview and slot attachment choice | Existing setup functionality. | Existing FFD, warp and preview functionality, with slot keying where supported. |
| Dopesheet, Graph and Timeline view entries | Available on request. | The default layout opens the Animation dock with Dopesheet and Graph tabs. |
| Mode layout | Restores the user's Setup workspace. | Restores the user's Animate workspace. |

Package-level integration remains open. See the [Phase 07 checkpoint](../development/PHASE_07_VERIFICATION.md#mode-action-availability-and-linked-context).

## Work item 1

Switch Setup and Animate behavior centrally while sharing one authoritative document. Persist each mode's layout and restore suitable selection, hierarchy context and prior dock state. Menu, toolbar, shortcut and context-menu availability share the same registered action rules. Preserve the existing mode-switch shortcut. Acceptance verifies repeated switches, save and reopen, cancellation and consistent action availability across entry points.

## Work item 2

Expose rigging and authoring views in Setup. Animate additionally offers supported Animations, Curves, Dopesheet, Graph, Ghosting, Playback and Timeline panels. The native Views menu exposes Tree, Inspector, Rig Controls, Metrics and Diagnostics, Mesh Tools, Weights, Skins, Slot Color, character preview and selection overlays. It reuses the Animation dock for Dopesheet, Timeline, and Graph and Curves. Animations, Playback Controls and Ghosting appear in Animate. Audio remains planned. See [native Views verification](../development/PHASE_07_VERIFICATION.md#mode-aware-views).

## Work item 3

Present the same hierarchy and stable IDs in both modes. Setup exposes asset-authoring categories where relevant. Animate adds a Keys column with the number of channels keyed at the playhead and the total authored channels for an object. Tooltips name the channels and identify the source rig. The selected clip has an Active marker. Setup retains the original Name and Kind columns. The same object rows, selection, expansion and scroll anchors serve both modes. [Native Tree verification](../development/PHASE_07_VERIFICATION.md#mode-aware-tree)

## Work item 4

Use contextual property layouts for skeletons, bones, slots, regions, meshes, skins, constraints, animation channels, rig controls and deformation objects. In Setup expose supported structural operations. Animate exposes supported keyable properties and consistently disables structural edits. The existing Inspector groups applicable transforms and typed properties under selection-specific labels. It preserves the shared selection and routes Setup overrides and Animate keys through their existing transaction paths. [Native contextual Inspector verification](../development/PHASE_07_VERIFICATION.md#contextual-inspector)

## Work item 5

Direct vertices, edges, faces and warp lattice editing use the evaluated textured viewport. In Setup, edits to positions and topology belong to the authored rig. In Animate, mesh gestures edit existing FFD bindings and warp gestures edit existing lattice points through the animation panel, with Auto Key or explicit keying. A stroke on an embedded linked character writes sparse weight overrides for that character. Pinned external character weights use **Edit Character Weights**. That editor can select a source mesh and save overrides in the referencing document.

| Reference control | DynaMo behavior and selection prerequisites | Default input | Setup / Animate |
| --- | --- | --- | --- |
| Modify | Main Viewport Vertices, Edges and Faces require a selected mesh or visible mesh attachment. Warp requires a warp with a visible owning mesh. The geometry values dialog supports positions and UVs in Setup and bound FFD in Animate. | Menu, toolbar where present, or pointer drag. Alt+E opens Mesh Tools. | Rest positions and warp setup offsets / existing FFD bindings and authored warp points. |
| Create | Add Vertex, Add Face, Split Edge and Bind Selected Vertex to FFD are in Mesh Geometry Values. Add Face needs three selected vertices. Edge operations need the endpoints; FFD binding needs one vertex. | Dialog buttons. | Setup only. |
| Delete | Delete Selection removes selected vertices, a selected face, or incident faces of the selected edge after confirmation and validation. | Dialog button. | Setup only. |
| New | Create Mesh from Region converts a local rig region attachment using its slot, bind bone and UV mapping. | Mesh menu. | Setup only. |
| Reset | Reset Selected FFD requires selected bound vertices. Auto Weights / Reset needs a bound mesh. Character weight reset removes selected or all sparse overrides. | Dialog buttons. | FFD reset works in both modes. Weight reset is Setup only. |
| Generate | Triangulate uses a user-supplied ordered boundary. There is no automatic geometry generator. | Dialog button and boundary row input. | Setup only. |
| Trace | No alpha tracing control. | Unassigned. | Unavailable. |
| Triangles | Faces selects and displays the evaluated triangle geometry during viewport editing. The geometry dialog also shows topology. | Mesh or viewport menu and pointer. | Editable faces in Setup; Animate edits applicable bound vertices. No independent triangles toggle. |
| Dim | No dedicated mesh dim control. | Unassigned. | Unavailable. |
| Isolate | No dedicated mesh isolation toggle. | Unassigned. | Unavailable. |
| Deformed | The main viewport shows evaluated geometry during mesh and lattice edits including active skinning and deformation stacks. | Automatic on tool activation and during playback. | Evaluated preview in both modes. No separate deformed toggle. |

The default viewport weight shortcut is G in a valid Setup mesh context. Alt+W opens Weights for a selected local mesh in Setup. The mesh topology buttons remain in the geometry dialog and use the same validated commands and history as the viewport. See [native mesh verification](../development/PHASE_07_VERIFICATION.md#mode-aware-mesh-editing).

## Work item 6

| Tool | Default input and entry points | Setup | Animate |
| --- | --- | --- | --- |
| Translate | V, View menu, authoring toolbar | Eligible authored transforms or active pose context. World and primary-object local axes. | Eligible bones in the active clip. |
| Rotate | C, View menu, authoring toolbar | Shared pivot and rotation ring. | Eligible bones in the active clip. |
| Scale | X, View menu, authoring toolbar | Axis and uniform handles around the shared pivot. | Eligible bones in the active clip. |
| Shear | Z, View menu, authoring toolbar | Existing local or world shear around the shared pivot. | Eligible bones in the active clip. |
| Pose | Rig menu, no default shortcut | Toggles Setup pose editing. Linked edits belong to the active character. Master pose commit is available in an unlinked Setup pose. | The Setup pose toggle, reset and commit are unavailable. Animate bone edits use the clip and existing key controls. |
| Weights | G, View menu, applicable authoring toolbar | Requires an eligible bound mesh. | Unavailable. |
| Create | N, View menu, authoring toolbar | Requires a single eligible skeleton or bone and an invertible parent frame in the source authoring context. | Unavailable, including Last Tool and viewport gestures. |

Tool selection remains independent of whether the current selection can be dragged. The viewport only starts a transaction for a valid editable target. Transform tool activation exits an active mesh tool and cancels its uncommitted gesture. Contextual transform fields and key indicators continue to use the existing Inspector rules. See [native evidence](../development/PHASE_07_VERIFICATION.md#mode-aware-transform-tools).

## Work item 7

The single-constraint Inspector lists applicable fields in collapsible groups. Choosing a field opens the shared typed editor below the groups. Multi-selection keeps the shared field intersection and mixed values.

| Group | Source rig in Setup | Animate with an eligible clip |
| --- | --- | --- |
| Source and Target | Affected bone or chain, target and evaluation order. Configure Constraint assigns references in a validated transaction. World-point X/Y apply to untargeted Aim and IK. | Read-only reference summary. World-point X/Y are keyable on untargeted Aim and IK. |
| Offset | Transform constraints expose translation X/Y and four affine basis components. | Setup-only offsets are hidden. |
| Mix | Overall mix for all kinds. Transform constraints also expose translation, rotation, scale and shear influences. Numeric input, bounded sliders and live value-label scrubbing. | Applicable mix and influence channels support Auto Key, Key Edited and current-time key feedback. |
| Properties | Enabled and evaluation order. Local coordinates for Transform. Bend direction for two-bone IK. | Bend is keyable for two-bone IK. Setup enablement, ordering and coordinate mode are hidden. |

An embedded or pinned linked character in Setup Pose Mode exposes sparse mix and applicable bend replacements with Reset to Inherited. Structural commands require master Setup. A linked preview outside Pose Mode shows constraint context without exposing master edits. Match, coupled influence sliders, additive mode and solver clamp controls have no corresponding authoring operation in the current model. Existing bounded domains and solver behavior still apply. See [native verification](../development/PHASE_07_VERIFICATION.md#mode-aware-constraint-inspector).

## Work item 8

Setup defaults to a large viewport, right-side Tree and contextual properties, optional rigging and weight panels, and an optional animation timeline. Animate defaults to the viewport, Tree and contextual properties, animation panels, bottom Dopesheet and Graph, playback and keying controls. Restore customized docking and user-defined workspaces independently. The native restart test uses two desktop processes and an isolated settings file. Setup restores its custom layout at launch. Switching to Animate restores its separate custom layout and floating panel. Tree expansion and the scroll anchor survive repeated mode transitions in the reopened document. The existing workspace regression verifies layout reset.

## Work item 9

Maintain the availability matrix as workflows are verified. Document observed behavior with version, platform and evidence. Use owner-supplied screenshots as private behavioral references unless redistribution is explicitly cleared.

| Action family | Setup target | Animate target |
| --- | --- | --- |
| Main Create and structural Inspector edits | Available in valid authoring contexts | Disabled |
| Rotate, Translate, Scale, Shear, Pose, Weights | Existing tools and context rules | Supported pose, deformation and keying contexts |
| Mesh topology | Supported structural edits | Disabled |
| Mesh deformation | Supported setup editing | Supported animation deformation and keying |
| Constraint editing | Supported structural and property fields | Supported animated channels |
| Workspace layout | Restore Setup preference | Restore Animate preference |

## Work item 10

Exercise ShortcutManager, ActionRegistry, InputRouter, the authoritative Command API, unified selection, undo/redo, Auto Key, linked rigs and deformations through native macOS workflows. Retain future Python and MCP access through the existing architecture. Record actual Windows and physical-input coverage independently. Cross-reference Phase 07 criteria 1, 2, 4–6, 8–11, 15, 17, 22–27, 34, 38 and 40. Preserve all baseline results until independently verified evidence supports a change.
