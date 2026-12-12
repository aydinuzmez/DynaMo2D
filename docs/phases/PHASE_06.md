# DynaMo — Phase 06: Mesh, Deformation & Advanced Rig Controls

## 1. Objective

Implement a production-oriented 2D mesh deformation, skeletal skinning, weight painting, warp deformation, and advanced rig control architecture for DynaMo.

The system must support both traditional 2D skeletal animation workflows and advanced non-destructive deformation workflows.

The architecture must remain suitable for:

- Shared rigs and shared animation clips.
- Independent character appearances and proportions.
- Custom rig controls and driven parameters.
- Future integrated motion tracking and retargeting.
- Python scripting.
- External AI control through MCP.
- Unity and Unreal runtimes.
- GPU animation baking, BAT, and VAT.

Save this specification as:

`docs/phases/PHASE_06.md`

Do not begin Phase 07 until explicit approval.

## 2. Existing Project Context

DynaMo is an open-source, AI-native, professional 2D skeletal animation editor.

Current technology stack:

- C++23.
- Qt 6 Widgets.
- Dawn / WebGPU.
- Metal on macOS.
- Direct3D 12 target on Windows.
- CMake, Ninja, and pinned vcpkg dependencies.
- Headless core independent of the desktop editor.
- Authoritative transactional Command API.
- Stable persistent object identities.
- Immutable compiled definitions and independent runtime poses.
- Deterministic versioned project serialization.
- Centralized ActionRegistry, ShortcutManager, and InputRouter.

Completed phases:

- Phase 01: Foundation.
- Phase 02: Core Engine.
- Phase 03: Rendering & Viewport.
- Phase 04: Skeleton & Rigging.
- Phase 04.1: Shared Rig & Input Architecture.
- Phase 05: Animation System.
- Phase 05.1: Animation Stabilization.

Phase 05.1 baseline:

- 14 PASS, 3 PARTIAL.
- Original Phase 05 reassessed as 21 PASS, 2 PARTIAL.
- 41/41 headless tests passing.
- 51/51 desktop tests passing.
- JSON v4 animation project format.
- Functional multi-channel Dopesheet editing.
- Shared selection between Dopesheet and Graph Editor.
- Atomic keyframe transactions.
- Shared animation clips with independent character playback.

Reported Apple M4 Pro performance:

- 1,000-character Metal frame callback median: 8.246 ms.
- P95: 9.003 ms.
- P99: 16.516 ms.
- GPU render pass median: 0.852 ms.
- Shared clip peak process memory: 10.37 MB.
- Duplicated clip peak process memory: 206.19 MB.

Treat these as existing reported baselines, not independently verified guarantees.

Windows x64, Direct3D 12, and exact Spine editor 4.3.00 interaction compatibility remain unverified.

## 3. Mandatory Architecture Audit

Before implementation, inspect:

- Core project model.
- Rig and character definitions.
- Shared rig resolution.
- Existing attachment and texture systems.
- Animation channel architecture.
- Compiled animation representations.
- Rig pose evaluation.
- Rendering and GPU resource management.
- Command API and undo/redo.
- Serialization and migration.
- Editor selection and interaction systems.
- Phase 05.1 architectural readiness findings.
- Current roadmap and architecture decision records.

Identify confirmed blockers before changing existing architecture.

Preserve existing functionality and avoid unrelated refactoring.

Create an architecture decision record describing the proposed deformation model, coordinate spaces, dependency graph, ownership, evaluation order, and runtime representation.

## 4. Mesh Data Model

Introduce first-class editable mesh assets and mesh attachments.

Support:

- Stable mesh identities.
- Stable vertex identities.
- Stable edge and face identities where required for persistent references.
- Indexed triangle topology.
- Vertex positions.
- UV coordinates.
- Texture and atlas references.
- Mesh boundaries.
- Mesh attachment transforms.
- Rest geometry.
- Deformed geometry.
- Skinning influences.
- Mesh-level metadata.
- Topology revisions.

Separate:

- Editable mesh asset.
- Compiled immutable mesh definition.
- Character-specific mesh overrides.
- Per-instance deformation state.
- GPU mesh resources.

Do not duplicate immutable geometry for every character instance unnecessarily.

Persistent references must not depend on transient array indices.

