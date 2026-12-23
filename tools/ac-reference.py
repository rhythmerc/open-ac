#!/usr/bin/env python3
"""The reference harness (docs/REFERENCE.md): a test driven in vanilla Assetto Corsa with exact inputs and its telemetry
logged at the physics rate, the same inputs driven in open-ac, and the two compared.

    tools/ac-reference.py run --car <car> --test <test> [--out <folder>]   AC: <folder>/ac.csv
    tools/ac-reference.py ours <folder> [--app build/open-ac]              open-ac on ac.csv's inputs: <folder>/ours.csv
    tools/ac-reference.py compare <folder>                                 the two: numbers, and <folder>/compare.png
    tools/ac-reference.py all --car <car> --test <test> [--out <folder>]   the three
    tools/ac-reference.py list                                             the tests

<folder> defaults to ~/.cache/open-ac-reference/<car>/<test>. The traces are the player's own, from their own install,
and stay out of the repository.

AC runs as tools/ac-sweep.py runs it: a copy of its own in ~/.cache/open-ac-vanilla (no Custom Shaders Patch), in a
headless gamescope, its settings the install's defaults but for these: the controls are the harness's virtual pad
(tools/reference/pad.py: linear, unfiltered, no force feedback), and the assists are off but the automatic clutch (no
stability control, ABS, traction control, automatic shifting, ideal line, damage, fuel use or tire wear). A practice
session on the test ground (tools/make-test-track.py; docs/TESTGROUND.md) starts in the pits; Drive is clicked, the test's
inputs are played on the pad, and acref.exe (tools/reference/acref.c, built here with MinGW) logs every physics step.
Steam must be running. The pad needs /dev/uinput (the input group).

A test's inputs react to the car (shifting at the limiter, holding a speed), so the comparison does not replay the
script: open-ac drives the same pedals, steering and gears that AC's telemetry shows it was given (`open-ac --reference`).
"""
import argparse, csv, importlib.util, json, math, os, shutil, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(HERE, "reference"))
from pad import Pad  # noqa: E402

spec = importlib.util.spec_from_file_location("sweep", os.path.join(HERE, "ac-sweep.py"))
sweep = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sweep)
acc = sweep.acc

CACHE = os.path.expanduser("~/.cache/open-ac-reference")
TRACK = "openac_testground"
STEER_LOCK = 1440  # controls.ini [STEER] LOCK: the pad's full travel, degrees of the steering wheel lock to lock


def logger():
    """acref.exe, built from its source when that is newer (MinGW: the melee-xr distrobox's)."""
    exe, src = os.path.join(CACHE, "acref.exe"), os.path.join(HERE, "reference/acref.c")
    if not os.path.exists(exe) or os.path.getmtime(exe) < os.path.getmtime(src):
        os.makedirs(CACHE, exist_ok=True)
        cmd = f"x86_64-w64-mingw32-gcc -O2 -Wall -o '{exe}' '{src}' -lwinmm"
        if not shutil.which("x86_64-w64-mingw32-gcc"):
            cmd = f'distrobox enter melee-xr -- bash -lc "{cmd}"'
        subprocess.run(cmd, shell=True, check=True)
    return exe


# ---- the game's settings in the copy


def ini_set(text, changes):
    """`changes` {'SECTION': {'KEY': value}} into an ini's text: keys replaced in place, missing ones added to their
    section, missing sections added."""
    out, section, left = [], None, {s: dict(k) for s, k in changes.items()}
    def flush():
        if section in left:
            out.extend(f"{k}={v}\n" for k, v in left.pop(section).items())
    for line in text.splitlines(keepends=True):
        t = line.strip()
        if t.startswith("["):
            flush()
            section = t[1:t.index("]")]
        elif section in left and "=" in t:
            key = t.split("=", 1)[0].strip()
            if key in left[section]:
                line = f"{key}={left[section].pop(key)}\n"
        out.append(line)
    flush()
    for s, keys in left.items():
        out.append(f"\n[{s}]\n" + "".join(f"{k}={v}\n" for k, v in keys.items()))
    return "".join(out)


AIDS = {"off": 0, "factory": 1, "on": 2}  # assists.ini's ABS and TRACTION_CONTROL


