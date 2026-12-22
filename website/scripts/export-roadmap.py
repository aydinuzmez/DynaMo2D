#!/usr/bin/env python3
"""Generate public snapshots of the verified DynaMo GitHub Project and its latest macOS release."""

from datetime import datetime, timezone
import json
from pathlib import Path
import re
import subprocess
from urllib.parse import urlsplit

HOME = Path(__file__).resolve().parents[1]
DEVELOPMENT = HOME.parent / "docs/development"
REPO = "https://github.com/aydinuzmez/DynaMo2D"
ROOT = "4df10d42b790f0e5ad7a7c09f2206ede504042dd"
PROJECT = "https://github.com/users/aydinuzmez/projects/3"
NODE = "PVT_kwHOAYIPfc4BvjmI"
MARKER = re.compile(r"^<!-- dynamo-id: ([A-Z0-9.\-]+) -->$", re.M)
PRIVATE = re.compile(r"/(?:Users|home)/|[A-Za-z]:[\\/]Users[\\/]|file://|plugin://|github_pat_|gh[pousr]_[A-Za-z0-9]{20,}|PRIVATE KEY")
QUERY = """
query($id:ID!,$cursor:String) {
 node(id:$id) { ... on ProjectV2 { public url items(first:40,after:$cursor) {
  pageInfo { hasNextPage endCursor }
  nodes { id fieldValues(first:30) { nodes {
   ... on ProjectV2ItemFieldSingleSelectValue { name field { ... on ProjectV2SingleSelectField {name} } }
   ... on ProjectV2ItemFieldTextValue { text field { ... on ProjectV2Field {name} } }
  } }
  content { ... on Issue { id number title body updatedAt url repository{nameWithOwner}
    parent{id} milestone{number url title dueOn}
    blockedBy(first:50){nodes{id number url repository{nameWithOwner isPrivate}} pageInfo{hasNextPage}}
  } }
  }
 } } }
}
"""


def query(document, variables):
    payload = json.dumps({"query": document, "variables": variables})
    response = subprocess.run(["gh", "api", "graphql", "--input", "-"], input=payload,
                              text=True, capture_output=True, timeout=35)
    if response.returncode:
        raise RuntimeError("GitHub Project query failed. Check the read:project scope and rate limit.")
    result = json.loads(response.stdout)
    if result.get("errors"):
        raise ValueError("GitHub returned GraphQL errors")
    return result["data"]


def items():
    cursor = None
    while True:
        project = query(QUERY, {"id": NODE, "cursor": cursor})["node"]
        if not project or not project["public"] or project["url"] != PROJECT:
            raise ValueError("Expected the public DynaMo Project")
        page = project["items"]
        yield from page["nodes"]
        if not page["pageInfo"]["hasNextPage"]:
            break
        cursor = page["pageInfo"]["endCursor"]


def safe_text(text, maximum=1800):
    value = re.sub(r"<[^>\n]*>", "", text).strip()
    if PRIVATE.search(value):
        raise ValueError("Public text contains a restricted path or token pattern")
    return value[:maximum]


def evidence_url(value, published_paths):
    if value.startswith(REPO + "/"):
        path = urlsplit(value).path
        if re.fullmatch(r"/aydinuzmez/DynaMo2D/(?:actions/runs/\d+|commit/[a-f0-9]{40}|pull/\d+|issues/\d+)", path):
            return value
        return None
    path, _, anchor = value.partition("#")
    if path in published_paths and not PRIVATE.search(value) and re.fullmatch(r"[A-Za-z0-9._/-]*(?:#[A-Za-z0-9_-]+)?", value):
        return f"{REPO}/blob/{ROOT}/{path}" + (f"#{anchor}" if anchor else "")
    return None


def seeds(data):
    rows = {}

    def add(kind, record):
        identifier = record["id"]
        if identifier in rows:
            raise ValueError(f"Duplicate roadmap ID: {identifier}")
        rows[identifier] = (kind, record)

    for gate in data["publication_gates"]:
        add("gate", gate)
    for phase in data["phases"]:
        add("phase", phase)
        for milestone in phase["milestones"]:
            add("milestone", milestone)
            for task in milestone["tasks"]:
                add("task", task)
                for subtask in task["subtasks"]:
                    add("subtask", subtask)
    return rows


