# DynaMo input coverage

DynaMo Default is the authoritative profile. This inventory preserves 394 action entries and their classifications from the editor coverage audit. There are 39 implemented and verified actions, 95 implemented but unverified actions, and 260 planned actions. Legacy IDs stay stable. Planned entries need an editor handler before they can dispatch. See the bundled profile for live defaults and the input architecture for configuration.

For current DynaMo Setup and Animate behavior, action prerequisites and native evidence, see the [mode-aware reference](MODE_AWARE_EDITOR_WORKSPACE.md). The action inventory below retains the audit classifications. Native Qt and Metal workflow evidence, physical OS shortcut handling, and historical reference editor 4.3.00 comparison have separate verification scopes.

| DynaMo action ID | Workflow | Variant | Platform | Context | Phase | Implementation | Verification | Differences |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `animation.auto_key` | Animate Mode | — | macOS | Animate | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | — |
| `animation.back_10` | Playback | — | macOS | Animate | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | — |
| `animation.create` | New | — | macOS | Global | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | — |
| `animation.first_key` | Playback | — | macOS | Animate | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | — |
| `animation.forward_10` | Playback | — | macOS | Animate | 05 | Implemented and verified | DynaMo Metal animation smoke | — |
| `animation.ghosting` | Ghosting | — | macOS | Animate | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | — |
| `animation.key_active` | Keying | — | macOS | Animate | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | Keys existing channels in the active, selected or shown scope. |
| `animation.key_edited` | Keying | — | macOS | Animate | 05 | Implemented and verified | DynaMo Metal animation smoke and Inspector action | Native Inspector verification uses the same action for pending transform, numeric deformation and stepped attachment edits. One invocation commits the selected Stack Strength, slot tint and attachment keys in a single history entry. |
| `animation.key_selected` | Keying | — | macOS | Animate | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | Keys existing channels in the active, selected or shown scope. |
| `animation.key_transform` | Keying | — | macOS | Animate | 07 | Implemented and verified | Native workspace smoke | Keys the transform values shown in the tool strip for the selection in one history entry. Adds missing channels. An existing key changes only after an edit. |
| `animation.key_shown` | Keying | — | macOS | Animate | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | Keys existing channels in the active, selected or shown scope. |
| `animation.last_key` | Playback | — | macOS | Animate | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | — |
| `animation.loop_end` | Dopesheet | — | macOS | Dopesheet | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | — |
| `animation.loop_start` | Dopesheet | — | macOS | Dopesheet | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | — |
| `animation.mode` | General | — | macOS | Global | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | Native OS shortcut handling may intercept Command+Tab. |
| `animation.next_clip` | Animate Mode | — | macOS | Animate | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | — |
| `animation.next_frame` | Playback | — | macOS | Animate | 05 | Implemented and verified | DynaMo Metal animation smoke | — |
| `animation.next_key` | Playback | — | macOS | Animate | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | — |
| `animation.play_forward` | Playback | — | macOS | Animate | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | — |
| `animation.play_reverse` | Playback | — | macOS | Animate | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | — |
| `animation.previous_clip` | Animate Mode | — | macOS | Animate | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | — |
| `animation.previous_frame` | Playback | — | macOS | Animate | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | — |
| `animation.previous_key` | Playback | — | macOS | Animate | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | — |
| `animation.repeat` | Playback | — | macOS | Animate | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | — |
| `animation.show_dopesheet` | Views | — | macOS | Global | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | — |
| `animation.show_graph` | Views | — | macOS | Global | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | — |
| `animation.show_timeline` | Views | — | macOS | Global | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | — |
| `animation.stop` | Playback | — | macOS | Animate | 05 | Implemented but unverified | Exact reference editor interaction comparison pending | — |
| `history.redo` | General | — | macOS | Global | 04.1 | Implemented and verified | DynaMo Metal integration | — |
| `history.undo` | General | — | macOS | Global | 04.1 | Implemented and verified | DynaMo Metal integration | In Animate, unkeyed pose changes are undone before the project edits made ahead of them. |
| `project.new` | Menu | — | macOS | Global | 07 | Implemented but unverified | Native DynaMo action smoke | Historical reference editor workflow comparison pending |
| `project.open_browse` | Menu | — | macOS | Global | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | Native OS chooser. |
| `project.open` | Menu | — | macOS | Global | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | Both Open actions use the native OS chooser. |
| `project.save_as` | Menu | — | macOS | Global | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `project.save` | Menu | — | macOS | Global | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `rig.bone_create` | New | — | macOS | Global | 04.1 | Implemented and verified | Native workspace dialog smoke | The dialog places a child at the selected bone tip. |
| `rig.constraint_create` | New | — | macOS | Global | 04.1 | Implemented and verified | Native DynaMo constraint-authoring test | The native Setup dialog creates and the Inspector configures a same-rig target, affine offset and validated evaluation order. |
| `rig.create` | Menu | — | macOS | Global | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `rig.ik_create` | New | — | macOS | Global | 04.1 | Implemented and verified | Native DynaMo constraint-authoring test | The native Setup dialog creates one-bone/aim and two-bone IK. It supports same-rig bone targets and a free world point. |
| `rig.reparent` | Setup Mode | — | macOS | Global | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | Dialog for one bone. |
| `selection.add.0` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.add.1` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.add.2` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.add.3` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.add.4` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.add.5` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.add.6` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.add.7` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.add.8` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.add.9` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.all` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.clear` | Selection | — | macOS | Viewport | 04.1 | Implemented and verified | DynaMo Metal integration | — |
| `selection.delete` | Selection | — | macOS | Global | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | DynaMo confirms subtree deletion. |
| `selection.next` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.previous` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.set.0` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.set.1` | Selection | — | macOS | Viewport | 04.1 | Implemented and verified | DynaMo Metal integration | — |
| `selection.set.2` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.set.3` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.set.4` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.set.5` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.set.6` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.set.7` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.set.8` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.set.9` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.store.0` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.store.1` | Selection | — | macOS | Viewport | 04.1 | Implemented and verified | DynaMo Metal integration | — |
| `selection.store.2` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.store.3` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.store.4` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.store.5` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.store.6` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.store.7` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.store.8` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `selection.store.9` | Selection | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `editor.animate_mode.animation_clean_up` | Animate Mode | — | macOS | Animate | 05 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.animate_mode.frame_keys` | Animate Mode | — | macOS | Animate | 05 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.animate_mode.setup_draw_order` | Animate Mode | — | macOS | Animate | 05 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.animate_mode.setup_pose` | Animate Mode | — | macOS | Animate | 05 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.animate_mode.track_current_frame` | Animate Mode | — | macOS | Animate | 05 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.attachments.color` | Attachments | — | macOS | Mesh / Setup | 06 | Planned | Applicable but missing: Attachments workflow | — |
| `editor.attachments.edit_mesh_create` | Attachments | — | macOS | Mesh / Setup | 06 | Planned | Applicable but missing: Attachments workflow | — |
| `editor.attachments.edit_mesh_deformed` | Attachments | — | macOS | Mesh / Setup | 06 | Planned | Applicable but missing: Attachments workflow | — |
| `editor.attachments.edit_mesh_delete` | Attachments | — | macOS | Mesh / Setup | 06 | Planned | Applicable but missing: Attachments workflow | — |
| `editor.attachments.edit_mesh_dim` | Attachments | — | macOS | Mesh / Setup | 06 | Planned | Applicable but missing: Attachments workflow | — |
| `editor.attachments.edit_mesh_generate` | Attachments | — | macOS | Mesh / Setup | 06 | Planned | Applicable but missing: Attachments workflow | — |
| `editor.attachments.edit_mesh_isolate` | Attachments | — | macOS | Mesh / Setup | 06 | Planned | Applicable but missing: Attachments workflow | — |
| `editor.attachments.edit_mesh_modify` | Attachments | — | macOS | Mesh / Setup | 06 | Planned | Applicable but missing: Attachments workflow | — |
| `editor.attachments.edit_mesh_new` | Attachments | — | macOS | Mesh / Setup | 06 | Planned | Applicable but missing: Attachments workflow | — |
| `editor.attachments.edit_mesh_refine` | Attachments | — | macOS | Mesh / Setup | 06 | Planned | Applicable but missing: Attachments workflow | — |
| `editor.attachments.edit_mesh_reset` | Attachments | — | macOS | Mesh / Setup | 06 | Planned | Applicable but missing: Attachments workflow | — |
| `editor.attachments.edit_mesh_trace` | Attachments | — | macOS | Mesh / Setup | 06 | Planned | Applicable but missing: Attachments workflow | — |
| `editor.attachments.edit_mesh_triangles` | Attachments | — | macOS | Mesh / Setup | 06 | Planned | Applicable but missing: Attachments workflow | — |
| `editor.attachments.image_path` | Attachments | — | macOS | Mesh / Setup | 06 | Planned | Applicable but missing: Attachments workflow | — |
| `editor.attachments.mesh_edit_mesh` | Attachments | — | macOS | Mesh / Setup | 06 | Planned | Applicable but missing: Attachments workflow | — |
| `editor.attachments.mesh_freeze` | Attachments | — | macOS | Mesh / Setup | 06 | Planned | Applicable but missing: Attachments workflow | — |
| `editor.attachments.mesh_reset` | Attachments | — | macOS | Mesh / Setup | 06 | Planned | Applicable but missing: Attachments workflow | — |
| `editor.attachments.mesh_wireframe` | Attachments | — | macOS | Mesh / Setup | 06 | Planned | Applicable but missing: Attachments workflow | — |
| `editor.attachments.region_mesh` | Attachments | — | macOS | Mesh / Setup | 06 | Planned | Applicable but missing: Attachments workflow | — |
| `editor.attachments.sequence` | Attachments | — | macOS | Mesh / Setup | 06 | Planned | Feature dependency: Sequence | — |
| `editor.dopesheet.dopesheet_filter` | Dopesheet | — | macOS | Dopesheet | 05 | Planned | Applicable but missing: Dopesheet workflow | — |
| `editor.dopesheet.dopesheet_rows` | Dopesheet | — | macOS | Dopesheet | 05 | Planned | Applicable but missing: Dopesheet workflow | — |
| `editor.dopesheet.dopesheet_toolbar` | Dopesheet | — | macOS | Dopesheet | 05 | Planned | Applicable but missing: Dopesheet workflow | — |
| `editor.dopesheet.lock_dopesheet` | Dopesheet | — | macOS | Dopesheet | 05 | Planned | Applicable but missing: Dopesheet workflow | — |
| `editor.dopesheet.refresh_dopesheet` | Dopesheet | — | macOS | Dopesheet | 05 | Planned | Applicable but missing: Dopesheet workflow | — |
| `editor.dopesheet.select_dopesheet_bones` | Dopesheet | — | macOS | Dopesheet | 05 | Planned | Applicable but missing: Dopesheet workflow | — |
| `editor.dopesheet.sync_dopesheet` | Dopesheet | — | macOS | Dopesheet | 05 | Planned | Applicable but missing: Dopesheet workflow | — |
| `editor.general.bottom` | General | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.general.disable_constraints` | General | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.general.flip_viewport` | General | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.general.focus_dopesheet` | General | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.general.focus_graph` | General | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.general.focus_tree` | General | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.general.focus_viewport` | General | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.general.focus_weights` | General | — | macOS | Global | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.general.highlight_pixels` | General | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.general.hotkey_popups` | General | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.general.instant_tooltips` | General | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.general.lock_zoom` | General | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.general.mute` | General | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.general.next_skin` | General | — | macOS | Global | 07 | Implemented and verified | Native DynaMo attachment-authoring test | Native action test verifies the next mapped appearance. DynaMo cycles the selected rig or preview character. |
| `editor.general.pan_move` | General | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.general.physics_deterministic` | General | — | macOS | Global | 07+ | Planned | Feature dependency: Physics - Deterministic | — |
| `editor.general.physics_simulate` | General | — | macOS | Global | 07+ | Planned | Feature dependency: Physics - Simulate | — |
| `editor.general.previous_skin` | General | — | macOS | Global | 07 | Implemented and verified | Native DynaMo attachment-authoring test | Native action test captures the previous mapped appearance. DynaMo cycles the selected rig or preview character. |
| `editor.general.rulers` | General | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.general.top` | General | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.general.zoom_drag_horizontal` | General | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.general.zoom_move_horizontal` | General | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.general.zoom_move_vertical` | General | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.ghosting.ghosting_anchor` | Ghosting | — | macOS | Animate | 05 | Planned | Applicable but missing: Ghosting workflow | — |
| `editor.ghosting.ghosting_frames_after` | Ghosting | — | macOS | Animate | 05 | Planned | Applicable but missing: Ghosting workflow | — |
| `editor.ghosting.ghosting_frames_before` | Ghosting | — | macOS | Animate | 05 | Planned | Applicable but missing: Ghosting workflow | — |
| `editor.ghosting.ghosting_frames_current` | Ghosting | — | macOS | Animate | 05 | Planned | Applicable but missing: Ghosting workflow | — |
| `editor.ghosting.ghosting_keys_after` | Ghosting | — | macOS | Animate | 05 | Planned | Applicable but missing: Ghosting workflow | — |
| `editor.ghosting.ghosting_keys_before` | Ghosting | — | macOS | Animate | 05 | Planned | Applicable but missing: Ghosting workflow | — |
| `editor.ghosting.ghosting_lock` | Ghosting | — | macOS | Animate | 05 | Planned | Applicable but missing: Ghosting workflow | — |
| `editor.ghosting.ghosting_loop` | Ghosting | — | macOS | Animate | 05 | Planned | Applicable but missing: Ghosting workflow | — |
| `editor.ghosting.ghosting_motion_vectors_after` | Ghosting | — | macOS | Animate | 05 | Planned | Applicable but missing: Ghosting workflow | — |
| `editor.ghosting.ghosting_motion_vectors_before` | Ghosting | — | macOS | Animate | 05 | Planned | Applicable but missing: Ghosting workflow | — |
| `editor.ghosting.ghosting_on_top` | Ghosting | — | macOS | Animate | 05 | Planned | Applicable but missing: Ghosting workflow | — |
| `editor.ghosting.ghosting_refresh` | Ghosting | — | macOS | Animate | 05 | Planned | Applicable but missing: Ghosting workflow | — |
| `editor.ghosting.ghosting_selection_only` | Ghosting | — | macOS | Animate | 05 | Planned | Applicable but missing: Ghosting workflow | — |
| `editor.graph.bezier_handle_auto` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.bezier_handle_bounce` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.bezier_handle_ease_in` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.bezier_handle_ease_out` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.bezier_handle_ease` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.bezier_handle_flat` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.bezier_handle_separate` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.favor_10` | Graph | Favor+ (10) | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.favor_10` | Graph | Favor- (10) | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.favor_15` | Graph | Favor+ (15) | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.favor_15` | Graph | Favor- (15) | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.favor_5` | Graph | Favor+ (5) | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.favor_5` | Graph | Favor- (5) | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.favor_average_all` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.favor_average_curve` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.favor_average_frame` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.favor_blend` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.favor_default` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.favor_favor` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.favor_linear` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.favor_setup` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.favor_shift` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.favor_store` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.favor_tool` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.graph_auto_frame` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.graph_filter` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.graph_frame` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.graph_retiming_none` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.graph_retiming_shape` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.graph_retiming_value` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.graph_revaluing_none` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.graph_revaluing_scale` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.graph_rows` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.graph_snapping` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.graph_store_swap` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.graph_store` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.graph_toolbar` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.graph_x_momentary` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.graph_x` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.graph_y_momentary` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.graph_y` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.hide_bezier_handles` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.lock_graph` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.refresh_graph` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.graph.select_graph_bones` | Graph | — | macOS | Graph | 05 | Planned | Applicable but missing: Graph workflow | — |
| `editor.keying.adjust_keys` | Keying | — | macOS | Animate | 05 | Planned | Applicable but missing: Keying workflow | — |
| `editor.keying.bezier_curve` | Keying | — | macOS | Animate | 05 | Planned | Applicable but missing: Keying workflow | — |
| `editor.keying.key_attachment` | Keying | — | macOS | Animate | 05 | Planned | Applicable but missing: Keying workflow | — |
| `editor.keying.key_color` | Keying | — | macOS | Animate | 05 | Planned | Applicable but missing: Keying workflow | — |
| `editor.keying.key_constrained` | Keying | — | macOS | Animate | 05 | Planned | Applicable but missing: Keying workflow | — |
| `editor.keying.key_rotation` | Keying | — | macOS | Animate | 05 | Planned | Applicable but missing: Keying workflow | — |
| `editor.keying.key_scale_x` | Keying | — | macOS | Animate | 05 | Planned | Applicable but missing: Keying workflow | — |
| `editor.keying.key_scale_y` | Keying | — | macOS | Animate | 05 | Planned | Applicable but missing: Keying workflow | — |
| `editor.keying.key_scale` | Keying | — | macOS | Animate | 05 | Planned | Applicable but missing: Keying workflow | — |
| `editor.keying.key_shear_x` | Keying | — | macOS | Animate | 05 | Planned | Applicable but missing: Keying workflow | — |
| `editor.keying.key_shear_y` | Keying | — | macOS | Animate | 05 | Planned | Applicable but missing: Keying workflow | — |
| `editor.keying.key_shear` | Keying | — | macOS | Animate | 05 | Planned | Applicable but missing: Keying workflow | — |
| `editor.keying.key_translate_x` | Keying | — | macOS | Animate | 05 | Planned | Applicable but missing: Keying workflow | — |
| `editor.keying.key_translate_y` | Keying | — | macOS | Animate | 05 | Planned | Applicable but missing: Keying workflow | — |
| `editor.keying.key_translate` | Keying | — | macOS | Animate | 05 | Planned | Applicable but missing: Keying workflow | — |
| `editor.keying.linear_curve` | Keying | — | macOS | Animate | 05 | Planned | Applicable but missing: Keying workflow | — |
| `editor.keying.offset_keys` | Keying | — | macOS | Animate | 05 | Planned | Applicable but missing: Keying workflow | — |
| `editor.keying.select_keys` | Keying | — | macOS | Animate | 05 | Planned | Applicable but missing: Keying workflow | — |
| `editor.keying.shift_keys` | Keying | — | macOS | Animate | 05 | Planned | Applicable but missing: Keying workflow | — |
| `editor.keying.stepped_curve` | Keying | — | macOS | Animate | 05 | Planned | Applicable but missing: Keying workflow | — |
| `editor.menu.export_apng` | Menu | — | macOS | Global | 07+ | Planned | Feature dependency: corresponding interchange or export workflow | — |
| `editor.menu.export_avi` | Menu | — | macOS | Global | 07+ | Planned | Feature dependency: corresponding interchange or export workflow | — |
| `editor.menu.export_awebp` | Menu | — | macOS | Global | 07+ | Planned | Feature dependency: corresponding interchange or export workflow | — |
| `editor.menu.export_binary` | Menu | — | macOS | Global | 07+ | Planned | Feature dependency: corresponding interchange or export workflow | — |
| `editor.menu.export_gif` | Menu | — | macOS | Global | 07+ | Planned | Feature dependency: corresponding interchange or export workflow | — |
| `editor.menu.export_jpeg` | Menu | — | macOS | Global | 07+ | Planned | Feature dependency: corresponding interchange or export workflow | — |
| `editor.menu.export_json` | Menu | — | macOS | Global | 07+ | Planned | Feature dependency: corresponding interchange or export workflow | — |
| `editor.menu.export_mov` | Menu | — | macOS | Global | 07+ | Planned | Feature dependency: corresponding interchange or export workflow | — |
| `editor.menu.export_png` | Menu | — | macOS | Global | 07+ | Planned | Feature dependency: corresponding interchange or export workflow | — |
| `editor.menu.export_psd` | Menu | — | macOS | Global | 07+ | Planned | Feature dependency: corresponding interchange or export workflow | — |
| `editor.menu.export_webm` | Menu | — | macOS | Global | 07+ | Planned | Feature dependency: corresponding interchange or export workflow | — |
| `editor.menu.export_webp` | Menu | — | macOS | Global | 07+ | Planned | Feature dependency: corresponding interchange or export workflow | — |
| `editor.menu.export` | Menu | — | macOS | Global | 07+ | Planned | Feature dependency: corresponding interchange or export workflow | — |
| `editor.menu.import_data` | Menu | — | macOS | Global | 07+ | Planned | Feature dependency: corresponding interchange or export workflow | — |
| `editor.menu.import_project` | Menu | — | macOS | Global | 07+ | Planned | Feature dependency: corresponding interchange or export workflow | — |
| `editor.menu.import_psd` | Menu | — | macOS | Global | 07+ | Planned | Feature dependency: corresponding interchange or export workflow | — |
| `editor.menu.main_menu` | Menu | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.menu.repeat_last_export` | Menu | — | macOS | Global | 07+ | Planned | Feature dependency: corresponding interchange or export workflow | — |
| `editor.menu.repeat_last_texture_packer` | Menu | — | macOS | Global | 07+ | Planned | Feature dependency: Repeat Last Texture Packer | — |
| `editor.menu.settings` | Menu | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.menu.texture_packer` | Menu | — | macOS | Global | 07+ | Planned | Feature dependency: Texture Packer | — |
| `editor.menu.texture_unpacker` | Menu | — | macOS | Global | 07+ | Planned | Feature dependency: Texture Unpacker | — |
| `editor.new.new_bounding_box` | New | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.new.new_clipping` | New | — | macOS | Global | 07+ | Planned | Feature dependency: New Clipping | — |
| `editor.new.new_event` | New | — | macOS | Global | 05 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.new.new_folder` | New | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.new.new_path_constraint` | New | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.new.new_path` | New | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.new.new_physics_constraint` | New | — | macOS | Global | 07+ | Planned | Feature dependency: New Physics Constraint | — |
| `editor.new.new_point` | New | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.new.new_skin_placeholder` | New | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.new.new_skin` | New | — | macOS | Global | 07 | Implemented and verified | Native DynaMo attachment-authoring test | Native Setup authoring verifies named skins with slot/key mappings and fallback rendering. |
| `editor.new.new_slider` | New | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.new.new_slot` | New | — | macOS | Global | 07 | Implemented and verified | Native DynaMo attachment-authoring test | Native Setup authoring verifies a named slot and same-rig bone assignment. |
| `editor.options.auto_scroll` | Options | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.options.bone_names` | Options | — | macOS | Viewport | 07 | Implemented and verified | Native shared-rig smoke and Metal capture | Viewport labels use a bounded atlas and nearby placement. |
| `editor.options.image_names` | Options | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.options.other_names` | Options | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.options.scroll_to_selected` | Options | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.options.select_bones` | Options | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.options.select_images` | Options | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.options.select_others` | Options | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.options.show_bones` | Options | — | macOS | Viewport | 07 | Implemented and verified | Native shared-rig smoke | Bone geometry visibility is independent of name tags and the global overlay switch. |
| `editor.options.show_images` | Options | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.options.show_others` | Options | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.playback.interpolated` | Playback | — | macOS | Animate | 05 | Planned | Applicable but missing: Playback workflow | — |
| `editor.playback.loop_end` | Playback | — | macOS | Animate | 05 | Planned | Applicable but missing: Playback workflow | — |
| `editor.playback.loop_start` | Playback | — | macOS | Animate | 05 | Planned | Applicable but missing: Playback workflow | — |
| `editor.playback.play_backward_reset` | Playback | — | macOS | Animate | 05 | Planned | Applicable but missing: Playback workflow | — |
| `editor.playback.play_forward_reset` | Playback | — | macOS | Animate | 05 | Planned | Applicable but missing: Playback workflow | — |
| `editor.playback.speed_100` | Playback | — | macOS | Animate | 05 | Planned | Applicable but missing: Playback workflow | — |
| `editor.playback.speed_faster` | Playback | — | macOS | Animate | 05 | Planned | Applicable but missing: Playback workflow | — |
| `editor.playback.speed_slower` | Playback | — | macOS | Animate | 05 | Planned | Applicable but missing: Playback workflow | — |
| `editor.playback.stepped` | Playback | — | macOS | Animate | 05 | Planned | Applicable but missing: Playback workflow | — |
| `editor.playback.timeline_frame_drag` | Playback | — | macOS | Animate | 05 | Planned | Applicable but missing: Playback workflow | — |
| `editor.playback.timeline_frame_move` | Playback | — | macOS | Animate | 05 | Planned | Applicable but missing: Playback workflow | — |
| `editor.playback.timeline_pan_drag` | Playback | — | macOS | Animate | 05 | Planned | Applicable but missing: Playback workflow | — |
| `editor.playback.timeline_pan_move` | Playback | — | macOS | Animate | 05 | Planned | Applicable but missing: Playback workflow | — |
| `editor.selection.copy` | Selection | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.selection.cut` | Selection | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.selection.draw_order_bottom` | Selection | — | macOS | Viewport | 07 | Implemented but unverified | Binding registered, per-binding native verification pending | Setup slot and attachment selection |
| `editor.selection.draw_order_down_5` | Selection | — | macOS | Viewport | 07 | Implemented but unverified | Binding registered, per-binding native verification pending | Setup slot and attachment selection |
| `editor.selection.draw_order_down` | Selection | — | macOS | Viewport | 07 | Implemented but unverified | Binding registered, per-binding native verification pending | Setup slot and attachment selection |
| `editor.selection.draw_order_top` | Selection | — | macOS | Viewport | 07 | Implemented but unverified | Binding registered, per-binding native verification pending | Setup slot and attachment selection |
| `editor.selection.draw_order_up_5` | Selection | — | macOS | Viewport | 07 | Implemented but unverified | Binding registered, per-binding native verification pending | Setup slot and attachment selection |
| `editor.selection.draw_order_up` | Selection | — | macOS | Viewport | 07 | Implemented and verified | Equals verified in native editor smoke | Setup slot and attachment selection |
| `editor.selection.hide_selection` | Selection | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.selection.paste` | Selection | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.selection.select_attachments` | Selection | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.selection.select_bones` | Selection | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.selection.select_child_bones` | Selection | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.selection.select_colored_bones` | Selection | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.selection.select_descendant_bones` | Selection | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.selection.select_draw_order` | Selection | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.selection.select_ik_constraints` | Selection | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.selection.select_path_constraints` | Selection | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.selection.select_physics_constraints` | Selection | — | macOS | Viewport | 07+ | Planned | Feature dependency: Select - Physics Constraints | — |
| `editor.selection.select_sliders` | Selection | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.selection.select_slots` | Selection | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.selection.select_transform_constraints` | Selection | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.selection.select_visible_attachments` | Selection | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.selection.show_all_bones_slots_constraints` | Selection | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.attachment_compensation` | Tools | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.bone_compensation` | Tools | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.brush` | Tools | Brush+ | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.brush` | Tools | Brush- | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.constrained_axes` | Tools | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.feather` | Tools | Feather+ | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.feather` | Tools | Feather- | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.local_axes` | Tools | — | macOS | Viewport | 07 | Implemented and verified | Native viewport input smoke | Applies local gizmo axes. Inspector transform values remain authored local values. |
| `editor.tools.mesh_tools_hull_vertices` | Tools | — | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.mesh_tools_soft_selection` | Tools | — | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.nudge_down_10` | Tools | — | macOS | Viewport | 07 | Implemented but unverified | DynaMo action registered. Per-binding workflow pending. | Setup nudge uses document world units. |
| `editor.tools.nudge_down` | Tools | — | macOS | Viewport | 07 | Implemented but unverified | DynaMo action registered. Per-binding workflow pending. | Setup nudge uses document world units. |
| `editor.tools.nudge_left_10` | Tools | — | macOS | Viewport | 07 | Implemented but unverified | DynaMo action registered. Per-binding workflow pending. | Setup nudge uses document world units. |
| `editor.tools.nudge_left` | Tools | — | macOS | Viewport | 07 | Implemented but unverified | DynaMo action registered. Per-binding workflow pending. | Setup nudge uses document world units. |
| `editor.tools.nudge_right_10` | Tools | — | macOS | Viewport | 07 | Implemented but unverified | DynaMo action registered. Per-binding workflow pending. | Setup nudge uses document world units. |
| `editor.tools.nudge_right` | Tools | — | macOS | Viewport | 07 | Implemented and verified | DynaMo native editor smoke | Setup nudge uses document world units. |
| `editor.tools.nudge_up_10` | Tools | — | macOS | Viewport | 07 | Implemented but unverified | DynaMo action registered. Per-binding workflow pending. | Setup nudge uses document world units. |
| `editor.tools.nudge_up` | Tools | — | macOS | Viewport | 07 | Implemented but unverified | DynaMo action registered. Per-binding workflow pending. | Setup nudge uses document world units. |
| `editor.tools.parent_axes` | Tools | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.pixel_snapping` | Tools | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.weights_add_mode` | Tools | — | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.weights_auto` | Tools | — | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.weights_bind` | Tools | — | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.weights_direct_mode` | Tools | — | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.weights_overlay` | Tools | — | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.weights_pies` | Tools | — | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.weights_prune` | Tools | — | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.weights_remove_mode` | Tools | — | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.weights_remove` | Tools | — | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.weights_replace_mode` | Tools | — | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.weights_select_bones` | Tools | — | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.weights_selected` | Tools | — | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.weights_smooth` | Tools | — | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.weights_strength_10` | Tools | Weights - Strength (+10) | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.weights_strength_10` | Tools | Weights - Strength (-10) | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.weights_strength_1` | Tools | Weights - Strength (+1) | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.weights_strength_1` | Tools | Weights - Strength (-1) | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.weights_swap` | Tools | — | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.weights_update_bindings` | Tools | — | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.weights_weld_all` | Tools | — | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.tools.weights_weld_overlapping` | Tools | — | macOS | Viewport | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `tool.keep_children` | Tools | — | macOS | Viewport | 07 | Implemented and verified | DynaMo action without a default binding. Native bone compensation test. | Rig: child bones and images stay in place while a bone is moved, rotated, scaled or sheared. |
| `editor.tools.world_axes` | Tools | — | macOS | Viewport | 07 | Implemented and verified | Native viewport input smoke | Applies world gizmo axes. Inspector transform values remain authored local values. |
| `editor.tree.child_bone` | Tree | — | macOS | Tree | 07 | Implemented but unverified | DynaMo action registered. Per-binding workflow pending. | Applies when the rig hierarchy owns keyboard focus. |
| `editor.tree.child` | Tree | — | macOS | Tree | 07 | Implemented and verified | DynaMo native editor smoke | Applies when the rig hierarchy owns keyboard focus. |
| `editor.tree.collapse` | Tree | — | macOS | Tree | 07 | Implemented but unverified | DynaMo action registered. Per-binding workflow pending. | Applies when the rig hierarchy owns keyboard focus. |
| `editor.tree.expand_collapse` | Tree | — | macOS | Tree | 07 | Implemented but unverified | DynaMo action registered. Per-binding workflow pending. | Applies when the rig hierarchy owns keyboard focus. |
| `editor.tree.expand` | Tree | — | macOS | Tree | 07 | Implemented but unverified | DynaMo action registered. Per-binding workflow pending. | Applies when the rig hierarchy owns keyboard focus. |
| `editor.tree.hide_skeleton_names` | Tree | — | macOS | Tree | 07+ | Planned | Skeleton-name prefix presentation is open. | — |
| `editor.tree.hide_skin_bones_constraints` | Tree | — | macOS | Tree | 07+ | Planned | Requires skin-owned bone and constraint presentation. | — |
| `editor.tree.hide_skin_names` | Tree | — | macOS | Tree | 07+ | Planned | Active-skin name prefix presentation is open. | — |
| `editor.tree.next_sibling_bone` | Tree | — | macOS | Tree | 07 | Implemented but unverified | DynaMo action registered. Per-binding workflow pending. | Applies when the rig hierarchy owns keyboard focus. |
| `editor.tree.only_pinned_skins` | Tree | — | macOS | Tree | 07+ | Planned | Requires skin pinning. | — |
| `editor.tree.parent_bone` | Tree | — | macOS | Tree | 07 | Implemented but unverified | DynaMo action registered. Per-binding workflow pending. | Applies when the rig hierarchy owns keyboard focus. |
| `editor.tree.parent` | Tree | — | macOS | Tree | 07 | Implemented and verified | DynaMo native editor smoke | Applies when the rig hierarchy owns keyboard focus. |
| `editor.tree.previous_sibling_bone` | Tree | — | macOS | Tree | 07 | Implemented but unverified | DynaMo action registered. Per-binding workflow pending. | Applies when the rig hierarchy owns keyboard focus. |
| `editor.tree.scroll_to_selection` | Tree | — | macOS | Tree | 07 | Implemented but unverified | DynaMo action registered. Per-binding workflow pending. | Applies when the rig hierarchy owns keyboard focus. |
| `editor.tree.search_clear` | Tree | — | macOS | Tree | 07 | Implemented but unverified | Command registered. Dedicated shortcut test pending. | The reference leaves this action unassigned. |
| `editor.tree.show_all_skin_attachments` | Tree | — | macOS | Tree | 07+ | Planned | Requires a skin-placeholder presentation and matching timeline filters. | — |
| `editor.tree.show_inactive_skin_bones` | Tree | — | macOS | Tree | 07+ | Planned | Requires inactive skin bone presentation. | — |
| `editor.tree.show_slot_folders` | Tree | — | macOS | Tree | 07+ | Planned | Requires a slot-folder model. | — |
| `editor.tree.show_slot_paths` | Tree | — | macOS | Tree | 07+ | Planned | Requires a slot-folder path model. | — |
| `editor.tree.tree_down` | Tree | — | macOS | Tree | 07 | Implemented but unverified | DynaMo action registered. Per-binding workflow pending. | Applies when the rig hierarchy owns keyboard focus. |
| `editor.tree.tree_filter_attachments` | Tree | — | macOS | Tree | 07 | Implemented but unverified | Command registered. Dedicated shortcut test pending. | The reference leaves this action unassigned. |
| `editor.tree.tree_filter_bones` | Tree | — | macOS | Tree | 07 | Implemented but unverified | Command registered. Dedicated shortcut test pending. | The reference leaves this action unassigned. |
| `editor.tree.tree_filter_slots` | Tree | — | macOS | Tree | 07 | Implemented but unverified | Command registered. Dedicated shortcut test pending. | The reference leaves this action unassigned. |
| `editor.tree.tree_filter_text_search_filters` | Tree | — | macOS | Tree | 07+ | Planned | DynaMo currently narrows the tree while searching. Optional highlight-only mode is open. | — |
| `editor.tree.tree_filter` | Tree | — | macOS | Tree | 07 | Implemented but unverified | Command registered. Dedicated shortcut test pending. | The reference leaves this action unassigned. |
| `editor.tree.tree_up` | Tree | — | macOS | Tree | 07 | Implemented but unverified | DynaMo action registered. Per-binding workflow pending. | Applies when the rig hierarchy owns keyboard focus. |
| `editor.views.animations_view` | Views | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.views.audio_view` | Views | — | macOS | Global | 07+ | Planned | Feature dependency: Audio View | — |
| `editor.views.curves_view` | Views | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.views.ghosting_view` | Views | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.views.mesh_tools_view` | Views | — | macOS | Global | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.views.metrics_view` | Views | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.views.minimize_views` | Views | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.views.outline_view` | Views | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.views.playback_view` | Views | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.views.preview_view` | Views | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.views.problems_view` | Views | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.views.skins_view` | Views | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.views.slot_color_view` | Views | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.views.tree_view` | Views | — | macOS | Global | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `editor.views.weights_view` | Views | — | macOS | Global | 06 | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `tool.create` | Tools | — | macOS | Viewport | 07 | Implemented and verified | Native workspace smoke | Setup click and drag with a selected parent. Shift keeps the parent. Attachment reassignment and Option recreation remain unverified. |
| `tool.last` | Tools | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `tool.pose` | Tools | — | macOS | Viewport | 07+ | Planned | Applicability pending: reference behavior or DynaMo counterpart needs review | — |
| `tool.rotate` | Tools | — | macOS | Viewport | 04.1 | Implemented and verified | DynaMo Metal integration | — |
| `tool.scale` | Tools | — | macOS | Viewport | 04.1 | Implemented and verified | DynaMo Metal integration | The viewport gizmo uses uniform scaling. |
| `tool.shear` | Tools | — | macOS | Viewport | 07 | Implemented and verified | DynaMo native editor smoke | Setup uses the selected primary object axes or world axes. |
| `tool.translate` | Tools | — | macOS | Viewport | 04.1 | Implemented and verified | DynaMo Metal integration | — |
| `tool.weights` | Tools | — | macOS | Viewport | 06 | Implemented but unverified | DynaMo native action tested | Historical reference editor 4.3.00 mode and gesture parity pending |
| `viewport.frame_all` | General | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| `viewport.pan_drag` | General | — | macOS | Viewport | 04.1 | Implemented and verified | DynaMo Metal integration | — |
| `viewport.zoom_100` | General | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | Preserves the current camera centre. |
| `viewport.zoom_drag` | General | — | macOS | Viewport | 04.1 | Implemented but unverified | Reference imported. Workflow check pending. | — |
| rig.bone_duplicate | Selection | — | macOS | Global | 07 | Implemented and verified | Native macOS hierarchy smoke | Copies selected hierarchy roots atomically and remaps internal references. The existing action ID remains stable. |
| rig.bone_visibility | Selection | — | macOS | Viewport | 07 | Implemented and verified | Native macOS hierarchy smoke | Toggles a selection of objects with authorable visibility. |
| selection.put_away | Selection | — | macOS | Global | 07 | Implemented but unverified | Windowless hierarchy workflow. Native check pending. | Shift+H, a DynaMo addition approved by the owner. Changes the view only, never the project. |
| selection.rename | Selection | — | macOS | Global | 07 | Implemented and verified | Native macOS hierarchy smoke | Native F2 dialog with command history. |
| editor.tree.next_sibling | Tree | — | macOS | Tree | 07 | Implemented and verified | Native macOS hierarchy smoke | Moves between visible sibling rows. |
| editor.tree.previous_sibling | Tree | — | macOS | Tree | 07 | Implemented and verified | Native macOS hierarchy smoke | Moves between visible sibling rows. |
| editor.tree.replace | Tree | — | macOS | Tree | 07 | Implemented and verified | Native macOS hierarchy smoke | F4 previews and applies batch name replacements. Asset-path replacement and advanced reference editor matching are open. |
| editor.tree.search | Tree | — | macOS | Tree | 07 | Implemented and verified | Native macOS hierarchy smoke | Focuses the hierarchy search field. |
| editor.tree.search_next | Tree | — | macOS | Tree | 07 | Implemented and verified | Native macOS hierarchy smoke | Cycles matches while hierarchy or search owns focus. |
| editor.tree.search_previous | Tree | — | macOS | Tree | 07 | Implemented and verified | Native macOS hierarchy smoke | Cycles matches in reverse while hierarchy or search owns focus. |
| editor.tree.search_select_all | Tree | — | macOS | Tree | 07 | Implemented and verified | Native macOS hierarchy smoke | Selects direct matches without selecting their context ancestors. |

