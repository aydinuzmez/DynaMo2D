# Testing guide

CTest exercises the native lifecycle, duplicate starts, shutdown and restart, log sink failures, platform and build metadata, and the monotonic stopwatch. Headless process checks verify lifecycle output, version-only mode and invalid arguments. The tests require neither Qt nor a GPU. The CI matrix covers headless and desktop compilation in Debug and Release on macOS ARM64 and Windows x64. Its tests run without GUI mode. See [GitHub's hosted runner reference](https://docs.github.com/en/actions/reference/runners/github-hosted-runners).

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