Compiled runtime data may use compact indices after resolving stable identities.

## 5. Mesh Editing

Implement functional viewport-based mesh authoring.

Support:

- Creating a mesh from a region attachment.
- Manual vertex creation.
- Vertex selection and multi-selection.
- Vertex translation.
- Edge creation and deletion.
- Triangle creation and deletion.
- Vertex insertion and removal.
- Boundary editing.
- Edge splitting.
- Edge flipping where valid.
- Mesh triangulation.
- UV editing.
- Mesh reset and restoration.
- Mesh duplication.
- Mesh visibility and selection overlays.

Provide suitable triangulation for concave boundaries and supported internal vertices.

Detect invalid, degenerate, duplicate, and non-finite geometry.

Reject invalid topology changes atomically.

Preserve texture mapping and existing animation data where mathematically possible.

For topology changes that invalidate skinning, FFD, or deformer references:

- Provide explicit diagnostics.
- Preserve compatible data.
- Reject destructive changes by default where safe remapping is unavailable.
- Require explicit confirmation for destructive operations.

Automatic image-outline mesh generation may be implemented as a bounded feature if practical.

Do not make advanced automatic meshing a dependency of the core mesh architecture.

## 6. Weighted Skeletal Mesh Skinning

Implement weighted mesh deformation using existing skeleton definitions and evaluated bone transforms.

Support:

- Multiple bone influences per vertex.
- Stable bone references.
- Bind/rest pose transforms.
- Normalized skinning weights.
- Character-specific bind geometry.
- Character-specific setup proportions.
- Negative scale.
- Non-uniform scale.
- Shear.
- Existing transform inheritance modes.
- IK and transform constraint compatibility.

Implement a deterministic CPU reference skinning path.

Define an efficient compiled influence representation.

Support configurable influence limits for optimized runtime and GPU paths.

Do not silently discard authoring influences.

If influence reduction is required for export or GPU execution, expose the reduction policy and diagnostics.

Validate missing bones, invalid weights, zero-sum weights, and non-finite transforms.

Document coordinate-space conversions and bind-pose conventions.

## 7. Weight Editing and Weight Painting

Implement a functional weight editing workspace or temporary editor panel.

Support:

- Selecting influencing bones.
- Viewing per-bone weight distributions.
- Numeric weight editing.
- Weight painting with a brush.
- Add, subtract, replace, and smooth modes.
- Brush radius.
- Brush strength.
- Brush falloff.
- Weight normalization.
- Locked bone influences.
- Removing unused influences.
- Assigning selected vertices to bones.
- Copying and pasting compatible weights.
- Resetting weights.
- Automatic initial weight assignment using a documented method.

Provide visual feedback:

- Weight heatmaps.
- Selected bone highlighting.
- Selected vertex highlighting.
- Brush radius preview.
- Deformed mesh preview.
- Rest mesh overlay.

Weight painting must support transient stroke previews.

A completed brush stroke must produce one atomic undoable transaction.

Cancellation must restore the original state.

Normalization must respect locked influences and report impossible normalization cases.

Do not require per-frame persistent project mutations during brush movement.

## 8. Free-Form Deformation — FFD

Implement direct vertex deformation as an animatable mesh property.

Support:

- Per-vertex deformation offsets.
- Multi-vertex editing.
- Translation, rotation, and scale of selected vertices.
- Soft selection with configurable falloff.
- Resetting selected deformation offsets.
- Copying and pasting compatible deformation states.
- Setup and Animate mode separation.
- Keyframe creation.
- Auto Key.
- Existing interpolation and curve editing.
- Animation blending.

Use stable mesh and vertex identities.

Store sparse deformation data where appropriate.

Do not require a separate complete mesh copy for every keyframe.

Define whether deformation offsets operate in mesh-local, attachment-local, or another explicitly documented coordinate space.

Handle topology revisions and incompatible animation data safely.

Integrate FFD with skeletal skinning and the Deformer Stack.

## 9. Warp Deformer

Introduce a first-class Warp Deformer system inspired by professional lattice-based 2D deformation workflows.

A Warp Deformer must allow a relatively small set of control points to deform a larger number of mesh vertices.

Support:

