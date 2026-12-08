#!/usr/bin/env python3
"""The same view in Assetto Corsa and in open-ac, one above the other (Linux, AC under Steam's Proton).

    tools/ac-compare.py --out <folder> [--track magione] [--car abarth500] [--skin <name>] [--weather 3_clear]
                        [--sun-angle -48] [--post-process] [--video SECTION.KEY=VALUE ...] [--fov <degrees>] [--ac <assettocorsa folder>] [--run "distrobox enter gt4r --"]

It writes AC's race (one car on the grid, the clock stopped) and windowed 1600x900 video settings, its post-processing
off unless --post-process (open-ac draws the weather's light without it: its auto exposure and tone curve change the
whole picture) and any --video settings in place (e.g. CUBEMAP.FACES_PER_FRAME=6), into the Proton prefix's Documents/Assetto Corsa/cfg (the video file there, if any, put back once AC is closed), starts
acs.exe through Proton on the desktop session's display and waits for the start lights. With AC's window the active
one (refused otherwise), it presses F1 (the cockpit camera) and F8 (AC's screenshot) through ydotool, then closes AC.
open-ac renders the same place, car and skin from the driver's eyes at the same size (--run: a command it is run
under, e.g. a distrobox). The folder gets ac.jpg, open-ac.png and compare.png (AC on top). Nothing is written in the
repository.
"""
import argparse, glob, os, shlex, subprocess, sys, time

HOME = os.path.expanduser("~")
STEAM = os.path.join(HOME, ".local/share/Steam")
APP = "244210"
PREFIX = os.path.join(STEAM, "steamapps/compatdata", APP)
DOCS = os.path.join(PREFIX, "pfx/drive_c/users/steamuser/Documents/Assetto Corsa")
KEY_F1, KEY_F8 = 59, 66  # Linux input key codes
WIDTH, HEIGHT = 1600, 900

RACE = """[RACE]
TRACK={track}
CONFIG_TRACK={layout}
MODEL={car}
MODEL_CONFIG=
CARS=1
AI_LEVEL=100
FIXED_SETUP=0
PENALTIES=0
RACE_LAPS=5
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

[SESSION_0]
NAME=Race
TYPE=3
LAPS=5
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

[OPTIONS]
USE_MPH=0

[DYNAMIC_TRACK]
SESSION_START=100
SESSION_TRANSFER=100
RANDOMNESS=0
LAP_GAIN=1

[BENCHMARK]
ACTIVE=0
"""


def desktop_env():
    env = dict(os.environ)
    run = f"/run/user/{os.getuid()}"
    auth = sorted(glob.glob(f"{run}/xauth_*"))
    env.update(DISPLAY=env.get("DISPLAY") or ":0", WAYLAND_DISPLAY=env.get("WAYLAND_DISPLAY") or "wayland-1",
               XDG_RUNTIME_DIR=run, YDOTOOL_SOCKET=f"{run}/.ydotool_socket")
    if auth and not env.get("XAUTHORITY"):
        env["XAUTHORITY"] = auth[0]
    return env


def proton():
    for name in ("Proton 11.0", "Proton - Experimental", "Proton 10.0", "Proton 9.0 (Beta)"):
        p = os.path.join(STEAM, "steamapps/common", name, "proton")
        if os.path.exists(p):
            return p
    sys.exit("no Proton found under steamapps/common")


def ac_running():
    return subprocess.run(["pgrep", "-x", "acs.exe"], capture_output=True).returncode == 0


def stop_ac():
    wineserver = os.path.join(os.path.dirname(proton()), "files/bin/wineserver")
    subprocess.run([wineserver, "-k"], env=dict(os.environ, WINEPREFIX=os.path.join(PREFIX, "pfx")))
    for _ in range(60):
        if not ac_running():
            return
        time.sleep(0.5)


def wait(what, check, seconds, started=True):
    end = time.time() + seconds
    while time.time() < end:
        if check():
            return
        if started and not ac_running():
            sys.exit(f"AC quit while waiting for {what}")
        time.sleep(1)
    sys.exit(f"timed out waiting for {what}")


