#!/usr/bin/env python3
"""The pictures of the headset's loading screen (src/app/loading_screen.h): the logo's lockup and the spinner.

The lockup is design/logo/open-ac-lockup-night.svg, its words in the game's own copy of the font (assets/fonts), rasterized
by ImageMagick with librsvg and trimmed. The spinner is drawn here: a ring from its head clockwise of a gap, its tail
fading away behind it; the app turns it clockwise.

  tools/loading-art.py               writes assets/loading/logo.png and spinner.png
"""
import math
import os
import pathlib
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
LOCKUP = ROOT / "design/logo/open-ac-lockup-night.svg"
OUT = ROOT / "assets/loading"
LOGO_WIDTH = 1280  # pixels, before the trim: about 1.4 a pixel of a Quest 3's display as wide as it is shown
RING = 224         # pixels a side
COLOR = (0xA9, 0xC5, 0xFF)


def font_env(folder):
    conf = pathlib.Path(folder) / "fonts.conf"
    conf.write_text(f'<?xml version="1.0"?><!DOCTYPE fontconfig SYSTEM "fonts.dtd"><fontconfig><dir>{ROOT / "assets/fonts"}</dir>'
                    f'<cachedir>{folder}</cachedir></fontconfig>')
    return dict(os.environ, FONTCONFIG_FILE=str(conf))


def logo(out):
    svg = re.sub(r"<style>.*?</style>", "", LOCKUP.read_text(), flags=re.S)
    svg = svg.replace("'Archivo OA', Archivo, sans-serif", "Archivo HUD")
    w, h = map(float, re.search(r'viewBox="0 0 ([\d.]+) ([\d.]+)"', svg).groups())
    svg = svg.replace("<svg ", f'<svg width="{LOGO_WIDTH}" height="{round(LOGO_WIDTH * h / w)}" ', 1)
    with tempfile.TemporaryDirectory() as tmp:
        name = pathlib.Path(tmp) / "logo.svg"
        name.write_text(svg)
        subprocess.run(["magick", "-background", "none", str(name), "-depth", "8", "-trim", "-bordercolor", "none", "-border", "4", "+repage", "-strip",
                        f"PNG32:{out}"], check=True, env=font_env(tmp))


def spinner(out):
    half = RING / 2
    stroke = 0.105 * (RING - 8)
    radius = (RING - 8 - stroke) / 2  # of the stroke's middle
    gap = math.radians(34)            # between the head's middle and the tail's end
    px = bytearray()
    for y in range(RING):
        for x in range(RING):
            dx, dy = x + 0.5 - half, half - y - 0.5
            behind = math.atan2(-dx, dy) % (2 * math.pi)  # from the head (12 o'clock) back along the tail
            reach = 2 * math.pi - gap
            d = abs(math.hypot(dx, dy) - radius) - stroke / 2
            if behind > reach:  # the head's round end
                d = math.hypot(dx, dy - radius) - stroke / 2
                behind = 0.0
            cover = min(max(0.5 - d, 0.0), 1.0)
            px += bytes((*COLOR, round(255 * cover * (1 - behind / reach) ** 1.3)))
    subprocess.run(["magick", "-size", f"{RING}x{RING}", "-depth", "8", "rgba:-", "-strip", f"PNG32:{out}"], input=bytes(px), check=True)


def main():
    if subprocess.run(["magick", "-version"], capture_output=True).returncode != 0:
        sys.exit("ImageMagick (magick, with librsvg) is needed")
    OUT.mkdir(exist_ok=True)
    for name, make in (("logo.png", logo), ("spinner.png", spinner)):
        make(OUT / name)
        print("written", (OUT / name).relative_to(ROOT))


if __name__ == "__main__":
    main()
