#!/usr/bin/env python3
"""The vanilla baseline: fixed views rendered by open-ac with every enhancement off, kept, and rendered again to check
that nothing new changed them (docs/PLAN.md "The vanilla baseline").

    tools/baseline.py capture [--into <folder>] [--only <name>...]
    tools/baseline.py check   [--into <folder>] [--only <name>...] [--keep]

Each view is a drive of the player's install's content (Assetto Corsa's cars and tracks, so the pictures are never
committed: they stay in the folder, by default ~/.cache/open-ac-baseline), its first frames run without a window under
xvfb-run, on the GPU: run it where build-xr/open-ac runs (the melee-xr distrobox). `check` renders each view again
beside its kept picture and reports how far apart they are: it fails when any pixel differs by more than --tolerance
levels (the renderer is meant to give the same picture again). `--keep` leaves the new pictures as <name>.now.png.
"""
import argparse, os, subprocess, sys

HOME = os.path.expanduser("~")
CONTENT = os.path.join(HOME, ".local/share/Steam/steamapps/common/assettocorsa/content")
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# name: flags. Every view: 1280x720, the clouds' seed fixed, its 30th frame, no HUD and no sound.
VIEWS = {
    "magione-abarth-seat": ["--track", "tracks/magione", "--car", "cars/abarth500", "--cockpit", "--weather", "3_clear", "--sun-angle", "-48"],
    "magione-abarth-chase": ["--track", "tracks/magione", "--car", "cars/abarth500", "--weather", "3_clear", "--sun-angle", "-48"],
    "magione-miata-fog-seat": ["--track", "tracks/magione", "--car", "cars/ks_mazda_miata", "--cockpit", "--weather", "1_heavy_fog", "--time", "9:00"],
    "imola-458-evening-seat": ["--track", "tracks/imola", "--car", "cars/ferrari_458", "--cockpit", "--weather", "7_heavy_clouds", "--time", "17:45"],
    "imola-458-evening-chase": ["--track", "tracks/imola", "--car", "cars/ferrari_458", "--weather", "5_light_clouds", "--time", "17:45"],
    "imola-miata-braking-chase": ["--track", "tracks/imola", "--car", "cars/ks_mazda_miata", "--weather", "6_mid_clouds", "--time", "17:30", "--brake", "1"],
    "imola-458-morning-linear": ["--track", "tracks/imola", "--car", "cars/ferrari_458", "--cockpit", "--weather", "4_mid_clear", "--time", "8:00", "--lighting", "linear"],
    "srp-heiwajima-flown": ["--track", "tracks/shuto_revival_project_beta", "--layout", "heiwajima_pa_s", "--car", "cars/ks_mazda_miata",
                            "--weather", "3_clear", "--sun-angle", "20", "--cam", "-128,11,1452", "--look", "-150,9,1500", "--stream"],
    "srp-heiwajima-flown-linear": ["--track", "tracks/shuto_revival_project_beta", "--layout", "heiwajima_pa_s", "--car", "cars/ks_mazda_miata",
                                   "--weather", "6_mid_clouds", "--time", "16:30", "--cam", "-128,11,1452", "--look", "-150,9,1500", "--stream",
                                   "--lighting", "linear"],
}


def flags(view):
    out = []
    for i, f in enumerate(view):
        if i > 0 and view[i - 1] in ("--track", "--car"):
            f = os.path.join(CONTENT, f)
        out.append(f)
    return out


def render(name, out):
    cmd = ["xvfb-run", "-a", "-s", "-screen 0 1400x900x24", os.path.join(ROOT, "build-xr/open-ac"), "--preset", "vanilla"] + flags(VIEWS[name]) + [
        "--size", "1280x720", "--cloud-seed", "1", "--no-hud", "--mute", "--shot", out, "--shot-frame", "30"]
    env = dict(os.environ, SDL_VIDEO_DRIVER="x11", SDL_AUDIODRIVER="dummy")
    env.pop("WAYLAND_DISPLAY", None)
    r = subprocess.run(cmd, env=env, capture_output=True, text=True, timeout=600)
    if r.returncode != 0 or not os.path.exists(out):
        sys.stderr.write(f"{name}: open-ac failed\n{r.stderr[-2000:]}\n")
        return False
    return True


