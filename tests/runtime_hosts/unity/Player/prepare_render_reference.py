"""Stage clipping and material fixtures with native Metal reference renders."""
import copy
import json
from pathlib import Path
import shutil
import subprocess
import sys
import struct
import zlib
import tempfile

headless, editor, destination = sys.argv[1:4]
root = Path(__file__).resolve().parent
destination = Path(destination).resolve()
rig = "bf29d7e4632e16f00000000000000001"
clip = "bf29d7e4632e16f00000000000000007"


def identity(index):
    return f"bf29d7e4632e16f0{index:016x}"


source = json.loads((root / "Fixture/source.dynamo").read_text())
source["objects"] = source["objects"][:6]
slot, art, skin, animation = source["objects"][2:6]
slot["rig"].update(order=1, tint=[.5, 1, 1, .75], secondary_tint=[0, .5, .25])
animation["rig"].update(events=[], tracks=[dict(target=slot["id"], channel=12,
    keys=[dict(id=1, time=4800, value=3, interpolation=0, handles=[0, 0, 1, 1])])])
animation["rig"]["duration"] = 4800
art["rig"]["dimensions"] = [2, 2]
art["asset"] = identity(26)
source["assets"].append(dict(id=identity(26), path="translucent.png", metadata={}))


def png(width, alpha_values):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    row = b"\0" + b"".join(bytes([255, 0, 0, a]) for a in alpha_values)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, 2, 8, 6, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(row * 2)) + chunk(b"IEND", b""))


atlas = json.loads((root / "Fixture/atlas.json").read_text())
region = dict(atlas["regions"][0], x=2, asset=f"{identity(26)[:16]}:{identity(26)[16:]}")
atlas["regions"].append(region)
for index, order, label in ((20, -1, "Back"), (22, 0, "Mask"), (24, 2, "Front")):
    new_slot = copy.deepcopy(slot)
    new_slot.update(id=identity(index), name=label)
    new_slot["rig"].update(order=order, key=label, tint=[1]*4, secondary_tint=[0]*3)
    attachment = copy.deepcopy(art)
    attachment.update(id=identity(index+1), name=label, parent=new_slot["id"], asset=identity(5))
    if label == "Mask":
        attachment.update(asset=None, rig=dict(kind="clipping_attachment",
            vertices=[[-1,-1],[0,-1],[0,1],[-1,1]], end_slot=identity(24), inverse=False))
    if label == "Back":
        new_slot["rig"].update(tint=[.25, 0, 0, 1], secondary_tint=[0, .25, .5])
    if label == "Front":
        new_slot["rig"].update(tint=[.25,0,0,.5], secondary_tint=[0,.25,0])
        attachment["rig"]["dimensions"] = [1, 1]
    source["objects"] += [new_slot, attachment]
    skin["rig"]["entries"].append(dict(slot=new_slot["id"], key=label, region=attachment["id"]))

destination.mkdir(parents=True, exist_ok=False)
with tempfile.TemporaryDirectory(prefix="dynamo-render-reference-") as scratch:
    work = Path(scratch)
    shutil.copyfile(root / "Fixture/page.png", work / "sprite.png")
    (work / "translucent.png").write_bytes(png(2, [128, 192]))
    settings = {"version": 1, "project": "source.dynamo", "media": {
        "clip": clip, "width": 64, "height": 32, "zoom": 8, "fps": 10, "last": 1, "transparent": True}}
    (work / "settings.json").write_text(json.dumps(settings), encoding="utf-8")
    for label, inverse, blend in (("json", False, 0), ("binary", False, 0),
                                   ("inverse", True, 0), ("additive", False, 1),
                                   ("multiply", False, 2), ("screen", False, 3)):
        slot["rig"]["blend"] = blend
        next(obj for obj in source["objects"] if obj["id"] == identity(23))["rig"]["inverse"] = inverse
        (work / "source.dynamo").write_text(json.dumps(source), encoding="utf-8")
        folder = destination / label
        folder.mkdir()
        (folder / "atlas.json").write_text(json.dumps(atlas), encoding="utf-8")
        (folder / "page.png").write_bytes(png(4, [255, 255, 128, 192]))
        payload = subprocess.check_output([headless, "export-runtime", str(work / "source.dynamo"),
                                         rig, "binary" if label == "binary" else "json", "atlas.json"])
        (folder / "rig.dynrt").write_bytes(payload)
        result = work / label
        subprocess.run([editor, "--batch", str(work / "settings.json"), str(result)], check=True, timeout=60)
        for index in range(2):
            shutil.copyfile(result / "frames" / f"frame-{index:06}.png", folder / f"frame-{index}.png")
