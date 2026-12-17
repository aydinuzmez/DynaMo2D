# Phase 04.1 consolidated acceptance audit

5 December 2026. PASS means the stated scope has working evidence. PARTIAL means behavior or verification remains. FAIL means a tested criterion did not hold. NOT VERIFIED means the evidence or environment was unavailable.

## Original acceptance criteria

| # | Requirement | Status | Evidence and limits |
| --- | --- | --- | --- |
| 1 | Reusable master rig linked from multiple characters | PASS | Beacon, Ember, Twilight and Surveyor reference the same embedded rig ID in the relocated demo. |
| 2 | Independent runtime poses | PASS | The SharedRig test changes one of two instances sharing a definition and observes separate evaluated transforms. An older instance retains its snapshot. |
| 3 | Share compiled definitions for equivalent setups | PASS | The test asserts shared definition ownership. Setup and constraint overrides form variants. Appearance is resolved separately. |
| 4 | Sparse overrides preserve the source rig | PASS | Tests cover bone setup and length, then reset to inheritance. Surveyor shows an image override, region offset and different bone proportion. Image overrides address existing region IDs. |
| 5 | Compatible master rig updates propagate | PASS | A master bone rename advances the rig stamp, publishes the changed root and creates a new definition. The earlier snapshot remains usable. |
| 6 | Breaking rig revisions are handled explicitly | PASS | A local delete of an overridden bone leaves the revision unchanged. External stale pins are rejected. Refresh preserves valid overrides and rejects missing required bones. |
| 7 | Make Unique | PASS | Local and external tests verify new identities, baked setup and undo/redo. Later source edits leave the unique setup unchanged. |
| 8 | Portable, validated external rig references | PASS | The relocated demo resolves its relative, pinned reference. Tests cover missing and stale sources, refresh and external materialization. Resolution stops at the referenced skeleton root. |
| 9 | Cross-directory Save As | PASS | The relocated DynaMo project opens with zero missing assets. A failed save leaves its destination absent. The relocated copy starts with empty undo history. |
| 10 | Existing project files remain readable | PASS | Legacy v1 and Phase 04 v2 tests pass. The generated v3 project is byte-identical after decode and re-encode. |
| 11 | Persistent operations use the Command API | PASS | Editor and CLI edits use project commands. External refresh and materialization validate before submission. Save As serializes a relocated copy. |
| 12 | Previous functionality remains intact | PASS | Existing project, edit, rig and renderer workflows pass on the tested automated configurations. |
| 13 | Automated tests pass on available configurations | PASS | The fresh matrix below covers native macOS, Rosetta headless and default ASan/UBSan. |
| 14 | Performance and memory measured | PASS | The Release baseline covers 1, 10, 100 and 1,000 linked characters. A fresh 1,000-character spot check is listed below. |
| 15 | Shared-rig demo visually verified | PASS | Fresh Metal captures show the four linked appearances, the pinned external character and the unique copy. |
| 16 | Future animation binding contract documented | PASS | Tracks can target stable rig and bone IDs. A unique copy needs an explicit old-to-new ID map. |

### Additional original workflow checks

| Requirement | Status | Evidence and limits |
| --- | --- | --- |
| Duplicate Rig | PASS | The automated test asserts a new rig ID and a remapped bone identity. |
| Deterministic serialization and structural validation | PASS | Fresh v3 CLI round-trip matched the relocated project byte for byte. Tests cover malformed documents, unsupported versions and stable references. |
| Undo/redo and transaction integrity | PASS | Tests cover local and external Make Unique undo/redo, rejected breaking updates and existing editing transactions. |
| Minimal editor workflows | PARTIAL | Link, preview, refresh, setup override editing and Make Unique are available. The viewport shows one character at a time. Complete linked skin authoring and self-contained packaging remain open. |
| Windows x64 compilation and D3D12 hardware | NOT VERIFIED | Local verification covers macOS ARM64 and Rosetta headless. |

[Original specification](../phases/PHASE_04_1.md) · [Shared rig architecture](../architecture/SHARED_RIG_ASSETS.md)

## Input addendum acceptance

