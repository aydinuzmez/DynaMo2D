# Project model

A project contains document identity, revision, named object records, project metadata, string settings and a reference-only asset registry. An object contains its ID, optional parent, local affine transform and optional asset reference. An ordered edge index keys parent and child IDs. Roots use the invalid sentinel as their parent. Traversal is iterative depth-first, parent-first, with siblings ordered by persistent ID.

Edits reject nonexistent parents, cycles and broken references. Subtree deletion is explicit. Reparenting preserves local or world transforms as requested. Preserve-world reparenting computes the old world transform from the transaction's staged state and requires an invertible destination parent. Zero scale is valid for authoring. A world evaluation that exceeds finite range reports an error.

World transforms cache by object ID. Parent or local-transform changes invalidate only the affected subtree. Rename and metadata edits retain cached world values. Object lookup uses an ordered tree. Child enumeration is a range lookup plus the number of children. World evaluation uses cached ancestors where available.

Assets have typed IDs, normalized UTF-8 project-relative paths and string metadata. Exact normalized duplicate paths are rejected case-sensitively. Filesystem aliases and case folding are platform-dependent. A referenced asset cannot be removed until the reference is cleared. Missing-file inspection checks file presence without loading image content. Filesystem operations belong to trusted hosts.

The revision increments on each committed edit, undo or redo. Dirty state uses a logical checkpoint independent of revision, so undo to the saved content clears dirty state when no new ID allocation scope needs saving. Only successful save marks a checkpoint.

The presentation hierarchy has an independent sibling-order query. Constraint ordering continues to use constraint order and ID. Slot rendering uses slot draw order and ID. Compiled bones follow canonical parent-first traversal. Reordering siblings updates the document without changing those evaluation sequences.
