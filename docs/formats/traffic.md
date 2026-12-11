# Traffic lanes

Traffic servers for Assetto Corsa (AssettoServer, AGPL-3.0) drive their traffic along lanes of their own, one line a
lane, kept in the track layout's `ai` folder. The lanes for a track are made by its community (recorded by driving each
lane) and handed round as a package, `fast_lane.aip`; none comes with a track. open-ac reads that package where a server
would have it. The meanings below come from AssettoServer's source (`AssettoServer/Server/Ai/Splines/FastLaneParser.cs`,
`MutableAiSpline.cs`, `Configuration/*.cs`), read for facts; ✔ marks what was checked on a package.

Code: `src/openac/formats/traffic_lanes.h` (lanes and junctions), `src/openac/formats/zip.h` (the package).
Tests: `tests/test_traffic.cpp`, from packages it builds. A package checked against its track: `open-ac --traffic-check`
(docs/TRAFFIC.md).

## The package

`<layout>/ai/fast_lane.aip` (beside, or in place of, the layout's racing line `fast_lane.ai`): a zip archive (stored or
deflated entries) of lane files `*.ai` and a `config.yml`. AssettoServer numbers the lanes' points in the archive's
order. A config.yml naming a lane or point the package doesn't have is refused.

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
