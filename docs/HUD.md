# HUD

The numbers over the drive: the lap's time and delta, the sectors, speed and gear, the pedals, the map. How they look:
docs/DESIGN.md and `design/tokens.json`. This page covers the data behind them and how HUDs are built.

## Timing

`hud::LapTimer` (src/openac/hud/lap_timer.h) times laps from the physics' steps. It knows nothing of how they are shown.

- **Lines**: a layout's `AC_TIME_n_L` / `_R` pairs (`hud::timing_gates`). Line 0 is the start and finish, and lines
  1.. are the splits in lap order, so a layout of n lines has n sectors. A line counts when the car's center crosses
  the segment between its two nodes, going the way that has `_L` on the left (the nodes' own
  turn says nothing). The crossing's time is interpolated within
  the step. Lines crossed backwards don't count, nor do splits out of order.
- **Out lap**: from the car's place until it first crosses the start, with no time and no delta. Putting the car
  back on its place (`Drive::reset`) starts an out lap again; the best and last laps are kept.
- **Sessions**: a session's laps are listed (`LapState::laps`) until a new one starts (`LapTimer::new_session`, the pause
  screen's Restart), which clears them and the last lap but not the best.
- **The best lap is kept** between drives, for each car on each layout, with its sectors and its trace
  (`hud/best_laps.h`): `laps/<car>/<track>[@<layout>].json` in the player's folder. So the delta is there from the first
  timed lap. A lap saved over another AI line or other splits keeps its time, not what can no longer be compared. Laps
  carried along the line (`--glide`, `--follow`) and checks (`--shot`, `--report`, `--frames`, held inputs) neither
  read nor write them; `--laps <folder>` is another folder for them.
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
precision at 500 Hz; a float32 model of that addition gives the same 88.212 s. Driven by the AI driver
(`--follow 90`, docs/RACE.md), the Abarth 500's laps count: 1:51.016, the next within 2 ms of it a third of the way round.

## Packages

HUDs are packages: a folder (or a zip of one) of RmlUi documents, one per module, with a manifest, styles, fonts,
images and default layouts for the desktop and the headset. The game's own HUDs are packages like any other, in
`assets/hud/packages/`. `hud/package.h` reads and checks them; `ui::HudHost` loads and places them.

```
example.timing/
  package.json        the manifest
  theme.rcss          the package's own styles (optional)
  modules/lap.rml     a module's document
  layouts/desktop.json, layouts/headset.json
  fonts/, images/
```