def settings(joy, shifter, abs_="off", tc="off"):
    """The copy's controls (the pad as joystick `joy`; `shifter`: its H-pattern shifter's buttons, else the sequential
    ones, which the game then ignores) and assists (ABS and traction control as asked: off, factory or on)."""
    cfg = os.path.join(sweep.DOCS, "cfg")
    path = os.path.join(cfg, "controls.ini")
    text = open(path, errors="replace").read()
    axis = lambda n, **more: {"JOY": joy, "AXLE": n, "MIN": -1, "MAX": 1, **more}
    open(path, "w").write(ini_set(text, {
        "HEADER": {"INPUT_METHOD": "WHEEL"},
        "ADVANCED": {"COMBINE_WITH_KEYBOARD_CONTROL": 0},
        "CONTROLLERS": {f"CON{joy}": "open-ac reference pad"},
        "STEER": {"JOY": joy, "AXLE": 0, "SCALE": 1, "LOCK": STEER_LOCK, "FF_GAIN": 0, "FILTER_FF": 0, "STEER_GAMMA": 1,
                  "STEER_FILTER": 0, "SPEED_SENSITIVITY": 0, "DEBOUNCING_MS": 0},
        "THROTTLE": axis(1), "BRAKES": axis(2, GAMMA=1), "CLUTCH": axis(3),
        "HANDBRAKE": {"JOY": joy, "AXLE": 4, "BUTTON": -1, "KEY": -1, "MIN": -1, "MAX": 1},
        "GEARUP": {"JOY": joy, "BUTTON": Pad.GEAR_UP, "KEY": -1},
        "GEARDN": {"JOY": joy, "BUTTON": Pad.GEAR_DOWN, "KEY": -1},
        "SHIFTER": {"ACTIVE": int(shifter), "JOY": joy, **{f"GEAR_{g}": Pad.gear_button(g) for g in range(1, 8)},
                    "GEAR_R": Pad.gear_button(-1)},
    }))
    path = os.path.join(cfg, "assists.ini")
    open(path, "w").write(ini_set(open(path, errors="replace").read(), {"ASSISTS": {
        "IDEAL_LINE": 0, "AUTO_BLIP": 1, "STABILITY_CONTROL": 0, "AUTO_BRAKE": 0, "AUTO_SHIFTER": 0, "ABS": AIDS[abs_],
        "TRACTION_CONTROL": AIDS[tc], "AUTO_CLUTCH": 1, "VISUALDAMAGE": 0, "DAMAGE": 0, "FUEL_RATE": 0, "TYRE_WEAR": 0,
        "TYRE_BLANKETS": 0, "SLIPSTREAM": 1}}))


PRACTICE = acc.RACE.replace("NAME=Race\nTYPE=3\nLAPS=5\nDURATION_MINUTES=0\nSPAWN_SET=START",
                            "NAME=Practice\nTYPE=1\nDURATION_MINUTES=60\nSPAWN_SET=PIT")


# ---- the telemetry as it is written


class Telemetry:
    def __init__(self, path):
        self.path, self.cols, self.row, self.meta, self._pos, self._rest = path, None, None, {}, 0, ""

    def poll(self):
        """The newest row (a dict of floats), or None before the first."""
        if not os.path.exists(self.path):
            return None
        with open(self.path) as f:
            f.seek(self._pos)
            chunk = f.read()
            self._pos = f.tell()
        lines = (self._rest + chunk).split("\n")
        self._rest = lines.pop()
        for line in lines:
            if line.startswith("#"):
                if line.startswith("# max rpm"):
                    self.meta["max_rpm"] = float(line.split(",")[0].split()[-1])
                continue
            if self.cols is None:
                self.cols = line.split(",")
                continue
            vals = line.split(",")
            if len(vals) == len(self.cols):
                self.row = dict(zip(self.cols, map(float, vals)))
        return self.row

    def wait(self, what, check, seconds, step=0.002):
        end = time.time() + seconds
        while True:
            r = self.poll()
            if r and check(r):
                return r
            if time.time() > end:
                raise TimeoutError(f"no {what} in {seconds} s")
            time.sleep(step)


# ---- the tests: each plays the pad from the car at rest in the pits, in gear 0 (neutral), the automatic clutch on


class Run:
    def __init__(self, pad, tel):
        self.pad, self.tel = pad, tel

    def steer_deg(self, degrees):
        """The steering wheel turned so many degrees (+ right), as AC's wheel input takes it."""
        self.pad.set(steer=degrees / (STEER_LOCK / 2))

    def gear(self, target):
        """Shifted to a gear (AC's telemetry: 0 reverse, 1 neutral, 2 first), a press at a time."""
        for _ in range(12):
            g = int(self.tel.poll()["gear"])
            if g == target:
                return
            self.pad.press(Pad.GEAR_UP if target > g else Pad.GEAR_DOWN)
            self.tel.wait("the gear", lambda r: int(r["gear"]) != g, 1.5)
            time.sleep(0.1)
        raise RuntimeError(f"no gear {target}")

    def h_gear(self, gear):
        """The H-pattern shifter moved to a gear (0 neutral, -1 reverse): out of gear first, the gas lifted, then into
        the next (the game engages it once the engine's speed is near the gear's), and the gas given back."""
        gas = self.tel.poll()["gas"]
        self.pad.set(gas=0)
        for b in range(2, 10):
            self.pad.button(b, False)
        self.tel.wait("neutral", lambda r: int(r["gear"]) == 1, 2)
        if gear != 0:
            self.pad.button(Pad.gear_button(gear), True)
            self.tel.wait(f"gear {gear}", lambda r: int(r["gear"]) == gear + 1, 4)
            self.pad.set(gas=gas)

    def hold(self, seconds, each=None, until=None):
        """`seconds` passing, `each(row)` called at about 500 a second, until `until(row)` if given."""
        end = time.time() + seconds
        while time.time() < end:
            r = self.tel.poll()
            if until and until(r):
                return r
            if each:
                each(r)
            time.sleep(0.002)
        return self.tel.poll()

    def shifting(self, limit_rpm, top=None):
        """For hold's `each`: up a gear at limit_rpm (not past `top`)."""
        last = [0.0]
        def each(r):
            if r["rpm"] >= limit_rpm and time.time() - last[0] > 0.6 and (top is None or r["gear"] < top):
                self.pad.press(Pad.GEAR_UP, 0.04)
                last[0] = time.time()
        return each

    def speed_hold(self, kmh, gain=0.08):
        """For hold's `each`: the gas holding a speed (proportional, with a little integral)."""
        acc_ = [0.0]
        def each(r):
            e = kmh - r["speed_kmh"]
            acc_[0] = max(-2.0, min(2.0, acc_[0] + e * 0.002 * 0.5))
            self.pad.set(gas=max(0.0, min(1.0, gain * e + 0.1 * acc_[0] + 0.15)))
        return each


