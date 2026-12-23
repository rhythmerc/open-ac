#!/usr/bin/env python3
"""The same views along a track in vanilla Assetto Corsa and in open-ac, side by side (Linux, AC under Steam's Proton).

    tools/ac-sweep.py --out <folder> --track <track> [--layout <layout>] [--points 12] [--back] [--views <file>]
                      [--height 1.2] [--car abarth500] [--weather 3_clear] [--sun-angle -48] [--fov 56]
                      [--video SECTION.KEY=VALUE ...] [--ours-only] [--run "distrobox enter gt4r -- xvfb-run -a"]
                      [--app build/open-ac] [--csp] [--content <folder>] [-- <open-ac's own arguments>]

The views are --points places spaced evenly along the layout's AI line, --height metres over it, looking along it (and
--back along it too), or those of a file (a line each: name x y z heading pitch, as open-ac --sweep reads).

AC is run as a copy of its own in ~/.cache/open-ac-vanilla: the install's files as links, without Custom Shaders Patch
(dwrite.dll, extension/), in a Proton prefix of its own, its settings the install's defaults (post-processing off, the
clock stopped). It draws into a headless gamescope and makes no sound. So the player's settings, saves and windows are
never touched, and Content Manager may be open. A Python app moves AC's free camera from view to view (AC's documented
interface: setCameraMode, freeCameraMove..., freeCameraRotate...), starting from the driver's eyes, whose place the
car's data and the shared memory give (both pictures then lie within a pixel or two of each other); F8 takes the pictures. AC is closed afterwards, and after --limit seconds
whatever happens. Only then is open-ac run, so the GPU has one of them at a time.

--csp: AC with Custom Shaders Patch instead, as the player has it, in a copy of its own in ~/.cache/open-ac-csp (the
install's dwrite.dll linked, its extension/ copied, and the player's CSP settings, Documents/Assetto Corsa/cfg/extension,
copied from the install's prefix: so their own install and settings are never written). Its pictures in the same views.
--csp-set file.ini:SECTION.KEY=value: a CSP setting in the copy (as the player would set it), e.g.
state/lua/wfx_impl/base__settings.ini:LINEAR_COLOR_SPACE.DEV_MODE=1. Each run starts from the player's settings again.
--pp-neutral [SECTION.KEY=value]: AC's post-processing on through a filter that adds nothing (no auto exposure, the
linear tonemap, gamma 2.2, no glare, depth of field, sun rays or shimmer): CSP's linear light (WeatherFX's default) is
only drawn with post-processing on; without it CSP lights in display space. With --csp the default, and open-ac drawn
in linear light too, under the Enhanced weather (clear: the sun placed as CSP places it); --csp-display:
post-processing off and open-ac as its preset and the named weather have it.
--content <folder>: a folder with cars/ and tracks/ (a mod unpacked outside the install, open-ac --install-mod --folder)
whose cars and tracks the copy has too, and open-ac is given from there.

The folder gets views.txt, ac/<name>.png, ours/<name>.png, pairs/<name>.png (AC on the left) and sheet.jpg; printed for
each view: the mean difference in levels of 255 and how far ours lies off AC's picture (pixels; needs OpenCV). Nothing is
written in the repository.
"""
import argparse, glob, importlib.util, json, math, os, re, shlex, shutil, signal, struct, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
CSP_SET = []  # --csp-set's
spec = importlib.util.spec_from_file_location("acc", os.path.join(HERE, "ac-compare.py"))
acc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(acc)

def use_copy(csp):
    """The copy's folders: the vanilla one, or (csp) the one with Custom Shaders Patch."""
    global CACHE, GAME, COMPAT, DOCS, APP, CSP
    CSP = csp
    CACHE = os.path.expanduser("~/.cache/open-ac-csp" if csp else "~/.cache/open-ac-vanilla")
    GAME, COMPAT = os.path.join(CACHE, "game"), os.path.join(CACHE, "compat")
    DOCS = os.path.join(COMPAT, "pfx/drive_c/users/steamuser/Documents/Assetto Corsa")
    APP = os.path.join(GAME, "apps/python/openac_cam")


use_copy(False)
WIDTH, HEIGHT = 1600, 900

