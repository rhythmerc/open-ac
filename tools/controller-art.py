#!/usr/bin/env python3
"""The pictures of the headset's controllers: the pause screen's Controls page and the hints beside the wheel.

Drawn from Meta's Touch Plus line art (design/controllers/touch-plus.svg, Meta Quest Hardware Art; its terms in
design/controllers/meta-lineart-terms.txt: used only to show the product's controls), restyled in open-ac's night
colors: lines #EEF1F6, the parts to use lit #7FA4FF, the Meta button's mark left out. Rasterized by ImageMagick with
librsvg; the hints' words in the game's own fonts (assets/fonts).

  tools/controller-art.py            writes assets/pause/controls-*.png and assets/hints/*.png

The Controls page's picture is its leader lines and dots too: the words beside them are the page's (assets/pause/
pause.rml), at the places below (LEFT, RIGHT, TOP), in a box of 698 x 400 dp drawn at twice that.
The hints are drawn at HINT_SCALE pixels a unit (src/app/headset.cpp sizes them in the car: 3.8 pixels a mm).
"""
import math
import os
import pathlib
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
ART = ROOT / "design/controllers/touch-plus.svg"
INK, LIT, SHADOW = "#EEF1F6", "#7FA4FF", "#000000"

# Paths of the art (in its order) that are each part; the button glyphs; the Meta button's mark (left out).
PARTS = {"left_trigger": [5], "left_grip": [1, 2], "right_trigger": [27], "right_grip": [23, 24], "right_ab": [17, 18]}
GLYPHS = set(range(30, 42))
META_MARK = 30


def art_paths():
    return re.findall(r"<path [^>]*/>", ART.read_text())


def side_of(path):
    """"left" or "right": which controller a path draws (the art's x = 400 is between them)."""
    m = re.search(r'transform="matrix\(([^)]*)\)"', path)
    a, b, c, d, e, f = map(float, m.group(1).split(",")) if m else (1, 0, 0, 1, 0, 0)
    n = list(map(float, re.findall(r"-?\d+\.?\d*", re.search(r' d="([^"]*)"', path).group(1))))
    xs = [a * x + c * y + e for x, y in zip(n[0::2], n[1::2])]
    return "left" if (min(xs) + max(xs)) / 2 < 400 else "right"


def styled(lit, line, glyph, side=None):
    """The art's paths restyled (only one controller's, with `side`): `lit` parts filled, the rest lines `line` wide (the
    button glyphs `glyph`)."""
    lit_paths = {i for p in lit for i in PARTS[p]}
    out = []
    for i, p in enumerate(art_paths()):
        if i == META_MARK or (side and side_of(p) != side):
            continue
        p = re.sub(r'\s(fill|stroke|stroke-width|stroke-opacity|fill-opacity|stroke-linecap|stroke-linejoin|stroke-miterlimit)="[^"]*"', "", p)
        if i in lit_paths:
            style = f'fill="{LIT}" fill-opacity="0.9" stroke="{LIT}" stroke-width="{line}" stroke-linejoin="round" stroke-linecap="round"'
        else:
            style = f'fill="none" stroke="{INK}" stroke-opacity="0.92" stroke-width="{glyph if i in GLYPHS else line}" stroke-linejoin="round" stroke-linecap="round"'
        out.append(p.replace("<path ", "<path " + style + " ", 1))
    return "".join(out)


def shadow_filter(blur):
    # A dark halo under everything, so the lines read over a bright sky.
    return (f'<filter id="halo" x="-20%" y="-20%" width="140%" height="140%">'
            f'<feGaussianBlur in="SourceAlpha" stdDeviation="{blur}"/><feComponentTransfer><feFuncA type="linear" slope="0.75"/></feComponentTransfer>'
            f'<feMerge><feMergeNode/><feMergeNode in="SourceGraphic"/></feMerge></filter>')


def rasterize(svg, out, env=None):
    with tempfile.NamedTemporaryFile("w", suffix=".svg", delete=False) as f:
        f.write(svg)
        name = f.name
    try:
        subprocess.run(["magick", "-background", "none", name, "-depth", "8", f"PNG32:{out}"], check=True, env=env)
    finally:
        os.unlink(name)
    print("written", out.relative_to(ROOT))


# ---- The Controls page: both controllers, triggers and grips lit, with leader lines to the words.
BOX_W, BOX_H, PAGE_SCALE = 698, 400, 2
ART_X, ART_Y, ART_SCALE = 129, 46, 0.55  # the art's 800 x 563 in the box
# Each word: what it names (a point of the art), the y of its line in the box, and how far short of the point the line ends.
LEFT = [("Wipers", (219.4, 102.8), 70, 10), ("Headlamps", (262.8, 128.5), 112, 11), ("Pause", (161.5, 152.5), 154, 9),
        ("Handbrake", (202.8, 156.5), 196, 11), ("Steer", (219.8, 279.8), 250, 4)]
RIGHT_AUTOMATIC = [("Reverse", (541.0, 128.5), 112, 11), ("Steer", (584.0, 279.8), 250, 4)]
RIGHT_MANUAL = [("Upshift", (541.0, 128.5), 112, 11), ("Downshift", (601.0, 156.5), 160, 11), ("Steer", (584.0, 279.8), 250, 4)]
TOP = [("Brake", (360.6, 182.5), 338), ("Throttle", (443.1, 182.5), 360)]  # the word's line from (x, 22)
LEFT_END, RIGHT_END = 116, 582


