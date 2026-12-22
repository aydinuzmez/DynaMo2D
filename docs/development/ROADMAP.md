# Roadmap

PRO-044 Stage 3A integrated soft-selection Translate passed on macOS ARM64 in Debug, Release and ASan/UBSan, with Metal presentation in both GPU and forced CPU deformation modes. Stage 3B adds verified Animate soft Rotate and Uniform Scale. Soft selection for world X/Y axis scaling passed on macOS ARM64 Release. Stage 4 verifies same-mesh Animate FFD pose paste and same-rig cross-clip deform key transfer on macOS ARM64. The evaluated foldover overlay passed on macOS ARM64. Integrated FFD Reset and continuous foldover playback passed on macOS ARM64 in Debug, Release and ASan/UBSan. The Beacon reference workflow passed on macOS ARM64 Release in both deformation modes.

Native macOS ARM64 verification covers integrated FFD translation and keying, including independent-process cold reopen. Criterion 17 remains Testing / PARTIAL.

## Release scope

**Core v1.0** delivers a stable, professional, AI-native skeletal animation editor. It includes the Phase 01–06 foundations, essential Phase 07 authoring, Phase 08 embedded Python and transactional scripting, Phase 09 provider-agnostic MCP and basic extensible skills, Phase 10 standard Unity skeletal runtime and export, and Phase 11 stability and distribution. Release gates include testing, security, source and asset licensing, project integrity, and macOS ARM64 packaging and native editor verification with Metal. DynaMo Default, configurable shortcuts and supported authoring interactions are Core.

