# Races

A race is its cars and its referee: the launcher fills the grid; the lights start it; the others race from it, pass, make
mistakes and can be hit; each car's laps and place are counted to the flag. The other cars make no sound and nobody sits in
them. The pause screen and the results are in [PAUSE.md](PAUSE.md).

## The grid

`src/openac/launcher/grid.h` makes it from the session's choices; the launcher lists it and the drive gets the same one.

- **Places**: the layout's `AC_START_n`, no more than its pit boxes (`ui_track.json` `pitboxes`). The session keeps the
  opponents asked for: a smaller track takes fewer, the next larger one all of them again.
- **Same car**: the player's.
- **Same class**: the cars near the player's in power for weight (`specs` `bhp` and `weight` in `ui_car.json`), the nearest
  first and the player's own last, round and round. First those of its class, the first tag that starts with `#`
  (docs/formats/assetto_corsa.md "Pictures and texts for choosing"), with up to 1.1 times its power for weight or as much
  less; the tag alone says little of pace (`#sportscars` spans 2.5 times, `#small sports` 1.9, `#gte-gt3` 1.3). Fewer than
  seven are filled up to seven with the nearest of its kind (street, race) in the same reach. With fewer than two the
  reach widens by 0.05 at a time, to 1.2 at most: a grid with few like it has more of those and of the player's car, not
  faster or slower ones; with none even then, it is the player's car. Until 2026-12-18 it was 1.2, then up to 1.5 for three: a
  GT86 on a headset with 33 cars met a Z4 4 s a lap faster than the Abarth beside it and a Miata 4 s slower than itself (Highlands
  short). Now the Abarth and the MX-5 ND, all three within 1.4 s. A car whose file does
  not give both figures races its whole class, and is not picked for another's.
- **Choose cars**: each place's, beginning with the grid as it stood.
- **Skins**: each car's in turn, the player's own first, so the same car comes in every livery before one comes twice.

## The drive

`--race <laps>`, and an `--opponent <car folder>[/skins/<skin>]` for each other car, from the front of the grid, the
player's place (`--place AC_START_n`) passed over. On the Quest they are lines of `args.txt`.

`src/app/other_cars.h`: each car is stood on its place by its own physics (`sim::CarSim::place`), then drawn where that put
it. It is drawn at the detail level `data/lods.ini` has for its distance from the eyes (`formats/ac/car_lods.h`), without
the cabin only its driver sees, its meshes of one material joined into one draw. A car that several drive is read once; its
pictures are shared between its levels and skins.

