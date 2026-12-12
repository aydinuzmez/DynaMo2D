# DynaMo — Phase 05 Master Specification
## Animation System & Shared Animation Architecture

### 1. Project Context

DynaMo is an open-source, AI-native, professional 2D skeletal animation editor.

The long-term objective is professional Spine-class animation functionality, extensible Python scripting, AI/MCP integration and independent Unity and Unreal runtimes.

Existing architecture:

- C++23
- Qt6 Widgets
- Dawn / WebGPU
- Metal and Direct3D 12
- CMake and Ninja
- Authoritative transactional Command API
- Headless core
- Stable persistent object identities
- Immutable compiled rig definitions
- Independent runtime poses
- Reusable master rig assets
- Linked character assets
- Sparse character overrides
- Centralized ShortcutManager and ActionRegistry

Phase 04.1 has passed all original shared-rig acceptance criteria on macOS ARM64.

Windows and exact Spine interaction verification remain open.

Save this specification in:

`docs/phases/PHASE_05.md`

Read AGENTS.md and existing architecture documentation before implementation.

Do not rewrite previously verified systems.

### 2. Primary Objective

Implement a production-oriented animation foundation supporting:

- Animation authoring.
- Deterministic animation evaluation.
- Keyframe editing.
- Animation curves.
- Playback and seeking.
- Shared animation clips.
- Animation blending and mixing.
- Timeline, Dopesheet and Graph Editor foundations.
- Spine-compatible animation input.
- Programmatic animation manipulation.

The animation engine must remain independent of Qt and rendering.

### 3. Architecture Audit

Before implementation, review:

- Project model.
- Persistent ID system.
- Command API.
- Undo/redo transactions.
- Rig assets.
- Character overrides.
- Compiled rig definitions.
- Runtime RigPose.
- Constraint evaluation.
- Serialization and migration.
- Asset dependency tracking.
- ShortcutManager.
- ActionRegistry.
- Existing performance baselines.

Document the proposed animation architecture and evaluation order.

Reuse existing systems wherever possible.

### 4. Animation Data Model

Introduce first-class animation assets with stable persistent identities.

Support:

- Animation clip ID.
- Animation name.
- Target rig identity.
- Duration.
- Authoring frame rate.
- Animation tracks.
- Keyframes.
- Interpolation data.
- Animation events.
- Loop metadata.
- Version and dependency information.

Separate editable animation data from compiled runtime animation data.

Animation tracks must reference stable object IDs rather than display names or mutable hierarchy indices.

Support deterministic serialization and validation.

### 5. Animatable Properties

Support animation of existing rig properties where applicable:

- Bone translation X/Y.
- Bone rotation.
- Bone scale X/Y.
- Bone shear X/Y.
- Slot color and alpha.
- Attachment switching.
- Draw order.
- IK constraint properties.
- Transform constraint properties.

Define explicit extension points for future:

- Mesh deformation.
- Path constraints.
- Physics constraints.
- Additional attachment properties.
- Future constraint types.

Do not implement unavailable feature systems prematurely.

Distinguish continuous and discrete animation properties.

### 6. Time Representation

Define a precise and deterministic animation time representation.

Support:

- Frame-based authoring.
- Subframe evaluation.
- Time-based runtime playback.
- Configurable authoring frame rates.
- Frame snapping.
- Fractional keyframe positions where appropriate.

Avoid accumulated floating-point playback drift.

Document frame-to-time conversion and rounding rules.

Changing authoring frame rate must not silently corrupt animation timing.

### 7. Keyframe System

Implement:

- Create keyframe.
- Update keyframe.
- Delete keyframe.
- Move keyframe.
- Duplicate keyframe.
- Copy and paste keyframes.
- Multi-key selection.
- Batch keyframe editing.
- Keyframe time scaling.
- Keyframe value editing.
- Track creation and removal.
- Animation duration editing.

Define deterministic handling of duplicate key times.

Preserve stable keyframe identities.

Multi-key edits must support atomic transactions and undo/redo.

Continuous dragging must not generate an undo entry for every mouse movement.

### 8. Interpolation and Curves

Implement:

- Stepped interpolation.
- Linear interpolation.
- Cubic Bézier interpolation.

Support independent interpolation curves for relevant animation channels.

Define:

- Bézier handle representation.
- Curve evaluation.
- Handle editing.
- Time-axis inversion.
- Numerical stability.
- Endpoint behavior.
- Degenerate curve handling.
- Rotation interpolation semantics.
- Multi-turn rotation preservation.

Do not silently clamp intentional overshoot.

Handle negative scales, shear and extreme but valid values.

Ensure deterministic evaluation within documented numerical tolerances.

