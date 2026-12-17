# DynaMo — Phase 04.1

> Release scope. The historical input audit is preserved. Comprehensive historical reference editor parity is Post-v1.0. The supported DynaMo Default profile, configurable shortcuts and essential editor interaction remain Core. See the [release roadmap](../development/ROADMAP.md#release-scope).
## Shared Rig & Asset Architecture

### 1. Context

The project is now named **DynaMo**, an open-source, AI-native, professional 2D skeletal animation editor and runtime.

Run project-relative commands from the repository root.

Phase 04 has been implemented and verified on macOS ARM64.

Existing architecture:

- C++23
- Qt 6 Widgets
- Dawn / WebGPU
- Metal and Direct3D 12 backends
- Headless core
- Authoritative transactional Command API
- Persistent object IDs
- Undo/redo
- Deterministic JSON serialization
- JSON v2 rig project format
- Immutable compiled rig definitions
- Independent RigPose instances
- FK, one-bone IK, two-bone IK
- Transform constraints
- Slots, attachments and skins

Preserve all existing functionality and architectural decisions.

Windows x64 and Direct3D 12 hardware verification remain pending.

Do not begin Phase 05.

### 2. Primary objective

Extend the existing rigging architecture into a reusable, reference-based rig asset system.

A user must be able to create one arbitrary rig and reuse it across multiple visually distinct characters without duplicating the complete rig definition.

This is NOT a Humanoid Avatar system.

Do not introduce mandatory humanoid bone names, anatomical roles, standardized skeletons or automatic retargeting.

Any valid DynaMo rig must be reusable.

Examples:

- Human characters
- Robots
- Quadrupeds
- Creatures
- Mechanical objects
- Facial rigs
- Arbitrary custom skeletons

### 3. Initial audit

Before implementation:

- Inspect the existing Phase 04 source code.
- Inspect compile_rig and RigPose ownership and lifetime.
- Inspect project node representation.
- Inspect asset registry and persistent ID handling.
- Inspect serialization, migration and command transactions.
- Inspect existing skin and attachment implementation.
- Identify existing functionality that can be reused.
- Identify architectural gaps.

Read AGENTS.md and existing architecture documentation.

Do not introduce parallel systems that duplicate existing functionality.

Save this specification to:

`docs/phases/PHASE_04_1.md`

### 4. Required architecture

Establish a clear separation between:

- Editable Rig Asset
- Immutable Compiled Rig Definition
- Character Asset
- Character Overrides
- Runtime RigPose Instance

Conceptual architecture:

```text
Rig Asset
    ├── Persistent Asset ID
    ├── Rig Revision
    ├── Bone Definitions
    ├── Bone Hierarchy
    ├── Setup Transforms
    ├── Slot Definitions
    ├── Constraints
    └── Rig Metadata

Character Asset
    ├── Persistent Character ID
    ├── Rig Asset Reference
    ├── Character Overrides
    ├── Skins
    ├── Attachments
    └── Character-specific Resources

Runtime Instance
    ├── Shared Compiled Rig Definition
    ├── Resolved Character Configuration
    ├── Independent RigPose
    └── Independent Runtime State
```

These are conceptual responsibilities, not mandatory class names.

Adapt them to the existing architecture.

### 5. Reusable Rig Assets

Implement first-class reusable rig assets.

A rig asset must have:

- Stable persistent asset identity.
- Human-readable name.
- Revision identity.
- Stable internal bone and slot identities.
- Editable rig definition.
- Dependency metadata.
- Deterministic serialization.

A rig must exist independently of any specific character appearance.

Multiple characters must reference the same rig asset.

Do not duplicate rig definitions when creating linked characters.

Support both embedded project-local rig assets and external rig asset references.

Avoid global mutable singleton ownership.

### 6. Linked Character Instances

Implement character assets that reference reusable rig assets.

Required behavior:

- Create a character from an existing rig.
- Link multiple characters to one rig.
- Resolve the referenced rig.
- Instantiate independent poses.
- Assign different visual resources to each character.
- Change one character's appearance without modifying other characters.
- Update a shared rig without silently corrupting dependent characters.

Example:

```text
MasterRig
    ├── Character_A
    ├── Character_B
    ├── Character_C
    └── Character_D
```

All four characters share the same rig definition.

Each character has independent visual configuration and runtime pose state.

### 7. Character-specific overrides

Implement a sparse, explicit override system.

Supported overrides should include, where compatible with existing Phase 04 functionality:

- Bone setup translation.
- Bone setup rotation.
- Bone setup scale.
- Bone length.
- Attachment transform offsets.
- Character-specific skins.
- Character-specific visual attachments.
- Selected constraint parameters.

Overrides must reference stable persistent IDs.

Never use display names or transient array indices as persistent references.

Define deterministic precedence:

```text
Base Rig Definition
    → Character Overrides
    → Resolved Character Definition
    → Runtime Pose
```

Overrides must not mutate the original shared rig.

Support:

- Add override.
- Edit override.
- Remove override.
- Reset override to inherited value.
- Inspect overridden properties.

Do not support arbitrary structural hierarchy overrides in this phase.

Structural divergence should use Make Unique.

Validate overridden values using the existing core validation rules.

Character configurations with identical effective rig data should be eligible for compiled definition sharing.

Different effective setup configurations may require separate compiled definitions or equivalent immutable resolved data.

Document the chosen strategy.

### 8. Rig updates and dependency propagation

When a shared rig changes:

- Identify affected character assets.
- Determine compatibility.
- Invalidate only affected compiled definitions.
- Rebuild required resolved configurations.
- Preserve valid character overrides.
- Preserve stable bone and slot references.
- Emit appropriate change notifications.

Existing runtime instances must never retain dangling references.

Use safe snapshot ownership and explicit refresh semantics.

Do not silently replace active runtime definitions in the middle of evaluation.

A failed update must not partially mutate dependent characters.

All project mutations must remain transactional.

### 9. Rig revisioning and compatibility

Implement lightweight rig revision tracking.

Distinguish:

- Persistent rig asset identity.
- Rig content revision.
- Project file schema version.
- Runtime instance identity.

These are separate concepts.

Classify rig changes based on their impact on dependent assets.

Examples:

Potentially compatible:

- Rename a bone while preserving its ID.
- Change default setup transforms.
- Add a new unreferenced bone.
- Add a compatible constraint.

Potentially breaking:

- Remove a referenced bone.
- Remove a referenced slot.
- Change hierarchy in a way that invalidates dependent configuration.
- Remove a referenced constraint.

Compatibility must be evaluated from actual dependencies rather than relying exclusively on these examples.

For breaking changes:

- Report affected assets and references.
- Reject unsafe mutations by default.
- Allow explicit, validated resolution where implemented.
- Preserve undo/redo correctness.

Do not build a complete source-control or asset-history system in this phase.

### 10. Make Unique and Duplicate Rig

Implement explicit operations for:

**Link Rig**

Create a character referencing an existing reusable rig asset.

**Duplicate Rig**

Create an independent rig asset from an existing definition.

**Make Unique**

Convert a linked character into an independently editable rig configuration.

Make Unique must:

- Create a new rig asset identity.
- Materialize applicable character overrides.
- Preserve effective setup appearance.
- Preserve or explicitly remap internal persistent references according to the existing ID namespace rules.
- Preserve attachments and skins.
- Remove the original shared rig dependency.
- Be undoable and redoable.

Do not duplicate texture files unnecessarily.

Test that subsequent edits to the original rig do not affect the unique rig.

### 11. External rig references

Support portable references to reusable rig assets outside the current project document.

Requirements:

- Stable asset identity.
- Relative path resolution.
- Expected revision or content identity.
- Explicit missing dependency reporting.
- Deterministic dependency resolution.
- Duplicate identity detection.
- Dependency cycle detection where applicable.
- Safe handling of malformed assets.

Do not embed machine-specific absolute paths in saved project files.

Do not silently load a different asset merely because it has the same filename.

External dependency loading must be explicit and validated.

External files must not be automatically modified as a side effect of editing a dependent character.

Define clear behavior for external rig updates and explicit dependency refresh.

Avoid automatic destructive synchronization.

### 12. Project format and migration

Preserve the human-readable JSON project format.

Use the existing serialization architecture.

Introduce a new schema version only if required by the structural changes.

If a new schema version is necessary:

- Provide deterministic migration from v1 and v2.
- Preserve existing rig and character data.
- Preserve persistent references.
- Validate migrated projects.
- Document the migration.
- Add migration regression tests.

Do not break existing Phase 04 projects.

Continue to support safe staged file replacement.

Do not serialize transient RigPose state unless explicitly required by existing project semantics.

The planned DynaMo project extension is `.dynamo`.

Do not force an extension migration in this phase.

Existing `.rig.json` and other supported project files must remain usable.

### 13. Portable Save As

Resolve the existing limitation that restricts Save As for projects containing asset references.

Support saving a project into another directory.

Requirements:

- Preserve dependency resolution.
- Rebase relative paths correctly.
- Avoid modifying original source assets.
- Preserve the original project when Save As fails.
- Detect missing dependencies.
- Avoid silent resource duplication.

Document the difference between:

- Save As with existing linked dependencies.
- Explicit self-contained project packaging.

Full packaging functionality may remain deferred.

### 14. Command API integration

All persistent edits must use the authoritative Command API.

Provide commands or equivalent existing command extensions for:

- Create rig asset.
- Rename rig asset.
- Create linked character.
- Assign rig reference.
- Add or modify character override.
- Remove character override.
- Duplicate rig.
- Make Unique.
- Refresh external rig dependency.
- Delete rig asset with dependency validation.
- Inspect rig dependencies.

Preserve:

- Atomic transactions.
- Persistent IDs.
- Undo/redo.
- Revision tracking.
- Structured errors.
- Change notifications.
- Deterministic command execution.

No direct UI mutation of authoritative project state.

The same command contracts must remain suitable for future Python and MCP integration.

### 15. Minimal editor integration

Do not redesign the editor.

Professional UI/UX remains Phase 07.

Add only the minimum functional UI necessary to demonstrate and test the shared rig workflow.

Required capabilities:

- Inspect available rig assets.
- Create linked characters.
- Select a character.
- Inspect its referenced rig.
- Distinguish shared and overridden properties.
- Modify supported overrides.
- Execute Make Unique.
- Display missing or incompatible rig dependencies.
- Switch between characters.
- Preview multiple characters where practical.

Use existing Qt Widgets infrastructure.

All UI actions must call the Command API.

### 16. Shared animation readiness

Do not implement the animation system.

Prepare the architecture for Phase 05.

Future animation clips must be able to target stable rig asset and bone identities.

The same animation clip should be reusable across compatible linked characters.

Animation binding must not depend on display names or transient runtime indices.

Document how future animation tracks will resolve against:

- Shared rig definitions.
- Character overrides.
- Resolved character definitions.
- Unique rig copies.
- Rig revisions.

Do not implement:

- Timeline.
- Keyframes.
- Animation curves.
- Animation blending.
- Animation retargeting.
- Humanoid mapping.
- Foot locking.

These belong to future phases.

### 17. Runtime performance

Preserve the immutable compiled rig architecture.

Runtime evaluation must not repeatedly resolve external asset paths, parse JSON or perform project-level dependency searches.

Separate:

- Asset resolution.
- Compilation.
- Instance creation.
- Per-frame pose evaluation.

Avoid per-frame heap allocation in the existing hot evaluation path.

Do not introduce unnecessary locking or mutable shared pose state.

Preserve independent instance evaluation.

Benchmark:

- One rig with 1, 10, 100 and 1,000 linked characters.
- Identical configurations sharing compiled data.
- Different character override configurations.
- Instance creation.
- FK evaluation.
- IK evaluation.
- Shared rig update and invalidation.
- Override resolution.
- Make Unique.
- Serialization and loading.
- Peak and incremental memory usage.

Use representative rig sizes and clearly document the workload.

Compare against the existing Phase 04 baseline.

Report median, P95 and P99 where meaningful.

Investigate material regressions.

Do not claim performance improvements without measured evidence.

### 18. Demo project

Create an original DynaMo Shared Rig demonstration.

Use one master rig and at least four visually distinct characters.

The demo must demonstrate:

- Shared rig identity.
- Different character textures or attachments.
- Independent character poses.
- At least one character-specific proportion override.
- Shared rig modification propagation.
- Override preservation.
- Make Unique.
- Save and reopen.
- External rig reference resolution.

Use original or appropriately licensed visual resources.

Reuse the Beacon demo architecture where practical.

Do not introduce copyrighted third-party character assets.

Provide reproducible commands and screenshots.

### 19. Testing requirements

Add comprehensive automated tests.

Required coverage:

- Multiple characters referencing one rig.
- Shared compiled definition ownership.
- Independent pose evaluation.
- Character override isolation.
- Override precedence.
- Override removal and reset.
- Stable persistent references.
- Compatible rig updates.
- Breaking rig update rejection.
- Dependency invalidation.
- External rig loading.
- Missing dependencies.
- Duplicate asset identities.
- Invalid references.
- Make Unique isolation.
- Duplicate Rig behavior.
- Undo/redo.
- Transaction rollback.
- Deterministic serialization.
- Save and reopen.
- Portable Save As.
- Legacy project migration.
- Runtime instance lifetime safety.
- Regression coverage for all previous phases.

Run existing and new test suites.

Verify on available configurations:

- macOS ARM64 headless Debug.
- macOS ARM64 headless Release.
- macOS ARM64 headless RelWithDebInfo.
- macOS ARM64 headless ASan/UBSan.
- macOS ARM64 desktop Debug.
- macOS ARM64 desktop Release.
- macOS ARM64 desktop ASan/UBSan.
- macOS x64 headless under Rosetta, if available.

Do not disable sanitizer checks to obtain passing results.

Clearly distinguish prebuilt third-party library coverage limitations.

Windows x64 and Direct3D 12 verification must remain explicitly pending unless actually executed.

### 20. DynaMo branding

DynaMo is the approved working project name.

Update appropriate documentation and user-facing application naming where safe.

Preserve existing build presets, internal targets, project directory and dependency configuration unless a change is necessary.

Do not perform a large-scale namespace or repository rename.

Do not break existing scripts or reproducibility.

Trademark and final distribution naming verification remain outside this phase.

### 21. Documentation

Update:

- Core API documentation.
- Architecture documentation.
- Asset and dependency documentation.
- Project format documentation.
- Performance baseline.
- Phase roadmap.

Add an architectural decision record describing:

- Rig asset ownership.
- Linked character semantics.
- Override precedence.
- Rig revisioning.
- Dependency resolution.
- Compiled definition sharing.
- Make Unique behavior.
- Future animation binding compatibility.

Create:

`docs/development/PHASE_04_1_VERIFICATION.md`

Include exact build, test, benchmark and demo reproduction commands.

### 22. Non-goals

Do not implement:

- Phase 05 animation system.
- Humanoid or semantic rig mapping.
- Automatic animation retargeting.
- Weighted mesh deformation.
- Weight painting.
- Final professional editor redesign.
- Python embedding.
- MCP integration.
- Unity or Unreal runtime plugins.
- Cloud synchronization.
- Collaborative editing.
- Full asset version-control infrastructure.

Preserve the existing project scope.

### 23. Definition of done

Phase 04.1 is complete only when:

1. One reusable rig can be linked to multiple characters.
2. Character poses are independent.
3. Shared rig definitions are not unnecessarily duplicated.
4. Character-specific overrides work without mutating the source rig.
5. Compatible rig changes propagate safely.
6. Breaking changes are detected and handled explicitly.
7. Make Unique works correctly.
8. External rig references are portable and validated.
9. Save As works across project directories.
10. Existing project files remain readable.
11. All persistent operations use the Command API.
12. Previous functionality remains intact.
13. Automated tests pass on available configurations.
14. Performance and memory behavior are measured.
15. The shared rig demo is visually verified.
16. Future animation binding contracts are documented.

### 24. Final report

Provide a concise but technically complete report containing:

- Implementation summary.
- Architectural decisions.
- Files created and modified.
- API changes.
- Serialization and migration changes.
- Test results by configuration.
- Sanitizer results.
- Performance measurements.
- Memory measurements.
- Demo screenshots and file paths.
- Known limitations.
- Remaining platform verification.
- Exact reproduction commands.
- Phase 05 readiness assessment.

Do not hide incomplete functionality.

Do not claim unexecuted tests passed.

If an architectural blocker is discovered, document it before introducing a major incompatible redesign.

Stop after Phase 04.1.

Wait for explicit approval before starting Phase 05.

**End of specification.**