# Runs the Python in cmd.py whenever it changes and answers in out.txt.
CAMERA_APP = r'''import ac, acsys, os, traceback
HERE = "apps/python/openac_cam/"
last = None
def say(*a):
    with open(HERE + "out.txt", "a") as f:
        f.write(" ".join(str(x) for x in a) + "\n")
G = {"ac": ac, "acsys": acsys, "say": say}
def acMain(version):
    ac.setSize(ac.newApp("openac_cam"), 1, 1)
    say("started")
    return "openac_cam"
def acUpdate(dt):
    global last
    each = G.get("each")  # (a command's per-frame work, if it left one)
    if each:
        try:
            each(dt)
        except Exception:
            G["each"] = None
            say(traceback.format_exc())
    try:
        if not os.path.exists(HERE + "cmd.py"):
            return
        with open(HERE + "cmd.py") as f:
            text = f.read()
        if text == last:
            return
        last = text
        exec(text, G)
        say("done")
    except Exception:
        say(traceback.format_exc())
        say("done")
'''


def vanilla(ac, more=()):
    """The copy: links to the install's files (and the cars and tracks of the folders `more`), its own settings; with
    CSP (use_copy), its dwrite.dll and extension/ too, and the player's CSP settings."""
    for d in ("apps/python", "content/cars", "content/tracks", "system", "crash_logs"):
        os.makedirs(os.path.join(GAME, d), exist_ok=True)
    skip = {"dwrite.dll", "extension", "Manifest.json", "apps", "content", "system", "cfg", "crash_logs", "acs.exe", "steam_appid.txt"}
    def link(names, under):
        for n in names:
            to = os.path.join(GAME, under, n)
            if not os.path.lexists(to):
                os.symlink(os.path.join(ac, under, n), to)
    link([n for n in os.listdir(ac) if n not in skip], "")
    link([n for n in os.listdir(os.path.join(ac, "content")) if n not in ("cars", "tracks")], "content")
    for kind in ("cars", "tracks"):
        for root in (os.path.join(ac, "content"), *more):
            for n in os.listdir(os.path.join(root, kind)) if os.path.isdir(os.path.join(root, kind)) else ():
                to, source = os.path.join(GAME, "content", kind, n), os.path.join(root, kind, n)
                # (a link left by a run with another --content re-pointed: the folders named now win)
                if (os.path.islink(to) and os.readlink(to) != source and root != os.path.join(ac, "content")
                        and not os.path.lexists(os.path.join(ac, "content", kind, n))):
                    os.unlink(to)
                if not os.path.lexists(to):
                    os.symlink(source, to)
    if CSP:
        if not os.path.exists(os.path.join(ac, "dwrite.dll")) or not os.path.isdir(os.path.join(ac, "extension")):
            sys.exit(f"--csp: no Custom Shaders Patch in {ac} (dwrite.dll, extension/)")
        if not os.path.lexists(os.path.join(GAME, "dwrite.dll")):
            os.symlink(os.path.join(ac, "dwrite.dll"), os.path.join(GAME, "dwrite.dll"))
        shutil.copytree(os.path.join(ac, "extension"), os.path.join(GAME, "extension"), dirs_exist_ok=True)
    link([n for n in os.listdir(os.path.join(ac, "system")) if n != "cfg"], "system")
    shutil.copy2(os.path.join(ac, "acs.exe"), os.path.join(GAME, "acs.exe"))
    shutil.copytree(os.path.join(ac, "cfg"), os.path.join(GAME, "cfg"), dirs_exist_ok=True)
    shutil.copytree(os.path.join(ac, "system/cfg"), os.path.join(GAME, "system/cfg"), dirs_exist_ok=True)
    open(os.path.join(GAME, "steam_appid.txt"), "w").write(acc.APP)
    p = os.path.join(GAME, "system/cfg/assetto_corsa.ini")
    text = open(p, errors="replace").read()
    text = re.sub(r"(?m)^ALLOW_FREE_CAMERA=.*", "ALLOW_FREE_CAMERA=1", re.sub(r"(?m)^FORMAT=JPG", "FORMAT=BMP", text))
    open(p, "w").write(text)
    for n in os.listdir(os.path.join(ac, "apps/python")):  # (AC's own, copied: "system" holds what every app's loading
        if n != "openac_cam":                               # needs, and AC clears their caches at the start)
            shutil.copytree(os.path.join(ac, "apps/python", n), os.path.join(GAME, "apps/python", n), dirs_exist_ok=True)
    shutil.rmtree(APP, ignore_errors=True)
    os.makedirs(APP)
    open(os.path.join(APP, "openac_cam.py"), "w").write(CAMERA_APP)
    for d in ("cfg", "screens", "logs"):
        os.makedirs(os.path.join(DOCS, d), exist_ok=True)
    shutil.copytree(os.path.join(ac, "cfg"), os.path.join(DOCS, "cfg"), dirs_exist_ok=True)
    if CSP:  # (a Lua app of ours reading CSP's sun: SUN_APP)
        sun_app = os.path.join(GAME, "apps/lua/openac_sun")
        shutil.rmtree(sun_app, ignore_errors=True)
        os.makedirs(sun_app)
        open(os.path.join(sun_app, "manifest.ini"), "w").write(SUN_MANIFEST)
        open(os.path.join(sun_app, "openac_sun.lua"), "w").write(SUN_APP)
        log = os.path.join(DOCS, "logs/openac_sun.txt")
        if os.path.exists(log):
            os.remove(log)
    if CSP:  # (the player's CSP settings, copied afresh, then --csp-set's)
        shutil.rmtree(os.path.join(DOCS, "cfg/extension"), ignore_errors=True)
        if os.path.isdir(os.path.join(acc.DOCS, "cfg/extension")):
            shutil.copytree(os.path.join(acc.DOCS, "cfg/extension"), os.path.join(DOCS, "cfg/extension"))
        for setting in CSP_SET:
            csp_set(setting)


