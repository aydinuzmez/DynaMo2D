# Object identity

Object, asset and document IDs are distinct C++ types. The zero sentinel denotes no reference and never identifies a record. An object or asset ID combines a random 64-bit allocation scope and a monotonic 64-bit sequence. A loaded project retains record IDs and selects an unused scope for new allocations. The file records issued scopes in the order of issue, even after every record from a scope is deleted. Commands check for collisions and file loading rejects duplicate IDs.

A delete removes lookup access. Undo restores the original record and ID. Committed identifiers are never recycled within a live session. Reopening a saved lineage excludes every previously issued scope recorded in that file. Independently forked sessions that have not exchanged changes rely on probabilistic scope uniqueness.

File and wire IDs use 32 lowercase hexadecimal digits with scope first and sequence second. Runtime snapshot handles carry an owner token and dense array index. They resolve only against the issuing snapshot and safely reject expired, moved-across-snapshot or out-of-range handles. A snapshot intentionally preserves the revision it represents after document edits.

A persistent key costs 16 bytes before registry node overhead. Ordered comparison gives reproducible traversal and logarithmic lookup. Dense snapshot iteration avoids registry lookups for consumers that need all records.
