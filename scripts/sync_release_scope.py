#!/usr/bin/env python3
"""Apply reviewed release metadata and add missing release roadmap records."""
import argparse
import json

from apply_github_roadmap import (
    OWNER, REPO, api, batch, field_list, field_values, gh, graphql, literal,
    mutation, project_items,
)
from plan_github_roadmap import CHECKOUT, index, issues

FIELDS = {
    "Scope": ("scope", ["Core", "Future", "R&D"]),
    "Feature Priority": ("feature_priority", ["Must Have", "Should Have", "Good to Have"]),
    "Target Release": ("release", None),
    "Release Blocker": ("release_blocker", ["Yes", "No"]),
}
VIEWS = {
    "All Development": "",
    "v1.0 Release Overview": 'scope:Core "target release":v1.0 "release blocker":Yes',
    "Professional Feature Coverage": "label:professional-coverage",
    "Core v1.0 Roadmap": 'scope:Core "target release":v1.0',
    "Engineering Phases": "",
    "Release Blockers": '"release blocker":Yes -verification:PASS',
    "Verification and Testing": 'status:Testing,Done',
    "Current Development": 'status:"In Progress",Testing',
    "Future Features": 'scope:Future',
    "Research & Development": 'scope:"R&D"',
}


def main(views_only=False):
    development = CHECKOUT / "docs/development"
    mapped_path = development / "github-roadmap-mapping.json"
    mapping = json.loads(mapped_path.read_text())
    rows = index(json.loads((development / "development-inventory.json").read_text()))
    project = gh("project", "view", "3", "--owner", OWNER, "--format", "json")
    if not project["public"] or project["url"] != mapping["project"]:
        raise ValueError("Expected the reviewed public Project")
    project_id = project["id"]
    if views_only:
        sync_views(project_id, field_list(project["number"]))
        return
    live = issues()
    for key, record in mapping["issues"].items():
        if live[key]["node_id"] != record["node_id"] or rows[key]["parent"] != record["parent"]:
            raise ValueError(f"Existing identity or parent mismatch: {key}")
    if set(live) - rows.keys():
        raise ValueError("Unexpected roadmap issue markers")
    milestone_pages = gh("api", "--paginate", "--slurp", f"repos/{REPO}/milestones?state=all&per_page=100")
    milestones = {entry["number"]: entry["node_id"] for page in milestone_pages for entry in page}
    repo_id = api(f"repos/{REPO}")["node_id"]
    for kind in ("task", "subtask"):
        for key, row in rows.items():
            if key in live or row["kind"] != kind:
                continue
            payload = {
                "repositoryId": repo_id, "title": row["title"],
                "body": f"<!-- dynamo-id: {key} -->\n\n" + "\n".join(
                    f"- {value}" for value in row.get("requirements", [])),
                "milestoneId": milestones[mapping["milestones"][row["milestone"]]],
                "parentIssueId": live[row["parent"]]["node_id"],
            }
            operation = mutation("createIssue", payload, "issue{id number url state}")
            issue = graphql("mutation {" + operation + "}")["createIssue"]["issue"]
            live[key] = dict(node_id=issue["id"], number=issue["number"], html_url=issue["url"], state="open")
            print(f"Created {key} #{issue['number']}", flush=True)
    fields = field_list(project["number"])
    for name, (_, options) in FIELDS.items():
        if name not in fields:
            gh("project", "field-create", str(project["number"]), "--owner", OWNER, "--name", name,
               "--data-type", "SINGLE_SELECT", "--single-select-options", ",".join(options), "--format", "json")
        elif options and [entry["name"] for entry in fields[name]["options"]] != options:
            raise ValueError(f"Unexpected options for {name}")
    fields = field_list(project["number"])
    items = project_items(project)
    for _ in batch([mutation("addProjectV2ItemById", {"projectId": project_id, "contentId": value["node_id"]}, "item{id}")
                    for value in live.values() if value["node_id"] not in items]):
        pass
    items = project_items(project)
    operations = []
    for key, row in rows.items():
        record = live[key]
        item = items[record["node_id"]]
        values = field_values(item)
        expected = {name: row[attr] for name, (attr, _) in FIELDS.items()}
        if key not in mapping["issues"]:
            expected.update(Status=row["workflow"], Verification=row["verification"],
                            Phase=row["phase"].removeprefix("DYN-P"), Category=row["category"])
        for name, value in expected.items():
            if values.get(name) == value:
                continue
            field = fields[name]
            replacement = {"text": value}
            if "options" in field:
                replacement = {"singleSelectOptionId": next(entry["id"] for entry in field["options"] if entry["name"] == value)}
            operations.append(mutation("updateProjectV2ItemFieldValue", {
                "projectId": project_id, "itemId": item["id"], "fieldId": field["id"], "value": replacement,
            }, "projectV2Item{id}"))
    for count, _ in enumerate(batch(operations, size=24), 1):
        if count % 240 == 0:
            print(f"Updated {count}/{len(operations)} fields", flush=True)
    items = project_items(project)
    for key, row in rows.items():
        record = live[key]
        item = items[record["node_id"]]
        values = field_values(item)
        expected = {name: row[attr] for name, (attr, _) in FIELDS.items()}
        if any(values.get(name) != value for name, value in expected.items()):
            raise ValueError(f"Release classification did not round-trip: {key}")
        if key in mapping["issues"]:
            mapping["issues"][key]["fields"].update(expected)
        else:
            mapping["issues"][key] = dict(**record, parent=row["parent"], project_item_id=item["id"], fields=values)
    mapped_path.write_text(json.dumps(mapping, indent=2, ensure_ascii=False) + "\n")
    sync_views(project_id, fields)
    print(f"Verified {len(rows)} release classifications")


def sync_views(project_id, fields):
    views = graphql('{node(id:' + literal(project_id) +
                    '){... on ProjectV2{views(first:100){nodes{id name filter}}}}}')["node"]["views"]["nodes"]
    views = {view["name"]: view for view in views}
    aliases = {"Engineering Phases": "Phase Roadmap", "Core v1.0 Roadmap": "Core Roadmap",
               "Verification and Testing": "Verification"}
    for name, clause in VIEWS.items():
        if name not in views and aliases.get(name) in views:
            op = mutation("updateProjectV2View", {"viewId": views[aliases[name]]["id"], "name": name},
                          "projectV2View{id name filter}")
            views[name] = graphql("mutation {" + op + "}")["updateProjectV2View"]["projectV2View"]

        if name not in views:
            op = mutation("createProjectV2View", {"projectId": project_id, "name": name, "layout": "TABLE_LAYOUT",
                "configuration": {"visibleFieldIds": [
                    fields[field]["id"] for field in ("Title", "Status", "Phase", "Verification", *FIELDS)]}},
                "projectV2View{id filter}")
            op = op.replace('layout:"TABLE_LAYOUT"', 'layout:TABLE_LAYOUT')
            views[name] = graphql("mutation {" + op + "}")["createProjectV2View"]["projectV2View"]
        if (views[name]["filter"] or "") != clause:
            op = mutation("updateProjectV2View", {"viewId": views[name]["id"], "filter": clause}, "projectV2View{id filter}")
            updated = graphql("mutation {" + op + "}")["updateProjectV2View"]["projectV2View"]
            if updated["filter"] != clause:
                raise ValueError(f"View filter did not round-trip: {name}")
    print(f"Verified {len(VIEWS)} roadmap views")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--views-only", action="store_true")
    main(parser.parse_args().views_only)
