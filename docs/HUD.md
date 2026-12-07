# HUD

The numbers over the drive: the lap's time and delta, the sectors, speed and gear, the pedals, the map. How they look:
docs/DESIGN.md and `design/tokens.json`. This page covers the data behind them and how HUDs are built.

## Timing

`hud::LapTimer` (src/openac/hud/lap_timer.h) times laps from the physics' steps. It knows nothing of how they are shown.

- **Lines**: a layout's `AC_TIME_n_L` / `_R` pairs (`hud::timing_gates`). Line 0 is the start and finish, and lines
  1.. are the splits in lap order, so a layout of n lines has n sectors. A line counts when the car's center crosses
  the segment between its two nodes, going the way they face (their +Z). The crossing's time is interpolated within
  the step. Lines crossed backwards don't count, nor do splits out of order.
- **Out lap**: from the car's place until it first crosses the start, with no time and no delta. Putting the car
  back on its place (`Drive::reset`) starts an out lap again; the best and last laps are kept.
- **A lap ends** at the start line once the car has gone at least half the AI line's length round. A crossing before
  that (the car backed over the line and drove over it again) starts the lap anew. Without an AI line, a lap must
  take at least 10 s.
- **Counting**: a lap stops counting once more than two wheels at once are on surfaces whose `IS_VALID_TRACK` is 0
  (`surfaces.ini`). A wheel in the air counts as where it last touched. A lap that reaches the start without
  crossing every split doesn't count either. Only counting laps can be the best.
- **Delta**: the lap under way against the best lap at the same distance round the AI line: + slower. A lap's trace
  is its time at every 2 m round the line, where the car's place is its center's nearest point on the line, searched
  within 60 m of the last. A jump of more than 60 m along the line (a shortcut, a spin across the grass) is left out
  of the trace.
- **Progress**: how far round the lap the car is, 0..1, from the start line's place on the AI line.
- **Not yet**: point-to-point layouts. Trento-Bondone's single line starts a lap that never ends.

The app shows a line of it on the debug HUD and in the window's title, e.g. `lap 2  41.270  -0.214  best 1:41.902
last 1:42.517`; `x` marks a lap that doesn't count.

Checked at Magione (two lines), carried along the AI line at 100 km/h (`--glide 100`): laps of 1:28.212 with a delta
within 1 ms of zero. The lap is 4.8 m short of the line's 2,455 m because the glide adds its distance in single
precision at 500 Hz; a float32 model of that addition gives the same 88.212 s. Driven by the line follower
(`--follow 90`), every lap goes invalid: the follower cuts the first corner on the grass with all four wheels.

## Packages

HUDs are packages: a folder (or a zip of one) of RmlUi documents, one per module, with a manifest, styles and
default placements for the desktop and the headset. The game's own HUD is a package like any other.

- **Modules** bind live values from one data model, `hud`, through the HUD API: a versioned vocabulary of namespaces
  (`session`, `lap`, `timing`, `delta`, `car`, `inputs`, `track`, `settings`, `units`). Values are in SI units, and
  host transforms format them (`laptime`, `signed`, `speed`, `gear`), so every package follows the player's units.
- **Placement** is per target: an anchor (corners, edges' middles, center), an offset and a scale, in the target's
  reference pixels. The desktop's reference is 1920×1080; the headset's is its HUD layer, 1280×720. The player's own
  layouts are kept apart from the packages.
- **Rules a package must meet** (checked at install and at load):
  - no scripts, and no files outside its folder;
  - RmlUi's basic rendering only (no `box-shadow`, `filter`, masks or gradients);
  - bindings only to names in its declared HUD API version;
  - text at least 18 layer pixels tall on the headset;
  - nothing flashing more than 3 times a second;
  - every state shown by color also shown by a sign, word or shape.
- **The theme**: `openac-theme.rcss`, generated from `design/tokens.json`, gives packages the tokens as custom
  properties and the shared classes. `.halo` is the text halo as RmlUi font effects; `.groove` is a meter's track.

## The HUD API

The values a module reads, all in one data model, `hud` (`hud::Snapshot`, bound by `ui::HudModel`). Built once a
displayed frame by `Drive::hud_values`; a namespace's bindings are updated only when one of its values changed. Values
are in SI units; the transforms make text in the player's units. Version 1.0 covers hot laps and time trials.

| Namespace | Fields |
|---|---|
| `session` | `kind` (hotlap, practice), `track`, `layout`, `car`, `time_left` (s; negative: no limit) |
| `lap` | `number` (0 on the out lap), `time`, `valid`, `invalid_reason` ("", wheels_off, missed_split), `out_lap`, `distance` (0..1 round the lap) |
| `timing` | `best`, `last` (0: none yet), `last_valid`, `sectors[]` (`time`, `delta`, `state`), `new_best` (4 s after one) |
| `delta` | `known`, `seconds` (against the best lap at the same distance, + slower), `trend` (s/s, + losing time now) |
| `car` | `speed` (m/s), `gear` (-1 R, 0 N), `rpm`, `shift_rpm`, `limit_rpm`, `shift_lights` (0..1), `limiter` |
| `inputs` | `throttle`, `brake`, `clutch` (0..1 pressed), `steer` (-1 left .. 1 right), `lock`, `spin` |
| `track` | `position` (0..1 round from the start line, on the out lap too), `sectors` |
| `units` | `speed` (kmh, mph), `decimal` |

- **A sector's state**: `pending`, `current` (its time so far), `done` (no best lap to compare with), `faster` or
  `slower` than the best lap's same sector (`delta`, + slower).
- **The delta's trend**: its change each physics step, smoothed over half a second: going at 25 m/s where the best
  lap went at 20, -0.25 s/s.
- **Shift lights**: from 85% of `shift_rpm` (drivetrain.ini's `[AUTO_SHIFTER] UP`, else 95% of the limiter) to 100%.
  `lock` and `spin`: a wheel touching the road past its grip's peak, braking or driving, above 3 m/s.
- **Transforms**: `laptime` ("1:12.348", "0:41.902"; none yet "–:––.–––"), `signed(digits)` ("+0.214", "−0.214" with
  the minus sign; "0.000" unsigned), `speed` (the speed's figures in the player's unit), `gear` ("R", "N", "3"),
  `delta_fraction(range)` (-1..1: the seconds over the range), `percent` ("42%").

```html
<div data-model="hud">
  <span>{{ lap.time | laptime }}</span>
  <div class="fill" data-if="delta.seconds < 0" data-style-width="(0 - (delta.seconds | delta_fraction(0.5))) * 50 + '%'"></div>
  <span data-class-loss="delta.seconds > 0">{{ delta.seconds | signed(3) }}</span>
