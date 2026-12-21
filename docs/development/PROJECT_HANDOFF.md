# DynaMo2D project handoff

Read this first in a new session, then verify the current GitHub state. This page is an index and checkpoint snapshot. Linked specifications define requirements and linked verification records establish what passed.

## Start a session

1. Read [AGENTS.md](../../AGENTS.md) and this handoff. Inspect the local branch, HEAD, index and working tree, then check the exact remote `develop` SHA and its [Foundation and Website runs](https://github.com/aydinuzmez/DynaMo2D/actions).
2. Read the active issue and Project fields, the referenced specification and acceptance evidence. Check for an unpublished candidate through the authorized private verification repository. An issue status or a passing build alone does not establish workflow acceptance.
3. Record the authorized scope, baseline, next action, verification gates and publication permissions before editing. If another machine advanced the baseline, reconcile it before applying a retained candidate. Keep unrelated owner changes and private refs intact.

## Product and authoritative records

DynaMo2D is an independent AI-native 2D skeletal animation editor. Its C++23 core, Qt 6 desktop editor and Dawn/WebGPU renderer share a validated, transactional Command API with headless and authoring clients. The runtime stays independent of Qt and editor UI. [Vision and project status](../../README.md) · [Architecture](../architecture/OVERVIEW.md) · [Commands](../architecture/COMMAND_SYSTEM.md)

| Authority | What to read |
| --- | --- |
| Roadmap and phases | [Roadmap](ROADMAP.md) and [development inventory](development-inventory.json) cover foundations in Phases 01–06, professional authoring in Phase 07, scripting in Phase 08, MCP and skills in Phase 09, runtime/export in Phase 10, and distribution in Phase 11. Use the inventory for the full phase and subtask hierarchy, including 04.1, 05.1 and non-blocking 09.1. |
| Requirements and evidence | [Professional audit](PROFESSIONAL_FEATURE_COVERAGE.md), [requirement registry](professional-feature-coverage.json), [Phase 07 specification](../phases/PHASE_07.md), and [acceptance evidence](PHASE_07_VERIFICATION.md). Preserve the distinction between approved scope, implemented behavior, and verified results by platform. |
| Release readiness | [Release gates](release-gates.json) and the [live roadmap](https://aydinuzmez.github.io/DynaMo2D/roadmap/) track platform, release and coverage gates separately. Core work targets v1.0. Future and R&D are non-blocking under the roadmap. |
| Coordination | [GitHub Issues](https://github.com/aydinuzmez/DynaMo2D/issues), [GitHub Project](https://github.com/users/aydinuzmez/projects/3), and the [roadmap data contract](../design/ROADMAP_DATA_CONTRACT.md). GitHub is authoritative for published state. The website snapshot is derived. |

macOS ARM64/Metal is the v1.0 desktop target. All 87 applicable professional requirements remain Core. Windows x64/D3D12 desktop support targets v1.1, including physical input, full editor workflows and Windows packaging. Keep Windows Debug and Release builds and applicable tests running in hosted CI. Record hosted results separately from native Windows acceptance. Linux can be used for development and headless verification. A full Linux desktop editor and full Web editor are future targets to scope and verify separately. The public project website is a distinct deliverable.

Phase 10 covers approved Unity and Unreal skeletal runtimes and export. Web and standalone runtime delivery are future targets to scope separately. Reuse the renderer-independent core where applicable and verify compatibility in each actual host. [Runtime architecture](../architecture/RUNTIME_SKELETON.md) · [Roadmap](ROADMAP.md)

Phase 08 plans embedded CPython and pybind11 authoring via the shared Command API. Phase 09 plans provider-agnostic MCP tools, resources and skills with controlled script permissions. These are roadmap contracts. Check evidence before claiming a particular feature is available. [AI integration](../architecture/AI_INTEGRATION.md)

## Published checkpoint and next action

- **Branch and product checkpoint:** `develop`, Stage 3A product commit `ab75f7b6119b656ac882221cc2170cdc4b476f6b`. Reconcile the current branch and hosted results. [Foundation](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49573561328) · [Website](https://github.com/aydinuzmez/DynaMo2D/actions/runs/49573560639)
- **PRO-044 Stage 1:** Published and accepted in its verified macOS ARM64 scope. The early independent cold-reopen run failed on the expected serialized revision after Undo. The corrected Release fixture passed in separate editor processes in both deformation modes, verifying exact content restoration and the expected monotonic revision. This historical failure is preserved. It no longer blocks Stage 1. PRO-044 overall and [Criterion 17 / #196](https://github.com/aydinuzmez/DynaMo2D/issues/196) remain **Testing / PARTIAL**. [Stage 1 evidence](PHASE_07_VERIFICATION.md#pro-044-stage-1-viewport-ffd-and-keying)
- **Exact next action:** The Beacon reference workflow passed independent macOS ARM64 Release after reconciliation to `18778d6e46530e664199cdfc63c2788779337d98`. Both deformation modes passed the same-document rig, topology, weights and FFD workflow, independent cold reopen and GPU readback in the Metal path. Release background passed 103/103. Historical exposure and timeout failures remain open. Windows native D3D12 remains NOT VERIFIED and coverage remains 18/87. Await owner direction before additional checkpoints.
- **Coverage:** **18/87**. PRO-041 and PRO-043 retain their accepted scopes. PRO-042 has macOS ARM64 functional evidence, with direct Windows native editor verification still open. Criterion 16 remains Testing / PARTIAL. Preserve the reviewed checkpoint provenance in the private verification record and distinguish its evidence and acceptance from any corresponding files now on the published branch.
- **Other open evidence:** Criterion 15 remains Testing / PARTIAL. Track historical native exposure separately under [#309](https://github.com/aydinuzmez/DynaMo2D/issues/309). Preserve the separately unattributed Tree-filter and alpha-dialog failures and the earlier Debug and sanitizer full mesh-smoke failures. Focused fixture success does not change those regression outcomes.

## Work, verification and publication

Lead sets scope, reconciles baselines and records final acceptance. Developer owns candidate source edits. Reviewer independently reviews the frozen diff and acceptance contract. Verification independently runs the applicable checks and binds evidence to that candidate. Keep the roles and their results separate. [Agent workflow](AGENT_WORKFLOW.md)

The read-only `dynamo_ui_ux` specialist advises on approved Qt 6 editor interaction changes before implementation and reviews the frozen candidate. Reviewer and Verification retain independent acceptance responsibilities. A fresh read-only Codex CLI 0.177.4 session dispatched the project role and received a source-based keyboard focus review. The supervisor, controlled-write and checkpoint queue suite passed 42 tests on macOS ARM64. Track publication evidence in the standalone issue. [Workflow tooling issue #310](https://github.com/aydinuzmez/DynaMo2D/issues/310)

Use the background profile for routine local work and authorized native tests for graphical evidence. Record configuration, backend, exact selection, exit status, first failures and reruns. Separate native presentation from numerical GPU deformation evidence. Preserve deadlines and assertions. Stage reviewed paths explicitly and publish only with the applicable authorization, independent review and verification. Verify hosted CI and the deployed snapshot for the published SHA. Reconcile Issues, Project fields, inventory, registry, README, roadmap, changelog and verification records at every relevant checkpoint. [Testing guide](TESTING_GUIDE.md) · [Checkpoint rules](../../AGENTS.md)

Linux cloud development and concurrent Mac verification are coordination goals. The current sanctioned Mac path is local foreground execution of a reviewed, explicitly authorized command. An unattended executor, trusted result publication and concurrent job orchestration need separate approval and verification. Maintain native test serialization on a given GUI host. Do not transfer credentials, private worktrees or raw evidence into published sources.

## Private continuity and checkpoint updates

Use the authorized private verification repository for approved private checkpoint records. Include base SHA, candidate digest, role decisions, platform and configuration, exact results, failure provenance, evidence identifiers and next action. Keep local paths and raw logs in private custody. Record unavailable access or pending private synchronization explicitly. Do not infer acceptance from the presence of a candidate or upload sensitive material without approval.

Update this handoff at **every checkpoint**, including failed, interrupted and blocked checkpoints. Update evidence and next action even when published status and coverage stay the same. After publishing, link the exact product SHA and hosted results once known. Keep requirements in their authoritative specifications.
