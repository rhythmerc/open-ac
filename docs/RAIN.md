# Rain: research and a plan (2026-12-13)

How open-ac could do rain as part of a dynamic weather system, cheaply enough for Quest 3 standalone (Adreno 740,
36 fps with space warp, a GPU frame already about 22 to 40 ms), and on PC. Covers techniques and costs, what other
games do, AC/CSP facts, sound, physics, and a phased plan tied to the cloud weather map.

Conventions: **[V]** checked in a source linked here; **[I]** my inference or estimate; **[O]** reported by
players or the press, not the developer. Quest costs are estimates scaled from open-ac's own measurements
(docs/PLAN.md, docs/LIGHTING.md, docs/SPACE_WARP.md): eyes about 5.6 ms per eye-scale squared plus 9.8 fixed; TAA (a few texture reads a
pixel, full screen) 1.0 ms at 1.0 and 2.2 at 1.5; shadows 0.6 to 0.8 ms to draw plus 1.6 to 2.7 ms to sample in
the eyes (Magione); "any light code in the eyes shader costs about 4 ms even behind a branch" (register pressure).
Every number marked [I] needs an E1-style A/B on the headset before it is trusted.

Source rules followed: CSP wiki and cup.acstuff.club docs read for facts. CSP's Lua SDK (MIT) and WeatherFX base
(Unlicense) read for facts. `plugin-dynamic-conditions` (Unlicense: a Content Manager / acServer plugin in C#, in CSP's
GitHub organisation but not CSP's engine) read for the rates of rain's wetness and water below; reading it was agreed,
with credit (see "Credits"). No code is taken from any of them.

---

## Rain as built

The plan below is built through its phase 3 (the windscreen), with the splashes of phase 4. Rain is past AC's range: under the Vanilla preset every switch is off and
the picture is AC's (`tools/baseline.py check`); under Enhanced they are on.

| Switch | Flag | |
| --- | --- | --- |
| Rain | `--rain on \| off \| <intensity>[,<wetness>,<water>]` | The weather's rain, none, or this state now (debug: wetness 1 and water the intensity where not given). The headset's debug panel: Light, "Rain" and "Force". |
| Wet surfaces | `--wet on \| off` | The track darker and glossier as it gets wet, the road mirroring what is around. The panel: "Wet". |
| Puddles | `--puddles on \| off` | With wet surfaces: water standing where it collects on the road (its dips, its low edges, against kerbs), a level mirror; where it drains, damp. The panel: "Puddles", beside "Headlamps". |
| Ripples | `--ripples on \| off` | With puddles: the rain landing on the road past the splashes about the eyes, its rings in the water's mirror (by day the sky's, by night the lamps' streaks) and its splashes catching the lamps' light. Off in both presets for now (its cost). The panel: "Ripples", beside "Rain". |
| Falling rain | `--rain-drops on \| off` | Streaks about the eyes. The panel: "Drops". `--rain-lamps on \| off` (on): they and the splashes lit by the track's lamps too, to compare. |
| Spray | `--spray on \| off` | The haze the cars ahead throw up off a wet road. The panel: "Spray". |
| Splashes | `--splashes on \| off` | The rain landing about the eyes: crowns on the ground, ripples on standing water. The panel: "Splashes". `--splash-reach <m>` (9 to 36, 36): how far out, to compare (9: the near square alone). `--splash-tuning name=number,...`: their look by hand (below, "Splashes"). |
| Windscreen | `--windscreen on \| off` | Drops on the player's car's windscreen, blown up it at speed, cleared by its wipers. The panel: "Windscreen". |
| Side glass | `--side-glass on \| off` | With the windscreen's: drops on the car's other glass seen from the seat (side, rear and quarter windows): the small ones clinging, the larger running down it (or dragged back along it at speed), some sticking and slipping. The panel: "Side glass". |
| Wipers | `--wipers auto \| off \| slow \| fast` | The player's car's wipers: as hard as it rains (auto, the default), or held. The panel: "Wipers". Not a look's switch: they run in the rain under either preset. |
| Wet grip | `--wet-grip on \| off` | The tyres' grip falls on a wet road. |
| Rain sound | `--rain-sound on \| off` | Its sound. The panel: "Sound". |
| Wiper sound | `--wiper-sound on \| off` | The player's car's wipers' sound (recorded): a thock each stroke and as they come to rest, the sweep between, the rubber's squeak on drying glass, the blade on the glass. The panel: "Wiper sound". |
| Shadows without sun | `--dark-shadows on \| off` | Off (the default): the sun's shadow maps are neither drawn nor read while it gives no light. On: drawn anyway, to compare. |

`args.txt` keeps `--rain`, `--wet`, `--puddles`, `--ripples`, `--rain-drops`, `--spray`, `--splashes`, `--windscreen` and `--side-glass` (with the look's switches when they are a custom mix, and a forced state when one was given),
`--wet-grip off`, `--rain-sound off`, `--wiper-sound off` and `--wipers` when not auto. The debug panel's Force is not kept.

### The state (`src/openac/light/rain.h`)

Three numbers, as CSP's Lua SDK names its own: **intensity** (0 none, 0.1 drizzle, 0.3 light rain, 0.5 heavy, past it a
thunderstorm), **wetness** (the surfaces' film, 0 to 1) and **water** (standing water, 0 to 1). Each frame (`Drive::advance`):

- **Where the rain comes from.** The clouds' weather (`render::CloudWeather`) has a `rain` knob: what its heaviest
  clouds let fall (`--cloud-rain <0..1>`; none of AC's weathers rains). The rain over the car is that knob times how
  heavily the clouds cover the sky there (`rain_from_clouds`: all of it at 0.9 cover and above, none at 0.6 and below),
  the cover read from the procedural clouds' weather map at the car (`render::cloud_cover_at`, so a raining cell drifts
  over with the wind). It rains only from the procedural clouds: the Weather (the panel's Vanilla | Enhanced, `--clouds
  game | procedural`) at Enhanced (`light::Look::raining`); with the game's cloud pictures, none. Under rain the sky is
  the clouds' (raised to cover it where it rains, `raining_clouds`); the rain dims the light and adds its haze, and
  leaves the sky's colours, the moon, the stars and the clouds' light as they are (they were greyed and dimmed by the
  rain as well before: under the procedural clouds, a night's overcast went black). A weather system moves the knob and the
  cover together.
- **How it evolves** (`step_rain`), at plugin-dynamic-conditions' rates (see "Credits"):
  - the intensity eases towards the rain falling over a few seconds (2 s to e; heavy rain set to none stops in about
    9 s; ours: it took half a minute before 2026-12-14, which read as the setting not taking);
  - wetness rises at lerp(0.3, 1.7, intensity) per 3 minutes while it rains (heavy rain: wet through in 3 minutes), and
    falls at lerp(0.3, 1.7, the road's temperature from 10 to 35 °C) per 15 minutes when it stops (a road at 20 °C:
    17 minutes);
  - water goes towards the intensity, up at the first rate per 30 minutes, down at the second per 120 minutes.
  - There is no road temperature yet: 20 °C.
- **Forced** (`--rain 0.5`, or the panel's Force): the state set at once and the clouds made heavy enough to hold it
  (`light::raining_clouds`: covered at least `light::rain_cover`, 0.85 in a drizzle to 1 in heavy rain; a low sheet,
  denser and lower the harder it rains, lumpy underneath (its kind at most 0.3, 0.4 in heavy rain: nimbostratus
  with stratocumulus' lumps, not a flat sheet), lit as docs/CLOUDS.md has a sheet), so it keeps raining that hard. The clouds'
  knobs given by hand (`--cloud-*`) still apply over it.

### The light (`light::rain_light`)

From the weather's light (its sun already shaded by the procedural clouds), uniforms only:

- the sun hidden, all of it from an intensity of 0.2 (`rain_overcast`: smoothstep 0 to 0.2), and its highlights with
  it (the lamps' highlights stay);
- the ambient light grey, as bright as before plus a part of the sun's light (scattered down through the cloud), dimmer
  the harder it rains (to 0.6 at 0.7);
- the sky's colours grey, its glow about the sun, the moon and the stars gone, the clouds lit less;
- the fog grey as the horizon and closer: from about 8 km to see through in a drizzle to 1.2 km in heavy rain.

### Shadows when the sun gives no light (`render::ShadowOptions::skip_dark`)

While the sun's strength times its colour is 0 (rain from 0.2; AC's `6_mid_clouds` and `7_heavy_clouds`, whose sun is 0;
the dusk between the sun's light going and the moon's coming), `draw_shadows` draws no map and the eyes read none
(`shadow.x` 0, no moving or travelling layer): the same picture, the sun's term being 0. The track's cascades drawn
before are kept and stay good for their cells while the sun stays where it is. The eyes' shader is unchanged: a form
without the shadows' code (fewer registers) is not built yet.

### Wet surfaces (`src/openac/render/wet.h`)

Each track mesh's material numbers changed on the CPU as it draws (`ForwardRenderer::draw_mesh`), by the wetness and
water in `Lighting` and the mesh's kind (`MeshSurface::wet`). The road's mirror is the existing reflection (the
reflection map, else the sky's colours), its share for the water given apart (FragmentUniforms `water`) and the larger
of the two seen. Cars: "Wet cars" below.

- **Its kind**, first from the physical ground under it (`wet_kind_on_ground`), where there is one: up to 24 of the
  mesh's triangles, each tried at its middle. Where most (60%) lie on a surface but a wall (within 15 cm), the mesh is
  a **road** if most of those surfaces are paved and most of its triangles face up, else **rough ground**. A surface
  is paved (`paved`) when its FRICTION is 0.85 or more and its DAMPING 0.02 at most. That takes in asphalt, concrete,
  kerbs, paint and paved run-off, whether IS_VALID_TRACK or not. It leaves out grass (0.6), gravel (0.75 to 0.8, or
  damped) and sand (damped). What is drawn is often not named for what it is: Highlands' asphalt is a material named
  `Road` on meshes named `Terrain_LOW_5_SUB1` and the like, and its paved strips `pave` and `concrete`. A mesh off
  the ground keeps its names' kind, except that one called a road that does not face up (a road sign) is plain. This
  runs on a track loaded whole or from its pack (against all of its physical meshes) and on each streamed cell of the
  finest level (against the cell's own). Elsewhere (a streamed cell's coarser levels) the names alone decide.
- **From its names** (`wet_kind_named`): ksGrass and ksTree are **rough ground**. Then the material's name before the
  mesh's: a name with grass, sand, gravel, dirt, terrain, soil, mud, bush, tree, leaf or hedge is **rough ground**,
  and one with road, asphalt, tarmac, kerb, curb or pit lane is a **road**. AC's multilayer shader
  (`ksMultilayer_fresnel_nm`) with no such name is **layered**: tracks draw their tarmac with it and their terrain too
  (Black Cat County's hills and mountains: material `base` on meshes `EnvHI_018` and the like). The ground under it
  decides: a road on paved ground, else rough ground, and rough ground off the ground or where there is none to try
  (a streamed cell's coarser levels). As a road its far mountains shone like plastic in the wet. Anything else is
  **plain**.
- **Road**: darker by 35% as it soaks (CSP's default for most materials) and 15% more under standing water; its
  specular exponent up to 60 as the film covers its grain, and 120 more on standing water (the reflection's blur
  follows the exponent); its specular to 0.4 (AC's tarmac: its glare to 0.5 instead); a mirror of water's fresnel
  (0.02 square on, to the power 5) at most 0.25 wet through plus 0.35 times the standing water, 0.6 at most. The water
  is a film over the material, so its mirror is weighed by neither the picture's alpha nor a `txMaps` picture's blue
  (Highlands' asphalt and paving: about 0.43 and 0.26 on average). The material's own reflection, where larger, is
  kept. Likewise its specular (the sun's and the lights') weighs at least 0.4 wet through, however little a `txMaps`
  red or a detail's alpha leaves of it (AC's tarmac: its glare as above).
- **Rough ground**: darker by half (between CSP's 35% and its 70% for soaking materials), no shine.
- **Plain** (walls, buildings, signs): darker by 35%, its exponent up to twice.

Not done yet: CSP configs' `[RAIN_FX]` lists (soaking, smooth and puddle materials), the dry line (B below), rain
drops on the cars. Puddles: below.

### Wet cars (`render::wet_car_material`; `--car-wet on | off`)

A wet car looks glossier: water fills the clear coat's fine unevenness and lies over everything else, so what is
around shows in it more and sharper, and rubber and plastic darken and shine. The car is as wet as the road
(`Lighting::car_wetness`, the rain's wetness; no drying at speed or under a roof yet), its materials' numbers changed
on the CPU as it draws, as the track's are (render/wet.h):

- **Over everything, a film of water:** water's own mirror (its fresnel, 0.02 square on, at most a half at a glance;
  the wet road's `water`, weighed by nothing of the material's) and its highlight (a specular weight of 0.25 at least).
- **Paint, glass and chrome** (a fresnel of 0.3 or more at most; the stock cars' paint 0.5 to 0.6): darker by 15%,
  their reflection three times as much square on (the 458's 0.07 to 0.21) and rising twice as soon towards a glance
  (its power halved), at most a full mirror, and twice as sharp (the exponent, which sets the reflection's blur and
  the lamps' glints, doubled; the sun's highlight half as bright again). So "the cube weighted more": the sky, the
  stands and the lamps show in a wet car's flanks and hood.
- **Tyres, rubber, plastics, leather** (0.05 or less): darker by 30% as they soak (about CSP's default 35% for most
  materials), glossier (an exponent of 40 at least), their own little reflection doubled. Between the two, between.
- **Not the cabin.** A car's interior is not told apart from its body by its materials (both have plastics, leather,
  chrome), so the sky each vertex sees decides (render/sky_visibility.h, its colour's alpha `s`): the colour times
  1 - darker s^2 (FragmentUniforms `car.z`), and the mirrors, as every reflection, only within the sky the vertex sees.
  (The glass lets the sky through for the light, so a dash under the windscreen darkens a little.)

Chosen by look for the cost, from these candidates:

| | Kept | Why |
| --- | --- | --- |
| The reflection weighted more and sharper, water's mirror | yes | Numbers only: no shader change, no cost. The strongest cue. |
| Tyres, rubber and trim darker and glossier | yes | Numbers, and a multiply-add in the eyes for the sky's weight. |
| The lamps glinting in it | yes | LIGHTING.md "Lamps on cars": a wet car takes them at its larger share. |
| Beading on the panels facing up (a normal perturbed by a small picture or a hash, still when parked, streaking back at speed) | no | A read or a hash and derivatives for every car pixel, in the shared eyes' shader (its registers cost every pixel: the first ripples cost 7 ms switched off). At the headset's resolution a bead is under a pixel but on the player's own hood: shimmer. Worth it only in the cars' shader form (forward.frag `CARS`), later. |
| Rain landing on the hood and roof (crowns, ripples) | no | The same cost and the same shimmer; the splashes about the eyes (above) already land on the road around. |
| A sheen on matte parts | in part | Water's mirror and highlight over everything are that sheen. |

### Lamps on a wet road (`src/openac/render/wet_lamps.h`, `shaders/wet_lamps.frag`; `--wet-lamps <side>`)

At night a wet road shows each bright lamp (street lamps, oncoming headlamps) as a long streak stretched towards the
viewer: the lamp's light reflected off the water by every point between the viewer and the lamp's foot whose slope
turns it to the eye. At a glancing view a lobe even in all directions about the mirror direction becomes a thin
vertical streak on the screen: across it the lobe's angle shrinks by the sine of the view's angle to the road (19 to 1
at 3 degrees). Without this a wet road at night showed almost nothing of the lamps:

- **The mirror had nothing bright to show.** With reflections of the sky (the players' default) the water mirrors
  the sky's colors, dark at night. The reflection map, where there is one, holds the track as drawn (no cars): a lamp's
  head is a texel or less at 128 a side, its emission held to 1, averaged away by the level a wet road's gloss picks.
- **The lights' highlights did not reach the streak.** A track light's highlight weighs its config's
  `SPECULAR_MULT`, 0 by the wiki's default: SRP's lamps give none, Highlands' 0.15. And a light's highlight is its
  light where it lights the point: the streak's points nearer the viewer lie outside the lamp's cone and range, in the
  dark between pools, where it gives nothing (the lights at low resolution alike). The highlight is also Blinn-Phong
  as AC's, not normalized, so the wet road's sharper exponent narrows it without making it brighter.
- (Highlands' config gives its street lamps a color of 12.75, made for CSP's own exposure: the road under them is lit
  almost evenly and near white, so little stands out on it. Not changed here.)

So each frame the road is wet and lamps shine, a map of the lamps the road mirrors is made, and the eyes add it
through the water's mirror:

- **The map**: 128 x 128 half floats (`--wet-lamps`, 0: none), the upper half of the sphere of directions folded as
  an octahedron's onto the square (a direction's x and z over the sum of its components' sizes, turned 45 degrees: no
  seam; a texel about 0.7 degrees along the horizon and 1.4 up from it, finer than the lobe, about 10 degrees across
  on standing water). Each texel stands for a mirrored direction; the point of the road's plane under the eyes whose
  mirror direction it is lies on the ray from the eyes mirrored through that plane (exact
  for every point of the plane, near or far). There, for each lamp, the water's highlight towards the eyes:
  Blinn-Phong at the water's exponent (60, and 120 more on standing water, as the road's material), normalized
  ((n + 8) / 8 pi) times pi (the lights' diffuse light is added without its 1 / pi), times the light reaching the
  point: its color (held to 2 at its brightest channel, its hue kept), in full within half its range and falling off
  as the inverse square past it, times how squarely the road faces it. A spot gives its cone's light, or outside it
  its lens's glare, 0.8 of it as far as the point is in front of the lens (a street lamp's head is seen from far
  along the road, an oncoming car's headlamps from anywhere ahead of it). One pass, one triangle, a loop over the lamps.
- **Which lamps**: up to 48, the brightest as seen from the eyes (color, the inverse square past their reach, their
  glare towards the eyes), not the player's own headlamps (which shine away from the eyes; their light on the road
  ahead is the lights' own), none under the road under the eyes. A track's lamps and the other cars' and the traffic's
  headlamps alike. The road's plane: the ground under the eyes, cast down each frame (`Lighting::road_below`).
- **The eyes**: on a wet road's pixels (FragmentUniforms `water.z`), in the reflection's branch they already take,
  one read of the map at the reflection's direction, times the water's fresnel share (its `water.x`), added with what
  the road mirrors. Not weighed by the sky the point sees (a tunnel's lamps are under its roof). Its pixels' own
  normal picks the direction, so a cambered road bends the streaks. Per pixel, so the lights at low resolution do not
  blur it.

Not done: the cars' tail and brake lamps (not lights in the grid), lit signs and windows (no lights of their own), a
lamp hidden from the road by something between (the map does not know what is in the way), the streaks broken up by
the road's grain (its normal is the mesh's; the rain's ripples break them up: "Rain landing on the road far off").

### Puddles (`render::ForwardRenderer::draw_puddles`, `shaders/puddles.frag`, `render/wet.h` `PuddleShading`; `--puddles`)

A road in the rain is not wet alike all over. Water runs off it across its slope and stands where the slope does not
carry it away: in hollows, the pavement's own small ones scattered over a lane (settlement, patches, worn wheel paths)
and the road's larger ones (dips, sags, ruts, the flat spots where a crossfall turns over). A plain slope holds none,
however long: its film is thicker on the low side but still runs off. Where water stands deeper than the road's
texture it is a level mirror with a sharp edge; where the road drains, the film is thin and the road only damp. With `--puddles` (on under Enhanced, with `--wet`) the road's water
varies so; without, it is wet alike all over, as above.

**What drives it (facts used)**

- *The film's thickness.* The empirical film-thickness equations give the depth of the water over the texture's peaks
  from the rain's intensity I, the drainage path's length L, its slope S and the texture's depth T. Gallaway's (TTI,
  1971; FHWA, 1979; metric as Austroads uses it): D = 0.103 T^0.11 L^0.43 I^0.59 / S^0.42 - T (mm, m, mm/h, %, mm).
  The Road Research Laboratory's (Ross and Russam, 1968): d = 0.015 (L I)^0.5 S^-0.2 (cm, m, cm/h, m/m), with no
  texture term. For 50 mm/h over a 7 m path at 2% and a 1 mm texture: Gallaway about 0.8 mm over the peaks, RRL about
  2 mm in all. The film covers a 1 mm texture only past about 19 mm/h (0.5 mm texture: about 7 mm/h); below, the water
  stays within the texture: the road darkens but is no mirror. So the film thickens with a longer path (the low side,
  the gutter) far more than it thins with slope (S^-0.42 or S^-0.2).
- *The road's shape.* Highways are built with a crossfall of 1.5 to 2% (AASHTO's minimum 1.5% since 1984; Gallaway
  recommended 2%); FIA circuit guidance has asked for 1.5 to 3% on straights. The drainage path runs down the resultant
  of crossfall and grade: L = W sqrt(1 + (S_grade / S_cross)^2), so a steep grade with little crossfall drains over a
  long diagonal path. Where a crossfall turns over (a superelevation's transition) the road is flat: highway drainage
  manuals (Iowa DOT, TxDOT) keep those spots out of sags because that is where "birdbath" ponds form.
- *Ruts.* FHWA rates ruts under 5 mm good and over 10 mm poor; a rut holds water to its depth less the crossfall times
  its half width, so at 2.5% crossfall a 10 mm rut holds none and at 0.5% a 2.5 mm one does. Hydroplaning starts
  at about 2 to 2.5 mm of water at highway speeds (TxDOT). Wheel paths wander laterally with a spread of 20 to 60 cm.
- *What each state looks like.* ICAO's runway reporting calls water up to 3 mm "wet" and deeper "standing water".
  Lekner and Dorf (1988) explain why a wet surface is darker: light inside the water film is reflected back by total
  internal reflection past 49 degrees and gets more chances to be absorbed (Ångström's sand: 0.18 dry, 0.09 wet).
  Lagarde ("Water drop 3a/3b", 2013) gives puddles a flat normal, water's gloss and water's fresnel over the darkened
  surface. Road-lighting reflection classes show the change in the driver's view: dry asphalt's average luminance
  coefficient Q0 is 0.07 to 0.10, wet (CIE 047's W classes) 0.11 to 0.25, the rise being the mirror lobe, not a
  lighter road.
- *Drying.* A porous surface dries in two stages, fast while its surface is wet, then slowly; thin films go first, the
  puddles last. On a circuit the tyres squeeze the water out of the racing line, which dries before the rest (the "dry
  line"); drying rivers across a track can be nearly the color of the dry road.

**What is built**

- **The map** (`draw_puddles`, once a frame before the eyes, while the road is wet), layer 0: a square of the world
  about the eyes, 512 texels of 0.5 m a side (256 m), on a grid of 32 m: made again when the eyes move onto another
  square or a streamed cell arrives in it (`world_changed`), at no cost otherwise. Two passes: the still items' road
  meshes (`MeshSurface::Wet::Road`, at the detail the eyes see them at) drawn straight down into a 32-bit depth target,
  the highest kept (their height); then one triangle over the map (`puddles.frag`), at each texel:
  - how far the road there lies below the road around it, in mm (held to 50 either way), from its heights on two
    rings, 1.5 m and 3.5 m, eight points each, taken in opposite pairs: a pair's mean less the texel's height. That is
    0 on any plane, so a crossfall or a grade holds nothing; above 0 in a hollow (a dip, a sag), below on a crest. A
    pair with an end off the road (or more than 0.5 m from the texel's height: a bridge's deck) counts as level, and so
    does one more than 20 mm off its line: a step (a kerb's face, a strip of road laid over another), not a hollow.
    (Against the mean of all the road around, the low edge of every crossfall would read 30 to 50 mm deep, with road
    on its uphill side only: long strips of water along the edges.)
  - less 1 mm per 1% of grade past 2% (from the heights a metre either side), for the faster drainage of a steep road.
  - plus a wide unevenness, value noise fixed in the world, up to 3 mm either way over 6 m (ours), so the small hollows
    below fill more in some stretches than others and their tile's repeat does not show.
  - the road's height itself, for the eyes to tell a road under a bridge (not on the map) from the one on it.
  A texel off the road takes its road neighbours' mean height and holds nothing, so the map filters smoothly to an edge.
- **The pavement's small hollows**, layer 1, made once: a 16 m tile of gradient noise in four octaves (2 m, 1 m,
  0.5 m, 0.25 m cells, the finer weak so a puddle's outline is smooth; ours, by eye, against photographs of wet
  streets), a standard deviation of 2.8 mm (FHWA's ruts and a patched lane's settlement are of that order), mipmapped,
  read repeated over the world and turned against its axes (a 3-4-5 triangle) so a straight road does not meet its
  repeat every 16 m.
- **The eyes** (forward.frag, on a wet road's pixels only, FragmentUniforms `puddle_*`; the map bound in `u_mirror`'s
  place, which a road never uses: the fragment stage has no seventeenth sampler): two reads, the map at the pixel's
  world x and z and the hollows' tile there (filtered, so the same at both eyes and fixed to the road). The depth is
  their sum where the pixel lies on the map's road (within 0.5 m of its height), faded out over the map's outer 26 m.
  Then two thresholds from the rain's state (`puddle_shading`):
  - **standing**: past 7 - 8 water mm (6.2 at a tenth, 4.6 at 0.3, 2.2 at 0.6, -1 with all of it: about 3%, 10%,
    30% and 60% of a level road under water), a puddle: the water's mirror to its full fresnel (0.02 square on, to 1
    at a glancing view: the road's own cap is 0.6), an exponent of 512 (the reflection map's sharpest level, a mirror),
    the normal level (the reflection and the lamps' streaks straight whatever the camber), its highlight's weight 1,
    as dark as a road wet through and standing in water, times 0.8 more (about 0.7 of the wet road's color), and what
    lights it from under the water times what the surface lets through, in and out ((1 - F)^2 with F the mirror's
    share: at a glance a puddle is all mirror, dark where it mirrors a dark sky). Its edge is as sharp as a pixel (the
    depth's change across one); far off, where the hollows' mipmaps average them away, it widens by up to 6 mm (from
    0.05 to 0.55 m a pixel), so the share of the road under water stays about what it is near instead of all or none.
  - **damp** below 14 - 32 wetness mm (less 150 (wetness - 0.8) past 0.8: about -48 wet through, -2 at half dry,
    +8 at a fifth): the color and gloss of the road at 0.3 of its wetness (lighter; its mirror, exponent and
    highlight about a quarter);
  - between, the wet road's own numbers, but with a quarter of the standing water's look: the rest of it is gathered
    into the puddles (the film over the texture's peaks only in the heaviest rain).
- **So**: in a light rain a few small puddles stand in the deepest spots; as the standing water rises they spread and
  merge, more in the road's own dips and sags; as it falls they shrink back. Drying, the road's high parts go damp
  first and the puddles last (water falls eight times slower than wetness, light/rain.h). The lamps' streaks (above)
  are read through the same fresnel share, so they are bright in the puddles and dim on the damp road; the sky's and
  the reflection map's mirror alike.

**What it costs** (`--xr --gpu-parts` on the desktop's simulated headset, eyes of 416 x 312 at render scale 1.5 with
4 samples; three rounds each, off against on): the eyes 0.01 to 0.04 ms more, Spa in rain 0.7 from behind 0.55-0.56
off against 0.56-0.58 on (the GPU's clocks move either between 0.56 and 0.93), Highlands at night in rain 0.6 from the
seat 1.26-1.28 against 1.28-1.31. The map's two passes run only when it moves (every 32 m: a draw of the road meshes in
the square and 17 reads a texel over 512 x 512): made every frame they cost 0.04 ms, at Spa and on the streamed
Shutoko alike. The hollows' tile and its mipmaps are made once. On the Quest 3, to be measured: two filtered reads and
about twenty ALU on the wet road's pixels, about +0.2 to 0.4 ms in the eyes; the map about 0.3 to 0.6 ms in the frame
it is made, every 32 m (once a second or two at speed), not each frame. The eyes' registers with it are not counted yet
(`tools/shader-stats.py`).

Not done: puddles drawn out along the road (worn wheel paths run along it; the hollows' tile is the same in every
direction, and the road's direction is not known at a pixel: the map's free channels could hold it, from the AI line),
water held in a gutter against a kerb (a step is read as level, so a kerb holds none), the lamps' streaks sharper in the
puddles than on the wet road (one lobe for both: in a puddle it is three times as bright, the same light gathered
tighter by level water than by the road's grain; their shapes the same), the dry line and wheel-path ruts from the AI line (the map has room
for them: two free channels), the splashes' ripples about the eyes in the puddles alone (they are drawn on standing
water by `water`, not by the map; past them, "Rain landing on the road far off"), rivulets running down the slope, puddles on rough ground, CSP configs' `PUDDLES_MATERIALS`, the grip of standing water
(aquaplaning: the physics reads the uniform `water`, not the map), and the other cars' and traffic's wheels clearing
water. The map does not see roads off its square (past 128 m the road is wet alike).

### Rain landing on the road far off (`shaders/forward.frag` `rain_landing`, `light/drops.h` `RainLanding`; `--ripples`)

The splashes (below) draw the rain landing within about 9 m of the eyes as sprites: crowns, and rings on standing
water. Past them, without this, a puddle in a downpour was still glass, and at night a puddle in the player's own
headlamps showed nothing but a dark patch. With `--ripples` (with the puddles; off under Enhanced too, on by hand: 0.9 ms of the eyes' pass on the Quest, wet road in rain, the other materials' shaders unchanged) the eyes' shader
draws the rain landing on a wet road's pixels instead, from 7 m out (faded in over 3 m, so the two overlap little).

**What the player's own beam does on wet road and water (facts used)**

- *A level mirror sends the beam away.* The headlamps sit a little below the eyes, so the light that would come back to
  the driver off a point 10 to 30 m ahead meets the road 2 to 6 degrees above it, and the water's surface would have to
  face the driver, tilted some 85 degrees, to send it back. Still water returns almost none of the beam; the wet road
  around it scatters some (the asphalt's grain under the film). So in one's own beam a puddle is darker than the road
  around it, and that is what was drawn before: the water passes on to the road under it only (1 - F)^2 of its light,
  F its fresnel share (0.78 at 3 degrees: 5% left), and mirrors a dark sky. The pictures show the dark patches.
- *Ripples do not turn it back either.* Rings from raindrops are capillary-gravity waves; their slopes are a few to
  some twenty degrees (ours), nowhere near 85. What ripples change is what the water mirrors: the lamps further off
  (their streaks), the sky by day, the beam-lit things ahead.
- *Splashes do.* A drop landing throws up a crater's rim and crown, then a jet, and drops: water facing every way,
  so some of it faces the lamp and the driver whatever the angle. They catch the beam squarely where the road meets it
  at a glance. Simulations of a 4.1 mm raindrop landing at 7.2 m/s on a pool ("Fate of secondary droplets produced by
  high-speed raindrops interacting with a liquid pool", 2026): the drops thrown off are made within about 15 ms, the
  cavity grows for 20 to 28 ms and starts closing after 37 ms, the runs some 45 ms in all; the drops thrown up fall
  back over longer.
- *How many.* Drops land at the integral of N(D) v(D) (Marshall and Palmer's sizes, Gunn and Kinzer's speeds; "Sound"
  below): of 1.5 mm and more, about 140 a square metre a second at 3.6 mm/h (light rain, intensity 0.3), 450 at 10
  (heavy, 0.5), 640 at 14 (0.6). A drop that size lands at 5.5 m/s or more; the smaller ones, many more of them,
  splash little (ours: they are left out).
- *The rings.* The waves a drop sends out are mixed capillary-gravity waves about the wavenumber of the least group
  speed (Le Méhauté); on water the slowest waves run at about 0.23 m/s, at a wavelength of 1.7 cm, where gravity and
  surface tension weigh alike. So a ring spreads some 7 cm in 0.4 s, the splashes' sprites' own reach.

**What is built**

- **Its own shader.** The eyes' pass draws a still item's road meshes (`MeshSurface::Wet::Road`) with a form of
  forward.frag of their own (RIPPLES, beside each of the eyes' forms but each draw's list: `forward_frag_ripples`,
  `_low_ripples`, `_low_top_ripples`, `_unlit_ripples`) while the rain lands and the puddles' map is ready
  (`ForwardRenderer::rippling`), binding it as the opaque queue goes in and out of them. Every other mesh, and the road
  without rain, draws with the eyes' shader as it was: its code is not in it, nor its registers (built with the code
  in the one shader for every mesh, the eyes' pass on the Quest 3 took 29.85 ms against 22.90 without it, ripples on
  or off alike). Its work comes after the lights' code, so nothing of it is held through it; the lamps' light it needs
  is taken as that code ends.
- **Where**, on those pixels past 7 m from the eyes: cells over the road's plane in the puddles' hollows' turned frame,
  world-anchored, each at least four times the longer side of ground a pixel spans (from the screen's derivatives of
  the world position): the finest 10 cm, doubled as often as that takes (one hash a pixel, pcg4d: Jarzynski and Olano,
  JCGT 2020). Each cell takes a drop a life (0.4 s) from a moment of its own (the cells' phases a quasi-random
  sequence), at a place hashed from the cell and the life within its middle 0.4, as often as the drops of 1.5 mm and
  more a square metre holds at once (their rate times 0.4 s, `light::rain_landing`: a fortieth at a drizzle's 0.1 to
  1.8 at 0.5 in a finest cell). A cell holding more than one at once takes one for all of them, its splash as bright as
  all, its ring as strong as their root sum. The same in both eyes: the cells from each eye's own footprint, which at
  the distances they apply differ between the eyes by under a percent. Where the cells double (rings of distance about
  the eyes) their drops change, as fewer and brighter.
- **The splash**, the first quarter of a drop's life (0.1 s), its light fading as the square of what is left: a
  Gaussian 1.2 cm about where it struck, seen through the pixel's footprint (its covariance and the footprint's, a
  sigma of 0.4 pixels, added; the result normalized), so it is as bright as its light spread over the road it covers:
  a few pixels near, a fraction of one far off, the same sum. Its light is the lamps' light reaching the point (the
  lights' diffuse light, at low resolution or the ground's: their cones, ranges and beams' flat tops, so it splashes
  only where a beam falls; the street lamps' alike) times as much as 2 cm^2 of white facing them (set by eye: a crown 2
  cm across and its drops, each face of water returning a few percent), 0.6 on the film and all of it on standing water
  (where drops throw up crowns and jets), at most 4 times the light, added after the water's mirror (the splash stands
  above it). By day it adds nothing (no lamps' light).
- **The ring**, over the drop's life: a crest growing to 7 cm from where it struck as the square root of its age (at
  most 0.3 of its cell), 8 mm wide, tilting the water's surface radially across it by up to 0.2 (about 11 degrees),
  weakening as (1 - age)^2. Where the crest is narrower than the ground a pixel spans it is drawn as wide as that and
  its tilt is cut by how much wider to the power 0.75 (no crawl, no aliasing: the crest's band wider than a pixel), and what is lost of its
  slopes is taken as roughness about it, and across the whole road as a crest's roughness from a light rain up
  (a drizzle's in proportion). The tilt (0.4 of it on the film, all on standing water) turns the water's normal for its
  mirror: the reflection (the sky's colors, or the reflection map), the lamps' streaks (their map read along the
  tilted mirror direction) and the fresnel share that darkens the road under a puddle. The roughness divides the
  exponent by 1 + 6 times it: the mirror blurred (a coarser level of the reflection map) and the highlights wider.
- **So**, by day a far puddle in a downpour is a broken, blurred mirror rather than glass, its outline still there,
  and by night the streaks of the lamps beyond it break into glitter and the player's own beam shows the rain landing in
  it as points of light coming and going, in puddles most (the road around is lighter). Near the eyes the sprites
  carry on.

**What it costs**: nothing on any mesh but a wet road's while it rains (their own shader). On those pixels past 7 m
from the eyes, by day and by night: a hash and some 80 operations (a crest and, while it splashes, a Gaussian), no
reads, no loops over lights, after the lights' code. On the desktop's simulated headset (`--xr --gpu-parts`, eyes 416 x
312 at render scale 1.5 with 4 samples, rounds off against on), within the noise, which the GPU's clock states set
(the eyes at Highlands by day in rain 0.6 1.98-2.10 ms off, 1.98-2.33 on; Magione by night in the beam 3.94-4.03 off,
4.03-4.04 on, in the same states). On the Quest 3, to be measured.

Not done: the rings' tilt in the splashes' sprites about the eyes (they are drawn on top, as before), the rain landing
on a road without the puddles' map, wind-driven ripples, ripples on rough ground, the
splashes lit by the sky by day (they add the lamps' light alone), the beam-lit things ahead mirrored in a puddle (the
reflection is the sky's or the reflection map's, drawn about the car).

### Falling rain (`src/openac/render/rain_drops.h`, `shaders/rain.vert`)

Thin streaks drawn in the eyes' pass after the sky and before the blended meshes (the car's glass over them), one
instanced draw of six vertices a drop and no buffers:

- **Where**: each drop's place hashed from its number, shifted by how far the rain has fallen and blown in all (kept on
  the CPU in double precision, modulo the box), and wrapped into a box of 30 x 20 x 30 m about the middle of the eyes
  in world space, so the drops stay put in the world as the head moves. A drop out of the view (with a margin) costs
  only that test.
- **How many**: 20,000 at an intensity of 0.6, as intensity^0.7 below it, divided by 1 + speed / 30 m/s (a third at
  216 km/h).
- **Its streak**: the way it moves relative to the eyes (its fall, 3 m/s in a drizzle to 8.5 m/s in a downpour, a third
  of the wind near the ground with its gusts (docs/PHYSICS.md "Wind"; none under the game's weathers), less the car's
  velocity) over 1/30 s, at most 0.6 m. It is a quad turned towards the middle of
  the eyes (the same shape in both), 2.5 mm wide or about a pixel (1.2 mrad) where that is wider, its alpha less by as
  much. Fainter towards the box's sides and top, and within a metre of the eyes.
- **Its light**: added (the background shows through, lighter where it is dark), the haze's colour, plus the track's
  lamps' as they reach the ground below it, plus the player's headlamps' (up to two beams) where it is in one. The
  lamps' light is the lights on the ground's (`ForwardRenderer::set_ground_lights`: maps of the lights added up on the
  ground's top surface about the eyes, there with the lights at low resolution, as on the Quest): one texture read a
  drop, 0.7 of it, fading out from 4 to 10 m over the ground (a lamp post's height); without those maps (the desktop's
  window) the drops take the haze's and the headlamps' alone. So under a lot's lamps the rain shows all about the
  eyes, not only in the headlamps. The target's alpha is taken towards 0 as far as it shows (a moving
  item's mark: temporal antialiasing takes no history there); there is no motion for space warp.
- **Shelter**: no drop in the player's car's box (its model's), nor below the track's topmost surface: a 24 x 24 grid of
  3 m cells about the eyes, each cast down onto the collision from 40 m above them, a few rows a frame, again once the
  eyes are 9 m from its middle. Each cell is the higher of that and the same grid drawn straight down
  (`ForwardRenderer::request_cover`): the world's still, opaque meshes (not cut out: a tree's leaves; not the cars)
  between 100 m under the eyes and 40 m over them, a texel a cell rasterized at its middle (a ray down there), into a
  half-float target whose w is the height, drawn in a command buffer of its own and read back once its fence has
  passed (a frame or two; the Quest's Vulkan never waits on it). So a roof with no collision shelters too: SRP's
  tunnel past Daishi PA, its ceiling (`geo_mirai_chunk2_shinano_tnl_top`) drawn but not collision. It covers packed,
  streamed and whole tracks alike, as drawn. Its cost: one draw of the cells near the eyes into 24 x 24 texels each
  time the grid is begun again. `--drawn-shelter on|off` (on; the dev panel's Light page, "Rain tuning": "Drawn shelter"): off, the
  collision alone.

### Spray

Behind a car going faster than 8 m/s on a wet road, within its wake (1.6 m wide, widening 12 cm a metre) up to 70 m
back, the eyes are in its spray: as thick as the water it throws up (0.35 times the wetness plus 1.3 times the standing
water, at most 1), how fast it goes (to 35 m/s), how near it is (squared) and how near its wake's middle. The thickest
car's, eased over a quarter of a second, makes the fog greyer and thicker (towards 0.92) and closer (towards 50 m):
uniforms only (`light::spray_fog`). The cars are a race's and the traffic's.

### Splashes (`shaders/splash.vert`, `.frag`, `src/openac/render/rain_drops.h`; `--splashes`, `--splash-reach <m>`)

The rain landing about the eyes, drawn just before the falling drops by the same kind of draw (instanced quads, no
vertex buffer, added light, the moving items' alpha mark, both eyes in one draw):

- **Where**: a near square and rings about it out to the reach (`--splash-reach`, 9 to 36 m, 36; 9: the near square
  alone). Distances here are the larger of the two across the ground from the eyes.
  - *The near square*: slots in a square of 18 m about the eyes, each landing a drop every 0.6 s. 6,000 slots at an
    intensity of 0.6 (10,000 splashes a second), as intensity^0.7 below it, divided by 1 + speed / 12 m/s (moving, the
    ground near the car is seen too briefly to need them). It fades out from 6.3 to 9 m.
  - *The rings*: 9 to 18 m and 18 to 36 m, each fading in over 0.7 to 1 times its inner edge as the one within fades
    out (their weights sum to 1), the last fading out from 25 to 36 m. Each ring's splashes are a quarter as dense as
    the one within's and twice the size (2 and 4 times the near ones'), so they cover as much of the view at every
    distance (density times size squared constant, `(9 / r)^2` times `(r / 9)^2` in steps) and stay several pixels
    tall on the Quest (a crown about 14 cm high at 36 m: about 4 mrad, 5 pixels at 20 a degree). Crowns alone (no
    ripples), so a slot lands a drop every 0.15 s (a crown lives 0.12 s): about 1,300 slots a ring at 0.6, the whole
    about 8,600 instances (1.4 times the near square alone). Moving, a ring's are divided by 1 + speed / (12 m/s times
    its size), 1 + speed / 24 and 1 + speed / 48: the far ground ahead stays in view for longer.
  - *A slot*: its place and moment hashed from its number and its cycle, wrapped into its rectangle (the near square;
    a ring's four rectangles, a pinwheel around the square within from where it fades in, so they tile it with no hole
    and no overlap) about where the eyes were as its drop landed (their velocity times its age back), in world
    coordinates: a splash stays where it landed as the head moves, the same in both eyes, and a rectangle's wrap never
    moves one in its life (a steady velocity).
- **The ground**: a 16 x 16 grid for each ring, its cells 1.5, 3 and 6 m (24, 48 and 96 m about the eyes), each cell
  cast down onto the collision from 40 m above (four rows a frame, again once the eyes are two cells from its middle),
  holding its height, its slopes and whether it is road (a track or pit lane surface) or soft ground; walls and
  anything steeper than 60 degrees hold none. A splash sits on its cell's plane, so it follows kerbs and cambers (on
  the topmost surface: a roof with collision takes them); none where the cell is empty. The grids are a storage buffer
  (12 KiB) uploaded as they change.
- **Crowns**: on road (and at half strength on soft ground), an upright quad turned to the eyes, a crown about 2.2 cm
  high (near; set by eye in the headset) rising and falling back over 0.12 s: a rim and a few drops thrown off it.
- **Ripples**: in the near square, on road where there is standing water (as many as `0.9 x water / 0.6` of the
  splashes), a ring on the ground's plane growing from 6 mm to 3 to 7 cm as the square root of its age over 0.5 s, and
  a fainter one inside it, fading as it grows; fainter than a crown, and gone where it would be under 3 pixels across.
  Farther, rain on standing water is carried by the puddles' and the water film's own shading.
- **Their light**: the haze's colour, the track's lamps' on the ground there (the lights on the ground's maps, as the
  falling drops take them, all of it) and the player's headlamps' beams (as the falling drops'), 0.9 at most, larger in
  heavy rain (0.7 to 1.3 times). A crown is clear water: its light eased off past a knee (1 / (1 + its brightest channel / 0.8), set by eye), so in a beam it
  glints and does not glow white; opaque in a beam and 0.74 as opaque out of them (lit by the track's lamps; by eye in the
  headset), fading between as it leaves the beam (its light's share, linear in distance); and a ring's crowns, drawn two and four times the size to be seen far off, as many
  times fainter (as much light in all as a near one's): in the headset the far crowns in the headlamps read as large
  white U shapes before.
- **Past them** (`--ripples`), from 7 m out, the eyes' shader draws the rain landing on the road itself ("Rain landing
  on the road far off" above).

A slot first tests whether it could be in the view with the ground anywhere within 6 m of 1.5 m below the eyes, before
it reads the ground; then again on its cell's plane.

*Tuning by hand* (`render::SplashTuning`): the headset's debug panel, Light, the "Rain tuning" button on the Rain
heading's line, opens a window of sliders setting their look from the next frame, for tuning by eye; a restart keeps it,
nothing saves it. Its sliders, as made in brackets. In the headlamps: Beam light (the player's headlamps' light on them,
times, 1), Beam range (the headlamps' reach for them, times, 1: their light falls as (1 - distance / reach)^2), Knee
(0.8). Opacity and size: Crowns (their opacity in the beams, times, 1), Crowns unlit (out of them, 0.74: a crown fades
from the one to the other as it leaves a beam), Ripples (1), Crown height and width (0.022, 0.03 m). Far
off: Ring 2 size and Ring 3 size (2, 4), Far fainter (a ring's crowns' opacity over their size to this power, 1), Reach
(36 m), Ring fade (each ring fading in from this share of its inner edge, 0.7), Outer fade (the last fading out from this
share of the reach, 0.7). Away from the headlamps: Lamp light (the share of the lights on the ground's they take, 1; the
drops take 0.7), Sky light (the share of the haze's colour, 1). Reset returns them; Log prints them as arguments
(`splash tuning: --splash-tuning beam=1,beamrange=1,crowns=1,unlit=0.74,ripples=1,lamps=1,sky=1,knee=0.8,ring2=2,ring3=4,fainter=1,fade=0.7,outer=0.7,height=0.022,width=0.03 --splash-reach 36`),
which a drive takes too.

Cost: on the Quest, the near square alone measured at most 0.05 ms on the eyes (19.43 / 19.42 ms with them against
19.42 / 19.37 without, a 10-car grid at night in rain). With the rings (8,600 instances against 6,000 at 0.6, the rings'
mostly alive within their short period but most out of the view before the ground is read) and the drops lit by the
lamps (a texture read for each vertex of a drop in the view), an estimate of 0.05 to 0.1 ms more, to be measured
(`--splash-reach 9 --rain-lamps off` is the near square alone, unlit, as before). On the desktop's simulated headset
the difference is within the noise (its GPU's clocks move the eyes' pass between about 0.6 and 4.9 ms from one
second to the next at 20 Hz); with ten times the splashes, the rings added about 0.3 ms, and with five times the
drops, their lamps' light about 0.15 ms: about 0.03 ms each at the real counts.

### The windscreen (`src/openac/render/windscreen.h`, `shaders/windscreen.vert`, `.frag`; `--windscreen`, `--wipers`)

Drops drawn on the glass itself, so they sit where the glass is for both eyes (no screen-space layer to fuse wrongly in
VR):

- **Which glass**: found once the car is loaded, from the driver's eyes (`[GRAPHICS] DRIVEREYES`): 28 rays fanned ahead
  (35 degrees each side, 10 down to 20 up) to the first blended triangle within 2 m, glass facing the side (its normal
  more than 0.6 across) left out (a side window the outer rays reach: counted, it tilted the plane towards that side and
  the far side's glass and wiper lay off it, never wiped: the Mazda RX-7's); the meshes hit three times or more
  are the windscreen (`MeshSurface::windscreen`). Its plane: through the hits, facing as their triangles do; its frame
  x across, y up along it, z out of it; its extent the glass's vertices facing within 45 degrees of it and within 12 cm
  of the plane (not the side windows or a glass roof of the same mesh). None (an open car, an open-wheeler's small
  screen) without three hits, or under 50 x 25 cm. Of the cars tried: the Abarth 500, Ferrari 458, BMW M3 E30 and Mazda
  MX-5 NA found theirs, the Tatuus FA01 none.
- **Its drops**: the windscreen's meshes drawn a second time over themselves straight after (in the blended queue, the
  same vertices and depth: an alpha-blended pass of its own pipeline, no depth written). In the glass's frame a grid of
  1.4 cm slots; each slot takes a new drop now and then (a clock counting drops a slot: 1.1 x intensity^1.1 a second,
  so one every 2 s at 0.5; none while under a roof), holding the last it took; 55% of the slots hold one (those
  that landed off the glass and came on with the air not drawn: below), up to 95% in a downpour (`render::downpour`:
  from light rain, 0.3, to 0.7, the weather's most). A drop 2 to 9 mm across (most of them small), larger in heavier
  rain up to heavy (0.6), no larger past it (large drops close to the eyes look comical: more, not larger).
- **The film** (ours, set by eye; 2026-12-14: before it, at most a twentieth of the glass was covered at the weather's
  most, easy to see through): heavy rain leaves a film of water between the drops (`render::glass_film`: from light
  rain to all of it at 0.7, a third less from 180 km/h): the world behind it smeared (the reflection map at a coarse
  level, bent by two crossed waves moving with the drops) over up to 0.7 of the view. On the windscreen it comes back
  over a third of a drop's time after a wiper passes (under half a second in a downpour); on the other glass it stays
  (a little less on a glass roof). It gathers over a few seconds and goes over about half a minute as the rain stops. At the start of a drive in rain on
  a wet road the glass starts covered, else clear.
- **The air**: from 30 km/h the slots move up the glass (0.7 m/s at 200 km/h, smoothly between), drawn out up to four
  times their length below them, as drops dragged up by the air (ours).
- **Turning** (ours, set by eye; drops sliding across in a turn were one of Driveclub's touches): the drops also
  drift across the glass, to the turn's outside as its force throws them (`render::thrown_speed`, the force eased over half a second: from 0.15 g, 0.2 m/s at 0.7 g; half of what it was before 2026-12-14, too quick in the headset) and with the
  air when it meets the car at an angle (its slide), smoothed over a quarter of a second. They are drawn out behind them
  the way they move, sooner across than up (from 0.03 m/s across), each tail at most a slot long. Their slots are
  placed without a grid: each row moved across by its own amount, a drop anywhere in its slot that keeps it whole, and
  a second layer of smaller slots over the first.
- **The look**: each drop a small lens: the reflection map (the world about the car) seen through it, bent away from
  where in the drop the eye looks (so upside down, as a lens shows it), darker towards its rim, a glint of the sky's
  colour; blended over the glass, the target's alpha taken towards 0 (the moving items' mark).
- **The wipers**: the nodes the car's `animations/car_wiper.ksanim` moves through its cycle (a file holding still nodes
  too: only those whose matrix changes), each split off the car as a part, deepest first (a blade turning on its arm),
  their placement at 64 frames of the cycle precomputed (their world with the frame's matrices, after their world at
  rest undone). At load, the cells of a 48 x 24 grid over the glass each frame covers, and those between it and the
  next frame's (points along the parts' triangles' edges every 2 cm, followed between the frames). Each frame of the
  drive the frames the wipers passed stamp their cells with the drop clock; a drop shows only if it landed after its
  cell was last wiped. Speeds (FMVSS 104 asks of the two at least 45 cycles a minute for one and at least 15 fewer
  for the other; EU 1008/2010 one of 10 to 55 and one of at least 45): slow 45 a minute, fast 65; intermittent a cycle
  every 5 s. Auto: off when dry (at most 0.02), intermittent below 0.12, slow below 0.35, fast from there. Switched
  off, they finish their cycle and park. Split off only when the drive starts with the look's rain on: split, a few
  pixels of the car's picture differ from AC's (`tools/baseline.py`, not yet traced), so a Vanilla drive keeps them in
  the body (and rain turned on during it has still wipers).
- **Cars without wipers** (no animation: in one install of about 180 cars, 22, open cars and open-wheelers): the air
  alone clears them, as a treated windscreen on a race car is; nothing sweeps the glass.
- **The other glass** (`--side-glass`, ours, set by eye; `render::find_cabin_glass`): found with the windscreen (none
  without one), by rays fanned all about from the eyes and 15 cm to each side of them (past the headrest behind):
  every 15 degrees around, from 15 below level to straight up, to the first triangle within 4 m that is not cut out.
  Where that is blended and nothing solid lies within 60 cm past it (the car's outside, not a dial's glass in front of
  its face, nor a badge on the outside of a door), its mesh is hit; the meshes hit twice or more are drawn by the
  windscreen's pass too (the model's main level; 20 to 60 ms at load on the desktop, the triangles in runs of 16 with
  their boxes). Of the cars tried: the Abarth 500 (its passenger window; the driver's and the rear quarters are in the
  windscreen's meshes), Ferrari 458 (both doors' windows and a rear quarter), McLaren 650S GT3 (both side windows and a
  door's), BMW Z4 GT3, Porsche 911 GT3 R 2016, Audi R8 LMS 2016, Toyota AE86 (doors and rear window), the Shelby Cobra
  (its tinted sun visors, glass as the model has it); the Mazda MX-5 NA none (its windows down), the Tatuus FA01 none
  (no windscreen).
  - **Which glass, a point at a time**: in the shader, a point of these meshes is the windscreen's where it faces within
    44 degrees of its plane and lies within 15 cm of it (so a side window in the windscreen's mesh is told apart), else
    placed by the way it faces in the car's frame, projected along the car's axis it faces most: the side glass onto
    the car's z and y, glass facing ahead or back onto x and y, a roof onto x and z (a triplanar-like projection,
    linear in the position: no seams within a pane, stretched by at most 1.4 where a pane turns 45 degrees from the
    axis; a seam where a curved pane changes kind). Glass facing ahead and not the windscreen's (its corners where it
    wraps round) takes the windscreen's drops and motion, unwiped; behind the eyes it is rear glass. Each kind (and
    each side) its own hash, so the two side windows do not repeat each other.
  - **Their drops**: the windscreen's look and slots, their own clock, share and size: rain falls on glass as it
    faces into the rain's way relative to the car (about 7 m/s down, from ahead as fast as the car goes), so the side
    glass (leaning in a little) is given 0.35 of the windscreen's drops at rest and 0.17 moving (from 3 to 25 m/s),
    the rear glass 0.8 and 0.15 (the car's wake), a roof all of them. 42% of the side glass's slots hold one (half as
    many from 35 m/s, swept off), 55% of the others' (half from 50 m/s), the side glass's 20% smaller. Wet through at
    the start where the road is, as the windscreen.
  - **Their motion** (`render::cabin_glass_drift`, in the car's frame from its velocity, acceleration and gravity, then
    on each kind's two axes): the air drags them back along the side glass (1 m/s at 200 km/h, none below 20 km/h,
    a seventh of it up) and the roof (0.8 of it); little in the rear glass's wake (0.15); gravity runs them down
    vertical glass at 2 cm/s while the air is slower than 4 m/s along it (gone by 15 m/s); braking, accelerating and a
    turn throw them the other way in the glass's plane as on the windscreen (`render::thrown_speed`, eased; a bump's
    rise and fall left out). Smoothed over a quarter of a second. These are the running drops' (below).
  - **Running and clinging** (the facts below; the numbers ours, set by eye): a drop on glass stays where it is until
    a force larger than the glass's hold moves it. The hold is contact-angle hysteresis: the drop's back edge (its
    receding angle) and front (its advancing angle) differ, and the most it holds is about γ·w·(cos θr − cos θa), γ
    water's surface tension, w the drop's width (Furmidge's relation [White and Simon]). Gravity's pull grows as its
    volume (w³), the hold as its width, so only drops past a size run down vertical glass: for angles of 50° and 20°
    (ours, glass that is not clean) about 12 µL, 6 mm across, near water's capillary length of about 3 mm [capillary
    length]; raindrops are 0.1 to 9 mm across [rain], so most that land cling, tiny, and the larger (and those grown by
    merging) run. The air's push grows as a drop's height times its speed squared (it moves a drop past a critical
    Weber number, ρ_air·U²·h/γ [White and Simon]): drops of 125 µL moved below 9.9 m/s and 200 µL below 7.9 m/s in
    their tunnel; a drop a quarter as tall needs the air twice as fast, so at speed the larger move first and the
    small cling longest. Near the force that frees them drops move in jerks, a stick-slip: pinned while the force
    builds, then the edge jumps on and pins again, the mean speed far below a free slide's; further past it they slide
    smoothly, their speed growing with how far past it they are (Ca ∝ Bo − Bo_c) [Sbragaglia et al.].
    So the other glass's drops are in two layers of slots (the windscreen's two, each with its own motion here): the
    **running** drops, a share of them (12% at rest in a drizzle, 25% in heavy rain from 0.6, up to 60% at speed: from
    30 to 145 km/h of air along the glass, less in the rear glass's wake), 1.25 times the size, moving as above: the
    larger half smoothly, drawn out behind them in a short trail (from 5 mm/s), the smaller half sticking and slipping
    while slow; and the **clinging** drops, the rest, 0.65 times the size, still at rest (gravity moves none of them)
    and, as the air pushes them from 50 km/h (3 cm/s at 160 km/h along the side glass), sticking and slipping on, not
    drawn out.
    A drop that sticks and slips lags behind its slots (which move steadily) by up to a slot: pinned for 60 to 90% of
    each slot they move (each slot's own: the glass's hold there), then slipping to catch them up at 2.5 to 10 times
    their speed; each drop its own phase. At 2 cm/s down the glass that is a 1.4 cm slip every 0.7 s, pinned 0.4 to
    0.6 s of it. Faster than 6 to 15 cm/s the running drops run smoothly (a slip every few frames would flicker), each
    keeping its lag. In the shader (`slip_lag`) a drop's lag is a function of how far its slots have gone and of the
    hash it already has; it stays within the slot behind it, so the same slots are looked at as before.
  - **Open cars**: no windscreen found, no other glass looked for (an open-wheeler, the Tatuus); a roadster's
    windscreen found and its windows up or a hard top, those too; its windows down (the MX-5 NA), none.
- **The windscreen's drops running and clinging, running off and drying** (2026-12-14, ours, set by eye):
  - *Two layers there too*, as the other glass's (below): the running drops (12% to 25% at rest, 60% at speed:
    `render::windscreen_cling`), larger, the smaller half of them sticking and slipping while slow, wandering a little
    across their way as they go (a fifth of a slot, every 5 cm of glass: its flaws), and the clinging drops, smaller,
    still at rest and creeping up it at speed (from 50 km/h, 4 cm/s at 160 km/h), sticking and slipping. Gravity runs
    the running drops down the glass as it leans while the air is slow (2 cm/s down vertical glass, gone by 15 m/s).
    The share of slots filled no longer falls at speed: the air clears the running drops off the top itself (below).
  - *Off its edges*: a slot shows its last drop, given within one of the clock's steps; the clock moves only while it
    rains. For each glass (`render::GlassPast`) how far each layer's slots had moved, and how long the glass had dried,
    when the clock last passed each value, kept back a drop: 9 steps to the shader, read at the drop's own moment. Where
    a drop landed is where its slot was then; off the glass (the windscreen's extent, the other glass's box on its
    axes, `render::glass_boxes`) it came on past an edge and is not drawn. So the running drops go off the top at speed
    and off the bottom at rest, and none comes in behind them once the rain stops (before, the slots wrapped round and
    brought their old drops back on: the glass never cleared). At speed in the rain there are as many on the glass as
    land in the time it takes to cross it.
  - *Drying* (`render::glass_drying`): the glass dries only as the rain stops (none from 0.03), twice as fast at
    54 km/h; a drop shrinks as its d² falls at a steady rate (the d² law of evaporation), gone after 60 to 180 s at rest
    (the larger last longer). Drops given after it rains again are new; the old ones keep their drying (they do not come
    back). Every glass's newest drops dried away: the pass is not drawn.
  - *A last wipe*: Auto wipers, the rain stopped, wipe again (a stroke each 1.5 s) while a sixth of the slots they sweep
    hold drops not yet dried: so the glass is wiped clear, and only what lies outside their sweep, the clinging drops
    mostly, lingers and dries.
  - The clinging layer looks at the slots about it only as its drops stick and slip (`slipping`): still, each drop
    lies in its own slot.
  - Check: `--rain <i,w,water> --rain-stop <seconds>` lifts the forced rain that far into a drive.
- **Fixed with it**: a drop's tail is drawn from the slot ahead of it the way the drops move (it was the one behind,
  so a tail was cut at its slot's edge), and the wiped grid goes to the shader as how long ago each cell was wiped, a
  byte each (a slot's last drop is less than one of its clock's steps old, so only that much matters): the uniform
  block was 4.6 KiB where SDL's GPU binds 4 KiB, and the grid's top rows read as never wiped.

Their sound: "Wiper sound" under Sound below.

Not done: CSP's `[WIPERS]` wobble by the wind and `[WIPERS_TRACE_...]` (which glass a wiper clears), the glass fogging
inside, a rear wiper, a button for the wipers (the panel's Wipers and `--wipers` only), a running drop taking up the clinging drops in its way and leaving the glass
clear behind it (each slot's drop knows nothing of another's: it needs a state kept a frame to the next, such as a
table of each slot's drop).

Cost on the desktop's simulated headset (as below), from the Abarth 500's seat at Magione at rain 0.5: the eyes' pass
2.36 ms without, 2.38 to 2.40 with (+0.02 to 0.04 ms; the windscreen a quarter of the view). ✔ On the Quest (2026-12-13,
the AE86's seat at the back of a 10-car grid at Highlands, night, rain 0.4, eyes fixed at 1.0, the GPU's own timers): the
eyes' pass 16.9 ms without, 19.2 to 19.4 with (+2.3 to 2.4 ms); drawn with a shader that writes nothing at once, 17.05:
its arithmetic, not its draws. Each of its drop's numbers had a hash of its own (four a slot looked at, eight integer
multiplies each, slow on a mobile GPU); one hash, a byte each, 18.8 to 18.9 (−0.4 ms, the look the same). Its other glass
there within the noise. Drops neither drawn out (no streak) nor sticking and slipping lie whole in their slots, and
then only the slot a pixel is in is looked at, not the one ahead and across: the eyes' pass 19.56 ms before (with the
other glass's running and clinging drops), 18.84 and 18.45 after (−0.7 to 1.1 ms, parked; the desktop's picture the
same bit for bit). The hashes are not what is left: replaced by almost nothing (a multiply and a fract, the drops wrong), 18.32 and
18.44, within the noise of the real ones; so a table of each slot's drop made once a frame would save at most 0.2 ms for
speed (it may still be wanted for drops that know of one another, above). What is left is the drops' own pixels (their
lens, the world's cube map, the rim) and the pass over the glass. The
other glass (2026-12-13, the Abarth at Magione at rain 0.5, the head ahead, two runs each way of 600 frames): the eyes'
pass 2.23 to 2.38 ms without, 2.28 to 2.41 with in the steadier run (within the noise; the other run 2.40 to 2.66, the
GPU shared). Its pixels are the side windows at the view's edges, the same shader's work each; on the Quest perhaps
+0.1 to 0.3 ms more when the head turns to them, to be measured. Their drops running and clinging (the same place, parked,
two runs each of 900 frames, the steady windows' medians): the eyes' pass 2.34 to 2.50 ms before, 2.32 to 2.44 after
with the head ahead; turning slowly to the driver's window, 2.04 to 2.26 before, 2.05 to 2.29 after: within the noise
(per slot looked at, a fraction, a min and a smoothstep more; on the Quest to be measured).

### What it costs

Measured with `--xr --gpu-parts` on the desktop's simulated headset (eyes of 320 x 256, multiview, 2 samples; an RTX
3060 Ti at low clocks, so the shares matter more than the milliseconds), Imola from the seat, rain 0.5:

| | Shadows | Eyes | |
| --- | --- | --- | --- |
| Dry | 0.80 | 2.47 | |
| Rain, nothing else | 0 | 2.21 | the shadow maps skipped: -1.0 ms with the eyes' reads (`--dark-shadows on`: 0.78 and 3.31 with drops) |
| and wet surfaces | 0 | 2.28 | within the noise |
| and falling rain | 0 | 2.32 | +0.04 ms (+0.85 before drops out of the view were let go first: vertex work) |
| and puddles | 0 | | +0.01 to 0.04 ms (measured apart, at Spa and Highlands: "Puddles" above); the map 0.04 ms when made, every 32 m |
| and ripples | 0 | | within the noise (measured apart, at Highlands and Magione: "Rain landing on the road far off" above) |

On the Quest 3 these are estimates, to be measured: the shadows skipped while the sun is hidden save about 1 to 2 ms;
the wet road runs the reflection's branch (a cube read and a power) on the road's pixels, about +0.2 to 0.5 ms; the
drops, 20,000 instances of six vertices (binned and drawn, both eyes) of which most stop at the view test, about +0.1 to
0.4 ms; spray nothing.

### Grip (`src/openac/sim/wet_grip.h`)

The player's car's surface friction times the grip its tyres keep at the road's wetness and water, by the kind of tyre
read from the compound's name (`Rain`/`Wet`/`Intermediate`; `Semislick`; `Slick`, and `Hard`/`Medium`/`Soft` alone; else
road tyres). Lost on a road wet through, and per unit of standing water: road tyres 22% and 12%, semislicks 30% and
25%, slicks 38% and 45%, rain tyres 10% and 5%; kerbs (a surface key with `KERB`) 12% more. These figures are ours,
plausible and uncalibrated: to be fitted to CSP's rain driven by the reference harness. A race's other cars get the
same grip (`sim::Field::set_wet`, from the same `RainState` each frame) and their drivers plan for it (docs/RACE.md
"In the wet"); traffic's cars not yet.

### Sound (`src/openac/sound/rain_sound.h`)

Made in code, no recordings (rebuilt 2026-12-13 from the physics of drops; the first version's noise and fixed-pitch
rings sounded thin). Every sound is a sum of single drops, as many as land at the rain's rate, of the sizes rain has,
each heard as what it hits makes of it. Nine seamless loops of two or four channels and twelve one-shot drops,
synthesized on a thread the first time it rains (about 1.0 s on the desktop), each channel played through the car's
mixer as a voice of its own, placed where it is heard from (below, "Where it is heard from").

**The rain, as drops [V].**

- Its rate: `rain_rate` (light/drops.h, with the drops' sizes and speeds below) = 40 intensity² mm/h (0.1: 0.4 mm/h; 0.3: 3.6; 0.5: 10; ours [I], to the meteorological
  classes: light below 2.5, heavy above 7.6).
- Their sizes: Marshall and Palmer, N(D) = 8000 e^(−ΛD) per m³ per mm, Λ = 4.1 R^−0.21 per mm; landing as N(D) v(D)
  (the faster large ones land more often than they hang in the air).
- Their speeds: Gunn and Kinzer's, as Atlas et al. fitted them, v = 9.65 − 10.3 e^(−0.6 D) m/s (D in mm: 2 mm, 6.5 m/s).
- How many land: the integral of N v (at 10 mm/h about 4,500 a square metre a second, of which 90 over 2.2 mm). Each loop
  keeps the largest drops within its reach up to a budget a second (1,500 to 8,000) and leaves the rest to a hiss.

**What a drop makes of what it hits [V].**

- **On something firm** (the road, the roof): its force rises as √t to a peak of about 0.85 ρ D² v² at 0.2 D/v and dies
  away by 2 D/v (Gordillo, Sun and Cheng 2018); what is heard of a firm surface moving with it is the force's rate of
  change: a sharp click, 0.1 to 1 ms long. Loudness by drop goes as D² v² (a 4 mm drop some 60 dB over a 0.5 mm one),
  and by distance as 1/r.
- **A splash's crown**: a short burst of noise about 1.2 to 9 kHz, higher for small drops (ours [I]).
- **On water** (Medwin, Nystuen and others 1992): drops of 0.8 to 1.1 mm trap a bubble every time and ring at 13 to 16
  kHz ("type I"); 1.1 to 2.2 mm click only; 2.2 mm and up click loudly and trap a bubble ringing at 2 to 10 kHz, lower for
  larger drops ("type II"). A bubble of radius r rings at Minnaert's frequency, 3.28 / r Hz, damped at d = 0.13 / r +
  0.0072 r^−1.5 per second, its pitch rising as f₀ (1 + 0.1 d t) and its loudness as r^1.5 (van den Doel 2005: a 1 mm
  bubble rings 3 ms, a 3 mm one 11 ms; a fixed decay was the first version's weakness).
- **On a car's roof**: a 0.7 mm steel panel of 1.8 m² has about 0.8 modes a hertz, dense above a few hundred hertz,
  and its mobility is even there, so it moves as the force drives it: each drop is heard as its click and a short burst
  of the panel's upper modes, over 12 drum modes from 60 to 400 Hz rung by where it lands (their shapes, sin(mπx)
  sin(nπy), there) with a loss factor of 0.08 (the damping pads and headliner turn drumming into duller thuds). The
  headliner takes the highs above 4 kHz. Drops on the glass tick brighter, ringing about 2 kHz (as Farnell's glass):
  1.8 to 2.6 kHz on the windscreen, 2.3 to 3.2 on the side windows, 2.0 to 2.8 on the rear glass (a smaller plate's
  modes are higher; ours), with nothing between them and the ear (a low-pass at 6 kHz). These are typical numbers, not one car's [I]; no measured car-roof spectrum was found (SAE's are paywalled).
- **Through the body**: what is outside is heard inside 15 dB quieter and below 800 Hz (glass's mass law: about 34 dB
  at 1 kHz, 40 at 2, rising 6 dB an octave) [I from the mass law].
- **The tyres**: a wet road adds about 10 dB above 1 kHz to the tyres' noise, the same at any speed (Bergmann; Descornet),
  and the tyres' noise rises as 35 log₁₀ v (close-proximity measurements): the spray's level goes as v^1.75, its pitch
  as √(v / 30 m/s). Its sound: fine water thrown against the arches and floor (20,000 small clicks a second over a hiss
  of 1 to 7 kHz), and off standing water a slosh (300 larger splashes a second, 200 to 1,200 Hz, over a hiss swelling
  at 3 to 8 Hz). How deep the water is stops mattering past about 0.4 mm (Edjeou 2024), so it goes by `water` eased.

**The loops** (each the second of two passes over drops placed round a circle of time, so its end runs into its start;
each rounded off past 8 times its level):

| Loop | What | Heard |
| --- | --- | --- |
| Around, light and heavy | drops within 12 m at 2 and 16 mm/h, two thirds on firm ground and a third on grass and earth (duller), and the rain beyond as a hiss as loud as they are (there are as many drops in each doubling of the distance, each quieter by it); four channels, the drops toward the world's +z, +x, −z and −x (each shared at an even power with the next by the way it lies), each its own hiss | crossfaded by the rate's logarithm; level ∝ (R / 10)^0.35 (a drizzle 11 dB under a downpour; physics says R^0.5, held closer: ours); inside a closed car 15 dB less, below 800 Hz |
| Puddles | drops on standing water within 8 m at 6 mm/h; four channels as the rain around, each drop in one | by `water`; outside (and in an open car) |
| Roof, light and heavy | the roof's 1.8 m² at 2 and 16 mm/h; two channels, its left and right halves (each drop by where across it lands, each mode in both) | inside, under a roof |
| Glass, light and heavy | at 2 and 16 mm/h, a channel each panel, each its own drops by its area as made (windscreen 1.1 m², side windows 0.4, rear glass 0.6) | inside; each panel by the drops it takes (below) |
| Tyres, tyres on water | at 30 m/s; two channels, the left and right wheels' | by wetness and by water, and the speed |

The roof and the glass split the power the roof and windscreen had as one sound (0.045 in heavy rain) as their loops do
as made from the same drops, 54 to 46 in 100 (the windscreen's as 1.1 m² of level ground's drops); the side and rear
glass add their own, so a parked car's inside is about 1 dB louder than with the one sound, and with the windscreen
taking more at speed, 3 to 4 dB louder at 200 km/h.

Drops on puddles within a metre or two come one at a time (a bank of twelve, from a high plink to a lower one) at up to
25 a second, at random waits, each landing at a random way round the eyes 1 to 2 m out on the ground. Under a roof or
a bridge (the falling drops' cover grid over the eyes: the rain's sound needs `--rain-drops on` to know it) the rain
around is a fifth as loud and duller, and the roof, the glass and the near drops are silent.

**Where it is heard from** (`--rain-sound-spatial on|off`; off: placed as though the head faced ahead in the car
whichever way it turns, for comparisons). Each channel is a voice of its own, its two ears' gains set each frame from
the way to it from the listener (the driver's eyes on the desktop, the headset's head; `sound/listener.h` `ear_gains`):
equal-power across the ears by its side against the ears' right (both 1 ahead, above or below), and from behind a
little quieter, to 3 dB straight behind (the front and back told apart by level; ours, by ear).

- **The rain about the eyes** from its four ways of the world (on the ground 6 m out, 1.2 m under the eyes): turning
  the head turns the ears in it, so it stays put in the world. Rain falling alike all round sounds alike whichever way
  the head faces; what moves is each near drop's place.
- **The drops on puddles near** where each landed, as the head turns while it rings.
- **The roof**: its part over the head (nearest, so heard most): its halves 0.25 m to each side of the head (within the
  roof's 1.3 m), 0.3 m over the eyes: the same in both ears facing ahead or to the side.
- **The glass**: each panel where it is on the car (`render::glass_panels`: the windscreen from its extent, the rest of
  the glass seen from the seat by the way each triangle faces: across, the window on that side; back, the rear glass;
  with its middle, the way it faces, its area). Areas held to what a car's has (0.5 to 1.6 m² the windscreen, 0.12 to
  0.7 a side window, 0.2 to 1.2 the rear: a pane drawn from both sides counts twice); a side window not found (or a
  sliver), none (open, or a net); the rear glass not found (often hidden from the seat behind the headrest), a typical
  car's under a roof. Nothing over the eyes within 1 m (an open car): no roof heard, the rain about the eyes as outside,
  a windscreen still. No windscreen (an open-wheeler): no glass. A car whose glass is not known: `sound::typical_cabin`.
  Nearer louder: as 1 / √(r² + a²), a large panel's level close to it changing less than a small source's (a = 0.3 m for
  the glass, 0.5 m for the roof), 1 at the windscreen's distance from the seat and at the roof's from a head under its
  middle, at most twice (ours). From the left seat of a typical car facing ahead the windscreen's middle is 25 degrees to
  the right (its ticks 7 dB louder in the right ear), the left window close on the left.
- **The spray** at the middles of each side's wheels.
- **The wipers** (below) from the windscreen's middle.

**Each panel's level** from what lands on it: the drops a second on a square metre of a panel facing n on a car moving
at v (both in the car's frame) are those on level ground at rest times n_y + v·n / 6.5 m/s (the rain's velocity against
the car into the panel, falling at a 2 mm drop's speed, the sizes heard most), none where it does not reach: the roof
the same at any speed; a windscreen raked 55 degrees from upright 0.82 at rest and 3.4 at 30 m/s; the rear glass none
from about 18 km/h but for a tenth of its share at rest (the eddies of the car's wake; ours); a side window more as the
car slides toward it. The sound's power goes as the drops (their area times that), at most 9 times the windscreen's as
made. The windscreen 2.5 dB quieter just wiped than wet through (by the share of its cells holding drops, from
`Windscreen::wiped`: a drop on bare glass clicks, on a drop or a film it also splashes; ours, by ear, not measured).

**What it costs**: the loops are made once, on a thread, in about 1.0 s on the desktop (0.75 s as two-channel loops);
they take about 17 MB (10 MB before). Mixing: up to 28 rain voices (inside, in standing water, both rates crossfading)
in 0.15 ms a 20 ms block on the desktop (7 voices, 0.05 ms, before); a mono voice's filters run once, not for each side.

**Measured** (`--rain-sound-clips`' `turning-*` scenes, heavy rain, the left seat; 1 s windows, the right ear over the
left): the windscreen alone +7 dB facing ahead, +21 turned 90 degrees left, −21 turned right; the roof alone within
0.5 dB of even throughout; the whole inside within 2 dB of even throughout (the roof, loudest, overhead; the panels
about the head), its glass band (1.8 to 3.2 kHz) moving from +2 dB to −4 dB as the head turns right, where with the
sounds placed as the head facing ahead (`turning-inside-fixed`) it stays at +2; outside, the rain about the eyes within
1 dB of even whichever way the head turns.

To listen without a drive: `open-ac --rain-sound-clips <folder>` writes eight scenes (drizzle, light and heavy rain
outside and inside a parked car, a drive to 200 km/h in heavy rain, passing by outside, the rain coming on), six of
the wipers (below), and five of the head turning in heavy rain from the left seat of a typical car (ahead, to 90
degrees left, back, to 90 right: inside, inside placed as the head facing ahead, the glass alone, the roof alone,
outside). The panel's Rain section has a "Sound" box.

Sources: van den Doel, "Physically based models for liquid sounds", ACM TAP 2(4) 2005
(https://www.cs.ubc.ca/~kvdoel/publications/tap05.pdf); Moss et al., "Sounding Liquids", ACM TOG 2010
(https://gamma.cs.unc.edu/SoundingLiquids/soundingliquids.pdf); Zheng and James, "Harmonic Fluids", 2009
(https://research.cs.cornell.edu/HarmonicFluids/); Medwin, Nystuen et al. 1992, rain's sound in water (abstract:
https://staff.washington.edu/jan4/JANystuenWebsite/Publications/j_pubs/mnjso92.html); Gordillo, Sun and Cheng, "Dynamics
of drop impact on solid surfaces", JFM 2018 (https://arxiv.org/abs/1706.07541); Marshall and Palmer 1948
(https://en.wikipedia.org/wiki/Raindrop_size_distribution); Verron and Drettakis 2012, procedural rain as chirps, modal
and noisy impacts and a background (HAL hal-00759818); Farnell, Designing Sound, practical 15 (rain), its patch listing;
BRE IP2/06, rain noise on roofs (ISO 10140-5's artificial rain); the tyre-road noise review in Designs 2(4) 38, 2018
(https://www.mdpi.com/2411-9660/2/4/38: Bergmann, Descornet, 35 log v); Edjeou et al. 2024, water depth and tyre noise
(https://www.mdpi.com/2075-4442/12/1/2). Read for their facts and formulas; no code was taken.

A recording would not clearly be better for the rain around or the roof (they repeat, and do not follow the rate or the
car); for thunder see Storms below.

### Wiper sound (`src/openac/sound/wiper_sound.h`; `--wiper-sound`)

The player's car's wipers: recordings of a car's wipers since 2026-12-14 (before them made in code, built 2026-12-13 and
retuned the same day to a recording; still the fallback), timed by the wipers' own animation, with the blade's two loops
still made in code. Made ready on a thread once the car has wipers and it rains (the loops a few ms on the desktop, the
recordings decoded once for the process), played through the car's mixer from the windscreen's middle (as the rain's
glass: placed about the head; from outside the car the same in both ears). Each frame only their gains and speeds change
and a few one-shot voices begin. Heard only from a car whose wipers move (their animation split off: a drive started
with the look's rain on).

**What a wiper sounds like [V].**

- Ford's listening tests (Amman, Otto and Jones, SAE 931345, 1993) split it in three: **blade scrape, motor whine and
  reversal thud**. The thud ruled what listeners thought of it at the slow speed, the whine at the fast.
- Zhang (SAE 2010-01-0749): the reversal noise is impulsive; the wiping noise broadband with tones in it, from the
  blade's vibration across and against the glass; **how wet the windscreen is changes both far more than the wiping speed
  does**.
- Friction-induced wiper noise (Frontiers in Mechanical Engineering 2024, doi 10.3389/fmech.2024.1471045, and its
  review of the field): squeal about 1 kHz at the rubber; chatter below 100 Hz in the arm and its supports (29 Hz in
  their rig); the reversal noise an impact as the blade's tip meets the glass when the wiping turns.
- Huang (SAE 2014-01-0021): stick-slip goes with wiping everywhere except above a wiping speed of about 0.725 m/s.
- The motor: commonly a brushed DC motor with three brushes, "for example 45" and "65 cycles per minute" (US 5,485,049).

**Measured [M]** (2026-12-13): one car (the user's), dry windscreen, a phone where the driver's head is, doors shut; slow,
fast and intermittent; analysed against its own wipers parked (`scipy`, spectrograms and 20 ms levels):

- **No motor is heard**: between the reversals nothing below 900 Hz rises over the parked car (within 1 dB); the faint
  steady tones there (about 120 and 580 Hz) are the car's own, wipers parked or not.
- **The thocks of a cycle are unlike**: one about 4 dB under the other at both speeds (20 ms peaks: -18 against -22 dBFS
  slow, -17 against -22 fast); at the fast speed the quieter's energy about 300 Hz (centroid 290 Hz) against 165 Hz
  (centroid 196 Hz) for the louder, at the slow speed close (220 against 236 Hz). Each a click reaching past 4 kHz,
  then the thump, 80 to 120 ms to 20 dB under its peak. (The rise and fall of pitch heard from stroke to stroke.)
- **A chirp**: 2.04 kHz rising to about 2.2, 30 dB under a thock's 20 ms peak, within 10 dB of its loudest for 150 to
  300 ms, 0.34 s after the quieter thock, at the slow speed and intermittent; at the fast speed none stands apart.
- **The blade between**: 34 to 42 dB under a thock between 1 and 6 kHz (7 dB over the parked car slow).
- **Its speeds**: 40 and 59 cycles a minute (the stroke out a little longer than back: 0.535 against 0.475 s fast);
  intermittent a wipe every 6.7 s.

**The recordings** (`assets/sounds/wipers`, 14 clips, 110 KB of Ogg Vorbis, mono, 48 kHz; decoded with the engine's
stb_vorbis, its implementation built in `sound/stb_vorbis.cpp`). Two CC0 recordings on Freesound, picked by the user by
ear, cut by `tools/wiper_clips.py <439248> <637171>` (reproducible: the same files again from the same downloads; the
recordings themselves are not in the repository):

- [439248](https://freesound.org/s/439248/), "Car wipers.wav" by devy32, several speeds with quiet gaps: "the thock,
  rise and fall of the sweep hum, all pretty ideal here, minus the sustained hums". Its thocks with their low end, and
  the hum of each stroke, under 800 Hz.
  - **The sustained hum** is a whine of 293 Hz and its third harmonic (873 Hz), held 20 to 25 dB over its neighbours
    while the wipers run on at the slow speed (2.6 to 8.6 s and 30.5 to 33.1 s; its level within 2 dB from stroke to
    stroke). It is left out by taking the strokes where it is not: the three single wipes at the slow speed (62.3 to
    64.0 s and 75.1 to 76.8 s; leaving park, the far end, at rest again: 0.87 s out, 0.82 back) and the run at the fast
    speed (41.1 to 42.3 s and 47.2 to 48.4 s; a cycle in 1.2 s). The tool looks for such tones in the parts it takes
    (narrow peaks of the quieter moments' spectrum 10 dB over the 200 Hz about them, held within 4 dB) and notches any:
    it finds the 293 and 873 Hz in the run it does not take, none in those it does. The hum about 100 Hz that rises and
    falls with each stroke (7 to 10 dB between its quieter and louder moments) is kept. What stays under the running
    wipers all the time (each frequency's 10th percentile) is taken down by at most 6 dB under 1 kHz, and the room's
    rumble under 35 Hz.
  - Which end is which: the stroke out is the longer (as on the user's car), so the slow speed's first thock leaves
    park, and at the fast speed the quieter thock is the near end's.
- [637171](https://freesound.org/s/637171/), "auto int wipers until dry raw squeak windshield end" by kyles, from inside
  the car, a cycle in 1.42 s until the glass dries: "a good upper thock and sweep (missing lower thock frequencies)". Its
  upper part (over 800 Hz: zero-phase Butterworth halves meeting at 800 Hz) laid over 439248's lower, at the level it has
  to its own 300 to 800 Hz set on 439248's (+7.7 dB), its steady background (a hiss as loud as its sweep between the
  thocks) taken down by up to 10 dB first. Its thocks at 6.41 s (near) and 7.21 s (far: the louder, before the shorter
  stroke), its strokes 6.41 to 7.82 and 9.24 to 10.66 s; its first squeak as the glass dries (33.10 to 33.58 s, a
  stick-slip squeal about 252 Hz and its harmonics) the chirp.

The clips: a thock at each end at each speed and one as the wipers come to rest (205 ms: whole to 60 ms, gone at 200 ms);
each stroke out and back at each speed, two takes, without its thock (its first 60 to 200 ms faded in as the thock's
fades out) and made as long as the game's strokes (0.667 s slow, 0.462 s fast: 45 and 65 cycles a minute) without
changing their pitch (WSOLA, 43 ms windows); the squeak. The thocks and strokes keep their recorded levels to one
another.

**As built.**

- **The stroke**: from the wipers' own animation (`render::wiper_stroke`): at each of its 64 frames how far out the
  blades are and how far they move to the next, so the blade's speed and where it turns back are the car's. Drive gives
  the sound the cycle's length and where it turns back (`WiperHeard::cycle`, `turn`).
- **When** (`WiperSchedule`): leaving park, the near end's thock and a stroke out; passing the turn, the far end's thock
  and a stroke back (counted between frames, so none is lost at 36 fps); parked a second frame after a cycle, the rest's
  thock. At a steady speed the wipers are parked a frame between cycles: the next cycle's start is then the near end's
  turn, one thock.
- **Which stroke** (`wiper_fit`): the speed whose clip is nearest the stroke's length (out: the cycle's share up to the
  turn; back: the rest), played 0.8 to 1.25 times as fast to fill it (a turn of a half at the game's speeds: as
  recorded), then 4% longer so a frame's lateness leaves no gap before the next thock; the takes in turn; the last
  stroke let go over 30 ms as the next begins. Each thock a little apart in pitch (3% either way, ours).
- **How loud**: the slow speed's near thock's peak `recorded` (wiper_mix), 0.8 to 1.2 times from wet to dry as the
  made thock, the rest as recorded; set so that at each speed, wet and dry, the rms over its cycles is the made sound's
  (within 1 dB: the `wiper_recordings` test; the recordings' fast thocks are the louder, so the fast speed 3.5 dB
  under the slow's setting), so the 9 dB over the rain below holds.
- **The squeak**: 0.34 s after the far end's thock on drying glass (none wetter than 0.6, all of it dry: a smoothstep),
  at the slow speed, its peak 18 dB under the near thock's (ours: the recording's was louder than its thocks, the
  user's car's chirp 30 dB under).
- **The water the blade meets**: the drops the windscreen's cells it passes took since a blade last passed
  (`Windscreen::clock` less `wiped`), as 1 - e^(-drops / 0.15), and at least 0.7 of the way to wet on glass just wiped
  in rain of 0.4 and more (its film; none below 0.05). Ours.
- **The blade** (made in code, what the water changes): a scrape on dry glass (noise 700 to 6,000 Hz with a ring at 1.2
  kHz, shaken at 29 Hz) at an rms of 0.00035 dry, about 41 dB under the made thock's loudest 20 ms (measured); a swish
  over water (noise 400 to 2,500 Hz) 7 dB under that wet through (ours: not measured); crossfaded by the water, rising
  as the square root of the blade's speed.
- **From outside** (the chase camera): the recordings a third as loud, the blade and squeak half.
- **Without the recordings** (not found: a message on the log): the thocks and the chirp made in code, as before them:
  a thock as each stroke begins (two a cycle; none as it parks), a thump falling from 160 to 95 Hz, the linkage's knock
  (260 and 700 Hz), the lip's flip (a 6 ms burst about 2 kHz), four of them a little apart in pitch, its peak 0.12 slow,
  0.09 fast, up to 1.3 times on dry glass (the user's "thock good"), the far end's 0.63 of it slow, 0.85 fast, pitched
  0.95 slow and 1.6 fast (measured); the chirp 0.34 s after the far end's thock on dry glass at the slow speed, 2.0 to
  2.08 kHz rising 8%, about 0.2 s, its peak 0.0016 times the dryness squared. All of the wipers' sound 2.8 times that (9
  dB) against the rain from the seat (in the headset they were lost under the rain).
- **The motor**: none of its own (measured on the user's car: not heard); what of it the recording holds rises and falls
  with each stroke.

Heard alone (`open-ac --rain-sound-clips`: `wipers-*`), the recorded sound's rms against the made one's (before
2026-12-14): drizzle -35.2 against -35.3 dBFS, light rain -28.2 against -28.0, heavy -24.6 against -24.6, dry slow
-33.7 against -33.2, dry fast -34.6 against -34.5, alone slow -36.0 against -35.2, alone fast -37.3 against -37.1.
(The made sound against the user's car before: the thocks alternating by 3 to 4 dB slow and 4 fast, the blade 39 to 41
dB under the loudest, the chirp where the recording's is.)

Sources: Amman, Otto and Jones, "Sound Quality Analysis of Vehicle Windshield Wiper Systems", SAE 931345, 1993
(https://saemobilus.sae.org/papers/sound-quality-analysis-vehicle-windshield-wiper-systems-931345); Zhang, "Experimental
Investigation into Friction Induced Noise of Automotive Wiper System", SAE 2010-01-0749
(https://saemobilus.sae.org/papers/experimental-investigation-friction-induced-noise-automotive-wiper-system-2010-01-0749);
Huang, SAE 2014-01-0021 (https://saemobilus.sae.org/content/2014-01-0021); Frontiers in Mechanical Engineering 2024
(https://www.frontiersin.org/journals/mechanical-engineering/articles/10.3389/fmech.2024.1471045/full); US 10,442,401
(https://patents.google.com/patent/US10442401B2/en); US 5,485,049 (https://patents.google.com/patent/US5485049A/en).
Their abstracts and texts read for facts; no code. Not found: a measured spectrum of a car's wipers from the seat, but for ours above.
The recordings: devy32's [439248](https://freesound.org/s/439248/) and kyles' [637171](https://freesound.org/s/637171/) on
Freesound, both Creative Commons 0 (THIRD-PARTY-NOTICES.md).

### Storms (`src/openac/light/storm.h`, `src/openac/sound/thunder.h`; `--storm <0..1>`)

The Enhanced weather's thunderstorm while it rains: the launcher's Storm row (in the clouds' place while it rains,
the clouds being held overcast then), the pause Weather tab's, `--storm` kept in args.txt and the session. None under
the game's weathers (vanilla stays AC's).

**When and where** (`light::Storm`, a seeded xorshift: the same strikes for the same seed, the drive's race seed or 1).
Strikes come as a Poisson process, 1 a minute at the weakest to 26 at full strength, as the strength to the power 1.5
(about 10 at half, 4 at a quarter): a severe storm flashes 10 to 30 times a minute and more, most of it within the
clouds, and within 15 km its thunder rolls almost without a break. Each is placed at a bearing (uniform) and a distance
uniform over the area of a ring from the nearest a storm comes (6 km weak, 250 m strong) out to 18 km (thunder is heard
to about 16 km: NWS), so far strikes are the many; but a share of them, 40% at full strength as the strength squared
(10% at half), is the storm's core over the car, within 3 km. A quarter reach the ground (the core's, 40%), with 1 to 4
strokes 40 to 60 ms apart (Poelman's mean of 3.67 strokes; a geometric mean of 57 ms between them). So at full strength a
crack with its bolt (to the ground within 1.5 km) comes about every 75 s (0.78 a minute over an hour), at half almost
never. No strobe: a strike within 6 km (one whose flash is seen) less than 2.5 s after the last such is taken out to the
far ring instead. A drive meets the storm already going: the thunder of its last minute's strikes (unseen) still
arriving.

**Seen**: a strike's flash rises over 2 ms and decays over 60 ms a stroke, the later strokes at 0.75 of the one before;
as bright as `1 / (distance / 1.5 km)^2` (1 nearer), half within the clouds. A strike to the ground within 6 km is a bolt;
beyond it (or within the clouds) only the flash: far ones a faint glow of the clouds, nothing drawn. The flash by
uniforms alone: it adds to the ambient light and the haze (`Drive::shade_sun`), so the road, the wet film and the puddles
take it as they take the rest; the sky shader (`sky.frag`) lights the clouds from within, most towards the strike (a
bolt's: where it leaves the clouds), at read time (the cloud cube refreshes a band at a time, too slow for a flash).
Nothing in `forward.frag`.

**The bolt** (`light/bolt.h`, `shaders/bolt.vert`, `.frag`; `ForwardRenderer::draw_bolt`). Its shape, made once a
strike on the CPU from its seed: the main channel from the clouds' floor (its top up to a fifth of its height aside of
where it strikes) down to the ground by recursive midpoint displacement, 6 levels (64 segments; each middle moved aside
by up to 0.28 of its segment's length, the same roughness at every scale), and 2 to 5 branches off its upper two thirds,
16 segments each, reaching 35 to 55 degrees from straight down a sixth to a third of its height and fading to their tips,
most forking once more (8). Drawn as ribbons, one instance a segment (six vertices, no vertex buffer, its ends in the
uniforms as ways from the eyes): built on the sphere of ways and drawn at infinity at the far depth, so it is the same in
both eyes, does not swim as the head moves, and shows only where the sky does. A thin core at least a pixel wide (the
angle a pixel spans from `fwidth`) in a wide soft glow (some 45 m about it, at least a few pixels), a little
blue-violet; one more instance a soft glow about where it leaves the clouds. Written as the brighter of it and what is
there (MAX: the ribbons' overlaps at their joints add nothing) and marked as moving for TAA (no history: it lasts a few
frames). Its light (`Strike::channel`): each return stroke re-lights the same channel (up at once, falling over 60 ms),
the branches the first alone (the leader's); after the last stroke it lingers faint (an eighth, falling over 100 ms) and
is dark 0.6 s after it. Nothing is drawn without a bolt; not in the mirrors or the reflections (their passes would each
need it). `--storm-strike <m>,<degrees>,<s>[,<hold s>]` places one for checks (held: kept lit, for timing).

**Heard**: each strike's thunder `distance / 343 m/s` after its flash (3 s a km), panned by its bearing (the mixer's
level panning), quieter inside the car. Three kinds: near (within 1.5 km: a crack), mid (to 6 km), far (low booms and
rumble, no bolt). Their clips, three of each, are made in code on a thread the first time a storm strikes (about half a
second), at 24 kHz:

- **The channel**: a random walk of 3 m segments (Glassner's), from the ground up to the clouds' floor (1.5 to 2.5 km)
  with 3 to 6 branches reaching down, then 2 to 6 km level through the clouds with a fork (for a strike within the
  clouds, that part alone, 3 to 5 km up). Each step within about 30 degrees of a mean way that turns every few tens of
  metres (tortuosity at two scales).
- **The waves**: each segment emits an N-wave of 4 to 9 ms (half a period of 2 to 4.5 ms, lengthening with the distance
  travelled), arriving `r / 343` s later at `length / r` (Ribner and Roy's quasilinear model: a tortuous line of N-wave
  sources). Where the channel runs across the line to the ear its waves arrive together, a clap; along it, they spread
  into rumble; the rumble lasts about `(r_max - r_min) / c`.
- **Refraction**: in a storm sound's paths bend upwards over an arc of about 55 km (Glassner, after Few): the channel
  lower than `d^2 / (2 * 55 km)` over the level distance d is not heard (faded over a band about it), so a far strike's
  ground stroke is lost and its thunder is the channel in the clouds.
- **The air**: the waves in ten bands by distance, each low-passed (fourth order) at the frequency the air takes 6 dB from
  over that distance, by ISO 9613-2's octave absorption at 20 degrees and 70% humidity (0.1 dB/km at 63 Hz, 5 at 1 kHz,
  22.9 at 4 kHz, 76.6 at 8 kHz): about 3.6 kHz at 300 m, 140 Hz at 15 km. Near strikes keep a crack; far ones are low.
- **Echoes**: 160 taps of the low part (under 700 Hz) over 4 s, dying away with a time constant of a second (Farnell's
  random multi-tap echo, more of them); a high-pass at 18 Hz; a fast compressor (8 to 1 above 18 dB under the peak,
  0.4 s release, after Fineberg, Walters and Reiss's chain) and a soft clip, each clip made to the same peak.
- **Levels**: near, mid and far at 0.85, 0.5 and 0.26, each `1 / distance` from its own and the root of the strike's
  energy (held to 0.4 of it, and never over the kind's own): headroom for a strong storm's overlapping rumbles under a
  crack. A minute at full strength peaks at 0.81, nothing reaching the mixer's limiter (0.9); no compressor over the
  mix (each clip's own is made offline), so nothing pumps.

`open-ac --thunder-clips <folder>` writes single strikes from 300 m to 15 km and a minute of a storm at full and half
strength (after a minute and a half unheard), with each minute's peak, what the limiter took and its loudness.

Sources: Ribner and Roy, "Acoustics of thunder: a quasilinear model for tortuous lightning", JASA 72(6) 1911-1925,
1982 (doi:10.1121/1.388621); Glassner, "The Digital Ceraunoscope: Synthetic Thunder and Lightning", parts 1 and 2,
IEEE CG&A 20(2) and 20(3), 2000; Few, "Power spectrum of thunder", JGR 74, 1969 (the 55 km arc via Glassner); Farnell,
Designing Sound, MIT Press 2010, practical 17 (thunder); Fineberg, Walters and Reiss, "Advances in Thunder Sound
Synthesis", AES 152nd Convention 2022 (arXiv:2204.08026; its listening test puts a recording first, physically informed
layers next, Farnell's after); ISO 9613-2:1996 table 2; NWS lightning safety (thunder heard to about 10 miles); Poelman
et al., stroke counts and intervals. Read for their facts and formulas; no code was taken. Recordings (Freesound, CC0
only) were offered to compare; none is in the repository.

---

## 0. What open-ac has today that rain plugs into

- **Vanilla AC has no rain.** Its seven weathers run from `1_heavy_fog` to `7_heavy_clouds`
  (docs/formats/assetto_corsa.md "Weather"). docs/LIGHTING.md already counts rain as an "extension past AC's range":
  no vanilla floor to keep, but each piece should still have its own switch for cost.
- **The eyes shader** (`forward.frag`) already holds a **fresnel reflection branch**: the reflection cube is read
  at a gloss-picked mip, weighted by sky visibility (`v_bent`). Glass, paint and chrome use it; the ground does not
  ("the ground shows none in AC's picture"). Per-material uniforms in `FragmentUniforms` hold the diffuse, ambient
  and specular weights, the exponent and the fresnel parameters. **A wet road can be made almost entirely by changing
  these uniforms on the CPU, with no new shader code.** That is the key cheap path.
- **The reflection map**: a 128 px cube centred on the car, with one face a frame and a mip chain. It holds the track
  and the sky but not the cars.
- **TAA's alpha channel** marks moving items (alpha 0: the history is not used). Rain and spray can write it, so TAA
  neither ghosts nor erases thin streaks.
- **The eyes shader comes in forms by frame state** (tile lights, low-res lights, no lights). The same mechanism can
  build a form without sun shadows (see Phase 0) and, if measured affordable, a WET form.
- **World-space maps around the eyes**: the ground light maps (`u_ground_*`, `--ground-lights`). This is the same
  machinery a world-space water/puddle map needs.
- **Physics**: `track_collision.h` gives each surface a `friction` that multiplies the tyres' peak grip
  (`car_sim.cpp`: `peak_x/peak_y ... * surf.friction`). That is the hook for wet grip.
- **Sound**: our own mixer plays FMOD bank events. AC's `common.bank` has no rain events, since vanilla has no rain.
  CSP ships its own `extension_common` rain events, but that bank is CSP's content and cannot be used. Rain sounds
  must be our own recordings or CC0.
- **Animations**: `.ksanim` frames are read (`formats/ac/driver.h` `ksanim_frame`), so wiper animations, where a car
  has them, can be played.
- **CSP track configs** are already parsed (`light/csp_track.h`) and can read the `[RAIN_FX]` material lists.

---

## 1. Falling rain in VR

### Options

| Technique | How | Stereo in VR | Cost on a tiler | Used by |
|---|---|---|---|---|
| **Screen-space** (a post pass, streaks drawn in 2D) | A full-screen pass scrolls a rain texture, maybe with depth | **Wrong.** The streaks have no depth, so they sit at the screen or at one depth in both eyes. Players report screen-space rain-drop effects "not carrying over" to VR (DCS). | A full-screen pass per eye. Meta and Unity say full-screen effects cost double in VR and should be avoided. | ToyShop-era post rain, DCS's 2D drops |
| **Textured cylinders/cones around the camera** (2 to 4 layers) | Nested half-cylinders follow the camera. Each scrolls a pre-blurred drop texture at its own speed and scale, with a soft depth test. | **Poor.** Each layer is a curtain at one radius. Stereo shows sheets at 2/5/10/20 m, not drops at their own depths. Lagarde's heightmap "virtual depth" gives a per-pixel depth for the depth test, not stereo disparity. | **Bad on Quest:** every layer shades every pixel it covers, even where the texture is empty. 2 to 4 near-full-screen blended layers is about 1 to 2 ms [I]. | Remember Me (4 layers, PS3 0.40 + 1.29 ms, "the same whatever the strength of the rain") [V] |
| **GPU particles in a box around the head** ("rain box": instanced streak quads, positions hashed from the instance id plus time, wrapped in a box that follows the camera) | Each drop is a thin quad stretched along its velocity relative to the camera. | **Correct.** Every drop is at its true 3D position, so both eyes agree. Orient each quad toward the head's centre, not each eye, so its shape does not differ between eyes (cf. the Unreal convergence bugs). | Shades only the pixels drops cover. Thin streaks cover 5 to 20% of the screen in total. Vertex cost is about 8k to 20k quads, no CPU work and no buffers. **About 0.2 to 0.5 ms [I].** | NVIDIA SDK 10 "Rain" (GPU particles, quads extruded at draw time) [V]; the "Rain-Box" model [V] |

**Choice: particles.** On a tile-based GPU, cost follows the fragments shaded, not the triangles, and thin streaks
cover few pixels. That inverts the console-era argument Lagarde made for layers (that particle cost grows with rain
strength). We cap the count and spend the rest on fog.

### Details for open-ac's pipeline [I]

- **Draw order**: after the opaque and alpha-tested meshes and the sky, **before the blended ones**. The car's glass
  then blends over rain outside it, and the cockpit's opaque meshes reject hidden drops by early depth (LRZ) for
  free.
- **TAA**: write alpha toward 0 (the "moving item" mark), so TAA does not use history there. Otherwise thin, fast
  streaks smear or vanish under the neighbourhood clamp.
- **Space warp**: draw no motion for rain (the motion pass stays geometry only). In the repeated frame, rain is
  carried with whatever is behind it. If each streak spans the drop's motion over 1/36 s (its "exposure"), the
  repeat reads as continuous. Drawing rain into the motion buffer would bend the background around every streak.
- **Thin lines under 2x MSAA**: hold each streak at least about 1.2 px wide (the width worked out in the vertex
  shader from the distance) and scale its alpha down by the same factor. This is the standard thin-line trick, and
  it avoids crawling.
- **Shading**: no texture, or one tiny one. Alpha is an analytic falloff across the streak and along it. Colour is
  the sky's ambient plus a little of the brightest nearby light (a headlamp lights drops in its beam: a dot with the
  beam's direction, from uniforms, not the light grid). Lit drops in headlamp beams at night are a strong cue.
- **Density with speed**: the relative velocity is (drop velocity of about 6 to 9 m/s down, plus wind) minus the
  car's velocity. At 200 km/h streaks fly at the eyes radially. Coverage grows with speed, so scale the count down
  (for example by 1 / (1 + v / 30 m/s)) and shorten streaks near the eyes. In a closed car at speed, the
  windscreen carries the effect (section 3), not the falling drops. Keep it subtle for vection comfort.
- **Box**: about 40 x 40 x 25 m around the head, snapped to a grid so wrapping does not swim. Fade drops by
  distance. Beyond the box, rain is fog: raise the fog's share and shorten its distance with intensity. That costs
  nothing, because the fog uniforms already exist.
- **Shelter** (tunnels, bridges, pit roofs): a top-down **rain occlusion height map** around the car (for example
  64 x 64 cells of 1 m). It is filled by upward ray casts on the CPU against the track's collision, redone as the
  car moves, so it costs no GPU time. The vertex shader reads it and collapses drops under cover. CSP's
  `TRACK_OCCLUDER_BOX_n/WALL_n` (`[RAIN_FX]`) can add covers where the collision lacks them. The same map gives
  splash heights and the "car under cover" flag for sound.
- **Splashes** (optional, low priority): a few hundred tiny sprites living about 0.1 s each, phased by instance id,
  placed on the occlusion map's top surface within about 15 m. About 0.05 to 0.1 ms [I]. They are mostly visible
  parked or slow. Lagarde used 20/40/60 splashes for light/moderate/heavy rain [V].
- **Lightning**: a flash is a short rise in the ambient and sky light (uniforms only). A bolt is a quad at infinity
  drawn with the sky, or into the cloud cube on its next update. Thunder follows after distance / 343 m/s. (Built:
  "Storms" above; the bolt drawn by the sky shader from uniforms.)
  WeatherFX base draws a bolt quad for 100 ms, fading fast, with a low-res blurred glow [V]. **In VR**, cap flash
  brightness and rate and offer an off switch (photosensitivity: the whole field of view flashes).

---

## 2. Wet surfaces

### What wet looks like, physically (Lagarde, "Water drop 3b" [V])

- **Darkening** by porosity: `factor = lerp(1, 0.2, porosity)`, `diffuse *= lerp(1, factor, wet)`. One monochrome
  factor per material. Metals do not darken.
- **Gloss** toward water: `gloss = lerp(1, gloss, lerp(1, factor, 0.5 * wet))`. Water's F0 (0.02) against a
  dielectric's (0.04) is not worth modelling. Without a porosity map, use `porosity ≈ saturate(-2.5 * gloss + 1.25)`.
- **Three zones**: wet porous (darker and glossier), drenched (a thin film: slightly flatter normal, more specular),
  puddle (a flat normal, pure water).
- **Drying**: a sigmoid over time. Puddles dry slower than the wet around them. About one minute is a reasonable
  game compression of real drying times over 30 minutes.

### CSP's documented behaviour (cup.acstuff.club "Rain FX" for tracks [V])

- `[RAIN_FX]` material lists, each with a `*_MESHES` twin:
  - `PUDDLES_MATERIALS`: roads only (the puddles' physics and look).
  - `SOAKING_MATERIALS`: darken 70% when wet instead of the normal 35%.
  - `SMOOTH_MATERIALS`: do not darken and show rain drops (glass, cars, clean metal).
  - `ROUGH_MATERIALS`: only darker, no reflections or added shine (grass, sand pits, spectators).
  - `LINES_MATERIALS` and `LINES_FILTER_MATERIALS`: paint lines, no visual change but "much slippier" in physics.
  - `RELIEF_MATERIALS`: documented as broken.
  - `STREAM_EDGE_` and `STREAM_POINT_`: where rain drips down.
  - `TRACK_OCCLUDER_BOX_n` and `TRACK_OCCLUDER_WALL_n`: no rain under them.
- Puddles come from a **track height map**: low areas get more puddles. Puddles add real-time reflections (CSP has
  SSLR on PC). Non-road puddle shaders "would not rely on large-scale relief or racing-line offset", which implies
  road puddles do use a racing-line offset.

### Options for open-ac, by cost

**A. Wetness by uniforms only. No shader change, Quest about +0.5 to 1.5 ms [I].** Each frame, a material's
uniforms are scaled by wetness and class:

- Diffuse and ambient weights (`material.x/y`) times the darkening. Use CSP's 35% normal and 70% soaking when a
  config names them. Otherwise use Lagarde's gloss-to-porosity remap from the material's exponent times its txMaps
  green, or the surfaces.ini class (road, kerb, grass, sand).
- Exponent and specular weight (`material.w/z`) up (glossier).
- `fresnel` set to water's (`x` about 0.02, `y` 5, `z` capped about 0.3 to 0.6 by wetness) on road and kerb
  materials, so the ground takes the existing reflection branch. ROUGH-class materials (grass, sand) only darken.
- The cost is the reflection branch now running on ground pixels: one `textureLod` on the cube, a `pow`, the
  sky-cone smoothstep, maybe half the screen. **No new registers**: the code is already compiled in for glass and
  paint. This is the first thing to A/B.
- At night, the lights' highlights on the road tighten by themselves: the low-res lights and the ground maps
  already give `shines` at the material's exponent.
- Car paint and glass: slightly more gloss and fresnel (SMOOTH: no darkening). Uniforms only.

What A cannot do is vary across the surface. The wet road is uniformly a mirror, which MotoGP's developers found
looks like a mirror, not a racetrack [V]. In A, the road's own detail and alpha (multimap specular) still break it
up. Detail-layered roads (`ksMultilayer`) already multiply the specular by the details' alpha, which helps.

**B. Puddles and the dry line, in a world-space water map. Shared by rendering and physics.**

- **Static "puddle potential"**: built once per track and layout, at import or first load, cached like the ground
  light maps. Take the road and kerb (PUDDLES) surface heights from the physics mesh on a 0.5 m grid, near the
  driving surfaces only (sparse tiles, as the ground light maps use). Potential = (blurred height - height), clamped
  (depressions), plus low-frequency noise, times "is road". This matches CSP's "low areas" rule [V]. It is our own
  method from the documented behaviour.
- **Dynamic "dry line"**: an array along the AI line (`fast_lane.ai`): about 2 m steps by 5 to 8 bins across. Each
  car's wheels remove water where they pass. Water is restored by rain and lost by evaporation (section 4). Rasterise
  it into the water map's window around the car, or read it straight in physics.
- **How it reaches the picture** (pick by A/B):
  - **B1, a ground overlay pass** (keeps the eyes shader untouched). Redraw the ground meshes already classified
    for the mirrors with depth EQUAL and a small shader: read the water map, mix darkening and reflection, add
    puddle ripples (a tiling 256² ripple normal texture, up to 4 layers by intensity, as Lagarde did [V]). One blend
    state does darkening and added reflection in a single draw: `src.rgb = reflection * share`, `src.a = darkening`,
    blend `ONE, SRC_ALPHA`. Cost: the ground's vertices again (road and kerbs: 0.1 to 0.36M triangles, per the
    mirror measurements) plus about half a screen of cheap fragments, about **0.6 to 1.2 ms [I]**. On a tiler it
    stays in tile memory with no resolve. It works with MSAA.
  - **B2, a WET form of the eyes shader** (one more texture read and a normal blend in the ground path). Simpler,
    but the register-pressure lesson says even small additions to the eyes can cost several ms. Measure it; do not
    assume.
- **Reflections**: the 128 px cube centred on the car gives the sky, the horizon and the scenery's colours, which is
  what a wet road mostly shows. It misses other cars and is wrong close up (parallax). Options:
  - Accept it. MotoGP only drew the bikes and riders into its reflection [V].
  - A cheap "dark blob" of the car's ambient shadow already darkens under cars.
  - A planar reflection is a second scene pass and not affordable on Quest. SSR is not affordable either.
  - For lamps at night, stretch the wet road's highlight vertically in the **low-res lights pass** (an anisotropic
    lobe along the view's vertical in screen space). That is the classic wet-asphalt streak of a street lamp or a
    car's tail lights. It costs nothing in the eyes, about 0.1 to 0.3 ms in the lights pass [I], and is limited by
    the low-res buffer (fine: streaks are soft vertically).

### Road spray and mist behind cars

The most important racing-rain visual. GT7's spray is "almost blinding like fog" [O]. iRacing simulates "the water
flung through the air by the tires" and "sucked up by aero" [V]. Ranked by cost:

1. **The fog hack (free).** When the eyes are close behind a car, push the fog's colour toward spray grey and pull
   its distance in by closeness and that car's speed times water. MotoGP did exactly this, plus lens drops when
   passing through spray [V]. These are uniforms only. The best value of anything here.
2. **Spray sprites**: per car, 3 to 6 large soft axial billboards behind each rear wheel and in the wake, sized by
   speed times water. Overdraw is the danger: right behind a car they fill the screen. Cap screen-filling layers at
   about 3, and give cars beyond 60 to 80 m one sprite or none. Skip soft-particle depth reads, which are costly on
   a tiler; fade by camera distance and keep sprites off the road by fading their lower edge. **About 0.2 ms
   typical, up to about 1 ms right behind a car [I].** Mark TAA alpha 0.
3. **Wakes** (MotoGP): skidmark-style ribbons that widen and fade in the vertex shader. The CPU recycles them [V].
   Visible in chase views and to other drivers. Later.

The "bright mist" over a whole wet track in heavy rain is fog. WeatherFX base's "rain haze" is a 9-sample raymarch
through 3D noise at 40% resolution, a blur at 10%, then a full-screen apply beyond 10 m, used when intensity is
above 0.2 [V]. That is too costly for Quest. Plain fog stands in.

---

## 3. The windscreen (the VR view)

- **Stereo**: drops must live **on the glass mesh**, not on the screen. They are then at the right depth for both
  eyes. Head-locked or screen-space drops break in VR (the DCS report). GT7 on PSVR2 was praised for "raindrops
  moving across the windscreen" [V, UploadVR].
- **A drop-state texture**: one small render target per car glass (about 256² R8G8: thickness and a flow phase).
  It is updated at the frame rate (or every other frame) by drawing a few hundred drop quads simulated on the CPU:
  - Spawn by rain intensity times whether the car is sheltered.
  - Run down by gravity when slow, up and outward by airflow above about 60 to 80 km/h, leaving streak trails.
  - Merge drops that touch.
  - Clear the region the wiper sweeps.
  - Cost below 0.05 ms [I].
- **Mapping**: a planar projection in car space onto the windscreen's fitted plane, as the mirrors' glass planes are
  fitted when a car is read. That avoids depending on the model's UVs.
- **Shading on the glass draw** (its own pipeline: one or two shader switches a frame, which are negligible; the
  +1.4 ms measured was for about 393 switches). Each drop is a lens. With no grab pass (copying the scene is costly
  on a tiler), it reads the **reflection cube** in the refracted direction: real drops show the scene inverted and
  brighter at the top. Add a dark rim from the drop's normal and the sun's and lights' highlight. About 2 texture
  reads over the windscreen's pixels: **about 0.3 to 0.6 ms in the cockpit [I].** Glass belongs to a moving item,
  so TAA takes no history there and nothing ghosts.
- **Wipers**:
  - Cars with a wiper animation get it played by our ksanim reader. CSP's car configs add `[WIPERS]` (wobble by
    wind: `WIND_THRESHOLDS_KMH`, `WIND_OFFSET` ...) and `[WIPERS_TRACE_...]` (which glass a wiper clears) [V,
    cup.acstuff.club and mods]. Read those as data where present.
  - Without an animation, use a "virtual wiper": clear the swept arc in the drop state only, or rely on airflow at
    speed. Race cars run treated glass.
  - Wiper on/off/speed is one more input. Bind it to a button, and auto by default in VR.
- **Interior fogging**: a uniform-only haze on the windscreen's glass material that rises with humidity and time and
  clears with "defog". Cheap, but of doubtful gameplay value. Optional.
- **Open-wheelers**: no windscreen. Visor drops would sit 2 to 5 cm from the eyes, which cannot be fused in
  stereo. Skip them, and rely on spray and fog.
- **Car body**: CSP bakes per-vertex rain occlusion from 256 directional shadow maps (where water reaches), plus a
  dynamic wetness map. Heat near exhausts and wheels dries. A "drops shader" is used only where a mesh gets over 5%
  wet [V]. For Quest, gloss and fresnel uniforms on the paint are enough. Body drops are a PC-only extra if ever.

---

## 4. Physics and gameplay

### Facts (no program code read; what is documented or measurable)

- **AC itself**: no rain, so no wet physics. Rain physics is CSP's, and needs Content Manager's "use extended
  physics" option per third-party guides [O]. RainFX was long a preview-only (Patreon) feature [V, mod pages].
- **CSP's weather state** (Lua SDK, `ac.ConditionsSet`, MIT [V]): three numbers.
  - `rainIntensity`: 0 to 1, "0.5 for a good heavy-ish rain, everything above is for more absurd thunderstorms".
  - `rainWetness`: 0 to 1, "quickly goes to 1 as rain starts pouring, quickly goes to 0 when rain stops".
  - `rainWater`: "amount of puddles, should slowly move towards rainIntensity value".
- **How a server evolves them** (`plugin-dynamic-conditions`, Unlicense; see "Credits") [V]:
  - Wetness rises at `lerp(0.3, 1.7, intensity) / 3 min` while it rains. It falls at
    `lerp(0.3, 1.7, invlerp(10 °C, 35 °C, road temp)) / 15 min` when dry.
  - Water moves toward the intensity: up over 30 min, down over 120 min, at the same rate factors.
  - Water reaches clients through a 1-minute lag buffer.
  - Intensities by weather: drizzle 0.1 to 0.3, light rain 0.3, rain 0.4, heavy rain 0.5, thunderstorms 0.5 to 0.7
    (times a random 0.8 to 1.2).
  - Weather changes only between neighbouring types (clouds to light rain to rain to heavy rain or thunderstorm).
- **Per-wheel water film**: WeatherFX base's audio reads each wheel's `waterThickness`. It treats over 0.003 (3 mm)
  as a "puddle hit". The thin-film spray sound runs between 0.0002 and 0.001 (0.2 to 1 mm) and the puddle sound
  between 0.003 and 0.005 [V]. So CSP models a water depth at each contact, in metres.
- **Tyres** (CSP wiki "Tyre Types", `TYPE_HINT`) [V]:
  - `TREADED` (road): "good at driving on water".
  - `RACING_TREADED`: channels water.
  - `SEMISLICK`: "some difficulties on wet surfaces".
  - `SLICK`: "terrible on anything wet".
  - `RAIN`: actual rain tyres. If a car has none, CSP generates rain tyres.
  - Unknown names fall back to slick, so such cars are "extra slippery in the rain".
- **Paint lines** (`LINES_MATERIALS`) are "much slippier" when wet [V].
- **ACC** (Kunos): "the wet level is dynamic, driven by rain intensity, sun and temperature; the racing line dries
  faster because cars run over it" [V, UE interview 2019]. Its tyre blog describes a **water film depth that tyres
  drain by tread, load and speed. A tyre that cannot clear it loses contact (aquaplaning); slicks aquaplane very
  easily** [V via a secondhand summary]. Coaching sites list track states as green, greasy, damp, wet and flooded
  [O].
- **iRacing (Tempest, 2024)**:
  - Water is physical: track wetness, puddles at low spots, water lifted by aero and flung by tyres [V].
  - **Rubbered lines hold less water in their texture, so the line gets slick sooner when wet**, and you move off
    it, coming back as it dries [V].
  - Falling rain needs forecast weather [V].
- **rFactor 2**: puddles fill and dry; a dry line forms with how many cars lap. The puddle map is in the specular
  map's alpha and ripples are automatic [V, Studio 397 docs]. Wet road updates account for drainage, humidity,
  ambient temperature and sky [O, release notes].
- **AMS2 / Project CARS 2 (LiveTrack 3)**: water pools on non-porous surfaces and runs to low points; shade dries
  slower; the dry line comes from wheels removing water [V, PC2 marketing; O, AMS2 forum: puddles rarer since 1.6].
- **GT7**: puddles where the road is prone to them, slower drying there; the dry line on the AI line; spray off the
  track computed in the physics; only some tracks get rain [V/O].
- **Forza Motorsport (2023)**: dynamic weather with wet surfaces and rubbering-in. Players say no puddles or
  aquaplaning [O]. Forza 6 had physical puddle hydroplaning [V].
- **Aquaplaning, real world**: NASA's Horne formula, V (knots) ≈ 9 √(tyre pressure, psi), about 6.35 √(kPa) km/h:
  about 90 km/h at 2 bar, given water deeper than the tread can drain. It is an aircraft-tyre rule, so treat it as
  the order of magnitude. Wide, low-aspect tyres plane earlier.

### What open-ac's weather state should hold [I]

| Quantity | Unit | Scope | Evolves |
|---|---|---|---|
| Rain rate R | mm/h (light < 2.5, moderate 2.5 to 7.6, heavy > 7.6, the meteorological classes Lagarde used) and CSP's 0..1 `rainIntensity` as a view of it | sampled from the cloud weather map at the car (sim) and at the eyes (visuals) | advected with the wind by the map |
| Wetness w | 0..1 (the surface film) | coarse world grid over the track (64 to 128 m cells: Nordschleife about 40 x 24) | up fast while R > 0 (minutes), down by evaporation (road temperature, sun, wind; tens of minutes, compressed) |
| Water W | 0..1 or mm of standing water | the same grid, times the static puddle potential at 0.5 m | toward R slowly (tens of minutes), drains slower than w |
| Dry line D(s, lateral) | 0..1 removed | along the AI line, 2 m x 5 to 8 bins | each wheel pass removes some, rain refills, evaporation as w |
| Thunder | 0..1 | per cumulonimbus cell in the map | with the cells |
| Air and road temperature, humidity | | global | already partly there (weather) |

- **Per-wheel water film** h = f(w, W x puddle(x), 1 - D). A film for w alone is about 0.1 to 0.5 mm; puddles are
  several mm.
- **Grip multiplier** on `surf.friction`: μ(h, tyre type, speed, surface class). Fit it to observations of CSP
  (the reference harness, APPROACH.md), not invented.
  - Slicks fall steeply with h. Rain tyres keep most grip up to a few mm.
  - Paint lines and kerbs get an extra wet loss.
  - Optionally the rubbered line gets an extra wet loss (iRacing's fact).
- **Aquaplaning**: when h exceeds what the tread drains at that speed and load, grip falls toward a small fraction.
  Use the Horne-like speed threshold scaled by tread and width, then smooth the transition. Feed it to force
  feedback (a light wheel when the front planes).
- **The AI** (RACE.md): scale its grip estimate by the same multiplier, so it brakes earlier. Add a wet line (wider
  where the dry line has not formed), later.
- **Tyres**: read `TYPE_HINT`. With no RAIN compound, generate one: more grip on water, less dry, and overheating on
  a dry line. This is a behaviour CSP documents, not its numbers.

---

## 5. Sound

WeatherFX base's (Unlicense) layering, as facts [V]:

- **Events**:
  - ambient rain, with a thunder variant, crossfaded by "thunder";
  - car exterior and car interior rain (the roof);
  - rain on grass and on gravel at the wheels;
  - wet skids, inside and outside, one per wheel.
- **Rules**:
  - Ambient volume follows local rain times camera occlusion (quieter under cover). Its "intensity" parameter is
    `lerp(0.15, 1, sqrt(local rain))`.
  - The interior rain (roof drumming) is weighted by `(1 + thunder) * (1 + cloud density)`, and **0.15 for
    open-wheelers**.
  - The exterior rain is louder with speed: `0.2 + speed / 200 km/h`.
  - Dry skid, grass and sand sounds are scaled by `1 - wetness` (a wet track squeals less).
  - Puddle hits are triggered at wheel water over 3 mm.
- **For open-ac**: our own or CC0 recordings (freesound CC0). Neither AC's nor CSP's banks can supply rain.
  - Loops: rain ambience in 3 intensity layers crossfaded; roof drumming (closed cars, from inside); tyre hiss on
    wet (per wheel, volume by speed times film, pitch by speed); puddle splash transients; wiper motor and thunk;
    thunder delayed by distance / 343 m/s after its flash; water against the floor at speed.
  - CPU cost only.

---

## 6. The recommended plan

Costs are Quest GPU ms at eyes 1.25 [I]. Every phase is its own switch (flag, debug panel, args.txt), off under
`--preset vanilla`. Rain is past AC's range, so the vanilla floor is untouched by construction. Check
`tools/baseline.py check` stays exact anyway.

### Phase 0: the weather state, and a GPU saving to pay for the rest (net about -1 to -3 ms in full overcast)

- **The state**: rain rate, wetness and water on a coarse grid, the dry line, thunder. It is driven by the cloud
  weather map, which gains a **precipitation channel** (or derives one from coverage and type: nimbostratus and
  cumulonimbus rain, cumulus does not). The map is sampled at the car and the eyes each frame; the grid is integrated
  on the CPU at about 2 Hz. A scripted schedule (forecast) on top, like ACC's and iRacing's, for races.
- **Overcast light**: sun strength to 0, ambient tint, fog closer, from the map's coverage at the eyes. Uniforms
  only.
- **The saving**: when the sun's strength is 0 (heavy overcast, rain; also vanilla's own cloudy weathers, whose sun
  is already 0), skip the shadow cascades and use an **eyes form without sun-shadow sampling** (the same
  frame-variant mechanism as the lights' three forms). On Magione the shadows cost 0.6 to 0.8 ms to draw and 1.6 to
  2.7 ms to sample. MotoGP turned off the sun, shadows and road specular in wet races to fund its rain [V].
  - A check worth doing even before rain: the vanilla overcast weathers probably pay for shadows they cannot show
    today.
- **Lightning flashes and thunder** (uniforms plus sound). **Rain sound** (ambience, roof). Minimal **wet grip**: a
  global multiplier on `surf.friction` from wetness, with slicks worse.
- Touches: `light/` (state, overcast), `render/forward.cpp` (variant choice, skipping shadows), `sound/`, `sim/`.

### Phase 1: wet surfaces by uniforms (about +0.5 to 1.5 ms; the first A/B)

- Darkening, gloss and fresnel per material class (section 2A), from `[RAIN_FX]` lists when CSP configs are on,
  else from surfaces.ini and gloss. Ground materials take the **existing** reflection branch. Paint and glass get
  glossier.
- Touches: the CPU's per-draw `FragmentUniforms` only. **No change to `forward.frag`**, so no register risk. Measure
  whether the reflection branch on ground pixels costs what is estimated. If too much, a cheaper "sky-only
  reflection" (the analytic sky colour, no cube read) exists in the same branch (`layers.w == 0`).

### Phase 2: falling rain particles and spray fog (about +0.2 to 0.5 ms)

- An instanced streak pass in the eyes' render pass, after the sky and before the blended meshes. It writes the TAA
  moving mark and no motion. The rain occlusion height map comes from CPU ray casts. Count scales with speed. Fog
  thickens with intensity. The **spray fog hack** behind cars (free). Headlamp-lit drops.
- Touches: a new `rain.vert/rain.frag` (tiny, its own pipeline), `forward.cpp` pass order, a CPU height map.

### Phase 3: the windscreen (about +0.3 to 0.6 ms in the cockpit)

- A drop-state RT per car (CPU-simulated drops drawn in). A glass pipeline that reads it and the reflection cube.
  Wipers from ksanim plus CSP `[WIPERS]`/`[WIPERS_TRACE_]` as data, or a virtual wiper. Airflow streaks at speed.
- Touches: the car glass draws (their own pipeline), the car loader (fit the glass plane), the input (wipers).

### Phase 4: spray sprites and splashes (about +0.2 typical, up to 1 ms right behind a car)

- Capped axial billboards per car, LOD by distance, TAA mark. Splashes near the eyes at low speed. Later: wakes.
- Touches: a particle pipeline shared with rain.

### Phase 5: puddles, the dry line, and rain physics proper (about +0.6 to 1.2 ms if B1)

- The static puddle potential from relief at import (cached; streamed tracks per cell, as the ground light maps
  are). The dry line along the AI line. The world water map around the car shared by physics (per-wheel water
  film, aquaplaning, `TYPE_HINT` tyres, generated rain tyres, slippery paint lines) and rendering (the B1 overlay
  pass with ripples, or a measured B2 eyes form).
- Calibrate grip and aquaplaning against CSP by the reference harness (driving it, measuring).
- Touches: `stream/` (import), `sim/` (contact water, tyres), `race/` (AI), and a new overlay pipeline over the
  mirrors' ground meshes.

### Phase 6: polish

- Wet-road light streaks in the low-res lights pass (about +0.1 to 0.3 ms).
- **Rain shafts and virga** drawn into the cloud cube under raining cells: time-sliced with the clouds, about free,
  and the "rain over there" cue that ties the weather map to what you see.
- Interior fogging and defog. Car paint drops on PC only.

**Running total in heavy rain** (phases 1 to 4): about +1.2 to 3.6 ms, against about -1.5 to -3.5 ms from dropping
the sun's shadows under full overcast [I]. Rain can come close to paying for itself on Quest. Light rain with sun
(rare in reality) is the costly case: shadows stay, so cap the particle count there.

**Measured on the Quest 3** (phases 0 to 2, 2026-12-13): Barcelona GP from the grid, 3:30 at night, headlamps, eyes
1.25, 599 MHz, the player's settings. Dry: the GPU's parts 31.2 ms (eyes 23.3, shadows 0.57), 31 fps. `--rain 0.5`: 29.1
ms (eyes 21.8, shadows 0.01, clouds 0.11), 32 fps; 77 meshes wet as road and 23 as rough ground. Rain as built costs
less than dry: the shadows skipped and the eyes' shadow reads with them pay for the wet road and the drops.

### How it ties to the cloud work

- The weather map's cells (coverage, type, drift with the wind) are the source of rain rate and thunder.
  - Rain falls where cells are thick (nimbostratus, cumulonimbus).
  - The grid's wetness integrates it, so a front crossing the Nordschleife wets one part first, and drying follows
    behind it.
- The sky cube (time-sliced) draws rain shafts under raining cells and lightning glow inside cumulonimbus. Overcast
  light and fog come from coverage overhead.
- Visual and physical rain read the same state at the same places. That is the rule CSP, iRacing and rF2 converge
  on: puddles you see are puddles you feel.

---

## Top 5 techniques

1. **Wet roads from per-material uniforms**: darken, gloss up, water fresnel through the **existing** reflection
   branch. No new eyes-shader code, so no register risk.
2. **Pay for rain by dropping the sun's shadows when the sun's strength is 0** (an eyes form without shadow
   sampling plus skipped cascades). This is also likely free money on vanilla's overcast weathers today.
3. **Stateless GPU streak particles in a head-following box** (stereo-correct, thin, cheap on a tiler). They carry
   the TAA moving mark and no motion, use a CPU-built rain-occlusion height map, scale count with speed, and leave
   the distance to fog.
4. **Windscreen drops on the glass mesh** from a tiny CPU-simulated drop-state texture, shaded as lenses with the
   reflection cube (no grab pass). Wipers clear the state.
5. **The spray fog hack** behind cars (MotoGP's: fog colour and distance by closeness), then capped spray sprites.

## Sources

- CSP Rain FX for tracks (cup.acstuff.club): https://cup.acstuff.club/docs/csp/tracks/rainfx
- CSP wiki, Cars: Rain occlusion tweaks: https://github.com/ac-custom-shaders-patch/acc-extension-config/wiki/Cars-%E2%80%93-Rain-occlusion-tweaks
- CSP wiki, Cars: Tyre Types: https://github.com/ac-custom-shaders-patch/acc-extension-config/wiki/Cars-%E2%80%93-Tyre-Types
- CSP wobbly wipers: https://cup.acstuff.club/docs/csp/cars/wobbly-wipers ; `[WIPERS_TRACE_]` in a mod: https://www.overtake.gg/threads/alternative-wipers-for-the-rss-toyama-2-zero-v8.252448/
- CSP Lua SDK (MIT), `ac.ConditionsSet` rain fields: https://github.com/ac-custom-shaders-patch/acc-lua-sdk/blob/main/common/ac_weatherconditions.lua
- WeatherFX base (Unlicense): rain haze https://github.com/ac-custom-shaders-patch/acc-weatherfx-base/blob/main/src/render_rain.lua , audio https://github.com/ac-custom-shaders-patch/acc-weatherfx-base/blob/main/src/audio.lua , lightning https://github.com/ac-custom-shaders-patch/acc-weatherfx-base/blob/main/src/render_lightning.lua , conditions https://github.com/ac-custom-shaders-patch/acc-weatherfx-base/blob/main/src/conditions_converter.lua
- plugin-dynamic-conditions (Unlicense): https://github.com/ac-custom-shaders-patch/plugin-dynamic-conditions/blob/main/LiveConditionsServerPlugin.cs
- RainFX setup guide (extended physics needed): https://simracingsetup.com/assetto-corsa/assetto-corsa-realistic-rain-install-guide/
- Lagarde, Water drop 2a (falling rain layers, costs): https://seblagarde.wordpress.com/2012/12/27/water-drop-2a-dynamic-rain-and-its-effects/
- Lagarde, Water drop 2b (splashes, ripples, costs): https://seblagarde.wordpress.com/2013/01/03/water-drop-2b-dynamic-rain-and-its-effects/
- Lagarde, Water drop 3b (physically based wet surfaces): https://seblagarde.wordpress.com/2013/04/14/water-drop-3b-physically-based-wet-surfaces/
- Tatarchuk, ToyShop rain (SIGGRAPH 2006): https://advances.realtimerendering.com/s2006/Chapter3-Artist-Directable_Real-Time_Rain_Rendering_in_City_Environments.pdf
- NVIDIA SDK 10 Rain sample: https://developer.download.nvidia.com/SDK/10.5/direct3d/samples.html
- GPU rain "Rain-Box": https://classes.cs.uchicago.edu/archive/2022/fall/23700-1/papers/gpu-rain.pdf
- Shawn Hargreaves, MotoGP wet effects: https://shawnhargreaves.com/blog/motogp-wet-weather-effects.html ; spray and wakes: https://www.shawnhargreaves.com/blog/motogp-spray-and-wakes.html ; road reflections: https://www.shawnhargreaves.com/blog/motogp-road-reflections.html
- Meta, Art direction for all-in-one VR performance: https://developers.meta.com/horizon/blog/art-direction-for-all-in-one-vr-performance/
- VR rain and stereo issues: https://forum.dcs.world/topic/178678-reportedrain-drops-in-vr-not-visible-like-non-vr/page/3/ ; https://forums.unrealengine.com/t/niagara-particles-dont-have-stereoscopic-convergence-in-vr-in-4-24/138050 ; https://forums.unrealengine.com/t/vr-post-process-z-position-rain-fx/1630385/3
- ACC: https://www.unrealengine.com/en-US/developer-interviews/assetto-corsa-competizione-leans-into-realism-to-create-the-ultimate-racing-sim ; tyre blog summary https://www.overtake.gg/threads/assetto-corsa-competizione-blog-post-2-tyres.159095/ ; wet setup https://coachdaveacademy.com/tutorials/how-to-setup-your-car-for-the-wet-in-assetto-corsa-competizione ; AC EVO weather https://coachdaveacademy.com/tutorials/assetto-corsa-evo-dynamic-weather-explained
- iRacing weather: https://www.iracing.com/weather/ ; https://coachdaveacademy.com/tutorials/understanding-iracing-tempest-weather-system/
- rFactor 2: https://docs.studio-397.com/x/rwct ; https://www.overtake.gg/news/rfactor-2-april-release-candidate-brings-fixes-to-sound-and-wet-weather.561/?full=1
- PC2 / AMS2: https://news.xbox.com/en-us/2017/09/22/project-cars-2-available-now-xbox-one/ ; https://forum.reizastudios.com/threads/lets-talk-about-the-rain-1-6.34673/page-2
- GT7: https://racinggames.gg/gran-turismo/how-to-get-rain-in-gran-turismo-7/ ; https://gtplanet.net/forum/threads/gran-turismo-7-track-conditions.394429/latest ; PSVR2 review https://uploadvr.com/gran-turismo-7-psvr2-review/
- Forza: https://news.xbox.com/en-us/2023/01/25/forza-motorsport-delivers-a-generational-leap-in-fidelity-immersion-and-realism/ ; https://forums.forza.net/t/why-are-there-no-puddles-when-it-rains/669486 ; Forza 6 puddles https://kotaku.com/forza-6-puddles-will-ruin-your-day-in-the-best-way-1729537764
- Aquaplaning (Horne): https://en.wikipedia.org/wiki/Aquaplaning
- Puddles: Gallaway's film-thickness study (TTI): https://tti.tamu.edu/tti-publication/effects-of-rainfall-intensity-pavement-cross-slope-surface-texture-and-drainage-length-on-pavement-water-depths ; its metric form's variables (Bentley, Aquaplaning): https://docs.bentley.com/LiveContent/web/OpenRail%20Designer-v13/en/Aquaplaning.html ; Gallaway, RRL (Ross and Russam) and PAVDRN compared: https://www.mdpi.com/2412-3811/9/3/36 ; NCHRP 1-29 (PAVDRN): https://nap.nationalacademies.org/read/6357/chapter/5
- Puddles: crossfall and drainage path length: FHWA, https://webarchive.library.unt.edu/eot2008/20080916011951/http:/safety.fhwa.dot.gov/geometric/mitigationstrategies/chapter3/3_crossslope.htm ; https://www.crashforensics.com/papers.cfm?PaperID=8 ; FHWA-SA-94-062: https://www.fhwa.dot.gov/pavement/pubs/013241.pdf ; flat spots and birdbaths: Iowa DOT https://iowadot.gov/design-manual/chapter-4-drainage/4a-3-effects-roadway-geometrics-pavement-drainage , TxDOT https://www.txdot.gov/manuals/des/hyd/chapter-10--storm-drains/section-4--pavement-drainage/transverse--cross--slopes.html ; circuits' camber (an older FIA guideline, quoted): https://cliptheapex.com/threads/tilkes-circuit-discussion.1987/
- Puddles: ruts: 23 CFR 490.313 https://www.law.cornell.edu/cfr/text/23/490.313 ; water held in ruts: https://www.crashforensics.com/papers.cfm?PaperID=55 ; hydroplaning depth: TxDOT https://www.txdot.gov/manuals/des/hyd/chapter-10--storm-drains/section-4--pavement-drainage/hydroplaning.html ; lateral wander: https://ntnu.no/ojs/index.php/BCRRA/article/download/3199/3083/13065
- Puddles: texture depths (Austroads, TN025): https://dpti.sa.gov.au/__data/assets/word_doc/0006/47526/TN025.doc ; wet and standing water (ICAO's Global Reporting Format, UK CAA): https://www.caa.co.uk/commercial-industry/airports/safety/runways/contaminated-runway-reporting-system ; Lufft MARWIS (damp, wet): https://www.lufft.com/marwis/
- Puddles: why wet is darker: Lekner and Dorf, Applied Optics 27(7) 1278 (1988): https://opg.optica.org/abstract.cfm?URI=ao-27-7-1278 ; Zhang and Voss (2006): https://web3.physics.miami.edu/~voss/ken/RefPapers/056_ZV_AO_2006.pdf ; Lagarde, Water drop 3a: https://seblagarde.wordpress.com/2013/03/19/water-drop-3a-physically-based-wet-surfaces/ ; Jensen, Legakis and Dorsey, Rendering of wet materials (1999): https://graphics.stanford.edu/~henrik/papers/egwr99 ; road reflection classes (R and W, Q0): https://docs.agi32.com/AGi32/Content/tools/Pavement_surfaces.htm
- Puddles: drying: two-stage drying of porous media https://eprints.whiterose.ac.uk/143612/ ; the dry line: https://www.hpacademy.com/courses/race-driving-fundamentals/wet-vs-dry-lines-wet-vs-dry-lines/ ; drying rivers nearly the dry road's color: https://www.the-race.com/formula-1/the-invisible-rivers-that-caused-spanish-gp-f1-qualifying-mayhem
- White and Simon, Drop interface and airflow unsteadiness in wind-forced drop depinning (2021; Furmidge's relation, the critical Weber number, their tunnel's drops): https://arxiv.org/abs/2105.03507
- Sbragaglia, Biferale, Amati, Varagnolo, Ferraro, Mistura and Pierno, Sliding drops across alternating hydrophobic and hydrophilic stripes (stick-slip near the critical angle; Ca ∝ Bo − Bo_c): https://arxiv.org/abs/1310.4803 ; Varagnolo et al., Stick-slip sliding of water drops on chemically heterogeneous surfaces, Phys. Rev. Lett. 111, 066101 (2013): https://arxiv.org/abs/1305.1162
- Milne and Amirfazli, Drop shedding by shear flow for hydrophilic to superhydrophobic surfaces, Langmuir 25, 14155 (2009) (the review of drops moved by the air White and Simon cite)
- Capillary length (about 3 mm for water): https://en.wikipedia.org/wiki/Capillary_length ; raindrops 0.1 to 9 mm across: https://en.wikipedia.org/wiki/Rain
- Rain landing far off: secondary drops and the cavity of a raindrop landing on a pool (simulations, 2026): https://arxiv.org/abs/2604.10491 ; Le Méhauté, Gravity-capillary rings generated by water drops, J. Fluid Mech. (1988): https://resolve.cambridge.org/core/journals/journal-of-fluid-mechanics/article/abs/gravitycapillary-rings-generated-by-water-drops/329DFD5008A3D8E83EB4D01FAC19ED51 ; the slowest waves on water (0.23 m/s at 1.7 cm): https://en.wikipedia.org/wiki/Capillary_wave ; Jarzynski and Olano, Hash Functions for GPU Rendering, JCGT 9(3) (2020): https://jcgt.org/published/0009/03/02/

## Credits

- The rates at which a track gets wet, dries, and gathers and loses standing water, and the rain intensities by
  weather, come from **plugin-dynamic-conditions** by Custom Shaders Patch's contributors
  (https://github.com/ac-custom-shaders-patch/plugin-dynamic-conditions, Unlicense). The code that uses them credits
  it too (`src/openac/light/rain.cpp`), and THIRD-PARTY-NOTICES.md names it.
- The meaning of CSP's rain state (`rainIntensity`, `rainWetness`, `rainWater`) is from CSP's Lua SDK (MIT), and the
  water-film thresholds of the wheels' sounds from WeatherFX base (Unlicense), both by Custom Shaders Patch's
  contributors.
