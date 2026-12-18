# Driving

`open-ac --track <track> --car <car>` puts the car on the first grid spot. C switches the camera: behind the car, the
driver's seat (`--cockpit` starts there; the car's `DRIVEREYES`, tipped by its `ON_BOARD_PITCH_ANGLE`; `--fov <degrees>`
its view's height, else 1 radian), free (WASD,
Q/E down and up, the mouse held to look, Shift faster). The keys drive unless the camera is free.

| | Keyboard | Pad | Quest controllers |
|---|---|---|---|
| Throttle | Up | right trigger | right trigger |
| Brake | Down | left trigger | left trigger |
| Steer | Left / Right | left stick | both grips held: turn the controllers like the wheel; else the left stick |
| Handbrake | Space | X (left face button) | X |
| Reverse (automatic: held, taken from below 1 m/s) | R (a switch) | B (right face button), held | B, held |
| Up a gear (manual) | E | B | B |
| Down a gear (manual; from neutral into reverse below 1 m/s) | Q | A (bottom face button) | A |
| Back to the grid spot | Backspace | | |
| Headlamps: off, on, high beams ([LIGHTING.md](LIGHTING.md#headlamps-srcopenaclightheadlampsh)) | L | Y (top face button) | Y |
| The wipers' speed: Auto, Off, Slow, Fast ([RAIN.md](RAIN.md)) | | left stick click | left stick click |
| Pause ([PAUSE.md](PAUSE.md)), and back | Esc | Start | left controller's menu button |

The seat is recentered on the head from the pause screen's Recenter, or by holding the Meta button (the headset's own).

The gearbox is automatic unless the player's Transmission is Manual (the launcher's and the pause screen's Assists,
`--transmission manual`; one setting for every car). Automatic: B held at a standstill (below 1 m/s) puts it in reverse, and the triggers are throttle and
brake there; let go, it is in neutral until the throttle drives on forward. A does nothing. Manual: B up a gear, A down
one, down from neutral into reverse only below 1 m/s. The clutch is automatic in both; on a race's grid the car stands in
first with it down until the lights go out (docs/RACE.md "The start"). The window's title shows the
speed, the gear, the rpm and the clutch. The steering wheel in the car turns with the steering, by the car's
`STEER_LOCK` each way at full lock.

ABS and traction control are the car's own by default (Factory: where its electronics.ini has them); the player
chooses them in the same Assists for every car, `--abs` and `--tc` for a drive: `off`, `factory` or `on` (one for any
car): docs/PHYSICS.md "Electronics". Changed from the pause screen they take hold at once.
Stick Steering Assist, in the same Assists, is the stick's assist's strength (below; docs/PAD_STEERING.md): 0 to 100%,
50% by default, `--stick-assist <percent>` for a drive.

A stick or the keys steer through an assist (`sim/pad_steering.h`, docs/PAD_STEERING.md: Advanced Gamepad Assist's
method), so the wheels move as hands would turn them:
- The stick reads nothing over its first 8%, then rises from zero (no step) to full, finer near the middle (its travel
  to the power 1.4), smoothed: the wheel in the car turns over, never jumps.
- Slow (under about 7 km/h) and backing up, the stick's range is the full lock. From about 22 km/h a full stick turns
  the front tires to 95% of their slip angle of peak grip (`FRICTION_LIMIT_ANGLE`): as hard as they can and no harder.
  As the car oversteers that winds back, but never past straight: held into a turn, the wheels stay turned into it.
- Countersteering reaches just past the rear axle's way; with the stick centered the wheels turn part way into a slide
  by themselves, less the car's rotation, giving way as the stick moves.

The motion wheel (both grips held) is the angle itself: no dead zone, no easing. So are `--steer` checks. When the
hands let go, the wheels return to straight ahead of the car (easing, a time constant of 0.1 s) and stay straight until
the stick moves past its dead zone; only then does the stick's assist steer again.

## In a headset

`open-ac --track <track> --car <car> --xr` (a VR build; the Quest app, android/README.md): the driver's seat, the
head's own movement on top of it, centered on the head when the drive starts. The car's whole motion moves the seat
(its pitch and roll too). Holding both grips turns the controllers into the steering wheel: a turn of the hands of
half `--wheel-degrees` (90 to 360, 360 by default: two arms turn no further; 180 degrees each way; at most the car's own turn, twice its
`STEER_LOCK`) is the car's full lock, and the wheel in the
car turns as far as the hands do, stopping where they pass that range (and from there back to straight when they let
go). Not holding the wheel, the left controller's stick steers, through the stick's assist (docs/PAD_STEERING.md). A panel over the dashboard shows the HUD (the lap
and delta, the times and sectors; `--no-hud` leaves it out) and under it the debug HUD: the lap, the speed, gear, rpm
and clutch, and the frame rate and times (`--no-debug-hud` leaves it out). HUD.md.

The left controller's menu button opens the settings panel (and closes it); the drive is paused while it shows. The
right controller points at it and its trigger clicks (A too, while pointing); its stick scrolls the lists. The left
stick and A also move between and press its controls.
- The car and its skin, the track and its layout, the weather, the time of day (8:00 to 18:00) and the lighting (as
  AC draws, or linear light), from what is in the content folder beside the track. Restart reads that drive while the
  one before stays in view, then drives it from its start; the Quest app writes it into `args.txt`, for the next start.