def ac_window(env):
    r = subprocess.run(["xdotool", "search", "--name", "^Assetto Corsa$"], env=env, capture_output=True, text=True)
    return r.stdout.split()[0] if r.stdout.split() else None


def ac_focused(env):
    r = subprocess.run(["xdotool", "getactivewindow", "getwindowname"], env=env, capture_output=True, text=True)
    return r.stdout.strip() == "Assetto Corsa"


def press(env, code):
    if not ac_focused(env):
        sys.exit("AC's window is not the active one: no key sent")
    subprocess.run(["ydotool", "key", f"{code}:1", f"{code}:0"], env=env, check=True, capture_output=True)


def capture(a, env):
    os.makedirs(os.path.join(DOCS, "cfg"), exist_ok=True)
    with open(os.path.join(DOCS, "cfg/race.ini"), "w") as f:
        f.write(RACE.format(track=a.track, layout=a.layout, car=a.car, skin=a.skin, weather=a.weather,
                            sun_angle=a.sun_angle))
    video = os.path.join(DOCS, "cfg/video.ini")
    kept = video + ".before-ac-compare"
    if os.path.exists(video) and not os.path.exists(kept):
        os.replace(video, kept)
    lines, section, overrides = [], "", {}
    for v in a.video:
        name, value = v.split("=", 1)
        sec, key = name.split(".", 1)
        overrides.setdefault(sec, {})[key] = value
    for line in open(os.path.join(a.ac, "cfg/video.ini")):
        if line.startswith("["):
            section = line.strip()
        if line.startswith("FULLSCREEN="):
            line = f"FULLSCREEN=0\nWIDTH={WIDTH}\nHEIGHT={HEIGHT}\nREFRESH=60\n"
        elif section == "[POST_PROCESS]" and line.startswith("ENABLED="):
            line = f"ENABLED={1 if a.post_process else 0}\n"
        elif section[1:-1] in overrides and line.split("=", 1)[0].strip() in overrides[section[1:-1]]:
            key = line.split("=", 1)[0].strip()
            line = f"{key}={overrides[section[1:-1]][key]}\n"
        lines.append(line)
    open(video, "w").write("".join(lines))
    onboard = os.path.join(DOCS, "cfg/camera_onboard.ini")
    onboard_kept = onboard + ".before-ac-compare"
    if a.fov and os.path.exists(onboard):
        if not os.path.exists(onboard_kept):
            os.replace(onboard, onboard_kept)
        text = "".join(f"FOV={a.fov:g}\n" if l.startswith("FOV=") else l for l in open(onboard_kept))
        open(onboard, "w").write(text)

    if ac_running():
        stop_ac()
    log = os.path.join(DOCS, "logs/log.txt")
    if os.path.exists(log):
        os.remove(log)
    penv = dict(env, STEAM_COMPAT_DATA_PATH=PREFIX, STEAM_COMPAT_CLIENT_INSTALL_PATH=STEAM, SteamAppId=APP,
                SteamGameId=APP)
    subprocess.Popen([proton(), "run", "./acs.exe"], cwd=a.ac, env=penv, stdout=subprocess.DEVNULL,
                     stderr=subprocess.DEVNULL, stdin=subprocess.DEVNULL, start_new_session=True)
    try:
        wait("AC to start", ac_running, 60, started=False)
        wait("AC's window", lambda: ac_window(env), 120)
        wait("the start lights", lambda: os.path.exists(log) and "Starting light" in open(log, errors="replace").read(),
             300)
        time.sleep(3)
        if subprocess.run(["pgrep", "-x", "ydotoold"], capture_output=True).returncode != 0:
            subprocess.Popen(["ydotoold", f"--socket-path={env['YDOTOOL_SOCKET']}",
                              f"--socket-own={os.getuid()}:{os.getgid()}"], env=env, stdout=subprocess.DEVNULL,
                             stderr=subprocess.DEVNULL, start_new_session=True)
            for _ in range(20):
                if os.path.exists(env["YDOTOOL_SOCKET"]):
                    break
                time.sleep(0.5)
        screens = os.path.join(DOCS, "screens")
        before = set(glob.glob(os.path.join(screens, "*")))
        press(env, KEY_F1)
        time.sleep(3)
        press(env, KEY_F8)
        wait("AC's screenshot", lambda: set(glob.glob(os.path.join(screens, "*"))) - before, 20)
        time.sleep(1)
        shot = sorted(set(glob.glob(os.path.join(screens, "*"))) - before, key=os.path.getmtime)[-1]
    finally:
        stop_ac()
        if os.path.exists(kept):
            os.replace(kept, video)
        else:
            os.remove(video)
        if os.path.exists(onboard_kept):
            os.replace(onboard_kept, onboard)
    out = os.path.join(a.out, "ac" + os.path.splitext(shot)[1])
    os.replace(shot, out)
    return out