A car with no lower levels of its own (a mod's single model, no `lods.ini`) is given three made from its model, drawn
from 15, 45 and 200 m as Kunos' usually are (times the levels' detail: the Quest's half, where the first stands in for
the model from 0 to 22.5 m as Kunos' second level does), each simplified so that nothing moves by more than 0.7 mrad seen
from where it starts (`formats/ac/kn5_simplify.h` `simplify_for_distance`; `--made-levels on|off|<mrad>`). Its normals
weigh in as the shading they make: meshoptimizer weighs an attribute's change across a triangle times the triangle's
size, so a normal turned by about 4 degrees across thirty pixels counts as the whole change allowed. Its open edges are
held (no sky showing between a door and its wing) and its triangles kept of even sizes (the light the car's own shape
lets in, `render/sky_visibility.h`, is per vertex: spread over long thin triangles it streaks across a panel). They are
kept in the car's folder as Content Manager keeps the levels it makes: `<model>_openac_lod_<m>m.kn5` with a `.key` beside
it naming the model's size and time, the angle, the distance and the simplifier's version, made again when those change. The
launcher makes them ahead on the Quest ([LAUNCHER.md](LAUNCHER.md) "Building LODs"); a drive makes what is missing.
On the Quest a grid of 23 with six of a 308K-triangle mod Miata (no levels: 1.81M triangles a frame) took 37.1 ms of GPU
at eyes 1.25; the Kunos Miata in their place, 27.2 (motion 8.7 to 3.8, eyes 24.6 to 20.4, shadows 1.6 to 0.7).

Triangles drawn (wheels counted four times), made on the PC in about 0.5 s for the three (read back in a few ms):

| model | Quest: 0-22.5 m | 22.5-100 m | 100 m on | PC: 15-45 m | 45-200 m | 200 m on |
|---|---|---|---|---|---|---|
| Kunos Miata's main model, 183K, levels made | 63K | 18K | 4K | 36K | 10K | 2K |
| Kunos BMW M3 E30's, 110K, levels made | 64K | 18K | 5K | 44K | 10K | 2K |
| Kunos' own Miata levels (B, C, D) | 50K | 7K | 2K | 50K | 7K | 2K |

Seen side by side with the model at 5 to 120 m (a Quest's 22 pixels a degree), the made levels' shading is the model's.
Normals weighed in parts of each mesh's size instead (two levels, from 22 and 110 m), the Quest's nearest had 27K and
creases and blotches across the doors and the rear from 0 to 55 m. Tried and left: seams that never move (meshoptimizer
without Permissive, or seams over 20 degrees protected: a quarter more triangles, no better once normals weigh right);
the kept vertices moved to the simplifier's best places (the same look); twice the angle (34K nearest, blotches back on
the Miata's rear wing); open edges locked (11K more on the nearest).

They are drawn as the world is, but as things that go their own way (`Item::travels` in `render/forward.h`):

- **Shadows**: a map of their own around the eyes, drawn every frame one of them is within its reach (`--others-shadows
  <meters>`, 100; faded out over the last fifth). One plain detail level casts for all the others.
- **Motion** for TAA and space warp: each car's own, kept by item (cars of one kind share a model).
- **Wheels** that turn, steer and ride, on the detail levels shown nearer than 45 m; farther, they are part of the body.
- **Full grids**: on the Quest the levels change nearer still the more cars there are: as above up to 12 on the grid, at half
  those distances with 24, evenly between (`grid_scale()`; `--full-grid <0.1..1>`, the debug panel's Full grid LOD, on or
  off as it drives). The levels made for a car stay those made for the Quest's half. The middle one, then shown from 11 m, has
  wheels that turn in such a grid. From the back of 24 at Highlands: 1, 7 and 15 cars at the Quest's three levels, not 3, 14
  and 6; their triangles in the eyes 340K to 172K, and the same in the motion pass; 2.0 ms of the Quest's
  GPU ([PLAN.md](PLAN.md) "That grid on the Quest 3").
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

- They stand until the lights go out (without a race, for 5 s). Restart puts them all back. One that is stuck is put back on the line
  where nobody is near.

`--drive-check <laps> --together` fills a layout's grid with `--cars` and drives them at once. ✔ Brands Hatch Indy (five laps,
13 kinds of car), Spa, Magione, Monza, Laguna Seca and Zandvoort (three laps, those 13 kinds, then all Miatas), 18 to 26 cars:
none put back. ✔ With contact and passing, ten laps:

| | Cars | Passes | Hits | Hardest, m/s |
|---|---|---|---|---|
| Brands Hatch Indy | 24 | 129 | 1 | 3.3 |
| Spa | 24 | 171 | 0 | |
| Red Bull Ring | 24 | 174 | 0 | |
| Monza | 26 | 241 | 6 | 9.3 |
| Laguna Seca, all Miatas | 24 | 24 | 2 | 3.7 |

None put back, nor in 22 races of three laps on 11 layouts (1769 passes, 17 hits, the hardest 8.1 m/s). Alone, each of the 13 kinds
of car still laps five times without leaving the road at Brands Hatch, Spa, Magione, Monza, the Red Bull Ring, Zandvoort and Imola,
and twice round the Nordschleife. What is left is mostly side by side in tight chicanes, and one car into another that brakes harder
than it can (a driver looks past the car ahead, at the queue it is in and the bend it brakes for, which halved those).

`--seed <n>`: other drivers ("Each their own"); `--trace [<s>]`: the seconds before each hit (5 alone), and before each car
thrown up (faster than 3 m/s up: its wheels' loads and travel) or put back. Each car's line gives its fastest rise and where,
the summary how many flew.

**On the Quest 3**, 23 other cars and the player's driven by the AI, 36 fps, `--field-threads` beside the one that draws:

| Brands Hatch Indy | 0 | 1 | 2 (chosen) | 3 |
|---|---|---|---|---|
| physics of all 23, ms a frame | 4.5 | 4.5 | 4.5 | 4.8 |
| the frame waited, ms | 4.5 | 2.2 | 1.4 | 1.3 |

Spa takes the most, 5.9 ms (1.9 waited); the Nordschleife 3.7; Magione 4.1 with the 17 that fit its grid. No late frames but
in the first seconds. That is a fifth of what was feared: nearly all of a car's step was rays cast at the track. The
track's triangles are now kept cell by cell with their boxes, and the body's rays are left out when nothing is near it: a
Miata alone on a PC went from 36 to 6.7 µs a step at Magione and 21 to 6.9 at Spa, with the same laps to the millisecond.

## The start

- **On the grid** everyone stands in first, on the brake, with the clutch down until the start: the drivers
  (`Driver::wait`) and the player, whose clutch is automatic (`Drive::advance`; a clutch of the player's own,
  `auto_clutch` off, would be left to them). The player revs as they like and goes at once when the lights go out, with
  the throttle already down or not. Reverse does nothing until then.
- As the lights come on (`Field::ready`) the drivers bring their engines to their revs. From idle they lost up to 0.94 s
  over the first 60 m (half of the cars 0.19 or more, against 85% of the limiter).
- For the first 60 m (`kAway`) they keep the throttle down whatever the wheels spin, as a player does, in the dry and with
  nobody ahead to slow for: on 178 cars alone, at 60% of the limiter, 60 m in 4.45 s instead of 4.72, none turned by 15 degrees.
- ✔ The player's throttle held down through the lights, 178 cars: none moves before the start (the 911 Turbo S by 14 m in
  5 s before, the 488 GTB by 32); 60 m in 4.30 s instead of 4.60 (mean). 19 are slower
  than before, nearly all of them cars that had been rolling through their brakes. Three turn by more than 20 degrees with the revs at the limiter
  (Ferrari 312T, Maserati 250F 12 cylinder, Sauber C9); at 60% of it only the C9, which does so from idle too.
- ✔ The install's 178 cars, s to 60 m (mean): from idle 4.89, at 45% of the limiter 4.75, 65% 4.71, 85% 4.67 (none slower
  than from idle, none turned or moved before the start). Held in gear with the throttle down and only the brake instead,
  some push through their brakes (the 911 Turbo S by 34 m in 7 s, the SLS spun).
