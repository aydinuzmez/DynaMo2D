# Editor UX model

Status: implemented and verified on native macOS ARM64 Release for the current editor panels,
grouped menus and Setup/Animate context candidate. Windows physical keyboard and mnemonic behavior
remain NOT VERIFIED. This document
records the UX decisions that complement [the editor visual system](EDITOR_VISUAL_SYSTEM.md); the
surface placement and visual tokens stay with UI design.

## Scope

This pass covers how an author moves through the Tools panel, Viewport panel, grouped top-level
menus, Shortcut Settings and viewport preferences:
flows, keyboard and pointer paths, focus order, shortcut discoverability, accessible names and
states, and action feedback. It does not change the Command API, `ActionRegistry` identifiers,
default shortcut bindings or the centralized `InputRouter` input model.

## Task flows

### Switch a tool from the Tools panel

- Pointer: click a visible tool button; the bound `ActionRegistry` action runs and the button shows
  its checked state for Setup/Animate, transform, mesh selection, warp and weight tools.
- Keyboard: Tab reaches the visible, enabled buttons in visual order (table below); Space/Enter
  activates the focused button.
- Discoverability: each button keeps its short visible label (`Move`, `Setup`, `Focus View`) as its
  accessible name and exposes the full action label plus the active shortcut hint in its tooltip and
  accessible description.
- Per-preset visibility stays intact: hidden tools are skipped by Qt focus traversal; disabled
  tools are skipped until their availability predicate becomes true.

### Switch viewport display options and run quick view actions

- Pointer: click a display checkbox or quick button. Checkbox state is owned by `Viewport`
  preferences through the registered display action, not duplicated in the widget.
- Keyboard: Tab traverses the seven display checkboxes, `Restore Defaults`, then the quick view
  buttons in grid order; Space toggles a checkbox or runs a focused button.
- `Restore Defaults` restores the display defaults, persists them and shows the status-bar message
  `Viewport display preferences restored to defaults` for 3000 ms.
- Quick actions remain momentary: they are never checkable and their tooltip/description includes
  the active shortcut hint when one is assigned.

### Switch Setup / Animate

- The Mode button shows the compact label `Setup` or `Animate` and remains checkable. Directly beneath
  the Mode row, a read-only single-line context label identifies the selected rig, preview character,
  active clip and any selection or compatibility qualifier. Setup distinguishes an edit rig from a
  linked or temporary pose preview; Animate identifies the active clip and owning rig and explains
  when the clip cannot animate an embedded preview.
- The context label is plain text, skipped by keyboard focus and right-elided at the panel width. Its
  tooltip and accessible name retain the full context. The Mode button's accessible name combines
  current mode, full context and destination, for example
  `Animate. Second rig · Idle. Switch to Setup.`, while its accessible description keeps the
  `Setup / Animate. Shortcut: <chord>` hint. Context refresh leaves the active clip, selection,
  project revision and undo/redo history unchanged; document replacement clears old identities and
  preserves the temporary Pose Mode preference.
- `Animation > Setup/Animate Mode` is absent from the menu because the panel owns the control;
  the action stays on `ActionRegistry`, keeps the default `cmd + TAB` binding and is listed in
  Shortcut Settings.

### Discover and change shortcuts

- Hovering or focusing a panel tool, display option or quick view button exposes the chord from the
  **active** profile in its tooltip and accessible description.
- Opening `Settings > Keyboard Shortcuts…` and accepting a profile change refreshes all panel hints
  through `ShortcutManager::binding_text`; Cancel keeps the previous hints unchanged.
- Unassigned actions show no shortcut suffix rather than an empty separator. Menu items do not set
  Qt `QAction` shortcuts because the editor dispatches bindings through its own `InputRouter`;
  shortcut labels in menus are a future discoverability follow-up.

### Navigate grouped menus

- Escape dismisses an open menu and returns focus to its parent menu or the viewport.
- Root commands stay at the top of each long menu; task submenus group the remaining one-shot
  commands in the order recorded in `EDITOR_VISUAL_SYSTEM.md`.