def test_straight(run):
    """On the straight: first gear, then full throttle up through the gears at 97% of the rev limit (to z 900 m or
    30 s), then the throttle shut in gear 6 s (the engine's braking and the drag), then the brake at half to a stop."""
    limit = run.tel.meta.get("max_rpm", 7000) * 0.97
    run.gear(2)
    run.hold(1.0)
    run.pad.set(gas=1)
    run.hold(30, each=run.shifting(limit), until=lambda r: r["z"] > 900)
    run.pad.set(gas=0)
    run.hold(6)
    run.pad.set(brake=0.5)
    run.hold(20, until=lambda r: r["speed_kmh"] < 0.5)
    run.pad.set(brake=0)
    run.hold(1)


def test_circle(run):
    """On the pad: the steering wheel at 90 degrees right, 30 km/h held 10 s in second gear, then full throttle 3 s,
    the throttle shut 3 s, and the brake at half to a stop: the driven wheels' differential under power and coasting."""
    run.gear(2)
    run.steer_deg(90)
    run.hold(0.5)
    run.hold(4, each=run.speed_hold(20), until=lambda r: r["speed_kmh"] > 18)
    run.gear(3)
    run.hold(10, each=run.speed_hold(30))
    run.pad.set(gas=1)
    run.hold(3)
    run.pad.set(gas=0)
    run.hold(3)
    run.pad.set(brake=0.5)
    run.hold(10, until=lambda r: r["speed_kmh"] < 0.5)
    run.pad.set(brake=0)
    run.hold(1)


def test_probe(run):
    """The pad's channels one at a time: the steering wheel at 90 degrees right, then 45 left; then rolling in first
    gear at 40% throttle, the clutch pedal down 2 s, then the handbrake 2 s; then the brake to a stop."""
    run.steer_deg(90)
    run.hold(1.5)
    run.steer_deg(-45)
    run.hold(1.5)
    run.steer_deg(0)
    run.hold(0.5)
    run.gear(2)
    run.pad.set(gas=0.4)
    run.hold(6, until=lambda r: r["speed_kmh"] > 25)
    run.pad.set(clutch=1)
    run.hold(2)
    run.pad.set(clutch=0)
    run.hold(1)
    run.pad.set(gas=0, handbrake=1)
    run.hold(2)
    run.pad.set(handbrake=0, brake=0.5)
    run.hold(10, until=lambda r: r["speed_kmh"] < 0.5)
    run.pad.set(brake=0)
    run.hold(1)


def test_console(run):
    """For finding things out: up to ten minutes of the Python written to ~/.cache/open-ac-reference/console.py (run as
    it changes, with `run`, `pad` and `row()` at hand; its prints to the terminal)."""
    path, last = os.path.join(CACHE, "console.py"), None
    end = time.time() + 600
    print("console: write to", path, flush=True)
    while time.time() < end:
        text = open(path).read() if os.path.exists(path) else None
        if text != last and text is not None:
            last = text
            if "quit()" in text:
                return
            try:
                exec(text, {"run": run, "pad": run.pad, "row": run.tel.poll, "time": time, "Pad": Pad})
            except Exception as e:
                print("console:", repr(e), flush=True)
        time.sleep(0.05)


def test_coast(run):
    """On the straight, the H-pattern shifter: full throttle up to fourth gear at 97% of the rev limit, the gas lifted
    at each shift (to z 600 m), then neutral and coasting 12 s (the drag and the rolling resistance alone), then the
    brake at 0.25, 0.5 and 0.75 for 1.5 s each, and full to a stop, in neutral."""
    limit = run.tel.meta.get("max_rpm", 7000) * 0.97
    run.h_gear(1)
    run.hold(1.0)
    run.pad.set(gas=1)
    for g in (2, 3, 4):
        run.hold(20, until=lambda r: r["rpm"] >= limit or r["z"] > 600)
        if run.tel.poll()["z"] > 600:
            break
        run.h_gear(g)
    run.hold(20, until=lambda r: r["z"] > 600 or r["rpm"] >= limit)
    run.pad.set(gas=0)
    run.h_gear(0)
    run.hold(12)
    for b in (0.25, 0.5, 0.75):
        run.pad.set(brake=b)
        run.hold(1.5, until=lambda r: r["speed_kmh"] < 3)
    run.pad.set(brake=1)
    run.hold(10, until=lambda r: r["speed_kmh"] < 0.5)
    run.pad.set(brake=0)
    run.hold(1)