</div>
```

## The headset

- **The panel**: 1.5 m wide and 0.84 m high, 1.3 m ahead of the seat, its middle 0.03 m above the eyes
  (`kHudDrop`, headset.cpp). A top set at the panel's top (the lap's time 40 to 90 layer pixels down) is about 16
  degrees above where the eyes look ahead, clear of the road; lower, it crowds the middle of the view.
- **Speed and gear are off by default** on the headset: they cover the car's own gauges, which show the same. A
  document leaves them out under `@media (theme: headset)`, the theme the headset's panel turns on.

## Drawing

RmlUi 6.3 (MIT), through a render interface of our own on SDL's 2D renderer: the renderer that draws the desktop
overlay and the headset's HUD canvas. That canvas is a 1280×720 quad layer whose alpha the runtime takes as
premultiplied, as RmlUi draws it.

The renderer covers RmlUi's basic set: geometry, textures, scissor, and transforms done on the CPU. That is all the
design asks for, since the halo is a font effect and a meter's track is a border and a background. RmlUi has no
`font-stretch`, variation axes or OpenType features, so the HUD's fonts are static instances cut from Archivo (width
125) and Inter, with tabular figures frozen in.

- **Code**: `ui::SdlRenderer`, `ui::Files` and `ui::System` (src/openac/ui/rml.h) are RmlUi's interfaces.
  `ui::Surface` is one context drawn into one target.
- **Fonts**: `assets/fonts`, made by `tools/hud-fonts.py` from google/fonts at a fixed commit. They are "Archivo HUD"
  (300, 600, 800) and "Inter HUD" (400, 500, 700), cut to Latin-1 and General Punctuation, about 30 KB each.
- **Files**: RmlUi reads only under the folders `ui::Files` is given, with paths normalized first so a document's `..`
  can't climb out. The app's own files are `assets/`: in the source tree or beside the program on a PC, in the APK's
  assets on the Quest (read through SDL).
- **SDL's software renderer** copies textured triangles without blending them when the mode is premultiplied: its
  triangle blitter has no case for it. On that renderer `ui::SdlRenderer` turns textures and colors back to straight
  alpha. Where translucent triangles share an edge, that renderer also covers the edge twice and draws thin dark
  lines, which the GPU renderer doesn't.
- **The check**: `assets/hud/check/check.rml` shows the hot-lap set's lap, delta, speed and gear from the data model.
  `--hud-check` draws it over the view on a PC and on the headset's panel, with the drive's values. The test
  `ui_check_document_draws_as_stored` draws it with fixed values through SDL's software renderer and compares the
  result with `tests/golden/hud-check.png`; `ui_hud_model_binds_the_check` checks that changed values reach it.
- **Size**: RmlUi and FreeType add 3.05 MB to the Quest's `libmain.so` (6.20 to 9.25 MB) and to the APK.
- **Cost on the Quest 3** (Magione, the Abarth, space warp at 36 frames a second; the headset's log, every 5 s): the
  panel's CPU time, clearing it through submitting its 2D drawing, is 0.23 ms a frame with the debug numbers alone
  and 0.33 ms with the check document as well; RmlUi's own Update and Render are 0.056 ms of that (at most 0.36 ms
  in a frame). The document's first frame, which lays it out and makes its glyphs, takes 18 ms. The budget is 0.5 ms
  a frame.
