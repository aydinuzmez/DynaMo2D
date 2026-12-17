# DynaMo Phase 04.1 verification

## Implementation

DynaMo now links independent character assets to reusable arbitrary skeletons. Characters can override bone setup and length, skin, region image and offset, and constraint mix and bend. A per-rig revision and commit notification identify changed roots. The cache shares compiled setup across equal configurations and retains immutable snapshots while poses use them. Dependency validation rejects breaking local changes atomically. Explicit external loading and pin refresh validate the referenced document and rig. Make Unique materializes a separate rig, preserves the effective appearance and remaps its persistent references without copying image files.

JSON v3 adds linked characters, rig stamps and rebased linked paths. Legacy v1 and v2 projects continue loading with the same identities. File writes use staged replacement. Cross-directory Save As preserves external references and opens a clean session for the relocated copy. The original project and dependency files remain intact.

See [the architecture and future track binding contract](../architecture/SHARED_RIG_ASSETS.md), [ADR 0007](../decisions/0007-shared-rig-assets.md), [Core API](../api/CORE_API.md) and [the machine-readable edit schema](../api/schemas/project-edit.schema.json).

## Verification matrix

| Configuration | Result |
| --- | --- |
| macOS ARM64 headless Debug, Release and RelWithDebInfo | 34/34 each |
| macOS ARM64 headless ASan/UBSan | 34/34 |
| macOS ARM64 desktop Debug and Release | 41/41 each, seven Metal tests |
| macOS ARM64 desktop ASan/UBSan | 41/41, seven Metal tests |
| macOS x64 headless Debug under Rosetta | 34/34 |
| Windows x64 and Direct3D 12 | Pending |

ASan used its default checks. UBSan set `halt_on_error=1`. The app and engine were instrumented. Pinned prebuilt dependencies such as Dawn were outside that instrumentation. An early GPU-device-rejection smoke run timed out on the desktop. Subsequent full Debug, Release and sanitizer suites passed. The new Metal smoke generates a linked project, opens its relocated copy and captures a character with embedded overrides and one with a pinned external rig. Core tests verify independent poses, shared ownership, cache invalidation, compatible and breaking updates, duplicate and unique rigs, undo/redo, external refresh, dependency failure, relocation and deterministic round trips. Version 1 and Phase 04 version 2 tests continue to run.

## Reproduce builds and tests

From the repository root with the pinned dependencies installed.

```sh
export VCPKG_ROOT="$PWD/.tools/vcpkg"
export PATH="$PWD/.tools/venv/bin:$PWD/.tools/pkgconf/local/bin:$PATH"
cmake --preset mac-arm64-release -DFOUNDATION_BENCHMARKS=ON
for preset in mac-arm64-debug mac-arm64-release mac-arm64-relwithdebinfo mac-arm64-sanitizers mac-x64-debug; do
  cmake --preset "$preset"
  cmake --build --preset "$preset"
  UBSAN_OPTIONS=halt_on_error=1 ctest --preset "$preset" --output-on-failure
done
for preset in mac-arm64-editor-debug mac-arm64-editor-release; do
  cmake --preset "$preset" -DFOUNDATION_GPU_TESTS=ON
  cmake --build --preset "$preset"
  ctest --preset "$preset" --output-on-failure
done
cmake --preset mac-arm64-editor-debug -B build/phase04_1/editor-asan \
  -DFOUNDATION_SANITIZERS=ON -DFOUNDATION_GPU_TESTS=ON
cmake --build build/phase04_1/editor-asan
UBSAN_OPTIONS=halt_on_error=1 ctest --test-dir build/phase04_1/editor-asan --output-on-failure
```

## Reproduce the demo

```sh
demo="$(mktemp -d "$PWD/build/shared-rig.XXXXXX")"
cli=build/mac-arm64-editor-debug/foundation_headless
app=build/mac-arm64-editor-debug/editor/foundation_editor.app/Contents/MacOS/foundation_editor
python3 -B scripts/create_shared_rig_demo.py "$cli" "$demo"
project="$demo/relocated/DynaMo Shared Rig.dynamo"
"$cli" validate "$project"
for name in Beacon Ember Twilight Surveyor "External Beacon" "Unique Surveyor"; do
  "$app" --project "$project" --character "$name" --capture "$demo/$name.png"
done
```

The desktop Rig menu contains Link Character, Preview Character, Show Rig Assets, Character Skin, bone translation and length, override reset, Refresh External Rig, Duplicate Rig and Make Character Rig Unique. Enable Pose Mode for temporary edits. The preview keeps each visited character's pose while its effective configuration stays compatible. The CLI `edit` uses the same commands. `refresh-rig PROJECT CHARACTER_ID` explicitly updates an external pin. `save-as PROJECT DESTINATION` creates a portable authoring copy.

## Reproduce performance measurements

