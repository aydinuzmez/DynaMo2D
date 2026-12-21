# Stage C — GitHub Projects and historical roadmap

The [DynaMo Development Roadmap](https://github.com/users/aydinuzmez/projects/3) is public and linked to the published repository. The API reports the Project as public. An unauthenticated HTTP request returned the Project page and title. [Issues](https://github.com/aydinuzmez/DynaMo2D/issues) · [Milestones](https://github.com/aydinuzmez/DynaMo2D/milestones)

## Reconciled scope

| Item | Local inventory | Imported |
| --- | ---: | ---: |
| Existing tasks retained | 185 | 185 |
| Added task records | 4 | 4 |
| Subtasks | 39, including 29 historical | 39 |
| Milestones | 30 | 30 |
| Phases | 14 | 14 |
| Publication gates | 4 | 4 |

The added records cover Phase 01.1 historical stabilization, Windows CI bootstrap, the mode-aware editor package and macOS icon refinement. The existing attachment outlines task retains its ID and sequencing ahead of Criterion 13. Its acceptance details were expanded. Phase 11 retains resize profiling. The mode-aware package adds ten scoped subtasks and links existing criteria without adding criteria.

Task workflow totals are 131 Done, 54 Backlog and 4 To Do. Task verification totals are 131 PASS, 35 PARTIAL, 22 NOT VERIFIED and one FAIL. The FAIL records the hosted Windows bootstrap result before compilation. Phase 07 retains all 40 acceptance results, with 13 PASS, 25 PARTIAL and 2 NOT VERIFIED. Files use JSON v6. The earlier macOS regression baseline is 56/56 headless and 72/72 desktop. The independent Stage B public checkout passed 72/72 including native Metal. [Phase 07 verification](PHASE_07_VERIFICATION.md) · [Stage B published root](https://github.com/aydinuzmez/DynaMo2D/commit/4df10d42b790f0e5ad7a7c09f2206ede504042dd) · [Hosted workflow](https://github.com/aydinuzmez/DynaMo2D/actions/runs/48938943448)

## GitHub model

Use parent phase issues, milestone anchor issues and native sub-issues for Phase → Milestone → Task → Subtask. Mirror each milestone anchor to a repository milestone for filtering and assign related issues to it. Relate native blockers by stable ID once both issues exist. The public Project name is **DynaMo Development Roadmap**. Use project fields for Phase, Category, Priority, Status, Verification, Platform and Target Release when established. Use the built-in Milestone field and native dependency relationships. Priorities are Critical, High, Normal and Low. Use the workflow and verification values defined in the inventory. Category choices are Core Engine, Rendering, Skeleton & Rigging, Shared Rig, Mesh & Deformation, Animation, Editor Architecture, Editor UI/UX, Input & Compatibility, Python Scripting, AI / MCP / Skills, Motion Tracking, Runtime & Export, Performance, Infrastructure / CI, Branding, Documentation, Website and Testing & Verification.

| View | Intended layout and focus |
| --- | --- |
| Development Board | Board grouped by Status |
| Current Work | Active implementation and testing, with ordered subtasks |
| Phase Roadmap | Phase and milestone grouping, with actual dates only |
| All Tasks | Table of all tasks and subtasks |
| Completed Development | Done status |
| Blocked Tasks | Blocked status |
| Bugs & Reliability | Bug and reliability issues |
| Verification | Verification and Platform columns |
| Upcoming Features | Backlog and To Do ordered by Phase and Priority |

All nine named views were created and verified, in addition to GitHub's initial table view. GitHub confirmed the Development Board uses Status columns. Filters are saved for Current Work, Completed Development, Blocked Tasks, Bugs & Reliability and Upcoming Features. The personal Project's GraphQL update schema does not expose custom grouping or sort writes. Those refinements remain configurable in GitHub's UI. The Phase Roadmap uses its native layout. Historical dates and target releases stay blank where evidence is unavailable. [Project views](https://github.com/users/aydinuzmez/projects/3/views/2)

## Issue scope labels

GitHub issue labels mirror release scope and platform for filtering outside the Project views. Every open issue carries exactly one release-scope label: `core-v1.0` for Core v1.0 macOS ARM64 Metal work, or `future` for work not required for v1.0 (Post-v1.0, v1.1 and R&D). R&D records also carry `r-and-d`. Native Windows editor and Windows desktop verification issues also carry `windows-editor`; these are the v1.1 Windows issues `#94` and `#109`. Existing labels such as `professional-coverage` remain independent. GitHub Issues and Project fields remain authoritative; reconcile these labels whenever scope or target release changes.

## Planning and synchronization

Regenerate the historical seed with `python3 scripts/generate_development_inventory.py`. This derives local evidence and is not a live status refresh. Run `python3 scripts/plan_github_roadmap.py --github` for a read-only plan with any stable-ID-to-GitHub mappings. Keep that output outside the public source tree. The planner checks unique IDs, references, cycles, and common private-content patterns. It reconciles paginated issues using a single `<!-- dynamo-id: … -->` marker and marks existing records for preservation. It does not update owner fields. The repository started with zero issues and zero milestones. A second read-only reconciliation found all 276 migrated issue markers and proposed zero issue creates. The imported bodies matched the reviewed payload and were scanned for private tokens and local paths. The Stage C gate issue then recorded the confirmed outcome. [Stable GitHub mapping](github-roadmap-mapping.json)

Apply a reviewed plan with `python3 scripts/apply_github_roadmap.py PATH_TO_PLAN PATH_TO_MAPPING`. It resolves the target account and named public Project, reuses milestone and issue markers, persists created IDs and fills missing Project fields. Reruns preserve populated Project fields and reject conflicting parents. A read-only `--verify-only` run compares actual milestone assignments, parent links, dependencies and field values to the approved plan. The closeout verified all 276 Project items, 258 hierarchy links, six dependency edges and 30 milestones with zero differences. Keep the prior historical seed and verify the live mapping before exporting to the website. Local evidence remains private where it lacks a cleared public link.

GitHub Issues and Projects are authoritative for live status. Phase specifications own requirements, ADRs own architecture, verification reports own evidence and the roadmap is the overview. The inventory keeps stable keys and historical verification. The data contract is prepared for Stage D, and no website work was performed. [Public roadmap data contract](../design/ROADMAP_DATA_CONTRACT.md) · [Mode-aware design](../design/MODE_AWARE_EDITOR_WORKSPACE.md)

## Release classification

The public Project retains its historical issue hierarchy, workflow states, verification, engineering priority and board columns. Release classification uses Scope, Feature Priority, Target Release and Release Blocker. Target Release reuses the existing field. All Development, Core Roadmap, Current Development, Future Features and Research & Development are independent views. Current Development uses live workflow states. The [inventory](development-inventory.json) is the complete approved mapping. The synchronization script applies release metadata and adds newly mapped issue records without rewriting existing workflow states.

The [Core release policy](ROADMAP.md#release-scope) defines release acceptance for mixed-scope parents. A deferred child remains open when unfinished. The parent can satisfy the Core gate after its Core requirements pass.

## Release management

See the [roadmap data contract](../design/ROADMAP_DATA_CONTRACT.md) for field ownership, verified coverage, release gates and deployment recovery.
