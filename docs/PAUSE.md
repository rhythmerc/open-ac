# Pause and results

Esc, a pad's Start or the left controller's menu button stops the drive where it is: the physics, the lap's clock and the
sound. The same again goes on. The screen is one RmlUi document (`assets/pause/pause.rml`, `ui::PauseView`) for the
window and the headset's panel (`@media (theme: headset)`).

## Pause

| | Does | Also |
|---|---|---|
| Resume | goes on | Esc, B |
| Back to the start | the car on its place, an out lap again | Backspace |
| Recenter (headset) | the seat under the head | holding the Meta button |
| Settings | the settings, in place of the session | |
| Controls (headset) | the controllers and what each part does, Automatic or Manual as the drive's gearbox ([DRIVING.md](DRIVING.md)): `assets/pause/controls-*.png` (tools/controller-art.py), the words at its lines' ends the document's | |
| Debug panel (headset, our own builds) | the ImGui panel with every setting (`headset_menu.h`), in pages (Drive, Display, Wheel); its Back returns here | |
| End session | the results. Without timing lines, and in a race, it says Exit, and leaves | |

Beside them, the session: the lap under way, or the best with how it compares, and the laps so far. In free roam, the
weather and the traffic instead (below).

In the headset the right controller's beam and the dot where it meets the panel are layers of their own over the panel
(`gt3r::xr::Session::show_pointer`): the panel does not cover them, and space warp, which is the eyes' layer's, does not bend
them.

The debug panel's button is there when the CMake option `OPENAC_DEBUG_PANEL` is on (the default). A release turns it off.
Its pages lay out in columns that scroll up and down; a row of buttons wraps at its column's side, and a slider's label
takes a line of its own when it leaves the slider less than a third. Nothing may run past a column's side: the panel
measures each column every frame (`HeadsetMenu::cut_off`, logged as `debug panel: cut off: ...`), and the unit test
`debug_panel_options_all_fit` draws every page with every option shown at the headset's panel size. Pictures:
`open-ac --pause-shot out.png --screen debug-drive|debug-display|debug-display-half|debug-light|debug-exposure|debug-wheel`. The
Controls page: `--screen controls|controls-manual --panel`.

## Free roam

Beside the buttons, while the settings are not shown, tabs: **Weather** and **Traffic** (Traffic only on a layout with
traffic lanes and a drive with traffic; else the Weather alone, under its name). They are the launcher's Mode screen's rows
(`assets/ui/weather.rcss`, the launcher's and the pause screen's both, and `<line-icon>`, `<ruler>` of
`ui/launcher_elements.h`), as the approved wireframe ("Free roam pause: weather and traffic tabs") has them. A race and a
hot lap have the session there as before, and no weather anywhere in the pause screen.

- **Weather**: Vanilla | Enhanced on the right of the tabs, then under the Enhanced weather, each the drive's from the next
  frame:
  - **Rain**, 0 to 100% of a downpour (`Drive::set_made_rain`; docs/RAIN.md): the clouds' rain, which the rain eases to
    over half a minute, the road wetting and drying as it always does (`light::step_rain`): nothing jumps to wet. The sky
    goes overcast while it rains, as the launcher has it (`light::cover_with_rain`).
  - **Storm** while it rains, in the Clouds' place (as in the launcher), 0 to 100%: lightning and thunder (`Drive::set_storm`;
    docs/RAIN.md "Storms").
  - **Clouds** while it doesn't, 0 to 100% of the sky (`Drive::set_made_cover`): the made weather's colours
    (`light::made_weather`) and the procedural clouds (`light::made_clouds`) made again at it; the cloud cache draws its
    cube again.
  - **Fog**, on the launcher's ruler, 12 to 0.5 km to see through (`Drive::set_fog_km`, `light::set_fog`).
  - **Wind**, near the ground, 0 to 60 km/h (`Drive::set_wind`; docs/PHYSICS.md "Wind"), the clouds' drift with it and no
    redraw of them.

  Under the game's weather (Vanilla) its name alone, with its sky's icon: a drive keeps the weather it was started with.
  Then the time of day, under either: **Time** on the launcher's day strip (`Drive::set_hours`, in quarters of an hour) and
  **Multiplier**, the clock's pace: Still, 1×, 10×, 60×, 600× (`Drive::set_time_speed`). Opening the pause screen again
  shows the clock where it has got to.

  **Vanilla | Enhanced** is not changed in a drive (2026-12-14): the game's weathers bring their cloud pictures to read
  and upload and the look's clouds and rain with them, more than a pause should do. In a headset a pick is kept for the
  next drive, which the launcher reads back ("Changes on restart" beside it while it differs from the drive's); a PC's
  drive keeps nothing for its launcher, so there the choice is shown as the drive has it, "Set in the launcher".
- **Traffic**: **Density**, Off, Light, Normal, Heavy, the drive's from now on (`Drive::set_traffic_density`,
  `traffic::Params::spacing`): a denser one puts more cars on out of sight (400 to 800 m off, as ever), a lighter one takes
  the farthest past 400 m away, one each half second, the rest left to drive on out of reach; Off wants none. A drive has as
  many traffic cars' slots as its starting density wants at most anywhere (docs/TRAFFIC.md), so a denser one than that is
  held to them until the next drive. Then **Active cars**, the cars the traffic is drawn as (their pictures, names, class
  and power; to read, not to change), and the lanes' credit (`lanes_credit`). A drive started with traffic Off has no
  traffic, so no tab.

