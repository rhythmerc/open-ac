# Traffic

Cars going about their way on a track's roads, for open roads like the Shutoko Revival Project (SRP): not racing, not
driving the lap. On Assetto Corsa this is done online by traffic servers (AssettoServer); offline AC has none. open-ac
runs it on the device itself, from the same lanes a server would use.

## Where the lanes come from

A track's community records them and shares them; a track doesn't come with them (but its racing line). Like the track
itself they are the player's, never open-ac's to ship. Three kinds (docs/formats/traffic.md: what is in each):

- **A traffic server's package**, `fast_lane.aip` (AssettoServer's): the lanes, their junctions and their signals.
- **A traffic server's lane files**, `fast_lane*.ai` and `config.yml` loose (as AssettoServer also reads them).
- **Custom Shaders Patch's Traffic Planner's** `traffic.json` (CSP's own offline traffic): lanes, and intersections
  whose ways through are worked out from them.

The player installs them with Add a mod, as a car or a track (docs/MODS.md "Traffic"): into the content folder's
`traffic/<track>` (`traffic/<track>/<layout>` for a layout's), never into the track's own folders. Lanes put in the
track by hand, as a server's owner does, are read too. For a layout, the first of these found (the first kind in each
place, the places in this order; the first place with lanes decides, even when they don't read):

1. a package: `traffic/<track>/<layout>/`, `traffic/<track>/`, then the track's `<layout>/ai/`, `ai/`;
2. lane files, in the same folders (in the track's own, only with a `config.yml` or more than one: its `ai/fast_lane.ai`
   alone is its racing line);
3. a `traffic.json`: `traffic/<track>/<layout>/`, `traffic/<track>/`, then the track's `<layout>/data/`, `data/`;
4. the track's racing line, `<layout>/ai/fast_lane.ai`: one lane round the lap, no junctions (any track: Kunos's too).
   Monza's: 3,750 points, 6 km, on the road throughout; 40 cars at most at normal.
   LA Canyons ships no traffic lanes but its two racing lines (`normal`, `reverse`): one 42 km loop each.

For SRP: the package from the AssettoServer community (plot3sale's, compiled by Lay Jeno, "made for the OEM+ Cruising
Community", v25): 104 lanes, 564 km, 53 junctions. Lane changes were taken out of it (its v12 and v15): its traffic keeps
to its lane and leaves it only at a junction.

`open-ac --traffic-check --track <folder> [--layout <name>] [--lanes <file>] [--traffic-seconds <s>]`
reads the layout's lanes as a drive would (or that file: a package, a `traffic.json`, a lane file, a folder of lane
files), says which, and measures them against the track: its lanes and junctions, the widest junctions, and each lane's height
over the road (from 0 to 1 m above it counts as on it; recorded lanes run about half a metre up). On SRP's main layout:
103 of the 104 lanes on the road at every point, the jump's 90% (39 m in the air); 8 s and 1.8 GB on a PC.
`--traffic-seconds` then runs the traffic that long around a player driving the lanes at 100 km/h (below).

## The plan

The CPU has room (the Quest's frame is the GPU's): traffic moves without the cars' physics, as a server's does.

1. ✔ **The lanes read**: the package, its lanes and junctions (`src/openac/formats/traffic_lanes.h`), checked on SRP.
2. ✔ **Traffic that drives** (`src/openac/traffic/traffic.h`, `tests/test_traffic.cpp`): below.
3. ✔ **The player among them**: they keep behind the player's car (a car whose way ahead passes within 2.2 m of it,
   any way it faces: they queue behind a car stopped across the road), and the player hits them (below).
4. **Drawn** (`--traffic`): ✔ stock cars with their LOD models, as the race's other cars are (src/app/other_cars.h),
   their lamps lit at night and braking. ✔ On the Quest 3, parked at SRP's Daishi PA by night (4 kinds, 16 skins:
   189 MB of pictures), 36 fps and no late frame at every density; the CPU's recording a frame and the GPU's frame:
   heavy capped at 60 10.9 ms and 25.0, light (121 slots) 8.8 and 25.1, normal (242) 12.3 and 25.6, heavy (484)
   19.5 and 26.8 (of 27.8 ms). The recording grows with the cars on the road ("In a drive", below).