- Stable deformer identities.
- Stable control-point identities.
- Configurable control-grid resolution.
- Rectangular deformation regions.
- Rest control-point positions.
- Editable control-point offsets.
- Multiple affected meshes.
- Multiple affected attachments where compatible.
- Translation, rotation, and scaling of selected control points.
- Multi-selection.
- Soft selection.
- Reset to rest configuration.
- Enable/disable.
- Deformer strength.
- Animatable control-point properties.

Implement a documented interpolation model.

Provide:

- A predictable basic interpolation mode.
- A smooth Bézier, spline, or equivalent smooth interpolation mode.

Evaluate continuity, boundary behavior, numerical stability, and performance.

Do not silently change deformation results when changing interpolation modes.

Changing grid resolution must either preserve deformation through a documented resampling operation or explicitly report incompatibility.

Precompute vertex-to-grid mappings or interpolation weights where practical.

Avoid recomputing unchanged mapping data every frame.

## 10. Nested Warp Deformers

Support nested and hierarchical Warp Deformers.

Example:

- Parent Body Warp.
- Child Head Warp.
- Child Facial Warp.

The parent deformer may affect the spatial configuration of a child deformer according to explicitly documented coordinate-space semantics.

Support:

- Parent-child relationships.
- Multiple hierarchy levels.
- Independent local control-point editing.
- Independent animation channels.
- Combined deformation.
- Enable/disable behavior.
- Reparenting where valid.
- Undo/redo.

Prevent dependency cycles.

Avoid double-applying parent deformation.

Define and test how child deformation behaves under parent translation, rotation, scaling, and non-linear warp.

Do not assume nested deformation is equivalent to ordinary bone transform inheritance.

## 11. Non-Destructive Deformer Stack

Introduce an extensible Deformer Stack architecture.

The stack must support combining multiple deformation operations without destructively modifying rest geometry.

Initial supported deformation operations should include:

- Skeletal skinning.
- FFD.
- Warp Deformation.
- Nested Warp Deformation.
- Supported affine deformation operations.

Support:

- Stable stack and operation identities.
- Explicit operation order.
- Enable/disable.
- Strength or blend influence where meaningful.
- Reordering where mathematically and structurally valid.
- Adding and removing operations.
- Duplicating compatible operations.
- Resetting operation parameters.
- Inspecting intermediate deformation results.

Do not assume all deformation operations are interchangeable.

Define valid coordinate spaces and conversion rules.

For example, a pre-skinning FFD operation may have different semantics from a post-skinning Warp Deformer.

Reject invalid operation orderings with useful diagnostics.

Document the canonical default stack and supported alternatives.

The stack must remain extensible for future path deformation, physics, procedural deformation, and custom runtime-supported operations.

Do not implement those future systems during this phase.

## 12. Custom Rig Controls

Introduce first-class user-defined rig controls.

These controls are independent animatable parameters that can drive rig behavior.

Examples:

- HeadTurn.
- HeadTilt.
- BodyTurn.
- Squash.
- Stretch.
- MouthOpen.
- EyeBlink.
- EyeLookX.
- EyeLookY.
- FacialExpression.
- Breathing.

Support:

- Stable control identities.
- User-defined names.
- Descriptions.
- Default values.
- Minimum and maximum values.
- Units or semantic metadata.
- Optional clamping.
- Scalar controls.
- Boolean and discrete controls.
- Vector controls where supported by the animation architecture.
- Control grouping.
- Control ordering.
- Reset to default.
- Keyframe creation.
- Auto Key.
- Animation blending where meaningful.
- Character-specific control values.

A Custom Rig Control must not require a physical bone or mesh vertex to exist.

Controls must be discoverable through structured metadata.

Avoid relying on control names as persistent identities.

Support renaming without breaking animation references.

## 13. Driven Parameters and Response Curves

Implement a driven parameter architecture comparable in purpose to Maya Set Driven Key and Live2D parameter-driven deformation.

A single rig control must be capable of driving multiple target properties.

Supported targets should include:

- Bone translation.
- Bone rotation.
- Bone scale.
- Bone shear.
- IK constraint properties.
- Transform constraint properties.
- Warp control-point offsets.
- FFD properties.
- Deformer strength.
- Slot color and opacity.
- Attachment selection.
- Draw order where supported and semantically valid.

Support:

