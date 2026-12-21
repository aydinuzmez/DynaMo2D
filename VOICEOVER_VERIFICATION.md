# DynaMo VoiceOver verification

**Overall result: PARTIAL.** Live macOS accessibility metadata and selected forward and reverse keyboard-focus paths were observed. Fifty-one VoiceOver announcements passed the observed focus check. The Diagnostics category selector and the sampled Hierarchy item have partial announcement results. Other control announcements remain **NOT VERIFIED**. No panel has a complete screen-reader pass.

## Build and method

- December 21, 2026. macOS 26.6.1 (25G76), ARM64, Release. Local and remote `develop` both resolved to `2e8618ac719b54bb3b9dba44bfd115e9a3da5a93`.
- `ninja -C build/mac-arm64-editor-release foundation_editor` exited 0. Confirmed an ARM64 Mach-O and the running bundle path. Because several installed builds shared the app identity, the accepted observations were made against a separately launched, unmodified copy of the requested bundle. Its executable SHA-256 matched the build output, `6c8541aa5ef497e2e3139aba8e420f42b35736e70abe9ce951102b5081534f4b`. Exploratory observations from other editor instances were excluded.
- Enabled VoiceOver in System Settings and observed the switch on and the VoiceOver process running during the confirmed Hierarchy and cross-dock focus probes. Sent Tab and Shift+Tab to the live application and read the focused macOS accessibility element after each key. Physical keyboard delivery was outside these probes. Later panel snapshots supply accessibility-tree observations only.
- The session rejected system audio recording. VoiceOver Utility showed the caption panel enabled, but the editor-window captures yielded no readable VoiceOver captions. The last-spoken-phrase shortcut left the previous clipboard contents in place, so it yielded no transcript. VoiceOver modifier navigation and cursor order remain unverified. [Apple caption panel guide](https://support.apple.com/guide/voiceover/use-the-braille-and-caption-panel-unac078/mac) · [Apple last-spoken-phrase guide](https://support.apple.com/my-mm/guide/voiceover/vo2725/10/mac/26)
- The source contains 97 `setAccessibleName` calls in `editor/`. The call count is a source inventory. Control names below are live accessibility-tree values. Windows/Narrator and high-DPI verification are outside this run.

## Panel results

PARTIAL means the panel has direct evidence for some requested checks and still has open coverage. PASS requires observed speech and the applicable keyboard workflow. FAIL requires a reproduced failure of the tested workflow.

| Surface | Result | Live observation | Open coverage or gap |
| --- | --- | --- | --- |
| Main menu | PARTIAL | Observed DynaMo, File, View, Rig, Animation, Settings, Mesh, Views and Workspace. Opened Settings and Views. | Edit, Setup, Animate, Tools and Help were absent as top-level entries in this build. The sampled VoiceOver menu-bar command left the Animation channels caption visible. Spoken menu labels, submenu navigation and menu activation by keyboard remain unverified. |
| Tools | PARTIAL | Mode control exposed as a checkbox, named “Setup. No rig selected. Switch to Animate.” Move exposed “Translate” and V. Focus View was named. Create, Vertices, Edges, Faces, UV, Split Edge and Weights were present and disabled in the sampled context. | Context text was exposed with a raw HTML description and its AX value included the adjacent “Transform tools” heading. Verified the enabled Tools focus path in both directions in the follow-up. The Setup mode, Move and Focus View announcements were verified as shown below. Other Tools speech, mode-state change and enabled variants of the disabled tools remain open. |
| Viewport | PARTIAL | Viewport Display exposed named checkboxes for grid, selection overlays, bones, bone names, wireframe, nearest-neighbor filtering and lighter background. Restore Defaults, Zoom To Fit, 100%, Frame Selection, Flip Horizontally and Reload Images appeared. Selecting Amber in Hierarchy updated the status bar to “1 selected” with the object name. | No separately named canvas or selectable canvas-object node appeared in the observed tree. Verified the display controls and quick actions in both directions in the follow-up, and captured their VoiceOver captions in the sampled states. Direct canvas selection, canvas keyboard focus and spoken selection feedback remain open. |
| Animation | PARTIAL | Exposed Dopesheet and Graph tabs. Switched to Graph. Observed Animation panel menu, Key visibility, Key display options, Timeline zoom, Animation time range and transport roles for Clip Start, Previous Key, Reverse, Play, Pause, Restart, Next Key, Clip End and Repeat. | No individual curve or keyframe nodes appeared in the sampled Graph tree. Both views reached Animation channels and then Tools, with unidentified focus stops in between. No named transport control was observed on either sampled Tab path. Populated clip, scrub/ruler, individual key navigation and transport state changes remain open. |
| Inspector | PARTIAL | Selecting Amber populated Selected object name and named numeric steppers for Local X, Local Y, Rotation (deg), Scale X, Scale Y and Shear X. Local X exposed 61 and Local Y exposed −35. | Verified the displayed object-name and transform fields in both directions in the follow-up. Captured field captions in this selection. Drag labels, edit feedback and rig-specific properties remain open. |
| Hierarchy | PARTIAL | Search hierarchy, All types, Project hierarchy and named item cells appeared. Verified the bidirectional sequence below. Down focused Amber and updated the selection count to 1. | Row wrappers repeated “Project hierarchy” and held item names in child cells. The sampled row caption included the name Amber and a generic group role. Kind, hierarchy level, selection state, expand/collapse and filter feedback remain open. |
| Settings and Diagnostics | PARTIAL | Editor Preferences exposed named steppers for ghost counts, spacing, opacity, key display and playback speed, color text fields, and OK, Cancel and Restore Defaults. Initial focus reported Past ghosts. Diagnostics exposed Filter diagnostics, category selector currently labeled “All”, Clear diagnostics and a list named Editor diagnostics. | The VoiceOver-enabled pass reached all eight Editor Preferences fields and all three dialog buttons. Diagnostics Tab moved between the filter and list, skipping the category selector and Clear diagnostics on the sampled path. With VoiceOver enabled, Tab reached the category selector and Clear diagnostics. The caption for the category omitted its purpose. Populated diagnostics, other settings dialogs and preference validation remain open. |
| Dock panels | PARTIAL | Named dock action buttons appeared for Hierarchy, Inspector, Tools, Viewport, Animation and Diagnostics. Focus reached the Viewport tab and Hierarchy dock actions. | A second tab group appeared without a label and received focus. Dock drag, reordering, floating and dock-action menu keyboard operation remain open. |

## Confirmed keyboard focus

These paths were observed in the live editor with VoiceOver enabled.

| Input | Observed focus sequence |
| --- | --- |
| Tab | Search hierarchy → All types → Turquoise item cell |
| Shift+Tab | Turquoise item cell → All types → Search hierarchy |
| Down | Turquoise item cell → Amber item cell. Inspector populated and the selection count updated. |
| Tab | Reload Images → Viewport tab → unlabeled tab group → Rig hierarchy dock actions → Search hierarchy |
| Shift+Tab | Search hierarchy → Rig hierarchy dock actions → unlabeled tab group → Viewport tab → Reload Images |

## Follow-up keyboard test in DynaMo

The follow-up used the same Release process and stayed in DynaMo. A Command+F5 attempt from the editor did not establish that VoiceOver started. The post-test process check found no VoiceOver process, and the editor-window screenshot contained no VoiceOver caption panel. These rows therefore record application keyboard focus only.

| Surface | Verified Tab path | Verified Shift+Tab path and limitations |
| --- | --- | --- |
| Tools | Setup mode → Move → Focus View → Viewport dock actions | Reversed through each stop. An additional stop between Tools dock actions and Setup was reported only as the main DynaMo window. |
| Viewport Display | Viewport dock actions → Show grid → Show selection overlays → Show bones → Show bone names → Show wireframe → Use nearest-neighbor texture filtering → Use lighter viewport background → Restore Defaults → Zoom To Fit → 100% → Frame Selection → Flip Horizontally → Reload Images | Reversed across the same controls. Frame Selection was enabled with Amber selected. |
| Inspector | Selected object name → Local X → Local Y → Rotation (deg) → Scale X → Scale Y → Shear X → Animation dock actions | Reversed across the same controls. Mapped selected editor text to the unique values exposed by the named fields, rather than inferring focus from widget order. |
| Animation, Graph | Animation dock actions → Animation channels → one unidentified stop → Tools dock actions | Reversed through the same boundary. The stop produced no focused element or selected text in the readback. |
| Animation, Dopesheet | Animation dock actions → Animation channels → two unidentified stops → Tools dock actions | Reversed through both unidentified stops and the channel outline. The empty channel outline and hidden clip-dependent controls limit this result. |
| Diagnostics | Filter diagnostics → Editor diagnostics list → Rig hierarchy dock actions → Search hierarchy | Reversed through the same controls. Category and Clear diagnostics were skipped between filter and list. |
| Editor Preferences | Past ghosts → two number fields each showing 1 → Ghost opacity (%) → Past ghost color → Future ghost color → Key display → Playback speed → Past ghosts | Reversed across the same values and wraparound. The two equal-value stops could not be individually identified from the focus readback. OK, Cancel and Restore Defaults were skipped in both directions in this session. |

Complete VoiceOver caption verification remains open across every panel. Menu keyboard navigation, canvas keyboard focus, disabled-tool variants, clip-dependent animation controls and dock dragging remain open.

## VoiceOver caption evidence

Captured the macOS desktop with the audited Release build in the foreground. Read the caption directly from the full-screen capture. The mode switch was in Setup with no rig selected.

| Control | Caption as shown | Result |
| --- | --- | --- |
| Tools → Setup / Animate | “Setup. No rig selected. Switch to Animate., unticked, tickbox” | PASS for the Setup state. VoiceOver included the mode, selection context, action prompt, unchecked state and control role. The caption includes an extra comma after the final period. |
| Tools → Move | “Move, button” | PASS. The full-screen capture taken as Tab moved focus to Move showed the control name and role. |
| Tools → Focus View | “Focus View, button” | PASS. The full-screen capture taken as Tab moved focus to Focus View showed the control name and role. |
| Viewport dock actions | “Viewport dock actions, button” | PASS for the observed focus and state. |
| Show grid | “Show grid, ticked, tickbox” | PASS for the observed focus and state. |
| Show selection overlays | “Show selection overlays, ticked, tickbox” | PASS for the observed focus and state. |
| Show bones | “Show bones, ticked, tickbox” | PASS for the observed focus and state. |
| Show bone names | “Show bone names, ticked, tickbox” | PASS for the observed focus and state. |
| Show wireframe | “Show wireframe, unticked, tickbox” | PASS for the observed focus and state. |
| Use nearest-neighbor texture filtering | “Use nearest-neighbor texture filtering, unticked, tickbox” | PASS for the observed focus and state. |
| Use lighter viewport background | “Use lighter viewport background, unticked, tickbox” | PASS for the observed focus and state. |
| Restore Defaults | “Restore Defaults, button” | PASS for the observed focus and state. |
| Zoom To Fit | “Zoom To Fit, button” | PASS for the observed focus and state. |
| 100% | “100%, button” | PASS for the observed focus and state. |
| Frame Selection | “Frame Selection, button” | PASS for the observed focus and state. |
| Flip Horizontally | “Flip Horizontally, button” | PASS for the observed focus and state. |
| Reload Images | “Reload Images, button” | PASS for the observed focus and state. |
| Viewport dock tab | “Viewport, tab, 1 of 1” | PASS for the observed focus and state. |
| Animation dock tab | “Animation, tab, 1 of 2” | PASS for the observed focus and state. |
| Diagnostics dock actions | “Diagnostics dock actions, button” | PASS for name and role. |
| Filter diagnostics | “Filter diagnostics, edit text” | PASS for name and role. |
| Diagnostics category selector | “All, menu button” | PARTIAL. The caption gives the current value and role. It omits the category filter purpose. |
| Clear diagnostics | “Clear diagnostics, button” | PASS for name and role. |
| Editor diagnostics | “Editor diagnostics, list” | PASS for the empty list name and role. |
| Rig hierarchy dock actions | “Rig hierarchy dock actions, button” | PASS for name and role. |
| Search hierarchy | “Search hierarchy, edit text” | PASS for the observed focus and state. |
| Hierarchy type filter | “All types, menu button” | PASS for the observed focus and state. |
| Reveal Selection | “Reveal Selection, button” | PASS for the observed focus and state. |
| Hierarchy item Amber | “Amber, group” | PARTIAL. The item name was spoken with a generic group role. The caption omitted its type and selected state. |
| Inspector dock actions | “Inspector dock actions, button” | PASS for the observed focus and state. |
| Selected object name | “Amber, contents selected, Selected object name, edit text” | PASS for the observed focus and state. |
| Local X | “61, Local X Setup Transform, stepper” | PASS for the observed focus and state. |
| Local Y | “-35, Local Y Setup Transform, stepper” | PASS for the observed focus and state. |
| Rotation (deg) | “165.084113, Rotation (deg) Setup Transform, stepper” | PASS for the observed focus and state. |
| Scale X | “1.055237, Scale X Setup Transform, stepper” | PASS for the observed focus and state. |
| Scale Y | “-0.864389, Scale Y Setup Transform, stepper” | PASS for the observed focus and state. |
| Shear X | “-0.117417, Shear X Setup Transform, stepper” | PASS for the observed focus and state. |
| Dopesheet tab | “Dopesheet, tab, 2 of 2” | PASS for the observed focus and state. |
| Animation dock actions | “Animation dock actions, button” | PASS for the observed focus and state. |
| Animation panel menu | “Animation panel menu, menu button” | PASS for the observed focus and state. |
| Animation channels | “Animation channels, empty , table” | PASS for the observed focus and state. |
| Editor Preferences dialog | “Editor Preferences, dialogue” | PASS for the observed focus and state. |
| Past ghosts | “2 , Past ghosts, stepper” | PASS for the observed focus and state. |
| Future ghosts | “1 , Future ghosts, stepper” | PASS for the observed focus and state. |
| Ghost frame spacing | “1 , Ghost frame spacing, stepper” | PASS for the observed focus and state. |
| Ghost opacity | “64, Ghost opacity (%), stepper” | PASS for the observed focus and state. |
| Past ghost color | “ff8844, contents selected, Past ghost color, edit text” | PASS for the observed focus and state. |
| Future ghost color | “4488ff, contents selected, Future ghost color, edit text” | PASS for the observed focus and state. |
| Key display | “0 , Key display (0 all, 1 keyed), stepper” | PASS for the observed focus and state. |
| Playback speed | “1 , Playback speed, stepper” | PASS for the observed focus and state. |
| Editor Preferences Restore Defaults | “Restore Defaults, button” | PASS for the observed focus and state. |
| Editor Preferences Cancel | “Cancel, button” | PASS for the observed focus and state. |
| Editor Preferences OK | “OK, button” | PASS for the observed focus and state. |

With VoiceOver enabled, forward Tab reached Diagnostics dock actions → Filter diagnostics → All → Clear diagnostics → Editor diagnostics → Rig hierarchy dock actions. Reverse navigation across this particular sequence remains unverified.

In Editor Preferences with VoiceOver enabled, Tab reached Past ghosts → Future ghosts → Ghost frame spacing → Ghost opacity (%) → Past ghost color → Future ghost color → Key display → Playback speed → Restore Defaults → Cancel → OK → Past ghosts. Shift+Tab returned from Past ghosts through OK, Cancel and Restore Defaults to Playback speed. This resolves the two identical numeric stops and records the button sequence for the VoiceOver-enabled session.

## Main menu caption check

**NOT VERIFIED for menu speech.** The full-screen menu bar showed DynaMo, File, View, Rig, Animation, Settings, Mesh, Views and Workspace. The accessibility tree reported File and View menus during the direct menu probes. The desktop frames continued to show the following caption from the previously focused table.

> Animation channels, You are currently on a table. To enter this table, press Control-Option-Shift-Down Arrow.

The sampled arrow keys produced no identifiable menu caption. The desktop captures did not establish menu focus, so the retained table hint is excluded from the menu results.

## Animation transport — Clip Start

**NOT VERIFIED.** A direct click on Clip Start left keyboard focus on the empty Animation channels outline. Full-screen frames around the click showed the same table hint before and after the action.

> Animation channels, You are currently on a table. To enter this table, press Control-Option-Shift-Down Arrow.

The frames contained no Clip Start announcement. This observation leaves the button’s spoken name and role unverified.

## Checkpoint synchronization

Reviewed the project handoff, README, roadmap, changelog, Phase 07 acceptance matrix, GitHub issues [#215](https://github.com/aydinuzmez/DynaMo2D/issues/215) and [#201](https://github.com/aydinuzmez/DynaMo2D/issues/201), and the deployed roadmap snapshot. The snapshot generated at 2026-12-21 13:39:43 UTC lists verification as PARTIAL for DYN-P07-AC36 and DYN-P07-AC22. On GitHub, #215 was Closed with Project status Backlog and #201 was Closed with Project status Done. The issue bodies still described open verification. The latest observed successful Foundation run was for the preceding product commit `b5a07cc`. This local report and the handoff record the interrupted audit. Published tracking and coverage claims were retained, and no website deployment or private evidence upload was made. [Live roadmap](https://aydinuzmez.github.io/DynaMo2D/roadmap/) · [Foundation run](https://github.com/aydinuzmez/DynaMo2D/actions/runs/50877874882)
