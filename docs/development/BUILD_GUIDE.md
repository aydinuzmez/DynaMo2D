# Build guide

Use CMake 3.25 or newer, Ninja, Git, a C++23 compiler and the pinned vcpkg registry. macOS requires Apple Command Line Tools or Xcode. Cold desktop dependency builds also need pkg-config, GNU m4, GNU Autoconf, Automake, Autoconf Archive and GNU Libtool on PATH for the Qt dependency graph. On Windows use an x64 MSVC developer shell with the Windows SDK and Ninja on PATH.

From the repository root on macOS, bootstrap vcpkg and configure the headless preset.

```sh
git init .tools/vcpkg
git -C .tools/vcpkg fetch --depth=1 https://github.com/microsoft/vcpkg.git c3867e714dd3a51c272826eea77267876517ed99
git -C .tools/vcpkg checkout --detach FETCH_HEAD
export VCPKG_ROOT="$PWD/.tools/vcpkg"
"$VCPKG_ROOT/bootstrap-vcpkg.sh" -disableMetrics
cmake --preset mac-arm64-debug
cmake --build --preset mac-arm64-debug
ctest --preset mac-arm64-debug
build/mac-arm64-debug/foundation_headless
```

The registry commit is recorded in vcpkg.json and the CI checkout. Use `mac-x64` for Intel and `windows-x64` from an x64 developer shell with VCPKG_ROOT set. Each prefix offers `debug`, `release`, `relwithdebinfo`, `editor-debug`, and `editor-release`. macOS also offers a `sanitizers` preset. Configure, build, and test each preset under the same name.