def render(a, env):
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out = os.path.join(a.out, "open-ac.png")
    content = os.path.join(a.ac, "content")
    args = [os.path.join(root, "build/open-ac"), "--track", os.path.join(content, "tracks", a.track),
            "--car", os.path.join(content, "cars", a.car), "--skin", a.skin, "--cockpit", "--shot", out,
            "--shot-frame", "30", "--weather", a.weather, "--sun-angle", str(a.sun_angle), "--cloud-seed", "1"]
    if a.fov:
        args += ["--fov", str(a.fov)]
    if a.layout:
        args += ["--layout", a.layout]
    cmd = shlex.split(a.run) + ["env", f"DISPLAY={env['DISPLAY']}", f"WAYLAND_DISPLAY={env['WAYLAND_DISPLAY']}",
                                f"XDG_RUNTIME_DIR={env['XDG_RUNTIME_DIR']}"] + args
    subprocess.run(cmd, cwd=root, check=True, stdout=subprocess.DEVNULL)
    return out


def compose(ac_shot, ours, out):
    from PIL import Image, ImageDraw
    a = Image.open(ac_shot).convert("RGB")
    b = Image.open(ours).convert("RGB").resize(a.size)
    w, h = a.size
    sheet = Image.new("RGB", (w, h * 2))
    sheet.paste(a, (0, 0))
    sheet.paste(b, (0, h))
    d = ImageDraw.Draw(sheet)
    for y, label in ((0, "Assetto Corsa"), (h, "open-ac")):
        d.rectangle((0, y, 130, y + 22), fill=(0, 0, 0))
        d.text((8, y + 5), label, fill=(255, 255, 255))
    sheet.save(out)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--out", required=True)
    p.add_argument("--track", default="magione")
    p.add_argument("--layout", default="")
    p.add_argument("--car", default="abarth500")
    p.add_argument("--skin", default="")
    p.add_argument("--weather", default="3_clear")
    p.add_argument("--sun-angle", type=float, default=-48)
    p.add_argument("--post-process", action="store_true", help="AC's post-processing on (its video settings' default)")
    p.add_argument("--video", action="append", default=[], help="SECTION.KEY=VALUE: one of AC's video settings")
    p.add_argument("--fov", type=float, default=0, help="the cockpit view's height in degrees, in both (AC's "
                   "camera_onboard.ini FOV, put back afterwards)")
    p.add_argument("--ac", default=os.path.join(STEAM, "steamapps/common/assettocorsa"))
    p.add_argument("--run", default="", help="a command open-ac is run under")
    p.add_argument("--ours-only", action="store_true", help="only render open-ac's picture again")
    a = p.parse_args()
    if not a.skin:
        skins = sorted(os.listdir(os.path.join(a.ac, "content/cars", a.car, "skins")))
        a.skin = skins[0] if skins else ""
    os.makedirs(a.out, exist_ok=True)
    env = desktop_env()
    found = sorted(glob.glob(os.path.join(a.out, "ac.*")))
    if not a.ours_only and os.path.exists(os.path.join(a.ac, "dwrite.dll")):
        # AC would not be vanilla, and this writes the player's race.ini and closes everything in AC's prefix.
        sys.exit("Custom Shaders Patch is installed: use tools/ac-sweep.py, which runs a vanilla copy of its own")
    ac_shot = found[0] if a.ours_only and found else capture(a, env)
    ours = render(a, env)
    compose(ac_shot, ours, os.path.join(a.out, "compare.png"))
    print(os.path.join(a.out, "compare.png"))


if __name__ == "__main__":
    main()