### 9. Animation Evaluation Pipeline

Define and implement a documented evaluation pipeline.

The pipeline must correctly combine:

- Master rig setup.
- Character-specific setup overrides.
- Animation channel evaluation.
- Animation mixing.
- Runtime local pose.
- Constraint evaluation.
- World transforms.
- Slot and attachment state.
- Draw order.
- Render data preparation.

Keep setup data immutable during playback.

Evaluating or seeking an animation must not modify persistent project data.

Repeated evaluation at the same time with the same inputs must produce equivalent results.

Avoid cumulative pose drift.

Support independent playback state for each character instance.

### 10. Shared Animation Architecture

Animation clips must be reusable across linked characters referencing the same master rig.

Support:

- One animation asset shared by multiple characters.
- Independent playback time.
- Independent playback speed.
- Independent loop state.
- Independent runtime pose.
- Character-specific appearance.
- Character-specific setup overrides.
- Shared immutable compiled animation data.

Define how animated values interact with character setup overrides.

Explicitly distinguish absolute values, setup-relative values and property-specific semantics.

Verify that animations preserve intended character proportions where supported.

Do not silently overwrite character-specific setup overrides.

Define compatibility behavior when master rig revisions change.

Missing animation targets must produce structured diagnostics.

Breaking rig edits must not silently corrupt animation clips.

Define animation ownership and reference remapping behavior for Make Unique and Duplicate Rig.

Do not introduce mandatory humanoid mapping or automatic retargeting.

### 11. Playback Engine

Implement a reusable headless playback controller.

Support:

- Play forward.
- Play backward.
- Pause.
- Stop.
- Seek.
- Restart.
- Loop.
- Playback speed.
- Frame stepping.
- Multi-frame stepping.
- First and last key navigation.
- Previous and next key navigation.
- Loop start and end markers.

Define exact boundary behavior.

Handle zero-duration animations and large time steps safely.

Keep playback independent of rendering frame rate.

Do not require a visible editor window for animation evaluation.

### 12. Animation Mixing and Blending

Implement a runtime-oriented animation mixing foundation.

Support:

- Crossfade between animation clips.
- Configurable transition duration.
- Multiple animation tracks or layers.
- Override blending.
- Additive blending for supported continuous properties.
- Per-track weight.
- Deterministic evaluation order.

Define setup-pose fallback and missing-channel behavior.

Define discrete property switching during transitions.

Handle rotation, scale and shear blending explicitly.

Prevent unintentional discontinuities and cumulative errors.

Keep the design compatible with future game engine runtimes.

Advanced animation state machine authoring is outside the current phase.

### 13. Animation Events

Implement animation event markers with stable identities.

Support:

- Event name.
- Event time.
- Typed payloads.
- Deterministic ordering.
- Runtime event collection.

Define event behavior for:

- Forward playback.
- Reverse playback.
- Loop boundaries.
- Seeking.
- Large playback steps.
- Animation transitions.

Prevent duplicate event delivery at boundaries.

Animation events must remain independent of UI callbacks.

### 14. Setup and Animate Modes

Implement clear separation between Setup Mode and Animate Mode.

Setup Mode edits persistent rig setup.

Animate Mode edits animation data and evaluates transient poses.

Support:

- Switching between modes.
- Selecting an active animation.
- Editing animated properties.
- Keying edited properties.
- Auto Key.
- Keying selected properties.
- Resetting to setup pose where appropriate.
- Clear visual indication of keyed and unkeyed values.

Define what happens when an animated property is edited without Auto Key.

Transient pose edits must not accidentally modify master rig setup.

### 15. Timeline and Dopesheet

Implement a functional editor foundation for:

- Timeline ruler.
- Current frame indicator.
- Playhead scrubbing.
- Playback controls.
- Animation selection.
- Track hierarchy.
- Keyframe visualization.
- Keyframe selection.
- Multi-key selection.
- Keyframe dragging.
- Copy and paste.
- Delete.
- Frame snapping.
- Horizontal zoom and pan.
- Loop range.
- Track filtering.

Support large animation timelines without creating a widget for every keyframe.

Use efficient custom drawing or model/view architecture where appropriate.

The final professional visual design remains Phase 07.

### 16. Graph Editor

Implement a functional curve editing foundation.

Support:

- Channel selection.
- Curve visualization.
- Keyframe selection.
- Bézier handle visualization.
- Bézier handle editing.
- Stepped, linear and Bézier switching.
- Time and value editing.
- Graph zoom and pan.
- Framing selected curves.
- Undo/redo integration.

Keep graph data and Dopesheet data synchronized.

Both editors must manipulate the same authoritative animation data.

