import copy
import importlib.util
import json
from pathlib import Path
import subprocess
import unittest
from unittest.mock import patch

HERE = Path(__file__).parent
spec = importlib.util.spec_from_file_location("export_roadmap", HERE / "export-roadmap.py")
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


class ExportTest(unittest.TestCase):
    def setUp(self):
        self.snapshot = json.loads((HERE.parent / "public/data/roadmap.json").read_text())
        self.seed = {"workflow_values": self.snapshot["workflows"],
                     "verification_values": self.snapshot["verifications"]}
        self.rows = {row["id"]: copy.deepcopy(row) for row in self.snapshot["items"]}
        self.milestones = {key: row["milestone"] for key, row in self.rows.items() if row["kind"] == "milestone"}

    def test_missing_parent_and_milestone(self):
        task = next(row for row in self.rows.values() if row["kind"] == "task")
        previously = task["parent"]
        task["parent"] = "unknown"
        with self.assertRaisesRegex(ValueError, "Invalid hierarchy"):
            module.validate(self.rows, self.seed, self.milestones)
        task["parent"] = previously
        task["milestone"] = None
        with self.assertRaisesRegex(ValueError, "Missing or inconsistent"):
            module.validate(self.rows, self.seed, self.milestones)

    def test_duplicate_seed_id(self):
        with self.assertRaisesRegex(ValueError, "Duplicate roadmap ID"):
            module.seeds({"publication_gates": [{"id": "gate"}, {"id": "gate"}], "phases": []})

    def test_dependency_cycle(self):
        one, two = list(self.rows)[:2]
        self.rows[one]["depends_on"] = [two]
        self.rows[two]["depends_on"] = [one]
        with self.assertRaisesRegex(ValueError, "Cyclic"):
            module.validate(self.rows, self.seed, self.milestones)

    def test_unapproved_links_and_private_text(self):
        self.assertIsNone(module.evidence_url("javascript:alert(1)", set()))
        self.assertIsNone(module.evidence_url("docs/unknown.md", set()))
        self.assertIsNone(module.evidence_url(module.REPO + "/blob/develop/private.log", set()))
        self.assertEqual(module.safe_text("<script>visible as text</script>"), "visible as text")
        with self.assertRaises(ValueError):
            module.safe_text("/" + "Users/example/a")

    def test_api_failure_does_not_leak_payload(self):
        failed = subprocess.CompletedProcess([], 1, "", "429: mock restricted details")
        with patch.object(module.subprocess, "run", return_value=failed):
            with self.assertRaisesRegex(RuntimeError, "^GitHub Project query failed"):
                module.query("query", {})

    def test_optional_work_cannot_be_a_release_blocker(self):
        task = next(row for row in self.rows.values() if row["scope"] == "Future")
        task["release_blocker"] = "Yes"
        with self.assertRaisesRegex(ValueError, "Invalid release classification"):
            module.validate(self.rows, self.seed, self.milestones)

    def test_mapped_and_unmapped_public_blockers(self):
        repo = {"nameWithOwner": "aydinuzmez/DynaMo2D", "isPrivate": False}
        mapped = {"id": "mapped", "number": 195, "url": module.REPO + "/issues/195", "repository": repo}
        unmapped = {"id": "unmapped", "number": 309, "url": module.REPO + "/issues/309", "repository": repo}
        issue = {"id": "current", "url": module.REPO + "/issues/194",
                 "blockedBy": {"pageInfo": {"hasNextPage": False}, "nodes": [unmapped, mapped]}}
        ids, urls = {"mapped": "DYN-MAPPED"}, {mapped["url"]: "DYN-MAPPED"}
        self.assertEqual(module.dependencies(issue, ids, urls), (["DYN-MAPPED"], [unmapped["url"]]))
        for invalid in (None, dict(unmapped, id="current"), dict(unmapped, url=mapped["url"], number=195),
                        dict(unmapped, url="https://example.com/issues/309"),
                        dict(unmapped, repository=dict(repo, isPrivate=True))):
            with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                issue["blockedBy"]["nodes"] = [invalid]
                module.dependencies(issue, ids, urls)
        issue["blockedBy"]["nodes"] = [unmapped, unmapped]
        with self.assertRaises(ValueError):
            module.dependencies(issue, ids, urls)
        issue["blockedBy"]["nodes"] = []
        issue["blockedBy"]["pageInfo"]["hasNextPage"] = True
        with self.assertRaisesRegex(ValueError, "export capacity"):
            module.dependencies(issue, ids, urls)