**Windows v1.1** targets the first supported Windows x64 desktop release. Verify native Direct3D 12 presentation, physical keyboard and mouse input, the full professional editor workflows and installer on Windows hardware. Windows Debug and Release builds and applicable hosted tests continue during v1.0 development. [Windows desktop acceptance](https://github.com/aydinuzmez/DynaMo2D/issues/94) · [Physical input acceptance](https://github.com/aydinuzmez/DynaMo2D/issues/109)

**Unreal v1.1** includes the Unreal runtime adapter and direct Unreal validation of export, animated textured rendering and shared runtime behavior. PRO-071 remains tracked with its original acceptance criteria. Unity host evidence remains required for v1.0. This applies to shared runtime requirements PRO-064 and PRO-072 through PRO-080. Moving the standalone Unreal requirement changes the Core denominator from 87 to 86. Verified counts change only when a requirement passes its applicable gate.

**Future Features** are Post-v1.0 and non-blocking. Should Have work covers advanced Python productivity, community skill distribution and dependency tooling, expanded artistic and evaluation skills, BAT/VAT, advanced instancing and baking, comprehensive historical reference editor parity, and native Intel Mac desktop support. Good to Have work covers all of Phase 09.1 and optional embedded models or chatbots. The existing feature designs and verification records continue to apply to their stated scopes.

**Research & Development** is non-blocking with no target release. AI-Assisted 2.5D Rotation investigates consistent novel viewpoints from a single illustration or attachment. Gaussian splatting is one candidate alongside mesh-based, neural rendering, image generation and hybrid approaches. Implementation requires explicit owner approval.

The [development inventory](development-inventory.json) is the complete mapping by stable ID. It contains 273 Core records, 27 Future records and 8 R&D records, including phase and milestone containers. The two Windows desktop acceptance records target v1.1. Among the 276 existing records, 11 move to Future and 265 are Core. The 22 new records are all optional or experimental. Mixed-scope issues retain their original history and carry Core release requirements separately from optional child tasks. Only applicable Core blockers contribute to release-specific phase closure. The release panel previously showed **8 of 14 phases (57%)**. It now counts **8 of 13 Core phases (61%)**, rounded down. Phase 09.1 moves outside the denominator. The increase reflects the scope change. At the scope restructuring checkpoint, Phase 07 had **14 of 40 passed (35%)** and its Core subset had **14 of 38 passed (36.8%)**. These are completion measures. Engineering effort varies across phases.

[Criterion 14 — External rigs and overrides](https://github.com/aydinuzmez/DynaMo2D/issues/193) is Done / PASS within the verified macOS ARM64 scope. The native workflow verifies source ownership, isolated sparse overrides, independent read-only clip preview, refresh diagnostics and portable reopen. With [Criterion 18](https://github.com/aydinuzmez/DynaMo2D/issues/197) and [Criterion 19](https://github.com/aydinuzmez/DynaMo2D/issues/198) and [Criteria 20](https://github.com/aydinuzmez/DynaMo2D/issues/199) and [21](https://github.com/aydinuzmez/DynaMo2D/issues/200) accepted on macOS ARM64 Release, Phase 07 stands at **19 PASS, 19 PARTIAL, 2 NOT VERIFIED**. Windows native editor and D3D12 runtime remain separately NOT VERIFIED. Professional v1.0 Core coverage is **86 of 86 verified (100%)**. Packaging and release gates retain their separate status. Criterion 15 remains Testing / PARTIAL after the native topology checkpoint.

### Professional coverage gate

The independent [professional feature audit](PROFESSIONAL_FEATURE_COVERAGE.md) establishes the professional 2D animation benchmark and maps every audited essential workflow to Core work. Path and physics constraints, additional attachments, production mesh and animation workflows, PSD and atlas pipelines, media and batch exports, and standard Unity runtime behavior are required. Existing phases and their verification remain historical evidence. The macOS v1.0 readiness gate additionally requires all 86 applicable v1.0 Core coverage rows to be Implemented and PASS within their required verification scope. The existing non-blocking Future and R&D work remains separate. The audit adds ten Core issue records.

## Phase 01

Establish the native core, headless entry point, Qt shell, Dawn viewport, automated tests and build infrastructure. Run Windows x64 builds and applicable tests in hosted CI. Verify Windows desktop targets on applicable hardware for v1.1. Native Intel Mac desktop verification is Post-v1.0. Record GPU presentation results separately from headless CI.

## Phase 02

The minimal versioned project model, stable identifiers and transactional command API are implemented. Headless coverage exercises load, edit, undo, redo and save. Hosted Windows compilation is covered by Foundation CI. Native Direct3D 12 testing targets v1.1. Use the recorded workloads to guide future storage changes.

## Phase 03

The Qt viewport presents the Dawn 2D demo and reads referenced PNG assets from Phase 02 files. Desktop interaction uses the shared project command model. macOS Metal rendering and reference pixels are verified. Hosted Windows compilation is covered by Foundation CI. Native Direct3D 12 presentation targets v1.1.

Long-term engineering targets include responsive native interaction, 120 Hz presentation on capable hardware, low idle CPU use, GPU resource efficiency, low allocation overhead, predictable frame times and large-scene scalability. Each claim will need an explicit workload and measurements.

## Phase 04 and 04.1

Phase 04 added skeletal setup, FK and IK, constraints, slots, region attachments, skins and native file workflows. Phase 04.1 adds DynaMo's linked-character model, reusable embedded rigs, pinned external sources and portable Save As. Phase 05 will bind tracks to stable rig and bone IDs. Windows x64 and Direct3D 12 remain pending.


The Phase 04.1 input addendum records the historical input baseline and documents current coverage in the [compatibility matrix](../design/INPUT_COMPATIBILITY.md). Phase 05 activates animation contexts and actions. Phase 06 adds mesh and weight tool bindings. Phase 07 adds the profile editing interface and complete workflow verification.

## Phase 09 — MCP and extensible skills

- Expose MCP tools, resources and prompts through the existing DynaMo command and inspection APIs.
- Define Technical Skills for rigging, animation workflows and project operations.
- Define Artistic Animation Skills covering the 12 principles of animation and body mechanics.
- Define Animation Evaluation and Refinement Skills for inspecting, assessing and improving animation.
- Support extensible built-in, custom, community and project-specific skill packages.
- Provide skill discovery, versioning, dependency management and controlled script permissions.
- Allow new skills to be added without recompiling DynaMo.

## Phase 05 — Animation foundations

Phase 05 introduces clip authoring, headless playback and mixing, animation inspection and a native Animation dock. Stable rig and bone binding supports shared Beacon clips on linked characters. Remaining timeline and graph refinements and precise reference editor interaction verification are tracked in the Phase 05 verification report and input compatibility matrix.

## Phase 06 — Deformation and rig controls (closed on verified macOS)

- Implement weighted mesh skinning, mesh vertex deformation and FFD, and weight painting.
- Add configurable Warp Deformer grids, nesting and a non-destructive Deformer Stack.
- Add Custom Rig Controls with Driven Parameters and response curves. A single animatable control such as HeadTurn, HeadTilt, MouthOpen, Squash or BodyTurn can drive multiple bone, constraint, mesh, warp or attachment properties.
- Design and document evaluation order during Phase 06. Provide deterministic dependencies and cycle rejection, dirty tracking, selective invalidation, CPU/GPU deformation optimization and animated deformation/control channels.

## Phase 08 — Python scripting (Core and Future)

Core embeds CPython with pybind11 bindings and delivers an interactive console, basic Script Editor, command history, essential diagnostics and headless scripting. Advanced autocomplete, UI Command Echo workflows and extended productivity tools are Post-v1.0. UI and Python use the same validated, transactional and undoable Command API. Heavy evaluation stays in C++ and supported GPU implementations.

## Phase 09 — External AI architecture (Core and Future)

**AI-Native, MCP-First, Provider-Agnostic.** External clients discover tools and capabilities through MCP. They can inspect projects and animation, author rigs and clips, edit keys, meshes, weights, warps and rig controls, inspect previews and diagnostics, evaluate results iteratively, run authorized Python and perform headless workflows. Persistent edits use the Command API. Preserve technical, artistic, evaluation, built-in, custom, community and project-specific skills, with packages installable without engine recompilation when supported by existing APIs. An embedded model, built-in chatbot or proprietary provider is optional.

## Phase 09.1 — Integrated motion tracking and retargeting (Post-v1.0, Good to Have)

Provide an integrated workspace for face detection and expression tracking, body and skeletal tracking, hands and fingers, eyes and blinks, head position and rotation, objects, markers and markerless input. Support 2D and 3D where feasible, camera and recorded video, automatic/manual/hybrid modes, custom channels, concurrent trackers and synchronized reference videos.

Separate Tracking Clip, Mapping Profile and Animation Clip. Capture → Edit → Map → Preview → Approve → Apply. Provide automatic retargeting for compatible rigs and custom mappings for arbitrary rigs and controls, including non-humanoid rigs. Make tracked keys, curves, smoothing and timing editable. Tracking provides motion. The rig maps motion to bones, constraints, meshes, warps and other properties. Preview is non-destructive. Applying keys requires explicit approval, selected channels and time ranges, explicit merge or replacement and one undoable operation. Keep tracking dependencies modular and inactive when unused.

## Phase 10 — Runtime and GPU animation baking (Core and Future)

Core retains the native Unity runtime with standard skeletal animation, independent playback and essential export. BAT, VAT, advanced GPU instancing and specialized baking, including configurable precision, are Post-v1.0. Measure memory, speed and fidelity. Expose baking and export through future Python and MCP tools. Share bone animation data where compatible and keep baked vertex deformation character-specific. Game runtimes remain independent of Qt, editor, Python, MCP and tracking.

### Approved engineering acceptance amendments

Preserve the C++23 core, Qt 6 editor and Dawn/WebGPU abstraction. Keep affine transforms, parent-first evaluation and authored constraint order, integer ticks, sparse channels with explicit presence, the current triangulator, sparse affine skinning, and bilinear and cubic B-spline deformation. Retain immutable shared definitions, independent mutable instances, incremental evaluation, persistent GPU resources and the CPU reference. External tools inform workflows. DynaMo owns its architecture.

- Constraint acceptance covers large-origin precision loss, ordered writes, bounded solving and continuity across supported poses. Path evaluation specifies distance along the curve and seam behavior. Secondary motion specifies fixed ticks, bounded catch-up, deterministic seek and per-instance state.
- Phase 07 applies the existing shared-rig, mesh, weights, deformation and playback records. Criterion 15 remains Testing / PARTIAL with native exposure reliability tracked in [#309](https://github.com/aydinuzmez/DynaMo2D/issues/309). The accepted foldover diagnostic belongs to Criterion 17. PRO-041 weight binding and painting passed macOS ARM64 acceptance in Debug, Release and ASan/UBSan. [Weight binding verification](PHASE_07_VERIFICATION.md#pro-041-weight-binding-and-painting-acceptance) [PRO-042 weight cleanup](PHASE_07_VERIFICATION.md#pro-042-core-v10-acceptance) passed full Core v1.0 acceptance on macOS ARM64. PRO-043 explicit weight copy passed on macOS ARM64 Release. Barycentric weight projection passed on macOS ARM64 Release. Explicit coincident boundary welding passed on macOS ARM64 Release. [Welding verification](PHASE_07_VERIFICATION.md#pro-043-boundary-welding) [Projection verification](PHASE_07_VERIFICATION.md#pro-043-weight-projection) [Weight-copy verification](PHASE_07_VERIFICATION.md#pro-043-explicit-weight-copy) The overall criterion remains Testing / PARTIAL in [#195](https://github.com/aydinuzmez/DynaMo2D/issues/195). Historical Tree-filter and alpha-dialog incidents remain unattributed.
- Phase 10 schedules a bounded feasibility study for a shared renderer-independent C++ evaluator with Unity and Unreal adapters. Select supported engine versions and platforms during preparation. Require real host import and reimport, packaged playback, rendering correctness, resource lifetime and independent state. Verify export preserves explicit channel presence, event order, solver and deformation order, and revision compatibility. Validate Unity for v1.0 and Unreal for v1.1. Validate both engines before freezing a cross-engine public ABI.
- Quality-driven triangulation refinement, alternate skinning, ARAP, MLS, additional cages, adaptive CPU/GPU dispatch, SIMD layout changes, crowd batching and BAT/VAT acceleration remain optional or future work. Backend policy changes require representative production measurements, including tail latency and numerical parity.

[Phase 07 acceptance specification](../phases/PHASE_07.md)

The [Phase 06 production checkpoint](PHASE_06_VERIFICATION.md) covers v5 persistence, editable mesh and lattice workspaces, Auto Key, and native Metal deformation in the viewport. Remaining acceptance evidence and features stay in Phase 06 scope.

The [Phase 06 nonlinear closeout](PHASE_06_VERIFICATION.md) verifies direct main viewport manipulation through the evaluated deformation stack. Bone-level reverse scheduling is verified against sequential reference evaluation, including connected same-root constraints. Phase 06 is closed on macOS with 30 PASS. The published default input profile is DynaMo Default. Comprehensive historical interaction testing and professional UI refinement remain Phase 07 work, subject to approval.

## Phase 07 — Professional editor (authorized, in progress)

### Editor UI/UX pass (v1.0)

The editor UI/UX pass introduced dockable Tools and Viewport panels with a stable preset dock map, moved panel-owned controls out of duplicate top menus while keeping them on the ActionRegistry and Shortcut Settings, and grouped all long top-level menus into task submenus through the shared menu organizer. The accepted visual system is recorded in [the editor visual system](../design/EDITOR_VISUAL_SYSTEM.md) with action ownership in [the UI inventory](../design/UI_INVENTORY.md); [the editor UX model](../design/EDITOR_UX.md) records task flows, explicit keyboard focus order, accessible names and states, active-profile shortcut hints and Restore Defaults status feedback. Native macOS ARM64 Release verification passed the workspace and preferences smoke checks, 27/27 serial editor tests and 14/14 UI designer tests. Windows native keyboard, mnemonic and screen-reader verification and a full VoiceOver/Narrator announcement audit remain open.

### Setup and Animate context (v1.0)

This checkpoint, published in `develop` at `00abf3e`, ports the Setup and Animate context work onto the docked UI: the Tools panel shows a read-only plain-text context label beneath the Mode row for the selected rig, preview character, active clip and compatibility feedback, while the Mode button keeps its accessible shortcut description and gains the full mode/context/destination name. Selection, revision and history stay unchanged. On macOS ARM64 Release the focused `editor.authoring-context` check passed at the default scale and `QT_SCALE_FACTOR=0.5`; the workspace, input, workspace-restart, mode-integration and full mesh smoke checks passed, the background profile passed 133/133, and hosted Foundation and Website workflows passed on the published SHA. [#201](https://github.com/aydinuzmez/DynaMo2D/issues/201) / Criterion 22 remains Testing / PARTIAL pending hardware keyboard, screen-reader and native Windows evidence.

The [master specification](../phases/PHASE_07.md) authorizes Phase 07. The current checkpoint covers the editor audit, dock layout and workspace persistence, a shared authoring toolbar, searchable hierarchy, OS-mediated verification of world-preserving bone reparenting, inline slot draw order, typed Setup inspection, synchronized object multi-selection and atomic mixed numeric edits, verified named shortcut profiles and safe project recovery, and readback completion when the Metal viewport becomes unexposed. See the [Phase 07 verification](PHASE_07_VERIFICATION.md) for remaining milestone work.

Typed selection connects the viewport, hierarchy, Inspector, Rig Controls, Deformer Stack and animation editors. Setup, Animate and linked-character group transforms share one gesture path. The version 6 authoring format adds deterministic sibling presentation order without changing canonical rig compilation or attachment draw order. Native drag-and-drop verifies position-aware reparenting and group insertion. Criterion 6 is closed in the macOS scope. The Inspector acceptance evidence is in the Criterion 10 checklist.

Criterion 8 is closed in the verified macOS scope. Native tests cover Setup bone creation, bone-name overlays, local and world handles, constrained previews, continuous numeric manipulation in Animate and linked poses, and atomic history. Criterion 9 is closed in the verified macOS scope. Incremental hierarchy edits, atomic branch duplication and contextual search and navigation have native workflow evidence. Phase 07 stood at 14 PASS, 24 PARTIAL and 2 NOT VERIFIED after Criterion 13. Criterion 10 is closed within the verified native macOS scope. Its Inspector resolves stack ownership, previews driven responses and linked length changes, uses the existing animation transaction path, and preserves typed edits and stable references through save and reopen.

Criterion 11 is closed within the verified native macOS scope. The Setup workflow covers named one-bone IK/aim, two-bone IK and transform constraints, stable bone and target assignment, validated order and viewport diagnostics. Native verification includes evaluated output, Animate mix keying, independent linked overrides, history and project reopen.

Criterion 12 is closed within the verified native macOS scope. Slot configuration, same-rig region and mesh attachments, skin mapping, semantic draw order, and linked appearance now have native authoring coverage. Metal pixel checks verify overlapping artwork, blend and skin changes. The v6 reopen test preserves persistent identities and shared geometry.

Historical reference editor interaction parity, Windows x64, Direct3D 12 and physical display scanout remain NOT VERIFIED. Phase 08 requires explicit approval.

## Application icon and branding

The approved icon is integrated into Qt and the macOS bundle. Windows executable resources and website-ready exports are prepared. The macOS Release launch, Finder icon and Qt resource loading are verified. Dock and application switcher screenshots are pending because the automation session lacks full-screen capture access. Windows shell behavior remains NOT VERIFIED. The Phase 07 acceptance totals are unchanged. [Branding integration and evidence](BRANDING_INTEGRATION.md)

## Repository and open-source readiness

Stage A prepares the source candidate, documentation and historical task inventory. Stage B publication requires owner approval and closure of ownership, asset rights and source notice gates. Stage C uses the public DynaMo Development Roadmap Project for live tracking. Stage D establishes the public website and roadmap. [DynaMo Development Roadmap](https://github.com/users/aydinuzmez/projects/3) Each stage has its own authorization boundary.

Stage A.1 adopts Apache-2.0 for project-owned source and rehearses an independent root history locally. DynaMo Default replaces the bundled external hotkey reference and preserves live shortcut assignments. Stage B applies the approved ownership and redistribution decisions, verifies a complete source candidate and publishes one clean initial commit. Compiled distribution is a separate release stage.

The first editor task after publication and website completion is **Attachment Hover & Selection Outlines**, before Criterion 13. It preserves existing selection rules and gizmos while drawing alpha-aware or mesh-boundary outlines from evaluated geometry. [Structured development inventory](development-inventory.json)

## Editor follow-up

Stage B published the audited source to the public `develop` branch. A fresh macOS ARM64 Release checkout passed 72/72 tests including native Metal. Hosted macOS editor and headless jobs passed. Both Windows jobs stopped before compilation because MSVC initialization replaced the pinned `VCPKG_ROOT`. The pinned Windows bootstrap was subsequently restored, and the hosted Windows headless and editor jobs passed. Native D3D12 and physical input verification target v1.1. [Passing hosted CI](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49933413296) [Public root commit](https://github.com/aydinuzmez/DynaMo2D/commit/4df10d42b790f0e5ad7a7c09f2206ede504042dd) · [Hosted CI](https://github.com/aydinuzmez/DynaMo2D/actions/runs/48938943448)

The Mode-Aware Editor & Workspace System entered Testing with centralized Setup and Animate action gating and independent dock layouts. Mode-specific workspace restoration passed the native macOS cold-restart test. The Setup/Animate action policy and linked-context persistence passed native macOS verification. Mode-aware Views reuse the existing panels and shared action policy and passed the native macOS workspace regression. The shared Tree now shows authored channels and exact key state in Animate, with native verification of clip switching and linked selection. The Contextual Inspector now shows applicable Setup and Animate groups and passed the native linked-edit and keying regressions. Mode-aware mesh editing passed native macOS verification for Setup topology access, Animate deformation and linked-character weight ownership. Mode-aware transform tools passed the native Setup and Animate workflow checks. The Mode-Aware Constraint Inspector passed native verification for grouped fields, keying and pinned-source ownership. The [mode-aware reference](../design/MODE_AWARE_EDITOR_WORKSPACE.md#work-item-9) records the verified Setup and Animate behavior and its limits. The combined mode-aware native editing and cold-restart fixture passed on macOS ARM64. The mode-aware package is Done / PASS on macOS ARM64 after the attachment capture reliability fix and full sanitizer rerun. Phase 07 also tracks macOS icon refinement. Attachment Hover & Selection Outlines remains the first editor feature after publication and the website, before Criterion 13. Phase 11 window and dock resize profiling completed on macOS ARM64 with 240 Debug and Release probes across effective 2× and 3× scales; the [performance baseline](PERFORMANCE_BASELINE.md#window-and-hierarchy-dock-resize-timing) reports Qt, surface, GPU-completion and presentation latency. Final packaging and clean-install verification remain open. Phase 01.1 is retained as a historical Foundation stabilization milestone. [Mode-aware specification](../design/MODE_AWARE_EDITOR_WORKSPACE.md) · [Stage C tracking](STAGE_C_GITHUB_PROJECTS.md)

Live issue tracking includes the [Windows CI Bootstrap Fix](https://github.com/aydinuzmez/DynaMo2D/issues/221), [Attachment Hover & Selection Outlines](https://github.com/aydinuzmez/DynaMo2D/issues/220), [Mode-Aware Editor & Workspace System](https://github.com/aydinuzmez/DynaMo2D/issues/222) and [macOS App Icon Refinement](https://github.com/aydinuzmez/DynaMo2D/issues/223). Their GitHub Project fields carry live workflow and verification.

## Public website

Stage D adds a static Astro website with a searchable documentation index and a read-only roadmap derived from GitHub Projects. Its hierarchy, Kanban and list modes use the same snapshot and display the export timestamp. Site deployment is separate from application release and Windows CI repair. [Website maintenance](../../website/README.md) · [Stage D verification](STAGE_D_WEBSITE_VERIFICATION.md)

Attachment Hover & Selection Outlines passed its 12 task checks in the verified macOS scope. Forward and reverse playback, scrubbing and the matched outline measurements are recorded. The task-level result does not change the Phase 07 acceptance totals. [Outline verification](PHASE_07_VERIFICATION.md#attachment-hover--selection-outlines)

Criterion 13 is Done / PASS in the verified macOS ARM64 scope. Native Qt and Metal evidence covers the four-character rig workflow, Duplicate Rig, Make Unique, and external link creation and refresh. Criterion 14 retains the broader external override and conflict-resolution scope. [Criterion 13 verification](PHASE_07_VERIFICATION.md#criterion-13-external-link-and-refresh)

Criterion 15 is Testing / PARTIAL. Native Setup tests cover constrained rebuilding with a viewport-picked edge, attachment-local UV editing and corrupt artwork rejection. Authored nested contour acceptance, UV replacement through an independent reopen, and the full overlay and ownership interruption matrix remain open. [Criterion 15 verification](PHASE_07_VERIFICATION.md#criterion-15-sanitizer-investigation-and-constrained-picking-checkpoint)

## Release management

[v1.0.0](https://github.com/aydinuzmez/DynaMo2D/releases/tag/v1.0.0) was published on 21 December 2026 from `e532f5d` as an unsigned macOS ARM64 DMG. v1.1 targets Windows x64 desktop support and the Unreal runtime.

See the [roadmap data contract](../design/ROADMAP_DATA_CONTRACT.md) for field ownership, verified coverage, release gates and deployment recovery.
