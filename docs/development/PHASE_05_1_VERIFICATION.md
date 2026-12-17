# Phase 05.1 verification

Verified December 5, 2026 on macOS. Phase 05.1 has **14 PASS and 3 PARTIAL** criteria. The reassessment of Phase 05 has **21 PASS and 2 PARTIAL** criteria. The unfinished evidence concerns exhaustive animation-input verification and profiling granularity. Windows x64 and Direct3D 12 are **NOT VERIFIED**.

## Phase 05.1 acceptance

| # | Criterion | Status | Evidence |
|---|---|---|---|
| 1 | Multi-channel editing | PASS | Stable key IDs span channels. Marquee, modifier selection, grouped moves, and channel-aware copy, paste, duplication and deletion are operational. |
| 2 | Atomic undo/redo | PASS | One key batch per gesture, no revision during drag, full rollback on occupied time, one committed revision per edit, undo demonstrated. Command journal regression tests cover redo. |
| 3 | Collapsible Dopesheet hierarchy | PASS | Bones, slots, constraints and their channels are grouped by persistent ancestry. Groups can be opened or collapsed individually or in bulk. |
| 4 | Selection survives filtering | PASS | Selection belongs to the clip, survives hidden lanes and prunes deleted keys. Existing filter and new collapse cases exercise identity persistence. |
| 5 | Dopesheet and Graph synchronization | PASS | Both canvases receive the same stable key selection. The Graph displays the active channel while retaining shared selection across channels. |
| 6 | Implemented animation shortcuts verified | PARTIAL | Central dispatch verified for r/R, Key Edited and Escape in the desktop scenario. Full native modifier, tool and focus workflow coverage is incomplete. |
| 7 | Representative Metal profiling | PARTIAL | Native runs for 1, 10, 100 and 1,000 characters include asynchronous GPU timestamps, CPU stages, uploads and draw counts. Some requested independent timings, memory and physical refresh measurements are NOT VERIFIED. |
| 8 | Shared and duplicated clip memory | PARTIAL | Editable and compiled key payloads, estimated pose minimum, peak RSS, and timing are documented. Independent playback-clock allocation is NOT VERIFIED. |
| 9 | Channel extensibility audited | PASS | Stable targets, value types, ordering, binding, persistence, editing and UI implications are covered in the architecture audit. |
| 10 | Confirmed blockers addressed or documented | PASS | The audit identifies closed type and metadata assumptions before new structured values can ship. |
| 11 | Phase 06 scope | PASS | Meshes, warps, stack, rig controls, driven parameters and dependency scheduling are recorded as future work. |
| 12 | Phase 08 Python | PASS | Console, editor, history, echo, diagnostics and shared commands are recorded as future work. |
| 13 | Phase 09 external AI and MCP | PASS | Provider independence, authoritative commands and the approved skill model are recorded as future work. |
| 14 | Phase 09.1 tracking/retargeting | PASS | Integrated tracking and explicit approval before key creation are recorded as future work. |
| 15 | Phase 10 BAT/VAT | PASS | Runtime targets, GPU baking controls, benchmarks and export access are recorded as future work. |
| 16 | Regression and sanitizers | PASS | See the native macOS and Rosetta test matrix below. |
| 17 | Phase 06 scope boundary | PASS | Phase 06 was recorded in the roadmap. Implementation remains in Phase 05.1. |

## Original Phase 05 acceptance reassessed

