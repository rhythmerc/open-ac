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
| `bodywork` | always | the center of gravity | `susp_travel_speed` |
| `horn` | while the horn is held (H; a pad's left shoulder) | the center of gravity | none |

From the game's common bank (`content/sfx/common.bank`, its paths in the `GUIDs.txt` beside it):

| Event | When | From | Its parameters |
|---|---|---|---|
| `surfaces/<sound>` | one at each wheel, while it touches a surface whose `surfaces.ini` `WAV` is `<sound>.wav` (grass, kerb, sand, gravel, extraturf, old, tyre_rolling) | the wheel's hub | `speed` |
| `collisions/track/hit` | once when the body hits the track or a wall | where it hit | `impact_speed`, `impact_angle` |
| `collisions/track/scrape` | while the body touches the track, and for 1 s after | where it touches | `speed`, `decay` |
| `collisions/car/hit` | once when another car hits it | where they met | `impact_speed`, `impact_angle` |
| `collisions/car/scrape` | while another car touches it, and for 1 s after | where they touch | `speed`, `decay` |

The car's other events (traction control, the door, a missed gear) do not play: the physics has no traction control,
no doors and no missed shifts.

- The game's audio guide (`sdk/audio/AC Audio Pipeline 1.9.pdf` in the install) gives each event's parameters and
  ranges: `air_pressure` is the air pressure on the car, set by the game between 0.8 and 1.5; `susp_travel_speed`
  runs from 0 to 1; a car's wind and wheel events go through the mixer's open-cockpit or closed-cockpit groups. It
  warns that an event's polyphony and priority, set wrong, make
  its sound stutter or drop out.
- `rpms`: the engine's rpm. `throttle`: the pedal, 0 to 1. `speed`: the car's speed over the ground, km/h.
  `drivetrain_speed`: the driven wheels' rim speed in km/h (the faster axle's). `air_pressure`: 1.1 (below). A
  parameter not listed here stays at its starting value from the bank.
- `air_pressure`: 77 of the install's cars cross from a recording named for the draft (`wind_draft_mono`) to the
  plain wind between 0.98 and 1.05, the wind's volume reaching full at 1.073; the other 101 do not use it. The game's
  wind alone on track is the plain wind at full volume (below): open-ac sets 1.1. The draft of another car is not
  modeled.
- `boost`: the turbo's boost, bar. `brake`: the pedal, 0 to 1. `inflation`: 1 (a whole tire; below 0.1 the bank
  plays a flat tire, below 0.05 its burst). `state`: 1 when the shift was to a higher gear, 0 to a lower one.
  `decay`: on the limiter, seconds since the engine was last at its limiter; on the scrape, since the body last
  touched. `susp_travel_speed`: the fastest of the four wheels' suspension travel, m/s (open-ac's choice of scale).
  A surface's `speed` is the car's; the scrape's is how fast the touching body slides. `impact_speed`: how fast the
  body met what it hit, km/h; `impact_angle`: between the car's travel and the surface it hit, degrees. `bov` and
  `bov_decay` stay at their starting values: no stock car places a recording on them, and the turbos' blow-off is a
  recording that plays once as `boost` falls into its range.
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
TYRES for the wheels and skids, SURFACES for the surfaces.

Each event also plays through the game's mixer groups, at their volumes: a car's bank routes each event's input into
one of the common bank's groups (formats/fmod_bank.md). The Abarth 500's interior engine through `grp_engine_int`
(-3 dB), its wind through `grp_wind_closed` (-4.5 dB), its wheels through `grp_wheel_closed` (-6 dB); the turbo
-10.5, the transmission -11.5, the surfaces -5 dB.

The physics reports the body's contacts (`sim/car_sim.h`): whether any of the body's points touches the track this
step, where, the fastest slide along it, and the strongest hit since the sound last read it (a point that did not
touch the step before, by how fast it approached). Another car touching it is told apart (docs/RACE.md "Contact"): it
plays the car's hit and scrape instead of the track's.

## Other cars

In a race the nearest four other cars within 150 m are heard (`--heard <n>`, 0 none), each from its own bank, from
outside it: `engine_ext`, `turbo`, `limiter`, `gear_ext`, `backfire_ext` and `skid_ext`, as above, from its pedals as its
driver gave them, placed where it is and with its Doppler shift. Not its wheels, wind or transmission, nor the common
bank's surfaces and hits. The banks make `turbo`, `limiter`, `gear_ext` and `skid_ext` for the player's own car, with
no panner (the BMW M4's and the Skyline R34's: none of them placed): another car's are placed as its `engine_ext` is,
or they would sound at full volume from everywhere at once (a turbo's whine and the blow-off, as if from one's own
car). Each kind of car's bank is read once when the race starts and only those events' recordings
kept (Brands Hatch with 11 kinds: 154 MB of 16-bit recordings, from 5.6 MB for the Abarth to 34.5 MB for the 787B,
read in 1.0 s on a PC); the cars of a kind share them.

