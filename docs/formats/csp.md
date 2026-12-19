# Custom Shaders Patch's configs

Custom Shaders Patch (CSP) reads a config of its own beside a track's or a car's files: a track's is
`content/tracks/<track>/extension/ext_config.ini` (or one in CSP's own folder, `config/tracks/<track>.ini`, not read
here). open-ac reads these files as data, under the "CSP configs" switch (docs/LIGHTING.md). Their keys' meanings
come from CSP's wiki (github.com/ac-custom-shaders-patch/acc-extension-config, its wiki pages "Tracks – Conditions",
"Tracks – Examples", "General – Filtering"). Its shared conditions are listed in that project's
`config/tracks/common/conditions.ini`. Never from CSP's program (docs/APPROACH.md). ❓ marks our reading where those
pages say nothing.

Code: `src/openac/formats/csp` (the file, conditions, material adjustments), `src/openac/light/csp_track.h` (what the
light does with them). Tests: `tests/test_csp.cpp`, from small strings.

## The file

INI as AC's, with these additions:

- **Sections of one name repeat.** `[CONDITION_...]` and `[MATERIAL_ADJUSTMENT_...]` (or numbered: `_0`, `_25`) are
  each their own, in the file's order. A key repeated within a section: its last value.
- **A key may follow its header** on the same line: `[_EXTENSION] DISABLE_SMOOTH_COLLISIONS=1`.
- **Comments**: `;` or `//` to the end of the line, outside quotes.
- **Lists**: comma-separated values, each may be quoted (`'...'` or `"..."`, a comma inside kept).
- **`[INCLUDE] INCLUDE = common/conditions.ini`**: files from CSP's own folder. They are not read. The shared
  conditions tracks rely on are built in instead (below).
- Not read: INIpp templates (`[TEMPLATE: ...]`, `@GENERATOR`), the `$` variables, filter expressions in `{ ... }`
  (a note says how many were skipped).

**Colours** (`VALUE_n` of a colour key, `COLOR`): `r, g, b` or `r, g, b, multiplier`, or `'#rrggbb', multiplier`
(each byte 0..1). The numbers are taken as written, 255 as 255:
- CSP's Lua SDK (MIT) reads an `rgbm` from a config the same way (`common/ac_extras_ini.lua`).
- Track authors write 0..255 colours with tiny multipliers that only make sense so. SRP's street lamps cast
  `255, 173, 65, 0.006` (1.5 at their brightest), its tunnel strips `1, 1, 0.98, 10`.
- Read as 0..1 when above 1, as AC's own weather colours are, the lamps would cast 0.006, a 1600th of the strips.

❓ What these numbers come to on screen (CSP draws in HDR, with its own exposure) is not measured: open-ac adds them
to its display-space picture as they are.

## Conditions (`[CONDITION_...]`)

A number each frame, from an input through a table, eased, maybe flashing; lights and material adjustments name
one by `NAME` to follow it.

| Key | Meaning |
| --- | --- |
| `NAME` | Its name. A later condition of the same name replaces an earlier one, a track's own the shared ones. |
| `INPUT` | `SUN`: the sun's angle from straight up, degrees (0 overhead, 90 at the horizon, past 90 below it). `TIME`: seconds since midnight, rounded; `TIME_SMOOTH` not rounded. `ONE`, `ZERO` (and `NONE`). Others (`AMBIENT`, `FOG`, `RAIN`, `YEAR_PROGRESS`, `FLAG_TYPE`, ...) and expressions in quotes are not read: taken as 0, with a note. |
| `LUT` | Input to value: `(\|0=0\|88=0\|88=1\|180=1)` (two points at one input: a step), or a file of AC's `.lut` form beside the config. None: the input as it is. |
| `LAG` | Easing: the share of the last value kept. ❓ Per 60th of a second: open-ac keeps `LAG^(60 t)` after t seconds, so 0.97 leaves a twentieth after about 1.6 s. 0: at once. |
| `FLASHING_FREQUENCY` | Flashes a second (0: none; ❓ negative: the same, half a cycle later). The value is multiplied by a wave from `FLASHING_MIN_VALUE` to 1. |
| `FLASHING_SMOOTHNESS` | The wave to this power (❓ 0: fully on wherever the wave is above 0, a square wave); `LINEAR`: straight up and down instead of a sine. |
| `FLASHING_SKIP_OFF_STATE` | 1: the sine's lower half is not spent off (❓ its absolute value). |
| `FLASHING_SKIP_DOWNHILL_STATE` | 1: only the rises (❓ a quarter sine, or a ramp with `LINEAR`). |
| `FLASHING_LUT` | The wave through this table. |

