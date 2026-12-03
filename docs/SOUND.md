# Sound

The car's sounds come from its FMOD Studio bank (`sfx/<car>.bank`; the format in formats/fmod_bank.md), played by
open-ac's own mixer on SDL's playback device. `sound/car_sound.h` turns the car's state into each event's parameter
values every frame; `formats/fmod/events.h` says which recordings play at those values, how loud and at what pitch;
`sound/mixer.h` plays them.

## What plays

| Event | When | From | Its parameters |
|---|---|---|---|
| `engine_int` | the listener in the car (the in-car view, the headset) | the engine | `rpms`, `throttle` |
| `engine_ext` | the listener outside (chase and free views) | the engine | `rpms`, `throttle`, `Distance`, `Event Cone Angle` |
| `transmission` | always | the engine | `drivetrain_speed`, `throttle` |
| `wind` | always | the center of gravity | `speed`, `air_pressure` |
| `turbo` | always | the engine | `boost` |
| `limiter` | while the engine is within 30 rpm of its limiter (`engine.ini` LIMITER), and for 1 s after | the engine | `decay` |
| `gear_int`, `gear_ext` | once on each change of gear, in the car and outside | the engine | `state` |
| `backfire_int`, `backfire_ext` | once when the throttle is let go (see below), in the car and outside | 0.5 m behind the rear axle | `throttle` |
| `wheel` | always, one at each wheel | the wheel's hub | `speed`, `brake`, `inflation` |
| `skid_int`, `skid_ext` | while the tire slides (see below), one at each wheel, in the car and outside | the wheel's hub | none |

The car's other events (bodywork, the horn, traction control, the door, a missed gear) do not play yet.

- `rpms`: the engine's rpm. `throttle`: the pedal, 0 to 1. `speed`: the car's speed over the ground, km/h.
  `drivetrain_speed`: the driven wheels' rim speed in km/h (the faster axle's). A parameter not listed here stays at
  its starting value from the bank (`air_pressure`: 0.8 on the Tatuus).
- `boost`: the turbo's boost, bar. `brake`: the pedal, 0 to 1. `inflation`: 1 (a whole tire; below 0.1 the bank
  plays a flat tire, below 0.05 its burst). `state`: 1 when the shift was to a higher gear, 0 to a lower one.
  `decay`: seconds since the engine was last at its limiter.
- `Distance`: from the listener to the emitter, m. `Event Cone Angle`: the angle between the car's ahead and the way
  from the emitter to the listener, degrees (0 in front, 180 behind).
- The bank is the one `.bank` file in the car's `sfx` folder. Its events are found by their paths in `GUIDs.txt`
  (`event:/cars/<car folder>/<event>`), the one beside the bank, else the game's `content/sfx/GUIDs.txt`.

A backfire: once the throttle has reached `sounds.ini` `[BACKFIRE]` TRIGGERGAS, letting it go to MAXGAS or less
with the engine between MINRPM and MAXRPM plays one. Without those keys: 0.8, 0.4, 3500 and 15,000 rpm.

A skid (open-ac's own rule): how far a tire is past its grip is the length of (its slip ratio over 0.1, its slip
angle over its tire's angle of peak grip); the skid is silent up to 0.8 of that and full from 1.6. It is louder the
more the tire is loaded, full once its load is `[SKIDS]` ENTRY_POINT of its share of the car's weight at rest (0.45
without the key), and scaled by MIX_VOLUME (0.7 without it).

Each kind of sound is scaled by the game's levels in `cfg/audio.ini` `[LEVELS]` beside the game's content folder:
MASTER for all, ENGINE for the engine's, transmission, turbo, limiter, gear and backfire events, WIND for wind,
TYRES for the wheels and skids.

## Where it comes from

The engine's emitter follows the car's `sounds.ini` `[ENGINE] POSITION`: `front` at the middle of the front axle,
`rear` 0.5 m ahead of the middle of the rear axle, none given at the center of gravity. Wind is at the center of
gravity, the backfire 0.5 m behind the middle of the rear axle, the wheels and skids at each hub.