- One control driving multiple targets.
- Multiple controls contributing to one target.
- Explicit input and output ranges.
- Stepped, linear, and smooth response curves.
- Multiple response key points.
- Clamping.
- Inversion.
- Scaling and offsets.
- Explicit contribution and combination modes.
- Enable/disable.
- Stable binding identities.

Provide a functional editor for creating and editing driven relationships.

Example:

HeadTurn = -1:

- Head bone rotates left.
- Facial warp shifts left.
- Nose attachment changes.
- Eye positions adjust.
- Draw order changes where configured.

HeadTurn = 0:

- Neutral pose.

HeadTurn = +1:

- Corresponding right-facing configuration.

The animator defines these relationships.

Do not implement automatic artistic interpretation of control values.

Define deterministic behavior when multiple controls affect the same property.

Never rely on incidental container iteration order.

## 14. Dependency Graph and Evaluation Order

Implement or extend a deterministic dependency graph for rig controls and deformation.

The graph must represent dependencies between:

- Animation channels.
- Custom Rig Controls.
- Driven parameter bindings.
- Bone transforms.
- Constraints.
- Mesh attachments.
- Deformer operations.
- Nested deformers.
- Final geometry.

Define evaluation phases and legal dependency directions.

A possible conceptual evaluation sequence is:

1. Resolve shared rig and character overrides.
2. Initialize setup and rest state.
3. Evaluate animation channels and blending.
4. Evaluate custom control values.
5. Resolve driven parameter contributions.
6. Evaluate bone transforms and constraints.
7. Evaluate mesh deformation operations in valid dependency order.
8. Produce final geometry and render data.

This sequence is illustrative, not a mandatory implementation if the audited architecture requires a different valid ordering.

Document the actual evaluation model.

Support:

- Cycle detection.
- Useful cycle diagnostics.
- Deterministic topological ordering.
- Dirty propagation.
- Selective invalidation.
- Incremental evaluation.
- Immutable compiled dependency representations.
- Independent per-instance evaluation state.

Reject cyclic dependencies atomically.

Avoid full graph reconstruction for ordinary animation playback.

Do not allow uncontrolled feedback loops.

## 15. Shared Rig and Character Compatibility

Preserve the existing shared rig architecture.

A master rig may define:

- Bones.
- Constraints.
- Slots.
- Custom Rig Controls.
- Driven relationships.
- Shared deformation structures.
- Shared animation targets.

Individual characters may define:

- Different textures.
- Different meshes.
- Different topology.
- Different vertex weights.
- Different bind geometry.
- Different setup proportions.
- Character-specific deformation overrides.
- Character-specific control response overrides where explicitly supported.

Example:

Beacon, Ember, Twilight, and Surveyor share a master rig and animation clip.

Each character may have different visual geometry and deformation responses while using the same semantic HeadTurn or Squash control.

Do not require identical mesh topology for characters sharing a rig.

Distinguish:

- Shareable rig-level control animation.
- Shareable deformation animation where compatibility is established.
- Character-specific vertex animation.

Direct vertex animation must not be blindly applied to incompatible mesh topology.

Provide compatibility diagnostics.

Preserve Duplicate Rig, Make Unique, external rig references, and stable identity remapping behavior.

Compatible shared rig updates must propagate safely.

Breaking updates must be rejected by default or handled through an explicit migration workflow.

## 16. Animation System Integration

Integrate all relevant deformation and rig control properties with the existing animation architecture.

Support:

- Custom control keyframes.
- FFD keyframes.
- Warp control-point keyframes.
- Deformer strength keyframes.
- Supported discrete deformation properties.
- Existing interpolation.
- Animation blending.
- Setup-relative and absolute channel semantics.
- Dopesheet hierarchy.
- Graph Editor.
- Multi-channel selection.
- Multi-channel editing.
- Copy, paste, duplicate, and delete.
- Auto Key.
- Undo/redo.
- Serialization.

Avoid creating an independent animation engine for deformation.

The existing timeline and animation system must remain authoritative.

Driven target properties must distinguish between:

- Directly animated values.
- Control-driven values.
- Combined values where explicitly supported.

Define conflict behavior.

Editing a driven property must not silently create contradictory animation state.

Playback must not mutate persistent setup geometry or animation data.

## 17. CPU and GPU Deformation Architecture

Implement an optimized CPU reference path for all supported deformation operations.