def read_png(path):
    """An 8-bit, non-interlaced PNG (RGB or RGBA, as open-ac's shots are): (width, height, channels, rows of bytes)."""
    import struct, zlib
    data = open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path}: not a PNG")
    at, idat, w = 8, b"", 0
    while at < len(data):
        n, kind = struct.unpack(">I4s", data[at:at + 8])
        body = data[at + 8:at + 8 + n]
        if kind == b"IHDR":
            w, h, depth, color, _, _, interlace = struct.unpack(">IIBBBBB", body)
            if depth != 8 or color not in (2, 6) or interlace:
                raise ValueError(f"{path}: not an 8-bit RGB(A) PNG")
            ch = 3 if color == 2 else 4
        elif kind == b"IDAT":
            idat += body
        at += 12 + n
    raw, stride, rows, prev = zlib.decompress(idat), w * ch, [], bytearray(w * ch)
    for y in range(h):
        f, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            left = line[i - ch] if i >= ch else 0
            up, ul = prev[i], (prev[i - ch] if i >= ch else 0)
            if f == 1: line[i] = (line[i] + left) & 255
            elif f == 2: line[i] = (line[i] + up) & 255
            elif f == 3: line[i] = (line[i] + ((left + up) >> 1)) & 255
            elif f == 4:
                pa, pb, pc = abs(up - ul), abs(left - ul), abs(left + up - 2 * ul)
                line[i] = (line[i] + (left if pa <= pb and pa <= pc else up if pb <= pc else ul)) & 255
        rows.append(line)
        prev = line
    return w, h, ch, rows


def compare(a, b):
    """The most any colour lane differs, how many pixels differ at all and by more than 8 levels, and the pixels."""
    wa, ha, ca, ra = read_png(a)
    wb, hb, cb, rb = read_png(b)
    if (wa, ha) != (wb, hb):
        return None
    worst, over = 0, {0: 0, 8: 0}
    for x, y in zip(ra, rb):
        if x == y:
            continue
        for i in range(wa):
            d = max(abs(x[i * ca + k] - y[i * cb + k]) for k in range(3))
            if d:
                worst = max(worst, d)
                over[0] += 1
                over[8] += d > 8
    return worst, over, wa * ha


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("what", choices=["capture", "check"])
    p.add_argument("--into", default=os.path.join(HOME, ".cache/open-ac-baseline"))
    p.add_argument("--only", nargs="*", default=[])
    p.add_argument("--tolerance", type=int, default=2)
    p.add_argument("--keep", action="store_true")
    a = p.parse_args()
    os.makedirs(a.into, exist_ok=True)
    names = a.only or list(VIEWS)
    failed = 0
    for name in names:
        kept = os.path.join(a.into, name + ".png")
        if a.what == "capture":
            ok = render(name, kept)
            print(f"{name}: {'captured' if ok else 'FAILED'}", flush=True)
            failed += not ok
            continue
        if not os.path.exists(kept):
            print(f"{name}: no baseline (capture it first)")
            failed += 1
            continue
        now = os.path.join(a.into, name + ".now.png")
        if not render(name, now):
            failed += 1
            continue
        c = compare(kept, now)
        if c is None:
            print(f"{name}: FAILED, another size")
            failed += 1
            continue
        worst, over, n = c
        ok = worst <= a.tolerance
        print(f"{name}: {'same' if ok else 'CHANGED'} (most {worst} levels apart; {over[0]} pixels differ, {over[8]} by more than 8, of {n})", flush=True)
        failed += not ok
        if not a.keep:
            os.remove(now)
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
