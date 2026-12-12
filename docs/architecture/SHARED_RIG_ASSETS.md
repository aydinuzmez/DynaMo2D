# Shared rig assets

DynaMo treats a skeleton root as a reusable rig asset. Its document and root ID identify the source, and its content stamp identifies a committed subtree revision. A character is a separate project root. It links a rig by stable ID and may select a skin and replace individual bone, region and constraint properties. The rig keeps its own hierarchy and can be authored without a character. Existing Phase 04 rigs can retain their built-in appearance and be linked directly.

## Resolution and ownership

The default rig supplies all properties. A character can replace the full setup affine transform or individual translation, rotation and signed scale components. Component rotation and scale use the existing Y-up convention and retain inherited shear. A character can also change bone length, select a skin, substitute a registered image, compose a region-local offset or replace a constraint's mix and bend. Removing a property restores inherited behavior. Pose edits run after these inputs and remain transient.

The cache keeps immutable definitions by rig and revision, plus variants for distinct effective setup or constraint values. Characters with different skins and region image assignments can share the same definition. Each runtime instance owns its own pose arrays. The editor switches the displayed character explicitly. Its runtime does not resolve files during pose evaluation.

Rig commits publish a list of changed roots. Deleting a locally referenced bone, region, skin or constraint fails the staged transaction unless the group also repairs that reference. Rig subtree changes refresh only that root's compiled definitions when the host resolves again. Old poses retain the original snapshot by shared ownership.

## External sources

Register a project-relative path to a source file and pin its document ID and saved revision. A source exposes a direct skeleton root. A missing file, wrong identity, revision mismatch, invalid override or duplicate document identity at distinct registered paths produces a structured error. Cycles through linked source characters cannot occur because a link resolves directly to a skeleton root. A document cannot link to itself.

Refresh checks the new source's identity and validates every override before committing the pin. External Make Unique materializes a fresh embedded rig and rebases existing texture paths into the dependent project. The source project file and textures stay on disk. Use an explicit Save As to relocate a project while preserving references. It starts a clean session for the relocated copy. Full self-contained packaging is outside this phase.

In Setup, save the consuming project, then use **Rig → Link External Character**. Load a DynaMo project, review its read-only document identity and revision, and choose one of its master rigs and a character name. The action revalidates the reviewed pin and compiles the selected rig before submitting the edit. The consuming project registers or reuses the source's relative path. A new registration and character share one undo entry. The transaction uses the earlier registration command's index to resolve the asset ID, and the project format retains its existing relative linked-path representation.

Select a pinned character in the Tree and use **Rig → Refresh External Rig** to accept a compatible saved source revision. The Inspector shows the accepted revision and the current override counts. Refresh updates the selected pin and retains the character's overrides. Undo restores the earlier pin, whose source revision must still be available at the registered path for resolution. A different document identity or incompatible override produces an error and leaves the pin and history intact. Linking and refreshing only read the source project.

Criterion 13 covers these integrated link and refresh flows. Criterion 14 tracks broader external override authoring, conflict resolution and advanced revision diagnostics.

## Animation binding

A future clip will target a stable rig root ID and persistent bone IDs. Character appearance and setup replacements preserve these identities. A compatible rig update can rebind the same track IDs to the new runtime snapshot. Make Unique creates new rig and child IDs, so moving a clip to the copy requires an explicit binding map in the animation layer. Clip serialization and runtime animation evaluation belong to Phase 05.

### Character artwork and ownership in the editor

The Inspector reports the selected master rig revision and dependent count or the character's linked rig and sparse override counts. For pinned external characters it displays the pinned source document revision. Character Artwork can set an image and a translation offset for an existing attachment. Image inheritance and transform inheritance are independent. Editing translation preserves the existing linear part of the offset. The guarded dialog writes one character record through the Command API.

In Setup, Assign Character Mesh uses the selected embedded linked character and an effective slot and skin key. It lists existing mesh attachments owned by that slot. One transaction creates a non-fallback skin variant and selects it for the character. The variant carries forward the explicitly authored entries of its prior skin and replaces the chosen mapping. Other fallback mappings continue to resolve from the rig. The master skin, source attachments and mesh IDs stay intact. The operation does not transfer topology-dependent weight, FFD or warp data between different meshes. Undo restores the previous skin and removes the new variant. External mesh assignment remains outside this workflow.

Single-selection Tree menus and guarded rig and attachment forms show the named edit target. Master records show the owning rig and linked-character count. A linked-character record shows the character name. Guarded forms capture the project session and revision, selected target, preview character and mode. They reject Apply if that context changed while the form was open. Changing the preview character also cancels active viewport input before switching the scene owner.

