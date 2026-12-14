# Driving

`open-ac --track <track> --car <car>` puts the car on the first grid spot. C switches the camera: behind the car, the
driver's seat (`--cockpit` starts there; the car's `DRIVEREYES`, tipped by its `ON_BOARD_PITCH_ANGLE`; `--fov <degrees>`
its view's height, else 1 radian), free (WASD,
Q/E down and up, the mouse held to look, Shift faster). The keys drive unless the camera is free.

| | Keyboard | Pad | Quest controllers |
|---|---|---|---|
| Throttle | Up | right trigger | right trigger |
| Brake | Down | left trigger | left trigger |
| Steer | Left / Right | left stick | left stick, or both grips held: turn the controllers like the wheel |
| Handbrake | Space | A (bottom face button) | A |
| Reverse (toggle; taken when slow) | R | B (right face button) | B |
| Back to the grid spot | Backspace | | |
| Headlamps: off, on, high beams ([LIGHTING.md](LIGHTING.md#headlamps-srcopenaclightheadlampsh)) | L | Y (top face button) | Y |
| The seat recentered on the head | | X, left stick click | X, left stick click |
| Pause ([PAUSE.md](PAUSE.md)), and back | Esc | Start | left controller's menu button |

The gearbox and clutch are automatic. The window's title shows the speed, the gear, the rpm and the clutch. The
steering wheel in the car turns with the steering, by the car's `STEER_LOCK` each way at full lock.

A stick or the keys steer through an assist (`sim/pad_steering.h`), so the wheels move as hands would turn them:
- The stick reads nothing over its first 8%, then rises from zero (no step) to full, finer near the middle (its travel
  to the power 1.4).
- What it reads moves at most center to full in a fifth of a second, then eases in: the wheel in the car turns over,
  never jumps.
- Slow (under about 10 km/h) and backing up, the stick's range is the full lock. From about 36 km/h it is about the
  way the front axle is going: full stick 95% of the front tires' slip angle of peak grip (`FRICTION_LIMIT_ANGLE`) to
  that side of it, so a full stick turns as hard as the tires can and no harder. Between the two, a blend.
- The stick's middle points the front wheels straight ahead of the car while the rear tires grip, so letting go of the
  stick out of a turn straightens the wheels without swinging past. When the rear slides (from 0.8 of its tires' slip
  angle of peak grip, fully from 1.2) the middle points them along the front axle's way: in a slide they turn into it
  by themselves. The stick off its middle follows the axle's way as far as it is off.

The motion wheel (both grips held) is the angle itself: no dead zone, no easing. So are `--steer` checks. When the
hands let go, the wheels return to straight ahead of the car (easing, a time constant of 0.1 s) and stay straight until
the stick moves past its dead zone; only then does the stick's assist steer again.

## In a headset

`open-ac --track <track> --car <car> --xr` (a VR build; the Quest app, android/README.md): the driver's seat, the
head's own movement on top of it, centered on the head when the drive starts. The car's whole motion moves the seat
(its pitch and roll too). Holding both grips turns the controllers into the steering wheel: a turn of the hands of
half `--wheel-degrees` (90 to 900, 360 by default: 180 degrees each way; at most the car's own turn, twice its
`STEER_LOCK`) is the car's full lock, and the wheel in the
car turns as far as the hands do, stopping where they pass that range (and from there back to straight when they let
go). The stick turns it by the car's own lock (`STEER_LOCK` each way). A panel over the dashboard shows the HUD (the lap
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
- Reset car (Backspace on the keyboard; the pause screen's Back to the start), Recenter (as X).

`--menu-shot <png>` (with `--track` and `--car`; any build) draws the panel, open on that drive, into a picture of its
canvas's size, without a headset.

The headset's picture: `--msaa 1|2|4|8` (2 by default), `--eye-scale 0.7..1.3` of its recommended size (1 by default),
`--render-scale 0.25..1.5` of that drawn (1 by default),
`--sharpening 0|1` (1 by default: the headset sharpens the picture as it shows it, where it can), `--refresh`,
`--foveation 0..3` (fewer pixels shaded towards the edges, where the headset has it) and `--space-warp` (frames at half
the refresh, the headset making the ones between from each frame's motion and depth).

For checks: `--throttle 0..1` and `--steer -1..1` hold inputs; `--report <seconds>` drives that long without a
window and prints the car's state every half second.
