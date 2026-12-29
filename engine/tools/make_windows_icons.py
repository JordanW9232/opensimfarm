#!/usr/bin/env python3
"""Makes the Windows edition's build-mode icons from the DOS edition's (requires Pillow).

    python engine/tools/make_windows_icons.py

Every <tool>_<mode>.png in engine/images/dos/build-modes is written to engine/images/windows/build-modes under the same
name: the same picture in the Windows edition's colors, on its flat icon face instead of the DOS bevel. Run it after
changing a DOS icon.
A color without an entry below becomes the nearest standard Windows color, and is reported.
"""
import sys
from pathlib import Path

from PIL import Image

SIZE = 24
INSIDE = range(3, 22)  # the picture; the bevel around it becomes the flat face
FACE = (195, 195, 195)
OLIVE, GRAY, DARK_OLIVE = (128, 128, 0), (130, 130, 130), (72, 72, 0)
LEAF = (91, 180, 68)
BROWN, PAVED_CORNER = (130, 65, 4), (104, 65, 28)
ROAD_EDGE = {BROWN, (92, 59, 29), (104, 65, 28)}

COLORS = {
    (146, 113, 56): OLIVE,  # the ground
    (160, 126, 68): (158, 158, 44),  # a dirt road: lighter than the ground, so that it stands out
    (122, 82, 39): GRAY,  # its specks
    (92, 59, 29): GRAY,  # its edges
    (104, 65, 28): GRAY,  # (a paved road's corners stay dark: PAVED_CORNER)
    (10, 5, 1): (0, 0, 0),
    (5, 3, 157): (0, 0, 130),  # water
    (0, 0, 235): (0, 0, 255),
    (4, 42, 35): (0, 0, 0),  # trees
    (18, 137, 90): (0, 130, 0),
}
STANDARD = [(0, 0, 0), (130, 0, 0), (0, 130, 0), OLIVE, (0, 0, 130), (130, 0, 130), (0, 130, 130), GRAY, FACE,
            (255, 0, 0), (0, 255, 0), (255, 255, 0), (0, 0, 255), (255, 0, 255), (0, 255, 255), (255, 255, 255)]


def convert(source, unknown):
    dos = Image.open(source).convert("RGB")
    if dos.size != (SIZE, SIZE):
        sys.exit(f"{source} must be {SIZE} x {SIZE} pixels")
    px = dos.load()
    icon = Image.new("RGB", (SIZE, SIZE), FACE)
    out = icon.load()
    paved = source.name.startswith("paved-road")
    for y in INSIDE:
        for x in INSIDE:
            color = px[x, y]
            if color == BROWN:
                # a speck or a dirt road's edge; or a paved road's edge line, which touches more of the edge and has the
                # road (gray, or its black side) right beside it
                near = [px[x + a, y + b] for a in (-1, 0, 1) for b in (-1, 0, 1) if a or b]
                beside = [px[x - 1, y], px[x + 1, y], px[x, y - 1], px[x, y + 1]]
                edge = paved and any(c in ROAD_EDGE for c in near) and any(c in (GRAY, (0, 0, 0)) for c in beside)
                out[x, y] = OLIVE if edge else GRAY
            elif paved and color == PAVED_CORNER:
                out[x, y] = DARK_OLIVE
            elif color == LEAF:
                out[x, y] = (0, 255, 0) if (x + y) % 2 else (0, 130, 0)  # dappled, as the edition's own tree
            elif color in COLORS:
                out[x, y] = COLORS[color]
            elif color in STANDARD or max(color) == min(color):
                out[x, y] = color  # grays, black and white stay
            else:
                out[x, y] = min(STANDARD, key=lambda c: sum((c[k] - color[k]) ** 2 for k in range(3)))
                unknown.setdefault(color, (out[x, y], set()))[1].add(source.name)
    return icon


def main():
    images = Path(__file__).resolve().parent.parent / "images"
    target = images / "windows" / "build-modes"
    target.mkdir(parents=True, exist_ok=True)
    unknown, changed = {}, 0
    sources = sorted((images / "dos" / "build-modes").glob("*_*.png"))
    for source in sources:
        icon, path = convert(source, unknown), target / source.name
        if path.exists() and Image.open(path).convert("RGB").tobytes() == icon.tobytes():
            continue
        icon.save(path, optimize=True)
        changed += 1
        print(f"wrote {path.name}")
    print(f"{len(sources)} icons, {changed} changed")
    for color, (used, names) in sorted(unknown.items()):
        print(f"no Windows color chosen for {color}: used {used} in {', '.join(sorted(names))}")


if __name__ == "__main__":
    main()
