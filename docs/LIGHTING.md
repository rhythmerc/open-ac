# Lighting: the day around the clock, the night, the weather

Assetto Corsa's day runs from 8:00 to 18:00 under one of its weathers; open-ac draws that day as AC does (matched
picture by picture: `docs/formats/assetto_corsa.md` "Weather", `tools/ac-compare.py`). Everything past it is ours,
added as **enhancements over a vanilla floor**:

- With every enhancement off, the picture is today's. `tools/baseline.py check` renders fixed views again and fails
  when a pixel moves (docs/PLAN.md "The vanilla baseline"); it is run before each commit of this work.
- Each enhancement is one switch: a flag, a toggle in the headset's debug panel, a line in `args.txt`. Presets:
  **Vanilla**, **Enhanced** (the default, on the PC and the headset, since 2026-12-12: CSP's configs with it) and
  **Custom**.
- Three kinds:
  - **Extensions past AC's range** (night hours, rain, headlamp beams): AC has nothing there to keep, so they need no
    switch of their own. Within AC's range they leave the picture as it was.
  - **Content-driven** (Custom Shaders Patch's configs: track lights, material changes by time, rain surfaces, car
    light configs): used only where a track or car has them, behind one "CSP configs" switch.
  - **Look replacements** (a physical sky by day, exposure that adapts by day, a graded look like Pure's): they change
    what AC already draws, so each is its own switch, off under Vanilla.
- Sources (docs/APPROACH.md): CSP's config files are read as data, their keys' meanings from its wiki; its MIT
  shaders may be consulted for a formula (with notices), but our shaders are our own, made for the headset's budget.
  Pure is never read: it is matched by looking at it.

## The day around the clock (`src/openac/light/day.h`)

24-hour time is an extension: it is on under Vanilla too, since from 8:00 to 18:00 the picture is exactly AC's.

**The sun's path.** AC's sun angle runs 16 degrees an hour, -80 at 8:00 to 80 at 18:00 (race.ini `SUN_ANGLE`), on the
track's path (`data/lighting.ini`: `ac::SunPath`). That path is a circle: carried past 80 the sun sets at 90 and rises
at -90 (270), whatever the track's pitch and heading. open-ac's clock keeps AC's 16 degrees an hour from 8:00 to
18:00 and spreads the circle's other 200 degrees evenly over the 14 hours from 18:00 to 8:00 (14.3 an hour), so the
sun sets at about 18:42 and rises at about 7:18 everywhere, and the day has no jump. (Its lowest point is at 1:00,
twelve hours from AC's noon at 13:00.)

**Above the horizon** (always so from 8:00 to 18:00: the sun is at least 7 degrees up there on every path), the light
is the weather's at the sun's height, as AC gives it (`ac::weather_light`): nothing else is added.

**Below it**, all ours (`light::day_light`):

- The sun's light is gone 2 degrees down (`sun_color` to 0 from 0 to -2 degrees).
- The weather's low-sun colours (the sky's, the horizon's, the ambient light's, the fog's) go to the night's by the
  share of night: 0 at the horizon, 1 at 12 degrees down (a smoothstep), each channel evenly in its logarithm, so the
  light falls by the same share each degree and the sunset's hues fade into the night's blue. The sun's glow in the
  sky fades with them and stays where the sun is (`Sky::glow`), so the afterglow is on its side of the sky.
- The night's colours are our own (`light::NightLook`, display space): an ambient light of 0.16 under a clear sky and
  0.10 under an overcast one, the horizon 0.05 to 0.06, overhead 0.012 to 0.035, each times a tint (a clear night's
  blue, an overcast one's grey). How clear it is: the weather's low sun's strength over 20 (3_clear's 40: clear; the
  overcast weathers' 0: overcast), less for fog. The fog's colour goes to the horizon's. These are set for a picture
  with no exposure of its own: brighter than a measured night, darker than any day, by eye.
- The moon is full and opposite the sun (risen as it sets), on the same path. Its light, 0.45, 0.53, 0.72 under a
  clear sky, comes in from 4 to 12 degrees below the horizon and with its own height to 10 degrees; from 2 degrees
  down it is the scene's one light in place of the sun's (`Lighting::sun`), shadows and all. Its shadows are read
  once a point (one bilinear comparison) where the sun's are read four times: by night the eyes' pixels cost 1.5 ms
  with the sun's filter on the Quest 3, and at the moon's light its softer edge does not show (0.02 of 255 apart on
  average). `--moon-shadows on | off` (the debug panel's Light › Moon shadows; on): off, none are drawn by night,
  the moon lighting everything. What they show (2026-12-20, the simulated headset at 0:30, the moon 40 degrees up, a clear
  sky, the Miata from the seat, eight places): mostly the car's own cabin, which off is lit through the body (the dash,
  wheel, console, the mirror's rim: up to 20 to 40 of 255 where the picture is 1 to 5); the trees' and rails' shadows
  on the road 1 to 3 levels. Their maps: 0.14 to 0.18 ms of the desktop's GPU, against 0.01 off; the eyes the same.
  Its disc is drawn 1.2 degrees across (twice and more the real one, to be seen), less behind clouds.
- Stars (`sky.frag` `stars_at`): one in fifty of the sky's cells 1/200 across, at a place of its own in it: 16,000, as
  many as the real sky has to magnitude 7, and their magnitudes as many: each one fainter three times as many stars (a
  sum growing as 10^(m / 2): about 5 to magnitude 0, 500 to 4, 5,000 to 6), each 2.5 times as bright as the next. Magnitude 0 is
  white and the brightest there is (brighter ones clipped, and read as discs in the headset), every star a pixel across; the fainter lifted a little (to the power 1 / 2.7 where the display's is 1 / 2.2). The
  faintest seen (`light::star_limit`) is Crumey's for a keen naked eye ("Human contrast threshold and astronomical
  visibility", MNRAS 2014) by how bright the sky is: 5.1 under a full moon overhead, 5.9 with none; only brighter ones close
  about the moon, and towards the horizon (its air and its glow). A moonlit night has some hundreds above the horizon. In the dusk the brightest
  come first, from 4 degrees down, all by 16. Blue-white to yellowish; carried with the sky's turn about the path's axis. Their
  places are made up: no constellations. None behind cloud (a weather with clouds hides them by its `COVER`; 3_clear's
  `COVER` of 0.9 with no clouds is not cloud) and fewer in fog.
- The dark sky is dithered half a level, or its gradients show as rings.
- Under Enhanced the night goes with the moon (`--moonlit-sky on | off`; the debug panel's Light › Moonlit sky;
  `light::moonlit_sky`, `moonlight`, `moon_glow`), so it changes through the hours, brightest as the moon is highest:
  - The sky, its clouds and the haze: 0.15 of the colours above its own (starlight, airglow, towns), the rest by the
    sine of the moon's height (a clear sky overhead brightens about so with the sun's); under an overcast 0.35 of that rest.
    At Highlands (57 degrees north, the moon 33 up at the most) 0.37 in linear light at 20:15 and 0.6 at midnight; at
    SRP up to 0.85.
  - The moon's light, by the air it comes through (0.172 magnitudes for each one overhead): as it was 15 degrees up,
    0.77 of that at 4 degrees, 1.2 at 33, 1.4 overhead; all of it times 0.3 in linear light (`NightLook::moon_level`, by
    eye in the headset: white walls seemed to glow at 1).
  - The sky is brighter about the moon and darkest a quarter turn from it, as the air scatters moonlight like
    sunlight: the shape is Krisciunas and Schaefer's ("A model of the brightness of moonlight", PASP 1991), over its
    mean: 5 at the moon, 1.8 at 30 degrees, 0.7 at 90, 1.2 opposite, for the moonlit share of the sky alone.
  - Clouds before the moon have a bright rim: a narrow forward lobe (Henyey-Greenstein, 0.88) beside the clouds' broad one,
    0.2 of it times the moonlit share, as droplets throw most light onwards; it shows where they are thin, at their edges.
  - The moon stands 5.1 degrees from opposite the sun, towards the celestial pole seen from the track (as far as its orbit
    takes it from the sun's path; `NightLook::moon_north`), so it is up before the sun sets and until after it rises: 4
    degrees at Highlands' sunset, 3 at SRP's. (On the game's own path, which a weather by name keeps and which turns about a
    level axis, it is lifted straight up.) It shows from the sun 6 degrees up, pale in the bright sky (its light added to it), in full with the sun 2 down,
    its glare as the sky darkens.
  - Its colour goes with the air it comes through (`light::moon_tint`): orange low down, pale yellow 10 degrees up, white
    from 30; its glare and the clouds it lights too, the scene it lights a third of the way.
  - (The moon's face under either look: its near side from NASA's map, `render/moon_picture.h`, made by
    `tools/moon-picture.py`; its north towards the sky's north pole, so it leans over through the night.)
  - The moon has a glare, as an eye or a lens spreads a bright light (by the square of the angle), over the clouds too, as
    much as the moon itself comes through them (one more read of the clouds, towards it). A cloud before it glows about it,
    most where it is neither thin nor thick. Both are drawn with the sky (`sky.frag`; `Sky::moon_glare`), no pass of their
    own, so what stands before the moon cuts its glare off.
  The moon is always full, so its phase changes nothing yet. Vanilla's nights stay as above.

**The cars' lamps**: `lights.ini`'s lights (and its brake lamps' `OFF_COLOR`) are on while the sun is below 3 degrees
(after 18:00 on every path; `Drive::kLightsOn`), the player's and other cars' alike. The brake lamps light whenever
the brake is pressed (docs/formats/assetto_corsa.md "Lamps").

**Time at runtime**: `--time 21:30` (any hour), `--time-speed 60` (the day's seconds a second: 60, a minute a
second; 0, still). On the PC, `[` and `]` move it half an hour and `\` steps the pace (still, 60x, 600x, 3600x). In
the headset, the debug panel's Light tab has a time slider and the clock's pace. The launcher's day strip (with the
clock's pace: Still, 1×, 10×, 60×, 600×) and the headset's drive menu run from 0:00 to 23:45. The light is worked out again each frame the clock moves; the
shadows are drawn again as the sun moves.

## The day's sun

By day the sky is AC's own formula (docs/formats/assetto_corsa.md): a colour at the horizon going to one overhead, and a
glow about the sun so strong it goes past the display's white tens of degrees around it. Under Enhanced five switches,
each off under Vanilla (the debug panel's Light tab), all from the weather's own colours:

- **Sun glare** (`--sun-glare on | off`; `shaders/sky.frag` `sunny_sky`): a weaker glow, bent short of white from 0.7 up, so
  the sky keeps its blue and the clouds their shapes about the sun; its disc; a white core about 2 degrees across that
  falls off over tens of degrees, as much of it as the clouds before the sun let through; and the clouds near it glowing where
  they are thin. It goes as the sun sets. One more read of the clouds' map a pixel of sky.
- **Sun haze** (`--sun-haze on | off`; `forward.frag`): the fog's colour goes towards the sun's light looking towards it (a wide
  lobe and a narrow one), so far hills stand in a warm haze under a low sun and keep the weather's own colour away from
  it. Only the colour: the fog is as thick as it was. None under rain's overcast.
- **Sky shade** (`--sky-shade on | off`, the panel's Shade; `light::sky_shade`; in linear light): the ambient light tinted 0.3 of the way to the sky's
  mean colour, as bright as before, so the shade is bluer under a clear sky. The night's is as it was.

- **Simulated sky** (`--simulated-sky on | off`, the panel's Real sky; `src/openac/light/atmosphere.h`): the sky's colours from
  the sun's light scattered by the air, the haze and the ozone (Bruneton and Neyret's model, several scatterings; the ozone as a display's red meets it, which keeps the evening blue overhead),
  computed once for every height of the sun into a table of 32 x 32 directions by 48 heights (50 ms on a desktop, as a
  drive loads) and read once a pixel of sky; the haze's bright light about the sun by its phase in the shader. Deep blue
  overhead, pale at the horizon, darker opposite the sun, orange and pink as it sets. The brightness stays the weather's
  (the two skies' means are made equal) and so does an overcast's or a fog's sky: the table's share goes by how clear the
  weather is, and it goes as night falls. The fog, the shade and the haze towards the sun take its colours.
- **Cloud shade** (`--cloud-shade on | off`): the clouds' shadows where each falls (docs/CLOUDS.md "Their shadow").

## Exposure

Two switches in linear light, by day (both fade out as night comes on, whose levels are its own look, unless asked for: "By
night" below): Follow the light, Enhanced's since 2026-12-22, and Hard sun, by hand. The debug panel's Exposure tab; the curve with
them is the player's Tonemapping.

- **Follow the light** (`--exposure on | off`; `src/openac/light/exposure.h`; what it meets the light in is a choice:
  the reflection map the way the head looks, `head`, the default since 2026-12-22. `eyes` was for a day: a cabin that fills much of the view had the
  world outside drawn too bright, at Magione by noon from the M4's seat +0.84 stops where the map gives -0.22): the eyes' picture drawn brighter where the world
  ahead is dark (a forest, under a roof, an overcast) and a little darker where it is bright. The light is met in the
  reflection map, which has the world about the car without the car itself: a dark cabin does not count, so the road
  outside is not drawn brighter for it, and it is the same from the seat and from behind. Only a window about the way the head
  looks counts (a weight of a third 25 degrees from it); a look down at the floor meets the road under it, not the floor.
  `--exposure-by car` (the panel's Follows): the way the car points instead, a look to the side changing nothing. `--exposure-by eyes` (the panel's Meters: Eyes) meets it in what the
  left eye sees instead, the cabin too, in the window about the way the head looks: the eyes' picture taken down to 32 x 32
  and its own exposure and curve undone (`light::unexposed`), so that it does not follow itself. In the headset that needs
  TAA (the runtime's own picture cannot be read); without, the map is met the way the head looks. The
  map's 16 x 16 level is read back every sixth frame or so (a copy of 12 KB, a frame or two late), the mean of its logarithm
  taken, and the exposure follows over a second or so, twice as quickly into the light. It makes up half the
  difference from `target`, -1.8 (the user's choice in the headset, 2026-12-22; -3.3, a sunlit circuit's own light, before), from 1
  stop down to 1.75 up: a sunlit circuit is drawn some 0.5 to 1 stop brighter than its light.
- With it the brightest is bent short of white (`shaders/expose.glsl`: from 0.6 up, white at 4), so the sky keeps its blue
  and its clouds when the rest is brightened. Applied as each surface is written, in the eyes' pass alone: the mirrors' and the
  reflection map's pictures are kept as lit. The HUD and the panels are not touched.
- **Tonemapping** (the player's, docs/PAUSE.md; `--tonemapping filmic | neutral`, `Look::filmic`): Filmic, the default, is `aces` by day and
  `aces-night` by night; Neutral is `white` by both. Under Enhanced alone. The curves by hand, over it, for a drive
  (`--exposure-curve soft | white | aces | agx`, the panel's Curve; `ExposureTuning::toned`). `soft`: the first above; it
  takes the display's white to 0.80 (231 of 255) even where nothing is brightened. `white`: the same with its white where the
  exposure takes the display's own, so what was white stays white and an even exposure bends nothing (past white is cut off, as
  without). `aces`: ACES's film-like curve (Stephen Hill's fit) over the whole picture, middle grey kept: dark places darker,
  colours changed, white at 0.73. `agx`: AgX's (Troy Sobotka's, as three.js has it), middle grey kept: gentler, a bright colour
  paling before it is cut off, white at 0.54 to 0.62. `--exposure-punch <0..2>` (the panel's Punch, by 0.2; 1 by default): its
  contrast and saturation, 0 its own, 1 the "Punchy" look known with it. How fast the shown light goes with the light (1: as it
  is, as the first two below 0.6), at a middle grey and in the dark (0.05): ACES 1.32 and 1.62; AgX 0.85 and 1.24 at punch 0,
  0.95 and 1.43 at 1, 1.04 and 1.60 at 2.
- **The ambient light with it** (the tab's Ambient): 0.5 of the weather's by day while the exposure follows, 0.15 without ("Levels
  by hand"): what a lighter shade adds, the exposure takes back.
- **By night** (the tab's Night): its own. `--night-exposure on | off` follows the light, `--night-exposure-tuning
  <strength>,<even at>,<darkest>,<lightest>,<seconds>` (0.25,-8.5,1,0.5,2.5): the night's levels are its look, so an unlit circuit
  is even (the map has -8.6 there, the headlamps on; a forest -10.8, a car park lit by lamps -2.3; the eyes about 2 less each, the cabin with them), a lit place
  drawn up to a stop darker, nothing over half a stop brighter, and slower than by day for the lamps going by. `--night-curve off |
  soft | white | aces | agx | aces-night`, with it or without, the Tonemapping's by default. ACES's own takes all that would show
  below 16 of 255 to black, which is most of a night: at Magione from the seat 85% of the picture, 24% without. `aces-night` (the panel's No
  toe) leaves what is under a middle grey (0.18, the brightest channel) as it is, and is ACES's from 0.36 up: 24%, the lamps' white
  bent as by day. At dusk the toe goes with the day's light. Neutral's white held bends nothing by night unless the night's
  exposure brightens. Other curves not the same by day and night go each by way of none.
- **ACES's shade** (`--aces-shade <0..1>`, 1; the tab's ACES shade; by day): ACES's toe takes what is under some 5% of the display's light
  to a third of it or less, which in a wood or on a shaded hill is most of the picture. It is let up as there is dark ahead
  (`ExposureTuning::toe_let_up`): by the stops the darker half of the meter's window alone would be given (`Exposure::shade_stops`),
  none where even that is bright, whole from 0.8; and further, to three times that, where the picture itself is brightened by less
  than 0.8 stops. (By the exposure's own stops until 2026-12-23: a road into the sun has a
  bright sky ahead and is brightened little, so the toe came back over the woods beside it, backlit and at their darkest.
  The Nordschleife at 16:00, 18.8 km round, below 16 of 255 of what is outside the car: 12%, 6% since, 3% with Neutral.) Two of the curve's own
  constants raised (0.0246 to 0.149, 0.238 to 0.420), a middle grey staying. With the target at -3.3, Trento-Bondone at 9:00 from the Audi
  quattro's seat, of the picture below 16 of 255: 56% to 27% in the wood by the top (19% with Neutral), 45 to 23, 51 to 36 at the
  start, 47 to 44 where the way ahead is open sky; Magione by noon as before.
- **ACES's hue** (`--aces-hue <0..1>`, 0.8; the tab's ACES hue; by day and night): ACES (1.x; Hill's fit) bends each channel alone, its
  red leaking into the green and blue first, so a bright red goes orange. The colour goes this far back to the light's own hue: ACES's
  brightest and least channel kept, the third put between them where the light had it. A little is left, as the very
  bright looks right with it. ACES 2.0 keeps the hue by itself, but bends more gently and wants a table read a pixel.
- **Hard sun** (`--hard-sun on | off`): the day's sun 1.35 times as strong, the ambient light two thirds.

`--exposure-tuning <strength>,<even at>,<darkest>,<lightest>,<window>,<seconds>` (the panel's sliders; the log has what was chosen
there, "exposure: ..."). The log's "the light ahead" is the first met: -3 to -4 on sunlit circuits, -6 under an overcast or a
roof, -7 in a forest.

## The switches (`src/openac/light/look.h`)

`light::Look` holds the enhancements' switches. `--preset vanilla | enhanced` sets them all (Enhanced, all on, is a drive's
default; Vanilla, all off, is `Look{}`, and `tools/baseline.py` asks for it); a switch's own flag after it changes that
one alone (Custom). The launcher's `args.txt` keeps them as these
flags. In the headset, the debug panel's Light tab has the preset and each switch, live. The player's Lighting setting (docs/PAUSE.md
"Settings": Vanilla | Enhanced, Enhanced by default) sets the lighting's switches alone (linear light, CSP configs,
headlamps, steady reflections, lamps on cars, cabin bounce, the moonlit sky, the day's sun: `Look::set_lighting`), the clouds and the rain left to the weather.

| Switch | Flag | |
| --- | --- | --- |
| Linear light | `--lighting linear \| display` | Lit in linear light, as light adds up, instead of in display space as AC draws (docs/formats/assetto_corsa.md "Light"). |
| CSP configs | `--csp-configs on \| off` | A track's CSP config: its materials' glow by the time of day, and its lights (below). |
| Headlamps | `--headlamps on \| high \| off` | Each car's headlamps light what is ahead of it, with its lights on; `high`: the player's on high beam (below). Not part of a preset's identity: Enhanced with high beams is still Enhanced. |
| Clouds | `--clouds procedural \| game \| off` | Our own procedural clouds, drifting with the wind, instead of the game's pictures (docs/CLOUDS.md); `off`: none. |
| Rain | `--rain on \| off \| <intensity>[,<wetness>,<water>]` | Rain from the clouds' weather: a grey light, a wet road (docs/RAIN.md). |
| Wet surfaces | `--wet on \| off` | The track darker and glossier as it gets wet, the road mirroring what is around (docs/RAIN.md). |
| Puddles | `--puddles on \| off` | With wet surfaces: water standing where it collects on the road (its dips, its low edges, against kerbs), mirrors; its drained parts damp (docs/RAIN.md "Puddles"). |
| Falling rain | `--rain-drops on \| off` | Streaks about the eyes (docs/RAIN.md). |
| Spray | `--spray on \| off` | The haze the cars ahead throw up off a wet road (docs/RAIN.md). |
| Car glints | `--car-lamp-glints on \| off` | The lamps (headlamps, tail lamps, the track's) glint on the cars' paint, glass and chrome as their mirror shows them; the reflection map's lamps brighter than white ("Lamps on cars" below). |
| Cabin bounce | `--cabin-bounce on \| off` | The sun's light thrown back into the cars' cabins by the road about them, in linear light ("Cabins" below). |
| Exposure | `--exposure on \| off` | The eyes' exposure follows the light of the world ahead, with the player's Tonemapping ("Exposure" above). Enhanced's. |
| Tonemapping | `--tonemapping filmic \| neutral` | The player's (docs/PAUSE.md): ACES's curve, or the white held. Under Enhanced; no part of a preset. |
| Exposure by night | `--night-exposure on \| off` | The same by night, by its own aim and limits ("Exposure"). In neither preset. |
| Hard sun | `--hard-sun on \| off` | A harder sun against a deeper shade ("Exposure"). In neither preset yet. |
| Wet cars | `--car-wet on \| off` | With rain: the cars as wet as the road, their paint mirroring more and more sharply, tyres and trim darker and glossier (docs/RAIN.md "Wet cars"). |

## The Enhanced weather (`src/openac/light/made_weather.h`)

The launcher's Weather is **Vanilla** (one of the game's weathers by name, under its cloud pictures: `--weather-look
vanilla`, the look's Clouds at Game) or **Enhanced** (the default: `--weather-look enhanced`, the look's Clouds at
Procedural). The headset's debug panel's Weather is the same switch. Enhanced is made from three settings, with no
weather of the game's under it:

- **Clouds** (`--cloud-cover <0..1>`): how much of the sky is cloud. The sky's, the sun's and the ambient light's
  colours are a blend of the game's clear weather and its overcast one, the install's `3_clear` and `7_heavy_clouds`
  read where the player has them (never kept in the repository): each colour as the light it gives (rgb / 255 x
  strength x `HDR_OFF_MULT`), its strength, `HDR_OFF_MULT` and `ANGLE_GAMMA` in between by the same share, so what reads
  the strengths (the night's clearness) finds them in between. The share follows the game's own weathers: none up to a
  cover of 0.35 (`4_mid_clear`'s heaps under `3_clear`'s colours), all of it from 0.9 (`6_mid_clouds`: no sun), evenly
  between. The procedural clouds take the cover as `light::cloud_weather` has the game's weathers at theirs: heaps to
  0.35, flatter to 0.77, a sheet from 0.9, lower and twice as dense at 1; their drift the wind's aloft (below).
- **Fog** (`--fog-km <km>`, 12 to 0.5): how far one sees. The game's fog model at that visibility: `DISTANCE` the
  visibility in metres, `BLEND` from the game's weathers by its logarithm (12 km 0.6, 8 km 0.75, 2.7 km 0.85, 0.9 km
  and closer 1), so the sky whitens by min(1, 900 / `DISTANCE`) as theirs does (docs/formats/assetto_corsa.md
  "Weather"). Its colour the blend's, going to a grey of its brightest channel from 8 km to 2.7 km (the game's foggy
  weathers' fog is white). Without it, the blend's own fog (8 km under a clear sky, 12 under an overcast one).
  `--fog-km` sets a weather by name's fog too.
- **Rain** (`--rain <intensity>`, 0 to 0.7): it rains from the start (docs/RAIN.md "The state"), and while it rains
  the sky is covered as hard as it rains (`light::cover_with_rain`, `light::rain_cover`: the colours and the clouds
  at 0.85 in a drizzle, a sheet with thin places and a few gaps, 0.95 in light rain (0.3), overcast from heavy rain
  (0.5) on; the rain falling only from a sky 0.9 covered and more, so a drizzle thins where the sheet does); its haze
  adds to the fog, the thicker winning. 0: none.
- **Wind** (`--wind <km/h>[,<degrees>]`, 0 to 60 on the screens): near the ground, gusting ±25%; the cars' wings meet
  it (docs/PHYSICS.md "Wind"), the rain leans with it, and the clouds drift 2.5 times as fast aloft (docs/CLOUDS.md
  "Wind"). 14.4 km/h towards 60 degrees unless set: the clouds' drift before (`7_heavy_clouds`' 10 m/s). The game's
  weathers have none: the cars' air is still under Vanilla.
- **Storm** (`--storm <0..1>`, 0 to 100% on the screens): while it rains, lightning (a flash through the ambient light,
  the haze and the sky; a bolt within 6 km) and its thunder 3 s a km later (docs/RAIN.md "Storms"). None unless set.

The launcher's time of day and its clock's pace go with it as `--time` and `--time-speed`. `args.txt` keeps
`--weather-look`, `--cloud-cover`, `--fog-km`, `--wind`, `--storm` and `--time-speed` (`app::with_drive`); the headset's drive menu's
weather list picks a weather by name instead.

### The sun's place (`light::SkyPath`, `light::sun_place`)

Under the Enhanced weather the sun is placed as Custom Shaders Patch places it, not on AC's path (16 degrees an hour
along `data/lighting.ini`'s pitch and heading). Measured 2026-12-15 in AC with CSP (tools/ac-sweep.py --csp: a Lua app
of ours writes `ac.getSim().lightDirection`, the time, the track's place, `ac.getRealTrackHeadingAngle()` and the time
zone, CSP's Lua SDK for apps) at madrid_2026, imola (10:00, 15:00), magione, ks_laguna_seca and SRP's heiwajima_pa_s:

- The sky's sun at the track's latitude and longitude, its seasons held at the equinox (`equinoxSunTrajectory`: "as if
  current date is 20th of March", seasons off): declination -0.05 degrees, the sun's time the clock's + 4 minutes a
  degree of longitude - the time zone's offset - 10.5 minutes. Fitted to all six within 0.2 degrees (four within 0.06).
- The time zone's offset on 20 March, not today's: ks_laguna_seca (America/Los_Angeles) reports UTC-8 in December, but
  its sun fits only at UTC-7 (summer time from mid March). From the tz database (`tools/make-time-zones.py`, every IANA
  zone; a name not in it: the longitude's hour, our choice).
- The place: a mod's from CSP's configs project, `config/data_track_params.ini` (SRP's exactly); Kunos's from CSP's own
  database, a kilometre or two from that file's and turned 0.8 to 2.4 degrees (that file says 0): we take the file's,
  the sun within a degree. A track in neither (madrid_2026): latitude and longitude 0 at UTC (CSP's: the sun overhead at
  noon, up at 6:10). The track's geotags (`ui_track.json`) are not read: madrid's put right changed nothing.
- North: the compass reads atan2(x, -z) + the heading; the heading the file's `HEADING_ANGLE`, else the layout's
  `lighting.ini` `SUN_HEADING_ANGLE` (SRP: 24, CSP's reading 24; madrid without one: 0).
- The moon opposite the sun; the stars turn about the celestial pole with the sun's hour.

## CSP configs (`src/openac/light/csp_track.h`)

Content-driven: a track with `extension/ext_config.ini` (docs/formats/csp.md). Its config is read with the track
whether the switch is on or not (its conditions, its material adjustments), and each mesh its adjustments name is
marked as it loads, streamed cells too. With the switch on, each frame its conditions follow the sun and the clock,
and the marked meshes' emission is their adjustment's (render::Lighting::glow_adjust); with it off, nothing is
passed and the picture is the vanilla one.

Its lights (`[LIGHT_...]`, `[LIGHT_SERIES_...]`) are lights besides the sun (below): those at a place given, read
with the config, and those of the meshes a light series names, found as each model or cell of the pack loads (its
vertices' groups; docs/formats/csp.md "Lights"), so on a streamed track they come and go with their cells. Each frame
those near enough shine by their condition, faded with the distance as their config says.

A config's emission can be far past what the display shows (SRP's street lamp heads: 178): its brightest channel is
held to 1 and the others kept in proportion, so it keeps its hue.

On SRP (36 adjustments, 17 conditions) its street lamps, signals and signs and its buildings' windows come on as
the sun sets (`SUN_SMOOTH`: 2 degrees above the horizon, eased over a second or two), its tunnel lights stay on, and
its warning lamps blink.

## Dynamic lights (`src/openac/render/lights.h`)

Lights besides the sun: point, spot and line lights, without shadows. Each reaches a range, fading to it, and a spot
fades to its cone's edge (the wiki's meanings, docs/formats/csp.md "Lights"). Their light is added as the sun's is:
its colour times the surface's and its diffuse weight, and Blinn-Phong highlights at the material's gloss times
the light's specular weight. They are added in display space, as the rest of AC's picture is. Having no shadows, they would light a cabin through its roof: on a
model whose vertices know the sky they see (a car's, `render/sky_visibility.h`), a light counts as far as its direction
falls within that cone of sky (as the reflections do), and 15% of it besides, for what the cabin throws back.

**The grid.** The forward shader weighs, per pixel, only the lights of its tile: a grid of 64 x 64 tiles of 16 m
over the world's x and z, centred on the eyes, rebuilt each frame on the CPU (`render::build_light_grid`). Each tile
lists the lights that reach it, at most 16 (the brightest at its middle). Being in the world rather than on the
screen, it serves a headset's two eyes, the mirrors and the reflection map alike, and its build costs nothing per
view. Lights fade out from 384 to 486 m from the eyes, before the grid's edge. The lights and the tiles go to the
GPU as two storage buffers each frame (`ForwardRenderer::upload_lights`).

**What a tile lists** (`render::LightTiles`). A pixel pays for each light of its tile, so a tile lists a light only
where it gives at least 0.02 (about 1 of 255 on a white surface): the most it gives anywhere over the tile, its
falloff, cone and flat top tried at the tile's points nearest the light and its beam, from the light's floor up to
its range; a spot's also at 5 x 5 points over the tile and at its beam's middle 1.5, 3 and 6 m out, each where the
beam's middle passes over it. (Tried only at the first, a car's beam crossing a tile's corner, or reaching the road
just ahead in the tile it stands in, was missed in some tiles as the car moved: on the Quest the road near the car
flickered along tile edges. Over 256 places and headings, each tile's road tried at 33 x 33 points, none is missed.) A lamp's floor is the ground under it, cast once on the track's physical meshes and kept by where it
stands (`Drive::look_from`; cast again each second within 200 m of the eyes until found, as a streamed track's
ground is there only near the cars); a car's headlamp's is 6 m under it. The most a light gives each tile is worked
out once and kept while the light is given each frame (its colour may change). SRP's street lamps (35 m, a 140
degree cone down from about 8 m up) so light the tiles about their pole instead of every tile within 35 m. A tile
keeps the 16 that light the most of it (their average light over its ground; `--lights-per-tile`), the player's
own headlamps first: a light left out of a tile ends at its edge.

**Shared by four pixels.** The GPU shades pixels in blocks of 2 x 2, and a pixel can read its neighbours' values
through the fine derivatives. So each pixel of a block lights itself, by its own normal, with every fourth light of
its tile, and the four add up what they found: a pixel pays for a quarter of the tile's lights, their detail (the
lamps' glints in a road's grain, a thin rail's edge) blurred over 2 x 2 pixels. Against each pixel taking every
light: 0.3 of 255 on average at SRP's parking area, 28 at most on those glints. A block over two tiles takes all
of its own tile's lights alike, so tile edges show no seam; so does the cut-out shader (trees, fences), which
discards pixels before the lights are added. (A first try shared the lights' colours and one direction weighted by
their brightness, each pixel lighting its normal by it: further off, 1 of 255 on average, and the Quest 3's driver
would not build its pipelines.)

On the Quest a tile first kept only 6, which drew seams where a full tile left out a street lamp's light the next
tile kept; with the lights shared it keeps 16 again.

**A light's record** is 48 bytes: its middle and reach as floats, which the shader reads first and passes over a
light out of reach on, then the rest as halves and bytes (`LightGrid::data`).

**Cost.** At SRP's Heiwajima parking area by night (about 220 lights near): 6.6 ms on the GPU a frame without them,
7.3 with them (the desktop VR build, an RTX 3060 Ti, under Monado's simulated headset). On the Quest 3 (eyes at the
dynamic resolution's floor, 0.75), before the lists were cut to what each tile is lit by: about 17 ms without them,
22-23 with 4-5 lights a tile about the eyes, 29-37 with 10-12; about 1.2 ms a light a tile. Cutting the lists took
that spot from 11.1 lights a tile about the eyes to 5.8 (4.5 with the Quest's 6 at most). To measure them in the
headset: the Light page's "Lights" (the most a tile keeps, 0: none drawn, all else alike); the headset's log gives
the GPU's time and the lights each 5 seconds, with the setting.

**Lights at low resolution** (`light_low.frag`, `--lights-low on|off`, the Light page's "Lights at low resolution";
on by default). With space warp or TAA, a motion pass draws each eye's depth at a fifth of its size or so (420 x 440
on the Quest 3) before the eyes. In a headset that pass now runs first, and a pass over its texels adds up each
texel's tile's lights at the surface its depth gives, and works out there, once a texel, how much of them comes
from one direction (as far as their directions agree and they are concentrated) and how much whatever way a surface
faces: their colour and specular weight in one target, that direction and the rest in another, each times the
lights' brightness there, so that filtered between texels each counts by its light. The eyes then take them from
the texels about each pixel: a dot product, a maximum and one division by the brightness. (Worked out at each of
the eyes' pixels instead, the same light cost about 25 more operations a pixel.) Where all four texels are at the pixel's depth (within the depth's change across a texel, and 2%), or
the mesh is blended (glass, which takes what is behind it), they are filtered. (The pass writes its depth into a
texture of its own, one half float a texel, already decoded; the eyes read it in one gather alongside the filtered
lights rather than before them, the GPU's wait on it then shared: 0.4 ms on the Quest 3.) Otherwise the pixel takes the one
nearest in depth. Each pixel lights its own normal by their one direction as far as the lights agree on it, and by
half the rest (light from all round). A pixel with no texel within a quarter of its depth (a pole or a fence
thinner than the pass's texels, the road just past the hood's outline, whose four texels are the hood's, the road far
ahead where each texel spans a long stretch of it; about 1% of the pixels) takes the nearest in depth of its four
all the same. Until 2026-12-20 it searched the sixteen texels beside those four for one nearer its depth (four more
gathers of their depth, in that rare branch), and took none where even those were not within a quarter of its depth and
it was behind its four (seen past what the pass drew): before that search, a band of the road along the hood's outline
took no light and crawled as the head moved, and a fence against something far behind it took the light of what was
behind it. The search cost every pixel of the form 1.3 ms of the Quest 3's eyes at Barcelona (a register: "Their cost
in the eyes, part by part") for those few, the moiré seen in the headset that it was made against stayed after it, and since then the lights on the
ground light the road past the hood. It is kept for comparisons in the whole form (`--low-forms whole`, below). Two things keep thin things in the pass's texels: a texel where nothing is drawn (the
sky) takes the depth of the nearest thing drawn in the eight beside it, and the motion pass tests an alpha-tested or
blended mesh's alpha at the eyes' detail (its mip level biased by their size over its own), not its own, which
blurred a chain-link fence's wires into its holes so that no texel held the fence (it was drawn black against the
sky in blocks of texels). At SRP's Shibaura parking area by night (desktop VR, against each pixel adding up its own),
the pixels that took no light are 4 to 13 of 255 off where they were 21 to 87. The eyes' shader then has no code to add up a tile's lights at all, and that is what made the lights
cost: a shader is given the registers its longest path needs, so the GPU keeps fewer pixels running at once to hide
its waits on pictures, even where that path never runs. On the Quest 3 at eyes 1.25 by night at SRP's Tatsumi
parking area, the frame on the GPU 35.3 -> 28.6 ms (the eyes 22.0 -> 16.2); against each such pixel adding up its
tile's, 0.9% of the pixels differ by more than 8 of 255, in the band of road far ahead (desktop VR, the same place).
A frame without lights (no lamps, the switches off, the day) draws with a third form that has no lights' code: by
night with the lights off the frame 26.15 -> 22.7 ms (the eyes 16.1 -> 12.7); the picture the same. The mirrors, the
reflection map and a view without the pass still add up their tiles' lights; in the headset a mirror's pixel takes at most the first 4 of its
tile's (the brightest; `--mirror-lights`, 0: all), which on the Quest 3 cut its shading by a tenth.

Against each pixel adding up its own: 2.0 of 255 on average at SRP's Tatsumi parking area by night (desktop VR,
eyes at 4x), the most at the edges of thin things and at the lamps' glints, the paint's highlights softer. On the
Quest 3 at a lit street beside it (`--place 5752.7,27,-4586.7,111`, eyes 1890 x 1980 fixed, 4.2 lights a tile about
the eyes): the eyes 15.9 ms without lights, 25.7 adding them up, 20.8 taken at low resolution, plus 0.4 ms for the
pass. The Quest 3's driver makes no pipeline of a shader whose light loop calls a function with `out` parameters,
so the loop is written out in both shaders.

**Their cost in the eyes, part by part** (2026-12-13). On the Quest 3 at 599 MHz: Barcelona by night (21:30), from the
back of a grid of 24 cars, with the user's settings (headlamps, CSP configs, the lights on the ground, TAA, MSAA 2) and
the eyes fixed at 1.25. The figures are `--gpu-parts`' eyes, median ms, each form measured against the same build's
LIGHTS_LOW, in turn and again after. The eyes took 28.2 ms with the lights at low resolution and 21.2 with no lights'
code at all; with 311 lights (the track's lamps and the headlamps) or 29 (the headlamps alone) the cost was the same, so
it is the code, not the lights. Each part was compiled out in turn:

| part left out | eyes saved, ms | registers |
|---|---|---|
| the search of the sixteen texels (few pixels take it) | 1.3 | 12 -> 11 |
| the lights on the ground's look-up | 1.8 | 12 |
| both | 2.5 | 10 |
| and the depths' gather and the nearest texel | 4.1 | 10 |
| and the two filtered reads | 5.6 | 9 |
| and the arithmetic that lights the normal: no lights' code | 7.1 | 9 |

The registers are the driver's own count, in full-precision registers a pixel (`tools/shader-stats.py`, docs/PLAN.md
"The eyes' registers, by the driver").
The per-pixel tile loop took 16. Registers mostly follow the time, but not alone: the arithmetic adds none and still
costs 1.45 ms.

Since then the eyes' LIGHTS_LOW form waits on its pictures once less and holds fewer values (forward.frag
`add_lights`):

- **One wait, then one read.** The four depths and the ground's heights are gathered together. Then the pixel makes one
  read of the light, from wherever it takes it: the ground's maps, the four filtered, or the nearest texel. Before, a
  pixel at an outline read the four filtered with the depths, threw them away and read the nearest, a wait more; and
  every pixel the ground's maps reach waited on its heights before its depths.
- **Values worked out where they are used.** The depth's slack (for opaque meshes; the cut-out ones work it out before
  they discard) and the cover's direction are worked out where they are used. The test of being behind the four comes
  before the search.

Registers went 12 -> 11 (the cut-out form 13 -> 12). The eyes went 28.25 -> 27.3 ms (the two builds in turn, A/B/A/B/A);
the frame's parts 39.4 -> 37.6. The picture is the same to the bit: desktop VR by night at Barcelona's grid, Magione's
straight and SRP's Tatsumi street, and the baseline.

Tried and not kept, each measured as above:

| change | eyes ms | registers |
|---|---|---|
| the lights worked out first in the shader, before the material's pictures | +2.8 | 13 |
| every light picture read at once, the ground's and the low resolution's | +3.0 | 13 |
| the form's check that it takes the lights at low resolution, kept as before (it never runs otherwise) | +0.3 | 11 |
| the depths read as half floats | 0 | 12 |
| the search as a loop, or one gather at a time | 0 to +0.3 | 11 to 12 |
| the ground's level picked by constants rather than by an index | 0 | 11 |
| the fog's distance worked out before the lights | 0 | 11 |
| 10 registers (the search's gathers chained one after another, one read for the nearest and the filtered alike) | 0 | 10 |

The occupancy's steps are not one a register. What is left is the work itself: two gathers and two filtered reads a
pixel, and the arithmetic. The lights on the ground's look-up still costs 1.2 ms of the eyes in the new form (its maps
have no smaller levels, so far down the road a pixel's reads land texels apart).

**The lean forms** (2026-12-20, `--low-forms lean|whole`, the debug panel's Light › Lean). Each mesh is drawn in a form
with only what it uses (forward.frag LOW_GROUND, LOW_SEARCH; ForwardRenderer::set_low_forms):

- **The lights on the ground's look-up only on the ground.** A mesh takes the form with it where most of a few vertices
  spread over it lie on the track's physical ground or face up (`MeshSurface::ground_lit`, at loading, whatever its
  draw distances; a streamed piece's by facing up alone). The rest (walls, buildings, poles, trees) take the form
  without it, and their pixels the lights at low resolution. The meshes on the ground are drawn after the rest of their
  kind: one change of pipeline a kind. The cars' form never had it (they do not look).
- **No search** (above): the nearest of the four in every form but LowTop's, which keeps both.

The whole form (`--low-forms whole`) is the one before, for every mesh. By night in the simulated headset (desktop VR,
eyes 1680, the frame at 50), against it: at SRP's Shibaura parking area (whole and streamed alike) and Tatsumi's
street, Barcelona's grid and the Nordschleife with headlamps, a pixel in 2,000 to 6,000 off by over 24 of 255,
0.05 to 0.2% of them by over 8. What changed: the foot of a barrier and of a pole far down Barcelona's
straight lost a little of a lamp's glow (the ground's maps lit their lowest quarter metre, the lights at low
resolution there each span metres), and a few pixels at thin things far off (SRP's ceiling lamps). The road past the
hood the same. On the desktop's GPU the eyes 0.8% less at both Barcelona and Shibaura (6.20 -> 6.15 ms, 5.83 -> 5.78,
three runs of each in turn); its occupancy is not held by registers as the Quest's is. The Quest 3's time to be
measured.

Held steady (`light_low_steady.frag`, `--lights-low-share <0.01..1>`, 0.15; 1: as before, each frame's alone at the
texels' middles). In the headset the far road's lamp pools and the cones far down a wall crawled as the head moved,
a moiré the per-pixel lights hardly show: each texel there spans metres, a pool's edge is squeezed into a texel's
height, and the light at the texel's middle falls in the pool or out of it as the head moves by a fraction of a texel
(four lossless frames in a row on the Quest 3, the head held still: the far cones' width changed frame to frame; each
frame alone looked clean, which is why single captures never showed it). So each frame adds the lights up at another
point of each texel (the next of eight spread over it, Halton's 2 and 3; its depth there from the plane its
neighbours' make, the middle's at an outline), and a second pass blends that into what the texels held the last
frame where the same surface was then (the last frame's views kept; its four texels about that point, those of the
same surface by depth, within the depth's change across a texel and 2%, weighted as bilinear filtering would), this
frame's share 0.15. What the last frame held is kept within what this frame's texels of the same surface about it
hold, so that a light that moves leaves no trail; a moving item (its motion's depth negative), a surface not seen the
last frame, or the first frame takes this frame's alone. Without the same-surface test, light bled across the car's
outlines (a lit band along a building's foot above the windscreen's frame). Tried before and not enough: adding each
texel's lights up at several points over the stretch of surface it spans (no change at 1.5 m apart; a little at
0.3 m, for more GPU time), and widening each light's edges by that stretch (helped the wall, not the road). On the
Quest 3 at the wall by SRP's Shibaura parking area (`--place 2444.0,-2.2,-7857.2,-10`): the crawl much less, no
trails seen; what is left is at speed, where few frames see the same surface.

**Thin parts** (`ac::thin_listed`, `ac::thin_parts_last`, `ForwardRenderer::set_motion_thin_apart`). At Daikoku's bridge
(Tsurumi Tsubasa, SRP) by night, the stays crossing the floodlit towers took the motion pass's texels: a stay under a
texel wide still holds each texel it crosses, so the towers' pixels found few texels of their own and took light from
one or two over, in blocks that moved as the stays crossed the texels (seen on the Quest 3; on the PC with TAA).
Workaround, for a list of meshes by name (one so far: `bayshore_chunk2_geo_daikoku_baybridge01_`, which holds the
deck's girders and the stays together):

- **At load** (`kn5_model`): a listed mesh's thin parts' triangles move to the end of its indices
  (`MeshSurface::thin_tail`). A part is its triangles joined by their corners' places; thin: under 0.75 m of spread
  across, at least 8 times that and 5 m along, leaning 10 to 70 degrees (the stays: 0.51 m across, 20 to 70 m along,
  half up; not the girders). A rule over every mesh was tried first: telling stays from posts, lamps' arms, rails and
  walls took a limit for each, fitted to this bridge.
- **The motion pass**, only with the lights at low resolution: those tails drawn after the rest, the depth tested but
  not written and the target's w (the depth the lights are added up at) left to what is behind; their motion still
  written for temporal antialiasing and space warp. The towers keep their texels.
- **The eyes**: a pixel nearer than all four of its texels by more than 5% of its distance takes none of their light
  (a stay over the lit tower, which otherwise took the tower's light and glowed across it).

At the bridge's top by night (desktop VR, eyes 1920 x 1080 a side, TAA on), the towers as each pixel adding up its own
lights shows them; what is left is where the stays meet the deck beside the street lamps, whose heads' texels they take.

**The car's own lights held as they move with it** (`--lights-low-car on|off`, on). Held steady in the world, the
player's headlamps' light lagged behind the car: their beam moves with it, and each texel kept the light where its
surface was lit the frames before, so far down the road while driving the beam's far edge smeared ahead into blobs
a texel high. That was further from each pixel adding up its own than each frame's light alone. Now the light pass
also writes, beside the depth, the share of each texel's light that is the player's own (the lights marked `kept`,
flagged in the light's record), and the blend takes that share from where the same point about the car was the last
frame (the car's placement each frame, `set_lights_low_car`), the rest from where the surface was in the world.

**Held at a finer grid** (`light_low_fine.frag`, `--lights-low-fine <x>x<y>`, an experiment; 1x1, off, by default).
Each frame's light is still added up once a texel of the motion's, at the next of the eight points, but blended into
a grid x by y times as fine: each fine texel takes the points that land near it (a Gaussian half a fine texel wide,
those of its surface among the four coarse texels about it), so that over the frames it holds the light over its own
stretch, not its coarse texel's. 1x2 doubles the rows, along which the receding road stretches. The eyes read the
fine grid with the same code.

Measured at Magione's longest straight by night (`--place -25.5,5.3,-382.6,14.2`, 21:30, the Abarth's headlamps the
only light, desktop VR, eyes 1920 x 1080, motion 384 x 216, temporal antialiasing alone). The figure is the mean
difference from each pixel adding up its own, out of 255, over six frames in a row:

| case | far road, driving | guardrail and grass, driving | far road, parked |
|---|---|---|---|
| held in the world (before) | 2.44 | 2.95 | 1.21 |
| each frame's alone (`--lights-low-share 1`) | 1.10 | 1.40 | |
| the car's own held with the car | 1.28 | 1.69 | 1.21 |
| that and 1x2 | 0.92 | 1.35 | 0.95 |
| that and 2x2 | 0.84 | 1.64 | |

The Quest 3 at the same place, parked, eyes fixed at 1.25 (GPU ms, median):

| case | the lights' passes | eyes | frame |
|---|---|---|---|
| held in the world | 0.54 | 19.31 | 29.2 |
| the car's own with the car | 0.54 | 19.3 | 29.3 |
| that and 1x2 | 1.05 | 19.4 | 29.4 to 29.9 |
| that and 2x2 | 2.08 | 19.65 | 30.4 |

What is left on the grass verge and the guardrail is the eyes taking the nearest texel in depth where the four about a
pixel are not all of its surface (bumpy ground at a grazing angle): hard steps a texel wide.

**The lights on the ground** (`--ground-lights <levels>[,<size>[,<half side>]]`, 5,512,32 by default; 0: none; the
debug panel's "Ground lights", and "Show" for `--ground-show`). The lights at low resolution are added up at the motion's texels, which far down the road at a
grazing angle each span metres of it: however they are held steady, the light there takes a texel's steps, and they
move as the view does. These are maps over the world's x and z about the eyes instead, their texels fixed in the
world: a layer a level, level 0 `half side` x 2 metres across (12.5 cm a texel at 32 and 512), each next twice the
last, up to 512 m each way at five.

- **Heights.** Each level's still, opaque meshes drawn straight down through the motion pass (its depth in w, the
  height 100 m below to 100 m above the eyes), again only when the eyes move onto the next eighth of its side (the
  levels' texels fall on the same places), or the track's items change within it. Trees' tops and cars are left out,
  so the ground under them is drawn.
- **Light.** `light_low.frag` (GROUND) adds the lights up at each level's texels each frame, from those heights.
  Moving lights (headlamps) need nothing held. A texel whose tile lists no light is done at once.
- **The eyes.** A pixel takes the finest level that reaches it on every side (`log2` of its distance along x or z),
  and its lights there where all four of that level's texels about it are within 0.25 m (and 2 mm a metre of the
  level's side) of its height. Otherwise it takes the lights at low resolution as before. That covers walls, a
  wall's foot between its top and the ground, under a bridge, and cars, which do not look (`emissive.w`); in the lean forms
  only the meshes on the ground look ("The lean forms").
  `--ground-show` tints the pixels that take them by level (green, blue, red, yellow).

At Magione's straight, measured as above (the mean difference from each pixel adding up its own, of 255, over six
frames; and how much that difference changes from one frame to the next, the instability beyond the per-pixel
picture's own):

| case | far road, driving | its change a frame | mid road, driving | its change a frame | far road, parked |
|---|---|---|---|---|---|
| held in the world (before) | 2.44 | 0.95 | 1.01 | 0.51 | 1.21 |
| the car's own held with the car | 1.28 | 0.83 | 0.35 | 0.32 | 1.21 |
| that and 1x2 | 0.92 | 0.65 | 0.33 | 0.29 | 0.95 |
| the lights on the ground (5, 512, 32) | 0.40 | 0.33 | 0.13 | 0.19 | 0.65 |

On the Quest 3 (eyes fixed at 1.25, parked): the light passes 0.55 -> 1.02 ms, the eyes +0.3 ms (+0.8 before cars were
left out of the look-up; +0.9 with every pixel looking and none taking them), about 0.8 ms in all. Driving down the
straight at full throttle, as many late frames as without; the light passes' tenth over 1.6 -> 2.2 ms (the levels'
heights drawn again). 4 levels: 0.94 ms; 256 texels a side: 0.73 ms.

Measured against each pixel adding up its own (`--lights-low off`). The setup was desktop VR at SRP's Shibaura wall by
night: `--place 2444.0,-2.2,-7857.2,-10` (−18 to drive down the lane), 22:00, enhanced, temporal antialiasing with the
car's (`--taa-car`, blend 0.3, clamp 1.25), MSAA 2, eyes 1920 x 1080, motion 384 x 216. Each case is 16 frames in a
row (60 to 75, deterministic), on the pixels the lights reach. Two measures:

- **Flicker**: frame to frame, after shifting the last frame onto this one (phase correlation on the per-pixel
  frames), the change beyond what the per-pixel picture changes.
- **Pops**: the pixels whose change exceeds it by more than 6 of 255.

| case | head | excess change | pops |
|---|---|---|---|
| still | still | −0.02 | 0.23% |
| slow turn | 0.03°/frame | 0.01 | 1.21% |
| turn | 0.3°/frame | −0.03 | 1.70% |
| driving | full throttle, head still | 0.06 | 2.58% |

So the low path flickers no more than the per-pixel one, even at speed. Its difference is in space, not time: the
mean difference from the per-pixel picture on the lit pixels, and the share more than 8 of 255 off, split into the
car (its moving items' pixels, from the seat with the head still) and the world beyond it. Before the two changes
below: still 10.5 (39.7%), the car 16.6, the world 1.63 (4.3%); driving 8.3 (33.1%), the car 11.2, the world 1.88
(4.5%). It came from three things:

- **The cabin**: by night it took more light at low resolution under the roof (the one direction its texels keep).
- **The lamp pools and the cones down the wall**: softened from the per-pixel picture's sharp V into blobs.
- **The cabin's outlines**: vents, console, wheel spokes and the windscreen's frame. The pops are there: the
  outline's pixels, read filtered, take light from the texels of either side.

The per-pixel picture is the goal for the world, not for the car. A car's cabin adding its lights up at each pixel is
darker, with bright threads and patches where the edges of its geometry catch a light (a mod's Miata looked awful so);
at low resolution it is lit evenly, which is wanted. So the car's numbers are only a guide, and the car is judged by
its pictures.

Kept:

- **Under cover, the all-round part dimmed by how open the sky is** (forward.frag). A texel's light is one direction's
  part and an all-round part. The all-round part used to be tested, like the direction's, against the cone of open
  sky about the bent normal, with the lights' averaged direction, which under a roof points anywhere. It now takes
  `mix(kLightBounce, 1, open_sky)`: a pixel under cover takes about the bounce of it. The car's difference 16.6 ->
  13.6 still, 11.2 -> 9.2 driving; the world unchanged. Stock cars' cabins at SRP's Tatsumi parking area by night
  (the lower half of the left eye, linear mean): the AE86 4% darker, the M3 1% brighter, the 911 GT3 R 6% darker, the
  R34 the same; the Miata's car pixels at the Shibaura wall 7% brighter (their wheel and dash lit where the cone test
  left them dark). Per-pixel, against before: 10, 32, 19, 5% darker, the Miata 26%.
- **The top light** (an experiment, `--lights-low-top <0..1>`, e.g. 0.3; 0, none, by default). Each texel of the world leaves out its brightest light
  where it gives at least that share of the texel's light, and writes its index (plus one) beside its depth, with a
  mark (a hash of where the light is, as the lights' indices change as lights come and go). The pixel adds that one
  light up itself, exactly (as `LIGHT_BODY`, no loop, half floats past its distance), weighted by the shares of its four texels that left it out; the
  rest it reads at low resolution as before. So the pools' and cones' edges are each pixel's own. The steady pass puts
  the light back (writes the texel's whole light, no light left out; `light_low_steady_top.frag`) where a texel beside it on the same surface
  (four sides and four corners, a quarter of the depth) left out another, so a pixel's four texels leave out at most
  one light. History blends only texels that left out the same light (the same mark), and the clamp the same. A texel
  keeps the light it left out the last frame while that gives at least half of the brightest, or the choice flips
  where two lamps' pools meet. For the eyes the steady pass writes the depth and the light, both as floats, so that
  the depths are gathered as without it and the lights by a second gather at the corner between the four texels, so
  that its texels are the ones whose shares it weighs (without that, rows of single pixels along the wall where
  texels' rows round apart). Moving items leave out none (see below). It has passes and eyes' shaders of its own
  (light_low.frag `TOP`, forward.frag `LOW_TOP`, `LowTopLights`); with 0, all is as before it.

- **Moving items' texels added up at their middles**: they have no history to blend the jittered points into, so the
  point moving over the texel each frame only shimmered.

| case | head | before | cover | cover + top light 0.01 | world before | world after (0.3) |
|---|---|---|---|---|---|---|
| still | still | 10.51 (39.7%) | 8.72 (32.9%) | 8.47 (32.1%) | 1.63 (4.32%) | 1.01 (1.92%) |
| slow turn | 0.03°/frame | 9.85 (37.6%) | | 7.93 (30.4%) | | |
| turn | 0.3°/frame | 7.69 (29.0%) | 6.69 (26.0%) | 5.91 (22.7%) | | |
| rise | 2 mm/frame | 8.88 (32.7%) | | 7.19 (25.1%) | | |
| head down the lane | 0.6 m/frame | 2.81 (5.0%) | | 2.13 (1.8%) | | |
| driving | full throttle | 8.26 (33.1%) | 6.87 (26.3%) | 6.77 (25.9%) | 1.88 (4.52%) | 1.48 (3.18%) |

The share 0.3 measured the same as 0.01 to the second figure (still 8.46, driving 6.76) and leaves out fewer. Flicker
the same: still excess 0.01, pops 0.26%; the turns 0.07 and 0.06, 1.22% and 1.70%; driving −0.17, 1.55% (2.27%
before).

Its cost. Its first form had the eyes read the depth from the key in every case (a gather of unsigned words and four
half floats unpacked, the shares worked out), the light by `LIGHT_BODY` in a loop of one. On the Quest 3 (SRP's
Tatsumi street at 20:45, eyes 1.25, 640 MHz, `--gpu-parts` median ms) the eyes 16.70 -> 18.66 with 0 and 21.5 with
0.3, the frame 24.0 -> 25.1 and 28.9: the eyes are short of registers, and what any pixel might need costs them all.
So now with 0 the passes and the eyes' shader are those from before it, with the cover fix alone (1589 -> 1593 SPIR-V
instructions in the eyes' functions; on the desktop the eyes 7.64 -> 7.70 and 7.84 -> 7.85 ms, two runs, RTX 3060 Ti,
desktop VR at the Shibaura wall, eyes 1920 x 1080). The top light's own eyes' shader 1789 (the first form 1881): a
gather and a fetch more, three storage loads, the light in half floats once its distance is known. Its lights'
passes on the desktop 0.25 -> 0.37 ms (two more targets, the steady pass reading them). On the Quest 3 (the same
street, A/B/A): with 0 the frame 24.1 ms as before it (the eyes 16.68 against 16.61 and 16.65): the cover fix costs
nothing. With 0.3 the frame 28.4 to 28.5 and the eyes 21.0 (frames missed): 4.4 ms, the leaner form saving 0.4 of the
first's 4.8. One light's code in the eyes' shader, even behind a branch few pixels take, costs them as much as a
quarter of their time: off (0), kept to try. (The lights' passes measured 0.67 to 1.93 ms from one 5 seconds to the
next in either build, the frame the same: how `--gpu-parts` splits the frame, not a saving.)

Tried and dropped:

- **The top light on moving items too**: the car's difference 13.6 -> 9.4, but the cabin swung frame to frame
  (driving: excess 1.5, pops 8.9%) and was over-lit: the rest's all-round part under cover, from the texel, is about
  2.7 times what the left-out light shows it should be, and a moving item's texels have no history to hold the choice.
- **The car's pixels from each draw's own list** (`--lights-car <n>`, an experiment, 0 by default): moving items drawn
  with `DRAW_LIGHTS` (up to n lights a draw, as `--lights-draw`), the world at low resolution. The car's difference
  16.6 -> 0.8 at 8 lights, 1.8 at 4; that is, the per-pixel picture, not the goal for the car. Kept to try on the
  Quest 3, off.
- **The outline's pixels read between the pair of same-surface texels** (of the four) with the most weight, rather
  than the one nearest in depth. It used the same reads: pops 1.21% -> 1.205%, the error 9.85 -> 9.84.
- **History for the car's own surfaces** through how the seat moved since the last frame. Before, they took this
  frame's alone, being moving items. Driving: pops 2.58% -> 2.57%.
- **Each texel's lights added up at 2 x 2 points** (`jitter` spread over each quarter of the texel), the lights'
  pass four times over. The pops and the error the same to the third figure, as with the several points tried
  before.

Their detail (`--lights-scale <1..4>`, the Light page's "Detail" under "Lights at low resolution": x1, x1.5, x2, x3;
1 by default, written to args.txt only when another). At x1 they are added up at the motion's own texels: space
warp's, whose size the headset's runtime gives (about a fifth of the eyes a side), or temporal antialiasing's own (a
fifth). Above, the motion pass itself is drawn that many times larger a side, into the renderer's own target, and the
lights are added up and held steady at its texels: the lamp pools' and cones' edges that many times sharper, and the
eyes' tests of depth against texels that much closer. Space warp's targets stay the runtime's size: the steady edges'
pass, which already carries the renderer's motion into them, takes for each of their texels the motion's texel under
its middle (`MotionEdges::out_w`; its margin and its limit counted in the motion's texels, `per` times theirs).
Temporal antialiasing reads the motion by where each pixel is, at any size. Its cost: the motion pass's texels and the
lights' pass, both times the scale squared. On the desktop (desktop VR at SRP's Shibaura parking area at 22:00,
`--place 2444.0,-2.2,-7857.2,-10`, eyes 1920 x 1080 a side with temporal antialiasing, its motion 384 x 216;
`--gpu-parts`, median ms, the motion and the lights): x1 0.94 + 0.27; x1.5 1.16 + 0.57; x2 1.32 + 0.86; x3 2.06 +
2.05; over x1, 0.52, 0.97 and 2.90 ms. At x2 the cones far down the wall stand apart where x1 blurs them into one band;
near ones look alike.

Before, any scale but 1 drew a depth pass of the lights' own at that size (`ForwardRenderer::begin_lights_depth`:
draw_motion again, after the motion's; kept as `--lights-own-depth`, an experiment for comparisons): the scene's
geometry once more, about the motion pass's 0.93 ms on the desktop (x1.5 0.93 + 1.68, x2 0.92 + 2.26, x3 0.93 +
4.10: each 0.9 ms more than drawing the motion larger), and on the Quest 3 the motion pass's 2.6 to 4.5 ms. The same
picture: x2 either way at the place above, 0.007 of 255 apart on average, 0.003% of the pixels more than 8 off. x0.5
and x0.75 are gone: the motion drawn smaller would have coarsened space warp's, and a pass of their own cost more
than x1. ✔ On the Quest 3 (space warp's path: the steady edges' pass reading the larger motion), at the Tatsumi street
at 20:45, linear, CSP configs and headlamps on, the GPU's parts at 640 MHz: x1 23.8 ms in all (motion 2.46, lights 1.91),
x1.5 25.8 (3.62, 2.61), x2 28.5 (7.35, 2.32): x1.5 costs 2 ms, x2 is past 36 fps's 27.8. With their own pass
(`--lights-own-depth`) the GPU ran at 492 to 599 MHz in all four runs of two batches (the larger motion at 640 in
all), and its frame took 28.0 to 31.2 ms: the larger motion is kept.

**Lights by the draw** (an experiment, `--lights-draw <1..16>`; 0, off, by default). Whether each pixel adding up its
lights itself costs less when the lights come as uniforms, the same for the whole draw, rather than from its tile's
list in storage buffers (which the Quest 3's GPU reads through its texture pipe, already busy in the eyes, and whose
data and loop take registers per pixel). Each mesh drawn into the eyes is given up to n lights as uniforms: those in
the grid's tiles under its sphere that reach it, the nearest the eyes first (`ForwardRenderer::push_draw_lights`),
and its pixels take each of them, no tiles, no 2 x 2 sharing (forward.frag `DRAW_LIGHTS`; the light's own work is the
same code as the tile loop's, `LIGHT_BODY`). The mirrors and the reflection map keep their tiles. At the Tatsumi
parking area by night (desktop, 1600 x 900), against the tiles' picture: 16 lights a draw 1.0 of 255 on average, 1.9%
of the pixels more than 8 off; 8 lights 3.1, 8.8% (lamps under the overpass left out of its big meshes' lists).
On the Quest 3 (the street by SRP's Tatsumi parking area at 20:45, `--place 5752.7,27,-4586.7,111`, eyes fixed at
1.25, no traffic; the GPU's time a frame, at 640 MHz unless said): the lights at low resolution 24.1 (and 24.1 again
after the rest); by the draw, 16 lights 30.5, 8 lights 29.5; each pixel its tile's (2 x 2 sharing) 35.2; none 21.9
(at 545 MHz: less at 640). Uniform data saves about 4.7 ms against the tiles' storage buffers, but a loop over lights
in the eyes' shader costs 8 ms or more over none however few it takes (16 to 8 saved 1 ms): the cost is the loop's
being there, its registers, not the lights. Kept as an experiment; the lights at low resolution stay.

## Headlamps (`src/openac/light/headlamps.h`)

AC lights a car's lamps (their meshes glow, docs/formats/assetto_corsa.md "Lamps") but they light nothing. With the
switch, each car with its lights on (the sun below 3 degrees) shines a beam ahead from each headlamp, a spot in the
lights' grid with the track's lamps:

- **Where.** lights.ini's `[LIGHT_n]` lamps of a whitish `COLOR` (its weakest channel at least 60% of its strongest:
  no tail lamps or indicators) on meshes in the car's front quarter: the middle of each side's, 5 cm ahead of its
  front. One side alone is mirrored; none, a stand-in at the front of the car's box, 0.6 m up and 0.3 m in from each
  side. Found once, from the nearest level's model.
- **The beam** (tuned by eye, not measured): a spot 56 degrees across, aimed 2.9 degrees down, reaching 60 m, warm
  white. A low beam lights the road and not what is above it: past 0.9 degrees under level the beam fades out
  over 1.7 degrees (`render::Light::cutoff`: a flat top, along the world's y). It lights a surface 55% by how squarely
  it faces the beam (`concentration` 0.55), so the road, which it meets at a glance, is still lit.
- **Other cars** each shine both beams within 40 m of the eyes, and past that one beam from between them, as bright
  as both. They are always on low beam.
- **On a wet road** the beam lights the road under the film and little of standing water (a level mirror sends it away:
  a puddle in it is darker than the road around), and the rain's splashes catch it (RAIN.md "Rain landing on the road
  far off").

**The driver's switch.** The pad's Y (in a headset, the left controller's Y; L on the keyboard) steps the player's
headlamps: off, on (low beams), on with high beams, off again (`light::next`). Off turns the player's lights off
for the rest of the drive: no beams, and its `lights.ini` lamps (tail lamps included) dark. On and high turn them
on whatever the time of day. Until the first press they follow the sun as the other cars' do. The switch sets the
look's headlamps (`on` or `high`; off leaves them `on`, for the other cars and the next time), so the headset's
debug panel shows it and `args.txt` keeps it for the next drive. Nothing is drawn over the picture for it; the
beams themselves show it.

### High beams

A high beam is the low beam's light and a spot of its own besides, from each headlamp (2 more lights for the player's
car, within a tile's 16; no change to the shaders). Its shape follows published figures for real headlamps; its
brightness, in this renderer's display-space light that fades linearly-smooth to a range rather than as the square of
the distance, is set by those figures' ratios and checked by eye:

- **The low beam's cutoff** is a horizontal line just under level: aimed down 1 to 1.75% (0.57 to 1.0 degrees) on an
  unladen car (EU Directive 82/244/EEC), 1.3% (0.74 degrees) for lamps up to 850 mm
  high and 2% above where the maker marks none (the UK's Road Vehicles Lighting Regulations 1989, Schedule 4). The
  low beam here fades out from 0.9 degrees under level, its hot spot under the horizon (2.9 degrees down).
- **The high beam** has no cutoff: it is aimed at the horizon (0.3 degrees down here), its hot spot in the middle.
  Its intensity is capped far above a low beam's: 140,000 cd a side in Europe, 75,000 in the United States since
  1978 (37,500 before; Wikipedia, "Headlamp").
- **Reach.** The Insurance Institute for Highway Safety measures how far a car's beams light the road to 5 lux:
  a well-rated system's high beams reach nearly 500 ft (about 150 m) on a straightaway, its low beams up to about
  400 ft (120 m) on the right side and 130 ft (40 m) for a poor one; a poor system's high beams fall short of 400 ft
  (IIHS, "New ratings show most headlights need improvement", 2016; "About our tests: headlights").

The spot (`kHigh...` in `light/headlamps.cpp`): 30 degrees across (half the low beam's spread: the sides stay the
low beam's), brightest in its middle and fading to its edge, 0.3 degrees down, reaching 150 m (two and a half times
the low beam's 60), at its middle 1.1 times the low beam's colour and a little whiter, lighting a surface 40% by how
squarely it faces it (`concentration` 0.4) so the road far ahead, met at a glance, is lit. So the road at 100 m,
dark under the low beam, is lit about as the low beam lights it at 35 m; signs, trees and the crests above the
cutoff light up; and at the lamps' height 20 m ahead, on the low beam's cutoff, the high beam alone gives about three
times the low beam's light.

Not modelled: a car's own high-beam lamps lit brighter (AC's `lights.ini` has one set of lights, `[LIGHT_n]`, for
every lamp; a CSP car config may name high-beam meshes, which open-ac does not read yet), the high beams lighting the
falling rain (the drops take the first two of the player's lights, the low beams), and the glare others would see
(the player's lamps light nothing anyone else sees: the wet road's lamp map leaves them out).

## Cabins (`src/openac/light/cabin.h`)

Players found the cabins too dark in full sun (2026-12-18), the closed ones above all: black shapes about a bright
windscreen. Measured against AC from the driver's seat (Magione's grid, `3_clear`, sun angle -16; patches of the dash,
doors, roof and pillars of four closed cars, the mean of 255): AC 44, ours 35 under Vanilla and 25 under Enhanced. Two
things are done about it, and a third was tried and undone, settled in the headset on 2026-12-18:

- **Shaded twice, under both looks.** The ambient light was held to 0.55 + 0.45 of the sky a vertex sees past its own car.
  AC does no such thing (its cars' pictures hold their own shade): without it Vanilla's roofs and pillars are AC's
  within a level or two (docs/formats/assetto_corsa.md "Ambient light"). It is gone by day (`light::cabin_ambient`,
  `Lighting::cabin_ambient`). The night's light is ours, and keeps it: a cabin stays darker than the street. What a
  cabin mirrors and how the lamps reach it still go by the sky it sees.
- **Not linear light's ambient.** It was raised from 0.15 to 0.45 of the weather's in v0.3.0, as comes closest to AC's pictures (the
  table in docs/formats/assetto_corsa.md "Light"): in the headset the world and the cabins were overbright. It is 0.15 again.
- **No light thrown back.** In the sun the road about a car and the sunlit parts of its cabin light the rest; AC has
  none of it, and its cabins are dark too. `--cabin-bounce on | off` (`light::Look::cabin_bounce`; Enhanced, in linear
  light; the debug panel's Light › Cabin bounce) adds 0.05 of the sun's light where a car sees no sky, less the more it sees, by the
  normal's height as the ambient light. Set by eye: a road throws back 0.1 to 0.2 of the light on it, the windows are about
  a third of what a dash faces. It goes with the sun's light (a cloud's shadow, the rain, dusk); the moon's gives none.

Under a roof (a tunnel, a bridge) there is no sunlit road: the bounce goes by how much of the road from 4 m behind the
car to 12 m ahead is under the open sky, eased over a quarter of a second (`light::open_road`), by the rain's shelter
grid as drawn (docs/RAIN.md "Shelter"; while it is dry without the collision's rays: one small draw each 9 m). Rays
to the sun against the collision do not do: Eiger Nordwand has walls nobody sees, tens of metres high, all along it. ✔ There
the bounce goes in its one tunnel (250 m) and nowhere else; under SRP's covered street at Shibaura a fifth of it is left.

Cost: the shader has what it had
(one blend of two colours in place of one of two weights); the grid's draw on the Quest is not measured.

## Levels by hand (`light::LightLevels`)

Six levels are for the eye to settle, in the headset, by the debug panel's Light › Levels, the first two in its Exposure tab:

- **Ambient** (`--linear-ambient`, 0.15; 0.5 while the exposure follows, the option setting both): the weather's ambient light by day,
  in linear light.
- **Night ambient** (`--night-ambient`, 1): times the night's own ambient light, in linear light, as Ambient does not reach it.
- **Moonlight** (`--moonlight`, 1): times the moon's light on the scene and the clouds, not its disc, nor the night's own ambient
  light.
- **Night sky** (`--night-sky`, 1): times the night sky's own brightness, in linear light (`light::scale_night_sky`): the sky, its
  clouds and the haze far things go into, and so what mirrors them; not the stars, the moon's disc, nor what lights the scene. It
  comes in with the night (none of it by day), over what the moon's height gives ("The night").

- **Stars** (`--stars`, 1): times the stars' brightness, as displayed.
- **Moon glow** (`--moon-glow`, 1): times the moon's glare and its light within the clouds before it (with Moonlit sky).

A restart of the drive keeps them, nothing saves them; the log has what was chosen ("light levels: ...").

## Lamps on cars (`--car-lamp-glints on | off`; `render::Lighting::car_glints`)

Following a car at night, our headlamps and those behind us should show in its paint, glass and bumper as bright
glints; in a tunnel the rows of lamps should run along a car's body. Without the switch a car looked matte under any
lamp, for four reasons, all generic:

- **AC's highlight is made for one sun.** A lamp's highlight (`add_lights`) is the material's Blinn-Phong as AC has
  it, not normalized: at a paint's exponent (the 458's and the Miata's 50) a lobe about 20 degrees across at
  `ksSpecular` (0.5 to 1) times the lamp's light there. A broad, dim sheen over a red that the same lamp already lights:
  no image of the lamp. A small lamp seen in a mirror is far brighter than its light on a matte surface, as its energy
  comes back in a small solid angle.
- **The mirror has no lamps in it.** The paint's mirror is the reflection map times its fresnel (the 458's 0.07 square
  on): the map holds the track only (no cars, so no headlamps), and a CSP config's lamps glow there at most at the
  display's white (`emissive.z`), which 0.07 makes 18 of 255: nothing.
- **The lights at low resolution** (the headset's form) carry one direction a texel, the lights' mean as far as they
  agree, and weigh the highlight by how far they agree: a tunnel's row of lamps ahead and behind averages to one
  direction overhead, at a part of its weight.
- **The configs' own weights.** A track light's highlight weighs its `SPECULAR_MULT`, 0 by the wiki's default: SRP
  gives its tunnel lamps 1 and its street lamps none (the cubemap shows those in CSP). And SRP's tunnel lamps light
  with `DIFFUSE_CONCENTRATION` 0.15, light from all round, which floods a car evenly: matte. (Left as the configs say.)

With the switch (Enhanced), on a car's meshes in the eyes (`FragmentUniforms::car`):

- **Glints.** Each lamp adds, besides its highlight, a glint: its light (as it reaches the point, times its specular
  weight) times Blinn-Phong at the glint's exponent, normalized ((m + 8) / 8 as the wet road's lamps, `wet_lamps.h`),
  added to what the material mirrors, so it takes the mirror's own share: its fresnel, its `txMaps` blue, the sky
  the point sees (a cabin under its roof shows none), and a wet car's more. As sharp as the reflection: AC blurs a
  material's reflection about 90 / n degrees at an exponent n (docs/formats/assetto_corsa.md "Glass and reflections"),
  which Blinn-Phong matches at about 1.6 n^2 (its half-brightness about 106 / n degrees off the mirror direction);
  held to 256 at most (`kCarGlintMost`: 8 degrees off, 33 times as bright as the plain lobe at its middle), so a
  lamp's image is a few pixels wide on a curved panel rather than one that flickers from pixel to pixel (a headlamp
  at 10 m is itself about a degree across, and the lights at low resolution give a direction only about right). Paint, glass and
  chrome glint; tyres and plastic (fresnel 0.05 or less) hardly, unless wet. The same in every form of the lights: each
  light of a tile (the light loop: the `pow` once more), and at low resolution from their one direction and weight.
  No light is in a glint that does not light the point: a low beam's flat top keeps its glints off the car ahead's
  rear window, as it keeps its glare from the driver (its purpose); high beams light the whole rear and glint there.
- **The reflection map's lamps** (a CSP config's glow, the tunnel's and the streets' lamps) are held at 8 times the
  display's white there (`kCubeGlowMost`; in linear light its power 2.2) instead of at white, so a mirror of 0.07
  still shows them over the paint, and its blur (the material's gloss) spreads them as wide as bright.

Cost: in a shader form of the cars' own (forward.frag `CARS`, each of the eyes' forms and its cut-out one;
`ForwardRenderer::car_form`), bound for a car's meshes (moving or travelling) while their lamps glint or they are wet,
the cars' opaque and cut-out meshes drawn first so the pipeline changes once or twice a kind; the track's pixels pay
nothing (its forms' instructions exactly as before the glints). The track takes no glints: the road mirrors the lamps
on its own (render/wet_lamps.h), and the rest is too rough or too far to show one. The cars' form: no new branch and no
read, a `pow`, a few multiply-adds and one more colour carried from the lights to the reflection. SPIR-V instructions
after `spirv-opt`, the shared form and the cars':

| Form | Shared | Cars' |
| --- | --- | --- |
| Tiles (desktop) | 2,930 | 3,006 |
| LIGHTS_LOW (headset) | 2,745 | 2,784 |
| LIGHTS_LOW, cut-out | 2,813 | 2,852 |
| LOW_TOP | 3,121 | 3,176 |
| Each draw's list | 2,459 | 2,504 |
| No lights | 2,127 | 2,133 |

The first version, in the shared form, cost the Quest 3 0.33 ms in the eyes at Highlands at night in the rain with
ten cars (21.45 to 21.78 ms, two pairs alike): every pixel paid for it. (It also hid the rain landing on the road far
off: its local `glints` took the place of the uniforms of that name.) On the desktop (`--xr --gpu-parts`, Monado's
simulated headset, eyes 1680 wide, TAA with 2x MSAA, Imola at night in the rain behind a 458, the shared form and the
cars' alternated three times) the eyes took about 8.8 ms before and 7.9 to 8.0 after (the steady runs' medians;
the GPU shared with other work, one run of each too noisy to count). Pictures off the headset alike to the level
(Imola at night, behind and following, in the rain by day and night, SRP's tunnel). The rear-view mirrors draw everything in the
cars' form (the cars behind glint in them; the pass is small). The wet car's numbers cost nothing in the shader but
the sky's weight on its colour.

Not done: glints on the reflection map's own cars (they are not drawn into it), lamps' glare outside their cone (a
low beam's flat top, a spot seen from beside it): the lights at low resolution carry no light that does not light
the point.

Next (the order agreed): rain and wet roads; rain physics (research and a plan: [RAIN.md](RAIN.md)).
