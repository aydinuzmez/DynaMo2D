#!/usr/bin/env python3
"""Apply the reviewed DynaMo roadmap seed, preserving existing GitHub records."""

import argparse
import json
from pathlib import Path
import subprocess
import time

from plan_github_roadmap import REPO, issues

OWNER = REPO.split("/")[0]
TITLE = "DynaMo Development Roadmap"
STATUS = ["Backlog", "To Do", "In Progress", "Testing", "Blocked", "Done"]
VERIFY = ["PASS", "PARTIAL", "FAIL", "NOT VERIFIED", "NOT APPLICABLE"]
CATEGORIES = [
    "Core Engine", "Rendering", "Skeleton & Rigging", "Shared Rig", "Mesh & Deformation",
    "Animation", "Editor Architecture", "Editor UI/UX", "Input & Compatibility",
    "Python Scripting", "AI / MCP / Skills", "Motion Tracking", "Runtime & Export",
    "Performance", "Infrastructure / CI", "Branding", "Documentation", "Website",
    "Testing & Verification",
]
VIEWS = [
    ("Development Board", "BOARD_LAYOUT", ""),
    ("Current Work", "TABLE_LAYOUT", 'status:"In Progress",Testing'),
    ("Phase Roadmap", "ROADMAP_LAYOUT", ""),
    ("All Tasks", "TABLE_LAYOUT", ""),
    ("Completed Development", "TABLE_LAYOUT", "status:Done"),
    ("Blocked Tasks", "TABLE_LAYOUT", "status:Blocked"),
    ("Bugs & Reliability", "TABLE_LAYOUT", "label:bug"),
    ("Verification", "TABLE_LAYOUT", ""),
    ("Upcoming Features", "TABLE_LAYOUT", 'status:Backlog,"To Do"'),
]


def gh(*args, data=None):
    result = subprocess.run(["gh", *args], input=json.dumps(data) if data is not None else None,
                            text=True, capture_output=True)
    if result.returncode:
        raise RuntimeError(result.stderr.strip() + "\n" + result.stdout.strip())
    return json.loads(result.stdout)


def api(endpoint, data=None):
    return gh("api", endpoint, *(("--input", "-") if data is not None else ()), data=data)


def scan(endpoint):
    return [item for page in gh("api", "--paginate", "--slurp", endpoint) for item in page]


def graphql(query):
    result = gh("api", "graphql", "--input", "-", data={"query": query})
    if result.get("errors"):
        raise RuntimeError(result["errors"])
    return result["data"]


def literal(value):
    if isinstance(value, dict):
        return "{" + ",".join(f"{k}:{literal(v)}" for k, v in value.items()) + "}"
    if isinstance(value, list):
        return "[" + ",".join(map(literal, value)) + "]"
    return json.dumps(value, ensure_ascii=False)


def mutation(name, values, fields):
    return f"{name}(input:{literal(values)}){{{fields}}}"


def batch(operations, size=12):
    for start in range(0, len(operations), size):
        group = operations[start:start + size]
        query = "mutation {" + " ".join(f"m{i}:{op}" for i, op in enumerate(group)) + "}"
        data = graphql(query)
        yield from data.values()
        time.sleep(0.8)


def field_list(number):
    found = gh("project", "field-list", str(number), "--owner", OWNER, "--format", "json")
    return {item["name"]: item for item in found["fields"]}


