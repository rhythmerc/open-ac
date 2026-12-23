# Steering feel

What the driver feels through the steering wheel: one model of the force at the wheel, for two outputs.

- **A force-feedback wheel.** The desktop is the main test bed (a Logitech G920 for now); the same wheel plugged into
  the Quest is the check there.
- **The Touch controllers' vibration**, held as the motion wheel in the headset. Vibration cannot push the hands, so it
  stands in for the force with cues: the force building and falling away, the wheel's lock, the road. With the
  controllers' stick steering, the cues of the car alone ("Profiles").

Both the force's own cues (the load building in a corner and falling away as the front tires pass their peak) and the
tactile ones (kerbs, surfaces, bumps, slides, impacts) are to be tried; neither is ranked until they are felt.

## Plan

1. **The controllers' waveforms** (done; measured below). The engine's `xr::Session` plays a waveform on each hand where the
   runtime takes one (Meta's `XR_FB_haptic_pcm`: each controller's own sample rate, samples queued after what
   plays), and the plain vibration (an amplitude and a frequency) anywhere. The app makes the waveforms from the
   simulation's steps and keeps a little queued ahead (`VibrationTest::kAhead`, 60 ms): one amplitude a frame would
   be 28 ms coarse at 36 frames a second, coarser than a kerb at speed. The panel's **Vibration test** (under Wheel
   turn) plays tones, sweeps and clicks on either hand, as a waveform or as the plain vibration, and says what the
   runtime offers: to feel the actuator's answer over frequency before any cue is designed on it. Each signal plays
   three ways, to compare: as a waveform, as parametric vibration (`XR_EXT_haptic_parametric`, which Meta recommends:
   amplitude and frequency points every 10 ms streamed in frames, the clicks as the runtime's own at a chosen
   sharpness; `feel::parametric_piece`), and as the plain vibration.
2. **The wheel's lock**, the first cue (in progress): the parametric click (sharpness 0.5) on both hands as they reach
   the lock, again once they are 3 degrees back inside; past it, a push felt while the hands turn on away from the
   middle (with how fast: from 10 degrees a second, full at 90, as the square root between; nothing while they hold
   still or turn back), at 80 Hz, on the hand on the side they turn to (the other half as much, the panel's Other
   hand), from 0.25 at the lock to full 30 degrees past. Nothing before the lock. The panel's Lock cue and Strength
   (`feel::WheelLockCue`). Sent as one parametric
   stream a hand (`feel::ParametricStream`): topped up each frame to 2.75 of the runtime's frames ahead, a click
   starting the stream over so it is felt at once. On the G920, the stop as a force.
   Felt: the click lands with the wheel's stop. A steady vibration past the lock, held while the hands rested there,
   was annoying and hard to read, and hid the click on taking hold past the lock; the push only while the hands
   move into it, on their side, reads as resistance. The other hand at a fifth fell under the felt floor (0.03) for most pushes, so
   the resistance read as one hand's; both hands meet it, at half on the hand away from the turn. Within the lock the push is to be the rack's force (step 3),
   not a constant. A warning rising over the last 20 degrees before the lock was too busy against the other cues; the
   click and the push past the lock, with the steering's own push before it, tell enough.
