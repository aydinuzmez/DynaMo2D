# Command system

`Project::execute` accepts a tagged command or a span of commands. An optional `EditContext` checks selected document and expected revision before staging. Failures return a stable error code, readable detail and the zero-based command index when applicable.

Commands resolve references against the staged view. A staged failure discards all changes. Commit prepares replacements, edge changes, cache invalidation, history and event data before publishing the new revision. A group produces one history entry and one notification. An empty group is an error and a group with no net changes retains the previous revision.

Commands support create, subtree delete, rename, local transform update, reparent, metadata and settings updates, asset registration, asset removal and reference assignment. An ID allocated by a create command is returned on commit. Commands in a group can use IDs already known to the caller. In-group symbolic IDs are a future extension. UI, Python and MCP adapters must submit the same typed commands.

## Hierarchy insertion

`OrderObjects` stages cross-parent changes with the existing `ReparentObject` validation and transform rules. It assigns deterministic presentation ranks as part of the same journal transaction. A pure ordering edit emits an object change marked `hierarchy_changed` and `presentation_only`. It changes document history and dirty state. It preserves the master rig content revision and transform cache, since the rig compiler uses canonical traversal. The authoring hierarchy uses the explicit ordered-child query.

`DuplicateHierarchy` accepts disjoint selected roots and an optional name for a single root. The command allocates copy identities and remaps internal references in one draft. References to objects outside the selection remain valid in the source document. Copies of standalone fallback skins are regular skins, while copies of standalone constraints start disabled. Single-instance deformation bindings are copied with their owning object. The resulting records use the existing journal, validator and v6 format.
