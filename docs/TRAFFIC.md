# Traffic

Cars going about their way on a track's roads, for open roads like the Shutoko Revival Project (SRP): not racing, not
driving the lap. On Assetto Corsa this is done online by traffic servers (AssettoServer); offline AC has none. open-ac
runs it on the device itself, from the same lanes a server would use.

## Where the lanes come from

A track's community records them and shares a package, `fast_lane.aip`; a track doesn't come with one. The player puts
it in the layout's `ai` folder, as a server's owner would (docs/formats/traffic.md: what is in it). Like the track itself
it is the player's, never open-ac's to ship.

For SRP: the package from the AssettoServer community (plot3sale's, compiled by Lay Jeno, "made for the OEM+ Cruising
Community", v25): 104 lanes, 564 km, 53 junctions. Lane changes were taken out of it (its v12 and v15): its traffic keeps
to its lane and leaves it only at a junction.

`open-ac --traffic-check --track <folder> [--layout <name>] [--lanes <fast_lane.aip>]` reads a package (the layout's,
or that file) and measures it against the track: its lanes and junctions, the widest junctions, and each lane's height
over the road (from 0 to 1 m above it counts as on it; recorded lanes run about half a metre up). On SRP's main layout:
103 of the 104 lanes on the road at every point, the jump's 90% (39 m in the air); 8 s and 1.8 GB on a PC.

## The plan

The CPU has room (the Quest's frame is the GPU's): traffic moves without the cars' physics, as a server's does.

1. ✔ **The lanes read**: the package, its lanes and junctions (`src/openac/formats/traffic_lanes.h`), checked on SRP.
2. **Traffic that drives**: cars along the lanes, each keeping its distance from the one ahead (a car-following
   model) and slowing for bends by their radius; at a junction taking it by its share, signalling. Put on the lanes
   ahead of the player and out of sight, taken away far behind, a few dozen at a time. A test of its own without a
   track (lanes made up in the test).
3. **The player among them**: they see the player's car as one ahead of them, and the player hits them as solid cars
   moving where the traffic has them.
4. **Drawn**: stock cars first, with their LOD models (docs/PLAN.md), lamps lit at night; then the cost measured on the
   Quest at Shibaura with 20 to 40 in sight. That number says whether cars without LODs need them made
   (docs/PLAN.md "A full grid's frame").
