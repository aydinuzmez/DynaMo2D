#!/usr/bin/env python3
"""Generate desktop and web icons from the approved, unmodified source PNG."""

from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory

from PIL import Image, ImageDraw


ROOT = Path(__file__).resolve().parents[1] / "assets" / "branding"
ICON_SIZE = 1024
CORNER_RADIUS = 224
ICO_SIZES = (16, 24, 32, 48, 64, 128, 256)


def main():
    iconutil = shutil.which("iconutil")
    if iconutil is None:
        raise SystemExit("Run on macOS to build the Apple ICNS using iconutil.")
    desktop = ROOT / "desktop"
    web = ROOT / "web"
    desktop.mkdir(exist_ok=True)
    web.mkdir(exist_ok=True)

    with Image.open(ROOT / "dynamo-logo.png") as source:
        if source.width != source.height:
            raise SystemExit("The approved source must be square.")
        master = source.convert("RGB").resize((ICON_SIZE, ICON_SIZE), Image.Resampling.LANCZOS)
    supersampling = 4
    dimension = ICON_SIZE * supersampling
    mask = Image.new("L", (dimension, dimension))
    ImageDraw.Draw(mask).rounded_rectangle(
        (0, 0, dimension - 1, dimension - 1), CORNER_RADIUS * supersampling, fill=255
    )
    master.putalpha(mask.resize(master.size, Image.Resampling.LANCZOS))
    master.save(desktop / "dynamo-1024.png", optimize=True)
    master.save(desktop / "dynamo.ico", sizes=[(size, size) for size in ICO_SIZES])
    master.save(web / "favicon.ico", sizes=[(size, size) for size in (16, 32, 48)])
    for size in (64, 256, 512):
        image = master.resize((size, size), Image.Resampling.LANCZOS)
        image.save(web / f"dynamo-{size}.png", optimize=True)
        image.save(web / f"dynamo-{size}.webp", lossless=True, method=6)

    with TemporaryDirectory() as staging:
        iconset = Path(staging) / "DynaMo.iconset"
        iconset.mkdir()
        for base_size in (16, 32, 128, 256, 512):
            for scale, suffix in ((1, ""), (2, "@2x")):
                size = base_size * scale
                master.resize((size, size), Image.Resampling.LANCZOS).save(
                    iconset / f"icon_{base_size}x{base_size}{suffix}.png", optimize=True
                )
        subprocess.run([iconutil, "-c", "icns", "-o", desktop / "DynaMo.icns", iconset], check=True)


if __name__ == "__main__":
    main()
