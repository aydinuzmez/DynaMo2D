# Phase 05 verification and acceptance

The C++23 headless animation engine, JSON v4 adapter and Qt Animation dock are implemented. Clips share stable master rig and target IDs. Independent AnimationPlayback clocks and ordered layer sampling feed character-specific poses without persisting playback state. Animation authoring uses the existing journal. See [animation architecture](../architecture/ANIMATION_SYSTEM.md), [ADR 0009](../decisions/0009-animation-assets.md), [Core API](../api/CORE_API.md) and the [input compatibility matrix](../design/INPUT_COMPATIBILITY.md).

## Acceptance criteria

| # | Criterion | Status | Evidence and limits |
| --- | --- | --- | --- |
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
| 13 | Timeline and Dopesheet | PARTIAL | Scrubbing, key editing, snap, zoom, selection, batch retiming and clip/channel selection work. Filtered multi-track lanes use rig hierarchy labels. Cross-track selection and a collapsible hierarchy are open. |
| 14 | Graph Editor curve editing | PASS | Curves, value edits, handle visualization and handle dragging share the journal. Metal smoke verifies handle dragging and undo. Advanced graph tools remain open. |
| 15 | Applicable professional shortcuts | PARTIAL | Animation actions are registered centrally. The Metal test covers r, R and Key Edited. Key Active, Key Selected and Key Shown apply to existing channels. Exact reference editor behavior and native handling of reserved shortcuts remain unverified. |
| 16 | Authoritative Command API | PASS | Persistent changes use project commands. Rig setup and clip data remain separate. |
| 17 | Programmatic animation inspection | PASS | Native APIs expose clips, tracks, markers, curves and arbitrary pose samples. The CLI reports sampled world transforms. Higher-level trajectory and velocity reports can build on these samples. |
| 18 | Serialization and migration | PASS | v4 round-trip and portable Save As verified. Legacy v1–v3 regression tests pass. |
| 19 | Shared Rig regression | PASS | Existing shared-rig unit and Metal smoke tests are included in the verification matrix. |
| 20 | Regression and sanitizer verification | PASS | See the matrix below. Windows is tracked separately. |
| 21 | Performance benchmarks | PARTIAL | Headless compile, lookup, seek, evaluation, mixing, batch edit, serialization and RSS measured. Headless IK playback and Qt Dopesheet raster timing are recorded separately. Production GPU playback profiling and shared versus duplicated clip memory comparison remain open. |
| 22 | Original demonstration animations | PASS | The Beacon generator produces Idle, Locomotion and Signal. Metal captures verify the four linked appearances, attachment switching, a crossfade sample and bone ghost overlays. |
| 23 | Platform and feature limitations documented | PASS | Windows x64 and Direct3D 12 remain unverified. No claim of full reference editor parity or complete Phase 05 acceptance. |

## Build and regression evidence

| Configuration | Result |
| --- | --- |
| macOS ARM64 headless Debug, Release and RelWithDebInfo | 41/41 each |
| macOS ARM64 headless ASan/UBSan | 41/41 |
| macOS ARM64 desktop Debug and Release | 51/51 each |
| macOS ARM64 desktop ASan/UBSan | 51/51 |
| macOS x64 headless Debug under Rosetta | 41/41 |
| Windows x64 and Direct3D 12 | NOT VERIFIED |

Nine Metal tests cover previous rendering and rig workflows plus animation timeline, graph editing, filtering and key dispatch. One existing device-rejection smoke timed out on an intermediate Release run. The release rerun passed. ASan used its default checks and UBSan used halt-on-error. Pinned prebuilt dependencies are outside sanitizer instrumentation.

## Reproduction

From the repository root, with the pinned dependency checkout available:

