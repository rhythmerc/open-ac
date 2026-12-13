#!/usr/bin/env python3
"""The Quest's own count of registers and instructions in forms of the eyes' shader (docs/PLAN.md, "The eyes'
registers, by the driver").

    tools/shader-stats.py [--samples n] <name>=<DEFINE+DEFINE...> ...
    e.g. tools/shader-stats.py low=LIGHTS_LOW cut=LIGHTS_LOW+CUTOUT unlit=NO_LIGHTS

Each form is forward.frag compiled as compile_shaders.py does, with those definitions; tools/shader_stats.c, built with
the NDK (ANDROID_NDK_HOME: in the melee-xr box, after ~/projects/xr-toolchain/env.sh), makes the eyes' pipeline of it
on the headset over adb (in /data/local/tmp/shader-stats, not the app) and prints its fragment shader's statistics.
Not while the app is being timed: it uses the headset's GPU driver.
"""
import argparse, os, pathlib, subprocess, tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
SHADERS = ROOT / "src/openac/render/shaders"
REMOTE = "/data/local/tmp/shader-stats"
# (the driver's statistic, the column's heading)
COLUMNS = [("Instruction count all", "instr"), ("ALU instruction count 32bit", "alu32"), ("ALU instruction count 16bit", "alu16"),
           ("Complex instruction count", "complex"), ("Texture read instruction count", "tex"),
           ("Full precision register footprint per shader instance", "full"),
           ("Half precision register footprint per shader instance", "half")]


def spirv(source, defines, out):
    raw = out.with_suffix(".raw")
    subprocess.run(["glslangValidator", "-V", "--target-env", "vulkan1.1", *[f"-D{d}" for d in defines], "-o", str(raw),
                    str(SHADERS / source)], check=True, stdout=subprocess.DEVNULL)
    subprocess.run(["spirv-opt", "-O", str(raw), "-o", str(out)], check=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--samples", type=int, default=2)
    ap.add_argument("forms", nargs="+")
    a = ap.parse_args()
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
            spirv("forward.frag", [d for d in defs.split("+") if d], t / f"{name}.spv")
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