def csp_set(setting):
    """'file.ini:SECTION.KEY=value': a CSP setting in the copy's Documents/Assetto Corsa/cfg/extension/file.ini (the
    player's overrides of extension/config/file.ini; paths under it as CSP names them, e.g.
    state/lua/wfx_impl/base__settings.ini for WeatherFX's style), the rest of the file kept."""
    m = re.fullmatch(r"([^:]+):([^.=]+)\.([^=]+)=(.*)", setting)
    if not m:
        sys.exit(f"--csp-set {setting}: file.ini:SECTION.KEY=value")
    name, section, key, value = m.groups()
    path = os.path.join(DOCS, "cfg/extension", name)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    lines = open(path, errors="replace").read().splitlines() if os.path.exists(path) else []
    at, inside, done = None, False, False
    for i, line in enumerate(lines):
        t = line.strip()
        if t.startswith("["):
            if inside and not done:
                at = i
                break
            inside = t.upper() == f"[{section.upper()}]"
        elif inside and t.split("=", 1)[0].strip().upper() == key.upper():
            lines[i], done = f"{key}={value}", True
    if not done:
        if inside or any(l.strip().upper() == f"[{section.upper()}]" for l in lines):
            lines.insert(at if at is not None else len(lines), f"{key}={value}")
        else:
            lines += [f"[{section}]", f"{key}={value}"]
    open(path, "w").write("\n".join(lines) + "\n")


# With --csp: what CSP says of its sun, once a second, into Documents/Assetto Corsa/logs/openac_sun.txt (copied to the
# output folder as csp_sun.txt). Through CSP's Lua SDK for apps (MIT): ac.getSim()'s time and light, the track's place.
SUN_MANIFEST = """[ABOUT]
NAME = open-ac sun
AUTHOR = open-ac
VERSION = 1.0
DESCRIPTION = Writes CSP's sun, time and track place for open-ac's harness.

[CORE]
LAZY = NONE
"""
SUN_APP = r"""local lines, wait = {}, 0
local function f(v) return v == nil and 'nil' or tostring(v) end
function script.update(dt)
  wait = wait + ac.getUI().dt
  if wait < 1 then return end
  wait = 0
  local ok, line = pcall(function()
    local s = ac.getSim()
    local d, c = s.lightDirection, ac.getTrackCoordinatesDeg()
    return string.format('seconds %.1f timestamp %s day %s equinox %s explicit_date %s light %.6f %.6f %.6f '
      .. 'sun_angle %s pitch %s heading %s lat %.6f lon %.6f real_heading %s compass_z %s compass_x %s tz %s',
      s.timeTotalSeconds, f(s.timestamp), f(s.dayOfYear), f(s.equinoxSunTrajectory), f(s.explicitDateSet), d.x, d.y, d.z,
      f(ac.getSunAngle()), f(ac.getSunPitchAngle()), f(ac.getSunHeadingAngle()), c.x, c.y, f(ac.getRealTrackHeadingAngle()),
      f(ac.getCompassAngle(vec3(0, 0, 1))), f(ac.getCompassAngle(vec3(1, 0, 0))), f(ac.getTimeZoneOffset()))
  end)
  lines[#lines + 1] = ok and line or ('error ' .. tostring(line))
  io.save(ac.getFolder(ac.FolderID.ACDocuments) .. '/logs/openac_sun.txt', table.concat(lines, '\n') .. '\n')
end
"""


