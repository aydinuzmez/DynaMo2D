# DynaMo — Phase 07 Master Specification

> Release scope. The original 40 criteria and historical acceptance tally are preserved. The supplied-action audit and historical compatibility criteria are Future. DynaMo Default, configurable shortcuts and essential production authoring remain Core. See the [release roadmap](../development/ROADMAP.md#release-scope).
## Professional Editor and User Experience

## 1. Phase Authorization

Phase 06 has been formally completed with 30/30 acceptance criteria passing within the verified macOS scope.

Phase 07 is now authorized.

Create the canonical phase specification at:

`docs/phases/PHASE_07.md`

Read and follow:

- Root AGENTS.md.
- Canonical project roadmap.
- Existing architecture decisions.
- Phase 04.1 shared rig and input architecture documentation.
- Phase 05 and 05.1 animation documentation.
- Phase 06 verification report.
- Performance baseline.
- reference input compatibility documentation.
- Supplied reference shortcut profile.

Preserve all previously accepted engine functionality.

Phase 07 must transform DynaMo from a technically functional editor into a professional, coherent, efficient animation authoring environment.

Do not begin Phase 08 without explicit approval.

## 2. Fundamental Product Principles

DynaMo is an open-source, professional, AI-native 2D skeletal animation editor.

Its interaction model must be familiar to experienced 2D animators while supporting DynaMo-specific capabilities.

The default experience must follow the documented professional interaction requirements for equivalent functionality.

This is a mandatory product requirement, not an optional theme or shortcut preset.

Preserve:

- Existing authoritative command architecture.
- Headless engine independence.
- Deterministic evaluation.
- Stable persistent identities.
- Shared rig architecture.
- Independent character instances.
- CPU and GPU deformation paths.
- Atomic transactions.
- Undo and redo.
- Portable project serialization.
- Future Python and MCP integration.

Do not introduce a separate UI-specific project model.

Do not embed an AI chatbot or provider-specific LLM interface.

## 3. Initial Editor Audit

Before implementation, audit the current editor comprehensively.

Inventory:

- Existing windows and dock panels.
- Temporary development interfaces.
- Menus and toolbars.
- Viewport tools.
- Selection systems.
- Hierarchy and property editors.
- Animation timeline.
- Dopesheet.
- Graph Editor.
- Mesh editing.
- Weight painting.
- FFD and warp editing.
- Shared rig workflows.
- Custom Rig Controls.
- Driven Parameters.
- Existing action registrations.
- Shortcut bindings.
- Context-sensitive interaction behavior.
- Missing UI access to existing engine capabilities.

Identify duplicated UI state, inconsistent selection behavior, inaccessible engine functionality, and temporary development interfaces.

Classify existing functionality as:

- Production-ready.
- Functional but requiring refinement.
- Incomplete.
- Missing.
- Not verified.

Document the audit before making major architectural changes.

## 4. Editor Architecture

Establish a maintainable presentation architecture using the existing Qt 6 Widgets and Dawn/WebGPU foundation.

Use appropriate Qt components, including:

- QMainWindow.
- QDockWidget.
- Model/view architecture.
- QTreeView.
- Custom timeline and graph widgets.
- Custom viewport overlays.
- Reusable property editors.
- Centralized actions.
- Shared styling resources.

Separate:

- Persistent project data.
- Editor session state.
- Workspace configuration.
- Selection state.
- Tool state.
- Playback state.
- Transient interaction previews.
- Rendering resources.
- Presentation components.

UI components must not directly mutate persistent engine data.

All persistent edits must continue through the authoritative command API.

Moving a panel, changing a toolbar, redesigning an inspector, or replacing a presentation component must not require rewriting animation or deformation logic.

Document the editor architecture and extension points.

## 5. Professional Main Window

Create a coherent main editor window with:

- Main menu.
- Context-sensitive toolbar.
- Setup and Animate mode controls.
- Central textured viewport.
- Project and rig hierarchy.
- Context-sensitive property inspector.
- Dockable animation editing panels.
- Playback controls.
- Status bar.
- Contextual tool options.
- Diagnostics and problem reporting.

Use the available screen space efficiently.

Avoid unnecessary permanent panels and excessive empty space.

The viewport must remain the primary authoring surface.

Support:

- Docking.
- Undocking.
- Floating panels.
- Tabbed panels.
- Panel resizing.
- Panel visibility.
- Layout restoration.
- Workspace reset.
- Full-screen or maximized viewport operation.

Do not force users into separate editing windows for ordinary rigging, mesh, weight, FFD, or warp operations.

## 6. Visual Design System

Create a consistent and maintainable visual design system.

Preserve the current general visual direction unless a change is necessary for usability or consistency.

Do not introduce a speculative final brand redesign.

Provide:

- Professional dark appearance.
- Consistent typography.
- Compact spacing.
- Clear visual hierarchy.
- Reusable icons.
- Consistent control dimensions.
- Selection and hover states.
- Active and inactive tool states.
- Disabled states.
- Warning and error states.
- Keyboard focus indicators.
- Tooltips.
- High-DPI support.

Centralize colors, spacing, typography, icons, and component styling.

Avoid hard-coded visual values scattered across editor widgets.

Use original or appropriately licensed icons and visual assets.

Do not copy proprietary third-party artwork, icons, branding, or source code.

Interaction compatibility does not require copying proprietary visual assets.

## 7. Workspace System

Implement configurable workspaces for:

1. Rigging.
2. Animation.
3. Mesh Editing.
4. Weight Painting.
5. Deformation.
6. Rig Controls.

Each workspace must provide an appropriate arrangement of the existing editor panels.

Workspaces must share the same underlying project, selection, viewport, and command architecture.

Support:

- Switching workspaces.
- Saving custom layouts.
- Restoring layouts.
- Renaming custom workspaces.
- Duplicating workspaces.
- Resetting to defaults.
- Persisting workspace configuration across application restarts.

Prepare architectural extension points for future:

- Python scripting.
- Motion Tracking.
- Runtime export.

Do not implement those future systems during Phase 07.

## 8. Reference Workflow Compatibility Audit

Perform a systematic interaction compatibility audit.

Use the supplied hotkey reference and existing compatibility matrix.

The supplied reference is the authoritative binding baseline.

Preserve the distinction between:

- reference application launcher 4.3.00.
- Previously inspected reference editor 4.3.39-beta.
- Unverified historical reference editor 4.3.00 behavior.

Do not claim exact historical version parity without direct evidence.

Audit all 394 supplied reference actions.

For every action, record:

- Reference action.
- Reference binding.
- DynaMo action identifier.
- Applicable editor context.
- Implementation status.
- Verification status.
- Known differences.
- Reason for any unsupported behavior.

Use explicit statuses such as:

- Implemented and verified.
- Implemented but not fully verified.
- Applicable but missing.
- Not applicable.
- Deferred with justification.
- Reference behavior not verified.

Do not artificially mark unsupported actions as implemented.

Prioritize all actions relevant to currently supported engine functionality.

## 9. Centralized Input Architecture

Preserve and extend:

- ActionRegistry.
- ShortcutManager.
- InputRouter.

All menus, toolbars, context menus, shortcuts, and future automation entry points must use consistent action identifiers.

Support:

- Context-sensitive shortcuts.
- Key press and release.
- Hold behavior.
- Temporary tools.
- Key repeat.
- Mouse button combinations.
- Modifier combinations.
- Click versus drag distinction.
- Keyboard focus.
- Modal interaction isolation.
- Text input isolation.
- Platform-specific shortcut mapping.

Prevent conflicting shortcuts from executing unrelated actions.

Do not distribute independent shortcut implementations across individual widgets.

Preserve the DynaMo Default profile as the default.

## 10. Shortcut Configuration

Implement a professional shortcut configuration interface.

Support:

- Searching actions.
- Browsing action categories.
- Editing bindings.
- Multiple bindings per action.
- Unassigned actions.
- Conflict detection.
- Context-sensitive conflict explanations.
- Resetting individual bindings.
- Resetting complete profiles.
- Creating custom profiles.
- Importing profiles.
- Exporting profiles.
- Restoring the DynaMo Default profile.

Preserve case-sensitive bindings, punctuation, alternate bindings, and supported numeric keypad distinctions.

Do not silently discard unknown future actions when importing profiles.

Verify platform-specific behavior where hardware is available.

Do not claim Windows verification from macOS tests.

## 11. Main Viewport Interaction

Refine the viewport into the primary professional authoring environment.

Support consistent:

- Cursor-centered zoom.
- Pan.
- Frame selection.
- Frame all.
- Selection.
- Multi-selection.
- Marquee selection.
- Additive and subtractive selection.
- Selection groups.
- Selection filtering.
- Context menus.
- Tool switching.
- Temporary navigation tools.
- Escape cancellation.
- Transform manipulation.
- Keyboard nudging.
- Visual selection feedback.

Preserve the existing accurate nonlinear deformation preview.

Support high-DPI displays and different viewport sizes.

Ensure viewport interactions remain consistent across Rigging, Animation, Mesh Editing, Weight Painting, and Deformation workspaces.

## 12. Professional Transform Tools

Complete and refine:

- Translate.
- Rotate.
- Scale.
- Shear.
- Pose manipulation.
- Bone creation.

Provide appropriate:

- Axis-specific handles.
- Uniform scale handles.
- Local and world coordinate modes where meaningful.
- Numeric property editing.
- Multi-selection transforms.
- Contextual transform options.
- Visual pivot indicators.
- Bone name overlays.
- Configurable overlay visibility.

Preserve correct handling of:

- Negative scale.
- Reflections.
- Shear.
- Parent-child transforms.
- Transform inheritance modes.
- Constraints.
- Character-specific setup overrides.

One completed manipulation must create one atomic undoable operation.

Escape must restore the original state.

## 13. Unified Selection Architecture

Establish a consistent selection model across:

- Main viewport.
- Hierarchy.
- Inspector.
- Mesh tools.
- Dopesheet.
- Graph Editor.
- Rig Controls.
- Deformer Stack.

Selection changes must propagate predictably.

Support appropriate selection types and contexts for:

- Bones.
- Slots.
- Attachments.
- Constraints.
- Mesh vertices.
- Mesh edges.
- Mesh faces.
- Warp control points.
- Animation tracks.
- Keyframes.
- Rig controls.

Prevent ambiguous selection changes from silently editing unrelated objects.

Selection and editor navigation must remain transient unless explicitly saved as project data.

## 14. Professional Hierarchy and Tree

Complete the project and rig hierarchy interface.

Provide access to:

- Projects.
- Master rigs.
- Linked characters.
- Bones.
- Slots.
- Attachments.
- Skins.
- Constraints.
- Meshes.
- Deformers.
- Rig controls.
- Animations.

Support:

- Expand and collapse.
- Search.
- Filtering.
- Multi-selection.
- Rename.
- Duplicate.
- Delete.
- Visibility.
- Context menus.
- Drag-and-drop reordering.
- Validated reparenting.
- Draw order manipulation.
- Selection synchronization.
- Keyboard navigation.

Use scalable model/view implementations.

Avoid rebuilding the entire hierarchy for every minor project change.

Prevent invalid hierarchy operations through authoritative validation.

## 15. Context-Sensitive Inspector

Implement a reusable property inspection system.

The inspector must display relevant editable properties for the current selection.

Support:

- Numeric fields.
- Boolean properties.
- Enumerations.
- Color controls.
- Asset references.
- Transform properties.
- Constraint parameters.
- Mesh properties.
- Deformer properties.
- Animation properties.
- Rig control values.
- Character overrides.

Provide:

- Multi-selection editing where meaningful.
- Mixed-value indicators.
- Validation feedback.
- Reset to default.
- Reset to inherited value.
- Keyframe indicators.
- Keyframe creation controls.
- Appropriate units and value ranges.

Continuous numeric dragging must use transient previews and atomic commits.

Design property metadata and editors for future Python and MCP discoverability.

## 16. Complete Rigging Authoring

Expose existing rigging capabilities through coherent professional UI workflows.

Support authoring and editing of:

- Bones.
- Bone hierarchy.
- Transform inheritance.
- Slots.
- Region attachments.
- Mesh attachments.
- Skins.
- Draw order.
- IK constraints.
- Transform constraints.
- Constraint ordering.

Provide clear workflows for creating, assigning, replacing, renaming, duplicating, and deleting supported rig elements.

Constraint targets and affected bones must be understandable from the hierarchy, inspector, and viewport.

Provide visual diagnostics for invalid or incomplete rig configurations.

Do not introduce new constraint solver families merely to expand Phase 07 scope.

## 17. Shared Rig and Character Authoring

Complete the professional UI for the existing shared rig architecture.

Users must be able to:

- Create master rigs.
- Create linked characters.
- Assign character-specific artwork.
- Assign character-specific meshes.
- Edit supported proportion overrides.
- Edit attachment overrides.
- Edit sparse weight overrides.
- Reset overrides to inherited values.
- Inspect rig revisions.
- Link external rigs.
- Refresh external rigs.
- Duplicate rigs.
- Make characters unique.

Clearly distinguish:

- Shared master data.
- Character-specific overrides.
- Inherited values.
- External references.
- Independent runtime poses.

Before editing shared data, make the affected scope understandable.

Do not silently mutate external rig source files.

Provide useful diagnostics for incompatible rig revisions and topology changes.

Support viewing and comparing multiple linked characters where practical.

Preserve independent playback and appearance.

Exercise refresh with live consumers of the prior immutable rig revision. Preserve independent instance state and retire the prior resources after their last use. Reject incompatible bind and topology revisions atomically.

## 18. Mesh Editing Experience

Integrate professional mesh editing directly into the textured main viewport.

Support the existing engine capabilities for:

- Mesh creation.
- Region-to-mesh conversion.
- Vertex selection.
- Edge selection.
- Face selection.
- Vertex movement.
- Edge movement.
- Vertex insertion and deletion.
- Face creation and deletion.
- Edge splitting.
- Edge flipping.
- Triangulation.
- UV editing.
- Topology inspection.

Provide appropriate overlays for:

- Mesh edges.
- Vertices.
- Selected elements.
- UV coordinates.
- Invalid geometry.
- Deformed versus setup geometry.

A dedicated UV or numeric inspection panel may be provided where useful.

Normal mesh authoring must not require the temporary auxiliary geometry editor.

Preserve topology validation and stable identity behavior.

Verify native, atomic rejection of invalid authored contours and constraints, including near-collinear inputs against a robust reference. Retain stable vertex IDs, UVs and weights across valid rebuilds. Verify artwork replacement combined with attachment-local affine UVs after an independent editor reopen. Cover overlay ownership and stale-session cancellation. Preserve the documented 256-vertex bound.

## 19. Weight Painting Experience

Create a professional weight painting workflow directly on the textured character.

Provide:

- Bone influence selection.
- Weight visualization.
- Heatmaps.
- Brush radius.
- Brush strength.
- Falloff.
- Add mode.
- Subtract mode.
- Replace mode.
- Smooth mode.
- Influence locking.
- Normalization.
- Numeric weight inspection.
- Selected-vertex weight assignment.
- Copy and paste.
- Reset.
- Existing automatic weight generation.
- Character-specific sparse overrides.

Provide clear visual feedback during brush interaction.

Maintain responsive previews.

Preserve one undo operation per completed stroke.

Escape must cancel the stroke.

Ensure the workflow is consistent with professional interaction expectations for equivalent tools.

Verify exact locked influences, normalization of unlocked values and deterministic tie handling in opt-in pruning. Validate rig, topology and bind compatibility before weight transfer. Preserve one-step history and character isolation.

## 20. FFD Editing Experience

Integrate Free-Form Deformation into the main viewport and animation workflow.

Support:

- Vertex-based deformation.
- Multi-selection.
- Soft selection.
- Translate, rotate, and scale manipulation where applicable.
- Setup and Animate contexts.
- Keyframe creation.
- Auto Key.
- Copy and paste.
- Reset.
- Deformation visualization.

Ensure FFD editing uses the actual active Deformer Stack result.

Preserve preview-to-commit consistency.

Do not introduce an approximate deformation preview that bypasses the accepted Phase 06 evaluation behavior.

Check authored deformation order with noncommuting stages and compare CPU and GPU positions on reflected rigs. Show locally inverted and collapsed evaluated triangles in the viewport. Distinguish whole-character reflection from local inversion. Allow intentional folds and leave geometry and animation unchanged. Rest-mesh validity remains a separate authoring rule.

## 21. Warp and Nested Warp Experience

Provide a professional viewport-based workflow for DynaMo Warp Deformers.

Users must be able to:

- Create warp deformers.
- Assign supported meshes.
- Configure lattice resolution.
- Select lattice control points.
- Manipulate control points.
- Multi-select control points.
- Use supported soft selection behavior.
- Configure interpolation.
- Edit strength.
- Create nested warp relationships.
- Inspect parent-child relationships.
- Enable or disable supported stages.
- Animate warp controls.
- Use Auto Key.
- Reset deformation.

Display the lattice directly over the textured character.

Make nested warp selection and editing understandable.

Use consistent visual distinctions between active, inactive, parent, and child lattices.

Do not require a separate warp editing window.

DynaMo-specific warp interactions must extend the established professional interaction model naturally.

## 22. Deformer Stack Interface

Implement a professional non-destructive Deformer Stack interface.

Display:

- Skinning stages.
- FFD stages.
- Warp stages.
- Nested warp relationships.
- Affine stages.
- Supported stage parameters.
- Enabled state.
- Stage strength.
- Evaluation order.

Support:

- Adding supported stages.
- Removing stages.
- Enabling and disabling stages.
- Reordering where mathematically valid.
- Inspecting intermediate results.
- Selecting the corresponding viewport controls.
- Editing supported stage properties.

Prevent invalid stage ordering.

Explain rejected operations clearly.

Do not silently alter evaluation semantics to accommodate UI convenience.

## 23. Custom Rig Controls

Implement a dedicated Rig Controls panel.

Users must be able to create and edit supported custom controls, including:

- Scalar controls.
- Boolean controls.
- Discrete controls.
- Supported vector controls.

Provide:

- Names.
- Default values.
- Value ranges.
- Grouping.
- Reset controls.
- Keyframe indicators.
- Animation controls.
- Appropriate sliders and numeric fields.

Support controls such as:

- HeadTurn.
- HeadTilt.
- Squash.
- Stretch.
- MouthOpen.
- EyeBlink.
- Custom character-specific parameters.

These are examples, not a fixed humanoid control schema.

The system must support arbitrary custom rigs.

## 24. Driven Parameters Editor

Expose the existing Driven Parameters architecture through a professional interface.

Users must be able to:

- Select a driver.
- Select supported target properties.
- Create one-to-many relationships.
- Create supported many-to-one relationships.
- Edit response curves.
- Inspect input and output values.
- Preview responses.
- Enable or disable supported relationships.
- Remove relationships.
- Identify dependency conflicts.

Provide clear diagnostics for cyclic dependencies and invalid target combinations.

Use the existing deterministic dependency graph.

Do not create a second evaluation system inside the UI.

Prepare the interface and property metadata for future Motion Tracking mapping workflows.

Do not implement motion tracking during this phase.

## 25. Setup and Animate Workflow

Refine the distinction between Setup and Animate modes.

Setup mode must clearly represent persistent rig authoring.

Animate mode must clearly represent animation editing and transient pose manipulation.

Provide:

- Visible mode indicators.
- Predictable mode switching.
- Context-sensitive tool availability.
- Auto Key state.
- Key Edited.
- Key Selected.
- Key Active.
- Reset to setup pose.
- Animation selection.
- Keyframe indicators.
- Unkeyed-edit feedback.

Prevent accidental modification of master rig setup during animation editing.

Preserve independent character-specific setup overrides.

## 26. Professional Dopesheet

Refine the existing Dopesheet into a production-oriented animation editing interface.

Support:

- Collapsible track hierarchy.
- Track filtering.
- Search.
- Multi-channel selection.
- Marquee selection.
- Keyframe movement.
- Keyframe duplication.
- Copy and paste.
- Deletion.
- Time scaling.
- Frame snapping.
- Subframe editing.
- Zoom.
- Pan.
- Scrubbing.
- Playhead navigation.
- Loop range editing.
- First and last key navigation.
- Previous and next key navigation.
- Context menus.
- Interpolation indicators.
- Track selection synchronization.

Preserve atomic multi-key editing.

Prevent silent key loss during destination collisions.

Support existing animation channel families without hard-coding the Dopesheet exclusively around bone transforms.

Ensure mesh, warp, constraint, slot, and custom control channels integrate consistently.

## 27. Professional Graph Editor

Refine the existing Graph Editor.

Support:

- Channel selection.
- Multi-channel curve display.
- Keyframe selection.
- Bézier handle editing.
- Stepped interpolation.
- Linear interpolation.
- Cubic Bézier interpolation.
- Time and value manipulation.
- Curve framing.
- Zoom.
- Pan.
- Snapping.
- Numeric editing.
- Curve visibility controls.
- Clear channel identification.
- Synchronization with the Dopesheet.

Preserve deterministic curve evaluation.

Do not create separate curve data owned by the Graph Editor.

Support existing continuous and discrete animation channel semantics appropriately.

## 28. Playback and Animation Preview

Complete the professional playback interface.

Provide:

- Play forward.
- Play backward.
- Pause.
- Stop.
- Restart.
- Loop.
- Playback speed.
- Frame stepping.
- Keyframe stepping.
- Loop range.
- Current frame.
- Current time.
- Animation selection.
- Existing crossfade and layer preview controls.

Improve existing ghosting and onion-skin visualization.

Where practical, provide configurable:

- Previous and next pose count.
- Ghost opacity.
- Ghost colors.
- Bone-only versus textured preview.

Preserve the active pose and project data during preview operations.

Provide clear feedback when playback and editing operations interact.

Verify absent versus explicitly keyed neutral values in layered playback. Preserve authored mix order and exact event IDs and ordering across directional loop boundaries, seeks, advance subdivision and interrupted transitions. Make event overflow observable.

## 29. Project and Asset Management

Refine professional project workflows.

Support:

- New project.
- Open.
- Save.
- Save As.
- Recent projects.
- Dirty-state indication.
- Unsaved-change confirmation.
- Asset browsing.
- Supported image import.
- Asset replacement.
- Missing asset diagnostics.
- External rig reference diagnostics.
- Portable project relocation.

Implement safe recovery or autosave behavior where practical.

Recovery must not silently overwrite the user's original project.

Keep temporary recovery data separate from authoritative saved projects.

Preserve existing deterministic serialization and migration behavior.

Do not expand into final Unity or Unreal export implementation.

## 30. Undo, Redo, and Transaction Feedback

Ensure all persistent editor operations use the existing authoritative transaction architecture.

Provide understandable undo and redo action descriptions.

Verify:

- Atomic gestures.
- Atomic brush strokes.
- Atomic multi-key operations.
- Atomic hierarchy changes.
- Atomic property edits.
- Shared rig operations.
- Deformer Stack operations.
- Driven Parameter operations.

Transient previews must not create excessive undo entries.

Cancelled interactions must not change persistent data.

Avoid introducing UI-only undo systems that conflict with engine history.

## 31. Settings and Editor Preferences

Provide a centralized editor settings interface.

Support relevant settings for:

- Appearance.
- Viewport overlays.
- Grid and snapping.
- Navigation.
- Selection.
- Tool behavior.
- Playback.
- Timeline.
- Graph Editor.
- Ghosting.
- Shortcuts.
- Workspaces.
- Recovery behavior.

Separate global preferences from project-specific settings.

Persist settings safely.

Provide reset-to-default behavior.

The default interaction configuration must remain DynaMo Default.

## 32. Diagnostics and Error Reporting

Provide professional error reporting without requiring terminal inspection.

Include:

- Invalid rig configurations.
- Missing assets.
- Invalid topology.
- Constraint errors.
- Dependency cycles.
- Incompatible external rig revisions.
- Invalid deformation operations.
- Unsupported actions.
- GPU initialization or recovery problems.
- Project loading and saving errors.

Use contextual feedback where appropriate.

Provide a searchable or inspectable diagnostics panel.

Prepare architectural extension points for future Python script errors and MCP operation diagnostics.

Do not implement the Python interpreter or MCP server during Phase 07.

## 33. Future Extension Readiness

Ensure the editor architecture can accommodate future phases without major redesign.

Phase 08:

- Python Console.
- Script Editor.
- Command History.
- Command Echo.
- Script diagnostics.
- User-defined tools.

Phase 09:

- External MCP clients.
- Discoverable editor operations.
- Structured project inspection.
- Visual preview access.
- Permission-aware execution.
- Extensible skill packages.

Phase 09.1:

- Integrated Motion Tracking workspace.
- Camera and video reference panels.
- Tracking clips.
- Mapping profiles.
- Preview and approval workflows.
- Transfer to animation channels.

Phase 10:

- Runtime export.
- Skeletal animation export.
- Bone Animation Texture export.
- Vertex Animation Texture export.

Only prepare clean extension points and document integration contracts.

Do not implement these future systems prematurely.

Do not add a built-in AI chat panel.

## 34. Performance and Scalability

Preserve the existing engine performance baselines.

Professional UI improvements must not introduce unnecessary per-frame work.

Avoid:

- Full hierarchy rebuilds for minor changes.
- Full inspector rebuilds during every drag event.
- Per-frame project serialization.
- Per-frame full project copies.
- Unnecessary GPU readback.
- Repeated texture uploads.
- Unnecessary animation reevaluation.
- Continuous redraw of unchanged panels.
- Excessive allocations during playback.

Use virtualization, incremental updates, caching, and appropriate invalidation.

Benchmark representative workloads involving:

- Large bone hierarchies.
- Large animation track counts.
- Large keyframe counts.
- Complex meshes.
- Nested warp deformers.
- Multiple linked characters.
- Simultaneous viewport and timeline interaction.

Measure:

- Application startup.
- Idle CPU usage.
- Process memory.
- Workspace switching.
- Hierarchy expansion.
- Selection propagation.
- Inspector updates.
- Timeline scrolling.
- Graph Editor interaction.
- Viewport manipulation.
- Playback frame timing.

Report median, P95, and P99 where applicable.

Compare against existing baselines using matched workloads.

Explain meaningful regressions.

Do not claim performance improvements from incomparable benchmarks.

## 35. Accessibility and Platform Behavior

Provide practical professional accessibility and usability support.

Include:

- Keyboard navigation.
- Visible keyboard focus.
- Readable text.
- Adequate contrast.
- Tooltips.
- Appropriate accessible names for standard controls.
- Clear disabled states.
- Non-color-only indications for important warnings.
- High-DPI scaling.

Verify macOS behavior on available hardware.

Test different window sizes and supported display scaling configurations.

Test physical keyboard and trackpad behavior where available.

Keep unavailable platform and hardware verification explicitly documented.

Do not claim Windows x64 or Direct3D 12 verification without actual execution.

## 36. Professional Demonstration Project

Extend the existing original demonstration characters:

- Beacon.
- Ember.
- Twilight.
- Surveyor.

Create a coherent professional demonstration project exercising:

- Shared master rigs.
- Character-specific artwork.
- Character-specific mesh overrides.
- Skin switching.
- Constraints.
- Weight painting.
- FFD.
- Warp.
- Nested Warp.
- Deformer Stack.
- Custom Rig Controls.
- Driven Parameters.
- Shared animation clips.
- Independent playback.

Demonstrate complete authoring workflows using the main editor.

Include:

- Rig creation and editing.
- Mesh editing.
- Weight painting.
- Warp manipulation.
- Rig control creation.
- Driven Parameter authoring.
- Animation keyframe editing.
- Graph curve editing.
- Workspace switching.
- Save, close, and reopen.

Do not rely exclusively on headless scripts or pre-generated project files as evidence of UI usability.

## 37. Implementation Sequence

Execute Phase 07 in controlled milestones.

### Milestone A — Editor Foundation

- Editor audit.
- Presentation architecture.
- Main window.
- Design system.
- Docking.
- Workspaces.
- Selection architecture.

### Milestone B — Rigging and Project Authoring

- Hierarchy.
- Inspector.
- Transform tools.
- Rigging.
- Shared rigs.
- Characters.
- Skins.
- Project and asset management.

### Milestone C — Deformation Authoring

- Mesh editing.
- Weight painting.
- FFD.
- Warp.
- Nested Warp.
- Deformer Stack.
- Custom Rig Controls.
- Driven Parameters.

### Milestone D — Animation Authoring

- Setup and Animate workflows.
- Dopesheet.
- Graph Editor.
- Playback.
- Ghosting.
- Animation interaction refinement.

### Milestone E — Compatibility and Professional Polish

- reference workflow compatibility audit.
- Shortcut configuration.
- Editor preferences.
- Diagnostics.
- Accessibility.
- Performance.
- Regression verification.

Provide an evidence-based checkpoint after each milestone.

Do not wait until the final milestone to test integrated workflows.

## 38. Automated Verification

Preserve all existing regression tests.

Add appropriate automated coverage for:

- Action dispatch.
- Shortcut conflicts.
- Context-sensitive input.
- Workspace persistence.
- Selection synchronization.
- Inspector editing.
- Hierarchy operations.
- Shared rig authoring.
- Character overrides.
- Mesh editing.
- Weight painting.
- FFD editing.
- Warp editing.
- Deformer Stack editing.
- Custom Rig Controls.
- Driven Parameters.
- Timeline editing.
- Graph editing.
- Auto Key.
- Playback.
- Undo and redo.
- Escape cancellation.
- Save and reopen.
- Recovery behavior.

Prefer tests that exercise actual editor workflows rather than only isolated helper functions.

Run the complete existing verification matrix:

- Headless ARM64 Debug.
- Headless ARM64 Release.
- Headless ARM64 RelWithDebInfo.
- Headless ARM64 ASan/UBSan.
- Headless Rosetta x64.
- Desktop ARM64 Debug.
- Desktop ARM64 Release.
- Desktop ARM64 ASan/UBSan.
- Native Metal integration tests.

Preserve sanitizer coverage.

Document third-party instrumentation limitations.

## 39. Documentation

Create:

`docs/development/PHASE_07_VERIFICATION.md`

Update:

- Canonical roadmap.
- Performance baseline.
- reference input compatibility matrix.
- Editor architecture documentation.
- Relevant architecture decision records.
- User-facing workflow documentation.
- Shortcut documentation.
- Workspace documentation.

Preserve the permanent reference workflow compatibility requirement in AGENTS.md.

Document all intentional interaction differences and their reasons.

Do not silently redefine project requirements.

## 40. Explicit Non-Goals

Do not implement:

- Embedded Python interpreter.
- Python Console execution.
- MCP server.
- External AI execution.
- AI chat panel.
- Skill package execution.
- Motion Tracking.
- Camera capture.
- Automatic retargeting.
- Unity runtime.
- Unreal runtime.
- BAT or VAT export.
- Final release packaging.
- Unapproved new animation or deformation systems.

Do not rewrite the existing engine merely to simplify UI implementation.

If a genuine architectural blocker is discovered, document it and make only the necessary targeted correction.

## 41. Definition of Done

Evaluate the following 40 acceptance criteria individually.

1. Professional integrated main editor window.
2. Maintainable presentation architecture.
3. Centralized visual design system.
4. Dockable and floating panels.
5. Persistent configurable workspaces.
6. Unified selection architecture.
7. Complete supported viewport navigation.
8. Professional transform tools.
9. Functional hierarchy authoring.
10. Context-sensitive property inspector.
11. Bone and constraint authoring.
12. Slot, attachment, skin, and draw order authoring.
13. Shared rig and linked character authoring.
14. External rig and override workflows.
15. Direct main viewport mesh editing.
16. Professional weight painting.
17. Integrated FFD editing.
18. Integrated Warp and Nested Warp editing.
19. Professional Deformer Stack interface.
20. Custom Rig Controls authoring.
21. Driven Parameters authoring.
22. Correct Setup and Animate separation.
23. Professional Dopesheet.
24. Professional Graph Editor.
25. Playback and ghosting controls.
26. Auto Key and keyframe authoring.
27. Centralized input dispatch.
28. DynaMo Default shortcut profile.
29. Complete audit of all 394 reference actions.
30. Verified compatible interactions for applicable supported functionality.
31. Shortcut configuration and conflict management.
32. Project and asset management.
33. Safe save and recovery workflows.
34. Atomic undo, redo, and cancellation.
35. Editor settings and diagnostics.
36. Accessibility and high-DPI behavior.
37. Performance and scalability verification.
38. Future Python, MCP, tracking, and export extension readiness.
39. Complete professional demonstration workflows.
40. Full regression verification and documentation.

For each criterion, provide:

- PASS, PARTIAL, FAIL, or NOT VERIFIED.
- Implementation evidence.
- Test evidence.
- Known limitations.
- Remaining work.

Do not mark a criterion PASS merely because an interface exists.

The corresponding workflow must be functional and verified.

Historical reference editor version equivalence must remain explicitly unverified where reference evidence is unavailable.

Unsupported platform verification must remain explicitly unverified.

## 42. Final Acceptance Report

At the end of Phase 07, provide:

- Acceptance summary for all 40 criteria.
- Milestone completion summary.
- Implemented editor capabilities.
- reference workflow compatibility coverage statistics.
- Remaining unsupported reference actions.
- Known interaction differences.
- Complete automated test matrix.
- Performance comparisons.
- Native viewport screenshots.
- Screenshots of each default workspace.
- Short recordings of representative authoring workflows.
- Demonstration project paths.
- Documentation paths.
- Known limitations.
- Recommended follow-up work.

Clearly distinguish implemented functionality from verified functionality.

Do not hide incomplete workflows behind visual polish.

The final editor must remain backed by the same deterministic, authoritative, headless-capable engine.

Stop after the Phase 07 acceptance report.

Do not begin Phase 08 without explicit approval.