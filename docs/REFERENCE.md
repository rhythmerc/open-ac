# The reference harness

Assetto Corsa driven by a script, its telemetry logged, and the same inputs replayed in open-ac: the two traces
compared channel by channel (docs/APPROACH.md, "Observation"). It drives a vanilla copy of the game
(`~/.cache/open-ac-vanilla`, as `tools/ac-sweep.py` makes it) in a headless gamescope, on the test ground
(docs/TESTGROUND.md), so the whole run needs no one at the machine.

```sh
tools/ac-reference.py all --car ks_mazda_mx5_nd --test circle   # AC driven and logged, open-ac replayed, compared
tools/ac-reference.py run --car <car> --test <test>              # only the game's run
tools/ac-reference.py ours <folder>                              # only our replay of a run
tools/ac-reference.py compare <folder>                           # only the comparison: compare.txt, compare.png
tools/ac-reference.py list                                       # the tests
```

A run is kept in `~/.cache/open-ac-reference/<car>/<test>/`: `ac.csv` (the game), `ours.csv` (open-ac), `meta.json`
(car, track, layout, the test's first and last moments), `compare.txt` and `compare.png` (AC blue, open-ac red). The
traces are the player's own, from their install, and stay out of the repository. Steam must be running.

## Its parts

- **`tools/reference/pad.py`**: a uinput joystick ("open-ac reference pad", 5 axes, 16 buttons) the game sees through
  Wine's DirectInput as its first controller. Steering, gas, brake, clutch and handbrake are axes; buttons 0 and 1
  shift up and down; 2..8 are the H-pattern shifter's gears 1..7 and 9 its reverse.
- **`tools/reference/acref.c`**: a logger built for Windows (MinGW) and run inside the game's prefix through Proton.
  It writes one CSV row for each new physics packet (the shared memory pages' `packetId`), with a header naming the
  game's version, car, track and the assists. No player's name is written.
- **`tools/ac-reference.py`**: the runner. It writes the copy's `controls.ini` (the pad as a wheel, 1440 degrees, no
  filters, gamma 1, no force feedback), `assists.ini` (every aid off but the automatic clutch and the blip) and
  `race.ini` (practice on the test ground, from the pits). It then starts the game, clicks Drive, drives the test and
  stops. A start that crashes or never reaches the road is tried again, up to four times.
- **`tyres.csv`**: beside the log, what the game's own Python app interface tells of each tire each frame (its slip over
  the peak's `NdSlip`, slip angle and ratio, grip `DY`, load, camber), logged by a small app the runner puts in the copy.
  The two share a clock by the log's `# epoch`.
- **`open-ac --reference <ac.csv> --track <t> --layout <l> --car <c> --out <ours.csv> [--from s] [--to s]`**
  (src/app/reference_cli.cpp): the car placed in the pit box as the game places it, settled 2 s, then stepped with the
  trace's pedals, steering, gear and clutch engagement as they were at each moment. It writes the same columns.

## Tests

| Test | Layout | What it measures |
|---|---|---|
| `straight` | straight | first gear, full throttle up the gears at 97% of the limit, the gas lifted in gear 6 s, half brake to a stop: the engine and gearing, engine braking |
| `coast` | straight | the H-pattern shifter: up to fourth, neutral 12 s from top speed, the brake at 0.25, 0.5, 0.75 and full: aero drag, the brakes |
| `rolldown` | straight | second gear to 60 km/h, neutral and rolling to 3 km/h: the rolling resistance |
| `brake` | straight | full throttle to 100 km/h, then the brake fully to a stop: ABS |
| `launch` | straight | full throttle from a standstill up the gears to 140 km/h: traction control at a launch |
| `spin` | pad | 60 km/h, then the wheel at 90 degrees and full throttle 4 s: traction control |
| `throttle` | straight | the gas held at 0.05 .. 0.7 for 2 s each: the pedal's map, part-throttle torque, the turbo |
| `circle` | pad | the wheel at 90 degrees right; 30 km/h held 10 s, full gas 3 s, lifted 3 s, half brake: steady cornering, the differential under power and coasting |
| `corner` | pad | 70, 100 and 40 km/h held while the steering wheel turns in at 30 degrees a second: the tires across |
| `brakeramp` | straight | the brake pressed slowly from 120 and 70 km/h, then fully from 60: the tires along |
| `probe`, `console` | straight | checks of the inputs; `console` runs `~/.cache/open-ac-reference/console.py` each time it changes |

The `pad` layout is the test ground's 400 m square of road (docs/TESTGROUND.md). `--abs` and `--tc` (`off`, the default,
`factory`, `on`) set the game's assists for a run; its folder's name says them (`brake-abs_factory`), and the replay
uses the same.