Multi-selection Tree menus group scope by master rig. Setup shows the scope next to the Inspector controls and in the viewport status bar. The draw-order, constraint and mesh editors show the relevant rig or character in the dialog. Draw order checks its captured session and selection before applying. The mesh editor checks its session, selection, preview character and available animation context before submitting supported edits. The project revision check remains authoritative for writes.

A native Tree drag displays the captured source ownership on the drag image before placement. The drop handler rechecks the selection, document session and revision, preview character, and Setup mode. Bone and slot moves across master rig boundaries are rejected. Ordering remains an atomic Command API operation. Keyboard draw-order commands retain the existing shortcut bindings and use the current master scope shown in the viewport status bar. Linked-character preview disables shared draw-order changes.

The native attachment fixture uses a real Qt hide/show transition during capture readiness. It checks one activation request and strict Metal pixel validation under the original deadline. Once a frame is offered, the renderer's pending readback owns the callback together with its capture path and request ID. One subsequent capture can queue its own path and callback while the first readback is pending. Qt delivery remains scoped to the viewport lifetime.

During a weight stroke, the viewport reports the captured write owner from the stroke context. A linked stroke identifies the character even outside Pose mode. A master stroke identifies the owning rig and its dependent count. The Tree drag image identifies the source, and the status bar identifies the hovered drop target and whether it is available.

A native capture teardown fixture closes an auxiliary viewport with one Metal readback in flight and one capture queued. Destruction releases both callbacks, cancels viewport-owned Qt work and releases the renderer before the native surface. Destruction cancels delivery for these requests. No image is published or reported as saved.

Viewport transform, Create Bone and Setup mesh gestures display the ownership scope captured at pointer press. That scope remains visible during movement, including when mesh diagnostics are shown. A change to object selection cancels active gestures before the new selection is installed. Character and mode changes use the established cancellation paths.

The linked pose fixture exercises Rotate, Scale and Shear through Qt pointer events. It checks the captured character scope, sparse overrides, peer and master isolation, and exact history. The Create Bone and mesh fixtures switch the preview owner while the pointer is held and check that cancelling preserves the project and history.

The cold-restart fixture reopens the saved document during Create Bone and mesh vertex, edge, face and warp gestures. Session replacement cancels the captured input before installing the replacement. The old movement and release leave the replacement's records, revision and history intact. Each gesture can start again on the new session.

### Duplicate Rig and embedded Make Unique

The Rig menu enables Duplicate Rig for a single skeleton and Make Character Rig Unique for a single linked character in Setup. The name prompt identifies the source master and dependent count or the character whose rig will change. Accepting the prompt requires the captured document session, revision, preview character, selection and Setup mode to remain current.

Duplicate Rig creates a new skeleton and descendants with independent persistent object IDs. Internal references such as constraint targets and mesh attachments point to the copied records. Registered artwork assets can remain shared. Embedded Make Unique retains the character ID, creates an independent embedded rig with fresh IDs, and points the character at that rig. Supported sparse setup, artwork, constraint and weight overrides are materialized into the new rig. Other characters keep their original links. Undo and redo restore the linkage and copied records as a single history entry. Transient runtime poses and animation clip rebinding remain distinct from this setup and appearance workflow.

### Pinned character overrides and playback

The Tree identifies external characters. Its tooltip and the Inspector show the registered relative source path, source document ID, master rig ID and pinned revision. The Rig menu and external-character Tree context menu share action registration for refresh, artwork, skin, bone overrides and read-only clip preview. Setup actions require an eligible single character.

The bone dialog selects bones from the resolved master, shows the inherited source value and edits the consuming character's sparse record. Reset removes the selected bone's override. The guarded form checks the document session and revision, full selection, preview owner and editor mode. It revalidates the pinned source before applying an external edit. The source remains read-only.

Refresh validates the candidate revision and existing overrides before committing the pin. Rejected override compatibility reports name the candidate and pinned revisions and include the underlying reason. A rejected refresh retains the old pin and every override. Restore the previously accepted source file to continue resolving that revision or provide a compatible newer source. Undo restores the earlier pin and does not restore file contents.

**Preview External Animation** plays or scrubs clips from the pinned master through the existing animation evaluator. It uses the selected character's effective setup and appearance, leaves the record and history intact, and clears the transient animation when closed. The consumer's animation authoring panel remains separate from this read-only preview.

Character overrides can select a source skin and edit supported bone, artwork, constraint and sparse weight fields. Creating an external-only skin mapping or editing the external master remains outside these operations.
