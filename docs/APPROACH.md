# Approach

How open-ac finds out what Assetto Corsa's files mean and how its cars behave, and how the simulation is built from
that. The physics is the main subject; sound, tracks, scripts and online follow the same method.

## Principles

1. **Our own code, from facts.** Every behavior is written by us from facts recorded in `docs/`: what a file's keys
   mean, what the car does in a measured test. Never from Assetto Corsa's or Custom Shaders Patch's program code in any
   form (disassembly, decompiler output, ports or translations of either, someone else's included).
2. **Facts from public sources and from observation.** Key meanings come from published documentation and from open
   projects whose licenses allow reading. Behavior comes from measuring the real game driving, never from its
   binaries.
3. **Close, measured, and said so.** Each car has a scorecard of how near our simulation comes to the game's in the
   tests below. Nothing claims parity it has not measured.

## Sources

| Source | Read for | Use |
|---|---|---|
| The player's install: car and track files, `sdk/` (its template car, the audio pipeline notes) | the files' structure and values | read at run time; never committed |
| CSP's wiki (github.com/ac-custom-shaders-patch/acc-extension-config/wiki) | the meaning of vanilla and extended keys | facts in `docs/`, in our own words (the pages carry no license) |
| CSP's Lua SDK (acc-lua-sdk, MIT) and shaders (gitlab.com/ac-custom-shaders-patch/public/acc-shaders, MIT) | the script API's shape; how materials and shaders are meant to look | may be used under MIT, with notices |
| Content Manager (gro-ove/actools, MS-PL) | file formats (AI lines, LUTs, data packs), the install's layout | facts only; no code copied (open-ac is MIT) |
| AssettoServer (AGPL-3.0) | the online protocol, AI lines | facts only; no code copied |
| librecorsa (AGPL-3.0) | an independent physics design that reads AC's car data | ideas and facts only; no code copied |
| Community docs (overtake.gg, assettocorsamods.net, GTPlanet threads on `tyres.ini` and the shared memory) | key meanings, units | facts, checked against measurement |
| Vehicle dynamics literature (tire models, suspension kinematics, drivetrains) | the models themselves | ours to write |

**Never read**, whatever the license says: anything derived from the game's or CSP's binaries.

- thesupersupersigma/rustyAC and rustyACVanilla: a port of `acs.exe` checked against it bit for bit.
- taskbar198/acdecomp: a decompilation of the game.
- SimonTek27/ksengine and ColleyLi/projectd-core: AC-style engines and tire code of unknown origin.
- Kn5Decrypt and anything else that removes CSP's model encryption.

A source found later that says it matches the game "exactly" or "bit for bit", or was built by comparing against its
executable, joins this list without being opened. Whoever has read one of these does not write open-ac's physics.

## Observation: the reference harness

The game is measured while it drives, through the telemetry it publishes for dashboards and motion rigs: three shared
memory pages (physics, graphics, static), written while a session runs. The physics page has per wheel the slip ratio
and angle, the load, the tire core and surface temperatures, pressure, the suspension travel and the wheel's angular
speed; for the car the speed, accelerations, velocity, the engine's rpm, gear, the pedals and the steering angle, the
turbo's boost and the fuel. Its layout is the one community readers document.

The harness (`tools/ac-reference.py`, `tools/reference`; how to run it and what it has measured: docs/REFERENCE.md):

1. **A logger** running inside the game's Wine prefix (Proton) or beside it on Windows: it samples the physics page at
   the physics rate and writes a trace (CSV or a small binary format) with the session's car, track, setup and the
   game's version, plus CSP's when present.
2. **Scripted inputs** into the game through a virtual controller (a uinput device on Linux, which the game sees as a
   pad or wheel): step steer, ramp steer, a brake test from speed, a full-throttle run through the gears, a coast-down,
   a constant-radius circle. Laps with the inputs recorded from the game's own AI or a person driving give the inputs
   for a lap test.
3. **Replay in open-ac**: the same inputs from the same state, our simulation's trace written in the same format.
4. **Comparison**: per test and per channel, the difference over time (yaw rate, lateral acceleration, slip angles,
   loads, rpm, lap time), charted and summarized into the car's scorecard.

The tests isolate one subsystem each where they can (a coast-down measures drag and rolling resistance before the tire
model; a straight-line launch the engine and gearing; the circle the steady-state tire forces), so a change is checked
against the test that measures it. Traces are the player's own, from their own install: they stay out of the
repository like the content. The repository keeps the harness and the summaries.

The same harness covers CSP's extended physics: the game runs with CSP installed, the trace notes CSP's version, and a
car with `VERSION=extended-2` is measured as it drives there.

## The simulation

Fixed step and deterministic: the same inputs from the same state give the same trace, on every platform (replays,
online, and the comparison above depend on it). It runs on its own thread at a rate independent of the display.

```
car             one rigid body: mass, inertia, center of gravity (car.ini)
 ├─ wheels      per corner: suspension (geometry, springs, dampers, bump stops, anti-roll bars; suspensions.ini),
 │              tire (forces from slip and load, temperatures, pressure, wear; tyres.ini), brakes (brakes.ini)
 ├─ drivetrain  engine (torque curve, turbo, limiter; engine.ini, power.lut), clutch, gearbox, differentials
 │              (drivetrain.ini)
 ├─ aero        wings and body: lift and drag by height, yaw and the wing's angle (aero.ini and its LUTs)
 └─ electronics ABS, traction control, ERS (electronics.ini, ers.ini)
road            the track's surfaces under each wheel: grip, bumps, sound (surfaces.ini)
```

- **Our model first, then the game's behavior.** Each subsystem starts as standard vehicle dynamics fed by the car's
  own values, so every car drives plausibly early on. The reference tests then pull each subsystem toward what the game
  does with the same values, one measured test at a time; what a key does is recorded in `docs/` as it is found.
- **Variants by the car's version.** A subsystem has a vanilla variant and, for cars with `[HEADER] VERSION=extended-N`
  in `car.ini`, an extended one where CSP's keys change it (tire thermal models, DWB2, COSMIC suspension, brakes, TC2,
  aero maps). A car whose keys name a variant we do not have yet drives on the vanilla one, and the manager says so.
- **Car scripts** (CSP's `script.lua` in a car's data) are not run until the Lua layer exists; cars that need one are
  listed as such.

## The rest, the same way

| Part | Facts from | Behavior from |
|---|---|---|
| Sound | the FMOD Studio banks' structure (open parsers, Apache-2.0 and MIT, read for facts); `GUIDs.txt` | recordings of the game, the same scripted runs; our own playback of the banks' events, mixed by us (no FMOD runtime) |
| Tracks | `models.ini`, `surfaces.ini`, `map.ini`, cameras, AI lines (`fast_lane.ai`, `pit_lane.ai`), the `AC_*` placement nodes | the game's own placement of cars, pits and timing |
| Materials | the `ks*` shader names and their properties in the models; CSP's MIT shaders | pictures of the game, same car, place and light |
| Lua (CSP) | the MIT SDK's API definitions | the scripts' own documented intent; each call measured where it matters |
| Online | AssettoServer's behavior, read for facts; CSP's documented server options | a local AssettoServer and the game connected to it |

## Files that do not load

Models encrypted by CSP and data packs locked to a checksum stay unloadable: open-ac detects them and says which car
and why in the manager, and does not try to read them.
