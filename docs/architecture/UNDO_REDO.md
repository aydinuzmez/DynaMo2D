# Undo and redo

History tracks before and after values for affected objects, assets and metadata or settings. It does not copy the whole document for ordinary edits. Deleted subtrees require retaining their records for restoration. Undo and redo replay journal entries, update hierarchy and cache indexes, increment the revision and publish a grouped notification. New effective edits clear redo history.

Configure entry count and estimated bytes through `HistoryLimits`. The estimate includes journal data, map nodes and string/property capacity. It is not allocator or resident-memory accounting. The oldest undo entries are evicted to fit the configured budgets. An edit too large for the budget still commits and creates no retained undo entry.

For continuous editing, a host can accumulate a gesture preview outside the authoritative project and submit the final values as one command group. Gesture coalescing across separate commits is future work. History is local to the open session and is absent from project files.