def configure_fields(project, rows):
    fields = field_list(project["number"])
    phases = [key.removeprefix("DYN-P") for key, row in rows.items() if row["kind"] == "phase"]
    definitions = {
        "Phase": phases, "Category": CATEGORIES, "Priority": ["Critical", "High", "Normal", "Low"],
        "Verification": VERIFY, "Platform": None, "Target Release": None,
    }
    status = fields["Status"]
    colors = ["GRAY", "BLUE", "YELLOW", "PURPLE", "RED", "GREEN"]
    expected = [{"name": name, "color": color, "description": ""} for name, color in zip(STATUS, colors)]
    if [option["name"] for option in status["options"]] != STATUS:
        if [option["name"] for option in status["options"]] != ["Todo", "In Progress", "Done"]:
            raise ValueError("Existing Status options require reconciliation")
        op = mutation("updateProjectV2Field", {"fieldId": status["id"], "singleSelectOptions": expected},
                      "clientMutationId")
        # Color inputs are GraphQL enums.
        op = op.replace('color:"', 'color:').replace('",description:', ',description:')
        graphql("mutation {" + op + "}")
    for name, options in definitions.items():
        if name in fields:
            if options and [entry["name"] for entry in fields[name]["options"]] != options:
                raise ValueError(f"Existing field {name} requires reconciliation")
            continue
        args = ["project", "field-create", str(project["number"]), "--owner", OWNER, "--name", name,
                "--data-type", "SINGLE_SELECT" if options else "TEXT", "--format", "json"]
        if options:
            args.extend(("--single-select-options", ",".join(options)))
        gh(*args)
    return field_list(project["number"])


def configure_views(project, fields):
    pid = literal(project["id"])
    data = graphql('{node(id:' + pid + '){... on ProjectV2{views(first:30){nodes{id name layout filter}}}}}')
    existing = {node["name"]: node for node in data["node"]["views"]["nodes"]}
    for name, layout, filter_text in VIEWS:
        if name in existing:
            continue
        values = {"projectId": project["id"], "name": name, "layout": layout,
                  "configuration": {"visibleFieldIds": [
                      fields[key]["id"] for key in ("Title", "Status", "Phase", "Milestone",
                                                    "Priority", "Verification", "Platform", "Parent issue")
                  ]}}
        if layout == "ROADMAP_LAYOUT":
            del values["configuration"]
        op = mutation("createProjectV2View", values, "projectV2View{id}")
        op = op.replace(f'layout:"{layout}"', f"layout:{layout}")
        node = graphql("mutation {" + op + "}")["createProjectV2View"]["projectV2View"]
        if filter_text:
            op = mutation("updateProjectV2View", {"viewId": node["id"], "filter": filter_text},
                          "projectV2View{id filter}")
            graphql("mutation {" + op + "}")


def reconcile(project, rows, checkpoint):
    fields = configure_fields(project, rows)
    configure_views(project, fields)
    milestones = {}
    for item in scan(f"repos/{REPO}/milestones?state=all&per_page=100"):
        key = (item["description"] or "").splitlines()[0:1]
        if key and key[0] in rows and rows[key[0]]["kind"] == "milestone":
            if key[0] in milestones:
                raise ValueError(f"Duplicate milestone {key[0]}")
            milestones[key[0]] = item
    for key, row in rows.items():
        if row["kind"] == "milestone" and key not in milestones:
            title = f"Phase {row['phase'].removeprefix('DYN-P')} — {row['title']}"
            milestones[key] = api(f"repos/{REPO}/milestones", {"title": title, "description": key})
            time.sleep(0.82)
    existing = issues()
    created = []
    owned_path = checkpoint.with_suffix(".created.json")
    owned = set(json.loads(owned_path.read_text())) if owned_path.exists() else set()
    repo_id = api(f"repos/{REPO}")["node_id"]
    bug_id = api(f"repos/{REPO}/labels/bug")["node_id"]
    for level in (("gate", "phase"), ("milestone",), ("task",), ("subtask",)):
        pending = []
        for key, row in rows.items():
            if key in existing or row["kind"] not in level:
                continue
            title = f"Phase {key.removeprefix('DYN-P')} — {row['title']}" if row["kind"] == "phase" else row["title"]
            payload = {"repositoryId": repo_id, "title": title, "body": row["issue_body"]}
            if row["milestone"]:
                payload["milestoneId"] = milestones[row["milestone"]]["node_id"]
            if row["parent"]:
                payload["parentIssueId"] = existing[row["parent"]]["node_id"]
            if key == "DYN-CI-WINDOWS-BOOTSTRAP":
                payload["labelIds"] = [bug_id]
            pending.append((key, mutation("createIssue", payload, "issue{id number url state}")))
        results = batch([op for _, op in pending], size=8)
        for (key, _), result in zip(pending, results, strict=True):
            issue = result["issue"]
            existing[key] = {"node_id": issue["id"], "number": issue["number"],
                             "html_url": issue["url"], "state": issue["state"].lower()}
            created.append(key)
            owned.add(key)
            checkpoint.write_text(json.dumps(existing, indent=2) + "\n")
            owned_path.write_text(json.dumps(sorted(owned)) + "\n")
            if len(created) % 20 == 0:
                print(f"Created {len(created)} issues.", flush=True)
    checkpoint.write_text(json.dumps(existing, indent=2) + "\n")
    return fields, existing, owned