Do not create duplicate animation state.

Advanced graph tools may remain explicitly tracked for later completion.

### 17. Onion Skinning and Ghosting

Implement a basic animation ghosting foundation where practical.

Support evaluation of poses before and after the current frame.

Ghost poses must not mutate the active runtime pose.

Use existing rendering infrastructure.

Define extension points for advanced ghosting controls and motion visualization.

Document any deferred functionality.

### 18. Spine-Compatible Input Integration

Use the existing centralized ShortcutManager and ActionRegistry.

The authoritative binding reference remains:

the privately archived macOS settings copy used during Phase 05

The filename is historical. The exact originating editor version and factory-default status are not established.

Use the supplied configuration as the DynaMo binding baseline.

Implement applicable animation shortcuts, including:

- Setup/Animate switching.
- Auto Key.
- Key Edited.
- Key Active.
- Key Selected.
- Key Shown.
- Play Forward.
- Play Backward.
- Repeat.
- First Key.
- Last Key.
- Next Key.
- Previous Key.
- Next Frame.
- Previous Frame.
- Ten-frame stepping.
- Next Animation.
- Previous Animation.
- Loop controls.
- Dopesheet, Timeline and Graph view actions.

Preserve alternative bindings and case-sensitive behavior.

Do not hardcode shortcuts in animation widgets.

Update:

`docs/design/SPINE_INPUT_COMPATIBILITY.md`

Mark actions as verified only when their corresponding behavior has been tested.

### 19. Authoritative Command API

Expose all persistent animation editing operations through the existing transactional Command API.

Include operations for:

- Animation creation and deletion.
- Animation renaming.
- Animation duplication.
- Track editing.
- Keyframe editing.
- Curve editing.
- Event editing.
- Animation asset references.
- Animation compatibility inspection.
- Batch animation operations.

Support structured validation errors.

Preserve undo/redo and atomic rollback.

Provide read-only inspection interfaces suitable for future Python and MCP integration.

Separate transient playback control from persistent editing.

Do not implement Python bindings or MCP servers during this phase.

### 20. AI-Ready Animation Inspection

Design structured inspection interfaces that can later support:

- Animation duration.
- Track and keyframe enumeration.
- Pose sampling.
- Bone world trajectories.
- Animation event inspection.
- Curve sampling.
- Loop boundary comparison.
- Transform and velocity analysis.
- Validation diagnostics.

Support efficient sampling at arbitrary times without requiring the editor viewport.

These interfaces will serve future artistic skills and animation evaluation tools.

Do not implement AI agents, skill packages or automated artistic correction in Phase 05.

### 21. Serialization and Migration

Extend the project schema only where necessary.

Preserve:

- Stable IDs.
- Existing rig data.
- Character assets.
- Character overrides.
- External asset references.
- Animation assets.
- Animation tracks.
- Keyframes.
- Curves.
- Events.
- Dependency metadata.

Maintain backward compatibility with existing project versions.

Implement explicit migrations.

Use deterministic encoding and safe staged file replacement.

Transient playback state must not be serialized as persistent rig setup.

Verify portable Save As and external animation dependencies if introduced.

### 22. Performance Architecture

Use immutable compiled animation data where appropriate.

Avoid:

- Per-frame JSON parsing.
- Per-frame string-based target resolution.
- Repeated hierarchy searches.
- Unnecessary heap allocations during evaluation.
- Recompiling unchanged animation assets.
- Copying complete rig definitions per character.
- Unnecessary global locks.
- Per-frame persistent project transactions.

Use efficient channel lookup and keyframe sampling.

Support both sequential playback and arbitrary seeking.

Preserve existing rendering and rigging performance.

Document memory ownership and cache invalidation.

### 23. Performance Benchmarks

Benchmark:

- Animation compilation.
- Keyframe lookup.
- Linear interpolation.
- Bézier interpolation.
- Sequential playback.
- Random seeking.
- Single-character evaluation.
- Shared animation evaluation.
- Animation blending.
- Constraint evaluation.
- Timeline rendering.
- Large keyframe editing transactions.
- Serialization and loading.

Test representative workloads with:

- 1 character.
- 10 characters.
- 100 characters.
- 1,000 characters.

Include small, medium and large animation clips.

Report:

- Median.
- P95.
- P99.
- Peak memory.
- Incremental memory per instance.
- Shared versus independent animation memory.
- CPU evaluation time.
- Rendering time separately.

Compare against Phase 04.1 baselines.

Do not claim application FPS based solely on animation evaluation benchmarks.

### 24. Original Demonstration Project

Extend the existing original Beacon demonstration.

Use:

- Beacon.
- Ember.
- Twilight.
- Surveyor.