- All existing action ids, availability gating and shortcuts are unchanged, so a command moved into a
  submenu keeps its keyboard and Shortcut Settings path.

## Focus order

Explicit `QWidget::setTabOrder` chains codify the visual order inside each panel. Hidden or
disabled controls are skipped by Qt at runtime.

| Panel | Focus order |
|---|---|
| Tools | Mode -> Transform (Move, Rotate, Scale, Shear, Create) -> Mesh (Vertices, Edges, Faces, UV, Split Edge, Warp) -> Paint (Weights) -> View (Play Forward, Focus View), skipping the non-focusable context label and controls hidden by the preset or disabled by availability |
| Viewport | Grid -> Overlays -> Bones -> Bone Names -> Wireframe -> Nearest -> Light Background -> Restore Defaults -> Zoom To Fit -> Zoom To 100% -> Frame Selection -> Flip View Horizontally -> Reload Images |

Focus rings remain visible on every panel button, checkbox, reset button and dock header through the
existing stylesheet rules. The smoke checks verify traversal with synthetic Tab key events in a
native window; Windows focus behavior and screen-reader announcements remain pending.

## Accessible names and states

| Control | Accessible name | Accessible description |
|---|---|---|
| Tool / quick view button (non-checkable) | Visible short label, e.g. `Move` | Full action label, then `. Shortcut: <chord>` when assigned, e.g. `Translate. Shortcut: V` |
| Setup / Animate mode button | Current mode, full context and destination, e.g. `Animate. Second rig · Idle. Switch to Setup.` | Action label plus active shortcut hint, e.g. `Setup / Animate. Shortcut: cmd + TAB` |
| Authoring context label | Full plain-text context, e.g. `Rig: Second rig` | Non-interactive single-line label, skipped by Tab; tooltip carries the full mode/context/destination summary |
| Display checkbox | Visible option label, e.g. `Grid` | `Viewport display option.` plus `. Shortcut: <chord>` when assigned |
| Restore Defaults | `Restore Defaults` (matches visible label) | `Restore viewport display defaults` |
| Section headings | Descriptive heading text | Non-interactive label, skipped by Tab |

Checkable state follows the bound action, availability follows the `ActionRegistry` predicate, and
the `ShortcutManager::binding_text` lookup matches the same category/reference rule used by
`ShortcutManager::rebuild` so displayed hints and dispatched bindings cannot diverge.

## Feedback

- Tool and mode state: checked/pressed styling and checkable button state.
- Display changes: checkbox state synchronizes from `Viewport::display_preferences()` after every
  change and on dock visibility; preferences persist through `QSettings`.
- Restore Defaults: visible state reset plus the status-bar confirmation message above.
- Shortcut edits: the existing Shortcut Settings dialog validates conflicts, supports reset,
  import/export and profile switching; accepting updates panel hints immediately.
- Validation and error messages for existing dialogs are unchanged.

## Verification and platform limits

Native macOS ARM64 Release evidence for this pass:

- `foundation_editor --workspace-smoke` exit 0: verifies stable dock placement, action binding,
  preference synchronization, accessible names/descriptions, profile-refreshed shortcut hints,
  explicit Tools/Viewport Tab order, Restore Defaults status feedback, panel-owned menu
  deduplication and grouped top-level menu structure.
- `foundation_editor --preferences-smoke` exit 0: keyboard access, Cancel, persistence and Restore
  Defaults for viewport preferences.
- `foundation_editor --authoring-context-smoke` exit 0 at the default scale and
  `QT_SCALE_FACTOR=0.5`: duplicate rig/clip names, multi-rig selection, stable active clip
  ownership, temporary pose and linked preview contexts, incompatible clip preview feedback,
  long HTML-like plain-text names, bounded label width, full accessible metadata, document
  replacement and unchanged revision/history. This is Qt accessible-property coverage; a
  screen-reader announcement audit is not claimed by this test.
- `foundation_input_tests`: `Input.ShortcutHintMatchesReferenceAndUpdatesWithProfile` passes,
  covering reference matching, empty lookups, profile updates and reset alongside the existing
  input tests.