def project_items(project):
    collected = {}
    cursor = None
    while True:
        arguments = f"first:100,after:{literal(cursor)}"
        data = graphql(
            f'{{node(id:{literal(project["id"])}){{... on ProjectV2{{items({arguments}){{'
            'pageInfo{hasNextPage endCursor} nodes{id content{... on Issue{id number}} '
            'fieldValues(first:20){nodes{... on ProjectV2ItemFieldSingleSelectValue{name field{... on '
            'ProjectV2SingleSelectField{name}}} ... on ProjectV2ItemFieldTextValue{text field{... on '
            'ProjectV2Field{name}}}}}}}}}}'
        )["node"]["items"]
        for item in data["nodes"]:
            if (item["content"] or {}).get("id"):
                collected[item["content"]["id"]] = item
        if not data["pageInfo"]["hasNextPage"]:
            return collected
        cursor = data["pageInfo"]["endCursor"]


def issue_context(mapping):
    ids = [item["node_id"] for item in mapping.values()]
    details = {}
    for n in range(0, len(ids), 50):
        data = graphql(
            f'{{nodes(ids:{literal(ids[n:n + 50])}){{... on Issue{{id state milestone{{number}} '
            'parent{id} blockedBy(first:50){nodes{id}}}}}'
        )
        details.update({node["id"]: node for node in data["nodes"]})
    return details


def field_values(item):
    return {node["field"]["name"]: node.get("name", node.get("text"))
            for node in item["fieldValues"]["nodes"] if node and node.get("field")}


def desired_fields(row):
    return {
        "Status": row.get("workflow"),
        "Phase": row["phase"].removeprefix("DYN-P") if row.get("phase") else None,
        "Category": row.get("category"),
        "Priority": row.get("priority"),
        "Verification": row.get("verification"),
        "Platform": row.get("platform"),
    }


def populate(project, fields, rows, mapping, owned):
    pid = project["id"]
    context = issue_context(mapping)
    relations = []
    for key, row in rows.items():
        issue = mapping[key]["node_id"]
        actual = context[issue]
        if row["parent"]:
            parent = mapping[row["parent"]]["node_id"]
            if actual["parent"] is None:
                relations.append(mutation("addSubIssue", {
                    "issueId": parent, "subIssueId": issue, "replaceParent": False
                }, "issue{id}"))
            elif actual["parent"]["id"] != parent:
                raise ValueError(f"Parent conflict for {key}")
        blockers = {node["id"] for node in actual["blockedBy"]["nodes"]}
        for dependency in row.get("depends_on", []):
            dependency_id = mapping[dependency]["node_id"]
            if dependency_id not in blockers:
                relations.append(mutation("addBlockedBy", {
                    "issueId": issue, "blockingIssueId": dependency_id
                }, "issue{id}"))
        if key in owned and row.get("workflow") == "Done" and actual["state"] == "OPEN":
            relations.append(mutation("closeIssue", {"issueId": issue}, "issue{id}"))
    for _ in batch(relations):
        pass
    print(f"Applied {len(relations)} issue relationship or closure updates.", flush=True)

    for attempt in range(3):
        items = project_items(project)
        added = {item["node_id"] for item in mapping.values()} - items.keys()
        try:
            for _ in batch([mutation("addProjectV2ItemById", {"projectId": pid, "contentId": node},
                                     "item{id}") for node in sorted(added)]):
                pass
        except RuntimeError as error:
            if attempt == 2 or "Content already exists in this project" not in str(error):
                raise
        else:
            break
    items = project_items(project)
    print(f"Resolved {len(items)} Project issue items.", flush=True)
    operations = []
    for key, row in rows.items():
        node = mapping[key]["node_id"]
        item = items[node]
        previous = field_values(item)
        for field, value in desired_fields(row).items():
            if not value or previous.get(field) is not None:
                continue
            definition = fields[field]
            if "options" in definition:
                option = next(entry["id"] for entry in definition["options"] if entry["name"] == value)
                replacement = {"singleSelectOptionId": option}
            else:
                replacement = {"text": value}
            operations.append(mutation("updateProjectV2ItemFieldValue", {
                "projectId": pid, "itemId": item["id"], "fieldId": definition["id"], "value": replacement
            }, "projectV2Item{id}"))
    for index, _ in enumerate(batch(operations), 1):
        if index % 192 == 0:
            print(f"Set {index}/{len(operations)} Project fields.", flush=True)
    print(f"Set {len(operations)} Project fields.", flush=True)