def validate(rows, seed, milestones):
    kinds = {"phase": None, "gate": None, "milestone": "phase", "task": "milestone", "subtask": "task"}
    for key, row in rows.items():
        parent = row["parent"]
        kind = kinds[row["kind"]]
        if (kind is None and parent is not None) or (kind is not None and rows.get(parent, {}).get("kind") != kind):
            raise ValueError(f"Invalid hierarchy at {key}")
        releases = {"Core": {"v1.0"}, "Future": {"Post-v1.0", "v1.1"}, "R&D": {"TBD"}}
        if (row["release"] not in releases.get(row["scope"], set()) or
            row["feature_priority"] not in {"Must Have", "Should Have", "Good to Have"} or
            row["release_blocker"] not in {"Yes", "No"} or
            (row["scope"] != "Core" and row["release_blocker"] != "No")):
            raise ValueError(f"Invalid release classification at {key}")
        if row["workflow"] not in [None, *seed["workflow_values"]]:
            raise ValueError(f"Invalid workflow at {key}")
        if row["verification"] not in [None, *seed["verification_values"]]:
            raise ValueError(f"Invalid verification at {key}")
        if row["kind"] in {"milestone", "task", "subtask"}:
            if row["milestone"] != milestones.get(row["milestone_key"]) or row["milestone"] is None:
                raise ValueError(f"Missing or inconsistent milestone at {key}")
        if any(edge not in rows for edge in row["depends_on"]):
            raise ValueError(f"Unknown dependency at {key}")
    def visit(key, seen):
        if key in seen:
            raise ValueError(f"Cyclic dependencies at {key}")
        for other in rows[key]["depends_on"]:
            visit(other, seen | {key})
    for key in rows:
        visit(key, set())