# --pp-neutral's filter: AC's default with nothing of its own (its every key kept: AC stops at one missing); gamma 2.2,
# the display's encoding of CSP's linear light (at 1 its pictures are linear values, far too dark: madrid, 2026-12-15).
PP_NEUTRAL = {"AUTO_EXPOSURE.ENABLED": "0", "HEAT_SHIMMER.ENABLED": "0", "TONEMAPPING.FUNCTION": "0", "TONEMAPPING.GAMMA": "2.2",
              "TONEMAPPING.EXPOSURE": "1", "DOF.ENABLED": "0", "CHROMATIC_ABERRATION.ENABLED": "0", "VIGNETTING.STRENGTH": "0",
              "GLARE.ENABLED": "0", "GODRAYS.ENABLED": "0", "LENSDISTORTION.ENABLED": "0", "AIRYDISC.ENABLED": "0",
              "COLOR.SATURATION": "1", "COLOR.HUE": "0", "COLOR.BRIGHTNESS": "1", "COLOR.CONTRAST": "1", "COLOR.SEPIA": "0"}


def pp_neutral(changes):
    """The copy's system/cfg/ppfilters/openac_neutral.ini: its default.ini with PP_NEUTRAL's values, then `changes`
    (SECTION.KEY=value)."""
    folder = os.path.join(GAME, "system/cfg/ppfilters")
    want = dict(PP_NEUTRAL)
    want.update(c.split("=", 1) for c in changes if c)
    lines, section = [], ""
    for line in open(os.path.join(folder, "default.ini"), errors="replace", newline=""):
        t = line.strip()
        if t.startswith("["):
            section = t[1:t.index("]")]
        elif "=" in t and not t.startswith(";"):
            key = section + "." + t.split("=", 1)[0].strip()
            if key in want:
                line = f"{key.split('.', 1)[1]}={want.pop(key)}" + line[len(line.rstrip("\r\n")):]
        lines.append(line)
    if want:
        sys.exit(f"--pp-neutral: no {', '.join(want)} in AC's default filter")
    open(os.path.join(folder, "openac_neutral.ini"), "w", newline="").write("".join(lines))


