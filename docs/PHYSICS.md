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
  the rear `WHEELBASE` × `CG_LOCATION` behind. Each wheel's center at rest is |`BASEY`| below the center of
  gravity: the car stands that high plus the wheel's radius, less the tire's give under its load. That matches the
  height `GRAPHICS_OFFSET` puts the model at (its origin on the ground) within 2 mm on two stock road cars and 2 cm
  on a third, with `ROD_LENGTH` (0.06 to 0.18 m on them) left out; with it the cars stand up to 17 cm high.
  ❓ How `ROD_LENGTH` acts is open (unused), and a stock race car stands 14 cm lower in its model than this gives.
- **Suspension**: a ray from the top of the wheel's travel down the body's up axis finds the ground. The wheel has
  no mass of its own: its travel is where the spring and the tire carry the same load. The spring carries the
  corner's share of the car's weight at the design position, plus `SPRING_RATE` × travel, plus the progressive
  rate's ½ k s² in compression, plus `BUMP_STOP_RATE` past `BUMPSTOP_UP`. The wheel hangs no lower than
  `BUMPSTOP_DN`. The damper's force goes by the travel's speed (the slow rate up to the threshold, the fast one past
  it). The anti-roll bar adds its stiffness × the travel's difference across the axle to the more compressed side
  and takes it from the other. The load on the tire is the tire's deflection × `RATE` plus the damper and the bar.
  A tire on the ground the step before rolls onto a surface up to ¾ of its radius above its bottom (a kerb); higher
  (a rail's top, a wall's) it meets side-on, and the ray goes on to the surface below. A tire in the air lands on
  whatever is under it. (open-ac's: with the ray alone, a wheel running beside a guardrail stood on the rail's top,
  its spring at the bump stop, and threw the car up at 8 m/s.)
