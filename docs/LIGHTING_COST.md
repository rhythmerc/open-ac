# What the dynamic lights cost, and what to cut (2026-12-14)

A once-over of the whole dynamic-lighting path (lights besides the sun: a track's CSP lamps, the cars' headlamps), read
end to end from the CPU's gathering to the eyes' pixels, for what it costs on the Quest 3 and why. The question that
started it: at the back of a 10-car grid at Brands Hatch on a cloudy evening, the eyes' resolution falls steeply when the
headlamps come on, more on high beam.

Facts measured on the Quest are from docs/LIGHTING.md and docs/PLAN.md (cited by section). Desktop figures are from the
desktop VR build under Monado's simulated headset on an RTX 3060 Ti; they only hint at the Quest's (that GPU has
registers to spare, no tiles to bin, and its clock wanders at the simulated headset's 20 Hz), so each recommendation
says how to measure it on the headset. Three of them are prototyped behind switches (on by default since the Quest measurement below) (the end of this
page).

## On the Quest (2026-12-14)

Brands Hatch's GP layout at 19:00 under `7_heavy_clouds`, the back of a ten-car grid, the user's settings, eyes fixed at
1.0, `--gpu-parts` medians (ms):

| | frame | eyes | lights | motion |
|---|---|---|---|---|
| headlamps off | 23.7 | 16.95 | 0.77 | 2.99 |
| low beams | 25.4 | 16.98 | 2.55 | 2.85 |
| high beams (twice) | 25.6, 25.7 | 17.01 | 2.73 | 2.85 |
| high, `--lights-bound on` | 25.4 | 17.00 | 2.53 | 2.85 |
| high, `--lights-cull-draws on` (139 of 544 draws without the lights' code) | 23.1 | 13.58 | 1.46 | 5.05 |
| high, `--lights-ground-cull on` | 25.6 | 16.97 | 2.73 | 2.85 |
| high, `--ground-lights 6,256,16` | 25.2 | 16.96 | 2.32 | 2.88 |
| high, all four | 22.4 | 13.50 | 0.85 | 5.04 |

The headlamps' 2 ms is all in the lights' passes (fixed in size: dynamic resolution takes it out of the eyes). With the
draws culled the motion part reads 2.2 ms more and the lights part 1.3 less; the parts' timers fall either side of the
pipeline changes, so only the frame is to be read as a sum. All four are on by default since: the frame 3.3 ms less.

## The short answer

1. **Dynamic resolution pays for fixed costs with pixels, at a poor rate.** It takes a frame at size s to cost
   c x (fixed + s^2), about 68% fixed at the headset's own size (`DynamicResolution::kFixed` 2.1). The light passes do
   not shrink with the eyes (they run at the motion's texels, the runtime's 420 x 440 an eye, and on five 512 x 512 ground
   maps), so every millisecond they add comes out of the eyes' pixels: at a 27.7 ms frame c is about 8.9 ms, so 1 ms of
   fixed work costs about 0.11 of s^2 (eyes 1.0 -> 0.94), 3 ms about 0.34 (-> 0.81), and about 4.4 ms reaches the floor
   (`kLeast` 0.7). Lights add both kinds at once: fixed passes, and per-pixel work in the eyes that raises c itself. That
   is why a couple of milliseconds look like a plunge.
2. **The first light costs the most.** With no light at all in the frame the eyes draw with a form of their shader that
   has no lights' code (`NoLights`, forward.cpp:1966). Any one light switches every pixel of the eyes to the `LowLights`
   form: on the Quest 3.4 ms of the eyes at SRP by night (16.1 -> 12.7 ms; LIGHTING.md "Lights at low resolution") and 6
   to 7 ms at eyes 1.25 at Barcelona's grid ("Their cost in the eyes, part by part"), whatever the number of lights:
   "with 311 lights or 29 the cost was the same, so it is the code, not the lights". Then the two passes start: the
   lights at low resolution (0.4 to 2.4 ms) and the ground maps (0.5 to 1.5 ms). That is the whole story on a track with
   no lamps lit at that hour (CSP configs off, or no config). At Brands Hatch with Enhanced, the track's CSP config
   already gives 82 lights at 19:00 (its `LIGHT_SERIES` lamps, mostly 150-degree spots of 50 m, on as the sun sets), so
   the eyes are in the lights' form before the headlamps, and what the headlamps add is the count below.
3. **Then the count, through the two passes that loop over a tile's lights.** Each texel of the low pass (420 x 440 x
   2) and of the ground maps (5 x 512 x 512 = 1.31M texels, 3.5 times as many) loops over every light its 16 m tile lists,
   up to 16, and does a light's whole work (three reads, nine unpacked halves, distance, falloff, cone, flat top) for
   every light whose apex sphere reaches the texel. At the back of the grid the tiles about the eyes fill (desktop log:
   4.6 lights a tile about the eyes and at most 9 with the track's lamps alone; 6.8 and 16 with low beams, 6 tiles full;
   7.2 and 9 full with high beams). Counted at a synthetic grid with headlamps alone (below), the ground maps evaluate
   1.03M light-texel pairs a frame with low beams; 42% of them light the texel.
4. **High beams** add two lights the player keeps first in every tile they reach, out to 150 m in a 30-degree cone:
   tiles down the road that listed nothing (where both passes stop at once) now loop, full tiles drop another light for
   them. No new shader code: +27% to the ground maps' evaluations (1.30M), the low pass alike where it sees down the
   road. On the CPU the grid's build goes from 0.13 ms (the track's lamps) to 0.5 ms with low beams and 1.0 ms with high
   beams (desktop, cars standing): every headlamp's tiles are worked out again each frame, as a car standing on its
   springs still moves a little (`LightTiles::build`, lights.cpp:182, keys the cache by the light's exact place).

So, in order: fewer ground texels; the eyes' lights form only where a light reaches (on tracks without lamps); a cheaper
first test for spots; the ground texels no eye reads; then caching what does not move.

## The path, end to end

**CPU, each frame** (`Drive::look_from`, src/app/drive.cpp:1930):
- The CSP config's lights near the eyes (drive.cpp:1955, `CspTrack::add_lights`), each lamp's floor cast once and kept.
- Headlamps (drive.cpp:1986, `look_.headlamps != Off`): the player's two low beams, and two high-beam spots on high,
  marked `kept` (drive.cpp:1989); each other car's two within 40 m and one merged beam past
  (`OtherCars::kHeadlampsApart`, other_cars.cpp:581); traffic's alike; their floor 6 m down. The beams' shape:
  `light::add_headlamp_beams` (headlamps.cpp:89), a 56-degree, 60 m low beam with a flat top; a 30-degree, 150 m high
  beam.
- `ForwardRenderer::upload_lights` (forward.cpp:1103) -> `LightTiles::build` (lights.cpp:159): a 64 x 64 grid of 16 m
  tiles about the eyes. Each light's tiles and the most it gives in each (`most_in`, lights.cpp:94: 5 x 5 points over the
  tile and points along the beam) are kept by the light's key; a light whose place changed by any amount is worked out
  again (lights.cpp:182). A tile keeps the 16 that light the most of it (the player's own first; lights.cpp:242). The
  48-byte records and the tile lists go up as two storage buffers.
- The wet-lamp map's 48 lamps picked from the same list (`draw_wet_lamps`, forward.cpp:1225), when the road is wet.

**GPU, each frame with any light** (src/app/headset.cpp, the parts in order):
1. The motion pass, drawn anyway for space warp and TAA: at x1 the low pass adds no geometry.
2. `draw_lights_low` (forward.cpp:3240): `light_low.frag` over both layers of the motion's texels: the depth, a 3 x 3
   search where nothing is drawn (light_low.frag:102), the world point, its tile, then the loop (light_low.frag:176): read
   the record's first uvec4, test the light's sphere (light_low.frag:183), read the other two, unpack, then distance,
   falloff, cone, flat top, the sums. About 830 instructions a texel at a grid (PLAN.md "A grid at night in the rain").
   Then `light_low_steady.frag` blends it with the last frame's (seven reads a texel, whatever the lights).
3. `prepare_ground` (forward.cpp:3049): five levels, level k 64 x 2^k m across. A level's heights are drawn again only
   when the eyes cross an eighth of its side (forward.cpp:3124: the still world's motion straight down, a binning of its
   triangles, about one a clock on the Quest), and every frame `light_low.frag` (GROUND) runs over each of its 512 x 512
   texels (forward.cpp:3147): the same loop. A pixel reads the finest level that reaches it, so the middle quarter of
   each level past the first is never read, nor is anything behind the eyes.
4. The eyes (`ForwardRenderer::draw`): the `LowLights` form for every mesh (forward.frag `add_lights`, forward.frag:350):
   one gather of the four texels' depths and of the ground's heights (forward.frag:368, 383), one filtered read of the
   light, the 16-texel search at outlines (forward.frag:411), the arithmetic lighting the normal, and a highlight (a pow)
   where the light has a specular weight (forward.frag:438). 11 registers against 9 without lights (PLAN.md "The eyes'
   registers, by the driver"): their occupancy, not the lights' work, is what costs.
5. The mirrors and the reflection map add up their tiles' lights per pixel (`TileLights`; a mirror's pixel the first 4).
6. In rain: the wet-lamp map (128 x 128, up to 48 lamps a texel), and the falling drops lit by the player's lamps.

No lamp casts a shadow and no light volume is drawn (both passes are full-screen triangles): there is no overdraw of
light volumes. The cost is texels times the loop's length, plus the eyes' form.

## The ground maps' work, counted

The ground maps are the larger pass by work. A count on the CPU: a synthetic grid (the player at the back, nine cars
ahead in two staggered columns 8 m apart, headlamps alone, flat ground); every ground texel's tile list from
`LightTiles::build`, each light tested as the shader does. Light evaluations a frame:

| ground maps | texels | in a tile with lights | evaluations, low beams | high beams | in the apex's sphere | in the cone's sphere | light the texel | in view |
|---|---|---|---|---|---|---|---|---|
| 5 levels of 512, 32 m (the default) | 1,310,720 | 153,600 | 1,026,432 | 1,302,912 | 96% | 82% | 42% | 96% |
| 6 levels of 256, 16 m | 393,216 | 71,168 | 371,296 | 505,952 | 97% | 75% | 33% | 88% |
| 5 levels of 256, 32 m | 327,680 | 38,400 | 256,608 | 325,728 | 96% | 82% | 42% | 96% |

(Shares of the low beams' evaluations; "in view" a 115-degree wedge ahead.) At the grid with headlamps alone:

- The tile lists already keep a light to where its beam reaches; 96% of the evaluations are inside the apex's sphere, so
  the shader does a light's whole work for nearly all of them. The cone's sphere (`--lights-bound`) passes over 15 to
  25% after one read.
- Behind and beside the eyes there is little to skip (4 to 12%; `--lights-ground-cull`): the beams point ahead. With a
  track's lamps all round, the share outside a 100-degree view is about two thirds.
- The texels are the lever. 256 a side with a first level of 16 m (`--ground-lights 6,256,16`, which exists) keeps 12.5
  cm texels within 16 m and halves the detail past it: 64% fewer evaluations (61% with high beams). 256 at 32 m (25 cm
  everywhere): 75% fewer. On the Quest the ground maps took 1.5 ms at a grid at night in the rain: 0.9 to 1.1 ms of that
  is at stake.

The low pass's loop is the same per texel, over the view's texels (370K on the Quest). There the cone's sphere does
more: the cockpit and the flanks of the cars ahead are inside every nearby headlamp's apex sphere and outside its cone's
(the player's own low beams' cone sphere is centered 36 m ahead of the eyes with a radius of 34 m; the car ahead's 44 m
away). With high beams the low pass also loops down the road where it stopped at once.

## Desktop measurements (relative hints only)

Brands Hatch GP, the AE86 at AC_START_9 behind nine Kunos cars standing, 19:00, `7_heavy_clouds`, Enhanced (CSP configs
on, 82 lights) unless said, TAA, MSAA 2, eyes 1680 x 1080 a side, head held still; `--gpu-parts`, the mean of the
5-second medians after the first two windows, ms:

| case | runs | lights (ms) | eyes (ms) | GPU clock (MHz) |
|---|---|---|---|---|
| CSP lamps, high beams, none | 4 | 0.67 (0.62 to 0.71) | 8.65 (8.19 to 9.13) | 585 to 735 |
| `--lights-cull-draws on` | 2 | 0.63 (0.60 to 0.67) | 8.75 (8.25 to 9.26) | 615 to 735 |
| `--lights-bound on` | 2 | 0.61 (0.59 to 0.64) | 8.26 (8.12 to 8.40) | 675 to 735 |
| `--lights-ground-cull on` | 2 | 0.63 (0.57 to 0.69) | 8.52 (8.44 to 8.60) | 547 to 660 |
| all three | 2 | 0.52 (0.49 to 0.55) | 8.33 (8.13 to 8.53) | 630 to 735 |
| `--ground-lights 6,256,16` | 1 | 0.42 | 8.24 | 795 |
| all three and 6,256,16 | 1 | 0.42 | 8.50 | 690 |
| `--lights-per-tile 8` | 1 | 0.58 | 7.64 | 682 |
| CSP lamps, headlamps off | 1 | 0.56 | 8.01 | 555 |
| CSP lamps, low beams | 1 | 0.63 | 8.30 | 690 |
| CSP lamps, low beams, all three | 1 | 0.51 | 8.29 | 690 |
| headlamps alone (CSP off), high beams, none | 3 | 0.50 (0.48 to 0.51) | 8.24 (8.07 to 8.38) | 600 to 667 |
| headlamps alone, `--lights-cull-draws on` | 2 | 0.59 (0.59 to 0.60) | 6.10 (5.58 to 6.62) | 435 to 480 |
| headlamps alone, all three | 2 | 0.56 (0.55 to 0.57) | 6.21 (5.90 to 6.52) | 405 to 457 |
| no lights at all (CSP off, headlamps off) | 1 | 0 | 5.67 | 457 |

The desktop's GPU ran at 400 to 800 MHz of its 2100 (the simulated headset asks for 20 frames a second, and another
program shared the GPU), and its clock moved from run to run, so a few tenths of a millisecond are noise. What stands
out:

- **Headlamps alone, the eyes**: 8.24 ms with the lights' form on every mesh, 6.10 with `--lights-cull-draws` (140 of 612
  draws without it), 5.67 with no lights at all, at a lower clock: the meshes no light reaches (the cockpit above all)
  carried nearly all of the eyes' cost of the lights. Picture: 0.007% of the pixels more than 8 of 255 apart (outlines
  that took a lit neighbor's texel before), mean 0.002.