- ✔ A stand-in for a bold player, last on the grid (an AI driver at 100% strength that follows at 0.8 m and 0.1 s, with
  0.3 m beside it), in 90 races of a minute: Monza, Laguna Seca and Magione, each all Miatas, M4s or Z4 GT3s. Places it gains
  in 60 s: 5.3 from idle with 5 m/s² counted on behind another, 4.7 with the revs up, 3.6 with the braking as well. (An AI
  car put there gains about 2: the last can only gain.)
- ✔ The same with the stand-in's clutch held down as the player's now is, which makes its start better. Places gained
  after 5, 10, 15, 25 and 60 s: 0.7, 2.1, 3.2, 3.9, 4.2 with the drivers' throttle as it was, 0.4, 1.9, 3.2, 3.8, 4.1 with it
  held down for 60 m: it helps in the first seconds, and no more after (Magione's M4s and Miatas lose more places with it).
- Tried for the start without effect: the player given no more room than another AI car, defending before the first bend,
  every driver at their full pace for 1,500 m. Braking for bends at 95% of the grip instead of 88% made it 5.9.
- ✔ 128 races of three laps, 13 kinds of car at 95% strength (Monza, Monza 1966 road, Spa, Silverstone GP, Laguna Seca, Brands
  Hatch Indy), against the same before: cars in hits of 6 m/s and more 10 against 11, all hits 199 against 123; 16,619
  passes against 12,079, the winner's three laps 7% sooner at the six tracks; 3 cars put back against none, all at Monza 1966 (where the wide
  start straight ends, and between its guardrails).
- ✔ The same 128 races with everyone in first and the throttle held down off the grid: 16,950 passes, all hits 205, cars in
  hits of 6 m/s and more 16, eight of them in one pile-up on the Monza 1966 road 344 s in: a car that had spun came back
  onto the line at walking pace before others at 35 m/s (hits up to 32 m/s), as it could before. The starts alone, 96 at
  Monza and on the 1966 road each way, up to 32 s: no hit of 4 m/s or more, against 4 with the throttle as it was.
- To run many: one race a core (`taskset -c <n>`), not a few at once with the field's threads: 96 of these take 12 minutes
  on 12 cores.

## Contact

`src/openac/sim/contact`. A car's shape for others is its `collider.kn5`, a hull of a few dozen points that every car has (without
one: a box of `INERTIA`'s size). `colliders.ini` is not it: its boxes are thin plates under the car, for the ground.

- **Where they touch**: each hull as it lies, seen from above, and its height. Side by side they are pushed apart level, at both ends
  of what they share; one on top of the other, up and down, over the area they share.
