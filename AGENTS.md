# Project Engineering Rules


## Product Vision

Build a high-performance, AI-native 2D skeletal animation editor covering the Core professional animation requirements, native Python scripting, MCP integration, and Unity and Unreal Engine runtimes.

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
- Never copy proprietary third-party source code or assets.

## Agent Workflow

At the start of every new development session, read the [canonical project handoff](docs/development/PROJECT_HANDOFF.md) and reconcile it with GitHub and the local checkout. Update the handoff at every checkpoint, including failed, interrupted and blocked checkpoints. Preserve status and coverage until the applicable acceptance gates pass. Keep approved private checkpoint records in the private verification repository and keep sensitive evidence out of public files.

- Read architecture documentation before implementation.
- Plan before modifying code.
- Implement one feature at a time.
- Build and run the tests that cover a change after every change.
- Fix compilation errors before continuing.
- Do not silently change architectural decisions.
- Document all public APIs.
- Report limitations and incomplete features.
- Never claim completion without verification.

## Editor UI design

Editor appearance and surface placement are design decisions recorded before implementation. UI design (visual system, dock and panel layout, panel contents, component set) and UX (flows, keyboard and pointer paths, focus, accessibility, feedback) are separate roles; see [the agent workflow](docs/development/AGENT_WORKFLOW.md). The current action homes are inventoried in [the editor UI inventory](docs/design/UI_INVENTORY.md). Keep persistent controls in panels, object and gesture state in the viewport, and one-shot commands and preferences in menus. The active tab's tools live in the viewport tool panel, and display and camera controls live in the View button. Accepted designs live in `docs/design/`.

## Permanent Input Architecture

DynaMo maintains an independent, centralized shortcut and input architecture. DynaMo Default is the authoritative default shortcut profile. Professional animation tools may be used as behavioral references. Existing verified keyboard and mouse interactions must remain stable unless an explicit owner-approved change is requested. All editor actions must integrate with the centralized ActionRegistry, ShortcutManager and InputRouter.

Extend that interaction model for DynaMo-specific features and keep normal mesh, weight, FFD, and warp authoring on the textured character in the main viewport. Use the authoritative Command API for persistent edits.

Record verified interaction behavior by version and platform. Treat installed beta builds as separate evidence. Claim historical reference editor 4.3.00 parity only where verified, and verify Windows independently.

## Independent Implementation and Behavioral References

DynaMo is an independently developed 2D skeletal animation editor and runtime. Professional animation tools may inform user experience, animation workflows, shortcuts, mouse interactions, feature expectations, viewport behavior and usability.

Independently author or appropriately license all DynaMo source code, configuration, visual assets and branding. Keep proprietary source, protected artwork and proprietary reference files out of the project. Credit relevant workflow references without implying affiliation, endorsement or certified compatibility.

DynaMo is an independent, open-source professional editor. Use industry products as functional benchmarks and implement equivalent capabilities with DynaMo’s architecture and visual identity. Respect copyrights, trademarks, patents and third-party licenses. Keep proprietary source, shaders, runtime implementations, icons, assets and documentation out of DynaMo, and avoid implying partnership or endorsement. Assess third-party project and data interoperability separately for technical feasibility and licensing. Preserve factual benchmark references and configurable shortcuts.

## Project Language Policy

English is the official language of DynaMo. All project-authored source code identifiers, comments, documentation, issues, pull requests, commit messages, roadmap entries, test reports, public-facing content, and default UI text must use English. Developer conversations may use other languages, but project deliverables must remain in English.

## Development tracking

Before implementation, identify or create the corresponding GitHub issue, read its acceptance criteria, set the Project status to In Progress and identify the active subtask. If synchronization is unavailable, record the pending status and its cause in the task's local evidence.

During implementation, maintain progress, dependencies, defects, blockers and affected specifications. Keep the approved scope and record the reason and decision history for owner changes in the existing issues and acceptance criteria. Reconcile affected dependencies and add newly approved work to the roadmap.

Set the task status to Testing during verification. Record actual results, evidence and platform limitations. Update verification independently from workflow. Set Done only when the applicable completion criteria are satisfied. Link actual commits and pull requests, update affected documentation and retain open verification requirements.

### Release scope