```sh
bin=build/mac-arm64-release/benchmarks/foundation_benchmarks
"$bin" --benchmark_filter='^BM_Linked|^BM_RigPose/(FullFK|TwoBoneIK)/32$' \
  --benchmark_min_time=0.01s --benchmark_repetitions=20 \
  --benchmark_out=build/phase04_1/final-bench.json
"$bin" --benchmark_filter='^BM_RigPose/(FullFK|TwoBoneIK)/32$' \
  --benchmark_min_time=0.10s --benchmark_repetitions=20
for count in 1 1000; do
  /usr/bin/time -l "$bin" --benchmark_filter="^BM_LinkedInstances/Create/${count}\$" --benchmark_min_time=1x
done
```

The [performance baseline](PERFORMANCE_BASELINE.md#phase-041-linked-characters) gives hardware, 1/10/100/1,000-character results, percentiles, peak and incremental memory and the comparison with Phase 04.

## Files and limits

- Authoring, revisions, dependency validation and JSON in `engine/scene`. Runtime resolution and pose in `engine/skeleton`. CLI in `engine/platform`.
- Rig controls and linked viewport in `editor/application` and `editor/viewport`.
- Regression tests in `tests/rig_format_tests.cpp`, `tests/project_format_tests.cpp` and `tests/editor_shared_rig_smoke.cmake`.
- Original demo in `scripts/create_shared_rig_demo.py`. Release workloads in `benchmarks/shared_rig_benchmarks.cpp`.

The viewport previews one character at a time. Character image overrides use existing rig region identities. Full skin-set authoring for linked characters and project packaging remain future work. Save As preserves stable IDs and opens a new session, so its undo history starts empty. External pins use document revision and require an explicit refresh when it changes. The macOS implementation provides stable binding identities for Phase 05. Windows signoff remains outstanding.

## Phase 04.1 addendum — Centralized input

The packaged historical reference profile was generated in memory from the byte-for-byte reference file. The parser preserved all 394 unique actions across 15 categories, including alternate bindings, explicit empty bindings, unknown entries, case-sensitive characters, quoted punctuation and keypad chords. The complete [compatibility matrix](../design/INPUT_COMPATIBILITY.md) records 56 currently connected reference entries and their verification status. Additional DynaMo-specific menu actions have stable IDs and no new default key assignment.

The native editor routes shortcuts through the registry. Tests exercise action context and conflicts, repeat suppression, release and focus interruption, text and modal protection, parsing and profile round-trip. The Metal integration test dispatches actual Qt event objects through the editor, covering tool selection, both redo bindings, both deselect bindings, one selection group, momentary pan interruption, and short right click versus right drag. It does not inject real hardware events into reference editor.

The exact reference editor 4.3.00 build was absent from the local installation cache. The installed launcher reports 4.3.00, while its installed editor is 4.3.39-beta. Interaction implementation used the supplied binding file and official guides. Exact-version workflow comparison, hardware trackpad behavior and Windows input remain pending. Phase 05 was not started.

### Addendum build and regression results

| Configuration | Result |
| --- | --- |
| macOS ARM64 headless Debug, Release, RelWithDebInfo and ASan/UBSan | 34/34 each |
| macOS ARM64 desktop Debug and Release | 43/43 each |
| macOS ARM64 desktop ASan/UBSan | 43/43 |
| macOS x64 headless Debug under Rosetta | 34/34 |
| Windows x64 and Direct3D 12 | Pending |

One earlier Debug run of the existing Metal device-loss smoke timed out. The complete rerun passed. Desktop suites include the original rig and shared-rig Metal tests and the new input tests. Sanitizer settings retain the original coverage limits for prebuilt dependencies. Reuse the build and test commands above. To check only input or measure lookup on ARM64 Release:

```sh
ctest --preset mac-arm64-editor-debug -R 'editor\.(input|gpu-input-smoke)' --output-on-failure
build/mac-arm64-editor-release/editor/foundation_input_tests --measure-dispatch
app=build/mac-arm64-editor-release/editor/foundation_editor.app/Contents/MacOS/foundation_editor
"$app" --export-shortcuts "$PWD/build/phase04_1/shortcuts.json"
"$app" --shortcut-profile "${DYNAMO_PRIVATE_HOTKEY_FILE:?Set the path to your local historical settings copy}" \
  --export-shortcuts "$PWD/build/phase04_1/imported-shortcuts.json"
```

On the Apple M4 Pro, one million repeated Release lookups in a two-action fixture averaged 5.24 ns for a matching viewport chord, 2.73 ns for a miss and 1.52 ns for an excluded text context. This measures lookup only. Qt event delivery, action execution and render pacing were outside that measurement.

Implementation and tests are in `editor/input`, `editor/application`, `editor/viewport`, `tests/input_tests.cpp` and the editor CMake targets. [Input architecture and profile format](../architecture/EDITOR_INPUT.md) document the API and context precedence.

See the [consolidated Phase 04.1 acceptance audit](PHASE_04_1_ACCEPTANCE.md) for the final criterion-by-criterion results.
