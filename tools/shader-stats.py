#!/usr/bin/env python3
"""The Quest's own count of registers and instructions in forms of the eyes' shader (docs/PLAN.md, "The eyes'
registers, by the driver").

    tools/shader-stats.py [--samples n] [--mesa <mesa build>] [--source <dir>] <name>=<DEFINE+DEFINE...>[@<switch>=<n>,...] ...
    e.g. tools/shader-stats.py low=LIGHTS_LOW cut=LIGHTS_LOW+CUTOUT unlit=NO_LIGHTS dry=LIGHTS_LOW@wet=0,haze=0

Each form is forward.frag compiled as compile_shaders.py does, with those definitions; tools/shader_stats.c, built with
the NDK (ANDROID_NDK_HOME: in the melee-xr box, after ~/projects/xr-toolchain/env.sh), makes the eyes' pipeline of it
on the headset over adb (in /data/local/tmp/shader-stats, not the app) and prints its fragment shader's statistics.
Not while the app is being timed: it uses the headset's GPU driver.

--mesa: on the PC instead, by Mesa's Vulkan driver for Adreno (Turnip) on a fake Adreno 740, the Quest 3's GPU (its
drm-shim): no headset, and another compiler than Qualcomm's, so its counts are its own (docs/PLAN.md "The eyes'
registers, by Mesa's compiler", how to build it). Its columns: waves at once a core, registers (vec4, full and half
together), instructions, conversions between half and full, texture reads. --source: another forward.frag's folder
(another version of it, to compare).

After @, the drive's switches given to the form as the renderer does (render::ShaderSwitches: forward.frag's
specialization constants): linear 0|1|2, shadows, reflection, wet, haze 0|2 (2, as compiled: read from the uniforms), curves
0..31 (the exposure's, expose.glsl kCurves; 31 as compiled).
"""
import argparse, os, pathlib, struct, subprocess, tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
SHADERS = ROOT / "src/openac/render/shaders"
REMOTE = "/data/local/tmp/shader-stats"
# (the driver's statistic, the column's heading)
COLUMNS = [("Instruction count all", "instr"), ("ALU instruction count 32bit", "alu32"), ("ALU instruction count 16bit", "alu16"),
           ("Complex instruction count", "complex"), ("Texture read instruction count", "tex"),
           ("Full precision register footprint per shader instance", "full"),
           ("Half precision register footprint per shader instance", "half")]


SWITCHES = {"linear": 0, "shadows": 1, "reflection": 2, "wet": 3, "haze": 4, "curves": 5}  # forward.frag's constant_id


def specialize(path, values):
    """The module's specialization constants given these values (as render/spirv_specialize.cpp does)."""
    w = list(struct.unpack(f"<{path.stat().st_size // 4}I", path.read_bytes()))
    ids = {}
    i = 5
    while i < len(w):
        n, op = w[i] >> 16, w[i] & 0xffff
        if op == 71 and n >= 4 and w[i + 2] == 1:  # OpDecorate SpecId
            ids[w[i + 1]] = w[i + 3]
        i += n
    i = 5
    while i < len(w):
        n, op = w[i] >> 16, w[i] & 0xffff
        if op == 50 and n == 4 and ids.get(w[i + 2]) in values:  # OpSpecConstant
            w[i + 3] = values[ids[w[i + 2]]] & 0xffffffff
        i += n
    path.write_bytes(struct.pack(f"<{len(w)}I", *w))


def spirv(source, defines, out, folder=None):
    raw = out.with_suffix(".raw")
    switches = {}
    if defines and "@" in defines[-1]:
        defines[-1], _, given = defines[-1].partition("@")
        for g in given.split(","):
            k, _, v = g.partition("=")
            switches[SWITCHES[k]] = int(v)
    subprocess.run(["glslangValidator", "-V", "--target-env", "vulkan1.1", *[f"-D{d}" for d in defines if d], "-o", str(raw),
                    str(pathlib.Path(folder or SHADERS) / source)], check=True, stdout=subprocess.DEVNULL)
    subprocess.run(["spirv-opt", "-O", str(raw), "-o", str(out)], check=True)
    if switches:
        specialize(out, switches)


