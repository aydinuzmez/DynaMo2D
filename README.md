# DynaMo

![DynaMo application icon](assets/branding/web/dynamo-256.png)

DynaMo is an independent, native 2D skeletal animation editor in development. The project is preparing for an open-source release and is designed for a familiar Spine-compatible authoring workflow, shared character rigs, deformation and local AI-assisted editing.

## Available today

- Native Qt Widgets editor with a textured Dawn/WebGPU viewport and a Metal backend on macOS.
- C++23 core and headless project operations through an authoritative transactional command API with stable IDs, undo/redo and versioned project format v6.
- Bone rigs, IK and transform constraints, linked rig instances and character-specific overrides.
- Shared animation clips, timeline and curve editing, Auto Key, weighted meshes, FFD, nested warps, deformation stacks and driven parameters.
- A versioned DynaMo Default shortcut profile and customizable editor workspaces. DynaMo is independent of Esoteric Software. Exact Spine Editor 4.3.00 behavior remains unverified.

Phase 07 professional editor authoring is in progress. The macOS acceptance checkpoint is **13 PASS, 25 PARTIAL and 2 NOT VERIFIED**. The native desktop build and Metal are verified on macOS ARM64. Rosetta x64 headless Debug has been exercised. Windows x64 and Direct3D 12 remain unverified. [Development roadmap](docs/development/ROADMAP.md) · [Known limitations](docs/development/KNOWN_LIMITATIONS.md)

## Build and test

Install CMake, Ninja, Git, a supported C++23 toolchain and the pinned vcpkg checkout described in the build guide. From the repository root on macOS ARM64, with `VCPKG_ROOT` configured:

```sh
cmake --preset mac-arm64-debug
cmake --build --preset mac-arm64-debug
ctest --preset mac-arm64-debug --output-on-failure
```

Use the `mac-arm64-editor-release` preset to build the app. Native editor tests require a logged-in graphical session. [Build guide](docs/development/BUILD_GUIDE.md) · [Test guide](docs/development/TESTING_GUIDE.md) · [Architecture](docs/architecture/OVERVIEW.md)

## Planned

Embedded Python, external MCP, animation skills, camera and video tracking, Unity and Unreal runtimes, BAT/VAT export and distribution packaging are planned. The engine and editing API stay local-first and independent of the editor UI. [Roadmap](docs/development/ROADMAP.md)

## Contributions and licensing

Copyright © 2026 Aydin Uzmez. Project-owned code is licensed under Apache-2.0. External dependencies and branding assets have separate rights and notices. [Apache License 2.0](LICENSE) [Contributing](CONTRIBUTING.md) · [Third-party notices](THIRD_PARTY_NOTICES.md)
