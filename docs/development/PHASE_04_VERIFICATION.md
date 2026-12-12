# Phase 04 verification

## Implementation

The project registry and command journal now own skeletons, bones, slots, region attachments, skins and constraints. Typed commands use existing revision guards, commit notifications, rollback and undo/redo. Structural rig edits validate the staged registry before publication. Setup transforms use existing project affine data and hierarchy. `compile_rig` creates immutable runtime data. Independent `RigPose` instances evaluate FK, ordered IK and transform constraints, then produce attachment transforms and renderer inputs. The public core remains independent of Qt, Dawn, Python and MCP.

The viewport has native file commands, a rig hierarchy/inspector dock, setup and pose modes, bone selection and gizmos, skin selection, target controls and grouped setup commits. Version 2 persists typed data with stable IDs. Ordinary projects still write version 1. The [rig architecture index](../architecture/SKELETON_ARCHITECTURE.md), [API contract](../api/CORE_API.md), [command schema](../api/schemas/project-edit.schema.json) and [ADR 0006](../decisions/0006-rig-project-nodes.md) document the contract.

## Regression and sanitizers

| Configuration | Result |
| --- | --- |
| macOS ARM64 standalone core | Release archive built without project-format or desktop dependencies |
| macOS ARM64 headless Debug, Release and RelWithDebInfo | 32/32 each |
| macOS ARM64 headless ASan/UBSan | 32/32 |
| macOS ARM64 desktop Debug and Release | 38/38 each, six Metal tests |
| macOS ARM64 desktop ASan/UBSan | 38/38, six Metal tests |
| macOS x64 headless Debug under Rosetta | 32/32 |
| Windows x64 and Direct3D 12 | Verification outstanding |
| Hosted CI | Workflow checked locally with actionlint. Repository has no remote. |

The earlier ASan failure occurred across the prebuilt Dawn and instrumented desktop upload boundary. The index upload now uses its own C++ element type, keeping its annotated container instantiation separate from the dependency's. Desktop verification used default ASan options and halt-on-error UBSan. The pinned prebuilt dependency itself was outside sanitizer instrumentation.

The new rig smoke test exercised independent pose movement and reset, canceled target drag, skin switching, draw order, setup commits, undo/redo, failed-open preservation and safe save/reload. The existing renderer smoke also checked resize and restore, device rejection and recovery, pixel blending and viewport editing. Metal captures of Beacon, Ember and Twilight were visually inspected. The capture contains the viewport output with bone and target overlays. The native dialog paths were checked through application code and build coverage, and file operations through the smoke test.

## Reproduce on macOS ARM64

Run from the repository root with the pinned vcpkg checkout available.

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

cmake --preset mac-arm64-editor-debug -B build/phase04/editor-asan \
  -DFOUNDATION_SANITIZERS=ON -DFOUNDATION_GPU_TESTS=ON
cmake --build build/phase04/editor-asan
UBSAN_OPTIONS=halt_on_error=1 ctest --test-dir build/phase04/editor-asan --output-on-failure

demo="$(mktemp -d "$PWD/build/beacon.XXXXXX")"
headless=build/mac-arm64-release/foundation_headless
app=build/mac-arm64-editor-release/editor/foundation_editor.app/Contents/MacOS/foundation_editor
python3 scripts/create_rig_demo.py "$headless" "$demo"
"$headless" validate "$demo/Beacon.rig.json"
"$app" --project "$demo/Beacon.rig.json" --capture "$demo/beacon.png"
"$app" --project "$demo/Beacon.rig.json" --skin Ember --capture "$demo/beacon-ember.png"
"$app" --project "$demo/Beacon.rig.json" --benchmark-rig
```

## Files and remaining scope

- Core model and evaluation in `engine/scene` and `engine/skeleton`. Project encoding and command decoding in `engine/scene` and `engine/platform`.
- Native editor and upload boundary in `editor/application`, `editor/viewport` and `engine/renderer`.
- Beacon generator in `scripts/create_rig_demo.py`. Verification in `tests/rig_tests.cpp`, `tests/rig_format_tests.cpp` and `tests/editor_rig_smoke.cmake`. Benchmarks in `benchmarks/rig_benchmarks.cpp`. Build integration in CMake and `.github/workflows/foundation.yml`.

Full slot, region and skin authoring uses typed project commands. The native dock provides inspection, slot order and skin selection. Selected bone names appear in the status bar and hierarchy. Label placement on the canvas and non-uniform scale handles remain open. Save As keeps asset-backed projects in their current asset directory. See [solver configuration limits](../architecture/INVERSE_KINEMATICS.md) and the [performance baseline](PERFORMANCE_BASELINE.md).

The verified macOS core and editor can serve as the Phase 05 starting point. Cross-platform signoff still requires a Windows x64 build and D3D12 hardware run.
