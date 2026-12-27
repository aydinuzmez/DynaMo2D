# DynaMo checkpoint orchestration

The primary session acts as Lead. The project roles live in `.codex/agents/`. Work that the owner steers directly in Claude Code follows [its own section](#interactive-claude-code-sessions). Load the checkout in a trusted local Codex session. Start autonomous execution only when an owner-approved operating budget is in force. The Lead may select an eligible approved roadmap item and prepare its checkpoint brief. Existing acceptance and phase gates apply even when the roadmap lists a later item.

## One checkpoint

1. **Lead** reads AGENTS.md, checks branch and remote, reviews owner-owned edits, and reads the approved issue, requirements and acceptance record. Write a bounded brief with the base SHA, allowed paths, acceptance checks, stop condition and publication authorization.
2. For changes to the Qt editor user interface, the Lead runs the UI design intake (`python3 tools/dynamo_ui_designer.py run`) so the inventory and authorized preset captures are current, then **UI design** (`dynamo_ui_designer`) defines or confirms the surface, dock layout and visual system before implementation. **UI/UX** (`dynamo_ui_ux`) then takes the approved UI specification and reviews the approved interaction workflow. The Lead adds in-scope design decisions and observable checks to the Developer brief and escalates material changes for owner approval. **Developer** is the sole source writer. It implements the brief and runs focused background tests. The Lead freezes the candidate for independent review and records its identity.
3. **Reviewer** checks scope, architecture, correctness, ownership and regression risk. On applicable checkpoints **UI design** reviews the same frozen candidate for surface, layout and visual consistency, and **UI/UX** reviews it for interaction and accessibility. **Verification** records commands, environment, first failures, reruns, evidence and the acceptance result. Read-only checks may run concurrently within the two-child limit. Build profiles with shared output and foreground GUI tests run serially. Only one agent may control the graphical session, and only with explicit authorization.
4. The Lead returns actionable findings to the Developer, then requests fresh independent review or verification for affected changes. Request fresh UI design review when a correction changes the reviewed placement or look, and fresh UI/UX review when it changes the reviewed interaction. Use at most two implementation correction cycles per checkpoint. Preserve logs and escalate the precise blocker when progress stalls.
5. The Lead checks exact staged paths, diff, author and committer identity and authenticated publication account. Publish only authorized verified changes from the primary checkout, without rewriting history. Confirm hosted results and synchronize the checkpoint per AGENTS.md. After hosted CI and website reconciliation succeed, continue to the next eligible approved item within the remaining budget. Stop on unexpected remote movement, publication failure, or unresolved CI failure.

## Qt editor UI design and UI/UX review

UI design and UX are separate roles. **UI design** (`dynamo_ui_designer`) owns how the editor looks and which surface hosts each input or output: visual system tokens, information architecture, dock and panel layout, panel contents and sizes, and the widget component set. **UI/UX** (`dynamo_ui_ux`) owns how an author moves through a task: flows, keyboard and pointer paths, focus order, shortcuts, accessible names and states, and feedback. UI design runs first; UX consumes its approved specification and raises surface or placement conflicts to the Lead. The accepted UI design pass is recorded in [the editor visual system](../design/EDITOR_VISUAL_SYSTEM.md), the companion UX decisions for the new panels and grouped menus are recorded in [the editor UX model](../design/EDITOR_UX.md), and action ownership is tracked in [the editor UI inventory](../design/UI_INVENTORY.md).

The placement rule for UI design: persistent controls an author uses repeatedly belong in dock panels; object and gesture state rendered on the character belongs in the viewport; one-shot commands and preferences stay in menus. The active tab's tools live in the viewport tool panel, and display and camera controls live in the View button. Every input has one primary home, and menus may repeat panel toggles for discoverability. Setup and Animate change what panels show, not where they live.

Both roles work read-only. The Lead runs `python3 tools/dynamo_ui_designer.py` (inventory, authorized capture, findings) and supplies `docs/design/UI_INVENTORY.md`, the preset captures and `docs/design/ui-designer/findings.md`. Accepted UI design decisions are published in `docs/design/` (for example `EDITOR_VISUAL_SYSTEM.md`) before a Developer brief changes editor layout or look.

Use **UI/UX** for changes to editor navigation, focus, shortcuts, viewport gestures or interaction feedback. Use **UI design** for panels, dock layouts, controls, visual tokens and viewport overlays. Give it the approved user task, applicable requirements, existing verified interactions and relevant files or supplied evidence. Ask for the expected flow and checks at planning time. For candidate review, include the frozen candidate identity and request findings with severity, reproduction steps and file references. Record observations against the baseline or candidate in the checkpoint ledger, including any behavior that needs native verification.

The specialist reviews the [editor presentation](../architecture/EDITOR_PRESENTATION.md) and [input architecture](../architecture/EDITOR_INPUT.md) contracts. Its work is read-only and uses source and supplied evidence. The Lead handles design decisions within scope. Reviewer retains independent code review and Verification retains test execution and platform acceptance, including any separately authorized native GUI checks.

## Interactive Claude Code sessions

When the owner works with the Lead directly in Claude Code, the primary session is the Lead. It turns the owner's words into bounded work, keeps the priorities, issues and records, checks results and is the only one that reports to the owner. The team lives in `.claude/agents/`: `animator`, `ui-designer` and `breaker` are read-only specialists, and `coder` can take over an implementation. By default the Lead writes the code itself, and the team is there to exchange ideas and to attack the result. The Codex roles above are separate and do not run in these sessions.

| Stage | Who | Result |
|---|---|---|
| 1. Need | `animator` | What costs time in real work, worst first |
| 2. Design | `ui-designer` | One proposal that answers the need |
| 3. Decision | Owner | Approval or a correction |
| 4. Change | Lead, or `coder` when that pays off | The implementation and the results of the covering tests |
| 5. Attack | `breaker` | Findings with steps and evidence |
| 6. Close | Whoever wrote the change corrects it, Lead checks, `animator` tries it when the way of working changed | Corrections, open problems and one summary |

Use only the stages that the work needs:

| Work | Stages |
|---|---|
| Correction of a few lines, or documentation | 4 |
| Core, runtime or command change | 4, 5, 6 |
| Small change in an existing panel | 2, 4, 5, 6, and 3 when placement or behavior changes |
| New panel or new way of working | 1 to 6 |

- Only one writes source code at a time: the Lead does not edit code while `coder` works, and no other session writes in the same checkout.
- `coder` gets a change only when it is large and self-contained, or when the owner asks for it. The Lead says so before it starts, because an extra agent costs time and tokens.
- The Lead continues the same `coder` for follow-up work, so that it keeps what it has read. The Lead reads the diff and the test results before it accepts them, and handles commits as the owner has authorized.
- At most two agents run at the same time, and only one agent controls the graphical session, with explicit authorization.
- The Lead passes a report on when the next stage needs it. Reviewers who should be independent do not see each other's reports.
- Each brief names the task, the files or commit range, what to check, the limits and the length of the report. Start the task name with the role, for example `Animator: key a walk cycle`.
- After the attack there is one correction round. If a serious problem remains, the owner decides before a second round.
- There is no separate UX specialist here. `animator` reports problems in the flow, and the Lead checks keyboard paths, focus and accessible names.

### Meetings

The owner can ask for a meeting between two or three of the team on one topic, for example a new panel or the layout of the viewport. A small decision does not need one. `coder` can join to say what exists, what a wish costs and what would be simpler, and changes no file in a meeting. The Lead moderates.

1. **Opening.** Each member studies the topic without the others' reports.
2. **Discussion.** Each reads the others' reports, says what it accepts and rejects, and asks at most three questions. Each objects to at least one point or shows the evidence for accepting all.
3. **Agreement.** `ui-designer`, or else the first member, writes one proposal. The others accept it or name what blocks it.

The meeting runs to its end. Notes from the owner go to every member in the next round. The Lead then reports what was agreed, what stays open and which decisions the owner has to make. The result is a proposal. Nothing is implemented before the owner approves it.

Specialist reports are advice and evidence. They do not replace the independent review, verification, acceptance and publication gates of this document.

## State and recovery

Use the [roadmap](ROADMAP.md), [verification report](PHASE_07_VERIFICATION.md), professional registry, development inventory and [roadmap data contract](../design/ROADMAP_DATA_CONTRACT.md) as sources of truth. Git and issue evidence carry accepted decisions. Keep a short private run ledger outside tracked files with the issue, owner decision and scope, base and candidate identity, agent reports, test log locations, CI and deployment URLs, and next action. Record blockers and unresolved incidents by issue. Avoid duplicating the inventory or checking in private notes, local paths or raw logs.

After interruption, resume the Codex session if available. Re-read the ledger and compare the current branch, remote, index and working tree against the recorded candidate. Re-run any unconfirmed gate. Check publication on the remote before attempting it again. Restart an interrupted child from the frozen brief when necessary.

## Permissions and budget

Custom role instructions constrain behavior. Native children inherit the session sandbox, approval mode and tool access. Use a read-only parent for a review-only run, or a separate read-only CLI session for an independently enforced review boundary. Verification may write build output and evidence in approved locations. Do not override managed controls or broaden permissions to avoid an approval gate.

Escalate material product behavior, security, licensing, architecture, API/runtime and file-format changes, out-of-scope work, destructive Git operations, paid commitments and releases. Ordinary implementation decisions remain with the Lead. Preserve independent acceptance, verification and release status.

The project caps concurrent child threads at two. The Lead delegates a bounded brief, keeps model selection inherited, avoids duplicate scans and reports, and stops repeated attempts that produce no new evidence. Scheduling and paid usage require an explicitly approved finite operating budget. A roadmap item with unresolved material decisions stays at planning.

## Activation

After owner approval, open the primary checkout in Codex and submit:

> Enable the DynaMo checkpoint workflow for the following explicitly approved work item: [issue, scope, native-test authorization, publication authorization]. Act as Lead. Load docs/development/AGENT_WORKFLOW.md, use the Dynamo project roles, and complete the checkpoint within the approved scope. Stop at material owner gates and before any unapproved item.

Use the [operator guide](LOCAL_CODEX_SUPERVISOR.md) for foreground execution, verified resume and the private checkpoint ledger. Keep scheduled execution disabled until the owner approves its time, usage and spending limits.

## Infrastructure validation

The local read-only demo completed with Codex CLI 0.177.3. The coordinator spawned the configured Developer to draft a checkpoint note in its response, then spawned the configured Reviewer to verify the note against Git HEAD and the read-only brief. Git verified the published PRO-042 checkpoint. The demo wrote no project files and did not invoke the GUI, publish, or perform feature implementation. Native test execution and publication from an orchestrated feature run remain to be validated after activation.

Reproduce from the primary checkout with:

```sh
codex -s read-only -a on-request exec --json \
  'Read-only workflow demonstration. Spawn dynamo_developer to draft a two-line checkpoint note in chat only. Then spawn dynamo_reviewer to check the note independently against Git HEAD and scope. No file edits, GUI, external writes, commits or pushes.'
```

## Controlled development authority

The Lead owns routine roadmap selection, delegation, technical decisions and publication of independently verified checkpoints. Eligibility requires approved requirements, satisfied dependencies, a bounded allowlist, available verification and no unresolved material owner gate. An existing task restriction overrides general roadmap eligibility. Proceed to implementation only if the item's actual requirements are approved and no material decision remains.

Before a routine push, compare the full candidate and staged diffs, reconcile the exact remote baseline, and check for duplicate publication. Preserve unrelated owner changes and use a normal push to develop. Reconcile hosted CI and website synchronization before admitting the next checkpoint. A failed publication, unexpected remote state, unresolved hosted failure or unavailable required graphical session stops the checkpoint. Releases, destructive operations, force pushes, spending changes, permission expansion and work outside approved scope require separate approval.

## Routine workflow context

Track the workflow and operator guide with the role definitions and launcher. The Lead should use the tracked guide from the approved baseline and resolve ordinary implementation choices within the brief. When required evidence is absent from that baseline, preflight resolves it through the brief's explicitly approved evidence sources. Record and verify the source SHA-256, supply the minimum required text read-only, and keep the evidence outside the editable candidate paths. Never treat evidence as new authorization or use it to widen permissions. Stop for an owner decision when the missing source changes the approved scope or cannot be verified.
