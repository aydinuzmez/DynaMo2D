# Testing guide

CTest exercises the native lifecycle, duplicate starts, shutdown and restart, log sink failures, platform and build metadata, and the monotonic stopwatch. Headless process checks verify lifecycle output, version-only mode and invalid arguments. The tests require neither Qt nor a GPU. The CI matrix covers headless and desktop compilation in Debug and Release on macOS ARM64 and Windows x64. Hosted CI uses its existing test filters and does not exercise native presentation. See [GitHub's hosted runner reference](https://docs.github.com/en/actions/reference/runners/github-hosted-runners).

## Local-first verification and Foundation CI

On an eligible Mac, start with an affected-target build and focused macOS ARM64 background tests. Use the matrix-equivalent profiles on the final candidate as applicable. Foundation covers Editor Debug and Release and Headless Debug, Release and ASan/UBSan. Keep intermediate commits local and publish the completed checkpoint in one push when possible. When acceptance calls for native behavior, run the relevant fixture in an authorized graphical session and record its result separately.

Qualifying develop pushes run Windows Editor and Headless in Foundation and use local macOS verification for the checkpoint. Pull requests and tags run all four hosted jobs with the existing check names, test filters and configurations. Manual Foundation dispatch defaults to **All** and also offers **macOS** and **Windows**, each running Editor and Headless for the selected platform. A local result is evidence for the tested SHA. Hosted results still carry the repository's required check and release verification evidence. When an eligible Mac is unavailable, use hosted macOS for the applicable build and background checks and record any native verification still pending.

For the next three published checkpoints, use the existing private checkpoint ledger:

- Start the tally at checkpoint kickoff. Record the checkpoint ID and count each successful publication push to the target branch through checkpoint completion, including corrective pushes. Record the SHA of each push.
- Record the Foundation run and attempt for each observed SHA. For each macOS job, record its queue time as job start minus run creation for the first attempt. For a rerun, use the attempt start if available and label it separately. Record queued, cancelled before runner assignment, or no run when there is no measurable start. Preserve retries and the original result.
- Record local test configuration, counts and wall time separately if measured. After checkpoint three, compare the collected push counts and macOS queue times before proposing any CI trigger change.

## macOS ARM64 test profiles

Use the background preset for routine local development. Configure once per build
type with the pinned dependencies and enable GPU tests to register the windowless
Metal deformation test alongside the native GPU fixtures.

```sh
cmake --preset mac-arm64-editor-debug -DFOUNDATION_GPU_TESTS=ON
cmake --build --preset mac-arm64-editor-debug
ctest --preset mac-arm64-editor-debug-background
```

| Configuration | Background | Native GUI, opt in | Full verification, opt in |
| --- | --- | --- | --- |
| Debug | `mac-arm64-editor-debug-background` | `mac-arm64-editor-debug-native` | `mac-arm64-editor-debug` |
| Release | `mac-arm64-editor-release-background` | `mac-arm64-editor-release-native` | `mac-arm64-editor-release` |
| ASan/UBSan | `mac-arm64-editor-sanitizers-background` | `mac-arm64-editor-sanitizers-native` | `mac-arm64-editor-sanitizers` |

Use each full verification name as the configure and build preset as well. The
existing `mac-arm64-sanitizers` preset still builds and tests the headless
configuration. With GPU tests, the project format, the CLI and Python 3
available, the macOS desktop profile registers 84 entries. Background runs 63 headless
entries and `editor.gpu-deformation`. The latter runs GPU compute and readback
without Qt or a presentation surface.

The 20 native entries are `editor.workspaces`, `editor.constraint-authoring`,
`editor.attachment-authoring`, `editor.input`, and the `editor.gpu-` entries with
suffixes `smoke`, `failure-smoke`, `loss-smoke`, `pixel-smoke`,
`pixel-hidden-smoke`, `edit-smoke`, `input-smoke`, `outline-smoke`,
`rig-smoke`, `mesh-smoke`, `first-frame-recovery`, `viewport-topology`, `workspace-restart`,
`mode-integration`, `animation-smoke` and `shared-rig-smoke`. Even the hidden
pixel fixture exercises native exposure behavior. Run native and full profiles
only in a deliberately available graphical session. To inspect any profile
without running it, append `--show-only=json-v1`.

Foundation CI retains its existing configuration and test filters. Full native
CI would need an isolated graphical session with a working Metal surface and
the permissions needed by any Quartz input fixtures. Windowless GPU tests do
not exercise native presentation, exposure or keyboard focus.

To exercise controlled first-frame exposure loss on Metal in an authorized
graphical session, run:

```sh
QT_MESSAGE_PATTERN='[%{time process}] %{message}' \
  ctest --preset mac-arm64-editor-sanitizers-native -R '^editor[.]gpu-first-frame-recovery$' -V
```

The fixture hides the host or embedded viewport container after the first
renderer wait. It verifies that a skipped retry is followed by resumed
presentation and framebuffer readback after restoration. For passive startup
diagnostics on the ordinary mesh smoke, set both `DYNAMO_TRACE_CAPTURE=1` and
`DYNAMO_TRACE_FIRST_FRAME=1`.

## GPU smoke test

Run the desktop bundle with `--gpu-smoke` in a logged-in graphical session. A passing run logs adapter information, presentation before and after resizing, presentation after minimizing and restoring, and clean shutdown. Use `--gpu-failure-smoke` to exercise device rejection without a software fallback. The visible frame is a turquoise triangle over a solid dark clear color. A window capture is needed to confirm the visible triangle. To simulate 1× scaling on the 2× Retina test Mac, prefix the command with `QT_SCALE_FACTOR=0.5`. Use a physical Windows test machine for Direct3D 12 validation.

For CTest in a logged-in graphical session, opt in explicitly.

```sh
cmake --preset mac-arm64-editor-debug -DFOUNDATION_GPU_TESTS=ON
cmake --build --preset mac-arm64-editor-debug
ctest --preset mac-arm64-editor-debug -L gpu -V
```

## Benchmark harness

```sh
cmake --preset mac-arm64-release -DFOUNDATION_BENCHMARKS=ON
cmake --build --preset mac-arm64-release
build/mac-arm64-release/benchmarks/foundation_benchmarks --benchmark_min_time=0.01s
```

The harness measures stopwatch reads and engine start and stop. See the [performance baseline](PERFORMANCE_BASELINE.md) for measurement commands and limits.

## Phase 02 regression

The headless suite covers reflected and sheared matrices, randomized affine round trips, identity, cycle checks, transform invalidation, optimistic revisions, grouped rollback, undo and redo, committed events, asset references, deterministic serialization and the CLI. Run the full Debug, Release, RelWithDebInfo and ASan/UBSan presets. The canonical editor presets can register the same headless tests plus the opt-in GPU smoke checks.

## Phase 03 graphics verification

Configure the desktop preset with `-DFOUNDATION_GPU_TESTS=ON`. In a graphical session, `ctest --preset mac-arm64-editor-release -L gpu -V` runs presentation/resize/restore, device-request rejection, forced device loss and recovery, pixel-level blend reference, and transform preview/commit/undo/redo with PNG checks. The regular headless suite includes camera, geometry, picking, blending reference and topology tests.

To reproduce the desktop sanitizer run using cached vcpkg libraries:

```sh
cmake --preset mac-arm64-editor-debug -B build/phase03/editor-asan \
  -DFOUNDATION_SANITIZERS=ON -DFOUNDATION_GPU_TESTS=ON \
  -DVCPKG_INSTALLED_DIR="$PWD/build/mac-arm64-editor-debug/vcpkg_installed"
cmake --build build/phase03/editor-asan
ASAN_OPTIONS=detect_container_overflow=0 UBSAN_OPTIONS=halt_on_error=1 \
  ctest --test-dir build/phase03/editor-asan --output-on-failure
```

Unmodified headless ASan/UBSan remains enabled. The mixed-instrumentation desktop build reports a libc++ container annotation error at Dawn's copy of a valid index-vector byte span with full container checks. The desktop run above disables only that check while retaining the other address and undefined behavior checks. Rebuilding all graphics dependencies with matching sanitizer instrumentation remains outstanding. [Clang AddressSanitizer documentation](https://clang.llvm.org/docs/AddressSanitizer.html#container-overflow-detection)

## Phase 04 rig verification

The rig GPU test generates Beacon using the standard-library Python fixture script and invokes the native editor. It is registered when GPU tests, headless format support and Python 3 are available. The current editor uses a distinct typed upload index to prevent Dawn's standard-library template instantiations from being shared with the instrumented buffer path. Run Phase 04 desktop ASan/UBSan with default ASan checks enabled. The earlier Phase 03 invocation that disabled container-overflow detection is historical.
