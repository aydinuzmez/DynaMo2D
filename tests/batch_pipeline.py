"""Exercise the desktop build's windowless batch CLI with an independent fixture."""
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import wave
import zipfile
import zlib

editor, ffmpeg = sys.argv[1:3]


def png(width, height, rgba):
    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data +
                struct.pack(">I", zlib.crc32(kind + data)))
    header = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    rows = b"".join(b"\0" + rgba * width for _ in range(height))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b"")


def identity(number):
    return f"0000000000000001{number:016x}"


def record(number, name, kind, parent=None, asset=None, **fields):
    return {"id": identity(number), "name": name, "parent": identity(parent) if parent else None,
            "asset": identity(asset) if asset else None, "transform": [1, 0, 0, 1, 0, 0],
            "rig": {"kind": kind, **fields}}


def run(root, manifest, name, code="complete", status=0, encoder=False):
    settings = root / "settings.json"
    settings.write_text(json.dumps({"version": 1, **manifest}), encoding="utf-8")
    output = root / name
    result = subprocess.run([editor, "--batch", str(settings), str(output)] +
                            ([ffmpeg] if encoder else []), capture_output=True, text=True, timeout=90)
    assert result.returncode == status, (result.returncode, result.stdout, result.stderr)
    diagnostics = result.stdout if status == 0 else result.stderr
    messages = [json.loads(line) for line in diagnostics.splitlines() if line.startswith('{"code":')]
    assert len(messages) == 1 and messages[0]["code"] == code and messages[0]["ok"] == (status == 0), diagnostics
    return output


def pixels(file, width, height):
    raw = subprocess.check_output([ffmpeg, "-loglevel", "error", "-i", str(file), "-frames:v", "1",
                                   "-f", "rawvideo", "-pix_fmt", "rgba", "-"])
    assert len(raw) == width * height * 4
    return [tuple(raw[i:i+4]) for i in range(0, len(raw), 4)]


