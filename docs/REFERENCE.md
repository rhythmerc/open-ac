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

## Open

- **Rolling resistance**: the game slows a car rolling in neutral by more than `ROLLING_RESISTANCE_0` per tire,
  nearly the same at any speed. With the aero drag taken off, about 40 N a tire for the Abarth 500 (`_0` 10, 2.75 kN
  a tire) and 35 N for the Lotus 25 (`_0` 14, 1.44 kN): both fit `_0` × (1 + the tire's load in kN) within 5%, not
  yet a rule. ROLLING_RESISTANCE_0 × load alone gives 27 N and 20 N, a fixed factor of it 32 N and 45 N. Next: one
  car rolled down at two fuel loads.
- **A turbo at part throttle**: the game's boost grows faster than the pedal. The Abarth 500 (`MAX_BOOST` 1.38,
  `REFERENCE_RPM` 2000, `GAMMA` 2.5) after 2 s at each pedal: 0.003 at 5%, 0.017 at 10%, 0.054 at 20%, 0.13 at 30%
  (1340..1770 rpm), 0.52 at 50% (2180 rpm); round the circle at 2000 rpm, 0.03 at 9% and 0.20 at 29%. Divided by
  `MAX_BOOST` × (rpm / `REFERENCE_RPM`)^`GAMMA`, about the pedal to the power 1.6 (open-ac: the throttle after its
  map, linearly, so several times more at small openings). Next: the rpm held by the brake while the gas steps.
