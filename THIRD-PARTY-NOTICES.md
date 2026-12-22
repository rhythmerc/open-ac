# Third-party notices

open-ac's own code is released under the MIT License (`LICENSE`). Builds also include the components below, under
their own licenses, and the engine's ([engine/revisited-engine/THIRD-PARTY-NOTICES.md](engine/revisited-engine/THIRD-PARTY-NOTICES.md)).

| Component | License | Used for |
|---|---|---|
| [meshoptimizer](https://github.com/zeux/meshoptimizer) by Arseny Kapoulkine | MIT ([LICENSE.md](third_party/meshoptimizer/LICENSE.md)) | models brought to a triangle budget |
| [stb_image](https://github.com/nothings/stb) by Sean Barrett | public domain or MIT | PNG, JPEG and TGA pictures |
| [bcdec](https://github.com/iOrange/bcdec) by Sergii Kudlai | MIT or public domain ([LICENSE](third_party/bcdec/LICENSE)) | BC7 pictures |
| [astc-encoder](https://github.com/ARM-software/astc-encoder) by Arm Limited | Apache 2.0 ([LICENSE.txt](third_party/astc-encoder/LICENSE.txt)) | a track pack's pictures for the Quest (ASTC) |
| [Dear ImGui](https://github.com/ocornut/imgui) by Omar Cornut | MIT | the headset's settings panel |
| [RmlUi](https://github.com/mikke89/RmlUi) by Michael R. P. Ragazzon and contributors | MIT | the HUD |
| `DocumentTree.java` from GT3 Revisited's Android app: Copyright (c) 2026 Matthew Pulsipher and the GT3 Revisited contributors | MIT (as the engine's [LICENSE](engine/revisited-engine/LICENSE)) | the Quest's open-ac folder |
| [FreeType](https://freetype.org) | FreeType License | the HUD's text |
| [libarchive](https://www.libarchive.org) by Tim Kientzle and the libarchive contributors (fetched at build time) | BSD 2-Clause | mods' archives (zip, 7z, RAR) read |
| [XZ Utils](https://tukaani.org/xz/)' liblzma by the XZ Utils authors (fetched at build time) | BSD Zero Clause (0BSD) | 7z's LZMA and LZMA2 |
| [Mbed TLS](https://www.trustedfirmware.org/projects/mbed-tls/) by the Mbed TLS contributors (fetched at build time) | Apache 2.0 | Steam's TLS, AES and SHA-1 |
| [LZMA SDK](https://www.7-zip.org/sdk.html)'s decoder by Igor Pavlov (third_party/lzma) | public domain | Steam's depot chunks |
| [Monocypher](https://monocypher.org) 4.0.3 by Loup Vaillant (third_party/monocypher) | BSD 2-Clause or CC0 1.0 | the install's Ed25519 key, for signing in to lobbies |
| [mingw-w64](https://www.mingw-w64.org)'s Windows Portable Devices headers (third_party/mingw-w64-wpd) | public domain | sending to the headset on Windows |
| [QR Code generator](https://www.nayuki.io/page/qr-code-generator-library) by Project Nayuki (third_party/qrcodegen) | MIT | Steam's sign-in code |
| [Archivo](https://github.com/Omnibus-Type/Archivo) by the Archivo Project Authors | SIL Open Font License 1.1 ([Archivo-OFL.txt](assets/fonts/Archivo-OFL.txt)) | the HUD's figures (instances made by tools/hud-fonts.py) |
| [Inter](https://github.com/rsms/inter) by the Inter Project Authors | SIL Open Font License 1.1 ([Inter-OFL.txt](assets/fonts/Inter-OFL.txt)) | the HUD's text (instances made by tools/hud-fonts.py) |
| ["Car wipers.wav"](https://freesound.org/s/439248/) by devy32 and ["auto int wipers until dry raw squeak windshield end"](https://freesound.org/s/637171/) by kyles, on Freesound | Creative Commons 0 (no credit required; given) | the wipers' sound: assets/sounds/wipers, cut by tools/wiper_clips.py |
| [stb_vorbis](https://github.com/nothings/stb) by Sean Barrett (the engine's copy, built in src/openac/sound/stb_vorbis.cpp) | public domain or MIT | the wipers' recordings decoded (Ogg Vorbis) |
| [FidelityFX SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK)'s FidelityFX Super Resolution 3.1 upscaler and RCAS, Copyright (C) 2024 Advanced Micro Devices, Inc. | MIT ([LICENSE](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/main/LICENSE.txt)) | methods and constants, written anew: temporal antialiasing's sharpening, kept flicker, thin-feature locks and settling (src/openac/render/shaders/temporal_sharpen.frag, temporal_steady.glsl) |
| [Meta Quest Hardware Art](https://developers.meta.com/horizon/resources/hardware-art/)'s Touch Plus line art, by Meta | its terms ([meta-lineart-terms.txt](design/controllers/meta-lineart-terms.txt)): only to show the product in a VR app and its manuals | the headset's controllers on the pause screen's Controls page and in the first drive's hints (restyled by tools/controller-art.py; the Meta button's mark left out) |
| [Advanced Gamepad Assist](https://github.com/adam10603/AC-Advanced-Gamepad-Assist), Copyright (c) 2023 Adam D. | MIT ([LICENSE](third_party/advanced-gamepad-assist/LICENSE)) | the stick's steering assist: its method and constants, written anew (src/openac/sim/pad_steering.cpp, docs/PAD_STEERING.md) |
| [CGI Moon Kit](https://svs.gsfc.nasa.gov/4720) by NASA's Scientific Visualization Studio (Ernie Wright, Noah Petro), from Lunar Reconnaissance Orbiter Camera data | [NASA's media guidelines](https://www.nasa.gov/nasa-brand-center/images-and-media/): not subject to copyright in the United States; NASA credited, no endorsement implied | the moon's face (src/openac/render/moon_picture.h, made by tools/moon-picture.py) |
| [plugin-dynamic-conditions](https://github.com/ac-custom-shaders-patch/plugin-dynamic-conditions) by Custom Shaders Patch's contributors | Unlicense | facts, not code: the rates at which rain wets a track and it dries, and standing water gathers and drains (src/openac/light/rain.cpp) |
| [BakingLab](https://github.com/TheRealMJP/BakingLab), Copyright (c) 2016 MJP; its ACES fit by Stephen Hill | MIT ([LICENSE](https://github.com/TheRealMJP/BakingLab/blob/master/LICENSE)) | the ACES curve's matrices and constants (src/openac/render/shaders/expose.glsl) |
| [three.js](https://github.com/mrdoob/three.js), Copyright © 2010-2026 three.js authors; its AgX after Google's Filament and Blender, the curve's fit by Benjamin Wrensch | MIT ([LICENSE](https://github.com/mrdoob/three.js/blob/dev/LICENSE)) | the AgX curve's matrices and constants (src/openac/render/shaders/expose.glsl) |

Portions of this software are copyright © 2024 The FreeType Project (https://freetype.org). All rights reserved.