with tempfile.TemporaryDirectory(prefix="dynamo-batch-") as work:
    root = Path(work)
    artwork = bytes.fromhex(
        "38425053000100000000000000030000000400000006000800030000000000000000000000ae000000a60002000000010000000300000002000000040004000000000003000100000003000200000003ffff000000033842494d6e6f726dff0000000000000c000000000000000003496e6b000000020000000100000003000000020004000000000003000100000003000200000003ffff000000033842494d6e6f726dff0002000000000c000000000000000003496e6b0000c800001400002800008000000500006e00001e0000ff000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
    )
    (root / "layers.psd").write_bytes(artwork)
    imported = run(root, {"importPSD": ["layers.psd", "layers.psd"], "atlas": {"size": 64}}, "import")
    reopened = json.loads((imported / "imported.dynamo").read_text())
    assert sum(obj["rig"]["kind"] == "skeleton" for obj in reopened["objects"]) == 2
    assert len(reopened["assets"]) == 4
    assert all((imported / asset["path"]).read_bytes().startswith(b"\x89PNG") for asset in reopened["assets"])
    assert len(json.loads((imported / "atlas/atlas.json").read_text())["regions"]) == 4
    failed = run(root, {"importPSD": ["layers.psd", "missing.psd"]}, "rejected", "import", 1)
    assert not failed.exists()
    assert not list(root.glob(".dynamo-batch-*"))

    texture = root / "sprite.png"
    texture.write_bytes(png(2, 2, bytes((255, 0, 0, 255))))
    scene = {
        "format": "foundation-project", "version": 6, "document": identity(100), "revision": 1,
        "issued_scopes": ["0000000000000001"], "metadata": {"fields": {}, "name": "Batch"},
        "settings": {}, "assets": [{"id": identity(5), "path": texture.name, "metadata": {}}],
        "objects": [
            record(1, "Rig", "skeleton"),
            record(2, "Bone", "bone", 1, length=10, inheritance=0, visible=True, display_rgb=16777215),
            record(3, "Slot", "slot", 2, order=0, key="Sprite", visible=True, tint=[1, 1, 1, 1], blend=0),
            record(4, "Sprite", "region", 3, 5, dimensions=[2, 2], pivot=[.5, .5], uv=[0, 0, 1, 1], tint=[1, 1, 1, 1], visible=True),
            record(6, "Skin", "skin", 1, fallback=True, entries=[{"slot": identity(3), "key": "Sprite", "region": identity(4)}]),
            record(7, "Motion", "animation", rig=identity(1), duration=4800, fps=24, loop=None, events=[],
                   tracks=[{"target": identity(2), "channel": 0, "keys": [
                       {"id": 1, "time": 0, "value": -1, "interpolation": 1, "handles": [0, 0, 1, 1]},
                       {"id": 2, "time": 4800, "value": 1, "interpolation": 1, "handles": [0, 0, 1, 1]}]}]),
        ],
    }
    source = root / "source.dynamo"
    source.write_text(json.dumps(scene), encoding="utf-8")
    before = source.read_bytes(), texture.read_bytes()
    media = {"clip": identity(7), "width": 64, "height": 32, "zoom": 4, "first": 0, "last": 1, "fps": 10}
    batch = {"project": source.name, "atlas": {"size": 64, "padding": 0}, "runtime": {}, "media": media}
    first = run(root, batch, "first")
    second = run(root, batch, "second")
    for name in ("runtime.json", "runtime.bytes", "atlas/atlas.json", "atlas/page-1.png",
                 "frames/frame-000000.png", "frames/frame-000001.png"):
        assert (first / name).read_bytes() == (second / name).read_bytes(), name
    runtime = json.loads((first / "runtime.json").read_text())
    atlas = json.loads((first / runtime["atlas"]).read_text())
    assert runtime["rig"] == identity(1) and runtime["version"] == 1
    assert runtime["assets"][0]["id"] == "".join(word.zfill(16) for word in atlas["regions"][0]["asset"].split(":"))
    assert (first / "runtime.bytes").read_bytes().startswith(b"DYNRT1\n")
    for index, center in enumerate((28, 36)):
        rgba = pixels(first / "frames" / f"frame-{index:06}.png", 64, 32)
        red = {i for i, px in enumerate(rgba) if px == (255, 0, 0, 255)}
        expected = {y * 64 + x for y in range(12, 20) for x in range(center - 4, center + 4)}
        assert red == expected, (index, len(red), sorted(red ^ expected), sorted(set(rgba)))
        assert rgba[0] == (0, 0, 0, 0)
    ora = run(root, {"project": source.name, "media": {**media, "format": "ora", "last": 0}}, "ora")
    with zipfile.ZipFile(ora / "frame.ora") as package:
        assert package.read("mimetype") == b"image/openraster"
        assert b"Sprite" in package.read("stack.xml")
    for format_name, filename, magic in (("apng", "animation.png", b"\x89PNG"), ("webm", "animation.webm", b"\x1aE\xdf\xa3")):
        encoded = run(root, {"project": source.name, "media": {**media, "format": format_name}},
                      format_name, encoder=True)
        assert (encoded / filename).read_bytes().startswith(magic)
        rgba = pixels(encoded / filename, 64, 32)
        assert sum(r > 150 and g < 80 and b < 80 for r, g, b, _ in rgba) >= 40
    with wave.open(str(root / "reference.wav"), "wb") as pcm:
        pcm.setparams((1, 2, 48000, 0, "NONE", "not compressed"))
        pcm.writeframes(struct.pack("<h", 4096) * 48000)
    scene["assets"].append({"id": identity(8), "path": "reference.wav", "metadata": {}})
    scene["objects"][-1]["asset"] = identity(8)
    (root / "audio.dynamo").write_text(json.dumps(scene), encoding="utf-8")
    with_audio = run(root, {"project": "audio.dynamo", "media": {**media, "format": "webm"}},
                     "audio", encoder=True)
    decoded = subprocess.check_output([ffmpeg, "-loglevel", "error", "-i",
        str(with_audio / "animation.webm"), "-map", "0:a:0", "-f", "s16le", "-"])
    assert len(decoded) >= 16000 and max(abs(sample) for (sample,) in struct.iter_unpack("<h", decoded)) > 1000
    assert not run(root, {"project": source.name, "runtime": {}}, "unbound", "runtime", 1).exists()
    assert not run(root, {"project": source.name, "atlas": {}, "media": {**media, "last": 2}},
                   "late", "media", 1).exists()
    run(root, batch, "first", "output", 2)
    run(root, {"project": source.name, "media": {"zoom": -1}}, "invalid", "settings", 2)
    assert not list(root.glob(".dynamo-batch-*"))
    assert (source.read_bytes(), texture.read_bytes()) == before
    print("PRO-068 batch import, atlas, runtime, four media modes and atomic rejection verified")
