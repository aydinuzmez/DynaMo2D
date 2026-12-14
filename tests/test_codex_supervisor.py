"""Local supervisor tests with isolated Git repositories and a mock Codex CLI."""

import importlib.util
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

SCRIPT = Path(__file__).resolve().parents[1] / "scripts/codex_supervisor.py"
SPEC = importlib.util.spec_from_file_location("supervisor", SCRIPT)
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)
MOCK = """#!/usr/bin/env python3
import json, os, sys, time
assert sys.argv[1:5] == ['-s', 'read-only', '-a', 'never']
assert '--ignore-user-config' in sys.argv
assert 'PILOT_API_KEY' not in os.environ
sys.stdin.read()
def emit(**event):
    print(json.dumps(event), flush=True)
mode = os.environ.get('MOCK_MODE', 'complete')
if mode == 'malformed':
    print('PRIVATE-MOCK-SECRET', flush=True)
    sys.exit()
if mode != 'missing':
    emit(type='thread.started', thread_id='84c018ac-5b74-4620-8a77-dcbf97276dec')
if mode == 'wait':
    time.sleep(4)
if mode == 'fail':
    sys.exit(1)
if mode == 'gate':
    text = 'PRIVATE-MOCK-SECRET\\nGATE publication'
else:
    text = 'PRIVATE-MOCK-SECRET\\nCOMPLETE'
emit(type='item.completed', item={'type': 'agent_message', 'text': text})
emit(type='turn.completed', secret='PRIVATE-MOCK-SECRET')
"""


