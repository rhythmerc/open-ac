#!/usr/bin/env python3
"""Assetto Corsa's own sound over one of the player's replays (Linux, AC under Steam's Proton), recorded from a null
sink so nothing is heard: a reference for open-ac's sound (docs/SOUND.md). With --levels, the game's sound levels for
the run (one kind of sound alone); with --telemetry, the car's state each frame.

    tools/ac-replay-sound.py --replay <replay file> --car <car> [--skin <skin>] --out <folder> [--seconds 120]
                             [--levels ENGINE=0,...] [--telemetry] [--camera-presses 1]
                             [--shot-every 10] [--wait 25]

The replay is one the player recorded (AC keeps the last sessions' in Documents/Assetto Corsa/replay/temp). It is
copied into AC's replay folder under a name of this tool's own and race.ini set to play it ([REPLAY] ACTIVE=1), both
put back once AC is closed. AC is started through Proton on the desktop session's display with its sound on a null
sink. Once it has loaded (--wait seconds after its window appears), with AC's window the active one (refused
otherwise), F1 is pressed --camera-presses times (the cameras, from the replay's own toward the cockpit) and the sound
recorded for --seconds, AC's screenshot (F8) taken every --shot-every seconds to see where the car is. No other key
is sent. The folder gets ac-replay.wav (48 kHz stereo), recording-start.txt (the recording's start on the wall clock),
the screenshots as shot-<seconds>.<ext>, AC's logs, and with --telemetry telemetry.csv (open-ac --sound-from plays
open-ac's sound over it). The app, and any replay AC saves of the session, are taken away again. Nothing is written in
the repository.
"""
import argparse, glob, importlib.util, os, shutil, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("acc", os.path.join(HERE, "ac-compare.py"))
acc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(acc)

SINK = "openac_capture"
NAME = "openac_reference.acreplay"
APP = "openac_log"

# --telemetry: a Python app of this tool's own, run by AC each frame, writing the car's state (its CarState values
# by their names in AC's Python interface, those it has) with the wall clock, to line up with the recording.
LOGGER = r'''import ac, acsys, time
NAMES = ["SpeedKMH", "RPM", "Gear", "Gas", "Brake", "Steer", "WorldPosition", "Velocity", "Load", "SuspensionTravel",
         "SlipAngle", "SlipRatio", "NdSlip", "WheelAngularSpeed", "TyreRadius"]
out = None
fields = []
frames = 0
def acMain(version):
    global out, fields
    app = ac.newApp("openac_log")
    ac.setSize(app, 1, 1)
    fields = [(n, getattr(acsys.CS, n)) for n in NAMES if hasattr(acsys.CS, n)]
    out = open("apps/python/openac_log/telemetry.csv", "w")
    out.write("wall,dt," + ",".join(n for n, _ in fields) + "\n")
    return "openac_log"
def text(v):
    if isinstance(v, (tuple, list)):
        return " ".join(text(x) for x in v)
    if isinstance(v, float):
        return "%.5g" % v
    return str(v)
def acUpdate(dt):
    global frames
    if out is None:
        return
    row = []
    for n, c in fields:
        try:
            row.append(text(ac.getCarState(0, c)))
        except Exception:
            row.append("")
    out.write("%.4f,%.5f," % (time.time(), dt) + ",".join(row) + "\n")
    frames += 1
    if frames % 60 == 0:
        out.flush()
def acShutdown():
    if out is not None:
        out.close()
'''


def set_replay(race, name):
    """race.ini's text with [REPLAY] ACTIVE=1 and FILENAME=name (the section added when missing)."""
    out, section, done = [], None, False
    for line in race.splitlines():
        s = line.strip()
        if s.startswith("[") and s.endswith("]"):
            if section == "REPLAY" and not done:
                out.insert(len(out), f"FILENAME={name}\nACTIVE=1")
                done = True
            section = s[1:-1].upper()
            out.append(line)
            continue
        if section == "REPLAY" and s.split("=")[0].strip().upper() in ("FILENAME", "ACTIVE"):
            continue
        out.append(line)
    if section == "REPLAY" and not done:
        out.append(f"FILENAME={name}\nACTIVE=1")
        done = True
    if not done:
        out.append(f"\n[REPLAY]\nFILENAME={name}\nACTIVE=1")
    return "\n".join(out) + "\n"


def replay_header(path):
    """The replay's weather, track and layout: after its version (4 bytes) and recording rate (8), each a 4-byte
    length and its text (read so from AC's own replays)."""
    import struct
    data = open(path, "rb").read(512)
    at, out = 12, []
    for _ in range(3):
        n = struct.unpack_from("<I", data, at)[0]
        out.append(data[at + 4: at + 4 + n].decode("latin-1"))
        at += 4 + n
    return out


