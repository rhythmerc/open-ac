# The simulation

`sim/` drives a car over a track. Its parts and what each does with the car's numbers (the keys:
formats/assetto_corsa.md "Physics keys"). This is our model: where the files leave a behavior open, the choice is
ours and is listed under "Our choices", to be compared with the game through the reference harness (APPROACH.md).

## Parts

- **Track** (`track_collision.h`): the physical meshes of every track model (formats "Track surfaces"), their
  triangles in a 4 m grid over X and Z. Rays cast against them return the distance, the normal and the surface.
- **Car** (`car_spec.h`): the numbers from `data.acd`, else the `data` folder; a missing key keeps a default and
  is named in the car's notes.
- **Step** (`car_sim.h`): fixed, 500 per second.

## The car

- **Body**: one rigid body, the whole mass, its inertia a solid box's (`INERTIA`'s width, height, length):
  m/12 (h² + l², w² + l², w² + h²) about its X, Y, Z. The frame is the files': +Y up, +Z forward, +X left; the
  origin the center of gravity. The model is drawn at the body's place moved by `GRAPHICS_OFFSET`.
- **Wheels**: at ± `TRACK`/2, the front axle `WHEELBASE` × (1 - `CG_LOCATION`) ahead of the center of gravity and
  the rear `WHEELBASE` × `CG_LOCATION` behind, |`BASEY`| below it at the suspension's design position.
- **Ride height**: `ROD_LENGTH` is how far the spring is pressed at the design position, so the car rests where its
  springs, pressed by `ROD_LENGTH` + travel, carry its weight less the hubs'. Each axle's rest travel is solved, and
  from the two the car's height and pitch. ✔ The game: the rest travels of eight cars without heave springs within 0.6 cm, most within
  1 mm (the Corvette C7's front −4.1 cm for −4.2, the Lotus 25's rear −1.23 for −1.23).
  All the install's 178 cars settle within a few millimeters of it.
- **Suspension**: a ray from the top of the wheel's travel down the body's up axis finds the ground. The wheel has
  weight (`HUB_MASS`), no inertia of its own: its travel is where the tire's deflection × `RATE` carries all the wheel
  does, found at once: the hub's weight; the spring's (`SPRING_RATE` + `PROGRESSIVE_SPRING_RATE` × x) × x, x =
  `ROD_LENGTH` + travel, never less than none, plus `BUMP_STOP_RATE` past `BUMPSTOP_UP`; the anti-roll bar's stiffness
  × the travel's difference across the axle; the damper's at the speed that travel takes (the slow rate up to the
  threshold, the fast one past it); and what the arms carry (below). The wheel hangs no lower than `BUMPSTOP_DN`.
  A tire on the ground the step before rolls onto a surface up to ¾ of its radius above its bottom (a kerb); higher
  (a rail's top, a wall's) it meets side-on, and the ray goes on to the surface below. A tire in the air lands on
  whatever is under it. (open-ac's: with the ray alone, a wheel running beside a guardrail stood on the rail's top,
  its spring at the bump stop, and threw the car up at 8 m/s.)
  A face nearly along the ray (its normal under 0.35 along the body's up) or as steep in the world, but for a road the
  car is square to (a loop's), is a wall's and no ground. (A wheel through a rail stood on the rail's own face, whose
  push held the car in it: 323 of 1,771 hits thrown at the rails round the Nordschleife in a Lotus 98T ended so in
  0.6.0, none since.)
- **What the arms carry**: the hardpoints (`WBCAR_*`, `WBTYRE_*`, `STRUT_CAR`) are solved at 25 travels
  (`suspension_kinematics`). The place under the wheel moves sideways and ahead as the wheel rises, so the tire's force
  along the ground pushes the wheel up or down by that slope: the roll centers, anti-dive and anti-squat. With the body
  leaning, the part of that force along the body's own up adds to it.
  ✔ The game round the pad at 1 to 1.4 g: the load moved across each axle within 7% on the Tatuus, 9% on the M3 GT2
  and 11% on the MX-5; the roll 0.68 degrees for 0.64, 0.96 for 0.98, 3.2 for 2.7.
- **Camber**: the axle's lean by the same solution, turned about the steering axis, and the body's; an axle beam's by
  its two wheels' travels.
- **Heave springs** (`[HEAVE_FRONT]`, `[HEAVE_REAR]`; 9 of the install's 178 cars, the prototypes, the Formula 1
  cars and the Tatuus, whose front corners have no spring or damper of their own): a third spring between the
  axle's two wheels, on their mean travel plus the corners' `ROD_LENGTH` (its own does nothing), its force at each wheel. Its keys are the corners' (its `BUMP_STOP_RATE` the corners' when it has none). Its damper goes by the
  wheels' mean travel speed.
- **Tires**: all of it measured in the game (docs/REFERENCE.md "Tires").
  - **Grip**: `D_REF` × `FZ0` × (load / `FZ0`)^`LS_EXP`, each direction with its own numbers, × the surface's
    `FRICTION`, × 1 ± c `DCAMBER_0` + c² `DCAMBER_1` (c the camber's size in radians: + where the wheel leans the way it
    pushes, as a turn's outside wheel with its top in, − where it leans the other), / (1 + `SPEED_SENSITIVITY` × the
    speed the tread slides at).
  - **Slips**: over the speed the tread runs at (never less than a floor): along, (ωr − v) / ωr, and across, the
    sideways speed / ωr, plus the camber's thrust, `CAMBER_GAIN` × sin(camber). The peak of grip is at a slip of
    1.01 × tan(`FRICTION_LIMIT_ANGLE`) × (1 + `FLEX_GAIN` × (load / `FZ0` − 1)), the same along and across.
  - **Force**: with s the two together over the peak's, 1 − (1 − s)³ of the grip up to s = 1 (a brush's), past it
    falling as 1 / s toward `FALLOFF_LEVEL`; split between the directions in the slips' proportion.
  - **Heat and pressure**: a drive's tires are warm and at their ideal pressure (`CarSim::set_tyre_state` gives others,
    as the reference harness does): the grip × `PERFORMANCE_CURVE` × (1 − `PRESSURE_D_GAIN` × the psi off
    `PRESSURE_IDEAL`), the peak's slip × both and × 1 + `PRESSURE_FLEX_GAIN` × (ideal / pressure − 1).
