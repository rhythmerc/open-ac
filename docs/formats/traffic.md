# Traffic lanes

Traffic servers for Assetto Corsa (AssettoServer, AGPL-3.0) drive their traffic along lanes of their own, one line a
lane, kept in the track layout's `ai` folder. The lanes for a track are made by its community (recorded by driving each
lane) and handed round as a package, `fast_lane.aip`; none comes with a track. open-ac reads that package where a server
would have it. The meanings below come from AssettoServer's source (`AssettoServer/Server/Ai/Splines/FastLaneParser.cs`,
`MutableAiSpline.cs`, `Configuration/*.cs`), read for facts; ✔ marks what was checked on a package.

Two more ways of handing them round are read: the lane files loose, and Custom Shaders Patch's Traffic Planner's
`traffic.json` (below). Where each is looked for, and which wins: docs/TRAFFIC.md "Where the lanes come from".

Code: `src/openac/formats/traffic_lanes.h` (lanes and junctions), `src/openac/formats/zip.h` (the package),
`src/openac/formats/traffic_planner.h` (traffic.json).
Tests: `tests/test_traffic.cpp`, from packages it builds. A package checked against its track: `open-ac --traffic-check`
(docs/TRAFFIC.md).

## The package

`<layout>/ai/fast_lane.aip` (beside, or in place of, the layout's racing line `fast_lane.ai`): a zip archive (stored or
deflated entries) of lane files `*.ai` and a `config.yml`. AssettoServer numbers the lanes' points in the archive's
order. A config.yml naming a lane or point the package doesn't have is refused.

