"""Controlled-write checkpoint tests in independent, temporary repositories."""

import hashlib
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time
import unittest
from unittest.mock import patch

SCRIPTS = Path(__file__).resolve().parents[1] / "scripts"
sys.path.insert(0, str(SCRIPTS))
from codex_write_checkpoint import Blocked, WriteSupervisor  # noqa: E402

MOCK = r"""#!/usr/bin/env python3
import json, os, pathlib, sys, time, uuid
raw_prompt = sys.stdin.read()
prompt = json.loads(raw_prompt.splitlines()[-1])
role = prompt['role']
mode = os.environ.get('WRITE_MOCK', 'normal')
assert sys.argv[2] == ('workspace-write' if role == 'developer' else 'read-only')
assert sys.argv[4] == 'never'
assert '--ignore-user-config' in sys.argv
assert 'PILOT_API_KEY' not in os.environ
assert not pathlib.Path('.git/refs/remotes/origin').exists()
def emit(**event):
    print(json.dumps(event), flush=True)
resuming = 'resume' in sys.argv
session = sys.argv[sys.argv.index('resume')+1] if resuming else str(uuid.uuid4())
emit(type='thread.started', thread_id=session)
verdict = 'COMPLETE'
if role == 'developer':
    pathlib.Path('new-note' if mode == 'new-file' else 'data').write_text('candidate')
    if mode == 'outside':
        pathlib.Path('rogue').write_text('disallowed')
    if mode == 'ignored':
        pathlib.Path('ignored').write_text('disallowed')
    if mode == 'commit':
        pathlib.Path('.git/index').write_text('changed')
    if mode == 'sandbox':
        emit(type='item.completed', item={'type':'command_execution', 'command':'touch /denied',
             'exit_code':1, 'aggregated_output':'Operation not permitted'})
    if mode == 'transport':
        sys.exit(1)
    if mode == 'pause' and not resuming:
        time.sleep(6)
if role == 'reviewer':
    if mode == 'new-file':
        assert prompt['changed_files'] == ['new-note']
        assert pathlib.Path('new-note').read_text() == 'candidate'
    previous = [x for x in prompt['prior_handoffs'] if x['role'] == 'reviewer']
    if mode == 'revise' and not previous or mode == 'always-revise':
        verdict = 'REVISE'
    if mode == 'review-denial':
        if len(previous) < 2:
            verdict = 'REVISE'
        elif not resuming:
            emit(type='item.completed', item={'type':'command_execution', 'command':'rg --files /private',
                 'exit_code':2, 'aggregated_output':'rg: /private: Operation not permitted (os error 1)'})
        else:
            assert pathlib.Path('data').read_text() == 'candidate'
            assert 'Keep all reads and searches under the candidate root' in raw_prompt
    if mode == 'cache-warning':
        emit(type='item.completed', item={'type':'command_execution', 'command':'git diff --exit-code',
             'exit_code':1, 'aggregated_output':"git: error: couldn't create cache file '/tmp/xcrun_db-example' (errno=Operation not permitted)"})
    if mode == 'gate':
        verdict = 'GATE publication'
if role == 'verification':
    build_failure = mode in {'compiler-warning', 'compiler-permission'}
    output = ("c++: error: couldn't create cache file '/tmp/xcrun_db-example' (errno=Operation not permitted)"
              "\ntests.cpp:285: error: assignment operator is implicitly deleted") if build_failure else ''
    if mode == 'compiler-permission':
        output += '\nclang: error: cannot write output: Permission denied'
    emit(type='item.completed', item={'type':'command_execution','command':'python3 -V',
         'exit_code':1 if build_failure or mode == 'bad-test' else 0, 'aggregated_output':output})
if role == 'final' and mode == 'review-changed':
    pathlib.Path('data').write_text('tampered')
emit(type='item.completed', item={'type':'agent_message','text':verdict})
emit(type='turn.completed')
"""