- **Wheel spin**: each wheel's spin is updated implicitly in its tire's longitudinal force, so stiff tires stay
  stable at the step. Brakes (each front wheel `MAX_TORQUE` × `FRONT_SHARE` at the full pedal, each rear `MAX_TORQUE`
  × (1 − `FRONT_SHARE`); the handbrake on the rear) and rolling resistance ((`ROLLING_RESISTANCE_0` + `_1` × speed²) × (1 + the
  load in kN)) slow a wheel toward a stop and never past it.
  - ✔ The brakes' split per wheel is the game's (docs/REFERENCE.md: the Abarth 500's decelerations at a quarter, half
    and three quarters of the pedal within 7%).
- **Mass**: `TOTALMASS` and the fuel at 0.74 kg a litre (`[FUEL] FUEL`) in the tank (`[FUELTANK] POSITION`): the
  center of gravity moves toward the tank by the fuel's share of the mass.
- **Engine**: the pedal opens the throttle through `throttle.lut` (pedal percent → throttle percent; read by its
  name, which no file gives). Full-throttle torque from the power table at the engine's rpm, times (1 + boost); with the throttle
  closed, a braking torque growing from nothing at idle to `COAST_REF`'s torque at its rpm, and on beyond. The
  throttle opens by itself below idle and closes at the limiter. Boost goes toward `MAX_BOOST` ×
  (throttle × rpm / `REFERENCE_RPM`)^`GAMMA`, the throttle after its map (✔ docs/REFERENCE.md "Boost"; the power's base
  capped at 1, ours, and the boost at the wastegate), easing by `LAG_UP` / `LAG_DN` each of the
  game's steps (1/333.33 s: what is left of the gap after one of them; ours are shorter and scaled to it).