3. **The rack's force** (in progress): each front tire's lateral force times its trail (the tire's own, which falls
   to nothing at the peak of its grip, and the steering axis's from the suspension's hardpoints), through the steering
   ratio, summed: `CarState::steering_torque` (docs/PHYSICS.md, "Steering's force"). On the test car at 60 km/h it
   peaks at about 8 N m with the front tires at 3.6 degrees of slip, then falls a quarter while their force still
   grows; the BMW M3 E30 at a parking-lot crawl, 3 to 15 N m. `--report` prints it with the trails and slip angles.
   To the controllers (`feel::steering_push`, the panel's Steering push, Strength and Frequency), at 80 Hz (55 to 200)
   on the hand the torque pushes against (the other as the lock's), straight with the torque from nothing to 0.2 at
   8 N m and full strength (0.35: at most 0.07, felt from about 3.5 N m), whatever the hands do. Each hand feels the stronger of this
   and the lock's. Out to the wheel as a force.
   Felt: the push only while the hands turned against the torque told nothing useful; the torque's own level, held
   through the corner, at a third of the strength, felt much better.
   **The car's own level, and going light.** At 8 N m for every car, the push tells little of the front tires' slip
   angle in a car that steers heavier: the Mazda MX-5 ND, measured (`--report`; the AI round Magione for 150 s, and the wheel turned in steadily on
   the test ground's `pad`, all tarmac): its torque passes 8 N m with the front tires at a quarter of their grip and
   reaches 13.5, so the push sat at its top 41.5% of the moving time; and from half the grip to the peak the torque is
   level (about 12 N m at 30 to 50 km/h), falling only 7 to 9% past it (the tire's own trail is gone by then, the
   steering axis's 27 mm stays, and the lateral force holds). So now:
   - The push is full at the car's own level at its speed (`openac/feel/torque_levels.h`, the panel's Car's own level,
     `--no-push-car-level`), never under 8 N m. Measured as the drive loads, on flat ground: from 40, 70, 100, 140,
     180, 230, 280 and 330 km/h (the wheels rolling, in the gear the speed wants) the car is held at the speed, 2 s
     straight, then the wheel turned in so that the front tires' grip used rises 0.12 a second to 1.3; the level is the
     most torque, smoothed over 0.2 s, with the front tires within their grip (`feel::CarTorqueLevel`), kept at the
     speed the car was at when it made it: a car started past its top speed slows, and its level is then one at a
     speed it reaches. Speeds closer than 5 km/h, the first kept; between speeds, straight between; past the last, the
     last's. 110 to 170 ms a car on the PC.
     Against what the AI's laps reach (most within their grip, smoothed the same), in N m:

     | Car | Measured (40 / 180 km/h) | Magione's laps | Spa's laps |
     |---|---|---|---|
     | Abarth 500 | 16.8 / 15.9 | 17.9 | 21.1 |
     | Mazda MX-5 ND | 12.2 / 11.1 | 12.8 | 15.6 |
     | Toyota GT86 | 18.8 / 17.7 | 19.9 | 23.6 |
     | BMW M3 E30 | 27.6 / 24.8 | 29.0 | 32.2 |
     | Porsche 911 GT3 RS | 38.7 / 37.5 | 41.5 | 47.6 |
     | KTM X-Bow R | 9.3 / 9.9 | 10.2 | 14.1 |
     | Lamborghini Huracán GT3 | 16.6 / 19.3 (24.3 at 330) | 18.8 | 28.0 |
     | Ferrari SF15-T | 19.4 / 30.1 (49.1 at 330) | 25.2 | 59.9 |

     Without downforce a car makes about the same at every speed, and its laps round Magione 3 to 7% more than measured
     (bumps and kerbs). Spa's laps reach 15 to 30% more, at two places: braking into La Source (the front tires loaded)
     and Eau Rouge's compression; a level learned from the laps would be set by a track's heaviest moment, and the
     same car would push less on Spa than on Magione. With downforce the torque grows with speed (the SF15-T's twice as
     much at Spa's speeds as at Magione's): one level for every speed would leave its slow corners' push near the felt
     floor and their going light under it, so the level is by speed, and the push at the front tires' grip is full at
     any speed.
     Kept in `<user data>/cache/steering/<car>.txt`, under a key of the physics' sources' hash (`OPENAC_PHYSICS_HASH`,
     made by the build from `src/openac/sim`, `formats/ac/ac_text` and the push's own sources:
     `cmake/physics_hash.cmake`), the car's data files (each name and its contents), and its setup (none yet: a setup's
     values are to join the key, `Drive::load`): measured again when any of them changes.
   - It goes light past the front tires' grip (`feel::push_lightness`, the panel's Light past grip and Lighter by,
     `--no-push-light`, `--push-light 0..1`): the front tires' combined slips over the peak's, the more loaded weighing
     more (`feel::front_grip_used`), from 0.8 to 1.2 of it the push loses half (Lighter by 0.5): on the MX-5 in the
     turn-in, 0.100 at the peak's 0.8 to 0.046 past it (6.7 dB), where the torque alone gave 0.7 dB.
   `--report` prints the car's levels (and whether they were kept or measured), the push, the level at the car's speed
   and the front tires' grip used each half second, and the share of the time the push is at its top either way. (On the test ground's default layout a turn-in leaves the tarmac for the
   grass: the torque is then 6.5 N m against 11 on the road, by the grass's grip.)
4. **The game's force, recorded**, and the model fitted to it (below).
5. **The tactile layer**: kerbs, surfaces, bumps, slides and lock-ups, the brakes' ABS, impacts and the body
   scraping; for the controllers, the left tires' to the left hand and the right's to the right.
   **The tires at their limits** (in progress; `feel::tire_cues`, the panel's Tire cues): each tire's slips over
   those of its peak grip (`WheelState::peak_x`, `peak_y`; their combined size 1 at the peak), as three cues, each
   rising from nothing at 0.7 of the peak to a quarter at it (a warning: the limit is near), then to full a peak's
   worth past it; nothing below 1 m/s, all from 4. Lock-up: a tire braking past its peak, as a judder (a 110 Hz tone
   cut by uneven pulses about 18 a second), at most 0.3. Wheelspin: driving past it, a 220 Hz tone pulsing from 10 a
   second at the peak to 40 as it spins up, at most 0.35. Rear sliding: a rear tire past its peak slip angle, a
   400 Hz tone roughened by slow noise, at most 0.5. Each with its strength (0.5). `--report` prints each tire's
   slips over the peak's and the share of the time each cue is felt: the Abarth 500 driven by itself on the
   Nordschleife, wheelspin at the start 1.9% of the time and nothing else.
   Felt: all three at the first strengths (the KTM X-Bow, quick to lose grip, shows them most).
   **The road** (in progress; `feel/road.h`, the panel's Road), each front wheel's on its side's hand, both on a
   160 Hz tone. Bumps: the wheel's suspension speed each physics step, under 10 Hz taken away (the body's own
   movement), its size (rising in 3 ms, falling over 15) as the tone's: at most 0.8, half that at 0.4 m/s, smaller sizes falling
   away as their square (the road's ripples under the felt floor, a kerb's ridges through); kept
   as the steps come and played as they come (`Drive::take_wheel_steps`), so a kerb's ridges are felt one by one.
   Surfaces: the track's vibration for the surface under the wheel (`VIBRATION_GAIN`, `VIBRATION_LENGTH`, taken as a
   size and a spacing in meters) at the car's speed over the spacing: pulses on the tone up to 50 a second, a tone of
   that pace above (to 300 Hz); at most 0.5 times the gain's square root (most tracks' kerbs set 0.2: felt at 0.11).
   Each with its strength (0.5).
   The tracks' kerbs, from the physics (`--feel-trace`: each step's wheels): Magione's raised kerbs (`CURB`) are
   shaped in the track, their ridges moving the wheel 19 to 50 times a second, the quick movement about 29 dB over
   the tarmac's (1 m/s against 0.035); its flat kerbs (`KERB`) are smooth, their vibration keys the only sign of them.
   Driven by itself on Magione (the Abarth 500), the bumps at 0.26 on the raised kerbs (a tenth of the time over
   0.38) and felt there nearly all the time, at 0.005 or less on the tarmac (felt up to 2% of the time).
   Felt: the bumps and the surfaces all good, the kerbs at first (half as strong on the raised ones, 0.04 on the flat
   ones set 0.2) less noticeable than expected.
   **The body's hits and scrapes** (in progress; `feel/impacts.h`, the panel's Impacts), on the hand on the side they
   come from (the far hand's share 0.4 at the side, the same as the near one's ahead or behind). A hit (the fastest
   approach of a point of the body meeting the ground or a wall, `CarState::impact`; `Drive::take_hit` keeps each
   frame's strongest): a parametric click (sharpness 0.5) from 0.5 m/s, its amplitude rising as the square root from
   0.15 there to full scale at 8 m/s (at the middle strength; twice that at full, kept within 1), the waveform held
   back for it as for the lock's; from a fifth of the way on, a thump after it in the mix, a 70 Hz tone dying away to
   a third over 60 to 300 ms, at most 0.4. The stronger of a hit's click and the lock's plays. A scrape (the body's
   touching points' fastest slide): a 250 Hz tone roughened by quick noise, from 0.5 m/s, rising as the square root
   from 0.15 of its most to all of it (0.25) at 15 m/s. Each with its strength (0.5). `--report` prints each felt hit
   and the share of the time a scrape is felt: the Abarth 500 driven by itself round Magione, kerbs and all, none;
   the KTM X-Bow off into the sand and the barrier at 33 km/h, full clicks on the near hand, 0.4 on the far, and the
   bounces after it smaller.
   **The drivetrain** (in progress; `feel/drivetrain.h`, the panel's Shift kick and ABS pulse, the settings' Gear
   shifts and ABS). A shift's kick: a gear going in from one forward gear to another (automatic or manual; none into
   or out of neutral or reverse), felt as the clutch takes hold again (`CarState::shift_time`, the car's own, after the shift),
   on both hands: a 90 Hz knock (a cycle's rise, falling over 25 ms), 0.8 at full strength and full throttle, half that
   with it shut (0.4 and 0.2 at the middle strength). The ABS's pulse: the share of the frame's physics steps the ABS
   lets a wheel's brake go (`CarSim::abs_releasing`, kept with the road's steps), all of it from a third of the time,
   at once and fading over 0.15 s once it stops, as regular knocks on the brake's hand (the left: its trigger brakes),
   14 a second, each a 120 Hz burst of 25 ms, at most 0.6 (0.3 at the middle strength): regular, where a lock-up's
   judder is uneven. The rev limiter: with the throttle open and the engine within 50 rpm of its top (the limiter, or
   where its torque dies before it), a stutter on the throttle's hand (the right): 25 bursts a second of 180 Hz, 18 ms
   each, quicker and sharper than the ABS's, the first at once, at most 0.7 (0.35 at the middle strength); it ends a
   tenth of a second after a gear up or a lifted throttle. `--report` prints the kicks and the share of the time the pulse is felt: the Abarth 500 driven
   by itself round Magione for 90 s, 11 kicks, the pulse 7.4% with ABS on, none with it off (and the lock-up cue then
   6.9% of the time, against 4.0%). Where the controller takes no waveform, the kick is a parametric click (the
   weakest of the clicks) or a short plain one; the pulse is not played.
6. Later, and only if the rest leaves a gap: a wheel in the car that lags the hands against the force (felt as
   resistance). The wheel following the hands one to one is the best visual feedback the hands have; this changes it.

## Profiles

How the car is steered decides what the hands can be told (`feel/haptics.h`): each way its own profile, each cue its
switch and strength in each.
- **Motion**, both grips holding the motion wheel: everything above (the push at the car's own level and going light
  past the front tires' grip, its alone).
- **Stick**, the controllers' stick steering (docs/PAD_STEERING.md): no wheel's lock and no steering push (a stick has
  no wheel to stop or push against: the push would be a steady buzz on one hand with nothing to read it against); the
  tires, the road, the body's hits and scrapes, the shift's kick, the ABS's pulse and the rev limiter's stutter as with the wheel, left tires to
  the left hand. Its strengths to start from: the tires' cues 0.35 each (with no steering force they are the grip's
  only sign), the surfaces 0.3, the rest as Motion's.
The drive takes the profile each frame from the grips (`xr::Session::wheel_held`); under the menu, the last driven
with. args.txt and the command line carry Motion's under the names they always had and Stick's with `stick-` before
them (`--stick-lockup-cue 0.35`, `--no-stick-abs-pulse`). The player's settings show each profile as the Wheel tab's
Motion | Stick ([PAUSE.md](PAUSE.md)); the debug panel's Cues the same, the profile in use first.

Not yet: a front tires' sliding cue (understeer) for the stick, which loses the steering force's fall at the front
tires' peak; vibration for other pads (their rumble and triggers: parked 2026-12-18).

## Design notes

- **Changes over levels.** A steady vibration that tells nothing (a fixed buzz past the lock) is annoying and hides
  everything else; one that follows a force through a corner carries its changes and thresholds (the tires' peak).
  Quiet where nothing happens. (On the Quest 3's controllers, no numbing over 20 s.)
- **Active forces and reactions.** A force the car makes (the steering's, from the tires) is felt as it is, whatever
  the hands do: they only answer it. A reaction (the lock) exists only while the hands push into it, so it is felt
  only then, with how hard they push.
- **Bands** (from the measurements below): the load layer and the engine's rumble near 80 Hz, where the actuator is
  strongest (40 Hz is barely felt: no low "push" to be had); the road's texture at 160 to 250 Hz; slides near 400 Hz
  (felt as sliding; under the game's sound, not heard below about 500 Hz); the stop and impacts as clicks
  (parametric, sharpness 0.5); the drivetrain's as knocks in the waveform (a shift's at 90 Hz, the ABS's at 120 Hz, apart
  from the push's 80 and the lock-up's 110). Parametric reaches 200 Hz at most: the bands above it take a waveform.
- **Strength.** Felt from 0.03; a cue held for long stays low (0.03 to 0.3), keeping the top for the stop and
  impacts.
- **A waveform carries the controllers' layers** (`feel::VibrationMix`, where the controller takes waveforms): each cue
  drawn in its own band and added (a soft limit, straight to 0.7), queued 60 ms ahead. A click (the lock's, a hit's) as the
  runtime's parametric click, the waveform held back 100 ms for it and then started again (one event plays at a
  time: below). The push and the lock as parametric set them, times 0.73 (parametric's full scale is three quarters
  of a waveform's).
- **Parametric**, where there are no waveforms: the push and the lock as one stream a hand (a new parametric event
  cancels the one playing), within 55 to 200 Hz. Wherever it is offered, only its clicks read as a stop (the runtime
  overdrives for them: about 18 times what a waveform reaches).
- **Delay.** The stream is kept three of the runtime's 36 ms frames ahead (each cue's value is set that far ahead of
  when it plays); two held once the stream ran, and the first frame can carry more. The delay from a call to the
  hand on either way is the runtime's and unmeasured.
- **Priority when they meet**: the lock and impacts, then the grip's cues, then kerbs, then texture, then the load.
- **Strength by layer**, each with its own setting, and an overall one.
- **Direction.** Vibration has none. Whether a difference between the hands can say which way the force turns the
  wheel is a question for a test.
- **On the desktop first.** The shots can write each layer's signal beside the car's telemetry, to check the signals
  before they are felt.

## From the game, by observation

The force the game sends a wheel is behavior: measured while a person drives, never taken from its program.

- **Its output.** A virtual wheel (a uinput device with force feedback, the reference harness's virtual controller;
  docs/APPROACH.md) receives the force effects the game plays while a person drives, with the physics page's
  telemetry beside them. The model is fitted to that.
- **Its settings' keys.** The player's own `controls.ini` carries `[STEER]` `LOCK`, `FF_GAIN`, `FILTER_FF`;
  `[FF_TWEAKS]` `MIN_FF`, `CENTER_BOOST_GAIN`, `CENTER_BOOST_RANGE`; `[FF_ENHANCEMENT]` `CURBS`, `ROAD`, `SLIPS`, `ABS`;
  `[FF_ENHANCEMENT_2]` `UNDERSTEER`; `[FF_SKIP_STEPS]` `VALUE`. Beside it, `ff_post_process.ini` (`[HEADER]` `TYPE`,
  `ENABLED`; `[GAMMA]` `VALUE`; `[LUT]` `CURVE`) and `user_ff.ini` (a `VALUE` for each car). A track's `surfaces.ini`
  carries `FF_EFFECT`, `VIBRATION_GAIN`, `VIBRATION_LENGTH` (0.3 to 1.5 on the Nordschleife's and the game's own),
  `SIN_HEIGHT` and `SIN_LENGTH`. Their meanings from published documentation, checked against the recordings; recorded
  in docs/formats/assetto_corsa.md as they are established.

## What is known

Sources: [P] a primary one (a specification, a maker's documentation, driver source, a paper), [C] community reports.

**The Quest's controllers**
- The Touch Plus has a wideband voice-coil actuator, frequency and amplitude under control, "up to 500 Hz" (said of
  the Touch Pro and Plus together; the Plus slightly weaker). [P] developers.meta.com/horizon/design/haptics-technology/
- `XR_FB_haptic_pcm`: samples "expected to be in the range [-1.0, 1.0]"; `append` plays them after the samples still
  playing (else clears them); the runtime says how many it consumed; it should hold 4000 samples. On the voice-coil
  controllers the waveform drives the motor as it is. `xrGetDeviceSampleRateFB` gives the controller's rate (0: no
  waveforms); Meta's example makes its waveform at 2000 a second and lets the runtime resample. [P]
  registry.khronos.org/OpenXR/specs/1.1/man/html/XrHapticPcmVibrationFB.html,
  developers.meta.com/horizon/documentation/native/android/mobile-openxr-haptic/
- On Meta's runtime the plain vibration's frequency is ignored: the plain vibration is an amplitude alone. [P] (Meta's
  page above)
- Meta recommends parametric haptics (`XR_EXT_haptic_parametric`) for most uses: amplitude and frequency points
  (0..1, the frequency's within a range the device reports in Hz) over time, and transients (short, sharp clicks),
  streamed in frames; the device reports its range, the first frame's least length and how often to send frames.
  [P] (Meta's page above)
- Parametric, by the specification: the runtime draws straight lines between points; a point's time is from the
  event's start, through every frame of a stream; the event lasts to its last amplitude point; the frequency's 0..1
  spans the range the first frame sets (else the controller's own), whether evenly in Hz is not said. A frame sent
  late: the last values hold for 50 ms, then silence until the next frame, which plays from where the event has got
  to. [P] registry.khronos.org, `XR_EXT_haptic_parametric` (KhronosGroup/OpenXR-Docs)
- Unknown: the Touch Plus's own sample rate, what happens when the queue runs dry, the delay from a call to the motor.

**The Quest 3's Touch Plus, measured** (the Vibration test, held as in driving)
- Waveforms at 2000 samples a second, each hand. Parametric: 55 to 200 Hz, a frame every 36 ms, the first 72 ms.
  The runtime reads its stream about 54 ms (one and a half of its frames) ahead of what it plays: each of its
  warnings that a stream ran dry ("application did not submit next frame in time") came 54 ms before that point by
  the app's clock, steady over streams of 0.2 to 1.3 s. A stream topped up only when under two frames ahead ran dry
  now and then for a moment (not felt).
- Strength by frequency (a waveform tone at amplitude 0.5, 0 to 5): 40 Hz 0.5 (a light push), 80 Hz 5, 160 Hz 4,
  250 Hz 3.5 (all a buzz), 400 Hz 2 (like something sliding), 600 Hz 1 (sliding, and a light audible rattle). A sweep
  agrees: little at the bottom, the most near 80 Hz. The actuator is strongest well below the skin's most
  sensitive band (250 Hz).
- Parametric against waveform: a 160 Hz tone the same. A sweep set to 40..500 Hz the same where both reach, then
  held at the parametric top (200 Hz), felt and heard, not spread over 55..200 Hz: the runtime appears to clamp the
  frequency, not rescale the range; its pace matched the waveform's (the frequency's 0..1 even in Hz, as assumed).
  A 10 s parametric tone ran without a gap.
- The plain vibration feels the same at every frequency set (Meta's runtime ignores it).
- Clicks, as a hard stop: waveform bursts best at 80 Hz for 1 and 2 cycles (at 4 cycles, 250 Hz; 80 Hz is then a
  brief buzz). The parametric clicks at sharpness 0.5 the best of all, crisp at amplitude 1; 0 dull, 1 a little
  duller.
- At 80 Hz: felt down to amplitude 0.03 (0.02 barely); 1 far too strong to hold for a lap; 0.3 and 0.03 held 20 s
  without fading (0.03: "a good idle rumble").
- The hands equal; one stopping before the other is easily noticed.
- Heard: at the ear from 75 Hz; at arm's length at amplitude 1 from 240 Hz; under the game's own sound, not until
  about 500 Hz.
- The waveform never ran dry with 60 down to 5 ms queued (the runtime's log), and none felt different: the runtime
  buffers on its own side, so how far the app queues ahead does not set the delay.
- The parametric clicks are stronger than any waveform click at full amplitude (struck or swelling, 80 to 160 Hz,
  1 to 3 cycles; the closest in character a struck single cycle at 80 Hz). The runtime drives its clicks past what
  a waveform reaches (the specification allows it overdrive, or headroom kept from the other points). A waveform
  click at 0.5 or 1 reads as a tap, not a stop.
- Recorded (a fixed run of signals on the left controller held against a microphone; levels in the 60 to 120 Hz
  band, where the actuator is felt most, as the envelope's peak; each the mean of three): a steady 80 Hz tone at
  full scale, 2.2e-4 as a waveform and 1.6e-4 as parametric (parametric's full amplitude about three quarters of
  the waveform's: headroom kept for its clicks); a waveform click at full scale, 1.7e-4 struck and 2.2e-4
  swelling, the most the actuator gives a waveform at 80 Hz. The parametric clicks: sharpness 0, 1.7e-4; 0.5,
  4.0e-3 (1.9e-3 to 5.2e-3 over its repeats) and 2.6e-3 at amplitude 0.5; 1, 1.2e-3. All last about 35 ms (above
  half their peak). The click at sharpness 0.5 moves the actuator about 18 times (25 dB) as hard as anything a
  waveform within -1..1 can, and more than a waveform at full scale even at amplitude 0.5: the runtime overdrives
  the motor for its clicks. No waveform can stand in for it. Sharpness 0.5 is the strongest; above it the energy
  moves up (the share above 1 kHz rises with sharpness), at 0 it is no stronger than a waveform.
- A click and a waveform do not play together (recorded the same way; a 250 Hz tone at 0.3 with two clicks at
  sharpness 0.5): the controller plays one event at a time, whatever action sends it. A click stops a waveform given
  at once: nothing of the tone after it (66 dB down), on the tone's own vibration action and on a second action bound
  to the same output alike (the runtime took the binding). A waveform streamed on after the click comes back 50 to
  80 ms later, but its next block often stops the click before it is felt: the click lands about 60 ms after it is
  sent (the waveform about as late), and two of each four clicks sent between blocks were gone (35 dB down). The
  queue ahead is lost with the event: a stream that goes on appending as if it were not plays each block as it comes
  and runs dry between them (a ripple at the app's frame rate). So a click over a layer needs the layer held back
  about 100 ms (sent, then the click's own length), then started again in place of what played and queued ahead
  again. (This microphone gates and levels: the clicks alone ranged over 14 dB, so the levels here compare only
  within a step.)

**The G920**
- 900 degrees lock to lock, two motors through helical gears. [P] logitechg.com
- Linux (`hid-logitech-hidpp`): constant, periodic (sine, square, triangle, saw), spring, damper, gain and centering;
  ramp, friction and inertia on newer firmware. The effects run in the wheel; the driver sets its centering to 0 and
  its range (180..900 degrees) through sysfs. Commands go through one queue the driver does not thin: a game updating
  every 2.5 to 3 ms has backed it up by seconds, and 200 updates a second cured it in one report. [P] the driver's
  source; [C] github.com/berarma/ffbtools issue 24
- Logitech's gear wheels do not move under the smallest forces: users measure a threshold of about 10 to 14% of the
  full force, made up with a least force or a measured curve. [C]
- On the Quest: SDL's Android haptics is the system vibrator alone, and SDL's own Logitech wheel driver covers the
  G29, G27, G25 and Driving Force GT, not the G920. A G920 with force on the Quest takes a driver of our own over
  Android's USB host (the wheel's HID++ force feature, and switching it out of its Xbox mode). [P] SDL's source
  (`src/haptic/android`, `src/haptic/hidapi/SDL_hidapihaptic_lg4ff.c`)

**Steering feel**
- The aligning moment is the lateral force times the trail (the tire's own and the geometry's); the tire's own falls
  away before the lateral force peaks, so the wheel goes light near the limit, a cue drivers use. Heavy assistance or
  a large mechanical trail hides it. [P] a TU Delft thesis (repository.tudelft.nl, haptic support near the limits)
- In a study of 59 sim racers, a middle strength of force feedback gave faster laps than strong or none; vibration
  alone did not make them faster, though they preferred it. [P] Murphy et al. 2026, Computers in Human Behavior
  Reports 22:100993
- A fifth of drivers notice a change in delay under 40 ms (lateral motion, on a motion platform). [P] Melzi and
  Previati 2024, Journal of Vibration and Control
- The hand's sensitivity to vibration is greatest near 250 Hz (the Pacinian channel), falling steeply below; masking
  is strongest within a channel; sustained vibration raises the threshold over a minute or two. [P] Bolanowski et al.
  1988; Morioka and Griffin
- A visual lag of the controlled object behind the hand (a lower control-to-display ratio) is felt as resistance or
  viscosity. [P] Lécuyer et al., IEEE VR 2000

**The car's data**
- `suspensions.ini` has no caster, trail or kingpin keys: the steering axis follows from the hub's hardpoints
  (`WBTYRE_TOP`, `WBTYRE_BOTTOM`), the tie rod from `WBCAR_STEER` and `WBTYRE_STEER`. [C] assettocorsamods.net

## Open questions and research

- **The Touch Plus.** The delay from a call to the motor, each way (a 240-frames-a-second film of a light and a
  pulse sent together); the least lead a parametric stream holds without running dry (its log says when).
- **The G920 on the desktop.** Its least moving force (a slow ramp of constant force, the wheel's motion logged), and
  how often a force can change before the driver's queue backs up (its warning in the kernel log at 100, 200, 333
  and 500 a second).
- **The G920 on the Quest**: our own driver over USB host, when the desktop's work is done.
- **Recording the game's force.** A uinput wheel that offers every effect (Wine offers a game only the effects the
  device does), or the logger `ffbwrap` (berarma/ffbtools) on the G920, with Proton's raw HID off: which effects the
  game uses on a wheel that offers springs and dampers, and how its keys shape the force.
- **The telemetry's `finalFF`**, against the recorded force.
- **The steering geometry** from the hardpoints, and the tire's own trail from our tire model (docs/PHYSICS.md).
