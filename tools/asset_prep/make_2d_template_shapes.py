#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""Draw the plain shapes the 2D game templates start with (3D_E-1575).

Nothing is downloaded, so the pictures carry no third-party licence. Needs
Pillow:

    python3 tools/asset_prep/make_2d_template_shapes.py

Writes assets/textures/template_2d/shapes.png and shapes.json, a TexturePacker
atlas. Every run gives the same picture. At the templates' 100 pixels per unit
each shape has the size of the collider it stands for.
"""
import json
import pathlib

from PIL import Image, ImageDraw

OUT_DIR = pathlib.Path(__file__).resolve().parents[2] / "assets/textures/template_2d"
SIZE = (512, 256)
SMOOTH = 4  # shapes are drawn this much larger, then reduced, for soft edges

# Frame name: (x, y, width, height). The gaps hold each frame's border.
FRAMES = {
    "player": (16, 16, 80, 180),
    "platform": (128, 16, 300, 50),
    "ground": (128, 98, 100, 100),
    "ship": (260, 98, 100, 100),
    "star_small": (392, 98, 32, 32),
    "star_large": (392, 162, 32, 32),
    "space": (456, 98, 32, 32),
}
BORDER = 8  # edge pixels repeated around a frame, so filtering blends in no neighbour

BLUE = (64, 140, 230)
DARK = (28, 44, 70)
GREEN = (96, 176, 88)
EARTH = (122, 90, 62)
ORANGE = (240, 150, 50)
WHITE = (255, 255, 255)
NIGHT = (14, 18, 40)


def shape(size, fill, draw_on):
    """One frame: what draw_on(draw, scale) draws, on a clear ground of the
    same colour, so a soft edge shows no other colour through."""
    big = Image.new("RGBA", (size[0] * SMOOTH, size[1] * SMOOTH), fill + (0,))
    draw_on(ImageDraw.Draw(big), SMOOTH)
    return big.resize(size, Image.Resampling.LANCZOS)


def player(d, s):
    d.rounded_rectangle((0, 0, 80 * s - 1, 180 * s - 1), 40 * s, fill=BLUE + (255,))
    d.ellipse((44 * s, 30 * s, 62 * s, 48 * s), fill=DARK + (255,))  # the eye: he faces right


def platform(d, s):
    d.rectangle((0, 0, 300 * s, 50 * s), fill=EARTH + (255,))
    d.rectangle((0, 0, 300 * s, 14 * s), fill=GREEN + (255,))


def ground(d, s):
    d.rectangle((0, 0, 100 * s, 100 * s), fill=EARTH + (255,))
    d.rectangle((0, 0, 100 * s, 20 * s), fill=GREEN + (255,))


def ship(d, s):
    points = [(50, 4), (94, 92), (50, 74), (6, 92)]
    d.polygon([(x * s, y * s) for x, y in points], fill=ORANGE + (255,))
    d.ellipse((41 * s, 38 * s, 59 * s, 62 * s), fill=DARK + (255,))


def space(d, s):
    d.rectangle((0, 0, 32 * s, 32 * s), fill=NIGHT + (255,))


def star(radius):
    def draw_on(d, s):
        d.ellipse(((16 - radius) * s, (16 - radius) * s, (16 + radius) * s, (16 + radius) * s),
                  fill=WHITE + (255,))
    return draw_on


DRAW = {
    "player": (BLUE, player),
    "platform": (EARTH, platform),
    "ground": (EARTH, ground),
    "ship": (ORANGE, ship),
    "star_small": (WHITE, star(2)),
    "star_large": (WHITE, star(4)),
    "space": (NIGHT, space),
}


def paste_with_border(sheet, frame, x, y):
    """Puts a frame at (x, y) with its edge pixels repeated around it."""
    w, h = frame.size
    out = Image.new("RGBA", (w + 2 * BORDER, h + 2 * BORDER))
    for oy in range(h + 2 * BORDER):
        for ox in range(w + 2 * BORDER):
            px = min(max(ox - BORDER, 0), w - 1)
            py = min(max(oy - BORDER, 0), h - 1)
            out.putpixel((ox, oy), frame.getpixel((px, py)))
    sheet.paste(out, (x - BORDER, y - BORDER))


def main():
    sheet = Image.new("RGBA", SIZE)
    entries = []
    for name, (x, y, w, h) in FRAMES.items():
        fill, draw_on = DRAW[name]
        paste_with_border(sheet, shape((w, h), fill, draw_on), x, y)
        entries.append({"filename": name, "frame": {"x": x, "y": y, "w": w, "h": h},
                        "sourceSize": {"w": w, "h": h}})
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    sheet.save(OUT_DIR / "shapes.png", optimize=True)
    atlas = {"frames": entries,
             "meta": {"image": "shapes.png", "size": {"w": SIZE[0], "h": SIZE[1]}}}
    (OUT_DIR / "shapes.json").write_text(json.dumps(atlas, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
