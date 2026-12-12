# DynaMo — Phase 05.1: Animation Stabilization & Architecture Readiness

## 1. Objective

Complete the remaining Phase 05 animation acceptance requirements, improve timeline editing functionality, validate production playback performance, and ensure architectural readiness for future deformation, rig controls, motion tracking, Python scripting, and external AI integration.

Save this specification as:

`docs/phases/PHASE_05_1.md`

Do not begin Phase 06 implementation.

## 2. Existing Baseline

Phase 05 currently reports:

- 20 PASS and 3 PARTIAL acceptance criteria.
- 41/41 headless tests passing.
- 51/51 desktop tests passing.
- JSON v4 serialization with v1–v3 backward compatibility.
- Shared animation clips with independent character poses.
- Functional Dopesheet, Graph Editor, playback, blending, Auto Key, and ghosting.
- 1,000 poses: median sampling + FK of 2.15 ms.
- 1,000 poses: median two-layer blending of 3.77 ms.

Treat these as regression baselines, not independently verified guarantees.

Read the existing implementation, architecture decisions, roadmap, and Phase 05 verification report before modifying code.

## 3. Dopesheet Multi-Channel Editing

Complete multi-channel keyframe selection and editing.

Support:

- Selection across multiple tracks and channels.
- Rectangle/marquee selection.
- Additive and subtractive selection.
- Moving selected keys together while preserving relative timing.
- Copy, paste, duplicate, and delete across channels.
- Deterministic handling of destination key collisions.
- Frame snapping and existing subframe precision.
- Selection synchronization with the Graph Editor.
- Escape cancellation without persistent mutations.

Every completed editing gesture must produce one atomic undoable transaction.

Preview changes must remain transient until committed.

Use stable key and channel identities rather than row indices.

## 4. Collapsible Dopesheet Hierarchy

Implement a functional collapsible track hierarchy supporting:

- Bones and transform channels.
- Slots and attachment channels.
- Constraints.
- Parent and child track groups.
- Expand/collapse individual groups.
- Expand/collapse all.
- Existing track filtering.
- Selected and animated channel visibility.

Collapsing a group must not modify animation data.

Preserve selection identities and maintain predictable behavior when filtering or collapsing tracks.

Keep the implementation suitable for future mesh, warp, and custom rig control channels.

Do not implement the final professional editor appearance. That remains Phase 07.

## 5. Spine-Compatible Input

Continue using the centralized:

- ActionRegistry
- ShortcutManager
- InputRouter

Use the existing supplied Spine hotkey reference and compatibility matrix.

Verify implemented animation editing actions, keyboard modifiers, focus handling, temporary tools, and mouse interactions.

Do not introduce independent hardcoded shortcut systems.

Update:

`docs/design/SPINE_INPUT_COMPATIBILITY.md`

Clearly distinguish implemented, partially implemented, deferred, and unverified interactions.

Full Spine interaction parity remains a Phase 07 requirement.

Do not claim exact Spine editor 4.3.00 compatibility without appropriate evidence.

## 6. Production GPU Playback Profiling

Measure actual animation playback through the existing desktop Metal renderer.

Use representative animated scenes with:

- One character.
- 10 characters.
- 100 characters.
- 1,000 characters where practical.

Include shared clips, independent playback times, constraints, multiple textures, attachment switching, and animation blending.

Measure separately:

- Animation sampling.
- Pose evaluation.
- FK and constraints.
- Render data preparation.
- GPU buffer uploads.
- CPU submission.
- GPU execution.
- End-to-end frame duration.
- Draw calls.
- CPU and GPU memory where measurable.

Report median, P95, and P99 frame durations.

Test 60 Hz and 120 Hz frame budgets where practical.

Distinguish actual GPU measurements from estimates and CPU-only benchmarks.

Document scene complexity, bone counts, texture counts, viewport resolution, hardware, build configuration, and measurement methodology.

If a measurement is unavailable, report NOT VERIFIED rather than inventing a value.

## 7. Shared vs. Duplicated Animation Memory Benchmark

Compare equivalent workloads using:

A. Multiple characters referencing a shared animation clip.

B. Multiple characters using independent duplicated animation clips.

Test 1, 10, 100, and 1,000 character instances where practical.

Measure:

- Editable animation data memory.
- Compiled animation data memory.
- Per-instance playback and pose memory.
- Total process memory.
- Compilation time.
- Playback evaluation time.

