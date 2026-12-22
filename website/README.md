# DynaMo public website

This directory builds the static GitHub Pages project site. Astro provides static routes, optimized local asset handling and client script bundling. Astro and the evaluated Starlight integration use MIT. The site uses Astro without Starlight because the roadmap and compact source-document index share the same custom navigation and visual design. No server, browser API token or separate content database is required. [Astro deployment guide](https://docs.astro.build/en/guides/deploy/github/) · [Starlight setup](https://starlight.astro.build/getting-started/)

## Local build

Use Node 24 and Python 3. Run `npm ci`, `npm test`, `npm run build`, then `npm run preview` from this directory. Open the `/DynaMo2D/` path. The baseline snapshot ships in `public/data/roadmap.json`. Run `python3 scripts/export-roadmap.py` with an authenticated GitHub CLI to refresh it before a local build.

## Data ownership and refresh

The exporter paginates the public Project and reads native issue parents, dependencies, milestones, workflow and verification. Stable markers must match the Stage C mapping. Reconcile additions or approved hierarchy changes in GitHub, the inventory and the mapping before exporting. The script rejects unexpected records or changed relationships and leaves the previous snapshot intact on API failure. Only whitelisted fields and repository source URLs enter JSON. Raw issue bodies remain in GitHub. The snapshot timestamp is export time. The roadmap uses issue update dates and distinguishes them from implementation dates.

The Website workflow runs on relevant pushes to `develop`, manual dispatch and a daily schedule at 03:23 UTC. GitHub schedule delivery can be delayed. To enable automated Projects refresh, configure the repository Actions secret `ROADMAP_READ_TOKEN` with a dedicated GitHub credential authorized to read this public Project. A classic credential with `read:project` is sufficient for this public repository. Use a dedicated credential with the minimum permissions. The deployment job receives only Pages and OIDC write permissions and never receives the read token. The owner should rotate the read credential through GitHub settings when it expires.

Without the secret, pushes and manual runs build the reviewed committed snapshot. Scheduled runs skip deployment so they cannot replace fresher data with the committed snapshot. To refresh manually without a CI secret, run the verified export locally, review the snapshot diff and update the committed snapshot. Deployment keeps GitHub Issues and Projects as the live authority. [GitHub Projects API authentication](https://docs.github.com/en/issues/planning-and-tracking-with-projects/automating-your-project/using-the-api-to-manage-projects)

## Pages

| Address | Contents |
| --- | --- |
| `/` | Short introduction, editor capture, feature summary and the next steps |
| `/roadmap/` | The approved editor layout plan, v1.1 targets and later work |
| `/docs/` | Document search and list, and ways to take part |
| `/download/` | macOS release, Windows status, source build and release notes |
| `/progress/` | Requirement audit, release gates and the tracked work inventory, linked from Home and Roadmap |

`/features/`, `/changelog/` and `/community/` redirect to the section that replaced them. `/roadmap/` forwards `?task=`, `?area=` and unknown anchors to `/progress/`, so older links keep working.

`src/lib/editor-plan.mjs` holds the plan wording. Step states and issue links come from the snapshot. The replaced window count is written by hand: update it with [the editor layout](../docs/design/EDITOR_LAYOUT.md) at each checkpoint. A test compares the two.

The captures in `src/assets/` show the running editor with the generated Beacon demo project. Recreate them with `scripts/create_deformation_demo.py` and `foundation_editor --project <file> --character Beacon --capture-workspaces <directory>`, then resize to 1920 pixels wide. Label captures that differ from the public release as a development version.

## Release information

`public/data/release.json` holds the version, date and address of the newest stable GitHub release that has a macOS DMG. The exporter writes it together with the roadmap snapshot, so the daily run picks up a new release. Drafts, prereleases and releases without a DMG are ignored. Installation steps, the v1.1 status and the "In development" note on `/download/` are written by hand.

## Progress metrics

These metrics appear on `/progress/`.


**Road to v1.0** counts completed Core v1.0 phases. Completed historical phases without outstanding Core obligations retain their completion. Other phases require their applicable Core release blockers to be Done and PASS, even when optional work remains open. The display rounds down and caps progress at 99% while applicable publication gates remain open. The metric tracks completion. Engineering effort varies by phase.

Active phase acceptance uses the Core subset of numbered criteria and falls back to verified Core tasks for phases without applicable acceptance criteria. The roadmap also shows full-phase acceptance and separate Future and R&D verification. Current Development uses live In Progress and Testing tasks and subtasks. Scope metadata affects neither workflow nor verification state.

The exporter verifies Core, Future and R&D classifications against the reviewed inventory and Project fields. The same classifications drive the hierarchy, Kanban and list filters. The reviewed committed snapshot remains the build fallback.

The Professional Feature Coverage panel reads the reviewed audit inventory. It counts only applicable Core requirements whose implementation is Implemented and whose verification is PASS. Phase counts remain independent, and phase progress cannot display full completion while this cross-phase coverage gate is open. The roadmap includes a coverage filter for the linked issues.

## Release management

See the [roadmap data contract](../docs/design/ROADMAP_DATA_CONTRACT.md) for field ownership, verified coverage, release gates and deployment recovery.
