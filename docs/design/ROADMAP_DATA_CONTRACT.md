# Public roadmap data contract

The future website reads a versioned sanitized static JSON snapshot. GitHub Issues, native sub-issues, milestones and Project item fields own live workflow. The local inventory provides the historical seed and identifiers. Phase specifications own technical requirements, ADRs own architectural decisions and verification reports own test evidence.

## Public snapshot

- Root fields include `schema_version`, verified repository and Project URLs, snapshot timestamp, source commit SHA and the arrays `phases`, `milestones`, `tasks` and `subtasks`. A snapshot timestamp records export time.
- Each node has a stable DynaMo ID, title, kind, parent ID, phase and milestone IDs, category, priority, workflow, verification, platform assessments and dependency IDs. Use null for unknown priorities, releases and historical dates.
- GitHub references include issue node ID, number and URL, milestone ID and URL, and Project item ID where available. Explicit active-subtask IDs may refer only to children of active tasks. Multiple active tasks are possible.
- Evidence contains a concise public summary, scope and an allowlisted public link. Commits and pull requests must resolve to the approved public repository. Documentation links are checked against public tree paths before export. Historical local evidence without a publishable URL gets a scoped summary. Preserve issue creation time separately from implementation or verification history.
- Export explicit `depends_on` edges and preserve native parent-child relationships. Reject unknown parents, duplicate IDs, dependency cycles and invalid verification values.
- Each measured platform has its own result and scope. Windows compilation and physical D3D12 behavior are separate entries. Stage B evidence remains separate from Phase 07 acceptance.

Use a least-privilege reader in a future static export job. Build the public snapshot from an allowlist of fields and URLs. Exclude raw issue comments, credentials, private paths, account metadata and proprietary evidence. Preserve owner edits by reading live Project fields and issue data. Publish only after schema, hierarchy and content validation.

## Views and progress

The same snapshot must support Kanban, list, hierarchy, timeline, phase/category filters, expandable details, current work and development history. Leave milestones and completed work with unknown dates undated. Never use migration creation timestamp to place historical work.

Export counts by node kind and workflow. Export acceptance results by phase and platform separately. Compute acceptance progress as PASS divided by the count of applicable criteria. Include PARTIAL and NOT VERIFIED in the denominator. Show NOT APPLICABLE separately. Display the numerator and denominator with the verification scope. These measures are independent of engineering effort.

Stage C defines the contract. The website, export workflow and GitHub Pages deployment are Stage D work.
