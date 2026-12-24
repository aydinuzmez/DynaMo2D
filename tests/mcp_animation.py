"""Animate a small rig through the MCP host, as a connected agent does."""
import base64
import json
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib


class Session:
    def __init__(self, executable, project, *flags):
        self.process = subprocess.Popen([executable, "mcp", project, *flags], stdin=subprocess.PIPE,
                                        stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        self.last = 0
        self.request("initialize", {"protocolVersion": "2025-06-18"})
        self.write({"jsonrpc": "2.0", "method": "notifications/initialized"})

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.process.stdin.close()
        code = self.process.wait(timeout=10)
        self.process.stdout.close()
        assert code == 0, code

    def write(self, message):
        self.process.stdin.write((json.dumps(message) + "\n").encode())
        self.process.stdin.flush()

    def request(self, method, params):
        self.last += 1
        self.write({"jsonrpc": "2.0", "id": self.last, "method": method, "params": params})
        answer = json.loads(self.process.stdout.readline())
        assert answer["id"] == self.last, answer
        return answer["result"]

    def call(self, tool, **arguments):
        result = self.request("tools/call", {"name": tool, "arguments": arguments})
        assert not result["isError"], result
        return json.loads(result["content"][0]["text"])

    def view(self, **arguments):
        """The picture as rows of RGBA pixels, and what it shows."""
        result = self.request("tools/call", {"name": "view_frames", "arguments": arguments})
        assert not result["isError"], result
        image, text = result["content"]
        assert image["type"] == "image" and image["mimeType"] == "image/png"
        return pixels(base64.b64decode(image["data"], validate=True)), json.loads(text["text"])

    def refused(self, tool, reason, **arguments):
        result = self.request("tools/call", {"name": tool, "arguments": arguments})
        assert result["isError"] and reason in result["content"][0]["text"], result


def picture(width, height, color):
    """A PNG file in one color."""
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    rows = (b"\0" + bytes(color) * width) * height
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def pixels(png):
    """Rows of a PNG with eight bits per channel."""
    at, data = 8, b""
    while at < len(png):
        size, kind = struct.unpack(">I4s", png[at:at + 8])
        if kind == b"IHDR":
            width, height, depth, color = struct.unpack(">IIBB", png[at + 8:at + 18])
        if kind == b"IDAT":
            data += png[at + 8:at + 8 + size]
        at += size + 12
    assert depth == 8 and color in (2, 6)
    step = 4 if color == 6 else 3
    data, last, rows = zlib.decompress(data), bytes(width * step), []
    for y in range(height):
        start = y * (width * step + 1)
        method, row = data[start], bytearray(data[start + 1:start + 1 + width * step])
        for x in range(len(row)):
            a, b, c = row[x - step] if x >= step else 0, last[x], last[x - step] if x >= step else 0
            nearest = min((abs(b - c), 0, a), (abs(a - c), 1, b), (abs(a + b - 2 * c), 2, c))[2]
            row[x] = (row[x] + (0, a, b, (a + b) // 2, nearest)[method]) % 256
        rows.append([tuple(row[x:x + 3]) for x in range(0, len(row), step)])
        last = row
    return rows


def painted(rows, color):
    """Left, top, right and bottom of a color."""
    found = [(x, y) for y, row in enumerate(rows) for x, pixel in enumerate(row) if pixel == color]
    return min(x for x, _ in found), min(y for _, y in found), max(x for x, _ in found), max(y for _, y in found)


def near(left, right):
    return math.isclose(left, right, abs_tol=0.001)


def values(clip, part, channel):
    """Frame to value of one channel."""
    for track in clip["tracks"]:
        if track["part"] == part and track["channel"] == channel:
            return {frame: value for frame, value, _ in track["keys"]}
    return {}


def analysis(rig, clip, **changes):
    return {"rig": rig, "clip": clip, "action": "Walks to work in a game", "view": "front", "view_basis": "animator",
            "character": "Light and stiff", "style": "No other clips", "rig_findings": "Two legs without IK",
            "missing": "none", "deformation": "none, all parts are stiff", "plan": "Contact on 0, 12 and 24"} | changes


def ik_run(executable, folder):
    """An IK leg whose thigh is scaled along one axis does not follow its target, and the agent hears of it."""
    project = folder / "ik.dynamo"
    created = json.loads(subprocess.check_output([executable, "new", project]))

    def create(name, rig, parent=None, at=(0, 0)):
        command = {"type": "create", "name": name, "rig": rig, "transform": [1, 0, 0, 1, *at]}
        return command | ({"parent": {"created": parent}} if parent is not None else {})

    bone = {"kind": "bone", "length": 50, "inheritance": 0, "visible": True, "display_rgb": 0}
    leg = {"kind": "constraint", "solver": 1, "bone": {"created": 1}, "child": {"created": 2}, "target": {"created": 3},
           "position": [0, 0], "order": 0, "enabled": True, "mix": 1, "bend": 1, "local": False,
           "offset": [1, 0, 0, 1, 0, 0], "influences": [1, 1, 1, 1]}
    edit = {"document": created["document"], "revision": created["revision"], "operations": [{"commands": [
        create("Hero", {"kind": "skeleton"}), create("Thigh", bone, 0), create("Shin", bone, 1, (50, 0)),
        create("Foot target", bone, 0, (60, 20)), create("Leg IK", leg, 0)]}]}
    receipt = json.loads(subprocess.check_output([executable, "edit", project], input=json.dumps(edit).encode()))
    hero, thigh, shin, _, ik = receipt["operations"][0]["objects"]
    with Session(executable, project) as agent:
        agent.call("read_rig", rig=hero)
        agent.call("submit_analysis", **analysis(hero, "Run"))
        keys = [{"part": thigh, "channel": channel, "frame": frame, "value": value, "curve": "stepped"}
                for channel in ("scale_x", "scale_y") for frame, value in ((0, 1), (6, 0.8), (12, 0.8))
                if (channel, frame) != ("scale_y", 6)]
        plan = agent.call("preview_animation", new_clip={"name": "Run", "rig": hero, "frames": 16}, steps=[{"keys": keys}])
        still, uneven, even = agent.call("read_poses", plan=plan["plan"], frames=[0, 6, 12], parts=[shin])["poses"]
        for pose in (still, even):
            assert "constraints_without_effect" not in pose
            assert near(pose["bones"][0]["end"][0], 60) and near(pose["bones"][0]["end"][1], 20), pose
        assert uneven["constraints_without_effect"] == [{"part": ik, "name": "Leg IK"}]
        assert not near(uneven["bones"][0]["end"][1], 20)


def warp_run(executable, folder):
    """A plain image learns to bend. It lies along an upright bone, so its own axes differ from the screen."""
    project = folder / "warp.dynamo"
    red = (255, 0, 0)
    created = json.loads(subprocess.check_output([executable, "new", project]))

    def create(name, rig, parent=None, transform=(1, 0, 0, 1, 0, 0)):
        command = {"type": "create", "name": name, "rig": rig, "transform": list(transform)}
        return command | ({"parent": {"created": parent}} if parent is not None else {})

    image = {"kind": "region", "dimensions": [100, 60], "pivot": [0.5, 0.5], "uv": [0, 0, 1, 1], "tint": [1, 1, 1, 1], "visible": True}
    entry = {"slot": {"created": 2}, "key": "body", "region": {"created": 3}}
    edit = {"document": created["document"], "revision": created["revision"], "operations": [
        {"commands": [{"type": "register_asset", "path": "body.png"}]}]}
    receipt = json.loads(subprocess.check_output([executable, "edit", project], input=json.dumps(edit).encode()))
    asset = receipt["operations"][0]["assets"][0]
    edit = {"document": created["document"], "revision": receipt["revision"], "operations": [{"commands": [
        create("Hero", {"kind": "skeleton"}),
        create("Spine", {"kind": "bone", "length": 100, "inheritance": 0, "visible": True, "display_rgb": 0}, 0, (0, -1, 1, 0, 0, 0)),
        create("Body", {"kind": "slot", "order": 0, "key": "body", "visible": True, "tint": [1, 1, 1, 1], "blend": 0}, 1),
        create("Body image", image, 2, (1, 0, 0, 1, 50, 0)) | {"asset": asset},
        create("Look", {"kind": "skin", "fallback": True, "entries": [entry]}, 0)]}]}
    receipt = json.loads(subprocess.check_output([executable, "edit", project], input=json.dumps(edit).encode()))
    hero, spine, _, body, _ = receipt["operations"][0]["objects"]
    untouched = project.read_bytes()
    controls = [{"name": "Stretch", "points": [{"at": "top left", "y": 10}, {"at": "top", "y": 10}, {"at": "top right", "y": 10}]},
                {"name": "Lean", "points": [{"at": "top left", "x": 8}, {"at": "top", "x": 8}, {"at": "top right", "x": 8}]}]

    with Session(executable, project, "--allow-apply") as agent:
        # An image without its file still shows where it is.
        assert agent.view(rig=hero)[1]["missing_images"] == ["body.png"]
        (folder / "body.png").write_bytes(picture(8, 8, (*red, 255)))
        setup, shows = agent.view(rig=hero)
        assert shows["shows"] == "setup" and "missing_images" not in shows
        left, top, right, bottom = painted(setup, red)
        assert abs((bottom - top) / (right - left) - 100 / 60) < 0.03, (left, top, right, bottom)
        agent.refused("view_frames", "Without a clip", rig=hero, frames=[0])
        agent.refused("view_frames", "Name a rig", rig=hero, plan=1)
        agent.refused("view_frames", "rig does not exist", rig=body)
        agent.refused("view_frames", "Focus on", rig=hero, focus=[hero])
        agent.refused("view_frames", "a character", rig=hero, character=hero)
        close, _ = agent.view(rig=hero, focus=[spine], bones=True)
        assert painted(close, red) and close != setup

        agent.refused("preview_warp", "Analyze a clip", image=body, controls=controls)
        agent.call("read_rig", rig=hero)
        agent.call("submit_analysis", **analysis(hero, "Breathe"))

        def bad(reason, *points, **changes):
            agent.refused("preview_warp", reason, **({"image": body, "controls": [{"name": "Bend", "points": list(points)}]} | changes))

        bad("Name an image", {"at": "top", "y": 1}, image=spine)
        bad("A point is", {"at": "north", "y": 1})
        bad("does not move", {"at": "top"})
        bad("a point twice", {"at": "top", "y": 1}, {"at": "top", "x": 1})
        bad("1 to 9 points")
        bad("1 to 8 controls", controls=[])
        bad("already has a control", controls=[controls[0], controls[0]])
        agent.refused("preview_animation", "not the current one", new_clip={"name": "Breathe", "rig": hero, "frames": 24}, setup_plan=1)

        warp = agent.call("preview_warp", image=body, controls=controls)
        assert warp["new_mesh"] and warp["new_warp"] and not warp["applied"]
        stretch, lean = (control["id"] for control in warp["controls"])
        keys = [{"part": stretch, "channel": "control", "frame": 0, "value": 0},
                {"part": stretch, "channel": "control", "frame": 12, "value": 1},
                {"part": stretch, "channel": "control", "frame": 13, "value": 0},
                {"part": lean, "channel": "control", "frame": 13, "value": 0},
                {"part": lean, "channel": "control", "frame": 24, "value": 1}]
        clip = {"name": "Breathe", "rig": hero, "frames": 24}
        # The same warp serves a second try of the keys.
        for attempt in range(2):
            plan = agent.call("preview_animation", new_clip=clip, steps=[{"keys": keys}], setup_plan=warp["plan"])
            poses = agent.call("read_poses", plan=plan["plan"], frames=[0, 12, 24], parts=[warp["mesh_image"]])["poses"]
            rest, up, side = (pose["images"][0] for pose in poses)
            assert [rest[edge] for edge in ("left", "right", "bottom", "top")] == [-30, 30, 0, 100]
            assert up["top"] > 104 and near(up["bottom"], 0) and near(up["left"], -30) and near(up["right"], 30)
            assert side["right"] > 33 and near(side["top"], 100) and near(side["bottom"], 0)
        # The plan is visible before Apply. Both cells share a camera, so the taller body starts higher.
        frames, shows = agent.view(plan=plan["plan"], frames=[0, 12])
        assert shows["columns"] == 2 and shows["frames"] == [0, 12]
        middle = shows["width"] // 2
        (_, top, _, bottom), (_, up_top, _, up_bottom) = (
            painted([row[cell] for row in frames], red) for cell in (slice(None, middle), slice(middle, None)))
        assert up_top < top - 5 and abs(up_bottom - bottom) <= 1
        agent.refused("view_frames", "1 to 12 frames", plan=plan["plan"], frames=[])
        agent.refused("view_frames", "The clip ends", plan=plan["plan"], frames=[25])
        # A baked control comes back as a few keys. The poses that the agent names stay, and the body moves the same way.
        baked = [{"part": stretch, "channel": "control", "frame": frame, "value": math.sin(frame / 24 * math.tau), "curve": "linear"}
                 for frame in range(25)]
        rough = {"new_clip": clip, "steps": [{"keys": baked}], "setup_plan": warp["plan"]}
        thin = agent.call("preview_animation", **rough, simplify={"movement": 1, "keep": [5]})
        simplified = thin["simplified"]
        assert simplified["before"] == 25 and simplified["after"] <= 8 and simplified["largest_change"] <= simplified["allowed"] == 1
        track = values(agent.call("read_clip", plan=thin["plan"]), stretch, "control")
        assert len(track) == simplified["after"] and {0, 5, 24} <= set(track)
        agent.refused("preview_animation", "above 0", **rough, simplify={"movement": 0})
        agent.refused("preview_animation", "The clip ends", **rough, simplify={"keep": [30]})
        agent.refused("preview_animation", "true or false", **rough, simplify={"existing": 1})
        plan = agent.call("preview_animation", new_clip=clip, steps=[{"keys": keys}], setup_plan=warp["plan"])
        assert project.read_bytes() == untouched
        agent.call("apply_plan", plan=plan["plan"])
        agent.refused("preview_animation", "not the current one", new_clip=clip, setup_plan=warp["plan"])

        # One step brought the mesh, the warp, the controls and the clip.
        assert json.loads(project.read_bytes())["revision"] == receipt["revision"] + 1
        rig = agent.call("read_rig", rig=hero)
        [mesh] = [part["id"] for part in rig["parts"] if part["kind"] == "mesh image"]
        [clip] = [item["id"] for item in rig["clips"]]
        poses = agent.call("read_poses", clip=clip, frames=[12], parts=[mesh])["poses"]
        assert near(poses[0]["images"][0]["top"], up["top"])
        # Keys that were there stay as they are, unless the animator wants them thinned out.
        [stretch] = [part["id"] for part in rig["parts"] if part["name"] == "Stretch"]
        extra = [{"part": stretch, "channel": "control", "frame": 6, "value": 0.5, "curve": "linear"}]
        plan = agent.call("preview_animation", clip=clip, steps=[{"keys": extra}])
        agent.call("apply_plan", plan=plan["plan"])
        agent.refused("preview_animation", "changes nothing", clip=clip, simplify={"movement": 50})
        plan = agent.call("preview_animation", clip=clip, simplify={"movement": 50, "existing": True})
        assert plan["keys"]["removed"] > 0 and plan["simplified"]["largest_change"] <= 50
        # Another control uses the points that are there, and a clip that exists can use it in the same proposal.
        more = agent.call("preview_warp", image=mesh, controls=[{"name": "Squash", "points": [{"at": "top", "y": -5}, {"at": "left", "x": -5}]}])
        assert not more["new_mesh"] and not more["new_warp"]
        key = {"part": more["controls"][0]["id"], "channel": "control", "frame": 0, "value": 1}
        plan = agent.call("preview_animation", clip=clip, steps=[{"keys": [key]}], setup_plan=more["plan"])
        assert plan["keys"]["added"] == 1 and not plan["new"]
        agent.call("apply_plan", plan=plan["plan"])
        rig = agent.call("read_rig", rig=hero)
        assert sorted(part["name"] for part in rig["parts"] if part["kind"] == "warp point") == [
            f"Body image Mesh Warp {at}" if at == "left" else f"Body image Warp {at}" for at in ("left", "top", "top left", "top right")]
        assert agent.call("read_poses", clip=clip, frames=[0], parts=[mesh])["poses"][0]["images"][0]["left"] < -31


def run():
    executable = sys.argv[1]
    with tempfile.TemporaryDirectory() as tmp:
        warp_run(executable, Path(tmp))
        ik_run(executable, Path(tmp))
        project = Path(tmp) / "project.dynamo"
        created = json.loads(subprocess.check_output([executable, "new", project]))

        def create(name, rig, parent=None, at=(0, 0)):
            command = {"type": "create", "name": name, "rig": rig, "transform": [1, 0, 0, 1, *at]}
            return command | ({"parent": {"created": parent}} if parent is not None else {})

        bone = {"kind": "bone", "length": 50, "inheritance": 0, "visible": True, "display_rgb": 0}
        slot = {"kind": "slot", "order": 3, "key": "open", "visible": True, "tint": [1, 1, 1, 1], "blend": 0}
        edit = {"document": created["document"], "revision": created["revision"], "operations": [{"commands": [
            create("Hero", {"kind": "skeleton"}), create("Hips", bone, 0), create("Left leg", bone, 1, (-10, 0)),
            create("Right leg", bone, 1, (10, 0)), create("Eyes", slot, 1), create("Prop", {"kind": "skeleton"}),
            create("Chest", bone, 1) | {"transform": [0, -1, 1, 0, 0, 0]}, create("Arm", bone, 6)]}]}
        receipt = json.loads(subprocess.check_output([executable, "edit", project], input=json.dumps(edit).encode()))
        hero, hips, left, right, eyes, prop, _, arm = receipt["operations"][0]["objects"]
        untouched = project.read_bytes()

        def key(part, channel, frame, value, **more):
            return {"part": part, "channel": channel, "frame": frame, "value": value, **more}

        walk = {"name": "Walk", "rig": hero, "frames": 24, "loop": True}
        steps = [{"keys": [key(left, "rotation", 0, 30), key(right, "rotation", 0, -20), key(hips, "move_y", 0, 0),
                           key(hips, "move_y", 3, -4), key(eyes, "image", 0, "open"), key(eyes, "image", 6, "closed")]},
                 {"copy": {"from": 0, "until": 3, "to": 12, "sides": "opposite", "parts": [left, right, hips]}},
                 {"copy": {"from": 0, "to": 24, "parts": [left, right, hips]}}]

        # Without permission an agent can read and propose, and nothing else.
        with Session(executable, project) as agent:
            tools = {tool["name"]: tool for tool in agent.request("tools/list", {})["tools"]}
            assert {"read_rig", "read_clip", "read_poses", "preview_animation"} <= set(tools)
            assert "apply_plan" not in tools
            assert len(agent.call("read_rig")["rigs"]) == 2
            rig = agent.call("read_rig", rig=hero)
            parts = {part["name"]: part for part in rig["parts"]}
            assert parts["Left leg"]["start"] == [-10, 0] and parts["Left leg"]["end"] == [40, 0]
            assert parts["Arm"]["move_x_direction"] == 90 and parts["Hips"]["move_x_direction"] == 0
            assert parts["Left leg"]["parent"] == hips and "image" in parts["Eyes"]["channels"]
            # No analysis, no proposal.
            agent.refused("preview_animation", "Analyze this clip first", new_clip=walk, steps=steps)
            agent.refused("submit_analysis", "Read this rig", **analysis(prop, "Walk"))
            for point in ("action", "character", "style", "rig_findings", "missing", "deformation", "plan"):
                agent.refused("submit_analysis", f'no answer for "{point}"', **analysis(hero, "Walk", **{point: " - "}))
            agent.refused("submit_analysis", "Unknown view", **analysis(hero, "Walk", view="nice"))
            agent.refused("submit_analysis", "is a guess", **analysis(hero, "Walk", view_basis="guess"))
            agent.refused("preview_animation", "Analyze this clip first", new_clip=walk, steps=steps)
            asked = agent.call("submit_analysis", **analysis(hero, "Walk", view_basis="guess", questions=["Seen from the front?"]))
            assert "wait" in asked["next"]
            assert "wait" not in agent.call("submit_analysis", **analysis(hero, "Walk"))["next"]
            agent.refused("preview_animation", "Analyze this clip first", new_clip=walk | {"name": "Run"}, steps=steps)
            plan = agent.call("preview_animation", new_clip=walk, steps=steps, join_loop=True)
            assert plan["new"] and not plan["applied"] and plan["keys"]["changed"] == plan["keys"]["removed"] == 0
            assert set(plan["keys"]["parts"]) == {"Hips", "Left leg", "Right leg", "Eyes"}
            agent.refused("read_clip", "does not exist", clip=plan["clip"])
            agent.refused("read_clip", "not the current one", clip=plan["clip"], plan=plan["plan"] + 1)
            clip = agent.call("read_clip", clip=plan["clip"], plan=plan["plan"])
            assert values(clip, left, "rotation") == {0: 30, 12: -20, 24: 30}
            assert values(clip, right, "rotation") == {0: -20, 12: 30, 24: -20}
            assert values(clip, hips, "move_y") == {0: 0, 3: -4, 12: 0, 15: -4, 24: 0}
            assert values(clip, eyes, "image") == {0: "open", 6: "closed"}
            assert next(track for track in clip["tracks"] if track["part"] == eyes)["keys"][0][2] == "stepped"
            poses = agent.call("read_poses", clip=plan["clip"], plan=plan["plan"], frames=[0, 12, 24], parts=[left])
            ends = [pose["bones"][0]["end"] for pose in poses["poses"]]
            assert near(ends[0][0], -10 + 50 * math.cos(math.radians(30))) and near(ends[0][1], 25)
            assert near(ends[1][1], -50 * math.sin(math.radians(20))) and ends[0] == ends[2]
            # A bone moves along its parent, here upwards.
            plan = agent.call("preview_animation", new_clip=walk, steps=[{"keys": [key(arm, "move_x", 0, 5)]}])
            [pose] = agent.call("read_poses", plan=plan["plan"], frames=[0], parts=[arm])["poses"]
            assert agent.call("read_clip", plan=plan["plan"]) == agent.call("read_clip", clip=plan["clip"], plan=plan["plan"])
            agent.refused("read_clip", "Give the identity of a clip", clip="Walk", plan=plan["plan"])
            agent.refused("read_poses", "does not exist", frames=[0])
            assert agent.call("submit_analysis", **analysis(hero, "Up"))["accepted"]
            assert near(pose["bones"][0]["start"][0], 0) and near(pose["bones"][0]["start"][1], 5)
            agent.refused("apply_plan", "permission", plan=plan["plan"])
        assert project.read_bytes() == untouched

        # Mirrored keys turn the other way.
        with Session(executable, project) as agent:
            agent.call("read_rig", rig=hero)
            agent.call("submit_analysis", **analysis(hero, "Walk"))
            plan = agent.call("preview_animation", new_clip=walk, steps=[
                {"keys": [key(left, "rotation", 0, 30), key(hips, "rotation", 0, 5)]},
                {"copy": {"from": 0, "to": 12, "sides": "mirrored"}}])
            clip = agent.call("read_clip", clip=plan["clip"], plan=plan["plan"])
            assert values(clip, right, "rotation") == {12: -30} and values(clip, hips, "rotation") == {0: 5, 12: -5}

        # Apply writes the reviewed plan once, as one step.
        with Session(executable, project, "--allow-apply") as agent:
            agent.call("read_rig", rig=hero)
            agent.call("submit_analysis", **analysis(hero, "Walk"))
            plan = agent.call("preview_animation", new_clip=walk, steps=steps)
            applied = agent.call("apply_plan", plan=plan["plan"])
            assert applied["revision"] == receipt["revision"] + 1
            agent.refused("apply_plan", "current preview plan", plan=plan["plan"])
            [clip] = [item["id"] for item in agent.call("read_rig", rig=hero)["clips"]]
            assert applied["created"] == [clip]
            saved = project.read_bytes()
            before = agent.call("read_clip", clip=clip)

            # Editing keeps every key that the proposal does not name.
            plan = agent.call("preview_animation", clip=clip, steps=[{
                "keys": [key(left, "rotation", 0, 25, curve="linear"), key(left, "rotation", 6, 0)],
                "remove": [{"part": hips, "channel": "move_y", "frame": 3}]}])
            assert plan["keys"] == {"added": 1, "changed": 1, "removed": 1, "parts": ["Hips", "Left leg"]}
            after = agent.call("read_clip", clip=clip, plan=plan["plan"])
            assert values(after, left, "rotation") == {0: 25, 6: 0, 12: -20, 24: 30}
            assert values(after, hips, "move_y") == {0: 0, 12: 0, 15: -4, 24: 0}
            assert values(after, right, "rotation") == values(before, right, "rotation")
            assert agent.call("read_clip", clip=clip, parts=[right])["tracks"][0]["part"] == right
            assert project.read_bytes() == saved

            def bad(reason, *steps, **arguments):
                agent.refused("preview_animation", reason, **({"clip": clip, "steps": list(steps)} | arguments))

            bad("no steps")
            bad("changes nothing", {"copy": {"from": 0, "to": 0}})
            bad("no channel", {"keys": [key(left, "target_x", 0, 1)]})
            bad("no channel", {"keys": [key(left, "wings", 0, 1)]})
            bad("ends on frame 24", {"keys": [key(left, "rotation", 25, 1)]})
            bad("whole frames", {"keys": [key(left, "rotation", 0.5, 1)]})
            bad("out of range", {"keys": [key(left, "rotation", -1, 1)]})
            bad("Expected a number", {"keys": [key(left, "rotation", 0, "a lot")]})
            bad("Expected text", {"keys": [key(eyes, "image", 0, 1)]})
            bad("Unknown field", {"keys": [key(left, "rotation", 0, 1, easing="in")]})
            bad("Unknown field", {"script": "print()"})
            bad("smooth, linear or stepped", {"keys": [key(left, "rotation", 0, 1, curve="bouncy")]})
            bad("share a frame", {"keys": [key(left, "rotation", 0, 1), key(left, "rotation", 0, 2)]})
            bad("Step 2: There is no key to remove", {"keys": [key(left, "rotation", 0, 1)]},
                {"remove": [{"part": left, "channel": "rotation", "frame": 7}]})
            bad("do not fit", {"copy": {"from": 0, "until": 24, "to": 12}})
            bad("no keys to copy", {"copy": {"from": 7, "to": 12}})
            bad(f'"{prop}" does not belong', {"keys": [key(prop, "rotation", 0, 1)]})
            bad("does not exist", {"keys": []}, clip=left)
            bad("Name a clip", new_clip=walk)
            agent.refused("preview_animation", "rig does not exist", new_clip=walk | {"rig": left})
            agent.refused("preview_animation", "100000 frames", new_clip=walk | {"frames": 0})
            agent.refused("read_poses", "bones and mesh images only", clip=clip, frames=[0], parts=[eyes])
            agent.refused("read_poses", "1 to 120 frames", clip=clip, frames=[0] * 121)
            assert project.read_bytes() == saved
        # Another session has to study the clip again.
        with Session(executable, project) as agent:
            change = [{"keys": [key(left, "rotation", 0, 1)]}]
            agent.call("read_rig", rig=hero)
            agent.call("submit_analysis", **analysis(hero, "Walk"))
            agent.refused("preview_animation", "Analyze this clip first", clip=clip, steps=change)
            agent.call("submit_analysis", **analysis(hero, clip))
            plan = agent.call("preview_animation", clip=clip, steps=change)
            agent.refused("preview_animation", "no steps", clip=clip, steps=[])
            # A refused proposal also withdraws the one before it.
            agent.refused("read_clip", "not the current one", clip=clip, plan=plan["plan"])
            assert project.read_bytes() == saved
        print("Agent sets up a warp and keys it.")
        print("Agent reads a rig, proposes a walk, checks its poses and applies it once")


if __name__ == "__main__":
    run()
