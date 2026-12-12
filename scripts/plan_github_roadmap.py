#!/usr/bin/env python3
"""Validate the DynaMo seed and optionally reconcile it with existing GitHub issues."""

import argparse
import json
from pathlib import Path
import re
import subprocess

REPO = "aydinuzmez/DynaMo2D"
ROOT_COMMIT = "4df10d42b790f0e5ad7a7c09f2206ede504042dd"
CHECKOUT = Path(__file__).resolve().parents[1]
MARKER = re.compile(r"^<!-- dynamo-id: ([A-Z0-9.\-]+) -->$", re.MULTILINE)
PRIVATE = re.compile(r"/(?:Users|home)/|(?:[A-Za-z]:[\\/]Users[\\/])|plugin://|file://|"
                     r"BEGIN [A-Z ]*PRIVATE KEY|github_pat_|gh[pousr]_[A-Za-z0-9]{30,}")


def issues():
    response = subprocess.check_output(
        ["gh", "api", "--paginate", "--slurp", f"repos/{REPO}/issues?state=all&per_page=100"]
    )
    found = {}
    for page in json.loads(response):
        for issue in page:
            if "pull_request" in issue:
                continue
            identifiers = MARKER.findall(issue["body"] or "")
            if not identifiers:
                continue
            if len(identifiers) != 1 or identifiers[0] in found:
                raise ValueError(f"Ambiguous stable marker on issue #{issue['number']}")
            found[identifiers[0]] = {key: issue[key] for key in ("number", "node_id", "html_url", "state")}
    return found


def index(inventory):
    rows = {}

    def add(node, kind, parent=None, phase=None, milestone=None, category=None):
        key = node["id"]
        if key in rows or not MARKER.fullmatch(f"<!-- dynamo-id: {key} -->"):
            raise ValueError(f"Invalid or duplicate stable ID {key}")
        row = {k: v for k, v in node.items() if k not in ("tasks", "milestones", "subtasks")}
        row.update(kind=kind, parent=parent, phase=phase, milestone=milestone)
        row.setdefault("category", category)
        if row.get("workflow") not in [None, *inventory["workflow_values"]]:
            raise ValueError(f"Invalid workflow for {key}")
        if row.get("verification") not in [None, *inventory["verification_values"]]:
            raise ValueError(f"Invalid verification for {key}")
        if PRIVATE.search(json.dumps(row, ensure_ascii=False)):
            raise ValueError(f"Private content in {key}")
        rows[key] = row

    for gate in inventory["publication_gates"]:
        add(gate, "gate", category="Infrastructure / CI")
    for phase in inventory["phases"]:
        phase_id = phase["id"]
        add(phase, "phase", phase=phase_id)
        for milestone in phase["milestones"]:
            milestone_id = milestone["id"]
            add(milestone, "milestone", phase_id, phase_id, milestone_id, phase["category"])
            for task in milestone["tasks"]:
                add(task, "task", milestone_id, phase_id, milestone_id, phase["category"])
                for child in task["subtasks"]:
                    add(child, "subtask", task["id"], phase_id, milestone_id, rows[task["id"]]["category"])

    for key, row in rows.items():
        for other in [*row.get("acceptance_refs", []), *row.get("depends_on", []), *row.get("blocks", [])]:
            if other not in rows or other == key:
                raise ValueError(f"Invalid reference {key} → {other}")
        for other in row.get("blocks", []):
            if key not in rows[other].get("depends_on", []):
                raise ValueError(f"Missing reciprocal dependency for {key} → {other}")

    def visit(key, trail):
        if key in trail:
            raise ValueError(f"Cyclic dependencies at {key}")
        for dependency in rows[key].get("depends_on", []):
            visit(dependency, trail | {key})

    for key in rows:
        visit(key, set())
    return rows


def public_evidence(reference, published_paths):
    if reference.startswith(f"https://github.com/{REPO}/"):
        return reference
    path, _, fragment = reference.partition("#")
    if path not in published_paths:
        return None
    suffix = f"#{fragment}" if fragment else ""
    return f"https://github.com/{REPO}/blob/{ROOT_COMMIT}/{path}{suffix}"


def issue_body(row, published_paths):
    sections = [row["marker"], f"## Objective\n\n{row['title']}"]
    if "requirements" in row:
        sections.append("## Acceptance criteria\n\n" + "\n".join(f"- {item}" for item in row["requirements"]))
    if row.get("workflow"):
        sections.append(f"## Implementation status\n\n{row['workflow']}")
    if row.get("verification"):
        verification = row["verification"]
        if row.get("verification_scope"):
            verification += f" — {row['verification_scope']}"
        sections.append(f"## Verification status\n\n{verification}")
    evidence = [public_evidence(item, published_paths) for item in row.get("evidence", [])]
    details = [row.get("acceptance_evidence"), *(f"- {url}" for url in evidence if url)]
    if None in evidence:
        details.append("Some evidence is awaiting publication or is preserved privately.")
    if any(details):
        sections.append("## Evidence\n\n" + "\n".join(item for item in details if item))
    if row.get("depends_on"):
        sections.append("## Dependencies\n\n" + "\n".join(f"- {key}" for key in row["depends_on"]))
    if row.get("platform"):
        sections.append(f"## Platform coverage\n\n{row['platform']}")
    return "\n\n".join(sections)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--github", action="store_true", help="Read existing repository issue mappings")
    args = parser.parse_args()
    inventory = json.loads((CHECKOUT / "docs/development/development-inventory.json").read_text())
    rows = index(inventory)
    existing = issues() if args.github else {}
    published_paths = set()
    if args.github:
        tree = json.loads(subprocess.check_output(
            ["gh", "api", f"repos/{REPO}/git/trees/{ROOT_COMMIT}?recursive=1"]
        ))
        if tree["truncated"]:
            raise ValueError("Published tree response is incomplete")
        published_paths = {item["path"] for item in tree["tree"] if item["type"] == "blob"}
    for key, row in rows.items():
        row["marker"] = f"<!-- dynamo-id: {key} -->"
        row["issue_body"] = issue_body(row, published_paths)
        row["github"] = existing.get(key)
        row["operation"] = ("preserve" if key in existing else "create") if args.github else "unreconciled"
    print(json.dumps({"repository": REPO, "published_root": ROOT_COMMIT, "rows": rows,
                      "unrelated_mapped_ids": sorted(existing.keys() - rows.keys())}, indent=2))


if __name__ == "__main__":
    main()
