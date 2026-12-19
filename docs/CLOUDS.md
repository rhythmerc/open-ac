# Clouds: our own, procedural

AC draws its clouds as pictures on quads at infinity (docs/formats/assetto_corsa.md "Weather"); open-ac draws those
under the Vanilla preset, as AC does. Under Enhanced, the sky's clouds are our own: a layer of cloud a kilometre or two
up, kilometres across, carved from noise by a weather map, drifting with the wind, lit by the weather's sun (or the
moon) and sky. They are a **look replacement** (docs/LIGHTING.md): one switch, off under Vanilla.

| Switch | Flag | |
| --- | --- | --- |
| Clouds | `--clouds procedural \| game \| off` | Ours (Enhanced), the game's pictures (Vanilla), or none. The headset's debug panel: Look, "Clouds". |
| Temporal | `--cloud-temporal on \| off` | Ours marched at a new place in each texel each refresh, mixed with the last refreshes' moved with the clouds ("Temporal"); on, at 32 slices. |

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

### Wind

The Enhanced weather's clouds drift with its wind (docs/PHYSICS.md "Wind"), set near the ground: at the layer, a
kilometre or two up, `sim::kWindAloft` = 2.5 times as fast, its way the same. A model choice, ours: the wind's speed
grows with height through the boundary layer (a log or power profile, an exponent of about 1/7 over open ground to 1/3
over rough ground and cities), and a factor of 2 to 3 between a 10 m wind and one at 1 to 2 km covers the usual cases
without modelling the layer. The gusts stay near the ground (the cars and the rain have them); the clouds take the mean.
The made weather's default near the ground, 14.4 km/h, gives the 10 m/s its clouds had before the wind could be set.

Their drift runs at the wind's own pace whatever the clock's (`Drive::advance`): a day run 60 or 600 times as fast
keeps its clouds drifting as at 1x. Until 2026-12-14 they ran with the clock's pace, racing across as a time-lapse
does; the cube followed them a band at a time (32 frames a round), so they jumped band by band, and read where each
band's clouds had drifted since (below) its faces' edges broke apart. Between a band's refreshes the sky reads it where
what it holds has moved to since (`sky.frag`'s `cloud_read`, from `CloudCache::ages`: the bands go round in order, 6 a
frame, so a band's age is known from its place, and the clouds moved by the last frame's step times that many frames,
at the height the temporal march moves its history at; `--cloud-follow on|off`): at 1x a band is otherwise a frame
behind at most 32 frames, the clouds judder a fraction of a texel as each is refreshed. A wind changed mid-drive (the pause screen's) is not a jump: the cube keeps refreshing a
band at a time (`CloudCache::update` leaves the wind and the rain out of its test).

## What they are carved from (`render::make_cloud_textures`)

Made once on the CPU when first wanted (about 0.1 s on the PC's 8 threads), tiling:

- **Heaps and billows**: a cube of 64^3 texels (1 MB) spanning 5 km: r is Perlin noise raised by Worley noise's
  billows and widened by finer billows; its values re-spread evenly over 0..1 by their rank, so that a share c of it is
  above 1 - c and a coverage c covers about that share of the sky. g, b, a: Worley's sums at 4, 8 and 16 cells
  across. Read again 7 times finer (700 m) as the detail that wears the heaps' edges.
- **The weather map**: 256^2 texels over 48 km: r where clouds gather (Worley's cells about 2.4 km across over Perlin's
  patches of 12 km, spread evenly as the heaps are), g how their kind strays from the weather's.

The heaps repeat every 5 km, and at a low coverage (which the map hardly changes) the sky was the same few clouds in a grid:
looking along it, the copies stood behind each other towards the horizon and their edges went up in square steps, at any size
of the cache (2026-12-19). So the map's other two channels say where each place reads the heaps: up to 3.5 km higher or
lower in their cube (other clouds: it repeats upwards too) and 450 m aside, strayed over 7 to 10 km (`kStrayUp`,
`kStrayAside`; more aside smears them along the stray). It is the read of the map the march makes already.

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
face straight down is left out after the first frame: 5 x 4096), so all of it every 16 frames (`--cloud-slices <n>`, 32 by default under temporal: 1/32 a frame; `--cloud-size <texels>`). The first frame draws all of it, and so does
a jump: the weather changed (but its wind), the light turned more than 2 degrees or changed by a fifth in a frame (the
clock set), or the eyes moved a kilometre.

Each texel marches its direction through the layer between two shells around the earth (so the layer reaches down to
the horizon, as clouds do, until 80 km out; at most 6 km into it, its first few hiding the rest): 12 coarse steps
until one lands in cloud, then back half a step and on in steps of 120 m at most (28 in all), so a cloud's face is
lit where it is; coarse again after four without cloud. The coarse density first, the detail only where there is
cloud; the noise read at the mip level of a texel's width there (far clouds would shimmer otherwise). At each step
with cloud, two steps towards the light (150 and 600 m), three octaves of scattering (each less of the light, through
less of the depth, less forward), plus the sky's light, less at the layer's floor. The steps start a share of a step
along, by a pattern of the texel's own (interleaved gradient noise of its place) that moves by the golden ratio's share
at each of the band's own refreshes, and each band drawn again goes into what it held by a quarter (a running mean: the
few steps smooth out over a few refreshes; a jump takes the new alone). The pattern moved by a count of frames at
first: a band, drawn every 16th frame, then moved by 16 x 0.618, about 0.89 of a step each refresh (nearly where it
was), so its mean kept the pattern. Where a few coarse steps found or missed a thin cloud by it, the pattern stayed as
a lattice of light and dark texels at the clouds' edges, each texel 5 to 8 of the eyes' pixels across: the squares
("Temporal" below has the pictures). Far clouds go
into the horizon's colour (most of the way 30 km out). Their light, in display space as the sky is: the sun's (or
the moon's) times 0.22, held to 3.5 at most in its brightest channel (AC's low sun is 9 in `3_clear`: a sunset's
clouds would be white), and the sky's (0.18 of the ambient light's and 0.2 of the sky's half way up; half that at the
floor), fitted by eye: a sunlit heap white, its shade a light grey, backlit cores darker with bright rims.