## What the game does with its inputs and telemetry

Measured with this harness, on AC 1.16.4 (shared memory version 1.7).

- **Step**: the physics page's `packetId` counts 333.33 a second: the game steps its physics every 1/333.33 s. A
  number in the car's files given per step (a turbo's `LAG_UP`, `LAG_DN`) is per that step.
- **Pedals**: an axis is ignored until it has once been at its full travel; the runner presses each pedal fully once
  after Drive.
- **Clutch**: with the automatic clutch on, the clutch axis does nothing, and the telemetry's `clutch` is the
  automatic clutch's engagement (1 engaged). The replay follows that engagement.
- **H-pattern shifter** (`[SHIFTER] ACTIVE=1`): no gear button held is neutral; a gear does not go in under throttle
  (the runner lifts); the sequential buttons do nothing while it is active.
- **Units and frames**: `steerAngle` is the steering wheel's angle over the car's `STEER_LOCK` (`[CONTROLS]` in
  car.ini); `gear` is 0 reverse, 1 neutral, 2 first; the world frame is the track files' (+X left, +Z ahead); `accG`
  is without gravity, z along the car (+ accelerating); `suspensionTravel` counts from full extension; the wheels are
  LF, RF, LR, RR.
- **Mass**: the car weighs `TOTALMASS` plus its fuel at 0.74 kg a litre (the log's `W:1122.2` for 1100 kg and 30 L),
  the fuel at `[FUELTANK] POSITION`.
- **Brakes**: each front wheel has `MAX_TORQUE` × `FRONT_SHARE` at the full pedal, each rear `MAX_TORQUE` × (1 −
  `FRONT_SHARE`), linear in the pedal (the Abarth 500 in neutral: 0.40 g at a quarter pedal, 0.73 g at half).
- **Pedal map**: `throttle.lut` (pedal percent → throttle percent), which no file names and every car has, shapes the
  gas: the MX-5's acceleration at 5..70% gas held in third agrees with it applied, within 0.03 g.
- **ABS and traction control** (assists.ini's `ABS` and `TRACTION_CONTROL`: 0 off, 1 factory, 2 on; the telemetry's
  `abs` and `tc` are the limit in use, 0 when off). Factory is the car's own by `PRESENT`: the MX-5 ND's (0.11), none
  for the Miata NA (`PRESENT=0`), whose front wheels lock. On uses the file's numbers even where `PRESENT=0` (the
  Miata: 0.10 at 70 Hz) and, for a car with no `[ABS]` (the BMW M3 E30), 0.11 at about 250 Hz (a 30 ms cycle as the
  MX-5's at 250).
  - ABS: the front wheels' slip in a cycle at the rate, the brake let go entirely (the wheel spinning up at about
    1000 rad/s²) past the limit and pressed entirely once the wheel has caught up (+0.02): at 70 Hz each decision
    lasts one period (the Miata: 15 ms off, 15 on), and it stops worse than with locked wheels (0.68 g against 0.87).
    The MX-5 at 250 Hz lets go 15 ms after the limit is crossed, at -0.17..-0.19.
  - Traction control: the same with the throttle, the pedal's telemetry left at 1. The Corvette C7 (0.08, 135 Hz,
    from 50 km/h): the throttle shut past the limit (the engine falling 19,000 rpm/s) and given back at a slip of
    about 0.02, a 45 ms cycle. At a launch on the dry it never acts (the wheels spin only below 48 km/h).
- **Aero drag** agrees with ours from `aero.ini` (the Abarth coasting in neutral from 170 to 135 km/h: 3.9e-5 g per
  (m/s)² in both).
- **Differential**: the MX-5's (`POWER=0.6`) holds its rear wheels together under power round the circle (their
  speeds 0.00 rad/s apart; ours 0.14), and lets them part by the circle's geometry when coasting.

- **Clutch**: slipping, it passes `MAX_TORQUE` × its engagement^1.5: 0.17 of it at 0.31, 0.27 at 0.42, 0.34 at 0.50,
  0.46 at 0.60, 0.55 at 0.67, 0.64 at 0.76 (the engine's torque less what turns it faster, in six cars at launches).
- **Rolling resistance**: (`ROLLING_RESISTANCE_0` + `_1` v²) × (1 + the load in kN) on each tire: rolling in neutral from
  60 km/h, ours slows 6 to 7% faster than the Lotus 25 does and 7 to 16% faster than the Abarth 500.
- **Steering**: the front wheels' angles, from their slip angles and the car's motion, are the rack's (docs/PHYSICS.md
  "Steering"), not the steering wheel's over `STEER_RATIO`: 1.32 to 1.34 times those on the M3 GT2, 1.01 to 1.07 on the
  MX-5, 1.03 to 1.06 on the Elise, 0.90 to 0.93 on the Porsche GT3 R, 0.99 to 1.01 on the Tatuus.
