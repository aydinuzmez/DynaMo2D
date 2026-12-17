# Phase 06 verification

December 5, 2026. **Phase 06 is closed within the verified macOS scope with 30 PASS.** The nonlinear viewport checkpoint was 29 PASS and 1 PARTIAL. This closeout resolves criterion 16. Historical reference editor interaction parity, Windows x64, Direct3D 12 and physical display scanout are assessed separately and remain NOT VERIFIED.

| # | Acceptance criterion | Status | Evidence or exact outstanding work |
|---:|---|---|---|
| 1 | Mesh assets and attachments | PASS | Version 5 stores indexed mesh assets, textures and slot attachment references. Region conversion and shared skin resolution pass. |
| 2 | Mesh topology editing | PASS | Vertex, edge, face and UV canvas selection and drag are implemented. Guarded add, remove, split, flip and triangulation commands preserve compatible IDs. The native test verifies transient vertex drag, Escape and commit. |
| 3 | UV editing | PASS | Numeric UV editing and a dedicated UV canvas commit through the vertex batch. UVs survive journal replay, format round-trip and GPU deformation. |
| 4 | Invalid geometry rejection | PASS | Indexed rest triangles use a deterministic extent sweep and a separating-edge test. The validator rejects interior overlap, containment, degenerate geometry and invalid incidence while accepting shared boundaries. Tests allow intentional posed overlap and verify that an invalid vertex edit keeps the previous revision and object. |
| 5 | Weighted skeletal skinning | PASS | Independent CPU and production GPU tests cover normalized affine skinning, reflection, shear, attachment/scene transforms and offsets. |
| 6 | Weight editing and paint | PASS | Weight dabs update deformed positions, heatmap and brush influence in the main viewport. Preview uses the evaluated pre-skin displacement and bone palette with staged weights. Native tests verify populated preview geometry before commit, Escape cleanup and CPU fallback. The main viewport and mesh dialog both support brush input. |
| 7 | Weight stroke undo/redo | PASS | The desktop smoke verifies a transient stroke, Escape rollback, a single persistent revision, undo and redo in both GPU and CPU viewport configurations. |
| 8 | Animatable FFD | PASS | Mesh-local move, rotate and scale, soft selection, setup offsets, compatible topology-scoped copy/paste, reset, sparse interpolation, blending and Auto Key are implemented. The desktop test drags an FFD vertex and restores it by pasting the captured pose. |
| 9 | Configurable Warp grids | PASS | Bilinear and cubic grids, stable control points, strength, multi-point lattice manipulation and same-rig multi-mesh targets are supported. Model tests verify shared lattice output on a second mesh and reject incompatible grid changes. |
| 10 | Smooth Warp interpolation | PASS | CPU rest and continuity tests plus native float32 bilinear/cubic and nested kernel comparisons pass. |
| 11 | Nested Warp | PASS | Child-first composition, disable passthrough, cycle rejection and shared lattice mappings are verified. The lattice editor supports selecting and editing separate nested nodes. |
| 12 | Deformer Stack | PASS | Explicit FFD, warp, affine and terminal skinning operations have stable IDs, strength bindings, reorder controls and snapshot inspection. Tests check intermediate mesh-local and final posed coordinates. Arbitrary post-skin operations are outside the supported stack ordering. |
| 13 | Invalid stack order rejection | PASS | Terminal skinning is validated. An invalid order and deletion of an operation with a live strength binding are rejected. |
| 14 | Animatable Custom Rig Controls | PASS | Persistent scalar, boolean and discrete controls have ranges and stable IDs. Semantic control animation, per-character setup and transient pose overrides work. Vector input is represented by paired scalar controls. |
| 15 | Driven Parameters | PASS | Native tests cover one-to-many, many-to-one, stable ordering, curves, discrete attachment switching, slot opacity, constraint target values, and direct animation plus driven bone contributions. |
| 16 | Deterministic dependencies | PASS | Versioned bone transforms connect exact ordered constraint readers and writers. Per-pose reverse scheduling propagates only changed results through FK. Same-root independent branches run neither FK nor constraint solves when a neighboring cascade changes. Earlier writes overwritten by a later constraint do not invalidate final descendants. Animated controls and simultaneous edits match the independent sequential reference across seeded randomized cases. Bone versions, constraints, driven channels, and deformation stages expose execution or reuse diagnostics. |
| 17 | Cycle rejection | PASS | Transactions reject active control cycles and nested hierarchy cycles without mutating revisions. |
| 18 | Character-specific mesh and deformation | PASS | Embedded and external character weight editing uses stable mesh, vertex and bone IDs. Native smoke covers a transient external stroke, numeric edits, inherited reset and history without writing the source. Model tests cover compatible refresh, incompatible source-topology rejection, portable Save As and reopened weighted external Make Unique with equivalent output and remapped identities. |
| 19 | Incompatible topology diagnostics | PASS | Only typed commands change existing topology, IDs survive compatible edits and branching does not reuse generated IDs. Removing an FFD target fails with an explicit diagnostic and unchanged saved bytes. |
| 20 | Animation integration | PASS | Existing clips, interpolation, blend and journal cover FFD, warp, controls, stack strength, and direct versus driven values. Deformation edits stage until keyed or commit in one Auto Key batch. |
| 21 | Dopesheet and Graph integration | PASS | Common channel metadata and stable key selection expose the new numeric tracks to both editors. Desktop smoke exercises creating two FFD keys at the playhead and one-transaction undo/redo. |
| 22 | CPU reference path | PASS | Headless evaluation covers all currently supported model operations and remains independent of the editor and Dawn. |
| 23 | Representative GPU skinning and deformation | PASS | A production Dawn compute pass writes the draw vertex buffer before native Metal rendering. CPU comparison covers FFD, nested bilinear/cubic warp, affine stage effects, weighted skinning and material preservation. Native smoke verifies use of the production path and the CPU fallback. |
| 24 | Deformed rendering and picking | PASS | Setup vertices and edges now evaluate the actual stack with staged rest positions. Setup and Animate FFD use bounded forward sampling of the stack to find a stable local branch. Invalid intersections and singular drags retain the last valid result with a diagnostic. Existing and virtual warp cells use the same pose path. The native reflected and sheared nested-warp fixture checks preview/commit equivalence, cancellation, undo/redo, and Auto Key. Historical reference editor parity is tracked separately. |
| 25 | Authoritative persistent edits | PASS | Topology, paint, FFD, warp, stack, controls and keys all use the project journal and transaction validation. |
| 26 | Serialization and legacy migration | PASS | Deterministic v5 round-trips, legacy v1–v4, portable Save As, asset references and malformed/stale validation pass. |
| 27 | Performance and memory | PASS | Setup vertex, edge and warp input and prepared-preview percentiles were measured in both renderer configurations, including the denser fixture. Existing CPU versus GPU playback, memory, timing and Metal drawable results are preserved. Physical panel scanout is separately NOT VERIFIED and does not gate subsequent development. |
| 28 | Future integration readiness | PASS | Headless ID-based editing and sampling, documented CPU/GPU boundaries and command schemas are available for future Python, MCP, tracking and runtime consumers. |
| 29 | Original demonstration | PASS | The four-character fixture verifies weighted meshes, distinct topology, independent sample times, shared controls, nested warps, stack composition, discrete attachment response and atomic incompatible-topology rejection after relocation. Playback and weight-paint authoring are shown in the linked artifacts. |
| 30 | Regression tests | PASS | See the macOS ARM64, Rosetta x64 and sanitizer matrix below. |

