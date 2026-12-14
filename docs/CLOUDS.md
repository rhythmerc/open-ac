# Clouds: our own, procedural

AC draws its clouds as pictures on quads at infinity (docs/formats/assetto_corsa.md "Weather"); open-ac draws those
under the Vanilla preset, as AC does. Under Enhanced, the sky's clouds are our own: a layer of cloud a kilometre or two
up, kilometres across, carved from noise by a weather map, drifting with the wind, lit by the weather's sun (or the
moon) and sky. They are a **look replacement** (docs/LIGHTING.md): one switch, off under Vanilla.

| Switch | Flag | |
| --- | --- | --- |
| Clouds | `--clouds procedural \| game \| off` | Ours (Enhanced), the game's pictures (Vanilla), or none. The headset's debug panel: Look, "Clouds". |

Ideas from Guerrilla's talks on Horizon Zero Dawn's clouds (SIGGRAPH 2015 and 2017: a weather map of where cloud is,
a height profile by kind, Perlin-Worley noise wearing it away) and Hillaire's on Frostbite's (SIGGRAPH 2016: light
scattered many times as a few octaves of the once-scattered). The code is our own.

## The weather that shapes them (`render::CloudWeather`, `src/openac/render/clouds.h`)

Seven knobs: **coverage** (0 none, 1 overcast), **type** (0 stratus, a flat sheet; 0.5 stratocumulus; 1 cumulus,
tall heaps), **density** (how much light a metre takes, times the usual), **base** and **thickness** (the layer, metres
above the eyes), **wind** (m/s) and its **heading** (degrees from +z towards +x). A weather system changes these over
time (and the weather's colours, which light them): nothing else needs to know. By hand: `--cloud-cover <0..1>`,
`--cloud-type <0..1>`, `--cloud-density <x>`, `--cloud-base <m>`, `--cloud-thickness <m>`, `--cloud-wind
<m/s>[,<degrees>]`, each replacing the weather's. An eighth, **rain**, is what the heaviest of them let fall (light/rain.h,
docs/RAIN.md; `--cloud-rain <0..1>`): it falls where their cover is heavy, and changing it does not draw them again.

From AC's weathers (`light::cloud_weather`, ours, read off the keys as their skies show): none where `[CLOUDS]`
`NUMBER` is 0 (the clear and foggy ones); else as much of the sky as the weather's sun is weak (its `[SUN]` `HIGH`
strength against `3_clear`'s 20): 0.35 of it in heaps under a full sun (`4_mid_clear`), 0.77 and flatter at 6
(`5_light_clouds`), an overcast sheet with none (`6_mid_clouds`: 0.9; `7_heavy_clouds`, its ambient light weaker:
1.0, twice as dense and lower). Their drift from `BASE_SPEED_MULT` (x 2500: 0.0015 is 3.75 m/s, 0.004 is 10 m/s).

## What they are carved from (`render::make_cloud_textures`)

Made once on the CPU when first wanted (about 0.1 s on the PC's 8 threads), tiling:

- **Heaps and billows**: a cube of 64^3 texels (1 MB) spanning 5 km: r is Perlin noise raised by Worley noise's
  billows and widened by finer billows; its values re-spread evenly over 0..1 by their rank, so that a share c of it is
  above 1 - c and a coverage c covers about that share of the sky. g, b, a: Worley's sums at 4, 8 and 16 cells
  across. Read again 7 times finer (700 m) as the detail that wears the heaps' edges.
- **The weather map**: 256^2 texels over 48 km: r where clouds gather (Worley's cells about 2.4 km across over Perlin's
  patches of 12 km, spread evenly as the heaps are), g how their kind strays from the weather's.

A point's density: the map's local coverage (`coverage x (0.35 + 1.3 r)`, up to 1.4, so an overcast sky has no holes),
the height profile of the local kind (a sheet in the lowest fifth of the layer, heaps through all of it, rounded at
the top), the heaps times the profile cut at 1 - the local coverage, then (in the march) worn by the detail, wisps at
the floor and billows above. The wind carries the map and the heaps; the detail drifts a fifth faster, so edges churn.
The place and the drift are wrapped into each texture's period in double on the CPU, so the shader adds small floats.

## The cache (`render::CloudCache`, `src/openac/render/cloud_cache.h`, `shaders/cloud_march.frag`)

Clouds are kilometres away: both eyes see them alike and the car's motion hardly moves them. So they are drawn into a
cube of directions around the eyes (256 texels a face, half floats: their light and how much of the sky they hide),
which the sky reads once a pixel as it read the game's pictures (sky.frag; the reflection map and the mirrors draw the
sky too, so they show them). The eyes' pixels pay nothing more.

