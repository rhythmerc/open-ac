#!/usr/bin/env python3
"""A car heard from beside the track as it drives by, in vanilla Assetto Corsa and in open-ac, compared (Linux, AC
under Steam's Proton): the outside sound of a car the player is not in, as other cars in a race are heard.

    tools/ac-driveby-sound.py --out <folder> --track <track> [--layout <layout>] --car <car> [--skin <skin>]
                              [--at 0.1] [--side 8] [--height 1.2] [--seconds 150] [--levels ENGINE=1,TYRES=0,...]
                              [--run "distrobox enter gt4r --"] [--app build/open-ac] [--ours-only]

AC runs as tools/ac-sweep.py's vanilla copy (~/.cache/open-ac-vanilla: no Custom Shaders Patch, the player's settings
untouched), its sound played into a null sink of this tool's own and recorded from it; nothing is heard. The session is
a race of two of the car: the player's stays on the grid, an AI one drives the laps. AC's free camera stands --side
meters to the right of the layout's AI line (left if below 0), --at of the way round it, --height up, facing the
line. A Python app logs the AI car's state each frame against the wall clock (its world position, velocity, rpm, gas,
brake, gear, speed). The game's levels (cfg/audio.ini of the copy) are --levels: by default the engine alone.

Then open-ac plays the same car over that log (open-ac --sound-from with --listen-at), heard from the same place with
the same levels. The folder gets ac.wav, ours.wav, telemetry.csv, camera.txt and compare.txt: for each pass of the
car, level and spectrum (a third of an octave) of each, AC's against ours, by the car's distance, rpm and gas.
Nothing is written in the repository.
"""
import argparse, importlib.util, json, math, os, shlex, struct, subprocess, sys, time, wave

HERE = os.path.dirname(os.path.abspath(__file__))
def load(name, file):
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, file))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m
sweep = load("sweep", "ac-sweep.py")
acc = sweep.acc

SINK = "openac_driveby"

RACE = """[RACE]
TRACK={track}
CONFIG_TRACK={layout}
MODEL={car}
MODEL_CONFIG=
CARS=2
AI_LEVEL=100
FIXED_SETUP=0
PENALTIES=0
RACE_LAPS=30
JUMP_START_PENALTY=0

[CAR_0]
MODEL={car}
MODEL_CONFIG=
SKIN={skin}
DRIVER_NAME=Driver
NATIONALITY=ITA
SETUP=
BALLAST=0
RESTRICTOR=0

[CAR_1]
MODEL={car}
MODEL_CONFIG=
SKIN={skin}
DRIVER_NAME=AI
NATIONALITY=ITA
SETUP=
BALLAST=0
RESTRICTOR=0
AI=1

[SESSION_0]
NAME=Race
TYPE=3
LAPS=30
DURATION_MINUTES=0
SPAWN_SET=START

[LIGHTING]
SUN_ANGLE={sun_angle}
TIME_MULT=0
CLOUD_SPEED=0

[WEATHER]
NAME={weather}

[TEMPERATURE]
AMBIENT=26
ROAD=32

[GHOST_CAR]
RECORDING=0
PLAYING=0
LOAD=0
FILE=
ENABLED=0

[REPLAY]
FILENAME=
ACTIVE=0

[REMOTE]
ACTIVE=0

[RESTART]
ACTIVE=0

[HEADER]
VERSION=2
"""

# The AI car's state each frame, against the wall clock (as tools/ac-replay-sound.py's logger writes it).
LOGGER = r'''
import time
NAMES = ["SpeedKMH", "RPM", "Gear", "Gas", "Brake", "WorldPosition", "Velocity"]
fields = [(n, getattr(acsys.CS, n)) for n in NAMES if hasattr(acsys.CS, n)]
log = open(HERE_LOG, "w")
log.write("wall,dt," + ",".join(n for n, _ in fields) + "\n")
def text(v):
    if isinstance(v, (tuple, list)):
        return " ".join(text(x) for x in v)
    return "%.5g" % v if isinstance(v, float) else str(v)
def each(dt):
    log.write("%.4f,%.5f," % (time.time(), dt) + ",".join(text(ac.getCarState(1, c)) for _, c in fields) + "\n")
    log.flush()
say("logging", len(fields))
'''


