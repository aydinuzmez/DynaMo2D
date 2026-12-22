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

Professional coverage is 86 of 86 for v1.0. The remaining macOS v1.0 gates require Metal verification, runtime integration, performance and stability sign-off, distribution security and licensing review, macOS packaging and final release acceptance. The v1.1 Windows gate requires native Direct3D 12, physical keyboard and mouse input, full editor workflows and Windows packaging. Hosted Windows Debug and Release builds and applicable tests continue during v1.0 development. Existing component and source-publication evidence remains valid within its recorded scope.

Publish a release only after every Foundation job for its tag has passed. The v1.0.0 release was published on 2026-12-21 while [its tag run](https://github.com/aydinuzmez/DynaMo2D/actions/runs/50895672454) was still running. The hosted macOS editor job then failed to compile because its standard library lacks `std::ranges::iota`. The other three jobs passed. That run did not produce the published DMG. Later sources no longer use that function.

The website validation suite checks mappings, evidence, aggregation, release contradictions and export invariants. An unavailable live export leaves the previous Pages deployment in place. Run `npm test` and `npm run build` in the website directory to check the reviewed snapshot locally. Use `python3 scripts/sync_release_scope.py --views-only` to reconcile Project views without applying issue or workflow mutations.

## macOS bundle load-path preflight

For #237, run `python3 scripts/check_macos_bundle.py /path/to/DynaMo.app` on the staged bundle before attempting clean installation. The preflight checks the declared Mach-O executable, ARM64 slices, external symlinks and host-specific dependency and runpath declarations. It accepts relocatable `@rpath` references without resolving their full dependency graph. A passing preflight still requires clean installation and launch, embedded Python and MCP checks, native Metal presentation, physical input and final regression on the actual distribution artifact.

| Open gate | Evidence still required |
| --- | --- |
| DynaMo-specific Core work | Reconcile remaining engineering items and their acceptance records separately from the professional coverage count. |
| macOS ARM64 and Metal | Verify the packaged editor on a clean target with direct Metal presentation, physical input and the required editor workflows. |
| Unity integration | Carry the verified packaged Player evidence into the release-candidate integration check. Unreal remains scoped to v1.1. |
| Performance and stability | Complete #236 resize measurements and final stability sign-off. |
| Distribution security and licensing | Review the bundled third-party binaries, Python files and notices. Establish signing and notarization for the distribution candidate. |
| macOS packaging and distribution | Stage a relocatable app, including its Python runtime and standard library. Verify the delivery artifact on a clean Mac. |
| Final regression and release acceptance | Run and sign off the release-candidate regressions and distribution checks. |

The local Release bundle is linked to the developer machine's Homebrew Python framework. This is a packaging blocker for a clean machine without that dependency. The preflight provides an early, reproducible check while the Python distribution layout is prepared. No release gate is promoted by this check. Windows desktop and D3D12 runtime verification remain v1.1.

### Embedded Python staging rehearsal

Build the ARM64 Release editor with `FOUNDATION_PYTHON=ON` against a reviewed, versioned CPython framework. Stage into a new location with:

```sh
python3 scripts/stage_macos_python.py BUILD/editor/foundation_editor.app PYTHON_FRAMEWORK_VERSION_DIR STAGING/DynaMo.app
```

The stager checks that the editor links to the selected framework, copies the standard library without installed site packages or build configuration, and relocates native dependencies found within that framework. It applies a local ad hoc signature for the rehearsal. Distribution signing, notarization and dependency license review have separate gates.

Copy the bundle to a different location on a clean ARM64 macOS host without the build checkout or Python framework. In the guest graphical session, verify the app signature, then launch the native Python fixture:

```sh
codesign --verify --deep --strict /path/to/DynaMo.app
DYNAMO_EXPECT_BUNDLED_PYTHON=1 /path/to/DynaMo.app/Contents/MacOS/foundation_editor --python-console-smoke
```

Require exit 0 and both `Bundled Python standard library verified` and `Native Python preview, explicit Apply and exact history verified`. The fixture checks module paths, initializes Tcl using bundled scripts and exercises the existing Python console and transaction workflow. A local relocated launch covers only the rehearsal.

**Checkout verification.** The owner accepted the relocated-bundle rehearsal on physical macOS 26.6.1 ARM64 for this development checkpoint. The archive and executable matched their recorded SHA-256 digests, strict ad hoc signature verification passed, and the native console fixture exited successfully with both completion markers. The same archive passed hash and signature verification in an ARM64 macOS 15.2 guest without Homebrew or an external Python framework. Launch there exited 134 before Python initialized. The executable declared a macOS 26.0 minimum and the older OS lacked the required libc++ symbol. Clean installation and launch on a supported macOS host remain open for v1.0 distribution. This artifact's deployment target does not establish the product's minimum supported macOS version.