class Game:
    """Vanilla AC on a track's grid, its camera ours."""

    process = display = None

    def start(self, a, limit, race=None, sink=None, ready="Starting light"):
        """race: race.ini's text (else one car on the grid); sink: the PulseAudio sink AC plays into (else silent)."""
        signal.signal(signal.SIGALRM, lambda *_: sys.exit(f"AC took more than {limit} s"))
        signal.alarm(limit)
        vanilla(a.ac, a.content)
        if subprocess.run(["pgrep", "-x", "steam"], capture_output=True).returncode != 0:
            sys.exit("AC needs Steam running")
        cfg = os.path.join(DOCS, "cfg")
        open(os.path.join(cfg, "race.ini"), "w").write(race or acc.RACE.format(track=a.track, layout=a.layout, car=a.car, skin=a.skin,
                                                                               weather=a.weather, sun_angle=a.sun_angle))
        left = {"VIDEO.FULLSCREEN": "0", "VIDEO.WIDTH": WIDTH, "VIDEO.HEIGHT": HEIGHT, "VIDEO.REFRESH": "60", "VIDEO.AASAMPLES": "4",
                "VIDEO.ANISOTROPIC": "16", "POST_PROCESS.ENABLED": "0"}
        if a.pp_neutral:
            pp_neutral(a.pp_neutral)
            left.update({"POST_PROCESS.ENABLED": "1", "POST_PROCESS.FILTER": "openac_neutral", "POST_PROCESS.GLARE": "0",
                         "POST_PROCESS.DOF": "0", "POST_PROCESS.RAYS_OF_GOD": "0", "POST_PROCESS.HEAT_SHIMMER": "0",
                         "POST_PROCESS.FXAA": "0"})
        left.update(v.split("=", 1) for v in a.video)
        lines, section = [], ""
        for line in open(os.path.join(a.ac, "cfg/video.ini")):
            key = section + "." + line.split("=")[0].strip()
            if line.startswith("["):
                lines += [f"{k.split('.')[1]}={left.pop(k)}\n" for k in list(left) if k.split(".")[0] == section]
                section = line[1:line.index("]")]
            lines.append(f"{key.split('.')[1]}={left.pop(key)}\n" if key in left else line)
        lines += [f"{k.split('.')[1]}={left.pop(k)}\n" for k in list(left) if k.split(".")[0] == section]
        open(os.path.join(cfg, "video.ini"), "w").write("".join(lines))
        onboard = os.path.join(cfg, "camera_onboard.ini")  # (the copy's own: its free camera keeps the cockpit's FOV)
        if getattr(a, "fov", None) and os.path.exists(onboard):
            text = open(onboard).read()
            open(onboard, "w").write(re.sub(r"(?m)^FOV=.*", f"FOV={a.fov:g}", text))
        assists = os.path.join(cfg, "assists.ini")
        text = open(assists).read()
        open(assists, "w").write(re.sub(r"(?m)^IDEAL_LINE=.*", "IDEAL_LINE=0", text))
        open(os.path.join(cfg, "python.ini"), "w").write("[OPENAC_CAM]\nACTIVE=1\n")
        log = os.path.join(DOCS, "logs/log.txt")
        if os.path.exists(log):
            os.remove(log)
        env = {k: v for k, v in os.environ.items() if k not in ("DISPLAY", "WAYLAND_DISPLAY", "XAUTHORITY")}
        env.update(STEAM_COMPAT_DATA_PATH=COMPAT, STEAM_COMPAT_CLIENT_INSTALL_PATH=acc.STEAM, SteamAppId=acc.APP,
                   SteamGameId=acc.APP, WINEDLLOVERRIDES=("" if sink else "winealsa.drv,winepulse.drv=d;") + ("dwrite=n,b" if CSP else "dwrite=b"))
        if sink:
            env["PULSE_SINK"] = sink
        self.log = os.path.join(CACHE, "gamescope.log")
        size = ["-W", str(WIDTH), "-H", str(HEIGHT), "-w", str(WIDTH), "-h", str(HEIGHT), "-r", "60"]
        self.process = subprocess.Popen(["gamescope", "--backend", "headless", *size, "--", acc.proton(), "run", "./acs.exe"],
                                        cwd=GAME, env=env, stdin=subprocess.DEVNULL, stdout=open(self.log, "w"),
                                        stderr=subprocess.STDOUT, start_new_session=True)
        # In the session: the camera app's answers there, and (a race) the start lights in AC's log.
        self.wait("the session", lambda: os.path.exists(os.path.join(APP, "out.txt")) and (not ready or os.path.exists(log)
                  and ready in open(log, errors="replace").read()), 120)
        self.display = ":" + re.findall(r"Starting Xwayland on :(\d+)", open(self.log, errors="replace").read())[-1]

    def wait(self, what, check, seconds):
        end = time.time() + seconds
        while not check():
            if self.process.poll() is not None:
                raise Quit(f"AC quit while waiting for {what} ({self.log})")
            if time.time() > end:
                sys.exit(f"timed out waiting for {what} ({self.log})")
            time.sleep(0.03)

    def run(self, code):
        out = os.path.join(APP, "out.txt")
        before = os.path.getsize(out)
        answer = lambda: open(out, "rb").read()[before:].decode(errors="replace").replace("\r", "")
        with open(os.path.join(APP, "cmd.tmp"), "w") as f:
            f.write(f"# {time.time()}\n{code}\n")
        os.replace(os.path.join(APP, "cmd.tmp"), os.path.join(APP, "cmd.py"))
        self.wait("the camera app", lambda: "done\n" in answer(), 20)
        if "Traceback" in answer():
            sys.exit(answer())
        return answer()[:-len("done\n")]

    def shot(self, path):
        screens = os.path.join(DOCS, "screens/*")
        for f in glob.glob(screens):
            os.remove(f)
        for _ in range(4):
            subprocess.run(["xdotool", "keydown", "F8", "sleep", "0.08", "keyup", "F8"], env=dict(os.environ, DISPLAY=self.display), check=True)
            end = time.time() + 3
            while time.time() < end:
                found, size = glob.glob(screens), -1
                if found:
                    while size != os.path.getsize(found[0]):
                        size = os.path.getsize(found[0])
                        time.sleep(0.1)
                    from PIL import Image
                    Image.open(found[0]).convert("RGB").save(path)
                    return
                time.sleep(0.03)
        sys.exit("AC took no picture")

    def close(self):
        signal.alarm(0)
        if not self.process:
            return
        subprocess.run([os.path.join(os.path.dirname(acc.proton()), "files/bin/wineserver"), "-k"],
                       env=dict(os.environ, WINEPREFIX=os.path.join(COMPAT, "pfx")), capture_output=True, timeout=20)
        try:
            self.process.wait(10)
        except subprocess.TimeoutExpired:
            os.killpg(self.process.pid, signal.SIGTERM)
            self.process.wait(10)