✔ Heard where they are: on the grid at Brands Hatch Indy, the nearest car alone (the run with it heard less the run
without) is 5.9 dB louder in the right ear from `AC_START_11`, where it stands ahead and to the right, and 7.8 dB in the
left from `AC_START_10`, where it stands behind and to the left. As the field drives off ahead in a line, the lean
goes. At the start their wheelspin and backfires are the loudest of the race (a third of a second near full scale).
Mixing four cars costs too little to tell apart from a run without them on a PC. On the Quest, a race of 17 with four heard
mixes 50 to 60 voices in 0.6 to 1.0 ms a 20 ms block (at most 1.9), never late (the drive's log, `sound:` every 10 s).

## Where it comes from

The engine's emitter follows the car's `sounds.ini` `[ENGINE] POSITION`: `front` at the middle of the front axle,
`rear` 0.5 m ahead of the middle of the rear axle, none given at the center of gravity. Wind is at the center of
gravity, the backfire 0.5 m behind the middle of the rear axle, the wheels and skids at each hub.

The listener is the camera in the window (the driver's eyes in the in-car view), and the middle of the eyes in the
headset, its right ear along the head's own right and its face along the head's ahead (`sound/listener.h`). The rain's
sounds and the wipers' are placed about it too, from behind a little quieter (docs/RAIN.md "Where it is heard from").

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
  plays to its end. In an event started by something happening (a shift, a backfire, a hit) it also plays when it is
  in range as the event starts; in one that runs along (the engine, the turbo, the wind) only once its parameter
  moves into its range, so the turbo's blow-off sounds as the boost falls, not when the car appears.
- A skid stops after it has been silent for 0.5 s.
- A wheel's looping recordings start a quarter of the recording further on than the wheel before's (open-ac's own),
  so the four wheels are four sounds, not one sound four times over.
- An event with a timeline has a clock that starts at 0 when the event starts and runs in real time; its recordings
  start and stop as the clock enters and leaves their places on it. At its loop region's end the clock goes back to
  the region's start, and recordings there that play once start again (the last play rings to its end); not in an event
  started by something happening (a shift, a backfire), which plays through once and is done when its clock passes its
  last recording's end. Begun again before that (the throttle let go twice in a second), it starts over: what plays once rings on, what loops
  is stopped, as it has no end of its own. Many cars' backfires are looping pops on a timeline of mostly 1 to 2 s (the
  exterior's of 31 of the install's cars, the interior's of 38).
- A recording with an envelope rises from silence over its attack when it starts and falls over its release when it
  stops. One with random pitch is pitched up or down by up to its amount, chosen when it starts.
- The buses' filters on a recording's way out, from its own group to the event's master, each at its parameters'
  values: a low-pass at its cutoff (its resonance over the square root of 2 as the filter's Q: 1 has no peak); a
  three-band EQ as its middle gain, a low shelf at its low crossover by the low gain over the middle, a high shelf at
  its high crossover by the high gain over the middle (open-ac's form of the EQ). The filters are second-order, at
  the output's rate; their settings change once a frame.
- Fades placed on the timeline follow the event's clock (the common bank's surfaces fade in over their first 0.1 s
  and out over their last, at each pass of their loop).
- The Doppler shift: the emitter moves with the car, the listener with the camera or head; the speed of each along
  the line between them, times the event's Doppler scale, shifts the pitch at 343 m/s (between half and twice).
- A recording with a loop of its own (the bank's loop points) repeats that part; others repeat the whole recording.
- Each voice's gain and speed move smoothly from one mixed block to the next (straight across the block), and a
  stopped voice fades over one block, so a change never clicks.
- A voice's samples are read at its speed (the recording's rate over the output's, times the event's playback
  rate), straight between frames.
- The mix is 48 kHz stereo. SDL converts it to the device's format. Peaks above 0.9 are rounded off toward full
  scale (0.9 plus 0.1 times the hyperbolic tangent of how far over, in tenths), never past it.

Not yet: a recording that plays once in an event that runs along is let go as its parameter leaves its range, and rings to
its end at the level and pitch it had then, its fades no longer followed (the engine notes of the Porsche 911 RSR 2017, 911
GT1 and 935, up to 29 s, the next over them; the Mustang 2015's bodywork); the bank's effects of kinds 12 and 19, the
track cameras' wider distances (`camera_track.ini` `DISTANCE_SCALE`), the horn on the headset's own controllers, dirt (`common/dirt`), objects (`collisions/object`), and
other cars touching each other (only the player's car plays the car hit and scrape).

## Checking against the game

The game's own sound over one of the player's replays, recorded without being heard (`tools/ac-replay-sound.py`):
the replay played from race.ini's `[REPLAY]` (FILENAME the copy's name in the replay folder), F1 for the cockpit's
camera, the sound taken from a null sink. `--levels` sets cfg/audio.ini's levels for the run, so that one kind of
sound plays alone (`ENGINE=0,TYRES=0,SURFACES=0` for the wind); `--telemetry` runs a Python app of open-ac's own in
the game, writing the car's state each frame against the wall clock. `open-ac --sound-from` plays open-ac's sound
over that same state (`--levels` the same way, `--hold-parameters` an event parameter held), so the two are heard on
the same drive. A race with AI cars does not serve: its start waits for the player.

The Abarth 500 at Magione (a replay up to 106 km/h), each kind of sound alone at its level 1, the game's against
open-ac's over the same drive. How much louder the game's is, by speed (the engine by throttle, at 2500 rpm and up):

| | 50 to 110 km/h, by 10 km/h |
|---|---|
| Wind | +4, +4, +6, +5, +5, +4 dB |
| Tires (windows without a skid) | +1, +1, +3, +1, 0, -2 dB |
| Engine | +3.1 at full throttle, +6.5 at 0.7 (23 windows), +5.6 off the throttle |

- Relative to the engine at full throttle, the wind is within 1.5 dB of the game's and the tires within 2.4 dB.
  Before the measured curve shape (formats/fmod_bank.md), the mixer groups and the wind's `air_pressure`, the wind
  was 1 to 7 dB under the game's (more the slower) and the tires 16 to 31 dB over.
- The game's wind is the plain wind recording at full volume: its spectrum matches open-ac's with `air_pressure` from
  1.05 within 0.9 dB per third of an octave at 70 to 110 km/h, against 3.5 to 5 dB with the draft recording.
- The whole mix is about 3 dB under the game's.
- In the cockpit the game's interior engine, wind and tires are centered (left within 0.3 dB of right), where
  open-ac's lean by the emitter's side of the driver's eyes (the engine 4.3 dB to the right in the Abarth). open-ac
  keeps them placed, so in the headset they stay put in the car as the head turns.
- Below 40 km/h the game's recording with the engine, wind, tires and surfaces at 0 still holds a quiet sound (-58
  to -68 dB, flat up to 8 kHz) that open-ac has none of.

Driven by open-ac itself (`--follow`), the Abarth 500 on the Nordschleife at 180 km/h: the engine about 16 dB, the
wind 27 dB and the tires 29 dB under full scale, the mix's peaks 0.85, none rounded off. Through the Karussell, the
skid at each wheel starts and stops with the wheels' loads (8 to 15 times over 9 s), and the kerb's sound on the
line's edge starts as a wheel touches it.

## Running

- The window and the headset play the car's sounds. `--mute` turns them off. A run that writes a screenshot
  (`--shot`) plays none.
- `open-ac --sound-sweep <car folder> <out.wav> [--sweep-rpm <top>]` writes the car's sounds over a scripted run
  into a WAV file: the rpm rising from the car's idle to its limiter (`engine.ini` MINIMUM and LIMITER; or to the
  given top) at full throttle over 5 s, held for 1 s, then falling back off the throttle over 3 s, up a gear at 2 s
  and down one at 7.5 s, the horn from 8 to 8.8 s. With
  `--sound-hold <rpm>,<throttle>` it holds that rpm and throttle all along instead. The run is heard first from the driver's seat, then from 8 m off the car's left. It
  prints each half's peak and loudness and how many recordings each event started. A drive prints the same count
  when it ends.
- `open-ac --bank <file.bank> --bank-values rpms=6000,throttle=1` lists what each event plays at those values.
- A drive without a window (`--report <s>`, `--place <m along the AI line> --follow <km/h>` to have it drive the
  line itself) writes the sound heard from the driver's eyes with `--sound-out <wav>`, each event's gain and Doppler
  shift each frame with `--sound-trace <csv>`, the game's levels from `--levels`; `--frame-rate <hz>` steps it in
  frames as a screen or headset would.
  After it the sounds are stopped and let ring out, and any voice still playing is told (`voices still playing`: one
  that nothing would ever stop). ✔ None after a race of 120 s at Highlands short, an R8 Plus or a Miata against seven
  cars whose backfires loop; after 50 s at Magione in each of the install's cars against two of its kind; nor after rain
  and a storm that stop, or traffic hit.
- `open-ac --sound-from <telemetry.csv> <car folder> <out.wav> [--from-wall <s>] [--seconds <s>]` plays the car's
  sounds over a recorded drive (above).
- To run without making a sound: `SDL_AUDIODRIVER=dummy`.
