# Plan

## Goal

Drive Assetto Corsa's cars on its tracks, read from the player's own install and mods, in a standalone VR headset
(Meta Quest 3 first) at the headset's frame rate, and on PCs. Our own renderer, physics, audio and menus; the content is
the player's.

## Architecture

```
open-ac app (src/app)          the app: screens, the race loop, settings
openac library (src/openac)    the game: Assetto Corsa's formats (formats/ac), tracks, the car simulation, the race
revisited-engine (submodule)   platform, input (pads, wheels, force feedback), SDL GPU and OpenGL ES devices, OpenXR,
                               the UI toolkit, sockets; the forward renderer (to come)
```

- **The engine** is general purpose: what any game on it needs goes there (`~/projects/revisited-engine`, its own
  repository; its files from GT3 Revisited keep their paths so that project's fixes still apply, its docs/UPSTREAM.md).
- **The game** owns everything about Assetto Corsa: its files, its materials' meaning, its physics' parameters.
- **Content** is read where the player keeps it (`content/cars`, `content/tracks`); what we derive (simplified models,
  converted pictures) is cached in the app's own folder, never shipped.

## The app

Two parts, one app:

- **The manager**: a flat app for everything before driving. It finds the cars and tracks in the install and the mods
  folder, installs, updates and removes mods (archives, folders), shows each car's and track's details and skins, and
  sets up a session (mode, car, skin, track and layout, conditions, opponents, online). Our own design, made for
  a pointer and touch as much as a mouse. On a Quest it is a **panel** in the headset's home (a 2D Android window,
  the app's launcher); on a PC, the app's window.
- **The drive**: the immersive part, started from the manager with the session it set up. On a Quest the app turns
  immersive (OpenXR) and back to the panel when the session ends; on a PC in a window of its own or a headset, the manager's
  hidden meanwhile.

There are no in-game menus beyond what driving needs (pause, restart, back to the manager).

## Rendering

The engine's renderer today (`render/view3d`) draws GT3's materials: the PS2's blending rules, an offscreen picture
composited into the 2D UI, and in a headset each eye drawn on its own. On a Quest that costs a full scene per eye
and an extra pass per picture. open-ac gets a **forward renderer** in the engine:

- one pass straight into the headset's swapchain images, both eyes in one draw (multiview), MSAA resolved on the tile;
- compressed textures (ASTC on the Quest, BC on PCs), converted once from the content's DDS/PNG and cached;
- a small material set covering Assetto Corsa's shaders (`ksPerPixel`, `ksPerPixelMultiMap`, `ksPerPixelReflection`,
  `ksPerPixelNM`, `ksWindscreen`, the tracks' `ksTree`, `ksGrass` ...): diffuse, a detail map, a normal map, a
  reflection from a cube map, alpha test and blend; one directional light, baked track lighting where the track has it;
- level of detail by distance (the cars' `lods.ini`, tracks simplified ahead of time to a triangle budget), frustum and
  occlusion culling.

**Multiview (the spike):** both eyes in one pass. SDL_GPU had none; the engine's SDL patch
(`cmake/patches/sdl-main-gpu-multiview.patch`, its docs/dev/RENDERING.md "Multiview") adds it to the Vulkan driver, and
the engine's XR session hands the game the headset's image of two layers (`xr::Session::eye_array`). The forward
renderer draws into it with `forward.vert`'s MULTIVIEW variant (the eye from `gl_ViewIndex`), or a pass per eye.

The harness: `open-ac <car> --xr --views 2|1 [--copies n] [--gpu-time] [--frames n]` prints the frames' recording time
and, with `--gpu-time`, the GPU's (every 10th frame waits for it).

| Where | Scene | One pass (multiview) | A pass per eye |
|---|---|---|---|
| Monado, RTX 3060 Ti, 1824x1080 eyes, 4x MSAA | the CR-V (483 draws an eye) | recording 0.18 ms | 0.28 ms |
| | ten CR-Vs (4830) | recording 1.07 ms | 2.11 ms |
| Meta Quest 3, 1680x1760 eyes, 2x MSAA, 72 Hz | Magione and the Abarth from its grid spot (306 draws an eye pass) | GPU 10.7 ms | about the same |

On the Quest a second pass per eye costs about nothing, and one pass saves nothing either; the size of the pictures
does not matter. Its GPU time (the runtime's `VrApi` App=, averaged over 15 s, sun shadows on), at the grid spot (pits
and stands in view; the hotlap start, `--place AC_HOTLAP_START_0`, about 0.5 ms more):

| Drawn | GPU ms | fps |
|---|---|---|
| 72 Hz, 2x MSAA (the default) | 10.7 | 72 |
| the same with the weather's sky, its reflections and fog | 10.5 | 72 |
| 72 Hz, 2x MSAA, foveation 3 | 10.3 | 72 |
| space warp (36 a second, the headset making the frames between), 4x MSAA, eyes at 1.25 (2100x2200) | 18.9 | 36 |
| the same, anisotropic filtering 8x (default 4x) | 19.7 | 36 |
| the same, anisotropic filtering 16x | 20.2 | 36 |
| 72 Hz, 2x MSAA, anisotropic filtering 16x | 11.7 | 72 |
| 72 Hz, 2x MSAA, every mesh seen from its front only (the headset warm; 12.4 drawn from both sides) | 10.3 | 72 |
| the same at the hotlap start (13.4 drawn from both sides) | 10.8 | 72 |
| space warp, 4x MSAA, eyes at 1.25, anisotropic filtering 8x, seen from the front only (19.8 from both sides) | 18.5 | 36 |

Where the space warp profile's frame goes (each part left out in turn, GPU ms of 20.1): with nothing drawn, 5.1
(clearing and resolving the eyes at 1.25, nearly all of it whatever the samples: 2x MSAA takes as long as 4x, and
none 1.8 ms less in all); the motion pass for the headset's in-between frames, 0.65; opaque meshes about 6.6,
alpha-tested 2, blended 0.9, shadow maps 0.7. Drawn with
their pictures alone, unlit, the meshes take 4.7 less (2.8 at 72 Hz); of the lighting, the detail pictures take 1.15,
the shadow lookups 0.8 and the sky's reflection 0.7. The work is reading
pictures: a shader for each set of features a mesh needs, skipping the detail pictures a mask leaves out, or a
cheaper choice of shadow cascade saved nothing. The GPU's count of pixels shaded (`ovrgpuprofiler`) includes the
headset's own compositing (1.5 billion a second with nothing drawn) and says nothing of the app's overdraw.

**Space warp's motion.** Each pixel's motion is its mesh's movement through the world (the car's travel, each moving
part's own transform) and the eyes', from the last frame to this one. Blended meshes count only where they show
something of their own: past their own alpha threshold (a windshield's dark band, as AC draws it), else where their
picture is nearly opaque (alpha 0.9) or its alpha, or its brightness times it, differs by 0.25 within the texel (the
dots along a windshield's edges, the M4's head-up display); where they are even (glass: the Abarth's side windows are
between 0.5 and 0.7), what is seen through them moves with the world. The sky is not drawn into the motion pass: its
pixels have no motion and the far depth. A wheel's (and a brake disc's) turning is left out
(ForwardRenderer::Item::spins): it moves with the car, as if its turn held still, since a fast turn's motion points any
way (the Tatuus's wheels broke apart in the in-between frames). Open: with the head turning while driving, the treeline
drags against the sky in the headset's in-between frames (seen on the Quest 3); the sky's own motion from the eyes' turn
is the lead.

**The target: space warp.** 36 frames a second with space warp is the Quest's target: on the Nordschleife it holds 36
throughout with the eyes at 1.4, where 72 a second at 1.0 drops below 72 in places (the mirrors in perspective and
stereo). To do, toward fewer artifacts in the in-between frames (Meta's notes on Application SpaceWarp: the motion and
depth pictures gain nothing above the size the runtime recommends, which is the size we draw them at):
- The HUD of numbers on a layer of its own (a compositor layer), drawn at the full rate, out of the extrapolated picture.
- The mirrors' pictures move with the mirror, not with what they show: their motion from what they reflect (each
  pixel's reflected point, through the mirror, then and now), to see whether the runtime keeps them steadier.
- Plain, clean backgrounds show its distortion more than textured ones (Meta's notes): the sky behind the treeline.
- Beside an open car and at tinted glass: SPACE_WARP.md (a limit to the scenery's motion past the car, glass from 0.6 on moving
  with the car).
- Steady edges (the panel's setting under Space warp; `--warp-edges`; the write-up: SPACE_WARP.md): near things' edges bend in the in-between
  frames where they stand against fast scenery (the Abarth's right mirror at speed): the runtime's own motion overlay
  shows the scenery's motion reaching into the mirror in straight-edged triangles, farther the faster. The motion
  picture is 420x440 an eye on the Quest 3 (a texel about 5 of the eye's 2184x2288 pixels), and the scenery beside the
  mirror moves ten texels or more a frame at 36 a second. With the setting, a near thing's motion and depth (within 3 m
  of the eyes) reach past its outline over what is beside it and farther, as far as the two move apart: Reach texels
  (`--warp-reach`, 0.4) for each texel a frame between their motions, at most Margin (`--warp-margin`, 1..8)
  (ForwardRenderer::begin_motion_edges; two passes of the runtime's size, across then down, the first judging each
  candidate by its own row's texel, so a far reaching near thing does not hide a near one), and only over what is at
  least 1.5 times as far (not the gauges just behind a turning steering wheel's rim: held, their detail moved with the
  spokes). Both sides of a mirror
  bend without it (the scenery moving away pulls the mirror's edge, the scenery moving toward it pushes into the glass),
  so the reach goes both ways. On the Quest 3 a margin of 4 held the mirrors at speed; applied to every edge it made
  distant motion less smooth, and applied to every near thing's edge, the road just above the dashboard updated at
  half the rate, ahead, where the scenery barely moves on the screen. The reach for each texel of motion apart leaves
  that road its own motion. Measured on the desktop with an eye's texels (1680x1360, 81 degrees high) and the
  headset's frame interval (speeds times 60/36), the Abarth at Nordschleife 600 m with the head turned 40 degrees right:
  the scenery beside the mirror moves 10, 15 and 19 texels a frame at 100, 150 and 200 km/h. Moving each texel half
  its motion (the in-between frame), without the setting 75 to 156 scenery texels land past the mirror's edge (up to
  9 texels in); with Reach 0.4 and Margin 4 none do at any of the three speeds (Reach 0.3 leaves 3 or 4). Fetched the
  other way (each texel from half its motion back), 28, 76 and 140 still reach into the mirror, from past the margin;
  Margin 8 brings that to 7, 24 and 56. Above the dashboard Reach 0.4 holds the road a median of one texel high (at
  most 6 at 200 km/h), Reach 1.0 two (at most 8).

72 Hz leaves 13.9 ms a frame, space warp 27.8. Most of the frame is the track's geometry, not its pixels: with every
mesh drawn (1.7 million triangles), a quarter of the pixels (eyes at 0.5) still took 10.2 ms. Meshes are drawn only
within the distances the track gives them (lod in and out: a near model of an object under 20 m, a lighter one from 20
to 100 m; most of Magione's detail within 90 m): 13.4 -> 10.7 ms. Foveation, which cuts only pixels, saves little.

**A full grid's frame, by part** (2026-12-09; Quest 3 at 690 MHz, Magione from AC_START_17 behind 17 others, eyes at 1.5,
2x MSAA, TAA, space warp, stereo mirrors in perspective; the grid held: `--grid-wait 120`; each part in a command buffer
of its own and timed: `--gpu-parts`, which adds about 3 ms in all; medians, ms):

| | eyes | space warp's motion | mirrors | TAA | shadows | reflection |
|---|---|---|---|---|---|---|
| full grid, eyes at 1.5 | 22.4 | 3.6 | 2.4 | 2.2 | 0.8 | 0.8 |
| full grid, eyes at 1.0 | 15.4 | 4.5 | 2.4 | 1.0 | 0.8 | 0.8 |
| the car alone, 1.5 | 18.4 | 2.6 | 2.4 | 2.2 | 0.6 | 0.7 |

The headset's own figure for the frame: 28-31, 21.9 and 24.8 ms (36 fps needs under 27.8). The eyes: about 5.6 ms a
unit of size squared and 10 that no size changes, most of it the triangles (0.77M: about 13 ms a million, where the
draws hardly count: 756 or 741 with the other cars' plainer levels made little difference). The 17 other cars, about 5
ms: their nearest level (B, within 55 m) 1.5 ms of eyes and motion for 0.11M triangles; their shadows' map, read by
every pixel within 100 m, 1.1 (to 50 m: 0.2 less; one comparison in place of four: 0.4 less, not taken); the rest
their pixels. Then, in turn (parts in all, 32.3 at first):

| change | eyes | in all |
|---|---|---|
| mirrors with 2 samples, not 4 (Mirror MSAA) | | -0.2 (mirrors 2.2) |
| the normal, colour and sky's direction passed at half precision | -0.7 | |
| the way to the eye worked out per pixel from the pass's eyes, not passed | -0.35 | |
| the other cars' levels at half their distances (`--other-cars 1,1024,0.5`, the Quest's default) | -1.0 | -1.3 (motion -0.35) |

Cutting the track's large meshes into 30 m squares, to cull them in parts, drew 1.5% fewer triangles for six times the
draws at the grid: what is drawn there is in view. Without parts timed, the full grid at 1.5 went from 30-31 fps to
31-32 (frames 30.7 to 32 ms on the GPU).

The other cars' drivers (2026-12-09, the same start, eyes at 1.5; their reach stretched to about 50 m with
`--other-cars 1,1024,2`, so 12 or 13 are in view, where the Quest's own settings show 2; two runs each, alternated):

| drivers | draws | triangles | eyes | motion | in all |
|---|---|---|---|---|---|
| none | 894 | 0.90M | 21.7 | 4.1 | 31.7 |
| the models (`--other-drivers 2`) | 998 | 1.04M | 21.7 | 5.15 | 32.7 |
| their plainer level (`1`, the Quest's) | 1180 | 0.93M | 21.1 | 4.2 to 4.9 | 31.2 to 31.8 |

The plainer level's 286 more draws cost nothing seen; the eyes are cheaper with drivers than without, likely for the cabin
they hide. Space warp's motion would not need them at all (they move with their car, as the cabin behind them does), but
temporal antialiasing reads that pass too: to be looked at with the motion pass's own savings.

Since then each car but the farthest has its driver (every level but the plainest: 15 of the 17 at the start), and each
driver's pieces that share a material are drawn as one (the plainer level's 22 pieces in 7). Against none, two runs each,
alternated: 761 draws against 656, the frame's recording on the CPU 4.3 ms against 4.0 (4.7 to 4.8 before the pieces
were joined), the GPU's parts 30.1 to 30.4 ms against 29.5 to 30.2.

Kept for if the CPU ever limits the frame (not so now): instanced drawing. It saves draws and their submission on the CPU, not
triangles or pixels, which are what the GPU's frame costs (the squares above: six times the draws for about the same time).
The case for it is the other cars, the same model many times over, in each pass (eyes, shadows, mirrors, motion), with the
skins' pictures in an array or picked per car; then the drivers (one model in every car), and wheels or scenery repeated as
copies, once found. Measure first how much of the CPU's frame submitting the draws takes.

**A lit street by night, by the GPU's own counters** (2026-12-11; Quest 3 at 599 MHz, SRP's Tatsumi layout beside the
parking area, `--place 5752.7,27,-4586.7,111`, 20:45, Enhanced with CSP configs and headlamps, about 4 lights a tile;
the user's settings: 2x MSAA, TAA, space warp with steady edges, stereo mirrors in perspective). Meta's
`ovrgpuprofiler` (on the headset) reads the GPU's counters: `-r` each second for the whole GPU; with its detailed
mode on (`-e`, then the app started again; `-d` puts it back) `-t <seconds> -s <metrics>` gives each render pass (a
"surface"), its binning and each bin's render, with fragments shaded, instructions and texture reads a fragment, how
busy the shaders and texture pipes were. Eyes fixed at 1890 x 1980 (`--render-scale 0.75`), ms of each pass's own:

| | eyes | TAA (2520 x 2640) | motion 420 x 440 | mirrors | lights at low resolution | shadows |
|---|---|---|---|---|---|---|
| first | 20.9 (binning 2.2) | 6.0 | 2.2 (binning 1.45) | 1.5 + 1.9 (binning 0.8 each) | 0.4 | 0.6 |

The eyes: 12.3M fragments for 7.5M pixels: 1.4M of them opaque meshes hidden later (a first pass of their depth
alone takes them away but bins the meshes again: no faster), 1.9M cut-out ones (trees, fences: 1.5 ms), 0.85M
blended (the windshield: 0.45 ms), the rest helper pixels of 2 x 2 blocks; triangles about 1950 pixels on average, so
small ones are not what costs. 443 instructions a fragment (285 full precision, 219 half, 48 special: pow, exp,
divisions) and 6.7 texture reads; shaders 82% busy, their arithmetic 30%, texture pipes 62%, waves 56% of what they
could hold. Each part taken away in turn (eyes ms saved, instructions): the lights at low resolution 5.6 (129; their
exact sum 9.8); the reflections in linear light 1.7 (66); the sun's or moon's shadows 1.5 (45); the detail pictures
1.2 (8; texture-bound); linear light as a whole 1.0; the fog and emission next to nothing. The frame's switches
(linear, lights, lights at low resolution) made constants in a shader of their own: 0.9 ms (5 instructions; the rest
is work done, not branches skipped). 2x MSAA: 2.2 ms more in the eyes, not from more shading but from twice the bins
(40 of 384 x 256), each draw replayed in each bin it touches. The mirrors bin about 400K triangles each and reject
92-94% of them (SRP's meshes are large: one touching the mirror's view sends all of its triangles); a mirror's
pixels cost about as the eyes' did before their lights were taken at low resolution. Taking small meshes out of the
motion pass changed nothing (its triangles are the large meshes'). TAA in the real setting follows the size drawn
(below, 2.2 ms), texture-bound (its texture pipes 92% busy); a softer history (`--taa-soft`) saves a tenth of it.

After 9fa9d18 the eyes are 19.7 ms (394 instructions). With dynamic resolution (the user's setting): eyes at 0.95,
19.5 ms; mirrors 3.2, motion 2.9, TAA 2.2, shadows 0.6, the lights' pass 0.4; the GPU 26.6 ms, 33 fps, none late.
Left, each its own piece of work: shaders specialized to the frame's switches and the material's kind (0.9 ms seen
for the frame's alone), the mirrors drawn in turn (each every other frame: about 1.6 ms, at the cost of their own
frame rate), the eyes' bins (fewer draws).

Tried after, at the wall by SRP's Shibaura parking area (`--place 2444.0,-2.2,-7857.2,-10`, eyes fixed at 1.25, the
GPU's own times, each run against the same build without it, and again after): neither kept.
- A shader for the plain materials (none of details, txMaps, an emissive picture, a reflection, glare, a mirror: their
  code left out), a third of the eyes' pixels there (the sound wall): no faster (32.93 against 32.85 ms). Changing
  shader at each draw that needed it (393 changes a frame) cost 1.4 ms more, each change replayed in each of the pass's
  bins; drawn in a round of their own (one change) it cost nothing and saved nothing. What the eyes take is the work
  the shader does, not the code it skips: the material's other kinds were not tried.
- Foveation (the runtime's density map, so without TAA or dynamic resolution, which the map does not fit): the eyes
  16.88 -> 15.50 ms at level 2, 14.51 at level 3, but the frame (its parts added up) 26.75 -> 26.45 and 25.5, the
  motion and the lights' pass timed slower beside it. Too little for a density map of our own (an SDL entry point,
  the map fitted to the size drawn), and level 3 blurs what is seen towards the edges.

**A grid at night in the rain, by the GPU's own timers** (2026-12-13; Quest 3 at 640 MHz; Highlands' long layout from
AC_START_9 behind nine Kunos cars standing, `--grid-wait 600`, the AE86, 22:00, `--rain 0.4`; the user's settings: 2x
MSAA, TAA, space warp with steady edges, low-resolution lights with ground lights, eyes fixed at 1.0 of 1680 x 1760;
`--gpu-parts`, medians of 25 s). The user's settings with dynamic resolution step down from 1.25 by 0.05 every few
seconds (0.95 after a minute, standing); fixed at 1.0 the frame takes 30.3 ms (a repeat 30.6) against 27.7:

| | shadows | reflection | mirrors | motion | lights | eyes | TAA | clouds | all |
|---|---|---|---|---|---|---|---|---|---|
| all on | 0.01 | 1.10 | 0.72 | 5.50 | 2.18 | 19.18 | 1.50 | 0.10 | 30.3 |
| without the nine cars | | | | 4.87 | 1.92 | 16.56 | | | 26.7 |
| without the windscreen's drops | | | | | | 16.85 | | | 27.9 |
| without headlamps | | | | | 1.77 | | | | 29.6 |
| dry | 0.67 | | | | | 18.31 | | 0.51 | 30.4 |

Spray, splashes and the falling drops each within the noise (0.3 ms); the cars' CPU recording 8.2 ms against 5.4 without.
The windscreen's 2.3 ms is its arithmetic (its shader writing nothing at once: 17.05): ad2aa00 took 0.4 of it.

By `ovrgpuprofiler -t`: the eyes' pass binning 3.69 ms, its bins 13.0 (12.6M fragments, 261 instructions a fragment);
the motion pass binning 3.06 ms and drawing 0.79 (0.70M fragments). **Binning is about one triangle a clock**: both
passes bin all 0.91M triangles for two views (1.82M at 640 MHz: 2.8 ms). Tried: its vertices' positions alone (12 bytes
of the 36) and 16-bit indices for the motion pass's opaque meshes read 26.4 and 21.8 MB a frame against 49.8, the binning
the same (2.94, 3.19 against 3.12); leaving out meshes under 1 degree across left out 0.02M triangles. Neither kept.
What would cut it: fewer triangles (the made levels of streamed tracks, docs/STREAMING.md "Made levels", for tracks read
whole), or one view in the motion pass and the other made from it: done, the world drawn once between the eyes and each eye's
made from it (docs/SPACE_WARP.md "The world drawn once, between the eyes"), the motion 5.54 ms to 3.87, the frame 30.1
to 28.6. The other passes: the lights at low resolution 1.6
ms (830 instructions a texel), the ground lights' five 512 x 512 passes 1.5, TAA 1.5.

**The eyes' registers, by the driver.** The Quest 3's Vulkan driver reports its own statistics of a pipeline
(VK_KHR_pipeline_executable_properties): registers a pixel, instructions, texture reads. `tools/shader-stats.py
low=LIGHTS_LOW cut=LIGHTS_LOW+CUTOUT unlit=NO_LIGHTS` compiles those forms of forward.frag, makes each one's pipeline
on the headset as the eyes make it (`tools/shader_stats.c` over adb, outside the app) and prints their counts. It is
in the melee-xr box, after `~/projects/xr-toolchain/env.sh`, and not while the app is being timed. The driver names the
fragment shader's executable "Mesh Shader". The eyes' forms in full-precision registers (2026-12-13): the tile loop 16,
the lights at low resolution 11 (12 before f05dfc3), the cut-out ones 12, without lights 9. The eyes' time follows the
registers, but not alone (docs/LIGHTING.md, "Their cost in the eyes, part by part").

**The eyes' registers, by Mesa's compiler** (2026-12-20). Away from the headset, Mesa's Vulkan driver for Adreno
(Turnip) makes the same pipelines on the PC for a fake Adreno 740, the Quest 3's GPU (its drm-shim: no GPU there), and
gives the same statistics: `tools/shader-stats.py --mesa <build> <forms>` (`--source <folder>`: another version of
forward.frag, to compare). Its compiler is not Qualcomm's, so its counts are its own (in vec4 registers, half and full
together; waves at once a core 2 x floor(48 / registers): 16 registers 6 waves, 12 8, 9 10): which way a change moves
them, not what the headset will count. The build, in the melee-xr box (bison, flex and m4 from Ubuntu's packages
unpacked in a folder of their own, `apt-get download`; meson and mako from pip): Mesa's source, then `meson setup
<build> -Dbuildtype=release -Dplatforms= -Dgallium-drivers= -Dvulkan-drivers=freedreno -Dtools=drm-shim
-Dfreedreno-kmds=msm -Dglx=disabled -Degl=disabled -Dgles1=disabled -Dgles2=disabled -Dopengl=false -Dllvm=disabled
-Dzstd=disabled -Dexpat=disabled -Dvulkan-layers=` and `ninja -C <build>`. `tools/shader_stats.c <vert> <frag> 2 ir`
prints the compiled code with its registers. By it, every lean form, the cut-out ones and those without lights were
at 16 registers, 6 waves; taking out any one of the sun's shadows, the reflection or a wet road's puddles brought them
to 12, 8 waves: what was held across the shadow maps' reads (the material's numbers and a wet road's, worked out
first) and the full-precision uniforms. The colours' and weights' uniforms in half precision (36% of the lean form's
arithmetic half, 54% after) and the shadows looked up first, before the material's code: 12, 8 waves, in all of them,
puddles included; without lights and a reflection, 9 (10 waves). The tile loop's forms (the mirrors', the reflection
map's, a window's) 24 as before. The picture: the vanilla baseline within 2 levels but for 5 to 7 pixels in three of
its nine views (a far pole's edge, a lamp's glint, up to 23); the sun's highlight and the alpha test's threshold stay
in full precision (in half, a glossy board's highlight banded and a fence's cover moved by a sample). The Quest's time
to be measured.

**The eyes' shaders made for the drive** (2026-12-20). Parts of the eyes' shader a drive can never use are left out of
the code the GPU runs: forward.frag's specialization constants (render::ShaderSwitches): display space or linear light,
the shadow maps, the reflection map, wet surfaces (the rain off, or neither the road nor the cars wet by it), the haze
towards the sun. SDL_GPU passes no specialization values to Vulkan, so the renderer writes them into the module's own
defaults before making its shaders (render/spirv_specialize.h), and makes the eyes' pipelines again when the switches a
frame asks for change (a setting changed, or rain where the drive had none: then with its code); the reflection map's
and the mirrors' passes keep every part, read from the uniforms. `--specialize on|off` and the debug panel's Display ›
Shaders by drive (off: as compiled, for comparisons); a form so made counted: `tools/shader-stats.py --mesa <build>
lean=LIGHTS_LOW@linear=1,wet=0`. By Mesa's compiler none of the lean, cut-out, unlit or car forms changes its 12
registers; their instructions 14% fewer in an Enhanced dry drive, 24% fewer in a Vanilla one (the lean form 2130 ->
1824 -> 1618, its texture reads 58 -> 46); the tile form's 24 registers go to 16 (4 -> 6 waves). The picture the same
to the pixel on and off; the Quest's time to be measured.

**Kept between runs, and a set for the day** (2026-12-22). The curves the light is bent by (expose.glsl's `kCurves`) cost the eyes' pass
even where they are not used: with the night's and the other Tonemapping's carried all day, 0.6 ms on the Quest. The day now has its
own alone, and the dusk's and night's set is made beside it as the drive loads (Lighting::next_curves, ForwardRenderer::keep_ready),
taken in one frame as dusk comes. Pipelines come from a file between runs (docs/LAUNCHER.md "Building shaders"): on the Quest a
drive's first shaders 6.1 s without it, 0.07 to 0.08 s with; a change of Lighting in a drive 4.1 s against 0.05.

**The plain form** (2026-12-21). Where a pass draws without lights (by day; by night the draws no light reaches), the
opaque meshes whose material mirrors nothing (MeshSurface::fresnel_max 0), dry, are drawn in a form without the
reflection's code (forward.frag PLAIN), the track's and the cars', after the rest of the opaque (the least of the
queue's orders, so the cars still first). By Mesa's compiler the unlit form's 12 registers go to 9 (8 -> 10 waves),
its instructions 1530 -> 1145 in an Enhanced dry drive; a cut-out form gains nothing that way (still 12), nor do the lit
forms (their instructions fewer, their registers the same), so there is none of them. How much of the frame it covers,
in the simulated headset by day with the headlamps off: Magione's grid 12% (the road; the Miata's cabin mirrors a
little, so not it), Spa's 10%, the Highlands' 3%, the Nordschleife and SRP's Shibaura none (the Nordschleife's road
mirrors; at Shibaura the pass has lights by day). The picture the same on and off. `--plain-forms on|off` and the debug
panel's Display › Plain; the headset's log counts its draws. Taken out again the same day: on the Quest it saved nothing
(below), as the material variants of 2026-12-11 had not.

**The Quest's times for these, and triangles against pixels** (2026-12-21, ad95b29). Parked with the eyes fixed (render
scale 0.8, TAA and space warp on, 2x MSAA), VrApi's App= over 10 s, A/B/A in turn; clocks 599 to 640 MHz, PLS 0.
Qualcomm's own counts (`tools/shader-stats.py`, full registers): half precision took the lean form 12 -> 10, the ground's
13 -> 11, the cut-out 12 -> 11, the unlit 11 -> 10; the drive's switches (Enhanced dry) the lean and unlit to 9; the plain
form 8. Times:

| at | switch | on | off | saved |
|---|---|---|---|---|
| Magione 14:00, Enhanced | shaders by drive | 19.29 to 19.34 | 19.57 | 0.25 ms |
| Magione 14:00, Vanilla | shaders by drive | 18.02 to 18.04 | 18.71 | 0.68 ms |
| Magione 14:00, Enhanced | plain form | 19.32 to 19.34 | 19.31 | nothing |
| Barcelona 22:30, Enhanced | lean forms | 20.44 to 20.47 | 21.00 | 0.55 ms |
| Barcelona 22:30, Enhanced | shaders by drive | 20.47 | 20.76 | 0.3 ms |
| Barcelona 0:30, Enhanced | moon shadows (off saves) | 20.34 to 20.48 | 19.67 (at 599 MHz against 640) | 0.7 to 0.8 ms |
| Nordschleife 11:45, Vanilla, 991 | own draw distances | 22.73 to 22.75 | 23.05 | 0.3 ms |

The plain form gains nothing on the Quest though Qualcomm's compiler gives it 8 registers against 9: what it leaves out
was a branch its pixels already passed over. Triangles against pixels: render scale 1.0 against 0.25 (eyes at 0.31 of
the size), Magione alone and Highlands at the back of ten GT86s held on the grid: App 20.6 -> 15.1 and 22.9 -> 17.5 ms,
but the small runs at 492 MHz (the GPU less loaded) against 640; scaled to 640, the work that does not shrink with the
pixels (TAA's upscaling aside) is about 7.3 of 21.3 ms alone and 11.4 of 24.4 behind the grid: a third and a half, not
the 10 to 25% guessed. The render-stage trace (`ovrgpuprofiler -e`, then `-t 0.5`) at 1.0: binning 3.2 ms a frame alone
(14% of the GPU's stages), 5.6 behind the grid (23%), before each bin's own vertices in its render stage. So triangles
(and draws) are worth cutting: the own car's seat bake, opponents' levels, the track's hidden pieces.

What the mirrors bin (counted on the PC at the same place, mirrors in perspective): of each mirror's 115K triangles,
about half were the meshes drawn at any distance, which the pack kept whole: SRP's scenery and backdrop, 4 to 15 km
across, in every view and every pass. Cells of 64 m in place of 256 drew 16% fewer in the mirrors and 3% fewer in the
eyes for three times the draws. Those meshes are now cut too (docs/STREAMING.md "The pack"): the mirrors' triangles
0.340M -> 0.211M in all, the eyes' 0.403M -> 0.359M, for 2 more draws in the eyes and 9 in the mirrors; the picture
the same. Most of what is left in a mirror is the car's own meshes behind the driver. On the Quest (as above, eyes
fixed; both packs the headset's, ASTC pictures; two runs each): the frame's parts 36.15 -> 34.9 ms: the mirrors 3.85
-> 2.93, the eyes 21.0 -> 20.9 (by the counters 19.5 -> 19.35, binning 2.06 -> 1.95), space warp's motion 3.57 ->
3.43.

**Temporal antialiasing, an experiment** (the panel's TAA; `--taa`; off by default; render/temporal.h): the world is
drawn up to a quarter of a pixel off its place each frame and blended into the last ones, 30% the new frame's. One pass
writes the eyes and the next history together, with space warp's small motion picture for where each pixel was. The car
is left out, its edges MSAA's; `--taa-car` (the panel's Car too) takes it in, all but its mirrors' glass. (On by default for
a day, 2026-12-19, when the cabins were lit: 1.4 ms of the Quest's GPU behind a full grid at Magione, at 0.625 of the size, which dynamic
resolution paid with about a tenth of the size a side.) Without MSAA nothing else smooths its edges: the
panel turns it on with MSAA off. It needs both eyes in one pass and no foveation. The
world's pictures can be read up to 1.5 mip levels sharper against its blur (the panel's Textures; `--texture-bias -0.5`), with TAA
only: without it they shimmer. Off by default. All the measurements below were taken with it on.

The mirrors' pictures have their own (the panel's Mirror TAA, on with TAA; `--no-mirror-taa`): each with its history, drawn
in half floats with the depth in their alpha, which says where each texel was through the mirror as it was (what they show
stands still, but the car, which is left out). Mirror MSAA (`--mirror-msaa 2`) draws them with two samples (four until 2026-12-09, measured below); with
TAA, alpha-tested meshes in them keep hard edges for TAA to smooth (their alpha is the depth). A picture keeps its size while
the fit to the glass changes by less than a tenth, for its history.

Its cost on the Quest 3 (parked at Magione's first grid spot, linear lighting, space warp with steady edges, mirrors in
perspective and stereo, 2x MSAA; GPU ms, repeated within 0.1):

| Eyes | Off | On |
|---|---|---|
| 1.2 (2016x2112) | 21.0 | 23.6 |
| 1.0 (1680x1760) | 18.8 | 20.7 |
| 0.8 (1344x1408) | 18.4 | |

The GPU is full at about 24 ms, not space warp's 27.8: the headset's own compositing takes the rest. Of the 1.9 ms at
1.0, 0.5 are Textures+, 0.8 a pass over the eyes that only copies,
0.6 the filter. Blending the car too took 4.1 in all. Two of the four pixels around each taken from its quad's
derivatives cost 0.75 more than reading them; leaving out the history's write saved nothing. Drawing fewer pixels for a
temporal upscaler saves 2.6 ms from 1.2 to 0.8, about what this pass costs at 1.2.

Carried around Magione at 120 km/h from the grid (`--place 0 --glide 120`, 18 s, eyes at 1.2) it holds 36 a second: 21.9 ms
on average against 19.8 off, 27 the most in a second against 22. The GPU ran mostly at 599 to 640 MHz there; the table's
runs were at 545, where the same seconds leave no room.

The eyes' samples (the panel's MSAA, changed while driving; `--msaa`) and the mirrors', with TAA, the same place and eyes at
1.2, the GPU at 640 MHz (GPU ms, repeated within 0.03):

| Eyes | Mirrors | GPU ms |
|---|---|---|
| 2x MSAA | as they were | 21.1 |
| 2x | 4x MSAA | 21.3 |
| 2x | TAA | 21.2 |
| 2x | both | 21.6 |
| 4x | both | 23.8 |
| none | both | 19.8 (the car's edges jagged) |
| none, TAA on the car too | both | 21.8 |

2x MSAA with TAA is the choice: on the headset it looks clearly better than TAA alone, which saves nothing once it takes in
the car. Their flicker on the desktop (the software renderer has 4x MSAA, not 2x; against a picture with 16 times the pixels; lower
is steadier), at 250 and 12 km/h:

| Eyes | The world | The cabin | The mirrors |
|---|---|---|---|
| 4x MSAA, no TAA, mirrors as they were | 3.91, 2.13 | 0.25, 0.27 | 3.52, 1.90 |
| 4x, TAA, mirrors with both | 3.61, 1.67 | 0.26, 0.28 | 1.90, 0.93 |
| 4x, TAA on the car too, mirrors with both | 3.60, 1.63 | 1.18, 0.95 | 1.92, 0.95 |
| none, TAA on the car too, mirrors with both | 5.07, 3.18 | 1.73, 1.21 | 2.09, 1.14 |

Its picture, measured on the desktop (the Abarth's cockpit at Magione 300 m, 4x MSAA, 1280x720, 60 steps a second)
against one drawn at 16 times the pixels, what is seen through the windows only. Softness is the blur of the reference
that comes nearest; flicker, what is left changing from a frame to the next:

| | Off: softness, flicker | 10% new | 30% new (the default) | 45% new |
|---|---|---|---|---|
| 12 km/h | 0.40 px, 2.13 | 0.60, 1.40 | 0.50, 1.60 | 0.45, 1.93 |
| 250 km/h (as far a frame as 150 at 36 a second) | 0.40 px, 3.91 | 0.70, 4.35 | 0.50, 3.61 | 0.45, 3.48 |

**Dynamic resolution** (the pause screen, on in a new Quest install; `--dynamic-resolution`). Some cars and tracks hold 36 a
second at 1.0 and not at 1.2. With it the eyes are drawn at up to the resolution chosen, down to the player's Minimum Resolution, by the GPU's load
(`render/dynamic_resolution.h`).
- A change makes nothing again: the targets keep the chosen size and a part of them is drawn and shown (the engine's
  `Session::set_eye_array_area`; a patch to SDL, `SDL_UseGPURenderPassArea`, keeps the tiled GPU from clearing, resolving and
  storing the rest). TAA's history carries over, read from the last frame's part. In the simulated headset
  (`--dynamic-check`: another size every 8 frames) no seam shows between sizes.
- The load is each frame's own time on the GPU, with the size it was drawn at (`render/gpu_timer.h`; timestamps at the two ends of
  its command buffer, another patch to SDL). A first version went by the runtime's (`XR_META_performance_metrics`), which is new only
  about once a second: at Spa the size fell from 1.2 to about 0.95 at once, then had much room. The runtime's times are still logged
  beside ours.
- The rules (`render/dynamic_resolution.h`): a frame's cost is taken as a fixed part and one that goes with the pixels, the split
  learned from the frames either side of each change. Down at once to the size expected to fit when 3 of 5 frames are over 98% of
  the time between two frames; up at once to the largest that would fit the last half second's slow frames in 95%. Missed frames
  which the times do not explain take it down a little, for half a second or more (twice as long again soon, to 4 s).
- A version with small steps up and holds of 15 seconds took 13 to 18 seconds to be back after a heavy moment (a made-up GPU); this
  one takes half a second.
- Upscaling, the headset's own with TAA (the debug panel's TAA "Upscale"; `--no-dynamic-upscale` without): with TAA, only the drawn part gets smaller; TAA's
  history and the headset's image keep the size chosen, and temporal_upscale.frag enlarges the part to it, as Upscaling's
  presets do (below). Off, the part shown is as small as the part drawn and the compositor stretches it. TAA's pass then costs
  what it does at the size chosen, whatever the part. The panel's Hold (`--dynamic-hold <percent>`, of the size chosen, a side: with
  Upscale the part of TAA's picture drawn; the panel's "now" counts the headset's own size) holds the size, whatever the load, for comparisons. In the simulated headset at Magione (eyes 840 wide, against the same view drawn at 1680 with 4x MSAA
  and halved; the smaller pictures stretched bilinearly; RMSE of 255 through the windscreen, 6 frames):

  | | Parked: error, change a frame | At 120 km/h: error |
  |---|---|---|
  | TAA, the size chosen | 3.99, 2.06 | 6.07 |
  | TAA at 80% | 4.83, 2.02 | 7.29 |
  | TAA at 80%, upscaled | 4.39, 1.16 | 7.84 |
  | TAA at 70% | 5.30, 2.13 | 8.07 |
  | TAA at 70%, upscaled | 4.88, 1.16 | 8.49 |
  | 2x MSAA alone at 80% | 6.05, 0.13 | 7.07 |

  Parked, upscaling takes back about half of what the smaller size loses and halves the change from frame to frame; at speed it
  loses more than the stretch does, as the presets do. In the Quest, by eye, it is much the clearer: the headset's
  antialiasing since, at a blend of 0.45 (the desktop's 0.3).
- Temporal upscaling against the literature (2026-12-15): temporal_upscale.frag is Unreal Engine 4's TAAU as Yang, Liu and Salvi's
  survey (Eurographics 2020) gives it: a Gaussian over the new frame's samples, and the new frame's share by its nearest one (their
  eq. 9 and 10). Catmull-Rom in five looks, Halton jitter over 8 x the enlargement squared places, and a wider clamp where nothing
  moves are also FSR 2's, Jimenez's (Call of Duty, SIGGRAPH 2017) or Quantum Break's. Three cheap differences from them, as the
  panel's switches under TAA's Upscale (`--taa-share-speed <px>`, `--taa-box-falloff <k>`, `--taa-clip`; not kept in args.txt).
  All three are the headset's defaults since 2026-12-20, at 8, 2 and on (0, 0 and `--no-taa-clip` for the upscaler without
  them): first turned down in the headset as less steady, then found to take away a great deal of the artifacts when the
  picture is enlarged from the lower sizes. They do nothing where the eyes are drawn whole:
  - Moving: the new frame's whole share in every pixel where the picture moves this many target pixels a frame, in step below it.
    The history, resampled every frame, blurs as it moves the less the new frame counts (Yang et al., Amortized Supersampling 2009,
    eq. 11); our share falls to 0.06 far from a sample. FSR 2 caps the history's weight by speed in the same way.
  - Near box: the colours the history is kept within, each of the five samples counting exp(-k d^2) by its distance from the
    pixel (FSR 2's -2 to -3; UE4 shrinks its neighbourhood by the subpixel offset). Unweighted, they span about 4 target pixels at 80%.
  - Clip: the history moved towards the mean along the line to it until within, not each of luma and chromas clamped (Karis 2014).

  The same simulated headset (the reference drawn again with this build; the parked change a frame, and at speed the side window too):

  | | Parked: error, change a frame | At 120 km/h: windscreen, side window |
  |---|---|---|
  | TAA, the size chosen | 4.21, 2.99 | 5.58, 4.80 |
  | 80%, stretched | 5.51, 3.82 | 7.59, 6.38 |
  | 80%, upscaled | 5.27, 1.77 | 8.59, 7.12 |
  | Moving 8 (or 24) | 5.27, 1.77 | 8.14, 6.97 |
  | Near box 2 | 5.30, 1.85 | 8.34, 6.99 |
  | Clip | 5.30, 1.80 | 8.58, 7.04 |
  | All three | 5.34, 1.93 | 8.03, 6.81 |
  | 70%, stretched | 6.57, 3.32 | 9.18, 7.48 |
  | 70%, upscaled | 5.82, 1.83 | 9.31, 7.86 |
  | 70%, all three | 5.90, 1.99 | 8.89, 7.60 |

  Moving costs nothing parked and takes back almost half of what upscaling lost to the stretch at speed (8 and 24 alike: through
  the windscreen at 120 km/h the road moves more than 24 a frame). Near box helps at speed and costs a little parked; Clip
  changes nothing here. At 70% with all three, upscaling now beats the stretch at speed as well. Not tried: the 1-look history
  of Jimenez (the current frame's neighbours standing in for the history's, a bicubic's sharpening from one look: a cost to
  measure on the Quest), a per-pixel count of samples (Herzog et al. 2010, Yang et al. 2009: the history's alpha has 2 bits, taken),
  jitter by speed (Jimenez: 16 Halton places no better than 1 or 2 in motion; in every material's vertex shader).
- After the upscaler of AMD's FidelityFX Super Resolution 3.1 (its MIT source read for its methods; FSR 4 is a neural network,
  not for the Quest): its whole pipeline (7 to 8 passes in compute) costs more than it gives here (Snapdragon GSR 2 above; Arm
  ASR's published times scale to some 10 to 15 ms for both eyes at 1.5), so four of its pieces were built and measured. RCAS is
  kept, the headset's default; the other three were taken out for their cost (2026-12-16, the user in the headset):
  - RCAS (`--taa-sharpen <0..1>`, 1 by default in the headset; the panel's "RCAS"): temporal_sharpen.frag, a pass after TAA's
    from the history it wrote (TAA's pass then writes the history alone), the target sharpened against the four pixels beside
    each as far as none of its colors leaves their range, half as much where it stands out from them alone. Its strength grows
    with the enlargement: none at the frame's own size, all of it from 1.5 times a side (render::sharpen_strength; the panel's
    "By size"), or with `--taa-sharpen-fixed` it is the same at every size, drawn whole too. The user, in the headset:
    "absolutely worth the cost"; with it the least dynamic resolution goes back to 70%. It is the pause screen's Sharpen, and
    the compositor's sharpening is no longer asked for (Meta's halos too much for this).
  - Taken out: Flicker (a second history, RGBA8 at the target's size, of the last two frames' luma: a settled, slow pixel whose
    luma swung back kept its history past the clamp), Locks (a luma ridge a pixel wide among the new frame's 3 x 3 kept its
    history so while it lasted) and Settle (a pixel just revealed counting the new frame more, clamped tight and gathered wider,
    over three frames).

  The simulated headset as above (Magione, eyes 840 wide, against 1680 with 4x MSAA; error parked and at 120 km/h through the
  windscreen and side window, and the parked change a frame through the windscreen):

  | | Parked: windscreen, side, change a frame | At 120 km/h: windscreen, side |
  |---|---|---|
  | TAA, the size chosen | 4.21, 4.10, 2.99 | 5.58, 4.80 |
  | Flicker | 4.14, 4.07, 2.73 | 5.58, 4.85 |
  | Locks | 4.17, 4.09, 2.87 | 5.58, 4.80 |
  | Settle | 4.21, 4.10, 2.99 | 5.66, 4.92 |
  | All three | 4.12, 4.08, 2.68 | 5.66, 4.96 |
  | 80%, upscaled | 4.49, 4.70, 1.66 | 7.45, 6.31 |
  | RCAS 1 (0.5 at 80%) | 4.29, 4.49, 1.82 | 7.29, 6.21 |
  | Flicker / Locks | 4.47, 4.69, 1.62 / 1.64 | 7.45, 6.36 / 6.31 |
  | Settle | 4.51, 4.70, 1.68 | 7.45, 6.27 |
  | All four | 4.27, 4.50, 1.77 | 7.30, 6.21 |

  Parked, Flicker and Locks take a tenth off the change from frame to frame at the size chosen (less upscaled, where it is
  already half as much); at speed they do nothing, as meant (Flicker by its rule, Locks as the thin features move on). RCAS
  takes back about half of what upscaling loses to the size chosen parked, and some at speed, for a little more change a frame.
  Settle cannot show here what it is for (trails where things are revealed); at speed at the size chosen it costs a little.
  Not worth their cost in the headset; RCAS is.
  On the Quest 3 (the Eiger's short trail, parked, the player's settings without rain or other cars: eyes 1.25, 2x MSAA,
  space warp; 15 s of the runtime's GPU times a run, interleaved). The runtime set the GPU's clock by the load, 599 MHz for the
  lighter runs and 640 for the heavier, so the costs at 80% are in the GPU's cycles, as milliseconds at 640:

  | | Drawn whole (all at 640 MHz) | Held at 80%, upscaled |
  |---|---|---|
  | TAA as it is | 20.51 ms | 19.1 ms at 599 (17.9 at 640) |
  | Flicker, Locks and Settle | +0.8 | +1.4 |
  | Locks alone | +0.8 | |
  | RCAS (fixed 0.5 drawn whole; 1 by size at 80%) | +0.75 | +1.1 |
  | All four | | +2.2 |

  Most of what the three cost is their second history's reading and writing, not their sums: Locks alone costs as much as all
  three. On the same drive held at 80%, TAA with the car and no MSAA (`--msaa 1 --taa-car`) took 19.02 ms against 19.25 for TAA
  without the car over 2x MSAA, both at 599 MHz: a quarter of a millisecond, about 1%.
- With the first version (2026-12-08, eyes at 1.2, MSAA 2, mirrors in stereo with four samples) the runtime told 20 ms at Monza 1966
  (312/67, X-Bow), 21 at Spa (911 GT3 R) and the Eiger's short trail (M4); the size was down for 42% of the drive at Spa and 14% at the
  Eiger, with 8 frames late in 7 minutes at Spa after the start.
- With this one at Spa (Miata, eyes at 1.2, the mirrors at one sample; our times are 4 ms over the runtime's, the compositor's turns in
  them), by the GPU's clock:

  | | Eyes, average | At 1.2 | Under 1.0 | Changes a minute | Late frames |
  |---|---|---|---|---|---|
  | 545 MHz (level 4), 10 minutes | 1.02 | 1% | 31% | 26 | 2 |
  | 640 MHz (level 6), 5 minutes | 1.20 | 86% | 0% | 4 | 1 |

  (The limits were 97% and 93% in the first, 98% and 95% in the second.)
- A Quest 3 on battery stays at level 4 unless the app asks for more. [Level 5](https://developers.meta.com/vr/documentation/native/android/os-cpu-gpu-levels)
  (599 MHz) is for apps whose resolution follows the load or that trade a CPU level for it, level 6 for both. The app trades (the
  manifest) and, with dynamic resolution on, tells the runtime (VR.md, "Eye array area"): level 6 was given at once and held. On a
  charger the ceiling is 640 anyway, so compare runs only at the same clock (the log has it).
- It costs about 12% more battery (50 mAh a minute against 45: some 100 minutes from full against 110), and the battery reached 49 °C
  in 6 minutes instead of 11, nothing throttled. Not yet seen: whether level 6 lasts through a long drive.
- **TAA Auto** (the pause screen's TAA: Auto; `--taa auto`): below about 0.8 of the size chosen, 2x MSAA without TAA costs less
  than TAA at the size it leaves, so TAA is given up first. Off where, with it, the size would go below 0.75 (0.8 before 2026-12-14); back where the slow
  frames, with TAA's cost added, would fit at 0.8 or more for 3 seconds, straight at that size. TAA's cost over 2x MSAA's is
  learned at each change (the frames either side, at the size of the change through the cost model), from 1.8 ms at the headset's
  own size (the table above: 1.9 at 1.0); without it the size climbs right after a change, which is not taken for room. At least
  1.5 seconds between changes (to measure the change), never longer: changing quickly as a heavy, varying moment comes and
  goes is the point (2x MSAA at the larger size looks better than TAA at the threshold; the 10 s hold doubling to 80 s
  of before was taken out 2026-12-14). The frames carry whether they
  had TAA (`GpuTimer::time`), and only those drawn as frames are drawn now are judged. A change makes nothing: with MSAA off under
  TAA, the eyes' 2x targets and the renderer's 2x pipelines are made when Auto is chosen and kept
  (`ForwardRenderer::prepare_samples`; 2x color and depth, about 95 MB for two eyes of 1680 x 1760), and the mirrors keep their
  TAA either way. TAA's history starts again as it comes back. Each change and each measure is logged (`taa auto:`).
  `--taa-auto-check` changes them every 60 frames whatever the load: on Monado's simulated headset (eyes 1680 x 1080, MSAA off
  under TAA) each change took the targets made ahead in a microsecond of the CPU, nothing waited for, no frame late.

**Clarity.** The Quest 3's lenses show more pixels than the eyes are drawn with at 1.2, and the compositor stretches them
bilinearly. Two settings against the softness, with the eyes at 1.0 by default:

- Sharpen, on by default: TAA's own (RCAS, "Temporal upscaling" above; `--taa-sharpen`). The compositor's normal sharpening
  (`XR_FB_composition_layer_settings`, 0.3 ms of the compositor's time) was the first Sharpen, taken out 2026-12-16 for its
  halos; its quality sharpening (Meta Quest Super Resolution) sharpened too much and left rainbow-colored speckles. Both are back
  since 2026-12-20 for comparisons, for RCAS's cost (the debug panel's "Sharpen by", `--compositor-sharpen 1|2`, not kept in
  args.txt): RCAS's pass is then left out.
- Upscaling, Native by default (the panel, while driving): how much of the resolution is drawn, a side: Native all of it, Quality
  0.67, Balanced 0.58, Performance 0.5 (`--render-scale`, which takes any share from 0.25 to 1.5). Below 1 TAA's history and the
  headset's images keep the resolution's size, each of their pixels taking the samples the jitter put near it
  (temporal_upscale.frag). Without TAA, and above 1, the images are as large as what is drawn. In the tables further down
  "upscaled 1.25" is a resolution 1.25 times the eyes drawn.

The presets on the Quest 3 (the Nordschleife at 120 km/h, TAA with the car, 2x MSAA, sharpened, the GPU held at 690 MHz, 9 s; each
held 36 a second), and their error against the reference (Magione on a PC, as further down; at 250 km/h, 12 and standing). The
display has about 1.25 times the recommended resolution a side:

| Resolution | Upscaling | GPU ms: mean, the most | Through the windows | The cabin |
|---|---|---|---|---|
| 1.0 | Native | 18.2, 19.0 (again: 18.1, 19.2) | 13.6, 13.6, 13.8 | 6.6, 5.4, 5.4 |
| 1.0 | Quality | 17.4, 17.9 | 16.1, 14.4, 13.7 | 7.6, 5.7, 5.6 |
| 1.0 | Balanced | 16.6, 17.5 | 16.8, 14.9, 14.2 | 8.1, 6.2, 6.0 |
| 1.0 | Performance | 16.5, 17.3 | 17.6, 15.5, 15.0 | 8.7, 6.7, 6.6 |
| 1.25 | Native | 21.8, 22.6 | 12.0, 12.4, 12.4 | 5.5, 4.8, 4.6 |
| 1.25 | Quality | 21.2, 21.8 | 14.4, 13.0, 12.2 | 6.2, 4.8, 4.6 |
| 1.25 | Balanced | 20.5, 21.2 | 15.1, 13.6, 12.8 | 6.6, 5.2, 5.0 |
| 1.25 | Performance | 19.6, 20.4 | 15.9, 14.3, 13.6 | 7.2, 5.7, 5.5 |

Quality saves less than a millisecond, Performance about two: the upscaling's pass costs most of what the pixels did. Shares closer to
1 cost more than 1 (0.9: a millisecond). At 0.25 blocks and dark specks show at the cabin's edges.

On the Quest 3 (Magione, TAA, 2x MSAA, the GPU at 640 MHz), parked, and carried at 120 km/h for 18 s ("sharpened": by the quality
filter):

| | Parked, GPU ms | Moving: mean, the most | Seconds under 35 fps |
|---|---|---|---|
| Eyes at 1.2 | 21.4 | 21.8, 28.4 | 0 |
| 1.2, sharpened | 21.4 | 21.9, 25.4 | 0 |
| 1.3, sharpened | 22.7 | 23.4, 30.2 | 6 |
| 1.2, upscaled 1.25, sharpened | 23.9 | 25.8, 34.1 | 12 |
| 1.1, upscaled 1.25, sharpened | | 23.3, 30.5 | 7 |

What is seen through the windows, on a PC at 1280x720 for the eyes at 1.2, 2x MSAA, stretched to 1920x1080 against a picture
drawn at 16 times that: the error, and the softness in pixels of the 1920. "Sharpened" is a Lanczos stretch and an unsharp mask, in
the place of the compositor's filter, which a PC does not have:

| | 250 km/h | 12 km/h | Standing |
|---|---|---|---|
| 1.2 | 13.0, 1.0 | 12.7, 1.0 | 12.4, 0.9 |
| 1.2, sharpened | 12.1, 0.7 | 12.3, 0.7 | 12.4, 0.6 |
| 1.3, sharpened | 11.7, 0.7 | 11.9, 0.7 | 12.2, 0.6 |
| 1.2, upscaled 1.25, sharpened | 11.8, 0.7 | 10.8, 0.7 | 9.7, 0.6 |
| 1.1, upscaled 1.25, sharpened | 12.8, 0.8 | 11.6, 0.8 | 11.1, 0.7 |

Upscaling as a way to save time, sharpened in the same ways: the same places, and the error through the windows and in the cabin (at 250 km/h,
12 and standing):

| | Parked, GPU ms | Moving: mean, the most | Through the windows | The cabin |
|---|---|---|---|---|
| Eyes at 1.2 | 21.4 | 21.8, 28.2 | 12.1, 12.3, 12.4 | 6.0, 4.9, 4.8 |
| 1.0, upscaled 1.5 | 21.6 | 22.2, 28.3 | 12.8, 11.8, 10.8 | 6.6, 5.5, 5.4 |
| 1.0, upscaled 1.25 | 20.9 | 22.2, 27.9 | 13.3, 12.2, 11.2 | 6.7, 5.5, 5.5 |
| 1.0 | 18.6 | 19.1, 21.9 | 13.6, 13.6, 13.8 | 7.0, 5.8, 5.8 |
| 0.8, upscaled 1.5 | 18.8 | 19.8, 21.9 | 14.7, 13.2, 12.4 | 8.0, 6.5, 6.5 |
| 0.8 | 17.8 | 17.8, 19.9 | 15.4, 15.3, 15.3 | 8.3, 6.8, 6.8 |

The upscaling costs about what the pixels it stands in for do, as long as a pixel is this cheap: for the same time, eyes drawn
larger are better at speed and in the cabin, upscaled ones where the world moves slowly. Heavier pixels would turn that in its
favor; more geometry would not, since neither draws less of it. From 1.2 to 0.8, less than half the pixels, the frame goes from 21.4
to 17.8 ms (the latter with the GPU at 599 MHz, about 16.6 at 640): most of it does not depend on the eyes' size.

Measured and left out: Snapdragon GSR 2 (1.2 to 1.8 a side: 11 ms more, 27 a second; less like the reference than this
upscaler in the world, the mirrors and the cabin); the pictures read without the jitter, and a looser clamp where nothing moves, at
the frame's own size (no difference worth having); a sharpening in TAA's pass (it sharpens before the stretch: more flicker, no
less error). Not tried, for their published cost: Arm ASR (2.4 to 4.1 ms for 2.6 to 3.5 million pixels on an Immortalis-G720;
the eyes at 1.5 are 13 million) and FSR 3.1 (heavier, and in compute).

The track's shadow maps are drawn only when the eyes have gone most of a step (a quarter of the cascade's reach: 3, 15 and 75 m) from
its middle, which is put 0.8 of one ahead of them, the way they go (2026-12-22; before, at each cell of a grid of such steps in three
directions: on the Nordschleife at 120 km/h some 16 a second where it is now 6 in the simulated headset; on the Quest 20 and 7, and
22.0 and 22.1 ms of the GPU a frame down to 21.4 and 21.5), or the sun (the moon)
has turned 0.001, 0.002 or 0.005 rad since (the shadow of something 20 m up moving 2, 4 or 10 cm), one cascade a frame
at most (`render/shadow_turns.h`; each keeps the sun's direction it was drawn for). Before 2026-12-19 any turn of the sun
at all drew all three again: with the clock ten times as fast, every frame, 5.4 ms of the Quest's GPU (Highlands' pit box by night, the GT86, 1.48M triangles; now 0.57 and 0.20M, as with it still); and a streamed track's blocks coming in drew
them all at once too. The car's own map, every frame. The car's map holds the car as the sun sees it, whichever way it faces (its
model's box: a radius across the ground and a half-height, each rounded up to 5 cm so the texel holds still as it
turns and rides): the stock Abarth's 4.2 m square, texels of 2.1 mm, read over 4 x 4 texels weighted by a tent (four
bilinear comparisons placed between texels), about a centimetre of soft edge in the cabin. A map around the meshes' spheres with room for where the shadow falls (17 m,
texels of 8.3 mm) showed its texels as steps along every shadow's edge in the cabin. The finer map and its filter
cost about 0.5 ms at 72 Hz (10.3 -> 10.8 ms at the grid spot, 10.8 -> 11.4 at the hotlap start); four samples a texel
apart, 0.25 (a faint double edge). Sampling the maps costs about 2 ms of the frame.

**How far shadows reach.** The track's, 300 m (cascades of 12, 60 and 300: `--shadow-reach`); the other cars', 100
(`--others-shadows`). Quest 3, 36 fps with space warp, eyes at 1.0, TAA over 2x MSAA, driven by the AI for about a minute;
GPU ms a frame, the mean and the slowest after the first seconds (the frame has 27.7):

| The track's reach (cascades) | 160 m (12, 45, 160) | 300 m (12, 60, 300) | 500 m (12, 75, 500) |
|---|---|---|---|
| Brands Hatch Indy, 24 cars | 23.5, 25.7 | 23.5, 25.8 | 23.5, 27.0 |
| Eiger Nordwand short, alone | 22.6, 25.1 | 22.5, 25.2 | 22.6, 25.2 |
| Spa, alone | 21.8, 25.9 | 21.9, 25.7 | 21.9, 24.9 |
| Nordschleife, alone | 23.2, 27.2 | 23.2, 27.2 | 22.8, 28.6 |

At 160 m the inside of the Eiger's tunnel was sunlit until close; from 300 it is dark as it comes into view. The other cars'
shadows, with those 24 cars: none 22.8 ms, to 50 m 23.5, to 100 m 23.5.

**What casts** (2026-12-23; `--light-shadows on|off`, the debug panel's Light › Shadow LOD; on on the Quest, off on a PC, whose
picture stays as it was). From the back of a grid of 24 at Highlands, in a mod of 349K triangles, the shadow maps drew 598K
triangles in 950 draws a frame: the player's car 334K in 426, the others 251K in 518, the track 13K. Now 127K in 270:

- The player's car casts from one mesh made as it loads (`render/shadow_mesh.h`), and one for each part that turns: its
  opaque meshes, places alone, simplified until something would move by more than 3 mm (the map's texels are 2 to 3 mm, read
  over four): 63K triangles in 13 draws. Its cut-out meshes cast as they are.
- The other cars cast from their plainest level instead of the one before: 51K. Their map's texels are 10 cm, and that
  level moves nothing by more than 7 (made ones, at the Quest's detail).

The cabin's picture: 0.27% of its pixels more than 8 of 255 off at 13:15, 0.01% at 17:00, along shadows' edges.

**That grid on the Quest 3** (2026-12-23; held on the lights, the head still, the GPU at 640 MHz throughout, space warp, TAA over 2x
MSAA; the app's own time of a frame on the GPU), the car a mod of 713K triangles, each change on top of the last:

| | eyes fixed at 0.94 | fps |
|---|---|---|
| as it was | 35.1 ms (again at the end: 35.1) | 28 |
| the car's lighter model, 349K ([LAUNCHER.md](LAUNCHER.md) "Building LODs") | 32.0 | |
| the cars' shadows from simpler meshes | 30.8 | |
| the others' levels at half their distances ([RACE.md](RACE.md) "Full grids") | 28.8 (again: 28.8) | 34 |

With dynamic resolution: 33 fps at 0.62 (its floor, 29.3 ms) before; 36 held at 0.72 (26.1 ms) with all three.

The heaviest stretch of Magione at 72 Hz is the one after the first turn, 150 to 450 m along the AI line, facing the
pit straight's buildings (`--place <metres>`; `--glide <km/h>` carries the car along the line, for a pass as a driver
sees it): parked at 350 m, 12.9 ms with the GPU 99% busy (the start, 10.5), 414 draws and 0.58M triangles. There,
sampling the shadows took 2.7 ms: the car's map 2.0 (its nine samples 1.2 of it), the track's cascades 1.6. The same
4 x 4 footprint with four tent-weighted samples looks the same (pixels within 13 of 255) at 0.75 ms less; reading the
car's map first and the cascades only where it is not all shadow (the cabin under its roof), 0.6 less: 12.9 -> 11.5 ms
parked, and a pass through the stretch at 100 km/h 10.2 to 10.9 ms a second (at most 11.5), from 12 to 12.6. Not
reading the car's map on the track's surfaces in the cabin view (no shadow of the car on the ground): 0.2 less, not
done. Not done either: leaving out meshes smaller than 0.2 to 0.4% of their distance across (21 to 29 fewer draws, no
change), meshes under a few texels in the shadow maps (none here). A cascade drawn again costs 0.3 to 1 ms (the
farthest most, 0.26M triangles). Colours and lighting are
worked in half precision (about 0.5 ms less). The app's CPU work is 1.6 ms a frame (the engine's `GT3R_VR_TIMING=1`).

The pictures of both are the same pixels. The desktop's GPU timings are left out: the fence's wait includes the queue's
on an idle desktop GPU, and they vary more between runs than between the two. The Quest's GPU time (its own metrics)
decides.

**Sky and weather.** The sky, the sun's and the ambient light and the fog come from the race's weather
(`--weather`, default `3_clear`; docs/formats/assetto_corsa.md "Weather"); the sun's place from the time of day
(`--time 10:00` by default, or `--sun-angle` as `race.ini` has it) and the track's `lighting.ini`. The sky is drawn after the opaque meshes,
only where none was (the far depth), before the blended ones, as AC draws it from the weather's colours (fitted to its
pictures), with the weather's clouds over it: the game's cloud pictures drawn once into a cube when the drive starts
(each a quad at infinity; laid out anew each time a drive is read, as AC does each time it starts, `--cloud-seed <n>`
repeating one) and lit by the weather as the sky is drawn (they do not drift yet); under the Enhanced preset our own
procedural clouds instead (docs/CLOUDS.md). Materials with a fresnel reflection (glass, paint,
chrome; not the ground's, which shows none in AC's picture) reflect the reflection map. Everything is lit in display
space, as AC draws with its post-processing off (docs/formats/assetto_corsa.md "Light"). `--lighting linear` lights
in linear light instead: smoother falloff, blending and edges, its sun and ambient rebalanced to come closest to AC's
picture. Its reflections are added in display space even so: the materials' shares are of display space, and the same
share added in linear light shows far more on a dark material (✔ the Abarth's black leather wheel, `ksPerPixelNM` with
`fresnelMaxLevel` 0.035, turned a metallic grey; added in display space it looks as it does in display lighting). The
sun's highlights are added, and the fog mixed, in display space for the same reason (✔ Monza 1966's dark blue
billboards, `ksSpecular` 0.075, turned pale grey).

**The reflection map.** A cube of the track around the car (`--reflection-size`, 128 pixels a side by default, 0 for
the sky alone), centered on the car, holding the colours as drawn. It is drawn with the track's opaque and
alpha-tested meshes and the sky, one face a frame by default (`--reflection-faces`, 1 to 6; all six on the first),
with its smaller levels made after each. A material reads it as blurred as its gloss makes it (its specular exponent n
times its `txMaps` green: the level whose texel spans 90 / n degrees, as measured in AC). Moving items (the car
itself), blended meshes and meshes too small to cover a few of its pixels at their distance are left out. The headset
panel sets its size (Sky, 64 to 512) and its faces a frame while driving. Its cost on the Quest, with the ground no
longer reading it, is to be measured again. Drawn a face or two a frame, a face is up to five frames old, and at speed what it shows dragged behind
the car on a wet road (at 100 km/h and 36 frames a second, a face six frames old was drawn 4.6 m back). Under Enhanced
(`light::Look::steady_reflections`, `--steady-reflections on|off`) each face keeps where it was drawn from, and a
material looks it up as from where the car is now: to where its ray, from there, meets a sphere 15 m about where the
face was drawn (`--reflection-proxy <metres>`, 0 as drawn; `ForwardRenderer::draw_reflection`, forward.frag
`cube_way`), then at the distance the face holds there: each face writes in its alpha how far what it shows is from
where it was drawn (d / (d + 10 m), 1 the sky), read once at the sphere's way, the ray taken on to that distance. With
the sphere alone a face's error grew until it was drawn again and its reflections jumped back each round (seen on the
headset at one face a frame); with the distance, a face frames old lines up with a new one but for what it could not
see (and the moving cars, which it does not hold). At night in heavy rain at 82 km/h, one face a frame against all six:
0.40 levels off on average as drawn, 0.19 so. On the Quest (the user's settings, the grid at night in the rain) the lookup cost 1.35 ms of the eyes' pass read
at the face's level 1; read at level 3 (distance changes slowly) and left out for materials blurred past about 10
degrees (exponent under 9), 0.9 ms (22.3 against 21.4 without it); its code alone, off, 0.35. With all six drawn each frame nothing changes. On the Quest (2026-12-13, the user's settings) the map at
512 drawn two faces a frame took 3.5 ms against 1.1 at 128 and one, the user seeing no difference between the sizes.

It is looked up only where it counts for something: in the cabin most surfaces see no sky the way they would mirror it, or
say they mirror nothing. From the seat that leaves it out on 30% of the frame at Magione (the Miata) and 61% on the Nordschleife
(the 991 Turbo S), with the same picture; nothing to measure on a PC, the Quest's to be measured.

**Mirrors.** A car's mirrors (`data/mirrors.ini`; docs/formats/assetto_corsa.md "Mirrors") show what is behind,
unlit, drawn only for the mirrors in view in that frame, and as cheaply as it can be: one sample a pixel, no shadows,
no reflections, no blended meshes, no mirrors, meshes covering under about two of its pixels left out, and every mesh
with draw distances taken as three times as far, so the plainer far versions stand in and what has none drops out
sooner; nothing beyond the game's reach (400 m). The ground keeps its own draw distances, so the mirrors show no
holes in it: the meshes with draw distances most of whose vertices either lie on the track's physical ground (any
`surfaces.ini` surface but a wall; whatever they are named, as the Nordschleife's physical meshes are not the ones
drawn) or face up (within 45 degrees of straight up: terrain with no surface). ✔ The Nordschleife: 1,027 such meshes
(169 on its physical ground alone, 114 on its road and kerbs), Magione 137. Their cost: from twelve places on the
Nordschleife 1.3 to 2.7 times the mirrors' triangles of the road and kerbs alone (208k to 362k), and twice them on
Magione's grid (456k); with the road and kerbs alone, the mirrors showed holes in the grass and the banks beside it. Two settings, each on or off (the headset's panel; `--mirror-perspective`, `--mirror-stereo`), and
`--no-mirrors`:
- Neither (as AC draws them): one picture, 4:1 (`--mirror-size`, 512 pixels wide by default, 0 for none), drawn from
  the driver's eyes straight back with the game's field (10 degrees high), each mirror showing its part at its UVs.
  The cars are left out (the car itself, which AC's mirrors do not show). ✔ From the Abarth's seat on Magione's grid:
  104 draws, 122,059 triangles (the eyes' view: 288 draws); on the Nordschleife's: 43 draws, 78,814 triangles.
- Perspective: each mirror (a mesh's separate pieces each one) its own picture (its longer side `--mirror-size`), the
  reflection of the eyes' view through its plane (its glass's, fitted when the car is read), so it changes as the head
  moves. Each mirror's plane is aimed as a driver sets a mirror, from the car's `DRIVEREYES`: the one inside straight
  back, one outside back and outward so its inner edge looks straight back past the car's side; level. The models'
  glass is not aimed so (docs/formats/assetto_corsa.md "Mirrors"). The car itself shows in them, with its cabin as seen
  from outside (`COCKPIT_LR`, its sky worked out in the body without the cabin seen from inside) in place of the one
  seen from inside (`COCKPIT_HR`). ✔ Abarth, Magione's grid, its two mirrors in view: 205 draws, 234,921 triangles;
  the Porsche 911 GT3 R's three: 228 draws, 338,560.
- Stereo: each picture for each eye, both drawn in one pass where the headset draws both eyes in one (multiview): the
  mirrors show depth. Without perspective: the one picture from each eye, looking straight back.

❓ Their cost on the Quest is to be measured.

**The car's own shade.** When a car is read, each of its vertices gets the share of the open sky it sees past the car
itself (`render/sky_visibility.h`: the opaque triangles in a 4 cm grid, glass letting the sky through, 32 rays a
vertex; the stock Abarth's 72,554 vertices in 0.06 s on a desktop, 0.08 s on the Quest 3), and the mean direction of
the rays that leave. By day the ambient light is
not dimmed by it, as AC's is not (docs/LIGHTING.md "Cabins"); by night, ours, it keeps 0.55 + 0.45 of the share. A reflection counts as far as
it falls within the cone of open sky about that direction: chrome that faces a window mirrors it, while the dash and
the wheel do not take on the grey sheen of an outdoor sky that AC's picture does not have. No cost a frame (the
Quest's GPU time at the grid spot 10.65 ms). ❓ Lit in display space, the Abarth's metal hub ring (`INT_Volante_METALLO`) and spoke trims come out
darker than the light silver of AC's picture; with their reflection not held to the open sky they come close.

**Fine detail.** Every picture has its full chain of mip levels and is filtered anisotropically (`--anisotropy`, 4x
by default). A picture drawn only by alpha-tested meshes (fences, leaves, railings) keeps its cover in its smaller
levels (each level's alpha scaled so the share of texels over the threshold stays the full-size picture's), so thin
wires and leaves do not thin out with distance; with MSAA, an alpha-tested edge's alpha is the share of a pixel's
samples it covers (alpha to coverage, sharpened to about a pixel), so its edge is smoothed like a triangle's. Neither
costs a measurable time on the Quest. Widening a highlight by its normal's change across the pixel and spreading the
sun's reflected disc over the pixel's change of direction (so neither flickers on fine curves or far away) changes
little that is seen and costs 0.7 to 1.4 ms at 72 Hz; neither is done.

**Against Assetto Corsa.** `tools/ac-compare.py --out <folder>` (Linux, AC installed under Steam's Proton) puts the
same view in both one above the other: AC on the grid (one car, the clock stopped, a weather and sun angle) from its
cockpit camera, and open-ac from the driver's eyes at the same spot, both 1600x900. It runs AC by itself: it writes
the race into the Proton prefix's settings, starts AC, presses F1 and F8 in AC's window (only while that window is the
active one) and closes it again. `--ours-only` renders our side again against the last capture. It refuses an install
with Custom Shaders Patch.

`tools/ac-sweep.py --out <folder> --track <track> --layout <layout>` compares views all along a track with vanilla AC,
run apart from the player's install and settings (a copy made of links, without Custom Shaders Patch, its own Proton
prefix, a headless gamescope), and prints each view's mean difference. At 12:00, `3_clear`, in display lighting:
Monza 1966 4.9 to 9.9 levels of 255, Eiger Nordwand's short layout 4.4 to 8.2; the rest is mostly the road's grain
and leaves' edges, a pixel apart. Known to differ: shadows (sharper than AC's), the spectators of `camera_facing.ini`,
and Eiger's centre line, white towards the sun in AC (`ksPerPixelReflection` with all its fresnel numbers 0).

**The vanilla baseline.** What is matched to AC is kept as the floor: features past it (24-hour time, lights, weather;
the Custom Shaders Patch's and Pure's kinds of looks) are enhancements, each switched on its own, and with them off the
picture is today's. `tools/baseline.py capture` renders nine fixed views (Magione, Imola and the Shutoko Revival
Project; seat, chase and flown cameras; fog to evening; display and linear lighting; a car braking) into `~/.cache/open-ac-baseline`,
and `tools/baseline.py check` renders them again and fails when a pixel moved more than 2 levels. A shot's frames are
each 1/60 s (its physics and its chase camera alike), so the same build gives the same pictures; they are made from the
player's content and never committed. A change that brings the floor itself closer to AC is captured again on purpose,
its changed views looked at first (2026-12-10: the cars' ambient shadows, docs/formats/assetto_corsa.md).

## Steering feel

One model of the force at the steering wheel, for a force-feedback wheel (the desktop the main test bed, a Logitech
G920; the Quest the check) and for the Touch controllers' vibration standing in for the force they cannot apply. The
plan, its first cue (the wheel's lock), how the game's own force is learned by observation, and the open questions:
docs/FEEL.md.

## Milestones

| | What | State |
|---|---|---|
| 0 | The repositories; Assetto Corsa's car files read (data packs, models, pictures, text files, instruments); a model viewer | ✅ |
| 1 | The multiview spike on the Quest; the forward renderer's first pass (opaque, textured, one light) in the viewer, desktop and headset | ⚠️ SDL's multiview (the engine's patch) and the first pass in a headset, checked on Monado; the forward renderer on the desktop (a stock car on a stock track); the Quest's measurement to come |
| 1b | The manager: the install and mods folder found, cars and tracks listed with their pictures, a session chosen and started; the Quest's panel and the switch to immersive and back | the launcher (LAUNCHER.md) does all but the mods folder |
| 2 | Tracks: `models.ini`, the track's `.kn5` files, `surfaces.ini`, the AI line and pit boxes; a track in the viewer | ⚠️ models, places, surfaces and collision; the AI line (`fast_lane.ai`, RACE.md "The driver") |
| 3 | A car driven on a track: the road's surfaces, a first car model (engine, gears, a tire curve from `tyres.ini`), a chase and in-car view | ✅ driven with keys or a pad (PHYSICS.md, DRIVING.md); its wheels turn, steer and ride; chase, in-car and free cameras |
| 4 | The headset: the seat at the car's eyes, the cabin simplified for the eye, its instruments, the steering wheel, controllers and wheels | ⚠️ the Quest app (android/README.md) drives from the seat at DRIVEREYES with the controllers (grips as the wheel), the steering wheel turning, the instruments (needles, lamps, readouts) working; the cabin simplified, wheels to come; its frame times to measure |
| 4b | The HUD: lap timing, packages of RmlUi documents, the hot-lap set on desktop and headset (HUD.md) | ⚠️ lap timing, its sectors, counting laps and the delta; RmlUi drawing on PC and Quest (0.1 ms a frame on the Quest); HUD API 1.0, packages with their rules, layouts (the player's own over a package's) and the theme from the tokens (a check package); `openac.essentials` on a PC (session, lap and delta, times and sectors, speed and gear with shift lights, pedals, the map); the headset's pass to come |
| 5 | The car simulation proper: suspension geometry, the tire model, aero, drivetrain, from the car's data | |
| 6 | Sound, mod installs and updates in the manager, AI cars, online races | ⚠️ sound; races (RACE.md): a grid chosen in the launcher races from the lights to the flag, with contact and passing; mod installs; online designed (docs/MULTIPLAYER.md) |

## Open

Everything known to be left, in one place; each item's facts are in the document named.

**Races** (RACE.md "Plan"):
- Mistakes where people make them: in braking zones, and more often with someone close behind.
- The first corner: larger gaps, fewer passes begun until the field has spread out. Three ways tried were no
  better (RACE.md "Plan", step 4).
- Being lapped: no racing the car that laps, no sudden slowing.
- The driver's pace against the game's own AI, measured.
- The one hard crash known in 192 races: a pass into a braking zone that fails 20 m back (Monza 1966).
- A car that has spun coming back onto the line before fast traffic, and that traffic not slowing for it: one pile-up of
  eight in 128 races, at up to 32 m/s (Monza 1966, `--seed 24`; RACE.md "The start").
- Drivers' hands do not follow the wheel (`steer.ksanim`); every driver wears the default suit whatever the skin.
- The drivers are not among the base files the PC's Headset screen sends (`base_files()`, openac/base/game_folder.h);
  `tools/quest.sh push` sends them.
- In the headset: the full grid since contact and passing (smearing, its frame rate), the race's end and its results
  on the panel, the pause screen.
- A clutch of the player's own (a pedal, a button): `Controls::clutch` and `auto_clutch` are in the simulation, no input
  gives them yet. With it the grid holds only the brake: the clutch is the player's.
- Not planned yet: pit stops, fuel and tire wear, damage, flags and penalties, qualifying. Online is open-ac's own,
  peer to peer (docs/MULTIPLAYER.md).

**Lighting** (LIGHTING.md):
- Exposure that adapts (2026-12-18): the picture's dynamic range is narrow. Brighter in a cabin or a tunnel, darker out in the
  sun, by what is looked at, would leave the light itself alone; under Enhanced only. Raising the ambient light for the cabins'
  sake (v0.3.0) made the world overbright: undone (docs/LIGHTING.md "Cabins").
- Changes to the light are looked at in the headset before a release.

**Frame rate on the Quest** ("Dynamic resolution", "A full grid's frame, by part"):
- A full grid at eyes 1.5 runs 31 to 32 fps, about 3 ms over. Left to cut: space warp's motion pass (3.3 ms, all the
  geometry again), the mirrors (2.2), TAA (2.2); the other cars' draws (about 22 a car) drawn as instances.
- A lit street by night ("A lit street by night, by the GPU's own counters"): shaders specialized to the frame's
  switches and the material's kind (0.9 ms for the frame's alone, measured); the mirrors drawn in turn; the eyes' 40
  bins at 2x MSAA. (The meshes drawn at any distance, cut in the pack: 1.25 ms of it.) The eyes' shader in three
  forms by the frame's lights (docs/LIGHTING.md "Lights at low resolution"): at eyes 1.25, 6.7 ms off the frame with
  the lights on, 3.45 without them. Left of the lights' cost in the eyes (3.4 ms): reading the pass's depth about
  0.8, the nearest texel read again 0.3, the rest their two filtered reads and the arithmetic. TAA takes 1.1 ms more
  with the lights on (3.7 against 2.6 at eyes 1.25), from the picture alone: it leaves the history unread where a
  pixel and its four neighbours are within kFlat, and without the lights most of the street is near black (on the
  desktop, 42% of pixels read the history with them, 10% without; on the Quest 5.7 texture reads a pixel against 5.1).
  By day it costs as with the lights. Its pass is held by texture reads (the pipes 93% busy).
- ✔ A floor for dynamic resolution relative to the size chosen: the pause screen's Minimum Resolution, 50% by default (docs/PAUSE.md).
- Whether the GPU's clock lasts through a 20 to 30 minute drive.
- The treeline dragging against the sky under space warp when the head turns.

**Image** ("Clarity", "The reflection map", "Mirrors"):
- Our own sharpening after TAA, its strength following the output resolution, tuned by eye in the headset.
- Mirror TAA makes no visible difference in the headset; its pass does not use the motion buffer.
- Reflections: six faces a frame measured on the Quest; `isAdditive 0` on car materials; our reflected wall sits lower
  and wider than the game's.
- Chrome rims and metal trims too dark; the gauges' emissive light.
- A write-up on native-resolution TAA for standalone VR, its measurements kept outside the repository.
- The sun's disc and the clouds' drift (formats/assetto_corsa.md).

**Driving** (PHYSICS.md "Not yet", FEEL.md "Open questions and research"):
- The stick's steering assist reworked after Advanced Gamepad Assist (2026-12-17, docs/PAD_STEERING.md): to be tried
  in the headset and tuned (Wheel › Stick steering).
- Force-feedback wheels, the desktop first.
- The car simulation proper (milestone 5), and the reference harness that measures it against the game (APPROACH.md).

**Sound** (SOUND.md): checked against recordings of the game (risk "Sound", step 6; other cars' against drive-by
recordings, tools/ac-driveby-sound.py); the bank's effects of kinds 12 and 19; the tire sound skipping once in the
Nordschleife's Karussell (never seen again).

**Launcher and the headset's files** (LAUNCHER.md, HEADSET_TRANSFER.md "Steps"):
- The Headset screen sending to a Quest on the cable, tried live; GNOME's gvfs, libmtp and Windows' WPD routes;
  Remove and Back up; the switch between USB and ADB.
- Windows: `open-ac.exe` finds its screens and fonts in `assets/` beside it, so it ships as a zip with that folder.
- The mods folder; a kept copy of the library, read again behind it.
- The HUD's headset pass, point-to-point layouts (HUD.md), mod HUDs (the game's and CSP's apps).

## Risks

- **Track size**: tracks of millions of triangles and hundreds of pictures; the Quest needs them simplified and
  compressed ahead of time, and culled. Tracks too large to hold: docs/STREAMING.md.
- **Materials**: content made for a PC renderer and, often, a graphics extension's shaders; each shader we cover is
  work, the rest falls back to plain diffuse.
- **Physics**: the long pole. Cars drive by numbers made for one simulation; ours reads the same numbers, so cars will
  not drive the same until the model is close. How it gets close: docs/APPROACH.md (measured against the game, never
  derived from its program). Cars with CSP's extended physics add a closed, changing model to approach the same way.
- **Sound**: cars' sounds are in FMOD Studio banks (`sfx/*.bank`, built with FMOD Studio 1.08), played by our own
  mixer (no FMOD runtime). Every car bank of the install (178, mods included) holds 16-bit PCM: no decoder. A bank is
  a RIFF tree (`FEV `): events, timelines, parameter sheets, parameters, controllers and curves (automation), wave and
  multi instruments, the sample list, and the samples (`SND`, an FSB5). The steps:
  1. ✔ The bank: the tree, the samples (rate, channels, loops), `GUIDs.txt`'s event paths (`event:/cars/<car>/...`).
     Facts in docs/formats/fmod_bank.md, each field found by matching the SDK's FMOD project (`sdk/audio`: the Tatuus
     FA01's events as written) against the stock `tatuusfa1.bank` built from it.
  2. ✔ The events: instruments placed along a parameter (`rpms`), each pitched from its own reference rpm, volumes by
     curves on parameters (`throttle`: load and coast), loops, multi instruments.
  3. ✔ The mixer (SDL audio): voices resampled for pitch, looped, mixed; the events on parameter sheets fed by the
     physics (`rpms`, `throttle`, `speed`, `drivetrain_speed`); `engine_int` in the car, `_ext` outside, placed where
     the guide puts each emitter, attenuated by distance and panned by the head (docs/SOUND.md).
  4. ✔ The car's other events: timelines and their loop regions, envelopes and random pitch; gear shifts, the limiter,
     backfires (`sounds.ini` `[BACKFIRE]`), the turbo's `boost`, the wheels and skids at each wheel (`[SKIDS]`); the
     Doppler shift; the game's levels (`cfg/audio.ini`).
  5. ✔ The banks' low-passes and EQs; `common.bank`'s surfaces under each wheel (the track's `surfaces.ini` `WAV`)
     and the body's hits and scrapes on the track; bodywork, the horn, the turbo's blow-off.
  6. Checked against recordings of the game on the same scripted runs; traction control (once the physics has it).
- **The Quest's panel and immersive mode in one app**: the system's rules for a panel app that starts an immersive
  session (one activity or two, what SDL's Android glue allows): ✅ two activities in two processes, tried on a Quest 3
  both ways (android/README.md).