- **Springs**: `ROD_LENGTH` and the progressive rate as docs/PHYSICS.md "Ride height" has them. A heave spring is pressed by
  the corners' `ROD_LENGTH`, its own doing nothing: found on the Ferrari F2004 (front and rear 17.4 and 50.6 mm of travel at
  rest; ours 18 and 51), then right on the F138 (−43 and −106; −43 and −107) and the Porsche 919 (−11 and −6 in both).

## Tires

From `tyres.csv` and the logs of the MX-5, Elise SC, M3 E30, M3 GT2, Porsche GT3 R and Tatuus. The formulas are in
docs/PHYSICS.md "Tires"; what they were checked against:

- `COMPOUND_DEFAULT INDEX=n` is [FRONT_n] / [REAR_n] (the game names the Elise's so).
- **Grip** (`DY`): within 0.3% on the Elise and the Tatuus, with the tire's temperature as ¾ core and ¼ tread.
- **Peak's slip** (from `NdSlip`): within 1.5% on five cars, 27 to 88 °C and to 10 psi under the ideal pressure. It goes
  with the grip heat and pressure leave (the tire as stiff, its peak sooner), so a cold tire's comes sooner.
  `CX_MULT` and `BRAKE_DX_MOD` had no effect to be seen.
- **Force**: the side forces' sum against the car's weight and lateral acceleration gives the cubic up to the peak, its
  top 1.0; locked wheels some 0.87 to 0.90 of it.

How near the replays are (the same inputs, open loop; the root of the mean square off the game's), the build before all of
this (v0.5.0) → with it. The wheels' loads are the four's mean.

| | km/h | yaw, rad/s | lateral g | loads, N |
|---|---|---|---|---|
| MX-5, `corner` | 4.4 → 4.2 | 0.047 → 0.036 | 0.056 → 0.031 | 311 → 132 |
| Elise, `corner` | 9.2 → 4.7 | 0.063 → 0.038 | 0.043 → 0.036 | 227 → 149 |
| Tatuus, `corner` | 15.0 → 10.5 | 0.072 → 0.052 | 0.242 → 0.134 | 221 → 92 |
| M3 GT2, `corner` | 8.9 → 5.5 | 0.076 → 0.030 | 0.188 → 0.040 | 341 → 114 |
| Porsche GT3 R, `corner` | 16.5 → 11.1 | 0.093 → 0.060 | 0.061 → 0.045 | 612 → 200 |
| Elise, `circle` | 8.1 → 0.9 | 0.058 → 0.019 | 0.127 → 0.046 | 264 → 156 |
| Abarth 500, `circle` | 3.7 → 3.4 | 0.065 → 0.043 | 0.106 → 0.071 | 417 → 349 |
| MX-5, `circle` | 3.9 → 5.3 | 0.069 → 0.078 | 0.087 → 0.113 | 290 → 266 |
| MX-5, `brakeramp` | 4.7 → 1.6 | | | 70 → 75 |
| Elise, `brakeramp` | 3.9 → 1.8 | | | 106 → 113 |
| M3 E30, `brakeramp` | 4.7 → 0.9 | | | 88 → 94 |
| Corvette C7, `launch` | 5.2 → 2.4 | | | 109 → 153 |

The MX-5's circle is farther off than it was, before its spin at full throttle too (the first 14 s: 1.2 → 1.8 km/h): ours
gains speed at the 6% throttle that holds the game's at 30 km/h.

## Open

- **Part throttle round a turn**: ours still gains some speed the game does not (the M3 GT2 +0.04 g at 1.1 g across, the
  GT3 R +0.07).
- **A turbo at part throttle**: the game's boost grows faster than the pedal. The Abarth 500 (`MAX_BOOST` 1.38,
  `REFERENCE_RPM` 2000, `GAMMA` 2.5) after 2 s at each pedal: 0.003 at 5%, 0.017 at 10%, 0.054 at 20%, 0.13 at 30%
  (1340..1770 rpm), 0.52 at 50% (2180 rpm); round the circle at 2000 rpm, 0.03 at 9% and 0.20 at 29%. Divided by
  `MAX_BOOST` × (rpm / `REFERENCE_RPM`)^`GAMMA`, about the pedal to the power 1.6 (open-ac: the throttle after its
  map, linearly, so several times more at small openings). Next: the rpm held by the brake while the gas steps.