- At once: the HUD and the debug HUD on or off, each on its own, the mirrors (`--no-mirrors` starts with them off) and how they are drawn
  (Perspective: each its own reflection, the car in it, `--mirror-perspective`; Stereo: for each eye,
  `--mirror-stereo`; either, both or neither), space warp, the upscaling (Native, Quality, Balanced, Performance: how much of the
  resolution is drawn, `--render-scale`), dynamic resolution (Dynamic res, `--dynamic-resolution`: the eyes drawn smaller
  while the frame rate would drop, the resolution chosen the most), the motion wheel's turn (`--wheel-degrees`; never more than the car's
  own, twice its `STEER_LOCK`) and the display's refresh. On Restart: the resolution (`--eye-scale`), which starts the
  headset's session again and reads the drive again. The Quest app writes these into `args.txt` too, when the panel
  closes.
- Reset car (Backspace on the keyboard; the pause screen's Back to the start), Recenter.

### Hints

The first drive in the headset shows how to drive, beside the car's steering wheel (its `STEER_HR`, else `STEER_LR`:
the rim measured from its vertices as the car is read, `Drive::steering_wheel`), each a picture layer of its own over
the eyes (`gt3r::xr::Session::show_picture`; no lighting, no space warp), facing the head:
- "Hold grips and turn to steer" above the wheel, and beside its 10 and 2 o'clock a controller each, its grip lit. A
  controller fades while its grip is held and comes back when it is let go. Both held: gone for good.
- With the manual gearbox, then (0.6 s later, only while both grips hold the wheel) the right controller at 2 o'clock,
  B and A lit, "B Upshift / A Downshift" over its outer top: gone for good at the first change of gear, either way.
- Then, 0.6 s later and only while both grips hold the wheel, Brake at 10 o'clock and Throttle at 2, the controllers'
  triggers lit, the words over their tops, outward. Each is gone for good at its trigger's first press.

Each controller is about as wide as a real one (10 cm; the pictures at 3.8 pixels a millimetre), the words to that
scale (the line's letters 2 cm high); they fade in over 0.25 s and out over 0.12 s.

The logic is `controls_hints.h` (its unit test `controls_hints_follow_the_hands`); the pictures are
`assets/hints/*.png`, made by `tools/controller-art.py` from Meta's Touch Plus line art (design/controllers: Meta Quest
Hardware Art, used under its terms to show the product's controls). Once the steering's and the pedals' are done,
`--tutorial-seen` is kept in `args.txt` and they do not show again; once the gears' is, `--shift-tutorial-seen`. A player
who learned in an automatic and drives a manual later gets the gears' hint alone, once the wheel is held. The pause
screen's Always show controls tutorial (`--tutorial-always`) shows them all every drive (the gears' in a manual).

`--menu-shot <png>` (with `--track` and `--car`; any build) draws the panel, open on that drive, into a picture of its
canvas's size, without a headset.

The headset's picture: `--msaa 1|2|4|8` (2 by default), `--eye-scale 0.7..1.3` of its recommended size (1 by default),
`--render-scale 0.25..1.5` of that drawn (1 by default),
`--taa-sharpen 0..1` (TAA's sharpening, 1 by default: docs/PLAN.md "Temporal upscaling"), `--refresh`,
`--foveation 0..3` (fewer pixels shaded towards the edges, where the headset has it) and `--space-warp` (frames at half
the refresh, the headset making the ones between from each frame's motion and depth).

For checks: `--throttle 0..1` and `--steer -1..1` hold inputs; `--report <seconds>` drives that long without a
window and prints the car's state every half second.

## The loading screen

In a headset the drive is read on a thread of its own while the session starts, so the headset shows something from its first
frame on (`src/app/loading_screen.h`): a dark blue floor 1.2 m under the eyes, paler into the distance with low mist
drifting on it, and the night beyond, meeting in a soft horizon all the way round (`shaders/loading.frag`), with the logo and a
turning spinner ahead at eye level, each a layer of its own.

- The uploads and the renderer's pipelines that follow are on the GPU's thread, as the screen's frames are: the engine calls
  the screen between a model's parts (`GpuContext::set_meanwhile`, a part of 16 MB at most), and it draws a frame when the
  last is 28 ms old. The log has how many it drew and the longest one took (the spinner stood still for it).
- Then the drive's own frames show under it: covered whole for the first 0.2 s, the logo fades, the night clears to a fog of
  its color about the eyes, and the fog opens outward, its face going from the cockpit to the road, the distance and last the
  sky (`Drive::set_fades`): 1.6 s in all. Its dark blue turns to the weather's fog color over the first half second of that
  (`LoadingScreen::kTurning`), so the way in ends in the color the way out begins in. The sound comes up with it, the HUD over its last third, the controls' hints after
  it. The drive runs from its first frame.
- Leaving is the same the other way: the fog closes in and goes to black over a second, after a race's flag (docs/PAUSE.md),
  when the player chooses Exit (the drive stays paused under it) and when an online host ends the drive. `--exit-after <s>`
  presses Exit so long into a drive, to look at it (with `--pause session`: in the pause screen).
  The sky goes with the fog, in its color; `--fade-sky off`: it goes dark sooner than the fog, gaps of it showing. The debug
  panel's Fades has the two to compare, and plays the ways in and out over the paused drive.
  The pause screen and the debug panel stay hidden until a fade is over.
- The seat is centered when the loading screen begins, and again as the drive does when the player looks at the logo then
  (within about 10 degrees), where they have settled meanwhile.
- `--loading-hold <s>` keeps it at least so long, to look at it. A run with `--shot` goes straight to the drive.
- Its pictures: `assets/loading/*.png`, made by `tools/loading-art.py` from `design/logo`.