def dependencies(issue, ids, mapped_urls):
    connection = issue["blockedBy"]
    if connection["pageInfo"]["hasNextPage"]:
        raise ValueError("Dependency list exceeds export capacity")
    mapped, public = [], []
    seen = set()
    for other in connection["nodes"]:
        repository = (other or {}).get("repository") or {}
        slug = repository.get("nameWithOwner", "")
        number = (other or {}).get("number")
        node = (other or {}).get("id")
        url = (other or {}).get("url")
        if (not node or node == issue["id"] or node in seen or url == issue["url"] or
            repository.get("isPrivate") is not False or not re.fullmatch(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+", slug) or
            type(number) is not int or number < 1 or url != f"https://github.com/{slug}/issues/{number}"):
            raise ValueError("Invalid or non-public roadmap dependency")
        seen.add(node)
        key = ids.get(node)
        if key != mapped_urls.get(url):
            raise ValueError("Roadmap dependency differs from the approved mapping")
        if key is None:
            if url in public:
                raise ValueError("Duplicate public roadmap dependency URL")
            public.append(url)
        else:
            mapped.append(key)
    return sorted(mapped), sorted(public)


def generate():
    seed = json.loads((DEVELOPMENT / "development-inventory.json").read_text())
    mapping = json.loads((DEVELOPMENT / "github-roadmap-mapping.json").read_text())
    published = set(json.loads((HOME / "public-doc-paths.json").read_text()))
    index = seeds(seed)
    if mapping["project"] != PROJECT or mapping["issues"].keys() != index.keys():
        raise ValueError("Inventory and Project mapping differ")
    ids = {item["node_id"]: key for key, item in mapping["issues"].items()}
    mapped_urls = {item["html_url"]: key for key, item in mapping["issues"].items()}
    if len(ids) != len(index) or len(mapped_urls) != len(index):
        raise ValueError("Duplicate GitHub issue mappings")
    output = {}
    for item in items():
        issue = item["content"] or {}
        if not issue.get("number") or issue["repository"]["nameWithOwner"] != "aydinuzmez/DynaMo2D":
            raise ValueError("Unexpected public Project content")
        markers = MARKER.findall(issue["body"])
        key = ids.get(issue["id"])
        if markers != [key] or key in output or item["id"] != mapping["issues"][key]["project_item_id"]:
            raise ValueError("Unknown or duplicate stable issue ID")
        if issue["url"] != mapping["issues"][key]["html_url"] or issue["number"] != mapping["issues"][key]["number"]:
            raise ValueError(f"Issue URL or number differs from the approved mapping: {key}")
        kind, facts = index[key]
        fields = {entry["field"]["name"]: entry.get("name", entry.get("text"))
                  for entry in item["fieldValues"]["nodes"] if entry.get("field")}
        release_fields = {"scope": "Scope", "feature_priority": "Feature Priority",
                          "release": "Target Release", "release_blocker": "Release Blocker"}
        for name, field in release_fields.items():
            previous = facts.get("previous_project_release", {}).get(name)
            if fields.get(field) != facts[name] and (previous is None or fields.get(field) != previous):
                raise ValueError(f"Release classification differs from inventory at {key}: {field}")
        relation = ids[issue["parent"]["id"]] if issue["parent"] else None
        mapped, public = dependencies(issue, ids, mapped_urls)
        milestone = issue["milestone"]
        parent = mapping["issues"][key]["parent"]
        milestone_key = key if kind == "milestone" else parent
        if kind == "subtask":
            milestone_key = mapping["issues"][parent]["parent"]
        if relation != parent:
            raise ValueError("Native hierarchy differs from the approved mapping")
        output[key] = dict(
            id=key, kind=kind, title=safe_text(issue["title"], 250), parent=relation,
            phase=fields.get("Phase"), category=fields.get("Category"), priority=fields.get("Priority"),
            workflow=fields.get("Status"), verification=fields.get("Verification"),
            platform=safe_text(fields["Platform"], 120) if fields.get("Platform") else None,
            platform_evidence=facts.get("platform_verification", {}),
            verification_scope=facts.get("verification_scope"),
            release=facts["release"], scope=facts["scope"],
            feature_priority=facts["feature_priority"], release_blocker=facts["release_blocker"],
            depends_on=mapped,
            milestone=milestone["number"] if milestone else None, milestone_key=milestone_key,
            due=milestone["dueOn"] if milestone and kind=="milestone" else None,
            summary=safe_text(facts.get("acceptance_evidence", "")),
            requirements=[safe_text(line) for line in facts.get("requirements", [])],
            core_requirements=[safe_text(line) for line in facts.get("core_requirements", [])],
            evidence=[link for ref in facts.get("evidence", []) if (link := evidence_url(ref, published))],
            issue=f"{REPO}/issues/{issue['number']}", updated=issue["updatedAt"],
        )
        if public:
            output[key]["public_blockers"] = public
    if output.keys() != index.keys():
        raise ValueError("Project is missing mapped records")
    validate(output, seed, mapping["milestones"])
    return dict(schema_version=1, repository=REPO, project=PROJECT, historical_source=ROOT,
                generated_at=datetime.now(timezone.utc).isoformat(timespec="seconds"),
                workflows=seed["workflow_values"], verifications=seed["verification_values"],
                items=[output[key] for key in index])


def version_key(release):
    return tuple(int(part) for part in release["tag_name"][1:].split("."))


def macos_release(releases):
    """Return the highest stable version that has a macOS DMG."""
    stable = [release for release in releases
              if not release["draft"] and not release["prerelease"] and
              re.fullmatch(r"v\d+\.\d+\.\d+", release["tag_name"]) and
              any(asset["name"].endswith(".dmg") for asset in release["assets"])]
    if not stable:
        raise ValueError("No stable release with a macOS DMG")
    release = max(stable, key=version_key)
    version, published = release["tag_name"], release["published_at"]
    url = f"{REPO}/releases/tag/{version}"
    if release["html_url"] != url or not re.fullmatch(r"\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ", published):
        raise ValueError("Unexpected release address or date")
    return {"version": version, "url": url, "published": published[:10]}


def releases():
    response = subprocess.run(["gh", "api", "repos/aydinuzmez/DynaMo2D/releases?per_page=100"],
                              text=True, capture_output=True, timeout=35)
    if response.returncode:
        raise RuntimeError("GitHub release query failed.")
    return json.loads(response.stdout)


def write(name, data):
    target = HOME / "public/data" / name
    temporary = target.with_suffix(".tmp")
    temporary.write_text(json.dumps(data, ensure_ascii=False, separators=(",", ":")) + "\n")
    temporary.replace(target)


if __name__ == "__main__":
    # Read both sources before writing, so a failure keeps the previous files.
    data, release = generate(), macos_release(releases())
    write("roadmap.json", data)
    write("release.json", release)
    print(f"Exported {len(data['items'])} Project items and release {release['version']}.")