- Serial native editor suite `ctest --test-dir build/mac-arm64-editor-release -R '^editor\.' -E 'gpu'
  --output-on-failure -j 1`: 27/27 passed.
- `python3 -m unittest tests.test_ui_designer`: 14/14 passed.

Limits and unverified areas:

- Windows native keyboard traversal, mnemonics and screen-reader behavior are NOT VERIFIED.
- A full VoiceOver/Narrator announcement audit has not been performed; current evidence asserts
  Qt accessible properties and synthetic focus traversal in the native smoke test.
- The logo menu shows active profile hints for direct project commands. The input router handles the bindings. Nested menus retain their existing labels.
- The icon set remains a UI design follow-up; panel buttons are text-only by design.

## Command search, Add and item menus (#312)

- **Search Commands** opens from the project bar or logo menu. Type to filter by label or location. Up, Down,
  Page Up and Page Down move through results while the text field keeps focus. Return runs the selected
  command after the dialog closes. Escape closes it without running anything.
- Unavailable results stay selectable, are dimmed and state the reason, such as `Select a slot`. Return does
  nothing on them.
- **+ Add** in the hierarchy lists create commands under Bones, Artwork, Constraints, Character and Motion.
  Disabled entries explain the requirement in a tooltip.
- The item menu opens with right click, the context menu key or the button on the current row. It adds the
  commands for one selected object's type. Existing entries and their order are unchanged.
- `editor.command_search` has no default shortcut. It can be assigned in Shortcut Settings.

Physical input, focus restoration in a live window, screen readers and Windows are NOT VERIFIED.

## Implementation map

- `editor/input/input.hpp` / `input.cpp`: `ShortcutManager::binding_text` for active-profile hint
  lookup.
- `editor/application/workspaces.cpp` / `.hpp`: panel `make_button` accessible properties,
  `AuthoringContextLabel`, `set_authoring_context`, explicit `setTabOrder` chains,
  `sync_shortcut_hints`, reset feedback and `exercise_panels` UX checks.
- `editor/application/rig_controls.hpp`: `publish_authoring_context` from the Inspector/clip refresh
  path and `on_authoring_context` callback wiring.
- `editor/application/main.cpp`: `exercise_authoring_context` native fixture and callback registration.
- `editor/application/shortcut_settings.cpp` / `.hpp`: optional profile-change callback after the
  shortcut dialog closes.
- `editor/application/main.cpp`: initial hint sync after saved-profile load and callback wiring.
- `tests/input_tests.cpp`: shortcut hint lookup coverage.

## Approved editor refinements (#311)

Show actionable prerequisites without adding tab stops. Guide empty Dopesheet users to choose a rig and clip. Provide plain text accessibility metadata and mirror the viewport tool independently of keyboard focus. Preserve existing direct input, Last Tool and saved layouts.

## Timeline review (#311)

Retain shortcuts, shared command history and both timeline views. Expose selected key time, numeric value and interpolation with accessible names. Reflect active shortcut bindings, disabled states and keyboard focus.

### Channel navigation (#311)

Expose the visible curve channels in Graph. Retain Dopesheet hierarchy, events, selection and keyboard navigation when switching back.

### Timeline interaction follow-up (#311)

Identify the selected channel in the key dialog and describe normalized Bézier handles. Distinguish current time, key selection and object count. Preserve tab focus and keyboard access to the active surface.

### Timeline keyboard and selection follow-up (#311)

Keep Interpolation reachable between Value and the first enabled handle in both directions. Identify the viewport selection count as objects.

## In-window project menu (#311)

Keep project commands accessible from the logo in both modes. Preserve shortcut profiles, command identity, mode restrictions, checked states, recent projects, recovery, dirty document prompts and native application services. Open by pointer, Enter, Space or Down. Use native menu navigation and nested Escape dismissal. Restore trigger focus on keyboard cancellation. When DynaMo loses application activation, dismiss the entire popup menu chain without invoking a command or reclaiming focus from the new foreground application. Keep commands reachable when quick buttons collapse. Dismiss About with Escape or the native close button. Quit and Command+Q follow normal document close confirmation. Preserve Windows Alt and F10 access, text input and platform window controls.