- **Heave springs** (`[HEAVE_FRONT]`, `[HEAVE_REAR]`; 9 of the install's 178 cars, the prototypes, the Formula 1
  cars and the Tatuus, whose front corners have no spring or damper of their own): a third spring between the
  axle's two wheels, on their mean travel; half its force goes to each wheel. Its keys are the corners' (its
  `BUMP_STOP_RATE` the corners' when it has none). Its damper goes by the wheels' mean travel speed, half at each.
  (open-ac's model: the spring compresses by the mean of the two travels, as a spring between two rockers does.)
- **Tires**: the peak force is `D_REF` × `FZ0` × (load / `FZ0`)^`LS_EXP`, the same for each direction with its own
  numbers, times the camber factor (`DCAMBER_*`, of the static camber) and the surface's `FRICTION`. The slip ratio
  and the slip angle's tangent are each divided by their peak (the peak slip ratio is ours; the peak angle is
  `FRICTION_LIMIT_ANGLE`) and combined into one slip s: the force is 2s / (1 + s²) of the peak up to s = 1, then
  falls toward `FALLOFF_LEVEL`, faster with `FALLOFF_SPEED`, split between the directions in the slips' proportion.
  Slip speeds are measured against the wheel's speed over the ground, never less than a floor.
- **Wheel spin**: each wheel's spin is updated implicitly in its tire's longitudinal force, so stiff tires stay
  stable at the step. Brakes (each front wheel `MAX_TORQUE` × `FRONT_SHARE` at the full pedal, each rear `MAX_TORQUE`
  × (1 − `FRONT_SHARE`); the handbrake on the rear) and rolling resistance (`ROLLING_RESISTANCE_0` + `_1` × speed²)
  slow a wheel toward a stop and never past it.
  - ✔ The brakes' split per wheel is the game's (docs/REFERENCE.md: the Abarth 500's decelerations at a quarter, half
    and three quarters of the pedal within 7%).
- **Mass**: `TOTALMASS` and the fuel at 0.74 kg a litre (`[FUEL] FUEL`) in the tank (`[FUELTANK] POSITION`): the
  center of gravity moves toward the tank by the fuel's share of the mass.
- **Engine**: the pedal opens the throttle through `throttle.lut` (pedal percent → throttle percent; read by its
  name, which no file gives). Full-throttle torque from the power table at the engine's rpm, times (1 + boost); with the throttle
  closed, a braking torque growing from nothing at idle to `COAST_REF`'s torque at its rpm, and on beyond. The
  throttle opens by itself below idle and closes at the limiter. Boost goes toward `MAX_BOOST` × throttle ×
  (rpm / `REFERENCE_RPM`)^`GAMMA` (capped at 1 and at the wastegate), easing by `LAG_UP` / `LAG_DN` each of the
  game's steps (1/333.33 s: what is left of the gap after one of them; ours are shorter and scaled to it).
- **Drivetrain**: the engine, the four wheels and what joins them are solved together each step (implicitly): the
  clutch (engine to the driven wheels through the gear and `FINAL`) and each differential are couplings that hold
  while they can and slip past a torque, passing that torque. The clutch slips past `MAX_TORQUE` × engagement. A
  differential holds its two sides together up to `PRELOAD` + `POWER` (`COAST` when the drive is braking) × the
  torque coming into it, the clutch's last step through the gear and the front or rear share; past that the sides
  turn apart with that torque between them (0 locking: open, an equal share to each side). `[DIFFERENTIAL]` is the
  driven axle's; four-wheel drive (`TYPE=AWD`) has `[AWD]`'s front, rear and centre (`FRONT_DIFF_*`, `REAR_DIFF_*`,
  `CENTRE_DIFF_*`) and splits the engine's torque by `FRONT_SHARE`, a percent; `TYPE=AWD2` `[AWD2]`'s, its centre a
  viscous coupling, `CENTRE_RAMP_TORQUE` N m per rad/s between the axles up to `CENTRE_MAX_TORQUE` (open-ac's
  reading). `[GEARBOX] INERTIA` turns with the driven wheels while in gear, by the gear's ratio squared.
  - ✔ The MX-5's limited slip (`POWER=0.6`) holds its rear wheels together under power round the circle, as in the
    game; coasting they part by the circle (docs/REFERENCE.md). The automatic clutch engages between `MIN_RPM` and `MAX_RPM`, out while a shift
  lasts. The automatic gearbox shifts up past `UP` and down under `DOWN` (by the car's speed through the gear) and
  goes to first when the throttle opens, to reverse when asked and slow. It also shifts up where the engine has no more
  to give, whatever `UP` says: the driven wheels at 99% of the limiter (or of the rpm where the torque falls under a tenth
  of its peak, if sooner) and the car's speed within 3% of that, so not while they spin. Cars name an `UP` at the limiter
  or within the tires' slip of it (the Supra MkIV 6800 of 6800), which the car's own speed never reaches (open-ac's rule).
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
    (0.42..0.55 rad/s) and speed. The depth of the cycle is our tire's: it peaks at a greater slip than the game's, so
    some wheels the game's ABS works on stay under the limit in ours.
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
- **Steering**: the front wheels turn by the input × `STEER_LOCK` / |`STEER_RATIO`| (a stick's or the keys' input through
  the assist, docs/DRIVING.md; a negative ratio turns them by its size, as the game does: formats "Physics keys").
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
- **Body contacts**: rays from the center of gravity to twelve points on the `INERTIA` box (from the wheels' height
  to the roof) find the ground and walls the body reaches; each pushes back with a stiff, damped spring and
  friction.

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

Gravity 9.81 m/s²; air 1.22 kg/m³; the slip floor 3 m/s; the peak slip ratio 0.12; a held clutch's coupling
2000 N m s; a shift 0.12 s; the body's contacts 400 N/m and 40 N s/m per kg, friction 0.5; walls' friction 0.3.

## Not yet

The steering's force from the longitudinal forces (the scrub radius) and the load (the axis's inclination and
caster), and at a standstill; the axis's geometry as the wheel turns and moves. The differentials' locking (`POWER`,
`COAST`, `PRELOAD`) checked against more cars, the centre's of four-wheel drive; the electronic differential lock
(`[EDL]`); `CX_MULT`, `CAMBER_GAIN`, camber from the suspension's
motion, `RELAXATION_LENGTH`, `ROLLING_RESISTANCE_SLIP`, `SPEED_SENSITIVITY`; tire temperature and wear; the wings'
height tables and angle changes; `PACKER_RANGE`; `ROD_LENGTH`; the hubs' masses; the shifts' times (`CHANGE_UP_TIME`); the tire's longitudinal peak slip and the ABS
cycle's depth with it; fuel use; damage.
