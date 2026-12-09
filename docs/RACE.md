# Races

So far a race is its grid: the launcher fills it, and the other cars stand on it in the drive. They do not drive, cannot be
hit and make no sound; nobody sits in them; nothing starts, counts or ends the race's laps. The player drives as on a hot
lap, from their place, with the same pause screen and results ([PAUSE.md](PAUSE.md)).

## The grid

`src/openac/launcher/grid.h` makes it from the session's choices; the launcher lists it and the drive gets the same one.

- **Places**: the layout's `AC_START_n`, no more than its pit boxes (`ui_track.json` `pitboxes`). The session keeps the
  opponents asked for: a smaller track takes fewer, the next larger one all of them again.
- **Same car**: the player's.
- **Same class**: the cars that share the player's car's class, from the one after it in the list on, round and round. The
  class is the first tag that starts with `#` in `ui_car.json` (docs/formats/assetto_corsa.md "Pictures and texts for
  choosing"). A car alone in its class races up to seven of its kind (street, race) with the nearest power for their
  weight, within half as much again.
- **Choose cars**: each place's, beginning with the grid as it stood.
- **Skins**: each car's in turn, the player's own first, so the same car comes in every livery before one comes twice.

## The drive

`--race <laps>`, and an `--opponent <car folder>[/skins/<skin>]` for each other car, from the front of the grid, the
player's place (`--place AC_START_n`) passed over. On the Quest they are lines of `args.txt`.

`src/app/other_cars.h`: each car is stood on its place by its own physics (`sim::CarSim::place`), then drawn where that put
it. It is drawn at the detail level `data/lods.ini` has for its distance from the eyes (`formats/ac/car_lods.h`), without
the cabin only its driver sees, its meshes of one material joined into one draw. A car that several drive is read once; its
pictures are shared between its levels and skins.

They are drawn as the world is, but as things that go their own way (`Item::travels` in `render/forward.h`):

- **Shadows**: a map of their own around the eyes, drawn every frame one of them is within its reach (`--others-shadows
  <meters>`, 100; faded out over the last fifth). One plain detail level casts for all the others.
- **Motion** for TAA and space warp: each car's own, kept by item (cars of one kind share a model).
- **Wheels** that turn, steer and ride, on the detail levels shown nearer than 45 m; farther, they are part of the body.
- They show in mirrors, not in the reflections on the player's car.

`--other-cars <level>,<pixels>`: the most detailed level drawn, and their largest pictures. 0,2048 on a PC; 1,1024 on the
Quest, where the second level stands in for the main model from nearby too.

✔ On a Quest 3, the Miata on Magione's grid with 11 different cars, parked, TAA over 2x MSAA, space warp, dynamic
resolution, perspective stereo mirrors:

| | frames a second | eyes at | GPU time of a frame, ms | draws | recording, ms | pictures, MB |
|---|---|---|---|---|---|---|
| 12th, alone | 36 | 1.20 | 22 | 325 | 2.2 | 617 |
| 12th, 11 cars, 1,1024 | 36 | 1.10 | 25.6 | 547 | 4.4 | 617 + 358 |
| 12th, 11 cars, 0,2048 | 36 | 1.05 | 26.3 | 547 | 4.4 | 617 + 520 |
| first, alone | 36 | 1.20 | 25.0 | 250 to 290 | 2.6 | 617 |
| first, 11 cars behind, 1,1024 | 36 | 1.20 | 26.3 | 260 | 4.2 | 617 + 358 |

✔ The same on Brands Hatch Indy (866 MB of the track's and the player's pictures), up to 23 cars of 13 kinds:

| | frames a second | eyes at | GPU time of a frame, ms | draws | recording, ms | the cars' pictures, MB |
|---|---|---|---|---|---|---|
| 24th, alone | 36 | 1.20 | 23.0 | 378 | 2.9 | |
| 12th, 11 cars ahead | 36 | 1.18 | 25.9 | 594 | 4.8 | 358 |
| 24th, 23 cars ahead | 36 | 1.12 | 25.7 | 784 | 5.8 | 482 |
| 12th, 11 cars ahead and 12 behind | 36 | 1.12 | 26.4 | 594 | 6.1 | 482 |

## The driver

`src/openac/sim`, without graphics: `racing_line` (the road), `pace` (what the car can do there), `driver` (hands and feet). It
drives the car the player would, through the same inputs, with the same physics.

- **The line** is the layout's `fast_lane.ai`, as points 2 m apart: the bend over 6 m either side, the slope and crest over
  12 m, and from the ground under it the height, the bank and the surface's grip. A lap recorded on past its start is cut
  there; a line whose ends are 40 m or more apart is a road from one end to the other.
- **The pace** is each car's own: its tires' peaks under the load its weight, the turn, the braking and its wings put on each
  axle (`CarLimits`, the simulation's formulas), its brakes, its gears and torque. From the fastest each bend allows, back
  round the lap for braking, then forward for the engine. 94% of the grip across is used, 88% along; over a crest at least
  3.5 m/s² must still press the car down. The line's recorded speeds are another car's: not used.
- **Steering** asks the front tires for a force, not the wheels for an angle: what the line's bend, the way back to the line and
  the car's own turning need, as the slip angle that gives it, from the way the front wheels move. That is opposite lock in a
  slide. With the rear tires past their peak it lets the car straighten. Running wide with the front tires at their most, it slows.
- **Pedals** follow the pace, less as wheels spin, lock (each as much as it carries) or the rear slides, where the throttle goes
  to neither driving nor holding. It shifts by which gear pushes hardest, matches revs going down, and takes no gear high in
  its revs in a turn.
- **Mistakes**: 2 m wide, a slide or leaving the road is remembered, and the way there taken 4% or 8% slower from then on.
  Off the road it drives back at up to 43 km/h, reversing out of what it is stuck against; after 20 s without getting on (3 s
  on its roof) it is to be put back on the road (`Driver::stuck`).

`open-ac --drive-check <laps> --track <folder> [--layout <name>] [--cars <name>,... | all]` laps it without a window and lists
each car's times and what went wrong (`--trace <s>`: the car's state as it goes). `--follow <km/h>` has it drive the player's
car in a drive.

✔ Magione: each of the install's 178 cars with physics data laps five times without leaving the road.

✔ Five laps of the 41 circuit layouts at hand in 20 varied cars: 817 of 820 runs without leaving the road or being put back (not:
the Lotus 98T and the Tatuus on the Eiger's `ktrail`, the Cobra once on the Highlands' long layout). The Nordschleife's tourist
layout is a run to a closed road's end, which all 20 reach. Trento-Bondone, a hill climb: 9 of 20; its hairpins' radius is about
7 m, and the F2004's tightest turn 14 m.

## The grid drives

`src/openac/sim/field`: each other car is a whole car with the player's physics and a driver of its own. All are moved on by
the frame's steps on two or three threads while the player's car is, and the frame waits for them. Each sees the others, and
the player, as they were when the frame's steps began, so the outcome does not depend on the threads.

- A driver slows for the car ahead on its way to the line or along it, to stay 2.5 m and 0.35 s behind. Nobody passes yet: a
  grid becomes a train behind its slowest. A car beside the road is passed.
- They stand for 5 s, then go (until there are lights). Restart puts them all back. One that is stuck is put back on the line
  where nobody is near.
- Nothing touches yet: the player drives through them.

`--drive-check <laps> --together` fills a layout's grid with `--cars` and drives them at once. ✔ Brands Hatch Indy (five laps,
13 kinds of car), Spa, Magione, Monza, Laguna Seca and Zandvoort (three laps, those 13 kinds, then all Miatas), 18 to 26 cars:
none put back, none ever inside another.