- **The manifest**: `id` (up to 64 lower-case letters, digits, `.`, `-`, `_`, starting with a letter or digit, no
  `..`; `openac.` is the game's own), `version`, `hud_api`
  ("1.0"), `name`, `license`, `authors`, `theme`, `fonts` (static TTF or OTF), `layouts` (a file per target), and
  `modules`. A module has an `id`, a `name`, its `document`, its design `size` ([width, height] in dp), the `targets`
  it may be placed on (`desktop`, `headset`), the HUD API namespaces it `reads`, and its `settings`: each an `id`,
  a `name`, a `type` (`bool`, `number` with `min` and `max`, `enum` with `options`, `color` as "#rrggbb") and a
  `default`. A document reads them as `settings.<id>`.
- **A layout** places module instances on one target: `{"target": "desktop", "modules": [{"module": "lap",
  "anchor": "top", "offset": [0, 48], "scale": 1.2, "settings": {"delta_range": 1}}]}`. A module is the package's
  own by its id, or another's as `<package>/<module>`. Anchors: `top-left`, `top`, `top-right`, `left`, `center`,
  `right`, `bottom-left`, `bottom`, `bottom-right`; the module's own matching point lands there, moved by the offset
  (x right, y down) in reference pixels. Scale 0.25 to 4. `"sessions": ["race"]` shows an instance only in those
  kinds of session (`hotlap`, `practice`, `race`, `freeroam`; none: all), so one layout can place modules differently for races.
- **Reference pixels**: the desktop's are a 1920×1080 screen scaled to the window's height (a wider window gets more
  width, not larger modules); the headset's are its HUD layer's own, 1280×720.
- **Lengths in dp**: a module's lengths are in `dp`, and each instance has an RmlUi context of its own whose dp is its
  scale in target pixels. Its text is then made at the size it is drawn, sharp at any scale (a transform would
  stretch glyphs made at another size).
- **The theme**: every module gets `assets/hud/theme/openac-theme.rcss` first, then its package's theme, then its own
  styles. The theme is generated from `design/tokens.json` by `tools/hud-theme.py`: the night colors as
  `--oa-<role>` custom properties and the HUD's as `--oa-hud-<name>`, and the classes `.fig` (figures), `.lab`
  (labels), `.halo` (the text halo), `.groove` and `.fill` (meters), `.solid` (the chalk block), `.gain` and `.loss`.
  A test checks it against the tokens.
- **The player's own HUD** is in `<user data>/hud`: `layouts/desktop.json` and `layouts/headset.json`, and their own
  packages in `packages/<id>/` (the folder named as the package's id). `<user data>` is the app's storage on the Quest
  (`/sdcard/Android/data/org.openac.app/files`), and on a PC SDL's folder for the app (`~/.local/share/open-ac` on
  Linux, `%APPDATA%\open-ac` on Windows), or `OPENAC_DATA_DIR` when that is set. A player's layout names every module
  as `<package>/<module>`; the packages it names load as it's read, the game's (`openac.*`) from the assets and any
  other from the player's packages. With no layout of the player's for a target, or one that can't be used (it
  doesn't read, it's for the other target, or nothing in it can be placed), the HUD's package's own layout is used
  and the reasons are printed. A placement that can't be used is left out; a setting a module doesn't declare, or of
  the wrong type, takes its default. Updating a package never touches the player's layouts.

### Rules a package must meet

Checked when a package loads (`hud::validate`, and HudHost once a module is laid out); a package that breaks one
doesn't load, and the reasons are listed.

| Rule | Checked |
|---|---|
| Its id is its own: `openac.` is the game's | the manifest |
| Its `hud_api` has the game's major version and a minor no newer | the manifest |
| Every file it uses is inside its folder: documents, style sheets, images and fonts, resolved as RmlUi resolves them (from the file that names them) | every reference |
| No scripts, event handlers (`on*`) or event bindings (`data-event-*`) | the documents |
| RmlUi's basic rendering only: no `box-shadow`, `filter`, `backdrop-filter`, `mask-image`, gradients or shaders | the styles |
| Lengths in dp, not px | the styles |
| Bindings only to the HUD API's names in its version, in namespaces the module reads, to its own settings, through known transforms; the data model is `hud` | the documents |
| At most 300 elements a module | the documents |
| Nothing repeating more than 3 times a second (an animation's on and off) | the styles |
| Images at most 1024×1024; at most 4 fonts, static; at most 8 MB in all | the files |
| Its layouts place its own modules, on targets they're for, with settings they declare, of the right type (an enum's one of its options) | the layouts |
| On the headset, no text under 15 layer pixels at its scale: all of a module's text but what its styles hide on the headset (text a binding hides counts, since it can show) | HudHost, laid out |

A state shown by color must also show a sign, a word or a shape; that one is for review, not checked by the
validator. The headset's least text is 15 pixels: the check's 15-pixel labels read clearly on the Quest 3.

## The HUD API

The values a module reads, all in one data model, `hud` (`hud::Snapshot`, bound by `ui::HudModel`). Built once a
displayed frame by `Drive::hud_values`; a namespace's bindings are updated only when one of its values changed. Values
are in SI units; the transforms make text in the player's units. Version 1.0 covers hot laps and time trials; 1.1 adds
`race`.

