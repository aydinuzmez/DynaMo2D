# Local Codex checkpoint supervisor

The foreground supervisor runs read-only and isolated controlled-write checkpoints. It uses the [agent workflow](AGENT_WORKFLOW.md), the existing project roles, and native `codex exec --json` / `codex exec resume <session-id>` on the installed CLI. The owner starts or resumes each run. Installation adds no startup job or scheduler.

## Approve and operate a checkpoint

Run from the primary checkout with local Codex authentication already configured. Prepare a private JSON brief whose fields match this example. Replace the scope, expiration and SHA with the actual owner-approved values.

```json
{
  "task": "read-only pilot",
  "scope": "Inspect the approved checkpoint and return a scoped result.",
  "approved": true,
  "mode": "read-only",
  "expires_at": "2026-12-15T00:00:00Z",
  "branch": "develop",
  "head": "9d62c5379b596dd87f5165813bdf210b5395dc18",
  "timeout_seconds": 90,
  "max_attempts": 2
}
```

```sh
state_dir="$HOME/.codex/dynamo-checkpoints/pilot"
python3 scripts/codex_supervisor.py --state-dir "$state_dir" init "$HOME/.codex/dynamo-brief.json"
python3 scripts/codex_supervisor.py --state-dir "$state_dir" start
python3 scripts/codex_supervisor.py --state-dir "$state_dir" status
python3 scripts/codex_supervisor.py --state-dir "$state_dir" stop
python3 scripts/codex_supervisor.py --state-dir "$state_dir" resume
python3 scripts/codex_supervisor.py --state-dir "$state_dir" decisions
```

Use `status`, `stop` and `decisions` from another terminal while the foreground run is active. `stop` requests interruption of the current run ID. `resume` uses only the original recorded UUID and the original unexpired brief. Completed and owner-gated checkpoints cannot resume. A controlled-write Reviewer permission stop supports the explicit recovery operation below. After an owner gate, record the owner's decision in the private workflow ledger and initialize a distinct approved brief and checkpoint directory. Never alter an active approval to widen scope. The literal final line `COMPLETE` records completion; `GATE <category>` records the pending approval. Other outcomes fail closed.

## State, locking and protection

The owner-only state directory holds `approval.json`, atomic `checkpoint.json`, allowlisted `events.jsonl` and, when requested, `stop.json`. A per-checkout hash names the lock and approval claims under `~/.codex/dynamo-supervisor-locks/`. A claimed controlled-write task cannot start under another state directory. A Codex child inherits the lock descriptor so the mock abrupt-exit regression can prove that a second run waits for the original process. After a hard supervisor kill, inspect status and the surviving process before resuming. Automatic termination of a live orphan was not exercised with real Codex.

The supervisor checks branch, HEAD, index, tracked and nonignored untracked file content and status before running, about every two seconds while processing events, and before accepting a result. Local uncommitted edits are allowed at initialization and become part of that fingerprint. Ignored build artifacts and remote Git state are outside this mechanism. The owner should verify the remote baseline before approving a brief. Submodules and special checkout files require manual inspection.

Timeouts are per attempt, from one to 1,800 seconds. The owner can allow one to three total attempts. Retries require explicit resume. Normal stop terminates the child process group and escalates to a kill after a bounded grace period if needed. After a missing session, inspect manually. The supervisor never substitutes the latest session or silently starts a replacement.

Read-only Codex execution uses an approval policy that denies escalation, disables apps and plugins, clears MCP configuration, and avoids the user configuration layer. It uses no bypass flags and retains managed restrictions. There are no Git or GitHub mutation commands, native GUI launch or publication operations in the supervisor. The approved brief must also prohibit external side effects. Review and Verification remain distinct roles, with no publication authority. Treat the checkout, CLI and trusted project configuration as prerequisites. This is not a containment boundary for an untrusted executable or a compromised local account.