Evaluate GPU acceleration using the existing Dawn/WebGPU architecture.

Target:

- GPU skeletal skinning.
- GPU FFD evaluation where appropriate.
- GPU Warp Deformation where appropriate.
- Efficient combined deformation execution.
- Persistent GPU buffers.
- Shared immutable geometry buffers.
- Compact per-instance deformation data.
- Selective buffer updates.

Implement a verified GPU path for representative weighted mesh deformation.

Implement and validate representative GPU warp or combined deformation workloads where technically practical.

If a specific operation cannot be safely accelerated during this phase, retain the CPU reference path and document the blocker.

Do not claim GPU support for operations that have not been implemented and tested.

Consider compute shaders, vertex shaders, or fused evaluation strategies based on measured performance and correctness.

Avoid unnecessary render passes.

Avoid GPU readback during normal playback.

Use dirty tracking to skip unchanged deformation work.

Characters without active deformation operations must not incur substantial unnecessary deformation overhead.

CPU and GPU results must be compared within documented numerical tolerances.

Keep the deformation engine independent of desktop UI dependencies.

## 18. Rendering and Viewport Integration

Integrate deformed meshes with the existing renderer.

Preserve:

- Texture sampling.
- Existing blend modes.
- Draw order.
- Slot color.
- Attachment switching.
- Skin switching.
- Existing camera controls.
- Picking.
- Selection overlays.

Support:

- Deformed mesh picking.
- Vertex picking.
- Edge picking.
- Control-point picking.
- Warp grid visualization.
- Weight visualization.
- Rest geometry overlays.
- Deformer bounds.
- Selected deformer highlighting.
- Intermediate deformation inspection where practical.

Ensure picking matches the visible deformed geometry.

Define how GPU-deformed geometry is inspected or picked without introducing expensive synchronous GPU readback in normal interaction.

Maintain correct rendering under negative scale, shear, and non-uniform transforms.

Preserve existing Metal device-loss and resource-lifecycle behavior.

## 19. Functional Editor Tools

Provide functional authoring tools sufficient to validate the new systems.

Required tools or panels:

- Mesh Editor.
- UV editing controls.
- Weight Editor.
- Weight Painting tool.
- FFD editing tool.
- Warp Deformer editor.
- Deformer Stack inspector.
- Custom Rig Controls panel.
- Driven Parameters editor.
- Dependency diagnostics.

Support Setup and Animate mode separation.

Use existing selection infrastructure.

Keep transient previews separate from persistent project state.

Do not spend this phase implementing the final professional visual design.

Phase 07 remains responsible for final dock layouts, workspaces, visual polish, and comprehensive interaction refinement.

## 20. Spine-Compatible Input Architecture

Continue using:

- ActionRegistry.
- ShortcutManager.
- InputRouter.

Use the existing supplied Spine-compatible hotkey baseline.

Implement relevant mesh and weight editing bindings where corresponding actions exist.

Preserve:

- Context-aware shortcuts.
- Temporary tools.
- Modifier behavior.
- Brush input.
- Mouse click versus drag handling.
- Focus isolation.
- Text input isolation.
- Escape cancellation.
- Custom shortcut profiles.

New Warp Deformer and Custom Rig Control actions may require DynaMo-specific bindings.

Avoid overriding existing Spine-compatible bindings without explicit conflict handling.

Update:

`docs/design/SPINE_INPUT_COMPATIBILITY.md`

Clearly distinguish implemented, partial, deferred, and unverified actions.

Do not claim exact Spine editor 4.3.00 compatibility without evidence.

## 21. Command API and Transaction Requirements

Every persistent mutation must use the authoritative Command API.

Include commands for:

- Mesh creation and deletion.
- Topology editing.
- Vertex editing.
- UV editing.
- Weight assignment.
- Weight painting.
- FFD editing.
- Warp creation and editing.
- Deformer hierarchy changes.
- Deformer Stack editing.
- Custom Rig Control creation and editing.
- Driven binding creation and editing.
- Response curve editing.
- Deformation keyframe editing.

Support:

- Atomic transactions.
- Validation.
- Undo/redo.
- Stable identity preservation.
- Rollback.
- Revision guards where required.
- Structured diagnostics.
- Change notifications.
- Selective invalidation.