def controls_page(right):
    def at(x, y):
        return ART_X + ART_SCALE * x, ART_Y + ART_SCALE * y

    lines = []

    def leader(x0, y0, px, py, gap):
        dx, dy = x0 - px, y0 - py
        d = math.hypot(dx, dy)
        ex, ey = px + dx / d * gap, py + dy / d * gap
        lines.append(f'<line x1="{x0}" y1="{y0}" x2="{ex:.1f}" y2="{ey:.1f}" stroke="#9BA6B8" stroke-width="1.2"/>'
                     f'<circle cx="{ex:.1f}" cy="{ey:.1f}" r="3" fill="{INK}"/>')

    for _, point, y, gap in LEFT:
        leader(LEFT_END, y, *at(*point), gap)
    for _, point, y, gap in right:
        leader(RIGHT_END, y, *at(*point), gap)
    for _, point, x in TOP:
        leader(x, 22, *at(*point), 4)
    art = styled(["left_trigger", "right_trigger", "left_grip", "right_grip"], 4.2, 2.6)
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{BOX_W * PAGE_SCALE}" height="{BOX_H * PAGE_SCALE}" viewBox="0 0 {BOX_W} {BOX_H}">'
            f'<g transform="translate({ART_X} {ART_Y}) scale({ART_SCALE})">{art}</g>{"".join(lines)}</svg>')


# ---- The hints: each controller alone (its grip or its trigger lit), and their words.
HINT_SCALE = 3  # pixels a unit of the hints' layout (src/app/headset.cpp sizes them in the car: 3.8 pixels a mm)
HALF = {"left": (20, 40, 375, 500), "right": (405, 40, 375, 500)}  # each controller's part of the art
CONTROLLER_UNITS = 120  # a controller picture's width, units
WORDS = {"steer": ("Hold grips and turn to steer", 26), "brake": ("Brake", 24), "throttle": ("Throttle", 24)}


def hint_controller(side, part):
    x, y, w, h = HALF[side]
    pw = CONTROLLER_UNITS * HINT_SCALE  # (styled: the part is f"{side}_{part}" of PARTS)
    ph = round(pw * h / w)
    pad = 12  # room for the halo, art units
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{round(pw * (w + 2 * pad) / w)}" height="{round(ph * (h + 2 * pad) / h)}" '
            f'viewBox="{x - pad} {y - pad} {w + 2 * pad} {h + 2 * pad}"><defs>{shadow_filter(5)}</defs>'
            f'<g filter="url(#halo)">{styled([f"{side}_{part}"], 10, 6, side)}</g></svg>')


def hint_words(text, size):
    s = size * HINT_SCALE
    width = round(len(text) * s * 0.62 + s)  # (wide enough; the picture is trimmed after)
    height = round(s * 1.6)
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" viewBox="0 0 {width} {height}"><defs>{shadow_filter(s * 0.12)}</defs>'
            f'<text x="{width / 2}" y="{height * 0.66}" text-anchor="middle" font-family="Archivo HUD" font-weight="600" font-size="{s}" '
            f'letter-spacing="{-0.2 * HINT_SCALE}" fill="{INK}" filter="url(#halo)">{text}</text></svg>')


def hint_shift_words(size):
    # Two lines, left-aligned: each button's letter lit, then what it does.
    s = size * HINT_SCALE
    width, line = round(12 * s), s * 1.3
    height = round(line * 2 + s * 0.6)
    rows = "".join(f'<text x="{s * 0.4}" y="{s * 1.05 + i * line}" font-family="Archivo HUD" font-weight="600" font-size="{s}" '
                   f'letter-spacing="{-0.2 * HINT_SCALE}" fill="{INK}" filter="url(#halo)"><tspan fill="{LIT}">{key}</tspan>  {word}</text>'
                   for i, (key, word) in enumerate([("B", "Upshift"), ("A", "Downshift")]))
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" viewBox="0 0 {width} {height}">'
            f'<defs>{shadow_filter(s * 0.12)}</defs>{rows}</svg>')


def font_env():
    # fontconfig with the game's fonts first.
    conf = pathlib.Path(tempfile.mkdtemp()) / "fonts.conf"
    conf.write_text(f'<?xml version="1.0"?><!DOCTYPE fontconfig SYSTEM "fonts.dtd"><fontconfig><dir>{ROOT / "assets/fonts"}</dir>'
                    f'<include ignore_missing="yes">/etc/fonts/fonts.conf</include><cachedir>{conf.parent}</cachedir></fontconfig>')
    return dict(os.environ, FONTCONFIG_FILE=str(conf))


def trim(png):
    # Down to what is drawn, a few pixels around it (the halo's edge kept).
    subprocess.run(["magick", str(png), "-trim", "-bordercolor", "none", "-border", "6", "+repage", f"PNG32:{png}"], check=True)


def main():
    if subprocess.run(["magick", "-version"], capture_output=True).returncode != 0:
        sys.exit("ImageMagick (magick, with librsvg) is needed")
    rasterize(controls_page(RIGHT_AUTOMATIC), ROOT / "assets/pause/controls-automatic.png")
    rasterize(controls_page(RIGHT_MANUAL), ROOT / "assets/pause/controls-manual.png")
    for side in ("left", "right"):
        for part in ("grip", "trigger"):
            rasterize(hint_controller(side, part), ROOT / f"assets/hints/{side}-{part}.png")
    rasterize(hint_controller("right", "ab"), ROOT / "assets/hints/right-shift.png")
    env = font_env()
    rasterize(hint_shift_words(22), ROOT / "assets/hints/shift.png", env)
    trim(ROOT / "assets/hints/shift.png")
    for name, (text, size) in WORDS.items():
        out = ROOT / f"assets/hints/{name}.png"
        rasterize(hint_words(text, size), out, env)
        trim(out)


if __name__ == "__main__":
    main()