Not read: `LAG_DELAY_ON`, `LAG_DELAY_OFF`, `LAG_DELAY_FUNC`, `SIMULATE_HEATING`, `FLASHING_NOISE_*` (noted),
`FLASHING_SYNCED`, `INPUT_CHANGE_DELAY`, `INPUT_STAY_FOR`.

**The shared conditions** (CSP's `conditions.ini`, which tracks include), built in:

| Name | |
| --- | --- |
| `NIGHT_SMOOTH`, `NIGHT_SMOOTH_HEATING`, `NIGHT_SLOW_HEATING` | `SUN`, on past 88 (the sun 2 degrees up), `LAG` 0.97 |
| `NIGHT_SHARP` | the same, at once |
| `SHARP_SUN_A`, `SMOOTH_SUN_A` | on past 85, at once or `LAG` 0.97 |
| `ALWAYS_ON` | 1 |
| `HAZARDS` | flashing 4 a second, smoothness 0.3 |
| `ALL_DAYS` | `SUN`: 1 to 83, 0.15 past 92 |

## Material adjustments (`[MATERIAL_ADJUSTMENT_...]`)

A material's value moved by a condition: `VALUE_n_OFF` with the condition at 0, `VALUE_n` at 1, in between by its
value. A side not given keeps the material's own.

| Key | Meaning |
| --- | --- |
| `MATERIALS`, `MESHES` | The materials and the meshes (by node name) it changes: a list of names, `?` any run of characters (the wiki's "Scene queries": "any amount of any symbols"; `*` taken the same), the whole name, case ignored. |
| `CONDITION` | The condition's name. None: always at 1. A name not found: a note, always at 1. |
| `KEY_n`, `VALUE_n`, `VALUE_n_OFF` | The material's value by name, n from 0. |
| `ACTIVE` | 0: not used. |
| `DESCRIPTION` | A comment. |

Read so far: `ksEmissive` (a colour) alone, the glow of lamps, signs and windows that tracks switch on at night. Other
keys (`ksSpecular`, `ksAlphaRef`, `ksEmissive1`..`6`, ...) are noted and left as the material has them. `SINGLE_FREQUENCY`
is not read. A mesh takes the first adjustment that names it (❓ CSP may apply several to one material).

The emission is drawn as the material's own is: times the base picture, and for CSP's `*_emissive` shaders times
`txEmissive` too (docs/formats/assetto_corsa.md "Materials").

## Lights (`[LIGHT_...]`, `[LIGHT_SERIES_...]`)

From the wiki's "Tracks – Lights". `[LIGHT_...]` (or `[LIGHT_<n>]`) is one light, `[LIGHT_SERIES_...]` many; other
`LIGHT_` sections (`LIGHT_POLLUTION`, a car's `LIGHT_EXTRA_<n>`) are something else.

**Where:**

| Key | Meaning |
| --- | --- |
| `POSITION` | A place (in the world). A series: `POSITION_0`, `POSITION_1`, ..., each with its own `DIRECTION_<n>` if given. |
| `LINE_FROM`, `LINE_TO` | A line light: lit from its nearest point. Its colours `COLOR_FROM`, `COLOR_TO`: open-ac takes their middle (❓ not a gradient). |
| `MESH` (single), `MESHES`, `MATERIALS` (series) | The meshes by name or by material (`?`, `*`; `material:<name>` among the meshes). Their vertices are split into groups: each vertex joins the nearest group within `CLUSTER_THRESHOLD` metres (at least 1; ❓ 10 when not given), else starts one. A series has a light at each group, a single light at the largest. ❓ A light sits at its group's box's middle. |
| `OFFSET` | Added to the place. |
| `DIRECTION` | Where a spot shines (default straight down). `NORMAL`: its group's vertices' normals summed, plus `DIRECTION_OFFSET` (default `0, -0.4, 0`). |

**How:**

| Key | Default | Meaning |
| --- | --- | --- |
| `COLOR` | `1, 1, 1, 40` | Its colour at full strength (a colour, above). |
| `SPOT` | 120 (a line: 0) | The cone, degrees across; 0 all around. |
| `SPOT_SHARPNESS` | 0.3 | 0: brightest in the cone's middle; 1: even up to its edge. |
| `RANGE` | 40 | Metres: nothing past it. |
| `RANGE_GRADIENT_OFFSET` | 0.2 | The share of the range at full strength, fading to 0 at the range. |
| `DIFFUSE_CONCENTRATION` | 0.88 | 1: a surface lit by how squarely it faces the light; 0: all alike, facing away too. |
| `SPECULAR_MULT` | 0 | Its highlights' weight. |
| `FADE_AT`, `FADE_SMOOTH` | 400, 50 | Half its strength this far from the eyes, fading over this distance. |
| `CONDITION` | none | Its strength follows the condition. ❓ None: always on (SRP leaves it out on its tunnel lights). |
| `ACTIVE` | 1 | 0: not used. |

Not read (noted): shadows (`SHADOWS*`), `VOLUMETRIC_LIGHT`, `LONG_SPECULAR`, `SINGLE_FREQUENCY`, `CONDITION_OFFSET`,
`RELATIVE_TO`, `UV_FILTER_<n>`, `DIRECTION_ALTER`.

How open-ac draws them: docs/LIGHTING.md "Dynamic lights".

## Model replacements (`[MODEL_REPLACEMENT_...]`)

From CSP's wiki page "General – Model replacements" (read for facts). A section works with the track's model `FILE` (none:
the layout's first model), and may:

- `HIDE`: meshes or nodes of it, by name (patterns as `MESHES`), hidden with what is under them. Never one whose name
  starts with `AC_` or a digit or holds `WALL` (the wiki: so a config cannot be used to cheat).
- `INSERT`: a model, a `.kn5` beside the config, placed as that model is; `INSERT_AFTER` (or `INSERT_IN`) names the node
  it goes in beside. `ACTIVE=0` turns the section off.

`FILE` is a pattern like the others: Kunos' Brands Hatch's config says `FILE = ?.kn5` (46 sections across the project's
track configs do), which every model of a layout matches.

Read so far (src/openac/formats/csp/model_replacements.h): `FILE`, `HIDE`, `INSERT`, `INSERT_AFTER`/`INSERT_IN`, `ACTIVE`.
Each inserted model goes in once, placed at its track model's origin (each project insert measured so far is
positioned in the track's own frame): on a track's own models, beside the one that holds the node `INSERT_AFTER` names
(the first it goes with when it names none; a note when none holds it), its missing pictures that model's by name; on a
pack, which keeps no node names, beside the first model it goes with, its missing pictures the pack's by name. Not read, with a note: `OFFSET`, `ROTATION`, `SCALE`, `MULTIPLE`, `MERGE`, `SKINS`. In CSP's configs
project (2026-12): 180 sections over its track configs, 158 inserting, 83 hiding, none moving, scaling or multiplying.

An inserted model is drawn only (none of its meshes is physical), so a drive's physics is the same with the "CSP
configs" switch on or off; with it off, nothing is hidden or inserted.


## Shader replacements and mesh adjustments (`[SHADER_REPLACEMENT_...]`, `[MESH_ADJUSTMENT_...]`)

From CSP's wiki pages "General – Shader replacements", "Mesh adjustment" and "General – Scene queries" (read for
facts). Shader replacements are "completely static, applied once either during loading or after config change": a
section names materials (`MATERIALS`) or meshes (`MESHES`; "each mesh in MESHES would get its own material") and
changes them. Mesh adjustments change meshes' flags alone.

Read so far (src/openac/formats/csp/scene_changes.h), applied to a track's model as it is read (light::CspTrack::prepare:
whole tracks, and each cell of a pack), in the file's order, a later section's value over an earlier's (the wiki does
not say which wins: our choice):

- `MATERIALS`, `MESHES`: patterns (`?` any run of characters, the whole name, case ignored); in `MATERIALS` also
  `material:`, `shader:`, `texture:` with a name. Queries in braces and other properties are left out, with a note.
- `IS_VISIBLE` ("set to 0 to hide mesh"); a mesh adjustment's `IS_RENDERABLE` and `IS_ACTIVE` (the wiki: non-renderable
  meshes are used for physics): 0, not drawn. Drawing alone: the track's collision is read before (SRP's and madrid's
  hidden meshes stay physical).