def test_rolldown(run):
    """On the straight, the H-pattern shifter: up to 60 km/h in first and second (a gentle 60% throttle), then neutral
    and rolling down to 3 km/h (40 s at most): at these speeds the rolling resistance is most of what slows the car."""
    limit = run.tel.meta.get("max_rpm", 7000) * 0.9
    run.h_gear(1)
    run.hold(1.0)
    run.pad.set(gas=0.6)
    run.hold(15, until=lambda r: r["rpm"] >= limit or r["speed_kmh"] > 30)
    run.h_gear(2)
    run.hold(15, until=lambda r: r["rpm"] >= limit or r["speed_kmh"] > 60)
    run.pad.set(gas=0)
    run.h_gear(0)
    run.hold(40, until=lambda r: r["speed_kmh"] < 3)
    run.pad.set(brake=0.5)
    run.hold(5, until=lambda r: r["speed_kmh"] < 0.5)
    run.pad.set(brake=0)
    run.hold(1)


def test_brake(run):
    """On the straight: full throttle up the gears to 100 km/h, then the brake fully pressed to a stop: ABS."""
    limit = run.tel.meta.get("max_rpm", 7000) * 0.97
    run.gear(2)
    run.pad.set(gas=1)
    run.hold(30, each=run.shifting(limit), until=lambda r: r["speed_kmh"] > 100)
    run.pad.set(gas=0, brake=1)
    run.hold(15, until=lambda r: r["speed_kmh"] < 0.5)
    run.pad.set(brake=0)
    run.hold(1)


def test_launch(run):
    """On the straight: full throttle from a standstill in first, up the gears at 97% of the limit to 140 km/h (or
    z 900 m), then the brake at half to a stop: traction control."""
    limit = run.tel.meta.get("max_rpm", 7000) * 0.97
    run.gear(2)
    run.pad.set(gas=1)
    run.hold(30, each=run.shifting(limit), until=lambda r: r["speed_kmh"] > 140 or r["z"] > 900)
    run.pad.set(gas=0, brake=0.5)
    run.hold(15, until=lambda r: r["speed_kmh"] < 0.5)
    run.pad.set(brake=0)
    run.hold(1)


def test_spin(run):
    """On the pad: to 60 km/h at 40% throttle (second gear at most), then the steering wheel at 90 degrees right and
    full throttle 4 s (the driven wheels spinning above any MIN_SPEED_KMH), then lifted, straight, and half brake to a
    stop: traction control."""
    limit = run.tel.meta.get("max_rpm", 7000) * 0.97
    run.gear(2)
    run.pad.set(gas=0.4)
    run.hold(20, each=run.shifting(limit, top=3), until=lambda r: r["speed_kmh"] > 60)
    run.steer_deg(90)
    run.pad.set(gas=1)
    run.hold(4, each=run.shifting(limit, top=3))
    run.pad.set(gas=0)
    run.steer_deg(0)
    run.hold(1)
    run.pad.set(brake=0.5)
    run.hold(15, until=lambda r: r["speed_kmh"] < 0.5)
    run.pad.set(brake=0)
    run.hold(1)


def go_to(run, x, z, kmh=40, near=20, seconds=40):
    """Driven to a place on the pad at a gentle speed, in second gear."""
    speed = run.speed_hold(kmh)
    def each(r):
        # (heading from the velocity; the world frame's +X is left of +Z)
        want, way = math.atan2(x - r["x"], z - r["z"]), math.atan2(r["vx"], r["vz"])
        off = (want - way + math.pi) % (2 * math.pi) - math.pi if r["speed_kmh"] > 5 else 0
        run.steer_deg(max(-300, min(300, -math.degrees(off) * 6)))
        speed(r)
    run.hold(seconds, each=each, until=lambda r: math.hypot(x - r["x"], z - r["z"]) < near)