The ARM64 editor presets apply the Qt ARM yield backport when using the pinned vcpkg toolchain. Apple Clang 21 rejects the unpatched Qt 6.10.2 header. CMake generates the patched port under the build directory from the pinned checkout. Remove the backport when moving to a Qt port with the upstream correction. [Qt change 725069](https://codereview.qt-project.org/c/qt/qtbase/+/725069)

For example, configure the canonical ARM64 editor with the native Metal tests enabled. Run these tests in a logged-in macOS graphical session.

```sh
cmake --preset mac-arm64-editor-debug -DFOUNDATION_GPU_TESTS=ON
cmake --build --preset mac-arm64-editor-debug
ctest --preset mac-arm64-editor-debug
open build/mac-arm64-editor-debug/editor/foundation_editor.app
build/mac-arm64-editor-debug/editor/foundation_editor.app/Contents/MacOS/foundation_editor --gpu-smoke
```

## Project-local tools used for verification

CMake and Ninja were installed under .tools using uv. A local pkgconf 2.5.1 build supplied pkg-config. Add their binaries to PATH before calling the presets.

```sh
uv venv --python 3.14 .tools/venv
uv pip install --python .tools/venv/bin/python cmake==4.2.3 ninja==1.13.0
mkdir -p .tools/pkgconf
curl -fsSL https://distfiles.ariadne.space/pkgconf/pkgconf-2.5.1.tar.xz |
  tar -xJ -C .tools/pkgconf --strip-components=1
(cd .tools/pkgconf && ./configure --prefix="$PWD/local" && make -j4 && make install)
ln -sf pkgconf .tools/pkgconf/local/bin/pkg-config
export PATH="$PWD/.tools/venv/bin:$PWD/.tools/pkgconf/local/bin:$PATH"
```

On this Mac the cold vcpkg desktop build also used local GNU Autoconf 2.72, Automake 1.17 and Autoconf Archive 2024.10.16. GNU m4 and GNU Libtool were already installed. The following prepares the tools without a system install.

```sh
tooling="$PWD/.tools/autotools"
mkdir -p "$tooling/src"
export PATH="$tooling/bin:$(brew --prefix m4)/bin:$PATH"
for package in autoconf-2.72 automake-1.17 autoconf-archive-2024.10.16; do
  component="${package%-*}"
  curl -fsSL "https://ftp.gnu.org/gnu/$component/$package.tar.xz" |
    tar -xJ -C "$tooling/src"
  (cd "$tooling/src/$package" && ./configure --prefix="$tooling" && make -j6 && make install) || break
done
ln -s "$(brew --prefix libtool)/bin/glibtoolize" "$tooling/bin/libtoolize"
export ACLOCAL_PATH="$PWD/.tools/pkgconf/local/share/aclocal:$(brew --prefix libtool)/share/aclocal"
```

### Verified upstream-package desktop build on ARM64

This path uses the same Qt and Dawn release versions with upstream packaging. The GoogleTest package comes from the manifest. This path was verified in Debug and Release on Apple Silicon. A cold vcpkg build needs space for the source archives, extracted trees, and both dependency configurations. Run the bootstrap above first.

```sh
"$VCPKG_ROOT/vcpkg" install --triplet=arm64-osx --x-feature=tests --x-feature=project-format \
  --x-install-root="$PWD/build/dependencies"
uv tool run --from aqtinstall==3.3.0 aqt install-qt mac desktop 6.10.2 clang_64 -O .tools/qt
mkdir -p .tools/dawn-release
curl -fsSL https://github.com/google/dawn/releases/download/v20260219.200501/Dawn-536c572abab2602db0b652eda401ebd01e046c11-macos-latest-Release.tar.gz |
  tar -xz -C .tools/dawn-release --strip-components=1
for config in Debug Release; do
  output="build/sdk-${config}"
  cmake -S . -B "$output" -G Ninja -DCMAKE_BUILD_TYPE="$config" -DFOUNDATION_EDITOR=ON \
    -DCMAKE_PREFIX_PATH="$PWD/.tools/qt/6.10.2/macos;$PWD/.tools/dawn-release;$PWD/build/dependencies/arm64-osx" &&
  cmake --build "$output" &&
  ctest --test-dir "$output" --output-on-failure &&
  "$output/editor/foundation_editor.app/Contents/MacOS/foundation_editor" --gpu-smoke || break
done
```

## Build switches

| Switch | Purpose |
| --- | --- |
| FOUNDATION_HEADLESS | Builds the headless host, enabled by default |
| FOUNDATION_TESTS | Builds GoogleTest and registers CTest checks, enabled by default |
| FOUNDATION_EDITOR | Builds Qt Widgets and Dawn |
| FOUNDATION_GPU_TESTS | Registers opt-in graphics smoke tests for a logged-in graphical session |
| FOUNDATION_BENCHMARKS | Builds the Google Benchmark harness |
| FOUNDATION_SANITIZERS | Adds ASan and UBSan under a supported GNU-style compiler |
| FOUNDATION_PYTHON | Resolves CPython development files and pybind11 for later binding work |
| FOUNDATION_MCP | Adds the MCP server to the headless host. Uses libpng for pictures. The editor always contains it |
| FOUNDATION_PROFILING | Resolves Tracy for future instrumentation |

## Phase 02 headless editing

The standard presets include the optional `foundation_format` target and nlohmann JSON 3.12.0#2. macOS cold vcpkg builds need pkg-config even when the editor is disabled. Use `-DFOUNDATION_PROJECT_FORMAT=OFF` to keep a standard-library-only build of `foundation_core` and the original headless lifecycle entry point.

```sh
cmake --preset mac-arm64-debug
cmake --build --preset mac-arm64-debug
ctest --preset mac-arm64-debug -R headless.project_workflow -V
```

The test creates a project, adds objects, edits a transform, reparents, undoes and redoes, reloads the file and validates it. It also checks that a failed edit leaves the saved file byte-for-byte intact.

For manual use, pick any project filename and run the headless binary with `new FILE [NAME]`, `inspect FILE`, or `validate FILE`. To edit, pipe a [JSON request](../api/schemas/project-edit.schema.json) to `edit FILE`. Copy the document ID and revision from `inspect` into the request. An edit invocation loads a session, executes all requested operations in order and saves only if all operations succeed. Use undo and redo inside the same invocation because history is session-local. Change one project file through one writer at a time.


## Windows x64

Run from an x64 Visual Studio Developer Command Prompt with MSVC, a Windows SDK, CMake, and Ninja. Local macOS builds used Apple Clang 21. The Windows candidate CI image supplies Visual Studio 2022. Test a compiler or SDK update before treating it as supported.

```bat
git init .tools\vcpkg
git -C .tools\vcpkg fetch --depth=1 https://github.com/microsoft/vcpkg.git c3867e714dd3a51c272826eea77267876517ed99
git -C .tools\vcpkg checkout --detach FETCH_HEAD
set "VCPKG_ROOT=%CD%\.tools\vcpkg"
call "%VCPKG_ROOT%\bootstrap-vcpkg.bat" -disableMetrics
cmake --preset windows-x64-debug
cmake --build --preset windows-x64-debug
ctest --preset windows-x64-debug --output-on-failure
cmake --preset windows-x64-editor-release
cmake --build --preset windows-x64-editor-release
ctest --preset windows-x64-editor-release --output-on-failure -LE gpu -E "editor[.](workspaces|constraint-authoring|attachment-authoring)"
```

Run native editor tests and Direct3D 12 smoke checks separately on an interactive Windows workstation. Windows x64 and Direct3D 12 remain NOT VERIFIED. The macOS preset matrix and native requirements are documented in the [testing guide](TESTING_GUIDE.md).