def audio_levels(path, levels):
    """cfg/audio.ini's [LEVELS] set as given (the others as they are)."""
    lines, section, left = [], "", dict(kv.split("=", 1) for kv in levels.split(",") if "=" in kv)
    for line in open(path, errors="replace"):
        if line.startswith("["):
            if section == "LEVELS":
                lines += [f"{k}={v}\n" for k, v in left.items()]
                left = {}
            section = line[1:line.index("]")]
        key = line.split("=")[0].strip()
        if section == "LEVELS" and key in left:
            line = f"{key}={left.pop(key)}\n"
        lines.append(line)
    if left:
        lines += ["[LEVELS]\n"] + [f"{k}={v}\n" for k, v in left.items()]
    open(path, "w").write("".join(lines))


def camera_place(a):
    """--at of the way round the AI line, --side meters to its right (AC's x is to the left of a view along +z), --height
    up; facing the line. (x, y, z, heading), the heading as AC's free camera turns."""
    data = open(os.path.join(a.ac, "content/tracks", a.track, a.layout, "ai/fast_lane.ai"), "rb").read()
    count = struct.unpack_from("<4I", data)[1]
    points = [struct.unpack_from("<3f", data, 16 + 20 * i) for i in range(count)]
    along = [0.0]
    for p, q in zip(points, points[1:]):
        along.append(along[-1] + math.dist(p, q))
    s = along[-1] * a.at
    i = next(k for k in range(1, count) if along[k] >= s)
    p, q = points[i - 1], points[i]
    heading = math.atan2(q[0] - p[0], q[2] - p[2])  # along the line
    right = (-math.cos(heading), 0.0, math.sin(heading))
    x, y, z = (p[k] + right[k] * a.side for k in range(3))
    facing = heading + (math.pi / 2 if a.side > 0 else -math.pi / 2)  # towards the line
    return (x, y + a.height, z, facing), p


def capture(a):
    cam, line = camera_place(a)
    open(os.path.join(a.out, "camera.txt"), "w").write("%.3f %.3f %.3f %.6f\n" % cam)
    module = subprocess.run(["pactl", "load-module", "module-null-sink", f"sink_name={SINK}",
                             "sink_properties=device.description=open-ac-driveby"], capture_output=True, text=True, check=True).stdout.strip()
    game, rec = sweep.Game(), None
    try:
        sweep.vanilla(a.ac)
        audio_levels(os.path.join(sweep.DOCS, "cfg/audio.ini"), a.levels)
        race = RACE.format(track=a.track, layout=a.layout, car=a.car, skin=a.skin, weather=a.weather, sun_angle=a.sun_angle)
        for left in (2, 1, 0):
            try:
                game.start(a, a.limit, race=race, sink=SINK, ready=None)
                break
            except sweep.Quit as e:
                game.close()
                if not left:
                    sys.exit(str(e))
                print(f"{e}: once more")
        # The free camera from the cockpit's place (tools/ac-sweep.py's way): level, then turned and moved there.
        game.run("ac.setCameraMode(acsys.CM.Cockpit)")
        time.sleep(1.5)
        state = json.loads(game.run("import mmap, struct\n"
                              "f = struct.unpack('100f', mmap.mmap(0, 800, 'acpmf_physics')[:400])\n"
                              "say(list(f[52:55]) + list(ac.getCarState(0, acsys.CS.WorldPosition)))\n"
                              "ac.setCameraMode(acsys.CM.Free)"))
        at, tip = sweep.eyes(a)
        h, pitch, roll = -state[0], state[1], state[2]
        left_, up, ahead = (math.cos(h), 0.0, -math.sin(h)), (-math.sin(h) * math.sin(pitch), math.cos(pitch), -math.cos(h) * math.sin(pitch)), \
            (math.sin(h) * math.cos(pitch), math.sin(pitch), math.cos(h) * math.cos(pitch))
        pos = [state[3 + i] + at[0] * left_[i] + at[1] * up[i] + at[2] * ahead[i] for i in range(3)]
        for turn, by in (("Pitch", -tip), ("Roll", -roll), ("Pitch", -pitch)):
            game.run(f"ac.freeCameraRotate{turn}({by})")
        x, y, z, heading = cam
        dx, dz = x - pos[0], z - pos[2]
        forward, right = dx * math.sin(heading) + dz * math.cos(heading), -dx * math.cos(heading) + dz * math.sin(heading)
        game.run(f"ac.freeCameraRotateHeading({heading - h})")
        game.run(f"ac.freeCameraMoveForward({forward})\nac.freeCameraMoveRight({right})\nac.freeCameraMoveUpWorld({y - pos[1]})")
        telemetry = os.path.join(a.out, "telemetry.csv")
        print(game.run(f"HERE_LOG = {wine_path(telemetry)!r}\n" + LOGGER).strip())
        # The AI car away, else a touch of the throttle (the copy's keyboard: Up) then the brake (Down), until it is.
        keys = dict(os.environ, DISPLAY=game.display)
        # AC's own state (its shared memory's graphics page: status 0 off, 1 replay, 2 live, 3 paused; the session).
        status = "import mmap, struct\ng = mmap.mmap(0, 16, 'acpmf_graphics')[:16]\nsay(list(struct.unpack('4i', g)))"
        print("AC's graphics page (packet, status, session, ...):", game.run(status).strip())
        for _ in range(6):
            subprocess.run(["xdotool", "keydown", "Up", "sleep", "0.3", "keyup", "Up", "keydown", "Down", "sleep", "0.5", "keyup", "Down"],
                           env=keys, check=True)
            end = time.time() + 12
            while time.time() < end and not ai_moving(telemetry):
                time.sleep(0.5)
            if ai_moving(telemetry):
                break
        else:
            print("AC's graphics page:", game.run(status).strip())
            sys.exit("the race did not start: the AI car stands still")
        wav = os.path.join(a.out, "ac.wav")
        rec = subprocess.Popen(["parecord", "-d", f"{SINK}.monitor", "--file-format=wav", "--rate=48000", "--channels=2",
                                "--format=s16le", wav])
        start = time.time()
        open(os.path.join(a.out, "recording-start.txt"), "w").write(f"{start:.4f}\n")
        game.shot(os.path.join(a.out, "camera.png"))
        while time.time() - start < a.seconds:
            if game.process.poll() is not None:
                sys.exit("AC quit while recording")
            time.sleep(0.5)
    finally:
        if rec:
            rec.terminate()
            rec.wait(10)
        game.close()
        subprocess.run(["pactl", "unload-module", module])


