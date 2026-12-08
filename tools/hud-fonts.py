#!/usr/bin/env python3
"""The HUD's and the launcher's fonts (assets/fonts): static instances cut from the design's variable fonts.

RmlUi sets neither a font's variation axes (Archivo's width) nor its OpenType features (tabular figures), so the HUD
draws from instances with both fixed: Archivo at width 125 (at 110 for item names, at 104 for the words that are
chosen between) and Inter at optical size 14, each at the weights the design uses, with tabular figures as the default
digits. Each is cut to Latin-1, General Punctuation, the minus and the trade mark signs, and renamed ("Archivo HUD",
"Archivo Item", "Archivo Word", "Inter HUD") so it is never taken for the full family installed on a PC.

Both fonts are under the SIL Open Font License 1.1, which names no Reserved Font Name for either; the license goes
beside them. Needs fontTools (pip install fonttools). Run: python3 tools/hud-fonts.py [--source <folder>]
(--source: the variable fonts already downloaded, as named below; else fetched from google/fonts at a fixed commit).
"""

import argparse
import io
import os
import sys
import urllib.request

from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "assets", "fonts")

SOURCES = {
    "Archivo[wdth,wght].ttf": "https://raw.githubusercontent.com/google/fonts/56384eb502e39b51e8f286b4655f1414241b9e93/ofl/archivo/",
    "Inter[opsz,wght].ttf": "https://raw.githubusercontent.com/google/fonts/dbfdcd6cf817c18d0ea706577a40d9c490f2d821/ofl/inter/",
}
LICENSES = {
    "Archivo-OFL.txt": SOURCES["Archivo[wdth,wght].ttf"] + "OFL.txt",
    "Inter-OFL.txt": SOURCES["Inter[opsz,wght].ttf"] + "OFL.txt",
}

# (source, family, fixed axes, weights)
CUTS = [
    ("Archivo[wdth,wght].ttf", "Archivo HUD", {"wdth": 125}, [300, 600, 800]),
    ("Archivo[wdth,wght].ttf", "Archivo Item", {"wdth": 110}, [600]),
    ("Archivo[wdth,wght].ttf", "Archivo Word", {"wdth": 104}, [300, 800]),
    ("Inter[opsz,wght].ttf", "Inter HUD", {"opsz": 14}, [400, 500, 600, 700]),
]
WEIGHT_NAMES = {300: "Light", 400: "Regular", 500: "Medium", 600: "SemiBold", 700: "Bold", 800: "ExtraBold"}
UNICODES = list(range(0x20, 0x7F)) + list(range(0xA0, 0x100)) + list(range(0x2010, 0x2070)) + [0x2122, 0x2212]


def fetch(url):
    with urllib.request.urlopen(url) as r:
        return r.read()


HYPHENS = [0x2D, 0x2010, 0x2011]


def tabular_by_default(font):
    """Points each character at the glyph the font's `tnum` feature puts in its place, but the hyphens, which Inter's
    feature widens too: they stand in words."""
    gsub = font["GSUB"].table
    lookups = set()
    for record in gsub.FeatureList.FeatureRecord:
        if record.FeatureTag == "tnum":
            lookups.update(record.Feature.LookupListIndex)
    swap = {}
    for i in sorted(lookups):
        lookup = gsub.LookupList.Lookup[i]
        for sub in lookup.SubTable:
            if lookup.LookupType == 7:  # extension
                sub = sub.ExtSubTable
            if hasattr(sub, "mapping"):
                swap.update(sub.mapping)
    changed = 0
    for table in font["cmap"].tables:
        for code, glyph in list(table.cmap.items()):
            if code not in HYPHENS and glyph in swap:
                table.cmap[code] = swap[glyph]
                changed += 1
    return changed


def rename(font, family, style):
    full = f"{family} {style}"
    ps = f"{family.replace(' ', '')}-{style}"
    names = font["name"]
    for rid in (16, 17, 21, 22, 25):
        names.removeNames(nameID=rid)
    for rid, value in ((1, family if style in ("Regular", "Bold") else f"{family} {style}"),
                       (2, style if style in ("Regular", "Bold") else "Regular"),
                       (3, f"open-ac;{ps}"), (4, full), (6, ps), (16, family), (17, style)):
        names.setName(value, rid, 3, 1, 0x409)
        names.removeNames(nameID=rid, platformID=1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--source", help="a folder holding the variable fonts")
    args = ap.parse_args()
    os.makedirs(OUT, exist_ok=True)
    for name, url in LICENSES.items():
        with open(os.path.join(OUT, name), "wb") as f:
            f.write(fetch(url))
    for source, family, axes, weights in CUTS:
        data = open(os.path.join(args.source, source), "rb").read() if args.source else fetch(SOURCES[source] + source.replace("[", "%5B").replace("]", "%5D"))
        for weight in weights:
            font = TTFont(io.BytesIO(data))
            font = instancer.instantiateVariableFont(font, {**axes, "wght": weight})
            swapped = tabular_by_default(font)
            options = subset.Options()
            options.layout_features = ["kern", "liga", "calt", "ccmp", "locl", "mark", "mkmk"]
            options.name_IDs = ["*"]
            options.notdef_outline = True
            sub = subset.Subsetter(options)
            sub.populate(unicodes=UNICODES)
            sub.subset(font)
            style = WEIGHT_NAMES[weight]
            font["OS/2"].usWeightClass = weight
            rename(font, family, style)
            out = os.path.join(OUT, f"{family.replace(' ', '')}-{style}.ttf")
            font.save(out)
            print(f"{os.path.relpath(out, ROOT)}: {os.path.getsize(out) // 1024} KB, {swapped} characters tabular")


if __name__ == "__main__":
    sys.exit(main())