The headset keeps all of it in `args.txt` for the next drive (`--rain` as the launcher starts one, the road wet already;
`--cloud-cover`, `--fog-km`, `--storm`, `--wind`, `--time`, `--time-speed`, `--weather-look`, `--traffic-density`, and no
`--traffic` for Off), and the Quest's launcher reads them back into its session when args.txt is newer than it (a cover while
dry: the session's own kept for when the rain stops). A drive that started in rain has no cover of its own beside overcast:
stopping the rain there leaves the sky at 100%. A PC's drive keeps them for its own session alone (the launcher's session
has its own).

Pictures: `--pause-shot out.png --screen roam` (Enhanced, dry: Clouds), `roam-rain` (Storm in its place), `roam-vanilla`,
`roam-traffic`, `roam-no-lanes`, `roam-settings` (the settings over free roam: View, Picture and, in a headset, Wheel),
`--panel` for the headset's.

## Online

A drive with others ([MULTIPLAYER.md](MULTIPLAYER.md)) doesn't stop under its menu: the others drive on and the links
are kept, so the menu is titled **Menu**, and our car coasts to a stop under it (the brake half on). Beside the buttons,
**Players** first, then Weather and Traffic in free roam: each player in the drive (the host first) with its car (red,
with "stand-in", when we lack it), the round trip we know to it (the host's to each guest; a guest's to the host), and
the lobby's **CODE** under them. Exit is **End drive for everyone** for the host (everyone back to the lobby) and **Back
to lobby** for a guest, both in red; there is no session's results screen online. A guest's Weather and Traffic are the
host's (MULTIPLAYER.md "Conditions"): a padlock beside the tabs, the sliders and choices held.

Pictures: `--pause-shot out.png --screen online-host | online-guest | online-guest-weather`.

## Settings

They apply at once, behind the screen.

| | PC | Headset |
|---|---|---|
| View | Camera, HUD, Mirrors | HUD, Mirrors, Always show controls tutorial, Lighting, Tonemapping |
| Assists | Transmission: Auto, Manual; ABS, Traction control: Off, Factory, On | the same |
| Picture | Lighting: Vanilla, Enhanced; Tonemapping: Filmic (ACES), Neutral (Reinhard); MSAA: Off, 2x, 4x, 8x; TAA; Reflections: Sky, Low, Medium, High; Grass and Bushes | Sharpen; Grass and Bushes; Dynamic Resolution; Minimum Resolution: 50, 60, 70, 80, 90%; Application Space Warp |
| Wheel | | Wheel turn; haptics, Motion: Steering force, Wheel lock, Tires, Road, Hits, Gear shifts, ABS; Stick: Tires, Road, Hits, Gear shifts, ABS |

- **Mirrors**: Basic is one picture for all of them; Perspective-Correct is each mirror's own reflection, and in the headset
  one for each eye.
