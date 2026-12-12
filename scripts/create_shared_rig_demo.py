#!/usr/bin/env python3
"""Build the DynaMo linked-character demo with original Beacon assets."""
import argparse
import json
import subprocess
from pathlib import Path

from create_rig_demo import generate


def build(cli, directory):
    generate(cli, directory)
    generate(cli, directory / "source")
    project = directory / "Beacon.rig.json"
    source = directory / "source" / "Beacon.rig.json"

    def run(*args, request=None):
        return json.loads(subprocess.run(
            [cli, *map(str, args)], text=True, capture_output=True, check=True,
            input=json.dumps(request) if request else None,
        ).stdout)

    scene = run("inspect", project)
    external = run("inspect", source)

    def records(doc, kind):
        return [obj for obj in doc["objects"] if obj.get("rig", {}).get("kind") == kind]

    def edit(commands):
        result = run("edit", project, request={
            "document": scene["document"], "revision": scene["revision"],
            "operations": [{"commands": commands}],
        })
        scene["revision"] = result["revision"]
        return result["operations"][0]

    asset = edit([{"type": "register_asset", "path": "source/Beacon.rig.json"}])["assets"][0]
    rig, = records(scene, "skeleton")
    external_rig, = records(external, "skeleton")
    skins = {obj["name"]: obj["id"] for obj in records(scene, "skin")}
    bones = {obj["name"]: obj for obj in records(scene, "bone")}
    head = bones["Head"]
    by_id = {obj["id"]: obj for obj in scene["objects"]}
    source_skin = next(obj for obj in records(scene, "skin") if obj["name"] == "Beacon")
    ember_image = next(
        asset["id"] for asset in scene["assets"] if asset["path"] == "1-head.png"
    )
    face_region = next(
        entry["region"] for entry in source_skin["rig"]["entries"]
        if by_id[entry["region"]]["name"] == "Head"
    )

    def character(name, skin=None, **properties):
        return {"type": "create", "name": name, "rig": {
            "kind": "character", "skeleton": rig["id"], "skin": skin, "bones": [], **properties,
        }}

    tall_head = head["transform"].copy()
    tall_head[4] += 15
    northern = character("Surveyor", skins["Beacon"],
                         bones=[{"bone": head["id"], "setup": tall_head, "length": 68}],
                         regions=[{"region": face_region, "image": ember_image,
                                   "offset": [1.12, 0, 0, 1.12, 0, 0]}])
    remote = character("External Beacon", skeleton=external_rig["id"],
                       external={"document": external["document"], "revision": external["revision"]})
    remote["asset"] = asset
    unique = {**northern, "name": "Unique Surveyor"}
    ids = edit([character("Beacon"), character("Ember", skins["Ember"]),
                character("Twilight", skins["Twilight"]), northern, remote, unique])["objects"]
    edit([{"type": "make_unique", "id": ids[-1], "name": "Surveyor Independent Rig"},
          {"type": "rename", "id": head["id"], "name": "Head pivot"}])
    run("validate", project)
    relocated = directory / "relocated"
    relocated.mkdir()
    run("save-as", project, relocated / "DynaMo Shared Rig.dynamo")
    run("validate", relocated / "DynaMo Shared Rig.dynamo")
    return project


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("headless", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    print(build(args.headless.resolve(), args.output.resolve()))