def eyes(a):
    """The driver's eyes from the centre of gravity and the view's tip in radians (car.ini, as open-ac unpacks it)."""
    out = os.path.join(a.out, "car")
    run_ours(a, [os.path.join(a.ac, "content/cars", a.car), "--unpack", out])
    text = open(os.path.join(out, "car.ini"), errors="replace").read()
    shutil.rmtree(out)
    number = lambda k: re.search(rf"(?m)^{k}\s*=\s*([^;\n]*)", text)
    vec = lambda k: [float(v) for v in number(k).group(1).split(",")] if number(k) else [0.0, 0.0, 0.0]
    return [e + g for e, g in zip(vec("DRIVEREYES"), vec("GRAPHICS_OFFSET"))], math.radians(vec("ON_BOARD_PITCH_ANGLE")[0])


def line_views(a):
    """Places along the AI line (docs/formats/assetto_corsa.md), looking along it."""
    path = os.path.join(content_of(a, "tracks", a.track), "tracks", a.track, a.layout, "ai/fast_lane.ai")
    data = open(path, "rb").read()
    count = struct.unpack_from("<4I", data)[1]
    points = [struct.unpack_from("<3f", data, 16 + 20 * i) for i in range(count)]
    along = [0.0]
    for p, q in zip(points, points[1:]):
        along.append(along[-1] + math.dist(p, q))
    def at(s):
        s = min(max(s, 0), along[-1])
        i = min(next((k for k in range(1, count) if along[k] >= s), count - 1), count - 1)
        t = (s - along[i - 1]) / max(along[i] - along[i - 1], 1e-6)
        return [p + (q - p) * t for p, q in zip(points[i - 1], points[i])]
    views = []
    for k in range(a.points):
        s = along[-1] * (k + 0.5) / a.points
        p, q = at(s - 4), at(s + 8)
        here = at(s)
        heading = math.atan2(q[0] - p[0], q[2] - p[2])
        pitch = math.atan2(q[1] - p[1], math.hypot(q[0] - p[0], q[2] - p[2]))
        for tag, turn in (("", 0.0), ("b", math.pi))[:2 if a.back else 1]:
            views.append((f"{round(s):05d}{tag}", here[0], here[1] + a.height, here[2], heading + turn, -pitch if tag else pitch))
    return views


class Quit(Exception):
    """AC went down while it was loading."""


def content_of(a, kind, name):
    """The content folder that has this car or track: the install's, else one of --content's."""
    for root in (os.path.join(a.ac, "content"), *a.content):
        if os.path.isdir(os.path.join(root, kind, name)):
            return root
    sys.exit(f"no {kind}/{name} in the install nor --content")