Verify that shared clips do not silently create unnecessary per-character animation data copies.

Ensure that modifying an intentionally duplicated clip does not modify the original.

Preserve independent character playback and pose state.

## 8. Animation Channel Extensibility Audit

Audit the current animation architecture against future requirements.

The architecture must be capable of supporting additional channel types without requiring a fundamental rewrite of the animation engine.

Evaluate:

- Stable target identities.
- Scalar, vector, color, discrete, and structured animation values.
- Property-specific interpolation.
- Setup-relative and absolute channel semantics.
- Channel discovery and metadata.
- Serialization and migration.
- Compiled animation representations.
- Deterministic evaluation ordering.
- Shared rig compatibility.
- Atomic command-based editing.
- Timeline and Graph Editor integration.

Identify any hardcoded assumptions that would prevent future animation channels.

Perform only narrowly scoped architectural corrections required to remove confirmed blockers.

Do not implement speculative systems or prematurely generalize working code.

## 9. Phase 06 Architecture Readiness

Record the following approved Phase 06 scope in the roadmap:

- Weighted mesh skinning.
- Mesh vertex deformation and FFD.
- Weight painting.
- Warp Deformers with configurable control grids.
- Nested Warp Deformers.
- Non-destructive Deformer Stack.
- Custom Rig Controls.
- Driven Parameters and response curves.
- Deterministic dependency evaluation.
- Dependency cycle detection.
- Dirty tracking and selective invalidation.
- CPU/GPU deformation optimization.
- Animation integration for deformation and rig control channels.

Custom Rig Controls must eventually allow a single animatable parameter to drive multiple bone, constraint, mesh, warp, or attachment properties.

Examples:

- HeadTurn
- HeadTilt
- MouthOpen
- Squash
- BodyTurn

The final evaluation order must be designed and documented during Phase 06.

Do not implement these systems during Phase 05.1.

## 10. Phase 08 — Python Scripting Requirements

Update the roadmap to explicitly include:

- Embedded CPython.
- pybind11 bindings.
- Interactive Python Console.
- Script Editor.
- Command History.
- Command Echo for supported UI operations.
- API autocomplete and introspection.
- Script execution diagnostics.
- Extensible user scripts and tools.
- Headless Python scripting.

UI operations and Python operations must use the same authoritative Command API.

Persistent Python edits must support validation, transactions, and undo/redo.

Heavy animation and deformation calculations remain in C++ and appropriate GPU implementations.

Do not implement Python scripting during Phase 05.1.

## 11. Phase 09 — External AI, MCP & Extensible Skills

Record the following architectural decision:

**AI-Native, MCP-First, Provider-Agnostic.**

DynaMo must become comprehensively controllable by external AI systems through MCP.

DynaMo must not require an embedded LLM, built-in AI chatbot, or proprietary AI provider.

External AI clients must eventually be able to:

- Inspect project and animation data.
- Create and edit rigs.
- Create and edit animation clips and keyframes.
- Manipulate meshes, weights, warps, and rig controls.
- Inspect rendered previews and animation diagnostics.
- Evaluate animation results and iteratively improve them.
- Execute authorized Python scripts.
- Perform supported headless workflows.
- Discover available tools and capabilities.

All persistent mutations must use the authoritative Command API.

Preserve the previously approved technical, artistic, evaluation, custom, community, and project-specific skill architecture.

Skills must remain extensible without requiring engine recompilation where existing API capabilities are sufficient.

Do not implement MCP or AI integration during Phase 05.1.

## 12. Phase 09.1 — Integrated Motion Tracking & Retargeting

Add this approved phase to the roadmap.

Motion tracking must be an integrated DynaMo workspace, not a separate application.

Preserve the complete feature scope:

- Face detection and facial expression tracking.
- Body and skeletal tracking.
- Hand and finger tracking.
- Eye and blink tracking.
- Head position and rotation tracking.
- Object tracking.
- Marker-based tracking.
- Markerless tracking.
- 2D and 3D tracking where technically supported.
- Camera and recorded video input.
- Automatic, manual, and hybrid tracking.
- User-defined custom tracking channels.
- Multiple simultaneous trackers.
- Multiple reference videos and synchronization.
- Automatic retargeting for compatible rigs.
- Custom retargeting for arbitrary rigs and rig controls.
- Editable tracking keyframes and curves.
- Smoothing and timing adjustments.
- Non-destructive rig preview.
- Explicit user approval before applying animation keys.

