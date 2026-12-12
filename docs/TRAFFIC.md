# Traffic

Cars going about their way on a track's roads, for open roads like the Shutoko Revival Project (SRP): not racing, not
driving the lap. On Assetto Corsa this is done online by traffic servers (AssettoServer); offline AC has none. open-ac
runs it on the device itself, from the same lanes a server would use.

## Where the lanes come from

A track's community records them and shares a package, `fast_lane.aip`; a track doesn't come with one. The player puts
it in the track's `ai` folder (`<track>/ai/fast_lane.aip`), for every layout of it, or in a layout's (`<track>/<layout>/ai`),
as a server's owner would, for that layout alone; the layout's is read first (docs/formats/traffic.md: what is in it). Like the track itself
it is the player's, never open-ac's to ship.

For SRP: the package from the AssettoServer community (plot3sale's, compiled by Lay Jeno, "made for the OEM+ Cruising
Community", v25): 104 lanes, 564 km, 53 junctions. Lane changes were taken out of it (its v12 and v15): its traffic keeps
to its lane and leaves it only at a junction.

`open-ac --traffic-check --track <folder> [--layout <name>] [--lanes <fast_lane.aip>] [--traffic-seconds <s>]`
reads a package (the layout's, or that file) and measures it against the track: its lanes and junctions, the widest junctions, and each lane's height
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
   their lamps lit at night and braking. Still to come: the cost measured on the Quest at Shibaura with 20 to 40 in
   sight. That number says whether cars without LODs need them made (docs/PLAN.md "A full grid's frame").

## In a drive

`open-ac --track <folder> --car <folder> --traffic [<cars>] [--traffic-lanes <fast_lane.aip>] [--traffic-cars <name>,...]`:
at most that many at once (40), from the layout's `ai/fast_lane.aip` or that file, drawn as those cars of the install
(their folder names), or else the first four of AE86, Miata, GT86, 370Z, A1, 500, Quattroporte, Cayenne the install has;
each kind in up to 3 of its skins (2 on the Quest), drawn at random from all its skins each drive. A slot each car drawn
at once: a car that comes takes a free slot, its model stood where the traffic has it, its tyres' bottoms (its wheels'
middles less their radius: a near level's wheels are a model apart, and its body's lowest point, a splitter or the floor,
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
240, 120 (the default) or 60 m of lane within 1 km, `--traffic` cars at most.

Free roam (`--free-roam`, the launcher's mode: docs/LAUNCHER.md) has no clock. Its map is the lanes': the area within
350 m of the car, heading up, the lanes thinned to a point each 10 m and cut at the disc's edge, the traffic as dots
(`hud::make_area_map`).

## How the traffic drives

Without the cars' physics, as a traffic server's: each car is a place along its way and a speed.

- **Its way**: from the lane point it last passed, the points ahead to 250 m on; at each junction it comes to while
  planning, it takes it by its chance (a joined end always). So it knows its junctions before it gets there, and
  signals for one from its distance before (75 m; a joined end 150 m) to its distance after, as the package says.
- **Its speed**: its own top speed, 80 km/h give or take 7.5% (AssettoServer's defaults, which it says are tuned for
  SRP), pulling away at up to 2.5 m/s². Behind another car it keeps a gap of 3 m and 1.5 s (the intelligent driver
  model, Treiber, Hennecke and Helbing 2000), braking as it needs, up to 8.5 m/s².
- **Bends**: the radius (its curvature averaged over 5 points either side) allows v² = g x 0.65 x radius (as
  AssettoServer has it). A car lifts until reaching that speed by a bend takes 1.5 m/s² of braking, then brakes as it
  needs to be at it there.
- **Who is ahead**: the cars heading for the points of its way, and any car of another lane on its way ahead (within
  2.5 m across it, heading along it): ✔ on SRP lanes run on top of each other before a junction joins them (`j21` on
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

✔ On SRP's main layout, 10 minutes around a player at 100 km/h: 60 cars held from 30 s on, 72 to 78 km/h on average,
none stopped, none inside another (the closest two 2.3 m apart, side by side). 0.09 ms a step for the 60 on a PC.

## Hitting them

Each physics step, each traffic car within 12 m of the player is a body of its kind's own physics (its hull, mass and
inertia), stood where the traffic has it (on along its way since the traffic's last step) and moving at its speed; the
player's car and it touch and are parted as two race cars are (src/openac/sim/contact.h). The body's speed along its way
after that is the traffic car's: pushed from behind it goes faster; it never goes backwards (a car pushed back stops
there). A hit at 1 m/s or more (a touch after half a second without one): it stops, hazards on, 1 to 3 s (AssettoServer's
defaults), then drives on; across its way it doesn't move (it is held to its lane), so the player's car is the one that
gives. Logged: "traffic: hit at N km/h".

✔ On the desktop at Shibaura, driving the wrong way into a car that had stopped for the player: a hit at 43 km/h, the
player's car stopped against it, nose to nose.