One completed drag or brush stroke should create one logical undo operation.

Cancellation must not leave persistent changes.

UI handlers must not bypass the Command API.

Avoid full-project copies for frequent interactive operations where profiling confirms a bottleneck.

## 22. Serialization and Migration

Extend the existing versioned project format.

Preserve:

- Deterministic serialization.
- Stable persistent identities.
- Backward compatibility with supported v1–v4 project formats.
- Safe staged loading.
- Atomic file replacement.
- Portable Save As.
- External rig and asset references.

Serialize:

- Mesh topology.
- Vertex positions.
- UV data.
- Skinning influences.
- Bind geometry.
- FFD data.
- Warp Deformers.
- Nested deformer relationships.
- Deformer Stacks.
- Custom Rig Controls.
- Driven bindings.
- Response curves.
- Deformation animation channels.

Use compact or sparse representations where appropriate.

Do not serialize transient GPU resources or evaluated per-frame geometry as authoritative project data.

Validate malformed data, invalid references, unsupported versions, non-finite values, and dependency cycles.

Document the new schema version and migration behavior.

## 23. Python and External AI Readiness

Do not implement Python or MCP during this phase.

Ensure the new systems expose structured, headless-accessible operations through the existing core architecture.

Future Python and external MCP clients must be able to:

- Inspect mesh topology.
- Inspect and modify vertex weights.
- Inspect rest and deformed geometry.
- Create and edit Warp Deformers.
- Inspect and edit Deformer Stacks.
- Create Custom Rig Controls.
- Create and edit driven bindings.
- Inspect response curves.
- Create deformation keyframes.
- Evaluate a rig at arbitrary animation times.
- Inspect dependency relationships.
- Diagnose invalid configurations.
- Perform atomic batch operations.

Avoid requiring simulated mouse clicks for programmatic operations.

Preserve the approved architectural principle:

**AI-Native, MCP-First, Provider-Agnostic.**

DynaMo will be controlled by external AI systems through MCP.

Do not introduce a built-in AI chatbot or embedded LLM requirement.

## 24. Motion Tracking and Retargeting Readiness

Preserve compatibility with the approved Phase 09.1 architecture.

Future tracking channels may represent:

- Face landmarks and expressions.
- Body movement.
- Hand and finger movement.
- Eye movement and blinking.
- Head position and rotation.
- Object position and rotation.
- Marker-based tracking.
- Markerless tracking.
- Manually authored custom tracking parameters.

The deformation architecture must support arbitrary user-defined rig controls as retargeting destinations.

Example:

A future tracked head yaw value drives HeadTurn.

HeadTurn then drives:

- Bone rotation.
- Facial Warp Deformers.
- Mesh deformation.
- Attachment switching.
- Other configured rig properties.

Tracking must not require direct access to individual mesh vertices.

Preserve the distinction between source tracking data, mapping profiles, and approved animation keys.

Do not implement camera capture, computer vision, tracking models, or retargeting workflows during Phase 06.

## 25. Unity, Unreal, BAT and VAT Readiness

Preserve the approved Phase 10 runtime architecture.

Ensure compiled deformation definitions and evaluated geometry can eventually support:

- Independent skeletal runtime evaluation.
- Runtime custom rig controls.
- Runtime driven parameters.
- Runtime mesh deformation.
- Bone Animation Texture baking.
- Vertex Animation Texture baking.
- GPU instancing.
- Independent per-instance playback.
- Configurable bake frame rates and precision.

Provide headless access to evaluated bone transforms and final deformed vertex positions.

Document which deformation data is shareable across characters and which is character-specific.

BAT alone must not be assumed to reproduce arbitrary non-skeletal deformation.

VAT must be capable of representing final evaluated vertex deformation for a compatible mesh topology.

Do not implement Unity, Unreal, BAT, or VAT exporters during Phase 06.

## 26. Performance and Memory Requirements

Avoid:

- Per-frame JSON processing.
- Per-frame string-based target resolution.
- Rebuilding unchanged dependency graphs.
- Recompiling unchanged mesh definitions.
- Duplicating immutable mesh data per character.
- Unnecessary CPU/GPU synchronization.
- Unnecessary GPU buffer allocation.
- Recomputing static interpolation weights.
- Full-project copies during ordinary playback.
- Persistent allocations in hot evaluation paths where avoidable.