Prioritize Core work until v1.0. Track comprehensive applicable stable professional feature coverage as a separate release gate. Preserve evidence on narrower historical milestones. Future and R&D work does not block release. Record and classify new ideas before implementation and obtain explicit owner approval to implement experimental technology. Keep scope, feature priority, target release and blocker metadata synchronized across GitHub Projects, the inventory, roadmap documentation and website progress. Preserve historical verification, keep deferred items discoverable, and mark work complete only when its acceptance evidence supports that status.

### Feature verification and release readiness

Before engineering work, identify the roadmap and feature requirement IDs. Preserve the authoritative Command API, implement only the approved scope and record direct acceptance evidence. Maintain requirement mappings and update implementation and verification independently. Synchronize the public progress and tracking data, preserve unresolved limitations and stop for owner review where required. Award feature coverage only after the complete applicable requirement passes. Use the separate release gate register for release readiness.

### Local test execution

Use local macOS ARM64 verification as the default when an eligible Mac is available. Keep intermediate commits local and group the reviewed changes into one publication push per completed checkpoint when possible. Follow all existing acceptance and release gates.

| When | Run |
|---|---|
| After each change | Build the affected targets, then run the background and native tests that cover the change |
| At the end of each work package, and before each publication push with code changes | The full background preset once on the final candidate SHA |
| Before each publication push with code changes | The full native Release preset once on the final candidate SHA |
| Weekly during active development, and after changes to memory ownership or threading | Debug and ASan/UBSan background presets, the scripting preset, and a manual hosted macOS Foundation run |
| Release | Publish only after every Foundation job for the release tag has passed |

Repeat a full native run only after a later code change or to investigate a failure. Changes limited to documentation need no native run. Keep the first failure on record. A passing rerun does not close it. Record a lost or covered test window separately from a product failure. Track a repeatable crash as its own defect.

Run native GUI or full desktop verification only in an explicitly authorized graphical session. Record background, native and hosted evidence separately. Keep Foundation's existing required checks, platform matrix, tag validation and manual runs. Use hosted macOS when the local Mac is unavailable and record any outstanding native acceptance separately. The handoff records when the weekly checks last ran. See the [testing guide](docs/development/TESTING_GUIDE.md) for test profiles.

### Primary Git checkout

Use the existing checkout containing this file as the primary checkout for development, commits, and pushes. Its upstream is `origin` at `https://github.com/aydinuzmez/DynaMo2D.git`, with local `develop` tracking `origin/develop`. Use this checkout for routine development and publication. Keep historical publication checkouts as local evidence.

Preserve private snapshot commits and tool-managed refs. Push only the explicitly intended public branch. Before committing, review staged paths and diffs for original branding metadata, private reports, credentials, nested repositories, and build artifacts. Inspect `git status --short`, stage each reviewed path with `git add -- <path>`, and check `git diff --cached --name-only` and `git diff --cached` before committing. Preserve unrelated working edits. Use the reviewed public logo and icon variants for publication.

Keep public repository content free of private operational instructions, account-specific configuration, credentials, personal filesystem paths, and internal administrative details. Store environment-specific configuration locally.

### Checkpoint documentation and website synchronization

At every completed checkpoint, across all phases and criteria, review the root README, public website, roadmap, changelog, relevant GitHub issues and Project fields, and applicable acceptance matrix for consistency. Update affected content whenever implementation or verification status changes. Cite the verification evidence and distinguish planned work, implemented work awaiting verification, partially verified work, and fully verified work within its tested scope. Reserve production-ready claims for features with the applicable verification and release evidence. Keep Windows D3D12 runtime marked NOT VERIFIED until direct native D3D12 runtime evidence is recorded.

Keep GitHub Issues and Projects authoritative for live task and subtask status. Reconcile stable IDs in the development inventory and GitHub mapping after approved hierarchy changes. Keep technical requirements and evidence in their Markdown sources. Trigger the Website workflow or allow its scheduled refresh after GitHub updates. Verify that the published site reflects the affected status and evidence. Review failed snapshots, retain the last valid deployment and preserve the decision history. Treat the website snapshot as derived output. Preserve the existing site design, branding and unrelated local changes.

Include a documentation and website synchronization summary in every checkpoint report. Record the sources reviewed, updates made, and the published website verification result. Identify any pending refresh, failed deployment or remaining discrepancy and its cause where known.

### Public README maintenance

Review and update the root README in the same change as major feature completions, release milestones, platform verification changes or changes to public project links. Check claims against current verification reports, public releases and the synchronized GitHub roadmap. Link to the live phase progress display and detailed inventory. Keep implementation scope, verification and release availability explicit. Use only publication-safe branding and editor evidence.
