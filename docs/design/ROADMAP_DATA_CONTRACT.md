# Roadmap data contract

DynaMo uses engineering phases for sequencing and verified feature requirements for product coverage. Release readiness requires independent sign-offs. Workflow tracks the work queue.

| Data | Authority | Published representation |
| --- | --- | --- |
| Stable roadmap IDs, approved hierarchy and release classifications | Development inventory | GitHub issues and Project mirrors checked by the exporter |
| Issue and item identity | GitHub issue node IDs and Project item IDs recorded in the mapping | Public issue URLs |
| Current workflow, task verification, platform and native issue dependencies | GitHub Projects and Issues | Read-only website snapshot |
| Requirements, acceptance, implementation, verification scope and many-to-many work links | Professional feature coverage registry | Website requirement details and coverage aggregate |
| Mandatory release gates | Release gate register, with coverage and Core work gates derived | Release overview |
| Detailed engineering evidence | Phase specs and verification reports | Reviewed summaries and repository evidence links |

The mapping is an identity ledger. Its captured fields describe reconciliation evidence. They never override live workflow or verification on export. Phase completion and issue closure never grant feature credit. The read-only exporter validates mirrors and hierarchy, projects allowlisted facts and replaces the local snapshot atomically. Deployment renders the same snapshot for the homepage and interactive roadmap. The workflow publishes no writeback commit or Project edit.

## Aggregation

Count each stable Core requirement once. Exclude Not Applicable, Future and R&D. Count fully Implemented requirements with PASS, a stated platform scope and direct test evidence. Display Implemented, Partial, Missing and Not Applicable separately. A scope change must record the old and new denominator and its impact in the coverage audit. Round down to one decimal place so incomplete coverage cannot display 100%.

Evaluate mandatory gates independently of the coverage display. Manual PASS requires cited evidence and verification scope. The v1.0 calculation uses its own gates. Gates with an explicit later release are displayed separately. In GitHub Projects, Future work can use v1.1 as Target Release. When an approved release change is pending on the Project, the affected inventory row can declare its previous scope and release in `previous_project_release`. The exporter accepts those exact previous values and publishes the approved classification. Remove the transition entry when the Project mirrors are updated. Release Blocker describes v1.0, and the gate register defines mandatory checks for the Windows release. Engineering phase counts remain historical.

## Validation and recovery

The exporter rejects duplicate identities, inconsistent issue mappings, bad hierarchy, invalid classifications and cyclic issue dependencies. Website tests check requirement IDs, mapped work and evidence, snapshot schema, hierarchy and release contradictions. A failed live export or failing build leaves the last deployed site available. Resolve the specific mismatch in its authoritative source and rerun Website. Scheduled refresh skips publication when live access is unavailable. The reviewed committed snapshot supports local builds and manual fallback when no token is configured. Compare repeated exports after excluding their export timestamps.

GitHub Project views use task fields and labels. Canonical requirement and release-gate rows are rendered on the website because Projects views operate on Project items. Requirement mappings remain many-to-many in the registry. No duplicate issues are needed.

### GitHub blockers outside the roadmap

Schema version 1 accepts an optional `public_blockers` array of canonical GitHub issue URLs. A missing field means no public blockers outside the mapped inventory. The exporter keeps mapped issue dependencies in `depends_on` and validates their identities and the mapped graph as before. It puts confirmed public GitHub blockers outside the mapping in `public_blockers`. The roadmap displays them as GitHub links. They do not add inventory entries or contribute to progress or coverage.

Existing snapshots need no migration. Consumers can continue using `depends_on` as a stable-ID graph. Validators reading new snapshots should allow the optional field. Export rejects private or malformed references, duplicate or self dependencies, mismatched mapped identities, and incomplete dependency pages. Cross-Project links remain GitHub references, outside the mapped graph's cycle checks.
