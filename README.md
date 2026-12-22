# DynaMo

<img src="assets/branding/web/dynamo-256.png" alt="DynaMo logo" width="96" height="96">

[![License: Apache-2.0](https://img.shields.io/badge/license-Apache--2.0-blue)](LICENSE)
![C++23](https://img.shields.io/badge/C%2B%2B-23-blue)
![Qt 6](https://img.shields.io/badge/Qt-6-green)
![WebGPU](https://img.shields.io/badge/renderer-WebGPU-teal)
![Development status: Active](https://img.shields.io/badge/development-active-orange)

DynaMo is an independent, open-source, AI-native 2D skeletal animation editor in active development. Its native desktop tools share a transactional editing API with the headless core. The same API is the foundation for planned scripting and AI integrations.

[Official website](https://aydinuzmez.github.io/DynaMo2D/) · [Interactive roadmap](https://aydinuzmez.github.io/DynaMo2D/roadmap/) · [GitHub Project](https://github.com/users/aydinuzmez/projects/3) · [Documentation](https://aydinuzmez.github.io/DynaMo2D/docs/) · [Contributing](CONTRIBUTING.md)

## Road to v1.0.0

**v1.0.0 targets the first stable macOS ARM64 release, with all 86 applicable Core professional 2D animation requirements.** Windows x64 desktop support targets v1.1.0. Windows builds and applicable hosted tests continue through v1.0 development. Verified Feature Coverage counts applicable Core requirements with complete implementation and verification evidence. The live dashboard reports the percentage, current engineering phase, historical phase completion and mandatory release gates. Build the desktop editor from source. Downloadable desktop binaries have yet to be published. [Live progress](https://aydinuzmez.github.io/DynaMo2D/#release-progress-title) · [Release readiness](https://aydinuzmez.github.io/DynaMo2D/roadmap/#release-overview) · [Build options](https://aydinuzmez.github.io/DynaMo2D/download/)

## Installation (macOS)

Downloadable desktop binaries are published on the [GitHub Releases](https://github.com/aydinuzmez/DynaMo2D/releases) page. The macOS build is an unsigned DMG.

1. Download `DynaMo-*.dmg` from the latest release.
2. Open the DMG and drag **DynaMo** into **Applications**.
3. On first launch macOS Gatekeeper may warn that the developer cannot be verified or that the app is damaged. To open:
   - **Right-click** the app → **Open** → **Open**, or
   - **System Settings → Privacy & Security → Open Anyway**, or
   - Run in Terminal: `xattr -cr /Applications/DynaMo.app`
4. Subsequent launches work normally.

Alternatively, install via Homebrew:

```bash
brew install --cask dynamo
```

Windows (v1.1) and Linux desktop targets are not available yet.

## What’s available

- **Rigging and skeletal animation** — bones, IK and transform constraints, shared character rigs, linked instances, character-specific overrides and shared animation clips.
- **Mesh and deformation** — weighted skinning and weight painting, free-form deformation (FFD), nested warps, non-destructive deformation stacks and driven parameters.
- **Native authoring** — a Qt 6 editor with a textured Dawn/WebGPU viewport, Rig, Mesh, Weights and Animate tabs with matching viewport tools, timeline and curve editing, Auto Key, configurable workspaces and DynaMo Default shortcuts. Frame Selection and horizontal viewport flip are verified on macOS ARM64 Release.
- **Headless core** — C++23 project operations with stable IDs, undo/redo and project format v6.

## In development

PRO-044 Stage 3A integrated soft-selection Translate passed on macOS ARM64 in Debug, Release and ASan/UBSan, with Metal presentation in both GPU and forced CPU deformation modes. Stage 3B adds verified Animate soft Rotate and Uniform Scale. Stage 4 verifies same-mesh Animate FFD pose paste and same-rig cross-clip deform key transfer on macOS ARM64. The evaluated foldover overlay passed on macOS ARM64. Integrated FFD Reset and continuous foldover playback passed on macOS ARM64 in Debug, Release and ASan/UBSan. The Beacon reference workflow passed on macOS ARM64 Release in both deformation modes.

Native macOS ARM64 verification covers integrated FFD translation and keying, including independent-process cold reopen. Criterion 17 remains Testing / PARTIAL.

Phase 07 focuses on professional editor workflows. Its macOS acceptance baseline is recorded in the [professional feature coverage](docs/development/PROFESSIONAL_FEATURE_COVERAGE.md). Shared rig and linked character authoring passed on macOS ARM64, including external override authoring, read-only linked clip preview and guarded refresh. Attachment hover and selection outlines passed all 12 task checks on macOS ARM64. Metal evidence covers alpha-aware region silhouettes and evaluated mesh boundaries during forward and reverse playback and timeline scrubbing. [Phase 07 verification](docs/development/PHASE_07_VERIFICATION.md) · [Attachment outlines issue](https://github.com/aydinuzmez/DynaMo2D/issues/220)

Native main-viewport topology editing is verified on macOS ARM64. The broader mesh acceptance remains Testing / PARTIAL while overlay and advanced UV workflows are open. [Main viewport mesh status](https://github.com/aydinuzmez/DynaMo2D/issues/194)

Weight binding and painting passed native macOS ARM64 acceptance, including exact Auto Weights, Reset to Inherited, locked strokes, rendered falloff feedback, and pinned-rig persistence. The selected-vertex normalization and pruning workflow also passed its macOS ARM64 checkpoint. Explicit weight copy between compatible mesh attachments passed native macOS ARM64 Release verification. Barycentric weight projection also passed on macOS ARM64 Release. Explicit coincident boundary welding also passed on macOS ARM64 Release. The broader professional weight painting criterion remains Testing / PARTIAL. [Professional weight painting status](https://github.com/aydinuzmez/DynaMo2D/issues/195)

The project Asset Browser imports project-local PNGs and supports replacing artwork while preserving attachment references. Verified on macOS ARM64 Release. [Asset workflow evidence](docs/development/PHASE_07_VERIFICATION.md#pro-059-png-import-and-replacement-acceptance)

Use **File → Preview Runtime Package** to inspect an exported JSON or binary rig, play its clips and diagnose missing atlas textures without opening the authoring project. Verified on macOS ARM64 Release. [Runtime preview evidence](docs/development/PHASE_07_VERIFICATION.md#pro-069-independent-runtime-preview)

The [Unity runtime package](docs/development/UNITY_RUNTIME.md) imports version-one JSON and binary rigs and plays textured regions. Verified with Unity 6000.3.23f1 on macOS ARM64 Metal.

## Planned

The independent v1.0 goal is comprehensive functional coverage of applicable stable professional 2D animation capabilities. DynaMo keeps its own architecture, visual identity and project format. [Professional feature audit](docs/development/PROFESSIONAL_FEATURE_COVERAGE.md)

Core v1.0 includes professional editor workflows, embedded Python, provider-agnostic MCP, basic extensible skills and a standard Unity skeletal runtime. Unreal integration targets v1.1. Post-v1.0 work includes motion tracking and retargeting, advanced scripting and skills, and BAT/VAT export. AI-Assisted 2.5D Rotation is research. [Interactive roadmap](https://aydinuzmez.github.io/DynaMo2D/roadmap/)

## Build and verification

Install CMake, Ninja, Git, a supported C++23 toolchain and the pinned vcpkg checkout. From the repository root on macOS ARM64, with `VCPKG_ROOT` configured:

```sh
cmake --preset mac-arm64-debug
cmake --build --preset mac-arm64-debug
ctest --preset mac-arm64-debug --output-on-failure
```

Use the `mac-arm64-editor-release` preset for the desktop build. Native editor tests require a logged-in graphical session. The desktop editor and Metal are verified on macOS ARM64. macOS x64 headless Debug was exercised through Rosetta. Windows x64 editor Debug and Release builds and hosted tests passed. **Direct3D 12 runtime remains unverified.** Exact historical reference editor behavior also remains unverified. [Build guide](docs/development/BUILD_GUIDE.md) · [Test guide](docs/development/TESTING_GUIDE.md) · [Known limitations](docs/development/KNOWN_LIMITATIONS.md)

## Contributing and licensing

Copyright © 2026 Aydin Uzmez. Project-owned code uses Apache-2.0. Dependencies and branding have separate terms. [Contributing](CONTRIBUTING.md) · [License](LICENSE) · [Third-party notices](THIRD_PARTY_NOTICES.md)
