"""Prepare an order-sensitive secondary-motion fixture and native pose samples."""
import copy
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

headless, output = sys.argv[1:3]
fixture = Path(__file__).resolve().parent / "Fixture"
output = Path(output)


def identity(index):
    return f"bf29d7e4632e16f0{index:016x}"


def constraint(index, bone, order, strength, force):
    return dict(id=identity(index), name=f"Physics {index}", parent=identity(1),
        asset=None, transform=[1, 0, 0, 1, 0, 0],
        rig=dict(kind="constraint", solver=4, bone=identity(bone), child=None,
            target=None, position=[0, 0], order=order, enabled=True, mix=1,
            bend=1, local=False, offset=[1, 0, 0, 1, 0, 0], influences=[1, 0, 0, 0],
            physics=dict(inertia=1, damping=0, strength=strength, force=[force, 0])))


source = json.loads((fixture / "source.dynamo").read_text())
source["objects"] = source["objects"][:6]
child = copy.deepcopy(source["objects"][1])
child.update(id=identity(9), name="Follower", parent=identity(2), transform=[1, 0, 0, 1, 2, 0])
source["objects"][2]["parent"] = child["id"]
source["objects"] += [child, constraint(10, 2, 0, 0, 3600), constraint(11, 9, 1, 900, 0)]
source["objects"][5]["rig"].update(duration=2400, tracks=[
    dict(target=identity(10), channel=39, keys=[
        dict(id=1, time=1200, value=1, interpolation=0, handles=[0, 0, 1, 1])])], events=[])

def add(index, parent, rig, x=0, y=0):
    source["objects"].append(dict(id=identity(index), name=f"Fixture {index}", parent=identity(parent),
        asset=None, transform=[1, 0, 0, 1, x, y], rig=rig))


for index, parent, length, x, y in ((16, 1, 10, 0, 0), (17, 1, 10, 0, 10),
        (18, 1, 10, 0, 0), (19, 1, 30, 0, 0), (20, 19, 20, 30, 0),
        (21, 1, 10, 0, 0), (22, 1, 10, 0, 0)):
    add(index, parent, dict(kind="bone", length=length, inheritance=0, visible=True, display_rgb=0xffffff), x, y)


def solver(index, kind, bone, order, target=None, **overrides):
    spec = constraint(index, bone, order, 0, 0)
    del spec["rig"]["physics"]
    spec["rig"].update(solver=kind, target=identity(target) if target else None, **overrides)
    source["objects"].append(spec)


solver(30, 0, 16, 10, 17)
solver(31, 2, 18, 11, 16, mix=.5, influences=[1, 1, 0, 0])
solver(32, 1, 19, 12, child=identity(20), position=[20, 30])
add(23, 22, dict(kind="slot", order=1, key="Path", visible=True, tint=[1]*4, blend=0))


def knot(index, y, before, after):
    def control(value):
        return dict(position=[0, value], influences=[])
    return dict(id=identity(index), position=control(y), incoming=control(before), outgoing=control(after))


add(24, 23, dict(kind="path_attachment", closed=False,
    knots=[knot(40, 0, 0, 33), knot(41, 100, 67, 100)]))
source["objects"][4]["rig"]["entries"].append(dict(slot=identity(23), key="Path", region=identity(24)))
solver(33, 3, 21, 13, 24, path=dict(bones=[identity(21)], position=25, spacing=0,
    rotation_mix=1, position_percent=True, spacing_percent=False, tangent=True))

with tempfile.TemporaryDirectory(prefix="dynamo-constraint-reference-") as scratch:
    file = Path(scratch) / "source.dynamo"
    for name, encoding, driver_order in (("json", "json", 0), ("binary", "binary", 0),
                                          ("reversed", "json", 2)):
        next(obj for obj in source["objects"] if obj["id"] == identity(10))["rig"]["order"] = driver_order
        file.write_text(json.dumps(source), encoding="utf-8")
        dest = output / name
        dest.mkdir(parents=True, exist_ok=False)
        shutil.copyfile(fixture / "atlas.json", dest / "atlas.json")
        shutil.copyfile(fixture / "page.png", dest / "page.png")
        (dest / "rig.dynrt").write_bytes(subprocess.check_output(
            [headless, "export-runtime", str(file), identity(1), encoding, "atlas.json"]))
        rows = []
        for tick in (0, 800, 1200, 1600):
            pose = json.loads(subprocess.check_output(
                [headless, "sample-animation", str(file), identity(7), str(tick)]))
            bones = {bone["id"]: bone["world"] for bone in pose["bones"]}
            rows.append(",".join(str(x) for index in (2, 9, 16, 18, 20, 21) for x in bones[identity(index)]))
        (dest / "poses.txt").write_text("\n".join(rows), encoding="utf-8")
