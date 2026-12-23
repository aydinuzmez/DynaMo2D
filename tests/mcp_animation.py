"""Animate a small rig through the MCP host, as a connected agent does."""
import json
import math
from pathlib import Path
import subprocess
import sys
import tempfile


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

    def refused(self, tool, reason, **arguments):
        result = self.request("tools/call", {"name": tool, "arguments": arguments})
        assert result["isError"] and reason in result["content"][0]["text"], result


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


def run():
    executable = sys.argv[1]
    with tempfile.TemporaryDirectory() as tmp:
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
            bad("does not belong", {"keys": [key(prop, "rotation", 0, 1)]})
            bad("does not exist", {"keys": []}, clip=left)
            bad("Name a clip", new_clip=walk)
            agent.refused("preview_animation", "rig does not exist", new_clip=walk | {"rig": left})
            agent.refused("preview_animation", "100000 frames", new_clip=walk | {"frames": 0})
            agent.refused("read_poses", "bones only", clip=clip, frames=[0], parts=[eyes])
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
        print("Agent reads a rig, proposes a walk, checks its poses and applies it once")


if __name__ == "__main__":
    run()
