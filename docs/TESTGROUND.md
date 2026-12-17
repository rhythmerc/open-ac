# The test ground

`tools/make-test-track.py <folder>` writes a track of open-ac's own making for testing the physics, the feel and the
sound in open-ac and in Assetto Corsa alike: a long straight, hills of known grades and a skidpad. Written into an
install's `content/tracks/openac_testground`, both load it.

```sh
tools/make-test-track.py ~/.local/share/Steam/steamapps/common/assettocorsa/content/tracks/openac_testground
build/open-ac --track <that folder> --layout hill_20 --car <a car's folder> --report 8
```

## What it holds

The track's frame: +Y up, +Z ahead, metres.

- **Straight**: 20 m wide, x -10 .. 10, from z -100 to 2,000 (the timing line at z 0).
- **Hills**: four lanes beside the straight, 12 m wide, centers x 60, 100, 140 and 180, at grades of 5, 10, 20 and
  30%. Each lane runs flat for 60 m, rises 10 m at its grade to a 40 m plateau and comes down again the same way. Each
  change of grade is eased over 12 m, and walls run along the raised parts.
- **Skidpad**: a ring 12 m wide on a 40 m radius about (x -150, z 400).
- **Pad**: a square of road 400 m across about (x -500, z 800), for driving in circles of any size.
- **Grass** all round, 3 km square, 5 cm below the roads.

The road is drawn with a grid every metre, with a heavier line every ten.

## Layouts

Each layout places the start; the model is the same.

| Layout | `AC_START_0` | `AC_PIT_0` | `AC_HOTLAP_START_0` |
| --- | --- | --- | --- |
| `straight` | z -50, facing +Z | the same | z -90 |
| `hill_05` .. `hill_30` | halfway up the hill, facing uphill | the same place, facing downhill | the hill's foot, facing uphill |
| `pad` | the pad's centre, facing +Z | the same | 20 m in from its south edge |

Each layout has its own data: a line along the road (`ai/fast_lane.ai`), a camera, the light, the map's frame and the
pit crew's side.

## Draw distances

The `draw_distance` layout starts on the straight and adds `probes.kn5`: walls 6 m tall standing on the grass, red,
seen from both sides, each with draw distances (`lodIn`, `lodOut`) and some with a bounding sphere written in their
file that is not their own, each on a line of its own. `draw_distance/views.txt` holds views (name x y z heading pitch,
as `tools/ac-sweep.py --views` and `open-ac --sweep` read) that tell the rules for where a distance is measured from
apart; finer views about each cut were written by hand. What they measured: docs/STREAMING.md, "What a draw distance is
measured from".

## In Assetto Corsa

- A session starts on any layout. About half the starts with the static reflections (`[CUBEMAP] FACES_PER_FRAME=0`)
  close while drawing the first reflections, and about one in five with six faces a frame; starting again works.
- Measured on it: the car held at rest on a slope (docs/PHYSICS.md, "Held at rest"); the reference harness's tests
  (docs/REFERENCE.md).
