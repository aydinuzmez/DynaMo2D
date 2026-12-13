#!/usr/bin/env python3
"""Build portable, weighted attachments for the original linked-character demo."""

import argparse
import json
import math
from pathlib import Path
import subprocess

from create_animation_demo import generate


def compose(parent, local):
    a, b, c, d, x, y = parent
    e, f, g, h, u, v = local
    return [a * e + b * g, a * f + b * h, c * e + d * g, c * f + d * h,
            a * u + b * v + x, c * u + d * v + y]


def generate_deformation(cli, output, dense_mesh=False, external_weights=False, nonlinear_closeout=False):
    source = generate(cli, output)

    def run(*args, request=None):
        result = subprocess.run([cli, *map(str, args)], text=True, capture_output=True,
                                input=json.dumps(request) if request is not None else None, check=True)
        return json.loads(result.stdout)

    scene = run("inspect", source)
    nodes = {row["id"]: row for row in scene["objects"]}
    idle = next(row for row in nodes.values() if row["name"] == "Idle" and row["rig"]["kind"] == "animation")
    rig = idle["rig"]["rig"]
    setup = run("sample-animation", source, idle["id"], 0)
    bind = {row["id"]: row["world"] for row in setup["bones"]}

    def identifier(domain, number):
        return f"{domain:016x}{number:016x}"

    commands = []
    source_regions = {}
    torso_weights = {}
    skin_torsos = {}
    tracks = []
    face_slot = next(row for row in nodes.values() if row["name"] == "Face" and row["parent"] in bind)
    head = nodes[face_slot["parent"]]
    control_refs = {}
    for name in ("HeadTurn", "Squash and Stretch"):
        control_refs[name] = {"created": len(commands)}
        commands.append({"type": "create", "name": name, "parent": rig, "rig": {
            "kind": "control", "value_kind": 0, "value": 0, "minimum": -1, "maximum": 1,
            "clamp": True, "description": name, "unit": "normalized", "group": "Performance", "order": len(commands),
        }})

    def drive(name, source, target, property_id, points, combination=0, interpolation=2, choices=None):
        commands.append({"type": "create", "name": name, "parent": rig, "rig": {
            "kind": "drive", "source": source, "target": target, "property": property_id,
            "response": points, "combination": combination, "interpolation": interpolation,
            "scale": 1, "offset": 0, "enabled": True,
            **({"attachment_choices": choices} if choices is not None else {}),
        }})

    def track(target, channel, values):
        tracks.append({"target": target, "channel": channel, "keys": [
            {"id": 1 + len(tracks) * 5 + i, "time": time, "value": value,
             "interpolation": 1, "handles": [0.3, 0, 0.7, 1]}
            for i, (time, value) in enumerate(zip((0, 24000, 48000, 72000, 96000), values))
        ]})

    turn = control_refs["HeadTurn"]
    squash = control_refs["Squash and Stretch"]
    drive("Head rotation", turn, head["id"], 2, [[-1, -0.25], [0, 0], [1, 0.25]])
    drive("Alternate expression", turn, face_slot["id"], 11, [[-1, 0], [0.6, 1]],
          interpolation=0, choices=["image", "signal"])
    drive("Face opacity", turn, face_slot["id"], 10, [[-1, 0.95], [0, 1], [1, 0.85]])
    track(turn, 26, [0, 1, 0, -1, 0])
    track(squash, 26, [0, -1, 0, 1, 0])

    for skin in nodes.values():
        if skin["parent"] != rig or skin["rig"]["kind"] != "skin":
            continue
        for entry in skin["rig"]["entries"]:
            region = nodes[entry["region"]]
            if region["name"] != "Torso":
                continue
            if region["id"] not in source_regions:
                bone = nodes[region["parent"]]["parent"]
                root = nodes[bone]["parent"]
                width, height = region["rig"]["dimensions"]
                px, py = region["rig"]["pivot"]
                u0, v0, u1, v1 = region["rig"]["uv"]
                columns, rows = (17, 17) if dense_mesh else ((3, 5) if len(source_regions) % 2 else (4, 6))
                vertices = []
                extra_bone = head["id"] if external_weights else None
                locked_mass = 0.125 if extra_bone else 0
                triangles = []
                for y in range(rows):
                    t = y / (rows - 1)
                    weight = math.sin(t * math.pi * 0.5) ** 2
                    for x in range(columns):
                        u = x / (columns - 1)
                        vertices.append({
                            "id": identifier(11, len(vertices) + 1),
                            "position": [(u - px) * width, (t - py) * height],
                            "uv": [u0 + (u1-u0) * u, v1 + (v0-v1) * t],
                            "influences": [{"bone": bone, "weight": weight * (1 - locked_mass)},
                                           {"bone": root, "weight": (1 - weight) * (1 - locked_mass)}]
                            + ([{"bone": extra_bone, "weight": locked_mass}] if extra_bone else []),
                        })
                for y in range(rows - 1):
                    for x in range(columns - 1):
                        a = y * columns + x
                        b = a + 1
                        c = a + columns
                        d = c + 1
                        for corners in ((a, b, c), (b, d, c)):
                            triangles.append({"id": identifier(12, len(triangles) + 1),
                                              "vertices": [vertices[k]["id"] for k in corners]})

                geometry = {"kind": "mesh", "topology_revision": 0, "vertices": vertices,
                            "triangles": triangles, "mesh_to_bind": compose(bind[bone], region["transform"]),
                            "bones": [{"bone": value, "world": bind[value]} for value in (bone, root) + ((extra_bone,) if extra_bone else ())],
                            "metadata": {"fixture": "weighted torso"}}
                mesh = {"created": len(commands)}
                commands.append({"type": "create", "name": f"{skin['name']} Torso Geometry",
                                 "parent": rig, "rig": geometry})
                source_regions[region["id"]] = {"created": len(commands)}
                commands.append({"type": "create", "name": "Weighted Torso", "parent": region["parent"],
                                 "asset": region["asset"], "rig": {"kind": "mesh_attachment", "mesh": mesh,
                                 "visible": True, "tint": region["rig"]["tint"]}})
                for column in range(columns):
                    point = vertices[(rows - 1) * columns + column]
                    binding = {"created": len(commands)}
                    commands.append({"type": "create", "name": f"Torso upper vertex {column + 1}",
                                     "parent": mesh, "rig": {"kind": "ffd_vertex", "vertex": point["id"],
                                                             "offset": [0, 0]}})
                    track(binding, 21, [0, 12, 0, -12, 0])
                minimum = [-px * width, -py * height]
                maximum = [(1 - px) * width, (1 - py) * height]
                outer = {"created": len(commands)}
                commands.append({"type": "create", "name": "Body Warp", "parent": mesh, "rig": {
                    "kind": "warp", "minimum": minimum, "maximum": maximum, "columns": 3, "rows": 3,
                    "interpolation": 1, "strength": 1, "enabled": True,
                }})
                child = {"created": len(commands)}
                commands.append({"type": "create", "name": "Torso Warp", "parent": outer, "rig": {
                    "kind": "warp", "minimum": minimum, "maximum": maximum, "columns": 3, "rows": 3,
                    "interpolation": 0, "strength": 1, "enabled": True,
                }})
                turning_point = {"created": len(commands)}
                commands.append({"type": "create", "name": "Turn response", "parent": outer, "rig": {
                    "kind": "warp_point", "column": 1, "row": 2, "offset": [0, 0],
                }})
                squash_point = {"created": len(commands)}
                commands.append({"type": "create", "name": "Squash response", "parent": child, "rig": {
                    "kind": "warp_point", "column": 1, "row": 2, "offset": [0, 0],
                }})
                factor = 1 + 0.2 * len(source_regions)
                drive("Turn lattice", turn, turning_point, 24, [[-1, -10*factor], [0, 0], [1, 10*factor]])
                drive("Squash lattice", squash, squash_point, 25, [[-1, -9*factor], [0, 0], [1, 9*factor]])
                identity = [1, 0, 0, 1, 0, 0]
                geometry["stack"] = [{"id": i+1, "operation": op, "enabled": True, "strength": 1, "affine": identity}
                                     for i, op in enumerate((0, 1, 3))]
                if nonlinear_closeout:
                    geometry["stack"].insert(2, {"id": 4, "operation": 2, "enabled": True, "strength": 1,
                                                 "affine": [-1.0, 0.16, 0.2, 0.95, 0.5, 0.4]})
                torso_weights[region["id"]] = (mesh, vertices, bone, root)
            skin_torsos[skin["id"]] = region["id"]
            entry["region"] = source_regions[region["id"]]
        commands.append({"type": "rig_update", "id": skin["id"], "rig": skin["rig"]})
    if not source_regions:
        raise ValueError("Original demo has no torso attachments")
    actors = ("Beacon", "Ember", "Twilight", "Surveyor")
    for actor, weight in zip(actors[1:], (0.05, 0.5, 0.95)):
        character = next(row for row in nodes.values() if row["name"] == actor and row["rig"]["kind"] == "character")
        mesh, vertices, bone, root = torso_weights[skin_torsos[character["rig"]["skin"]]]
        options = {**character["rig"], "mesh_weights": [{
            "mesh": mesh, "topology_revision": 0, "vertices": [{
                "vertex": vertex["id"], "influences": [{"bone": bone, "weight": weight},
                                                       {"bone": root, "weight": 1 - weight}]
            } for vertex in vertices[-6:]]
        }]}
        commands.append({"type": "rig_update", "id": character["id"], "rig": options})
    commands.append({"type": "create", "name": "Torso Bend", "rig": {
        "kind": "animation", "rig": rig, "duration": 96000, "fps": 24,
        "loop": [0, 96000], "tracks": tracks, "events": [],
    }})
    run("edit", source, request={"document": scene["document"], "revision": scene["revision"],
                                  "operations": [{"commands": commands}]})
    destination = output / "deformation" / "DynaMo Deformation.dynamo"
    destination.parent.mkdir(parents=True, exist_ok=True)
    run("save-as", source, destination)
    run("validate", destination)
    loaded = run("inspect", destination)
    bend = next(row for row in loaded["objects"] if row["name"] == "Torso Bend")
    for index, actor in enumerate(actors):
        character = next(row for row in loaded["objects"] if row["name"] == actor and
                         row.get("rig", {}).get("kind") == "character")
        if index and not character["rig"].get("mesh_weights"):
            raise ValueError(f"Missing character weights for {actor} after Save As")
        rest = run("sample-animation", destination, bend["id"], 0, character["id"])
        sampled = run("sample-animation", destination, bend["id"], 16000 + index * 5000, character["id"])
        if not sampled.get("meshes") or sampled["meshes"] == rest.get("meshes"):
            raise ValueError(f"No deformation change for {actor}")

    binding = next(row for row in loaded["objects"] if row["rig"]["kind"] == "ffd_vertex")
    model = next(row for row in loaded["objects"] if row["id"] == binding["parent"])
    serialized = destination.read_bytes()
    request = {"document": loaded["document"], "revision": loaded["revision"], "operations": [{
        "commands": [{"type": "mesh_remove_elements", "id": model["id"], "vertices": [binding["rig"]["vertex"]],
                      "faces": [], "topology_revision": model["rig"]["topology_revision"]}]
    }]}
    rejected = subprocess.run([cli, "edit", destination], input=json.dumps(request), text=True, capture_output=True)
    error = json.loads(rejected.stdout)
    if rejected.returncode == 0 or error.get("code") != "invalid_reference" or destination.read_bytes() != serialized:
        raise ValueError(f"Incompatible topology edit was not rejected atomically: {error}")
    if external_weights:
        external_file = destination.with_name("External Weights.dynamo")
        pinned_source = destination.with_name("Pinned Weights Source.dynamo")
        pinned_source.write_bytes(destination.read_bytes())
        # Keep the embedded demo unchanged. Offset one bind matrix in the pinned
        # fixture so the setup pose has a known +12-unit X skinning translation.
        shifted_binds = []
        for row in loaded["objects"]:
            if row["rig"]["kind"] != "mesh":
                continue
            bones = row["rig"]["bones"]
            shifted = {**bones[0], "world": list(bones[0]["world"])}
            shifted["world"][4] -= 12
            shifted_binds.append({"type": "rig_update", "id": row["id"],
                                  "rig": {**row["rig"], "bones": [shifted, *bones[1:]]}})
        run("edit", pinned_source, request={
            "document": loaded["document"], "revision": loaded["revision"],
            "operations": [{"commands": shifted_binds}]})
        pinned = run("inspect", pinned_source)
        dependent = run("new", external_file, "External weights")
        registered = run("edit", external_file, request={
            "document": dependent["document"], "revision": dependent["revision"], "operations": [
                {"commands": [{"type": "register_asset", "path": pinned_source.name}]}]})
        beacon = next(row for row in loaded["objects"] if row["name"] == "Beacon" and row["rig"]["kind"] == "character")
        rig_link = {**beacon["rig"], "external": {"document": pinned["document"], "revision": pinned["revision"]}}
        run("edit", external_file, request={
            "document": dependent["document"], "revision": registered["revision"], "operations": [
                {"commands": [{"type": "create", "name": "External Beacon", "asset": registered["operations"][0]["assets"][0],
                               "rig": rig_link}]}]})
    return destination


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("headless", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--dense-mesh", action="store_true", help="Use 289 vertices per torso for benchmarking")
    parser.add_argument("--external-weights", action="store_true", help="Generate a linked character authoring fixture")
    parser.add_argument("--nonlinear-closeout", action="store_true", help="Add a reflected, sheared affine stage")
    args = parser.parse_args()
    print(generate_deformation(args.headless.resolve(), args.output.resolve(), args.dense_mesh, args.external_weights, args.nonlinear_closeout))