| Requirement | Status | Evidence and limits |
| --- | --- | --- |
| Centralized InputRouter, ShortcutManager and ActionRegistry | PASS | Editor router, pre-parsed shortcuts and stable handlers are wired to the native application. Pointer events feed the viewport gesture handler. |
| Existing actions use stable IDs | PASS | Registered menu and keyboard actions share handlers. Rig edits continue through the project Command API. |
| Historical default shortcut profile | PASS | At this checkpoint the application bundled the supplied macOS baseline. Native tests exercise those defaults. |
| Entire supplied reference preserved | PASS | The 431-line file is byte-identical to the supplied file. Tests and the matrix cover 394 actions in 15 sections. |
| Available editor functionality is bound | PASS | Native smoke covers tools, undo/redo, both deselect keys and one selection group. The matrix differentiates verified and unverified bindings among the 56 connected entries. |
| Multiple, empty, case-sensitive, punctuation and keypad bindings | PASS | Automated parser and matching tests cover the supplied alternatives, empty entries, case, quoted punctuation and keypad distinction. |
| Modifiers, physical keys and keyboard layouts | PARTIAL | Qt macOS Command mapping is exercised. Physical-key compatibility, independent Windows bindings and multiple hardware layouts remain open. |
| Context precedence, conflicts, text and modal isolation | PASS | Tests cover precedence, equal-context conflict suppression, text and modal isolation, repeat suppression and focus interruption. |
| Future contexts and temporary tools | PARTIAL | Context types are present. Editor tests exercise hold/release, interruption and previous-tool switching. Animation and specialist contexts await their features. |
| Import, diagnostics, profile export and reset | PASS | Unknown entries are preserved. CLI export and re-import round-trip. Reset restores the immutable default. Professional profile management UI remains Phase 07 scope. |
| Existing viewport interaction compatibility | PARTIAL | Tested DynaMo behavior includes right click versus right drag and gesture classification. Hardware trackpad gestures, transform modifiers, scale-tool parity and exact reference editor interaction comparison remain open. |
| Existing workflows and automated input regression | PASS | Standalone input tests and the Metal input smoke pass alongside the prior editor suites. |
| Compatibility matrix and future phase tracking | PASS | Every reference action is tracked. Keyboard and pointer evidence are separate. |
| Full reference editor 4.3.00 behavior | NOT VERIFIED | The exact editor binary was unavailable. The audit verifies the supplied binding file and tested DynaMo behavior. |
| Windows shortcut and device compatibility | NOT VERIFIED | Windows input and hardware tests were unavailable. |

### Reference provenance

The user supplied hotkeys-1.txt from their local reference editor settings directory and designated it as the authoritative macOS baseline. The checked-in reference and supplied file share SHA-256 **7230754be818d62f0a119bf14e6a3ddc5d8ac24789581218eabef3e4b981808b**. The file contains no version metadata that establishes the generating editor or factory-default status. The local log identifies **reference application launcher 4.3.00** and **reference editor 4.3.39-beta**. The local cache did not contain the exact 4.3.00 editor binary. The 4.3.00 label designates the requested compatibility target.

The original reference is now in the private archive. [Compatibility matrix](../design/INPUT_COMPATIBILITY.md) · [Input architecture](../architecture/EDITOR_INPUT.md)

## Fresh regression and sanitizer matrix

| Configuration | Result | Status |
| --- | --- | --- |
| macOS ARM64 headless Debug | 34/34 | PASS |
| macOS ARM64 headless Release | 34/34 | PASS |
| macOS ARM64 headless RelWithDebInfo | 34/34 | PASS |
| macOS ARM64 headless ASan/UBSan | 34/34 | PASS |
| macOS ARM64 desktop Debug | 43/43 | PASS |
| macOS ARM64 desktop Release | 43/43 | PASS |
| macOS ARM64 desktop ASan/UBSan | 43/43 | PASS |
| macOS x64 headless Debug under Rosetta | 34/34 | PASS |

Desktop runs include eight Metal tests. ASan used default checks and UBSan used halt-on-error. Pinned prebuilt dependencies, including Dawn, remain outside sanitizer instrumentation. [Reproduction commands](PHASE_04_1_VERIFICATION.md) · [Audit logs and captures](../../build/phase04_1/acceptance)

## Performance and visual evidence

The original Apple M4 Pro ARM64 Release baseline covers 1, 10, 100 and 1,000 linked characters and reports median, P95 and P99. The fresh spot check used the existing 32-bone fixture and 10 repetitions with a 0.02 s minimum. The table reports medians of repetition CPU timings for 1,000 characters.

| Workload | CPU median |
| --- | ---: |
| Resolve identical setups | 68.8 µs |
| Resolve distinct setups | 2,310 µs |
| Initialize poses | 382 µs |
| Forward kinematics | 257 µs |
| Two-bone IK | 626 µs |
| Edit the master and resolve its links | 157 µs |
| Make one character unique | 107 µs |
| Encode JSON | 2,324 µs |
| Decode JSON | 4,243 µs |

Peak process RSS was 14.59 MiB with 4,864,000 bytes of pose transform payload for a 1,000-instance pool. The process fixture includes retained and timed pose pools. The shortcut lookup fixture measured 4.97 ns per matching lookup. This is lookup-only timing. [Full performance baseline](PERFORMANCE_BASELINE.md#phase-041-linked-characters) · [Raw spot-check results](../../build/phase04_1/acceptance/bench.json)

The relocated demo reopened with zero missing assets. Its four master-linked characters are [Beacon](../../build/phase04_1/acceptance/demo.MAXGfl/Beacon.png), [Ember](../../build/phase04_1/acceptance/demo.MAXGfl/Ember.png), [Twilight](../../build/phase04_1/acceptance/demo.MAXGfl/Twilight.png) and [Surveyor](../../build/phase04_1/acceptance/demo.MAXGfl/Surveyor.png). Surveyor and its unique copy produced byte-identical Metal PNGs. Their serialized rig IDs differ.

## Phase 05 readiness

The macOS rig core passes the 16 original acceptance criteria in the tested scope and is ready to serve as the Phase 05 foundation when approved. Input parity remains partial. Exact reference editor 4.3.00 interaction comparison, physical trackpad and keyboard-layout testing, and Windows x64 compilation and D3D12 hardware verification remain open. No Phase 05 implementation began.
