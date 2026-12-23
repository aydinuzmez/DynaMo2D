# Undo and redo

History tracks before and after values for affected objects, assets and metadata or settings. It does not copy the whole document for ordinary edits. Deleted subtrees require retaining their records for restoration. Undo and redo replay journal entries, update hierarchy and cache indexes, increment the revision and publish a grouped notification. New effective edits clear redo history.

Configure entry count and estimated bytes through `HistoryLimits`. The defaults are 1000 entries and 256 MiB. The estimate includes journal data, map nodes and string/property capacity. It is not allocator or resident-memory accounting. The oldest undo entries are evicted to fit the configured budgets. An edit too large for the budget still commits and creates no retained undo entry.

For continuous editing, a host can accumulate a gesture preview outside the authoritative project and submit the final values as one command group. Gesture coalescing across separate commits is future work. History is local to the open session and is absent from project files.

## Measured size of one step

`ProjectHistoryKeyEdit` in `benchmarks/project_benchmarks.cpp` changes one key again and again. Measured on macOS ARM64 Release on 2026-12-23:

| Keys in the clip | Estimated size of one step | Steps kept by the defaults |
|---|---|---|
| 360 | 65 kB | 1000 |
| 2,400 | 427 kB | 627 |
| 21,600 | 3.8 MB | 69 |

A key edit is large because the journal keeps the whole clip before and after it. Edits of a mesh keep the whole mesh in the same way. Moving or renaming one bone takes about 1 kB. In a separate measurement on that day, the memory in use grew 7 to 20 percent more than the estimate. Keeping only the changed track or vertices is future work.