def test_corner(run):
    """On the pad: at 70, 100 and 40 km/h held, the steering wheel turned right at 30 degrees a second to 330 (past the
    front tires' peak of grip): the tires' side force by slip angle, load, camber and speed."""
    limit = run.tel.meta.get("max_rpm", 7000) * 0.95
    def sweep(kmh, gear):
        run.steer_deg(0)
        run.gear(2)
        run.pad.set(gas=1)
        run.hold(15, each=run.shifting(limit, top=gear), until=lambda r: r["speed_kmh"] >= kmh)
        run.gear(gear)
        speed, begin = run.speed_hold(kmh), time.time()
        def each(r):
            run.steer_deg(30 * (time.time() - begin))
            speed(r)
        run.hold(11, each=each)
        run.pad.set(gas=0)
        run.steer_deg(0)
        run.hold(1)
        run.gear(3)
    run.hold(0.5)
    sweep(70, 3)
    for x, z in ((-340, 640), (-340, 700)):
        go_to(run, x, z)
    sweep(100, 4)
    for x, z in ((-500, 700), (-500, 760)):
        go_to(run, x, z)
    sweep(40, 3)
    run.pad.set(gas=0, brake=0.4)
    run.hold(10, until=lambda r: r["speed_kmh"] < 0.5)
    run.pad.set(brake=0)
    run.hold(1)


def test_brakeramp(run):
    """On the straight: up to 120 km/h, neutral, the brake pressed evenly from none to full over 5 s; the same again from
    70 km/h, then from 60 km/h the brake full at once: the tires' force along the car by slip ratio, up to and past the
    wheels' locking."""
    limit = run.tel.meta.get("max_rpm", 7000) * 0.95
    for kmh, press in ((120, 5), (70, 5), (60, 0.05)):
        run.gear(2)
        run.pad.set(gas=1)
        run.hold(30, each=run.shifting(limit, top=5), until=lambda r: r["speed_kmh"] >= kmh)
        run.pad.set(gas=0)
        run.gear(1)
        begin = time.time()
        run.hold(8, each=lambda r: run.pad.set(brake=(time.time() - begin) / press), until=lambda r: r["speed_kmh"] < 0.5)
        run.pad.set(brake=0)
        run.hold(1)


def test_throttle(run):
    """On the straight: first gear to 20 km/h, then second, and the gas held at 0.05, 0.1, 0.15, 0.2, 0.3, 0.5 and 0.7
    for 2 s each (up a gear past 85% of the rev limit), then shut and the brake at half to a stop: the pedal's map and
    the engine's torque at part throttle."""
    limit = run.tel.meta.get("max_rpm", 7000) * 0.85
    run.gear(2)
    run.pad.set(gas=0.3)
    run.hold(8, until=lambda r: r["speed_kmh"] > 20)
    run.gear(3)
    for g in (0.05, 0.1, 0.15, 0.2, 0.3, 0.5, 0.7):
        run.pad.set(gas=g)
        run.hold(2, each=run.shifting(limit))
    run.pad.set(gas=0, brake=0.5)
    run.hold(15, until=lambda r: r["speed_kmh"] < 0.5)
    run.pad.set(brake=0)
    run.hold(1)


def test_boost(run):
    """On the straight: second gear, the engine held at 0.4 and then 0.65 of its limit by the brake while the gas steps
    through 0.1 .. 1, 2.5 s each: a turbo's boost by the pedal alone."""
    limit = run.tel.meta.get("max_rpm", 7000)
    run.gear(2)
    run.pad.set(gas=0.5)
    run.hold(8, until=lambda r: r["rpm"] > 0.6 * limit and r["speed_kmh"] > 15)
    run.gear(3)
    for share in (0.4, 0.65):
        rpm, acc = share * limit, [0.0]
        run.pad.set(gas=1, brake=0)
        run.hold(8, until=lambda r: r["rpm"] > rpm)
        def each(r):
            e = (r["rpm"] - rpm) / limit
            acc[0] = max(0.0, min(0.8, acc[0] + e * 0.02))
            run.pad.set(brake=max(0.0, min(1.0, 3 * e + acc[0])))
        for g in (0.1, 0.2, 0.3, 0.5, 0.7, 1.0):
            run.pad.set(gas=g)
            run.hold(2.5, each=each)
    run.pad.set(gas=0, brake=0.5)
    run.hold(15, until=lambda r: r["speed_kmh"] < 0.5)
    run.pad.set(brake=0)
    run.hold(1)


def test_shifts(run):
    """On the straight: first to fourth by the paddles at full throttle (at 85% of the limit), then the gas lifted and
    down to second a gear a second, then half brake to a stop: a shift's time, throttle cut, clutch and blip."""
    limit = run.tel.meta.get("max_rpm", 7000) * 0.85
    run.gear(2)
    run.pad.set(gas=1)
    run.hold(40, each=run.shifting(limit, top=5), until=lambda r: r["gear"] == 5)
    run.hold(1)
    run.pad.set(gas=0)
    run.hold(1)
    for g in (4, 3):
        run.hold(20, until=lambda r: r["rpm"] < 0.6 * limit)
        run.pad.press(Pad.GEAR_DOWN)
        run.hold(1.5)
    run.pad.set(brake=0.5)
    run.hold(15, until=lambda r: r["speed_kmh"] < 0.5)
    run.pad.set(brake=0)
    run.hold(1)


