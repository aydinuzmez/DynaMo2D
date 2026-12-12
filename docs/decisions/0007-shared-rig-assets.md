# ADR 0007 — Shared rig assets

Reuse the skeleton root ID as the embedded rig asset identity. Keep linked characters in the same project journal as the rig. A link stores the root ID and sparse properties keyed by bone ID. Staged validation checks dependencies against the post-transaction hierarchy. Compiled definitions remain immutable. Each runtime pose owns its own mutable state.

Existing skeletons retain their IDs and legacy appearance. Linked characters select an authored skin independently. Store linked character records in a distinct JSON schema version so older readers reject the new authoring construct safely.

The effective setup begins with base bone affine transforms, lengths and constraint values, then applies sparse overrides before creating a pose. Skin and region switches are per-instance inputs and share compiled bone data. Identical effective setup variants share the same immutable definition. A rig revision changes on subtree edits and is reported with committed changes. Cached variants for other roots survive. Old poses keep their own snapshot until explicitly replaced.

An external character's asset registration supplies the relative source file. The pin specifies source document identity and saved revision. The source must provide a direct skeleton root. Resolution stops at that root, so it cannot recurse through characters in the source. A refresh loads and validates new content explicitly before updating the dependent document through a guarded command.

Make Unique makes an embedded skeleton copy with fresh object IDs, remaps skin and constraint references, bakes supported overrides and preserves appearance fallback. Embedded copies reuse texture registrations. External copies register or reuse relative image references without copying files. The character ID is retained. A copied rig is a new animation binding target. Future tracks will address a rig ID plus a persistent bone ID. Compatible edits preserve that pair. Make Unique will require an explicit old-to-new mapping for future clip rebinding. No animation tracks are stored in this phase.

Save As resolves each registered dependency to a canonical file and rebases its path from the new directory before staged replacement. It starts a new editing session for the relocated copy. Packaging dependencies into a self-contained bundle is a separate future operation.
