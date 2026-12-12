# DynaMo public website

This directory builds the static GitHub Pages project site. Astro provides static routes, optimized local asset handling and client script bundling. Astro and the evaluated Starlight integration use MIT. The site uses Astro without Starlight because the roadmap and compact source-document index share the same custom navigation and visual design. No server, browser API token or separate content database is required. [Astro deployment guide](https://docs.astro.build/en/guides/deploy/github/) · [Starlight setup](https://starlight.astro.build/getting-started/)

## Local build

Use Node 24 and Python 3. Run `npm ci`, `npm test`, `npm run build`, then `npm run preview` from this directory. Open the `/DynaMo2D/` path. The baseline snapshot ships in `public/data/roadmap.json`. Run `python3 scripts/export-roadmap.py` with an authenticated GitHub CLI to refresh it before a local build.

## Data ownership and refresh

The exporter paginates the public Project and reads native issue parents, dependencies, milestones, workflow and verification. Stable markers must match the Stage C mapping. Reconcile additions or approved hierarchy changes in GitHub, the inventory and the mapping before exporting. The script rejects unexpected records or changed relationships and leaves the previous snapshot intact on API failure. Only whitelisted fields and repository source URLs enter JSON. Raw issue bodies remain in GitHub. The snapshot timestamp is export time. The roadmap uses issue update dates and distinguishes them from implementation dates.

The Website workflow runs on relevant pushes to `develop`, manual dispatch and a daily schedule at 03:23 UTC. GitHub schedule delivery can be delayed. To enable automated Projects refresh, configure the repository Actions secret `ROADMAP_READ_TOKEN` with a dedicated GitHub credential authorized to read this public Project. A classic credential with `read:project` is sufficient for this public repository. Use a dedicated credential with the minimum permissions. The deployment job receives only Pages and OIDC write permissions and never receives the read token. The owner should rotate the read credential through GitHub settings when it expires.

Without the secret, pushes and manual runs build the reviewed committed snapshot. Scheduled runs skip deployment so they cannot replace fresher data with the committed snapshot. To refresh manually without a CI secret, run the verified export locally, review the snapshot diff and update the committed snapshot. Deployment keeps GitHub Issues and Projects as the live authority. [GitHub Projects API authentication](https://docs.github.com/en/issues/planning-and-tracking-with-projects/automating-your-project/using-the-api-to-manage-projects)

## Homepage phase progress

**Road to v1.0** counts `Done` phase records against all phase records in the synchronized snapshot. It rounds the percentage down and shows every phase marked `In Progress` or `Testing`. The metric describes the completion of tracked phases. It does not measure engineering effort. If every phase is done but a release gate remains open, the bar stays at 99% and the phase counts stay accurate. The 100% state requires all tracked publication gates to be Done and the final packaging and supported-platform task (`DYN-P11-PLAN02`) to be Done with PASS verification. The homepage calls v1.0.0 the first stable release target in every state. Changes in the roadmap flow into the homepage at the next successful website refresh.

Each active phase shows the percentage of applicable acceptance criteria marked PASS and a breakdown of the recorded verification states. The homepage finds criteria through the active phase's hierarchy and its numbered acceptance IDs. It excludes NOT APPLICABLE and counts an unset result as not verified. A phase without applicable criteria shows the fraction of its tracked tasks marked Done. Both displays rebuild from the same snapshot as the interactive roadmap.

The release panel lists tasks marked In Progress or Testing in the same snapshot, with their issue links and workflow statuses.
