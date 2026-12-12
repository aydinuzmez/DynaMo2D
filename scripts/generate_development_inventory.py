#!/usr/bin/env python3
"""Rebuild the local historical inventory from versioned milestone evidence."""

import json
from pathlib import Path
import re


ROOT = Path(__file__).resolve().parents[1]
DEVELOPMENT = "docs/development"
OUTPUT = ROOT / DEVELOPMENT / "development-inventory.json"
ROW = re.compile(r"^\|\s*(.*?)\s*\|\s*(PASS|PARTIAL|FAIL|NOT VERIFIED)\s*\|\s*(.*?)\s*\|\s*$")
EARLY = {
    "01": ("Foundation", "Infrastructure", [
        ("Native foundation", "docs/decisions/0001-native-foundation.md", [
            "C++23 native engine and headless entry point", "Qt Widgets and Dawn separation",
            "CMake and Ninja presets, pinned vcpkg and framework tests",
        ]),
        ("Dependency and platform verification", f"{DEVELOPMENT}/BUILD_GUIDE.md", [
            "ARM64 Qt yield backport", "Canonical macOS editor and headless builds",
            "Rosetta headless and sanitizer regression",
        ]),
    ]),
    "02": ("Core Engine", "Core Engine", [
        ("Affine math and identity", "docs/decisions/0003-affine-math.md", [
            "Affine composition, inverse, negative scale and numerical edge cases",
            "Stable object identity and deterministic project hierarchy",
        ]),
        ("Authoritative editing and persistence", "docs/decisions/0004-document-transactions.md", [
            "Atomic command groups, history and revision validation",
            "Deterministic project format, safe save and asset registry",
            "Headless inspection and transactions with machine-readable schemas",
        ]),
        ("CPU baseline", f"{DEVELOPMENT}/PERFORMANCE_BASELINE.md#phase-02-project-core-workloads", [
            "Measure create, lookup, traversal, transactions and persistence",
        ]),
    ]),
    "03": ("Rendering and Viewport", "Rendering", [
        ("Native rendering", "docs/decisions/0005-viewport-rendering.md", [
            "Dawn/WebGPU Metal presentation", "Texture upload, painter order and blending",
            "Surface lifecycle and recoverable device loss",
        ]),
        ("Viewport editing", "docs/architecture/VIEWPORT.md", [
            "Camera, grid, picking, transform gestures and atomic history",
            "High DPI and native pixel verification",
        ]),
        ("Performance baseline", f"{DEVELOPMENT}/PERFORMANCE_BASELINE.md#phase-03-viewport", [
            "Native GPU and renderer frame measurements",
        ]),
    ]),
    "04": ("Skeleton and Rigging", "Rigging", [
        ("Authoring data and evaluation", f"{DEVELOPMENT}/PHASE_04_VERIFICATION.md", [
            "Stable skeleton, bone, slot, skin and constraint objects",
            "Forward transforms and inheritance under affine parents",
            "Aim, analytic two-bone IK and ordered transform constraints",
            "Rig editing, native textured demo and deterministic serialization",
        ]),
        ("Runtime and scaling", f"{DEVELOPMENT}/PERFORMANCE_BASELINE.md#phase-04-rigging", [
            "Separate runtime poses and shared compiled definitions",
            "Native rig smoke and core benchmark baseline",
        ]),
    ]),
}

LATER = (
    ("04.1", "Shared Rig and Input Architecture", "Rigging", "PHASE_04_1_ACCEPTANCE.md",
     [("Shared rig criteria", 16), ("Input and workflow addendum", 100)]),
    ("05", "Animation System", "Animation", "PHASE_05_VERIFICATION.md",
     [("Animation model and evaluation", 12), ("Authoring and verification", 23)]),
    ("05.1", "Animation Stabilization", "Animation", "PHASE_05_1_VERIFICATION.md",
     [("Multi-channel workflows and profiling", 10), ("Readiness and regression", 17)]),
    ("06", "Mesh and Deformation", "Deformation", "PHASE_06_VERIFICATION.md",
     [("Geometry and deformers", 15), ("Dependencies, runtime and verification", 30)]),
    ("07", "Professional Editor", "Editor & UI", "PHASE_07_VERIFICATION.md",
     [("Editor foundation", 10), ("Rigging and assets", 14), ("Deformation authoring", 21),
      ("Animation authoring", 26), ("Compatibility and professional polish", 40)]),
)