def verify(project, rows, mapping, output):
    items = project_items(project)
    actual = issue_context(mapping)
    mismatches = []
    verified = {}
    milestones = scan(f"repos/{REPO}/milestones?state=all&per_page=100")
    milestone_map = {entry["description"]: entry["number"] for entry in milestones}
    for key, row in rows.items():
        issue = mapping[key]["node_id"]
        context = actual[issue]
        project_item = items[issue]
        values = field_values(project_item)
        if row["parent"] and (context["parent"] or {}).get("id") != mapping[row["parent"]]["node_id"]:
            mismatches.append(f"{key}: parent")
        if row["milestone"] and (context["milestone"] or {}).get("number") != milestone_map[row["milestone"]]:
            mismatches.append(f"{key}: milestone")
        blockers = {node["id"] for node in context["blockedBy"]["nodes"]}
        if not {mapping[dependency]["node_id"] for dependency in row.get("depends_on", [])} <= blockers:
            mismatches.append(f"{key}: dependencies")
        for field, value in desired_fields(row).items():
            if value and values.get(field) != value:
                mismatches.append(f"{key}: {field} (expected {value}, found {values.get(field)})")
        verified[key] = {**mapping[key], "project_item_id": project_item["id"],
                         "fields": values, "state": context["state"], "parent": row["parent"]}
    output.write_text(json.dumps({"project": project["url"], "issues": verified,
                                  "milestones": milestone_map, "differences": mismatches}, indent=2) + "\n")
    print(f"Verified {len(verified)} mapped issues, {len(milestone_map)} milestones, "
          f"{len(mismatches)} differences.", flush=True)
    if mismatches:
        raise ValueError(f"See {output} for differences")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("mapping", type=Path)
    parser.add_argument("--verify-only", action="store_true", help="Read and compare the live roadmap")
    options = parser.parse_args()
    plan = json.loads(options.plan.read_text())
    if plan["repository"] != REPO or len(plan["rows"]) != 276:
        raise ValueError("Unexpected roadmap plan")
    if api("user")["login"] != OWNER or not api(f"repos/{REPO}")["permissions"]["admin"]:
        raise PermissionError("Expected repository administrator account")
    projects = gh("project", "list", "--owner", OWNER, "--format", "json", "--limit", "100")["projects"]
    matches = [project for project in projects if project["title"] == TITLE and not project["closed"]]
    if len(matches) != 1 or not matches[0]["public"]:
        raise ValueError("Expected one public roadmap Project")
    project = matches[0]
    if options.verify_only:
        mapping = issues()
    else:
        fields, mapping, owned = reconcile(project, plan["rows"], options.mapping)
        populate(project, fields, plan["rows"], mapping, owned)
        options.mapping.with_suffix(".created.json").unlink(missing_ok=True)
    verify(project, plan["rows"], mapping, options.mapping.with_suffix(".verified.json"))


if __name__ == "__main__":
    main()