## Pointer and trackpad behavior

| Behavior | DynaMo state | Verification and differences |
| --- | --- | --- |
| Click selection, Command-click toggle, Command drag box and middle-button box | Implemented but unverified | DynaMo classifies clicks and drags using Qt logical pixels. Gesture classification is unit tested. Exact 4.3.00 comparison is pending. |
| Empty-area selection and drag-to-transform | Implemented but unverified | Uses DynaMo bone and region geometry. The current renderer uses geometric hit testing. |
| Right click switches to prior tool | Implemented and verified | DynaMo Metal smoke verifies a short click switches tools and a drag pans without switching. Exact reference editor runtime comparison is pending. |
| Right drag pans, Command-right drag zooms, J/U hold gestures | Implemented but unverified | Drag classification and J release/focus interruption have automated coverage. Native-device comparison is pending. |
| Cursor-centred scroll zoom | Implemented but unverified | Qt wheel/trackpad scroll deltas feed the existing camera. |
| Multi-touch pinch, exact gesture sensitivities and modifier-assisted gizmo transforms | Planned | Device-level and exact-version verification pending. |
| Selection groups | Implemented and verified | Metal input smoke checks one save/recall group. Groups hold stable document IDs. |
| Selection history | Implemented but unverified | Uses a bounded per-document history. |

The [historical input audit](https://github.com/aydinuzmez/DynaMo2D/blob/8d67e6a723840146a94d4c876a96a05d16d247b0/docs/development/PHASE_04_1_ACCEPTANCE.md) describes the comparison baseline. DynaMo retains its own editor design and command semantics.

Native macOS acceptance covers DynaMo behavior. Historical reference editor 4.3.00 equivalence, Windows bindings and physical input behavior beyond the recorded checks remain unverified. The earlier launcher reported 4.3.00 and the installed editor reported 4.3.39-beta. Historical verification remains in the phase reports. [Editor input architecture](../architecture/EDITOR_INPUT.md) · [Phase 07 verification](../development/PHASE_07_VERIFICATION.md)