Benchmark representative workloads.

Character counts:

- 1.
- 10.
- 100.
- 1,000.

Mesh complexity:

- 100 vertices.
- 1,000 vertices.
- 5,000 vertices.
- 10,000 vertices where practical.

Skinning influences:

- 1.
- 2.
- 4.
- 8 where supported.

Warp grids:

- 3 × 3.
- 5 × 5.
- 9 × 9.

Deformer workloads:

- Skeletal skinning only.
- FFD only.
- Warp only.
- Skinning plus FFD.
- Skinning plus Warp.
- Nested Warp.
- Multiple stacked deformation operations.
- Animated Custom Rig Controls.
- Shared definitions with independent instance states.

Use representative combinations rather than requiring an exhaustive Cartesian product.

Measure:

- Compilation time.
- Dependency graph evaluation.
- CPU skinning.
- CPU warp evaluation.
- GPU deformation execution.
- Render data preparation.
- Buffer uploads where measurable.
- GPU render pass.
- End-to-end frame callback.
- Actual presentation cadence where measurable.
- CPU and GPU memory.
- Peak process memory.
- Weight painting responsiveness.
- Interactive Warp Deformer editing responsiveness.

Report median, P95, and P99.

Compare CPU and GPU output correctness.

Compare shared and duplicated mesh definitions.

Measure inactive deformer overhead.

Re-run equivalent Phase 05.1 workloads to detect regressions.

Do not invent performance targets or claim guaranteed frame rates without measurement.

Document hardware, viewport resolution, scene complexity, build configuration, and measurement limitations.

## 27. Original Demonstration Project

Extend the existing original Beacon, Ember, Twilight, and Surveyor demonstration assets.

Do not use proprietary Spine or Live2D sample assets.

Create a demonstration showing:

- Weighted skeletal mesh deformation.
- Smooth joint bending.
- Weight painting.
- Animated FFD.
- A basic Warp Deformer.
- A smooth Warp Deformer.
- Nested Warp Deformers.
- A multi-operation Deformer Stack.
- A shared rig with different character geometry.
- Independent character playback.
- Custom Rig Controls.
- Driven response curves.
- Animated HeadTurn.
- Animated Squash and Stretch.
- At least one control driving multiple property types.

Demonstrate that a shared animation clip can drive different character-specific visual responses through compatible rig controls.

Include examples of incompatible vertex animation being safely rejected.

Save, reopen, and relocate the demonstration project.

Provide screenshots and, where practical, a short recorded playback demonstration.

## 28. Automated Testing

Add comprehensive tests covering:

### Mesh and topology

- Valid mesh creation.
- Invalid topology rejection.
- Stable identity preservation.
- Vertex and edge editing.
- Triangulation.
- UV editing.
- Topology revision compatibility.

### Skinning and weights

- Bind pose correctness.
- Single and multiple influences.
- Weight normalization.
- Locked influences.
- Negative scale and shear.
- Invalid bone references.
- Weight painting undo/redo.

### Deformation

- FFD interpolation.
- Warp rest-state identity.
- Warp interpolation correctness.
- Boundary behavior.
- Nested Warp evaluation.
- Valid and invalid stack order.
- Enable/disable behavior.
- Dirty propagation.
- CPU/GPU numerical equivalence.

### Rig controls

- Control creation and renaming.
- Default values and ranges.
- Driven response curves.
- Multiple targets.
- Multiple input contributions.
- Discrete properties.
- Dependency cycle rejection.
- Deterministic evaluation.

### Animation and shared rigs

- Deformation keyframes.
- Animation blending.
- Auto Key.
- Shared control animation.
- Independent character poses.
- Character-specific deformation.
- Incompatible topology diagnostics.
- Duplicate Rig and Make Unique.

### Persistence and transactions

- Deterministic serialization.
- Legacy migration.
- Save As portability.
- Atomic rollback.
- Undo/redo.
- Malformed data rejection.

### Desktop integration

- Mesh editing gestures.
- Weight painting gestures.
- Warp control-point dragging.
- Deformer Stack editing.
- Rig control editing.
- Dopesheet and Graph Editor integration.
- Native Metal rendering.
- Device-loss recovery.
- Existing viewport and animation regressions.

