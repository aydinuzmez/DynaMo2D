# Release management restructure

The Road to v1.0 dashboard leads with verified professional feature coverage. Engineering phases retain their historical sequencing and progress. GitHub workflow describes task state. The mandatory release gates describe the evidence needed for a stable release.

- [Data ownership, synchronization and recovery](../design/ROADMAP_DATA_CONTRACT.md)
- [Professional requirements, benchmark scope and verification](PROFESSIONAL_FEATURE_COVERAGE.md)
- [Release gate register](release-gates.json)
- [Interactive roadmap](https://aydinuzmez.github.io/DynaMo2D/roadmap/)
- [Development Project](https://github.com/users/aydinuzmez/projects/3)

## Reconciliation checkpoint

The restructure starts from the Criterion 15 checkpoint, which follows the external-rig acceptance commit. Both histories are preserved. Criterion 14 remains Done / PASS in its documented scope and Criterion 15 remains Testing / PARTIAL. The Phase 07 tally remains 15 PASS, 23 PARTIAL and 2 NOT VERIFIED.

Two live exports contained the same 308 mapped roadmap records after removing export timestamps. The registry contains 89 requirements and 113 requirement-to-work links. All 87 applicable Core requirements map to existing Core work. Verified coverage is 15 of 87 (17.2%). Implementation distribution is 15 Implemented, 45 Partial, 27 Missing and 2 Not Applicable. The denominator is unchanged. Historical Core phase completion is 8 of 13. These figures describe this checkpoint. The website calculates its values from canonical data.

The Project retains the existing phase, category, workflow, verification and release fields. Ten release-management views were reconciled in place, including three renamed views and new release overview and blocker views. Historical views remain available. Native issue dependencies are checked by the exporter. Implementation and many-to-many requirement mappings live in the requirement registry. A Project work item may contribute to several requirements with different results, so a task-level implementation value would lose information. The website provides the canonical requirement and gate views. No issue identities, milestones, labels or underlying workflow fields were changed.

## Release readiness

The coverage and Core work gates are Partial. The macOS v1.0 gates require all 87 applicable professional requirements, Metal verification, runtime integration, performance and stability sign-off, distribution security and licensing review, macOS packaging and final release acceptance. The v1.1 Windows gate requires native Direct3D 12, physical keyboard and mouse input, full editor workflows and Windows packaging. Hosted Windows Debug and Release builds and applicable tests continue during v1.0 development. Existing component and source-publication evidence remains valid within its recorded scope.

The website validation suite checks mappings, evidence, aggregation, release contradictions and export invariants. An unavailable live export leaves the previous Pages deployment in place. Run `npm test` and `npm run build` in the website directory to check the reviewed snapshot locally. Use `python3 scripts/sync_release_scope.py --views-only` to reconcile Project views without applying issue or workflow mutations.