def ai_moving(telemetry):
    """The AI car past 5 km/h in the log's last rows."""
    try:
        lines = open(telemetry).read().splitlines()[-30:]
        return any(float(l.split(",")[2]) > 5 for l in lines if l and l[0].isdigit())
    except (OSError, ValueError, IndexError):
        return False


def wine_path(p):
    """A Linux path as the game's Python sees it (Wine's Z: drive)."""
    return "Z:" + p


def read_wav(path):
    w = wave.open(path)
    n, ch = w.getnframes(), w.getnchannels()
    raw = w.readframes(n)
    import numpy as np
    x = np.frombuffer(raw, dtype=np.int16).astype(float).reshape(-1, ch) / 32768
    return x, w.getframerate()


def compare(a):
    import numpy as np
    start = float(open(os.path.join(a.out, "recording-start.txt")).read())
    rows = []
    for line in list(open(os.path.join(a.out, "telemetry.csv")))[1:]:
        f = line.strip().split(",")
        if len(f) < 9:
            continue
        rows.append((float(f[0]), float(f[3]), float(f[5]), float(f[2]), [float(v) for v in f[7].split()]))  # wall, rpm, gas, km/h, place
    cx, cy, cz, _ = map(float, open(os.path.join(a.out, "camera.txt")).read().split())
    theirs, rate = read_wav(os.path.join(a.out, "ac.wav"))
    ours, _ = read_wav(os.path.join(a.out, "ours.wav"))
    n = min(len(theirs), len(ours))
    win = rate // 2
    edges = [25 * 2 ** (k / 3) for k in range(31)]  # thirds of an octave, 25 Hz to 20 kHz
    def bands(seg):
        sp = np.abs(np.fft.rfft(seg.mean(1) * np.hanning(len(seg)))) ** 2
        fr = np.fft.rfftfreq(len(seg), 1 / rate)
        return np.array([sp[(fr >= lo) & (fr < hi)].sum() + 1e-20 for lo, hi in zip(edges, edges[1:])])
    def db(v):
        return 10 * np.log10(v)
    out, near_t, near_o = [], [], []
    out.append("time   dist  km/h   rpm  gas   AC dB  ours dB  ours-AC  (L-R: AC, ours)")
    for k in range(0, n - win, win):
        wall = start + (k + win / 2) / rate
        r = min(rows, key=lambda r: abs(r[0] - wall)) if rows else None
        if not r or abs(r[0] - wall) > 0.2:
            continue
        d = math.dist((cx, cy, cz), r[4])
        t, o = theirs[k:k + win], ours[k:k + win]
        lt, lo = db((t ** 2).mean() + 1e-20), db((o ** 2).mean() + 1e-20)
        lr = lambda s: db((s[:, 0] ** 2).mean() + 1e-20) - db((s[:, 1] ** 2).mean() + 1e-20)
        if d < 60:
            out.append(f"{k / rate:6.1f} {d:5.0f} {r[3]:5.0f} {r[1]:5.0f} {r[2]:4.2f} {lt:7.1f} {lo:8.1f} {lo - lt:+8.1f}   {lr(t):+5.1f} {lr(o):+5.1f}")
        if d < 30:
            near_t.append(bands(t)), near_o.append(bands(o))
    if near_t:
        mt, mo = np.mean(near_t, 0), np.mean(near_o, 0)
        tot = db(mt.sum()), db(mo.sum())
        out.append(f"\nwithin 30 m ({len(near_t)} half seconds): AC {tot[0]:.1f} dB, ours {tot[1]:.1f} dB; each third of an octave, "
                   "relative to its own total (AC, ours, ours-AC):")
        for lo, hi, x, y in zip(edges, edges[1:], db(mt) - tot[0], db(mo) - tot[1]):
            out.append(f"  {lo:7.0f} Hz  {x:6.1f} {y:6.1f} {y - x:+6.1f}")
    text = "\n".join(out) + "\n"
    open(os.path.join(a.out, "compare.txt"), "w").write(text)
    print(text)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--out", required=True)
    p.add_argument("--track", required=True)
    p.add_argument("--layout", default="")
    p.add_argument("--car", required=True)
    p.add_argument("--skin", default="")
    p.add_argument("--at", type=float, default=0.1, help="the camera's place: this share of the way round the AI line")
    p.add_argument("--side", type=float, default=8, help="meters to the line's right (below 0: its left)")
    p.add_argument("--height", type=float, default=1.2)
    p.add_argument("--seconds", type=float, default=150)
    p.add_argument("--levels", default="MASTER=1,ENGINE=1,TYRES=0,SURFACES=0,WIND=0,OPPONENTS=1,MUSIC=0,UISOUNDS=0,DIRT_BOTTOM=0")
    p.add_argument("--weather", default="3_clear")
    p.add_argument("--sun-angle", type=float, default=-48)
    p.add_argument("--video", action="append", default=[])
    p.add_argument("--limit", type=int, default=400, help="AC is closed after so many seconds")
    p.add_argument("--ac", default=os.path.join(acc.STEAM, "steamapps/common/assettocorsa"))
    p.add_argument("--run", default="", help="a command open-ac is run under")
    p.add_argument("--app", default="build/open-ac")
    p.add_argument("--ours-only", action="store_true", help="AC's recording kept, only open-ac's made again")
    a = p.parse_args()
    a.out = os.path.abspath(a.out)
    os.makedirs(a.out, exist_ok=True)
    if not a.skin:
        a.skin = sorted(os.listdir(os.path.join(a.ac, "content/cars", a.car, "skins")))[0]
    if not a.ours_only:
        capture(a)
    x, y, z, heading = map(float, open(os.path.join(a.out, "camera.txt")).read().split())
    right = (-math.cos(heading), 0.0, math.sin(heading))
    start = float(open(os.path.join(a.out, "recording-start.txt")).read())
    root = os.path.dirname(HERE)
    ours = ("master", "engine", "wind", "tyres", "surfaces")  # (open-ac's levels; OPPONENTS is not one of them)
    levels = ",".join(f"{k.lower()}={v}" for k, v in (kv.split("=") for kv in a.levels.split(",")) if k.lower() in ours)
    subprocess.run(shlex.split(a.run) + [os.path.join(root, a.app), "--sound-from", os.path.join(a.out, "telemetry.csv"),
                                         os.path.join(a.ac, "content/cars", a.car), os.path.join(a.out, "ours.wav"),
                                         "--from-wall", f"{start:.4f}", "--seconds", str(a.seconds), "--levels", levels,
                                         "--listen-at", f"{x},{y},{z}", "--listen-right", ",".join(map(str, right))],
                   cwd=root, check=True)
    compare(a)


if __name__ == "__main__":
    main()
