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
  trace's pedals, steering and gears as they were at each moment, a paddle's shift made by our own gearbox and the
  automatic clutch ours. It writes the same columns.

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
| `boost` | straight | the engine held at 0.4 and 0.65 of its limit by the brake, the gas in steps: a turbo's boost |
| `shifts` | straight | up to fourth by the paddles, then down to second off the gas: a shift's time, cut, clutch and blip |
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

## Shifts

Every shift in the logs of 13 cars: out of gear for `CHANGE_UP_TIME` or `CHANGE_DN_TIME`, to a step or two of the game's (12 ms on
the F138 for its 15, 100 on the Corvette, 260 on the MX-5, 303 on the Miata for 300; down 150 on the M3 GT2, 303 on the
Miata). Going up the engine's speed falls at a full pedal as with the throttle shut, for `AUTO_CUTOFF_TIME`, and the
clutch stays in unless the car has an `UPSHIFT_PROFILE` (the Elise's, the 4C's). Going down the clutch and the blip
follow their profiles' three points. The M3 GT2 rolling at idle, its automatic clutch out, did not blip. The engine idles
at `MINIMUM`, falling to it as ours does.

## Boost

`boost`, three cars, the engine held by the brake: `MAX_BOOST` × (throttle × rpm / `REFERENCE_RPM`)^`GAMMA`, the throttle
after `throttle.lut`, up to `WASTEGATE`; two turbos' add up.

| | `GAMMA` | throttle, rpm | the game | the formula |
|---|---|---|---|---|
| Abarth 500 | 2.5 | 0.25, 2568 | 0.081 | 0.081 |
| | | 0.45, 2596 | 0.361 | 0.360 |
| | | 0.25, 4089 | 0.258 | 0.258 |
| Ferrari F40 (two) | 5 | 0.63, 3079 | 0.096 | 0.093 |
| Glickenhaus SCG 003 (two) | 0.8 | 0.30, 2966 | 0.781 | 0.788 |
| | | 0.40, 2960 | 0.999 | 0.990 |

## The electronic differential lock

`circle` from 1 s before the full throttle to 2.2 s after: the root of the mean square off the game's, without it → with it.

| | yaw, rad/s | the driven wheels' ratio |
|---|---|---|
| McLaren MP4-12C (400 N m) | 0.438 → 0.180 | 0.91 → 0.20 |
| Lotus Exige S (250) | 0.157 → 0.042 | 0.33 → 0.034 |
| Alfa Giulietta QV (110) | 0.005 → 0.004 | 0.080 → 0.021 |
| Abarth 500 (40) | 0.020 → 0.020 | 0.024 → 0.023 |

Half as much torque again, twice and three times it, and other readings of the dead zone, fit the four no better.

## With the shifts, the boost and the lock

v0.6.0 → with them, whole runs. The replay's automatic clutch is now ours, by our engine's speed: the game's recorded
engagement bogged our engine at launches (its law is the same). Off the test ground's pad the comparison means nothing: an
open-loop replay that drifts far enough ends on the grass (the M3 GT2's and the Elise's `corner`, after 45 s).

| | km/h | yaw, rad/s | rpm |
|---|---|---|---|
| MX-5, `circle` | 5.3 → 3.0 | 0.078 → 0.049 | 476 → 221 |
| Elise, `circle` | 0.9 → 0.7 | 0.019 → 0.015 | 154 → 72 |
| Abarth 500, `throttle` | 7.6 → 2.2 | | 537 → 107 |
| Abarth 500, `straight` | 2.6 → 2.1 | | 244 → 86 |
| Tatuus, `corner` | 27.1 → 2.4 | 0.326 → 0.030 | 1326 → 169 |
| MX-5, `straight` | 0.9 → 1.6 | | 229 → 45 |

The MX-5's straight was nearer before by an accident: its engine, not cut, raced at each shift and pushed the car on.
The 0.7 km/h it lacks at the first shift is from the clutch slipping in the first second. Its part throttle is the game's (within
0.006 g from 5% to 70% of the pedal in second gear).

## Open

- **Part throttle round a turn**: ours still gains some speed the game does not (the M3 GT2 +0.04 g at 1.1 g across, the
  GT3 R +0.07).
