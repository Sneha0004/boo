"""Turn art/*.gif (ghost on solid black) into transparent sprite strips.

Each Resources/<name>.png is a horizontal strip of 56x64 frames in two rows:
top row = the ghost, bottom row = its shadow.

Usage: python3 tools/make_sprites.py        (needs Pillow)
"""
from pathlib import Path
from PIL import Image, ImageSequence

ROOT = Path(__file__).resolve().parent.parent
NATIVE = 96                      # the GIFs are 96px art drawn at 2x
X0, Y0, W, H = 13, 6, 56, 64     # crop window around the ghost
BLACK = 40                       # anything darker is background / GIF noise
BRIGHTEN = 1.7                   # undo the "white ghost at ~55% on black" look
SHADOW = (20, 18, 34, 80)


def components(mask):
    seen, out = set(), []
    for start in mask:
        if start in seen:
            continue
        stack, comp = [start], []
        seen.add(start)
        while stack:
            x, y = stack.pop()
            comp.append((x, y))
            for dx in (-1, 0, 1):
                for dy in (-1, 0, 1):
                    n = (x + dx, y + dy)
                    if n in mask and n not in seen:
                        seen.add(n)
                        stack.append(n)
        out.append(comp)
    return sorted(out, key=len, reverse=True)


def is_touching_shadow(name, i, x, y):
    """Three sleep frames where the ghost sinks into its shadow, split by hand."""
    if name != "sleep":
        return False
    return (i in (3, 4) and y >= 60) or (i == 5 and y >= 61 and 32 <= x < 47)


def split(name, i, frame):
    px = frame.convert("RGB").resize((NATIVE, NATIVE), Image.NEAREST).load()
    mask = {(x, y) for x in range(NATIVE) for y in range(NATIVE) if max(px[x, y]) >= BLACK}
    shadow = {p for p in mask if is_touching_shadow(name, i, *p)}
    comps = components(mask - shadow)
    body = set(comps[0])
    for c in comps[1:]:
        if len(c) > 50 and min(y for _, y in c) >= 56:
            shadow |= set(c)
        elif all(24 <= x <= 58 and y < 60 for x, y in c):
            body |= set(c)       # twirl's little motion lines
    return px, body, shadow


for gif in sorted((ROOT / "art").glob("*.gif")):
    name = gif.stem
    frames = list(ImageSequence.Iterator(Image.open(gif)))
    strip = Image.new("RGBA", (W * len(frames), H * 2))
    distinct = []
    out = strip.load()
    for i, f in enumerate(ImageSequence.Iterator(Image.open(gif))):
        px, body, shadow = split(name, i, f)
        for layer, row in ((body, 0), (shadow, H)):
            for x, y in layer:
                assert 0 <= x - X0 < W and 0 <= y - Y0 < H, (name, i, x, y)
                rgb = tuple(min(255, int(v * BRIGHTEN)) for v in px[x, y])
                out[i * W + x - X0, row + y - Y0] = SHADOW if row else (*rgb, 255)
        if name != "idle":
            continue
        # GIF noise makes identical idle poses differ by a few pixels. Reuse the first one, so
        # the app can tell that nothing changed and skip the redraw.
        cell = strip.crop((i * W, 0, i * W + W, H * 2))
        for known in distinct:
            if sum(max(abs(a - b) for a, b in zip(p, q)) > 45 for p, q in zip(cell.getdata(), known.getdata())) <= 3:
                strip.paste(known, (i * W, 0))
                break
        else:
            distinct.append(cell)
    strip.save(ROOT / "Resources" / f"{name}.png")
    print(name, len(frames), "frames", f"({len(distinct)} distinct)" if distinct else "")
