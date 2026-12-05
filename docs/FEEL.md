# Steering feel

What the driver feels through the steering wheel: one model of the force at the wheel, for two outputs.

- **A force-feedback wheel.** The desktop is the main test bed (a Logitech G920 for now); the same wheel plugged into
  the Quest is the check there.
- **The Touch controllers' vibration**, held as the motion wheel in the headset. Vibration cannot push the hands, so it
  stands in for the force with cues: the force building and falling away, the wheel's lock, the road.

Both the force's own cues (the load building in a corner and falling away as the front tires pass their peak) and the
tactile ones (kerbs, surfaces, bumps, slides, impacts) are to be tried; neither is ranked until they are felt.

## Plan

1. **The controllers' waveforms** (in progress). The engine's `xr::Session` plays a waveform on each hand where the
   runtime takes one (Meta's `XR_FB_haptic_pcm`: each controller's own sample rate, samples queued after what
   plays), and the plain vibration (an amplitude and a frequency) anywhere. The app makes the waveforms from the
   simulation's steps and keeps a little queued ahead (`VibrationTest::kAhead`, 60 ms): one amplitude a frame would
   be 28 ms coarse at 36 frames a second, coarser than a kerb at speed. The panel's **Vibration test** (under Wheel
   turn) plays tones, sweeps and clicks on either hand, as a waveform or as the plain vibration, and says what the
   runtime offers: to feel the actuator's answer over frequency before any cue is designed on it.
2. **The wheel's lock**, the first cue: a rising warning over the last degrees before the lock, a sharp stop as the
   hands reach it, then a vibration that grows with how far they go past it. On the G920, the stop as a force.
3. **The rack's force**: each front tire's lateral force times its trail (the tire's own, which falls to nothing past
   the peak of its grip, and the steering geometry's), through the steering ratio, summed. Out to the wheel as a force;
   to the controllers as a low "load" layer whose fall past the tires' peak is the cue.
4. **The game's force, recorded**, and the model fitted to it (below).
5. **The tactile layer**: kerbs, surfaces, bumps, slides and lock-ups, the brakes' ABS, impacts and the body
   scraping; for the controllers, the front left tire's to the left hand and the right's to the right.
6. Later, and only if the rest leaves a gap: a wheel in the car that lags the hands against the force (felt as
   resistance). The wheel following the hands one to one is the best visual feedback the hands have; this changes it.

## Design notes

- **Changes over levels.** A steady vibration numbs within seconds and hides everything else; the force's level matters
  less than its changes and its thresholds (the tires' peak, the lock). Quiet where nothing happens.
- **Bands.** The load layer low (where the actuator gives a felt push), the road's texture higher (skin is most
  sensitive around 250 Hz), the stop and impacts as sharp clicks: each cue its own band, so they can be told apart.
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

## Open questions and research

- **The Touch Plus actuator.** Its response over frequency and amplitude, how fast it starts and stops, the sample
  rate the runtime reports, and whether `XR_FB_haptic_pcm`'s samples are a signed waveform (-1..1, as written now) or
  something else. How far ahead the runtime takes samples, and what it does when the queue runs dry. The Vibration
  test answers most of these by feel and by its readout.
- **The G920.** What its driver offers through SDL's haptics on Linux, Windows and Android (constant force, spring,
  damper, periodic effects), how often a force can change, its strongest force, and how its gears' play and notchiness
  shape small forces. Logitech publishes its range and force; the rest by test.
- **Recording the game's force.** That Proton's input layer passes a virtual wheel's force effects through to uinput,
  and which effects the game uses (a constant force renewed, or springs and dampers as well).
- **The telemetry's force fields.** Community readers of the physics page list fields for the force sent and for its
  added effects; which, and what they hold, to be confirmed against a recording.
- **Steering geometry.** Where a car's data gives its caster and trail (`suspensions.ini`), for the mechanical part of
  the rack's force; the tire's own trail from our tire model's lateral force over slip angle (docs/PHYSICS.md).
- **Literature.** Steering feel and its perception (what drivers use from the rack's force, how much a delay or a
  filter costs); vibrotactile perception (thresholds over frequency, masking between bands, adaptation over seconds);
  pseudo-haptics (resistance from a visual lag), for step 6.
