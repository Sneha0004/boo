"""Draw the app icon from the idle sprite. Usage: python3 tools/make_icon.py (needs Pillow)"""
import subprocess
import tempfile
from pathlib import Path
from PIL import Image, ImageDraw

RES = Path(__file__).resolve().parent.parent / "Resources"
strip = Image.open(RES / "idle.png")
body, shadow = strip.crop((0, 0, 56, 64)), strip.crop((0, 64, 56, 128))

icon = Image.new("RGBA", (1024, 1024))
ImageDraw.Draw(icon).rounded_rectangle((100, 100, 924, 924), 185, fill=(92, 80, 150, 255))
for layer in (shadow, body):
    big = layer.resize((56 * 13, 64 * 13), Image.NEAREST)
    icon.alpha_composite(big, (512 - 28 * 13, 512 - 35 * 13))

with tempfile.TemporaryDirectory() as tmp:
    iconset = Path(tmp) / "Boo.iconset"
    iconset.mkdir()
    for size in (16, 32, 128, 256, 512):
        for k in (1, 2):
            name = f"icon_{size}x{size}{'@2x' if k == 2 else ''}.png"
            icon.resize((size * k, size * k), Image.LANCZOS).save(iconset / name)
    subprocess.run(["iconutil", "-c", "icns", iconset, "-o", RES / "Boo.icns"], check=True)