Supervisor logs retain fixed event classes, state transitions, and fixed gate categories. Raw model messages, commands, tool results and subprocess stderr are discarded. Common token and password environment variables are stripped from the child. Codex keeps its own session history for resume, so do not put secrets into prompts, brief files or model-visible input. The supervisor does not sanitize or retain Codex's internal transcripts.

## Validation and next approval

Run `python3 tests/test_codex_supervisor.py -v` for isolated temporary-repository tests. The real read-only integration uses an approved Git inspection brief with the installed Codex CLI. Resume, abnormal death and timeout recovery have mock coverage. Use `python3 -B -m unittest discover -s tests -p 'test_codex*.py'` for the combined supervisor regression suite. Scheduling requires the owner to approve a finite operating budget.

## PRO-042 reconciliation pilot

The real-repository controlled-write pilot reconciled the accepted Stage 1 evidence and the local Issue #195 mapping against the verification report and live Project status. It preserved the acceptance statement, Partial / PARTIAL classification and 16/87 coverage. The existing public inventory and roadmap snapshot already reflected Testing / PARTIAL. The accepted reconciliation changes only the professional registry, its Markdown presentation and the local mapping.

## Controlled-write checkpoints

Use `--write` on each invocation. A controlled brief has the same common fields as the read-only brief, with `mode` set to `controlled-write`, a stable task ID made of letters, numbers, underscores or hyphens, an `allowed_paths` array, and a `verify_command` argument array. For example, a disposable fixture can approve `"allowed_paths": ["message.txt"]` and `"verify_command": ["python3", "-c", "from pathlib import Path; assert Path('message.txt').read_text() == 'verified\\n'"]`. A trailing slash allows a directory tree. Use an existing parent or explicitly authorize the new directory tree. Paths are relative to the candidate. Git metadata, automation and agent instruction paths cannot be authorized.

```sh
state_dir="$HOME/.codex/dynamo-checkpoints/approved-task"
python3 scripts/codex_supervisor.py --write --state-dir "$state_dir" init "$HOME/.codex/dynamo-write-brief.json"
python3 scripts/codex_supervisor.py --write --state-dir "$state_dir" start
python3 scripts/codex_supervisor.py --write --state-dir "$state_dir" status
python3 scripts/codex_supervisor.py --write --state-dir "$state_dir" stop
python3 scripts/codex_supervisor.py --write --state-dir "$state_dir" resume
python3 scripts/codex_supervisor.py --write --state-dir "$state_dir" decisions
```

Initialization fetches only the approved commit into a private, detached checkout with its own object database and no remotes. This provides a stronger Git boundary than a linked worktree sharing the primary repository's refs. No dirty primary files are copied. Inspect the result with `git -C "$state_dir/candidate" diff` and `git -C "$state_dir/candidate" status --short`. A complete checkpoint contains an uncommitted candidate. It has no commit or publication action.

Each role is a separate CLI session. The supervisor loads the project role instructions and runs Lead, Developer, Reviewer, Verification and Lead closeout in order. Only Developer receives workspace-write. Shell networking, extra writable roots, temporary-directory write exceptions, hooks, subagent spawning, apps and plugins are disabled for controlled stages. Approval escalation is denied and MCP configuration is cleared. Review and Verification inspect the frozen candidate read-only. The Verification stage must emit a successful tool result for the exact approved command. The supervisor records role decisions and matching test exit codes. It passes bounded explanatory notes between roles in memory. After restart only fixed decisions and session records survive. The review loop allows two corrections. It never infers PASS from the Developer's verdict.

The state records the task and approval hash, primary baseline fingerprint, original candidate hashes and Git metadata, changed paths, per-role sessions and outcomes, and test results. Before and during execution it detects changes in the primary checkout. It checks the candidate Git metadata and scope throughout, including ignored and untracked files. Scope violations anywhere in the isolated candidate reject the task. Scope checking is reconciliation within the private checkout, so a Developer may write an off-scope file inside that checkout before detection. The checkpoint remains inspectable after rejection. Review, test and closeout turns require the exact frozen candidate. The verification command must work without source or build-output writes under the read-only sandbox.

