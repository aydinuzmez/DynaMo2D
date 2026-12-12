# Project Engineering Rules


## Product Vision

Build a high-performance, AI-native 2D skeletal animation editor with feature parity with Spine, native Python scripting, MCP integration, and Unity and Unreal Engine runtimes.

## Architecture

- C++23 native core engine.
- Qt 6 desktop editor.
- GPU-accelerated rendering using Dawn/WebGPU.
- Native macOS and Windows support.
- API-first architecture.
- Shared command system for UI, Python and MCP.
- Keep the runtime independent from the editor and Qt.
- Support headless execution.

## Engineering Rules

- Do not use Electron or browser-based UI.
- Avoid unnecessary dependencies.
- Use RAII and modern C++ practices.
- Keep performance-critical code native.
- Maintain deterministic animation evaluation.
- Every editing operation must support undo and redo.
- Every major feature must include automated tests.
- Every performance claim must be benchmarked.
- Never introduce platform-specific code without abstraction.
- Never copy proprietary Spine source code or assets.

## Agent Workflow

- Read architecture documentation before implementation.
- Plan before modifying code.
- Implement one feature at a time.
- Build and run tests after every change.
- Fix compilation errors before continuing.
- Do not silently change architectural decisions.
- Document all public APIs.
- Report limitations and incomplete features.
- Never claim completion without verification.

## Permanent Input Architecture

DynaMo maintains an independent, centralized shortcut and input architecture. DynaMo Default is the authoritative default shortcut profile. Professional animation tools may be used as behavioral references. Existing verified keyboard and mouse interactions must remain stable unless an explicit owner-approved change is requested. All editor actions must integrate with the centralized ActionRegistry, ShortcutManager and InputRouter.

Extend that interaction model for DynaMo-specific features and keep normal mesh, weight, FFD, and warp authoring on the textured character in the main viewport. Use the authoritative Command API for persistent edits.

Record verified interaction behavior by version and platform. Treat installed beta builds as separate evidence. Claim historical Spine 4.3.00 parity only where verified, and verify Windows independently.

## Independent Implementation and Behavioral References

DynaMo is an independently developed 2D skeletal animation editor and runtime. Spine and other professional animation tools may inform user experience, animation workflows, shortcuts, mouse interactions, feature expectations, viewport behavior and usability.

Independently author or appropriately license all DynaMo source code, configuration, visual assets and branding. Keep proprietary source, protected artwork and proprietary reference files out of the project. Credit relevant workflow references without implying affiliation, endorsement or certified compatibility.

## Project Language Policy

English is the official language of DynaMo. All project-authored source code identifiers, comments, documentation, issues, pull requests, commit messages, roadmap entries, test reports, public-facing content, and default UI text must use English. Developer conversations may use other languages, but project deliverables must remain in English.