- **Drivetrain**: the engine, the four wheels and what joins them are solved together each step (implicitly): the
  clutch (engine to the driven wheels through the gear and `FINAL`) and each differential are couplings that hold
  while they can and slip past a torque, passing that torque. The clutch slips past `MAX_TORQUE` ×
  engagement^1.5 (✔ docs/REFERENCE.md). A
  differential holds its two sides together up to `PRELOAD` + `POWER` (`COAST` when the drive is braking) × the
  torque coming into it, the clutch's last step through the gear and the front or rear share; past that the sides
  turn apart with that torque between them (0 locking: open, an equal share to each side). `[DIFFERENTIAL]` is the
  driven axle's; four-wheel drive (`TYPE=AWD`) has `[AWD]`'s front, rear and centre (`FRONT_DIFF_*`, `REAR_DIFF_*`,
  `CENTRE_DIFF_*`) and splits the engine's torque by `FRONT_SHARE`, a percent; `TYPE=AWD2` `[AWD2]`'s, its centre a
  viscous coupling, `CENTRE_RAMP_TORQUE` N m per rad/s between the axles up to `CENTRE_MAX_TORQUE` (open-ac's
  reading). `[GEARBOX] INERTIA` turns with the driven wheels while in gear, by the gear's ratio squared.
  - ✔ The MX-5's limited slip (`POWER=0.6`) holds its rear wheels together under power round the circle, as in the
    game; coasting they part by the circle (docs/REFERENCE.md). The automatic clutch engages between `MIN_RPM` and `MAX_RPM`, out while a shift
  lasts (✔ the game's engagement at launches, by the engine's rpm). The automatic gearbox shifts up past `UP` and down under `DOWN` (by the car's speed through the gear) and
  goes to first when the throttle opens, to reverse when asked and slow. It also shifts up where the engine has no more
  to give, whatever `UP` says: the driven wheels at 99% of the limiter (or of the rpm where the torque falls under a tenth
  of its peak, if sooner) and the car's speed within 3% of that, so not while they spin. Cars name an `UP` at the limiter
  or within the tires' slip of it (the Supra MkIV 6800 of 6800), which the car's own speed never reaches (open-ac's rule).
- **Shifts** (✔ docs/REFERENCE.md "Shifts"): each car's own, by its paddles, keys or automatic gearbox. Out of gear
  `CHANGE_UP_TIME` or `CHANGE_DN_TIME` (0.12 s where a file gives none, ours). Up: the throttle shut for
  `AUTO_CUTOFF_TIME` from the start, the clutch left in unless the car has an `UPSHIFT_PROFILE`. Down: the automatic
  clutch by `DOWNSHIFT_PROFILE` (let out until `POINT_0`, held out to `POINT_1`, in again by `POINT_2`), and the
  throttle blown open by `[AUTOBLIP]` (up to `LEVEL` by `POINT_0`, held to `POINT_1`, shut by `POINT_2`; the pedal's
  if more), but not from idle, where the automatic clutch is out already. With the player's own clutch only what
  `FORCED_ON` and `ELECTRONIC` say. A gear chosen outright (an H-pattern shifter) goes in at once, as before.
- **Electronics** (electronics.ini): ABS (`[ABS]`) and traction control (`[TRACTION_CONTROL]`), each as the player
  chooses: Off; Factory (the default), the car's own where `PRESENT` is 1; On, one for any car, from the car's own
  numbers where its file lists them (many cars without one do), else open-ac's (ABS: a slip ratio limit of 0.11 at
  250 Hz, as the game gives a car whose files list none; traction control: 0.1 at 150 Hz from 20 km/h, ours, as every
  car of the game lists one). `CURVE`'s levels are read, not yet chosen: the limit is `SLIP_RATIO_LIMIT`.
  - ABS decides at `RATE_HZ`. A wheel braking past `SLIP_RATIO_LIMIT` has its brake let go entirely; once it turns
    nearly as fast as the car moves (its slip ratio above −0.02) it has its brake again, entirely. The handbrake is
    not touched.
  - Traction control decides at `RATE_HZ`, above `MIN_SPEED_KMH`. A driven wheel spinning past `SLIP_RATIO_LIMIT`
    shuts the throttle entirely; once the driven wheels' slip is back under 0.02 the throttle is the pedal's again.
    The pedal reads as pressed.
  - ✔ The game: the same choices (its assists.ini's ABS and TRACTION_CONTROL 0, 1, 2), the brake let go and pressed
    whole in a cycle at the rate, the throttle shut and given back whole (docs/REFERENCE.md). The Corvette C7 at full
    throttle round the pad from 60 km/h: without traction control it spins in both; with it, both hold the same yaw
    (0.42..0.55 rad/s) and speed. (The cycle's depth not checked again since the tires
    were measured.)
  - The electronic differential lock (`[EDL]`, where `PRESENT` and `ACTIVE`; 51 of the install's cars, many with open
    differentials) brakes the faster of an axle's two driven wheels: by how much faster it turns (its speed over the
    slower's, less 1), from none at `DEAD_ZONE_*` to `BRAKE_TORQUE_*` at `MAX_SPIN_*`, `_POWER` or `_COAST` as the
    engine drives or brakes. ✔ docs/REFERENCE.md "The electronic differential lock".
- **Held at rest**: with its level speed under 0.1 m/s and the engine not driving the wheels (no gear, the clutch out,
  or the throttle under 0.05), the car is held: each step its level speed and its turn about the vertical shrink with
  a time constant of 4 ms, by a force at most its weight. On a slope it creeps downhill at the slope's pull × 4 ms
  (8 mm/s on 20%). It holds the same when placed and when stopped on the way; the engine's drive or a hit (more than
  its weight) moves it. A car is placed tilted to the ground under it, so it starts at rest on a slope.
  - ✔ Assetto Corsa holds its cars so (Abarth 500, automatic shifting and clutch, its telemetry): on the test ground's
    20% hill (`tools/make-test-track.py`, docs/TESTGROUND.md) the car creeps 7.5 mm/s at rest without the brake, and
    on 30% 11 mm/s, the same whether just placed or stopped after driving up in first; at the Nürburgring GP's start
    (0.6%) it stays within 0.1 mm/s. Full throttle in neutral leaves it held; the brake pressed (before the session
    starts) creeps a little less (6 and 9 mm/s).
- **Steering**: the rack moves `LINEAR_STEER_ROD_RATIO` × the steering wheel's degrees / `STEER_RATIO` (m), and each front
  wheel turns by its tie rod (`WBCAR_STEER` to `WBTYRE_STEER`, `TOE_OUT` longer) about its steering axis: the two wheels'
  own angles, the toe and the bump steer, the rear's too. `STEER_RATIO` alone is not the ratio the wheels turn by: they
  turn 0.84 to 1.6 times as far (the M3 GT2 1.34, ✔ the game 1.32..1.34; the MX-5 1.01..1.07; the drift cars to some
  57 degrees), and `CarSpec::steer_ratio` becomes the rods' own. Without the rods, the input × `STEER_LOCK` /
  |`STEER_RATIO`|. (A stick's or the keys' input through the assist, docs/DRIVING.md.)
- **Steering's force** (felt, not acting on the car: docs/FEEL.md): each front tire's lateral force at its trail
  behind the steering axis, through `STEER_RATIO`, is the torque at the steering wheel. The trail is the tire's own
  and the axis's. The tire's (pneumatic) from the brush model of a tire: a third of the contact patch's half length
  (the chord of the deflected tire, √(2Rδ − δ²)), falling to nothing as the combined slip reaches the peak of grip,
  as a/3 (1 − 3θ + 3θ² − θ³) / (1 − θ + θ²/3) (Pacejka, Tire and Vehicle Dynamics). The axis's (mechanical): where
  the line through `WBTYRE_BOTTOM` and `WBTYRE_TOP` (DWB) or `STRUT_CAR` (STRUT) meets the ground, ahead of the
  contact patch (formats "Physics keys"). On the test car at 60 km/h it peaks with the front tires at 3.6 degrees of
  slip and 78% of their most force, then falls while their force still grows: the wheel goes light near the limit.
- **Drawn**: the model at the body's place; each corner's `WHEEL_xx` subtree turned by its spin and steer and
  raised by its travel about the node's place, `DISC_xx` turned and steered, `SUSP_xx` steered and raised.
- **Aerodynamics**: for each wing, ½ ρ v² × `CHORD` × `SPAN` × the table's coefficient at `ANGLE` × the gain: downforce
  against the body's up (a negative one: lift), drag against the motion, both at the wing's `POSITION`. v is the wing's own
  motion, and the downforce only the part across it, as lift is: along the body's up alone, a tumbling car was driven by
  its own wings, from 180 to 510 km/h in a third of a second. The motion is through the air: the wind's velocity taken
  off it ("Wind" below).
- **Body contacts**: rays from the center of gravity to eighteen points of the car (`CarSim::find_body_points`) find the
  ground and walls it reaches; each pushes back with a stiff, damped spring and friction, the damping never more than
  stops the point within the step. At the wheels' height: the corners of its `collider.kn5` (the `INERTIA` box without
  one), the middle of its nose and tail, and the tires' outer sides, front and rear, and halfway between. At the roof's:
  the `INERTIA` box. (That box alone, before, was up to 0.8 m short of a car's ends and left the wheels outside: a
  Lotus 98T's went through the Nordschleife's rails.)