```sh
export VCPKG_ROOT="$PWD/.tools/vcpkg"
export PATH="$PWD/.tools/venv/bin:$PWD/.tools/pkgconf/local/bin:$PATH"
cmake --preset mac-arm64-release -DFOUNDATION_BENCHMARKS=ON
for p in mac-arm64-debug mac-arm64-release mac-arm64-relwithdebinfo mac-arm64-sanitizers mac-x64-debug; do
  cmake --preset "$p"
  cmake --build --preset "$p"
  UBSAN_OPTIONS=halt_on_error=1 ctest --preset "$p" --output-on-failure
done
for p in mac-arm64-editor-debug mac-arm64-editor-release; do
  cmake --preset "$p" -DFOUNDATION_GPU_TESTS=ON
  cmake --build --preset "$p"
  ctest --preset "$p" --output-on-failure
done
cmake --preset mac-arm64-editor-debug -B build/phase05/editor-asan \
  -DFOUNDATION_SANITIZERS=ON -DFOUNDATION_GPU_TESTS=ON
cmake --build build/phase05/editor-asan
UBSAN_OPTIONS=halt_on_error=1 ctest --test-dir build/phase05/editor-asan --output-on-failure
```

```sh
demo="$(mktemp -d "$PWD/build/animation-demo.XXXXXX")"
cli=build/mac-arm64-release/foundation_headless
app=build/mac-arm64-editor-release/editor/foundation_editor.app/Contents/MacOS/foundation_editor
python3 -B scripts/create_animation_demo.py "$cli" "$demo"
project="$demo/relocated/DynaMo Animation.dynamo"
"$cli" validate "$project"
"$cli" inspect "$project"
for character in Beacon Ember Twilight Surveyor; do
  "$app" --project "$project" --character "$character" --clip Locomotion --tick 12000 \
    --capture "$demo/$character.png"
done
"$app" --project "$project" --character Surveyor --clip Signal --tick 34000 \
  --mix-clip Locomotion 0.30 --ghost --capture "$demo/Transition.png"
```

Use the clip and optional character IDs from inspect for `foundation_headless sample-animation PROJECT CLIP_ID TICK [CHARACTER_ID]`.

```sh
bench=build/mac-arm64-release/benchmarks/foundation_benchmarks
"$bench" --benchmark_filter='^BM_Animation' --benchmark_min_time=0.01s \
  --benchmark_repetitions=20 --benchmark_out=build/phase05/acceptance-bench.json
for count in 1 1000; do
  /usr/bin/time -l "$bench" --benchmark_filter="^BM_AnimationInstances/Sequential/${count}/120\$" \
    --benchmark_min_time=1x
done
```

## Changed areas and readiness

- Animation definitions, command journal and JSON in engine/scene. Compile, clock, interpolation and mixing in engine/animation. Transient pose application in engine/skeleton.
- Headless sampling in engine/platform. Authoring, playback and graph interaction in editor/application and editor/viewport.
- Demo generator in scripts/create_animation_demo.py. Core and format tests in tests/animation_tests.cpp and tests/rig_format_tests.cpp. Metal editor scenario in tests/editor_animation_smoke.cmake. Benchmarks in benchmarks/animation_benchmarks.cpp.
- Architecture, serialized schema, shortcut matrix, benchmark baseline and the roadmap have been updated.

The macOS runtime is suitable for building on stable animation and rig binding. The attached demo provides independent exported views of each linked character. Simultaneous playback of all four characters is not presented by this dock. The remaining editor and measurement items prevent full Phase 05 acceptance. Phase 06 has not begun.

## Captures and performance

The relocated [DynaMo animation project](../../build/phase05/acceptance-demo.unhHFQ/relocated/DynaMo%20Animation.dynamo) reopened with zero missing assets. The four Locomotion captures are [Beacon](../../build/phase05/acceptance-demo.unhHFQ/Beacon.png), [Ember](../../build/phase05/acceptance-demo.unhHFQ/Ember.png), [Twilight](../../build/phase05/acceptance-demo.unhHFQ/Twilight.png) and [Surveyor](../../build/phase05/acceptance-demo.unhHFQ/Surveyor.png). The [transition capture](../../build/phase05/acceptance-demo.unhHFQ/Transition.png) shows Surveyor with a two-clip blend and bone ghost overlays. The saved project and two independent equal-time CLI samples matched byte for byte in their respective comparisons.

[Phase 05 benchmarks](PERFORMANCE_BASELINE.md#phase-05-animation) report CPU percentiles and RSS for the headless fixtures. To reproduce separate Qt Dopesheet raster timings run the Release editor with `--measure-timeline`.

The [Phase 05.1 consolidated verification](PHASE_05_1_VERIFICATION.md) reassesses each acceptance criterion with the new Dopesheet and Metal evidence. This document retains the original Phase 05 results.
