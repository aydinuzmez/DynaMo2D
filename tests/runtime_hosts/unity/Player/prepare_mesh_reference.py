"""Stage Unity mesh packages and measurements from the native editor and CLI."""
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

headless, editor, destination = sys.argv[1:4]
fixture = Path(__file__).resolve().parent / "Mesh"
destination = Path(destination).resolve()
clip = "bf29d7e4632e16f00000000000000007"
rig = "bf29d7e4632e16f00000000000000001"
destination.mkdir(parents=True, exist_ok=False)
shutil.copyfile(fixture / "atlas.json", destination / "atlas.json")
shutil.copyfile(fixture / "sprite.png", destination / "page.png")

for encoding in ("json", "binary"):
    payload = subprocess.check_output(
        [headless, "export-runtime", str(fixture / "source.dynamo"), rig, encoding, "atlas.json"])
    (destination / f"rig-{encoding}.dynrt").write_bytes(payload)

with tempfile.TemporaryDirectory(prefix="dynamo-mesh-reference-") as scratch:
    work = Path(scratch)
    for name in ("source.dynamo", "sprite.png"):
        shutil.copyfile(fixture / name, work / name)
    settings = {"version": 1, "project": "source.dynamo", "media": {
        "clip": clip, "width": 64, "height": 32, "zoom": 8, "fps": 20, "last": 2}}
    (work / "settings.json").write_text(json.dumps(settings), encoding="utf-8")
    subprocess.run([editor, "--batch", str(work / "settings.json"), str(work / "result")], check=True, timeout=60)
    for i, tick in enumerate((0, 2400, 4800)):
        raw = subprocess.check_output([headless, "sample-animation", str(work / "source.dynamo"), clip, str(tick)])
        values = json.loads(raw)["meshes"][0]["vertices"]
        (destination / f"pose-{i}.txt").write_text(
            "\n".join(",".join(str(x) for x in vertex["position"]) for vertex in values), encoding="utf-8")
        shutil.copyfile(work / "result" / "frames" / f"frame-{i:06}.png",
                        destination / f"frame-{i}.png")
