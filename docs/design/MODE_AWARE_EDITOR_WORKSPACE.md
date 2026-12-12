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

Remaining work includes dedicated constraint authoring groups and the requested mesh-control inventory. See the [Phase 07 checkpoint](../development/PHASE_07_VERIFICATION.md#mode-action-availability-and-linked-context).

## Work item 1

Switch Setup and Animate behavior centrally while sharing one authoritative document. Persist each mode's layout and restore suitable selection, hierarchy context and prior dock state. Menu, toolbar, shortcut and context-menu availability share the same registered action rules. Preserve the existing mode-switch shortcut. Acceptance verifies repeated switches, save and reopen, cancellation and consistent action availability across entry points.

## Work item 2

Expose rigging and authoring views in Setup. Animate additionally offers supported Animations, Curves, Dopesheet, Graph, Ghosting, Playback and Timeline panels. The native Views menu exposes Tree, Inspector, Rig Controls, Metrics and Diagnostics, Mesh Tools, Weights, Skins, Slot Color, character preview and selection overlays. It reuses the Animation dock for Dopesheet, Timeline, and Graph and Curves. Animations, Playback Controls and Ghosting appear in Animate. Audio remains planned. See [native Views verification](../development/PHASE_07_VERIFICATION.md#mode-aware-views).

## Work item 3

Present the same hierarchy and stable IDs in both modes. Setup exposes asset-authoring categories where relevant. Animate adds a Keys column with the number of channels keyed at the playhead and the total authored channels for an object. Tooltips name the channels and identify the source rig. The selected clip has an Active marker. Setup retains the original Name and Kind columns. The same object rows, selection, expansion and scroll anchors serve both modes. [Native Tree verification](../development/PHASE_07_VERIFICATION.md#mode-aware-tree)

## Work item 4

Use contextual property layouts for skeletons, bones, slots, regions, meshes, skins, constraints, animation channels, rig controls and deformation objects. In Setup expose supported structural operations. Animate exposes supported keyable properties and consistently disables structural edits. The existing Inspector groups applicable transforms and typed properties under selection-specific labels. It preserves the shared selection and routes Setup overrides and Animate keys through their existing transaction paths. [Native contextual Inspector verification](../development/PHASE_07_VERIFICATION.md#contextual-inspector)

## Work item 5

Keep the compact contextual controls and direct textured viewport workflow in both modes. Setup edits structure. Animate edits supported deformation without changing topology. Audit Modify, Create, Delete, Reset, Generate, Trace, Triangles, Dim, Isolate and Deformed for actual availability. Verify the distinction between setup geometry and animated deformation, including Auto Key and explicit keying.

## Work item 6

Keep Rotate, Translate, Scale, Shear, Pose and Weights behavior and coordinate-space controls. Enable the main Create tool in valid Setup contexts and disable it in Animate. Show keying indicators where applicable. Verify equivalent action gating across input surfaces, Escape and grouped undo/redo.

## Work item 7

Audit the existing constraint model first. Expose appropriate source and target, offset, mix and property groups with collapsible sections, numeric controls and sliders. Provide linked sliders, Match, local, additive and clamp options where supported. Setup owns structural editing. Animate exposes supported keyable fields. Verify existing evaluator behavior and capture gaps before proposing new semantics.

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
