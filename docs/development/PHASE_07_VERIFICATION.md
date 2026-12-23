# Phase 07 verification

Criterion 12 is **PASS** in the verified macOS scope of the [Phase 07 master specification](../phases/PHASE_07.md). The current tally in the [acceptance matrix](#acceptance-matrix) is **19 PASS, 19 PARTIAL, 2 NOT VERIFIED**. Phase 07 remains open. Sections below the matrix are dated records, so earlier counts and removed panels in them describe their own checkpoint.

## Criterion 8 — Professional Transform Tools

This round is scoped to the canonical specification §12. Criteria 9 and 10 retain their prior acceptance status. DynaMo tests deliver Qt events to the native editor and render through Metal. Historical reference editor 4.3.00 equivalence and physical input remain separate verification tracks.

| Requirement | Starting classification | Evidence in this round |
|---|---|---|
| Translate | Implemented and verified | Input smoke checks projected world X and reflected, sheared local X. The edited matrix and selected descendant local transform remain intact. |
| Rotate | Implemented and verified | The input smoke drags the rotation ring in both coordinate modes. Rig smoke rotates a transform-constraint driver and checks the evaluated follower and history. |
| Scale | Implemented and verified | Input smoke tests axis-constrained scale in both modes and compares the uniform handle's result to a scalar change of basis. |
| Shear | Implemented and verified | Input smoke drags the shear handle in local and world frames and verifies grouped history. |
| Pose manipulation | Partially implemented | Animate and linked-pose smoke deliver mouse and Escape events to the numeric control. Animate covers Auto Key enabled and disabled. Linked poses exercise sparse per-instance history and Setup isolation. |
| Bone creation | Partially implemented | Workspace smoke exercises the existing New Bone dialog and the new viewport Create Tool through `N`, click, drag, Shift, Escape and undo/redo. |
| Axis-specific handles | Implemented and verified | Input smoke drives axes on translate, scale and shear and checks resulting authored transforms. |
| Uniform scale handle | Implemented and verified | The corner handle changes both basis lengths by the same ratio and undoes in one step. |
| Local and world axes | Partially implemented | Explicit menu actions use the supplied, unassigned reference actions. Local/world handle tests drive the same viewport action path. |
| Numeric property editing | Partially implemented | Setup, Animate and linked pose support continuous local-field preview. The editor snapshots the evaluated input before starting the drag. |
| Multi-selection transforms | Implemented and verified | Setup, Animate and linked-pose fixtures use groups. Parent-plus-descendant selection changes inherited descendants only once. |
| Contextual transform options | Implemented and verified | Existing tool switching remains. Create is available for a valid Setup parent and is gated in Animate and instance pose editing. |
| Visual pivot indicators | Implemented and verified | The gizmo shows the same mean pivot before and throughout manipulation. Selected descendants do not contribute a duplicate pivot. |
| Bone name overlays | Not implemented | Native Metal framebuffer capture shows Unicode-capable Qt-rasterized labels on the linked Surveyor character. |
| Configurable overlay visibility | Implemented and verified | Native shortcuts independently toggle bones and names. The global overlay switch remains available. |
| Negative scale | Implemented and verified | A reflected child retains its authored transform during grouped parent motion. |
| Reflections | Implemented and verified | Axis projection is checked with a negative determinant on the edited object. |
| Sheared input | Implemented and verified | Local translation preserves the original, sheared linear map. |
| Parent-child transforms | Implemented and verified | The descendant local value and expected world movement are checked in the native group transform. |
| Transform inheritance | Implemented and verified | The viewport uses the existing inherited frame calculation. `Rig.AffineInheritanceAndSeparatePoses` covers the inheritance variants. Native input checks parent and descendant behavior. |
| Constraints | Partially implemented | The native rig fixture checks IK and aim target pointing and transform-constraint driver rotation. It checks transient evaluated output, cancellation and command history. |
| Character-specific setup overrides | Implemented and verified | Shared-rig pose smoke checks independent overrides, unchanged master and sibling instances, reset, undo and redo. |
| Atomic commit | Implemented and verified | Native manipulation assertions check one document revision per persistent gesture and one-step undo/redo. Auto Key off leaves transient edits until Key Edited. |
| Escape restores prior state | Implemented and verified | The viewport group, Create Tool and Setup, Animate and linked-pose numeric tests check that Escape leaves the command revision untouched and restores the original pose. |

Evidence files: [Metal bone name capture](../../build/phase07/criterion8/bone-names-final.png), [targeted native tests](../../build/phase07/criterion8/final-targeted.log) and [linked pose smoke](../../build/phase07/criterion8/bone-names-final.log).

Reproduce with the existing macOS regression commands below. For the targeted transform tests, use `ctest --preset mac-arm64-editor-debug -R 'editor.workspaces|editor.gpu-(input|rig|animation|shared-rig)-smoke' --output-on-failure`. For the capture, run the debug editor with `DYNAMO_BONE_NAMES_CAPTURE` set to the destination PNG and arguments `--project PROJECT --character Surveyor --gpu-character-pose-smoke` on a fixture generated by `scripts/create_shared_rig_demo.py`.

The viewport Create Tool supports Setup click and drag with a selected bone or skeleton parent and Shift to keep the parent selected. Recreating and attachment compensation workflows from the historical reference remain separate from this transform acceptance. Bone name layout uses a bounded on-screen atlas and can overlap when there is no free nearby placement. Exact reference editor comparison includes those differences and remains unverified.

## Criterion 9 — Functional Hierarchy Authoring

This checklist follows canonical §14. Existing acceptance for Transform Tools and the eight earlier passing criteria is maintained independently.

| Requirement | Starting classification | Current implementation and evidence |
|---|---|---|
| Project and rig categories | Implemented and verified | The hierarchy shows stable records for master rigs, linked characters, bones, slots, attachments, skins, constraints, meshes, deformers, rig controls and animations. The project is the active document context. |
| Expand and collapse | Implemented and verified | Qt tree controls and registered context actions retain existing behavior. Filtering restores the prior expansion set. |
| Search and filtering | Partially implemented | A type filter combines with text search, preserving matching ancestors. Search navigation uses the profile's F3, Shift+F3 and Command+Enter actions. |
| Single and multi-selection | Implemented and verified | Native modifier selection and shared viewport selection retain stable IDs. |
| Rename | Implemented and verified | F2 edits the selected name. F4 previews batch name replacements in the selection or active project. Submission is one guarded command batch. |
| Duplicate | Partially implemented | A single named or multi-root copy uses `DuplicateHierarchy`. The workspace fixture sends the reference Command+D chord. |
| Delete | Implemented and verified | Existing selection-root deletion uses atomic validation and history. Model rows are removed incrementally and can be restored by Undo. |
| Visibility | Implemented and verified | The existing batch visibility action uses the reference H chord in the workspace fixture. |
| Context menus | Implemented and verified | Native context menus reuse the registered rename, duplicate, visibility and delete actions for selected rows. |
| Sibling drag order | Implemented and verified | The existing Qt drop path uses deterministic `OrderObjects` ranks. Presentation ranks remain independent of native slot draw order. |
| Reparenting | Implemented and verified | The existing drop validates parents and preserves world transforms. The fixture checks rejected drops and history. |
| Visual draw order | Implemented and verified | The semantic slot-order dialog retains its prior Quartz drag and authoritative `UpdateRig` evidence. |
| Selection synchronization | Implemented and verified | Hierarchy filters and committed changes preserve stable object selection through the existing viewport selection path. |
| Keyboard navigation | Partially implemented | The editor verifies Parent, Child, sibling navigation, search and its text-field isolation. The synthetic fixture checks Qt focus ownership before dispatch. |
| Scalable model/view updates | Partially implemented | Creation, deletion, reparent, rename and order changes update existing Qt model rows. The 2,048-sibling fixture checks an unaffected persistent index and records timings. |
| Data integrity and serialization | Implemented and verified | New group-copy coverage verifies internal ID remapping, retained external references, rejection of overlapping roots and dangling references, undo/redo and deterministic v6 round trips. Existing backwards-compatibility tests remain in the regression matrix. |

A selected rig and its selected linked character or clip share a newly remapped rig in the copy. A linked character copied on its own continues to reference the original rig and preserves its own overrides. Registered assets are shared. Single-instance FFD, warp-point and stack-strength records must be copied through their owning mesh or warp. Copied stand-alone fallback skins become regular skins, and copied stand-alone constraints start disabled. These rules preserve the original rig's semantic state.

Native Quartz evidence covers [same-parent reorder](../../build/phase07/criterion9/quartz-above.log), [cross-parent insertion](../../build/phase07/criterion9/quartz-cross.log), [invalid drop rejection](../../build/phase07/criterion9/quartz-invalid.log) and [semantic slot order](../../build/phase07/criterion9/quartz-slot.log). The workspace tests use Qt-delivered key and widget events for search, rename, duplicate and visibility. Physical devices were not used.

Reproduce the scale fixture with `DYNAMO_LARGE_HIERARCHY=1 ctest --preset mac-arm64-editor-release -R '^editor.workspaces$' -V`. It checks creation, removal, protected indexes, nested expansion, filtering and save/reopen. The new `SharedRig.HierarchyCopiesRemapSelectedRigLinksAndRetainExternalReferences` test covers a copied skeleton, character and clip. The [headless copy check](../../build/phase07/criterion9/cli-copy.log) also executes `duplicate_hierarchy`, undo and redo before reopening.

## Criterion 10 — Context-Sensitive Inspector

This round covers the canonical §15 checklist. Native evidence uses Qt events in the macOS editor and the actual textured Metal viewport.

| Requirement | Status | Evidence |
|---|---|---|
| Reusable metadata and selection context | Implemented and verified | Stable field IDs, editor types, units, range, defaults and animation channel metadata. The property list intersects compatible fields across the selection. Animate offers channels validated against the current clip and target. |
| Numeric, Boolean, enum, color and asset controls | Implemented and verified | Workspace tests exercise typed edits, alpha color, a registered project image, and invalid range feedback. The selected image persists under its relative path. |
| Transform, bone and skeleton | Implemented and verified | Existing transform entry, numeric scrub, mixed transforms and Setup/Animate tests are retained. Bone length, visibility and inheritance use typed fields. |
| Slot, attachment and skin properties | Implemented and verified | Slot tint, visibility, blend, draw order and attachment key, attachment tint, image and region geometry, and skin fallback. Texture reassignment and animated slot keys have native evidence. Skin mapping authoring remains in the separate rigging workflow. |
| Constraint properties | Implemented and verified | Constraint mix, enabled state, coordinate mode, IK bend, applicable free targets and per-component transform influences. Native Setup scrub and Animate Auto Key verify the authoritative path. |
| Mesh, Warp, FFD and Stack | Implemented and verified | Mesh topology counts provide context. FFD and Warp numeric fields use existing channels. Stack strength resolves a binding or selected stage to the owning mesh operation. The viewport fixture checks evaluated geometry, Escape and exact undo/redo. |
| Animation, Rig Control and Driven Response | Implemented and verified | Clip frame rate, control value and metadata, and drive interpolation and response scale/offset use typed fields. The fixture edits response offsets through the existing dependency evaluator and verifies one atomic commit for two different starting values. |
| Multi-selection and mixed values | Implemented and verified | Native transform and mixed Drive Offset tests exercise compatible intersections and grouped history. Incompatible target fields are filtered out. |
| Default and inherited reset | Implemented and verified | Typed defaults use definition values. Native linked length reset preserves an unrelated sparse transform override. The pinned source test compares the original file bytes after override and history. |
| Key indicators and creation | Implemented and verified for the exercised native paths | Bone channels retain existing handling. The shared property path covers the existing slot, constraint, FFD, Warp, Stack and Rig Control channels. Native evidence includes Auto Key for constraint mix, one Key Edited transaction spanning stack, tint, attachment, draw order, control value, FFD, Warp strength and Warp point, and playhead and history refresh. |
| Continuous evaluation, Escape and atomic commit | Implemented and verified for the exercised native paths | Preview values feed the existing evaluator. Native assertions check unchanged revision during preview, restoration on Escape, evaluated geometry and one-step undo/redo. Discrete enums and metadata use ordinary field edits. |
| Validation, persistence and future discoverability | Implemented and verified | Authoritative batch validation rejects a control range edit without changing the revision. A native save, fresh project and reopen compares stable records, image reference, animation tracks, and evaluated mesh. The format remains v6. Metadata is editor-facing and designed for later Python/MCP discovery. |

Stack strength belongs to the owning mesh operation. Any animation track uses the existing binding ID. Setup previews for a stage without a binding use its mesh and operation IDs. Driven Response previews retain the compiled graph, invalidate the affected cached response and use the normal combination order. They clear on cancellation or commit.

The channel audit covers all 28 existing channels. The dedicated transform controls handle translation X/Y, rotation, scale X/Y and shear X/Y. The property table handles slot tint RGBA, attachment and draw order, constraint mix, IK bend, free target X/Y and transform influence for translation, rotation, scale and shear, FFD X/Y, Warp strength and point X/Y, control value, and stack strength. Current-time indicators distinguish all versus some selected targets. Key Edited and Auto Key share the animation transaction path. Existing animation channels and format semantics are unchanged.

## Criterion 11 — Bone and Constraint Authoring

The checklist covers the bone and constraint responsibilities in §16 of the [master specification](../phases/PHASE_07.md). Slot, attachment, skin and draw order authoring belong to Criterion 12. A textured region serves only as the native constraint test fixture.

| Requirement | Starting classification | Evidence |
|---|---|---|
| Root and child bone creation | Implemented and verified | The existing workspace smoke drives the native New Bone dialog and the Setup Create Tool through click, drag, Shift and Escape. Child placement and undo/redo are asserted. |
| Bone selection, naming, visibility and overlays | Implemented and verified | Existing native workspace, hierarchy and shared-rig tests cover selection, rename, visibility, bone overlays and names. |
| Length, orientation and Setup transforms | Implemented and verified | Existing Inspector and viewport tests check numeric length, rotation, axis modes, reflected and sheared transforms, grouped operations and cancellation. |
| Transform inheritance | Implemented but not verified as part of constraint authoring | The native test changes inheritance in the Inspector and checks evaluated output. It also changes the IK child to an unsupported inheritance mode, checks the resulting visual-diagnostic data and undoes the edit. All five modes retain core coverage under affine parents. |
| Parent assignment and multi-bone operations | Implemented and verified | Prior native hierarchy tests retain Quartz drop verification, world preservation, grouped reparent and duplicate, delete and history. |
| Constraint creation and naming | Partially implemented | Registered New IK and New Transform actions open the same Setup authoring dialog. Native tests create named one-bone IK/aim, two-bone IK and transform constraints and rename a constraint without replacing its ID. |
| Affected bone, chain and target assignment | Partially implemented | The dialog lists bones from the owning rig and lists only direct children for the chain. IK and aim accept a point or bone target. Transform requires a bone. Native retargeting changes the evaluated forearm tip and preserves it across history. |
| Parameters, mix and enablement | Partially implemented | Existing typed Inspector fields still expose animation parameters. The Setup dialog exposes enabled state, elbow side, local/world transforms, per-component influence and affine offset. The native test verifies a numeric offset against the existing solver and constraint mix against the actual result. |
| Ordering, validation and diagnostics | Not implemented as a cohesive editor workflow | Evaluation order is editable and distinct from tree position. Native authoring rejects an invalid upstream dependency atomically, then accepts valid order and confirms the downstream follower. The Inspector and hierarchy identify the references. Viewport markers highlight the selected chain and expose runtime failures. Core tests cover cycle rejection, invalid references and affine cases. |
| Constraint duplication and deletion | Implemented but not verified in the editor | The native test uses the shared Duplicate and Delete actions and checks undo/redo with exact record identity. A standalone duplicate starts disabled per the existing hierarchy command policy. |
| Setup/Animate isolation and key editing | Partially implemented | The native test verifies disabled structural editing in Animate, transient evaluated mix, Escape, Key Edited, Auto Key, the current-time indicator and atomic history. |
| Master rig and linked poses | Implemented and verified for existing core workflows | Two linked characters follow the edited master target. One retains an independent sparse mix override. Shared-rig, external source-byte and incompatible edit regressions stay in the matrix. |
| Native save and reopen | Not implemented for the combined authoring workflow | The native test uses the regular editor save, new project and open paths. It compares all three stable constraint records, the clip and evaluated output after reopening. |
| Professional input | Partially implemented | Both reference constraint creation actions remain unassigned. The native test dispatches the registered actions. Historical reference editor 4.3.00 interaction equivalence remains NOT VERIFIED. |

The targeted test is `ctest --preset mac-arm64-editor-debug -R '^editor.constraint-authoring$' -V`. It sends Qt events in the macOS editor and checks prepared viewport results against known IK endpoints and transform offsets. The [native log](../../build/phase07/criterion11/authoring-final.log) records the fixture. The established regressions separately cover affine inheritance, reflected-parent IK, incrementally ordered solves, incompatible structural edits, Metal lifecycle and external rig persistence. Physical input and historical reference editor behavior remain outside the verified results.

## Criterion 12 — Slots, Attachments, Skins and Draw Order

This checklist covers the slot, attachment, skin and semantic draw-order responsibilities of [§16](../phases/PHASE_07.md).

| Requirement | Starting classification | Current evidence |
|---|---|---|
| Slot creation, naming, bone assignment and selection | Partially implemented | Native New Slot creates stable objects in one step, named after the bone. The Inspector renames a slot and its Slot section moves it to another bone in the same rig, each as one undo step. Existing hierarchy and viewport selection remain shared. |
| Slot tint, opacity, blend and visibility | Partially implemented | The Inspector Slot section edits color, opacity, visibility and all four supported blend modes in place. The native fixture checks normal and additive pixels on overlapping art. The CPU reference tests cover all four blend equations. |
| Attachment creation, replacement and registered assets | Partially implemented | Native dialogs create region and mesh attachments, reassign a registered image while retaining the attachment ID, and expose the authored affine offset. The pixel regression checks a texture replacement and its undo. |
| Geometry, tint, visibility and lifecycle | Partially implemented | Mesh attachment creation and duplication retain the source geometry ID. Existing Inspector handles region dimensions, pivot, tint and attachment visibility. Removing an attachment removes affected skin mappings atomically and undo restores the original IDs and output. Slot duplication and group deletion use the accepted hierarchy actions. |
| Active attachment assignment and missing mappings | Partially implemented | Setup chooses a logical key from the owning rig or hides the slot. Animate stages the same logical key in the clip. Native output verifies fallback, an absent mapping and recovery by undo. Required asset and reference validation remains authoritative. |
| Skin creation, naming, duplicate/delete and replacement | Partially implemented | Native New Skin and Configure Skin maintain named slot/key mappings. The fixture switches a mapping between a mesh and a region, checks evaluated results, and duplicates and deletes a skin without duplicating the referenced attachment. Assigning a new fallback updates the previous fallback in the same transaction. |
| Skin selection and context | Partially implemented | Native actions switch the active skin per rig in Setup and Animate. The live viewport renders the alternate artwork. Structural edits are Setup-only. The linked character's authored skin is independent of other instances and can return to inherited fallback. |
| Visual, multi-slot and semantic draw order | Partially implemented | Native visual order moves a selected group as one edit. The viewport test captures the front attachment changing when the semantic order reverses. Tree sibling order and constraint ordering are separate. The macOS Quartz row-drag fixture also passed against the updated dialog. |
| Animated attachment, color, opacity and draw order | Partially implemented | The native fixture stages an attachment key, color and draw order, uses an opacity scrub and Escape, captures the transient painter order, then verifies Key Edited, Auto Key, current-frame keys and atomic history. |
| Master and character appearance | Partially implemented | Embedded characters render different artwork while the master and peer records remain equal to their original values. The pinned external case captures edited and inherited frames, checks undo/redo and compares the source file byte for byte. |
| Save, reopen and deterministic v6 persistence | Implemented but not verified | Native save/reopen compares stable slot, attachment, skin, clip, character and mesh records and re-evaluates painter order. Repeated save produces byte-identical v6 output. Core legacy and deformation regressions stay in the matrix. |
| Reference workflow compatibility | Partially implemented | The supplied unassigned New Slot and New Skin bindings remain unassigned. Next/Previous Skin use the supplied Period/Comma bindings and the existing central action dispatch. Native outputs confirm the DynaMo behavior. Historical reference editor 4.3.00 equivalence remains NOT VERIFIED. |

Run `ctest --preset mac-arm64-editor-debug -R '^editor.attachment-authoring$' -V`. Set `DYNAMO_ATTACHMENT_EVIDENCE` to a directory to retain the Metal framebuffer PNGs. The fixture checks pixel colors and prepared painter order separately. [Native fixture log](../../build/phase07/criterion12/authoring-final.log) · [Frame captures](../../build/phase07/criterion12/frames/) · [Quartz row drag](../../build/phase07/criterion12/quartz-slot.log)

## Milestones

- **A, editor foundation.** The shell uses named hierarchy, inspector, animation and diagnostics docks, six persistent workspace presets, custom layouts, viewport focus, a shared dark palette and a contextual authoring toolbar. Viewport, hierarchy and Inspector now share persistent-object multi-selection. Viewport mesh selection follows its attachment or mesh scope. The Dopesheet and Graph share one clip-scoped key selection. Tracks use clip, target and channel identity. Rig Controls and Deformer Stack selections are connected to the Inspector and authoring hierarchy. Authored warp selections use persistent point IDs.
- **B, rigging and project authoring.** Hierarchy name/type search and in-place updates for nonstructural transactions are implemented. The Inspector supports typed Setup properties and atomic numeric edits across selected objects, including slot draw order. Hierarchy drag-and-drop supports position-aware group insertion above, below or onto a target in one command. The hierarchy also supports batch visibility, subtree deletion and keyboard navigation. Crash recovery is available through the File menu. Deeper property editing and asset workflows remain open.
- **C, deformation authoring.** The existing verified Phase 06 viewport editing paths are retained and reachable through workspace tools. Professional authoring panels and remaining in-viewport topology and weighting workflows are open.
- **D, animation authoring.** The existing animation dock, Auto Key and playback paths are integrated into the workspace shell. Deeper Dopesheet, Graph and playback refinement remains open.
- **E, compatibility and polish.** The shortcut dialog supports named profiles, contextual conflict explanations, import, export and default restoration. Initial diagnostics are available. The supplied 394 action identities cross-check against the compatibility table. Full historical behavior comparison, professional preference coverage and performance evidence remain open.

## Acceptance matrix

| # | Criterion | Status | Evidence and remaining work |
|---:|---|---|---|
| 1 | Integrated main window | PARTIAL | The workspace smoke launches the native shell, switches layouts and exercises Inspector and Settings. Additional authoring options, hierarchy and dedicated tool panels remain open. |
| 2 | Presentation architecture | PARTIAL | Workspace and shortcut preferences have editor-owned modules. The hierarchy remains item-based and presentation state still spans several local selection models. |
| 3 | Visual design system | PARTIAL | A shared native palette, focus and toolbar rules exist. Icon, custom canvas and component style consolidation remains open. |
| 4 | Dockable and floating panels | PASS | The native workspace smoke floats Animation, switches away and back, restores it and resets the layout to a docked state. |
| 5 | Persistent configurable workspaces | PASS | The native smoke switches all six presets, saves and renames a custom layout, tests viewport focus, reopens settings and restores the saved layout. |
| 6 | Unified selection | PASS | Viewport, hierarchy, Inspector and Rig Controls share persistent object selection. Mesh vertex, edge and face selection is attachment- and topology-scoped. Authored warp points synchronize by persistent ID and empty lattice cells retain a local cell identity. The stack dialog retains a mesh-scoped stage ID, and both animation canvases share clip-scoped track and key selection with filtering and independent cancellation. The workspace, mesh and animation tests exercise those surfaces. |
| 7 | Viewport navigation | PARTIAL | [PRO-008](#pro-008-viewport-navigation-and-display-options-acceptance) verifies framing, horizontal view flip, overlays and Retina picking. Filtering, context-sensitive commands and full hardware workflow verification remain open. |
| 8 | Transform tools | PASS | Native macOS Setup and Animate tests cover local and world transform handles, shared pivots, grouped and constrained edits, Setup bone creation, name overlays, and continuous numeric manipulation of Animate and linked poses. Tested commits are atomic and Escape restores the prior state. See the requirement checklist above. |
| 9 | Hierarchy authoring | PASS | Native workflow tests cover single and grouped selection, duplication, rename, filtering, visibility, navigation and deletion. Quartz tests cover sibling ordering, world-preserving cross-parent insertion, invalid drops and slot draw order. The scale fixture verifies incremental insert/remove, nested expansion, persistent indexes and save/reopen. See the checklist above. |
| 10 | Context-sensitive Inspector | PASS | Native macOS Setup, Animate and linked Inspector workflows cover typed properties, evaluated Stack and Driven Response previews, cancellation, atomic history, field-level resets and v6 save/reopen. See the Criterion 10 checklist. |
| 11 | Bone and constraint authoring | PASS | Native macOS Setup creates, retargets, configures, orders, duplicates and deletes supported constraints. Tests verify IK, aim and transform outputs, diagnostics, existing bone workflows, Animate and linked poses, history and reopened v6 output. See the Criterion 11 checklist. |
| 12 | Slot, attachment, skin and draw order | PASS | Native macOS authoring verifies same-rig slot reparenting, region and mesh attachments, active/fallback skins, grouped and Quartz-dragged draw order, animation and linked artwork. Metal framebuffer checks and byte-identical v6 resave verify the integrated output. See the Criterion 12 checklist. |
| 13 | Shared rig and linked characters | PASS | Native macOS Qt and Metal fixtures verify the four-character shared rig, Duplicate Rig and Make Unique, external link creation and compatible refresh, incompatible-source rejection, override isolation, atomic history, portable reopen and cold launch. |
| 14 | External rigs and overrides | PASS | Native macOS Qt and Metal verify pinned source ownership, character-local override and inheritance edits, read-only independent clip preview, compatible refresh, stale-session and topology-conflict rejection, source immutability, and deterministic portable reopen. |
| 15 | Main viewport mesh editing | PARTIAL | Native macOS Qt and Metal exercise Setup topology actions, alpha-generated contour rebuilds, attachment-local UVs and artwork replacement. Complex contour rejection, combined UV replacement and cold-reopen evidence, and the complete overlay and interruption matrix remain open. |
| 16 | Professional weight painting | PARTIAL | PRO-041, PRO-042 Stage 1 and PRO-043 passed in their documented macOS ARM64 scopes. The complete criterion remains partial. See [Weight binding and painting](#pro-041-weight-binding-and-painting-acceptance) and [Boundary Welding](#pro-043-boundary-welding). |
| 17 | Integrated FFD | PARTIAL | macOS ARM64 scoped viewport FFD, soft world-axis scaling on Release, key transfer, Reset and continuous-playback foldover passed. [PRO-044 full macOS functional acceptance](#pro-044-full-macos-acceptance) is recorded separately. Historical native exposure and timeout incidents remain open. |
| 18 | Warp and Nested Warp | PASS | [§21 acceptance](#pro-085-criterion-18-evidence-reconciliation) passed in the verified macOS ARM64 Release scope. Windows native editor and D3D12 runtime remain NOT VERIFIED. |
| 19 | Deformer Stack interface | PASS | [§22 acceptance](#pro-086-criterion-19-evidence-reconciliation) passed in the verified macOS ARM64 Release scope. Windows native editor and D3D12 runtime remain NOT VERIFIED. |
| 20 | Custom Rig Controls | PASS | [PRO-087 macOS acceptance](#pro-087-macos-acceptance). Setup creation, editing and grouping; scalar, Boolean, discrete and paired-scalar vector authoring; Animate value, Reset, key indicators, Key Edited and Auto Key; exact Undo/Redo and saved records. |
| 21 | Driven Parameters | PASS | [PRO-087 macOS acceptance](#pro-087-macos-acceptance). Driver and target selection, fan-in and fan-out, response key table and graph, runtime-sampled contribution preview, bypass, removal, cycle and invalid combination diagnostics, numerical evaluation, Undo and reopen. |
| 22 | Setup and Animate separation | PARTIAL | The Rig, Mesh, Weights and Animate tabs set the mode, and a read-only authoring context label names the selected rig, preview character and active clip. The Inspector disables Setup authoring fields in Animate. Native macOS context, workspace, input, restart, mode-integration and full mesh checks passed; hardware screen-reader/keyboard and Windows native evidence remain open. See [Criterion 22](#criterion-22-setup-and-animate-edit-context). |
| 23 | Professional Dopesheet | PARTIAL | Existing Dopesheet operations and native smoke are retained. Filter targets follow the full object selection and key selection is shared with the Graph. Remaining professional filtering, context and synchronization workflows are open. |
| 24 | Professional Graph Editor | PARTIAL | The Graph shares the Dopesheet’s clip-scoped key selection, supports marquee on the active curve and uses both coordinates for numeric key picking. Rich multi-channel visibility and interaction verification remain open. |
| 25 | Playback and ghosting controls | PARTIAL | Existing playback actions and animation dock remain available. Full playback settings and textured ghost controls remain open. |
| 26 | Auto Key and keyframe authoring | PASS | Existing native animation and deformation smoke exercises key creation, Auto Key, preview and history with the authoritative clip. |
| 27 | Centralized input dispatch | PASS | Input unit tests and native smoke cover the shared registry, dispatch, focus isolation and router. New toolbar actions reuse the same IDs. |
| 28 | DynaMo Default shortcut profile | PASS | The bundled profile remains immutable and active by default. Native settings smoke verifies custom rebinding without altering the packaged reference. |
| 29 | Audit of 394 supplied actions | PARTIAL | All 394 category/action pairs match the existing matrix. Coverage is 39 DynaMo-verified, 95 implemented with verification pending and 260 planned. Planned entries distinguish workflow gaps, feature dependencies and applicability pending. Per-workflow reference checks remain open. |
| 30 | Verified compatible interactions | NOT VERIFIED | DynaMo behavior has automated coverage. Exact historical reference editor 4.3.00 equivalence is still unavailable and the launcher and inspected beta provide distinct evidence. |
| 31 | Shortcut configuration | PASS | The macOS workspace smoke exercises search, alternative and unassigned bindings, contextual conflict explanations, per-binding reset, file export, plain-text shortcut profile import, future-action preservation, profile switching, persistence and immutable default restoration in the editor. Unit tests cover case, punctuation, keypad and literal/physical key overlaps. Windows and physical keypad input remain unverified. |
| 32 | Project and asset management | PARTIAL | Existing open, save and portable Save As are retained. New and Open Recent actions are available. Native smoke covers creating a fresh document. Native attachment authoring verifies [missing-image discovery and portable relinking](#pro-002-asset-registry-and-image-relinking-acceptance) and [project-local PNG import, resized image replacement, and invalid-image diagnostics](#pro-059-png-import-and-replacement-acceptance). The broader Criterion 32 remains PARTIAL. |
| 33 | Safe save and recovery | PASS | Dirty revisions receive atomic recovery copies in the per-user data directory. The native editor smoke rejects a malformed recovery copy, opens a valid copy as an unsaved document, saves to a different directory, reopens it, checks the rebased asset and compares the original file byte for byte. Existing Save and Save As safeguards remain covered. |
| 34 | Atomic history and cancellation | PARTIAL | Existing native history and Escape regressions pass. Setup group transform, Animate group Auto Key, linked-character pose, sibling ordering, numeric editing, visibility and deletion use guarded authoritative transactions. The viewport cancels an active transform with Escape before clearing the selection. Workflows for the rest of the phase remain open. |
| 35 | Settings and diagnostics | PARTIAL | The shortcut settings dialog and filtered viewport/file diagnostics dock exist. Broad preferences and structured tool diagnostics are open. |
| 36 | Accessibility and high DPI | PARTIAL | New search, Inspector and settings controls have accessible names. Native HID and accessibility workflow verification remain open. |
| 37 | Performance and scalability | PARTIAL | [Focused macOS evidence](PERFORMANCE_BASELINE.md#phase-07-criterion-37-focused-reconciliation) covers resize, large hierarchy edits, workspace and Inspector refresh, timeline scroll, Graph zoom and dense playback samples. Idle CPU, timed hierarchy expansion, simultaneous interaction, controlled comparisons and the one-instance timeout remain open. |
| 38 | Future extension readiness | PARTIAL | Workspaces and registered actions stay separate from the project. Full editor integration contracts for future panels remain open. |
| 39 | Professional demo workflows | NOT VERIFIED | The prior four-character demo remains available. Six workspace stills use Beacon in the inherited demo. The full Phase 07 authoring and recording sequence remains pending. |
| 40 | Regression verification and documentation | PARTIAL | The existing macOS matrix and the expanded workspace/Inspector/shortcut smoke cover this increment. Final Phase 07 workflow evidence and documentation remain open. |

## Criterion 22 Setup and Animate edit context

The [#201](https://github.com/aydinuzmez/DynaMo2D/issues/201) candidate is published in `develop` at `00abf3e` and remains **Testing / PARTIAL**. It ports the preserved Setup and Animate context work onto `9bdf04c` in the established docked UI: the read-only context label (`dynamo.authoring-context`) sits directly beneath the Mode row in the Tools panel, and the Mode button keeps `dynamo.mode-button` with the existing `animation.mode` action. No top authoring toolbar or duplicate menu item was reintroduced. The label uses plain text with right elision and bounded width; the tooltip and Mode button accessible name retain the full mode, context and destination.

`editor.authoring-context` exercises the production refresh path with generated Qt control activation on macOS ARM64 Release with Metal. It checks duplicate bone and clip names, multi-rig selection, stable active clip ownership, temporary rig pose and linked-character preview contexts, incompatible clip preview feedback, long HTML-like names as plain text, bounded label width, full accessible metadata, document replacement clearing old identities while retaining temporary Pose Mode, and unchanged selection/revision/history. The focused test passed at the default scale (0.99 s) and with `QT_SCALE_FACTOR=0.5` (0.95 s). This is Qt accessible-property coverage, not a screen-reader announcement audit.

Hosted Foundation run [50794688972](https://github.com/aydinuzmez/DynaMo2D/actions/runs/50794688972) and Website run [50794688892](https://github.com/aydinuzmez/DynaMo2D/actions/runs/50794688892) completed successfully on `00abf3e`; the deployed roadmap snapshot (`generated_at 2026-12-21T11:53:51+00:00`, 308 items) shows DYN-P07-AC22 as Testing / PARTIAL with this evidence. The focused native Release suite passed `editor.workspaces` (3.73 s), `editor.input` (0.20 s), `editor.gpu-workspace-restart` (1.60 s), `editor.gpu-mode-integration` (3.69 s) and `editor.gpu-mesh-smoke` twice (38.74 s and 38.82 s) with its Metal and forced-CPU deformation paths. The full background profile passed 133/133, and the separate `foundation_tests` binary passed 92/92. The Views fixture checks the separate Animations browser and Timeline restore; the integration fixture refreshes the hierarchy after its document-replacement scenario before the mode round-trip assertion; both original tests passed after correction. The context label ignores horizontal size hints so long context does not widen the Tools dock; `editor.workspaces` activates its host before Tab traversal; and the deformation fixture resets the mesh tool before activating vertices, restores host exposure when another window intervenes during presentation checks and clears transient widget focus before direct viewport Escape checks so dock controls do not intercept the simulated shortcut.

The Boundary Weld fixture stabilization from the preserved candidate is retained: the viewport container size is pinned for framebuffer comparisons and restored on exit, and each readback checks framebuffer extent, device scale and camera state. The full Release mesh smoke preserved the color, seam, marker, history, document-replacement and pinned-source assertions in both deformation paths. Earlier exposure and timeout incidents remain separately tracked under [#309](https://github.com/aydinuzmez/DynaMo2D/issues/309).

Criterion 22 remains **Testing / PARTIAL** while hardware keyboard delivery, a full VoiceOver/Narrator audit and native Windows verification remain open. Professional feature coverage remains 18/87 and no requirement count changed.

## Workspace captures

The [native Inspector capture](../../build/phase07/selection-inspector.png) shows two selected bones with different lengths and local X values. It is a Qt widget capture from the automated fixture. The viewport framebuffer is documented separately in the six workspace stills.

These images combine the native Qt shell with the actual Metal viewport framebuffer from the existing Beacon deformation project. They document these layouts at the checkpoint.

- [Rigging](../../build/phase07/targeted/workspaces/rigging.png)
- [Animation](../../build/phase07/targeted/workspaces/animation.png)
- [Mesh Editing](../../build/phase07/targeted/workspaces/mesh-editing.png)
- [Weight Painting](../../build/phase07/targeted/workspaces/weight-painting.png)
- [Deformation](../../build/phase07/targeted/workspaces/deformation.png)
- [Rig Controls](../../build/phase07/targeted/workspaces/rig-controls.png)

Run the editor with `--project PROJECT --character Beacon --capture-workspaces OUTPUT_DIRECTORY` to reproduce the stills. The capture harness uses isolated settings.

## Previous rigging and Inspector checkpoint

At that checkpoint the acceptance totals were **8 PASS, 30 PARTIAL, 2 NOT VERIFIED** across all 40 rows. Animate numeric editing shares the viewport pose transaction. The slot-order dialog and reference shortcuts update the skeleton’s semantic draw order through the Command API. Character transform reset removes selected pose overrides and preserves separate length overrides.

At that checkpoint Criterion 8 still required bone names, axis-handle and constraint coverage, and continuous numeric preview with cancellation. Criterion 9 still requires broader category duplication and bulk workflows, richer filters, and scalable structural model updates. Criterion 10 still requires reusable property metadata across remaining categories, channel key indicators and controls, broader validation and reset support, and color and asset editors. These gaps carry forward into the remaining Milestone B authoring workflows and Milestone C panels.

## Previous focused acceptance checklist

This table records the preceding multi-criterion round covering canonical §§12, 14 and 15.

| Criterion | Existing native evidence | Newly verified workflow | Remaining implementation or evidence |
|---|---|---|---|
| 8 | Translate, rotate, scale, shear and nudge through the viewport. Setup, linked poses, Animate, Auto Key, Key Edited and history. | The editor input smoke hits the rotation ring and uniform-scale handle. The workspace smoke checks numeric bone drag, Escape, unchanged preview revision and one guarded release. | Viewport bone name overlays and complete bone creation workflow. Full handle, inherited axes, reflections and constraint interaction combinations across Setup, Animate and linked poses. Native continuous drag in Animate and linked pose needs a dedicated fixture. |
| 9 | Synchronized selection, name/type search, atomic group visibility/delete, validated sibling ordering and world-preserving reparent. | Reparent moves existing rows. A 2,048-sibling fixture checks row identity, persistent index, expansion and selection through rename and reparent. Quartz-driven drag-and-drop verifies slot order and world-preserving hierarchy reparenting. | Duplication and bulk operations across more supported categories, richer filters, remaining hierarchy categories, and scalable insert/remove. Large-project coverage for filtering, undo and reopen. |
| 10 | Typed Setup fields, mixed bone values, Animate numeric editing, Auto Key, unkeyed edits and inherited transform reset. | Bone transform key indicators for all or part of the selection. Key Edited control using the existing action. Continuous bone transform drag shares the viewport editor. | General property metadata, color and asset editors, remaining mesh, deformation, animation, control and override properties, continuous preview for other applicable numeric fields, broader resets, and validation across the remaining categories. |

## Verification matrix

The new desktop smoke exercises settings in a temporary INI file. It verifies a fresh project, six presets, floating Animation restoration, viewport focus, in-place Inspector rename, typed Setup properties, Animate isolation, hierarchy filtering, Qt-delivered hierarchy modifier-click and mixed bone length editing, the guarded bone move handler, undo/redo and saving and dispatching an edited shortcut. Qt-delivered widget events verify editor behavior. A separate Quartz run verifies a drag-and-drop through the macOS window system, including world transform preservation and undo. Physical trackpad and keyboard input remain unverified. It does not affect authoring settings.

| Configuration | Test count |
|---|---:|
| Headless ARM64 Debug, Release, RelWithDebInfo, ASan/UBSan | 54/54 each |
| Headless Rosetta x64 Debug | 54/54 |
| Desktop ARM64 Debug, Release, ASan/UBSan with native Metal | 68/68 each |

The focused macOS matrix is recorded in `build/phase07/focused-closeout/`. The final desktop runs use the `*.final.log` suffix. The preceding rigging round is in `build/phase07/rigging-closeout/`, with its final desktop reruns using `*.latest.log`. An earlier sanitizer run failed at the synthetic hierarchy Parent shortcut assertion. The final sanitizer workspace rerun passed. The earlier failure remains unexplained. The new format regression covers grouped sibling insertion, reparenting, validation and deterministic save/reopen. The CLI smoke also applies `order_objects`, undoes and redoes it, then reopens the version 6 result. The workspace smoke deadline is 25 seconds to accommodate its larger integrated workflow under sanitizers. GPU smoke deadlines are unchanged. The workspace smoke also runs the named shortcut profile and project recovery workflows. ASan/UBSan instrument the project targets. Pinned prebuilt Qt and Dawn dependencies are outside project instrumentation. Windows x64, Direct3D 12, historical reference editor parity and physical display scanout remain **NOT VERIFIED**.

```sh
export VCPKG_ROOT="$PWD/.tools/vcpkg"
export PATH="$PWD/.tools/venv/bin:$PWD/.tools/pkgconf/local/bin:$PATH"
export UBSAN_OPTIONS=halt_on_error=1
for preset in mac-arm64-debug mac-arm64-release mac-arm64-relwithdebinfo \
  mac-arm64-sanitizers mac-x64-debug mac-arm64-editor-debug mac-arm64-editor-release; do
  cmake --build --preset "$preset"
  ctest --preset "$preset" --output-on-failure
done
cmake --build build/phase03/editor-asan
ctest --test-dir build/phase03/editor-asan --output-on-failure
ctest --preset mac-arm64-editor-release -R editor.workspaces -V
```

The scale fixture uses an isolated recovered test document. Run it with `DYNAMO_LARGE_HIERARCHY=1 ctest --preset mac-arm64-editor-release -R '^editor.workspaces$' -V`. It verifies stable moved-row identity, an unaffected persistent Qt index, selection and root expansion after rename and reparent.

## Criterion 8 regression evidence

The five established headless configurations passed 54/54 each. Final ARM64 desktop Debug and Release both passed 68/68. The first run of the final sanitizer build passed all transform workflows. The separate `editor.gpu-smoke` timed out after the resized frame and before the restored frame, yielding 67/68. This failure did not emit an ASan or UBSan diagnostic. See `build/phase07/criterion8/desktop-asan.final.log`. The resize, minimize and restore assertions and deadlines remain unchanged. The same window lifecycle test then passed five consecutive runs on the unchanged sanitizer build. The original timeout remains unexplained. See `desktop-asan-restore-repeat.log` in the same directory. The complete confirmation suite on that unchanged build passed 68/68 in `desktop-asan.confirmation.log`.

## Criterion 9 regression evidence

Headless Debug, Release, RelWithDebInfo, ASan/UBSan and Rosetta x64 Debug passed 55/55 each. Desktop ARM64 Debug, Release and ASan/UBSan with Metal passed 69/69 each on the final code. An intermediate Debug mesh run timed out after the external-character Metal adapter started. The complete Debug rerun passed. This timeout remains unexplained and is recorded separately from the earlier window-restoration symptom. Raw [Criterion 9 logs](../../build/phase07/criterion9/) include the final runs, Quartz cases and the large hierarchy test.

## Criterion 10 evidence

Targeted native editor checks cover attachment tint through the color dialog, default reset, registered image assignment and history, constraint mix preview and Escape, Animate constraint Auto Key, and embedded and pinned external bone-length reset. See [workspace and animation evidence](../../build/phase07/criterion10/confirmed-targets.log) and [external rig evidence](../../build/phase07/criterion10/external.log). The animation core test also compares the evaluated pose before, during and after a Setup preview and verifies an unchanged document revision.

The five headless configurations passed 56/56 each. Final ARM64 desktop Debug, Release and ASan/UBSan with Metal passed 70/70 each. The workspace now removes temporary image-reference fixtures before the existing portable recovery test. An intermediate sanitizer invocation paired the earlier editor binary with the new external smoke script. The final matched build and suite passed. See [Criterion 10 verification logs](../../build/phase07/criterion10/).

The closeout fixture uses the textured main viewport to verify Stack Strength and Driven Output Offset, including mixed offsets, Escape, and history. It reopens a format v6 project and compares slot color, registered texture path, the aim constraint, stack and drive records, animation keys, linked overrides and the same evaluated mesh vertices. Existing external-rig checks compare the pinned source bytes before and after the linked edit.

### Criterion 10 closeout regression

| Configuration | Result |
|---|---:|
| ARM64 headless Debug, Release, RelWithDebInfo, ASan/UBSan | 56/56 each |
| Rosetta x64 headless Debug | 56/56 |
| ARM64 desktop Debug, Release and ASan/UBSan with native Metal | 70/70 each |

The [full matrix logs](../../build/phase07/criterion10-final/) include the [native channel and reopen trace](../../build/phase07/criterion10-final/channel-families.log). Use the preset commands in the verification matrix above and `ctest --preset mac-arm64-editor-debug -R '^editor.workspaces$' -V` for the focused trace. The native interactions use Qt-delivered events. The previous Parent shortcut, Metal window restoration, and external mesh timeout evidence remains open. Windows, historical reference editor interactions and physical hardware behavior remain unverified.


## Criterion 11 regression evidence

| Configuration | Result |
|---|---:|
| ARM64 headless Debug, Release, RelWithDebInfo and ASan/UBSan | 56/56 each |
| Rosetta x64 headless Debug | 56/56 |
| ARM64 desktop Debug, Release and ASan/UBSan with native Metal | 71/71 each |

The established matrix includes the new native authoring test in each desktop configuration. Existing constrained viewport pointer gestures, linked-rig persistence, deterministic core tests and the Metal readback tests passed. The Parent shortcut, window restoration and external-character mesh timeout evidence remains open. Windows x64, Direct3D 12, historical reference editor 4.3.00 equivalence and physical input remain **NOT VERIFIED**. [Matrix logs](../../build/phase07/criterion11/)

## Criterion 12 regression evidence

| Configuration | Result |
|---|---:|
| ARM64 headless Debug, Release, RelWithDebInfo and ASan/UBSan | 56/56 each |
| Rosetta x64 headless Debug | 56/56 |
| ARM64 desktop Debug, Release and ASan/UBSan with native Metal | 72/72 each |

All desktop runs include the new attachment-authoring fixture. The Quartz slot ordering rerun passed separately. The original fixture exposed a stale texture lookup after an already registered asset was assigned to a new attachment. Asset synchronization now tracks the object-to-asset association, and the final fixture checks actual replacement pixels before and after undo. The historical Parent shortcut failure, Metal window restoration timeout and external mesh timeout remain open reliability records. Historical reference editor 4.3.00 equivalence, Windows x64, Direct3D 12 and physical input and scanout remain **NOT VERIFIED**. [Full logs](../../build/phase07/criterion12/)

## Parent shortcut reliability

The baseline ASan/UBSan workspace test reproduced the original Parent assertion on run 3 of a planned 12. The trace reached the keyboard dispatch after mixed numeric editing and multi-selection. The added failure diagnostic records the application focus class, hierarchy focus, window activation, modal widget and selected object ID at the assertion. An instrumented build with the numeric drag fixture then passed 12 consecutive runs. Input routing still preserves text and modal isolation, and the original Parent/Child assertions remain. The observed failure has no established root cause. The repeated passes measure the instrumented build and do not establish a fix. Logs are `build/phase07/focused-closeout/parent-before.log` and `parent-diagnostic-2.log`.

### Criterion 9 investigation

The unchanged sanitizer workspace fixture passed 10 consecutive baseline runs in `build/phase07/criterion9/parent-baseline.log`. During the new instrumented test, a real pre-dispatch failure showed that the main window was inactive and both Qt focus and hierarchy focus were absent even after requesting OS activation. The synthetic fixture now explicitly activates the hierarchy's Qt top-level widget, waits for actual Qt focus ownership and only then delivers Parent and Child through the normal InputRouter. A preceding search-field chord verifies that focus isolation still holds. No production focus checks or command assertions were removed. The synchronized final ASan/UBSan fixture passed 12 consecutive runs in `build/phase07/criterion9/parent-synchronized.log`. The observed inactive-window precondition is addressed in the synthetic fixture. Historical physical focus behavior and the exact background state at the earlier failure remain unverified.

The Metal restoration timeout recorded in Criterion 8 remains an unresolved issue. The hidden-viewport Dawn readback correction remains in place. These are separately tracked symptoms.

## Metal pixel test reliability

The original watchdog fired after Metal adapter discovery. Sixty repetitions of the pre-change Debug executable passed. The next instrumented series reproduced the timeout on run 52. Its watchdog logged `exposed=0 drawPending=0 attempts=4 presented=1 waiting=1 losses=0 renderer=1 capturePending=1 awaitingResult=1`. One frame had presented and its pixel readback was pending. The unexposed viewport returned before polling Dawn and stopped scheduling redraws, so the readback callback had no event pump. The trace does not show why the OS marked the viewport unexposed.

The viewport now continues to poll events for a submitted readback while unexposed, without acquiring a drawable or drawing another frame. Polling ends when the submitted readback completes. The new `editor.gpu-pixel-hidden-smoke` hides the window immediately after the first presentation and requires the original pixel comparison to succeed while hidden. The existing test comparison and deadlines are unchanged. The two diagnostic series are in `build/phase07/pixel-before.log` and `build/phase07/pixel-instrumented.log`. After the correction, the regular test and the hidden test each passed 60 Debug repetitions in `build/phase07/pixel-fixed-stress.log`. Both also passed the complete Debug, Release and ASan/UBSan desktop suites.

## Native workflow evidence

- [Slot draw order dialog](../../build/phase07/rigging-closeout/draw-order.png)
- [Closeout verification logs](../../build/phase07/rigging-closeout/)
- [Quartz hierarchy drag](../../build/phase07/focused-closeout/quartz-tree.log)
- [Quartz slot order drag](../../build/phase07/focused-closeout/quartz-slot.log)
- [2,048-sibling fixture](../../build/phase07/focused-closeout/large-hierarchy.log)

The visual list commits the semantic order through one guarded command batch when accepted. Set `DYNAMO_DRAW_ORDER_CAPTURE=/tmp/draw-order.bmp` when running the Release editor with `--workspace-smoke` to capture the dialog in the fixture. Native smoke drives its Move Forward control and the Equals binding. A separate Quartz-posted mouse drag also reordered the dialog list and passed the project and history assertions. Physical hardware input remains unverified. The list later moved from the dialog into the Inspector, and `DYNAMO_DRAW_ORDER_CAPTURE` went with the dialog. The earlier capture-only shared rig run timed out during framebuffer capture after adapter discovery. The current matrix includes the shared rig test and the hidden readback regression.

- [Multi-selected bones after an OS-mediated grouped drop](../../build/phase07/targeted/hierarchy-group.png)
- [Cross-parent insertion in the hierarchy](../../build/phase07/targeted/hierarchy-cross.png)
- [Same-parent insertion above a sibling](../../build/phase07/targeted/hierarchy-above.png)

All six hierarchy scenarios use the Qt drag-and-drop path through the macOS window system. Each positive case checks the resulting parent and order, then undo and redo. Hardware gestures remain unverified.


- [Textured viewport group transform and gizmo](../../build/phase07/selection-transform/group-transform.png)
- [Mesh face drag preview on Beacon](../../build/phase07/selection-transform/02b-face-2-preview.png)

These captures come from the native event-driven smoke fixtures. The selection-transform directory also contains the face commit, undo and redo captures.


- [Shortcut conflict in the native settings dialog](../../build/phase07/acceptance-proof/shortcut-conflict.png)
- [Recovered document open as an unsaved copy](../../build/phase07/acceptance-proof/recovered-copy.png)
- [Editor workflow and capture log](../../build/phase07/acceptance-proof/workflows.log)

Set `DYNAMO_PHASE07_PROOF` to an existing output directory and run the Release editor with `--workspace-smoke` to reproduce the widget captures as BMPs. The recovery smoke uses a temporary source project and temporary editor settings.

## Next acceptance priorities

Complete the open numeric, overlay and constraint cases for transform tools, then finish visual slot draw order and the scalable hierarchy authoring model. Slot draw order is independent of presentation sibling order. Complete asset browsing and replacement, then close complete rigging and deformation workflows through the textured viewport. Per-action compatibility gaps and outstanding platform verification remain recorded separately.

## Reproducing the OS-mediated hierarchy drag

Use an interactive macOS desktop with Quartz event posting available and keep the DynaMo window in front during the test. This route uses synthetic mouse events delivered through the operating system. It verifies the selected hierarchy drop from the native editor window. Physical input verification remains separate. The project is an isolated test fixture.

```sh
mkdir -p build/phase07
xcrun swiftc tests/editor_hierarchy_drag_macos.swift -o build/phase07/post-hierarchy-drag
drag_dir="$(mktemp -d "$PWD/build/phase07/drag.XXXXXX")"
build/phase07/post-hierarchy-drag "$drag_dir/coordinates.txt" &
driver=$!
DYNAMO_HIERARCHY_DRAG_CASE=group DYNAMO_HIERARCHY_DRAG_COORDINATES="$drag_dir/coordinates.txt" \
  build/mac-arm64-editor-debug/editor/foundation_editor.app/Contents/MacOS/foundation_editor --workspace-smoke
wait "$driver"
```

Set `DYNAMO_HIERARCHY_DRAG_CASE` to `above`, `below`, `onto`, `cross`, `group` or `invalid`. The runs are recorded in `build/phase07/targeted/final-order-*.log`.

Phase 08 remains outside this checkpoint.

## Attachment Hover & Selection Outlines

Task-level verification for [Issue #220](https://github.com/aydinuzmez/DynaMo2D/issues/220). Phase 07 remains **13 PASS, 25 PARTIAL, 2 NOT VERIFIED**.

| # | Acceptance item | Result | Evidence |
|---|---|---|---|
| Item 1 | White region hover | PASS | Metal capture at 1.35× camera zoom shows the white contour around padded art, its hole and a separate island. |
| Item 2 | Turquoise region selection | PASS | Metal capture shows both selected regions and retained gizmo. |
| Item 3 | Dashed mesh hover | PASS | Concave fixture checks dash geometry and white framebuffer pixels. |
| Item 4 | Solid mesh selection | PASS | Selected edges replace dashes even under the same hover hit. |
| Item 5 | Contextual vertices | PASS | Auto Key and vertex edit captures show the existing markers alongside the mesh boundary. |
| Item 6 | Evaluated geometry | PASS | Linked weighted mesh fixture compares boundary endpoints to the evaluated geometry during and after vertex, edge, face, warp and Animate FFD edits. A separate nonlinear fixture includes reflected shear and nested warps. |
| Item 7 | Picking, selection and transforms | PASS | Painter order, multi-selection, skin switch, transform tools and history regressions passed. |
| Item 8 | Hover leaves project untouched | PASS | Moving and leaving preserve dirty state, revision, undo and redo counts and history memory. Deletion removes the hover hit and undo restores it. |
| Item 9 | Setup and Animate workflows | PASS | Native Setup and Animate Auto Key are verified. The linked weighted mesh fixture checks five changing presented frames in each playback direction and a pointer-driven timeline scrub against evaluated boundary endpoints. Revision, dirty state, and undo and redo counts stay stable. |
| Item 10 | Native Metal visual evidence | PASS | Original fixtures produced Setup, zoomed hover, evaluated warp, and Animate Auto Key framebuffer captures on macOS ARM64. Reproduce with the commands below. |
| Item 11 | Rendering overhead | PASS | Matched cold cache, pointer transition, animated mesh pose, and warm multi-selection runs report CPU preparation, GPU render-pass and callback distributions. |
| Item 12 | Regression matrix | PASS | 59/59 in each of five established headless configurations. 76/76 each in ARM64 desktop Debug, Release and ASan/UBSan. |

Set `DYNAMO_OUTLINE_CAPTURE` to a writable PNG path and run the Release editor with `--gpu-outline-smoke`. Set `DYNAMO_OUTLINE_REGION_HOVER=1 DYNAMO_OUTLINE_ZOOM=1` for the second capture. For the linked nonlinear fixture, generate the deformation demo using `scripts/create_deformation_demo.py` with `--nonlinear-closeout`, then run the editor with `--project <fixture> --character Beacon --gpu-mesh-smoke --capture-weight-editor <output-directory>/weight-editor.png`. Captures and raw logs are local evidence. Windows, Direct3D 12, historical reference editor parity and physical display scanout remain unverified.

For playback evidence, run the linked nonlinear fixture in `--gpu-mesh-smoke` with `DYNAMO_OUTLINE_PLAYBACK_EVIDENCE` set to an existing writable directory. The native Metal test saves `forward.png` and `reverse.png` from presented frames. It checks evaluated boundary endpoints through the playback and timeline paths. Framebuffer captures are local evidence. Physical flicker and scanout were not measured.

Final verification ran the established five headless presets and three desktop configurations with `UBSAN_OPTIONS=halt_on_error=1` for sanitizer runs. The matched benchmark commands reuse `--gpu-outline-smoke` and select the legacy and current paths with `DYNAMO_OUTLINE_BENCHMARK`. [Final measurements](PERFORMANCE_BASELINE.md#attachment-outline-final-measurements)

## Mode-Aware Editor and Workspace Checkpoint

The [mode-aware work package](https://github.com/aydinuzmez/DynaMo2D/issues/222) is **Done / PASS** within macOS ARM64 scope. Phase 07 remains **13 PASS, 25 PARTIAL, 2 NOT VERIFIED**. This checkpoint does not close an original criterion.

| Issue | Status | Evidence or remaining requirement |
| --- | --- | --- |
| #267 Setup and Animate mode architecture | Done / PASS (macOS ARM64) | [Native mode availability, linked selection, cancellation and project reopen.](#mode-action-availability-and-linked-context) |
| #268 Mode-aware Views | Done / PASS (macOS ARM64) | [Native view actions, shortcuts, visibility and docking checks.](#mode-aware-views) |
| #269 Mode-aware Tree | Done / PASS (macOS ARM64) | [Native key indicators and selection, plus headless key-index coverage.](#mode-aware-tree) |
| #270 Contextual Inspector | Done / PASS (macOS ARM64) | [Native typed fields, mode transitions, linked edits and keying.](#contextual-inspector) |
| #271 Mode-aware mesh editing | Done / PASS (macOS ARM64) | Shared mesh action gating, direct Setup and Animate gestures, linked weight ownership and the control audit. |
| #272 Mode-aware transform tools | Done / PASS (macOS ARM64) | Shared tool availability, Setup Pose policy and atomic Animate Auto Key and Key Edited workflows. |
| #273 Mode-aware constraint Inspector | Done / PASS (macOS ARM64) | Native grouped controls, Setup and Animate policy, hierarchy validation and pinned-source override persistence. |
| #274 Mode-specific workspace layouts | Done / PASS (macOS ARM64) | [Native two-process cold restart and separate hidden and floating dock restoration.](#mode-aware-editor-and-workspace-checkpoint-2) |
| #275 Reference documentation | Done / PASS (documentation) | [Behavior matrix, action and publication checks](#mode-aware-reference-documentation). |
| #276 Integration and verification | Done / PASS (macOS ARM64) | [Integrated native workflow and sanitizer gate passed](#attachment-capture-reliability-follow-up). |

### Earlier workspace checkpoint evidence

The native input fixture uses Qt-delivered events. The Create test explicitly focuses the viewport container after the modal dialog workflow. This preserves normal text-input isolation while allowing the test to send the actual DynaMo Default Create key. The first sanitizer run reached the 25-second workspace deadline after the new timing loop. The 30-sample benchmark now runs separately. The regression still checks repeated real mode switches, cancellation and layout restoration with the original deadline. The mode capture combines the native Qt editor shell with a Metal readback from the same viewport. It is a still capture, with no physical input or display scanout verification.

### Reproduction

Use the established presets and sanitizer configuration listed above. Run the focused workspace case with `ctest --preset mac-arm64-editor-release -R '^editor.workspaces$' -V`. To reproduce the native evidence, generate a fixture with `python3 scripts/create_animation_demo.py build/mac-arm64-release/foundation_headless OUTPUT_DIRECTORY` and pass the generated `relocated/DynaMo Animation.dynamo` path using `--project PROJECT --capture-workspaces CAPTURE_DIRECTORY` to the Release desktop executable. The capture produces `setup-mode.png` and `animate-mode.png` with isolated settings. [Performance measurements](PERFORMANCE_BASELINE.md#phase-07-setup-and-animate-mode-switching)

Windows x64, Direct3D 12, physical input and display scanout remain NOT VERIFIED.

### Regression results

| Configuration | Result |
| --- | --- |
| ARM64 headless Debug, Release, RelWithDebInfo and ASan/UBSan | 59/59 each |
| Rosetta x64 headless Debug | 59/59 |
| ARM64 desktop Debug, Release and ASan/UBSan with native Metal | 76/76 each |

The checkpoint does not change project format v6 or the DynaMo Default shortcut profile.

## Mode-Aware Editor and Workspace Checkpoint 2

[Issue #274](https://github.com/aydinuzmez/DynaMo2D/issues/274) passed within the native macOS ARM64 scope. The test launches two independent editor processes against the same generated project and isolated settings file. The first saves separate custom layouts. After a cold start, Setup restores its hidden Inspector and Animate restores its floating Animation dock, visible Rig Controls and Inspector. Two round trips retain Tree expansion, the scroll anchor and the existing Tree instance. The existing workspace test still covers default reset. Tree presentation state is checked across switches in the restarted session.

The test waits for the editor's native frame callback before checking the widgets. Reproduce with `ctest --preset mac-arm64-editor-release -R '^editor.gpu-workspace-restart$' -V`. Repeated Release starts verified the fixture after removing its assumption that the first Tree root is expandable. Workspace timing loops are opt-in. Sanitizer CTest runs unset the timing variable and retain the existing 25-second functional workspace deadline.

At this historical checkpoint, the fixture reopened a project and toggled modes, but viewport Create still appeared available without a valid parent. The [later availability and linked-context checkpoint](#mode-action-availability-and-linked-context) records the fix and native verification. Phase 07 stays at **13 PASS, 25 PARTIAL, 2 NOT VERIFIED**.

Both Windows jobs on the preceding commit failed while bootstrapping vcpkg, before compilation. MSVC selected a Visual Studio vcpkg bootstrap path that did not exist. Windows runtime behavior and Direct3D 12 remain unverified. [Hosted CI evidence](https://github.com/aydinuzmez/DynaMo2D/actions/runs/48956713008) · [Bootstrap issue](https://github.com/aydinuzmez/DynaMo2D/issues/221)

| Regression configuration | Result |
| --- | --- |
| ARM64 headless Debug, Release, RelWithDebInfo and ASan/UBSan | 59/59 each |
| Rosetta x64 headless Debug | 59/59 |
| ARM64 desktop Debug, Release and ASan/UBSan | 77/77 each, including the new native restart case |
| Repeated ARM64 Release restart case | 8/8 |

## Mode action availability and linked context

Issue #267 is **PASS** in the macOS ARM64 native editor scope. The existing ActionRegistry now projects its mode and context predicates into menu, toolbar and hierarchy context actions. Shortcut matching and direct invocation consult the same policy. The viewport tool's activation and gesture entry also check the actual creation frame. An unavailable pressed action cannot mutate the project. Momentary release still unwinds held actions.

| Context | Verified behavior |
| --- | --- |
| Setup with no selection | New Skeleton is available. Viewport Create, New Bone and hierarchy Rename are unavailable. The viewport Create key and direct dispatch leave the tool inactive. |
| Setup with a skeleton or bone | Both support viewport Create and New Bone. The viewport requires an invertible evaluated parent. New Slot requires a bone. |
| Linked-character pose | The native viewport fixture retains the linked character and bone selection across two full mode transitions. No project revision changes. Reset to inherited changes only the selected character override, with one undo and redo. |
| Animate | Create, New Skeleton, mesh conversion, and hierarchy deletion are blocked. The existing Edit Mesh and deformation workflows remain covered by the native Metal regressions. |
| Cancellation and reopen | The viewport test cancels a Create drag through Escape and mode switching. The linked fixture saves and reopens through the editor and checks the source bone and both characters' persistent records. Selection and active mode remain session state. |

The context menu check uses the same Qt action definitions and construction path as the hierarchy menu. The key fixture sends Qt keyboard events through InputRouter. Reproduce with `ctest --preset mac-arm64-editor-release -R '^editor.workspaces$' -V`. Issue #274 remains covered by the separate native cold-restart case. Windows x64, Direct3D 12 and historical reference editor parity remain unverified. Parent Issue #222 remains Testing / PARTIAL and Phase 07 remains **13 PASS, 25 PARTIAL, 2 NOT VERIFIED**.

The five headless configurations passed 59/59 each. macOS ARM64 desktop Debug, Release and ASan/UBSan passed 77/77 each. The first targeted run found a rig-owner lookup while switching preview contexts. The creation query now handles a rig that is temporarily unavailable during scene preparation. The native regression passed after that correction. [Mode-switch measurements](PERFORMANCE_BASELINE.md#phase-07-mode-action-availability)

## Mode-aware Views

Issue #268 verifies the shared Views menu on macOS ARM64 with native Qt and Metal. The menu uses registered actions and existing widgets. Dock checkmarks track visibility, including after closing or floating a dock and restoring a workspace. Dopesheet and Timeline share the timeline tab. Graph and Curves share the graph tab. Both remain available on request in Setup. Animate adds Animations, Playback Controls, and Ghosting. Audio has no implemented view.

The native workspace regression covers empty and populated documents, Tree show/hide, Graph shortcut resolution, tab checkmarks, floating and hidden dock restoration, workspace reset, and Slot Color availability in Setup and Animate. Opening Slot Color uses the existing Inspector and leaves the project revision intact. Skins and character preview use the existing pickers. Mesh Tools and Weights have selection-sensitive availability. The existing mesh, animation, constraint, attachment, and cold-restart cases remain in the desktop suite.

Reproduce with `ctest --preset mac-arm64-editor-release -R '^editor\.(workspaces|gpu-workspace-restart)$' -V`. The editor's `--capture-workspaces` harness can capture the two mode layouts and their Qt menus against the generated animation demo. Phase 07 remains **13 PASS, 25 PARTIAL, 2 NOT VERIFIED**. Windows x64, Direct3D 12 and historical reference editor parity remain unverified.

All five headless configurations passed 59/59. macOS ARM64 desktop Debug, Release and ASan/UBSan passed 77/77 each. The final Release workspace and cold-restart cases were rerun after checking menu label encoding. The Setup and Animate Views captures use the original Beacon animation fixture and isolated workspace preferences. [Mode-switch measurements](PERFORMANCE_BASELINE.md#phase-07-mode-aware-views)

## Mode-aware Tree

Issue #269 verifies the same incremental hierarchy in Setup and Animate on macOS ARM64 with native Qt and Metal. Animate shows the number of channels with an exact key at the playhead and the total with authored keys. Tooltips identify the channels and their key state. The active clip is marked in its own row. Shared-rig tracks follow source object IDs, including when the user previews another compatible character. The column reports the active clip during blends. Presentation state is neither serialized nor added to project history.

The native workspace fixture verifies Qt parent/child multi-selection, the primary row, expansion, selected rows outside the search filter, two linked characters, different active clips, key creation/move/deletion, undo/redo, incremental insertion/removal/reparenting, and project reopen. The workspace restart regression also exercises Tree scroll and expansion through repeated transitions. The focused headless test checks the index against compiled clip data after authoritative key edits and undo/redo. The original animation and Inspector regressions cover timeline and property synchronization.

Reproduce the focused cases with `ctest --preset mac-arm64-editor-release -R 'HierarchyKeyIndex|^editor.workspaces$|^editor.gpu-workspace-restart$' -V`. The native capture harness shows the original Beacon demo in both modes. [Tree update timing](PERFORMANCE_BASELINE.md#phase-07-mode-aware-tree)

Phase 07 remains **13 PASS, 25 PARTIAL, 2 NOT VERIFIED**. Windows x64, Direct3D 12 and historical reference editor parity remain unverified.

The initial Release matrix observed a failure in the external-artwork portion of the attachment regression. The unchanged test passed three consecutive focused reruns and the full Release rerun. The transient failure could not be reproduced.

The five headless configurations passed 60/60 each, including the new index test. macOS ARM64 desktop Debug, Release and ASan/UBSan suites passed 78/78 each. The workspace, restart and animation cases also passed the final focused Debug and Release reruns after tightening selection restoration on structural edits.

## Contextual Inspector

Issue #270 verifies the existing typed Inspector on macOS ARM64 with native Qt and Metal. The Inspector groups applicable transforms and Setup or keyable properties. Entity headings cover skeletons, bones, slots, region and mesh attachments, skins, constraints, clips, rig controls, FFD, warp and stack objects. The active clip reports its selected channel and authored key count. Unsupported context fields are hidden or disabled. The dedicated [constraint Inspector checkpoint](#mode-aware-constraint-inspector) records the later grouped controls.

The workspace fixture checks typed contexts, mixed values, numeric previews, Escape, focus loss and stale selection rejection. With a linked character selected, changing a Setup control writes only its sparse override, and Reset to Inherited removes that override. Animate edits in the same character context write to the clip. Keying and playhead changes update authored indicators without rebuilding the property list. Dedicated native attachment, constraint, animation, mesh and shared-rig tests cover pickers, Auto Key, Key Edited, independent embedded and external rigs, undo/redo and save/reopen.

Run `ctest --preset mac-arm64-editor-release -R '^editor\.(workspaces|constraint-authoring|attachment-authoring|gpu-animation-smoke|gpu-shared-rig-smoke)$' -V`. The capture harness can show the Inspector in both modes on the generated animation demo. [Inspector performance](PERFORMANCE_BASELINE.md#phase-07-contextual-inspector)

Phase 07 remains **13 PASS, 25 PARTIAL, 2 NOT VERIFIED**. Windows x64, Direct3D 12 and historical reference editor parity remain unverified.

The five headless configurations passed 60/60 each. Native desktop Debug, Release and ASan/UBSan passed 78/78 each. The final Release workspace and cold-restart cases passed again after the capture harness adjustment. The native captures show Setup Transform and Pose Transform on the original Beacon fixture, including a key marker in Animate.

## Mode-aware mesh editing

Issue #271 passed within the native macOS ARM64 scope. Phase 07 stays at **13 PASS, 25 PARTIAL, 2 NOT VERIFIED**. Parent #222 remains Testing / PARTIAL.

- The native mesh fixture checks that dispatch rejects missing mesh contexts in Setup and rejects structural and weight actions in Animate. The registered menu and toolbar actions share the same availability rules. Existing workspace tests cover Views, shortcuts and mode restoration.
- On the textured Metal viewport, the Beacon demo exercised vertex, edge, face and warp editing, live evaluated previews, cancellation and one-step history. Animate exercised FFD Auto Key without changing the authored mesh, then forward and reverse playback and timeline scrubbing. Existing evaluation tests cover nested warps, stack animation and driven parameters.
- A Setup viewport brush stroke on an embedded character committed a sparse override to that character while leaving the master unchanged. The native external weight editor exercised numeric edits, painting, reset and undo/redo against a pinned source. Headless fixtures cover sibling isolation, source integrity, topology validation and serialization, including reset after reopening and history replay.
- macOS headless Debug, Release, RelWithDebInfo, ASan/UBSan and Rosetta x64 Debug passed **60/60** each. Native ARM64 desktop Debug, Release and ASan/UBSan passed **78/78** each. A separate capture invocation initially supplied a directory where the harness expects a PNG filename. It passed after correcting the argument. Existing intermittent hierarchy/viewport findings remain tracked separately.

Run the focused native suite with `ctest --preset mac-arm64-editor-release -R 'editor.gpu-mesh-smoke|editor.workspaces|editor.gpu-workspace-restart' -V`. The native capture fixture uses the Beacon deformation demo and `--gpu-mesh-smoke --capture-weight-editor <output.png>`. It produces Setup mesh and warp previews, an Animate Auto Key capture and a weight editor capture from original demo artwork. See the [mesh-control matrix](../design/MODE_AWARE_EDITOR_WORKSPACE.md#work-item-5) and [performance results](PERFORMANCE_BASELINE.md#phase-07-mode-aware-mesh-editing).

Dedicated Trace, Dim and Isolate controls and a separate Deformed toggle have no current equivalents. Topology operations and pinned external weight editing use the geometry and character-weight dialogs. Historical reference editor parity, Windows x64, Direct3D 12 and physical display scanout remain NOT VERIFIED.

## Mode-aware transform tools

Issue #272 verifies the [tool availability matrix](../design/MODE_AWARE_EDITOR_WORKSPACE.md#work-item-6) within the native macOS ARM64 scope. Parent #222 remains Testing / PARTIAL. The Phase 07 tally remains 13 PASS, 25 PARTIAL and 2 NOT VERIFIED.

- The native workspace fixture verifies Create with and without valid Setup parents, linked pose and Animate restrictions, selection retention across mode switches, command and menu availability, override isolation, and save/reopen. Existing workspace coverage checks toolbar projection and independent layout restoration.
- Native pointer and keyboard fixtures exercise local and world handles, shared pivots, reflection and shear, selected descendants, constraint-driven pose updates, Escape and one-step history. The linked pose fixture checks that the source rig and other instances remain unchanged.
- In Animate the two-bone viewport fixture verifies atomic Auto Key and manual Key Edited. The revision stays unchanged while the manual edit is staged. The Inspector fixture also exercises explicit keying, key indicators, numeric gesture cancellation and existing constraint-channel edits. The initial extended fixture left Auto Key off for the subsequent Inspector exercise. The fixture now restores the expected state before handing off.

Run the focused native suite with `ctest --preset mac-arm64-editor-release -R 'editor.workspaces|editor.gpu-(input|rig|animation|shared-rig|mesh)-smoke' --output-on-failure`. See the [performance baseline](PERFORMANCE_BASELINE.md#phase-07-mode-aware-transform-tools) for preview timing. Windows x64, Direct3D 12, physical input and historical reference editor parity remain unverified.

The five established headless configurations passed 60/60 each. Desktop macOS ARM64 Debug, Release and ASan/UBSan passed 78/78 each. The opt-in Release runs also passed for Surveyor Setup pose and Animate grouped translation. The Setup pose smoke can save a Metal framebuffer capture with `DYNAMO_BONE_NAMES_CAPTURE`.

## Mode-aware constraint Inspector

Issue #273 passed within macOS ARM64 scope. Parent #222 remains Testing / PARTIAL and the Phase 07 tally remains 13 PASS, 25 PARTIAL and 2 NOT VERIFIED.

- The native Qt/Metal fixture exercises collapsible sections, transform offset editing, mix slider input and Escape, and the existing Aim, two-bone IK and Transform evaluations. It checks valid reparenting with world preservation and rejection of invalid target ancestry and dependency order.
- Animate hides structural fields and rejects Configure Constraint through direct dispatch. The native test checks live evaluated preview, Escape, Key Edited, Auto Key, exact-time key state and atomic history. Headless coverage rejects an unsupported influence channel in a mixed key batch without applying the valid edit.
- Embedded character bend editing retains its separate mix override and leaves the master and peer unchanged. Reset removes the selected sparse component. The native external test edits mix through the grouped Inspector, exercises history, saves and reopens the owner and verifies the pinned source file byte for byte.
- Early fixture runs caught a stale test revision after undo and the Configure action reporting a successful dispatch in a linked context. The fixture refreshes after history and Configure now uses the same availability predicate as its Inspector control.

Reproduce with `ctest --preset mac-arm64-editor-release -R 'InspectorConstraintPreview|^editor.constraint-authoring$' -V`. See the [field matrix](../design/MODE_AWARE_EDITOR_WORKSPACE.md#work-item-7) and [timings](PERFORMANCE_BASELINE.md#phase-07-mode-aware-constraint-inspector). Windows x64, Direct3D 12, physical input and historical reference editor parity remain unverified.

The five established headless configurations passed 60/60 each. Native ARM64 desktop Debug, Release and ASan/UBSan passed 78/78 each. The separate opt-in Release timing fixture passed.

## Mode-aware reference documentation

Issue #275 reconciles the current [Setup and Animate behavior matrix](../design/MODE_AWARE_EDITOR_WORKSPACE.md) with registered action IDs, DynaMo Default assignments and native verification for Issues #267–274. The current table distinguishes verified editor behavior and unsupported controls from external references. Earlier fixture results and corrections remain in their checkpoints.

The audit checked 30 changed Markdown links, including their repository paths or anchors where applicable, 51 registered action IDs and 22 bundled shortcut entries. Inventory regeneration was byte-identical on repeat and the workspace entries agreed with the GitHub mapping. All six JavaScript website tests and four Python exporter tests passed. The website build generated seven pages. This is documentation acceptance. No new platform or criterion-level verification is recorded. Phase 07 remains **13 PASS, 25 PARTIAL, 2 NOT VERIFIED**. Parent #222 remains Testing / PARTIAL, and #276 remains open.

## Mode-aware package integration

The combined macOS ARM64 fixture passed. Issues #276 and #222 remain Testing / PARTIAL because the full sanitizer regression gate remains open. The established Phase 07 tally remains **13 PASS, 25 PARTIAL, 2 NOT VERIFIED**.

- The native writer opens the generated four-character deformation project with a Metal frame and active GPU deformation. It exercises Create with invalid and valid selection, verifies Escape and cancellation across a mode change, edits translation, rotation, scale and shear through viewport gestures and checks undo and redo. The same bone is reselected for Animate keying.
- The writer sets constraint mix in the Setup configuration dialog and adds a vertex in the Mesh Geometry dialog. The disposable topology fixture clears only overrides tied to that mesh's old topology. Vertex, edge, face, warp and weight workflows use the existing textured viewport paths. Character and skin switches leave the tested character records and document revision intact.
- Animate verifies that Setup-only actions reject dispatch, Graph opens through Views, FFD Auto Key preserves the edited mesh topology, and constraint mix and bone pose write keys without changing their Setup records. Forward and reverse playback and timeline scrubbing keep outlines aligned. Tree and Inspector exact-key indicators respond to authored keys, playhead movement and clip changes.
- The writer saves the project and two independent layouts. The reader is a separate process and verifies the new bone and authored pose key, Setup's custom layout, Animate's floating panel and repeated Tree expansion and scroll restoration. Focused native cases separately cover the other constraint configurations, empty and stale contexts, context-menu rules and pinned external ownership.

Reproduce with `ctest --preset mac-arm64-editor-release -R '^editor.gpu-mode-integration$' -V`. The fixture uses Qt-delivered events and Dawn Metal. Windows x64, Direct3D 12, physical keyboard, mouse and trackpad use, physical scanout and historical reference editor 4.3.00 parity remain unverified. Audio and unsupported reference controls have no verification claim.

### Regression results and open gate

All five headless configurations passed 60/60 each. Desktop Debug passed 79/79. Release initially passed 78/79, then passed eight focused attachment reruns and a full 79/79 rerun. ASan/UBSan initially passed 78/79. The combined mode-aware test itself passed in Debug, Release and ASan/UBSan.

The initial Release failure occurred in the existing red-front draw-order, capture and history assertion. The initial sanitizer failure occurred in the existing pinned external artwork capture and history sequence, which also failed intermittently during the Tree checkpoint. A focused sanitizer repeat and the full sanitizer rerun failed in the existing missing-mapping capture and history assertion. The failures were workflow assertions without a reported sanitizer violation. The exact failing condition and common cause remain unresolved. The attachment assertions and deadlines were preserved.

See [package timing](PERFORMANCE_BASELINE.md#phase-07-mode-aware-package-integration) for CPU and Qt timing, Metal drawable cadence and the slower Inspector refresh observed against its earlier baseline.

### Attachment capture reliability follow-up

Opt-in capture tracing reproduced the missing-mapping failure on the sixth sanitizer run. The viewport was unexposed at request and draw time after modal dismissal. The trace never reached frame handoff, GPU submission, mapping or PNG publication, and the test deadline expired without a callback. Earlier captures in the same process succeeded. This identifies a test-harness frame-readiness failure for the traced occurrence. It does not establish the cause of every historical capture failure.

The attachment fixture now raises and activates its host window when the viewport is unexposed and waits for the native presented-frame callback before issuing the readback. Frame readiness and readback share the original five-second deadline. The framebuffer color thresholds remain intact. `DYNAMO_TRACE_CAPTURE=1` correlates request and revision, exposure, physical dimensions, submission, map status and range validation, and PNG publication. Rendering and sanitizer settings are unchanged.

After the fix, the attachment fixture passed 8/8 Debug, 8/8 Release and 10/10 traced ASan/UBSan repetitions. All five headless configurations passed 60/60 each. Desktop Debug, Release and ASan/UBSan passed 79/79 each, including the native integration and cold restart fixtures. No sanitizer violations were reported. This establishes observed stability for the tested gate. Issues #276 and #222 are Done / PASS within macOS ARM64 scope. Phase 07 remains 13 PASS, 25 PARTIAL and 2 NOT VERIFIED.

## Criterion 13 shared-rig authoring checkpoint

The Inspector shows master rig revision and linked-character count, or the linked rig identity, revision and sparse override counts. Character Artwork edits attachment translation independently of the image override and preserves the stored linear transform. Inherit Attachment Transform clears only the transform override. The dialog submits through the existing guarded rig form. Project format v6 remains unchanged.

The focused native attachment fixture verifies a combined linked image and offset edit, atomic undo and redo, and separate Metal captures for the edited and inherited appearances. The existing shared-rig smoke covers linked pose isolation and the pinned external Inspector. All five headless configurations passed 60/60 each.

Criterion 13 remains PARTIAL. The Inspector scope label is available during selection, and coverage of scope feedback at every shared edit entry point is pending. Integrated authoring of character-specific mesh assignments, a complete four-character authoring and restart workflow, and a matched shared-versus-duplicated memory measurement remain open. External dependency workflows retain their separate Criterion 14 status. Windows x64, Direct3D 12, physical input, scanout and historical reference editor parity remain unverified.

The full Release desktop suite passed 79/79. The initial Debug desktop suite passed 78/79. The attachment test reached frame readiness but its blue-skin readback did not deliver a callback before the original deadline. This differs from the earlier unexposed-before-submission trace and remains under investigation.


### Embedded linked-character mesh assignment

The Setup Character menu can assign an existing same-slot mesh to the selected embedded linked character. The guarded form creates a non-fallback skin variant and switches the character in one transaction. A focused native Debug attachment test checked the unchanged master skin and peer record, preservation of the character override data, undo/redo and the Metal-rendered replacement. The first focused attempt used an obsolete slot label in the test driver and failed before assignment. The corrected driver passed.

The matched shared and duplicated compiled-rig memory results are in [Performance baseline](PERFORMANCE_BASELINE.md#matched-compiled-rig-memory). The remaining Criterion 13 gaps are full pre-commit scope coverage across master editing surfaces, the integrated four-character authoring and cold-restart fixture, and diagnosis of the recurring blue-skin capture failure. Earlier Debug traces recorded both a missing readback callback after readiness and an unexposed viewport before readiness. A passing focused run does not establish the cause of either occurrence. Criterion 13 remains Testing / PARTIAL.

| Criterion 13 workflow | Checkpoint evidence |
| --- | --- |
| Create master rigs and linked characters | Existing rig and shared-rig fixtures exercise the underlying workflows. The integrated four-character authoring sequence remains open. |
| Assign per-character artwork, attachment offsets and meshes | Native attachment fixture checks artwork isolation, independent offset inheritance and the embedded same-slot mesh variant. A full linked mesh save/reopen sequence remains open. |
| Edit proportions and sparse weights, then reset to inherited | Existing shared-rig and mesh fixtures cover separate ownership paths. Integrated verification with the same four characters remains open. |
| Inspect rig revisions and distinguish master, inherited and override scope | Inspector reads revision and ownership. The mesh assignment form names the target character. Pre-commit feedback across all master edit surfaces remains open. |
| Link and refresh external rigs, reject incompatible revisions and preserve the source | Existing external Inspector and core validation coverage remain in place. External dependency acceptance is tracked separately under Criterion 14. |
| Duplicate rigs, make characters unique and keep poses independent | Existing shared-rig coverage verifies individual operations. The complete combined native authoring sequence and cold restart remain open. |

The continuation matrix passed 60/60 in each headless configuration (ARM64 Debug, Release, RelWithDebInfo and ASan/UBSan, plus x64 Debug under Rosetta) and 79/79 in each native ARM64 desktop configuration (Debug, Release and ASan/UBSan). The attachment and shared-rig Metal tests passed in each desktop suite. Phase 07 remains 13 PASS, 25 PARTIAL and 2 NOT VERIFIED.

Five consecutive traced Debug runs passed both the attachment and shared-rig Metal tests. The blue-skin capture completed in those runs. No capture code, timeouts or pixel thresholds changed in this increment.

The existing shared-rig demo was opened from its relocated project in four separate native Release launches. Beacon, Ember, Twilight and Surveyor each produced a distinct Metal framebuffer and exited cleanly. This verifies the four existing appearances on fresh launches. The demo captures do not exercise the integrated four-character mesh, sparse weight, animation and persistence authoring sequence.

### Four-character fixture and capture diagnostics

The native attachment fixture now creates Beacon, Ember, Twilight and Surveyor in one document. It exercises alternate skin resolution, a distinct proportion and offset record, linked artwork isolation, and embedded mesh assignment. It checks that switching to another character with the mesh dialog open rejects the edit, then verifies assignment, undo and redo, peer records, existing attachment animation, persistent IDs, byte-identical resave and a Metal capture of the assigned mesh after reopen.

| Shared edit surface | Scope audit |
| --- | --- |
| Tree | Single-selection menus identify the master rig or linked character. Multi-selection and drag/drop pre-commit scope remain open. |
| Inspector and numeric drags | Current selection shows revision and ownership. Property commits already check session, revision, mode, selection and character. Consistent scope disclosure for all shared fields and multi-object drags remains open. |
| Rig and attachment dialogs | Guarded forms identify the edit target and check owner context before mutation. Separate constraint, draw-order and mesh-specific dialogs still require review for consistent scope disclosure. |
| Viewport transforms and authoring | A preview-character change cancels active viewport input before changing owners. Precise shared scope feedback during gestures remains open. |
| Mesh and weights | Existing weight commits distinguish character-local edits from master edits. Complete scope feedback and integrated sparse weight editing and reset for the four-character fixture remain open. |

Capture tracing now distinguishes the readiness wait, Qt lifecycle and exposure, Dawn submission, map completion, PNG publication and delivery of the Qt completion callback. The bounded frame-readiness wait and pixel thresholds are unchanged. If a capture stalls before readiness, inspect host activation and exposure events. If it stalls after the frame is offered, find the last event with that request ID to distinguish submission, mapping, publication or delivery.

Criterion 13 remains Testing / PARTIAL. The fixture does not yet exercise sparse weight editing, master edit propagation, independent animated poses and cold restart as one integrated authoring sequence. The standalone workspace restart gate retains its existing scope.

During development the stale-dialog test first failed because switching the preview clears selection, so the fixture now reselects the original character before opening a fresh form. A separate diagnostic run exposed a stale test reference after project reopen. The trace now reads the current document from the viewport. The corrected focused run verified 17 Metal captures. The first full Debug run then reproduced a capture timeout on the normal-blending frame after readiness, with no completion callback delivered. That run finished 78/79. The failure remains part of the gate evidence even if traced reruns pass.

In the traced Debug runs, the blue-skin request completed through PNG publication and callback delivery. One observed loss of exposure happened after publication and before Qt completion delivery, with delivery still succeeding. This separates a late exposure event from the earlier failure that stalled before frame readiness. The normal-blending failure in the untraced full run cannot yet be attributed to Dawn mapping or Qt callback delivery.

The first full ASan/UBSan run reproduced the other boundary on the replacement-undo frame. The viewport stayed unexposed while waiting for the presented frame, and the test stopped before requesting GPU readback. The timeout produced no sanitizer diagnostic. The full Release run passed 79/79 and all five headless configurations passed 60/60 each.

The first full Debug and ASan/UBSan runs each finished 78/79. The shared-rig and workspace restart tests passed in all three full configurations. Three traced repetitions per desktop configuration passed both focused tests, including blue-skin capture and callback delivery. The passing repetitions establish the observed result only. Capture reliability remains an open acceptance blocker.

The traced full Debug rerun observed blue-skin readiness start with the host inactive and viewport unexposed. Exposure returned, a frame became ready after 159 ms, and request 3 completed submission, mapping, PNG publication and callback delivery. This establishes a recovery for that observation. It does not explain the earlier readiness timeout or the missing post-readiness callback.

The traced full Debug rerun passed 79/79. Criterion 13 remains PARTIAL and the Phase 07 tally remains 13 PASS, 25 PARTIAL and 2 NOT VERIFIED. The matched compiled-rig memory workload and the Inspector performance record are unchanged.

### Criterion 13 functional and reliability gates

**Gate A scope coverage.** Multi-selection Tree menus show each selected master once. The Setup Inspector and viewport status bar show the edit scope computed from the current selection and editing context. Draw-order, constraint and mesh/weight dialogs display their owner before edits. Draw-order and constraint submissions check current mode and selection, and the mesh editor checks the captured session, selection, preview character and animation context. Tree drag/drop and all gesture-specific scope cases still need direct coverage.

The shared-project fixture now uses the Character Weights dialog to assign a single vertex to an alternate bone and to reset the character to inherited weights. The fixture checks exactly one sparse override, unchanged master geometry and unchanged peer records, reset undo/redo, and persistence of the restored weight override. A master bone translation moves the evaluated tip by the same amount in all four compatible characters, preserving Surveyor's longer tip and peer override records. The same saved clip evaluates at four different times against those linked characters, then returns Beacon to its initial pose without writing project history. The final save/reopen checks stable records and Metal appearance.

**Gate B tracing.** The native fixture now reserves a request ID before readiness. Lifecycle, readiness, submission, mapping, publication, callback delivery and the final decoded-PNG color assertion can be correlated by that ID. Pixel validation still checks the published PNG. Timing and capture behavior remain unchanged. A passing request sequence does not establish a fix for earlier failures.

The exact saved fixture reopened in a fresh process and rendered Ember's assigned mesh on Metal. The first workspace restore attempt reached the scroll assertion, but the fixture had too few rows to scroll. A second cold restart used the same document with 64 invisible test bones added through the Command API. Original authored records matched by ID. Both custom layouts, floating panels and Tree state restored. The opt-in evidence bundle was rebuilt and passed a focused attachment run and project validation with zero missing assets.

All five headless configurations passed 60/60. Three traced attachment/shared-rig pairs passed in each of Debug, Release and ASan/UBSan. All three traced desktop suites passed 79/79, including their existing cold-restart test. The new runs produced no capture timeout. Earlier pre-readiness and post-readiness timeouts remain unresolved. The last request event now identifies the boundary if either recurs. No capture timing or renderer behavior changed.

Both gates remain PARTIAL. Gate A still needs direct verification of scope at Tree drag/drop, keyboard draw-order and individual viewport gesture entry points. Gate B has passing repetition evidence and no verified fix for the historical failures. Criterion 14 and the Phase 07 tally are unchanged.

### Criterion 13 native input scope and capture follow-up

| Input surface | Evidence and limits |
| --- | --- |
| Tree drag/drop | The native drag image shows the captured source scope. Selection, session, revision, preview character and Setup mode are checked before placement. The workspace fixture changes selection during a staged group move and verifies atomic rejection. Separate Quartz runs exercise actual window-system drags. |
| Keyboard draw order | The native attachment fixture sends the existing Equals and Minus bindings through the input router. It checks the displayed rig name, grouped order in one revision, undo/redo, changed Metal painter order, and unchanged shared order in linked preview. The keyboard operation commits immediately and has no separate draft to cancel. |
| Translate, rotate, scale and shear | The native input fixture exercises actual pointer events and authoritative transforms. Scope text at each individual gesture and character/mode interruption across the full set still need direct assertions. |
| Bone creation | The workspace fixture verifies the native Create drag, Escape and mode-switch cancellation. Per-gesture affected-character feedback still needs a dedicated assertion. |
| Mesh geometry and weight editing | The native mesh fixture exercises painting and geometry gestures and the four-character fixture verifies sparse weight ownership. Gesture-time scope and cancellation for each master and linked path remain open. |

During fixture development the shortcut hit testing while the previous modal editor retained protected text focus. The focused native attachment test passed after moving focus out of the text editor. Shortcut bindings and protected-input routing are unchanged.

The first Quartz single-item onto case made no edit. Grouped reparenting, same-rig cross-parent insertion and invalid-target rejection passed. The first attempt remains in the evidence.

Debug focused repetition 3 reproduced the pre-readiness timeout on request 5, replacement undo. The host and viewport were active and exposed when the wait started. Qt then reported exposure loss while the viewport remained active. The request never reached frame readiness or GPU submission. The harness previously requested activation only when exposure was already absent at entry. The targeted change requests activation once when Qt reports exposure loss during the existing readiness wait. The deadline, rendering, readback and pixel assertions remain unchanged. This change addresses the observed transition in the test harness. The historical post-readiness failure still requires independent evidence.

The single-item Quartz onto rerun passed with world-transform preservation and undo/redo. The original unsuccessful drop remains distinct from capture reliability. Before the readiness change, the five headless suites passed 60/60 each, all three traced desktop suites passed 79/79, and eight of nine focused attachment/shared-rig pairs passed. The shared-rig test passed in the pair with the pre-readiness timeout.

After the readiness change, all nine focused pairs passed and all 204 attachment capture pixel assertions passed across the focused and full runs. None of those requests needed the added exposure-loss activation. The recurrence evidence supports the targeted recovery path, while the runs establish observed stability without verifying a recovery from another occurrence. Neither a missing map callback nor a missing Qt delivery was observed. Gate B remains PARTIAL. Gate A remains PARTIAL pending linked-root and cross-master drag coverage and gesture-time scope assertions. Phase 07 and Criterion 14 retain their existing status.

The final native Debug, Release and ASan/UBSan suites passed 79/79 each. The five headless configurations passed 60/60 each. No test cases were added or removed. The matched shared-rig memory and Inspector refresh measurements were preserved.

### Criterion 13 native capture lifecycle

The native attachment fixture hides the viewport after the readiness wait begins and restores visibility when the detected exposure loss calls the activation handler. In the focused Debug run, request 5 retained its ID through one activation request, actual Metal frame readiness, submission, mapping, PNG publication, callback delivery and the existing green-pixel assertion. This deterministically exercises the viewport transition. The fixture explicitly restores visibility, so it does not establish why the historical modal path lost exposure.

The fixture queues request 6 after request 5 is submitted and before request 5 maps. Both deliveries are required inside the original five-second deadline. At frame handoff, the completion now moves into the same closure as the path and request ID. Previously, a queued request could replace the shared completion slot before the first readback used it. Both mapped results were published and delivered in order in the focused Debug run. The historical post-readiness stall still has no attributed cause. The native hidden-pixel regression separately exercises pending readback while the window is hidden. Pending teardown has no new dedicated assertion in this checkpoint.

Gate A remains partial pending the remaining gesture-time and interrupted drag assertions. The previous Quartz single-item failure and successful rerun remain separate evidence.

Two early Debug repetitions exposed a separate queued-path stall. Request 5 completed mapping, publication and delivery. Request 6 was recorded as queued and never reached frame handoff. The viewport checked for handoff before the renderer processed request 5's callback, then stopped scheduling frames once the renderer's pending flag cleared. The presented-frame condition now also checks the viewport's queued capture path. The corrected focused run delivered both requests. This diagnosis applies to the reproduced overlap case.

The Quartz linked-root test moved a linked-character row with its source linkage and world transform intact. The first attempt made no edit. After scrolling the Tree to the target before handing coordinates to Quartz, the same scenario passed order, undo and redo checks. The cross-master scenario left the source record and revision unchanged. The verified native drag operations complement the existing same-master grouped and cross-parent cases. Direct assertions for the drag's target ownership label and for stale character, session and revision during Quartz input remain open. Translate, Rotate, Scale, Shear, Create Bone, Mesh Geometry and Weight Painting retain their native behavioral checks. Their gesture-time scope and interruption matrix remains incomplete.

One remaining ownership case is linked weight painting outside Pose mode. The stroke captures the linked character as its write owner. The shared scope label is currently selection-based, and the linked-character label is selected through the Pose-mode branch. The painting entry point needs a gesture-specific scope assertion before that case can pass.

The final five headless configurations passed 60/60 each. Native Debug, Release and ASan/UBSan passed 79/79 each, and the focused attachment/shared-rig pairs passed 3/3 in each configuration. All twelve traced attachment runs in those suites exercised exactly one activation and delivered both overlapping captures. The targeted run also passed the hidden-pixel readback test. Test counts, project format v6 and the Phase 07 tally remain unchanged. Gate A and Gate B remain PARTIAL.

### Criterion 13 weight ownership and capture teardown

The weight stroke captures its display scope from the same owner used to choose the write command. The native viewport fixture checks that scope after press and movement, uses a Qt Escape event to cancel, verifies an unchanged revision and owner record, and then verifies a committed stroke and atomic undo/redo. The mode integration fixture exercised Beacon's linked ownership outside Pose mode. Its first run later stopped at the outline playback assertion after reporting one sample. The earlier linked inheritance reset remains covered by the four-character fixture.

The capture teardown fixture opens an auxiliary Qt/Metal viewport. On its second presentation it confirms a pending readback and queues a second capture. It then destroys the viewport before either completion, confirms that both callback ownership tokens expired, and checks that no callback ran, no PNG was published and no further frame was presented. The original deadline and neighboring overlap and strict pixel checks remain in place. This is evidence of cancellation on window destruction, with no attribution of the older post-readiness timeout.

| Native ownership surface | Checkpoint |
| --- | --- |
| Tree move | The drag image shows the source and the status bar shows the target, including a rejected target. Quartz checks both labels when the native drag starts. Mid-drag character, document session and revision changes retain their guarded paths, with direct native interruption coverage still open. |
| Translate, Rotate, Scale and Shear | Existing native pointer and history checks remain in the matrix. The full gesture-time owner and interruption matrix remains open. |
| Create Bone | Existing native drag, Escape and mode-switch checks remain in the matrix. The affected-character label still needs a gesture-time assertion. |
| Mesh Geometry | Existing native manipulation and cancellation checks remain in the matrix. The gesture-time ownership matrix remains open. |
| Weight Painting | The captured owner is checked at press and movement. Native Escape checks transient cleanup, and commit and history checks cover the rig and linked paths. Inheritance reset evidence remains in the four-character workflow. |

Quartz confirmed both ownership labels for grouped same-master reparenting and cross-master rejection. The first linked-root attempt did not enter the drag callbacks. The linked-root rerun confirmed both labels, preserved linkage and world transform, and passed single-command undo/redo. The first-attempt evidence is retained.

Final native Debug, Release and ASan/UBSan passed 79/79 each, including the mode integration rerun. The five headless configurations passed 60/60 each. Three traced attachment/shared-rig pairs passed in each desktop configuration. Twelve traced attachment runs exercised pending teardown, exposure recovery and overlapping delivery. The historical post-readiness timeout did not recur. Both gates remain PARTIAL. Criterion 14, project format v6 and the Phase 07 tally remain unchanged.

### Criterion 13 native interruption and gesture scope

| Surface | Verified evidence | Remaining evidence |
| --- | --- | --- |
| Tree drag | Five Quartz drops reached the native commit callback. A character switch, selection change, revision change, source-master rename and stale session token each rejected the drop without an additional revision or undo/redo entry. The source record and world transform were preserved. | The session case invalidated the captured token at the real callback. Live document replacement and destination-master mutation during the drag were not exercised. |
| Translate, Rotate, Scale and Shear | Setup pointer events checked master scope at press and movement and verified Escape without changing revision or history. Translate also verified cancellation on character, mode and selection changes. The character-switch case preserved the master and both character records. | Linked Rotate, Scale and Shear and the broader interruption combinations remain open. |
| Create Bone | The native drag checked master scope at press and movement, Escape with unchanged history, mode-switch cancellation and commit undo/redo. | Additional stale document cases remain open. |
| Mesh Geometry | Vertex, edge, face and warp tests checked master scope at press and movement, native Escape with unchanged history and successful commit undo/redo. | The broader stale-context and owner-switch matrix remains open. |
| Weight Painting | Native integration verified linked ownership outside Pose mode and the existing Escape and history checks. The four-character fixture retains inheritance-reset evidence. | No new weight authoring behavior. |

The first targeted mode integration attempt stopped at the new transform check. The final focused interaction suite passed 3/3. All five headless configurations passed 60/60, and native Debug, Release and ASan/UBSan passed 79/79 each, including the cold restart tests. Each desktop configuration passed three focused attachment/shared-rig pairs. Exposure recovery, overlap and teardown remained covered. The historical post-readiness timeout did not recur and remains unattributed. Gate A and Gate B remain PARTIAL.

### Criterion 13 linked transforms and document lifetime

| Surface | Native evidence | Remaining evidence |
| --- | --- | --- |
| Linked Rotate, Scale and Shear | Qt pointer scope at press and movement, a single character-local override, exact undo and redo, Escape, and owner, mode and selection interruption. The master bone and peer character remained unchanged. | None for the tested Setup linked pose paths. |
| Create Bone | Switching the preview character during the active drag cancelled the staged edit. The fixture compared revision, undo/redo counts and the peer record. | Document replacement during the active gesture. |
| Mesh Geometry | Vertex, edge, face and warp gestures each cancelled on a preview-owner switch, preserving the authored object, both character records and history. The existing commit and history checks still ran. | Document replacement during each active gesture. |

The expanded focused Qt/Metal suite passed 3/3. Capture production code was unchanged. The original post-readiness timeout remains unattributed.

The Quartz destination mutation renamed the destination bone in the shared master's subtree at the native drop callback. The captured revision then rejected the drop, preserving the source record, world transform and history relative to the deliberate edit. This covers a stale destination within the same-master path. Cross-master rejection remains covered by the earlier native test. The first active-document replacement attempt stopped before drag delivery because the fixture had no save path. That attempt is excluded from rejection evidence.

The corrected Quartz rerun reopened a saved copy of the active document inside the native drop callback. The new editor session kept the serialized stable IDs, and the original drop was rejected with the source record, world transform, replacement revision and history unchanged. Earlier stale-context evidence is retained.

All five headless configurations passed 60/60. Native Debug, Release and ASan/UBSan passed 79/79 each, including native integration and cold restart. Each desktop configuration passed all three focused attachment/shared-rig pairs. The final save-path correction affected the opt-in Quartz reopen test only, which was rebuilt and run in Debug. Deterministic exposure recovery, overlapping delivery and pending teardown retained direct evidence. The historical post-readiness timeout did not recur. Gate A remains PARTIAL for document replacement during Create Bone and mesh gestures. Gate B remains PARTIAL because the older timeout remains unattributed and no acceptance decision has made that uncertainty non-blocking.

### Criterion 13 document replacement and acceptance review

The cold-restart integration opens the persisted project, then exercises Create Bone and vertex, edge, face and warp gestures separately. Each starts through native Qt pointer input and checks the master scope. The fixture reopens the saved project while the press is active, checks a new editor session, delivers the stale move and release, and compares every authored record, traversal ID, revision and undo/redo count. It checks that no active gesture, ownership label or mesh preview survives. A new gesture starts afterward and is cancelled without an edit. Existing owner-switch, mode-switch and command-history tests remain in the native writer path.

The first focused attempts stopped before Create Bone started because the cold launch initially previewed a linked character and then had focus outside the viewport shortcut path. The corrected fixture clears the linked preview and activates the viewport, using the same native setup as the existing writer fixture. The focused native rerun passed all five replacement cases.

| Section 17 authoring requirement | Evidence level and limits |
| --- | --- |
| Create a master and linked characters, inspect revisions, and distinguish shared and local ownership | Native rig, Inspector and four-character fixtures cover creation, preview switching, rig revision and ownership. The native scope matrix covers Tree, Inspector and the viewport edit paths tested here. |
| Assign artwork and meshes, edit proportions and attachment offsets, edit sparse weights and reset inheritance | Native Qt/Metal authoring and four-character tests cover the embedded workflows. Mesh assignment uses an existing same-slot mesh attachment. An external mesh replacement interface is outside this workflow. |
| Preserve independent playback and appearance, compare linked characters | The four-character fixture checks distinct artwork, poses at different clip times, peer isolation, deterministic reopen and Metal output. The viewport compares characters by switching the active preview. |
| Link and refresh external rigs, protect the source, diagnose incompatible revisions and topology | Earlier native pinned-source and override evidence and command-level validation tests are retained. The broader external-edit acceptance remains independently tracked in Criterion 14. |
| Duplicate Rig and Make Unique | Command-level tests verify new or remapped identities, isolation and history, and the editor exposes both actions. Direct native menu-to-result verification for Duplicate Rig and embedded Make Unique remains open. |
| Cancel active gestures on document replacement | Direct native cold-restart checks passed for Create Bone, vertex, edge, face and warp. Existing tests cover linked transform and weight ownership. |

Gate A remains PARTIAL because Duplicate Rig and embedded Make Unique have command and UI-availability evidence but lack direct native authoring evidence in the acceptance record. The document-lifetime gap for the five gestures is closed.

The capture review distinguishes three verified current behaviors: the deliberate Qt exposure-loss recovery, the queued-request ownership and scheduling fix, and teardown with queued and in-flight work. The older post-readiness incident has no request trace that reaches GPU mapping or Qt delivery. Its residual risk is an unexplained loss of a capture after readiness under native window transitions. The recovery, overlap and teardown fixtures each exercise a defined transition. They do not establish behavior at the historical failing transition. Gate B remains PARTIAL. Capture behavior and the five-second deadline were not changed.

Quartz verified destination mutation and document reopening in Debug and Release. In the first reopen runs, the drop assertions passed and a later Inspector check failed because it expected additional records from the continuation of the original fixture. The opt-in reopen scenario now ends at its own assertion boundary. Both corrected runs reached the callback and exited successfully. Quartz was exercised with synthetic macOS events. Physical input and a Quartz run under sanitizers were outside this matrix.

The five headless configurations passed 60/60 each. Native desktop Debug, Release and ASan/UBSan passed 79/79 each, with all five replacement cases and cold restart. Three traced attachment/shared-rig pairs passed in each desktop configuration. The opt-in Quartz isolation adjustment was built and rerun in Debug and Release after the full matrix. No capture timeout recurred. The existing memory baseline, Inspector performance evidence, Phase 07 tally and Criterion 14 status were preserved.

### Criterion 13 Duplicate Rig and Make Unique acceptance review

The four-character fixture exercises the Rig menu using Qt keyboard events and accepts the real name prompt. The prompt names the master and its four dependents for Duplicate Rig and names Ember for Make Unique. Unsupported bone selection disables both actions in the menu and rejects direct dispatch. Changing the selection after the Make Unique prompt opens leaves every record, the revision and both history counts unchanged.

| Section 17 requirement | Current evidence |
| --- | --- |
| Create and inspect master rigs and linked characters | Earlier native rig and Inspector workflows establish creation, selection, revision display and ownership. The four-character fixture retains Beacon, Ember, Twilight and Surveyor in the same project. |
| Assign artwork and mesh variants, edit proportions and attachment offsets, author sparse weights and reset inheritance | The native four-character fixture covers these embedded workflows. Mesh variants use a supported attachment in the same slot. |
| Explain shared and local scope before edits | Native prompts, Inspector, Tree and viewport evidence cover the verified authoring paths, including the affected master and dependent count or captured character owner. |
| Compare characters and preserve independent appearance and playback | The fixture switches the active preview, checks distinct artwork and evaluated poses at different animation ticks, and verifies peer isolation. |
| Duplicate Rig | The menu creates another skeleton with fresh persistent IDs, the same hierarchy and artwork references, and remapped mesh and constraint references. Editing and reordering duplicate bones preserves all original records. Undo removes the duplicate and redo restores its IDs. |
| Embedded Make Unique | Ember retains its character ID and receives its own embedded rig. Its proportion, artwork and offset, mesh assignment, effective sparse weights and evaluated setup pose survive conversion. The Inspector identifies the new master. An edit to the original master moves Beacon and leaves Ember's pose unchanged. Undo restores Ember's original link and redo restores the same independent rig. |
| Persist and reopen | The fixture saves both results in one v6 project, reloads every authored record with its original ID, and verifies a byte-identical resave. Metal framebuffer assertions verify Ember's appearance before and after reopen. |
| Link and refresh external rigs, preserve source and diagnose incompatible revisions or topology | Native pinned-source Inspector, capture and isolation tests and command-level refresh, compatibility and topology checks remain valid. The Link Character dialog selects an embedded master. The editor has a Refresh External Rig action for an existing pin, but direct native external link creation and menu-to-result refresh evidence remain open. External project authoring and broader diagnostics remain tracked in Criterion 14. |

The first Debug attempt reached the strict pixel assertion for the reopened linked mesh, then crashed in the new test because it used a project reference obtained before document replacement. The next attempt reached the same capture assertion, then timed out in the new modal interaction. A native stack sample located the wait in the rig name dialog. The corrected fixture takes a new reference after reopen and services the dialog when it becomes visible. Both failures occurred after PNG publication, callback delivery and pixel validation. Neither is a reproduced Metal capture timeout.

Run the native pair with `DYNAMO_TRACE_CAPTURE=1 ctest --test-dir <desktop-build> -R '^editor\.(attachment-authoring|gpu-shared-rig-smoke)$' -V`. Set `DYNAMO_ATTACHMENT_EVIDENCE` to an empty output directory to keep the PNGs and v6 fixture. For a separate process, open `project/Independent Rigs.dynamo` with `--character Ember --capture <output.png>`.

**Gate A — PARTIAL.** Both embedded Rig-menu workflows pass. Direct native external link creation and refresh remain open against Section 17. The existing CLI and command validation and the pinned-source native Inspector tests establish narrower coverage. Criterion 14 remains independent and retains its existing status.

**Gate B — PASS for current macOS ARM64 capture requirements.** The request-correlated fixture deliberately loses exposure before readiness and recovers with one activation. It verifies overlapping requests through submission, mapping, PNG publication, Qt callback delivery and pixel validation. The teardown fixture cancels queued and pending readback ownership when the viewport is destroyed. The new unique-rig captures add strict before- and after-reopen framebuffer checks. These are direct tests of current behavior. The historical post-readiness timeout remains unattributed. A rare stall under another native window transition remains possible. This residual risk is non-blocking for Criterion 13 capture acceptance because the current required lifecycle and rendering behaviors have direct evidence in Debug, Release and ASan/UBSan. The original timeout has no verified fix. Capture code, the five-second deadline and pixel thresholds are unchanged.

**Criterion 13 — Testing / PARTIAL.** The Phase 07 tally remains 13 PASS, 25 PARTIAL and 2 NOT VERIFIED. Windows x64, Direct3D 12, physical input, physical scanout and historical reference editor parity remain unverified.

The five headless configurations passed 60/60 each: macOS ARM64 Debug, Release, RelWithDebInfo and ASan/UBSan, plus macOS x64 Debug. The three macOS ARM64 desktop configurations passed 79/79 each on their first full runs, including native mode integration and workspace cold restart. Each desktop configuration passed three focused attachment and shared-rig repetitions. An additional Debug run with evidence output enabled passed 79/79. A fresh process in each desktop configuration opened the same saved v6 project and delivered a Metal PNG with 380,972 blue pixels under the fixture's color threshold. The project file hash was identical before and after the three launches.

### Criterion 13 external link and refresh

| Section 17 requirement | Evidence |
| --- | --- |
| Create and inspect masters and linked characters, compare appearance and playback | The native four-character workflow checks master and character ownership, revision display, independent clip evaluation and Metal appearance. |
| Author artwork, mesh assignments, proportions, offsets and sparse weights; reset inheritance | The embedded native workflow verifies distinct artwork and same-slot mesh assignments, numeric and pointer authoring, peer isolation and weight inheritance reset. |
| Explain affected scope and preserve transaction history | Tree, Inspector, dialogs and viewport use the previously verified ownership feedback. Setup exposes external link creation only for a saved consumer and refresh only for one selected pinned character. |
| Duplicate Rig and embedded Make Unique | The retained native Rig-menu fixture checks independent rig identities, materialized overrides, deterministic v6 reopen and Metal output. |
| Link an external master | Native Qt events activate the Rig menu and operate the source form. Missing and self-referencing projects leave Apply disabled. The accepted form shows the read-only source document identity and revision, selects the artwork master and creates a linked Tree record. The Inspector shows the pinned rig. Undo and redo remove and restore both the asset registration and the character using stable IDs. The headless fixture checks stale-pin rejection, reuse of an existing registration and direct authoring of a parent-relative path. |
| Refresh an external master | The native menu action advances the selected pin to a saved compatible revision and displays the accepted revision in the Inspector. The source bone's translation reaches the evaluated viewport pose while the character's sparse length and artwork remain intact. Before refresh, two external characters resolve distinct poses. Refresh leaves the peer record untouched. Undo and redo restore the corresponding pin records as one history entry. |
| Reject incompatible revisions and preserve the source | The native menu rejects a different document identity at the registered path with a visible diagnostic. The prior character record, revision and history survive. Existing headless coverage rejects a topology-changing revision with stale sparse weights. Source-file byte checks cover link, refresh, rejection and portable reopening. |
| Preserve references and deterministic persistence | Save As rebases the path relative to the new consuming project directory. Reopen preserves the character and accepted pin, resave is byte-identical, and Metal verifies the character's local artwork. |

The earlier Duplicate Rig and Make Unique checkpoint remains historical evidence. Criterion 13 covers creation and refresh of a pinned external character. Broader external mesh and override tooling, conflict-resolution UI and advanced revision diagnostics remain Criterion 14. A pin restored with undo requires that revision at the registered source path. Undo does not rewrite the external file or archive old source revisions.

The first native build of the extended fixture stopped on a shadowed local variable. Renaming it fixed compilation. Both the first runnable focused fixture and the expanded focused fixture passed; see the full regression results below.

The project format remains v6-capable with its existing minimum-required-version encoding. The small portable external consumer uses the v3 pin representation. The retained Duplicate Rig and embedded Make Unique fixture continues to exercise a v6 document.

**Gate A — PASS in the verified macOS ARM64 scope.** Integrated external link and refresh complete the applicable Section 17 workflows alongside the retained embedded, ownership and persistence evidence. The native incompatible case exercises a replaced source identity. The headless topology case retains its separate evidence.

Reproduce the native test with `ctest --preset mac-arm64-editor-debug -R '^editor.attachment-authoring$' -V`. Set `DYNAMO_TRACE_CAPTURE=1` and set `DYNAMO_ATTACHMENT_EVIDENCE` to an empty directory to keep the relocated project and framebuffer captures. For a cold-process check, launch the editor with `--project <evidence>/external/portable/ArtworkOwner.dynamo --character "Pinned artwork character" --capture <output.png>`.

**Gate B — PASS for current macOS ARM64 capture requirements.** The repeated traces cover deterministic exposure recovery, overlapping delivery, strict framebuffer validation and cancellation during pending readback teardown. The historical post-readiness timeout remains unattributed and the earlier non-blocking residual-risk decision still applies. The capture implementation, five-second deadline and pixel assertions are unchanged.

The first complete runs passed **60/60** each for headless macOS ARM64 Debug, Release, RelWithDebInfo and ASan/UBSan, and x64 Debug. Desktop macOS ARM64 Debug, Release and ASan/UBSan passed **79/79** each, including native authoring and workspace restart. Each desktop configuration passed three attachment/shared-rig repetitions. The relocated external consumer opened in a fresh process in all three configurations and each Metal capture contained 761,912 pixels meeting the strict blue threshold. The fixture consumer and external source hashes remained identical across all three launches.

**Criterion 13 — Done / PASS** within macOS ARM64 scope. Phase 07 advances to **14 PASS, 24 PARTIAL, 2 NOT VERIFIED**. Criterion 14 is unchanged. Windows x64, Direct3D 12, physical input and display scanout, and historical reference editor parity remain unverified.

### Criterion 14 external rig ownership and overrides

Criterion 13 already verified native link creation, basic compatible refresh, foreign-source identity rejection, safe source reads and portable Save As. The Phase 06 external weights fixture retains its evidence for numeric edits, viewport paint, inheritance reset and topology validation. The Phase 07 constraint fixture retains the external mix Inspector workflow.

| Requirement | Evidence added or retained |
| --- | --- |
| Source ownership and revision | The native fixture observes the external character Tree type and registered source tooltip, the Inspector's source document identity, and the accepted revision after refresh. The Tree context menu and Rig menu reuse the same registered actions. |
| Sparse overrides and inheritance | Native forms select a bone from the external master and display source values. Length and translation produce character-local results. Reset, undo and redo restore exact character records. Earlier native artwork, constraint and weight authoring regressions remain in the matrix. |
| Compatible refresh and conflict rejection | The earlier compatible refresh now retains local artwork, bone setup and a sparse weight record. Native refresh rejects both a different document identity and a same-document source topology change. The topology diagnostic identifies the candidate and pinned revisions and states that the pin and overrides were retained. The tests compare records, peer state, revision, history and source bytes. |
| Stale source and stale session | In one native dialog, the fixture advances the source file while the override editor is open. The form rejects the stale pin. In another, it reopens the consumer while the form is open. The rejected submission leaves the replacement session with clean history and unchanged records. |
| Independent playback and appearance | Native Rig-menu preview opens the pinned clip for two characters at different playhead positions, verifies their distinct evaluated tips, and observes timer-driven playback without changing either character or the consumer's revision. Existing Metal artwork assertions cover the external character before and after refresh and portable reopen. |
| Persistence and source immutability | The consumer survives portable Save As and a byte-identical resave. The test compares source bytes across edit, refresh, rejection and reopen. Generated external assets remain external. Undo restores a pin, and resolving that pin still requires the corresponding revision at the source path. |

The workflow authorizes character-local overrides and read-only playback. Creating external-only skin mappings or editing the pinned master remains outside this workflow. The broader project format is unchanged.

All five headless configurations passed 60/60 each, including ARM64 ASan/UBSan and x64 Debug. The final native ARM64 desktop Debug, Release and ASan/UBSan configurations passed 79/79 each. Three focused attachment and shared-rig pairs passed in each configuration during development. No first-attempt test failure was recorded. Each fresh process rendered the relocated external character through Metal with 761,912 pixels meeting the strict blue threshold. Source and consumer hashes remained identical across launches.

Criterion 14 is **Done / PASS** within macOS ARM64 scope. Phase 07 advances to **15 PASS, 23 PARTIAL, 2 NOT VERIFIED**. Professional coverage item PRO-084 is verified separately. Windows x64, Direct3D 12, physical input and historical reference editor parity remain unverified.

### Criterion 15 main viewport topology and UV checkpoint

The existing main viewport still handles evaluated vertex, edge and face picking, direct drags and transient deformation. Setup now exposes insertion, face creation, deletion, edge split and flip, ordered-boundary triangulation and numeric UV editing through registered actions on the active textured mesh. The Mesh Editing toolbar exposes element modes, Split Edge and UV. The Tree mesh context menu reuses the action definitions. Vertex selection shows the vertex number and UV in the status bar. Topology changes clear element selection. External pinned geometry remains read-only and Animate retains the existing deformation authoring paths.

The extended native fixture selects a vertex through Qt pointer input and exercises the UV form, cancellation, stable identity, unchanged topology and exact undo/redo. The fixture also exercises vertex insertion and checks retained prior vertex records, stable redo and cleared selection. These tests extend the existing Metal and CPU fallback viewport workflows.

Criterion 15 remains **Testing / PARTIAL**. The checkpoint still requires direct native operation-by-operation evidence for face creation and deletion, edge split and flip, ordered triangulation, and conversion from a region in the production mesh workspace. The wider coverage audit still tracks hull generation and tracing, image resize and attachment-local UV behavior. Professional coverage classifications remain unchanged.

The five headless configurations passed 60/60 each. The corrected desktop Debug, Release and ASan/UBSan suites passed 79/79 each. Initial Debug and Release mesh tests expected insertion to succeed despite linked sparse weight overrides. The validator rejected it. The revised fixture checks that rejection and a separate editable fixture exercises successful insertion. The initial sanitizer run also recorded an outline capture waiting for exposure before submission. The final sanitizer suite passed with the same capture implementation.

In the editable fixture, both Metal and CPU fallback captured the selected vertex before the numeric UV edit and after commit. Each before/after pair differed by 2,203 pixels. The two post-edit framebuffers matched exactly. This pixel evidence applies to that fixture. Windows x64, Direct3D 12, physical input and historical reference editor parity remain unverified.

### Criterion 15 native topology and ownership verification

The native fixture selects evaluated vertices, edges and faces through Qt pointer events and triggers registered Qt menu actions in the textured main viewport. Native dialog controls accept or cancel the topology operation. The standalone rig and embedded Beacon character run the same region conversion and topology sequence. The embedded case also runs through CPU deformation fallback. Pinned external characters deny topology and UV authoring. The fixture checks that the external source and consumer files retain their exact hashes.

| Operation | Native evidence |
| --- | --- |
| Region to mesh | A visible region produces a four-vertex, two-face mesh. The source region survives. Undo removes the generated mesh and redo restores the same persistent record. |
| Edge flip | The selected shared diagonal flips. Vertex records and stable face IDs are retained. |
| Edge split | The selected interior edge produces four triangles. The new midpoint retains interpolated UVs and normalized bind influences. Existing vertex records remain unchanged. |
| Face deletion and creation | Native face picking and confirmation delete one face. Additive vertex picking creates a replacement with a new stable face ID. The unaffected face retains its record. |
| Vertex deletion | A native vertex selection and menu confirmation remove the stable vertex and its incident triangles. The other vertex records retain their IDs, UVs and weights. Undo restores the triangulated record exactly. |
| Boundary triangulation | A valid ordered boundary rebuilds the two faces. A self-intersecting boundary is rejected. Cancelling the dialog, changing selection while it is open and attempting the action in Animate preserve the document. |
| History and persistence | Successful topology changes commit one undo step and round-trip exactly through undo and redo. A staged triangulation cannot write into a reopened document. The reopened record, revision, empty history and byte-for-byte repeat serialization are checked. |

Retargeting the active element tool after selecting away from its mesh now reactivates it. Selecting the same tool again on the same attachment still toggles it off. The new fixture exercises reactivation after stale selection without any change to command or mesh mathematics.

The Apple M4 Pro framebuffer comparison used nine matched frames at 1700 × 1066, from the original region through saved-project reopen. Each Metal deformation frame matched its CPU deformation fallback counterpart exactly. The CPU fallback still presents through Metal. The face deletion and recreation frames differ by 10,412 pixels, including the change in active element overlays. These results apply to the tested fixture and do not replace deformation accuracy tests.

The previous linked sparse-weight topology rejection, FFD dependency rejection, nonlinear previews, numeric UV editing and vertex insertion remain separate regression evidence. This increment does not establish topology migration across sparse-weight topology revisions or direct editing of pinned geometry. Pinned topology is read-only by design. Broader external override authoring belongs to Criterion 14.

**Testing / PARTIAL.** Section 18 still needs complete native evidence for the invalid-geometry and setup-versus-deformed overlays. Existing invalid edits report a diagnostic and retain valid geometry. Existing picking and preview use evaluated geometry. The native interruption coverage here includes stale selection, document replacement, dialog cancellation and Animate availability. Tool-switch and owner-switch interruption at each topology menu path remain open. PRO-038 retains PARTIAL pending native evidence for automatic topology generation beyond a user-supplied boundary. The professional registry also tracks automatic hull generation and image-outline tracing as PRO-039, and image replacement or resizing with preserved UV mapping and attachment-local UV behavior as PRO-040. These requirements remain mapped to Issue #194. Ordered-boundary triangulation is not alpha tracing. Numeric vertex UV edits apply to the mesh asset and do not establish attachment-local UV authoring. PRO-037 is Implemented / PASS within the verified macOS ARM64 scope. Its requirements for production topology editing, invalid edit rejection and UV preservation have direct evidence. The separate overlay and UV authoring requirements remain open. Professional coverage is 16 of 87 applicable requirements.

Reproduce the ownership and topology fixture with `ctest --preset mac-arm64-editor-debug -R '^editor.gpu-viewport-topology$' -V`. For framebuffer evidence run the generated deformation project with `--character Beacon --gpu-viewport-topology-smoke --capture-weight-editor <output-directory>/topology.png` through the native editor, then repeat with `--cpu-deformation` in a second directory. Windows x64, Direct3D 12, physical input and historical reference editor parity remain unverified.

An initial full Debug run recorded capture request 11 for Surveyor without PNG publication or callback delivery at 5.251 seconds. The last successful capture stage for that request is unknown because the run lacked request-level tracing. Three later tests in that run could not complete while the app executable was relinking. This is separate from the capture failure. The first fixture iterations also exposed an incorrect expectation about tool toggling and a dialog result that needed a button click. Capture code, deadlines and pixel assertions are unchanged.

The first complete sanitizer attempt reached the five-frame outline playback assertion after successful viewport editing. It observed four valid forward samples before the two-second observation deadline. The focused sanitizer run passed the same mesh test. This is an outline playback sampling failure, distinct from the attachment capture callback failure.

The traced Debug rerun exposed loss of active-window status after a mode change in the new fixture. Menu dispatch now retains the original editor window through Qt guarded ownership. That rerun also failed the existing attachment Tree character-filter assertion after capture 18 completed and passed pixel validation. No new capture failure was inferred from that assertion.

The five established headless configurations passed 60/60 each. The traced Debug confirmation and the Release suite passed 80/80 each, including the new topology case. The full ASan/UBSan suite passed 79/80 on its first attempt. The failed mesh case passed its focused rerun, and the traced full sanitizer confirmation passed 80/80. The final topology fixture also passed independently under Debug, Release and ASan/UBSan with tracing enabled. The website passed 21 tests and its production build. The Phase 07 tally remains 15 PASS, 23 PARTIAL and 2 NOT VERIFIED.

### Criterion 15 outline rebuild and geometry feedback

The Setup viewport and mesh Tree menu expose **Triangulate Mesh Outline**. It derives the boundary from authoritative mesh faces and uses the existing triangulation command after confirmation. Vertex records, UVs and weights remain intact. Existing triangulation validation rejects repeated, degenerate and self-intersecting boundaries. Automatic reconstruction requires one closed loop. Multiple loops, holes and disconnected parts report a diagnostic. Interior vertices remain in the mesh record but may become unreferenced by the rebuilt faces. This operation is distinct from image tracing.

The element tools highlight the hovered vertex, edge or face using the same picking logic as a click. Selection retains its existing highlight. An invalid operation marks the current selected elements and reports its diagnostic in the status bar. **Toggle Mesh Bind Geometry** displays a second wireframe from authored bind data over the evaluated mesh. The reference excludes animated pose, FFD, warp and character-local appearance offsets. It is an inspection overlay, so picking continues to use evaluated geometry.

A modal topology operation now records an authoring-context epoch. An intervening mode, tool, owner or object selection change invalidates the original operation even after the editor returns to the former mode or target. A Qt dialog taking focus does not advance the epoch. Document session, expected revision, topology revision, target and element selection checks remain in place. The topology fixture flips a diagonal, uses automatic reconstruction, verifies one-step undo/redo, and switches into Animate and back during an open dialog to verify atomic rejection.

Criterion 15 remains **Testing / PARTIAL**. The native acceptance matrix remains incomplete for transient attachment and owner changes across every applicable action, overlay consistency through playback and reopen, and invalid geometry without an active element selection. PRO-038 has partial evidence for rebuild from a single existing contour. PRO-039 still requires an authoring path from image alpha to persistent editable topology, including holes, disconnected components, configurable tracing and a transient preview. The renderer's attachment outlines are display geometry with no topology transaction. PRO-040 still requires an attachment-local UV representation, editing and persistence, plus image replacement and resize tests that cover transformed attachments and character ownership. Numeric vertex UV edits remain mesh-wide. PRO-037 remains Implemented / PASS. No professional coverage classifications or Phase 07 acceptance totals changed.

All five headless configurations passed 60/60. Traced macOS ARM64 desktop Debug, Release and ASan/UBSan each passed 80/80, including the extended native topology fixture. The website passed 21 tests and its production build. The Release fixture produced eleven matched Metal and CPU deformation fallback framebuffer pairs. Each pair matched pixel for pixel, including the bind overlay and automatic rebuild frames. An initial Debug capture failed waiting for viewport exposure before submission. A separate first iteration incorrectly invalidated deletion on modal focus changes. The explicit authoring-context events corrected that regression. The existing capture deadline and assertions were preserved.

### Criterion 15 image-alpha generation checkpoint

Setup now offers **Trace Image Alpha** and **Generate Image Hull** for a visible, textured local region. Both read the decoded source used by the viewport and show a transient textured wireframe before the author approves. The alpha threshold and samples per axis are adjustable. Trace triangulates covered cells on a bounded grid. Empty cells remain empty, so holes and islands survive at the sampling resolution. Hull computes a convex boundary from the sampled coverage and fills it. Transparent input and invalid crops are rejected. Neither workflow changes the document while the preview is open. Since 2026-12-23 the preview is drawn on the character and its settings are in a bar below the viewport.

Generated vertices map normalized crop coordinates through the existing region dimensions, pivot, UV rectangle and bind transform. The source slot bone receives full weight on each new vertex. A single command transaction creates the mesh and attachment and updates the affected skins. Its guard checks the original document and revision, editor session, authoring-context epoch, selected region and preview owner. Pinned external geometry is read-only. Trace and hull reject a character preview with a replacement image on the selected region to avoid deriving shared topology from character-local artwork.

The focused headless test checks deterministic repeated geometry, threshold filtering, sampled holes and islands, convex hull compilation and transparent and invalid input. Native tests open the production dialogs, edit alpha threshold, cancel, commit each candidate, display generated geometry in the viewport, undo and redo exactly, and encode and decode the committed mesh and attachment records byte for byte. The fixture exercises standalone and embedded local rigs and checks pinned denial and source files. Explicit scene preparation between operations avoids reading the rendered mesh from before undo.

Criterion 15 remains **Testing / PARTIAL**. PRO-038 still needs arbitrary constrained contour triangulation with retained interior vertices and artist-authored edges. Alpha tracing uses sampled cell boundaries and does not offer subpixel contours or independent curve simplification. Detailed native acceptance for image holes, islands, preview interruptions and cold reopen remains outstanding for PRO-039. PRO-040 now has an attachment-local numeric affine editor, but direct UV manipulation and image replacement, resizing and cold-reopen evidence remain open. The established per-vertex numeric UV editor still edits the shared mesh asset. The full overlay and interruption matrix remains open. PRO-037 remains Implemented / PASS and the professional coverage metric is unchanged.


### Criterion 15 attachment-local UV checkpoint

**Adjust Attachment UV** edits a normalized 2D affine on a visible mesh attachment in Setup. Without a linked preview the attachment owns the transform. In an embedded linked preview the active character owns a sparse replacement, keyed by attachment ID. Reset clears that replacement or restores the shared attachment identity transform. Other appearance fields, shared geometry, stable element IDs and mesh weights survive. Pinned external previews deny editing. Make Unique materializes the effective override on the resulting attachment.

UV mapping is applied after reading each authored mesh UV, independently of attachment or bone transforms, and before either the Metal or CPU deformation path produces a frame. UVs remain normalized when image dimensions change, so equal-aspect replacement preserves relative texel placement. Replacement of differently cropped or proportioned artwork can require a new affine adjustment. Topology edits keep operating on mesh-wide UVs and the persistent attachment affine applies to the resulting vertices without a per-vertex migration.

Native topology coverage enters a rotated affine through the registered Qt action, checks the effective prepared UV and shared-record isolation, exercises reset and exact undo/redo, and round-trips attachment and character records through deterministic serialization. This verifies numeric attachment-local adjustment, with direct UV manipulation, native image resize and replacement, and cold restart of the edited UV project still open.

The five headless configurations passed 61/61 each, including the added alpha geometry test. Traced native desktop Debug, Release and ASan/UBSan passed 81/81 each. The first focused iteration exposed stale rendered attachment availability after undo. Explicit scene preparation between generated fixtures restored reliable action delivery. Release Metal and CPU deformation fallback produced fourteen matched framebuffer pairs with zero differing pixels in each pair. The trace and hull frames differed from each other by 12,588 pixels. The rotated UV and reset frames differed by 13,660 pixels, including overlay differences. Website validation passed 21 tests and the production build. Windows x64 and Direct3D 12 remain unverified.

### Criterion 15 constrained contours and UV dragging

The topology command now accepts multiple closed contours, including holes and disconnected components, and retains interior vertices and specified constraint segments. The viewport extracts the contours from authored faces and retains selected edges. Headless regression verifies filled area, a retained artist edge and interior vertex, deterministic ordering, compilation, and rejection of an edge crossing a hole. The implementation currently accepts up to 256 distinct vertices and rejects touching contours and unsplit segments. Complex contour evidence is headless. The native topology fixture exercises the same command on its existing outline.

Setup now exposes Drag Attachment UV. It shows the effective UV wireframe against the texture. Pointer dragging adjusts normalized translation, with one authoritative attachment or character-local transaction on approval. Native tests exercise cancellation, selection changes and restoration while the drag dialog is open, independent mesh ownership, exact undo and redo, and persistence across document replacement and reopen. The numerical affine action continues to handle rotation, scale and shear. The alpha generation dialog also rejects a selection round trip without creating history.

Five headless configurations passed 62/62 each. Native Debug, Release and ASan/UBSan passed 82/82 each on the final revision. An earlier native fixture tried to delete a corner that belonged to both triangles after the deterministic diagonal changed. The fixture now selects a corner belonging to exactly one triangle and still checks the complete resulting vertex records and removal of incident faces. Fifteen matching Release Metal and CPU deformation fallback framebuffer pairs were pixel-identical, including the new UV drag frame and the reopened project.

Criterion 15 remains Testing / PARTIAL. Native acceptance for complex contours and image holes and islands, separate-process reopen of edited UVs, image resize and replacement cases, and the complete overlay, owner and interruption matrix remain open. PRO-037 remains Implemented / PASS. No professional coverage classifications changed.

### Criterion 15 native alpha mask and contour rebuild

The native Setup viewport uses original 12×12 RGBA artwork with an opaque ring, a transparent hole and a disconnected semi-opaque island. The real trace dialog commits 88 triangles at alpha threshold 150. The fixture checks triangle winding, each triangle centroid against the mask and total normalized UV area of 44/144. The convex hull must cover a larger area. Artwork is loaded through the project asset pipeline and the original region and asset state are restored through undo.

The native outline command rebuilds the traced mesh and preserves complete vertex records, including stable IDs, positions, UVs and weights. It checks the resulting face count and exact undo and redo of the mesh records. A first focused run rejected the traced grid after region conversion rounded mathematically collinear coordinates. The orientation predicate now accounts for rounding in the supplied double coordinates. The corrected traced-grid rebuild passes through the production Qt action and retains the existing 256-vertex limit.

The Release fixture retained the edited topology project alongside the evidence. Two separate editor processes opened the saved project, selected Beacon and rendered the cold-reopen framebuffer, one using Metal deformation and one using CPU fallback. Both saved project files contain Beacon's persisted normalized U translation of 0.25. All 17 matched framebuffer pairs were pixel-identical, including the alpha trace, hull, complex contour rebuild and cold reopen.

All five headless configurations passed 62/62 each. Native macOS ARM64 Debug, Release and ASan/UBSan each passed 82/82 with the expanded fixture. The Website workflow succeeded and the live roadmap shows Testing / PARTIAL. Windows hosted jobs stopped at MSVC/vcpkg bootstrap. Windows x64 and Direct3D 12 remain unverified.

Criterion 15 remains **Testing / PARTIAL**. The native alpha fixture covers a sampled hole and island, with subpixel tracing outside the implemented path. Native cases for nested contours, explicit artist-authored edge selection on complex input, invalid crossings and touching contours, alpha sampling changes and cold reopen of the generated alpha mesh remain open. The UV cold reopen covers the persisted drag transform. Native equal-aspect, different-aspect and cropped replacements, image resizing, full affine authoring and complete overlay and interruption coverage remain open. PRO-037 remains PASS. PRO-038, PRO-039 and PRO-040 retain their existing classifications.

### Criterion 15 native trace parameter acceptance

The production Setup trace dialog is exercised at 12 samples per axis and threshold 200, which removes the semi-opaque island and yields 80 faces. Lowering the threshold to 150 and the sampling density to six per axis yields 18 faces on the same 12×12 artwork. The existing full-sample case at threshold 150 yields 88 faces and checks coverage, winding and topology. Each successful parameter case commits one history entry and undoes and redoes exact mesh records. A Setup–Animate–Setup round trip while the trace preview is open rejects the original operation without a revision or history entry. Existing cancellation and selection-round-trip coverage also runs.

For capture runs the fixture saves the rebuilt traced mesh and its asset reference as a separate project. The original fixture document and its history stay active. The synthetic PNG is retained with the local evidence dependencies so a separate editor can open the saved trace and render it.

A separate Release editor process reopened the archived alpha project and rendered the traced attachment through Metal. A second independent process rendered the same file with CPU deformation. The saved attachment points to the synthetic image asset and its mesh has 88 faces and 69 distinct stable vertices. All 19 matched Release framebuffer pairs were pixel-identical on the successful capture run. The first capture attempt lost viewport exposure before submission and was retained separately without changing the capture deadline.

All five headless configurations passed 62/62 each. Native Debug and Release passed 82/82 each. The initial ASan/UBSan suite passed 81/82 after the CPU fallback mesh test saw three valid reverse playback samples before its deadline. The unchanged full sanitizer rerun passed 82/82. Hosted macOS headless and editor jobs and the Website workflow passed. Both Windows jobs stopped at the existing MSVC/vcpkg bootstrap step. Windows x64 and Direct3D 12 remain unverified.

PRO-039 moves from Missing / NOT VERIFIED to Partial / PARTIAL for the verified trace and hull subset. PRO-038 and PRO-040 remain Partial / PARTIAL. PRO-037 remains Implemented / PASS and verified professional coverage remains 16/87. Criterion 15 remains Testing / PARTIAL. Native nested and invalid contours, artist-directed constraints on complex input, owner and stale-session interruptions in alpha preview, artwork resize and replacement cases, and the full overlay and ownership matrix remain open. Tracing remains grid-sampled and constrained triangulation retains the 256-vertex bound and touching-contour rejection.

### Criterion 15 native artwork replacement and region edits

The Setup attachment dialog now exposes region width, height, normalized pivot and normalized UV crop. These values use the existing region definition and commit with the image assignment in the same transaction. Artwork changes in the rig forms check the registered path against the project asset rules and decode the PNG before committing. Missing, inaccessible and invalid images leave the dialog open with an explicit diagnostic.

The native attachment fixture uses original 2×2 green and red textures and a 6×3 blue texture. It replaces green with blue and checks the rendered result. It replaces green with equal-aspect red while changing dimensions, pivot and crop, checks the full region record and Metal output, and verifies exact undo and redo of the combined transaction. Selecting a registered but missing image displays the diagnostic and preserves the original region, revision and undo history. Existing embedded and pinned artwork checks remain part of the fixture.

### Criterion 15 sanitizer investigation and constrained-picking checkpoint

The previous full desktop ASan/UBSan run failed the first alpha-dialog cancellation check in the native topology fixture. That assertion combined menu dispatch with document revision and undo depth. The trace recorded viewport exposure and activation but did not identify which assertion failed. An isolated passing rerun left the cause unresolved.

The fixture now resolves the actual QAction on its owning editor window, independent of whichever top-level window Qt reports as active. The opt-in trace records action lookup and return, modal callback delivery, window activity, viewport exposure, focus, document session, revision and both history depths. The first cancellation case requires actual callback delivery and checks the source record as well as the revision and both history depths. The fixture synchronization change removes a dependency on transient activation. The historical failure remains unattributed, and the trace provides separate checks if it recurs. Capture deadlines and framebuffer assertions are unchanged.

Reproduce the traced fixture with `DYNAMO_TRACE_CAPTURE=1 ctest --test-dir <sanitized-desktop-build> -R '^editor.gpu-viewport-topology$' --repeat until-fail:3 -V`. Run the full desktop suite separately to include inter-test activation and lifecycle effects.

The Debug fixture selects an interior edge on the textured alpha-generated ring and disconnected island using the viewport picking path. Rebuilding through the Setup action preserves the chosen segment as an edge shared by two faces, retains the full vertex records including IDs, UVs and weights, and preserves exact undo and redo. This extends the native contour test. Arbitrary nested authored boundaries and the native invalid-constraint matrix remain open. The 256-vertex bound and rejection of touching rings and unsplit segments still apply.

The attachment fixture now registers a deliberately corrupt PNG alongside the missing-file case. Attempted replacement leaves the modal open with the artwork diagnostic, preserves the source record, revision and undo and redo depths, and leaves the corrupt file byte-identical. The viewport fixture checks every prepared UV for attachment-local affine editing, identity after undo, the restored transform after redo, and pointer-driven translation. Effective UV evidence across replacement and resize with an affine override in an independently reopened editor remains open. The full overlay, ownership and stale-session matrix is also incomplete.

All five headless configurations passed 62/62 each. The final native Debug and Release configurations passed 82/82 each. The initial synchronization checkpoint also passed three traced ASan/UBSan topology repetitions and a full desktop ASan/UBSan run of 82/82. Some successful traced lookups occurred while the viewport was exposed and the host window was inactive. This verifies that the updated fixture can dispatch through the actual editor menu under that condition. It does not identify the failing predicate from the historical run.

The traced Release framebuffer comparison used the embedded Beacon fixture in Metal GPU deformation and CPU deformation fallback. The constrained ring-and-island rebuild, numeric attachment UV edit and pointer UV edit each matched at all 782,000 pixels (1700 × 460). Both paths presented through Metal.

The expanded topology fixture passed three further traced sanitizer repetitions. The next full sanitizer run passed topology but failed attachment authoring at the queued-capture overlap check. Request 5 submitted, mapped, published its PNG and delivered its callback. Request 6 was queued, then the viewport lost exposure and the renderer waited without submitting that request. The capture readiness observer had already been removed. This is a reproduced exposure loss before submission, distinct from both the original alpha-dialog assertion and the earlier unattributed post-readiness capture stall.

The attachment fixture now observes exposure during the queued overlap and can request host activation once within the same five-second deadline. Production capture scheduling and pixel checks are unchanged. Set `DYNAMO_TEST_OVERLAP_EXPOSURE_LOSS=1` with `DYNAMO_TRACE_CAPTURE=1` on `editor.attachment-authoring` to withdraw viewport exposure immediately after queuing the second request. The injected run requires recovery and completion of both captures.

The opt-in Debug and Release Metal runs both recorded recovery for request 6 followed by submission, map, PNG publication and callback delivery. The original request also completed. A separate strict full sanitizer rerun of the preceding checkpoint passed 82/82 after the observed overlap failure. The passing rerun and the reproduced transition are recorded independently.

### Criterion 15 native UV interruption and nested contour evidence

The Setup viewport topology fixture now interrupts an attachment-local UV preview between pointer movement and release. The cases send Escape to the dialog, change and restore the selection, and switch to Animate and back to Setup. Each case requires delivery to the actual UV canvas, unchanged attachment and mesh records, unchanged document revision and both history depths, and unchanged prepared UVs at every vertex. The subsequent accepted drag must create exactly one undo entry. The focused macOS ARM64 Debug Qt and Metal fixture passed.

A separate headless geometry fixture verifies even-odd filling for an authored island inside a hole, positive winding, total area of 52 square units, retention of an interior segment with two incident faces, and identical triangulation after reversing ring order and winding. It checks rejection diagnostics for touching rings and a constraint that passes through an unsplit interior vertex. These results apply to the geometry algorithm. Native authored nested cases and the complete invalid-constraint matrix remain open. The 256-vertex bound remains in effect.

PRO-037 remains Implemented / PASS. PRO-038, PRO-039 and PRO-040 remain Partial / PARTIAL. Outstanding acceptance also includes combined artwork replacement and attachment-local UVs through independent-process reopen, and the remaining overlay, ownership and session interruption combinations.

Before fitting the target mesh in the fixture, all five headless configurations passed 63/63 each and the full Debug, Release and ASan/UBSan desktop suites passed 83/83 each. During separate sanitizer repetitions, the injected capture overlap passed three times. The topology case passed once and then failed after the alpha dialog had already committed successfully. No interior edge was selected in the sampled viewport region. This failure is distinct from the older unattributed alpha-dialog failure. The fixture now fits the target mesh before sampling pointer positions and still requires the picked edge to survive as a two-face constraint. Matched Release Metal and CPU fallback frames had zero differing pixels for the contour rebuild, numeric UV edit and pointer UV edit.

### Criterion 15 nested alpha contours and Tree-filter tracing

The native Setup fixture now traces original synthetic artwork containing a ring, a filled island inside its hole, and a separate component. At 12 samples per axis and threshold 150 the trace covers 45 cells, produces 90 faces and exposes four closed contour loops. The higher threshold excludes both islands. The six-sample case checks its own expected face count. Through the production viewport, the fixture picks an interior edge and invokes the outline rebuild. It checks retained vertex records and edge incidence, winding and filled UV area, and one-step exact undo and redo. This extends native nested contour evidence to alpha-generated geometry. Authored invalid constraint cases and the complete ownership and interruption matrix remain open.

The pinned-character filter assertion has opt-in tracing for combo selection, empty search state, stable row identity, source model row count, hidden flags, match membership, pinned ownership, selection, project revision, session, window activity and viewport exposure. The hierarchy uses row hiding on a QTreeWidget, without a separate filter proxy. Four traced Debug attachment repetitions and a traced full Debug suite passed; the pinned row matched immediately with the Character filter active. These runs did not reproduce the earlier Tree failure or establish its cause. The historical alpha-dialog cancellation failure remains separately unattributed. Capture deadlines and pixel assertions remain unchanged.

### Criterion 15 stale outline confirmation

The native Setup fixture stages an outline rebuild in the production confirmation dialog, renames the target mesh through the Command API while the dialog is open, and accepts the stale confirmation. The rebuild must report stale context or revision. Only the intervening rename may advance the revision or add history. Geometry is unchanged, and undo restores the exact original record. The existing valid rebuild still runs afterward. The focused macOS ARM64 Debug topology fixture passed. Initial fixture attempts failed to identify the confirmation by its window title and timed out. The fixture now identifies the dialog by its prompt and still requires delivery and rejection.

At the approved documentation baseline, hosted macOS editor and headless passed. Both hosted Windows jobs failed before compilation because the configured Visual Studio vcpkg bootstrap batch file could not be executed. Windows x64 and Direct3D 12 remain unverified. The earlier Tree-filter and alpha-dialog incidents remain independently unattributed. Authored invalid-contour coverage, combined artwork and affine UV cold reopen, and the full overlay ownership matrix remain open.

### Criterion 15 authored contour input

The Setup **Triangulate Mesh Boundary** action accepts ordered vertex numbers as before. Separate closed rings with a semicolon and optionally append constraint endpoint pairs after a vertical bar. The existing constrained command interprets nested rings with even-odd fill, retains input vertices and enforces its 3–256 vertex limit. The dialog uses the same transactional context checks as the existing single-boundary path.

The focused native Debug topology fixture entered four rings and one interior constraint using the production dialog. Its source mesh comes from the synthetic nested-island artwork fixture. The authored rebuild preserved the full vertex records and face count. Undo and redo restored the exact records, after which viewport picking and the automatic outline rebuild still ran with their existing checks. The invalid-input cases exercised self-crossing and repeated boundary vertices, a boundary with too few vertices, crossing constraints, overlapping rings with shared vertices, and a zero-length constraint. Each required a diagnostic and unchanged mesh record, revision and both history depths.

This checkpoint leaves native unsplit constraints and touching at a distinct vertex along a segment open, along with combined artwork replacement and affine UV verification through independent editor reopen and the full overlay ownership matrix. The historical Tree-filter and alpha-dialog incidents remain separately unattributed.

### Criterion 15 unsplit constraints and contour contacts

The native Setup fixture now submits two additional inputs through the production triangulation dialog. The first constraint skips a retained lattice vertex on a straight segment. The second assigns that vertex to a different ring while the first ring passes through its position between two distinct endpoint IDs. The fixture requires delivery to the real dialog, the constraint or contour diagnostic specific to each case, exact equality of the entire mesh record, and unchanged revision and undo/redo depths. It then runs the existing valid authored rebuild and exact history checks. The 3–256 vertex limit is unchanged.

The fixture also verifies each prepared attachment UV after reopening the existing saved project in the same editor process. The embedded case still requires equality of the master attachment record. This evidence covers a persisted nonidentity affine UV edit. Combined artwork replacement and affine UV verification through independent-process reopen remains open, along with the rest of the overlay ownership and interruption matrix. The historical Tree-filter and alpha-dialog incidents remain separately unattributed.

### Criterion 15 combined mesh artwork and UV evidence

The native standalone fixture now changes a mesh attachment's registered image through Configure Attachment while a nonidentity attachment-local UV translation is active. It checks all prepared UVs, unchanged mesh and affine records, a single history entry, and exact undo and redo. Save and same-process reopen preserve the combined attachment record, geometry and prepared UVs, with empty history after reopen. Mesh attachment configuration exposes image replacement. Region dimensions, pivot and crop belong to region attachments.

The UV drag fixture also switches to a different attachment and back before release. The embedded case additionally switches from the character to the master preview and back. It requires callback delivery, stale-context diagnostics, unchanged records and prepared UVs, revision and both history depths. The focused Debug topology test passed. Combined character-specific replacement, exact independent-process prepared UV comparison and the full overlay interruption matrix remain open. The historical Tree-filter and alpha-dialog incidents remain separately unattributed.

### Criterion 15 independent attachment UV record

The fixture records its expected attachment state before saving. Separate Release editor processes compare that artifact against the reopened attachment before capturing. The comparison includes stable attachment, parent, mesh, owner and image IDs, actual texture dimensions, affine coefficients, all source and prepared UV values, vertex IDs and bone weights. The pre-save fixture checks every prepared UV against the applied transform before writing the record. Both standalone and embedded-character artifacts matched under Metal and CPU deformation fallback and their respective framebuffer pairs matched exactly.

The embedded fixture uses the Character Artwork dialog while the UV override is active. It compares the full sparse appearance record to the expected result, preserves master attachment and mesh records, and verifies one-step undo and redo, save and reopen. The standalone case still uses Configure Attachment. Region dimensions, crop and pivot remain region-only properties.

Native UV tests additionally interrupt a delivered drag preview by changing the active mesh tool or reopening the saved project before pointer release. They require a stale-context diagnostic, unchanged saved records and history, cleared gesture and element selection state, and a changed session generation for reopen. The focused Debug topology fixture passed. Combined character-specific invalid-asset rejection and the remaining overlay hover and ownership cases stay open. Historical Tree-filter and alpha-dialog failures remain separately unattributed.

### Criterion 15 linked invalid artwork and hover interruption

With a nonidentity character-local UV override active, the native Character Artwork dialog rejects three registered replacement paths: a missing file, a truncated PNG and an unsupported BMP. The fixture requires the visible artwork diagnostic after clicking OK, exact character, master, attachment and mesh records, unchanged prepared UVs, revision and both history depths. It undoes fixture-only asset registration and still performs the valid replacement and persistence checks.

Native Qt pointer moves exercise vertex, edge and face hover. The test checks that the production overlay emits highlight geometry for each hit, returns to baseline on a miss, and clears the prior pointer and selection when the tool changes. It also starts a vertex drag, changes the project revision through a region rename, then delivers release. The drag is cleared and the rename is the sole transaction. Undo restores the region exactly and the mesh remains unchanged. The focused Debug topology test passed. An initial fixture drag used a displacement below Qt's drag threshold and did not establish a preview. The passing fixture derives its displacement from that threshold.

The historical Tree-filter and alpha-dialog incidents remain separately unattributed. This evidence covers hover misses, tool changes and active-drag revision rejection. Exhaustive hover and delayed-callback transitions across selection, mode, session and ownership, including shared attachments and pinned sources, remain open.

### Criterion 15 mesh-smoke exposure tracing

The first full sanitizer run at the preceding checkpoint passed 82/83. The mesh-smoke editor initialized Metal, became exposed, then lost exposure and reached its existing deadline. The isolated rerun passed. The old log did not identify whether the first presentation or its queued workflow callback had occurred. The fixture has a readiness dependency on the viewport's first presented-frame callback. Capture submission is a separate stage.

The opt-in lifecycle trace now records application activation, drawable waits, first presentation, queued callback delivery and deadline state. The mesh CMake fixture retains those milestones for both successful and failed runs. Run with `DYNAMO_TRACE_CAPTURE=1` and `QT_MESSAGE_PATTERN='[%{time process}] %{message}'` for per-process timestamps. Each fixture generates its own temporary project and launches its GPU, CPU fallback and pinned-external cases in separate processes. The first traced full run passed 83/83 and did not reproduce the prior failure. No activation, scheduling, capture or timeout behavior was changed. The original exposure loss remains unresolved.

Native pointer coverage now includes hover during selection changes, Setup/Animate round trips and embedded owner changes. It verifies removal of the prior mesh overlay or cleared hover state as applicable, identical mesh, attachment and owner records, and unchanged revision and history. The pinned external case delivers a hover over the rendered mesh and requires no authoring selection or gesture, in addition to existing action denial and source-file integrity checks. Focused Debug topology passed. Explicit pending hover/session and delayed callback cases across all shared and pinned attachment combinations remain open. The historical Tree-filter and alpha-dialog incidents remain separately unattributed.

### Criterion 15 shared and pinned session callbacks

The native topology fixture now delivers a pending UV confirmation after selecting another attachment that references the same mesh and returning to the original attachment. It compares both attachment records, the shared mesh, the edit owner, revision and both history depths. The native callback reports stale context and clears gesture and element selection state.

The session case delivers a pointer hover immediately before reopening, then verifies that the new session clears that hover before the pending release and confirmation arrive. For an embedded-character run, the fixture also opens a pinned consumer while the UV callback is pending. It requires actual delivery, a changed session, a stale-context diagnostic and byte-identical encoded consumer state against an independent load. Revision and both history depths are checked, and the existing outer fixture hashes the source and consumer files before and after. Focused native Debug passed.

The Windows workflow now discovers the x64 Visual Studio toolchain and restores the repository-pinned vcpkg root after MSVC environment setup. The prior failure invoked a missing bootstrap script under the Visual Studio installation. The workflow checks the pinned script before invoking it. Windows GPU and D3D12 validation remain separate. The preceding mesh-smoke exposure timeout and historical Tree-filter and alpha-dialog incidents remain separately unattributed.

### Criterion 15 acceptance matrix

Scope is the macOS ARM64 native Qt editor and its Metal and CPU deformation paths unless specified. PASS applies to the requirement and evidence in that row. The overall criterion stays Testing / PARTIAL pending the outstanding rows and owner acceptance.

| Approved requirement | Status | Evidence and remaining limit |
| --- | --- | --- |
| Create mesh attachments and convert regions directly in the textured viewport | PASS | [Native topology and ownership verification](#criterion-15-native-topology-and-ownership-verification) |
| Pick vertices, edges and faces on evaluated geometry | PASS | [Native topology and ownership verification](#criterion-15-native-topology-and-ownership-verification) |
| Move vertices and edges on the evaluated mesh, including nonlinear preview | PASS | [Native topology and UV checkpoint](#criterion-15-main-viewport-topology-and-uv-checkpoint) |
| Insert and delete vertices, create and delete faces, split and flip edges | PASS | [Native topology and ownership verification](#criterion-15-native-topology-and-ownership-verification) |
| Manual and constrained triangulation, including nested authored rings and retained edges | PASS | [Authored contour input](#criterion-15-authored-contour-input) and [nested alpha contours](#criterion-15-nested-alpha-contours-and-tree-filter-tracing) |
| Reject invalid topology atomically and preserve IDs, weights and UVs | PASS | [Authored invalid inputs](#criterion-15-authored-contour-input), [unsplit and touching inputs](#criterion-15-unsplit-constraints-and-contour-contacts), and the [exact near-collinear oracle](#criterion-15-near-collinear-oracle-and-alpha-interruptions). The bound stays 3–256 vertices. |
| Generate editable alpha traces and convex hulls | PASS | [Trace parameters and persistence](#criterion-15-native-trace-parameter-acceptance) and [nested alpha contours](#criterion-15-nested-alpha-contours-and-tree-filter-tracing) cover the supported grid-sampled workflow. |
| Edit per-vertex and attachment-local UVs, including undo and redo | PASS | [UV dragging](#criterion-15-constrained-contours-and-uv-dragging) and [independent UV record](#criterion-15-independent-attachment-uv-record) |
| Replace artwork with an active UV override, edit applicable region metadata, reject invalid artwork and verify persistence | PASS | [Region edits](#criterion-15-native-artwork-replacement-and-region-edits), [exact cold reopen](#criterion-15-independent-attachment-uv-record) and [linked invalid assets](#criterion-15-linked-invalid-artwork-and-hover-interruption). Crop, pivot and dimensions are region properties. |
| Inspect topology and display vertices, edges and selected elements | PASS | [Native topology and ownership verification](#criterion-15-native-topology-and-ownership-verification) and [hover evidence](#criterion-15-linked-invalid-artwork-and-hover-interruption) |
| UV, invalid geometry and bind-versus-evaluated feedback across edit contexts | PASS | The [near-collinear fixture](#criterion-15-near-collinear-oracle-and-alpha-interruptions) verifies the no-selection diagnostic. [Native affine and owner playback](#criterion-15-native-affine-and-owner-playback) verifies presented bind and evaluated geometry, owner round trips and cleanup in Metal and CPU deformation paths. |
| Cancel stale authoring on selection, tool, mode, owner, revision or session changes | PASS | [Native topology confirmation checkpoint](#criterion-15-owner-authorized-native-checkpoint) adds the four pending confirmations to the existing [UV interruption](#criterion-15-independent-attachment-uv-record), [hover changes](#criterion-15-mesh-smoke-exposure-tracing), and [shared and pinned callbacks](#criterion-15-shared-and-pinned-session-callbacks) evidence. |
| Preserve shared definitions, sparse overrides, and pinned source integrity | PASS | [Independent UV record](#criterion-15-independent-attachment-uv-record), [linked invalid artwork](#criterion-15-linked-invalid-artwork-and-hover-interruption), and [pinned session evidence](#criterion-15-shared-and-pinned-session-callbacks) |
| Complete normal authoring in the textured main viewport | PASS | [Native topology and ownership verification](#criterion-15-native-topology-and-ownership-verification). Modal value entry and UV adjustment use the existing editor workflow. |
| Verify native reliability | PARTIAL | The [exposure trace](#criterion-15-mesh-smoke-exposure-tracing) and [native affine checkpoint](#criterion-15-native-affine-and-owner-playback) preserve the initial failure and follow-up evidence. The exposure, Tree-filter and alpha-dialog incidents remain separately unattributed. Closure awaits causal evidence or an explicit residual-risk acceptance decision. |
| Windows x64 editor build and hosted CTest | PASS | [Foundation 49125278274](#criterion-15-windows-editor-build-and-hosted-ctest) verified compilation, linking and 64/64 filtered CTest entries in Debug and Release. |
| D3D12 runtime behavior | NOT VERIFIED | Foundation CI excludes GPU tests. |

The native topology fixture also delivers a pending UV release after an intervening region rename. It requires the authoritative stale-revision diagnostic, cleared gesture and element selection, identical mesh, attachment and owner records and prepared UVs, and exactly one history entry for the rename. Undo restores the region and a fresh UV drag still commits. The focused Debug fixture passed.

Foundation run [49092451924](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49092451924) passed hosted macOS editor and headless and Windows x64 headless Debug and Release. The [Windows editor job](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49092451924/job/151011831328) was still running at this review. Its combined toolchain, dependency, build and test step has no final result yet.

### Criterion 15 near-collinear oracle and alpha interruptions

The native constrained dialog receives an integral contour with exact signed orientation 1 under independent 64-bit integer arithmetic. Its coordinates are exactly representable in binary64. The input falls inside the constrained authoring predicate's uncertainty threshold, so the editor rejects it as an unsplit or crossing segment. The fixture requires the diagnostic in the viewport status with zero selected mesh elements, exact equality of the entire mesh record, unchanged revision and both history depths, and exact restoration after undoing the three fixture-only vertex insertions. It leaves the 3–256 vertex bound and triangulation algorithm unchanged.

The alpha dialog fixture delivers a real confirmation after an embedded owner round trip and after an intervening region rename. It checks the stale-context diagnostic, unchanged owner and source records for the owner case, exact revision and history accounting for the sole intervening rename, and restoration on undo. Session replacement during alpha preview and outline owner/session combinations remain open.

The historical mesh-smoke exposure timeout, Tree-filter failure and alpha-dialog failure remain separately unattributed. Both previously requested Windows editor runs were still in progress at the checkpoint. Windows D3D12 runtime remains NOT VERIFIED.

Full local verification passed 63/63 for each of five headless configurations and 83/83 for native Debug and Release. Full ASan/UBSan passed 82/83, including the near-collinear and alpha tests. The mesh smoke reproduced an exposure timeout. At 0.537 s it was waiting for a drawable, at 0.553 s its inactive viewport lost exposure, and at 15.321 s it hit the existing deadline at startup stage 0. The host was still visible. No first presentation or workflow callback was recorded. This trace locates the failure before callback delivery, while the trigger for exposure loss remains unattributed. The isolated traced mesh-smoke rerun passed. Deadlines and assertions remain unchanged.

### Criterion 15 session fixtures and isolated verification

The topology smoke fixture now stages an alpha preview, replaces the active
document before the modal confirmation, and requires delivery through the
enabled confirmation button. It compares the replacement against the complete
pre-recorded project serialization, revision and both empty history stacks.
The prior alpha undo assertions and the real owner and revision confirmations
remain in the fixture.

The outline fixture requires an actual confirmation after an embedded owner
round trip, reopening the saved document, and reopening the pinned consumer.
It requires a fresh authoring-context diagnostic, unchanged encoded records and
revision, unchanged history, and cleared gesture and element selection state.
The existing driver still compares source and consumer file hashes before and
after the fixture. Native execution of these new assertions is pending.

The existing playback observer verifies rendered attachment outlines against the
evaluated mesh. The existing bind-overlay capture is in Setup. These results
leave direct bind-versus-evaluated overlay verification during playback and
context changes open. The next native check should compare both sets of edges
on presented frames, including a context change while playback is active.

The reproduced mesh-smoke timeout remains a pre-presentation exposure loss.
The host remained visible and neither first presentation nor callback delivery
was observed. The trace establishes event order and leaves the cause of exposure
loss open. The historical Tree-filter and alpha-dialog failures remain separate
and unattributed. This checkpoint changes no production activation policy,
deadlines or assertions.

The macOS ARM64 Debug, Release and ASan/UBSan editor builds succeeded and
each background preset passed 64/64. These runs include windowless Metal
compute. The full native desktop suites were not run for this checkpoint.
No isolated graphical
session was available for native tests or direct typing and focus verification.
Use a dedicated macOS runner or a disposable macOS guest with a fresh test
account, a logged-in graphical session and working Metal. First verify that the
guest exposes a usable Metal adapter and can present a frame. Run the disposable
typing receiver and synthetic input wholly in that session and record
application switches, editor-window appearance and the received test string.
Use a dedicated Mac for native Metal evidence if the guest lacks that capability.

Foundation run [49096468949](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49096468949)
passed the hosted macOS ARM64 editor and headless jobs and the Windows x64
headless job. The Windows editor job was still in progress at review. Foundation
CI excludes native GPU presentation tests. D3D12 runtime remains NOT VERIFIED.

### Criterion 15 isolated verification follow-up

At fixture revision `12b1969c883249a07f7b8fed88f001ea2ee3bdc3`, the Debug,
Release and ASan/UBSan macOS ARM64 background suites each passed 64/64.
The alpha and outline interruption fixtures and bind-versus-evaluated playback
overlays still require native execution. The focus and typing check also
requires a separate logged-in graphical session. A dedicated Mac with a test
account can provide both. A disposable guest is suitable only after checking
that its Metal adapter and drawable presentation support the native fixtures.
Use synthetic input directed to a disposable receiver inside that session and
capture only the test receiver's results.

The incident checks remain separate. For mesh smoke, record exposure, host
activation, drawable acquisition and first presentation. The reproduced trace
ended before first presentation and does not identify what removed exposure.
For the Tree filter, retain the row identity, active filter, selection, hidden
state and session trace at the failing assertion. For the alpha dialog, retain
the action and modal identity, callback delivery and confirmation state before
checking authoring context and history. This checkpoint produced no new native
failure trace or causal attribution.

Foundation [49097454048](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49097454048)
passed macOS ARM64 editor and headless and Windows x64 headless. The
[Windows editor job](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49097454048/job/151027636101)
was still in progress at review. Its step named “Select MSVC x64 and bootstrap
vcpkg” also contains configuration, compilation and CTest. The active step
alone cannot identify the current command or show that the older bootstrap
failure recurred. Keep Windows x64 editor acceptance pending and D3D12 runtime
NOT VERIFIED.

### Criterion 15 Windows editor build follow-up

Foundation [49099020597](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49099020597)
tested revision `4b7a4981156e2decf07ff362c02c515d944dc71d`. Job logs show
macOS ARM64 headless 63/63 in Debug, Release and ASan/UBSan, macOS ARM64 editor
64/64 in both Debug and Release with hosted CI filters, and Windows x64 headless
63/63 in both Debug and Release. The Windows x64 editor job was still running
and its log was unavailable at review.

The earlier [Windows editor job](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49092451924/job/151011831328)
completed with a Debug C++ compilation failure after vcpkg bootstrap and CMake
configuration succeeded. MSVC reported C4458 for two locals shadowing Qt
members and C4130 for a pointer comparison against a string constant in the
missing-artwork test. The fixes rename the locals and compare the asset path by
value. Warnings remain errors and the missing-file diagnostic assertion
remains in place. Windows editor build and test acceptance awaits confirmation
on the fixed revision. The macOS ARM64 Debug, Release and ASan/UBSan editor
builds and all three background suites passed after the fix, with 64/64 tests
per suite. D3D12 runtime remains NOT VERIFIED.

The separate graphical session remains unavailable. The native preview and
playback fixtures and the synthetic typing and focus checks are still pending.
The historical exposure, Tree-filter and alpha-dialog traces provide no new
causal attribution at this checkpoint. No native deadlines, pixel comparisons,
or production activation behavior changed.

### Criterion 15 Foundation result at cc321c4

Foundation [49099580742](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49099580742)
completed on `cc321c455a780d413f73ac96f102300f3579e3f5`.

| Job | Result from job logs |
| --- | --- |
| macOS ARM64 headless | PASS. Debug, Release and ASan/UBSan each passed 63/63. |
| macOS ARM64 editor | PASS. Debug and Release each passed 64/64 under the hosted filters. |
| Windows x64 headless | PASS. Debug and Release each passed 63/63. |
| Windows x64 editor | FAIL. Pinned vcpkg dependency installation and Debug configuration completed. Compilation stopped at `main.cpp` before editor linking or CTest. Release was not reached. |

The [Windows editor log](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49099580742/job/151034380380)
shows that `animation_panel.cpp` compiled and the three previously reported
C4458 and C4130 diagnostics were absent. MSVC instead reported C4702 for code
after the selected `if constexpr` branch in the visibility visitor, then
C1128 for exceeding the standard COFF section limit. The follow-up places the
fallback return in an explicit `else` and enables `/bigobj` for the MSVC
editor entry point only. Warnings-as-errors remains enabled. The macOS ARM64
Debug, Release and ASan/UBSan editor builds succeeded after the follow-up, and
each background suite passed 64/64. Windows editor build and CTest acceptance
awaits a successful follow-up run. D3D12 runtime is
NOT VERIFIED.

The next native acceptance task is to run the existing topology fixture in an
authorized isolated macOS session. Verify the four pending confirmation paths
before expanding coverage. Require actual delivery, stale-context diagnostics,
record and revision equality, unchanged undo and redo depths, gesture cleanup,
and pinned source hashes. Bind-versus-evaluated playback overlays and the
synthetic typing and focus check remain separate pending evidence. The three
historical reliability incidents remain unattributed.

### Criterion 15 Windows editor Debug build and interrupted verification

Foundation [49104268439](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49104268439)
tested `319dd18bb9878030de953961f66be273d44a3bcb`. The macOS ARM64 editor
and headless jobs and Windows x64 headless job passed. The
[Windows editor job](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49104268439/job/151049156125)
was cancelled after reaching the configured 90-minute job limit.

Windows x64 Debug completed all 53 build steps and linked the editor with
warnings-as-errors. The previous C4702 and C1128 diagnostics did not recur.
CTest recorded 63 passes and started `editor.input`, with no result or Debug
suite summary in the log. The gap after the test started does not establish
its cause. Release configuration completed and compilation began before
cancellation. The seven Release CTest entries reported Not Run because their
executables were missing from the incomplete build. Windows editor Debug
compilation and linking are verified. Full Windows editor CTest and Release
build acceptance remain incomplete. D3D12 runtime remains NOT VERIFIED.

No authorized isolated macOS ARM64 graphical session with Metal presentation
was available. The four native confirmation cases remain pending, including
callback traces, exact record and history checks, cleanup and pinned-source
hashes. Playback overlays and typing/focus remain separate pending checks.
This checkpoint provides no new causal evidence for the historical incidents.

### Criterion 15 Windows input startup diagnosis

Foundation [49113517494](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49113517494)
at `c08b3207d99962e43a3b8dddf69b2db82c13e3c9` built and linked the Windows
x64 editor in Debug and Release. Each CTest run passed 63/64. The remaining
test, `editor.input`, reached its 60-second timeout in both configurations.
The [full job log](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49113517494/job/151078489811)
identifies an initialization failure before test execution. Qt searched the
build-tree editor's platform directory and could not find the Windows QPA
plugin. The Windows test environment now points Qt at the platform plugin
directory from the pinned Qt CMake target for the active configuration.
The macOS ARM64 Debug background suite passed 64/64 after the change.
Windows CTest on the plugin-path change requires a fresh hosted result.
D3D12 runtime and isolated native macOS topology remain unverified by this run.


### Criterion 15 Windows editor build and hosted CTest

[Foundation 49125278274](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49125278274)
passed all four hosted jobs on `84b1cafa032c2b7498a6ef5704b81b927a723e09`.
The [Windows x64 editor log](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49125278274/job/151115504256)
recorded 53/53 build steps through linking in both Debug and Release.
Both configurations passed 64/64 CTest entries under the hosted filters.
After supplying the pinned Qt platform plugin path, `editor.input` passed
in 0.42 s in Debug and 0.12 s in Release. D3D12 runtime remains NOT VERIFIED.

Native topology acceptance requires an explicitly authorized isolated macOS
ARM64 host or guest with a logged-in test account and a Metal-backed editor
window that can acquire and present a drawable. A dedicated Mac is suitable.
A guest needs the same Metal presentation preflight before native testing.
The session must be separate from the owner's active desktop. With the pinned
dependencies and GPU fixtures configured, run the existing fixture on that
session and retain its output.

```sh
DYNAMO_TRACE_CAPTURE=1 ctest --preset mac-arm64-editor-debug-native   -R '^editor[.]gpu-viewport-topology$' -V
```

No isolated session was available at this checkpoint. The four stale-confirmation
cases and presented playback overlays remain pending. The exposure, Tree-filter
and alpha-dialog incidents remain separate and unattributed.

### Criterion 15 owner-authorized native checkpoint

The owner authorized native tests on the macOS ARM64 workstation. The Debug
Metal smoke initialized the Apple M4 Pro adapter on macOS 26.6.1 and presented
initial, resized and restored drawables. No production activation behavior
changed.

The first native topology attempt failed at the existing pinned UV callback:
after the added pinned outline scenario reopened the saved project, the fixture
queried the UV action before preparing the restored scene. Preparing the scene
before the action query restored its existing preconditions. The traced Debug
rerun passed the standalone, embedded Metal, embedded CPU fallback and pinned
consumer runs. It delivered alpha confirmation after session replacement and
outline confirmations after owner round trip, session replacement and pinned
consumer replacement. The assertions required a fresh stale-context diagnostic,
byte-exact encoded records, exact revision and both history depths, and cleared
gesture and element selection. The harness checked the before/after SHA-256 of
both the source project and pinned consumer.

The mesh smoke now checks bind edge endpoints and evaluated attachment outlines
from presented forward and reverse frames, verifies the bind overlay disappears
on selection clear, and preserves the document revision and both history depths.
The focused Debug fixture passed with Metal deformation and CPU fallback.
Framebuffer captures show both the bind lattice and evaluated contour during
playback. This checkpoint covers the fixture's animated transform and selection
change. Separate playback coverage for owner changes and explicitly mirrored
and sheared transforms remains open.

The disposable macOS receiver stayed frontmost while the Debug background CTest
profile ran six repetitions per entry. It received all 180 synthetic characters
in order and recorded no foreign application activation or sampled focus loss.
Synthetic events were sent directly to the receiver window. This checks
application-level focus and delivery without observing real keystrokes or
exercising system-wide keyboard routing.

| Full native macOS ARM64 profile | First attempt |
| --- | --- |
| Debug | PASS, 83/83 |
| Release | PASS, 83/83 |
| ASan/UBSan | PASS, 83/83 |

The full Debug topology run reported unchanged source SHA-256
`9656a987a67369b2d67c2421843c271eef08b3653b465ce07591e1f87d4f78cc`
and unchanged pinned consumer SHA-256
`7564b16dff78be26e15c14e9a63380153823fb9664918b0c5930fed85dc6a5ec`.
The Release and sanitizer runs also matched their own generated fixture files
before and after authoring.

Separate Debug runs published forward and reverse 1700 × 460 Metal framebuffer
captures for both GPU deformation and CPU fallback. Both paths passed the
presented geometry checks. The captures sample independently timed playback
frames and provide visual evidence. Existing fixed-state pixel parity evidence
is retained separately.

Two additional traced ASan/UBSan runs each passed for attachment authoring,
mesh smoke and viewport topology. The mesh traces reached first presentation
and delivered the workflow callback. The Tree traces showed the correct pinned
row visible and matched by the Character filter. The alpha traces showed modal
delivery and the expected cancellation or stale-context outcomes. None of the
three historical incidents reproduced. Their causes remain unattributed.
Criterion 15 remains Testing / PARTIAL.

### Criterion 15 native affine and owner playback

Starting from `3ea7eaf9b9f30000e01802e9c54199852f72eee6`, the native fixture
authors a negative X scale with an X-by-Y shear of 0.35 for the mesh attachment.
It observes five advancing frames in each playback direction and requires
complete Metal framebuffer captures. The bind endpoint oracle applies the
three affine maps as separate scalar equations. The evaluated outline check
continues to compare against the evaluated mesh for each presented frame.

The framebuffer check samples the purple bind wireframe in forward and reverse
captures. A second check holds the owner, camera, affine and playhead fixed and
compares Metal captures with the bind overlay enabled and disabled. It requires
at least 500 pixel locations that meet the bind chroma condition only when
the overlay is enabled. The existing fixed-state CPU/GPU pixel comparisons
remain in place. The timed playback captures are not a pixel-exact comparison
between different deformation paths.

During advancing playback the fixture switches to a linked peer with a different
skin. It looks up the expected alternate attachment from the authored skin
slot and key, verifies that its mesh replaces the original, and checks that the
old overlay, selection and gesture state are gone. After switching back it waits
for presentation before reactivating the mesh tool. The restored owner must
present its own attachment and the correct bind and evaluated geometry.
Revision, owner and peer records, attachment state and both history depths stay
unchanged through playback and the round trip. One undo restores the fixture's
original attachment transform.

The first development probes found two fixture issues. The Qt image decoder
did not load the captured PNG in this build, so the checks use the existing
bounded PNG decoder. The owner round trip needed a presented frame after the
switch back before querying mesh-tool availability. The final tests require
each frame and callback and preserve the existing deadlines and assertions.

The full desktop suites passed 83/83 in Debug, Release and ASan/UBSan before
the final addition of the explicit peer-skin visibility check. After that
addition, the focused native mesh-smoke and mode-integration tests passed
2/2 in each configuration.

| Final mesh smoke | Metal deformation bind-only pixels | CPU fallback bind-only pixels |
| --- | ---: | ---: |
| Debug | 6,570 | 6,555 |
| Release | 6,553 | 6,553 |
| ASan/UBSan | 6,556 | 6,554 |

Two further traced ASan/UBSan repetitions per test passed for attachment
authoring, mesh smoke and topology during the verification increment.
Mesh smoke recorded first presentation and callback delivery. The Tree trace
recorded the expected pinned row as matched and shown. The alpha trace recorded
the modal callback and expected rejection or cancellation. The historical
exposure timeout, Tree-filter failure and alpha-dialog failure did not recur.
These passes provide regression evidence and leave their causes unattributed.
Keep Criterion 15 Testing / PARTIAL pending disposition of that reliability
risk. Windows x64 hosted build and CTest evidence stands separately from
D3D12 runtime, which remains NOT VERIFIED.

### Criterion 15 residual-risk recommendation for owner review

Evidence baseline `71d6752b1ba01aad8093084d627631e560288ad8`.
[Foundation 49165870225](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49165870225)
passed all four jobs. Both editor jobs built and linked in Debug and Release
and passed 64/64 per configuration under hosted filters. Windows x64 headless
passed 63/63 in both configurations. macOS ARM64 headless passed 63/63 in
Debug, Release and ASan/UBSan. D3D12 runtime remains NOT VERIFIED.

Severity below describes the possible impact if an incident recurs in a user
workflow. Likelihood is qualitative because the runs share a workstation and
fixture and do not estimate production incidence.

| Incident | Original failure and follow-up evidence | Severity, likelihood and Criterion 15 impact | Proposed disposition |
| --- | --- | --- | --- |
| First-frame Metal exposure timeout | The original full ASan/UBSan suite passed 82/83. Mesh smoke initialized Metal, gained and lost exposure, then timed out. Its isolated run passed. A later full traced run reproduced the pre-presentation failure. It reported a waiting draw at 0.537 s, lost exposure at 0.553 s, and reached the 15.321 s deadline at stage 0. The host was visible and inactive. Neither first presentation nor the queued workflow callback was observed. Subsequent traced full and focused runs passed. | High severity if a visible editor cannot present its first frame, since main-viewport authoring is unavailable. Intermittent and demonstrated in the full sanitizer sequence. User-workflow likelihood is unknown. The trace orders the events and leaves the exposure-loss trigger and recovery behavior under the historical sequence unresolved. | **BLOCK CLOSURE.** The known queued-capture exposure recovery covers a separate lifecycle boundary and provides no proof of first-presentation recovery. |
| Pinned-character Tree filter | A Debug run passed 82/83. After selecting Character, the pinned external row failed its visibility check at the corresponding source assertion. Subsequent traced Debug repeats and full runs showed the same stable row identity, Character filter active, empty search, match membership and neither the row nor parent hidden. The original trace lacked those fields. | Medium severity. A hidden row can prevent selecting the pinned character through the filtered Tree. No mutation or source integrity failure was observed. Recurrence appears infrequent in the exercised fixture and production likelihood is unknown. The cause of the hidden flag remains unattributed. | **ACCEPT WITH FOLLOW-UP**, subject to owner approval. |
| Alpha-dialog cancellation | A full ASan/UBSan suite passed 81/82. The first Cancel check failed at a compound assertion covering action dispatch, revision and undo depth. The original trace cannot distinguish those predicates. The isolated rerun passed. Later fixtures use the owning window and trace the modal callback, context, revision and both history depths separately. Subsequent runs verified Cancel and stale rejection. The later interior-edge pick failure occurred after a successful alpha commit and is separate. | Medium severity for a failed or unresponsive action, high if a Cancel operation is shown to write persistent state. No such mutation was established. Recurrence appears infrequent in the exercised fixture and production likelihood is unknown. The original predicate remains unattributed. | **ACCEPT WITH FOLLOW-UP**, subject to owner approval. Any demonstrated write on Cancel blocks acceptance. |

Follow-up proposals for owner review. These are distinct investigations.

- **First-present exposure**, owned by viewport lifecycle and rendering. Trigger on a
  visible host losing exposure before first presentation or missing the existing
  startup deadline. Re-run the full native sequence and the focused mesh smoke
  with the current bounded trace. Capture host visibility, application state,
  exposure, drawable attempts, first presentation and callback delivery on one
  clock. Establish which transition triggers the loss and test recovery or
  determine that the failure is fixture-only before proposing closure.
- **Pinned external Character filter**, owned by the hierarchy and Tree editor.
  Trigger when the known pinned row is hidden under Character with empty search.
  Preserve combo value, stable row ID, match membership, row and ancestor hidden
  flags, selection, session and revision. Reopen acceptance if normal editor
  interaction hides the row or directs an edit to the wrong owner.
- **Alpha dialog cancellation**, owned by mesh authoring and native input.
  Trigger on missing QAction or modal delivery, an unexpected dialog result, or
  any revision, history or source-record change after Cancel. Record dispatch,
  modal identity, callback and context independently. Preserve the project and
  both history depths across the failing action. Treat any proven Cancel write
  or stale commit as a closure blocker.

Recommend keeping Criterion 15 Testing / PARTIAL pending the first-presentation
investigation and an explicit owner decision. No incident is classified as fixed.

Full native macOS ARM64 verification after the final peer-skin assertion ran
serially with `DYNAMO_TRACE_CAPTURE=1` and `UBSAN_OPTIONS=halt_on_error=1`.
Debug passed 83/83 in 97.32 s, Release passed 83/83 in 44.44 s, and ASan/UBSan
passed 83/83 in 109.05 s, each on its first attempt. Each run covered the
peer-skin round trip and topology confirmations. The new traces record first
presentation and callback delivery, the pinned row visible under Character,
and actual alpha modal callbacks. None of the three historical incidents
recurred in this checkpoint. The acceptance tally remains 15 PASS, one
PARTIAL, and one separately tracked NOT VERIFIED.

### Criterion 15 controlled first-frame exposure recovery

The archived sanitizer trace around the original failure shows a preceding rig
smoke shutting down normally. In the mesh process the platform surface and
Show arrived at 0.416 s, then Qt reported embedded viewport exposure at 0.462 s
while it was inactive. Metal adapter selection succeeded. The viewport reached
its renderer wait at 0.537 s, was still exposed at 0.540 s, and lost exposure
at 0.553 s while inactive. There is no resize, Hide, or surface destruction
recorded at that transition. The host was still visible and inactive at the
15.321 s deadline. Hide and the platform-surface teardown appeared after
the timeout as the application exited.

The last confirmed render step was the first draw attempt returning a waiting
result after adapter selection. The code queues a retry at that boundary, but
the old trace does not show timer delivery. The missing event sequence was
renewed exposure followed by a successful frame. There is no first-frame
callback to deliver until presentation succeeds. The old waiting message covers pending device or
pipeline initialization as well as drawable unavailability. It cannot prove
that acquisition was attempted or that a drawable was acquired and then
abandoned. The trace does not explain why Qt withdrew exposure with the host
visible.

The macOS-only native recovery fixture hides either the host or its viewport
container after the first renderer wait and waits for the existing retry to
retire while unexposed. It then reveals the same widget and requires exposure,
real Metal drawable acquisition, successful Surface Present, delivery of the
queued workflow, and a decoded nonuniform framebuffer at the presented
dimensions. The container path keeps the host visible and runs with both GPU
and CPU deformation. These are test-only visibility changes. The fixture uses
the existing startup deadline and does not activate the host explicitly, add
a sleep or request an extra recovery render. The trace identifies the Qt
host and viewport, the document session and resize dimensions, and correlates
the viewport with the Metal layer's first four drawable acquisitions and
presentation callbacks. A zero native presentation timestamp is recorded
separately from a nonzero timestamp or a successful Surface Present return.

The focused Debug run passed all three subcases. The restored Qt frames were
reported at 0.559 s for the hidden host with Metal deformation, 0.477 s for the
hidden container with Metal deformation, and 0.422 s for the hidden container
with CPU deformation, measured from process start. The Metal callbacks also
reported nonzero presentation timestamps in each subcase. Earlier exploratory
runs recovered first presentation and then lost exposure again during later
playback or capture. Those traces do not explain the historical startup
failure.

The forced visibility changes demonstrate recovery once Qt supplies a new
exposure event. They do not reproduce the spontaneous exposure withdrawal or
explain why it persisted. No production correction is justified by this
evidence. The first-frame incident remains a closure blocker. Keep the
Tree-filter and alpha-dialog incidents separate, D3D12 runtime NOT VERIFIED,
and Criterion 15 Testing / PARTIAL.

The owner has explicitly blocked closure on the unresolved startup incident.
The final code registers 84 macOS desktop tests, including the new recovery
fixture, and leaves the background profile at 64. The existing full Debug and
Release runs each passed 84/84. The first full ASan/UBSan run passed 83/84.
The new recovery fixture passed. The ordinary mesh smoke presented its first
frame at 0.413 s and delivered the workflow callback at 0.425 s. Its later
exposure loss at 3.876 s left the forward playback sampler with three of five
frames before the existing deadline. In a traced focused sanitizer attempt,
ordinary mesh smoke again presented first and delivered its callback, then lost
exposure during playback with two of five frames observed. The controlled
recovery fixture subsequently passed three consecutive sanitizer repetitions
with all three recovery subcases per run. The playback failures are
post-presentation transitions and do not identify the startup trigger.

The ordinary mesh-smoke isolated rerun passed 1/1, and the unchanged full
ASan/UBSan rerun passed 84/84 in 111.80 s. Neither result erases the earlier
post-presentation failure. The controlled fixture can be repeated with
`ctest --preset mac-arm64-editor-sanitizers-native -R '^editor[.]gpu-first-frame-recovery$' --repeat until-fail:3 -V`.
No historical first-frame timeout was reproduced in these new full and focused
runs. The historical trace and the owner closure block remain in effect.

### Criterion 15 spontaneous exposure investigation

[Foundation 49169566111](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49169566111)
passed all four jobs at `bd8c552722c0a3d8b501a2bf18e5c09acf857474`.
The macOS ARM64 and Windows x64 editor jobs each passed 64/64 hosted CTest
entries in Debug and Release. Windows headless passed 63/63 in Debug and Release.
macOS headless passed 63/63 in Debug, Release and ASan/UBSan. Hosted filters
exclude native GPU presentation. D3D12 runtime remains NOT VERIFIED.

**A. Startup.** The original trace shows Show and platform-surface creation
before exposure, a successful adapter selection, and a waiting draw at
0.537 s. Exposure was still true at 0.540 s and dropped at 0.553 s while the
viewport was inactive. The host was still visible and inactive at the
15.321 s deadline. No resize, Hide, surface teardown or renewed exposure was
recorded between the drop and deadline. No successful first presentation or
workflow callback was recorded. The original trace cannot distinguish a wait
for renderer initialization from a blocked acquisition. It establishes no
trigger for the exposure drop and provides no evidence of an acquired drawable
that failed to present.

**B. Playback.** The later full sanitizer failure had real presentation at
0.413 s and delivered the mesh workflow callback at 0.425 s. An earlier resize
transition restored exposure at 3.494 s. The original forward/reverse and scrub
checks passed. The reflected/sheared forward sample requested capture at
3.757 s, lost exposure at 3.876 s, delivered the capture callback successfully
at 3.877 s, and received the inactive application notification at 3.888 s.
The sampler ended at 5.810 s with three of five presented frames and no invalid
geometry result. Independently, a focused repetition presented its first frame
at 0.436 s and delivered the workflow at 0.439 s. It lost exposure and reported
application inactivity at 3.507 s, ending the sample with two of five frames.
Those late failures do not establish a failed first draw, a lost capture
callback, or the application state change as the cause of the exposure drop.

The playback sampler counts only successful presentations with advancing
animation time. The viewport draw path deliberately returns early while
unexposed. An opt-in probe hides the embedded QWindow after a presented sample,
waits for an actual animation tick while it is unexposed, verifies that the
sample count is unchanged, and shows it. It still requires all five samples
within the original deadline after re-exposure. Debug passed on both Metal GPU
deformation and CPU fallback. The clock advanced while presentation was
suppressed, and the original frame count recovered after exposure returned.
A sustained unexposed window can therefore legitimately supply too few samples
for this native presentation test. The sampler's failure reports an unmet
rendering requirement. The evidence does not support counting hidden ticks as
frames, changing the timeout, or removing the test requirement.

The opt-in trace correlates host, container and viewport events with the
existing Metal layer identity and document session. It records bounded window
events, playback exposure transitions, clock ticks, presented sample counts
and capture completion. Three traced sanitizer repetitions each of ordinary
mesh smoke and controlled startup recovery passed before adding the playback
probe. Neither spontaneous exposure loss recurred with the additional
correlation. The original logs were retained unchanged.

No production fix is justified. To advance either investigation, capture a
spontaneous failure with the new event trace. For A, retain the last host and
container event, renderer readiness and Metal acquisition before exposure is
withdrawn. For B, retain the event that changes visibility or application
state and the timer and presentation counts until re-exposure or deadline.
Use the existing deadlines and preserve both failures independently.
Criterion 15 remains Testing / PARTIAL. The separate Tree-filter and
alpha-dialog incidents and professional coverage remain unchanged.

The final controlled playback probe passed Debug mesh smoke 1/1 and both
the mesh smoke and first-frame recovery fixtures in Release and ASan/UBSan
(2/2 per configuration). In all three builds, GPU deformation and CPU fallback
each observed an advancing tick with one presented sample still counted,
followed by five samples after restoration. The three-repeat passive sanitizer
run passed 2/2 test entries with three executions each. No production correction
was made, so no new full-matrix result is claimed for this checkpoint.

### Criterion 15 bounded native exposure reproduction

At `43c8f0abc7289b78cbc2d5951239f09c46b8e6b8`, the traced native ASan/UBSan
investigation passed three executions each of rig smoke and ordinary mesh smoke.
One additional PID-correlated mesh smoke passed. This bounded set covered
the ordinary startup, Metal GPU deformation, CPU deformation fallback,
subsequent playback and the pinned external-weight case without injecting
visibility changes. Neither spontaneous deadline failure recurred.
The archived startup and playback failure logs were preserved byte-for-byte.

A passive macOS monitor sampled DynaMo test processes only. It recorded
frontmost and active state, hidden state, and WindowServer top-level window
on-screen flags. Matching the process ID and monotonic sampling interval to
the Qt and Metal trace showed a recoverable transition in the CPU fallback
run. At 2.635 s Qt set the embedded QWindow unexposed while the host,
container and viewport still reported visible. Qt's host-deactivate event
followed at 2.673 s. The passive samples continued to report the process
frontmost and its host window on-screen. The container and viewport resized
before renewed exposure, and all subsequent playback samples and captures
completed. These observations show that Qt embedded exposure can differ from
top-level visibility and frontmost application state. The sampled top-level
window flags do not measure child-layer occlusion or attribute the trigger.

For the startup incident, the missing evidence is an instrumented spontaneous
loss before first presentation that captures the last native host and container
transition and whether Metal acquisition was reached. For playback, the
missing evidence is a spontaneous loss after playback begins that captures
the last action or lifecycle event, embedded state, and outstanding render
work through the deadline. The short recoverable transition above supplies
neither causal sequence. No speculative recovery, production change, timeout
change, or test relaxation was made.

[Foundation 49172180068](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49172180068)
passed all four jobs at the tested revision. Hosted CI excludes native GPU
presentation. Criterion 15 remains Testing / PARTIAL and blocked on native
reliability. Resume investigation only when a spontaneous recurrence can be
captured with the correlated evidence above. No further reproduction campaign
is planned for this checkpoint. The separate Tree-filter and alpha-dialog
incidents remain unresolved. D3D12 runtime remains NOT VERIFIED and
professional coverage remains 16/87.


## Criterion 16 Stage 1 — PRO-041

The Setup **Views → Weights** dock uses the registered Weights tool on the textured viewport. It exposes bound bones, brush parameters and modes, influence locks, selected-vertex inspection and assignment, automatic weights, and linked-character inheritance reset. Vertex colors show the active influence, and the paint preview uses the evaluated mesh. The existing geometry editor remains available for numerical workflows.

The viewport snapshots brush parameters, lock set, active bone, owner, attachment, session, revision and topology at press. A stroke stages preview data and submits one command on release. Linked-character writes use the consuming document and omit rows equal to inherited weights. A pinned source remains read-only. The file format is unchanged.

| Check | Result | Evidence |
| --- | --- | --- |
| Brush modes, exact lock preservation and unlocked normalization | PASS | `Deformation.WeightBrushModesNormalizeOnlyUnlockedMass` exercises Add, Subtract, Replace and Smooth with known expected values and checks source preservation on impossible normalization. |
| Character weight command and persistence | PASS | The headless shared-geometry fixture verifies exact undo/redo, stale revision rejection, peer and master isolation, and deterministic persistence. |
| macOS ARM64 background regression | PASS | Debug, Release and ASan/UBSan each passed 65/65, including windowless Metal deformation. |
| Textured viewport stroke and numeric assignment | PASS | Direct native fixture completed on both Metal GPU deformation and CPU fallback in Debug, Release and ASan/UBSan. Escape preserved revision and both history depths. Stroke release and selected-vertex assignment each added exactly one undo entry. Undo and redo restored the exact owner records. The linked stroke preserved the master mesh. |
| Full dock control and interruption matrix | NOT VERIFIED | The [dock follow-up](#integrated-weights-dock-follow-up) records the new control, binding, reset and active-bone evidence. The remaining interruption and visual checks are still open. |
| Pinned-source and persistence coverage | PARTIAL | The existing auxiliary external-weight editor exercises numeric editing, painting, reset and history, and reloads the pinned source to compare serialized records. The integrated viewport dock still needs a pinned-source stroke and save/reopen fixture, peer and sparse-row comparisons, and stale or incompatible source rejection. |
| Integrated numerical and visual Metal/CPU comparison | NOT VERIFIED | Both rendering paths ran the same native direct fixture. The fixture does not compare captured pixels, vertex positions or effective weights across the two processes, or compare the preview and committed states after reopen. |
| Full Stage 1 acceptance | PARTIAL | Native stroke interruption, visual feedback, ownership and pinned-source persistence still require direct verification for the new controls. |

Native macOS ARM64 verification began at `8d42bb08146e96f4b66233ee0e3f8e4bb11638e0`. Foundation passed all four hosted jobs for that commit (macOS ARM64 Editor and Headless, Windows x64 Editor and Headless). Editor Debug and Release each passed 65/65 on both platforms. The headless logs report 64/64 for each executed configuration. D3D12 runtime and native presentation require separate evidence. [Foundation 49175566349](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49175566349)

The first `editor.gpu-mesh-smoke` run passed in Debug and Release and failed in ASan/UBSan. The sanitizer trace records successful first presentation, callback delivery, the Escape check and the numeric assignment check. Later, the viewport became unexposed during playback, the application became inactive, and the sampler returned `Outline playback samples false 0 true`. CTest recorded 0/1. This observation does not establish a cause for the exposure withdrawal.

| Configuration | Direct Metal and CPU fallback | First complete mesh fixture | Complete fixture with strengthened assertions |
| --- | --- | --- | --- |
| Debug | 2/2 PASS | 1/1 PASS (18.05 s) | 1/1 PASS (16.21 s) |
| Release | 2/2 PASS | 1/1 PASS (5.02 s) | 1/1 PASS (4.49 s) |
| ASan/UBSan | 2/2 PASS | 0/1 FAIL (12.07 s), playback exposure | 1/1 PASS (17.78 s) |

The later sanitizer pass preserves the initial failure as separate evidence. The pinned source check in the complete fixture runs through the existing auxiliary workflow and compares the reopened source records byte for byte. It provides no acceptance evidence for pinned interactive writes through the new dock.

The previous verification checkpoint added history, exact redo, Translate-switch and injected Qt FocusOut assertions. The existing CTest harness now requires the native weight markers. All three final complete mesh fixtures passed 1/1 on the workstation. The initial tool-switch probe attempted a structural tool in linked context, then tried to reactivate Weights without reselecting its target. The final fixture uses Translate, checks cancellation before restoring the target, and explicitly reselects the attachment before reactivating Weights. No production behavior changed. To reproduce, build each editor preset and run the following with `<configuration>` set to `debug`, `release` or `sanitizers`. For the direct subrun, generate a Beacon fixture with `scripts/create_deformation_demo.py`, open its deformation project with `--character Beacon --gpu-direct-mesh-smoke`, and repeat with `--cpu-deformation`. The two direct modes passed 2/2 per configuration.

```sh
DYNAMO_TRACE_CAPTURE=1 ctest --preset mac-arm64-editor-<configuration>-native -R '^editor[.]gpu-mesh-smoke$' -V
```

Criterion 15 remains Testing / PARTIAL, blocked by [#309](https://github.com/aydinuzmez/DynaMo2D/issues/309). Professional coverage remains 16/87. D3D12 runtime remains NOT VERIFIED.

### Integrated Weights dock follow-up

The native mesh fixture drives the production Qt controls and verifies write results in the project. Switching the active bone through the dock now cancels the pending stroke before installing the new configuration. The fixture delivers a subsequent mouse release, verifies the unchanged revision, both history depths, master mesh and character record, and then commits and undoes a fresh stroke.

| Requirement | Status | Evidence or remaining check |
| --- | --- | --- |
| Open and close dock, enter Setup Weights | PASS | Registered Views action opens the dock and activates the tool. The fixture verifies closing it after editing. A complete Setup/Animate control refresh sequence remains separate. |
| Active bone, radius, strength, falloff, four modes, locks | PASS for control wiring | The fixture changes the actual combo boxes, spin boxes and checkbox and compares the active viewport values. Exact lock preservation and all four paint kernels have separate headless evidence. Full native strokes in each mode with locked influences remain open. |
| Numeric assignment, automatic weights and inheritance reset | PASS for embedded fixture | Selected-vertex assignment checks the effective influence and one undo entry. Auto Weights changes the character record and undoes exactly. Reset restores the original character record and survives undo/redo. The shared mesh remains unchanged. |
| Vertex inspection, brush cursor and weight colors | PARTIAL | Vertex picking and assignment passed. Numeric inspection text and stable rendered colors or cursor measurements remain open. |
| Escape, Translate, injected Qt FocusOut, active bone change | PASS | Both history depths and revision stay unchanged on cancellation. The active bone case includes a late release and a subsequent successful stroke. |
| Attachment, character, revision, session and real exposure loss | NOT VERIFIED | Direct weight-stroke interruption scenarios remain open. Headless revision guards and historical exposure traces retain their separate evidence. |
| Integrated pinned rig editing and persistence | NOT VERIFIED | The legacy auxiliary editor checks a pinned source separately. The dock needs a pinned fixture with peer isolation, lock preservation, stale/topology rejection, deterministic reopen and exact undo/redo. |
| Quantitative Metal/CPU parity | NOT VERIFIED | Both viewport configurations run the workflow. Active brush previews and committed sparse-weight attachments omit GPU skin inputs in the viewport scene, so those states use CPU-evaluated geometry even when Metal presents the frame. No cross-run vertex or framebuffer comparison or tolerance was established. |

Criterion 16 and PRO-041 Stage 1 remain Testing / PARTIAL. Professional coverage remains 16/87. Criterion 15 and the separate exposure blocker retain their existing status.

The follow-up complete native fixture passed 1/1 in Debug (17.48 s), Release (4.92 s) and ASan/UBSan (18.14 s). Desktop background passed 65/65 in all three configurations. The existing standalone headless presets passed 63/63 in Debug, Release, RelWithDebInfo and ASan/UBSan.

### Native stroke and dock follow-up

The existing `editor.gpu-mesh-smoke` fixture uses the production Setup Weights dock, Qt input routing and the native renderer. It now checks the selected influence's displayed numeric weight, then changes between Setup and Animate and checks the disabled and restored dock controls. Each of Add, Subtract, Replace and Smooth produces a preview, commits the previewed weight rows exactly, creates one undo entry and restores the original character record on undo. A metadata command deliberately advances the revision while a stroke is pending. The delivered mouse release clears the preview, produces the stale-context diagnostic and preserves the changed revision, both history depths, metadata, weight owner and shared mesh. The subsequent valid strokes commit.

| Fixture | Debug | Release | ASan/UBSan |
| --- | --- | --- | --- |
| Native mesh smoke, including configured Metal and CPU paths | 1/1 (18.74 s) | 1/1 (5.97 s) | 1/1 (18.81 s) |
| Desktop background | 65/65 | 65/65 | 65/65 |
| Standalone headless | 63/63 | 63/63 | 63/63 |

Standalone headless RelWithDebInfo also passed 63/63. Foundation run [49176849889](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49176849889) passed all four macOS ARM64 and Windows x64 Editor and Headless jobs on the preceding checkpoint. D3D12 runtime remains NOT VERIFIED.

| Remaining Stage 1 area | Status |
| --- | --- |
| Rendered brush cursor and influence colors | NOT VERIFIED. No captured pixel comparison was performed. |
| Locked influences during native strokes | PARTIAL. Dock lock controls and headless locked-weight handling have separate evidence. The native mode matrix uses unlocked strokes. |
| Attachment, character, session and actual exposure-loss interruptions | NOT VERIFIED. Escape, Translate, synthetic FocusOut, bone switch and the new stale-revision case have direct fixture evidence. |
| Integrated pinned-rig editing and persistence | NOT VERIFIED. Auxiliary coverage remains separate. |
| Quantitative CPU-reference and Metal rendering comparison | NOT VERIFIED. The native fixture verifies exact effective rows at preview and commit. It does not compare evaluated positions or framebuffer samples across processes or after reopen. Active brush previews and sparse character weights use CPU-evaluated geometry in the Metal viewport. No geometric or pixel tolerance was established. |

**Documentation and site synchronization.** The README now identifies the Weights dock as partially verified, the roadmap records the approved Criterion 16 Stage 1 checkpoint, and Issue #195 stays open and Testing. The existing changelog remains appropriate for this verification checkpoint. The Website refresh failed in the exporter because #194 depends on #309, whose issue ID is outside the public roadmap mapping. Deployment was skipped. The last published snapshot still shows #195 as Backlog / PARTIAL. The linkage, website design and generated progress were preserved. [Website run 49177708596](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49177708596)

PRO-041 Stage 1 and Criterion 16 remain Testing / PARTIAL. Coverage remains 16/87. Criterion 15 and #309 remain open, and the observed sanitizer exposure failure and later passing rerun remain separate historical evidence.

### Public blocker export and native interruption follow-up

The live Website exporter now preserves public GitHub blockers outside the approved roadmap inventory as linked URLs. The public snapshot still has 308 records. Criterion 15 shows its existing link to #309, and #195 shows Testing / PARTIAL. The homepage reports 16 of 87 applicable requirements verified. The change keeps the mapped dependency graph and its validation intact. Website validation passed 16 Node tests and seven Python exporter tests, and the production build generated seven pages. Both hosted jobs passed and the deployed snapshot was fetched and checked. [Website run 49178660166](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49178660166) · [Roadmap data contract](../design/ROADMAP_DATA_CONTRACT.md#github-blockers-outside-the-roadmap)

| Follow-up | Result | Evidence and limits |
| --- | --- | --- |
| Attachment selection and linked-character switch | PASS | Native pointer press starts the stroke. The attachment selection or peer preview changes through the editor's selection path. A late Qt release leaves all document records, revision and both history depths intact. Selecting the original target restores the Weights tool. |
| Controlled viewport exposure loss | PASS | The test hides the actual window container, observes an unexposed viewport, restores exposure, and delivers a late release. Exposure withdrawal clears the pending weight stroke. Records and history remain exact. This controlled transition is independent of the unresolved spontaneous exposure recorded in #309. |
| Document session replacement | PASS | The fixture reopens the project during a pending stroke, checks an actual session change, and delivers the late release. The result matches the independently decoded saved document byte for byte with empty history. A fresh stroke commits once and undoes in the replacement session. |
| Integrated pinned rig authoring | PARTIAL | The native dock assigns a selected vertex numerically, generates automatic weights, and resets inheritance. It checks exact owner undo/redo, peer and master records, and canonical serialized source bytes after reloading the pinned dependency. A separately saved project reopens with exact effective vertex records and serialized project data. Dedicated native brush strokes with locked influences and stale source or incompatible topology cases remain open. |
| CPU-evaluated reopen positions | PASS for the pinned numeric operation | Every prepared viewport vertex is compared between committed assignment and reopen. Maximum Euclidean error is checked against `1e-4` project units to allow float32 rounding at fixture scale. This compares CPU-evaluated geometry presented by Metal. It provides no GPU skinning parity result. |
| Framebuffer and full quantitative sequence | NOT VERIFIED | Stable brush cursor and influence-color pixels, and matched position and framebuffer measurements before editing, during preview, after commit, after undo/redo and after reopen remain open. |

The native regression uses `DYNAMO_TRACE_CAPTURE=1 ctest --preset mac-arm64-editor-<configuration>-native -R '^editor[.]gpu-mesh-smoke$' -V` with Debug, Release and ASan/UBSan. The existing fixture thresholds and deadlines apply. The production change is limited to cancelling a pending weight stroke when Qt reports loss of viewport exposure. Historical exposure diagnostics, Criterion 15, #309 and D3D12 runtime verification are unaffected.

The preceding Foundation run [49177852463](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49177852463) passed macOS ARM64 Editor and Headless and Windows x64 Editor and Headless. The README and roadmap already classify this work as Testing / PARTIAL. The changelog and professional coverage registry require no classification or release changes.

| macOS ARM64 configuration | Complete native mesh fixture | Pinned CPU fallback subrun | Desktop background | Standalone headless |
| --- | --- | --- | --- | --- |
| Debug | 1/1 (19.68 s) | 1/1 | 65/65 | 63/63 |
| Release | 1/1 (5.96 s) | 1/1 | 65/65 | 63/63 |
| ASan/UBSan | 1/1 (22.43 s) | 1/1 | 65/65 | 63/63 |
| RelWithDebInfo | — | — | — | 63/63 |

The pinned numeric operation measured zero maximum position error before and after reopen in every configuration, both through the normal Metal viewport and with `--cpu-deformation`. The separate CPU subruns used the same generated external fixture and the editor's `--gpu-external-weight-smoke --cpu-deformation` entry point. These are repeatability measurements for CPU-evaluated sparse geometry.

### Locked pinned strokes, replacement sources and framebuffer follow-up

| Stage 1 requirement | Status | Native or numerical evidence |
| --- | --- | --- |
| Weights dock and Setup/Animate context | PASS | Prior fixture evidence covers control wiring, open/close, selected influence and numeric inspection, assignment, automatic weights, and mode refresh. |
| Add, Subtract, Replace and Smooth with a locked influence | PASS | `editor.gpu-mesh-smoke` uses a three-influence pinned fixture. For a single vertex, the fixture independently calculates active weight expectations, including the topology-neighbor mean for Smooth, with `1e-5` tolerance for pointer-to-rest mapping. Preview and commit rows match exactly. Locked values compare exactly and total mass compares to one within `1e-12`. Each stroke creates one undo entry. Undo/redo restores precise owner records, and peer and pinned mesh records remain intact. |
| Impossible locked normalization | PASS | A native Subtract stroke with both other influences locked is rejected with an explicit diagnostic. Revision, records and both history depths remain unchanged. |
| Stroke interruption | PASS for exercised cases | Prior evidence covers Escape, Translate, injected Qt FocusOut, bone changes, attachment selection, character switch, local revision, session replacement, and controlled exposure loss. The controlled transition remains independent of #309. |
| Pinned revision, incompatible topology and recovery | PASS for exercised cases | A disposable source is replaced during the native stroke first with a new revision and then with a valid edge split. The late release revalidates the pin on disk before authoring, rejects both replacements and preserves owner, peer, revision, history and the replacement source bytes. Restoring the compatible source permits a fresh stroke. Separate replacement source identity variants remain unverified. |
| Pinned persistence | PASS | The fresh locked Smooth stroke saves and reopens with byte-identical canonical project data, exact effective weights and pinned records, and empty reopened history. |
| Rendered brush feedback | PARTIAL | Direct framebuffer readbacks sample 5×5 physical-pixel neighborhoods. The expected 18-logical-pixel cursor rim contains gold pixels, and the inner control region and selection-mode control show no gold pixels. Two bone selections produce the expected weight colors within eight 8-bit sRGB levels per channel. Falloff appearance and rendered refresh at every edit, history and mode checkpoint remain open. |
| Quantitative deformation | PARTIAL | The fixture checks all prepared vertices across preview/commit, undo/before, redo/commit, and save/reopen within `1e-4` project units. Weight rows compare exactly. That tolerance covers float32 viewport precision at the fixture's coordinate scale. Sparse weights and brush previews use CPU-evaluated geometry. Metal presents and captures that geometry. Independent GPU skinning parity and a full framebuffer checkpoint comparison remain unverified. |

The production correction reloads the external dependency at commit before writing a pinned character's sparse weight rows. Revision, identity and mesh geometry checks therefore cover changes arriving on disk during the stroke. The test writes only a generated pinned source copy and restores its exact bytes.

Foundation [49179392310](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49179392310) passed all four hosted jobs. The published roadmap retains 308 records, #195 Testing / PARTIAL, the #194 → #309 link and 16/87 applicable requirements verified. README, roadmap and changelog were reviewed and their existing scope and status remain accurate. Website verification passed 16 Node tests, seven Python tests and the seven-page production build. Criterion 15 remains Testing / PARTIAL and D3D12 runtime remains NOT VERIFIED.

| macOS ARM64 configuration | Complete native mesh fixture | Desktop background | Standalone headless |
| --- | --- | --- | --- |
| Debug | 1/1 (22.60 s) | 65/65 | 63/63 |
| Release | 1/1 (6.30 s) | 65/65 | 63/63 |
| ASan/UBSan | 1/1 (25.87 s) | 65/65 | 63/63 |
| RelWithDebInfo | — | — | 63/63 |

The native run used `DYNAMO_TRACE_CAPTURE=1 ctest --preset mac-arm64-editor-<configuration>-native -R '^editor[.]gpu-mesh-smoke$' -V`. For the paired check, generate one external weights fixture with `create_deformation_demo.py --external-weights`, then run the Debug native editor twice using `DYNAMO_TRACE_WEIGHT_CHECKPOINTS=1` and `--gpu-external-weight-smoke`, with `--cpu-deformation` added for the second process. Both runs compared 24 exact effective weight rows at each of before, preview, commit, undo, redo and reopen, with zero maximum corresponding position error. The Smooth stroke changed one row. The fixture's setup pose produced no net position displacement from that edit, so a non-bind displacement comparison remains open. Both paired runs detected ten gold rim pixels and maximum color residuals of 0.211457 and 0.284926 8-bit sRGB levels at the two sampled influence rings. Wider framebuffer transitions and falloff evidence remain open.

Stage 1 and Criterion 16 remain Testing / PARTIAL. Historical exposure incidents and #309 retain their separate status. Professional coverage stays 16/87.

### Non-bind stroke oracle and source identity follow-up

The pinned fixture offsets the first bone's bind matrix by −12 world-X project units while retaining the setup pose and other bind matrices. The independent oracle predicts a vertex displacement of `12 × (new active weight − old active weight)` along X and zero along Y. The fixture checks every vertex and all four modes against this oracle at `1e-4` project units. The near-vertex native pointer sample lies just inside an adjacent triangle. This keeps the sample in the evaluated-geometry pick domain and makes the center-weight approximation smaller than the position tolerance.

The fixture exposed a duplicate dab on stationary release when preview deformation moved the mesh underneath the pointer. A stroke now ignores repeated screen samples after checking its authoring context. The non-bind fixture compares the preview and committed rows exactly and checks that coordinates agree across preview/commit, before/undo, and commit/redo/reopen. Peer and pinned master records retain exact preservation checks.

A separate replacement changes only the source document ID while retaining the original pinned revision and mesh record. The fixture decodes and checks those conditions before delivering the late release. Production pin validation rejects the replacement before authoring. Revision, both history depths, owner and peer records, and the replacement file's bytes are unchanged. The fixture restores the original file and commits a fresh stroke.

| Stage 1 requirement | Closure status |
| --- | --- |
| Dock controls and native weight authoring | PASS in the verified macOS fixture. |
| Three-influence locked Add, Subtract, Replace and Smooth, normalization and exact history | PASS. Each mode agrees with the independent weight and non-bind position oracle. The impossible request remains rejected. |
| Ownership, stroke cancellation and late release | PASS for the established native interruption matrix and the stationary-release regression. |
| Pinned revision, topology and source identity rejection, recovery and persistence | PASS in the native pinned fixture. |
| Non-bind prepared geometry and effective weights | PASS in the CPU-evaluated viewport fixture. The renderer presents these sparse-weight positions through Metal. |
| Rendered feedback | PARTIAL and mandatory for Stage 1. The radius rim and two influence colors have native framebuffer evidence. Dedicated falloff comparison and the matched visual regions through preview, commit, undo/redo, mode changes and reopen remain unverified. |
| Independent GPU skinning | Independent runtime limitation. This sparse-weight preview path is CPU-evaluated and Stage 1 does not require a new GPU skinning path. |
| Windows D3D12 runtime | NOT VERIFIED, independent platform gate. |
| Pruning, transfer and welding | Later approved requirements outside Stage 1. |

PRO-041 Stage 1 and Criterion 16 remain Testing / PARTIAL. Criterion 15, #309 and the historical exposure records keep their separate status. Professional coverage stays 16/87.

The matched native Debug run used one generated pinned source for both the normal Metal viewport and `--cpu-deformation`. With `DYNAMO_TRACE_WEIGHT_CHECKPOINTS=1`, all 24 effective rows matched exactly at before, preview, commit, undo, redo and reopen. Maximum corresponding position error was zero at each checkpoint. Smooth displaced the painted vertex by `0.593582` project units. The maximum independent oracle residual across all four modes was `1.54796e-6` project units. The paired framebuffers each yielded ten gold rim pixels and the same two ring color residuals of `0.211457` and `0.284926` 8-bit sRGB levels.

| macOS ARM64 configuration | Native mesh smoke | Desktop background | Standalone headless |
| --- | --- | --- | --- |
| Debug | 1/1 | 65/65 | 63/63 |
| Release | 1/1 | 65/65 | 63/63 |
| ASan/UBSan | 1/1 | 65/65 | 63/63 |
| RelWithDebInfo | — | — | 63/63 |

Native command: `DYNAMO_TRACE_CAPTURE=1 ctest --preset mac-arm64-editor-<configuration>-native -R '^editor[.]gpu-mesh-smoke$' -V`. The same editor configurations passed their `-background` presets. The standalone configurations used `ctest --preset mac-arm64-<configuration>`. The live website retains 308 records, #195 Testing / PARTIAL, the #194 → #309 link and 16/87 verified coverage. README, roadmap, and changelog were reviewed and retain their existing status language.

### Stage 1 visual acceptance

**Decision: PASS in the macOS ARM64 native scope.** Criterion 16 remains Testing / PARTIAL for later requirements. PRO-042 and PRO-043 remain outside this checkpoint. Professional coverage remains 16/87.

Section 19 calls for falloff, heatmaps and clear feedback during painting. The existing UI represents radius with a circular cursor and shows falloff through the response of the in-stroke weight heatmap. A standalone falloff contour is outside the approved requirement. This checkpoint changes only verification code and status documentation.

| Requirement | Evidence and measured result | Stage 1 result |
| --- | --- | --- |
| Production dock and Setup/Animate behavior | Native mesh fixture uses the actual dock, UI controls and textured viewport. Prior numeric, Auto Weights and inheritance tests remain in the suite. | PASS |
| Locked modes, normalization, atomic history | Pinned dock runs Add, Subtract, Replace and Smooth. Locked rows are exact, weight sums remain within `1e-12`, preview and commit rows match exactly, and a stroke adds one undo entry. Impossible normalization leaves both history depths intact. | PASS |
| Owned edits and interruption | Native cases cover Escape, Translate, FocusOut, influence, attachment, character, revision, session and controlled exposure changes. Late releases preserve records and history. Controlled exposure is distinct from the historical #309 failures. | PASS |
| Integrated external pin and persistence | Pinned revision, topology and identity changes reject writes. Recovery commits a fresh stroke. Source and peer records remain exact, and a saved character reopens with exact weights. | PASS |
| Non-bind geometry | Smooth displaced the authored vertex by 0.593582 project units. The maximum independent four-mode oracle residual was 1.54796e-6 against a 1e-4 tolerance. The prior paired Metal viewport and forced CPU fallback study matched all 24 rows and positions at six checkpoints. Sparse-weight evaluation runs on the CPU, with Metal presentation and framebuffer readback. | PASS |
| Cursor, falloff and rendered heatmap | Direct PNG readback samples both sides of the 18-logical-pixel rim, with negative samples inside the rim and in selection mode. With radius 12 and strength 0.25, exponents 1 and 4 produced weight deltas of about 0.177005 and 0.0628234. Both matched the distance-based prediction within 1e-12. The same brush-centered region contained 330 pixels exceeding an 8-level sRGB difference. Brush probes canceled with no authored change. | PASS |
| Framebuffer lifecycle | Rendered localized regions cover before, preview, commit, undo, redo, Setup → Animate → Setup, and reopen. The idle weight marker disappears during preview and Animate. Commit, undo, redo, restored Setup and reopen reproduce the expected marker. The Animate capture also excludes the gold cursor rim. | PASS |
| Independent GPU skinning and Windows D3D12 runtime | Separate runtime gates. Sparse weight previews in this workflow evaluate on the CPU. Windows D3D12 runtime remains NOT VERIFIED. | Outside Stage 1 |

The marker test samples a 5×5 physical-pixel neighborhood projected through the viewport camera using the captured frame extent and device pixel ratio. RGB expectations use the sRGB transfer function. Eight levels per channel allow sampling and edge coverage differences without accepting a missing marker. The falloff probe compares the same brush region at a stable framebuffer extent. No capture or native test deadline changed.

Criterion 15 remains Testing / PARTIAL. Issue #309 and the historical exposure evidence retain their existing status.

| Native framebuffer check | Observed on Debug, Release and ASan/UBSan |
| --- | --- |
| Cursor | 10 gold pixels at each opposite radius sample. Zero at the inner controls, with vertex picking enabled, and at the corresponding Animate positions. |
| Falloff preview | Linear delta 0.177005, quartic delta 0.0628234. The localized previews differed by more than eight RGB levels in 330 pixels. Both probes canceled without a write. |
| Before, preview, commit, undo and redo | Closest marker color errors of 0.294, 88.0398, 0.211457, 0.294 and 0.211457 sRGB levels respectively. The preview switches from the idle marker to in-stroke mesh feedback. |
| Animate and restored Setup | Marker errors of 161.201 and 0.211457 sRGB levels respectively, showing removal and restoration. |
| Reopen and bone switching | Active and alternate influence marker errors of 0.211457 and 0.284926 sRGB levels. |

An early Debug visual probe sampled the first newly docked frame during a viewport resize from 598 to 572 logical pixels and failed the before-stroke marker check. The final fixture presents and captures one layout frame before taking measurements. The final Debug, Release and ASan/UBSan native fixtures passed with the same assertions and deadlines. This fixture sequencing result is separate from #309.

| macOS ARM64 configuration | Native `editor.gpu-mesh-smoke` | Desktop background | Standalone headless |
| --- | --- | --- | --- |
| Debug | 1/1 (26.70 s) | 65/65 | 63/63 |
| Release | 1/1 (7.52 s) | 65/65 | 63/63 |
| ASan/UBSan | 1/1 (29.18 s) | 65/65 | 63/63 |
| RelWithDebInfo | — | — | 63/63 |

The native command was `DYNAMO_TRACE_CAPTURE=1 ctest --preset mac-arm64-editor-<configuration>-native -R '^editor[.]gpu-mesh-smoke$' -V`. All four jobs in [Foundation 49181209646](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49181209646) passed on the preceding checkpoint. Website checks passed 16 Node tests, seven Python tests and a seven-page production build. A live export validated 308 records, Criterion 16 Testing / PARTIAL with the new Stage 1 PASS summary, and the existing #194 → #309 blocker link.

### PRO-042 Stage 1 weight cleanup

The production Setup Weights dock exposes an optional Weight Cleanup group. Preview Selected requires a vertex selection and displays affected vertex markers, evaluated deformation, the count and the edit owner. Apply uses one existing mesh edit command or one sparse character update. Closing the group, changing options, changing the edit context or pressing Escape discards pending work. The four PRO-041 brush modes and project format v6 are unchanged.

Cleanup normalizes selected authored rows while preserving locked IDs and values exactly. Positive-threshold pruning is opt-in and uses the original row's normalized weights. The strict comparison keeps values exactly at the threshold. Threshold zero retains zero entries, and normalization alone retains them as well. An explicit cap counts positive influences, with Unlimited as the default and finite limits from one through the target's bind palette size. Strongest unlocked weights survive first, with exact ties resolved by ascending persistent bone ID. Surviving unlocked weights divide the remaining mass proportionally. Empty rows stay empty. A missing positive survivor, impossible lock mass or cap, invalid weight or stale vertex rejects the batch. Effective inherited rows are elided while preserving exact lock semantics.

- `Deformation.WeightCleanupUsesNormalizedThresholdAndStableBoneTie` independently checks the boundary, positive pruning, lock preservation, cap ranking and deterministic reversal of input order. `Deformation.WeightCleanupRejectsTheWholeBatchAndPreservesLockedAndEmptyRows` checks empty and locked rows, disabled pruning, threshold zero, invalid input and whole-batch rejection.
- The native `editor.gpu-mesh-smoke` pinned subfixture drives the actual cleanup controls. It checks no-selection feedback, an impossible threshold, one selected vertex in the preview, exact locked and retained weights, stale-pin Apply rejection, unchanged peer and source records, one undo entry, exact undo/redo, deterministic save/reopen and removal of an equivalent inherited row. Eligibility and numerical previews reuse the accepted CPU-evaluated sparse path presented by Metal.
- The first development Debug regression stopped in the existing reflected-shear playback owner round trip after viewport exposure was lost and the application became inactive. The new pinned cleanup subfixture had not run in that attempt. Exposure causality remains unresolved and separate under #309. The first trace is retained alongside later results.

Criterion 16 remains Testing / PARTIAL and professional coverage remains 16/87. Criterion 15 and D3D12 runtime verification retain their existing status.

**PRO-042 Stage 1: PASS in the tested macOS ARM64 scope.** Native mesh smoke passed 1/1 in Debug (27.25 s), Release (7.54 s) and ASan/UBSan (30.36 s). Desktop background passed 67/67 in each configuration, and standalone headless passed 66/66 each in Debug, Release, RelWithDebInfo and ASan/UBSan. The native command was `DYNAMO_TRACE_CAPTURE=1 ctest --preset mac-arm64-editor-<configuration>-native -R '^editor[.]gpu-mesh-smoke$' -V`. Earlier integrated runs reached the pinned fixture but clicked before the dock re-enabled after mode restoration. The final test observes the dock's enabled state before sending input. It retains the same native deadlines and assertions.

Baseline [Foundation 49183174826](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49183174826) passed all four jobs. PRO-041 Stage 1 remains PASS. PRO-043 is outside this checkpoint.

### PRO-043 explicit weight copy

**PASS for explicit weight copy on macOS ARM64 Release.** PRO-043 remains Partial / PARTIAL. Projection and boundary welding remain open. Criterion 16 remains Testing / PARTIAL and professional coverage remains 16/87.

The Setup Weights dock stages explicit stable-ID pairs and discloses the master or character write owner, affected attachments including inactive skins, linked dependents and the external-pin warning before Apply. The copy planner validates one-to-one correspondence, paired adjacency, saved bind compatibility and exact locked entries. Apply revalidates the captured context and pinned endpoints and scope before submitting one authoritative edit.

- Independent Release headless verification passed 17/17 focused tests and 70/70 non-GPU background CTest. Weight-copy oracles cover reordering, exact rows, ambiguous or missing pairs, incompatible bind and adjacency, lock conflicts, atomic rejection, master history and deterministic project round-trip.
- Owner-operated macOS 26.6.1 ARM64 Release CTest passed 3/3 in 20.12 seconds. `editor.gpu-deformation` completed on Apple M4 Pro, `editor.gpu-mesh-smoke` exercised textured Metal and CPU fallback paths and a pinned character, and `editor.input` passed. Verification matched the reviewed source against before/after manifests and recomputed four executable hashes.
- Native fixture markers confirm named master and attachment disclosure, stale endpoints and pins without writes, character and sibling isolation, immediate preview cleanup through selection history, owner changes and dock-focused Escape, a successful fresh Preview and Apply, exact history, and deterministic reopen. The sandbox-only GPU attempt reported no supported adapter and remains a separate result.
- This checkpoint records macOS ARM64 Release native evidence. Hosted build/test and Windows D3D12 presentation are separate. D3D12 runtime remains NOT VERIFIED.

[Readiness and acceptance rules](../design/PRO_043_READINESS.md) · [Issue #195](https://github.com/aydinuzmez/DynaMo2D/issues/195)

### PRO-043 weight projection

**PASS for weight projection on macOS ARM64 Release.** PRO-043 remains Partial / PARTIAL with boundary welding open. Criterion 16 remains Testing / PARTIAL and coverage remains 16/87.

The Setup Weights dock projects through effective attachment placement in common bind space and validates coverage of the selected submesh before sampling. The numerical oracles cover binary64 affine rounding, minimum subnormal weights, singular transforms, collapsed geometry, and gained or lost vertex–edge incidence on both endpoints. Rejection preserves project records, revision, dirty state and undo/redo history.

Independent review passed. Read-only CPU Verification passed 35/35 Release tests. Developer regression separately passed 89/89 non-GPU Release and 35/35 focused Debug tests. The reviewed candidate SHA-256 is `05e0c7b17dda084c924de1951548baa585040eb3864dfa474158d641f98c3ce6`.

Owner-operated macOS 26.6.1 ARM64 Release tests passed 3/3 in 30.52 seconds. Metal GPU deformation ran on Apple M4 Pro. Native mesh smoke and input passed. All 29 required copy and projection marker entries were present, covering dock alignment and rounding, shared attachment scope, preview cancellation, pinned source rejection, exact history, isolation and reopen. The native source manifests and all four executable hashes matched. Final Lead accepted the checkpoint. Windows D3D12 runtime remains NOT VERIFIED.

[Readiness and acceptance rules](../design/PRO_043_READINESS.md) · [Issue #195](https://github.com/aydinuzmez/DynaMo2D/issues/195)

### PRO-043 boundary welding

**PASS on macOS ARM64 Release.** This completes PRO-043 for the approved copy, projection and explicit boundary welding workflow. Professional feature coverage is 17/87. Criterion 16 remains Testing / PARTIAL. The full PRO-041 and PRO-042 registry entries remain partial, with their recorded Stage 1 results preserved. D3D12 runtime remains NOT VERIFIED.

| Gate | Result |
| --- | --- |
| Independent review and CPU verification | The reviewed candidate passed 45/45 selected tests: 33 core and 12 rig-format cases covering weld topology and identity, UV and authored weight compatibility, invalid seam rejection, FFD and sparse override dependencies, atomicity, exact history, persistence and copy/projection regressions. Developer Release non-GPU background regression passed 98/98. |
| Native executable and source provenance | The approved base was `f12ce560f452e9b09666a90429c1138942d8d519`. The tested patch SHA-256 was `59e58bcef8c701f397f7ce10cebb0670afc7389de72a29e2ff462993a2f01be3`. Before and after source manifests matched and all four executable hashes verified for each archive. |
| Native comparison | The published baseline and the unchanged candidate each passed two complete `editor.gpu-mesh-smoke` harness runs in baseline, candidate, candidate, baseline order. Each candidate run emitted all 46 required scoped copy, projection and weld marker instances, including the weld completion marker in both normal Metal and forced CPU fallback modes. The separate pinned-consumer paths also completed. The original candidate run independently passed `editor.gpu-deformation` and `editor.input` on the same binaries. |
| Native weld workflow | The production Setup Weights dock fixture checked selected Preview, four weld markers, ordinary indicator isolation, target and sibling texture visibility, seam continuity, single-command Apply with exact Undo/Redo, stale preview and cancellation, linked dependency disclosure, pinned-source preservation and cold reopen. |

The initial run on this candidate stopped in the embedded Weight Copy fixture before welding, at a compound framebuffer capture and scope setup assertion. That result is preserved. The two passing candidate runs demonstrate the complete workflow and the baseline comparison did not reproduce the failure. The failed sub-operation and root cause remain unknown. This uncertainty is retained as a residual intermittent regression risk. There is no evidence linking it to [#309](https://github.com/aydinuzmez/DynaMo2D/issues/309). Any recurrence should capture the result of each sub-operation, framebuffer callback status and the channel's owner and selection state.

The later Setup and Animate checkpoint reproduced a Boundary Weld preview pixel mismatch. The baseline and preview PNGs were both 954 × 1522 pixels. During the preview readback the dock layout reduced the live viewport height from 761 to 727 logical pixels at 2× scale. The live camera consequently projected the probe 34 framebuffer pixels above the location in the captured frame. The expected gold texel was present at the original location. The fixture now holds the viewport container size for these comparisons, restores its size limits on exit, and verifies framebuffer extent, scale and camera state across each readback. Two consecutive full Release `editor.gpu-mesh-smoke` runs passed with the original color, seam, marker, history, document replacement and pinned-source assertions in the Metal and forced CPU deformation paths.

The accepted weld requires explicitly paired coincident boundary chains, matching authored seam attributes and one writable master mesh. Snapping, seam splitting and general FFD remapping are outside this contract. The Qt/Metal comparison covers rendered output and CPU fallback according to the fixture paths. Windows build/test and D3D12 presentation remain separate evidence.

### PRO-041 weight binding and painting acceptance

**Implemented / PASS on macOS ARM64 in Debug, Release and ASan/UBSan.** Professional coverage is 18/87. Criterion 16 remains Testing / PARTIAL and PRO-042 retains its original Stage 1 acceptance and full-requirement PARTIAL status.

- The production Setup Weights dock fixture specifies bind coordinates and expected rows independently. It checks nearest unlocked bone selection, persistent-ID tie-breaking, exact locked entries including an explicit zero, residual mass, selected and whole-mesh authoring, rigid rows, untouched vertices, and master and linked write ownership. It asserts exact undo/redo and serialized reopen, peer and source isolation, selected and whole-mesh inheritance reset, sparse override removal, atomic lock rejection, and a delivered no-op. Rejection and no-op preserve serialized state, revision, dirty state and both history depths.
- The accepted [Stage 1 visual and painting evidence](#stage-1-visual-acceptance) covers active influence selection, radius, strength, falloff, all four modes, locks, numeric assignment, heatmap, gesture cancellation, history, sparse linked ownership, and pinned-source persistence. The accepted [PRO-043 Weight Copy workflow](#pro-043-explicit-weight-copy) supplies the Section 19 copy and paste evidence.
- Independent Release CPU/background verification passed 98/98 on the acceptance fixture candidate. Native Release passed 3/3, with the full mesh-smoke test reaching the completion marker on normal Metal and forced CPU deformation paths. Source and executable manifests matched.
- The isolated dispatch invokes the same fixture after first presentation and checks actual backend selection. Each mode must exit successfully and emit the exact fixture marker. Independent review and negative driver checks confirmed failure propagation. The reviewed isolation patch SHA-256 was `a26c4395a61e90be83cab9965272deda1e71aa0afeff40ea335a74111229ffe0`. Compared with the Release-tested parent patch, the fixture itself is byte-identical. Native `editor.gpu-weight-binding-smoke` passed 1/1 in Debug (4.31 s) and 1/1 in ASan/UBSan (11.32 s), with successful first presentation, callback delivery and the marker in both modes. Patch, source, executable and test configuration manifests matched before and after the runs.

**Separate unresolved full mesh-smoke results.** The initial Debug suite passed 2/3. The internal 15-second deadline fired during Weight Projection before the compound assertion at line 5366. The initial ASan/UBSan suite passed 2/3. Its Weight Copy assertion at line 5292 compared captures across a drawable resize from 888×1658 to 888×1726, causing the comparison to reject the unequal extents. Both runs stopped before the new PRO-041 fixture. These are retained failures in the full regression and are distinct from Issue #309. The isolated runs establish direct PRO-041 evidence, the full mesh-smoke test remains active with its original deadlines and assertions, and the checkpoint changes only test coverage and dispatch. The Lead accepted publication on that evidence while retaining both full-suite findings and their unresolved causes. The earlier historical Weight Copy failure also remains unattributed. Native Windows and D3D12 runtime acceptance remain unverified.

### PRO-044 Stage 1 viewport FFD and keying

**PASS in the verified macOS ARM64 scope.** PRO-044 overall and Criterion 17 remain PARTIAL. Coverage remains 18/87.

The focused native fixture verifies reflected viewport translation, Setup rest editing, Animate FFD, manual and Auto Key, interpolation, timeline refresh, ownership, cancellation, and exact history. Clip and playhead changes cancel active bound Animate FFD gestures, including Stop and frame/key stepping. The history fixture uses editor Undo and Redo so the normal redraw updates the panel. Independent CPU verification passed 18/18. The native Stage 1 fixture passed 1/1 each in Debug, Release, and ASan/UBSan with Metal presentation in both deformation modes.

A separate Release cold-reopen extension passed 1/1 in 3.05 seconds. Both producers exited before independent cold editor processes loaded their exact saved files. Cold sessions verified exact serialization, authored and interpolated positions, clean history, bindings, a fresh Auto Key commit and Undo. The first cold attempt failed after Undo because the fixture expected the old persisted revision. The diagnostic identified the changed revision field. The final fixture explicitly checks the expected monotonic revision and every remaining serialized byte. Original failures are retained separately. Backend counts show exercised GPU and CPU paths. Per-vertex CPU/GPU numerical parity and Windows native D3D12 remain unverified.

Integrated rotation, scaling, soft selection, clipboard workflows and evaluated foldover diagnostics remain open.

### PRO-044 Stage 2 hard-selection transforms

PRO-044 Stage 2 hard-selection viewport FFD rotation and scaling passed on macOS ARM64. Integrated soft selection and the remaining Criterion 17 workflows remain open.

Independent Release background passed 100/100. Focused native Debug, Release and ASan/UBSan each passed 1/1 with normal GPU and forced CPU Metal presentation, actual GPU vertex readback, interruption and cold reopen. Registered Undo/Redo, no-op and invalid gestures, and rank-one stack rejection passed. The first closure run failed before solver dispatch because the pointer was outside the viewport. The corrected fixture sends an in-bounds 30-degree rotation, which demands a Y displacement the stack cannot produce. Thresholds and deadlines are unchanged. Coverage remains 18/87. Windows D3D12 remains NOT VERIFIED.

### PRO-044 Stage 3A soft-selection Translate

**PASS in the verified macOS ARM64 scope.** PRO-044 remains Partial / PARTIAL. Criterion 17 and Issue #196 remain Testing / PARTIAL. Coverage remains 18/87.

The reviewed Stage 3A source and test patch SHA-256 was `035e7ed08a4d6803346cb49aae18ad548b7fd9869ed497d746b76199b01d6d4c` against `6036461b4a80fcdfa135104f19f078bc613e74de`. Independent Release non-GPU background verification passed 101/101. Focused `editor.gpu-ffd-stage-one-smoke` passed in each configuration.

| macOS ARM64 configuration | Result | Time |
| --- | --- | ---: |
| Release | 1/1 PASS | 5.37 s |
| Debug | 1/1 PASS | 16.38 s |
| ASan/UBSan | 1/1 PASS | 28.58 s |

Each run required native Metal presentation for both normal GPU and forced CPU deformation, successful workflow callbacks and Stage 1, Stage 2 and Stage 3A completion markers. The GPU path read back actual vertex coordinates and checked independent world targets at 0.002 project units. The forced CPU path checked those targets and reported zero GPU-deformed vertices. Localized framebuffer checks measured a cyan gain of 72 in each mode. Independent processes reopened the exact saved artifacts after the producers exited. Source, executable, configuration and artifact verification passed.

| Gate | Disposition |
| --- | --- |
| Influence planning and rendering | PASS. Full influence rows for four exponents, topology isolation, radius boundary and exterior, reordering and ineligible seeds. Both native zoom settings produced the same expected world targets and overlay. |
| Editing, ownership and transaction | PASS. Identity no-op, attachment switching, interruption and late release, unrelated pending edits, manual Key Edited, isolated Auto Key and registered Undo/Redo. Authored records, peer records, revision, dirty state and history checked where applicable. |
| Solver under owner-approved interpretation | PASS for the separate sheared Warp preview and Escape, genuine rank-one batch rejection, stale-preview and late-release safety, and recovery. The original combined valid-preview-to-solver-invalid-release scenario was **not demonstrated**. Warp samples authored rest positions. Pointer motion does not change the fixed affine Jacobian, and the strict solver rejects rank-one Jacobians even for reachable targets. Numerical guards remain in force. No separate reproducible final-target failure from supported finite input was established. |
| External pinned ownership under owner-approved interpretation | PASS for registered tool denial, direct gesture-start guard rejection at a verified pinned attachment pick, local-to-pinned cancellation, late release and exact source-byte, pending-state and history preservation. An editable pinned stroke undergoing a source revision change is unreachable under the supported ownership model. Session replacement does not demonstrate a source revision change. |
| Regression and persistence | PASS for the focused Stage 1 and Stage 2 regressions, Stage 3A deterministic serialization and separate-process cold reopen. Historical failed fixtures and full mesh-smoke results remain separate evidence. |

Soft Rotate and Scale, transferable deform keys and the remaining Criterion 17 workflows are outside this acceptance. Windows native and D3D12 runtime remain NOT VERIFIED. The PRO-042 Windows native blocker and Issue #309 remain separate.

### PRO-044 Stage 3B soft Rotate and Uniform Scale

**PASS within the verified macOS ARM64 scope.** Independent review approved candidate `a61cc16666970c305548a60951d39c596f5fcbf28c8047b4f563efefede55ad8` against `76bdca8dcf230755ae4518c705b104d4a84a22b7`. Release non-GPU background passed 102/102 at final review. Independent focused native `editor.gpu-ffd-stage-one-smoke` passed 1/1 in Release (6.96 s), Debug (21.36 s) and ASan/UBSan (38.24 s) on that same candidate.

Both Metal GPU and forced CPU deformation modes verified weighted displacement around the explicit-selection pivot, independent world targets at 0.002 project units, GPU coordinate readback in the GPU mode, evaluated overlays, authored keys, history and separate-process cold reopen. Hidden Undo and hidden mesh update synchronized the animation panel revision in both modes. Revision notifications are independent of draw and scoped to the active document session.

The fixture corrections anchored short pointer arms to the independently checked pivot and reserved window width before the animation dock expanded. Pixel checks, tolerances and deadlines were retained. Earlier Debug forced CPU and ASan/UBSan Metal runs stopped at Rotate capture while unexposed. Exposure withdrawal remains unresolved. Passing confirmations establish functional evidence and do not close the historical failures or Issue #309.

PRO-044 remains Partial / PARTIAL, Criterion 17 remains Testing / PARTIAL and professional coverage remains 18/87. Stage 4 requires separate approval. Windows native and D3D12 runtime remain NOT VERIFIED. The PRO-042 Windows-native blocker remains separate.

### PRO-044 soft world-axis scaling

**PASS within the verified macOS ARM64 Release scope.** Soft selection now applies to Animate `ffd.scale_x` and `ffd.scale_y` in addition to Translate, Rotate and Uniform Scale. The previous transform restriction was removed from the soft-selection availability and gesture paths; horizontal and vertical pointer seeds are aligned to their respective world axes. The math fixture verifies that axis scaling preserves the orthogonal world coordinate and that zero and full falloff weights remain exact.

Focused validation on the local candidate based on `928ec7e`: `foundation_tests` passed 92/92; `Math.Ffd*` passed 5/5 including `FfdSoftAxisScalingPreservesTheOtherWorldCoordinate`; native macOS ARM64 Release `editor.gpu-ffd-stage-one-smoke` passed 1/1 in 10.73 s with Metal GPU and forced CPU deformation modes; `editor.workspaces` (4.18 s), `editor.preferences` (1.63 s) and `editor.gpu-ffd-foldover-playback-smoke` (3.41 s) passed. Debug and ASan/UBSan were not rerun for this increment.

PRO-044 remains Implemented / PASS within its previously verified macOS scope; Criterion 17 and Issue #196 remain Testing / PARTIAL. Professional coverage and the requirement denominator are unchanged. Historical exposure and timeout incidents remain open, Issue #309 remains separately tracked, and Windows native editor and D3D12 runtime remain NOT VERIFIED.

### PRO-044 Stage 4 FFD pose paste and key transfer

**PASS within the verified macOS ARM64 scope.** Independent review accepted source/test patch SHA-256 `608ee8d4845ca90a74beaad0c39747e07d182b1c23b8cd856575659bed25f431` against `d5dd93e921605425d38ca979da4a26ab984182c8`. Release background passed 102/102. Focused native passed 1/1 in Release (9.75 s), Debug (26.24 s), and ASan/UBSan (42.53 s). Both deformation modes completed pose paste, key transfer, rejection checks and separate-process cold reopen. Candidate and binary and configuration checks matched.

Acceptance covers same-mesh Animate pose paste, manual Key Edited and isolated Auto Key, same-rig cross-clip deform keys, named write scope, atomic collision, stale context, pinned ownership, clip boundary and defensive tick-overflow rejection. The fixture verifies the transferred destination pose after reopening and exact history and state preservation where applicable.

Earlier fixtures failed on an incorrect key ID expectation and an unbound mesh tool after returning from character preview. The diagnosed mesh remained visible with three vertices. The fixture now selects the source attachment and invokes the registered vertex tool before evaluating it. Historical exposure failures remain open and separate from these fixture corrections. PRO-044 remains Partial / PARTIAL, Criterion 17 remains Testing / PARTIAL and coverage remains 18/87. Windows native and D3D12 runtime remain NOT VERIFIED.

### PRO-044 evaluated foldover overlay

**PASS within the verified macOS ARM64 scope.** Independent review accepted source/test patch SHA-256 `5c4edc4c8d62a8e2d18e14bf53f070c79ea460f22b4ae410dcb5087ad588954a` against `63417cd95f83e03d5463b7c8cb6b7ceb6c2dfa93`. Independent Release non-GPU background passed 103/103. Focused native `editor.gpu-ffd-stage-one-smoke` passed 1/1 in Release (7.57 s), Debug (24.31 s) and ASan/UBSan (40.63 s).

Both Metal GPU and forced CPU modes distinguished local inversion and collapse from shared reflection. Each mode measured 197 inversion and 160 collapse pixels in localized framebuffer checks. Actual GPU readback and independent world-coordinate oracles, authored FFD, explicit playhead changes, Undo/Redo and attachment or session cleanup passed. The overlay preserves document and animation state. Continuous playback and arbitrary heterogeneous skinning reflection are outside the evidence scope.

Historical exposure failures remain open. FFD Reset remains open. PRO-044 remains Partial / PARTIAL, Criterion 17 remains Testing / PARTIAL, and coverage remains 18/87. Windows native and D3D12 runtime remain NOT VERIFIED.

### PRO-044 integrated FFD Reset

**PASS within the verified macOS ARM64 scope.** Independent review accepted candidate `04104c5edb31268ab8bca93efdf72c3a43a0f08e2f37f4dc6b037ea3f173e9e7`. Release background passed 103/103. Focused native passed 1/1 in Release (9.72 s), Debug (29.43 s) and ASan/UBSan (49.95 s) with the unchanged 50-second limit. Both Metal GPU and forced CPU deformation verified Setup Clear to zero, Animate Reset to authored Setup offsets, manual Key Edited, isolated Auto Key, exact history, and separate-process reopen. Source, executable and configuration fingerprints matched.

Earlier failures include a fixture that left Auto Key disabled before the Stage 4 regression and separate spontaneous exposure losses before native capture or a visibility precondition. The fixture restores Auto Key through its registered action. The exposure incidents remain unresolved. PRO-044 remains Partial / PARTIAL and Criterion 17 remains Testing / PARTIAL. Coverage remains 18/87. Windows native and D3D12 runtime remain NOT VERIFIED.


#### Foldover during continuous Animate playback

**PARTIAL.** The independently reviewed unpublished candidate `431028ea2ba53efcfeb3e7d3650fb384f71e93d0dc68559ce05a0bae9038bb94` passed Release non-GPU background 103/103. Focused native Release (3.53 s), Debug (7.18 s) and ASan/UBSan (14.04 s) each failed 0/1 with CTest exit 8 in the normal Metal producer at playback state 3. The inversion capture measured 196 diagnostic pixels. Debug and ASan/UBSan collapse captures measured zero diagnostic pixels. Release produced no collapse pixel result. The cause remains unconfirmed. Forced CPU was unreached. Previously accepted explicit-playhead evidence is preserved. Historical exposure failures remain open. Coverage remains 18/87.

The linked fixture correction retained the prior failure. Collapse was observed at frame 47, tick 36217, and captured at frame 48 at the same tick. Callback completion was frame 50, tick 39599. The PNG contained 163 matching pixels at the triangle centroid, while the old fixture sampled the edge midpoint. The corrected sample uses the independently derived centroid at (-22/3, 24). Patch SHA-256 `539409bb0c0a92420bfbd47b9dfcb43b47060d80e8846167a1850b1ca6328d4e`. Independent Release background passed 103/103 and native Release (11.26 s) and Debug (32.16 s) passed 1/1. ASan/UBSan emitted the playback completion marker in both deformation modes but failed the full test at the unchanged 50-second outer deadline (50.04 s, CTest exit 8). Both paths in each configuration measured 196 inversion and 163 collapse pixels. Native acceptance remains PARTIAL.

The single independent same-candidate ASan/UBSan repeat again completed playback in both deformation modes (196 inversion and 163 collapse pixels per mode), then timed out at 50.03 s under the unchanged 50-second limit. Full native test remains FAIL. Source and build fingerprints matched.

Milestone inspection places both outer timeouts in the final forced-CPU Reset cold reopen, after both playback producers and the preceding eleven cold processes. Neither attempt produced the final Reset cold log. The earlier Reset-only checkpoint took 49.95 s before the new playback segment, which must traverse at least 0.75 s per producer. The available evidence supports cumulative execution cost. No individual hang or renderer defect was demonstrated. The candidate remains unchanged.

The separately approved playback CTest entry passed independent ASan/UBSan in 16.99 s, with callback delivery and 196 inversion and 163 collapse pixels in both deformation modes. The original FFD regression kept its assertions, cold reopen checks and 50-second timeout. It timed out at 50.02 s after forced-CPU transfer cold reopen, before the final Reset cold marker. Aggregate 1/2, CTest exit 8. Exact reviewed candidate `7eb40936e2fa9e5c829fddb809620d3708b9e8dafee2f922315c64aa7c94134c`. Historical exposure and timeout failures remain open.

The delayed log from the preceding timeout confirms that the final forced-CPU Reset process verified its pose and exited cleanly after the outer deadline. The harness hashed the 167 MiB sanitizer executable 14 times. CMake SHA-256 took 0.39 s per hash versus 0.12 s for the identical digest using the existing Python interpreter. The independently reviewed test-driver correction preserves all hash boundaries, artifact checks, assertions and deadlines. Independent ASan/UBSan passed 2/2 on candidate `05a388ad05a5bcb773092f0238be02276e0562666611b56395934dd190cdcc81`. The original regression completed both Reset cold reopens in 45.75 s and dedicated playback completed both modes in 17.19 s with 196 inversion and 163 collapse pixels each. Earlier timeout and exposure incidents remain recorded.

The same candidate passed independent Release and Debug on both CTest entries, with unchanged 50-second limits. Original regression and dedicated playback times were 9.78 s and 3.37 s in Release, and 27.72 s and 9.10 s in Debug. Both deformation modes completed the original Reset cold reopen and measured 196 inversion and 163 collapse pixels in dedicated playback. Source and build fingerprints matched. Historical timeouts and exposure failures remain open.

**Final Lead PASS for the verified macOS ARM64 playback scope.** Both CTest entries passed on the same independently reviewed candidate in Release, Debug and ASan/UBSan. The earlier timed-out and unexposed runs remain open evidence. Criterion 17 remains Testing / PARTIAL and professional coverage remains 18/87.

### Beacon Phase 07 reference workflow

**PASS in the verified macOS ARM64 Release scope.** Independent review accepted the reconciled test patch `8c7bd84d3b7694f102327b500b11dc5739b39eda3e78a9fec915402e59949112` on base `18778d6e46530e664199cdfc63c2788779337d98`. Release non-GPU background passed 103/103. Native `editor.gpu-beacon-reference-smoke` passed 1/1 in 3.83 s within its 50-second deadline.

The same document carried rig ownership, topology and UV editing, a locked master weight stroke, played animation and isolated FFD Auto Key into a separate-process reopen in both Metal GPU and forced CPU modes. The native test checked exact persisted records and clean reopened history. The Metal cold consumer read back actual GPU vertices at the authored and intermediate ticks. The independent FFD delta and interpolation oracle uses pre-edit evaluated skinning as its baseline.

Earlier topology, source-curve, post-commit synchronization and midpoint failures remain in historical evidence. Previous timeout and exposure incidents remain open. Criteria 15–17 remain Testing / PARTIAL, professional coverage remains 18/87, and Windows native D3D12 remains NOT VERIFIED.

### PRO-044 Criterion 17 evidence reconciliation

**Testing / PARTIAL.** The [§20 FFD contract](../phases/PHASE_07.md#20-ffd-editing-experience) remains open. The focused checkpoints below passed in Debug, Release and ASan/UBSan on macOS ARM64 with Metal presentation in normal GPU and forced CPU deformation modes.

| §20 acceptance | Published checkpoint and scoped evidence |
| --- | --- |
| Reset in Setup and Animate | [6946a40](https://github.com/aydinuzmez/DynaMo2D/commit/6946a408e1d1c226d439d8c66d1eeb79c9d1082d) · [Integrated FFD Reset](#pro-044-integrated-ffd-reset) verifies zero Setup offsets, Animate restoration to authored Setup offsets, Key Edited, isolated Auto Key, exact history and separate-process reopen. |
| Evaluated deformation visualization during real Animate playback | [2f83a98](https://github.com/aydinuzmez/DynaMo2D/commit/2f83a98eb31ba5922a5c6fca6ab12b4a4266b492) · [Continuous playback foldover](#foldover-during-continuous-animate-playback) verifies normal, locally inverted and collapsed states in presented frames. The existing regression retained its 50-second limit and passed in all three configurations on the final candidate. Whole-character reflection discrimination is recorded in the [evaluated overlay checkpoint](#pro-044-evaluated-foldover-overlay). |

Remaining closure work:

- Reconcile complete §20 coverage against existing evidence for noncommuting stack order, preview-to-commit consistency and reflected-rig CPU/GPU vertex positions. Identify and execute any missing accepted cases. Beacon's Release GPU readback is evidence for its fixture and scope.
- The combined solver scenario identified in [#196](https://github.com/aydinuzmez/DynaMo2D/issues/196) remains unverified. Preserve the approved ownership interpretation for the unreachable editable pinned-source stroke case.
- Preserve the earlier 50-second timeouts and spontaneous exposure losses as unresolved historical incidents. [Issue #309](https://github.com/aydinuzmez/DynaMo2D/issues/309) remains separately tracked.
- Windows native editor and D3D12 runtime remain NOT VERIFIED. Hosted Windows build/test results are recorded separately.

### PRO-085 Criterion 18 evidence reconciliation

**Done / PASS in the verified macOS ARM64 Release scope.** The [§21 Warp contract](../phases/PHASE_07.md#21-warp-and-nested-warp-experience) is satisfied in this scope. These published checkpoints passed the focused macOS ARM64 Release `editor.gpu-nested-warp-smoke` with Metal presentation in normal and forced CPU deformation modes.

| Published checkpoint | Native evidence within the verified scope |
| --- | --- |
| [160f0fe](https://github.com/aydinuzmez/DynaMo2D/commit/160f0fe4c950e21a137ea43875753ae3b4e80495) · Nested viewport selection and editing | 1/1, 2.67 s. Distinct parent, child, active and inactive lattice indicators, selection of coincident lattices, control-point drag, unchanged other lattice and hierarchy, and one-command Undo/Redo. The indicator oracle checks submitted geometry colors. |
| [0047e8d](https://github.com/aydinuzmez/DynaMo2D/commit/0047e8d7c8dc8b38e2248be3f65fa6e336e9c147) · Animate keying and playback | 1/1, 1.66 s. Parent Key Edited, child Auto Key, clip/playhead cancellation and late-release rejection, exact history, and interpolated mesh change observed after frame presentation. |
| [88d931e](https://github.com/aydinuzmez/DynaMo2D/commit/88d931e2677edc736a540ba4e0e674c5fcabb62c) · Warp Reset | 1/1, 1.70 s. Setup clear to zero and Animate reset to a nonzero Setup offset through Key Edited and Auto Key. Verified no-op, unchanged Setup record during Animate reset, and Undo/Redo in the tested scope. |
| [a73b588](https://github.com/aydinuzmez/DynaMo2D/commit/a73b58814b9f58e5c08ba7daaeb810b9490f430b) · Warp soft selection | 1/1, 1.66 s. Setup virtual neighbors and Animate authored neighbors move with falloff. Verified half-weight movement, active-lattice isolation, hard selection preservation, stale-drag cancellation and atomic history. |
| [4979d29](https://github.com/aydinuzmez/DynaMo2D/commit/4979d29f2defa7528cf45def06a2e40576d2c043) · Warp creation from an attachment | 1/1, 2.51 s. Setup creates a root Warp on the selected mesh attachment's master and creates a nested Warp under its parent. Verified lattice resolution, interpolation, strength and enabled state at creation, cancellation and exact Undo/Redo. |

| [aab821b](https://github.com/aydinuzmez/DynaMo2D/commit/aab821baa1872ba22eab03bf527b16a362b4b8c8) · Remaining authoring scenarios | 1/1, 3.11 s total, covering both deformation modes. Checked additional target assignment/removal, the unchanged primary mesh during target edits, multi-control edit and atomic history, and post-creation settings. [Foundation CI](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49993621211) passed all four jobs on this SHA. |

#### §21 acceptance matrix

| §21 requirement | Evidence and limits |
| --- | --- |
| Create Warp deformers | Verified from a selected mesh attachment through Add Warp, including cancellation and history (`4979d29`). |
| Assign supported meshes | Verified additional target assignment and removal through Edit Warp Targets, evaluated geometry restoration, and primary/target record isolation (`aab821b`). |
| Configure lattice resolution | Verified at creation and by editing an empty nested lattice with exact history (`4979d29`, `aab821b`). The existing resolution migration guard for lattices with child records remains in force. |
| Select lattice control points | Verified pointer selection on parent and child lattices (`160f0fe`). |
| Manipulate control points | Verified point offsets from routed drags, unaffected other lattice, and exact Undo/Redo (`160f0fe`). |
| Multi-select control points | Verified modifier selection of two points, their exact offsets, untouched control preservation and one history entry (`aab821b`). |
| Supported soft selection | Verified half-weight falloff in Setup and Animate, isolation and history (`a73b588`). |
| Configure interpolation | Verified exact interpolation at creation and after editing, with combined evaluated settings evidence (`4979d29`, `aab821b`). |
| Edit strength | Verified exact strength at creation and after editing, with combined evaluated settings evidence (`4979d29`, `aab821b`). |
| Create nested relationships | Verified root and nested creation, parent IDs and exact history (`4979d29`). |
| Inspect parent-child relationships | Verified parent/child selector identities and named viewport status (`160f0fe`). |
| Enable or disable supported stages | Verified disabled and enabled Warp records and evaluated geometry across property edit and Undo/Redo (`aab821b`). [a9509ac](https://github.com/aydinuzmez/DynaMo2D/commit/a9509ac9f4d621c104fbf122ad8e83a1b3fa516f) verifies the enabled bit in isolation, mesh restoration and exact Undo/Redo. |
| Animate Warp controls | Verified Key Edited, interpolated mesh change after Metal frame presentation, and stale clip/playhead cancellation (`0047e8d`). |
| Auto Key | Verified child control Auto Key and exact Undo/Redo (`0047e8d`). |
| Reset deformation | Verified Setup clear, nonzero Animate Setup restore, Key Edited, Auto Key and Undo/Redo (`88d931e`). |
| Display over textured character and distinguish active, inactive, parent and child lattices | Native Metal presentation, textured scene items and submitted indicator geometry colors are covered. [a9509ac](https://github.com/aydinuzmez/DynaMo2D/commit/a9509ac9f4d621c104fbf122ad8e83a1b3fa516f) verifies all four indicator states directly over rendered texture using a same-camera hidden-attachment control. |
| Understandable nested selection, no separate editing window, established interaction model | Verified selection between coincident lattices, named feedback, modifier selection, routed pointer drags and registered key/history actions in the main viewport (`160f0fe`, `0047e8d`, `aab821b`). |

### PRO-085 final macOS acceptance

Independent review passed for editor/test diff SHA-256 `a56187454d0bcf05b3d0f05465ef2cfaba40a225e6a52df79ade2a74411cd44d` on `aab821b`. macOS ARM64 Release `editor.gpu-nested-warp-smoke` passed 1/1 in 4.51 s with Metal presentation in both deformation modes. Parent and child indicators matched 10/24 and 12/14 probes respectively in each mode. Matching pixels require both state colors within six sRGB levels and at least 24 levels of attachment contribution against a same-camera hidden-attachment control. Bone and wire overlays are suppressed only in the fixture during capture. The first run with unrelated overlays failed the parent pixel check and remains recorded. The registered properties dialog toggled only the enabled bit, with mesh restoration and exact history. Final Lead acceptance is **PASS** for PRO-085 and Criterion 18 within macOS ARM64 Release. [Published fixture](https://github.com/aydinuzmez/DynaMo2D/commit/a9509ac9f4d621c104fbf122ad8e83a1b3fa516f). Core coverage advances to **19/87 (21.8%)**. Windows native and D3D12 runtime remain NOT VERIFIED.

## PRO-086 Criterion 19 evidence reconciliation

Scope: [Phase 07 §22](../phases/PHASE_07.md#22-deformer-stack-interface), [Issue #198](https://github.com/aydinuzmez/DynaMo2D/issues/198). Criterion 19 is Done / PASS in the verified macOS ARM64 Release scope. PRO-086 is Implemented / PASS in the same scope. The coverage reconciliation grants one Core credit after PRO-087, bringing total verified Core coverage to 21/87.

Reviewed source snapshot `69eec5d706d46b60071120b54986b0120d57684e`, based on develop `8e6b30149a36128af0a75e3ee3d22142dc2b4f8e`, passed independent review and the complete macOS ARM64 Release `editor.gpu-stack-controls-smoke` once (1/1, 4.73 s). The required markers completed in both normal Metal deformation and forced CPU fallback with Metal presentation. The candidate adds implicit-stage preview selection by kind, viewport Warp controls, and Setup FFD offset editing with exact Undo and without materializing the stack. Candidate source, editor binary and test configuration were verified before and after execution. This is a macOS ARM64 Release functional PASS for §22. The source was published in [9cb556d](https://github.com/aydinuzmez/DynaMo2D/commit/9cb556d83001ab7cb85e7c0770b4b44a5e30065f). Windows native editor and D3D12 runtime verification are tracked separately. Existing evidence covers the full PRO-086 contract for the macOS release target.

| §22 requirement | Scoped evidence |
| --- | --- |
| Display Skinning, FFD, Warp and Affine stages, nested relationships, supported parameters, enabled state, strength and order | The production dock and order editor expose explicit stack rows, affine matrix/translation and Warp ancestry. The dock smoke checks stage selection, action linkage and property writes. The native smoke verifies implicit FFD → Warp → Skinning rows at full strength, with no authored stack or history changes. |
| Add and remove supported stages | The order dialog adds and removes Affine stages. The native smoke verifies exact records and history. FFD and Warp stages use existing bindings and lattices and can be bypassed by disabling the stage. |
| Enable, disable and edit supported properties | The native smoke independently checks Warp strength (one to one quarter while enabled), bypass and re-enable (strength held at one quarter), with exact records and one history entry per Apply. A constant bilinear offset gives mesh-local expectations of (16, −12), (4, −3), and (0, 0). Apply, Undo and Redo passed in macOS ARM64 Release with Metal readback and forced CPU evaluation (1/1, 4.59 s). Maximum position error was 2.96578e-6 project units across both paths at a 0.002 tolerance. The native smoke edits all six Affine parameters through the dialog, verifies exact records and one undo entry, and compares the resulting positions after Apply, Undo and Redo against independent component formulas. Maximum error was 5.11979e-6 project units on the Metal path (including CPU comparison) and 3.56422e-6 on forced CPU, with a 0.002 tolerance. |
| Reorder valid stages without changing evaluation semantics | [Numerical reorder checkpoint](https://github.com/aydinuzmez/DynaMo2D/commit/a2cfa06c4342d85c9e04c3d1479cde5594eac7a8) checks noncommuting translation and scale with independent expectations, Metal readback, forced CPU evaluation and exact Undo/Redo. |
| Inspect intermediate results | Native smoke checks the wireframe in bind and posed placement, 85 framebuffer edge probes per path, and cleanup on context changes. The shared-attachment fixture keeps two attachments of one mesh visible and checks that switching hierarchy selection retargets stage preview and Warp editing, clears the previous overlay, and preserves the mesh and history. macOS ARM64 Release passed 1/1 in 4.41 s, with both Metal and forced CPU deformation. |
| Select related viewport controls and edit FFD offsets | The dock opens contextual Animate FFD controls and the hierarchy-selected child Warp. [Setup FFD checkpoint](https://github.com/aydinuzmez/DynaMo2D/commit/e4b3f43444fe4392663a5c82fb0dff1ac0768592) adds numeric X/Y editing for existing bindings. macOS ARM64 Release `editor.gpu-stack-controls-smoke` passed 1/1 in 3.76 s with Metal readback and forced CPU evaluation. It verifies a changed evaluated mesh, exact binding records, unchanged full rest mesh record, one history entry, and Undo/Redo. |
| Prevent invalid order and explain rejection | The native smoke asserts rejection in both directions across terminal Skinning, matching the Command API rule. Rejections preserve document records, revision, dirty state and history. The dialog also explains attempted Skinning property edits and removal of fixed stages. These checks, Affine parameter edits and implicit rows passed in the macOS ARM64 Release smoke (1/1, 3.87 s) with Metal and CPU fallback. |

Windows x64 Editor and Headless passed in [Foundation 50012642633](https://github.com/aydinuzmez/DynaMo2D/actions/runs/50012642633) on the Setup FFD checkpoint. Direct Windows native editor verification and D3D12 runtime remain NOT VERIFIED.

## PRO-087 macOS acceptance

Criteria 20 and 21 passed [Phase 07 §23 and §24](../phases/PHASE_07.md#23-custom-rig-controls) within macOS ARM64 Release. The independent review and combined `editor.gpu-rig-control-authoring` acceptance passed (1/1, 4.19 s wall time) after Metal presentation. The same local Release build passed 104/104 Foundation-filtered background tests.

- The supported Vector workflow uses paired scalar X/Y channels. Setup creates both in a single transaction. Animate keys the two channels through the existing Timeline path. The fixture verifies exact records, Undo/Redo and persistence. There is no project format change.
- The Driven Parameters editor supports editing numeric response keys in a table and probing the selected relationship's contribution on the graph. It uses the runtime response sampler. The fixture independently checks the composed target values 337/144 and 181/144 before and after bypass or removal, at a 1e-10 tolerance, as well as restoration via Undo.
- The fixture creates fan-in and fan-out through the registered target picker and verifies rejection of a cycle and an invalid discrete contribution. It checks atomic rejection and exact re-encoding after a clean project load.
- Hosted Windows build/test evidence is recorded independently. Windows native editor verification and D3D12 runtime remain NOT VERIFIED.

Earlier Criterion 20 scoped evidence is retained below.

The Setup Rig Controls dock creates and edits scalar, Boolean and discrete controls through registered actions. Names, groups, Setup values and ranges commit with guarded history. Independent review and macOS ARM64 Release `editor.gpu-rig-control-authoring` passed (1/1, 1.31 s) after first Metal presentation, covering all three kinds, cancellation and Undo/Redo. The Animate dock Reset stages the selected control’s Setup value for Key Edited or keys it immediately with Auto Key. The focused macOS ARM64 Release smoke passed 1/1 in 1.42 s, with exact clip Undo/Redo, no-op handling and unrelated pending edit preservation. Rig Controls shows whether the selected clip has a key at the playhead or on other frames. Independent review and the macOS ARM64 Release smoke passed (1/1, 1.66 s), verifying playhead, clip and mode transitions with unchanged revision and history. The dock now offers Animate Value and Key Edited. Independent review and macOS ARM64 Release native smoke passed 1/1 in 1.77 s, verifying the scalar slider, cancellation, pending edits, Key Edited, Auto Key and exact Undo/Redo without changing Setup. Boolean and discrete Animate workflows also passed the focused macOS ARM64 Release smoke (1/1, 1.95 s). The fixture drives the checkbox and integer field, verifies pending and exact stepped keys through Key Edited and Auto Key, and checks one undo entry per commit, exact Undo/Redo and unchanged Setup. The supported 2D vector workflow uses [paired scalar controls](../architecture/DEFORMATION.md). Add Rig Control creates named X and Y components with independent Setup values and a common group and range in one guarded transaction. The existing scalar editors and key commands animate each component. Independent review and the complete macOS ARM64 Release panel smoke passed (1/1, 2.55 s), including exact pair creation and batch keying with Undo/Redo. The project format and scalar channel model are unchanged. |


## PRO-001 multi-skeleton acceptance

The complete registered PRO-001 requirement passed on macOS ARM64 Release after Metal presentation. Independent review and focused `editor.gpu-multiple-skeletons-smoke` passed (1/1, 0.85 s). The production New Skeleton and New Bone actions created two independent rigs with equally named child bones. The Inspector edited the skeleton origins independently, and the evaluated world-space bone tip checks used an explicit 40-unit bone length and independently calculated positions. The fixture verified exact root translations, Tree selection by stable ID, independent Inspector edits on both rigs, and exact Undo/Redo without peer writes. Windows native editor and D3D12 runtime remain NOT VERIFIED. The broader integrated main window criterion remains PARTIAL.

## PRO-002 asset registry and image relinking acceptance

**Implemented / PASS on macOS ARM64 Release.** Independent source review passed. The focused `editor.attachment-authoring` test passed 1/1 in 9.35 s with Metal using the 45 s test deadline. The project asset browser reported the missing PNG. Find in Folder resolved the exact registered filename, and Relink Image restored a missing linked image in a Save As project through the file picker. The fixture checked the stable asset ID, exact Region reference, exact PNG bytes, Undo/Redo, and persisted portable references after closing and reopening the project. Both relink completion markers were present.

A preceding run emitted both PRO-002 markers, then failed the pinned-character Tree filter check later in the same test. The failure remains separate regression evidence. Windows native editor and D3D12 runtime remain NOT VERIFIED. The broader [Criterion 32](https://github.com/aydinuzmez/DynaMo2D/issues/211) remains Testing / PARTIAL.

## PRO-008 viewport navigation and display options acceptance

**Implemented / PASS on macOS ARM64 Release.** Independent review passed. The native Metal `editor.gpu-input-smoke` passed 1/1 in 2.32 s. At device pixel ratio 2, the fixture verified 1700 × 1066 framebuffer readback, different bounds for Frame Selection and Zoom To Fit, mirrored rendering (871,933 changed pixels matching their reflected counterparts within three RGB byte values), selection overlay changes (16,995 pixels), and the same object selected through the reflected pointer path. The fixture checked unchanged authored revision and undo/redo depths. The existing gesture, pan and transform regressions remained active. The fixture activates its own host if exposure is absent before a capture. The earlier capture failure after exposure withdrawal remains recorded separately from this pass.

The broader [Criterion 7](https://github.com/aydinuzmez/DynaMo2D/issues/186) remains Testing / PARTIAL. Windows native editor and D3D12 runtime remain NOT VERIFIED.

## PRO-059 PNG import and replacement acceptance

**Implemented / PASS on macOS ARM64 Release with Qt/Metal.** Independent review passed. The complete `editor.attachment-authoring` regression passed 1/1 in 9.71 s. The production Asset Browser registered a project-local 1 × 1 PNG, displayed its dimensions, and verified exact import Undo/Redo. Replacing a missing linked image with a distinct 2 × 3 PNG retained the asset ID and Region record. The new texture produced 34,837 red, 63,673 green and 35,844 blue pixels in Metal framebuffer readback. Replacement Undo/Redo and project reopen preserved the expected records, dimensions and PNG bytes. A malformed PNG produced an explicit message and preserved the asset, Region record, revision, dirty state and both history depths.

The first capture returned no replacement pixels because its authored slot had no active skin mapping. Adding a default skin to the fixture activated the Region. A later run passed the PRO-059 marker and then failed the separate existing green-front painter-order check. Both runs remain separate evidence. The unchanged reviewed candidate passed the complete regression on the next run. This verifies registered PNG import and distinct-file replacement. Windows native editor and D3D12 runtime remain NOT VERIFIED. [Criterion 32](https://github.com/aydinuzmez/DynaMo2D/issues/211) remains Testing / PARTIAL.

## PRO-057 operational metrics acceptance

**Implemented / PASS on macOS ARM64 Release with Qt/Metal.** Independent review passed. The focused `editor.diagnostics` test passed 1/1 in 0.74 s following Metal presentation. It verified exact authored project counts, selected mesh and region vertices and triangles, resolved texture dimensions, inactive skin feedback, clean history and project-session replacement. The panel also presents last-frame draw, triangle and GPU deformation counts and estimated GPU scene memory. The test checks display of frame metrics. Shared-instance aggregation was reviewed in source. Broader settings and scalability remain PARTIAL. Windows native editor and D3D12 runtime remain NOT VERIFIED.

Early fixture runs exposed missing test-directory setup and an implicit fallback skin that the Next Skin action treats as unselected. The final fixture creates its directory and explicitly selects the initial skin. A separate attachment test run failed the existing green-front check before reaching Diagnostics. The original attachment test remains unchanged and that result is retained.

## PRO-014 Welcome and recent projects acceptance

**Implemented / PASS on macOS ARM64 Release with Qt/Metal.** Independent review passed. The focused `editor.welcome` test passed in 0.82 s after verified first presentation. Keyboard activation through File > Welcome opened an editable, untitled two-bone rig. The fixture checked the authored hierarchy, bone length, and single history entry. It saved the example, opened a fresh document, and reopened the saved project through the accessible recent-project list with clean history. Welcome uses the existing unsaved-change confirmation and persistent recent-project settings. The broader [Criterion 1](https://github.com/aydinuzmez/DynaMo2D/issues/180) remains PARTIAL. Windows native editor and D3D12 runtime remain NOT VERIFIED.

Foundation [50103327172](https://github.com/aydinuzmez/DynaMo2D/actions/runs/50103327172) passed Windows Headless and failed Windows Editor on the previous SHA when `editor.diagnostics` timed out in both configurations. Both presentation-dependent tests now carry the existing GPU label. The unchanged hosted background selector excludes them, while focused macOS Release native verification passed 2/2 with the original 20 s deadlines.

## PRO-009 persistent numbered selection groups

**Implemented / PASS on macOS ARM64 Release with Qt/Metal.** Independent review passed. The focused native tests `editor.selection-groups` (0.63 s) and `editor.gpu-input-smoke` (1.95 s) passed 2/2. Existing numbered shortcuts store ordered object IDs in project settings through an undoable command. The fixture checks keyboard storage, exact Undo/Redo, project isolation, save/reopen, replacement recall with Rotate in Setup, additive recall with Translate in Animate, and deleted-member filtering. Recall leaves revision, dirty state and history unchanged. The first presentation-gated run reached a focused widget that suppressed shortcut dispatch. The fixture clears widget focus before delivering viewport keyboard events, preserving production focus routing. Component selection remains tool-specific. Windows native editor and D3D12 runtime remain NOT VERIFIED.

## PRO-055 configurable skeleton ghosting

**Implemented / PASS on macOS ARM64 Release with Qt/Metal.** Independent review passed. `editor.gpu-ghosting-smoke` passed in 1.01 s and the existing `editor.gpu-animation-smoke` passed in 0.89 s. Animation > Ghost Skeleton Options configures up to four previous and four next samples, frame spacing, and opacity. The fixture uses the production options dialog and verifies expected sample ticks initially and on a presented frame during live playback. Preview sampling leaves the active pose untouched. Pending bone edits preserve the sampled ghosts, authored clip, revision, and both history depths. Switching to Setup clears ghosts. The opacity control value was checked. Pixel-level opacity, editable colors, and textured ghosts are outside this evidence. The broader [Criterion 25](https://github.com/aydinuzmez/DynaMo2D/issues/204) remains PARTIAL. Windows native editor and D3D12 remain NOT VERIFIED.

## PRO-048 Dopesheet retiming and selected-key acceptance

**Implemented / PASS on macOS ARM64 Release Qt/Metal.** Independent review passed. The focused `editor.gpu-dopesheet-smoke` passed in 1.34 s and the existing `editor.gpu-animation-smoke` passed in 0.96 s. Scale Selected Key Times now applies to keys across channels, anchored at the earliest selected tick. The test seeds two selected channels, exercises the registered dialog at factors 0.5, 2 and 3, and verifies an exact 48,000 to 24,000 tick change on both channels at 0.5. It verifies cancellation, atomic range and collision rejection, retained filtered selection, one history entry, and exact Undo/Redo. The existing native animation regression covers marquee selection, channel filtering, drag retiming, copy/paste, collision rejection and deletion. Wider [Criterion 23](https://github.com/aydinuzmez/DynaMo2D/issues/202) workflow acceptance remains PARTIAL. Windows native editor and D3D12 remain NOT VERIFIED.

## PRO-056 read-only preview and evaluation

**Implemented / PASS on macOS ARM64 Release Qt/Metal.** Independent review and focused native tests passed 3/3. Animation Mix preview verified weights of 0%, 25%, 75%, and 100% against authored Idle and Locomotion tracks (0.90 s). Closing restored the source pose, clip and tick. The existing attachment workflow verified skin substitution through actual Metal pixels and restored the original skin (10.97 s). The constraint workflow verified transient IK pose displacement and Escape restoration (3.33 s). The fixtures checked authored records, revision, dirty state and both history depths. An earlier run attempted to observe live preview from a slider with tracking disabled and separately encountered the known green-front capture failure. Those failed results are retained. The final constraint evidence uses the existing Inspector scrub. Broader playback and demo criteria remain open. Windows native editor and D3D12 runtime remain NOT VERIFIED.

## PRO-049 Graph curve authoring

**Implemented / PASS on macOS ARM64 Release Qt/Metal.** Independent review passed. The native animation fixture verifies atomic numeric interpolation and Bézier handle edits across selected channels, invalid handle ordering, exact Undo/Redo, direct handle dragging on the active curve, and selected-channel overlay population after filtering and restoring channels. Secondary paths use the same curve evaluator and share a key-based vertical range. The fixture checks overlay population. Framebuffer appearance and graphical handle dragging on secondary curves remain outside this evidence. The full animation smoke passed in 1.06 s. One final-candidate Dopesheet run failed at the existing Cancel fixture, and the unchanged focused recheck passed. Earlier animation test attempts encountered widget focus left by the newly added dialog. The fixture restores viewport shortcut context without changing production routing. The broader [Criterion 24](https://github.com/aydinuzmez/DynaMo2D/issues/203) remains PARTIAL. Windows native editor and D3D12 remain NOT VERIFIED.

## PRO-013 editor settings and shortcuts

**Implemented / PASS on macOS ARM64 Release Qt/Metal.** Independent review passed. The native preferences test passed in 1.64 s and the existing viewport input smoke passed in 2.40 s. Settings > Viewport Preferences exposes seven controls with accessible names and keyboard activation. The fixture verifies that Cancel preserves live and stored values, Apply persists every exposed setting in a separate QSettings read, Restore Defaults persists the original defaults, and the project revision, dirty state and history remain unchanged. The same fixture verifies shortcut search, alternative bindings, conflict explanation, profile import/export, profile switching, persistence, and immutable DynaMo Default restoration. The settings test reads the persisted store within the same process. Broader Phase 07 preference categories and diagnostics remain PARTIAL. Windows native editor and D3D12 runtime remain NOT VERIFIED.

## PRO-058 timing transforms and key reuse

**Implemented / PASS on macOS ARM64 Release Qt/Metal.** Independent review passed. The Dopesheet fixture passed in 1.51 s, the animation fixture in 1.12 s, and the mix preview fixture in 1.04 s. The test checks multi-channel scaling and exact key-time offset from 0 / 24,000 to 2,000 / 26,000 ticks, rejection of a negative offset before the clip start, and reversal within the selected span with stable IDs and authored interpolation. Copy and stepped paste reuse two channels in a compatible clip at ticks 30,000 and 54,000. The fixture checks values, stepped interpolation, atomic collision rejection, source preservation and exact Undo/Redo. Broader Dopesheet and Graph criteria remain PARTIAL. Windows native and D3D12 runtime remain NOT VERIFIED.

## PRO-038 manual and automatic triangulation

**Implemented / PASS on macOS ARM64 Release.** Independent review reconciled the stale registry with the [accepted Criterion 15 rows](#criterion-15-acceptance-matrix). The production dialog exercises [authored nested rings and retained edges](#criterion-15-authored-contour-input), [unsplit constraints and contour contacts](#criterion-15-unsplit-constraints-and-contour-contacts), and [automatic rebuild of nested alpha contours](#criterion-15-nested-alpha-contours-and-tree-filter-tracing). Checks cover exact retained vertices, edge incidence, winding, filled UV area, atomic invalid-input rejection, and exact Undo/Redo within the supported 3–256 vertex range.

At source SHA `018834a5b7ab3bd1d3673c83b11d3cda8664130e`, the three focused triangulation CPU tests passed. Native `editor.gpu-viewport-topology` passed in 21.73 s, exercising standalone and embedded meshes, Metal and forced CPU deformation paths, and pinned denial. Source and pinned consumer hashes remained identical. This reconciliation changes only evidence and status records. Criterion 15 remains Testing / PARTIAL. Historical exposure under [#309](https://github.com/aydinuzmez/DynaMo2D/issues/309), Tree-filter and alpha-dialog incidents remain open. Windows native editor and D3D12 runtime remain NOT VERIFIED.

## PRO-039 image alpha tracing and hull generation

**Implemented / PASS on macOS ARM64 Release.** Independent review reconciled the registry with the [trace parameter and cold-reopen evidence](#criterion-15-native-trace-parameter-acceptance), [nested contour rebuild](#criterion-15-nested-alpha-contours-and-tree-filter-tracing), [owner and revision interruptions](#criterion-15-near-collinear-oracle-and-alpha-interruptions), and [native session replacement](#criterion-15-owner-authorized-native-checkpoint). The supported workflow uses grid-sampled image alpha, editable contours and convex hulls. Native checks cover sampled holes and islands, threshold and sampling changes, repeatable triangulation, retained vertex records and exact Undo/Redo. Earlier independent editor processes reopened the persisted traced fixture in Metal and CPU deformation modes.

On `ecd349c2edf4782e563831ba01c018528778e52e`, two focused CPU tests passed and native `editor.gpu-viewport-topology` passed in 21.59 s. The native run confirmed both alpha actions, stale session rejection, and matching before/after source and pinned-consumer hashes. Criterion 15 remains Testing / PARTIAL. The historical exposure, Tree-filter and alpha-dialog incidents remain open. Windows native editor and D3D12 runtime remain NOT VERIFIED.

## PRO-040 native UV and artwork replacement

**Implemented / PASS on macOS ARM64 Release.** Independent review passed. Native `editor.gpu-viewport-topology` passed in 21.08 s. In both standalone and embedded-character authoring, a nonidentity attachment UV adjustment remained intact when the prepared viewport texture changed from 66 × 34 to 7 × 5. Apply, Undo and Redo verified the actual texture dimensions, prepared UVs, stable mesh records and character-local write scope. Standalone and embedded projects each reopened in separate Metal and forced CPU deformation processes. All four compared the expected UV, texture dimensions and ownership records successfully. Both Metal/CPU framebuffer pairs were byte-identical. The ordinary topology run also verified unchanged pinned files. The initial diagnostic invoked reopen with the wrong artifact directory. The corrected handoff used each saved project with its own expected record.

These results supplement the existing [viewport UV editing and transforms](#criterion-15-independent-attachment-uv-record) and [linked invalid artwork](#criterion-15-linked-invalid-artwork-and-hover-interruption) evidence. This checkpoint changes only a native fixture and records. Criterion 15 remains Testing / PARTIAL. The historical exposure, Tree-filter and alpha-dialog incidents remain open. Windows native editor and D3D12 runtime remain NOT VERIFIED.

## PRO-045 native mesh selection

**Implemented / PASS within the verified macOS ARM64 scope.** In Setup Edge mode, select a seed edge and invoke Select Mesh Boundary Loop. The action selects its complete closed outer or hole boundary. Interior edges and ambiguous boundary junctions retain the existing selection.

Independent review passed. The macOS ARM64 Release build succeeded and `editor.gpu-viewport-topology` passed 1/1 in 21.86 seconds. Standalone Metal and linked-character Metal and forced CPU runs each verified exact edge sets for a textured outer boundary, a hole and two separate islands using their known UV extents. All three verified an interior-edge no-op with unchanged authored mesh, revision, dirty state and both history depths. The native fixture also exercises typed geometry picking and topology edits and denies mesh authoring through a pinned source. Existing native FFD Stage 1 coverage exercises exact two-vertex marquee selection through routed viewport input.

Core coverage is **38/87 (43.6%)**. Criterion 15 remains Testing / PARTIAL and [#309](https://github.com/aydinuzmez/DynaMo2D/issues/309) remains separate. Windows native and D3D12 runtime remain NOT VERIFIED.

## PRO-044 full macOS acceptance

**Implemented / PASS on macOS ARM64.** Independent review reconciled [Phase 07 §20](../phases/PHASE_07.md#20-ffd-editing-experience). The unchanged product baseline `1021a4150ef1a1fca9d4ac0d586c2d30aa6247f3` passed four focused Release native tests with Metal presentation in both normal GPU and forced CPU deformation modes. Prior scoped Debug and ASan/UBSan results remain in the stage records above.

| Acceptance | Evidence |
| --- | --- |
| Vertex editing, multi-selection, falloff, translation, rotation and scale | `editor.gpu-ffd-stage-one-smoke` (9.91 s), including Stage 1–3B coordinate oracles, multi-selection and soft falloff. |
| Setup and Animate, Key Edited, Auto Key, copy/paste, transfer and Reset | Same fixture checks isolated channels, exact history and separate-process reopen of the authored artifacts. |
| Actual stack order and reflected rigs | `editor.gpu-stack-controls-smoke` (4.30 s) compares both noncommuting orders and exact history. Maximum world-coordinate errors before and after reorder were 3.42e-6 and 3.15e-6 project units or less in both paths. The reflected FFD fixture checks preview and committed geometry against independent world targets at 0.002 project units using actual Metal vertex readback and CPU fallback. |
| Solver and cancellation | Owner approved the separate sheared Warp preview and Escape plus genuine atomic rank-one rejection for full PRO-044. The combined valid-preview-to-solver-invalid-release sequence remains undemonstrated. Late release and fresh valid recovery are covered separately. |
| Deformation visualization | `editor.gpu-ffd-foldover-playback-smoke` (3.38 s) verifies normal, inverted and collapsed states in presented playback frames. The reflected fixture separates whole-rig reflection from local inversion. |
| End-to-end persistence | `editor.gpu-beacon-reference-smoke` (2.99 s) verifies independent cold reopen and authored and interpolated positions, including Metal readback. |

Core coverage is **39/87 (44.8%)**. This checkpoint updates the professional requirement only. [Criterion 17 / #196](https://github.com/aydinuzmez/DynaMo2D/issues/196) remains Testing / PARTIAL. Historical timeout and exposure incidents remain open, with [#309](https://github.com/aydinuzmez/DynaMo2D/issues/309) tracked separately. Windows native editor and D3D12 runtime remain NOT VERIFIED.

## PRO-026 native slider-driven pose

**Implemented / PASS on macOS ARM64 Release.** Independent review passed. The existing Rig Controls slider keys one scalar, and the existing additive Driven Parameters graph uses it to animate two bone channels over their own authored tracks. No production behavior or project format changed.

The Release editor build passed. `editor.gpu-rig-control-authoring` passed 1/1 in 3.90 seconds on Metal and requires the new completion marker. The production slider and Key Edited action were exercised. Independent viewport bone-tip expectations were (12.25, 20.25) initially and after Cancel and Undo, (12.75, 20.75) in preview and after commit and Redo, and (14.5, 22.5) at the interpolated midpoint, within 1e-9 project units. The fixture verifies unchanged records and history during preview, one history entry for the key transaction, exact clip and driven records after save/reopen, and deterministic serialization. Existing Rig Controls and Driven Parameters assertions remain in the fixture.

Core coverage is **40/87 (45.9%)**. Windows native editor and D3D12 runtime remain NOT VERIFIED.

## PRO-053 animation event authoring

**Implemented / PASS in the verified macOS ARM64 native scope.** Animation Events in Animate creates, edits and deletes named clip markers with None, Boolean, Number and Text payloads through the validated project command. The Dopesheet displays time-positioned markers. The playback callback API delegates to the existing bounded directional event evaluator and exposes overflow.

Independent review found no production blocker. Release build succeeded; focused tests passed 2/2: `Animation.PlaybackMarkersLoopReverseAndIndependentClocks` and `editor.gpu-animation-smoke` (2.18 s). The native fixture asserts typed event records and stable IDs, cancellation, no-op, edit/delete history, exact marker color, deterministic persistence and callback delivery order across forward, reverse and repeat boundaries, including retained callback delivery on overflow. Additional stale-dialog and invalid-input interaction cases are not directly exercised. Unity and Unreal host callbacks remain separate under PRO-075. Windows native and D3D12 runtime remain NOT VERIFIED.

Core coverage is **41/87 (47.1%)**.

## PRO-051 ordered animation layer preview

**Implemented / PASS in the verified macOS ARM64 transient authoring and preview scope.** Preview Animation Mix supports an active base clip plus two ordered compatible layers, independent additive or override modes, and editable start, midpoint and end weights with piecewise-linear interpolation. The weight-curve position can be scrubbed without changing the active clip playhead. Existing crossfade uses the same mixer and retains its single incoming override layer.

Independent review passed. Release build succeeded; focused tests passed 2/2: `Animation.SharedClipPreservesCharacterSetupAndSupportsLayering` and `editor.gpu-mix-preview-smoke` (1.01 s). The native fixture checks distinct noncommuting Y deltas of 15 and 20 for the two mode orders and independently expected curve samples of 7 and 13. Closing restores the active pose, clip and playhead. Authored records, revision, dirty state and both history depths remain exact. The layer configuration is a transient authoring/preview control; persistent layer assets and timed multi-layer playback beyond existing crossfade are not established.

Core coverage is **42/87 (48.2%)**. Broader Criterion 25 remains PARTIAL. Windows native and D3D12 runtime remain NOT VERIFIED.

## PRO-006 bone compensation and inheritance

**Implemented / PASS on macOS ARM64 Release.** Compensated Bone Transform in Setup applies a local translation, rotation and scale change to one master bone and recomputes its direct child bones' local transforms to preserve their world rest transforms. Constraints continue to evaluate normally. Attachment compensation is separate.

Independent review passed. `Rig.AffineInheritanceAndSeparatePoses` and the native Metal `editor.constraint-authoring` test passed 2/2 (native 3.40 s). Independent coordinate expectations check all five authored inheritance modes on a reflected parent. The native fixture checks the compensated child and grandchild basis and origin, unchanged descendant record, one history entry, exact Undo/Redo, save/reopen, and unchanged history and revision for Cancel, identity and singular input. The first fixture invocation inherited Pose mode from the preceding pinned preview and reached the disabled Setup inheritance control. Explicitly entering the fixture's Setup rest context corrected the test precondition.

Core coverage is **43/87 (49.4%)**. Other #307 requirements and Windows native and D3D12 verification remain open.

## PRO-019 transform constraint mapping

**Implemented / PASS on macOS ARM64 Release.** The existing Setup authoring path and deterministic solver support independent translation, rotation, scale and shear influences, affine offsets, local or world target space, mix and ordered writers. Production behavior was unchanged.

The two focused C++ tests passed. Independent world-space origin and basis oracles check each component in isolation at half mix, distinct parent-space and world-space target translations, atomic rejection of an invalid Setup influence, and clamping an overshooting animated influence before mixing. The ordered-writer test asserts that the later target wins and downstream recomputation remains clean. Native Metal `editor.constraint-authoring` passed in 3.38 seconds and covers Setup offset authoring, constraint ordering, animation mix preview and keying, history and persistence. Windows native and D3D12 remain NOT VERIFIED. Other requirements in #307 remain open.

Core coverage is **44/87 (50.5%)**.

## PRO-010 undo, redo and cancellation

**Implemented / PASS on macOS ARM64 Release.** Independent review passed. The registered Undo and Redo menu actions show the next authoritative transaction description. The journal supplies labels for typed commands and a single Edit Project label for mixed batches. Failed and no-op operations leave both the journal and its descriptions intact.

Focused Release verification passed 8/8 (17.29 s), including the native menu label transition through real QAction dispatch and the C++ guarded journal check. The §30 authoring surfaces are covered as follows:

| Surface | Scoped native evidence |
| --- | --- |
| Gestures and brush strokes | Input cancellation and history regression, plus the dedicated [weight binding fixture](#pro-041-weight-binding-and-painting-acceptance). |
| Multi-key operations | [Dopesheet retiming and selected-key acceptance](#pro-048-dopesheet-retiming-and-selected-key-acceptance). |
| Hierarchy and properties | Existing native hierarchy, numeric Inspector and constraint gesture records above, with exact authoring history and cancelled preview restoration. |
| Shared rig operations | Native shared-rig workflow verifies isolated changes and exact history. |
| Deformer Stack and Driven Parameters | [Criterion 19 evidence reconciliation](#pro-086-criterion-19-evidence-reconciliation) and [PRO-087 macOS acceptance](#pro-087-macos-acceptance), including guarded edits and restoration. |

Core coverage is **45/87 (51.7%)**. This acceptance is scoped to macOS ARM64. Windows native and D3D12 runtime remain NOT VERIFIED. Historical native exposure and timeout results remain separate.

## PRO-018 two-bone IK reach

**Implemented / PASS in macOS ARM64 Release.** Setup two-bone IK adds optional axial compression, stretch and rig-unit softness to the existing target, bend and mix controls. Defaults preserve the existing solver and serialized records. The three optional fields are written only when non-default.

Independent review passed. Three focused C++ tests and native Metal `editor.constraint-authoring` passed 4/4. Independent positions verify normal reach 50, stretch to 60, half mix at 55, compression to 5, and eased reach at 50 − 10/e. The tests cover combined stretch and softness around the reach boundary, unchanged transverse scale, scaled-parent rig units, invalid softness rejection and default reflected-parent behavior. The native dialog fixture verifies live tip positions, single-entry Undo/Redo and save/reopen with all three settings enabled.

Core coverage is **46/87 (52.8%)**. Windows native and D3D12 runtime remain NOT VERIFIED.

## PRO-032 point attachments

**Implemented / PASS on macOS ARM64 Release.** In Setup, New Point Attachment creates a marker under the selected slot. The Inspector edits its local transform. The viewport shows its origin and positive X direction when selected. Inspect Evaluated Point reports its world origin and heading. The slot identifies the owning bone, consistent with existing attachment evaluation. Point objects have no texture and do not participate in image ordering. Files containing the new typed record require a reader that understands point attachments.

Independent review and focused C++ and native tests passed 2/2. The native test starts after Metal presentation and covers Cancel, creation, history, local transform edits, evaluated origin and orientation at rest and during Animate, and save/reopen. The C++ test covers atomic rejection of singular transforms and invalid parents. The unchanged wider attachment smoke stopped at its pre-existing green-front pixel assertion with zero matching pixels, as previously recorded in PRO-056, PRO-057 and PRO-059 evidence. That regression remains open and separate from the focused point acceptance.

Core coverage is **47/87 (54%)**. Windows native and D3D12 runtime remain NOT VERIFIED.

## PRO-004 named organization groups

**Implemented / PASS on macOS ARM64 Release.** Selection Groups stores named project-local memberships for the current hierarchy selection. Artists can create, replace, rename, delete and recall groups, including additive recall. Membership uses persistent object IDs in project settings. Edits use one guarded project transaction and recall leaves the project unchanged. Groups preserve hierarchy, rig bindings and transforms.

Independent review and focused tests passed 2/2. The native Metal selection-groups fixture passed in 1.59 seconds, exercising the dialog, history, save/reopen, additive recall and unchanged member records. The native [Criterion 9 hierarchy evidence](#criterion-9--functional-hierarchy-authoring) covers filtering and hierarchy operations. The C++ hierarchy fixture also passed. Windows native and D3D12 remain NOT VERIFIED.

Core coverage is **48/87 (55.1%)**.

## PRO-007 reference images

**Implemented / PASS in macOS ARM64 Release.** In Setup, New Reference Image uses a registered project PNG as an editor staging root, behind rig artwork. References support the normal Setup transform controls and an undoable visibility action. References persist with the project but are excluded from the runtime snapshot and compiled rigs. Files with reference images require a reader supporting the new record type.

Independent review passed. The focused native Metal test verifies creation through the registered dialog, Inspector edits, preview cancellation and commit, visibility and history, save/reopen, absence from the runtime snapshot, and a direct framebuffer sample of the rendered reference. The initial framebuffer fixture used Qt image decoding and did not yield a sample. The corrected fixture uses the existing PNG decoder and requires a successful capture and the expected magenta pixel.

Core coverage is **49/87 (56.3%)**. Windows native and D3D12 runtime remain NOT VERIFIED.

## PRO-035 grouped draw order

**Implemented / PASS on macOS ARM64 Release.** Artists can save and recall slot selections and use the existing Setup group order commands. Animate Group to Front and Animate Group to Back stage a stable ordering over the active clip at the playhead while keeping each group's relative order. Key Edited or Auto Key uses the existing batch transaction. Group orders are unavailable during active transitions or where a driven draw-order channel owns the result.

Independent review and native focused tests passed 2/2. After Metal presentation, the fixture stores a noncontiguous selection, moves it in Setup, undoes, recalls it in Animate and previews the expected B/A/C render ordering. Key Edited creates three stepped keys in a single transaction and preserves all Setup slot records. Undo, Redo and save/reopen restore the expected rendered order and clip records. The separate selection group regression also passed.

Core coverage is **50/87 (57.4%)**. Windows native and D3D12 runtime remain NOT VERIFIED.

## PRO-036 slot color and blending

**Implemented / PASS on macOS ARM64 Release.** Configure Slot exposes secondary linear RGB in Setup. Black is neutral, opacity is preserved, and the same material applies to region and skinned mesh attachments. The owner approved Setup-only authoring without secondary tint animation channels and the optional field compatibility model. See [color math](../architecture/COLOR_AND_BLENDING.md) and [serialization](../architecture/SERIALIZATION.md#slot-secondary-tint).

Independent review passed. Focused Release tests passed 3/3: editor.slot-secondary-tint (1.74 s), editor.gpu-deformation (0.06 s), editor.gpu-pixel-smoke (0.31 s). The native fixture uses a black straight-alpha PNG at alpha 128 and compares the resulting red channel to an independent linear-to-sRGB oracle within three code values, preserving green and blue. Both region and skinned mesh complete the production dialog, one history transaction, exact Undo/Redo and save/reopen. The first region capture included viewport overlays and failed; the fixture isolates the artwork without changing production rendering. The four-mode pixel regression and GPU deformation stride regression pass.

Core coverage is **51/87 (58.6%)**. Windows native and D3D12 runtime remain NOT VERIFIED.

## PRO-050 compatible bone pose and key transfer

**Implemented / PASS in macOS ARM64 Release.** In Animate, Copy Selected Bone Pose captures selected bone channel values at the current tick; Copy Keys retains selected keys and their interpolation. Paste Keys at Playhead transfers to another compatible master rig in the same document, after confirming named bone paths and persistent source, target and clip identities. Compatibility requires unique paths, identical skeleton root and bone bind transforms, inheritance and lengths. Unsupported cross-rig channels, stale source rig, ambiguous paths, incompatible hierarchy or bind, and collisions reject atomically. The existing same-rig FFD clipboard remains separate. Cross-rig transfer operates on authored bone channels rather than baked constraint output.

Independent review passed. Release native tests passed 3/3: editor.bone-transfer (0.95 s), editor.gpu-dopesheet-smoke and editor.gpu-animation-smoke. The focused fixture verifies two-rig transfer, relative ticks, copied Bézier handles, distinct target key identities, independently expected evaluated bone tips (48,0) and (58,4), fourteen copied pose channels, exact history, persistence and new-session rejection. The first expanded test failed exact midpoint equality due to binary64 Bézier inversion. The final fixture requires exact preservation of the copied sample and checks the analytical midpoint within 1e-12. Unsupported slot channels, duplicate names, incompatible bind and parent hierarchy, stale source, cancellation and collision checks preserve records and history.

Core coverage is **52/87 (59.8%)**. Windows native and D3D12 runtime remain NOT VERIFIED.

## PRO-030 bounding box attachments

**Implemented / PASS on macOS ARM64 Release.** Setup creates and edits slot-owned polygons through the Tree and Rig forms. Map each polygon to a skin key to activate it. Animate switches hitboxes with the existing stepped slot attachment channel. The viewport outlines active hitboxes, and Inspect Evaluated Bounds reports bounds in world space. Polygon vertices remain Setup data. The project format version ceiling is unchanged. Older readers may reject the new typed record.

Independent review passed. Release native tests passed 3/3, including editor.hitbox-attachment (1.30 s), editor.point-attachment and editor.gpu-animation-smoke. The hitbox fixture checks cancellation, self-intersection rejection, one-entry creation, exact edit history, skin mapping, rotated and animated world coordinates, bounds, and Metal overlay pixels. It checks the stepped key, its preview, exact undo/redo, and evaluated state after reopen. Focused Rig and RigFormat regressions passed 18/18.

Core coverage is **53/87 (60.9%)**. Windows native and D3D12 runtime remain NOT VERIFIED.

## PRO-031 clipping attachments

**Implemented / PASS in macOS ARM64 Release.** Setup authors a bone-following polygon through the Rig form and maps it to a skin key. Animate keys the slot attachment channel. The first valid mask clips subsequent slots through its inclusive end in evaluated painter order. A reversed end or overlapping start is inactive and diagnosed. Inverse mode keeps fragments outside the polygon. The format version ceiling is unchanged, and older readers may reject the typed record.

Independent review passed. Focused tests passed 5/5, including editor.clipping-attachment (1.38 s), hitbox, GPU deformation, the four-mode pixel regression, and the Rig oracle for transformed polygons, empty end slots, overlap rejection, and recovery following animated reorder. The native fixture verifies normal and inverse coverage of 80,802 red pixels each in Setup and an unchanged count of 161,604 blue pixels after the end slot. In Animate the fixture keys Hidden through the production action and checks the masked area against the full 78,390-red-pixel frame at the same extent. It repeats the paired comparison after reopen and checks exact mask and clip records. Earlier same-count comparisons across workspace or reopen camera changes failed. The final fixture checks geometry and color at matching extents within each session. The additional focused Rig and RigFormat regression run passed 28/28.

Core coverage is **54/87 (62.0%)**. Runtime hosts, Windows native and D3D12 remain NOT VERIFIED.

## PRO-033 image sequences

**Implemented / PASS on macOS ARM64 Release.** Configure Image Sequence orders registered PNGs on region and mesh attachments. The Inspector keys zero-based frame index, frames per second and Hold, Once or Loop through stepped animation channels. Sampling uses the clip clock and the latest contributing sequence key. Character image overrides take precedence. Neutral attachments omit sequence fields and the format ceiling remains unchanged. Older readers may reject sequence records.

Independent review passed. Focused Release tests passed 4/4, including editor.image-sequence (2.37 s), slot tint, animation and the Rig sequence oracle. Native evidence checks reordered frames, manual keying, exact colored pixels, reverse seek, Undo/Redo and reopen on regions and weighted meshes. The initial native attempt aborted in the sequence dialog; corrected widget ownership and independent review of layered channel merging preceded the final run. The Rig oracle checks timer anchors, character image override and invalid frame removal/shrink rejection.

Core coverage is **55/87 (63.2%)**. Windows native and D3D12 remain NOT VERIFIED.

## PRO-029 linked mesh inheritance

**Implemented / PASS on macOS ARM64 Release.** Configure Attachment links a direct same-rig source on shared geometry. Animated FFD and sequence inheritance are independent. Turning off animated FFD preserves Setup offsets, skinning, weights and other stack stages. Inherited sequences use source settings and keys, with target character image overrides retaining precedence. Link chains and cycles reject atomically.

Independent review and focused checks passed 4/4. The Rig oracle verifies deformation, character override precedence and atomic rejection. Native linked-mesh smoke checks the production selector, exact evaluated vertex displacement, active GPU skinning, Metal color pixels, history, source preservation and reopen. Image sequence and GPU deformation regressions also passed. The original native failure exposed a source selector that did not descend into slots. The independently reviewed fix enumerates attachments under eligible slots.

Core coverage is **56/87 (64.3%)**. Windows native and D3D12 remain NOT VERIFIED.

## PRO-025 skin membership

**Implemented / PASS on macOS ARM64 Release.** Configure Skin authors bone and constraint membership. Ungated nodes stay active. Skin-specific nodes require explicit selection of a containing skin. Inactive ancestors suppress descendants, and constraints with inactive bone dependencies do not contribute. Artwork retains existing fallback mappings. Visible weighted mappings that require inactive bones reject atomically in local projects. Pinned dependency resolution rejects incompatible sparse overrides against verified source records. Make Unique preserves explicit skin selection and fallback behavior.

Independent review passed after corrections to Make Unique and pinned dependency resolution. Focused Release verification passed 21/21, including native Setup authoring, switching, inactive descendants, fallback artwork, history and reopen. The Rig oracle covers constraint evaluation, invalid weighted writes, Make Unique and pinned rejection. Optional membership records retain the existing version ceiling. Older readers may reject files carrying them.

Core coverage is **57/87 (65.5%)**. Windows native and D3D12 remain NOT VERIFIED.

## PRO-020 weighted Bézier paths

**Implemented / PASS on macOS ARM64 Release.** Setup creates or configures open and closed cubic paths with stable knot IDs. Anchors and both handles support independent bone weights. Existing skin mappings activate the slot path. The viewport draws the evaluated curve and shows handles when selected. Singular positive bind dependencies reject atomically. Paths with inactive positive skin dependencies are omitted from evaluation. The format ceiling is unchanged. Older readers may reject paths. Path constraints remain PRO-021.

Independent review and the final focused Release suite passed 21/21. Native tests verified the production form, cancellation, closure, exact history, weighted control positions, exact records after reopen, and a Metal curve pixel footprint. The Rig oracle independently checks weighted positions and invalid bind rejection. Existing skin, clipping, and RigFormat tests passed.

Core coverage is **58/87 (66.6%)**. Windows native and D3D12 remain NOT VERIFIED.

## PRO-021 path constraints

**Implemented / PASS on macOS ARM64 Release.** Setup authors ordered path followers, absolute or percentage arc distance and spacing, tangent or preserved orientation, independent translation and rotation mix. Open paths clamp, closed paths wrap. The evaluated active path supplies a deterministic 128-subdivision-per-cubic arc-length approximation. Path-bearing rigs use the ordered reference evaluation path; no performance claim is made. Cyclic weighted dependencies reject. The format ceiling remains unchanged; older readers may reject this constraint kind. Broader composition and keying remain PRO-023 and PRO-024.

Independent review and final focused Release tests passed 22/22. The Rig oracle checks distance, percentage, rotation, mix, clamp/wrap, cyclic dependency and unsupported point override rejection. Native Qt/Metal verifies Setup dialog, percentage spacing, tangent and preserved rotation using evaluated bone tips, exact history and reopen. Path attachment, constraint authoring and RigFormat regressions passed.

Core coverage is **59/87 (67.8%)**. Windows native and D3D12 remain NOT VERIFIED.

Foundation 50356137246 at 6c9b435 failed both Windows jobs during MSVC compilation of skeleton.cpp (C1128, COFF section limit). A source-local /bigobj correction was independently reviewed. macOS configuration/build retained its existing options. Hosted correction verification follows.

## PRO-022 physics constraints

**Implemented / PASS on macOS ARM64 Release.** The Rig Controls workflow authors secondary motion with inertia, damping, strength and force. Evaluation reconstructs the motion at fixed 60 Hz from clip start and resets at clip start and in Setup. Seeks exceeding the supported replay budget reject without changing the pose. The project format version is unchanged.

Independent review passed. Focused Release CTest passed 7/7, including four background cases and the native physics constraint, path constraint and GPU animation workflows. The physics cases cover an independent fixed-step oracle, exact zero-mix behavior, ordered evaluation, replay-budget rejection, native seek/reset, undo/redo and persistence.

Core coverage is **60/87 (68.9%)**. PRO-023, PRO-024 and PRO-077 remain separate. Windows native and D3D12 remain NOT VERIFIED.

## PRO-023 constraint ordering and mixing

**Implemented / PASS on macOS ARM64 Release.** Independent numerical oracles verify path and physics half-mix in both legal orders, two-bone IK feeding a half-mixed Transform, and Aim feeding a half-mixed Transform. Invalid dependency reversals preserve revision and evaluated output. Existing native constraint authoring, path and physics workflows passed. The combined focused suite passed 8/8. Production evaluation and serialization are unchanged.

Core coverage is **61/87 (70.1%)**. Windows native editor and D3D12 runtime remain NOT VERIFIED.

## PRO-024 keyable constraint properties

**Implemented / PASS on macOS ARM64 Release.** Path position, spacing and rotation mix and Physics inertia, damping, strength and force are keyable from the existing Inspector. Physics Reset is a clip-local stepped event, applied at its authored tick in deterministic replay, deduplicated across positive-weight layers. Off-grid events preserve unrelated constraint integration state. Existing format version remains unchanged; older readers reject the new channel names.

Independent review passed after corrections to off-grid peer isolation. The final focused Release suite passed 14/14, including ten CPU/background and four native editor checks. The native fixtures verify Path position and Physics force keying, Reset, evaluated position, Undo/Redo and reopen. Numerical oracles cover remaining parameters, layered Reset, seek and unrelated varying-inertia constraints.

Foundation 50423593368 passed both Windows jobs on prior correction dd8767a. Core coverage is **62/87 (71.3%)**. Windows native editor and D3D12 runtime remain NOT VERIFIED.

## PRO-054 audio reference

**Implemented / PASS on macOS ARM64 Release.** Save the project and place a mono or stereo PCM WAV (8, 16, 24 or 32 bit) inside its folder before importing it from the Animation menu. Each clip can reference one WAV with a signed delay. The Dopesheet shows its waveform. Playback and scrubbing share the sample grid used for timeline WAV export. Save/reopen preserves the relative reference and offset.

Independent review and six focused Release tests passed, including the Metal editor fixture for import, exact waveform peaks, offset, output queue submission, short-loop recovery, exported samples, history and reopen. Audio device latency was not measured. Windows native audio and D3D12 remain NOT VERIFIED.

## PRO-062 native project and clip merge

**Implemented / PASS on macOS ARM64 Release.** File → Merge Project imports selected skeletons and clips with new destination identities, deterministic names and rebased asset references. Clips can also target existing bind-compatible rigs through the bone-channel transfer contract. Unresolved dependencies reject the entire operation. A successful merge uses one Undo transaction and the project format remains version 6.

Independent review and five focused tests passed. The native fixture verifies selection, collision handling, exact history and reopen. Core fixtures cover compatible clip retargeting, invalid bind and missing asset rejection, ordered siblings, forward references and sequence assets. Windows native editor and D3D12 remain NOT VERIFIED.

## PRO-063 texture atlas export

**Implemented / PASS on macOS ARM64 Release.** File → Export Texture Atlas writes a new directory with PNG pages and a versioned `atlas.json`. Project and skin export include sequence frames, with fallback entries resolved by slot and key for skins. Export supports transparent trim, edge-extruded padding, optional clockwise rotation and page limits. Region metadata records zero-based page index, pixel rectangle, original dimensions and trim bounds. Editor project serialization is unchanged.

Independent review passed. Focused Release checks `renderer.atlas` and `editor.atlas-export` passed 2/2. Coverage is 65/87. Windows native editor and D3D12 runtime remain NOT VERIFIED.

## PRO-065 offline PNG export

**Implemented / PASS on macOS ARM64 Release.** File → Export PNG Frames renders a Setup still or an inclusive sample range from a saved clip using fixed viewport framing, output dimensions, FPS and optional transparency. Export evaluates a snapshot of the current document and publishes the completed output directory atomically. Project format is unchanged.

Independent review and three focused native tests passed. The PNG fixture verifies a textured animated sprite moving between frames, straight alpha, transparent pixels, exact dimensions and range, unchanged document revision, and no published output after animation sampling failure. Windows native and D3D12 remain NOT VERIFIED.

## PRO-066 animated media export

**Implemented / PASS on macOS ARM64 Release.** File → Export Frames or Animation exports transparent APNG or VP9 WebM with Opus when the clip has a PCM WAV reference. Select an absolute path to an installed FFmpeg executable with the `apng`, `libvpx-vp9` and `libopus` encoders. DynaMo does not bundle FFmpeg. Export uses the selected inclusive frame range, fixed camera and timeline-aligned audio. WebM pads odd dimensions to even dimensions for YUV420.

Independent review passed. The focused Release suite passed 6/6 with `DYNAMO_TEST_FFMPEG` set to the installed executable. The native fixture decodes both outputs and checks the APNG frame count and alpha, and VP9 and Opus stream presence. The 44.1 kHz oracle verifies nonzero-range cropping on the absolute sample grid. Windows native and D3D12 remain NOT VERIFIED.

## PRO-067 layered OpenRaster export

**Implemented / PASS on macOS ARM64 Release.** File → Export Frames or Animation writes an OpenRaster frame with named attachment layers in painter order, baked clipping, a merged reference image and a thumbnail. Normal blending is supported. Other blend modes reject without creating an output archive.

Independent review and two focused native Release tests passed. The fixture checks ZIP integrity, top-first ordering, extracted PNG transparency and clipping, merged image entry presence, and atomic unsupported-blend rejection. The project format is unchanged. Windows native and D3D12 remain NOT VERIFIED.

## PRO-060 layered PSD import

**Implemented / PASS on macOS ARM64 Release.** File → Import Layered PSD imports flat RGB8 raster layers with optional alpha into a saved project. Raw and PackBits pixel data, offsets, order, visibility and deterministic names are supported. Unsupported blends, masks, groups, effects and embedded color profiles reject. Undo removes imported project records and retains generated PNGs for Redo. Project format is unchanged.

Independent review passed. Focused native Release tests passed 2/2. The PSD fixture asserts exact pixels, position, order, hidden state, raw and PackBits decoding, unsupported blend rejection, history and reopen. Windows native editor and D3D12 remain NOT VERIFIED.

## PRO-061 layered artwork reimport

**Implemented / PASS on macOS ARM64 Release.** File → Reimport Layered PSD preselects unique PSD layer IDs. Legacy or ambiguous matches require manual selection. Unmatched records remain untouched. PNG relinking and provenance changes use one undoable transaction. Rigging, attachment IDs and asset IDs are preserved. Project format is unchanged.

Independent review and focused native Release tests passed 2/2. The PSD fixture exercises manual and automatic mapping, exact rig record preservation, replacement pixels, Undo/Redo and save/reopen. Windows native and D3D12 remain NOT VERIFIED.

## PRO-088 trusted Python scripting

**Implemented / PASS on macOS ARM64 Release with `FOUNDATION_PYTHON=ON`.** The Python console includes a script editor, output and command history, a command preview and explicit Apply. The headless host supports `script PROJECT SCRIPT --dry-run|--apply`. Both modes execute trusted code under host OS permissions. Dry-run withholds DynaMo project command application. Staged typed commands validate against a private snapshot and commit as one guarded transaction. File format is unchanged.

Independent review passed. Focused macOS Release tests passed for native console, headless scripting and the existing project CLI. The fixtures verify isolated interpreter startup, preserved dry-run bytes, diagnostics, invalid batch rejection, stale Apply, exact Undo/Redo and clean process exit. Windows Python native and packaging remain NOT VERIFIED.

## PRO-089 local MCP and core skills

**Implemented / PASS on macOS ARM64 Release with MCP and Python enabled.** The headless stdio server binds one project path at startup. Project inspection and skill discovery are available without write permission. Rename transactions preview on a private snapshot. Apply needs explicit `--allow-apply` and a current plan ID, and assumes exclusive project write ownership. Installed and project skill manifests are versioned and support exact-version dependency validation. Script discovery does not execute code. `--allow-skill-script NAME` independently grants execution to one trusted Python script under host OS permissions.

The focused subprocess suite passes MCP discovery, skill dependency and permission checks, preview, plan ID rejection, one-shot Apply and persisted revision. Windows native and D3D12 remain NOT VERIFIED.

## PRO-042 Core v1.0 acceptance

**Implemented / PASS on macOS ARM64.** The independent review matched the full production-dock fixture at `9e53c8b212a5a06d25997316600c9fee41403377` to the archived reviewed fixture. The original Debug, Release and ASan/UBSan native runs each passed 1/1 with both deformation paths. Independent Release CPU/background verification passed 98/98 on the archived candidate.

The focused Release rerun on `9e53c8b` passed 1/1 in 1.49 seconds with Apple M4 Pro Metal. The completion marker appeared for both normal GPU deformation and forced CPU deformation with Metal presentation. The fixture checks exact multi-row normalization and pruning, locked weights and stable influence caps, cancellation and atomic rejection, visible attachment scope, master and linked ownership, pinned-source validation, one-step history and deterministic persistence. The existing Smooth brush evidence remains part of acceptance.

Core coverage is 73/87. Criterion 16 remains Testing / PARTIAL pending its separate criterion-wide review. Native Windows editor coverage targets v1.1 and D3D12 runtime remains NOT VERIFIED. Historical full mesh-smoke failures and Issue #309 remain open.

## PRO-064 runtime package v1

**Implemented / PASS for the Unity v1.0 export scope.** The headless exporter writes versioned JSON and binary packages with stable rig records and an optional portable atlas manifest reference. The runtime v1 schema is fixed independently of future native project format changes. The Release build and six focused tests passed, covering the golden package, encoding parity, deterministic output, atlas placement and bounds, project CLI, Python and MCP.

Unity 6000.3.23f1 on macOS ARM64 with Metal loaded packages regenerated from the reconciled exporter. Both packages matched their retained bytes. [The Unity host fixture](../../tests/runtime_hosts/unity/RigSmoke.cs) validated the actual atlas PNG size and rendered the resolved atlas rectangle for one animated region. Ticks 0, 2400 and 4800 produced X positions -1, 0 and 1 and 64 red pixels at the expected bounds for each encoding. Six frame checks and the completion marker passed. The inputs, fixture and native bridge passed hash verification after execution. Independent review passed.

PRO-070 covers full Unity integration separately. Unreal runtime and export verification target v1.1. Windows D3D12 runtime remains NOT VERIFIED.

## PRO-068 batch pipeline

**Implemented / PASS on macOS ARM64 Release.** The [batch CLI](BATCH_PIPELINE.md) runs versioned settings without a visible window. It reuses native PSD import, atlas packing, offscreen media renderers and the runtime v1 writer. Outputs are staged as a directory and published together.

The [focused integration test](../../tests/batch_pipeline.py) passed on Apple M4 Pro with Metal and FFmpeg 8.1. Two PSD imports produced two rigs and four portable assets. Repeated settings produced byte-identical atlas, runtime and PNG outputs. Both runtime encodings were decoded and bound to the staged atlas before publication. The test verified exact textured pixels at two animated positions, OpenRaster layers, APNG, WebM and decoded clip audio. Failure cases covered invalid settings, existing destinations, late import and media failure and missing runtime atlas. The source project and texture bytes stayed unchanged. Existing runtime, PSD import, atlas and media regression tests passed 6/6.

Windows native media and D3D12 runtime remain separately unverified. Unreal integration targets v1.1.

## PRO-069 independent runtime preview

**Implemented / PASS on macOS ARM64 Release.** Use **File → Preview Runtime Package** to open exported version-one JSON or binary. The read-only dialog creates its own scene from the package, resolves local PNGs or the declared atlas, and exposes Setup pose, clip playback, scrubbing, precise tick entry and framing. It reports invalid packages, missing atlas pages and invalid bounds without changing the authoring document.

`editor.runtime-preview` passed on Apple M4 Pro Metal. The native dialog loaded both formats without an authoring project or source sprite, reconstructed a trimmed and rotated atlas region, compared red and green orientation and transparent margins, and measured the expected horizontal displacement at ticks 0, 12000 and 24000. JSON and binary framebuffer pixels matched. Playback advanced in both dialogs and package bytes stayed exact. Corrupt binary, invalid atlas bounds and missing atlas pages were rejected. The first fixture used single-texel swatches and reached 253 alpha under linear sampling. The passing fixture uses 2×2 opaque interiors while retaining exact-alpha and displacement checks.

Focused native and package tests passed 5/5. The PRO-068 windowless batch regression also passed. Independent review passed. Unity host integration remains tracked under PRO-070. Unreal targets v1.1 and Windows D3D12 runtime remains NOT VERIFIED.

## PRO-070 Unity runtime import and playback

**Implemented / PASS in the verified Unity v1.0 scope.** The [Unity package](UNITY_RUNTIME.md) imports Runtime v1 JSON and binary payloads into serialized rig assets and drives textured regions from independent native poses. Unity 6000.3.23f1 Editor imported both encodings and reimported both after changing and restoring an atlas PNG, preserving asset GUIDs. The test used the same package bytes regenerated from the tracked synthetic source.

The packaged macOS ARM64 Player ran on Apple M4 Pro Metal. Both encodings rendered the exact 256-pixel textured region at ticks 0, 2400 and 4800. The Player also checked Setup, independent seeks, invalid playback selection, disable and re-enable, and timed playback through the final key. The Player and Editor used the same native bridge bytes. Editor import/reimport, Player build and Player completion markers passed. The earlier import failure exposed a missing shader artifact dependency. An early Player fixture retained asset references across scene replacement, producing null scene references. The passing fixture reloads and serializes those references explicitly after scene creation. Package-format regressions passed 3/3 and independent review passed.

The tested renderer supports Normal-blended textured regions in the built-in render pipeline. Mesh and clipping acceptance remain separate. Unreal targets v1.1. Windows D3D12 runtime remains NOT VERIFIED.

## PRO-072 Unity playback and procedural pose

**Implemented / PASS for Unity v1.0.** Unity 6000.3.23f1 Editor import and reimport passed. The packaged macOS ARM64 Player with Apple M4 Pro Metal passed both JSON and binary fixtures. Exact framebuffer checks covered reverse seek, full and authored loop boundaries, large elapsed advances, zero-duration clips and local affine override isolation, persistence through seek and loop, clear and disable/re-enable. Timed Update playback and rejected inputs were exercised. All six PRO-070 textured checkpoints passed again. Package and native bridge provenance checks and three format regressions passed. Independent review passed.

Unreal host verification targets v1.1.

## PRO-073 Unity instance appearance

**Implemented / PASS for Unity v1.0.** Unity 6000.3.23f1 Editor import/reimport and packaged macOS ARM64 Metal Player passed. For each encoding, two players shared one imported asset. Exact framebuffer checks covered skin changes, fallback placeholder resolution, hide and clear, authored sequence advancement, manual frame hold across seek and restore, invalid input rejection and fresh Setup after re-enable. The peer retained its appearance. Both appearance markers and the PRO-070 and PRO-072 regressions passed. Four targeted CTests passed, package and bridge hashes matched, and independent review passed. Unreal targets v1.1.

## PRO-074 Unity animation mixing

**Implemented / PASS for Unity v1.0.** Unity 6000.3.23f1 Editor import/reimport and packaged macOS ARM64 Metal Player passed. Exact framebuffer checks for both encodings covered noncommuting overlay order, additive deltas, linear and custom curves, complementary source-only X and target-only Y, elapsed carry into the target and timed Update completion. Invalid weights preserved the mixed frame. Seek canceled a fade, and procedural overrides restored the mixed frame when cleared. Earlier playback and appearance markers passed, as did four focused CTests and package/bridge hash checks. Unreal targets v1.1.

## PRO-075 Unity runtime events

**Implemented / PASS for Unity v1.0.** Unity 6000.3.23f1 Editor and packaged macOS ARM64 Metal Player passed. JSON and binary fixtures verified silent forward and reverse seek, Setup and overlay sampling, exact same-tick marker order, all four payload kinds, inclusive end ticks, loop-start and loop-end markers over multiple wraps, zero-duration clips, instance isolation, and event-budget rejection with unchanged time and no partial delivery. Timed Unity Update during and after a transition delivered incoming clip markers exactly once. Package and bridge hashes matched. Independent review and four focused CTests passed. Unreal targets v1.1.

## PRO-076 Unity mesh deformation

**Implemented / PASS for Unity v1.0.** The native CPU evaluator supplies weighted and FFD-deformed vertices, indices and transformed UVs. Unity renders them with Metal. The packaged Unity 6000.3.23f1 Player verified JSON and binary at ticks 0, 2400 and 4800 against native CLI vertex samples and independent calculated positions, within 1e-6 project units. Texture comparisons used the native Metal framebuffer, reflected UVs, linear color space and equivalent single-sample camera settings. Six frames passed with zero coverage differences and at most two sRGB levels of error on visible RGB channels. This includes solid and interpolated colors. The initial comparison with Unity camera HDR and MSAA enabled differed in resolved pixel values. The final fixture matches the native capture settings. Five focused tests and preceding packaged runtime regressions passed. Unreal targets v1.1.

## PRO-077 Unity constraints and secondary motion

**Implemented / PASS for Unity v1.0.** The packaged Unity 6000.3.23f1 macOS ARM64 Metal Player passed JSON, binary and a reordered Physics control package. Six bone matrices matched native CLI results at ticks 0, 800, 1200 and 1600 during stepped playback and reverse seek, within 1e-9. Independent checks covered Aim, Transform after Aim, two-bone IK, Path, and ordered Physics. Reordering changed the follower from X=2.2 to X=3 at tick 800. The keyed reset restored driver X=0 at tick 1200 and secondary motion resumed at X=0.25 at tick 1600. Setup and subsequent seek reproduced the reference. Package manifests matched, earlier Player regressions passed, and focused CTests passed 12/12. Unreal targets v1.1.

## PRO-078 Unity rendering parity

**Implemented / PASS for Unity v1.0.** Unity 6000.3.23f1 macOS ARM64 Metal Player matched native Metal framebuffer RGB within two 8-bit sRGB levels at ticks 0 and 4800. Six packaged variants exercised JSON and binary, ordinary and inverse clipping, primary and secondary tint, translucent texture interpolation, four blend modes and animated draw order. The fixture independently checks that inverse masking flips coverage and that the draw-order key changes visible pixels. All twelve comparisons, six focused CTests, provenance checks, preceding Player regressions and independent review passed. The verified host uses the built-in pipeline, Linear color space and a stencil-enabled camera target. Unreal targets v1.1.

## PRO-079 Unity instance isolation

PASS on a packaged Unity 6000.3.23f1 macOS ARM64 Metal Player for both v1 runtime encodings. Two live players per encoding used the same imported asset. The native bridge shares immutable compiled rigs, clips and atlas bindings while constructing a fresh pose and mixer per player. The fixture independently checked playback ticks and bone coordinates while seeking one player, advancing the other through a keyed physics reset, applying and clearing a procedural override, and disabling and recreating one player. The other player retained its expected clock and evaluated pose. The packaged native plugin matched the Release build byte for byte, both PRO-079 markers were emitted and the Player exited successfully. Unreal remains a v1.1 target.

## PRO-080 Unity runtime diagnostics and performance

PASS on a packaged Unity 6000.3.23f1 Release Player, macOS ARM64, Apple M4 Pro Metal. The fixture creates 1, 8 and 32 players sharing the same imported animated mesh asset, warms up 32 batches per case and times 128 batches of exact 10-tick updates. Each batch advances all active players once. The fixture asserts the expected final tick and one drawable with four vertices and six indices per player, then checks that disabling the players clears the geometry diagnostics. The native plugin matches the verified Release bridge byte for byte. The three workload markers, runtime diagnostics completion marker and existing packaged playback completion markers were present. Player exit status was 0.

| Players | Median CPU batch (ms) | P95 CPU batch (ms) | Unity allocated memory (bytes) | Managed heap estimate (bytes) | Managed bytes allocated on main thread (128 batches) |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 0.002100 | 0.002600 | 34,591,415 | 942,080 | 0 |
| 8 | 0.014800 | 0.018200 | 34,638,175 | 950,272 | 0 |
| 32 | 0.069000 | 0.080800 | 34,804,471 | 892,928 | 0 |

CPU timings include pose evaluation, native draw-data construction and Unity mesh updates. GPU render time, active event subscribers and more complex rigs are outside this workload. Memory columns are host-wide snapshots. The Unity tracker rose by 5,656, 52,416 and 218,712 bytes against the same pre-creation sample. Managed heap estimates can vary with collections. macOS reported peak process RSS of 131,203,072 bytes across the entire smoke run. The allocation column covers managed allocations on the measured thread. The benchmark does not count native allocation calls or establish a universal frame budget. Unreal validation remains v1.1. Packaging and release gates are tracked separately.

## Editor panel and timeline feedback

[Issue #311](https://github.com/aydinuzmez/DynaMo2D/issues/311) follows DYN-P07-AC05, AC09, AC22, AC23 and AC36 (PRO-011, PRO-004, PRO-003 and PRO-048). Local candidate on `6fc8f98`, macOS ARM64 Release, Qt and Metal. Testing / PARTIAL. No new coverage.

- Six presets and both modes were captured. At 1280×800, Deformation shows Warp and Play without scrolling. Animate shows five sample objects, grouped time fields and guidance for an absent clip. The initial mode width regression was fixed and the context test passed.
- UI and UX reviews of the running candidate identified conflicting Setup guidance in Animate. The final review confirmed the Create prerequisite on its button, selected Move state and removal of generated markup from ordinary context descriptions. The native accessibility tree can combine adjacent labels. VoiceOver speech, physical keyboard focus appearance and Windows remain open.
- 12 of 13 focused native tests passed. Passing checks cover workspaces, authoring context, GPU input, mesh, restart, mode integration, Dopesheet, timeline layout, profile switching, default timeline images, animation and input. Default macOS timeline fixtures were refreshed at 480, 850, 1200 and 1600 px. The old stored images already differed from the pre-change executable. Comparing fresh pre-change and candidate captures localized changes to the time fields.
- `editor.gpu-timeline-unity-golden` failed against the stored 480 px reference (2,839 changed pixels). Fresh pre-change and final Unity profile captures were byte-identical at all four widths. Unity references remain unchanged pending separate review.

### Single timeline follow-up

The owner removed the alternate Unity-style timeline and layout picker to avoid confusion. The previous reference mismatch above remains historical. Removed the alternate reference images and replaced profile switching coverage with focused Graph and Dopesheet keyboard checks at 480 and 1200 px. Existing layout preferences are ignored. The Unity engine runtime is unaffected.

The local macOS ARM64 Release build passed 12/12 focused native tests with the old environment override set. Checks covered workspaces, preferences, authoring context, restart, mode integration, ghosting, mix preview, Dopesheet, timeline geometry, keyboard navigation, timeline reference images and animation editing. The keyboard fixture also invoked the frame rate action and verified exact undo and redo. The retained images passed at 480, 850, 1200 and 1600 px. Native Setup and Animate captures confirmed the default presentation. Windows remains unverified.

### Animation Timeline review

The nine owner-approved changes cover Graph scale and grid, ruler clearance, active channel color and legend, selected key editing, responsive transport, Auto Key and unkeyed counts, icons and shortcut hints, narrow sizing and keyboard accessibility. Frame and numeric value edits use the existing interpolation dialog and command history. Discrete values remain read-only there. Multi-selection retains batch interpolation.

The local macOS ARM64 Release candidate passed 14/14 focused tests including the earlier 12, input and GPU input. The keyboard test now sends a complete Space press and release, checks collision rejection, edits frame and value, and verifies undo. The first expanded run failed in workspace and preferences tests when a shortcut settings callback referenced an expired parameter. Capturing the callback by value fixed both failures. All four reviewed Dopesheet references were refreshed at 480, 850, 1200 and 1600 px with the Events row fully visible in the sample. No comparison thresholds changed.

Four additional native checks passed for audio reference, bone transfer, FFD staging including the pending count, and FFD foldover playback. Both specialists reviewed the same running Beacon / Idle example on macOS. Dopesheet and Graph preserved Torso / Translate Y, frame 24, value 9 and Bézier. The peak cleared the ruler. The UI review recommends rounded tick intervals and a distinct zero line. The UX review found the selected key summary in accessibility metadata but also observed Translate X and Events entries outside the visible Graph rows. Investigate scrolling and accessibility exposure before claiming full parity. Overlapping viewport bone names remain separate. No VoiceOver speech or Windows evidence was collected.

### Viewport labels, Graph scale and accessible channels

Local follow-up to #311 on macOS ARM64 Release with Metal. The viewport gives selected bones first choice of label position, filters inactive rigs during clip playback and avoids repeated nearby names. It checks bounded placements with leader lines and omits a label if no candidate fits. The shared rig test checks on-screen bounds, unique bone IDs and pairwise label separation.

Graph computes tick intervals from the available height and emphasizes zero. The layout test checks three interval calculations and rendered zero-line pixels. Graph builds a flat numeric channel list with full accessible names while Dopesheet retains groups and Events. The fixture compares both Graph rows to their native accessibility cells and verifies Dopesheet restoration.

All 19 focused tests passed, including shared rig, workspace, preferences, audio, bone transfer, authoring context, input, FFD, restart, mode switching, ghosting, mix preview, animation, Dopesheet, timeline layout, keyboard and unchanged reference images. No Windows or VoiceOver speech acceptance is inferred.

Both UI and UX specialists reviewed the running Beacon / Idle fixture at frame 24. They saw no duplicate or overlapping bone names in either view. Graph displayed ticks at 0, 2, 4, 6 and 8 with a distinct zero line. The accessible rows matched the two visible channels. Returning to Dopesheet restored Events and retained Translate Y, value 9 and Bézier. Long paths can lose the start of a name in the left column. The full path remains available below the graph and in accessibility metadata.

### Graph channel path shortening

The Graph list and curve legends now retain complete trailing path components and drop ancestors as space runs out. If the channel alone would overflow, an ellipsis replaces it. Only the painted text changes. The Graph list retains the original path for accessibility, tooltips and selection.

The macOS ARM64 Release run passed 19/19 focused tests. The native layout test checks five width boundaries, full tooltip and accessible cell names, and Dopesheet restoration. The existing four Dopesheet reference images passed without changes.

Both specialists inspected the running Beacon / Idle clip at frame 24. The left column showed `… / Root / Torso / Translate Y` and `Beacon / Root / Translate X`. The legend and macOS accessibility tree retained the full selected path. The value 9 and Bézier selection persisted across the view change. Windows and VoiceOver speech remain unverified.

### Timeline interaction and alignment

The follow-up to #311 identifies the target and channel when editing one key, explains normalized Bézier coordinates, separates event and playhead markers, highlights the active channel, and distinguishes object counts from key frames and current time. Arrow keys switch views and Tab enters the active canvas. Transport gaps collapse in compact mode. The toolbar uses a sliders icon for Edit Key and reduces spacing before overflowing. Graph and Dopesheet share a saved channel width and equal axis margins. Independent zoom and scroll remain available.

At each step the focused native tests ran on macOS ARM64 Release. The marker test initially sampled the previous marker height. It now checks the new height and both colors on a shared frame. An initial spacing change caused premature overflow at 850 px. Adaptive gaps restored the visible controls. The final 19/19 run included keyboard tests at 480 and 1200 px, frame coordinate comparisons at the beginning, midpoint and end of the clip at matching zoom, and reviewed Dopesheet images at 480, 850, 1200 and 1600 px. The image thresholds were unchanged. Windows and VoiceOver speech are outside this evidence.

### Interpolation traversal and timeline presentation

The initial macOS ARM64 Release regression reproduced the jump from Value directly to First time under the current Qt tab policy. The key dialog now keeps Interpolation in both directions without changing system preferences. The native test checks Frame, Value, Interpolation and First time, then reverses to Value. It also checks the viewport selection count against the selected objects. The marker test samples the flag and playhead on the same frame and checks the flag extends to one side. The compact transport still uses overflow. The normal transport has 7 px group spacers.

The final local Release candidate based on `516b682` passed 19/19 focused tests. The four refreshed Dopesheet references at 480, 850, 1200 and 1600 px were reviewed after limiting the button styling to the timeline toolbar and transport. Comparison thresholds are unchanged.

Both specialists inspected the running Beacon / Idle clip in Dopesheet and Graph. The UI reviewer distinguished the flag and playhead at frame 24 and confirmed softer buttons and visible playback groups. The UX reviewer confirmed Graph focus, the Translate Y key at frame 24, value 9, Bézier and the object count. After an initial automation input error, the UX reviewer confirmed Tab from Interpolation to First time and Shift+Tab back to Interpolation, with a visible focus outline. The complete path including Frame and Value was verified by the native Qt test. VoiceOver speech and Windows were not tested.

## Animation panel

[Issue #315](https://github.com/aydinuzmez/DynaMo2D/issues/315) tracks DYN-P07-AC05-S05 (PRO-003, PRO-011). Testing / PARTIAL on a local macOS ARM64 Release candidate based on `479ab2d`. The Command API, project format and action ids are unchanged.

An agent in an animator role first used the previous panel to make a short clip, without reading source or tests. Its report led to the defect fixes and to three interaction changes that the owner approved on 2026-12-22. A second agent then tried to break the new panel in a running editor and reported nine defects. All nine are fixed.

| Acceptance | Evidence |
| --- | --- |
| Existing timeline, graph, keyboard and rendering tests pass | On the final candidate 68 of 68 native and 135 of 135 background tests passed. Four timeline tests passed with ASan and UBSan. An earlier full native run passed 66 of 68: `editor.preferences` failed without a message and `editor.gpu-mesh-smoke` timed out while a website build ran on the same Mac. Both passed three of three when repeated alone, and `editor.preferences` passed 20 more times. The cause is unconfirmed. The checks for the old toolbar groups and for double-click deletion were replaced with checks for the new layout and approved behavior. Reference images at 480, 850, 1200 and 1600 px were regenerated and reviewed at 480 px. |
| Former toolbar controls stay reachable | `editor.gpu-timeline-layout-smoke` finds 24 commands in Options. Command search and shortcuts keep their action ids. |
| Fits at 1080 x 640 | Inspected in a running editor. The layout test also checks that no footer control is clipped at 480 px. |
| One undo step per edit | The header check covers length, frame rate, summary and group drags, copies, paste and New Animation with exact Undo. |

The header check also covers frame snapping with Shift and the option off, pausing and edits during playback, collapsed groups, filtered channels, hand tremor on a click, toggles, double-click settings in the Shift and Offset modes, both decimal marks, refused input, Escape, clip switching and paste from the channel list. Loop fields inside Options, Escape in Length and the partial loop bar were confirmed in a running editor.

Defects found by the breaker and fixed: All Keys skipped collapsed groups and split a pose, Return in a loop field toggled Repeat, refused input showed no message, playback stopped by an edit or a tab change left the playhead between frames, a one pixel movement retimed a pose, Escape did not cancel a header field, double-click did nothing in the timing modes, the key settings dialog refused a decimal comma, and New Animation ignored a selected external character.

First failures on record: the layout check stopped because Undo keeps the advanced key identity counter, so the new check now runs last. The scroll range check in `editor.gpu-animation-smoke` needs a second layout pass with the new panel. Both were test order issues.

Follow-up based on `2d7a1c8`: the key readout, key settings and Graph now show and accept rotation in degrees, matching the Inspector. Keys, commands, scripts and project files keep radians. The header check covers the readout, axis, value mapping, a typed 90, exact Undo, and moving a key without changing its stored value. Graph was inspected in a running editor with a rotation curve alone and beside a translation curve. Five timeline tests and 135 of 135 background tests passed. The full native preset passed 68 of 68 on `915fc37`, which contains it.

Slim bar, local candidate based on `3b47bf3`: Rig, Mesh and Weights show the current clip and an Open Animate button while the Animation panel is closed. `editor.workspaces` checks it at 1080 x 640: full window width, no overlap with the tools, a long clip name, no clip, the open panel, the focused viewport and the switch to Animate. With ASan and UBSan the background preset passed 135 of 135, and `editor.workspaces`, `editor.preferences`, `editor.gpu-workspace-restart`, `editor.gpu-mode-integration` and `editor.gpu-timeline-layout-smoke` passed. On `c654b84` the Release presets passed: background 135 of 135 and native, run serially, 68 of 68. Playback stays limited to Animate.

Open: new Bezier handles start on the straight line. A viewport click can pick another rig that overlaps the animated character. Float and dock, audio, event and Graph editing in the new layout were not inspected by hand. Physical input, screen readers and Windows are NOT VERIFIED. No release coverage change.

## Properties sections

[Issue #314](https://github.com/aydinuzmez/DynaMo2D/issues/314) tracks DYN-P07-AC05-S04. Testing / PARTIAL on macOS ARM64 Release. The Slot, Bone, Constraint, Image, Skin, slot attachment, warp, FFD point, deformer order, linked character, driven parameter and mesh vertex types are implemented. They replace all 29 property dialogs: `rig.slot_configure`, `rig.slot_attachment`, `rig.bone_length`, `rig.constraint_configure`, `rig.attachment_configure`, `rig.image_sequence`, `mesh.attachment_uv`, `rig.skin_configure`, `rig.hitbox_configure`, `rig.hitbox_bounds`, `rig.clipping_configure`, `rig.path_configure`, `rig.point_coordinates`, `mesh.create_warp`, `mesh.warp_targets`, `mesh.create_warp_point`, `mesh.edit_stack`, `mesh.bind_stack_strength`, `character.skin`, `character.artwork`, `character.mesh_attachment`, `character.length`, `character.translation`, `character.reset_override`, `mesh.edit_character_weights`, `mesh.inspect_warp_lattice`, `mesh.edit_deformation`, `mesh.inspect_geometry` and `mesh.inspect_stages`.

| Acceptance for Slot | Evidence |
|---|---|
| Same values, validation and undo | `editor.slot-inspector` edits bone, image, blend, visibility, draw order, tint and secondary tint. Each edit is one history entry, changes only its own value, and undo restores the original object exactly. |
| Action opens the section | The same test hides the Inspector, runs both actions and checks that no dialog opens and that the matching field has focus. |
| Mode, selection and stale edits | Animate shows only keyable fields, stages them and keys them on request without changing Setup. Mixed values across two slots change together in one step. An edit prepared for an older revision is dropped. A rejected edit restores the value and shows its reason. Moving the playhead updates values and key markers. |
| Keyboard and names | Tab follows the visual order through section headers, fields and reset buttons, and each has an accessible name. Typed digits reach the field, Return applies and Escape cancels a label drag. |

- Existing attachment, secondary tint, clipping and hitbox tests now use the section. The clipping test opens the Inspector before its first capture because the image action now reveals that panel and narrows the viewport. Its pixel limits are unchanged.
- At the Slot checkpoint the native preset, run alone, passed 61 of 61, the background preset 134 of 134 and the UI inventory suite 17 of 17. The Inspector capture was inspected.

Behavior changes: the old dialog applied name, bone and appearance together in one undo step, and the section applies each field separately. The Image field offers keys from the rig's skins and Hidden. The former free-text key field is not shown for slots.

| Acceptance for Bone | Evidence |
|---|---|
| Same values, validation and undo | `editor.bone-inspector` edits length, inheritance and visibility. Each edit is one history entry, changes only its own value, and undo restores the bone exactly. Length keeps the former range of 0 to 1000000. |
| Action opens the section | Bone Length opens a hidden Inspector and focuses the field without a dialog. |
| Mode, selection and stale edits | Mixed lengths across two bones change in one step. An edit prepared for an older revision is dropped. In a character pose, Length writes the character override, reset returns to the master value and the master bone stays unchanged. |
| Constraints | The section lists only constraints that move the bone, with kind and off state. A link selects its constraint without changing the project. Add constraint offers the same commands as the other Add menus. |
| Keyboard and names | Tab follows fields, links and Add constraint in visual order. An unrelated edit keeps focus on the same link. A keyboard reset keeps focus on the row. A mouse reset returns focus to the viewport, so its shortcuts keep working. |

- Existing constraint, compensation, bone override and selection tests now use the Bone section.
- An earlier run on the final build failed `editor.gpu-ffd-stage-one-smoke`, and 3 of 4 repeats failed at different checks, including window exposure checks, while the desktop was in use. With the desktop idle, the previous commit and this candidate each passed 5 of 5 alternating runs. The failures are consistent with the test window being covered. The cause is not confirmed.
- At the Bone checkpoint the native preset, run alone on an idle desktop, passed 62 of 62, the background preset 134 of 134 and the UI inventory suite 17 of 17. The Bone capture was inspected.

At that time new constraints still opened their dialogs. Bone Length now also accepts several selected bones and is unavailable in Pose Mode, where the former dialog changed the master bone. Edit the character override in the section instead.

| Acceptance for Constraint | Evidence |
|---|---|
| Same values, validation and undo | `editor.constraint-inspector` edits every field of all five kinds. Each edit is one history entry, changes only its own value, and undo restores the constraint exactly. Offsets keep the ten decimals of the former dialog. A target that the engine rejects leaves the project unchanged, restores the choice and shows the reason. |
| Action opens the section | Constraint Properties opens a hidden Inspector and focuses Enabled without a dialog. |
| Fields by kind | The test compares the visible fields with an explicit list for each kind. Two-bone IK offers only bones with a child, and choosing another bone brings its first child in the same undo step. |
| Path bones | Adding, moving and removing a bone are single history entries. Bones stay unique, and the last one cannot be removed. |
| Mode, selection and stale edits | Constraints of different kinds share enabled, mix and order. References change only within one kind. Edits prepared for an older revision are dropped, including a path bone edit. A character pose edits only mix and bend, and Animate shows only keyable fields. |
| Targeted by | A bone lists the constraints that target it below those that move it. A link selects its constraint. Path constraints target a path, so they are not listed for the bone that carries the path. |
| Keyboard and layout | Tab follows fields, sliders, resets and links in visual order. All kinds fit a 320 point panel without a horizontal scroll bar. |

- Existing constraint authoring, IK reach, path, integration and hierarchy tests now use the sections. The IK, Transform, Path, Physics and target bone captures were inspected. The first Path capture showed a horizontal scroll bar, which was fixed and is now tested.
- Constraint selection takes about 0.08 ms longer than at `fe5ee80`. See [timings](PERFORMANCE_BASELINE.md#constraint-sections).
- At the Constraint checkpoint the native preset, run serially, passed 63 of 63, the background preset 134 of 134 and the UI inventory suite 17 of 17.

Behavior changes: the former dialogs applied all values in one undo step, and the sections apply each value separately. When a rearrangement needs two changes that are invalid on their own, change the order first or turn the constraint off. Constraint Properties also accepts several selected constraints. New constraints still open their existing dialogs.

| Acceptance for Image | Evidence |
|---|---|
| Same values, validation and undo | `editor.image-inspector` edits every field of regions and mesh attachments. Each edit is one history entry, changes only its own value, and undo restores the object exactly. Sizes and coefficients keep the ten decimals of the former dialogs. An image that is missing or not a PNG is refused with a reason and the former choice stays. |
| Action opens the section | Image Properties, Image Sequence and Texture Mapping open a hidden Inspector and focus their field without a dialog. |
| Mesh, source and inheritance | Choices come from the same rig, and sources share the mesh. Changing the mesh clears the source, and clearing the source turns off sequence inheritance, in the same undo step. |
| Sequence frames | Adding, moving and removing a frame are single history entries. Frames may repeat, the current frame stays in range, and removing the last frame removes the sequence. |
| Linked characters | While an embedded linked character is previewed, in Setup and in Pose Mode, texture mapping changes only its override, and reset removes it. The master attachment stays unchanged. The code hides these rows for an external link, which this test does not cover. |
| Mode, selection and stale edits | Two regions show mixed values and change in one step. A region and a mesh attachment share only common fields. Edits prepared for an older revision are dropped, including a frame edit. Animate shows and keys only the sequence fields. |
| Keyboard and layout | Tab follows fields and the frame list in visual order. Region and mesh panels fit 320 points without a horizontal scroll bar. The Transform group was too wide before this change. |

- Existing attachment, linked mesh, image sequence and mesh deformation tests now use the sections. The region, mesh and expanded mesh captures were inspected.
- At the Image checkpoint the native preset, run serially on an idle Mac, passed 64 of 64, the background preset 134 of 134 and the UI inventory suite 17 of 17.
- An earlier native run of the same build passed 63 of 64 while other checks ran on the Mac. `editor.gpu-mesh-smoke` failed a framebuffer comparison after reopening a project in its CPU weight copy check. It then passed 3 of 3 repeats and the next full run. The cause is unconfirmed.

Behavior changes: each value is its own undo step. Position is edited in the Transform group, and the exact matrix in Basis matrix. The former Reset of a texture mapping is now one reset per field on the attachment, while a character override still resets as a whole. Creating an attachment, Drag Attachment UV and Character Artwork keep their dialogs.

| Acceptance for Skin | Evidence |
|---|---|
| Same values, validation and undo | `editor.skin-inspector` adds, changes and removes images, keys, bones and constraints. Each edit is one history entry with exactly the expected skin, and undo and redo restore it. An empty or repeated key is refused with a reason and the former key stays. Point attachments are not offered, as before. |
| Action opens the section | Skin Properties opens a hidden Inspector and focuses Use as fallback without a dialog. It is unavailable for other objects, several objects, a previewed character and Animate. |
| Fallback | A new fallback clears the former one of the same rig in one undo step. Another rig keeps its fallback. |
| Default keys | A new image takes the slot's key, then the image name, then a numbered name. The same key can serve two slots. |
| Selection and stale edits | The current entry stays selected after its key changes and after undo. Edits prepared for an older revision are dropped. Several skins, a previewed character and Animate hide the lists. |
| Keyboard and layout | Tab follows the fields, lists and entry fields in visual order. The panel fits 320 points without a horizontal scroll bar. The wheel does not change an unfocused image choice. |

- Existing artwork, skin membership and hitbox tests now use the sections. The Skin capture was inspected.
- At the Skin checkpoint the native preset, run serially on an idle Mac, passed 65 of 65, the background preset 134 of 134 and the UI inventory suite 17 of 17.

Behavior changes: each value is its own undo step. The name is edited in the Inspector name field. An entry keeps its slot, so moving an image to another slot means adding the new entry and removing the old one. New Skin still opens its dialog. The keyboard order check does not cover the image menu itself or physical input.

| Acceptance for slot attachments | Evidence |
|---|---|
| Same values, validation and undo | `editor.shape-inspector` edits points, end slot, inverse, closed, knots, handles and weights. Each edit is one history entry with exactly the expected definition, and undo and redo restore it. Editing one axis keeps the full precision of the other. Crossing edges, a closed path with two knots and a weight sum of zero are refused with a reason, and the stored value returns. |
| Action opens the section | All five commands open a hidden Inspector and focus the matching list, field or world values without a dialog. |
| Points and knots | A new point lies halfway to the next one. A new knot splits the curve at its middle, checked against exact expected values, and gets an unused ID. Moving a knot keeps its ID. Three points, two open knots or three closed knots always remain. |
| References | The end slot offers only other slots of the same rig. Weights offer each bone of the rig once. |
| World values | The values equal the evaluated bounds and point. They follow an edit with the next drawn frame. A box that the pose does not show says so. |
| Mode, selection and stale edits | Edits prepared for an older revision are dropped. Several shapes and Animate hide the lists. A point keeps its world values in Animate. The lists also stay hidden for a previewed linked character, which this test does not cover. |
| Keyboard and layout | Tab follows fields, lists and entry fields in visual order. All four kinds fit 320 points without a horizontal scroll bar. The wheel does not change an unfocused number. |

- Existing clipping, path, hitbox and point tests now use the sections. The clipping test opens the Inspector before its first capture so that all frames share one viewport width. Its pixel limits are unchanged. The four captures were inspected.
- The new test found three defects before this checkpoint, all fixed: a refused value stayed in its field, Tab skipped from the last handle back to an earlier one, and world values stayed one edit behind.
- At the slot attachment checkpoint the native preset, run serially, passed 66 of 66, the background preset 134 of 134 and the UI inventory suite 17 of 17.

Behavior changes: each value is its own undo step. The former dialogs took all points or knots as text, so a whole shape could be pasted at once. The sections edit one entry at a time, and only the dialogs for new shapes still accept a pasted list. The name is edited in the Inspector name field. Dragging points in the viewport is not part of this change.

| Acceptance for deformers | Evidence |
|---|---|
| Same values, validation and undo | `editor.deform-inspector` edits warp strength, state, grid, bounds and other meshes, FFD and warp point offsets, and the order, state, strength and affine values of stages. Each edit is one history entry with exactly the expected definition, and undo and redo restore it. Inverted bounds, a new grid size for a warp with contents and removing a stage with an animatable strength are refused with a reason. |
| Action opens the section | Warp, FFD and warp point properties, warp targets, new warp points, the deformer order and stage strength open a hidden Inspector and focus the matching control without a dialog. |
| New warps and points | A new warp is one undo step and covers its mesh, or copies the grid of its parent warp. A chosen free cell gets one point in one undo step. A used cell selects its point. A point shows its cell but cannot change it, which matches the engine rule. |
| Order | A mesh without a stored order shows the stages it uses, and the first edit stores them. Skinning stays last and only affine stages can be removed. The list and the viewport stage selection stay together. |
| Mode, selection and stale edits | Animate hides the order, grid and target controls and stages an FFD offset without changing Setup. Edits prepared for an older revision are dropped. The order stays editable while an embedded character of the same rig is previewed. |
| Keyboard and layout | Tab follows the list, buttons and stage fields. The warp, grid point and order sections fit 320 points without a horizontal scroll bar. |

- Existing warp, stack and target tests now use the sections and direct commands. The stack test lets the window settle before its first capture because the command now opens the Inspector. Its pixel limits are unchanged. The restart integration test restores the saved Inspector visibility after that command. The four captures were inspected.
- Background preset: 134 of 134. UI inventory suite: 17 of 17. Not built on Windows.
- Native preset on the final code, run serially: no single run passed completely. The first passed 65 of 67. `editor.gpu-ffd-stage-one-smoke` and `editor.gpu-ffd-foldover-playback-smoke` failed after their window lost exposure, then passed 3 of 3 repeats and the second run. The second passed 66 of 67. `editor.gpu-first-frame-recovery` crashed once. Every test passed in at least one of the two runs.
- The crash is in Qt's queued macOS `displayLayer` callback while the fixture hides its window container. The CPU container case was alternated with a build of `91993ab`: 3 crashes in 154 runs with this change and 3 in 154 without it. It is therefore not caused by this change. It was unresolved until `1e023e0` found the cause on 2026-12-23, see [the evidence](#mirrored-keys-names-texture-coordinates-and-first-steps).

Behavior changes: each value is its own undo step. Adding a warp no longer asks for its settings first. A new point starts without an offset. Moves and edits that would break the Skinning rule are disabled instead of answered with a message. Warp Lattice Values keeps its dialog because the viewport tool cannot rotate or scale several warp points. Deformation Properties keeps its dialog for driven parameters and controls.

| Acceptance for characters | Evidence |
|---|---|
| Same values, validation and undo | `editor.character-inspector` edits the skin, images, offsets, bone lengths and positions, and clears weights. Each edit is one history entry with exactly the expected character, and undo and redo restore it. A missing image is refused with a reason and the former choice returns. The rig and a second character stay unchanged. |
| Action opens the section | All seven commands open a hidden Inspector and focus the matching control without a dialog. |
| Lists | Adding an entry stores nothing before its first value. Resetting the last value keeps the entry open. Removing a bone entry also clears its rotation from Pose Mode. |
| Meshes | Assigning a mesh creates one skin variant and links it in one undo step. The skins of the rig stay unchanged. |
| Weights | Paint weights shows the character, selects an image that uses the mesh and opens the Weights tab without changing the project. |
| External characters | `editor.attachment-authoring` edits an image, length and position of a pinned character and removes them. An edit after the source file changed is refused and leaves the project and history unchanged. `editor.gpu-mesh-smoke` clears weights, undoes, redoes and opens the Weights tab for a pinned character from a closed preview. |
| Stale edits | Edits prepared for an older revision or a former project session are dropped. |
| Keyboard and layout | Tab follows all controls in visual order. The panel fits 320 points without a horizontal scroll bar. The wheel does not change an unfocused choice. |

- Existing artwork, mesh variant, weight, external character and texture mapping tests now use the sections. The capture was inspected.
- The new tests found two defects before this checkpoint, both fixed: a refused image stayed in its field, and Paint weights did nothing for a pinned character in Setup.
- Background preset: 135 of 135. Native preset, run serially: 68 of 68. The background preset includes the UI inventory suite. The character, skin, linked mesh, attachment and workspace tests also passed 5 of 5 in the ASan/UBSan build. Not built on Windows.
- `editor.gpu-mesh-smoke` failed once in a framebuffer comparison of its embedded weight projection check and once in its pinned Weights dock check while this change was in development. The pinned part then failed 1 of 12 runs on its own. Alternated with a build of `2e8bb65`, both versions passed 30 of 30. The cause is unconfirmed, and the failures were not reproduced on the former version.

Behavior changes: each value is its own undo step. Edit Character Weights no longer opens its own canvas window. The Weights tab replaces it, and Use rig weights clears one mesh at a time where the window cleared all of them. Rotation and scale of a character bone stay in Pose Mode.

| Acceptance for the last four dialogs | Evidence |
|---|---|
| Warp point values | `editor.gpu-nested-warp-smoke` moves, rotates and scales two points through viewport input and compares the exact offsets. Each drag is one history entry with exact Undo. One point turns its soft neighbors and stores nothing for itself. One point without soft selection is refused with a message. |
| Driven parameters and stage strength | `editor.gpu-rig-control-authoring` switches a drive off, edits, adds, reorders and removes response keys in the Inspector with exact Undo, and refuses a repeated input. The test input never changes the project. `editor.deform-inspector` edits a stage strength in Setup and keys it in Animate. |
| Vertex values and stage results | `editor.deform-inspector` edits one position and one texture coordinate, follows the viewport selection in both directions, adds and selects FFD points and compares the listed result with the evaluated stages. Animate edits nothing there. |
| FFD points in Setup | The same test sends mouse input to the viewport. It moves, rotates and scales two points, drags with soft selection, copies and pastes a pose. Each is one history entry, the rest geometry stays unchanged and Undo is exact. With the switch off a drag still moves the mesh. |
| Vertex UVs | The same test drags two vertices over the texture and nudges them with a key. Accept is one history entry and Cancel changes nothing. |

- The candidate was attacked by a separate agent that read the code without editing it. It reported nine findings and no memory defect. All nine are fixed: the open Vertex section evaluated the rig again in every frame, two abilities of the old mesh window were missing (group editing of FFD points in Setup and dragging vertex UVs), a vertex chosen in the Inspector kept a staged weight preview for the former vertices, Mesh Tools switched its own tool off in Animate, two commands were offered for several selected objects and did nothing, stage values did not follow the playhead, warp rotation could store rounding noise, and one warp point could no longer turn its soft neighbors.
- On `915fc37` the background preset passed 135 of 135 and the native preset, run serially, 68 of 68. Seven touched native tests passed with ASan and UBSan. Not built on Windows.
- First failure on record: the native preset passed 67 of 68 on `7183eeb`. `editor.gpu-mesh-smoke` failed and repeated when run alone. The removed mesh window check had processed events before the clip check, so the clip check now chose its clip while the Animation panel still held the former project state. The check refreshes the panel first. It passed in the next focused and full runs. This does not explain the earlier intermittent failures of that test, which failed at other checks.
- The Vertex section, the response graph, the warp tools, the UV window and Setup FFD editing were inspected in a running editor at 1440 x 900, and the first three also at 1080 x 640.

Behavior changes: each value is its own undo step. The weight table of the old mesh window and copying weights from vertex to vertex within one mesh are gone. The Weights panel assigns exact weights and copies between meshes. Mesh faces, edges and outlines are edited only in the viewport.

Physical input, screen readers and Windows are NOT VERIFIED. No release coverage change.

## Workspace tabs and viewport tools

[Issue #313](https://github.com/aydinuzmez/DynaMo2D/issues/313) tracks DYN-P07-AC05-S03. Testing / PARTIAL on a local macOS ARM64 Release candidate based on `727c646`.

| Acceptance | Evidence |
|---|---|
| All tools fit at 1080 × 640 with labels | `editor.workspaces` opens each tab at that size and checks that every button is inside the strip, unclipped, not overlapping, labeled and has an icon. The four window captures were inspected. |
| Keyboard, focus and accessible names | The same test walks the tool order with Tab and Shift+Tab, checks that keyboard focus stays on a control, that a mouse focus returns to the viewport, and that names, descriptions and shortcut hints are present. |
| Presets and saved layouts migrate | `editor.gpu-workspace-restart` opens settings recorded with the previous editor, restores both custom layouts and checks that the original keys are unchanged. `editor.workspaces` checks which mode each layout moves to. |

- Native preset, run alone: 60 of 60 passed. Background preset: 134 of 134. UI inventory suite: 17 of 17.
- An earlier native run passed 57 of 60. `editor.image-sequence`, `editor.slot-secondary-tint` and `editor.clipping-attachment` failed. None reported a wrong color, and the longer run times are consistent with a frame capture missing its 2 second limit. Without a code change, each then passed 10 of 10 repeats and the next full run. The cause is unconfirmed.
- Building the migration check with temporary docks inside the running editor crashed Qt's dock tab handling. The check now uses recorded settings instead. The crash was not reproduced with settings from the previous editor.
- [Issue #316](https://github.com/aydinuzmez/DynaMo2D/issues/316): on 2026-12-22 the Release editor from `c46cc37` crashed during owner review when the Weights tab was opened. The settings held saved Setup layouts for Rig and Mesh only, so the default layout was built. That code added each tabbed panel to a dock area before moving it into its tab group. Qt then took the panel out again, showed every tab bar and reached a deleted one. A copy of the saved layouts crashed on each of four attempts in Release and ASan/UBSan. Turning off dock animation did not help. The panels now join their tab group directly.
- `editor.workspaces` now opens every Setup tab without a saved layout while other panels share a tab group with each main panel. It crashes on the former code and passes on the fix. A temporary check made 1055 random tab, panel, float, reset and maximize steps in Release and 619 in ASan/UBSan without a crash or memory report. Background preset: 135 of 135. `editor.workspaces`, `editor.gpu-workspace-restart` and `editor.gpu-mode-integration` passed in Release and ASan/UBSan. The full native Release preset passed 68 of 68 on `c654b84`, which contains the fix. The crash in the migration check above may have the same cause. This was not checked.

Follow-up based on `2e5e827`: the strip shows the transform values of the active tool in Rig and Animate, and `animation.key_transform` keys them. `editor.workspaces` checks typing, stepping, full precision after leaving a shortened value, different values in a selection, a refused zero scale, posing without a setup change, keys for both shown channels in one history entry, a repeated key, an edited key and undo. The strip still fits at 1080 x 640 and takes one more row there. With ASan and UBSan the background preset passed 135 of 135, and `editor.workspaces` and five related native tests passed. First failures on record: `editor.workspaces` failed at the View menu check once, while other apps were in use on the Mac, and at a command count that the new command had changed. It then passed three of three. The cause of the first failure is unconfirmed. The full native Release preset has not run on this change.

Overnight follow-up on 2026-12-23, local commits `159e7c4` to `9f1eb1b` and the review changes after them:

| Change | Evidence |
|---|---|
| Bones, handles and names | Focused native tests and window captures of each tab |
| Hierarchy icons, folders and the visibility eye | `editor.workspaces` checks folders, filtering, the eye and undo |
| Clip preview in Weights | `editor.workspaces` checks that no key is written, the setup is unchanged, and Repeat, Stop and leaving the tab |
| Overlapping rigs and images | `editor.workspaces` checks bone and image selection |
| Smooth Bezier start | Automated curve tests and `editor.workspaces` |
| Don't move switch | `KeepChildren` tests and the bone transform check in `editor.workspaces`, with one undo step |
| Bone list, driven bone message | `editor.workspaces` switches the painted bone, selects an unbound bone and checks both messages |

An animator role used the running editor and reported twelve findings. Nine are applied, one of them only as a message. The other three change established input. The owner approved them on 2026-12-23 and they are implemented:

- Undo and Redo step through unkeyed pose changes in order with project edits. `editor.workspaces` checks two pose changes around a later project edit, and `editor.gpu-ffd-stage-one-smoke` checks FFD offsets above an Auto Key edit. That test expected the former order and failed first, so its expectation was changed.
- A click picks a handle, target or bone before a name. `editor.workspaces` and `editor.gpu-shared-rig-smoke` press each of them through a name.
- Weight, mesh point and bone creation tools end in a tab that does not offer them. `editor.workspaces` checks Weights, Mesh and back. Mesh and Weights select bones without moving them unless Test pose is on or a transform tool is chosen there. `editor.workspaces` drags a bone and uses the arrow keys and Last Tool in both tabs, in Test pose and back in Rig. The handles were viewed in Rig, Weights, Test pose and Mesh on macOS. During development `editor.workspaces` failed once because the View menu did not stay open, with no established cause, and then passed three repeats. On `72f76c1` background passed 139 of 139 and native 68 of 68.

On `9344f53` the Release presets passed: background 139 of 139 and native, run serially, 68 of 68. With ASan and UBSan the background preset passed 139 of 139, and the three named native tests passed.

Fix weights, the follow-up to `e4f483f`, replaces a list of nine commands with Clean up and Copy from image in a bar below the viewport.
`editor.gpu-weight-cleanup-smoke` checks the whole-mesh preview, a selection change while it is open, Escape, Cancel, Apply as one undo step and the end of the tool. `editor.gpu-mesh-smoke` checks the copy preview, the message for points that the other image does not cover, and Apply with Undo. Its first run failed because the new check compared the project revision after Undo; the check now compares the edited character.
macOS ARM64 Release passed 139 of 139 background tests, these two tests, `editor.workspaces` and `editor.gpu-shared-rig-smoke`. The bar was viewed in the running editor at 1280 x 800, where Clean up was applied. ASan and UBSan were not run. Windows remains NOT VERIFIED.

The default Animation panel height is now 30% of the window. At 1280 x 800 the panel went from about 296 to 264 px and the Animate viewport from about 380 to 412 px, measured on captures of the default layout. All six rows of the sample clip stayed visible. `editor.workspaces` now fails when the panel takes more than 45% of a 1080 x 640 window. Its first limit of 40% failed at 262 of 640 px, because Graph needs a canvas of 140 px; the limit was corrected. The workspace restart, three timeline and shared rig native tests passed.

The first full native run on `d4bea93` passed 67 of 68. `editor.gpu-weight-cleanup-smoke` failed, and then in three of six repeats. The viewport drops a weight preview when it loses the focus, so reopening the bar could lose its preview for up to 100 ms and Apply could refuse a fix. The bar now moves the focus before it previews, and Apply stages an unchanged fix again. The test covers the focus change and passed 20 of 20 repeats after the correction.

On `3982eb7` background passed 139 of 139. The first full native run passed 67 of 68: `editor.gpu-stack-controls-smoke` got no captured frame within its 2 s limit. The cause is not established. The test then passed 32 of 32 repeats, 22 of them with capture tracing, and a second full native run on the same commit passed 68 of 68. ASan and UBSan were not run on these changes.

Owner review found Clean up disabled without a reason when no mesh was selected. The bar now opens and asks for a mesh. `editor.gpu-weight-cleanup-smoke` covers the choice, and both states were viewed at 1280 x 800. Background passed 139 of 139, with the weight, workspace and shared rig native tests. `editor.gpu-mesh-smoke` failed three of four times while the desktop was in use. The two traced failures show the test window inactive and not exposed just before they stopped; the first failure was not traced. With the desktop idle it passed 3 of 3. On `e8e3bd1` the full Release presets then passed on an idle desktop: background 139 of 139 and native 68 of 68. The owner confirmed the flow in the running editor.

Owner review found that the accepted Animation panel draft had row values, row key buttons and X and Y groups that were never built. They are now in the Dopesheet, and Graph has the values and buttons. Alternate rows have a lighter background. `editor.workspaces` checks values, units, refused input, Undo and Redo, Auto Key, group keys, collapsed groups, row alignment and Setup. The four macOS timeline reference images were replaced because the rows changed. Values, typing and Graph were viewed at 1280 x 1000. The owner then asked for row dragging. The same test covers dragging both ways, small movements, Escape, Undo, whole numbers and Auto Key, and a drag with its Undo was viewed in the editor. On `389ffda` background passed 139 of 139. The first native run passed 66 of 68. `editor.deform-inspector` and `editor.shape-inspector` failed one after the other with no focused control, while the desktop was in use. Another active window is the likely cause but was not recorded. Both passed three separate repeats, and a second full native run passed 68 of 68. Foundation run 51285819566 on `9dc9cc9` then failed to build the Windows editor, because a test variable was named `near`, which Windows headers define as a macro. The variable is renamed. ASan and UBSan have not run on this change. Windows remains NOT VERIFIED.

 Rotating an IK-driven bone still changed nothing at that time; only a message was added. On 2026-12-23 a local change made the free target of an IK or aim constraint follow the rotated bone and made targets draggable in Animate. `editor.workspaces` covers both bones of a chain, an aim bone, the stop at a straight joint, Escape, Undo, Auto Key on and off and a mirrored rig, with synthetic pointer events. Both modes were also viewed in the editor. The full native preset has not run on this change. The role did not test shortcuts, menus, playback smoothness or scale, shear and IK drags.

On 2026-12-23 a local change moved Trace image and Simple hull from a dialog to a bar below the viewport, with the new mesh drawn on the character. `editor.gpu-viewport-topology` covers the preview, Escape, Enter, Apply, Cancel, a changed selection, tab, character, revision and project, and exact undo and redo on standalone, linked and pinned rigs. The bar, Apply and Undo were also viewed in the editor. Background tests passed 141 of 141, and 12 of 13 affected native tests passed in one serial run. `editor.gpu-mesh-smoke` failed there once and then passed 4 of 4 while the Mac was idle. `editor.gpu-viewport-topology` failed intermittently twice while the Mac was in use, once at the contour diagnostic check and once without saved output, and then passed 6 of 6. Lost window focus is suspected and unproven for both. In a macOS ARM64 Release build, a preview of a 2048 × 2048 opaque image at Detail 64 took 2.8 to 3.0 ms on average over 30 runs (3.3 ms at most) and drew 12,416 edges in under 0.5 ms of CPU time. The full native preset and the sanitizer presets have not run on this change.

On 2026-12-23 a local change removed the dialogs that added IK, aim, transform, path and physics constraints. `editor.constraint-authoring` covers all kinds except path and physics: one undo step, exact undo and redo, unchanged bone tips, both elbow sides on plain and mirrored bones, the choice of the chain, a rejected pick, Escape and the messages for a missing chain or path. `editor.path-constraint` covers one and two paths and several bones, and `editor.physics-constraint` the default values and reopening. IK, aim and transform, with picks in the hierarchy and viewport, were also viewed in the editor. Background tests passed 141 of 141, and 16 of 16 affected native tests passed. The full native preset and the sanitizer presets have not run on this change.

On 2026-12-23 a local change removed the dialogs that added slots, clipping shapes, bounding boxes, paths and points. `editor.attachment-authoring` covers the slot. `editor.clipping-attachment` covers the mask in an empty slot, undo and redo of the mask with its skin entry, a topmost slot and a slot that already shows an image. `editor.path-attachment` covers a rig without a skin and the message when there is no second slot, and `editor.hitbox-attachment` and `editor.point-attachment` cover their shapes. The tests for Cancel and typed polygons went with the dialogs; `editor.shape-inspector` still checks that crossing edges are refused. The slot, path, bounding box and the mask in an occupied slot were also viewed in the editor. Background tests passed 141 of 141, and 19 of 19 affected tests passed. The full native preset and the sanitizer presets have not run on this change.

On 2026-12-23 the full Release presets passed on `ea0a1e0`, which holds the four local changes from `934ef68` on, in a separate macOS ARM64 build: background 141 of 141 and native 68 of 68, with the Mac idle. An earlier full run on a later local candidate, which contains `ea0a1e0`, had passed background 141 of 141 and native 65 of 68 while the Mac was in use and another application was in front. `editor.gpu-mesh-smoke` failed at the embedded weight projection check, `editor.gpu-stack-controls-smoke` timed out, and `editor.gpu-first-frame-recovery` ended while it waited for a drawable. On `ea0a1e0` each of the three passed three repeats and the full run. Lost window focus is suspected and unproven, and the first failures stay on record. The sanitizer presets have not run on these changes.

On 2026-12-23 a local change removed the dialogs that added region and mesh attachments, reference images and skins, and added the Images folder of the hierarchy. `editor.attachment-authoring` covers the folder as the answer to a request, Enter, Cancel, a new selection, an unreadable file, the choice between two meshes, the size and position of a placed image, its skin entry and two new skins. `editor.reference-image` covers projects without images and with one image, PNG files dropped into the viewport and onto bone and slot rows, copies of outside files, refused drops, the double click, search, undo and reopening. The drops are Qt events: a real drag from Finder or from the folder was not tried, and Windows drops into the viewport are not verified. The first run found that Enter opened the search instead of using the image, and that Delete would have reached the selected object from an image row. Both were fixed. The folder, a request for a slot and the double click were also viewed in the editor. In one of seven scripted starts of an earlier candidate the viewport stayed empty after the window was resized right after launch. Three repeats showed the character. The cause is unknown. Both tests passed on this change with an unlocked screen, and background tests passed 141 of 141. A full native run, which also held the later key editing change, passed 53 of 68: the screen had locked by itself, and `editor.attachment-authoring` and the Timeline tests that failed there had passed minutes earlier. It counts as a lost test window. On `cb14137`, which holds both changes, the full Release presets then passed in a macOS ARM64 build with an unlocked screen: background 141 of 141 and native 68 of 68. The sanitizer presets are open for this change.

On 2026-12-23 a local change replaced the dialog for selected animation keys with a section of the Inspector. `editor.gpu-timeline-keyboard` covers the section with the keyboard: a used frame, text that is not a number, Escape, the Tab order and one undo step for each change. `editor.gpu-dopesheet-smoke`, `editor.gpu-timeline-layout-smoke` and `editor.gpu-animation-smoke` cover the double click, rotation in degrees, untouched values, a decimal comma, a change of handles on several keys and a refused handle. These four tests passed with an unlocked screen. A double click on a key, its fields and a selection of two keys were also viewed in the editor. The full Release presets passed on `cb14137`, as recorded above. The sanitizer presets are open.

On 2026-12-23 a local change made images dropped into the viewport loose: they belong to no bone until they are attached in the hierarchy or with Attach to Bone. The same change corrected the transform handles of an attachment whose bone is moved by a constraint in Setup. They stood beside the image, and a drag made it jump. `editor.reference-image` covers the drop, attaching one and several images to a turned bone, a filled slot, place, rotation, scale and visibility, undo, picking, the absence in clips, saving and the corrected drag. `RigFormat.LooseImagesKeepTheirPlaceAndOlderReferencesStayTheSame` covers the file format. Background tests passed 142 of 142, and six focused native tests passed on macOS ARM64 Release. The command, its place in the viewport and the hierarchy note were also viewed in the editor. The sanitizer presets, a drag with a real mouse and Windows are open.

The full native run on `b48543f` passed 63 of 68. `editor.workspaces` still expected 15 commands in the Attachments menu, and it now expects Attach to Bone too. `editor.slot-secondary-tint`, `editor.gpu-mesh-smoke`, `editor.gpu-nested-warp-smoke` and `editor.gpu-ffd-foldover-playback-smoke` passed when repeated alone. The Mac was used during the run, and the log of the last one shows that its window lost the focus and was covered. That is the likely cause for all four, but it is not proven. The full native run must be repeated. One background test, `ProjectFormat.NewSiblingsStayLastAfterReopening`, failed once because it depended on one random project scope: 14 of 300 repeats failed. It now draws a new project in each round, and 3000 repeats passed.

On 2026-12-23 a local change replaced the window for animation events with a section of the Inspector, and made a dragged event snap to whole frames. The event part of the native animation test was rewritten for it. It compiles, and background tests passed 142 of 142. **No native test has run on this change, and it has not been viewed in the editor.** The owner moved the native tests to the evening.

Four more local changes on the same day removed the remaining windows of the Animation panel, except the confirmation of a bone transfer, the audio file choosers and the color choosers of the ghosts:

| Commit | Change |
| --- | --- |
| `31bccd2` | Offset and scale of several key times are fields of the Inspector |
| `5598c5e` | Add Property is a searchable list over the channel column |
| `b5d494e` | Ghost settings and the mix preview are bars below the viewport. The pose cannot be edited or keyed during a mix |
| `0199d78` | Names, speed, audio start, crossfades, length and frame rate are asked in the panel |

Each one passed 142 of 142 Release background tests. On `0199d78` the ASan/UBSan background preset also passed 142 of 142. Their native tests were rewritten and compile, but **no native test has run on them and none has been viewed in the editor.**

First failures on record. `editor.gpu-mesh-smoke` failed once in a full native run on `2a2908d`, at the boundary weld check. Repeats on the same Mac while it was in use passed 5 of 5 on the previous build and 3 of 5 on the new one, and 3 of 3 while idle. A covered window is suspected and unproven. `editor.workspaces` stopped intermittently because the clip preview test left its clip behind; the test now deletes it. With the screen locked, 14 native tests that need an active window fail, and the same 14 fail on the previous build. During the review changes, `editor.workspaces`, `editor.gpu-mesh-smoke` and `editor.gpu-mode-integration` failed because of the changes themselves and passed after the fixes. The full native run on `f2dcc87` passed 67 of 68. `editor.gpu-timeline-golden` differed only in the panel footer, where the Graph and Dopesheet style had changed on purpose. All differing pixels were inside the footer, the new captures were inspected and the reference images were replaced. On `fd95ce2` the full Release presets passed: background 139 of 139 and native, run serially with the screen unlocked, 68 of 68. With ASan and UBSan the background preset passed 139 of 139 on `f2dcc87`; the later commit changes only a tab style and the reference images.

Fix weights commands need the Weights panel open. More Commands still repeats some tools. Users with a saved custom shortcut profile keep their bindings and do not receive the new defaults.

Physical `cmd + E`, `cmd + K` and `F5` to `F8` delivery, screen readers and Windows are NOT VERIFIED. No release coverage change.

## Task menus and command search

[Issue #312](https://github.com/aydinuzmez/DynaMo2D/issues/312) tracks DYN-P07-AC05-S02. Testing / PARTIAL on a local macOS ARM64 Release candidate based on `7632e07`.

- Background preset: 134 of 134 tests passed, including the new `editor.command-catalog` test for homes, unavailable reasons, filtering and ranking.
- UI inventory suite: 17 of 17 passed. It fails when a registered action has no home, when the catalog names an action that no longer exists, or when an Add or item menu command is missing from its menu source. The corrected inventory lists 344 actions.
- Native preset, first complete run on the integrated change: 57 of 60 passed on macOS ARM64. `editor.workspaces` passed after its first run exposed 11 actions without a home and a compact width check that assumed six quick buttons. A final button styling edit followed. The build, the background preset and `editor.workspaces` were rerun after it.
- A live window capture confirmed the project bar, + Add and the item menu button.

Three failures in that run also occurred with the editor sources from `7632e07`. All three were resolved, and the native preset then passed 60 of 60 on the final code, with 134 background and 17 inventory tests.

| Test | Cause | Resolution |
|---|---|---|
| `editor.clipping-attachment` | Product defect. Zoom To Fit and Frame Selection used the size from the last drawn frame, so framing after the Animate layout change cropped the artwork. The test also required an unchanged viewport height, while the first key resizes the Animation dock by 4 logical px. | Framing now reads the current viewport size. The test compares width and requires both quads to be fully framed. It fails without the product fix. |
| `editor.gpu-viewport-topology` | Outdated test. Split Mesh Edge is available only in the Tools panel, which this fixture does not create. | The test matches bound command ids and dispatches panel-only commands through the ActionRegistry. |
| `editor.attachment-authoring` | Order-dependent fixture. Loose artwork from the preceding recovery step sometimes covered the rig. | The fixture removes that artwork first. It passed 8 of 8 repeats. |

Open design question: siblings sort by persistent object id. Each allocation scope is random, so objects added after a project is reopened can sort before or after existing siblings. The order is stable once created, but it does not follow creation order. No ordering or format change was made. Resolved on 2026-12-23: siblings follow the issue order of the scopes, which the file now keeps. No record or format version changes. An older editor that saves the file sorts the scopes again and loses that order. `ProjectFormat.NewSiblingsStayLastAfterReopening` and `ProjectFormat.CopiesFollowTheirSourceAfterReopening` cover creation, copies, Undo, Redo and 12 later sessions. A first version that ranked the older siblings was dropped because it changed their records. A temporary build that always issued earlier-sorting scopes passed native 68 of 68. On `6418187` background passed 141 of 141. The first native run passed 61 of 68: it started while the display was off and the screen locked, which the recorded front window shows, and `editor.workspaces`, `editor.audio-reference` and five Inspector tests failed. With the screen unlocked, the full native run passed 68 of 68. The draw order of loose images without a slot still follows the ID.

Early `editor.workspaces` repeats also failed three times at different steps, including a missing active window. One step gave no message, so the cause is unconfirmed. In the later alternating comparison the previous and new editors each passed 14 of 14. The project bar check now names the failing line.

The item menu for each object type, command search inside the running editor, physical input, screen readers and Windows are NOT VERIFIED. No release coverage change.

## Bone binding and automatic weights

PRO-041, Testing / PARTIAL on a local candidate based on `ef479b6`. A mesh made from an image was bound to the bone of its slot, and no editor command could bind another one. The earlier acceptance of weight binding used fixtures that were bound already. **Bind bones** and **Auto weights** in the Weights tools close that gap.

| Check | Result |
|---|---|
| `Deformation.BindingABoneKeepsTheMeshInPlaceAfterTheSetupPoseMoved` | PASS. New bones and new weights leave every point in place within 1e-9, also after the setup pose changed since the first bind. One undo restores the mesh. |
| `Deformation.SmoothWeightsFollowTheNearestBoneLineAndBlendAtTheJoint` | PASS. Covers the blend at a joint, no blend, locked bones, unchanged weights and invalid input. |
| `Deformation.RemovingABoneGivesItsWeightsToTheOthers` | PASS. Covers points that lose every bone, repeated bones and a bone of another rig. |
| Background preset, macOS ARM64 Release | 145 of 145 |
| Background preset, macOS ARM64 ASan/UBSan | 145 of 145, no memory errors |
| Clicks on bones, the bar, the weight preview and one undo step (`editor.gpu-weight-cleanup-smoke`) | Written, NOT RUN. It needs a window, and native tests wait for an idle Mac. |

The first background run passed 144 of 145. `tools.ui_inventory` expected two fewer commands without a menu entry, and the count was updated. The rigid Auto Weights command of the Weights panel keeps its behavior and is labeled Assign to Nearest Bone Start. A linked character that uses a rig from another file cannot bind bones. A character with its own weights keeps them. Physical input, screen readers and Windows are NOT VERIFIED. No release coverage change.

## Animator review: keys, clips, export and setup

Testing / PARTIAL on the local commits `f7ffd4a` to `7338fdc`. A review of the editor from the view of an animator listed the gaps. Each one is a separate commit.

| Work | Background evidence | Written for a window, NOT RUN |
|---|---|---|
| Paste replaces occupied keys, loop ends join smoothly, keys go to the opposite side (`f7ffd4a`, `c56026d`, `b3c5827`) | Tests of the key plan, the loop and the side names | Paste over occupied frames in the timeline test |
| Export for Game Engine (`b42a1d6`) | `editor.runtime-export` writes a rig, reads it back, updates the folder, keeps files of the engine and refuses a foreign folder | The export window has no test. The result was not imported into Unity. |
| Undo returns to a dropped pose, Key Whole Pose, remembered Auto Key (`c34e678`) | None beyond the command inventory | The return to a dropped pose. Key Whole Pose and the remembered Auto Key have no test. |
| Rename, duplicate and delete a clip (`8a1edb0`) | The copy command in the animation tests | All three commands in the timeline test. The context menu has no test. |
| Slot order in the Inspector, spread image drops, bone names (`7338fdc`) | `Arrange.KeepsBoxesApartAroundTheOrigin`, `Project.NamesNewBonesAfterTheirPlace` | The arrows, a drag of a row and two dropped images in the rig tests |

| Preset on `7338fdc` | Result |
|---|---|
| Background, macOS ARM64 Release | 152 of 152 |
| Background, macOS ARM64 ASan/UBSan | 152 of 152, no memory errors |
| Native Release | NOT RUN. It waits for an idle Mac. |

First failures on record: the loop test failed once because its keys already had smooth handles, and its data changed. The export refused a rig without textures (149 of 150), and it now writes an empty atlas for it. The command inventory rejected the clip commands until they were registered one by one. Values pasted to the opposite side are swapped and not mirrored. Physical input, screen readers and Windows are NOT VERIFIED. No release coverage change.

### Second review

A second review read the code of these commits without opening the editor and found ten gaps. `ad906b5` to `8d0979b` close them.

| Gap | Change | Evidence |
|---|---|---|
| Another clip dropped an unkeyed pose for good, and other edits hid it while its values waited. Undo of a clip command opened the first clip. | `ad906b5` | Written into the clip preview and timeline tests, NOT RUN |
| Sound, images over 2044 pixels and a renamed rig stopped the export. The folder was not remembered. Loose images were left out silently. | `729c881` | `editor.runtime-export`. The remembered folder has no test. |
| Smooth Loop did not say why a channel stayed open. | `5607f87` | `Animation.LoopSmoothingSaysWhyAChannelStaysOpen` |
| Newly bound bones had no weight, without a note. | `ac72e94` | None |
| The slot list moved one slot at a time. | `8d0979b` | Written into the rig test, NOT RUN |

On `8d0979b` the background preset passed 153 of 153 in Release and with ASan/UBSan, without memory errors. The first run of the extended export test failed because its loose image had no file. Its data was corrected. The native preset has not run.

A third reading found seven defects in these fixes, and `c9cd709` to `b36f8a8` correct them. The slot list kept earlier slots selected and moved them along. With a full history of 100 edits, Undo returned to an old pose before it took back the last edit. A key on another frame lost a dropped pose. An export could replace the file of another rig with the same name. The remaining three concern Undo in Setup, the clip that opens after a deletion, and a refused clip command. `Project.HistoryPositionKeepsCountingWhenTheHistoryIsFull` and `editor.runtime-export` cover the history and the export. The other checks are written into window tests and have NOT RUN. The reading also found a mistake in the written draw order check, which was corrected. On `b36f8a8` the background preset passed 154 of 154 in Release and with ASan/UBSan, without memory errors.

### Mirrored keys, names, texture coordinates and first steps

Commits `1940d31` to `1e023e0`:

- `1940d31` pastes keys mirrored left to right for the other side. `Animation.MirroredKeysReflectThePoseLeftToRight` covers turns, positions, IK targets and bends, parts without a side, and a return to the first pose.
- `32c1870` takes names in the hierarchy row and deletes without a question. `e14f4d3` opens texture coordinates beside the character. `99f7b45` shows the first steps of an empty project. Their checks are written into window tests and have NOT RUN. Nobody has viewed them on screen.
- `1e023e0` fixes the crash in Qt's queued `displayLayer` callback. Qt queues work for its own Metal layer and does not retain it. The editor replaced and released that layer for the first frame, so the queued work used freed memory. This can affect any start of the editor, not only the recovery fixture. The new `editor.metal-layer` test shows no window. It crashed in 30 of 30 runs with the same call stack before the fix and passed 30 of 30 after it. The earlier failures of `editor.gpu-first-frame-recovery` stay on record. Its repeated native run with the fix is open. The separate exposure loss before the first frame is not explained by this.

On `1e023e0` the background preset passed 156 of 156 in Release and with ASan/UBSan, without memory errors.

## In-window project menu

[Issue #311](https://github.com/aydinuzmez/DynaMo2D/issues/311) tracks DYN-P07-AC05-S01, AC09 and AC36 (PRO-011 and PRO-003). Testing / PARTIAL on a local candidate based on `9974d87`. The macOS ARM64 Release build uses Metal and has Python disabled.

The project bar compares the complete set of original menu command pointers with the new menu before retiring duplicate groups. The workspace test checks command parity, the absence of duplicate project commands, Untitled and long modified filenames, compact mode, keyboard entry with Space, Return and Down, first command selection and Escape. The router test covers opt-in Alt and F10, Alt chords and text isolation using synthetic events. The 22 focused editor tests include preferences, welcome, recovery through the workspace exercise, layout restart, selection groups, mode changes, timeline layout and rendering, animation and deformation. The UI inventory suite passed 14 tests.

Both specialists inspected the running editor with a sample project. The first review found striped submenu indicators on macOS. The editor style now draws directional chevrons with the existing menu geometry. The system menu exposed only the DynaMo application group. The live menu showed the build version, direct commands and shortcut hints. On the corrected build the UI reviewer confirmed all ten arrows, including the selected Settings row. The UX reviewer confirmed that the first Escape closed Settings, the second returned focus to the logo and Tab and Shift+Tab moved to Open and back. Project opened in the initial keyboard check. The repeat reached Settings instead, so no fixed arrow count is asserted.

Application focus follow-up. The workspace smoke test sends the inactive application signal with two menus open, checks that neither popup remains, then exercises keyboard reopening. In a separate live macOS run the Cocoa trace showed the main and Settings menus visible, the editor resigning key window status when another process activated, and both menus hiding in reverse order. After the window became key again, the logo reopened the menu. A queued visibility check also handles menu requests delivered while inactive.

Outstanding checks include native Windows behavior, screen readers, Python-enabled scripting, read-only documents, multi-display and full-screen transitions and a complete native application services audit. No release coverage change.

Live Cocoa tracing confirmed dismissal of Settings and the root menu on deactivation and reopening after activation. The first run passed 21/22 with a transient mode button width mismatch (206 to 213). The context test passed five isolated repeats and the unchanged macOS ARM64 Release candidate passed all 22 on rerun. The width discrepancy remains unexplained. Windows verification remains open.

The existing logo now expands across the quick actions with a build version badge. The popup starts at New Project. Four macOS ARM64 Release tests passed (workspaces, preferences, workspace restart and input). The workspace exercise verifies popup and button widths, first command and restoration. Live accessibility inspection confirmed version 0.1.0 on the trigger and all four quick actions returning after Escape. Windows verification remains open.

The macOS application menu now exposes only About DynaMo and Quit DynaMo. The initial role merge hid About. Creating the native bar before adding roles and updating the native menu before the test invocation resolved the issue. Four focused macOS ARM64 Release tests and 14 UI inventory tests passed. Live inspection confirmed the two entries, branded version 0.1.0 dialog, Escape dismissal and clean Command+Q shutdown in a disposable instance. Quit uses the existing document close path. A dirty-document quit prompt was not separately exercised.

The project bar now places New Project before Open and Save As after Save. Both reuse existing project actions and active-profile hints. Four macOS ARM64 Release tests passed. The workspace test checks the six controls, icon and label presence, ordering of the two additions, hiding and restoration. No Windows verification.

Four focused macOS ARM64 Release tests passed. The workspace test checked the screen coordinate of the root popup edge against the divider, unchanged name geometry for Untitled and a long modified filename, the unsaved marker position and restoration after Escape. Windows remains unverified.