The whole checkpoint has a persisted elapsed-time budget, at most 15 role invocations, a bounded per-role resume count, and bounded file inventory and Codex event sizes. These limits do not set a provider spending ceiling or OS-wide process/disk quota. Controlled mode records the latest allowed partial candidate on graceful interruption. Resume requires that exact fingerprint and the recorded role UUID. Abrupt loss with unrecorded writes, an interrupted boundary without a UUID, changed code/configuration, a stale approval, or an unexpected ref/index change requires manual inspection. To discard a rejected candidate, inspect it and remove the private checkpoint through an owner-approved operation. The supervisor never resets the primary checkout or cleans potentially valuable partial edits.

See the [Codex configuration reference](https://learn.chatgpt.com/docs/config-file/config-reference) for sandbox settings. The mode assumes a trusted host and installed CLI. Codex's internal session history is separate from the sanitized supervisor ledger. Keep secrets outside briefs and role reports.

## Recover a Reviewer permission stop

The real pilot Reviewer searched outside the candidate and received an OS permission denial. The maintained Reviewer prompt supplies its role and approved brief, and directs all searches to the candidate. Git launch wrappers can also report a denied temporary xcrun cache write. The supervisor recognizes that specific diagnostic without dismissing other permission denials.

Use `recover-review` only for an owner-authorized continuation of a blocked Reviewer session. It uses the same session ID, frozen candidate, task claim, approval, deadline and correction count. It allows one recovery attempt and retains the prior stop event. It does not expand sandbox permissions.

```sh
python3 -B scripts/codex_supervisor.py --write --state-dir "$state_dir" recover-review
```

## Bounded intake and activation

The finite queue accepts an owner-only JSON manifest with `approved`, `expires_at`, `wall_seconds` and one entry in `entries`. Each entry names an adjacent `brief` and its exact `sha256`. Use persistent private paths and existing checkpoint commands for individual investigations.

```sh
python3 -B scripts/codex_checkpoint_queue.py --state-dir "$state_dir" --manifest "$manifest" start
python3 -B scripts/codex_checkpoint_queue.py --state-dir "$state_dir" --manifest "$manifest" stop
python3 -B scripts/codex_checkpoint_queue.py --state-dir "$state_dir" --manifest "$manifest" resume
python3 -B scripts/codex_checkpoint_queue.py --state-dir "$state_dir" --manifest "$manifest" status
```

The queue currently stops at the first accepted local candidate. Lead publication and hosted validation remain separate. Automatic continuation after publication requires a verified publication handoff and is pending. Keep the queue and scheduler inactive until the operating budget is approved.

## Clean checkout checklist

Use a POSIX host with Git, Python 3.11 or newer, and an authenticated Codex CLI supporting JSON events and session resume. A checkpoint requires an approved brief and the four project role definitions in the primary checkout. Keep the manifest, briefs, state and logs in owner-only local directories outside Git. Preflight the exact verification command and any project dependencies independently.

Run the combined supervisor regression suite from a clean checkout. For a real smoke checkpoint, use an isolated temporary Git repository and an approved documentation-only brief. Check that the five roles run serially, that Reviewer and Verification remain read-only, and that the final candidate is unpublished. Review the persisted matching Verification command exit code. This smoke test does not exercise product builds or hosted services.

A controlled-write brief may include an optional `evidence` array of up to three entries, each with `name`, `sha256` and UTF-8 `text` no larger than 32 KiB. Calculate the SHA-256 from the approved UTF-8 bytes, including any final newline. The supervisor checks the digest and the enclosing brief integrity, then supplies the text in role context as read-only evidence. Evidence remains in private approval state and Codex session history. Keep secrets out of it. No extra filesystem permissions are granted.