TESTS = {  # name: (layout, test, the H-pattern shifter)
    "console": ("straight", test_console, False), "probe": ("straight", test_probe, False),
    "straight": ("straight", test_straight, False), "coast": ("straight", test_coast, True),
    "throttle": ("straight", test_throttle, False),
    "rolldown": ("straight", test_rolldown, True),
    "boost": ("straight", test_boost, False), "shifts": ("straight", test_shifts, False),
    "brake": ("straight", test_brake, False),
    "launch": ("straight", test_launch, False),
    "corner": ("pad", test_corner, False), "brakeramp": ("straight", test_brakeramp, False),
    "spin": ("pad", test_spin, False), "circle": ("pad", test_circle, False)}


# ---- the game

# The tires as the game's own Python apps are told of them (apps/python/system/acsys.py's CS), a row a frame beside the
# shared memory's, in the camera app of ac-sweep: tyres.csv, its `time` the wall clock (ac.csv's "# epoch" its t 0).
TYRE_STATES = ("SlipAngle", "SlipRatio", "NdSlip", "TyreSlip", "DY", "Load", "Mz", "CamberDeg", "WheelAngularSpeed",
               "CurrentTyresCoreTemp", "DynamicPressure", "TyreLoadedRadius", "TyreRadius")
TYRE_LOG = r'''
import time
STATES = %r
log = open("apps/python/openac_cam/tyres.csv", "w")
log.write(",".join(["time", "speed", "steer", "yaw", "ax", "ay", "az", "lvx", "lvy", "lvz"] + [s + str(w) for s in STATES for w in range(4)]) + "\n")
count = [0]
def each(dt):
    get = lambda s: ac.getCarState(0, getattr(acsys.CS, s))
    row = [time.time(), get("SpeedKMH"), get("Steer"), get("LocalAngularVelocity")[1]] + list(get("AccG")) + list(get("LocalVelocity"))
    for s in STATES:
        v = get(s)
        row += list(v) if hasattr(v, "__len__") else [v, 0, 0, 0]
    log.write(",".join("%%.6g" %% v if i else "%%.4f" %% v for i, v in enumerate(row)) + "\n")
    count[0] += 1
    if count[0] %% 30 == 0:
        log.flush()
''' % (TYRE_STATES,)


def run_ac(a, folder):
    layout, test, shifter = TESTS[a.test]
    os.makedirs(folder, exist_ok=True)
    out, stop = os.path.join(folder, "ac.csv"), os.path.join(CACHE, "stop")
    for f in (out, stop):
        if os.path.exists(f):
            os.remove(f)
    exe = logger()
    game_args = argparse.Namespace(ac=a.ac, content=[], track=TRACK, layout=layout, car=a.car, skin="", weather="3_clear",
                                   sun_angle=-48, pp_neutral=None, video=["CUBEMAP.FACES_PER_FRAME=6"], fov=None)
    copy_files = sweep.vanilla
    sweep.vanilla = lambda *x: (copy_files(*x), settings(a.joy, shifter, a.abs, a.tc))  # (the copy's own settings, then ours over them)
    race = PRACTICE.format(track=TRACK, layout=layout, car=a.car, skin="", weather="3_clear", sun_angle=-48)
    g = sweep.Game()
    log = None
    win = lambda p: "Z:" + p.replace("/", "\\")
    try:
        with Pad() as pad:
            aclog = os.path.join(sweep.DOCS, "logs/log.txt")
            crashed = lambda: os.path.exists(aclog) and "CRASH in:" in open(aclog, errors="replace").read()
            env = dict(os.environ, STEAM_COMPAT_DATA_PATH=sweep.COMPAT, STEAM_COMPAT_CLIENT_INSTALL_PATH=acc.STEAM,
                       SteamAppId=acc.APP, SteamGameId=acc.APP)
            env.pop("DISPLAY", None), env.pop("WAYLAND_DISPLAY", None)
            for attempt in range(4):  # (the test ground's first reflections close AC at times: docs/TESTGROUND.md)
                for f in (out, stop):
                    if os.path.exists(f):
                        os.remove(f)
                try:
                    g.start(game_args, a.limit, race=race, ready=None)
                    log = subprocess.Popen([acc.proton(), "run", exe, win(out), "900", win(stop)], cwd=CACHE, env=env,
                                           stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                                           start_new_session=True)
                    tel = Telemetry(out)
                    end = time.time() + 150
                    while time.time() < end and not crashed() and g.process.poll() is None:
                        r = tel.poll()
                        if r and r["status"] == 2:
                            break
                        time.sleep(0.1)
                    if tel.poll() and tel.poll()["status"] == 2 and not crashed():
                        break
                except (sweep.Quit, TimeoutError, SystemExit) as e:  # (ac-sweep's waits exit on a timeout)
                    print(f"({e})", flush=True)
                print("AC went down loading; again", flush=True)
                open(stop, "w").close()
                log and log.wait(10)
                log = None
                g.close()
            else:
                sys.exit("AC never started")
            # (the pit's menu: Drive clicked until the car answers the pad, its brake let go)
            pad.set(brake=0.3)
            time.sleep(0.5)
            pad.set(brake=0)
            for _ in range(20):
                subprocess.run(["xdotool", "mousemove", "49", "173", "click", "1"], env=dict(os.environ, DISPLAY=g.display))
                try:
                    tel.wait("the car", lambda r: r["brake"] < 0.01, 1.5, 0.02)
                    break
                except TimeoutError:
                    pass
            else:
                sys.exit("the car never answered the pad (its brake held): see AC's log for the controllers, --joy")
            # (the pointer away from the game's taskbar of apps on the left edge, where Drive was)
            subprocess.run(["xdotool", "mousemove", "800", "880"], env=dict(os.environ, DISPLAY=g.display))
            # (AC takes a pedal's axis only once it has been seen at full travel: each pressed fully once, in neutral)
            for pedal in ("gas", "brake", "clutch", "handbrake"):
                pad.set(**{pedal: 1})
                time.sleep(0.3)
                pad.set(**{pedal: 0})
                time.sleep(0.2)
            pad.set(brake=0.2)
            tel.wait("the pad", lambda r: abs(r["brake"] - 0.2) < 0.02, 3)
            pad.set(brake=0)
            time.sleep(3.0)  # (the car settled on its wheels, the engine at idle)
            g.run(TYRE_LOG)
            start = tel.poll()["t"]
            if os.environ.get("ACREF_WATCH"):  # (debugging: when AC says its input was lost, on the telemetry's clock)
                import threading
                def watch():
                    seen = 0
                    while not os.path.exists(stop):
                        n = open(aclog, errors="replace").read().count("input lost")
                        if n != seen:
                            print(f"input lost x{n - seen} at t {tel.row['t'] - start:.2f}", flush=True)
                            seen = n
                        time.sleep(0.05)
                threading.Thread(target=watch, daemon=True).start()
            test(Run(pad, tel))
            end = tel.poll()["t"]
            time.sleep(0.6)  # (the app's last rows written)
            shutil.copy2(os.path.join(sweep.APP, "tyres.csv"), os.path.join(folder, "tyres.csv"))
        json.dump({"car": a.car, "track": TRACK, "layout": layout, "test": a.test, "start": start, "end": end,
                   "abs": a.abs, "tc": a.tc},
                  open(os.path.join(folder, "meta.json"), "w"), indent=1)
        print(f"{out}: {end - start:.1f} s")
    finally:
        open(stop, "w").close()
        if log:
            try:
                log.wait(10)
            except subprocess.TimeoutExpired:
                log.kill()
        g.close()
        sweep.vanilla = copy_files