- **The sky's light, less under cloud**: times 0.35 + 0.65 exp(-0.25 x the depth towards the light) (the two steps
  towards it standing for the way up, no step more): a heap's shaded core and base grey, a sheet's thick places darker
  than its thin ones.
- **No flat white**: their colour (their light over how much of the sky they hide) rolled off in each channel from
  0.6 towards 1 (1 - 0.4 exp((0.6 - c) / 0.4)), so a sunlit face comes near white (and whiter, as film goes) with its
  shading kept. Before, a sunlit face's light came to 1.2 to 1.6 and the sky clipped it to a flat white.
- **A sheet**: from a cover of 0.6 to 1 the sky's light on the layer's top goes from 0.2 of the sky's colour to 1.3 of
  it, and the floor's from half the top's to 0.9 of it. AC's overcast (`7_heavy_clouds`) has no sun: its light is all
  the sky's, its colours what the sheet lets through. Lit only by the clear sky's shares, the sheet's floor was a dark
  grey under that sky (a third to a quarter of it), and rain's dark sheet showed no structure.
- **Rain**: the harder it rains, darker (the sheet above it thicker): 0.3 less in heavy rain (`rain` 0.6), from a
  drizzle's 0.1.
- **Night**: 0.2 darker at full night (`Lighting::Sky::night`, light::night_share); a night's sheet lit from below by the
  ground's lights too, a dim warm grey (0.22, 0.19, 0.16 at full night and full cover; ours, by eye).

Day, sunset and night follow the weather's colours (`light::day_light`): the clouds are lit by `Lighting::Sky`'s
`cloud_light` from `cloud_light_dir` (the sun's light, display space, going as the sun sets; the moon's by night),
and by the sky's colours, which go to the night's.

## Temporal (`--cloud-temporal on|off`, on; `CloudSky::temporal`)