## In a drive

`open-ac --track <folder> --car <folder> --traffic [<cars>] [--traffic-lanes <file>] [--traffic-cars <name>,...]`:
as many as its density wants (below), or at most `<cars>` at once, from the layout's lanes (above) or that file,
drawn as those cars of the install (their folder names), or else the first four of AE86, Miata, GT86, 370Z, A1, 500,
Quattroporte, Cayenne beside the track, else the car driven (the launcher always names them: docs/LAUNCHER.md); each kind in up to 6 of its skins (4 on the Quest), drawn at random from all its
skins each drive. A slot each car drawn at once, as many as the density wants at the busiest place on the lanes
(`traffic::Traffic::most_wanted`: each 100 m square of its grid a focus; any track's lanes, not one track's numbers):
a slot without a car is hidden, its shadow too (one level of each car casts its shadow while hidden, so that it does
not come and go as the car's levels change: a slot's only while it is out; the empty ones stood where the drive
started, and at Shibaura heavy traffic cast 2.0M triangles of shadows there, 0.3M without). A car that comes takes a
free slot, of the kind and in the skin least seen among the cars within 250 m of it (each
counted by its nearness, one of the same kind in another skin a quarter), its model stood where the traffic has it,
its tyres' bottoms (its wheels' middles less their radius: a near level's wheels are a model apart, and its body's lowest point, a splitter or the floor,
had the tyres sunk into the road by the car's ground clearance) on the road under its lane (half a metre under the lane
where the road there isn't loaded), its wheels turning with its speed. Within 150 m it sits on the road under each of its
four wheels: the plane through those four points gives its height, pitch and lean (the lane's own camber and slope are
the recording's; on a crowned road or over a crest a wheel sank). ✔ At SRP's Shibaura parking area every tyre of the
cars near the player within 6 mm of the road.

**Heard**: the nearest 4 within 120 m (`--heard`), each from its kind's recordings as a race's other car is (from
outside). Moved without physics, it has no engine of its own: its engine's speed is its speed through its own gears
and final drive (up a gear past a point that rises from 40% to 85% of its range with how hard it pulls away, down below
18%), its throttle from its pull (0.18 cruising), its brake from its braking. ✔ At Shibaura, parked among heavy traffic
for 20 s: the sound 2.5 times as strong as the player's car's alone, the traffic's shifts heard, no limiter, no backfires. At the start the roads within 1 km are filled at once
(from 60 m out); from then on cars come from 400 m away and more. `--traffic-density light|normal|heavy`: a car to each
240, 120 (the default) or 60 m of lane within 1 km, no cap but `--traffic <cars>`. SRP's lanes (564 km) want, over the
100 m squares they cross: light 51 typically (half of them fewer), 87 at the 90th percentile and 121 at the most;
normal 103, 174 and 242; heavy 206, 349 and 484. The pause screen's Traffic tab changes the density in a drive
(docs/PAUSE.md "Free roam"): more cars come from 400 m away as ever, up to the slots the drive made at the start; with
fewer wanted the farthest past 400 m is taken away each half second.

Free roam (`--free-roam`, the launcher's mode: docs/LAUNCHER.md) has no clock. Its map is the lanes': the area within
350 m of the car, heading up, the lanes thinned to a point each 10 m and cut at the disc's edge, the traffic as dots
(`hud::make_area_map`).

## How the traffic drives

Without the cars' physics, as a traffic server's: each car is a place along its way and a speed.

- **Its way**: from the lane point it last passed, the points ahead to 250 m on; at each junction it comes to while
  planning, it takes it by its chance (a joined end always). So it knows its junctions before it gets there, and
  signals for one from its distance before (75 m; a joined end 150 m) to its distance after, as the package says.
- **Its driver** (`traffic::Params::drivers`): one of four kinds, by their shares. Each has the speed it wants (give or
  take half its spread, evenly), how hard it pulls away, the time gap it keeps, how hard it takes bends, how polite it
  is changing lanes and how strongly it keeps to the slow lane:

  | driver | share | wants, km/h | pulls away | gap | bends (x g) | polite | keeps to the slow lane |
  |---|---|---|---|---|---|---|---|
  | slow (a lorry's pace) | 15% | 72 ± 6% | 1.4 m/s² | 1.9 s | 0.60 | 0.5 | 0.55 m/s² |
  | everyday | 50% | 90 ± 8% | 2.2 | 1.5 | 0.65 | 0.3 | 0.35 |
  | brisk | 30% | 110 ± 8% | 2.9 | 1.2 | 0.72 | 0.2 | 0.15 |
  | fast | 5% | 150 ± 13% | 3.8 | 0.8 | 0.85 | 0 | none: passes either side |

  Each car's pull is its kind's give or take 10%, its gap give or take 15%. On a lane with others beside it on the
  fast side it is content 6% slower for each (a fast driver isn't). (AssettoServer's own traffic: 80 km/h give or
  take 7.5%, one kind.)
- **Its speed**: behind another car it keeps a gap of 3 m and its time gap (the intelligent driver model, Treiber,
  Hennecke and Helbing 2000), braking as it needs, up to 8.5 m/s².
- **Bends**: the radius (its curvature averaged over 5 points either side) allows v² = g x 0.65 x radius (as
  AssettoServer has it; a driver's own bends figure instead). A car lifts until reaching that speed by a bend takes
  1.5 m/s² of braking, then brakes as it needs to be at it there.
- **Lanes beside it**: SRP's package has no lane changes of its own (taken out in its v12 and v15), so they come from
  where the lanes run: at each point, the nearest point of another lane going its way (within 30 degrees), 2.5 to
  5.5 m across and within a metre up or down, on its left and on its right, and how far on that lane stays beside.
  Which side is the left: up x forward points left in the tracks' world; the package's junction signals say which
  when they agree (by 3 or more), else the side the oncoming lanes are on (the nearest lane coming the other way, 6 to
  40 m across), which is the fast lanes' side wherever one drives. ✔ On SRP: the oncoming lanes on up x forward's
  side at 7581 of 7589 points (the signals 1 against 1); 87% of the lane points have a lane beside them to change
  onto. The slow side is the left (`Params::keep_left`, Japan's; the right: false).
- **Changing lanes** (MOBIL, Kesting, Treiber and Helbing 2007): each 0.5 to 1 s a car weighs the lanes beside it,
  where that lane stays beside at least 250 m on and no junction it has decided on is within 30 m. A lane is safe if no
  car is beside it there (within a car's length and half a metre), it would brake no harder than 4 m/s² behind the car
  ahead there, and the car behind there (a traffic car, the player's or an obstacle) would brake no harder than 4 m/s²
  for it. It pays when its own acceleration there, against here, plus its politeness times what the cars behind it
  (there and here) gain or lose, comes to more than 0.2 m/s²: less its keep-to-the-slow-lane figure to go to the fast
  side, plus it to go back (asymmetric: it passes on the right and goes back left when the slow lane is free enough). A
  fast driver keeps to neither side and needs 0.1 m/s². It signals 1 to 2 s first (a fast driver half that), weighs
  it again then, and changes: its way goes over to the lane beside at as far along as it is, and where it was against
  where that lane has it fades out smoothly (3t² - 2t³) over 4 s at a standstill to 2.6 s from 30 m/s (a fast driver
  three quarters of that), its nose turned along the way it goes; signalling still. It weighs no other change for 2 to
  6 s after (a fast driver 1.2 s). While it changes it is on both lanes: the cars of its new lane follow it at once,
  those of the old one see it there (within 2.5 m across their way), and it keeps behind a car ahead of where it is
  (within 2.2 m across its nose) as well as its new lane's; two cars don't take one gap in the same step.
- **Who is ahead**: the cars heading for the points of its way, any car of another lane on its way ahead (within
  2.5 m across it, heading along it), and the player's car and any obstacle (`Focus::others`: a wreck, a loose car;
  within 2.2 m across its way, any way they face): ✔ on SRP lanes run on top of each other before a junction joins them (`j21` on
  lane 15, `j46` on 18) and two lanes come into one (`j5` into `j4`); without this cars drove through each other there.
- **Where it is**: a cubic through the two points either side, leaning towards the next ones (scaled by the steps'
  lengths, so a long junction step doesn't swing wide); the camber between the two points'.
- **Around the player**: one car each 120 m of lane within 1 km of the player, at most 60; put on lane points 400 to
  800 m away with no car within 30 m along that lane, at as much speed as the bends ahead let it have; taken away past
  1 km from a point 100 m ahead of the player.
- **Lanes' ends**: a lane that ends on another going its way (within 2 m, heading within 45 degrees) without config.yml
  joining it on goes on onto that lane (✔ on SRP: lane 2 on 18, 10 on 12, `j24` on `j5`, where cars would otherwise
  vanish on the open road). At any other end the car is gone, as on a server. ✔ On SRP most such ends are the map's
  edges, but the short exits off the Bayshore and C1 (`j28` to `j40`, taken by half the cars passing) end about 170 m
  on, 8 to 11 m beside the main lane: a car that takes one vanishes there. Open.

✔ On SRP's main layout, 10 minutes around a player at 100 km/h: 60 cars held from 30 s on, 81 to 86 km/h on average,
none stopped, none inside another (the closest two 2.5 m apart). 552 lane changes, 0.9 a car a minute; after the first
minute the fast lanes 89 km/h on average, the middle ones 84, the slow lanes 75, a road of one lane 67; the slow
drivers 64, everyday 78, brisk 90, fast 126. 0.09 ms a step for the 60 on a PC (99% of steps under 0.14 ms, the most
0.35). `--traffic-check` prints these.

## Hitting them

Each physics step, each traffic car within 12 m of the player's car or of a loose one (below) is a body of its kind's
own physics (its hull, mass and inertia), stood where the traffic has it (on along its way since the traffic's last
step) and moving at its speed; it and the cars moved by their physics touch and are parted as two race cars are
(src/openac/sim/contact.h), all of a step's touches solved together.

- **A touch** (under 1 m/s, or within half a second of the last): the body's speed along its way after it is the
  traffic car's. Pushed from behind it goes faster; it never goes backwards (a car pushed back stops there).
- **A hit** (1 m/s or more, after half a second without a touch): the car is the traffic's no more. Its body goes on by
  its own physics from where the touch left it: spun, pushed off its lane, into the walls. Its driver is off the
  throttle at once and on the brakes (80%) from 0.6 s on. A loose car is a wreck the traffic goes round and queues behind
  (`traffic::Focus::others`), it touches the player's car, the other wrecks and the traffic as the player's does (a
  wreck that hits a traffic car lets that one loose too), it is heard by its physics as a race's car is, its brake lamps
  lit, and it is cleared once 300 m from the player. Logged: "traffic: hit at N km/h, the traffic car (M km/h) loose".

`--traffic-seed <n>`: the same traffic again (its drivers, skins and choices), to repeat a crash.

✔ On the desktop at Shibaura (`--place 2416.5,-2.1,-7839.2,-16 --traffic-seed 1 --traffic-density heavy`, the wrong
way at full throttle): a head-on at 92 km/h, the AE86 knocked across its lane, at rest 2 s later; of seeds 1 to 8, five
crashed (62 to 92 km/h, and a second car at 13 to 15 km/h in two), every wreck at rest on the road. Once, without a seed
and near the spot where SRP's collision lets cars through (2444, -1.2, -7857), the player's car and the wreck fell
through the road together after an 87 km/h hit: open.

## Driving together

With other players (docs/MULTIPLAYER.md "Traffic") each car is run by one machine, the nearest player's, and told to
the others along its lane; each machine fills its own player's surroundings. `traffic::Traffic` keeps the others' cars
among its own (`Car::owner`), carried on as told (`hear()`), and gives its own away (`given()`, `gone()`).