def phase(identifier, title, category, workflow, evidence):
    entry = {"id": f"DYN-P{identifier}", "title": title, "category": category,
             "workflow": workflow, "evidence": [evidence], "milestones": []}
    if workflow != "Backlog":
        entry["platform_verification"] = {
            "macOS ARM64": "See the scoped evidence and individual acceptance results",
            "Windows x64": "NOT VERIFIED",
            "Direct3D 12": "NOT VERIFIED",
        }
    return entry


def milestone(parent, number, title):
    entry = {"id": f"{parent['id']}-M{number:02}", "title": title, "tasks": []}
    parent["milestones"].append(entry)
    return entry


def task(parent, key, title, verification, evidence, summary=None):
    entry = {"id": key, "title": title, "workflow": "Done" if verification == "PASS" else "Backlog",
             "verification": verification, "evidence": [evidence],
             "subtasks": []}
    if verification is not None:
        entry["verification_scope"] = "Scope stated in evidence. Windows verification is separate."
    if summary:
        entry["acceptance_evidence"] = summary
    parent["tasks"].append(entry)
    return entry


def read_rows(file, stop_heading=None, start_heading=None):
    started = start_heading is None
    for number, line in enumerate((ROOT / file).read_text().splitlines(), start=1):
        if not started:
            started = line.startswith(start_heading)
            continue
        if stop_heading and line.startswith(stop_heading):
            break
        match = ROW.fullmatch(line)
        if match:
            title, state, summary = match.groups()
            fields = title.split("|", 1)
            if len(fields) == 2 and fields[0].strip().isdigit():
                yield int(fields[0]), fields[1].strip(), state, summary, number
            elif len(fields) == 1:
                yield None, title, state, summary, number