## Criterion 16 closeout evidence

The compiled plan captures the current local, effective parent, child, and target version at each ordered solve. It creates FK versions on demand for solver inputs and final outputs. Flat reverse subscriptions schedule dependent operations in compiled order. The per-instance queue is reserved up front and enqueues each pending operation once. Equal outputs leave downstream nodes untouched. Existing driven control and deformation schedulers still consume the final pose values.

Two focused rig tests cover same-root cascades and ordered writes whose final output stays constant. The first alternates animated controls, explicit control overrides and reflected/sheared bone inputs across 128 seeded frames and compares two independently evaluated poses plus an untouched shared-rig instance. Existing seeded limb and warp fixtures retain their IK and nested deformation coverage. The reference evaluates sequential FK and ordered constraints directly, then rebuilds deformation with caches disabled.

The 32-pose benchmark measures **80.949 / 82.315 / 84.105 µs** median/P95/P99 for an edit and **870.680 / 898.040 / 1357.000 µs** for the sequential reference. The incremental edit evaluates one FK version and skips 767. The unchanged run measures the steady-state costs of cache checks, trace maintenance and retained attachment extraction. See [the benchmark table and methodology](PERFORMANCE_BASELINE.md#phase-06-criterion-16-closure).

## Regression matrix

| Platform and configuration | Result |
|---|---:|
| macOS ARM64 headless Debug | 53/53 |
| macOS ARM64 headless Release | 53/53 |
| macOS ARM64 headless RelWithDebInfo | 53/53 |
| macOS ARM64 headless ASan/UBSan | 53/53 |
| macOS ARM64 desktop Debug with Metal | 65/65 |
| macOS ARM64 desktop Release with Metal | 65/65 |
| macOS ARM64 desktop ASan/UBSan with Metal | 65/65 |
| macOS Rosetta x64 headless Debug | 53/53 |
| Windows x64 build and Direct3D 12 hardware | NOT VERIFIED |

The 65-test desktop suite includes eleven native Metal tests. The 129-vertex compute fixture reported maximum absolute coordinate errors of **2.37098e-6** for the production combined path, **2.77928e-6** for standalone skinning with FFD, **8.17435e-7** for standalone bilinear warp and **1.40962e-6** for standalone cubic warp. The production acceptance limit for this fixture was **2e-5**. The test verifies unchanged UVs, tint and unrelated vertices. ASan used default checks and UBSan used halt-on-error. Pinned prebuilt third-party binaries are outside project sanitizer instrumentation. An intermediate desktop sanitizer run exposed a device-rejection callback ordering timeout. Failure now takes precedence when Dawn raises both rejection and loss during initialization. Windows x64 compilation and Direct3D 12 execution remain NOT VERIFIED.

## Nonlinear closeout evidence

The [nonlinear Metal replay](../../build/phase06/closeout-final/nonlinear-viewport.mp4) uses the Beacon fixture with weighted skinning, FFD, nested bilinear/cubic warp and a reflected, sheared affine stage. The replay uses native test captures of vertex and edge previews, cancellation, commit, undo and redo, warp control editing, and Auto Key. The [cancelled vertex gesture](../../build/phase06/closeout-final/release-frames/01-vertex-2b-cancel.png) and [edge preview](../../build/phase06/closeout-final/release-frames/02-edge-2-preview.png) are also available as stills. A headless test separately compares pre-commit and post-commit geometry to 1e-10 in double precision. The native smoke compares CPU picking vertices after preview and commit to 1e-4 in float precision.

## Direct editing evidence

The [native viewport gesture replay](../../build/phase06/direct/viewport-edit-replay.mp4) is assembled from captured frames during the automated interaction test. It shows vertex and edge selection, drag previews, commit, undo and redo, followed by warp point editing and the posed result after a direct FFD Auto Key edit. Use `--gpu-mesh-smoke --capture-weight-editor /absolute/path/weight.png` with the Beacon deformation demo to generate the numbered viewport captures beside the weight image. The linked-mesh replay is a sequence of actual native captures with pauses added between snapshots.

## Performance and demo

The [performance baseline](PERFORMANCE_BASELINE.md#phase-06-production-viewport-compute) separates standalone CPU, CPU-forced viewport, production compute, and Metal render-pass measurements. GPU execution uses a separate timestamp pair and typical timer quantization is approximately 0.0655 ms. At 1,000 characters the final GPU run measured 8.1705 ms callback, 0.0655 ms compute and 0.9830 ms render medians. The forced CPU run measured 8.1290 ms callback. The headless cache benchmark recomputed zero meshes for unchanged inputs and one mesh for one changed pose out of 1,000.

The original deformation demo generator saved and reopened [DynaMo Deformation](../../build/phase06/composite-demo.tdrsTs/deformation/DynaMo%20Deformation.dynamo). It samples different times on Beacon, Ember, Twilight and Surveyor and checks each mesh changes. It also attempts to remove an FFD-bound vertex and verifies an atomic rejection. Native captures are available for [Beacon](../../build/phase06/composite-demo.tdrsTs/Beacon.png), [Ember](../../build/phase06/composite-demo.tdrsTs/Ember.png), [Twilight](../../build/phase06/composite-demo.tdrsTs/Twilight.png) and [Surveyor](../../build/phase06/composite-demo.tdrsTs/Surveyor.png).
The [four-character montage](../../build/phase06/composite-demo.tdrsTs/Four-character-deformation.png) and [four-second playback sequence](../../build/phase06/composite-demo.tdrsTs/Torso%20Bend.mp4) show the shared clip at staggered times. The sequence was assembled from native Metal captures at explicit clip ticks. The [weight-paint preview](../../build/phase06/composite-demo.tdrsTs/Weight%20Brush.png) was captured during the desktop smoke, before the stroke was canceled.
The closeout smoke captured the [main viewport heatmap](../../build/phase06/closeout/Weight%20Brush-viewport.png) with staged weights before Escape. The same action also captured the [brush dialog](../../build/phase06/closeout/Weight%20Brush.png). The debug test measures input delivery through prepared viewport geometry at 0.119/0.129/0.153 ms median/P95/P99 for production and 0.119/0.125/0.132 ms for forced CPU. This historical brush run timed geometry preparation. The follow-up separately measured Metal drawable intervals.

The [updated portable project](../../build/phase06/sparse/demo.alovWf/deformation/DynaMo%20Deformation.dynamo) shares the Torso Bend clip across all characters and overrides sparse torso weights for [Ember](../../build/phase06/sparse/demo.alovWf/Ember.png), [Twilight](../../build/phase06/sparse/demo.alovWf/Twilight.png) and [Surveyor](../../build/phase06/sparse/demo.alovWf/Surveyor.png). [Beacon](../../build/phase06/sparse/demo.alovWf/Beacon.png) uses the inherited weights. Captures sample the same clip tick. Clearing weights in a separate Save As copy changed exactly the [three overridden character meshes](../../build/phase06/sparse/same-tick-weights.json). Compare [Ember with inherited weights](../../build/phase06/sparse/demo.alovWf/Ember-inherited.png) with the weighted capture.

The earlier external Make Unique check uses the [native verification driver](../../build/phase06/final/check_external.cpp) against the relocated v5 demo. It compares posed coordinates before and after remapping and validates all materialized asset references after reopening.

## Reproduction

Use the [existing test matrix commands](PHASE_05_VERIFICATION.md#reproduction), with desktop GPU tests enabled. The final desktop sanitizer run used `build/phase03/editor-asan`. Production checkpoint logs are under `build/phase06/final/*.log`. Closeout regression logs are under `build/phase06/closeout/final-*.log`. The character weight follow-up is under `build/phase06/sparse/*.log`. The direct viewport regression logs are under `build/phase06/direct/acceptance-*.log`. Nonlinear closeout logs are under `build/phase06/closeout-final/final-*.log`. Criterion 16 closeout logs are under `build/phase06/criterion16/final-*.log`.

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
cmake --preset mac-arm64-release -DFOUNDATION_BENCHMARKS=ON
cmake --build --preset mac-arm64-release
mkdir -p build/phase06/production/final
fixture="$(mktemp -d "$PWD/build/phase06/rigged-demo.XXXXXX")"
python3 -B scripts/create_deformation_demo.py build/mac-arm64-release/foundation_headless "$fixture"
project="$fixture/deformation/DynaMo Deformation.dynamo"
editor=build/mac-arm64-editor-release/editor/foundation_editor.app/Contents/MacOS/foundation_editor
"$editor" --project "$project" --character Beacon --clip 'Torso Bend' --tick 24000 --capture "$fixture/Beacon.png"
for n in 1 10 100 1000; do
  "$editor" --project "$project" --character Beacon --clip 'Torso Bend' --benchmark-animation "$n"
  "$editor" --project "$project" --character Beacon --clip 'Torso Bend' --benchmark-animation "$n" --cpu-deformation
done
bench=build/mac-arm64-release/benchmarks/foundation_benchmarks
"$bench" --benchmark_filter='^BM_Mesh(Skin|Warp|Ownership)/' --benchmark_min_time=0.015s \
  --benchmark_repetitions=20 --benchmark_out=build/phase06/continuation-bench.json
for n in 1 10 100 1000; do
  for mode in 0 1; do
    /usr/bin/time -l "$bench" --benchmark_filter="^BM_MeshOwnership/$n/$mode$" --benchmark_min_time=1x
  done
done
"$bench" --benchmark_filter='^BM_MeshCache/' --benchmark_min_time=0.02s \
  --benchmark_repetitions=20 --benchmark_out=build/phase06/production/final/invalidation.json
ctest --preset mac-arm64-debug -R 'Rig.Ordered(ConstraintsSkipUntouchedBranches|WritersStopPropagation)' -V
ctest --preset mac-arm64-editor-debug -R 'CharacterWeights|editor.gpu-(mesh-smoke|deformation)' -V
DYNAMO_METAL_PRESENTATION_TIMING=1 "$editor" --project "$project" --character Beacon --clip 'Torso Bend' --benchmark-animation 1
nonlinear="$(mktemp -d "$PWD/build/phase06/nonlinear.XXXXXX")"
python3 -B scripts/create_deformation_demo.py build/mac-arm64-release/foundation_headless "$nonlinear" --nonlinear-closeout
"$editor" --project "$nonlinear/deformation/DynaMo Deformation.dynamo" --character Beacon --gpu-mesh-smoke --capture-weight-editor "$nonlinear/weight.png"
"$bench" --benchmark_filter='^BM_RigDependencies/32/' --benchmark_min_time=0.015s --benchmark_repetitions=40
dense="$(mktemp -d "$PWD/build/phase06/dense.XXXXXX")"
python3 -B scripts/create_deformation_demo.py build/mac-arm64-release/foundation_headless "$dense" --dense-mesh --nonlinear-closeout
"$editor" --project "$dense/deformation/DynaMo Deformation.dynamo" --character Beacon --gpu-direct-mesh-smoke
"$editor" --project "$dense/deformation/DynaMo Deformation.dynamo" --character Beacon --gpu-direct-mesh-smoke --cpu-deformation
"$editor" --project "$dense/deformation/DynaMo Deformation.dynamo" --character Beacon --clip 'Torso Bend' --benchmark-animation 100
"$editor" --project "$dense/deformation/DynaMo Deformation.dynamo" --character Beacon --clip 'Torso Bend' --benchmark-animation 100 --cpu-deformation
"$editor" --project "$project" --character Beacon --gpu-mesh-smoke --capture-weight-editor "$fixture/Weight Brush.png"
```

## Criterion 16 closeout files

- `engine/skeleton/skeleton.cpp` and `engine/skeleton/include/foundation/skeleton.hpp` compile and run ordered pose versions and expose reuse diagnostics.
- `tests/rig_tests.cpp` adds the same-root cascade and unchanged final writer regressions. `benchmarks/deformation_benchmarks.cpp` reports active and skipped FK versions and adds an idle comparison to the existing 32-pose fixture.

## Nonlinear closeout files

- `editor/viewport/viewport_deformation.cpp`, viewport and scene headers and implementations, and `editor/application/animation_panel.cpp` implement evaluated drag proposals, local inverse diagnostics, and the native capture checks.
- `engine/skeleton/skeleton.cpp` and its header implement reverse drive subscribers, root-component constraint scheduling, FK and stack caches, and per-stage traces.
- `tests/rig_format_tests.cpp` and `tests/rig_tests.cpp` cover nonlinear preview equivalence, seeded driven animation and independent constraint evaluation. `benchmarks/deformation_benchmarks.cpp` and `scripts/create_deformation_demo.py` define the benchmark and reflected native fixture.
- Root `AGENTS.md`, the compatibility matrix, roadmap, core API and deformation ADR record the default interaction and evaluator decisions.

## Direct viewport follow-up files

- `editor/viewport/viewport_deformation.cpp` owns deformation gestures, overlays, hit testing and native replay scenarios. `editor/viewport/viewport.cpp`, `viewport.hpp`, `viewport_scene.cpp` and `viewport_scene.hpp` connect the tool state and live evaluation. `editor/CMakeLists.txt` registers the implementation.
- `editor/application/animation_panel.cpp` and its header connect the native test to the existing Auto Key staging path. `editor/application/main.cpp` exposes focused smoke runs. `editor/application/mesh_editor.cpp` extends the existing character weight editor to pinned external sources.
- `engine/skeleton/skeleton.cpp` and `skeleton.hpp` add transient preview inputs and nested stage reuse. `tests/rig_format_tests.cpp` exercises weighted external sources and incremental evaluation. `tests/editor_mesh_smoke.cmake` and `scripts/create_deformation_demo.py` cover the external authoring workflow.

## Earlier follow-up files

- Character model, transaction and history accounting in `engine/scene/include/foundation/project.hpp` and `engine/scene/project.cpp`. JSON and format integration in `engine/scene/rig_json.cpp`, `engine/scene/project_format.cpp` and `docs/api/schemas/project-edit.schema.json`.
- Character resolution, per-pose sparse evaluation and full-evaluation diagnostics in `engine/skeleton/skeleton.cpp` and its public header. Headless and viewport sampling in `engine/platform/project_cli.cpp`, `editor/viewport/viewport_scene.cpp` and viewport headers.
- Embedded weight authoring and native smoke coverage in `editor/application/mesh_editor.cpp`. Drawable timings in `editor/viewport/surface_macos.mm`.
- Format and evaluator tests in `tests/rig_format_tests.cpp`, benchmarks in `benchmarks/deformation_benchmarks.cpp` and fixtures in `scripts/create_deformation_demo.py`.

## Changed areas

- Project definitions, authoritative transactions, versioned codecs, typed command schema and headless sampling under `engine/scene` and `engine/platform`.
- CPU mesh, skinning, paint, triangulation and warp under `engine/deformation`. Rig compilation, shared character setup and dependency evaluation under `engine/skeleton`.
- Shared animation metadata and current deformation channels under `engine/animation`. Mesh rendering, compute kernels and editor tooling under `engine/renderer` and `editor`.
- Numerical and transaction tests, native smoke tests, ownership benchmarks and original demo under `tests`, `benchmarks` and `scripts`.
- [ADR 0010](../decisions/0010-mesh-deformation.md), [deformation architecture](../architecture/DEFORMATION.md), [serialization](../architecture/SERIALIZATION.md), [core API](../api/CORE_API.md), [compatibility matrix](../design/INPUT_COMPATIBILITY.md) and [roadmap](ROADMAP.md).

Phase 06 acceptance applies to the verified macOS scope. Historical reference editor interaction parity, Windows x64, Direct3D 12 and physical panel scanout remain NOT VERIFIED. In particular, the renderer currently keeps CPU geometry for synchronous editor picking and fallback, so the existing production timing does not demonstrate a GPU-only deformation pipeline. Windows x64 and native Direct3D 12 require an actual Windows toolchain and hardware session. Phase 07 requires explicit approval after Phase 06 acceptance.
