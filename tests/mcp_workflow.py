"""Exercise the real stdio process using a disposable project."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def run():
    executable = sys.argv[1]
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        project = root / "project.dynamo"
        created = json.loads(subprocess.check_output([executable, "new", project]))
        edit = {"document": created["document"], "revision": created["revision"],
                "operations": [{"commands": [{"type": "create", "name": "Original"}]}]}
        receipt = json.loads(subprocess.check_output([executable, "edit", project], input=json.dumps(edit).encode()))
        object_id = receipt["operations"][0]["objects"][0]
        before = project.read_bytes()
        folder = root / ".dynamo-skills"
        folder.mkdir()
        manifest = folder / "custom.json"
        manifest.write_text(json.dumps({"name": "custom", "version": "1",
            "prompt": "Review object names.", "dependencies": {"technical": "1"},
            "script": f"submit([{{'type':'rename','id':'{object_id}','name':'From skill'}}])"}))

        def request(identifier, method, params=None):
            return {"jsonrpc": "2.0", "id": identifier, "method": method, "params": params or {}}

        def call(identifier, name, arguments=None):
            return request(identifier, "tools/call", {"name": name, "arguments": arguments or {}})

        def session(flags, calls):
            messages = [request(0, "initialize", {"protocolVersion": "2025-06-18"}),
                        {"jsonrpc": "2.0", "method": "notifications/initialized"}, *calls]
            output = subprocess.check_output([executable, "mcp", project, *flags],
                input="".join(json.dumps(msg) + "\n" for msg in messages).encode())
            responses = {item["id"]: item for item in map(json.loads, output.splitlines())}
            assert responses[0]["result"]["protocolVersion"] == "2025-06-18"
            return responses

        rename = {"commands": [{"type": "rename", "id": object_id, "name": "Updated"}]}
        result = session(["--project-skills"], [request(1, "prompts/list"), call(2, "preview_rename", rename),
            call(3, "apply_plan", {"plan": 1}), call(4, "preview_skill"),
            request(5, "resources/read", {"uri": "file:///outside"}), request(6, "resources/list")])
        assert len(result[1]["result"]["prompts"]) == 5
        assert not result[2]["result"]["isError"]
        assert result[3]["result"]["isError"] and result[4]["result"]["isError"]
        assert result[5]["error"]["code"] == -32602
        assert result[6]["result"]["resources"][0]["uri"] == "dynamo://project/snapshot"
        assert project.read_bytes() == before
        result = session(["--skill", manifest, "--allow-skill-script", "custom", "--allow-apply"],
            [call(1, "preview_skill"), call(2, "apply_plan", {"plan": 2}),
             call(3, "apply_plan", {"plan": 1}), call(4, "apply_plan", {"plan": 1})])
        assert not result[1]["result"]["isError"] and result[2]["result"]["isError"]
        assert not result[3]["result"]["isError"] and result[4]["result"]["isError"]
        updated = json.loads(project.read_bytes())
        assert updated["revision"] == receipt["revision"] + 1
        assert updated["objects"][0]["name"] == "From skill"
        # The shipped skills load together, describe themselves and arrive as text with lines.
        shipped = Path(__file__).resolve().parent.parent / "mcp" / "skills"
        names = sorted(path.stem for path in shipped.glob("*.json"))
        assert names == ["animation-analysis", "animation-principles", "walk-cycle"]
        flags = [flag for name in names for flag in ("--skill", shipped / f"{name}.json")]
        result = session(flags, [request(1, "prompts/list"),
                                 *(request(2 + i, "prompts/get", {"name": name}) for i, name in enumerate(names))])
        listed = {prompt["name"]: prompt["description"] for prompt in result[1]["result"]["prompts"]}
        for i, name in enumerate(names):
            text = result[2 + i]["result"]["messages"][0]["content"]["text"]
            assert text.startswith("# ") and text.count("\n") > 40 and listed[name].endswith("(version 1)")
        # A walk needs the principles.
        alone = subprocess.run([executable, "mcp", project, "--skill", shipped / "walk-cycle.json"],
                               input=b"", capture_output=True)
        assert alone.returncode == 2 and b"dependency" in alone.stderr
        print("MCP discovery, skill permissions, preview and one-shot Apply verified")


if __name__ == "__main__":
    run()