def capture(a, views):
    at, tip = eyes(a)
    for left in (2, 1, 0):  # (it sometimes crashes while loading, and loads the next time)
        game = Game()
        try:
            game.start(a, a.limit)
            break
        except Quit as e:
            game.close()
            if not left:
                sys.exit(str(e))
            print(f"{e}: once more")
        except BaseException:
            game.close()
            raise
    try:
        game.run("ac.setCameraMode(acsys.CM.Cockpit)")
        time.sleep(1.5)
        state = json.loads(game.run("import mmap, struct\n"
                                    "f = struct.unpack('100f', mmap.mmap(0, 800, 'acpmf_physics')[:400])\n"
                                    "say(list(f[52:55]) + list(ac.getCarState(0, acsys.CS.WorldPosition)))\n"
                                    "ac.setCameraMode(acsys.CM.Free)"))
        # The free camera starts as the cockpit's: at the driver's eyes, turned as the car, tipped by the car's own angle.
        # x is to the left of a view along +z, so a growing heading turns left, as freeCameraRotateHeading does (the
        # shared memory's heading grows the other way). Each rotation is about the camera's own axes: level first,
        # the last turn undone first (a milliradian left over is a metre a kilometre on).
        h, pitch, roll = -state[0], state[1], state[2]
        left, up, ahead = (math.cos(h), 0.0, -math.sin(h)), (-math.sin(h) * math.sin(pitch), math.cos(pitch), -math.cos(h) * math.sin(pitch)), \
            (math.sin(h) * math.cos(pitch), math.sin(pitch), math.cos(h) * math.cos(pitch))
        pos = [state[3 + i] + at[0] * left[i] + at[1] * up[i] + at[2] * ahead[i] for i in range(3)]
        for turn, by in (("Pitch", -tip), ("Roll", -roll), ("Pitch", -pitch)):
            game.run(f"ac.freeCameraRotate{turn}({by})")
        for name, x, y, z, heading, tilt in views:
            # Level: forward and right are then in the plane.
            dx, dz = x - pos[0], z - pos[2]
            forward, right = dx * math.sin(heading) + dz * math.cos(heading), -dx * math.cos(heading) + dz * math.sin(heading)
            game.run(f"ac.freeCameraRotateHeading({heading - h})")
            game.run(f"ac.freeCameraMoveForward({forward})\n"
                     f"ac.freeCameraMoveRight({right})\nac.freeCameraMoveUpWorld({y - pos[1]})")
            game.run(f"ac.freeCameraRotatePitch({tilt})")
            pos, h = [x, y, z], heading
            time.sleep(a.settle)
            game.shot(os.path.join(a.out, "ac", name + ".png"))
            game.run(f"ac.freeCameraRotatePitch({-tilt})")
    finally:
        game.close()


def run_ours(a, args):
    root = os.path.dirname(HERE)
    subprocess.run(shlex.split(a.run) + [os.path.join(root, a.app), *args], cwd=root, check=True, stdout=subprocess.DEVNULL)


def offset(ours, theirs):
    """How far ours lies off AC's picture, the median of matched features (x, y pixels), or None."""
    try:
        import cv2, numpy as np
    except ImportError:
        return None
    sift = cv2.SIFT_create(3000)
    g = [cv2.cvtColor(np.asarray(i), cv2.COLOR_RGB2GRAY) for i in (theirs, ours)]
    (ka, da), (kb, db) = (sift.detectAndCompute(i, None) for i in g)
    if da is None or db is None or len(ka) < 20 or len(kb) < 20:
        return None
    good = [m for m, n in cv2.BFMatcher().knnMatch(da, db, k=2) if m.distance < 0.7 * n.distance]
    if len(good) < 12:
        return None
    d = np.array([np.subtract(kb[m.trainIdx].pt, ka[m.queryIdx].pt) for m in good])
    return tuple(np.median(d, axis=0))


def compose(a, views):
    from PIL import Image, ImageChops, ImageDraw, ImageStat
    tiles = []
    for name, *_ in views:
        theirs, ours = (Image.open(os.path.join(a.out, d, name + ".png")).convert("RGB") for d in ("ac", "ours"))
        mean = sum(ImageStat.Stat(ImageChops.difference(theirs, ours)).mean) / 3
        off = offset(ours, theirs)
        print(f"{name}  {mean:5.1f} levels apart" + (f", off by {off[0]:+.1f}, {off[1]:+.1f} px" if off else ""))
        pair = Image.new("RGB", (WIDTH * 2, HEIGHT))
        pair.paste(theirs, (0, 0)), pair.paste(ours, (WIDTH, 0))
        pair.save(os.path.join(a.out, "pairs", name + ".png"))
        tile = pair.resize((1280, 360))
        ImageDraw.Draw(tile).text((8, 6), f"{name}   AC | open-ac   {mean:.0f}", fill=(255, 60, 60))
        tiles.append(tile)
    sheet = Image.new("RGB", (1280, 360 * len(tiles)))
    for i, t in enumerate(tiles):
        sheet.paste(t, (0, 360 * i))
    sheet.save(os.path.join(a.out, "sheet.jpg"), quality=88)


