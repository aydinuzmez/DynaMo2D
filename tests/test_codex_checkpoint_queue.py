"""Validation of private, finite controlled-checkpoint intake."""

import hashlib
import json
from pathlib import Path
from unittest.mock import patch
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from codex_checkpoint_queue import Blocked, load_queue, run_queue


class QueueTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.brief = self.root / "brief.json"
        payload = b'{"task":"fixture"}'
        self.brief.write_bytes(payload)
        self.manifest = self.root / "queue.json"
        self.queue = {
            "approved": True,
            "expires_at": "2099-01-01T00:00:00Z",
            "wall_seconds": 1800,
            "entries": [{"brief": self.brief.name, "sha256": hashlib.sha256(payload).hexdigest()}],
        }

    def read(self):
        self.manifest.write_text(json.dumps(self.queue))
        self.manifest.chmod(0o600)
        return load_queue(self.manifest)

    def test_reads_pinned_brief(self):
        self.assertEqual(self.read()[2][0], {"task": "fixture"})

    def test_rejects_changed_brief_and_multiple_tasks(self):
        self.queue["entries"] *= 2
        with self.assertRaisesRegex(Blocked, "one brief"):
            self.read()
        self.queue["entries"].pop()
        self.brief.write_text("{}")
        with self.assertRaisesRegex(Blocked, "brief changed"):
            self.read()

    def test_rejects_unapproved_and_expired_budgets(self):
        self.queue["approved"] = False
        with self.assertRaisesRegex(Blocked, "approved finite budget"):
            self.read()
        self.queue.update(approved=True, expires_at="2000-01-01T00:00:00Z")
        with self.assertRaisesRegex(Blocked, "expired"):
            self.read()


    def test_status_is_available_without_a_manifest(self):
        repo = self.root / "repo"
        repo.mkdir()
        self.assertEqual(run_queue(repo, self.root / "state", self.manifest, "status"), 0)

    def test_completed_entry_compares_canonical_approval(self):
        self.read()
        repo = self.root / "repo"
        repo.mkdir()
        state = self.root / "state"
        entry = state / "entry-1"
        entry.mkdir(parents=True, mode=0o700)
        (entry / "approval.json").write_text('{"task": "fixture"}\n')
        (entry / "checkpoint.json").write_text(json.dumps({
            "repo": str(repo.resolve()), "task": "fixture", "phase": "complete",
        }))
        with patch("codex_checkpoint_queue.WriteSupervisor.run") as run:
            self.assertEqual(run_queue(repo, state, self.manifest, "start"), 0)
            run.assert_not_called()
