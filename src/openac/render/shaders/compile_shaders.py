#!/usr/bin/env python3
"""Regenerates generated/*.h (SPIR-V as C arrays) from the GLSL sources here.

The outputs are committed, so builds need no shader tools. After editing a shader (glslangValidator and spirv-opt from
glslang and SPIRV-Tools, or the Vulkan SDK):

    python3 src/openac/render/shaders/compile_shaders.py
"""
import pathlib
import subprocess
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
OUT = HERE / "generated"
# (name, source, preprocessor definitions)
SHADERS = [("forward_vert", "forward.vert", []), ("forward_vert_multiview", "forward.vert", ["MULTIVIEW"]),
           ("forward_frag", "forward.frag", []), ("forward_frag_cutout", "forward.frag", ["CUTOUT"]),
           ("forward_frag_low", "forward.frag", ["LIGHTS_LOW"]), ("forward_frag_cutout_low", "forward.frag", ["CUTOUT", "LIGHTS_LOW"]),
           ("forward_frag_low_ground", "forward.frag", ["LIGHTS_LOW", "LOW_GROUND"]),
           ("forward_frag_cutout_low_ground", "forward.frag", ["CUTOUT", "LIGHTS_LOW", "LOW_GROUND"]),
           ("forward_frag_low_whole", "forward.frag", ["LIGHTS_LOW", "LOW_GROUND", "LOW_SEARCH"]),
           ("forward_frag_cutout_low_whole", "forward.frag", ["CUTOUT", "LIGHTS_LOW", "LOW_GROUND", "LOW_SEARCH"]),
           ("forward_frag_low_top", "forward.frag", ["LIGHTS_LOW", "LOW_TOP"]),
           ("forward_frag_cutout_low_top", "forward.frag", ["CUTOUT", "LIGHTS_LOW", "LOW_TOP"]),
           ("forward_frag_unlit", "forward.frag", ["NO_LIGHTS"]), ("forward_frag_cutout_unlit", "forward.frag", ["CUTOUT", "NO_LIGHTS"]),
           ("forward_frag_draw", "forward.frag", ["DRAW_LIGHTS"]), ("forward_frag_cutout_draw", "forward.frag", ["CUTOUT", "DRAW_LIGHTS"]),
           ("forward_frag_ripples", "forward.frag", ["RIPPLES"]), ("forward_frag_low_ripples", "forward.frag", ["LIGHTS_LOW", "RIPPLES", "LOW_GROUND"]),
           ("forward_frag_low_top_ripples", "forward.frag", ["LIGHTS_LOW", "LOW_TOP", "RIPPLES"]),
           ("forward_frag_unlit_ripples", "forward.frag", ["NO_LIGHTS", "RIPPLES"]),
           # The cars' forms of each of the eyes' (CARS: the lamps' glints, a wet car's colour).
           ("forward_frag_car", "forward.frag", ["CARS"]), ("forward_frag_cutout_car", "forward.frag", ["CUTOUT", "CARS"]),
           ("forward_frag_low_car", "forward.frag", ["LIGHTS_LOW", "CARS"]),
           ("forward_frag_cutout_low_car", "forward.frag", ["CUTOUT", "LIGHTS_LOW", "CARS"]),
           ("forward_frag_low_top_car", "forward.frag", ["LIGHTS_LOW", "LOW_TOP", "CARS"]),
           ("forward_frag_cutout_low_top_car", "forward.frag", ["CUTOUT", "LIGHTS_LOW", "LOW_TOP", "CARS"]),
           ("forward_frag_unlit_car", "forward.frag", ["NO_LIGHTS", "CARS"]),
           ("forward_frag_cutout_unlit_car", "forward.frag", ["CUTOUT", "NO_LIGHTS", "CARS"]),
           ("forward_frag_unlit_plain", "forward.frag", ["NO_LIGHTS", "PLAIN"]),
           ("forward_frag_unlit_car_plain", "forward.frag", ["NO_LIGHTS", "CARS", "PLAIN"]),
           ("forward_frag_draw_car", "forward.frag", ["DRAW_LIGHTS", "CARS"]),
           ("forward_frag_cutout_draw_car", "forward.frag", ["CUTOUT", "DRAW_LIGHTS", "CARS"]),
           ("shadow_vert", "shadow.vert", []), ("shadow_frag", "shadow.frag", []),
           ("shadow_frag_cutout", "shadow.frag", ["CUTOUT"]),
           ("motion_vert", "motion.vert", []), ("motion_vert_multiview", "motion.vert", ["MULTIVIEW"]), ("motion_frag", "motion.frag", []),
           ("motion_frag_cutout", "motion.frag", ["CUTOUT"]),
           ("motion_edges_vert", "motion_edges.vert", []), ("motion_edges_vert_multiview", "motion_edges.vert", ["MULTIVIEW"]),
           ("motion_edges_frag", "motion_edges.frag", []), ("motion_edges_frag_across", "motion_edges.frag", ["ACROSS"]),
           ("motion_from_centre_frag", "motion_from_centre.frag", []),
           ("sky_vert", "sky.vert", []), ("sky_vert_multiview", "sky.vert", ["MULTIVIEW"]), ("sky_frag", "sky.frag", []),
           ("loading_vert", "loading.vert", []), ("loading_vert_multiview", "loading.vert", ["MULTIVIEW"]), ("loading_frag", "loading.frag", []),
           ("bolt_vert", "bolt.vert", []), ("bolt_vert_multiview", "bolt.vert", ["MULTIVIEW"]), ("bolt_frag", "bolt.frag", []),
           ("rain_vert", "rain.vert", []), ("rain_vert_multiview", "rain.vert", ["MULTIVIEW"]), ("rain_frag", "rain.frag", []),
           ("splash_vert", "splash.vert", []), ("splash_vert_multiview", "splash.vert", ["MULTIVIEW"]), ("splash_frag", "splash.frag", []),
           ("windscreen_vert", "windscreen.vert", []), ("windscreen_vert_multiview", "windscreen.vert", ["MULTIVIEW"]),
           ("windscreen_frag", "windscreen.frag", []),
           ("cloud_vert", "cloud.vert", []), ("cloud_frag", "cloud.frag", []), ("cloud_march_frag", "cloud_march.frag", []),
           ("cloud_march_frag_temporal", "cloud_march.frag", ["TEMPORAL"]),
           ("temporal_vert", "temporal.vert", []), ("temporal_vert_multiview", "temporal.vert", ["MULTIVIEW"]),
           ("temporal_frag", "temporal.frag", []), ("temporal_upscale_frag", "temporal_upscale.frag", []),
           # Their forms writing the history alone (the target then sharpened from it).
           ("temporal_frag_history", "temporal.frag", ["HISTORY_ONLY"]),
           ("temporal_upscale_frag_history", "temporal_upscale.frag", ["HISTORY_ONLY"]),
           ("temporal_sharpen_frag", "temporal_sharpen.frag", []),
           ("temporal_mirror_frag", "temporal_mirror.frag", []),
           ("light_low_vert", "light_low.vert", []), ("light_low_vert_multiview", "light_low.vert", ["MULTIVIEW"]),
           ("light_low_frag", "light_low.frag", []), ("light_low_steady_frag", "light_low_steady.frag", []),
           ("light_low_frag_top", "light_low.frag", ["TOP"]), ("light_low_steady_top_frag", "light_low_steady_top.frag", []),
           ("light_low_fine_frag", "light_low_fine.frag", []),
           ("light_low_frag_ground", "light_low.frag", ["GROUND"]),
           ("wet_lamps_vert", "wet_lamps.vert", []), ("wet_lamps_frag", "wet_lamps.frag", []),
           ("puddles_frag", "puddles.frag", [])]


def main():
    OUT.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        for name, source, defines in SHADERS:
            raw, opt = pathlib.Path(tmp) / f"{name}.spv", pathlib.Path(tmp) / f"{name}.opt.spv"
            subprocess.run(["glslangValidator", "-V", "--target-env", "vulkan1.1", *[f"-D{d}" for d in defines],
                            "-o", str(raw), str(HERE / source)], check=True, stdout=subprocess.DEVNULL)
            subprocess.run(["spirv-opt", "-O", str(raw), "-o", str(opt)], check=True)
            data = opt.read_bytes()
            rows = [", ".join(f"0x{b:02x}" for b in data[i:i + 16]) for i in range(0, len(data), 16)]
            text = (f"// Generated by compile_shaders.py from {source}{' (' + ', '.join(defines) + ')' if defines else ''}."
                    f" Do not edit.\n#pragma once\n\nnamespace openac::render::shaders {{\n\n"
                    f"inline constexpr unsigned char {name}_spv[] = {{\n    " + ",\n    ".join(rows) + ",\n};\n\n}\n")
            (OUT / f"{name}.h").write_text(text)
            print(f"{name}: {len(data)} bytes")


if __name__ == "__main__":
    main()