# ---- open-ac on the same inputs


def run_ours(a, folder):
    meta = json.load(open(os.path.join(folder, "meta.json")))
    track = os.path.join(a.ac, "content/tracks", meta["track"])
    car = os.path.join(a.ac, "content/cars", meta["car"])
    cmd = [a.app, "--reference", os.path.join(folder, "ac.csv"), "--track", track, "--layout", meta["layout"], "--car", car,
           "--out", os.path.join(folder, "ours.csv"), "--from", str(meta["start"] - 1.0), "--to", str(meta["end"]),
           "--abs", meta.get("abs", "off"), "--tc", meta.get("tc", "off")]
    if a.run:
        cmd = a.run.split() + [" ".join(cmd)] if "bash" in a.run else a.run.split() + cmd
    subprocess.run(cmd, check=True)


# ---- the comparison


def read(path):
    with open(path) as f:
        rows = [r for r in csv.reader(line for line in f if not line.startswith("#"))]
    cols = rows[0]
    return {c: [float(r[i]) for r in rows[1:]] for i, c in enumerate(cols)}


CHANNELS = [  # (column, label, scale): what each trace says, in both files' units
    ("speed_kmh", "speed km/h", 1), ("rpm", "rpm", 1), ("gear", "gear", 1), ("gas", "gas", 1), ("brake", "brake", 1),
    ("clutch", "clutch", 1), ("boost", "boost", 1),
    ("wy", "yaw rate rad/s", 1), ("gx", "lateral g", 1), ("gz", "longitudinal g", 1),
    ("omega2", "LR wheel rad/s", 1), ("omega3", "RR wheel rad/s", 1), ("omega0", "LF wheel rad/s", 1),
    ("camber0", "LF camber rad", 1), ("camber2", "LR camber rad", 1),
    ("load0", "LF load N", 1), ("load2", "LR load N", 1), ("travel0", "LF travel m", 1), ("travel2", "LR travel m", 1),
]