Maintain separate conceptual entities:

- Tracking Clip.
- Mapping Profile.
- Animation Clip.

The workflow must be:

Capture → Edit → Map → Preview → Approve → Apply.

Tracking provides motion data. The rig determines how that motion affects bones, constraints, meshes, warps, and other properties.

Custom retargeting is an additional capability, not a replacement for automatic tracking and retargeting.

Do not require humanoid rigs.

Applying approved tracking data must eventually support atomic undoable operations, selected channels, selected time ranges, and explicit merge or replacement behavior.

Tracking dependencies should remain modular and should not impose unnecessary runtime costs when unused.

Do not implement tracking during Phase 05.1.

## 13. Phase 10 — Runtime & GPU Animation Baking

Preserve Unity and Unreal runtime requirements.

Add the previously approved GPU animation baking scope:

- Standard skeletal animation runtime.
- Bone Animation Textures (BAT).
- Vertex Animation Textures (VAT).
- GPU instancing.
- GPU animation interpolation.
- Independent per-instance playback.
- Configurable baking frame rates.
- Configurable precision, including FP16 and FP32 where supported.
- Memory, performance, and visual fidelity benchmarks.
- Python and MCP-accessible baking and export workflows.

Distinguish shareable bone animation data from character-specific baked vertex deformation.

Game runtimes must remain independent of Qt, the editor, Python, MCP, and motion tracking dependencies.

Do not implement runtime or baking features during Phase 05.1.

## 14. Regression and Automated Testing

Add automated coverage for:

- Multi-channel key selection.
- Multi-channel move, copy, paste, duplicate, and delete.
- Deterministic key collision behavior.
- Undo/redo transaction boundaries.
- Cancellation and rollback.
- Collapsible hierarchy.
- Filtering and selection identity preservation.
- Dopesheet and Graph Editor synchronization.
- Shared animation memory behavior.
- Existing animation serialization and migration.
- Shared rig playback.
- Existing animation blending and events.
- Existing rendering and viewport behavior.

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

Document any third-party binary instrumentation limitations.

Windows x64 and Direct3D 12 remain NOT VERIFIED until actual build and runtime evidence is available.

## 15. Documentation

Create:

`docs/development/PHASE_05_1_VERIFICATION.md`

Update:

- `docs/development/PHASE_05_VERIFICATION.md`
- `docs/development/PERFORMANCE_BASELINE.md`
- `docs/design/SPINE_INPUT_COMPATIBILITY.md`
- `docs/ROADMAP.md` or the existing canonical roadmap.
- Relevant architecture and API documentation.

Preserve existing historical verification evidence.

Record new roadmap requirements as approved future scope, not implemented features.

Do not claim that documentation updates constitute implementation.

## 16. Definition of Done

Phase 05.1 is complete when:

1. Multi-channel keyframe editing is functional.
2. Multi-channel editing supports atomic undo/redo.
3. Collapsible Dopesheet hierarchy is functional.
4. Filtering preserves valid selection identities.
5. Dopesheet and Graph Editor remain synchronized.
6. Implemented animation shortcuts are verified.
7. Representative Metal playback profiling is documented.
8. Shared vs. duplicated clip memory benchmarks are documented.
9. Animation channel extensibility has been audited.
10. Confirmed architectural blockers are resolved or explicitly documented.
11. Phase 06 approved scope is recorded.
12. Phase 08 Python Console and scripting requirements are recorded.
13. Phase 09 external AI and MCP architecture is recorded.
14. Phase 09.1 complete tracking and retargeting scope is recorded.
15. Phase 10 BAT/VAT requirements are recorded.
16. Existing regression tests pass.
17. No Phase 06 features have been prematurely implemented.

## 17. Final Acceptance Report

Provide a criterion-by-criterion report using:

- PASS
- PARTIAL
- FAIL
- NOT VERIFIED

Include:

- Exact test counts and configurations.
- Before/after performance comparisons where equivalent.
- CPU and GPU playback measurements.
- Shared vs. duplicated clip memory measurements.
- Architectural readiness findings.
- Modified files and documentation.
- Reproduction commands.
- Demo project paths and visual evidence.
- Remaining limitations.
- Any deviations from this specification and their rationale.

Reassess the original 23 Phase 05 acceptance criteria.

Do not mark deferred or unverified requirements as PASS merely because they have been moved to a later phase.

Stop after Phase 05.1 and wait for explicit approval before beginning Phase 06.