The cube is drawn again a slice at a time: each frame a band of rows on the faces, 1/16 of its texels (6 x 4096; the
face straight down is left out after the first frame: 5 x 4096), so all of it every 16 frames (`--cloud-slices <n>`; `--cloud-size <texels>`). The first frame draws all of it, and so does
a jump: the weather changed (but its wind), the light turned more than 2 degrees or changed by a fifth in a frame (the
clock set), or the eyes moved a kilometre.

Each texel marches its direction through the layer between two shells around the earth (so the layer reaches down to
the horizon, as clouds do, until 80 km out; at most 6 km into it, its first few hiding the rest): 12 coarse steps
until one lands in cloud, then back half a step and on in steps of 120 m at most (28 in all), so a cloud's face is
lit where it is; coarse again after four without cloud. The coarse density first, the detail only where there is
cloud; the noise read at the mip level of a texel's width there (far clouds would shimmer otherwise). At each step
with cloud, two steps towards the light (150 and 600 m), three octaves of scattering (each less of the light, through
less of the depth, less forward), plus the sky's light, less at the layer's floor. The steps start a share of a step
along, by a pattern of the texel's own that moves each refresh, and each band drawn again goes into what it held by a
quarter (a running mean: the few steps smooth out over a few refreshes; a jump takes the new alone). Far clouds go
into the horizon's colour (most of the way 30 km out). Their light, in display space as the sky is: the sun's (or
the moon's) times 0.22, held to 3.5 at most in its brightest channel (AC's low sun is 9 in `3_clear`: a sunset's
clouds would be white), and the sky's (0.18 of the ambient light's and 0.2 of the sky's half way up; half that at the
floor), fitted by eye: a sunlit heap white, its shade a light grey, backlit cores darker with bright rims.

Day, sunset and night follow the weather's colours (`light::day_light`): the clouds are lit by `Lighting::Sky`'s
`cloud_light` from `cloud_light_dir` (the sun's light, display space, going as the sun sets; the moon's by night),
and by the sky's colours, which go to the night's.

## Their shadow (`render::cloud_light_through`)

The cheap way: each frame one ray from the car towards the sun, 8 steps through the layer on the CPU (the same coarse
density as the march), eased over a fifth of a second; the sun's light and highlights times 0.15 + 0.85 of what gets
through. The whole scene darkens as a cloud passes over the car, not each place by its own cloud. `--cloud-shadows
on|off`.

## Cost

The desktop VR build (RTX 3060 Ti, Monado's headless headset, `--gpu-parts`' "clouds", Magione, `4_mid_clear`):
0.36 ms a frame at 16 slices (the GPU idling at a low clock there: the eyes 3.3 ms); the whole cube every frame
(`--cloud-slices 1`) 1.5 ms at a higher clock (about 2.1 at the same), so a slice is about 0.13 ms of marching and the
rest the two passes' fixed cost. Each frame marches about 12,000 texels to the end (the face straight down is left
out, the side faces' lower halves end at once): about 12 coarse steps of two reads (the map, the heaps) and 4 to 8
in cloud of seven (the detail and two reads each for two steps towards the light), some 60 to 80 texture reads and
1,500 operations a texel. On the Quest 3 (about an eighth to a tenth of the 3060 Ti's throughput), about 1 ms a frame
at 16 slices: `--cloud-slices 32` halves it, `--cloud-size 192` takes 0.56 of it. To be measured in the headset.

## Not yet

- A weather system driving the knobs (and the weather's colours) over time; a debug panel's sliders for them.
- The side faces' lower halves are drawn too (their texels end at once, below the horizon, but are rasterized).
- Lightning, god rays; clouds lit by the city at night (an overcast night over a lit track glows from below); the sun's disc dimmed by the procedural clouds already,
  but the stars and moon still also by the weather's `COVER`.
- Shadows per place (a shadow map of the layer over the track) instead of one ray from the car.