| # | Criterion | Status | Evidence |
|---|---|---|---|
| 1 | Stable animation identities | PASS | Clip ObjectIds and clip-local key and event IDs are persisted. The watermark rejects retired key IDs after deletion or undo. |
| 2 | Deterministic headless evaluation | PASS | Repeated CLI samples matched byte for byte. Runtime tests exercise arbitrary-time sampling with independent pose inputs. |
| 3 | Atomic key editing and undo/redo | PASS | Batched key edits and invalid duplicate times are tested. Timeline releases commit one undoable operation. |
| 4 | Stepped, linear and cubic Bézier curves | PASS | Headless tests cover endpoints, stepped holds and Bézier overshoot. |
| 5 | Existing rig property animation | PASS | Bone transforms, slot tint and alpha, attachments and draw order, plus IK mix, bend, target positions and transform constraint influences have typed channels. Advanced future property systems remain outside this implementation. |
| 6 | Setup and Animate separation | PASS | Animation viewport edits are transient or key the clip through the journal. Setup commit is rejected while an animation is active. |
| 7 | Shared animation across linked characters | PASS | Native test samples one compiled clip on distinct resolved characters. All four demo characters share the same clip binding. |
| 8 | Independent runtime playback instances | PASS | Tests verify independent clocks and poses. The dock previews one character at a time. |
| 9 | Character override semantics specified and tested | PASS | Setup-relative motion preserves different base positions and appearance. Incompatible unique rig IDs are rejected. |
| 10 | Playback, seeking and looping | PASS | Headless tests verify forward and reverse playback, loop boundaries and silent seeks. |
| 11 | Mixing implemented and tested | PASS | Headless tests exercise ordered additive and override layers. The editor has a timed two-clip crossfade. |
| 12 | Deterministic animation events | PASS | Forward and reverse order, loop-boundary deduplication, silent seek and bounded output are covered. |
| 13 | Timeline and Dopesheet | PASS | Functional parent/child collapse, visibility filters and stable cross-track selection and edits extend the original timeline. |
| 14 | Graph Editor curve editing | PASS | Curves, value edits, handle visualization and handle dragging share the journal. Metal smoke verifies handle dragging and undo. Advanced graph tools remain open. |
| 15 | Applicable professional shortcuts | PARTIAL | Existing DynaMo dispatch covers r, R, Key Edited and Escape. Exact reference editor behavior, native reserved shortcuts and exhaustive modifier and gesture parity remain unverified. |
| 16 | Authoritative Command API | PASS | Persistent changes use project commands. Rig setup and clip data remain separate. |
| 17 | Programmatic animation inspection | PASS | Native APIs expose clips, tracks, markers, curves and arbitrary pose samples. The CLI reports sampled world transforms. Higher-level trajectory and velocity reports can build on these samples. |
| 18 | Serialization and migration | PASS | v4 round-trip and portable Save As verified. Legacy v1–v3 regression tests pass. |
| 19 | Shared Rig regression | PASS | Existing shared-rig unit and Metal smoke tests are included in the verification matrix. |
| 20 | Regression and sanitizer verification | PASS | Final macOS and Rosetta results are listed below. Windows is assessed separately. |
| 21 | Performance benchmarks | PARTIAL | Representative native Metal and clip ownership benchmarks now exist. Isolated transfer and FK/constraint timings, playback-clock memory, desktop RSS and refresh cadence are not verified. |
| 22 | Original demonstration animations | PASS | The Beacon generator produces Idle, Locomotion and Signal. Metal captures verify the four linked appearances, attachment switching, a crossfade sample and bone ghost overlays. |
| 23 | Platform and feature limitations documented | PASS | Remaining measurement, shortcut and Windows limitations are identified below. |

## Regression matrix

| Platform | Configuration | Results |
|---|---|---:|
| macOS ARM64 | Headless Debug | 41/41 |
| macOS ARM64 | Headless Release | 41/41 |
| macOS ARM64 | Headless RelWithDebInfo | 41/41 |
| macOS ARM64 | Headless ASan/UBSan | 41/41 |
| macOS ARM64 | Desktop Debug, Metal | 51/51 |
| macOS ARM64 | Desktop Release, Metal | 51/51 |
| macOS ARM64 | Desktop ASan/UBSan, Metal | 51/51 |
| macOS Rosetta x64 | Headless Debug | 41/41 |
| Windows x64 / D3D12 | Build and hardware | NOT VERIFIED |

The desktop matrix includes nine native Metal integration tests, including the animation and shared-rig workflows. ASan used its standard checks and UBSan used halt-on-error. Pinned prebuilt dependencies are outside the project sanitizer instrumentation. New Dopesheet coverage checks marquee selection, synchronization, collapse, transient drag, Escape, atomic multi-track move, collision rollback, paste, delete and undo. Additive/subtractive gestures, duplicate via Dopesheet UI, and grouped desktop redo lack dedicated automated scenarios. The native duplicate-clip test verifies editing a duplicate leaves the source unchanged. Existing tests cover independent pose evaluation, save/load and v1–v3 migration, blend and events.

## Performance and evidence