def main():
    argv, extra = sys.argv[1:], []
    if "--" in argv:
        argv, extra = argv[:argv.index("--")], argv[argv.index("--") + 1:]
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--out", required=True)
    p.add_argument("--track", required=True)
    p.add_argument("--layout", default="")
    p.add_argument("--points", type=int, default=12)
    p.add_argument("--back", action="store_true")
    p.add_argument("--views")
    p.add_argument("--height", type=float, default=1.2)
    p.add_argument("--car", default="abarth500")
    p.add_argument("--skin", default="")
    p.add_argument("--weather", default="3_clear")
    p.add_argument("--sun-angle", type=float, default=-48)
    p.add_argument("--fov", type=float, default=56, help="both cameras' (AC's free camera keeps the cockpit's: the copy's "
                   "cfg/camera_onboard.ini is given it)")
    p.add_argument("--video", action="append", default=[])
    p.add_argument("--settle", type=float, default=0.4, help="seconds at each view before its picture")
    p.add_argument("--limit", type=int, default=240, help="AC is closed after so many seconds")
    p.add_argument("--ours-only", action="store_true", help="AC's pictures kept, only open-ac's drawn again")
    p.add_argument("--ac", default=os.path.join(acc.STEAM, "steamapps/common/assettocorsa"))
    p.add_argument("--run", default="", help="a command open-ac is run under")
    p.add_argument("--app", default="build/open-ac")
    p.add_argument("--csp", action="store_true", help="AC with Custom Shaders Patch, as the player has it (its own copy)")
    p.add_argument("--content", action="append", default=[], help="a folder with cars/ and tracks/ the copy has too")
    p.add_argument("--pp-neutral", action="append", nargs="?", const="", help="AC's post-processing on with a filter "
                   "of nothing (no auto exposure, the linear tonemap, no effects: CSP's linear light needs it); "
                   "SECTION.KEY=value to change one of the filter's values")
    p.add_argument("--csp-display", action="store_true", help="with --csp: AC's post-processing off (CSP then lights in "
                   "display space) and open-ac as its preset has it; else CSP linear through --pp-neutral, open-ac linear")
    p.add_argument("--csp-set", action="append", default=[], help="file.ini:SECTION.KEY=value, a CSP setting in the copy")
    a = p.parse_args(argv)
    CSP_SET.extend(a.csp_set)
    if a.csp and not a.csp_display and not a.pp_neutral:
        a.pp_neutral = [""]  # (CSP in linear light, as WeatherFX has it by default; open-ac linear too)
    a.content = [os.path.abspath(os.path.expanduser(c)) for c in a.content]
    use_copy(a.csp)
    a.out = os.path.abspath(a.out)
    for d in ("ac", "ours", "pairs"):
        os.makedirs(os.path.join(a.out, d), exist_ok=True)
    if not a.skin:
        a.skin = sorted(os.listdir(os.path.join(content_of(a, "cars", a.car), "cars", a.car, "skins")))[0]
    listed = os.path.join(a.out, "views.txt")
    if a.ours_only and not a.views:
        a.views = listed
    if a.views:
        views = [(r[0], *map(float, r[1:6])) for r in (l.split() for l in open(a.views)) if len(r) >= 6]
    else:
        views = line_views(a)
    open(listed, "w").write("".join("%s %.4f %.4f %.4f %.6f %.6f\n" % v for v in views))
    if not a.ours_only:
        capture(a, views)
        if a.csp and os.path.exists(os.path.join(DOCS, "logs/openac_sun.txt")):
            shutil.copy(os.path.join(DOCS, "logs/openac_sun.txt"), os.path.join(a.out, "csp_sun.txt"))
            print(open(os.path.join(a.out, "csp_sun.txt")).read().strip().splitlines()[-1])
    # (--game: the install's weathers and the rest, the track or car being from a --content folder or not)
    run_ours(a, ["--game", a.ac, "--track", os.path.join(content_of(a, "tracks", a.track), "tracks", a.track), *(["--layout", a.layout] if a.layout else []),
                 "--car", os.path.join(content_of(a, "cars", a.car), "cars", a.car), "--skin", a.skin, "--place", "AC_START_0", "--weather", a.weather, "--sun-angle",
                 str(a.sun_angle), "--cloud-seed", "1", "--no-hud", "--fov", str(a.fov), "--size", f"{WIDTH}x{HEIGHT}", "--sweep", listed,
                 "--shot", os.path.join(a.out, "ours"), *(["--weather-look", "enhanced", "--cloud-cover", "0"] if a.csp and not a.csp_display else []), *extra,
                 *(["--lighting", "linear", "--exposure", "off"] if a.csp and not a.csp_display else [])]) # (as lit: no exposure or curve of ours)
    compose(a, views)
    print(os.path.join(a.out, "sheet.jpg"))


if __name__ == "__main__":
    main()