- **MSAA and TAA** (a PC's) are apart: either, both or neither. TAA takes in the car too (its cabin and outline) only without
  MSAA, which smooths those edges itself (`PlayerSettings::taa_car`). A settings file from before they were apart
  (`"antialiasing"`) is read as it meant: TAA was TAA over 2xMSAA.
- **The headset's antialiasing** is not the player's: TAA over 2x MSAA, the car by MSAA alone (its 2x is enough in the
  cabin, and TAA there cost noticeable resolution), at a blend of 0.45, and while dynamic resolution draws smaller, TAA
  enlarges what is drawn to the eyes' size (docs/PLAN.md "Dynamic resolution", Upscaling); by eye in the Quest
  2026-12-15, the picture much the better for the 2x MSAA, steady enough at 0.45 at any size. Sharpen (on) is TAA's own
  sharpening (RCAS, docs/PLAN.md "Temporal upscaling"; the debug panel's RCAS): none while the eyes are drawn whole (the
  picture looks worse sharpened), growing as they are drawn smaller, all of it at 1.5 times; off, none. The headset
  compositor's sharpening is never asked for (it halos). The debug panel still has all of it: MSAA, TAA, Blend, Upscale, and TAA Auto (2x MSAA in TAA's place while
  dynamic resolution keeps the eyes below 0.8 of their size, docs/PLAN.md "TAA Auto"; `--taa-auto`, off).
- **Minimum Resolution** (shown with Dynamic Resolution on; 50% by default since 2026-12-19, 70% before: races still missed frames at the floor): the least dynamic
  resolution draws, of the resolution chosen, a side (`--least-resolution <percent>`, the debug panel's Least; the
  headset's menus do not show it, so the `--dynamic-least` its args.txt kept before, the default of then, is left alone); never below
  half of the headset's own (0.7 before, which held the choice of 60% too, at an eye size of 1 and less). At the eyes' 1.25 the
  least is 0.625 of it. Where the load needs less, frames go late at it rather than the picture softer. At 80% and
  up TAA Auto (below 0.75, off by default) never acts.
- **Reflections**: the reflection map's side, Low 128, Medium 256, High 512 texels (Sky: none, the sky alone); on a PC alone. In the headset it is 256, fixed (128 and 512 looked alike on the Quest; 512 cost more). The debug
  panel's finer choices show as the nearest above.
- **Grass and Bushes** (off by default in the headset, 2026-12-14: on the Quest it cost 2.1 ms of the frame at Magione,
  0.6 at Brands Hatch; on a PC on): off, a track's `ksGrass` meshes (`render::MeshSurface::grass`) are drawn in no pass: the eyes,
  shadows, reflections, mirrors, motion. They are still loaded. A quarter to a half of a stock track's triangles
  (docs/formats/assetto_corsa.md "ksGrass"); at Magione's start, the eyes' 428,000 triangles became 315,000 and the
  mirrors' 71,000 49,000, and from the car the grass looks much the same, the ground's own picture under it. On a
  new player's and as a new Quest install starts: on. `--grass on|off`.
- **Lighting** (2026-12-17; Enhanced by default, a new player's and a file's from before it): Vanilla lights the picture
  as Assetto Corsa does, Enhanced with open-ac's lighting (docs/LIGHTING.md "The switches": linear light, CSP's configs,
  headlamps, steady reflections, lamps on cars). It changes those switches alone (`light::Look::set_lighting`): the
  weather's clouds and rain are the weather's (the launcher's Mode, free roam's Weather), so it still rains under Vanilla
  lighting. Under Picture on a PC, View on the headset (no Picture tab there); in a drive it comes
  when its shaders are made, some seconds later on the Quest, the drive going on in the last lighting (`Drive::take_coming_look`,
  `ForwardRenderer::prepare_switches`: a thread of their own; before 2026-12-22 the drive stood still so long). Shown as Enhanced while
  any of its switches is on (a mixture from the debug panel or the arguments, kept until it is changed). Kept as
  `"lighting"` in `settings.json`, as the look's lines in the Quest's `args.txt`; `--preset` after it wins (the baseline's vanilla).
- **Tonemapping** (2026-12-22; Filmic by default): how Enhanced lighting bends the bright into what the display shows
  (docs/LIGHTING.md "Exposure"); under Vanilla greyed and not to be chosen, the choice kept. Filmic (ACES) is ACES's curve,
  by night without its toe; Neutral (Reinhard) is the light as it is, its white held. Below Lighting, at once in a drive (a
  curve chosen in the debug panel gives way to it). Kept as `"tonemapping"` in `settings.json`, as `--tonemapping neutral` in the
  Quest's `args.txt` (nothing for Filmic).
- **Always show controls tutorial** ("Useful for demoing"; off by default): the first drive's hints beside the wheel
  ([DRIVING.md](DRIVING.md) "Hints") every drive, not only until they have been seen (`--tutorial-always`).
- **Haptics**: a strength stands for all of its group (Tires: locking, spinning, sliding), shown as the strongest. 0 is off.
  Two profiles ([FEEL.md](FEEL.md) "Profiles"), each its own strengths: Motion's while the grips hold the wheel, Stick's
  while the stick steers (no Steering force or Wheel lock: a stick has no wheel to push). The pause screen opens on the
  one last driven with (`--pause-shot --screen wheel-stick`, the launcher's `--screen settings-wheel-stick`: Stick's).
- A setting left alone keeps what the debug panel or the arguments made of it, however fine.
- **Kept**: on a PC in `settings.json` in the player's folder (arguments win over it; `--shot` and `--report` runs don't
  read it). On the Quest in `args.txt`, with the debug panel's (android/README.md). A headset on a PC keeps none yet.