**On the Quest 3**, 23 other cars and the player's driven by the AI, 36 fps, `--field-threads` beside the one that draws:

| Brands Hatch Indy | 0 | 1 | 2 (chosen) | 3 |
|---|---|---|---|---|
| physics of all 23, ms a frame | 4.5 | 4.5 | 4.5 | 4.8 |
| the frame waited, ms | 4.5 | 2.2 | 1.4 | 1.3 |

Spa takes the most, 5.9 ms (1.9 waited); the Nordschleife 3.7; Magione 4.1 with the 17 that fit its grid. No late frames but
in the first seconds. That is a fifth of what was feared: nearly all of a car's step was rays cast at the track. The
track's triangles are now kept cell by cell with their boxes, and the body's rays are left out when nothing is near it: a
Miata alone on a PC went from 36 to 6.7 µs a step at Magione and 21 to 6.9 at Spa, with the same laps to the millisecond.

## Plan

| | What | Done when |
|---|---|---|
| 1 | The grid chosen and standing | ✅ |
| 2 | A driver that laps any car on any track ("The driver") | ✅ 817 of 820 runs; its pace against the game's own AI to be measured (with 7) |
| 3 | The grid drives | 24 cars lap together on the Quest at 36 fps, with shadows (✅) and no smearing (✅ in pictures on a PC; to be seen in the headset) |
| 4 | Contact, and room for each other | a full grid races ten laps without a pile-up; a car can be passed, and passes |
| 5 | The race itself | lights, positions, laps counted, a finish and its results |
| 6 | Other cars heard, and drivers in them | a car alongside is heard where it is |
| 7 | Strength | the player chooses how fast they are; a race is close at the right setting |

**3. The grid drives.**
- ✅ They drive, 24 on the Quest ("The grid drives").
- ✅ They have shadows and motion of their own, and wheels that turn and steer ("The drive").
- ✅ Their shadows reach 100 m: 0.7 ms of the Quest's GPU with 24 cars at Brands Hatch Indy, as much as at 50 m
  (docs/PLAN.md "How far shadows reach"). Nothing is under a car beyond that.

**4. Contact, and room for each other.** The largest step, and the one to tune by driving.
- Car against car: each car's `colliders.ini` boxes, as an impulse at the point of touch, with the hit's sound and vibration.
  No damage.
- Each driver knows who is ahead, behind and alongside, and has the road's width to use: leaves a car's width, moves off the
  line to pass, brakes earlier behind another, gives way when it is not going to work.

**5. The race itself.** Lights and a held grid; each car's laps by the timer the player's has (`hud::LapTimer`); positions and
gaps in the HUD API (1.1, which only adds); the flag for everyone once the leader is done; results by place. Restart puts the
whole grid back.

**6. Heard and seen.** The nearest few cars' engines and tires from their own banks, by distance and with the Doppler shift; a
driver at the wheel at the near detail levels.

**7. Strength.** One setting in the launcher, as a share of what the car can do, with a little spread between drivers.

Not in this plan: pit stops, fuel and tire wear, damage, flags and penalties, qualifying, online.