- `IS_TRANSPARENT`, `CAST_SHADOWS` (0, 1; `TERRAIN`, "only when the sun is low", as 1).
- `BLEND_MODE`: `OPAQUE` (no blending, no alpha test), `ALPHA_TEST`, `ALPHA_BLEND` (blended, no alpha test of its own);
  `alpha-to-coverage` (madrid_2026 writes it; not in the wiki) as the kn5's mode of that name. Case and `-` for `_`
  ignored. `ADD`, `MULTIPLY`, `TRANSPARENT_AS_BLACK`: not read.
- `PROP_n`, `PROP_...` and `KEY_n`/`VALUE_n`: a material's number by name (one to four values: a number, or a colour or
  pair).
- `SHADER`: the material's shader by name (a section's numbers are for it: madrid's road sets `ksSpecular` 25 for
  `ksMultilayer_fresnel_nm` and its masks). Drawn as we draw that shader; one we do not know as `ksPerPixel`. A
  `ksPerPixelMultiMap...` changed for a shader without its `txMaps` loses its `ksSpecular`, which the map weighed, unless
  the section gives one (our choice: Highlands' `grass_BB1`, 0.4, made `ksGrass`, was white towards the sun; its config's
  own adjustment, not read, sets 0).
- `RESOURCE_n` with `RESOURCE_FILE_n`: the slot `RESOURCE_n` names (`txDetailNM`, `txMask`, ...) given the picture in the
  file beside the config (its name without case). In the model under a name of its own (`csp:` and the file's name),
  never one of the model's; read once, also for a streamed pack's cells (after the pack's own pictures). A file not
  there: the slot left as it was. A slot the new shader wants that neither the material nor the section gives: as the
  shader leaves it in vanilla AC (`ksMultilayer_fresnel_nm`'s details: black).
- Not read: `SHADER_OVERRIDE_...`, other `RESOURCE_..._n` kinds (colours, other slots), `CULL_MODE`,
  `DEPTH_MODE`, `MATERIAL_FLAG_n` (the wiki: "custom material shader flag 0", no more), `LOD_IN`/`LOD_OUT`, `LAYER`.

Measuring AC with CSP (tools/ac-sweep.py --csp, 2026-12-15): WeatherFX's default style (`base`) has "linear color
space" on, but it is only drawn with AC's post-processing on: with it off, its setting on or off gives the same
pictures (CSP lights in display space). With AC's default filter (auto exposure, its tonemap) madrid at midday is nearly
black (the road 3 levels of 255). Through a filter that adds nothing (AC's default.ini with auto exposure, glare, depth
of field, sun rays, shimmer, aberration and vignetting off, the linear tonemap at exposure 1) its pictures hold linear
values (the road 8): at gamma 2.2 they are encoded for the display (the road 48 to 50, the sky 60/96/135). The
harness's default. Ours against it (madrid, two views, 10:00, clear): 41 to 43 levels apart with `3_clear` and AC's sun
angle, 39 to 41 under the Enhanced weather with the sun placed as CSP's (docs/LIGHTING.md "The sun's place"; the kerbs
and walls lit as CSP lights them); ours' sky far brighter (about 130/170/255) and the road 56 to 60. (Numbers given here
before, 14 to 18 apart, were ours without a weather: a track outside the install looked for the weathers beside itself;
the harness now gives the install with `--game`.)

On madrid_2026 (2026-12-15, AC with CSP through tools/ac-sweep.py --csp): its `2DCROWD?` mesh adjustment hides the
stands' purple crowd cards; its trees' `ksAlphaRef` 0.001 (they are alpha tested at 1 as shipped: only fully opaque
texels) makes them whole; `BLEND_MODE = OPAQUE` its buildings (alpha tested at 1 as shipped). Its skid marks (`tyre_skids1`:
ksPerPixelAT, blended, `ksAlphaRef` 1; the section `ALPHA_BLEND`) still do not show in open-ac: our reading of
`ksAlphaRef` on a blended material (a threshold, from the windscreens) leaves none of their texels (❓ to measure).