The listener is the camera in the window (the driver's eyes in the in-car view), and the middle of the eyes in the
headset, its right ear along the head's own right.

An event whose master bus has a 3D panner is placed in space:
- Its volume falls with distance by the panner's rolloff, between its least and greatest distance. Linear: from full
  to none. Linear squared: that share squared. Inverse: least distance over distance. Inverse tapered: the inverse,
  but never above the linear squared.
- It sounds from the side it is on, equal-power across the ears, centered at full volume on both. The wider it
  sounds the less it leans to one side: its width is the larger of the panner's least extent and the angle its sound
  size covers from the listener, and a source 360 degrees wide does not lean at all.

An event without a panner sounds the same anywhere.

These are open-ac's own rules, from what the bank's numbers mean, not yet checked against the game's sound.

Pitch is checked against the game. The Tatuus idling on the grid (1250 rpm, its `engine.ini` MINIMUM), recorded
from outside the car, and open-ac's `engine_ext` at 1250 rpm and no throttle have the same spectral peaks (41.7,
71.8, 83.5, 167.0 and 640.9 Hz). Both play `ext_fa01_off_2000` at 1250 / 2000 of its speed: a recording plays at
its own pitch at its reference value and in proportion to the parameter, with no floor.

## Playing the recordings

- A looping recording starts when its parameter enters its range, at its start offset, and keeps playing while it is
  in range, at the volume and pitch the event gives each frame. It stops when the parameter leaves the range.
- A recording that plays once starts when its parameter enters its range, if its trigger probability allows. It
  plays to its end.
- An event with a timeline has a clock that starts at 0 when the event starts and runs in real time; its recordings
  start and stop as the clock enters and leaves their places on it. At its loop region's end the clock goes back to
  the region's start, and recordings there that play once start again (the last play rings to its end). An event
  started once (a shift, a backfire) is done when its clock passes its last recording's end.
- A recording with an envelope rises from silence over its attack when it starts and falls over its release when it
  stops. One with random pitch is pitched up or down by up to its amount, chosen when it starts.
- The Doppler shift: the emitter moves with the car, the listener with the camera or head; the speed of each along
  the line between them, times the event's Doppler scale, shifts the pitch at 343 m/s (between half and twice).
- A recording with a loop of its own (the bank's loop points) repeats that part; others repeat the whole recording.
- Each voice's gain and speed move smoothly from one mixed block to the next (straight across the block), and a
  stopped voice fades over one block, so a change never clicks.
- A voice's samples are read at its speed (the recording's rate over the output's, times the event's playback
  rate), straight between frames.
- The mix is 48 kHz stereo. SDL converts it to the device's format. Peaks above 0.9 are rounded off toward full
  scale (0.9 plus 0.1 times the hyperbolic tangent of how far over, in tenths), never past it.

Not yet: the bank's effects (low-pass filters on some cars' groups), `common.bank` (surfaces, collisions), the
turbo's blow-off, the track cameras' wider distances (`camera_track.ini` `DISTANCE_SCALE`), and other cars.

## Running

- The window and the headset play the car's sounds. `--mute` turns them off. A run that writes a screenshot
  (`--shot`) plays none.
- `open-ac --sound-sweep <car folder> <out.wav> [--sweep-rpm <top>]` writes the car's sounds over a scripted run
  into a WAV file: the rpm rising from the car's idle to its limiter (`engine.ini` MINIMUM and LIMITER; or to the
  given top) at full throttle over 5 s, held for 1 s, then falling back off the throttle over 3 s, up a gear at 2 s
  and down one at 7.5 s. With
  `--sound-hold <rpm>,<throttle>` it holds that rpm and throttle all along instead. The run is heard first from the driver's seat, then from 8 m off the car's left. It
  prints each half's peak and loudness and how many recordings each event started. A drive prints the same count
  when it ends.
- `open-ac --bank <file.bank> --bank-values rpms=6000,throttle=1` lists what each event plays at those values.
- To run without making a sound: `SDL_AUDIODRIVER=dummy`.
