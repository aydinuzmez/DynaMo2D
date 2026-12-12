#!/usr/bin/env python3
"""Create original Beacon clips using the authoritative headless editor."""
import argparse
import json
import subprocess
from pathlib import Path

from create_shared_rig_demo import build


def generate(cli, output):
    project = build(cli, output)

    def run(*args, request=None):
        return json.loads(subprocess.run(
            [cli, *map(str, args)], text=True, capture_output=True, check=True,
            input=json.dumps(request) if request is not None else None,
        ).stdout)

    scene = run("inspect", project)
    nodes = scene["objects"]
    rig = next(row for row in nodes if row["name"] == "Beacon" and row["rig"]["kind"] == "skeleton")
    parent = {row["id"]: row for row in nodes}

    def inside(row):
        while row["parent"]:
            row = parent[row["parent"]]
        return row["id"] == rig["id"]

    bones = {row["name"]: row["id"] for row in nodes
             if row.get("rig", {}).get("kind") == "bone" and inside(row)}
    constraints = {row["name"]: row["id"] for row in nodes
                   if row.get("rig", {}).get("kind") == "constraint" and inside(row)}
    attachments = [row for row in nodes if row.get("rig", {}).get("kind") == "skin" and inside(row)]
    default = next(row for row in attachments if row["name"] == "Beacon")
    ember = next(row for row in attachments if row["name"] == "Ember")
    face = next(row["id"] for row in nodes if row["name"] == "Face" and inside(row))
    alternate = next(row for row in ember["rig"]["entries"] if row["slot"] == face)
    default["rig"]["entries"].append({**alternate, "key": "signal"})

    def clip(name, duration, channels, markers=()):
        identity = 0
        tracks = []
        for target, channel, points, interpolation in channels:
            keys = []
            for time, value in points:
                identity += 1
                keys.append({"id": identity, "time": time, "value": value,
                             "interpolation": interpolation, "handles": [0.30, 0.0, 0.70, 1.0]})
            tracks.append({"target": target, "channel": channel, "keys": keys})
        events = [{"id": identity+i+1, "time": time, "name": label, "payload": payload}
                  for i,(time,label,payload) in enumerate(markers)]
        return {"type": "create", "name": name, "rig": {
            "kind": "animation", "rig": rig["id"], "duration": duration, "fps": 24,
            "loop": [0,duration], "tracks": tracks, "events": events,
        }}

    commands = [
        {"type": "rig_update", "id": default["id"], "rig": default["rig"]},
        clip("Idle", 96000, [
            (bones["Torso"],1,[(0,0),(48000,9),(96000,0)],2),
            (bones["Root"],0,[(0,0),(48000,5),(96000,0)],2),
        ], [(48000,"breath",True)]),
        clip("Locomotion", 48000, [
            (bones["Root"],1,[(0,0),(12000,20),(24000,0),(36000,20),(48000,0)],2),
            (bones["Torso"],2,[(0,-0.18),(24000,0.18),(48000,-0.18)],2),
            (constraints["Left leg target"],16,[(0,-112),(12000,-70),(24000,-112),(48000,-112)],2),
            (constraints["Right leg target"],16,[(0,-112),(24000,-112),(36000,-70),(48000,-112)],2),
            (constraints["Left arm target"],16,[(0,24),(12000,14),(24000,24),(36000,38),(48000,24)],2),
            (constraints["Right arm target"],16,[(0,24),(12000,38),(24000,24),(36000,14),(48000,24)],2),
        ], [(0,"foot_contact","left"),(24000,"foot_contact","right")]),
        clip("Signal", 72000, [
            (bones["Root"],1,[(0,0),(16000,-10),(34000,32),(48000,0),(72000,0)],2),
            (bones["Torso"],2,[(0,0),(16000,-0.2),(34000,0.21),(72000,0)],2),
            (face,11,[(0,"image"),(18000,"signal"),(54000,"image")],0),
        ], [(34000,"signal",1.0)]),
    ]
    run("edit",project,request={"document":scene["document"],"revision":scene["revision"],
                               "operations":[{"commands":commands}]})
    run("validate", project)
    destination = output / "relocated" / "DynaMo Animation.dynamo"
    run("save-as", project, destination)
    run("validate", destination)
    return destination


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("headless", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    print(generate(args.headless.resolve(), args.output.resolve()))