All four characters should reference the same master rig where compatible.

Create original demonstration clips appropriate to the rig, including:

- Idle animation.
- Locomotion cycle.
- Anticipation and action animation.
- A transition between clips.

Demonstrate:

- Shared animation clips.
- Independent playback.
- Character-specific proportions.
- Bézier curves.
- Attachment switching where supported.
- Animation events.
- Animation blending.
- Loop playback.
- Save and reopen.

Provide reproducible visual captures.

Where practical, demonstrate multiple character instances simultaneously.

Do not require the demo rig to conform to a humanoid standard.

### 25. Automated Testing

Add tests for:

- Animation asset creation.
- Stable animation and keyframe identities.
- Keyframe insertion and deletion.
- Duplicate key time handling.
- Stepped interpolation.
- Linear interpolation.
- Bézier interpolation.
- Curve edge cases.
- Multi-turn rotations.
- Negative scale.
- Shear.
- Arbitrary time sampling.
- Deterministic evaluation.
- Setup pose preservation.
- Shared animation ownership.
- Independent runtime playback.
- Character override semantics.
- Rig revision compatibility.
- Make Unique animation behavior.
- Playback boundaries.
- Reverse playback.
- Looping.
- Event ordering.
- Event deduplication.
- Animation mixing.
- Undo/redo.
- Transaction rollback.
- Serialization.
- Legacy migration.
- Portable Save As.
- Timeline interactions.
- Graph editing.
- Shortcut dispatch.
- Existing rig and rendering regressions.

Run the existing platform and sanitizer test matrix.

Keep all default sanitizer checks enabled.

Report prebuilt dependency instrumentation limitations separately.

### 26. Documentation

Update relevant documentation, including:

- Architecture documentation.
- Core API documentation.
- Animation data format.
- Animation evaluation pipeline.
- Shared animation ownership.
- Time representation.
- Interpolation semantics.
- Animation mixing.
- Event behavior.
- Command API.
- Shortcut compatibility matrix.
- Performance baseline.
- Roadmap.

Create:

`docs/development/PHASE_05_VERIFICATION.md`

Record exact reproduction commands, test configurations and known limitations.

Add architecture decision records for significant design decisions.

### 27. Non-Goals

Do not implement:

- Full mesh deformation or weight painting.
- Mandatory humanoid rig mapping.
- Automatic animation retargeting.
- Advanced procedural physics systems.
- Final professional UI redesign.
- Embedded Python runtime.
- MCP server.
- AI animation agents.
- Technical or artistic skill packages.
- Unity or Unreal integrations.
- Advanced animation state machine authoring.

Do not begin Phase 06.

Preserve the future Phase 09 extensible technical, artistic and evaluation skill architecture.

### 28. Definition of Done

Phase 05 is complete when:

1. Animation assets have stable persistent identities.
2. Animation evaluation is headless and deterministic.
3. Keyframe editing supports atomic undo/redo.
4. Stepped, linear and Bézier interpolation are verified.
5. Existing rig properties can be animated.
6. Setup and Animate modes are correctly separated.
7. Shared animations work across linked characters.
8. Runtime playback instances remain independent.
9. Character override semantics are documented and tested.
10. Playback, seeking and looping work correctly.
11. Animation mixing is implemented and tested.
12. Animation events have deterministic behavior.
13. Timeline and Dopesheet are functional.
14. Graph Editor supports curve editing.
15. Applicable Spine-compatible shortcuts are integrated.
16. Animation editing uses the authoritative Command API.
17. Programmatic animation inspection is available.
18. Serialization and migration are verified.
19. Existing Shared Rig functionality remains intact.
20. Automated regression and sanitizer tests pass.
21. Performance benchmarks are recorded.
22. Original demonstration animations are reproducible.
23. Remaining platform and feature limitations are explicitly documented.

### 29. Final Acceptance Report

Report:

- Architecture implemented.
- Major design decisions.
- Files created and modified.
- Public and internal APIs.
- Animation data model.
- Evaluation pipeline.
- Shared animation behavior.
- Mixing and playback behavior.
- Timeline and Graph Editor functionality.
- Implemented shortcut bindings.
- Serialization and migration results.
- Automated test results.
- Sanitizer results.
- Performance and memory measurements.
- Demonstration project paths.
- Visual verification evidence.
- Exact reproduction commands.
- Remaining limitations.
- Windows verification status.
- Phase 06 readiness.

Evaluate every acceptance criterion individually using PASS, PARTIAL, FAIL or NOT VERIFIED.

Do not claim completion of untested functionality.

Stop after Phase 05 and await explicit approval before beginning Phase 06.