The cache is already the clouds' history: a cube of the world's directions, shared by both eyes, so the head's turn
and the eyes' own temporal antialiasing never move what it holds, there is nothing at a view's edge it has not seen,
and space warp's frames read the sky as the eyes drew it. What it lacked was each texel's whole area (it marched its
middle alone, so a cloud's edge stepped from texel to texel) and a mean over more refreshes without the clouds
smearing as they move. Temporal, each band's refresh:

- **Marches from its own place within the texel**: the n-th of the band's refreshes at the n-th place of the R2
  sequence (`render::cloud_jitter`: from the plastic number, the first n of it spread evenly over the texel for any n),
  the direction moved that share of a texel along the face (`v_dir`'s derivatives); the steps' start as above.
- **Mixes it with the last refreshes', moved with the clouds**: a copy of the cube (the rows drawn are copied into it
  after each frame's passes, so the cube is read as it is drawn into) read where what is now at the texel's middle was
  at the band's last refresh (`render::cloud_history_dir`): the clouds taken at 0.4 of the way up the layer, moved by
  how far the noise's place for the eyes has gone since (the car's travel less the wind's drift, kept for each band in
  double). Kilometres away, a direction moves them: the head's translation does not enter. The new march takes an
  eighth (a running mean of about 15 refreshes); after a jump, the mean of all the refreshes since until there are
  eight. A jump (as above) takes the new alone.
- **No clamp against the new sample's neighbours.** The new march is the noisy one (a thin cloud found or missed), so a
  clamp to its neighbourhood would keep its noise; the history does not go stale by the view (the cube does not turn
  with it), only by the clouds' motion (moved), their light (a jump past a fifth or 2 degrees) and their shapes'
  churn (the detail drifts a fifth faster than the wind: under 2 m/s, a few metres in the mean's 2 to 3 seconds).

The eyes read the cube as before (bilinear, sky.frag): its texels are now the means of their areas, so the edges go
smoothly instead of in steps. Head turns: nothing to do (the cube is the world's directions; the eyes' antialiasing
moves the sky by the turn as before). Camera cuts and new places: the eyes moving a kilometre at once is a jump.

Pictures (desktop, 1600x900 at 50 degrees, about 18 pixels a degree as the Quest 3's eyes; a cube texel 6 of them;
Magione, `--clouds procedural --cloud-cover 0.5`, frame 600): at 14:00, the lattice of squares on a small cloud's edge
before; the band's own count leaves it soft but a little lumpy; temporal, smooth, as `--cloud-size 1024 --cloud-slices
1` has it apart from that one's finer grain. At 18:00 against the low sun, the horizon's heaps' edges went in steps of a
texel before, temporal smooth. With the wind at 60 m/s (as the car's travel at 216 km/h), temporal sits within 4
pixels of the reference (`--cloud-slices 1`, the clouds hardly moving between refreshes) where the old mean trails by
12 to 14.

Cost (the desktop VR build on Monado, Magione at 14:00, `--cloud-cover 0.5`, `--gpu-parts`' clouds, medians of runs
taken in turn): at 16 slices 0.14 ms off, 0.17 to 0.18 temporal, where the two passes' fixed cost is most of it. The
whole cube each frame (`--cloud-slices 1`, the march nearly all of it, as on the Quest): 1.13 to 1.18 ms off, 1.34 to
1.41 temporal, so temporal's march costs about 1.19 times as much a texel. Nearly all of that is the history's read
(1.37 without the moved march; the moved march and the shader's form alone, 1.11); a texture read after the march's
60 to 80, it seems to be the cache it shares with the noise more than its own work. The copy (1/16 of the cube a frame,
about 200 KB) is within the runs' spread. Temporal at `--cloud-slices 32` looks as 16 does (the mean over twice as many
frames, moved) and marches half as many texels: 0.10 to 0.14 ms here, and on the Quest, where the march is the cost,
about 0.6 of today's (half the texels at 1.19 times each). At 36 frames a second (space warp) a band is refreshed every
0.9 s at 32 slices; the mean's lag only shows on light changing faster than a jump, as the clock run fast.

What the old mean missed, found by the way: the car's travel moves the clouds overhead across the cube's texels faster
than the wind (60 m/s under a layer 1.5 km up is about 1.7 texels a refresh at 16 slices, 72 frames a second), and a
running mean in place trails them by its lag (3 refreshes at a quarter, about 5 texels overhead at speed). Temporal
moves the history with them.

## Their shadow (`render::cloud_light_through`)

Under Enhanced each place has its own cloud's (`light::Look::cloud_shade`, `--cloud-shade on | off`, the debug panel's
Cloud shade; `render::CloudShadows`): a map of how much light comes through the layer, 128 texels of 80 m a side (10 km),
7 steps a texel on the CPU along the slanted way to the sun (or the moon). It is laid out by where that way meets the layer's floor, in the
clouds' own place, and goes round at its sides: so it holds as the clouds drift and the car drives, and only a row or a
few are done again each frame (0.08 ms a frame on a desktop at 60 m/s; all of it, 10 ms, at the start alone; after a jump
of the weather or from the sun to the moon over 16 frames). Each vertex reads it (`forward.vert`'s `cloud_light`; the
fragment shader has no sampler left, and a shadow's edge is hundreds of metres soft), and it scales the sun's light and
highlight to 0.15 + 0.85 of what gets through; past the map, its mean. Cabin bounce still goes by the ray below.

Without it, the cheap way: each frame one ray from the car towards the sun, 8 steps through the layer on the CPU (the same coarse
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
at 16 slices: `--cloud-slices 32` halves it, `--cloud-size 192` takes 0.56 of it. Measured in the headset (Magione,
`--gpu-parts`' medians, eyes fixed at 1.0): 0.45 to 0.46 ms off at 16 slices, 0.42 temporal at 16, 0.22 to 0.23
temporal at 32. **The default: temporal at 32 slices** (each band refreshed every 0.9 s at 36 frames a second).

## Not yet

- A weather system driving the knobs (and the weather's colours) over time; a debug panel's sliders for them.
- The side faces' lower halves are drawn too (their texels end at once, below the horizon, but are rasterized).
- Lightning, god rays; clouds lit by the city at night (an overcast night over a lit track glows from below); the sun's disc dimmed by the procedural clouds already,
  but the stars and moon still also by the weather's `COVER`.
- The fog's light under a cloud's shadow (shafts of light).
- Temporal: fewer steps a refresh (the mean over many refreshes smooths what fewer steps miss).