def set_key(race, section, key, value):
    """race.ini's text with section's key set to value (added to the section when missing)."""
    out, cur, done = [], None, False
    lines = race.splitlines()
    for i, line in enumerate(lines):
        s = line.strip()
        if s.startswith("[") and s.endswith("]"):
            if cur == section and not done:
                out.append(f"{key}={value}")
                done = True
            cur = s[1:-1].upper()
        elif cur == section and s.split("=")[0].strip().upper() == key:
            if not done:
                out.append(f"{key}={value}")
                done = True
            continue
        out.append(line)
    if not done:
        out.append(f"{key}={value}" if cur == section else f"[{section}]\n{key}={value}")
    return "\n".join(out) + "\n"


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--replay", required=True, help="the replay to play")
    p.add_argument("--out", required=True)
    p.add_argument("--seconds", type=float, default=120)
    p.add_argument("--camera-presses", type=int, default=1)
    p.add_argument("--shot-every", type=float, default=10)
    p.add_argument("--wait", type=float, default=25)
    p.add_argument("--car", required=True, help="the replay's car (its folder's name)")
    p.add_argument("--skin", default="", help="its skin")
    p.add_argument("--levels", default="",
                   help="cfg/audio.ini [LEVELS] for the run, e.g. ENGINE=0,TYRES=0,SURFACES=0 (wind alone)")
    p.add_argument("--telemetry", action="store_true", help="the car's state each frame, by a Python app of our own")
    p.add_argument("--filename", choices=("stem", "name", "path"), default="name",
                   help="race.ini's FILENAME: the copy's name without its extension, with it, or its Windows path")
    a = p.parse_args()
    os.makedirs(a.out, exist_ok=True)
    env = acc.desktop_env()
    ac = os.path.join(acc.STEAM, "steamapps/common/assettocorsa")
    cfg = os.path.join(acc.DOCS, "cfg")
    race = os.path.join(cfg, "race.ini")
    video = os.path.join(cfg, "video.ini")
    replay_dir = os.path.join(acc.DOCS, "replay")
    replay = os.path.join(replay_dir, NAME)
    audio = os.path.join(cfg, "audio.ini")
    python = os.path.join(cfg, "python.ini")
    app_dir = os.path.join(ac, "apps/python", APP)
    if a.telemetry and os.path.exists(app_dir):
        sys.exit(f"{app_dir} is there already: not touched")
    # AC keeps the last sessions' replays (cfg/replay.ini [AUTOSAVE]) in replay/temp: a session of ours could push
    # out the player's. Those there now are put back afterwards, and any new one taken away.
    temp_dir = os.path.join(replay_dir, "temp")
    kept = {}
    if os.path.isdir(temp_dir):
        for n in os.listdir(temp_dir):
            if os.path.isfile(os.path.join(temp_dir, n)):
                kept[n] = open(os.path.join(temp_dir, n), "rb").read()
    saved = {}
    for f in (race, video, audio, python):
        if os.path.exists(f):
            saved[f] = open(f, "rb").read()
    module = subprocess.run(["pactl", "load-module", "module-null-sink", f"sink_name={SINK}",
                             "sink_properties=device.description=open-ac-capture"],
                            capture_output=True, text=True, check=True).stdout.strip()
    rec = None
    try:
        os.makedirs(replay_dir, exist_ok=True)
        shutil.copyfile(a.replay, replay)
        windows = "C:\\users\\steamuser\\Documents\\Assetto Corsa\\replay\\" + NAME
        filename = {"stem": os.path.splitext(NAME)[0], "name": NAME, "path": windows}[a.filename]
        # The session as the replay's: its weather, track and layout, the car.
        weather, track, layout = replay_header(a.replay)
        text = set_replay(saved.get(race, b"").decode("utf-8", "replace"), filename)
        for section, key, value in (("RACE", "TRACK", track), ("RACE", "CONFIG_TRACK", layout), ("RACE", "MODEL", a.car),
                                    ("RACE", "CARS", "1"), ("CAR_0", "MODEL", a.car), ("CAR_0", "SKIN", a.skin),
                                    ("WEATHER", "NAME", weather)):
            text = set_key(text, section, key, value)
        print(f"replay: {track} {layout or '(no layout)'}, {weather}, {a.car}")
        open(race, "w").write(text)
        if a.levels:
            text = saved.get(audio, b"[LEVELS]\n").decode("utf-8", "replace")
            for kv in a.levels.split(","):
                k, v = kv.split("=")
                text = set_key(text, "LEVELS", k.strip().upper(), v.strip())
            open(audio, "w").write(text)
        if a.telemetry:
            os.makedirs(app_dir)
            open(os.path.join(app_dir, APP + ".py"), "w").write(LOGGER)
            open(python, "w").write(set_key(saved.get(python, b"").decode("utf-8", "replace"), APP.upper(), "ACTIVE", "1"))
        lines = []
        for line in open(os.path.join(ac, "cfg/video.ini")):
            if line.startswith("FULLSCREEN="):
                line = f"FULLSCREEN=0\nWIDTH={acc.WIDTH}\nHEIGHT={acc.HEIGHT}\nREFRESH=60\n"
            lines.append(line)
        open(video, "w").write("".join(lines))
        if acc.ac_running():
            acc.stop_ac()
        log = os.path.join(acc.DOCS, "logs/log.txt")
        if os.path.exists(log):
            os.remove(log)
        penv = dict(env, STEAM_COMPAT_DATA_PATH=acc.PREFIX, STEAM_COMPAT_CLIENT_INSTALL_PATH=acc.STEAM,
                    SteamAppId=acc.APP, SteamGameId=acc.APP, PULSE_SINK=SINK)
        subprocess.Popen([acc.proton(), "run", "./acs.exe"], cwd=ac, env=penv, stdout=subprocess.DEVNULL,
                         stderr=subprocess.DEVNULL, stdin=subprocess.DEVNULL, start_new_session=True)
        acc.wait("AC to start", acc.ac_running, 60, started=False)
        acc.wait("AC's window", lambda: acc.ac_window(env), 120)
        time.sleep(a.wait)
        if subprocess.run(["pgrep", "-x", "ydotoold"], capture_output=True).returncode != 0:
            subprocess.Popen(["ydotoold", f"--socket-path={env['YDOTOOL_SOCKET']}",
                              f"--socket-own={os.getuid()}:{os.getgid()}"], env=env, stdout=subprocess.DEVNULL,
                             stderr=subprocess.DEVNULL, start_new_session=True)
            for _ in range(20):
                if os.path.exists(env["YDOTOOL_SOCKET"]):
                    break
                time.sleep(0.5)
        for _ in range(a.camera_presses):
            acc.press(env, acc.KEY_F1)
            time.sleep(1)
        wav = os.path.join(a.out, "ac-replay.wav")
        rec = subprocess.Popen(["parecord", "-d", f"{SINK}.monitor", "--file-format=wav", "--rate=48000",
                                "--channels=2", "--format=s16le", wav])
        start = time.time()
        open(os.path.join(a.out, "recording-start.txt"), "w").write(f"{start:.4f}\n")
        screens = os.path.join(acc.DOCS, "screens")
        next_shot = 0.0
        while time.time() - start < a.seconds:
            t = time.time() - start
            if a.shot_every > 0 and t >= next_shot:
                before = set(glob.glob(os.path.join(screens, "*")))
                acc.press(env, acc.KEY_F8)
                try:
                    acc.wait("AC's screenshot", lambda: set(glob.glob(os.path.join(screens, "*"))) - before, 10)
                    time.sleep(0.5)
                    shot = sorted(set(glob.glob(os.path.join(screens, "*"))) - before, key=os.path.getmtime)[-1]
                    os.replace(shot, os.path.join(a.out, f"shot-{t:05.1f}{os.path.splitext(shot)[1]}"))
                except SystemExit:
                    pass
                next_shot += a.shot_every
            time.sleep(0.2)
    finally:
        if rec:
            rec.terminate()
            rec.wait()
        acc.stop_ac()
        subprocess.run(["pactl", "unload-module", module])
        for f, data in saved.items():
            open(f, "wb").write(data)
        if os.path.exists(replay):
            os.remove(replay)
        if os.path.isdir(temp_dir):
            for n in os.listdir(temp_dir):
                if n not in kept and os.path.isfile(os.path.join(temp_dir, n)):
                    os.remove(os.path.join(temp_dir, n))
            for n, data in kept.items():
                if not os.path.exists(os.path.join(temp_dir, n)):
                    open(os.path.join(temp_dir, n), "wb").write(data)
        if a.telemetry and os.path.isdir(app_dir):
            csv = os.path.join(app_dir, "telemetry.csv")
            if os.path.exists(csv):
                shutil.copyfile(csv, os.path.join(a.out, "telemetry.csv"))
            shutil.rmtree(app_dir)
        py_log = os.path.join(acc.DOCS, "logs/py_log.txt")
        if os.path.exists(py_log):
            shutil.copyfile(py_log, os.path.join(a.out, "py_log.txt"))
        log = os.path.join(acc.DOCS, "logs/log.txt")
        if os.path.exists(log):
            shutil.copyfile(log, os.path.join(a.out, "ac-log.txt"))
    print("done:", sorted(os.listdir(a.out)))


main()
