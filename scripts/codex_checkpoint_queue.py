"""Drive a finite queue of approved checkpoints without publishing candidates."""

import argparse
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import stat
import sys
import time

from codex_supervisor import Blocked, read_json
from codex_write_checkpoint import WriteSupervisor


def load_queue(path):
    info = path.stat()
    if info.st_uid != os.getuid() or stat.S_IMODE(info.st_mode) & 0o077:
        raise Blocked("Queue manifest must be owner-only")
    queue = read_json(path)
    if not isinstance(queue, dict):
        raise Blocked("Malformed queue approval")
    entries = queue.get("entries")
    if (queue.get("approved") is not True or not isinstance(entries, list)
            or len(entries) != 1 or type(queue.get("wall_seconds")) is not int
            or not 1 <= queue["wall_seconds"] <= 1800):
        raise Blocked("Queue requires an approved finite budget and one brief")
    try:
        expiry = datetime.fromisoformat(queue["expires_at"])
        if expiry <= datetime.now(timezone.utc):
            raise Blocked("Queue approval expired")
        briefs = []
        for entry in entries:
            brief_path = path_for_manifest(path.parent, entry["brief"])
            content = brief_path.read_bytes()
            if hashlib.sha256(content).hexdigest() != entry["sha256"]:
                raise Blocked("Queued brief changed")
            brief = json.loads(content)
            if not isinstance(brief, dict) or not isinstance(brief.get("task"), str):
                raise Blocked("Malformed queued task")
            briefs.append(brief)
    except (KeyError, OSError, TypeError, ValueError) as exc:
        raise Blocked("Malformed queue approval") from exc
    return queue, expiry, briefs


def path_for_manifest(directory, name):
    path = directory / name
    if Path(name).name != name or path.is_symlink():
        raise Blocked("Queued briefs must be adjacent regular files")
    if not path.is_file():
        raise Blocked("Queued brief is missing")
    return path


def run_queue(repo, state, manifest, action):
    supervisor = WriteSupervisor(repo, state / "entry-1")
    existing = supervisor.state_file.exists()
    if action in {"status", "stop"}:
        if existing:
            current = supervisor.state()
            print(json.dumps({key: current[key] for key in ("task", "phase", "role", "reason")}))
            if action == "stop" and current["phase"] == "running":
                supervisor.stop()
        elif action == "status":
            print(json.dumps({"phase": "not_initialized"}))
        return 0

    started = time.time()
    queue, expiry, briefs = load_queue(manifest)
    brief = briefs[0]
    deadline = min(started + queue["wall_seconds"], expiry.timestamp())
    if existing:
        current = supervisor.state()
        if (current["task"] != brief["task"]
                or read_json(supervisor.root / "approval.json") != brief):
            raise Blocked("Queue entry approval changed")
        if current["phase"] == "complete":
            print(f'{brief["task"]}: accepted candidate awaits publication reconciliation')
            return 0
        if action != "resume" or current["phase"] not in {"running", "interrupted"}:
            raise Blocked("Queue entry needs reconciliation")
        if "deadline" in current:
            deadline = min(deadline, current["deadline"])
    else:
        if action == "resume":
            raise Blocked("No recorded queue entry to resume")
        WriteSupervisor.authorize(brief, {"head": brief.get("head"), "branch": brief.get("branch")})
        if started + brief["timeout_seconds"] > deadline:
            raise Blocked("Checkpoint exceeds remaining operating budget")
        supervisor.initialize_brief(brief, deadline_limit=deadline)

    if time.time() >= deadline:
        raise Blocked("Operating budget expired before launch")
    phase = supervisor.run(resume=existing, deadline_limit=deadline)
    print(json.dumps({"task": brief["task"], "phase": phase, "reason": supervisor.state()["reason"]}))
    return 0 if phase == "complete" else 2


def main():
    os.umask(0o077)
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", type=Path, default=Path.cwd())
    parser.add_argument("--state-dir", type=Path, required=True)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("action", choices=("start", "stop", "resume", "status"))
    args = parser.parse_args()
    try:
        return run_queue(args.repo, args.state_dir, args.manifest, args.action)
    except (Blocked, OSError) as exc:
        print(str(exc), file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