**Loose**: the same files unpacked, a `config.yml` and `fast_lane*.ai` beside it (any case), read in their names'
order (AssettoServer's when there is no package). A lane file alone is a lane of its own. AssettoServer takes the
track's racing line `ai/fast_lane.ai` alone as one lane round the lap when there is nothing else (a v7 file); open-ac
doesn't (docs/TRAFFIC.md), but reads one given as `--traffic-lanes`. ✔ LA
Canyons ships its two layouts' racing lines so (26,443 points, a 42 km loop each, 58 MB).

## A lane file

Little-endian. i32 the version, then by version:

- **-1** (a traffic tool's own): u32 the points, then each point 20 bytes: f32 x, y, z (the track's frame), f32 the
  bend's radius (m), f32 the road's camber (radians, signed).
- **7** (AC's racing line, docs/formats/assetto_corsa.md "`ai/fast_lane.ai`"): its points, and from each point's 18
  values the radius (the 5th) and the camber, the 8th times the 9th (a side, 1 or -1).

Then, as AssettoServer reads every lane:
- The last point's radius under 1 is taken as 1000 (a lane that doesn't come round may end anywhere).
- A lane whose first and last points are under 50 m apart is a loop: its last point leads to its first. Otherwise the
  lane ends there (unless config.yml joins its end on, below).
- Each point leads to the next in a straight line.

✔ On a Shutoko Revival Project package (v25, 104 lanes, all version -1): points 1.4 to 1.7 m apart, 358,000 in all,
564 km of lane; the radius from about 95 m (ramps) to 9,000 m and far beyond on straights; the camber within ±0.10.
The points sit 0.51 to 0.53 m above the road (5% to 95% of them; the recording car's middle), every lane on the road
throughout but its jump, which is 39 m in the air.

## config.yml

YAML. At the top `Track` (the track's folder name: AssettoServer refuses a package for another track), `Author`,
`Version` (a number), and `Splines`, a list of the lanes it has more to say about:

- `Name`: the lane's file name (`fast_lane12.ai`).
- `ConnectEnd: <lane>@<point>`: the lane's last point leads to that point (of any lane, by its number in its file).
  `IndicateEnd: Left | Right | None` (default None): the signal for it, from `IndicateEndDistancePre` (150 m) before
  to `IndicateEndDistancePost` (10 m) past.
- `Junctions`, a list of branches off the lane:
  - `Name` (for people), `Start` (the point of this lane where it leaves), `End: <lane>@<point>` (where it leads).
  - `Probability`: the share of cars taking it.
  - `IndicateWhenTaken`, `IndicateWhenNotTaken`: `Left | Right | None` (default None), the signal of a car that takes
    it and of one that goes on, from `IndicateDistancePre` (75 m) before to `IndicateDistancePost` (50 m) past.

A junction or a joined end is a straight step from its point to the other. ✔ Some are long on purpose: on the SRP
package four reach 40 to 62 m, each straight ahead (1 to 4 m to the side, the headings within 8 degrees): a gentle
merge into the next lane. Commented-out (`#`) junctions are common: left out.

Not read yet: what AssettoServer works out itself from the lanes (which run side by side, for changing lanes; the
speed a bend allows), docs/TRAFFIC.md.

## traffic.json (Custom Shaders Patch's Traffic Planner)

CSP's own offline traffic, drawn by hand in its Traffic Planner tool: `traffic.json` beside the layout's `surfaces.ini`
(the mods ship that `surfaces.ini` too, edited only to let CSP's scripts run: `[_SCRIPTING_PHYSICS] ALLOW_TOOLS`,
`ALLOW_NEW_MODE_SCRIPTS`, and the tag `traffic-planner-ready`; open-ac needs neither and never installs it: a mod's is
often older than the track's own, as SRP's, which lacks `SURFACE_8`). The meanings below come from the planner's Lua
source (`extension/lua/tools/csp-traffic-tool`, CC0 by its manifest), read for facts.

JSON. `lanes`: each `id`, `name`, `points` (x, y, z: the track's frame), `role` (1-based, into `rules.laneRoles`;
none: 3, "Main"), `params.allowLaneChanges`. `rules.laneRoles`: each `name` and `speedLimit` (km/h; none: 90).
`intersections`: each a `points` polygon (its outline on the ground), `disallowedTrajectories` (pairs of lane ends),
`trajectoryAttributes`. `areas`: polygons with a `customSpeedLimit`.

- **A lane** is a Hermite curve through its points (a point under 1 m from the one before dropped), each point's
  tangent from its neighbours: (p[i+1] - p[i-1]) / (d[i] + d[i-1]), as long as the edge. open-ac samples it each 1.5 m
  and lifts it 0.5 m (to where a recorded lane runs). The bend's radius from the points 3 either side; no camber.
- **Speed**: the lane's role's limit, the lower of it and an area's where its polygon takes in a point.
- **Intersections join lanes**; nothing else does. A lane crossing into a polygon enters it, one crossing out leaves it
  (within 5 m of its height, and the polygon's own rise); a lane starting or ending inside is cut at its edge, one wholly
  inside dropped. Each lane entering may go on to each leaving, but:
  - not a disallowed pair, nor back the way it came (a U-turn: the ways' directions more than 120° apart);
  - on a side of the polygon with lanes both in and out (a two-way road), not across onto the other side's lanes the
    wrong way, turns only from the entering lane nearest that turn's side, and straight on into the lane of its own
    order when the counts are equal (no changing lanes in the box).
  - The way through is a cubic Bézier from the entry to the exit, its handles half the distance along each lane
    (the planner's `cb`, `ce` change them). Chosen at random, each way weighed by the cosine between the entering and
    leaving directions plus 1.1: straight on most, a turn less, a hard turn least.
  - The signal: by which side the exit lies (none under 0.5 rad of turn), from 50 m before to 10 m after.
- Not read yet: who yields to whom (the planner's priorities and `entryPriorityOffsets`): crossing traffic drives
  through; per-area lane changes. A lane ending outside any intersection is a dead end (its cars leave there).

✔ SRP's (six of its layouts, 25,000 points each): 221 lanes, 522 km, 126 ways through; 99.1% of the lanes on the
road, 0.50 m above it.