MESA_COLUMNS = [("Max Waves Per Core", "waves"), ("Registers used", "regs"), ("Instruction Count", "instr"),
                ("COV Count", "cov"), ("cat5 instructions", "tex")]


def mesa(a):
    """The forms' statistics by Turnip on drm-shim, here."""
    build = pathlib.Path(a.mesa).resolve()
    env = dict(os.environ, VK_ICD_FILENAMES=str(build / "src/freedreno/vulkan/freedreno_devenv_icd.x86_64.json"),
               LD_PRELOAD=str(build / "src/freedreno/drm-shim/libfreedreno_noop_drm_shim.so"), FD_GPU_ID="740")
    with tempfile.TemporaryDirectory() as tmp:
        t = pathlib.Path(tmp)
        subprocess.run(["cc", "-O1", "-o", str(t / "shader_stats"), str(ROOT / "tools/shader_stats.c"), "-lvulkan"], check=True)
        spirv("forward.vert", ["MULTIVIEW"], t / "vert.spv")
        print(f"{'form':<16}" + "".join(f"{h:>8}" for _, h in MESA_COLUMNS))
        for f in a.forms:
            name, _, defs = f.partition("=")
            spirv("forward.frag", defs.split("+"), t / f"{name}.spv", a.source)
            out = subprocess.run([str(t / "shader_stats"), str(t / "vert.spv"), str(t / f"{name}.spv"), str(a.samples)], env=env,
                                 capture_output=True, text=True).stdout
            stats, part = {}, None
            for line in out.splitlines():
                if line.startswith("== "):
                    part = "FS (fragment)" in line
                elif part and ": " in line:
                    key, _, value = line.strip().rpartition(": ")
                    stats[key] = value
            print(f"{name:<16}" + "".join(f"{stats.get(k, '?'):>8}" for k, _ in MESA_COLUMNS))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--samples", type=int, default=2)
    ap.add_argument("--mesa", help="a Mesa build with Turnip and its drm-shim: the counts here, not on the headset")
    ap.add_argument("--source", help="forward.frag's folder (another version of it)")
    ap.add_argument("forms", nargs="+")
    a = ap.parse_args()
    if a.mesa:
        return mesa(a)
    ndk = os.environ.get("ANDROID_NDK_HOME")
    if not ndk:
        raise SystemExit("ANDROID_NDK_HOME is not set (source ~/projects/xr-toolchain/env.sh in the melee-xr box)")
    cc = pathlib.Path(ndk) / "toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android29-clang"
    with tempfile.TemporaryDirectory() as tmp:
        t = pathlib.Path(tmp)
        subprocess.run([str(cc), "-O1", "-o", str(t / "shader_stats"), str(ROOT / "tools/shader_stats.c"), "-lvulkan"], check=True)
        spirv("forward.vert", ["MULTIVIEW"], t / "vert.spv")
        forms = []
        for f in a.forms:
            name, _, defs = f.partition("=")
            spirv("forward.frag", defs.split("+"), t / f"{name}.spv", a.source)
            forms.append(name)
        subprocess.run(["adb", "shell", "mkdir", "-p", REMOTE], check=True)
        subprocess.run(["adb", "push", str(t / "shader_stats"), str(t / "vert.spv"), *[str(t / f"{n}.spv") for n in forms], REMOTE],
                       check=True, stdout=subprocess.DEVNULL)
    print(f"{'form':<16}" + "".join(f"{h:>9}" for _, h in COLUMNS))
    for n in forms:
        out = subprocess.run(["adb", "shell", f"cd {REMOTE} && chmod +x shader_stats && ./shader_stats vert.spv {n}.spv {a.samples}"],
                             capture_output=True, text=True).stdout
        stats, part = {}, -1
        for line in out.splitlines():
            if line.startswith("== "):
                part += 1
            elif part == 1 and ": " in line and "(Binning Pass)" not in line:
                key, _, value = line.strip().rpartition(": ")
                stats[key] = value
        print(f"{n:<16}" + "".join(f"{stats.get(k, '?'):>9}" for k, _ in COLUMNS))


if __name__ == "__main__":
    main()