- **A new player** (2026-12-12): TAA alone (no MSAA), reflections of the sky (`launcher::PlayerSettings`'s own). On a PC
  without a `settings.json` yet. A new install on the Quest (2026-12-14, the user's own settings) starts with the headset's
  antialiasing (above), the eyes at 1.25 of the headset's size, Sharpen, Dynamic Resolution and Application
  Space Warp on with steady edges (margin 8), a texture bias of -1 under TAA, no debug HUD, the user's haptics (steering
  push 0.5, the far hand 0.54, lock-up, spin and slide cues 0.25, surfaces 0.23; Stick's: 0.35 and 0.3), Basic mirrors and Native upscaling
  (the debug panel's); reflections at 256, fixed. `saved_args` in `src/app/args_file.cpp`; an
  `args.txt` already there keeps its own. Reflections of the sky gave the Quest 3's dynamic resolution about a fifth
  more at a choke point in SRP's city (the user's measure). Mirrors were Perspective-Correct (and Stereo) until 2026-12-12: in a night drive at SRP with 40 cars of
  traffic, the eyes' dynamic size held 1.03 on average over 30 minutes with them and 1.22 over the 10 after the switch to
  Basic, the GPU at 640 MHz in both (the Quest 3's highest level for an app).

## Results

The session's best, how it compares with the best from before it (the gap round the lap, and by sector), and every lap.
Restart starts a new session from the car's place; Exit goes back to the launcher. The best laps and how they are kept:
[HUD.md](HUD.md), "Timing".

### A race's

Past the flag the player drives on for 5 s, then the view, the HUD and the sound fade to black over a second and the
drive ends. A drive the launcher started (on the Quest: the immersive view) leaves its results in the player's folder
(`race-results.json`, src/app/launched.h) and goes back to the launcher, which shows them on its panel or window. The
others still racing then are finished at their pace (docs/RACE.md "The race"). A drive started straight from the command
line shows them on black instead. On the left the player's
place of how many, their time after the winner (the winner: how far ahead of the second), the places gained or lost from the
grid, and their best lap, marked when it was the race's fastest. On the right every car: its place, name, the winner's race
time and the others' gaps to the winner (or laps down, or Last lap), its best lap (the fastest in blue), and the places it
gained (blue, a caret up) or lost (amber, down) from the grid. The player's row is lighter, with the map's blue dot. Past 12
cars the list scrolls (the right stick). Continue (the main button, focused) goes on: to the launcher's screens, or out of a drive without one; Retry starts the
same race again from the grid. A race together's results have no Retry, and Continue goes on to the lobby ("Continue to
the lobby"). The panel takes the pointer as a mouse or a finger.

## For a look at it

- Without a drive, on a made-up session: `open-ac --pause-shot out.png --screen <state> [--panel] [--size 1600x900]`; the
  states are in `src/app/pause_shot.h` (`race-pause`: a race's pause; `race-online`: a race together's results, on to the lobby; `race` and `race-finishing`: a made-up race's
  results).
- Over a drive: `--pause session | view | assists | picture | results` with `--shot`, in free roam also `weather` and `traffic`. In a headset also `wheel` and `debug`, and
  `--shot-panel <png>` writes the panel, which the eyes' picture doesn't have. `--point u,v` shows the beam to a point of the
  panel without a controller; only the headset's own capture has it (`adb exec-out screencap -p`).
- `tests/test_pause.cpp` uses it as a player would.