- **The light passes**: 0.67 -> 0.52 ms with the three prototypes, 0.42 with `--ground-lights 6,256,16`. The prototypes'
  pictures at the grid with the track's lamps: `--lights-cull-draws` and `--lights-ground-cull` the same to the bit,
  `--lights-bound` mean 0.01 of 255, at most 4.
- With the track's lamps, the eyes do not change with the headlamps beyond the noise here (8.0 to 8.7 ms); the
  difference between headlamps off, low and high is in the light passes (0.56, 0.63, 0.67 ms) and on the CPU (the
  grid's build 0.13, 0.5, 1.0 ms).

## Recommendations, ranked

By the Quest saving expected in the case asked about (the grid at dusk with headlamps), then effort. A millisecond of
fixed work is worth about 0.11 of the eyes' area under dynamic resolution (above).

| # | Change | Expected Quest saving | Effort | Picture | How |
|---|---|---|---|---|---|
| 1 | Smaller ground maps: 256 a side, first level 16 m | 0.9 to 1.1 ms (61 to 64% of the ground maps' work) | none: a flag | pools' and cones' edges past 16 m a texel (25 cm) softer | `--ground-lights 6,256,16` |
| 2 | The eyes' lights form only on meshes a light reaches | on a track without lamps lit: most of the form's 3.4 to 7 ms (desktop: the eyes 8.24 -> 6.10 ms, no lights 5.67); with a track's lamps all round, nothing (9 of 687 draws) | done | the same but outlines (0.007% of pixels) | `--lights-cull-draws on` |
| 3 | A spot's first test against the sphere about its cone | 0.2 to 0.6 ms (the ground maps' evaluations 15 to 25% cheaper, the low pass more where the cockpit is) | done | apex within 3 to 5 cm | `--lights-bound on` |
| 4 | The ground maps only within the eyes' view | 0.1 ms at a grid with headlamps alone; up to two thirds of the ground maps with lamps all round | done | the same | `--lights-ground-cull on` |
| 5 | The track's lamps cached in the ground maps, only moving lights each frame | most of the ground maps at a lit track; nothing with headlamps alone | medium to large | the same | |
| 6 | The low pass on a checkerboard, history filling in | about half the low pass: 0.5 to 1 ms at a grid | medium | a little more lag on moving lights | |
| 7 | A lighter lights form for far and non-ground meshes | part of the search's 1.3 ms and the ground look-up's 1.8 ms in the eyes | medium | outlines far off | |
| 8 | Other cars' beams merged nearer, left out where they light nothing seen | 0.2 to 0.6 ms at a grid | small | the pool just ahead of near cars | |
| 9 | A headlamp's tiles kept while its car stands, or in its car's frame | CPU: 0.4 to 0.9 ms (desktop) | small | the same | |
| 10 | Fewer lights a tile | measure | none: a flag | seams at full tiles | `--lights-per-tile 8` |
| 11 | Headlamps' highlight weight below 1 | none seen on the desktop (8.13 against 8.28 ms, within the noise); one A/B on the Quest | trivial | their glints on paint and the road | |

### 1. Smaller ground maps (a flag that exists)

`--ground-lights <levels>,<size>,<half side>` (default 6,256,16 since the Quest measurement; 5,512,32 before). 6,256,16 covers the same 512 m each way with 12.5 cm
texels within 16 m of the eyes, 25 cm to 32 m, and so on, each level twice the last: a third of the texels and, at the
grid, 36 to 39% of the evaluations (above). Before (LIGHTING.md, Magione parked, light passes): 5,512,32 1.02 ms, 256
texels a side 0.73 ms, four levels 0.94 ms. What to look at: the pools' and the beams' edges on the road 16 to 60 m
ahead; the eyes' pixels take a level only where its four texels are within 0.25 m of their height, so a coarser level
also sends more pixels at a wall's foot to the low pass. If the edges show, 6,384,16 is between.

### 2. The eyes' lights form only where a light reaches (prototype: `--lights-cull-draws on`)

Each opaque and cut-out mesh of the eyes is tested on the CPU against the lights of the grid's tiles under its sphere:
the light's sphere, and for a spot its cone against the mesh's sphere (`ForwardRenderer::lit_by_grid`). A mesh no light
reaches is drawn with the `NoLights` pipelines, in a round of its own before the rest of its kind: one change of
pipeline a kind (changing at each draw cost 1.4 ms for 393 changes, a round of its own nothing; PLAN.md "A lit street
by night"). Blended meshes keep the lights (glass takes the light of what is behind it).

- **What it found**: at Brands Hatch with headlamps alone (CSP configs off), 140 of 612 opaque and cut-out draws no
  light reaches; with the track's lamps, 9 of 687. The pixels count, not the draws: the 140 include the player's
  cockpit (behind its own lamps; the others' point away) and the scenery past the beams.
- **Desktop**: with headlamps alone the eyes went 8.24 -> 6.10 ms (no lights at all: 5.67), so most of the eyes' cost of
  the lights fell on meshes no light reaches; with the track's lamps, no change.
- **Picture**: with the track's lamps the same to the bit (desktop, frame 200, against off); with headlamps alone
  0.007% of the pixels more than 8 of 255 apart, at outlines where an unlit mesh's pixel took a lit neighbor's texel.
- **Risk**: a mesh any light reaches anywhere is lit whole (the road). The test leaves out the flat top and the floor:
  more meshes lit, never fewer. The round must stay one change a kind on the Quest (its bins replay each change).
- **Measure**: the eyes' part, against off, A/B/A; the log's "draws without the lights' code N, with them M".

### 3. A spot's first test against the sphere about its cone (prototype: `--lights-bound on`)

A spot's record carries, as its middle and reach, the smallest sphere about its cone and cap (through the apex and the
cap's rim up to 45 degrees off the axis; past, through the rim): a low beam's 60 m range becomes a 34 m sphere 34 m
ahead, a high beam's 150 m a 78 m sphere. The loops test it first on the record's first uvec4. The apex comes back as the
middle plus a vector in the record's `line` halves (a spot has no line), marked by the sign bit of its full reach's half
(`LightTiles::bound_spots`; a test checks every lit point is inside the sphere and the apex within 10 cm). The tiles
listed are the same; a wide spot (a CSP street lamp, 140 to 150 degrees) keeps its old record (its sphere would not be
much smaller).

- **Expected**: the ground maps' evaluations 15 to 25% cheaper at a grid (counted above); the low pass more, where the
  cockpit and the cars' flanks are.
- **Picture**: mean 0.01 of 255 off, at most 4 (desktop, frame 200): the apex from half floats, up to 3 cm off for a low
  beam and 5 cm for a high beam.
- **Risk**: the eyes' default form is unchanged (its SPIR-V the same: it has no loop); the loop forms (mirrors,
  reflection map, LOW_TOP, DRAW_LIGHTS) gain a branch.
- **Measure**: the lights part, against off.

### 4. The ground maps only within the view (prototype: `--lights-ground-cull on`)

The ground maps hold nothing from frame to frame and only the eyes read them. So each level's texels outside both
eyes' four sides (their planes in the GROUND pass's otherwise unused `to_last`, a margin of two texels) are left dark
before their tile is read.

- **Expected**: little at the grid with headlamps alone (4 to 12% of the evaluations, counted above); with lamps all
  round (Brands Hatch's config, SRP), about two thirds of the ground maps.
- **Picture**: the same to the bit (desktop, frame 200). No pixel reads a texel outside the view; the margin covers the
  bilinear reads.
- **Measure**: the lights part (it holds the ground maps), against off; best at a lit track (SRP's Tatsumi street).

### 5 to 11, not prototyped

- **The track's lamps cached in the ground maps.** A track's lamps do not move. Their raw sums (before the encoding,
  which is not additive) could be added up when a level's heights are drawn again and kept in a target of their own,
  each frame's moving lights (headlamps, from a second, small grid) added on top. At a lit track most of the ground
  maps' work goes; with headlamps alone, nothing. The same idea for the low pass is weaker: its texels move with the
  view.
- **The low pass on a checkerboard.** The steady pass already blends a texel's light at 0.15 a frame; adding up half
  the texels each frame (alternating) and taking the other half from the last frame halves the loop for a little more
  lag on moving lights (the player's own are carried with the car already). Ground levels past 128 m could likewise be
  added up on alternate frames. Measure the crawl and the beam's far edge while driving.
- **A lighter lights form for far and non-ground meshes.** Part by part (LIGHTING.md), the 16-texel search costs 1.3 ms
  of the eyes and the ground look-up 1.8 ms. A form without the search for meshes past, say, 100 m, and without the
  ground's look-up for meshes that are not ground (walls, trees, by their surface), each in a round of its own as in 2.
- **Other cars' beams.** Two a car within 40 m, one past (`kHeadlampsApart`); at 16 m tiles a car's two beams are hardly
  told apart past 10 to 15 m. Merging nearer halves the other cars' share of a full tile. A car's beam that lights only
  what neither the eyes nor the mirrors see could be left out.
- **The grid's build on the CPU.** Key a light's cached tiles by its place rounded (a centimeter, a thousandth of its
  direction), so a car standing on its springs keeps them; for moving cars, keep a headlamp's tiles in the car's frame
  and move them (they are the same shape). 0.4 to 0.9 ms of the desktop's CPU with high beams.
- **Fewer lights a tile.** `--lights-per-tile n` exists: a tile keeps the n that light the most (the player's first). A
  light left out ends at its tile's edge, so look for seams.
- **Headlamps' highlights.** A headlamp's specular weight is 1 (CSP's lamps default to 0), so the eyes' highlight branch
  (a pow, a normalize) runs on every pixel the beams light. On the desktop, specular 0 against 1 for the headlamps (a temporary switch, not kept): eyes 8.13 against 8.28 ms,
  within the noise. Worth one A/B on the Quest, where the eyes are short of registers rather than of arithmetic.

Already tried, not repeated (LIGHTING.md, PLAN.md): each pixel's own lights by the draw (8 ms for the loop's being
there), the top light in the eyes (4.4 ms), a finer grid (x1.5: 2 ms), a depth pass of the lights' own, foveation.

## Measuring the prototypes on the Quest

All three are off by default and change nothing until asked (`tools/quest.sh run <arguments>`, or args.txt):

```
--lights-cull-draws on      the meshes no light reaches drawn without the lights' code
--lights-bound on           a spot's first test against the sphere about its cone
--lights-ground-cull on     the ground maps added up only within the eyes' view
--ground-lights 6,256,16    (exists) smaller ground maps
```

The case: `--track ks_brands_hatch --layout gp --car ks_toyota_ae86 --place AC_START_9 --race 3 --grid-wait 600` and
nine `--opponent`s, `--time 19:00 --weather 7_heavy_clouds`, the user's settings with the eyes fixed (no
`--dynamic-resolution`, `--eye-scale 1.0`) so the parts compare, `--gpu-parts`. Each switch alone against none, A/B/A,
then all; headlamps on and high (`--headlamps on|high`, or Y), with `--csp-configs on` and `off`. Read the log's "GPU
parts" (eyes, lights) and, with the first, "draws without the lights' code". Then with dynamic resolution: the eyes'
scale the log reports, headlamps off, on and high.

The desktop runs here: the desktop VR build (`-DGT3R_XR=ON`) under `XRT_COMPOSITOR_NULL=1 SIMULATED_ENABLE=1
QWERTY_ENABLE=0 monado-service`, `GT3R_VR_EYE_SIZE=1680`, `open-ac --xr` with the case above and `--taa --msaa 2
--still-head --gpu-parts --frames 1300`.

## Cars first (`--cars-first on|off`, on)

The eyes' opaque and cut-out queues are sorted nearest first, but the round of meshes no light reaches
(`--lights-cull-draws`) is drawn before the rest, so far track went in before the car around the eyes. The cars' meshes
(moving or travelling items) now go first of all: from the seat the car's own body covers much of the view, and what it
covers is then not shaded. The picture is the same (opaque meshes; the depth test decides).

Quest 3, Highlands at night in rain (0.4), the back of a 10-car grid, eyes fixed at 1.0, the cars' glints and wet look off
(2026-12-14, two pairs taken in turn): eyes 20.31 / 20.20 ms first, 21.17 / 21.29 not: about **1 ms less**. With the
cars' glints and wet look on (their own shader form, which drew them first already) the same saving showed as the
form's apparent gain: 20.98 / 20.96 against 21.36 / 21.32 off.