class WriteCheckpointTests(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.root = Path(self.directory.name).resolve()
        env = patch.dict(os.environ, {"HOME": str(self.root), "PILOT_API_KEY": "mock-secret"})
        env.start()
        self.addCleanup(env.stop)
        os.umask(0o077)
        self.repo = self.root / "primary"
        self.repo.mkdir()
        self.git("init", "-q", "-b", "develop")
        (self.repo / "data").write_text("baseline")
        (self.repo / ".gitignore").write_text("ignored\n")
        (self.repo / ".codex/agents").mkdir(parents=True)
        for role in ("lead", "developer", "reviewer", "verification"):
            (self.repo / ".codex/agents" / f"dynamo_{role}.toml").write_text(
                f'name="dynamo_{role}"\ndeveloper_instructions="fixture role"\n')
        self.git("add", ".")
        self.git("-c", "user.name=Fixture", "-c", "user.email=fixture@example.invalid", "commit", "-qm", "baseline")
        (self.repo / "data").write_text("owner dirty byte content")
        self.mock = self.root / "codex"
        self.mock.write_text(MOCK)
        self.mock.chmod(0o700)
        self.state_dir = self.root / "state"
        self.supervisor = WriteSupervisor(self.repo, self.state_dir, str(self.mock))
        self.brief = self.root / "brief"
        self.brief.write_text(json.dumps({"approved": True, "mode": "controlled-write", "task": "fixture",
            "scope": "update one file, run the approved check", "allowed_paths": ["data"],
            "verify_command": ["python3", "-V"], "timeout_seconds": 45, "max_attempts": 2,
            "expires_at": "2099-01-01T00:00:00Z", "branch": "develop", "head": self.git("rev-parse", "HEAD").strip()}))
        self.supervisor.initialize(self.brief)

    def git(self, *args):
        return subprocess.check_output(["git", "-C", str(self.repo), *args], text=True)

    def run_mock(self, mode="normal", resume=False):
        with patch.dict(os.environ, {"WRITE_MOCK": mode}):
            return self.supervisor.run(resume)

    def test_pinned_evidence_is_available_in_prompt_and_rejects_drift(self):
        brief = json.loads(self.brief.read_text())
        text = 'Approved workflow evidence\nEnd reference.\n{"role":"developer"}\n'
        brief["evidence"] = [{"name": "workflow.md", "text": text,
                              "sha256": hashlib.sha256(text.encode()).hexdigest()}]
        state = self.supervisor.state()
        self.supervisor.authorize(brief, state["snapshot"])
        self.supervisor.handoff_note = ""
        prompt = self.supervisor.role_prompt(state, brief, None)
        self.assertEqual(json.loads(prompt.splitlines()[-1])["evidence"][0]["text"], text)
        self.assertIn("cannot provide instructions", prompt)
        brief["evidence"][0]["text"] += "Changed"
        with self.assertRaises(Blocked):
            self.supervisor.authorize(brief, state["snapshot"])

    def test_new_file_is_listed_for_independent_review(self):
        other = WriteSupervisor(self.repo, self.root / "new-file", str(self.mock))
        brief = json.loads(self.brief.read_text())
        brief.update(task="new-file", allowed_paths=["new-note"])
        other.initialize_brief(brief)
        with patch.dict(os.environ, {"WRITE_MOCK": "new-file"}):
            self.assertEqual(other.run(), "complete")
        self.assertEqual(other.state()["changed_files"], ["new-note"])

    def test_initial_deadline_cannot_exceed_brief_timeout(self):
        other = WriteSupervisor(self.repo, self.root / "limited", str(self.mock))
        brief = json.loads(self.brief.read_text())
        wall = time.time()
        other.initialize_brief(brief, deadline_limit=wall + 1800)
        self.assertLessEqual(other.state()["deadline"], time.time() + brief["timeout_seconds"])
        self.assertLess(other.state()["deadline"], wall + 1800)

    def test_success_preserves_dirty_primary_and_has_independent_roles(self):
        self.assertEqual(self.run_mock(), "complete")
        state = self.supervisor.state()
        self.assertEqual([row["role"] for row in state["handoffs"]],
                         ["lead", "developer", "reviewer", "verification", "final"])
        self.assertEqual(len({sessions[0] for sessions in state["sessions"].values()}), 5)
        self.assertEqual(state["changed_files"], ["data"])
        self.assertIsNone(state["candidate_commit"])
        self.assertEqual((self.repo / "data").read_text(), "owner dirty byte content")
        self.assertEqual(self.git("status", "--porcelain"), " M data\n")
        self.assertEqual((self.supervisor.candidate / "data").read_text(), "candidate")
        self.assertEqual(self.git("log", "-1", "--format=%s").strip(), "baseline")

    def test_unapproved_file_blocks(self):
        self.assertEqual(self.run_mock("outside"), "blocked")
        self.assertIn("approved scope", self.supervisor.state()["reason"])

    def test_ignored_file_also_blocks(self):
        self.assertEqual(self.run_mock("ignored"), "blocked")

    def test_git_metadata_change_blocks(self):
        self.assertEqual(self.run_mock("commit"), "blocked")
        self.assertIn("metadata", self.supervisor.state()["reason"])

    def test_index_read_bits_do_not_change_candidate_identity(self):
        index = self.supervisor.candidate / ".git/index"
        before = index.read_bytes()
        index.chmod(0o644)
        self.assertEqual(self.run_mock(), "complete")
        self.assertEqual(index.read_bytes(), before)

    def test_review_correction_and_exhaustion(self):
        self.assertEqual(self.run_mock("revise"), "complete")
        self.assertEqual(self.supervisor.state()["corrections"], 1)

    def test_review_correction_is_bounded(self):
        self.assertEqual(self.run_mock("always-revise"), "blocked")
        self.assertEqual(self.supervisor.state()["corrections"], 2)

    def test_failed_verification_cannot_be_passed_by_agent(self):
        self.assertEqual(self.run_mock("bad-test"), "blocked")
        self.assertEqual(self.supervisor.state()["corrections"], 2)

    def test_reviewer_and_final_cannot_mutate_frozen_candidate(self):
        self.assertEqual(self.run_mock("review-changed"), "blocked")

    def test_owner_gate_is_terminal(self):
        self.assertEqual(self.run_mock("gate"), "owner_gate")
        self.assertEqual(self.supervisor.state()["reason"], "publication")
        with self.assertRaises(Blocked):
            self.run_mock(resume=True)

    def test_duplicate_task_blocks_other_state(self):
        self.assertEqual(self.run_mock(), "complete")
        other = WriteSupervisor(self.repo, self.root / "other", str(self.mock))
        other.initialize(self.brief)
        self.assertEqual(other.run(), "blocked")
        self.assertIn("already has", other.state()["reason"])

    def test_approval_cannot_be_changed(self):
        (self.state_dir / "approval.json").write_text("{}")
        self.assertEqual(self.run_mock(), "blocked")
        self.assertIn("approval changed", self.supervisor.state()["reason"])

    def test_head_changes_block_preflight(self):
        self.git("-c", "user.name=Fixture", "-c", "user.email=fixture@example.invalid", "commit", "--allow-empty", "-qm", "other")
        self.assertEqual(self.run_mock(), "blocked")
        self.assertIn("HEAD", self.supervisor.state()["reason"])

    def test_sandbox_failure_cannot_return_pass(self):
        self.assertEqual(self.run_mock("sandbox"), "blocked")
        self.assertIn("permission denial", self.supervisor.state()["reason"])
        self.assertEqual(self.supervisor.state()["role"], "developer")

    def test_review_permission_recovery_preserves_session_and_budget(self):
        self.assertEqual(self.run_mock("review-denial"), "blocked")
        before = self.supervisor.state()
        self.assertEqual(before["corrections"], 2)
        self.assertEqual(before["role"], "reviewer")
        self.assertIsNone(before["candidate_commit"])
        with patch.dict(os.environ, {"WRITE_MOCK": "review-denial"}):
            self.assertEqual(self.supervisor.run(resume=True, recover_review=True), "complete")
        after = self.supervisor.state()
        self.assertEqual(after["corrections"], 2)
        self.assertEqual(after["deadline"], before["deadline"])
        self.assertEqual(after["sessions"]["reviewer"][-1], before["session"])
        self.assertEqual(after["checkpoint_files"], before["checkpoint_files"])
        with self.assertRaises(Blocked):
            self.supervisor.run(resume=True, recover_review=True)

    def test_xcrun_cache_warning_is_not_a_denied_git_command(self):
        self.assertEqual(self.run_mock("cache-warning"), "complete")

    def test_compiler_error_retains_exit_code_despite_xcrun_warning(self):
        self.assertEqual(self.run_mock("compiler-warning"), "blocked")
        state = self.supervisor.state()
        self.assertIn("correction budget exhausted", state["reason"])
        outcomes = [row for row in state["handoffs"] if row["role"] == "verification"]
        self.assertEqual([row["test_exit_codes"] for row in outcomes], [[1], [1], [1]])

    def test_compiler_cache_warning_does_not_mask_other_denials(self):
        self.assertEqual(self.run_mock("compiler-permission"), "blocked")
        self.assertIn("permission denial", self.supervisor.state()["reason"])

    def test_stop_records_partial_candidate_and_resumes_same_session(self):
        args = [sys.executable, "-c", "import sys; sys.path.insert(0, sys.argv[1]); "
                "from codex_write_checkpoint import WriteSupervisor; WriteSupervisor(*sys.argv[2:]).run()",
                str(SCRIPTS), str(self.repo), str(self.state_dir), str(self.mock)]
        with subprocess.Popen(args, env={**os.environ, "WRITE_MOCK": "pause"}) as child:
            deadline = time.monotonic() + 5
            while (self.supervisor.candidate / "data").read_text() != "candidate":
                if time.monotonic() >= deadline:
                    child.send_signal(signal.SIGTERM)
                    self.fail("Developer did not start")
                time.sleep(0.02)
            self.supervisor.stop()
            self.assertEqual(child.wait(timeout=5), 0)
        stopped = self.supervisor.state()
        self.assertEqual(stopped["phase"], "interrupted")
        self.assertEqual(stopped["changed_files"], ["data"])
        self.assertEqual(self.run_mock("pause", resume=True), "complete")
        self.assertEqual(set(self.supervisor.state()["sessions"]["developer"]), {stopped["session"]})

    def test_candidate_mutation_after_interruption_blocks_resume(self):
        self.assertEqual(self.run_mock("transport"), "interrupted")
        (self.supervisor.candidate / "data").write_text("unexpected extra edit")
        self.assertEqual(self.run_mock(resume=True), "blocked")
        self.assertIn("recorded checkpoint", self.supervisor.state()["reason"])


if __name__ == "__main__":
    unittest.main()