- **What it does** (choices of ours): an impulse at each place, at the height of the centers of gravity, 15% of the approach speed
  given back, friction 0.25. No damage.
- **When**: every step. Cars near enough to touch before the frame's steps are over are moved step by step together, the player
  with those beside them; all others each on its own. The outcome is the same for any number of threads.
- **Heard and felt** as a hit against a wall is.
- A car without physics data stands on the grid and is not touched.

## The road's width

The AI file gives the road's width either side of the line (docs/formats/assetto_corsa.md), and mostly that is the road. Where
the road plainly goes on past it, the edge is moved out (`sim::RacingLine`, once, as the track loads: 4 ms at Monza 1966):

- **Looked for** every 10 m, across from just inside each edge outward in 0.5 m steps, up to 30 m: on as long as the ground is
  the same physical mesh as the road at the edge, a surface that is valid track (not the pit lane, not a wall), with no step
  of more than 6 cm from the road's own slope.
- **Stopped** at anything standing on the road: between each look and the next, looked along 0.25 and 0.6 m above the
  ground for a face steeper than 45° (a rail on posts, a wall: thinner than the step between looks).
- **Taken** only where it is found for 80 m either side (the least over those 160 m), at least 2 m of it and at most 15 m,
  coming in and going out over 10 m along for each meter across.
- **Why the mesh**: run-off of the same surface as the road is its own mesh beside it, from the AI file's edge on (Vallelunga's
  `02ROAD005` beside `02ROAD002`, 0.3 to 0.5 m lower; Silverstone's `22TARMSIL_A_007` beside `22TARMSIL_A_`); Monza 1966's
  start straight is the very mesh the line is on, 23.9 m to the right of the line where the file's edge is 8.4 m. Without the
  mesh and the stretch, 8 of 9 tracks would widen somewhere, up to 30 m; with them, of the install's 58 layouts with a line,
  Monza 1966's three (the start straight, 528 m, up to 13.5 m; the full layout 290 m, up to 4 m, stopped by its
  guardrails) and Black Cat County's (the highway before a fork, up to 5.5 m).
- A track that splits its road into patches across it (Spa) is not widened: it fails toward the file's edges.
- **Brought in** where a rail or a wall stands within the file's edges: walked to from the line across the road's surface
  every 10 m, looked along the same way; the edge put 0.1 m inside it. Monza 1966 full, 1,122 m: a guardrail 2.2 m left of
  the line where the file gives 6 m (2.3 to 2.4 km; a car riding that edge ran its wheels onto the rail), and the wall
  where the road and the banking part (6.0 to 6.3 km). Silverstone's international layout 444 m, the Nordschleife's
  layouts 8 to 470 m, Silverstone's others and Monza 1966 road under 75 m; none at Monza, Spa, Magione or Brands Hatch.