| Namespace | Fields |
|---|---|
| `session` | `kind` (hotlap, practice, race, freeroam), `track` and `car` (their names from `ui_track.json` and `ui_car.json`, else their folders'), `layout` (its folder), `time_left` (s; negative: no limit) |
| `lap` | `number` (0 on the out lap), `time`, `valid`, `invalid_reason` ("", wheels_off, missed_split), `out_lap`, `distance` (0..1 round the lap) |
| `timing` | `best`, `last` (0: none yet), `last_valid`, `sectors[]` (`time`, `delta`, `state`), `new_best` (4 s after one), `best_gain` (the best against the one before it, negative; 0 for the first) |
| `delta` | `known`, `seconds` (against the best lap at the same distance, + slower), `trend` (s/s, + losing time now) |
| `car` | `speed` (m/s), `gear` (-1 R, 0 N), `rpm`, `shift_rpm`, `limit_rpm`, `shift_lights` (0..1), `limiter` |
| `inputs` | `throttle`, `brake`, `clutch` (0..1 pressed), `steer` (-1 left .. 1 right), `lock`, `spin` |
| `track` | `position` (0..1 round from the start line, on the out lap too), `sectors`, `mapped` (the layout has a map: an AI line and a start line) |
| `units` | `speed` (kmh, mph), `decimal` |
| `race` | `active`, `phase` (grid, lights, racing, finished: the player has), `lights` (lit, 0..5), `position` and `cars`, `lap` (the player's, 1..) and `laps`, `final_lap`, `change` (places gained +, lost −, for 4 s), `finished`, `finish_shown` (8 s after the player finished), `winner_gap` (s after the winner; 0 when the winner or laps down) and `winner_laps`, `alongside` (−1 a car on the left, 1 right, 0 none), `standings[]` |
| `frame` | `known` (measured yet), `rate` (frames a second), `update`, `record` and `panel` (ms a frame: the drive's update, recording the eyes' GPU work, drawing the HUD's panel); the headset measures them over 5 s, the desktop leaves them unknown |

- **A sector's state**: `pending`, `current` (its time so far), `done` (no best lap to compare with), `faster` or
  `slower` than the best lap's same sector (`delta`, + slower).
- **A standing** (`race.standings[]`, in order): `position`, `car` (its name), `interval` (s after the car ahead; 0 when
  laps down) and `laps_down`, `lap`, `me`, `near` (the leader, and two either side of the player), `gap_before` (rows
  left out above it, among the near ones), `finished`.
- **The delta's trend**: its change each physics step, smoothed over half a second: going at 25 m/s where the best
  lap went at 20, -0.25 s/s.
- **Shift lights**: from 85% of `shift_rpm` (drivetrain.ini's `[AUTO_SHIFTER] UP`, else 95% of the limiter) to 100%.
  `lock` and `spin`: a wheel touching the road past its grip's peak, braking or driving, above 3 m/s.
- **Transforms**: `laptime` ("1:12.348", "0:41.902"; none yet "–:––.–––"), `signed(digits)` ("+0.214", "−0.214" with
  the minus sign; "0.000" unsigned), `speed` (the speed's figures in the player's unit), `gear` ("R", "N", "3"),
  `delta_fraction(range)` (-1..1: the seconds over the range), `percent` ("42%"), `integer` ("6,240"; "6.240" where
  the decimal separator is a comma).

```html
<div data-model="hud">
  <span>{{ lap.time | laptime }}</span>
  <div class="fill" data-if="delta.seconds < 0" data-style-width="(0 - (delta.seconds | delta_fraction(0.5))) * 50 + '%'"></div>
  <span data-class-loss="delta.seconds > 0">{{ delta.seconds | signed(3) }}</span>
</div>
```

## The essentials

`openac.essentials` (assets/hud/packages) is the game's HUD for hot laps and races, drawn from the design's mockups. It is
over the drive on a PC and in the headset unless the player has a layout of their own; `--no-hud` turns the HUD off,
and `--hud-check` puts the check's layout in its place. The headset's layout is the lap and the times alone; in a race the position, the lights and the times. There the
debug HUD is a toggle of its own: `--no-debug-hud`, and the panel's HUD and Debug HUD.

The debug HUD is the package `openac.debug`, its own layout always (a player's layout doesn't change it): one module,
`numbers`, at the panel's bottom, in three lines: the lap (its time, x when it doesn't count, the delta, the best and
last), the car (speed, gear, rpm, the clutch pedal), and the frame's rate and times once measured.

| Module | Shows | Desktop | Headset |
|---|---|---|---|
| `session` | HOT LAP, the track's and the car's names | top left | off |
| `lap` | the lap's number and INVALID when it doesn't count, its time, the delta as a bar (±`delta_range` s, 3 by default) and in figures. Out lap: OUT LAP, the placeholder time, no delta. A lap that stopped counting: its time struck through, an amber diamond and why ("wheels off the track", "a split missed"), no bar. For 4 s after a new best, NEW BEST on an accent block with its time and its gain | top | top |
| `times` | in a race CURRENT first, and no sectors. BEST and LAST (a last lap that didn't count struck through); a groove a sector: faster fills blue with its gain, slower amber with its loss, one done without a best lap to compare fills chalk with its time, the one under way has a chalk rim, those to come are empty, each with its number | top right | right of the lap |
| `drive` | ten shift lights (five chalk, five blue, filling toward the shift point; all blue: shift; all amber, flashing twice a second: the limiter), the speed and its unit, the gear on the chalk block, the engine's speed | bottom | off |
| `pedals` | clutch (narrow, gray), brake and throttle as grooves filled from below, no letters; the brake amber while a wheel locks, the throttle while one spins | bottom right | off |
| `map` | the layout from above (`<hud-map>`): its line in a dark groove, the lap so far in chalk, the start line a tick across it, the car a blue dot; nothing without an AI line. In a race the other cars too, smaller dots in chalk, the leader's brighter | bottom left | off |
| `position` | races: P, the place large and thin, /cars; places gained (+, blue) or lost (−, amber) for 4 s; LAP 3/10, FINAL LAP, or 10 LAPS before and after; RACE · the track | top left (in place of `session`) | top left, without the track |
| `start` | races: the five lights, lit one a second, until all go out; for 8 s after the player finishes, FINISHED on the chalk block with their place and their time after the winner (or laps down) | top (in place of `lap`) | top |
| `standings` | races: the leader and two either side of the player (`rows`: `all`), each with its time after the one ahead, +1 L laps down, the leader's lap; the player's row lighter, with the map's blue dot; on a soft dark plate | bottom right (the pedals left of it) | off |
| `alongside` | races: an amber bracket at the screen's edge on the side a car is beside the player (`side`: left, right; one instance each) | left and right edges | off |

- **Sizes**: each module's are the desktop's at 1920×1080. Under `@media (theme: headset)` the lap's time and delta
  are smaller and the labels at least 15 pixels, as the headset's mockup has them.
- **Pictures**: `ui_essentials_draw_as_stored` draws both layouts with the mockups' values and
  `ui_essentials_states_as_stored` the other states (out lap, invalid, new best, shift, limiter, a locked wheel, mph),
  against `tests/golden/hud-essentials-*.png`; `ui_race_draws_as_stored` a race (racing on both targets, the lights,
  the finish, all the standings) against `tests/golden/hud-race-*.png`. Those pictures are SDL's software renderer's:
  its round shapes have slivers across them that the GPU's don't.
- **Small rounded shapes** (a shift light, a sector's groove, a pedal) set their corners' radius to half their
  thickness: RmlUi rounds a short bar with a larger radius into a point at one end.
- **The map's element**: `<hud-map>` (`ui::HudMapElement`, src/openac/ui/hud_map.h) is the host's own element, for
  what RML can't draw. It reads its context's model directly: `track.map` (`hud::TrackMap`: the layout's AI line
  from the start line round, at points every length/600 m, at least 2, and the start line's ends; made once a drive,
  and not bound), `track.position`, `lap.out_lap` and `lap.distance`, so a module with one reads `track` and `lap`.
  An area's map (free roam: `TrackMap::area`, docs/TRAFFIC.md) is drawn instead round the car (`track.here`,
  `track.heading`, `track.nearby`, not bound): a disc in the groove's color, the roads within its radius in the line's,
  the traffic as the race's small dots, the car at the middle, its heading up; made again each frame.
  It fits the line to its box at one scale, seen from above with the world's -Z up, and draws it as RmlUi geometry:
  mitred strokes and discs with a 1-pixel soft edge, since SDL's geometry has no antialiasing. Sizes are the
  mockup's in dp (groove 9, line 3, lap 4, car 6.5 with a 3 rim, tick 20 by 5 with a 1.5 rim). Its colors are RCSS
  properties of its own, set by the theme: `color` (the lap and the tick), `map-line-color`, `map-groove-color`,
  `map-car-color`, `map-car-rim-color` (tokens `hud.map-line` and `hud.map-groove`).

## The headset

- **The panel**: 1.5 m wide and 0.84 m high, 1.3 m ahead of the seat, its middle 0.03 m above the eyes
  (`kHudDrop`, headset.cpp). A top set at the panel's top (the lap's time 40 to 90 layer pixels down) is about 16
  degrees above where the eyes look ahead, clear of the road; lower, it crowds the middle of the view.
- **Speed and gear are off by default** on the headset: they cover the car's own gauges, which show the same. A
  package's headset layout leaves them out; the player can place them. The headset's modules also have RmlUi's
  theme `headset` on, for `@media (theme: headset)` in their styles.

## Drawing

RmlUi 6.3 (MIT), through a render interface of our own on SDL's 2D renderer: the renderer that draws the desktop
overlay and the headset's HUD canvas. That canvas is a 1280×720 quad layer whose alpha the runtime takes as
premultiplied, as RmlUi draws it.

The renderer covers RmlUi's basic set: geometry, textures, scissor, and transforms done on the CPU. That is all the
design asks for, since the halo is a font effect and a meter's track is a border and a background. RmlUi has no
`font-stretch`, variation axes or OpenType features, so the HUD's fonts are static instances cut from Archivo (width
125) and Inter, with tabular figures frozen in.

- **Code**: `ui::SdlRenderer`, `ui::Files` and `ui::System` (src/openac/ui/rml.h) are RmlUi's interfaces.
  `ui::Surface` is one context drawn into one target, with its data model (`ui::HudModel`). `ui::HudHost`
  (src/openac/ui/hud_host.h) is a target's HUD: its packages and their placed modules, a Surface each.
- **Fonts**: `assets/fonts`, made by `tools/hud-fonts.py` from google/fonts at a fixed commit. They are "Archivo HUD"
  (300, 600, 800) and "Inter HUD" (400, 500, 600, 700), cut to Latin-1 and General Punctuation, about 30 KB each,
  the launcher's "Archivo Item" (600, width 110), and "Archivo Word" (300 and 800, width 104) for choices shown as words.
- **Files**: RmlUi reads only under the folders `ui::Files` is given, with paths normalized first so a document's `..`
  can't climb out. The app's own files are `assets/`: in the source tree or beside the program on a PC, in the APK's
  assets on the Quest (read through SDL).
- **SDL's software renderer** copies textured triangles without blending them when the mode is premultiplied: its
  triangle blitter has no case for it. On that renderer `ui::SdlRenderer` turns textures and colors back to straight
  alpha. Where translucent triangles share an edge, that renderer also covers the edge twice and draws thin dark
  lines, which the GPU renderer doesn't.
- **The check**: the package `openac.check` (lap and delta; speed and gear) on its own layouts. `--hud-check` draws it
  over the view on a PC and on the headset's panel, with the drive's values. The test
  `ui_check_package_draws_as_stored` draws it on both targets with fixed values through SDL's software renderer and
  compares the pictures with `tests/golden/hud-check-desktop.png` and `hud-check-headset.png`;
  `ui_hud_model_binds_the_check` checks that changed values reach it.
- **Size**: RmlUi and FreeType add 3.05 MB to the Quest's `libmain.so` (6.20 to 9.25 MB) and to the APK.
- **Cost on the Quest 3** (Magione, the Abarth, space warp at 36 frames a second; the headset's log, every 5 s): the
  panel's CPU time, clearing it through submitting its 2D drawing, is 0.23 ms a frame with the debug numbers alone
  and 0.33 ms with the check document as well; RmlUi's own Update and Render are 0.056 ms of that (at most 0.36 ms
  in a frame). The document's first frame, which lays it out and makes its glyphs, takes 18 ms. The budget is 0.5 ms
  a frame.