def compare(a, folder):
    meta = json.load(open(os.path.join(folder, "meta.json")))
    ac, ours = read(os.path.join(folder, "ac.csv")), read(os.path.join(folder, "ours.csv"))
    t0 = meta["start"]
    def at(trace, col, t):  # (linear between samples)
        ts, vs = trace["t"], trace[col]
        import bisect
        i = bisect.bisect_left(ts, t)
        if i <= 0:
            return vs[0]
        if i >= len(ts):
            return vs[-1]
        f = (t - ts[i - 1]) / max(1e-9, ts[i] - ts[i - 1])
        return vs[i - 1] + f * (vs[i] - vs[i - 1])
    times = [t for t in ac["t"] if t0 <= t <= meta["end"]]
    lines = [f"{meta['car']} {meta['test']}: {times[-1] - times[0]:.1f} s"]
    for col, label, _ in CHANNELS:
        if col not in ac or col not in ours:
            continue
        d = [at(ours, col, t) - at(ac, col, t) for t in times]
        span = max(at(ac, col, t) for t in times) - min(at(ac, col, t) for t in times)
        rms = math.sqrt(sum(x * x for x in d) / len(d))
        lines.append(f"  {label:18s} rms {rms:9.4g}  worst {max(d, key=abs):+9.4g}  (AC's span {span:.4g})")
    for line in lines:
        print(line)
    open(os.path.join(folder, "compare.txt"), "w").write("\n".join(lines) + "\n")
    chart(os.path.join(folder, "compare.png"), lines[0], [c for c in CHANNELS if c[0] in ac and c[0] in ours], ac, ours, t0,
          meta["end"])
    print(os.path.join(folder, "compare.png"))


def chart(path, title, cols, ac, ours, t0, t1):
    """A strip a channel, AC's line and ours over the test's time (Pillow)."""
    from PIL import Image, ImageDraw, ImageFont
    W, H, L, R, T = 1400, 150, 150, 20, 40
    img = Image.new("RGB", (W, T + H * len(cols) + 30), "white")
    d = ImageDraw.Draw(img)
    try:
        font = ImageFont.truetype("DejaVuSans.ttf", 14)
    except OSError:
        font = ImageFont.load_default()
    d.text((L, 10), title + "   (AC blue, open-ac red)", fill="black", font=font)
    x0, x1 = -1.0, t1 - t0
    X = lambda t: L + (t - x0) / (x1 - x0) * (W - L - R)
    for k, (col, label, _) in enumerate(cols):
        top = T + k * H
        pts = [(t - t0, v) for t, v in zip(ac["t"], ac[col]) if x0 <= t - t0 <= x1]
        pts2 = [(t - t0, v) for t, v in zip(ours["t"], ours[col]) if x0 <= t - t0 <= x1]
        vs = [v for _, v in pts + pts2] or [0, 1]
        lo, hi = min(vs), max(vs)
        if hi - lo < 1e-9:
            lo, hi = lo - 1, hi + 1
        Y = lambda v: top + H - 12 - (v - lo) / (hi - lo) * (H - 24)
        d.rectangle([L, top + 4, W - R, top + H - 4], outline="#cccccc")
        for t in range(0, int(x1) + 1, 5):
            d.line([(X(t), top + 4), (X(t), top + H - 4)], fill="#eeeeee")
        if lo < 0 < hi:
            d.line([(L, Y(0)), (W - R, Y(0))], fill="#dddddd")
        d.text((8, top + H / 2 - 16), label, fill="black", font=font)
        d.text((8, top + H / 2 + 2), f"{lo:.4g} .. {hi:.4g}", fill="#666666", font=font)
        for series, colour in ((pts, "#3a6ea5"), (pts2, "#d1495b")):
            if len(series) > 1:
                step = max(1, len(series) // 3000)
                d.line([(X(t), Y(v)) for t, v in series[::step]], fill=colour, width=2)
    for t in range(0, int(x1) + 1, 5):
        d.text((X(t) - 6, T + H * len(cols) + 6), f"{t}s", fill="black", font=font)
    img.save(path)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("what", choices=["run", "ours", "compare", "all", "list"])
    p.add_argument("folder", nargs="?")
    p.add_argument("--car", default="abarth500")
    p.add_argument("--test", default="straight", choices=list(TESTS))
    p.add_argument("--out")
    p.add_argument("--abs", default="off", choices=list(AIDS), help="the ABS assist (the folder says it when not off)")
    p.add_argument("--tc", default="off", choices=list(AIDS), help="the traction control assist (likewise)")
    p.add_argument("--ac", default=os.path.join(acc.STEAM, "steamapps/common/assettocorsa"))
    p.add_argument("--joy", type=int, default=0, help="the pad's joystick number in AC (its log lists them)")
    p.add_argument("--limit", type=int, default=400, help="seconds AC may take in all")
    p.add_argument("--app", default=os.path.join(ROOT, "build/open-ac"))
    p.add_argument("--run", default='distrobox enter gt4r --', help="how open-ac is run (its prefix)")
    a = p.parse_args()
    if a.what == "list":
        for name, (layout, fn, _) in TESTS.items():
            print(f"{name} ({layout}): {fn.__doc__}")
        return
    aids = (f"-abs_{a.abs}" if a.abs != "off" else "") + (f"-tc_{a.tc}" if a.tc != "off" else "")
    folder = a.folder or a.out or os.path.join(CACHE, a.car, a.test + aids)
    if a.what in ("run", "all"):
        run_ac(a, folder)
    if a.what in ("ours", "all"):
        run_ours(a, folder)
    if a.what in ("compare", "all"):
        compare(a, folder)


if __name__ == "__main__":
    main()