## Wind (`src/openac/sim/wind.h`)

The Enhanced weather's (docs/LIGHTING.md "The Enhanced weather"); the game's own weathers have none.

- **What a wing meets**: its motion less the air's, `velocity + ω × arm − wind`, so a headwind of 10 m/s at 30 m/s is
  drag at 40 m/s (1.78 times still air's) and a tailwind at 20 (0.44 times); a crosswind's drag pushes the car sideways
  (the drag is along the air the wing meets), and a wind faster than the car behind it pushes it along. Downforce
  follows the same speed. In AC's `aero.ini` the body's drag is usually one of the wings, so the body feels it too. No
  yaw-dependent coefficients: a wing's tables are by its `ANGLE` alone. A car at rest stays held (`kPinSpeed`).
- **Gusts** (ours): the speed swayed by ±25% (`kGusts`), three slow waves summed (37, 14.3 and 6.1 s long; at most 11%
  of the mean a second), the way fixed. Timed by the player's car's own clock (`CarState::time`, from 0 each time it
  is placed), so a session's gusts are the same each time, whatever the frame rate or `--race-seed`. Every car of a race
  (`sim::Field::set_wind`) meets the same air at the same time; the AI's pace (`sim/pace.h`) knows nothing of it, so
  its drivers simply feel it (a tailwind lengthens their braking a little, which their braking points correct as for
  any car).
- **Set**: `--wind <km/h>[,<degrees>]` (the way it blows towards, from +z towards +x; 60 unless given), the launcher's
  and the pause screen's Wind (0 to 60 km/h, the way kept). Unset in the Enhanced weather: 14.4 km/h
  (`light::kMadeWind`): the clouds' drift before the wind could be set (`7_heavy_clouds`' 10 m/s) over the factor
  aloft, 2.5 (docs/CLOUDS.md "Wind"). Changed mid-drive from the pause screen: from the next frame, clouds included.
  The falling rain leans with the same air (docs/RAIN.md "The falling drops").