class SupervisorTests(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.root = Path(self.folder.name).resolve()
        self.environment = patch.dict(os.environ, {"HOME": str(self.root), "PILOT_API_KEY": "private"})
        self.environment.start()
        self.addCleanup(self.environment.stop)
        self.repo = self.root / "repo"
        self.repo.mkdir()
        self.git("init", "-q", "-b", "develop")
        (self.repo / "data").write_text("base")
        self.git("add", "data")
        self.git("-c", "user.name=Test", "-c", "user.email=test@example.invalid", "commit", "-qm", "base")
        (self.repo / "data").write_text("preexisting edit")
        self.mock = self.root / "codex"
        self.mock.write_text(MOCK)
        self.mock.chmod(0o700)
        os.umask(0o077)
        self.supervisor = MODULE.Supervisor(self.repo, self.root / "state", str(self.mock))
        self.approval = self.root / "brief.json"
        self.approval.write_text(json.dumps({"task": "pilot", "scope": "read-only Git inspection",
            "approved": True, "mode": "read-only", "expires_at": "2099-01-01T00:00:00Z",
            "head": MODULE.snapshot(self.repo)["head"], "branch": "develop",
            "timeout_seconds": 1, "max_attempts": 2}))
        self.supervisor.initialize(self.approval)

    def git(self, *args):
        subprocess.run(["git", "-C", str(self.repo), *args], check=True, capture_output=True)

    def run_mock(self, mode, resume=False):
        with patch.dict(os.environ, {"MOCK_MODE": mode}):
            return self.supervisor.run(resume)

    def test_success_rejects_duplicate_and_preserves_checkout(self):
        self.assertEqual(self.run_mock("complete"), "complete")
        with self.assertRaisesRegex(MODULE.Blocked, "current state"):
            self.run_mock("complete")
        self.assertEqual((self.repo / "data").read_text(), "preexisting edit")
        self.assertNotIn("PRIVATE-MOCK-SECRET", (self.supervisor.root / "events.jsonl").read_text())
        self.assertNotIn("PRIVATE-MOCK-SECRET", self.supervisor.state_file.read_text())
        self.assertEqual(self.supervisor.state_file.stat().st_mode & 0o777, 0o600)

    def test_lock_is_per_checkout_and_releases(self):
        other = MODULE.Supervisor(self.repo, self.root / "other", str(self.mock))
        with self.supervisor.lock(), self.assertRaisesRegex(MODULE.Blocked, "holds"):
            other.lock().__enter__()
        with other.lock():
            pass

    def test_same_approval_cannot_start_from_another_directory(self):
        self.assertEqual(self.run_mock("complete"), "complete")
        other = MODULE.Supervisor(self.repo, self.root / "other", str(self.mock))
        other.initialize(self.approval)
        with self.assertRaisesRegex(MODULE.Blocked, "another checkpoint"):
            other.run()

    def test_timeout_resume_and_retry_exhaustion(self):
        self.assertEqual(self.run_mock("wait"), "interrupted")
        self.assertEqual(self.run_mock("fail", resume=True), "interrupted")
        with self.assertRaisesRegex(MODULE.Blocked, "budget"):
            self.run_mock("complete", resume=True)

    def test_resume_from_matching_head(self):
        self.assertEqual(self.run_mock("fail"), "interrupted")
        self.assertEqual(self.run_mock("complete", resume=True), "complete")

    def test_resume_rejects_new_head(self):
        self.assertEqual(self.run_mock("fail"), "interrupted")
        self.git("-c", "user.name=Test", "-c", "user.email=test@example.invalid", "commit", "--allow-empty", "-qm", "other")
        with self.assertRaisesRegex(MODULE.Blocked, "HEAD"):
            self.run_mock("complete", resume=True)

    def test_existing_unstaged_file_content_changes_are_detected(self):
        self.assertEqual(self.run_mock("fail"), "interrupted")
        (self.repo / "data").write_text("different content under same git status")
        with self.assertRaisesRegex(MODULE.Blocked, "working tree"):
            self.run_mock("complete", resume=True)

    def test_publication_gate_cannot_resume(self):
        self.assertEqual(self.run_mock("gate"), "owner_gate")
        self.assertEqual(self.supervisor.state()["reason"], "publication")
        with self.assertRaisesRegex(MODULE.Blocked, "current state"):
            self.run_mock("complete", resume=True)

    def test_unapproved_or_altered_brief_stops(self):
        (self.supervisor.root / "approval.json").write_text("{}")
        with self.assertRaisesRegex(MODULE.Blocked, "approval changed"):
            self.run_mock("complete")

    def test_malformed_event_not_logged(self):
        self.assertEqual(self.run_mock("malformed"), "blocked")
        self.assertNotIn("PRIVATE-MOCK-SECRET", (self.supervisor.root / "events.jsonl").read_text())

    def test_missing_session_cannot_resume(self):
        self.assertEqual(self.run_mock("missing"), "blocked")
        self.assertIsNone(self.supervisor.state()["session"])

    def child(self):
        return subprocess.Popen([sys.executable, "-c",
            "import sys; sys.path.insert(0, sys.argv[1]); from codex_supervisor import Supervisor; "
            "Supervisor(*sys.argv[2:]).run()",
            str(SCRIPT.parent), str(self.repo), str(self.supervisor.root), str(self.mock)],
            env={**os.environ, "MOCK_MODE": "wait"}, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    def await_session(self):
        deadline = time.monotonic() + 2
        while not self.supervisor.state()["session"]:
            if time.monotonic() >= deadline:
                self.fail("child did not record a session")
            time.sleep(0.02)

    def test_stop_gracefully_releases_lock(self):
        with self.child() as child:
            self.await_session()
            self.supervisor.stop()
            self.assertEqual(child.wait(timeout=3), 0)
        self.assertEqual(self.supervisor.state()["phase"], "interrupted")
        self.assertEqual(self.run_mock("complete", resume=True), "complete")

    def test_live_unexpected_checkout_change_blocks_run(self):
        brief = json.loads(self.approval.read_text())
        brief["timeout_seconds"] = 8
        self.approval.write_text(json.dumps(brief))
        self.supervisor = MODULE.Supervisor(self.repo, self.root / "long-state", str(self.mock))
        self.supervisor.initialize(self.approval)
        with self.child() as child:
            self.await_session()
            (self.repo / "data").write_text("changed during execution")
            self.assertEqual(child.wait(timeout=5), 0)
        self.assertEqual(self.supervisor.state()["phase"], "blocked")
        self.assertIn("working tree changed", self.supervisor.state()["reason"])

    def test_abrupt_death_keeps_lock_until_child_exits(self):
        with self.child() as child:
            self.await_session()
            child.send_signal(signal.SIGKILL)
            child.wait(timeout=2)
        with self.assertRaisesRegex(MODULE.Blocked, "holds"):
            self.run_mock("complete", resume=True)
        deadline = time.monotonic() + 6
        while True:
            try:
                self.assertEqual(self.run_mock("complete", resume=True), "complete")
                break
            except MODULE.Blocked as exc:
                if "holds" not in str(exc) or time.monotonic() >= deadline:
                    raise
                time.sleep(0.1)


if __name__ == "__main__":
    unittest.main()
