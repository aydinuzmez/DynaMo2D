# Undo and redo

History tracks before and after values for affected objects, assets and metadata or settings. It does not copy the whole document for ordinary edits. Deleted subtrees require retaining their records for restoration. Undo and redo replay journal entries, update hierarchy and cache indexes, increment the revision and publish a grouped notification. New effective edits clear redo history.

Configure entry count and estimated bytes through `HistoryLimits`. The defaults are 1000 entries and 256 MiB. The estimate includes journal data, map nodes and string/property capacity. It is not allocator or resident-memory accounting. The oldest undo entries are evicted to fit the configured budgets. An edit too large for the budget still commits and creates no retained undo entry.

For continuous editing, a host can accumulate a gesture preview outside the authoritative project and submit the final values as one command group. Gesture coalescing across separate commits is future work. History is local to the open session and is absent from project files.

## Step names

`undo_description()` and `redo_description()` name the next step. An edit can bring its own name in `EditContext::description`. Otherwise the name joins the command with the kind of the changed objects, such as Edit Slot or Delete Bones. A step with several kinds says Objects. A step with several commands is named after its new objects, or after the one kind that it changes, and is called Edit Project in other cases. The Undo and Redo menu items and buttons show these names.

## What a clip edit keeps

An edited clip is stored as a `ClipDelta` (`engine/scene/clip_delta.hpp`): its settings on both sides, the changed range of keys in each changed track, the added and removed tracks with their places, and the changed range of events. Undo and redo rebuild the other side from the current clip, and only then publish it. An edit that touches every key, such as retiming a whole clip, still keeps all of them. Reordered tracks count as replaced. Other records, including meshes, are kept whole before and after an edit.

## Measured size of one step

`ProjectHistoryKeyEdit` in `benchmarks/project_benchmarks.cpp` changes one key again and again. Measured on macOS ARM64 Release on 2026-12-23:

| Keys in the clip | Whole clips | Changed parts only | Steps kept by the defaults |
|---|---|---|---|
| 360 | 65 kB | 1.6 kB | 1000 |
| 2,400 | 427 kB | 1.6 kB | 1000 |
| 21,600 | 3.8 MB | 1.6 kB | 1000 |

Undo rebuilds the clip and takes longer for it. In a separate measurement with 21,600 keys it rose from 0.10 ms to 0.25 ms. Moving or renaming one bone takes about 1 kB. Moving one point of a mesh with 1,024 points takes 578 kB. Keeping only the changed vertices is future work.
