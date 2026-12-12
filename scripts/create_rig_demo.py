"""Generate an original articulated robot, its PNG parts and its project file."""

import argparse
import json
import math
from pathlib import Path
import struct
import subprocess
import zlib


def chunk(tag, data):
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))


def image(path, dimensions, palette, face=False):
    width, height = dimensions
    primary, secondary = palette
    rows = bytearray()
    for y in range(height):
        rows.append(0)
        for x in range(width):
            u, v = (x + 0.5) / width, (y + 0.5) / height
            radius = 0.22
            d = math.hypot(max(abs(u - 0.5) - 0.5 + radius, 0),
                           max(abs(v - 0.5) - 0.5 + radius, 0)) - radius
            alpha = round(255 * max(0, min(1, -d * min(width, height))))
            edge = d > -0.036
            panel = 0.12 < u < 0.92 and 0.12 < v < 0.88
            shade = 0.77 + 0.22 * (1 - v)
            color = tuple(int(c * shade) for c in primary) if panel else secondary
            if edge:
                color = (27, 38, 52)
            if 0.38 < u < 0.49 and panel and not face:
                color = secondary
            if face:
                # The head's local X axis is up after the +90 degree bone rotation.
                if 0.32 < u < 0.67 and 0.10 < v < 0.90:
                    color = (25, 37, 53)
                if 0.43 < u < 0.57 and (0.22 < v < 0.37 or 0.63 < v < 0.78):
                    color = (204, 249, 255)
            rows.extend((*color, alpha))
    header = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
                     + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def affine(x, y, degrees=0):
    angle = math.radians(degrees)
    c, s = math.cos(angle), math.sin(angle)
    return [c, -s, s, c, x, y]


def generate(cli, directory):
    directory.mkdir(parents=True, exist_ok=True)
    path = directory / "Beacon.rig.json"
    if path.exists():
        raise FileExistsError(path)

    def run(*args, request=None):
        result = subprocess.run([cli, *map(str, args)], input=json.dumps(request) if request else None,
                                capture_output=True, text=True, check=True)
        return json.loads(result.stdout)

    current = run("new", path, "Beacon")
    def edit(commands):
        nonlocal current
        request = {"document": current["document"], "revision": current["revision"],
                   "operations": [{"commands": commands}]}
        current = run("edit", path, request=request)
        return current["operations"][0]

    palettes = [((61, 176, 180), (184, 234, 221)), ((220, 123, 69), (255, 226, 152)),
                ((119, 102, 203), (209, 202, 246))]
    dimensions = {"Torso": (103, 83), "Head": (66, 75), "Upper arm": (65, 26),
                  "Lower arm": (61, 23), "Hand": (26, 30), "Upper leg": (66, 34),
                  "Lower leg": (64, 26), "Foot": (38, 25)}
    files = {}
    for skin, palette in enumerate(palettes):
        for part, size in dimensions.items():
            name = f"{skin}-{part.replace(' ', '-').lower()}.png"
            image(directory / name, size, palette, part == "Head")
            files[(skin, part)] = name
    assets = edit([{"type": "register_asset", "path": value} for value in files.values()])["assets"]
    textures = dict(zip(files, assets))
    commands = []
    def create(name, kind, parent=None, transform=None, asset=None, **fields):
        command = {"type": "create", "name": name, "rig": {"kind": kind, **fields}}
        if parent is not None:
            command["parent"] = parent
        if transform is not None:
            command["transform"] = transform
        if asset is not None:
            command["asset"] = asset
        index = {"created": len(commands)}
        commands.append(command)
        return index
    skeleton = create("Beacon", "skeleton")
    def bone(name, parent, x, y, angle, length, visible=True):
        return create(name, "bone", parent, affine(x, y, angle), length=length, visible=visible,
                      inheritance=0, display_rgb=0x83DCE1)
    root = bone("Root", skeleton, 0, 0, 0, 0)
    torso = bone("Torso", root, 0, -15, 90, 96)
    head = bone("Head", torso, 98, 0, 0, 52)
    skins = [[], [], []]
    def slot(name, parent, part, order, offset):
        container = create(name, "slot", parent, order=order, key="image", visible=True,
                           tint=[1, 1, 1, 1], blend=0)
        for i, mapping in enumerate(skins):
            region = create(part, "region", container, affine(offset, 0), textures[(i, part)],
                            dimensions=list(dimensions[part]), pivot=[0.5, 0.5],
                            uv=[0, 0, 1, 1], tint=[1, 1, 1, 1], visible=True)
            mapping.append({"slot": container, "key": "image", "region": region})
    slot("Chassis", torso, "Torso", 30, 47)
    slot("Face", head, "Head", 40, 31)
    def constraint(name, solver, parent, child=None, target=None, position=(0, 0), bend=1, mix=1, values=(1, 1, 1, 1)):
        return create(name, "constraint", skeleton, solver=solver, bone=parent, child=child, target=target,
                      position=list(position), order=len(commands), enabled=True, mix=mix, bend=bend,
                      local=False, offset=affine(0, 0), influences=list(values))
    for side, sign in (("Left", -1), ("Right", 1)):
        shoulder = bone(side + " shoulder", root, sign * 42, 63, -25 if sign == 1 else -155, 52)
        elbow = bone(side + " elbow", shoulder, 52, 0, -13 * sign, 51)
        hand = bone(side + " hand", elbow, 51, 0, 0, 13)
        slot(side + " upper arm", shoulder, "Upper arm", 12, 26)
        slot(side + " forearm", elbow, "Lower arm", 16, 25)
        slot(side + " glove", hand, "Hand", 33, 7)
        constraint(side + " arm target", 1, shoulder, elbow, position=(sign * 125, 21), bend=sign)
        thigh = bone(side + " thigh", root, sign * 21, -11, -82 if sign == 1 else -98, 57)
        shin = bone(side + " shin", thigh, 57, 0, 0, 54)
        foot = bone(side + " foot", shin, 54, 0, 75 * sign, 16)
        slot(side + " thigh", thigh, "Upper leg", 10, 27)
        slot(side + " shin", shin, "Lower leg", 13, 28)
        slot(side + " boot", foot, "Foot", 18, 9)
        constraint(side + " leg target", 1, thigh, shin, position=(sign * 35, -112), bend=sign)
    guide = bone("Head orientation guide", root, 0, 83, 85, 0, False)
    constraint("Head follows guide", 2, head, target=guide, mix=0.4, values=(0, 1, 0, 0))
    for i, (label, entries) in enumerate(zip(("Beacon", "Ember", "Twilight"), skins)):
        create(label, "skin", skeleton, fallback=i == 0, entries=entries)
    edit(commands)
    run("validate", path)
    print(path)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("headless", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    generate(args.headless.resolve(), args.output.resolve())
