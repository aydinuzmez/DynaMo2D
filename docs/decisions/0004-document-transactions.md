# ADR 0004 — Document ownership and transactional editing

Accepted. A session owns one document on one thread. Host adapters query copies and submit commands with an optional document identity and expected revision. The authoring registry holds concrete records. Runtime snapshots own dense records with snapshot-scoped handles. Future authoring types can use independent stores.

Commands stage touched records and hierarchy edges. Validation reads the staged view. Commit publishes only after preparation succeeds. History stores the changed records, with entry and estimated-byte budgets. A failed transaction publishes no events. Undo and redo produce new revisions and preserve persistent identifiers. Presentation and transports remain clients of the core.

Version 1 authoring files use a separate JSON adapter with the pinned MIT-licensed nlohmann JSON port. A SAX validation pass detects duplicate members and enforces depth before the regular DOM parser builds the data. This avoids the repeated parent-array scan observed in callback-mode parsing on large flat project arrays. The editor and dependency-free core build can use the model without the JSON header.