### AC's own wind, for comparison (facts only)

- Kunos added wind in 1.14 (May 2017: "Added wind algorithm"; acServerManager "Added Wind"; Python `getWindSpeed`,
  `getWindDirection`; 1.14.1 "Added relative wind direction indicator to Realtime App"), per the changelog as
  copied at assettocorsamods.net/threads/assetto-corsa-v1-14.930.
- Online, each `[WEATHER_n]` of `server_cfg.ini` has `WIND_BASE_SPEED_MIN` and `WIND_BASE_SPEED_MAX` (a session's
  speed between them; 0 when absent, at most 40 in hosts' panels), `WIND_BASE_DIRECTION` (degrees, 0 north, 90 east)
  and `WIND_VARIATION_DIRECTION` (± degrees about it). Read by Content Manager (gro-ove/actools,
  `AcManager.Tools/Objects/ServerWeatherEntry.cs`, MS-PL, facts only) and described in Shockbyte's guide "How to
  configure weather settings on your Assetto Corsa server".
- Offline, `race.ini`'s `[WIND]` has `SPEED_KMH_MIN`, `SPEED_KMH_MAX` (km/h) and `DIRECTION_DEG`, as Content Manager
  writes them (`AcTools/Processes/Game.Properties.cs`); its own UI shows a direction as a compass point, 0 north
  (`LocalizationHelper.ToDisplayWindDirection`), and offers it flipped (+180) as "from".
- Whether the game's wind acts on a car's aero is not documented publicly; community apps (Overtake.gg's "Track
  Conditions") colour a headwind as more downforce. Not measured by us yet: the reference harness's coast-down in a set
  wind would tell (docs/APPROACH.md). Ours is the plain relative-air model above either way.

## Our choices

Gravity 9.81 m/s²; air 1.22 kg/m³; the slip floor 3 m/s; a held clutch's coupling
2000 N m s; the body's contacts 400 N/m and 40 N s/m per kg, friction 0.5; walls' friction 0.3.

## Not yet

The steering's force from the longitudinal forces (the scrub radius) and the load (the axis's inclination and
caster), and at a standstill; the axis's geometry as the wheel turns and moves. The differentials' locking (`POWER`,
`COAST`, `PRELOAD`) checked against more cars, the centre's of four-wheel drive; `RELAXATION_LENGTH`, `ROLLING_RESISTANCE_SLIP`, `FALLOFF_SPEED`; tires that heat, cool and wear in a drive; the wings'
height tables and angle changes; `PACKER_RANGE`; the hubs' inertia; the limiter's `LIMITER_HZ`; the window an H-pattern shifter needs (`VALID_SHIFT_RPM_WINDOW`); the depth of the ABS
cycle checked again with these tires; fuel use; damage.