- ✔ Monza 1966 road, 3 laps, seeds 7 and 8: 0 not clean, 1 and 0 hits, 74 and 63 passes (30 and 57 with the file's edges); the
  field keeps the width it starts in, and passes use the rest. The full layout (with the banking) puts back 3 cars a race with
  or without it.

## Room for each other

`src/openac/sim/passing`. With nobody near, a driver keeps to the line and its pace. With others near it plans its way over the next
100 to 430 m ten times a second:

- Where each of the others will be: on at their own pace (the player: at the share of this car's pace they go at now), held up if
  they are, and toward where they are heading across the road.
- The room that leaves between the road's edges (below), 0.6 m from each car. Room another means to give counts once it is given. One
  beside it keeps its room, and so does one it has nearly caught, out of its way.
- The gentlest way through that room, moving across at no more than 2.5 m/s², and the speed the car can take on it. On a
  straight it keeps where it is across the road (a straight is as fast anywhere across it), and goes back to the line
  as a bend comes within its braking and turn-in, looked for on the line past the plan's end. So a field keeps its places
  across the road off a start, side by side, and files into the first corner.
- Off the start, until its first bend, a driver may look across the road for clearer road ahead (the nearest car ahead
  across each place, less 4 m for each meter across; a place with a car beside it there, or coming up behind, is taken) and
  go there when it has 20 to 80 m more, its own measure (a quarter never do): round the back of the herd, as a person from
  the back of the grid does. The lane it goes to is drawn to within the room the others leave, never past it. ✔ Monza
  1966 road: the field across -16.4 to -21.6 m of the line 8 s after the lights (-8 to -11 without it). Six tracks, seeds 7 to 14, 48 races: 2,599 passes and 36 hits against 2,312 and 34;
  the extra at Monza 1966 (7 against 1), where the wide road ends; 5 hits of 7 to 9.5 m/s against 2 of 6 to 7.5.
- That for staying behind, for passing on the left and on the right, and from 12 m behind on both sides once more with the
  other's way left at once: up the inside into a bend, or round its outside, where the first two stay on the line until they are nearly
  alongside. Past another it uses the tires as one who means to pass does, 97% of their grip in a bend and 96% braking
  (its pace: 94 and 88). A pass is begun when it gets the car 4 m further within 6.4 s, and only
  if it is out of the other's way before it reaches it. Without room for two, the one further back gives way. A pass is not
  given up for the place behind the car it passes when that place is too near to slow to its speed in (braking at 88% of
  the tires' grip): it goes on past on a side with room. ✔ 96 races on six tracks: 80 hits against 98, the passes the
  same (5,359 and 5,316); as many hard ones (22 cars in hits of 6 m/s and more, against 20).
- Behind another it keeps 1 m and 0.12 s (1.5 m more behind one that stands, and 0.3 s of what it is faster by), and works
  out where that one will be over the next 4 s: at its pace, braking for its bends and for whatever is in its way, as much slower
  as it already is when it brakes. It brakes as hard as it takes to stay behind it all the while. What is far off, or some
  seconds away, it leaves until it takes 30% of the braking it counts on (85% of what its own brakes and tires give at its
  speed, times the strength). One off the line is taken to come back to it for a bend. Until 2026-12-18 it kept 2.5 m and
  0.35 s, took the other for an obstacle standing where it was when it would brake, and pressed the pedals for its own plan's
  speed as well: coming up behind another it lifted on the straight and braked 30 to 60 m early, about a second a lap.
  ✔ One car behind a slower one, 10 tracks, five pairs, five drivers each, four laps: one more than 5% faster got past in 99 of
  100 (49 before), after 0.4 laps (2.5); one 1 to 3% faster in 21 of 55 (none). Highlands short, five unlike cars, three laps:
  the fastest wins 18 of 20 races, 182 s on average (9 of them stuck behind a car 4 s a lap slower before).
  ✔ 96 races of 24 cars of 13 kinds on six tracks: 17,087 passes against 11,666, the winner 4% sooner; all hits 598 against 131
  (where they come from not looked at); cars in hits of 6 m/s and more 24 against 8, 16 of them on the Monza 1966
  road: more than before, and to be brought down.
  Tried: the other taken to go on at the speed it has (as fast past one car, but 71 to 90 cars in hits of 6 m/s and more
  in 48 races, against 4); a pass begun at once or not at all from right behind (fewer).
- One turned across the road (spun) is as wide as it is long: it was passed as if it stood straight, and clipped.
- Stopped for 3 s behind one that stands, too near to steer round it, with 7 m clear behind, it backs away for 2.5 s and goes round
  (`kBlocked`; it waited there for good before).
- Coming up on one it passes more than 5 m/s faster, from more than 10 m back, it brakes for it as for one it follows
  (counting on 5 m/s²) when its plan has it in that one's place where it reaches it: back to the line for a bend where
  the road narrows, past a queue braking for it. It is not then held up by it as by one followed. ✔ 96 races on six
  tracks: cars in hits of 6 m/s and more 4 against 22 (Monza's run to its first chicane 0 against 18), all hits 51
  against 80; 4,305 passes against 5,359, the laps covered in the time the same (3.13 to 3.26 a car, as before).
- **Defending.** With a car close behind (within 0.4 to 1 s, its own measure; a fifth never do) on a straight, it makes
  one move toward the next bend's inside: for a bend whose slowest point is 8 m/s or more below its speed, begun when it
  can be made in 1.5 s before the braking and no more than 2 s sooner. It goes at most 3 m in from where it was, within
  the road, and holds there until the bend's apex (its first point bending within 10% of its most), passing nobody
  meanwhile; then it races as before. It does not move when the car behind is already half a car inside it, or a little
  inside and within 3 m (and half a second of its closing): that one is left its room. The others take a car covering at
  the slowest share of its line's pace that its own way there has (`Planner::slower`), for the inside is slower. Not at
  the start (while it seeks room). ✔ 192 races on six tracks: 18 defenses a race; 101 hits against 96, cars in hits of
  6 m/s and more 2 against 4, passes the same (8,697 and 8,731). Moving all the way to the road's edge instead makes
  447 hits (220 at Silverstone, whose inside before its loop is 13 m from the line: the car covering it is hit there by
  those coming down the line to the same apex faster).
- **The player** gets more: 3.2 m and half a second, for they may brake earlier than a driver would (6.5 m when they stand, enough to
  steer round them). It looks at how they move across, and goes down their inside only if it is at their door before the bend.
- **Off the road**, it stops at the edge until nobody is due there for 4.5 s, less the longer it has waited, keeping its
  distance from the road as it waits (not steering on while it slows). Then it comes back just inside the edge on its own
  side, not across to the line: racing again there, it crosses as its plan lets it. Others give a car off the road, or
  coming back onto it, the room they give the player. One put back gets a place nobody reaches within 4 s. ✔ Silverstone,
  a car slowing onto the road from the grass in front of one at 25 m/s (8.7 m/s hit): none.

## Each their own

`src/openac/sim/nature`. Each driver has a pace (97 to 100% of what the driver above would take), how much it varies from one stretch to
the next (0.4 to 1.5%), how far they wander off the line (up to 0.12 to 0.45 m), and how often they err (once in 5 to 25 km); among others, how soon they go back to the line before a bend (from its
braking at 5 to 9 m/s², and 25 to 70 m more) and whether they keep their place across the road on a straight or drift back
toward the line (most hold; some are drawn up to a third of the way), and how close behind a car must be for them to
defend (0.4 to 1 s; a fifth never). A mistake is
too much speed into a bend (2.5 to 8.5%), so that the car runs wide by itself, or a line missed by 0.6 to 1.8 m; mostly
small ones. They go 0.15 to 0.4 s after the start, with their engines at 40 to 80% of the limiter ("The start"). All of it is drawn anew at each start and Restart; `--race-seed <n>` has the same ones again; `--grid-wait <s>` holds the grid so long before the first light (2 s), as for
timing a full grid's frames (docs/PLAN.md).

## Strength

`src/openac/sim/pace` `PaceOptions::strength`. One setting for every other driver, chosen before the race and kept to its
end: the launcher's Strength (70 to 100%, at first 95; `session.json`'s `strength`), `--strength <percent>` for a drive
or a drive check. It is a share of the tires' grip they use, in bends and under braking (the pace's 94% across and 88%
braking times it, and the plan's own 92% and 84%), so a weaker field loses its time in the bends and the braking zones
and is as fast as its cars on the straights. Each driver's own pace ("Each their own", 97 to 100%) comes on top of it:
the spread between them.

✔ Magione, two laps alone (`--drive-check 2`), at 100, 95, 90, 85 and 80%: the BMW M4 1:30.1, 1:31.7, 1:33.7, 1:36.0,
1:38.5; the Mazda MX-5 Cup 1:28.7, 1:29.8, 1:31.3, 1:32.8, 1:34.7. About 2% of a lap for each 5% of strength.

## In the wet

`src/openac/sim/field` `set_wet`, `pace` `PaceOptions::grip`, `kerb`. Every car of a race has the player's wet grip
(docs/RAIN.md "Grip": `Drive::update_rain` gives the field the same `RainState` as the player's car each frame), and its
driver plans for it:

- **The pace** of each kind of car is made for the grip its tyres keep (`wet_grip` of the car: the worse axle's
  compound), on the road and on a kerb (the line's points know a `KERB` surface under them): every bend's speed, every
  braking and every exit's drive from that share of the surface's grip, as for the dry. Less again by a margin, 5% of
  each unit of grip lost (`kWetMargin`): in the wet a driver keeps more in hand. The planner's ways past others and
  its braking for those ahead the same (`Pace::on`, `Pace::wet`).
- **Made again** only as the grip passes a step of 0.02 (`kWetStep`, rounded down): the road wets and dries over
  minutes, so a field's paces are made a dozen times as it wets through (a few ms each, between two stretches of
  steps). The drivers keep reading the same `Pace`.
- **Hands and feet**: the steering asks the front tyres for what they have on the road as wet as it is now; the
  throttle goes on over 0.1 s plus 1.5 s for each unit of grip lost and the brake comes off as gently (1.0 s), before
  what wheelspin, locking and a slide leave of either; it brakes for a car ahead at the wet's share of what it counts on in the dry.
- **Dry** is exactly as before: the same numbers to the last digit (`--drive-check`, alone and `--together`).
- **The wind** is left to the drivers' feel: at 40 km/h a lap changes by under 0.5% and nobody leaves the road, so the
  pace does not fold in the headwind and tailwind (future work: the air along the line in `CarLimits`' lookups).

`--drive-check` takes `--rain <intensity>,<wetness>,<water>` (the road that wet all along). 12 cars, two laps alone,
and a grid of four kinds racing three laps (`--together --seed 3`), before (the field given the grip, the drivers not
planning for it) and after:

| | Magione | Vallelunga club | Brands Hatch Indy |
| --- | --- | --- | --- |
| dry | 0 offs, as before | 0 offs, as before | 0 offs, as before |
| damp (0.5, 0): before | 1 off; +5% | 0 offs; +5% | 0 offs; +3% |
| damp: after | 0 offs; +6 to 11% | 0 offs; +6 to 7% | 0 offs; +5 to 6% |
| wet through, water 0.5: before | 150 offs, 41 put back, no lap | 169 offs, 19 put back | 116 offs, 14 put back |
| wet: after | 0 offs; +19 to 61% | 0 offs; +26 to 28% | 0 offs; +23 to 25% |
| race, wet: before | 14 of 18 not clean, 106 hits, never finished | 17 of 24, 240 hits | 13 of 24, 566 hits |
| race, wet: after | 0 not clean, 0 hits | 0, 0 hits | 0, 0 hits |

The wet's time is the physics' grip: slicks keep 0.39 of it wet through with water standing (Magione's +61% the Lotus
Exos, road tyres' +19% the 488 GTB). Planning for 20% more grip than there is still lapped Magione clean, only 3 to 7%
faster: the drivers are near what the cars allow, not timid.

## The race

`src/openac/race`: the referee knows nothing of physics. Each frame it is told how far round the lap each car is, along the
line they drive, from the start line: the layout's timing line 0 found on that line (`race/start.h`; without one, the pole).

- **The start**: everyone stands on the brakes, in first with the clutch down (the player can rev; "The start" above). From 2 s on a red light comes on each second; the fifth
  is held 0.4 to 2.4 s, drawn from the race's seed, then all go out and the field goes (`sim::Field::go`).
- **Distance**: each car's grows with its moves round the lap; from the grid, behind the line, it begins below 0. A move of
  more than 60 m in a frame (put back on the road) counts nothing. Lap n is from n − 1 laps' length to n.
- **Places**: by distance covered; a car that finished, by the line it finished on, then by who crossed first.
- **The flag**: the first to cover the laps wins; then each car finishes as it next crosses the line, so a lapped car ends a
  lap down.
- **Left before the others are in**: when the drive ends, each car still racing is finished as if it went on at its pace
  over the last lap's length of road, at the line it next crosses (`Race::finish_rest`). The player's place stands.
- **Gaps**: each car's time is kept every 10 m from a lap before the line; a car's interval is how long ago the car ahead
  was where it is now; between two that finished, their times; a lap or more behind, laps.
- **In the HUD**: the API's `race` namespace (docs/HUD.md); a car beside the player is one whose side is 1 to 4 m from
  theirs and overlaps them along the car.
- **Without a window**: `--drive-check <laps> --together [--trace [<s>]]` races the laps from the lights and prints the order, each car's
  time, best lap and gap. Brands Hatch Indy, 24 cars of 13 kinds, five laps: all finished, 104 passes, one hit. At 2, 4, 6, 8, 11 and
  15 s after the lights it prints how the field spreads across the road: from where to where off the line, how many cars
  are within 1 m of it, and how many are in file (another within 25 m ahead, less than 1.5 m across).

### Races recorded

In a build with the debug panel (`OPENAC_DEBUG_PANEL`; a release has neither, and records nothing even with the flag), each race
is kept as it was driven, to see afterwards where places were won and who held up whom (`race/recording.h`): every car's place, speed, pedals and steering ten times a second, with the race's cars, strength and seed, from the start until the
player leaves it. Written as the player finishes, and again when they leave (30 bytes a car a sample: 350 KB for six cars and three
minutes). The last ten are in `races/` in the app's storage (on a PC the player's folder, `user_data.h`); another player's
name is not kept, and nothing is sent anywhere. Record races in the debug panel (View) turns it off
and on (`--record-races off`); `--record-races <folder>` keeps them there, a check's too.

`tools/race-report.py <file>` prints the laps, the places, each pass (where, how fast, on which side) and how long each car was held
up behind which; `--car 0` the player's race second by second; `--quest` copies the headset's here first and reports the newest.

## Plan

| | What | Done when |
|---|---|---|
| 1 | The grid chosen and standing | ✅ |
| 2 | A driver that laps any car on any track ("The driver") | ✅ 817 of 820 runs; its pace against the game's own AI to be measured (with 7) |
| 3 | The grid drives | 24 cars lap together on the Quest at 36 fps, with shadows (✅) and no smearing (✅ in pictures on a PC; to be seen in the headset) |
| 4 | Contact, and room for each other; drivers who differ and err | ✅ a full grid races ten laps without a pile-up; a car can be passed, and passes |
| 5 | The race itself | ✅ lights, positions, laps counted, a finish and its results |
| 6 | Other cars heard, and drivers in them | ✅ a car alongside is heard where it is |
| 7 | Strength | ✅ the player chooses how fast they are ("Strength"); a race close at the right setting: to be found by driving |

**3. The grid drives.**
- ✅ They drive, 24 on the Quest ("The grid drives").
- ✅ They have shadows and motion of their own, and wheels that turn and steer ("The drive").
- ✅ Their shadows reach 100 m: 0.7 ms of the Quest's GPU with 24 cars at Brands Hatch Indy, as much as at 50 m
  (docs/PLAN.md "How far shadows reach"). Nothing is under a car beyond that.

**4. Contact, and room for each other.** The largest step, and the one to tune by driving.
- ✅ Car against car ("Contact").
- ✅ Each driver knows who is ahead, behind and alongside, and has the road's width to use ("Room for each other").
- ✅ No two drive alike, and they make mistakes ("Each their own").
- To be tuned by racing them. Good practice not built yet (from talks, rule books and what players say of other sims):
  - ✅ Defending: one move, before braking, and a car's width left ("Room for each other").
  - Mistakes where they happen to people: in braking zones, and more often with someone close behind.
  - The first corner: larger gaps, and fewer passes begun until the field has spread out. No better than without,
    over 48 races: room kept for 1.5 s of the mirror's view, no pass begun into a car closing on it, the first lap's
    gaps doubled with room.
  - Being lapped (with step 5): no racing the one that laps, no sudden slowing.
  - ✅ Strength (step 7): set before the race, never changed during it to keep the field together.

**5. The race itself.**
- ✅ Lights and a held grid; each car's laps, place and gap; the flag for everyone once the leader is done ("The race").
- ✅ The HUD: the API's `race` (1.1, which only adds); position and laps, the lights and FINISHED, the standings, every car
  on the map, a bracket for a car alongside (docs/HUD.md "The essentials"). Restart puts the whole grid back.
- ✅ The results by place (docs/PAUSE.md "A race's"). Past the flag the player keeps driving for 5 s; then the view and
  the sound fade to black over 1 s and the drive is left for the results in the launcher (on the Quest its panel, out of
  the immersive view): nobody is driven round in a headset. In a race the pause screen's End session is Exit.

**6. Heard and seen.**
- ✅ The nearest four cars' engines, shifts, backfires and skids from their own banks, by distance and with the Doppler
  shift (docs/SOUND.md "Other cars").
- ✅ The player's car hitting and rubbing another plays the game's car hit and scrape, not the track's.
- ✅ A driver at the wheel with every level but the plainest (that for 200 m and more: nearer, a driver coming
  and going is plain to see in an open car): the car's driver model posed by its
  `driver_base_pos.knh`, else its steering animation's middle frame (docs/formats/assetto_corsa.md "The driver"), one model of all the cars' drivers, its pictures
  once (at half the cars' size). `--other-drivers 0|1|2`: none, the model's plainer level (`<name>_B.kn5`: about 2,000
  triangles in 22 pieces against 11,500 in 8; the Quest's), the model (a PC's). On the Quest's full grid with 12 or 13 drivers
  in view, the plainer ones cost nothing measurable and the models 1 ms, all of it in space warp's motion (docs/PLAN.md). Each
  driver's pieces that share a material are drawn as one. Still: their hands do not follow the wheel (`steer.ksanim`), and the driver wears the
  default suit whatever the skin.

**7. Strength.** ✅ One setting in the launcher, as a share of what the car can do, with a little spread between drivers ("Strength").

Not in this plan: pit stops, fuel and tire wear, damage, flags and penalties, qualifying, online.