## 29. Verification Matrix

Run the established verification matrix:

- macOS ARM64 headless Debug.
- macOS ARM64 headless Release.
- macOS ARM64 headless RelWithDebInfo.
- macOS ARM64 headless ASan/UBSan.
- macOS ARM64 desktop Debug.
- macOS ARM64 desktop Release.
- macOS ARM64 desktop ASan/UBSan.
- Rosetta x64 headless Debug.

Run native Metal integration tests.

Keep sanitizer checks enabled.

Document prebuilt third-party instrumentation limitations.

Preserve Windows build configuration and CI compatibility.

Windows x64 and Direct3D 12 must remain NOT VERIFIED until actual build and runtime evidence is available.

## 30. Documentation

Create:

`docs/development/PHASE_06_VERIFICATION.md`

Create or update architecture documentation covering:

- Mesh asset ownership.
- Skinning and bind-pose mathematics.
- Warp interpolation.
- Deformation coordinate spaces.
- Deformer Stack semantics.
- Nested Warp evaluation.
- Custom Rig Controls.
- Driven parameter response curves.
- Dependency graph evaluation.
- Shared rig compatibility.
- CPU/GPU execution.
- Animation channel extensions.
- Serialization schema.

Update:

- `docs/development/PERFORMANCE_BASELINE.md`
- `docs/development/ROADMAP.md`
- `docs/design/SPINE_INPUT_COMPATIBILITY.md`
- Relevant core API documentation.

Preserve historical verification evidence.

## 31. Non-Goals

Do not implement:

- Final professional UI design.
- Embedded Python Console.
- Script Editor.
- MCP Server.
- AI chatbot.
- Embedded LLM.
- AI animation generation.
- Motion tracking.
- Camera capture.
- Automatic humanoid retargeting.
- Advanced physics simulation.
- Unity runtime.
- Unreal runtime.
- BAT exporter.
- VAT exporter.
- Final application packaging.

Do not begin Phase 07.

## 32. Definition of Done

Phase 06 acceptance criteria:

1. First-class mesh assets and mesh attachments are implemented.
2. Functional mesh topology editing is available.
3. UV editing is functional.
4. Invalid geometry is safely rejected.
5. Weighted skeletal skinning is correct.
6. Weight editing and weight painting are functional.
7. Weight painting supports atomic undo/redo.
8. FFD is functional and animatable.
9. Warp Deformers support configurable grids.
10. Smooth Warp interpolation is implemented and verified.
11. Nested Warp Deformers are functional.
12. Non-destructive Deformer Stacks are functional.
13. Invalid deformation orderings are safely rejected.
14. Custom Rig Controls are first-class animatable properties.
15. Driven Parameters support multiple targets and response curves.
16. Dependency evaluation is deterministic.
17. Dependency cycles are rejected.
18. Shared rigs support character-specific mesh and deformation data.
19. Incompatible topology and animation references are diagnosed.
20. Deformation channels integrate with the existing animation system.
21. Dopesheet and Graph Editor support relevant new channels.
22. A verified CPU reference deformation path exists.
23. Representative GPU skinning and deformation workloads are implemented and verified.
24. Deformed geometry renders and can be inspected correctly.
25. Persistent edits use the authoritative Command API.
26. Serialization and legacy migration are verified.
27. Performance and memory benchmarks are documented.
28. Python, MCP, tracking, and runtime architectural readiness is documented.
29. The original multi-character demonstration is functional.
30. Existing regression tests pass.

## 33. Final Acceptance Report

Provide a criterion-by-criterion report using:

- PASS
- PARTIAL
- FAIL
- NOT VERIFIED

Include:

- Implemented features.
- Exact test counts and configurations.
- Architecture decisions and mathematical conventions.
- CPU and GPU correctness results.
- Performance and memory tables.
- Shared versus duplicated geometry measurements.
- Comparison against equivalent Phase 05.1 workloads.
- Modified files.
- Reproduction commands.
- Demo project paths.
- Screenshots or other visual evidence.
- Known limitations.
- Deferred features.
- Deviations from this specification and their rationale.

Do not mark unimplemented, deferred, or unverified features as PASS.

Do not hide architectural blockers behind temporary UI implementations.

Stop after Phase 06 and wait for explicit approval before beginning Phase 07.