def main():
    phases = []
    for identifier, (title, category, groups) in EARLY.items():
        entry = phase(identifier, title, category, "Done", groups[0][1])
        for index, (name, evidence, topics) in enumerate(groups, start=1):
            parent = milestone(entry, index, name)
            for n, topic in enumerate(topics, start=1):
                key = f"{parent['id']}-T{n:02}"
                task(parent, key, topic, "PASS", evidence)
        phases.append(entry)

    for identifier, title, category, report, groups in LATER:
        file = f"{DEVELOPMENT}/{report}"
        entry = phase(identifier, title, category, "In Progress" if identifier == "07" else "Done", file)
        nodes = [milestone(entry, n, name) for n, (name, _) in enumerate(groups, start=1)]
        stop = "## Original Phase 05 acceptance reassessed" if identifier == "05.1" else None
        extra = 0
        numbered = set()
        for number, label, state, summary, line in read_rows(file, stop):
            if number is None and identifier != "04.1":
                continue
            if number is None:
                extra += 1
            elif number in numbered:
                raise ValueError(f"Duplicate criterion in {report}: {number}")
            else:
                numbered.add(number)
            parent = next(node for node, (_, upper) in zip(nodes, groups, strict=True) if (number or 100) <= upper)
            key = f"{entry['id']}-AC{number:02}" if number else f"{entry['id']}-EX{extra:02}"
            evidence = f"{file}#L{line}"
            task(parent, key, label, state, evidence, summary)
        expected = 16 if identifier == "04.1" else groups[-1][1]
        if numbered != set(range(1, expected + 1)):
            raise ValueError(f"Incomplete numbered criteria in {report}")
        phases.append(entry)

    phase_05 = next(entry for entry in phases if entry["id"] == "DYN-P05")
    path = f"{DEVELOPMENT}/PHASE_05_1_VERIFICATION.md"
    reassessed = {
        number: (state, summary, line)
        for number, _, state, summary, line in read_rows(
            path, "## Regression matrix", "## Original Phase 05 acceptance reassessed"
        )
    }
    for parent in phase_05["milestones"]:
        for entry in parent["tasks"]:
            number = int(entry["id"].rsplit("AC", 1)[-1])
            state, summary, line = reassessed[number]
            entry["subtasks"].append({"id": f"{entry['id']}-REASSESS", "title": "Phase 05.1 reassessment",
                                      "workflow": "Done", "verification": state,
                                      "acceptance_evidence": summary, "evidence": [f"{path}#L{line}"]})

    editor = phases[-1]
    group = milestone(editor, 6, "Publication follow-up and viewport interaction")
    hover = task(group, "DYN-P07-VIEWPORT-OUTLINES", "Attachment Hover & Selection Outlines",
                 "NOT VERIFIED", f"{DEVELOPMENT}/OPEN_SOURCE_READINESS.md#stage-c-task-management")
    hover.update(category="Editor & UI / Viewport Interaction", priority="High", workflow="To Do",
                 depends_on=["DYN-PUB-B", "DYN-PUB-D"], blocks=["DYN-P07-AC13"])
    for index, title in enumerate((
        "White hover and turquoise selected outlines with consistent geometry",
        "Use alpha contours for region attachments and mesh boundaries where applicable",
        "Follow evaluated and deformed geometry",
        "Separate regular selection from Mesh Edit Mode and keep gizmos and picking intact",
        "Keep hover independent of document, Inspector selection and history",
        "Verify against owner-provided references and measure native viewport behavior",
    ), 1):
        hover["subtasks"].append({"id": f"{hover['id']}-S{index:02}", "title": title,
                                  "workflow": "Backlog", "verification": "NOT VERIFIED"})
    target = next(t for m in editor["milestones"] for t in m["tasks"] if t["id"] == "DYN-P07-AC13")
    target["depends_on"] = [hover["id"]]
    future = (
        ("08", "Python Scripting", "Python", (
            "Embed the approved CPython and pybind11 stack with authoritative editing APIs",
            "Add the script editor, console, history and diagnostics",
        )),
        ("09", "External AI MCP and Skills", "AI & MCP", (
            "Expose local MCP tools, resources and prompts through the headless command API",
            "Support technical, artistic, evaluation and refinement skills",
            "Discover versioned built-in, custom, community and project skill packages",
            "Resolve package dependencies and controlled script permissions without recompiling",
        )),
        ("09.1", "Motion Tracking and Retargeting", "Motion Capture", (
            "Accept live camera input and imported video",
            "Track face, head, body, hands, fingers and objects across synchronized sources",
            "Map tracked signals to arbitrary custom rig controls",
            "Edit tracking clips and preview characters before approved key baking",
        )),
        ("10", "Unity and Unreal Runtime and BAT/VAT", "Runtime & Export", (
            "Build independent Unity and Unreal runtimes",
            "Design runtime export and validated GPU BAT/VAT baking",
        )),
        ("11", "Optimization and Release", "Performance", (
            "Investigate window resize performance", "Verify final packaging and supported platforms",
        )),
    )
    for identifier, title, category, topics in future:
        source = f"{DEVELOPMENT}/ROADMAP.md"
        item = phase(identifier, title, category, "Backlog", source)
        parent = milestone(item, 1, "Planned scope")
        for index, topic in enumerate(topics, start=1):
            task(parent, f"{item['id']}-PLAN{index:02}", topic, "NOT VERIFIED", source)
        phases.append(item)

    stabilization = milestone(phases[0], 3, "Phase 01.1 — Foundation stabilization")
    task(stabilization, "DYN-P01.1-BASELINE", "Preserve the macOS foundation stabilization baseline",
         "PASS", f"{DEVELOPMENT}/PERFORMANCE_BASELINE.md")
    ci = task(group, "DYN-CI-WINDOWS-BOOTSTRAP", "Windows CI Bootstrap Fix", "FAIL",
              "https://github.com/aydinuzmez/DynaMo2D/actions/runs/48938943448",
              "Both hosted Windows jobs stopped before compilation after MSVC setup replaced VCPKG_ROOT. "
              "Both hosted macOS jobs passed. Windows compilation, native D3D12 and physical input remain unverified.")
    ci.update(category="Infrastructure / CI", priority="High", workflow="To Do", requirements=[
        "Restore the pinned project-local VCPKG_ROOT after MSVC initialization and validate the bootstrap script path.",
        "Preserve dependency pinning. Run Windows Debug and Release builds and applicable tests on hosted CI.",
        "Record hosted results separately from native D3D12 and physical input evidence.",
    ], platform="Windows x64")
    mode = task(group, "DYN-P07-MODE-WORKSPACE", "Mode-Aware Editor & Workspace System", "PARTIAL",
                "docs/design/MODE_AWARE_EDITOR_WORKSPACE.md")
    mode.update(category="Editor Architecture", priority="High", workflow="Testing",
                acceptance_refs=[f"DYN-P07-AC{n:02}" for n in (1, 2, 4, 5, 6, 8, 9, 10, 11, 15, 17, 22, 23, 24, 25, 26, 27, 34, 38, 40)])
    for index, topic in enumerate((
        "Setup and Animate mode architecture", "Mode-aware views", "Mode-aware Tree",
        "Contextual Inspector", "Mode-aware mesh editing", "Mode-aware transform tools",
        "Mode-aware constraint Inspector", "Mode-specific workspace layouts",
        "Reference documentation", "Integration and verification",
    ), 1):
        workflow, verification = (
            ("Done", "PASS") if index in (1, 2, 3, 4, 5, 6, 7, 8) else ("Backlog", "NOT VERIFIED"))
        mode["subtasks"].append({"id": f"{mode['id']}-S{index:02}", "title": topic,
                                 "workflow": workflow, "verification": verification,
                                 "evidence": [f"docs/design/MODE_AWARE_EDITOR_WORKSPACE.md#work-item-{index}"]})
    icon = task(group, "DYN-BRANDING-MAC-ICON", "macOS App Icon Refinement", "NOT VERIFIED",
                f"{DEVELOPMENT}/BRANDING_INTEGRATION.md")
    icon.update(category="Branding", workflow="To Do", platform="macOS", requirements=[
        "Review canvas proportions, optical size, padding and subtle edge treatment while preserving the approved logo.",
        "Regenerate consistent assets and preserve Windows icon compatibility.",
        "Verify Finder, Dock and app-switcher appearance on macOS.",
    ])
    hover.update(category="Editor UI/UX", workflow="Done", verification="PASS", evidence=[f"{DEVELOPMENT}/PHASE_07_VERIFICATION.md#attachment-hover--selection-outlines"],
                 requirements=[
                     "Use white hover and turquoise selected silhouettes from texture alpha, including region attachments.",
                     "Use dashed mesh boundaries on hover, solid selected boundaries and appropriate vertex indicators.",
                     "Follow skinning, FFD, warp and transforms and replace inappropriate rectangular outlines.",
                     "Keep mesh editing overlays distinct and preserve transform tools, selection rules and picking.",
                     "Hover causes no project edit or undo entry. Measure rendering cost and verify on native Metal.",
                 ])
    resize = phases[-1]["milestones"][0]["tasks"][0]
    resize["requirements"] = [
        "Measure window and dock resizing, viewport surface reconfiguration, Qt layout and event processing.",
        "Investigate GPU synchronization, Retina and high-DPI behavior.",
        "Report median, P95 and P99 latency in Debug and Release.",
    ]
    categories = {
        "Infrastructure": "Infrastructure / CI", "Rigging": "Skeleton & Rigging",
        "Deformation": "Mesh & Deformation", "Editor & UI": "Editor UI/UX",
        "Python": "Python Scripting", "AI & MCP": "AI / MCP / Skills", "Motion Capture": "Motion Tracking",
    }
    for entry in phases:
        entry["category"] = categories.get(entry["category"], entry["category"])
        if entry["id"] == "DYN-P04.1":
            entry["category"] = "Shared Rig"
            for t in entry["milestones"][1]["tasks"]:
                t["category"] = "Input & Compatibility"
    next(entry for entry in phases if entry["id"] == "DYN-P08")["milestones"][0]["tasks"][1]["requirements"] = [
        "Include Python Console, Script Editor, Command History, Command Echo, and diagnostics."
    ]
    phases[-2]["milestones"][0]["tasks"][1]["requirements"] = [
        "Include BAT and VAT, GPU instancing, and native Unity and Unreal integration."
    ]

    inventory = {
        "schema_version": 1,
        "workflow_values": ["Backlog", "To Do", "In Progress", "Testing", "Blocked", "Done"],
        "verification_values": ["PASS", "PARTIAL", "FAIL", "NOT VERIFIED", "NOT APPLICABLE"],
        "publication_gates": [
            {"id": "DYN-PUB-A", "title": "Repository and Open Source Readiness", "workflow": "Done"},
            {"id": "DYN-PUB-B", "title": "GitHub Publication", "workflow": "Done", "depends_on": ["DYN-PUB-A"]},
            {"id": "DYN-PUB-C", "title": "GitHub Projects and Historical Tracking", "workflow": "Done",
             "depends_on": ["DYN-PUB-B"]},
            {"id": "DYN-PUB-D", "title": "Website and Public Roadmap", "workflow": "Blocked", "verification": "PARTIAL",
             "depends_on": ["DYN-PUB-C"]},
        ],
        "phases": phases,
    }
    OUTPUT.write_text(json.dumps(inventory, ensure_ascii=False, indent=2) + "\n")


if __name__ == "__main__":
    main()