The [performance baseline](PERFORMANCE_BASELINE.md#phase-051-animated-metal-playback) records all 1/10/100/1,000 runs, workload, measurement boundaries and unavailable metrics. At 1,000 characters, median callback time was 8.246 ms, P95 9.003 ms and P99 16.516 ms. The median GPU render pass was 0.852 ms. The ownership fixture measured 10,371,072 B shared versus 206,192,640 B duplicated peak process RSS. The archived Phase 05 timing used different workloads, so no before/after speedup is inferred.

The [relocated demo project](../../build/phase05/acceptance-demo.unhHFQ/relocated/DynaMo%20Animation.dynamo) and [ten-character Metal capture](../../build/phase05_1/playback-grid.png) are local generated artifacts. Existing linked character and transition captures are listed in the [Phase 05 report](PHASE_05_VERIFICATION.md#captures-and-performance). Benchmark and test logs are in `build/phase05_1`.

## Architecture and changed files

- `editor/application/animation_panel.cpp` adds grouped tracks, clip-stable key selection, transient preview, and authoritative multi-channel editing.
- `editor/application/main.cpp` and `editor/viewport/{viewport,viewport_scene}.{cpp,hpp}` expose and run the native workload. Renderer queue submission and animation mixer stage timings are optional instrumentation.
- `engine/animation/include/foundation/animation.hpp` and `engine/animation/animation.cpp` expose optional sample timing. `engine/renderer/scene_renderer.cpp` and `engine/renderer/scene_renderer.hpp` record host submission separately from GPU timestamps.
- `benchmarks/animation_benchmarks.cpp` and `tests/animation_tests.cpp` add ownership measurements and duplicate clip isolation coverage. The existing desktop animation self-test contains the multichannel scenario.
- The [channel readiness audit](../architecture/ANIMATION_CHANNEL_READINESS.md), [animation system](../architecture/ANIMATION_SYSTEM.md), [shortcut matrix](../design/INPUT_COMPATIBILITY.md), [performance baseline](PERFORMANCE_BASELINE.md) and [roadmap](ROADMAP.md) document current behavior and approved future work. The [Phase 05.1 specification](../phases/PHASE_05_1.md) is preserved.

## Reproduction

Run the [Phase 05 test commands](PHASE_05_VERIFICATION.md#reproduction) with the GPU tests enabled on both desktop builds and ASan/UBSan enabled for both sanitizer builds. The desktop sanitizer directory used for this run was `build/phase03/editor-asan`. Run the following from the repository root after building both ARM64 Release presets with benchmarks enabled for headless.

```sh
mkdir -p build/phase05_1
demo="$(mktemp -d "$PWD/build/animation-demo.XXXXXX")"
cli="$PWD/build/mac-arm64-release/foundation_headless"
python3 -B scripts/create_animation_demo.py "$cli" "$demo"
project="$demo/relocated/DynaMo Animation.dynamo"
editor="$PWD/build/mac-arm64-editor-release/editor/foundation_editor.app/Contents/MacOS/foundation_editor"
for n in 1 10 100 1000; do
  "$editor" --project "$project" --character Beacon --clip Signal \
    --mix-clip Locomotion 0.35 --benchmark-animation "$n" >"build/phase05_1/profile-$n.log" 2>&1
done
"$editor" --project "$project" --character Beacon --clip Signal \
  --mix-clip Locomotion 0.35 --benchmark-animation 10 \
  --capture "$PWD/build/phase05_1/playback-grid.png"
bench="$PWD/build/mac-arm64-release/benchmarks/foundation_benchmarks"
"$bench" --benchmark_filter='^BM_ClipOwnership/' --benchmark_min_time=0.01s \
  --benchmark_repetitions=10 --benchmark_out=build/phase05_1/ownership.json
for n in 1 10 100 1000; do
  for mode in Shared Duplicate; do
    /usr/bin/time -l "$bench" --benchmark_filter="^BM_ClipOwnership/${mode}Evaluate/${n}$" \
      --benchmark_min_time=1x >"build/phase05_1/memory-$mode-$n.log" 2>&1
  done
done
```

## Readiness

Deterministic shared clips, stable property binding, and atomic edits are suitable foundations for Phase 06 design. Structured values and property metadata need their own design before generalized deformation channels are added. The profiling gaps do not establish device-wide frame pacing, and reference editor and Windows verification remain limited. Phase 06 requires explicit approval.
