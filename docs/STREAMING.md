# Streaming large tracks

A track too large to hold at once is read from a pack of its own, cut into squares of the ground, and only the squares
near the eyes are kept in memory and on the GPU. Small tracks load whole, as before.

## The case: Shutoko Revival Project

Measured on its 0.9.3 build (`shuto_revival_project_beta`, read with the track's own `.kn5` files):

| | |
|---|---|
| models | 22 `.kn5`, 3.1 GB; 7 layouts, each the same models and its own pit file |
| drawn | about 6,000 meshes, 14 million triangles |
| pictures | 5,200 (DXT1 2,900, DXT3 1,100, DXT5 1,200, a few others), 1.8 GB as stored |
| physical | `physical.kn5`: 314 meshes, 7 million triangles; a few more in the drawn models |
| extent | about 18 by 26 km (the terrain's backdrop 95 km) |
| draw distances | `lod_out` up to 800 m: 740 meshes; up to 1,600 m: 3,770; 0 (always): 190 |
| mesh size | radius of the bounding sphere: median about 1 km, 940 meshes over 3.2 km |
| AI lines | none (`ai/` is empty in every layout) |

Held whole it does not fit: the pictures alone, decoded to RGBA as `kn5_model` does now, take several times the
headset's memory. The meshes are also too large for their draw distances to cull anything: a mesh 3 km across drawn
within 1,600 m of its middle is drawn from nearly everywhere near it, or, if the distance is from its middle, missing
where the player drives on it.

## What a draw distance is measured from

Measured in vanilla AC (2026-12-13) on the test ground's `draw_distance` layout (docs/TESTGROUND.md): walls of known
draw distances, sizes and stored spheres, seen by AC's free camera from views a few metres apart about each cut
(`tools/ac-sweep.py --fov`, which gives AC's camera that FOV). A mesh with `lodOut` above 0 is drawn while

    d * FOV / 80  >=  lodIn   and   d * FOV / 80  <  max(lodOut, r)

- **d**: from the camera (not the car: every probe is about 1 km from it), in 3D (a wall 200 m across and 280 m below
  the camera is cut at the 3D distance), to the centre of the bounding sphere the model's file stores for the mesh (a
  20 m wall whose file puts its sphere 1 km off is not drawn from 100 m; 150 m off, it is), not its box's middle.
- **r**: that sphere's radius, as the file has it. Only where it passes `lodOut` does it count: walls 20, 100, 200 and
  400 m long drawn to 300 m are all cut where their centre is (428.6 m at FOV 56); 800 and 1,000 m long (radius 400 and
  500) at 571 and 714 m, as is a 20 m wall whose file gives it a 600 m radius (857 m). Being inside the sphere hides
  nothing.
- **FOV**: the camera's vertical FOV in degrees (`cfg/camera_onboard.ini` for the cockpit). Drawn to 300 m: cut between
  300 and 302 m at FOV 80, 428 and 430 at 56, 855 and 860 at 28. `lodIn` 100 at FOV 56: not drawn from 140 m, drawn from
  150 m (142.9).

open-ac until now: from the middle of the mesh's box, without the FOV or the radius. At the cockpit's FOV 56 that draws
to 0.7 of AC's distances; a long mesh's reach shorter still.

For a pack: a piece is drawn when the mesh it was cut from would be, from that mesh's stored sphere (the pack keeps it).
SRP's meshes kilometres wide whose middles lie 1 to 3 km away (above, "The case") would by this rule be holes in
AC too at a headset's FOV (about 100 degrees: 0.8 of `lodOut`; not seen there, worked out); measured from each piece's own middle instead
(`stream::CellChoice::mesh_middles` off) they are not. Pacific Coast's meshes ask to be drawn to 10 km, and by this
rule AC draws them so too: its cost is not the rule's to cut.

Applied (both whole tracks and packs): a mesh's distance from its file's sphere's centre, its lodOut raised to that
sphere's radius (`kn5_model`, and a pack's pieces when it is built), weighed by the view's vertical FOV over 80
(`render::Views::lod_scale`: the window's `--fov`, a headset's eyes' own; the streamer's reach likewise). The probes'
244 views then agree with AC's but at a cut's very edge. Magione swept in AC (16 views along the lap): each as near
AC's picture as before or nearer (the start gantry's top).

In a headset, AC's rule for a track read whole is weighed by AC's own cockpit FOV, 56 degrees, not the eyes' 96 or so
(`render::headset_lod_scale`, 2026-12-20; the same day its default became the next section's rule). By the eyes' FOV the rule took the Nordschleife's road away: pieces of asphalt
and of the ground under it up to 1.5 km across, drawn to 750 m or less from their middles, went while the car was nearly on
them, the sky in their place (at -1788, -952 heading 135, the road right ahead of the car). Points on the road (within 4 m
of the racing line) and beside it (8 to 25 m) that a mesh covers and none drawn does, over the 300 m ahead, each 9 m of
its lap:

| weighed by a FOV of | road missing within 50, 150, 300 m | beside it | triangles ahead |
| --- | --- | --- | --- |
| 96 (before) | 0.3%, 4.1%, 12.3% of the lap | 0.5%, 2.2%, 8.3% | 0.20 M |
| 80 | 0, 0.1%, 3.3% | 0, 0.2%, 2.2% | 0.23 M |
| 56 | 0, 0, 0 | 0, 0, 0.3% | 0.28 M |

A streamed track keeps the eyes' own: its scale also chooses its cells' detail and how far they are read, so its cost on
the Quest is to be measured first.

## Our own draw distances

In a headset a track read whole is drawn by a rule of ours instead (2026-12-20; `src/openac/render/draw_reach.h`), under
Vanilla and Enhanced alike: AC's rule at 56 degrees leaves no holes but draws far more than is seen, since the way to a
mesh's middle says little about how near the mesh is.

- A mesh is drawn while its nearest point (its box's) is within 0.7 of the draw distance its file asks for
  (`kReachShare`). Neither the FOV nor the file's sphere counts. A road piece the car is on is 0 m away however long it is.
- A mesh with a plainer one standing in for it farther off keeps AC's way for the two to swap: both go by their files'
  spheres' middles, at the files' own distances (AC's at 80 degrees), so neither leaves a gap before the other. A
  stand-in's far end is its nearest point's again. Files do not say which mesh stands in for which: one drawn from
  0.6 to 1.25 of where another ends, the middle of one in the other's box, is taken for it.
- The eyes, the motion pass, the puddles' heights and the shadows' casters go by it. The mirrors, the reflection map, cars
  and streamed tracks keep AC's; so does a window (what the reference harness compares with AC).
- `--draw-distance nearest|ac` (either way, in both), and the debug panel's Display › Own draw distances.

One lap of each of twelve tracks in the simulated headset (the Miata, no grass; the frame's triangles, the car's among
them, and its draws at eight moments):

| track | AC's rule at 56 degrees | ours |
| --- | --- | --- |
| Laguna Seca | 789K, 226 draws | 645K, 203 draws |
| Black Cat County | 540K, 175 | 451K, 159 |
| Nordschleife | 422K, 216 | 389K, 199 |
| Nürburgring GP | 416K, 249 | 356K, 226 |
| Imola | 375K, 234 | 329K, 209 |
| Barcelona | 374K, 268 | 325K, 232 |
| Spa | 364K, 243 | 332K, 232 |
| Highlands | 361K, 193 | 316K, 176 |
| Brands Hatch | 353K, 242 | 310K, 218 |
| Magione | 350K, 214 | 328K, 207 |
| Zandvoort | 349K, 274 | 294K, 217 |
| Trento-Bondone | 290K, 181 | 269K, 170 |
| mean | 415K, 226 | 362K, 204 |

What it leaves out, worked out from the tracks' files (views along each lap, what is visible found by drawing everything):
0.11% of a view on average, against 0.05% by AC's rule at 56 degrees and 0.37% at a headset's own FOV; the worst view
of a track 0.7% on average, against 0.3% and 8.5%. The time on the Quest: to be measured.

### Pacific Coast: what is drawn, by distance

From its pack, streamed, 12 views along Northbound at a headset's FOV (96 degrees; each view's wanted cells all drawn
first; `open-ac --sweep` prints each view's triangles by distance and by their pieces' size on screen):

| | in view | within 300 m | 300 m to 1 km | 1 to 3 km | farther | pieces under 0.4 degrees |
| --- | --- | --- | --- | --- | --- | --- |
| most (3.0 km along) | 1.94 M in 3,697 draws | 0.13 | 0.34 | 0.57 | 0.90 | 0.31 |
| typical (13.1 km) | 1.50 M in 2,309 | 0.16 | 0.28 | 0.61 | 0.45 | 0.15 |
| least (15.2 km) | 0.40 M in 251 | 0.25 | 0.15 | 0.01 | 0.00 | 0.00 |

The road about the car is as a Kunos track's (0.12 to 0.25 M within 300 m); two thirds and more lie past 1 km, in pieces
a cell wide (256 m) that stay large on screen. Leaving out what is small on screen would take a tenth; what wants
cutting is the far cells' detail: simpler forms of them, made with the pack (as for cars' levels), each chosen as its
error stays under a pixel or so where it is.

### Made levels

Each cell's drawn pieces are also simplified when its pack is built (`PackOptions::level_distances`: for 400, 1000 and
2,500 m), none moving by more than a headset's pixel as seen from there (0.05 degrees: a Quest 3 shows about 20 a degree),
so by 0.35, 0.87 and 2.2 m (`TrackPack::Level::error`). A level is kept where it holds at most three quarters of the
last kept one's triangles. The meshes drawn at any distance and drawn only (a backdrop, far hills) are kept whole, as
before, but in cells by the square under each piece's middle, so that they have levels too. A physical one drawn at
any distance (rocks one can hit) is kept twice: its ground whole, as a copy not drawn (the ground under any car is in as
it always was), and its drawing by square with levels as the drawn-only ones' (its pieces' numbers marked
`TrackPack::kDrawnCopy`, which the collision leaves out; its name kept, as configs name it). Kept whole as both,
Pacific Coast's rocks (0.33M triangles over 14 x 15 km) were drawn in full wherever one looked: its busiest views 10 to
16% fewer triangles with it, the same picture. Skinned ones stay one cell without levels.

- **Which is drawn**: the coarsest level whose error is under a pixel at the cell's nearest point
  (`stream::level_for`: error <= distance x a pixel's angle). The pixel's angle is the view's vertical FOV over its
  height: a window's, a headset's eye's (`--cell-levels on`, the default), or as if the view were n pixels high
  (`--cell-levels <n>`; `off`: none). A cell goes coarser only once that level's error is under 0.8 of a pixel, so one
  at the edge of two does not swap back and forth. The level drawn stays until the next is on the GPU; that frame the
  one before is let go (never both drawn). A level has no ground of its own: a car's ground is the cell as it is.
- **The simplifier**: as for the other cars' made levels (`ac::simplify_for_distance`), but each mesh's open edges stay
  where they are and no part goes however small (`whole_parts`): a cell's edges meet the next cell's, perhaps at
  another level, without a crack.
- **Foliage is thinned** (alpha-tested materials, `ksTree`, `ksGrass`; `stream::thin_foliage`), not simplified: its
  cards, flat and back to back, read to the simplifier as closed shapes of no volume, which go at no cost (Pacific
  Coast's bushes, 4.0M of its 7.1M drawn triangles, kept a fifth at 400 m and none at 1 km, the hills bare). Instead
  fewer cards, each larger, covering as much (stochastic simplification: Cook, Halstead, Planck and Ryu, "Stochastic
  Simplification of Aggregate Detail", SIGGRAPH 2007). A card is a piece's triangles joined by shared vertices. One
  narrower than 12 pixels at the level's distance (`kFoliageCardPixels`) is kept with the chance that leaves each kept
  one 12 pixels wide once enlarged about its middle by the inverse root of that share (at least a tenth kept:
  `kFoliageLeast`), chosen by a hash of where it is, so a coarser level's cards are among the finer one's.

  Pacific Coast, the 12 views at a headset eye's size (1760 x 1760, FOV 96) against its levels with the foliage kept:
  0.38 to 1.57M triangles become 0.35 to 1.06M (the busiest views 25 to 41% fewer); at most 0.15% of a view's pixels
  more than 16 levels apart, none more than 64. Thinned to 6 pixels instead: 10 to 21% fewer, no pixel more than 16
  apart. The pack 1,778 MB (1,974 levels) against 1,534 (609).

  On the Quest 3 (packed there in 124 s, 1,255 MB; northbound at 14:00, eyes 1.0, five places 2.5 to 22 km along),
  the GPU's frame with made levels against without: 25.2 to 33.7 ms against 28.3 to 38.8 (with the foliage kept as it
  was: 26.2 to 37.4 against much the same), 0.70 to 1.33M triangles against 1.08 to 2.09M; 28 to 36 fps.

✔ Pacific Coast (`--import-track`: 9.3 s; 609 levels, 0.80M triangles; the pack 1,534 MB against 1,490), the same 12
views at a headset's pixel (`--cell-levels 1760`, FOV 96):

| view | without levels | with levels |
| --- | --- | --- |
| most (3.0 km along) | 1.94M triangles | 1.18M |
| 5.0 km | 1.62M | 1.02M |
| 7.1 km | 1.76M | 1.24M |
| typical (13.1 km) | 1.50M | 1.12M |
| 11.1 km | 1.53M | 1.11M |
| least (15.2 km) | 0.40M | 0.40M |

At most 0.002% of a view's pixels differ by more than 16 levels. With the foliage simplified as the rest, the most
was 0.84M, the hills losing their bushes (0.65% of a view's pixels). Magione streamed with its levels (14) on and off:
the same picture (no pixel more than 8 levels apart). Draws are as many as before (each cell's pieces drawn on their own).

### Far blocks

AC's rule (a mesh drawn as far as its radius where that is past its draw distance) draws the far pieces of
kilometres-long meshes: at Shibaura (Shutoko Revival Project) 1,593 cells wanted, not 324, 85% of their draws 1 to 8 km
off, each piece of each mesh in each 256 m cell a draw of its own. A pack's **blocks** (`TrackPack::Cell::block_from`, `PackOptions::blocks`) join them, in levels: a model's cells in
each 1024 m square, used 512 m off and more; those blocks (and the cells in none) in each 4096 m square, used 1536 m
off. A block holds its cells' pieces as simplified for its distance, those cut from the same mesh joined into one piece
(to 65,536 vertices) and laid out by material (the renderer's joined draws), so each keeps its mesh's name, material and
draw distance (CSP configs and AC's rule as before); levels of its own past that, made with their open edges free to
move and parts smaller than the change allowed gone (a cell's keep its open edges where they are, against gaps between
meshes near the eyes; SRP's buildings are open façades, so held its blocks' levels kept nearly every triangle: its
largest blocks freed, 38 to 72% fewer at 2.5 km, 72 to 89% at 6 km, 95% at 15 km). A block's level is chosen by the
distance to its square. It stands for its members wanted where
the eyes are that far from its square, its cells' squares together (not from its pieces' box: SRP's long triangles
bring that within 1 km of eyes kilometres from the square), and none of them is a car's ground; the smaller level
first, and a block whose members stay keeps the blocks above it out (never a block over a cell drawn). The streamer
never draws a block with anything under it: a block wanted keeps what it stands for drawn until it is on the GPU, and
the other way round. Shibaura's far draws before culling, modelled (`blockmodel`, pieces counted by mesh): 20,900
without blocks, 10,600 with one level of 2048 m from 1024 m, 7,500 with these two (Tatsumi 18,200, 7,800, 5,700).

With one level (2048 m from 1024 m), Shibaura on the PC (1280 x 720, its frame's draws after culling): 5,466 draws
without blocks, 2,278 with them, the same picture (no pixel more than 16 levels apart); the triangles 1.04M to 1.13M (a block brings its members not wanted on
their own). Tatsumi 886 to 823. SRP's pack 2.9 GB to 3.7 GB.

On the Quest (the user's settings, eyes 1.0, rain and traffic off; GPU ms and fps, draws), one level of blocks against
the old pack of 2026-12-11 (before AC's rule, which left the far pieces out):

| place | old pack | blocks | blocks, 3 km limit | blocks, 2 km limit |
| --- | --- | --- | --- | --- |
| pit | 20.3, 36, 351 | 19.8, 36, 405 | 20.1, 36, 349 | 20.0, 36, 345 |
| Shibaura | 22.9, 36, 831 | 27.6, 34, 1,902 | 26.0, 36, 1,748 | 24.1, 36, 1,530 |
| Tatsumi | 21.0, 36, 557 | 20.0, 36, 975 | 20.5, 36, 972 | 20.9, 36, 886 |

(The same pack without blocks at Shibaura: 33.0 ms, 24 fps, 3,985 draws.) The app 2.4 GB at Shibaura with blocks, 1.6
with the old pack. With the two levels (and their far levels freed), no limit: the pit 22.5 ms, 36 fps, 386 draws;
Shibaura 27.2 ms, 36 fps, 1,333 draws (0.78M triangles, recording 14.6 ms, not 19.9); Tatsumi 20.2 ms, 36 fps, 678
draws; the app 2.2 GB at Shibaura.

`--blocks off` draws the cells themselves at any distance, never a block (to tell a block's look from its cells'). `--draw-limit <m>` leaves out the cells drawn (never a car's ground) past that from the eyes: Shibaura's draws without
and with blocks at 3 km 2,717 / 1,888, 2 km 1,678 / 1,706, 1.5 km 1,282 / 1,267 (blocks start 1 km off, so a near limit
leaves them little).

## The pack

Built once per track from all of its models (every layout's), in the app's cache:
`<user data>/cache/tracks/<track folder>.pack`. It is rebuilt when a model it was built from changes (size or time).
On the Quest, the PC's launcher builds it and the Headset screen sends it.

- **Sources**: each model file (its path in the track's folder, size and time).
- **Pictures**: each picture once (the same picture in two models stored once), under a name of the pack's own.
- **Materials**: every model's, as the model has them, their pictures renamed to the pack's.
- **Places**: the models' `AC_*` nodes (grid, pits, timing lines).
- **Pieces**: every mesh, its triangles cut into squares of the ground (`cell`, x and z, in its model's frame) by
  each triangle's middle; its vertices in its model's frame (its node's transforms applied), its material, flags, layer
  and draw distances as the mesh had them, and its original mesh's middle. A mesh drawn at any distance (`lod_out` 0)
  and a skinned mesh are always loaded, in a cell of their own. A skinned mesh is kept whole; one drawn at any
  distance is cut by its triangles: in two at the middle one along the longer side across the ground, again until a
  piece holds at most 1,024 or is no wider than a cell, so each piece is culled on its own (SRP's backdrop and far
  scenery, kilometres across, were otherwise in every view: half of what a mirror drew). Packs of version 3 kept
  them whole; they are read as they are.
- **Cells**: the pieces of one model in one square, side by side, with their box and the farthest draw distance among
  them: what the streamer loads and lets go as one.
- Physical meshes are pieces too, cut the same way, so the ground under the car streams with what is drawn.

Built by `open-ac --import-track <track folder> [--cell <m>] [--pack <file>]`; a drive reads the track from it with
`--from-pack` (the cache's) or `--pack <file>`, held whole for now (Drive::load: every cell of the layout's models).

| | SRP (cells of 256 m) | Magione |
|---|---|---|
| built in | 11.3 s, 1.8 GB of memory at most | 1.2 s |
| pack | 2,304 MB | 296 MB |
| models | 20 (2 in the folder no layout names) | 2 |
| pictures | 2,878, 1,000 MB (2,460 found again in another model) | 84, 152 MB |
| meshes | 4,872 cut, 169 whole, 33 left out | 529 cut, 241 whole, 193 left out (places' markers, hidden) |
| pieces | 48,478 in 3,944 cells | 1,103 in 10 cells |
| triangles | 21.06M, 7.80M of them physical | 2.04M, 0.37M physical |
| a cell | median 988 triangles, 80 KB; at most 154,469 triangles, 6.2 MB | |
| kept whole | 0.37M triangles, 25 MB | 0.19M triangles, 14 MB |
| farthest draw distance | 10,000 m | 800 m |

✔ Magione from its pack, from the grid with the Abarth (1600x900): the same 1,704,496 triangles and 367,952 physical
ones as from its models; 105 pixels of 1.44 million differ by more than 8 levels, single pixels on edges. Its pieces
take 360 draws against 340. Held whole, each cell decodes the pictures it uses itself: 2,986 MB of pictures in memory
against 701 (the GPU's copies are shared by their texels' hash); the streamer shares them.

Where a pack is found: the track's own folder (`open-ac.pack`: a headset's, sent there with the track, its models left
out), else the app's cache (`--import-track`'s, on a PC whose tracks are the game's install). A track with one is
streamed without asking (`--models`: its models instead), and the launcher lists a track that has a pack and no models.
The pack is read through the engine's files, so a headset's `content://` folder serves it: SRP's start took the same
1.9 s from there as from the app's own storage.

## Which tracks want a pack

A track drawn from its models is held whole: every picture decoded, every mesh on the GPU. What decides whether it wants
its pack is what that would cost, read from its models' headers alone (`stream::track_cost`, src/openac/stream/
track_cost.h): each picture's size from its DDS, PNG or JPEG header, each mesh's vertex and triangle counts and its
sphere, the rest of the file skipped. Pictures are counted once a layout by name and size, halved as a drive's
`--max-picture` would; as a GPU holds them with their mips, RGBA (a model's) and ASTC 4x4 (a headset's pack). How far
the ground spreads: the physical meshes' (`1ROAD`, `2GRASS`, ...), from their spheres (radii taken to 500 m at most); a
track's backdrop makes every mesh's span say little (Magione's: 13.6 x 11.2 km, its ground 0.6 x 1.1).

`open-ac --track-cost <track | install> [--max-picture <texels>]` prints it a layout a line. A PC's whole install (31
tracks, 70 layouts) read in 15 s the first time, its files not yet in the system's cache (SRP 3 s), in milliseconds a
track after. With `--max-picture 2048`, as the Quest drives:

| track (layout) | models MB | RGBA MB | ASTC MB | triangles | mesh MB | ground km |
|---|---|---|---|---|---|---|
| Magione | 304 | 450 | 112 | 2.4 M | 153 | 0.6 x 1.1 |
| Barcelona (GP) | 362 | 781 | 195 | 3.3 M | 169 | 1.4 x 1.5 |
| Red Bull Ring (GP) | 504 | 896 | 224 | 4.0 M | 232 | 1.6 x 1.2 |
| Nordschleife (endurance) | 915 | 1,194 | 298 | 8.5 M | 479 | 6.2 x 6.7 |
| Highlands (long) | 868 | 1,469 | 367 | 6.4 M | 398 | 3.1 x 3.9 |
| Laguna Seca | 804 | 1,795 | 449 | 5.4 M | 317 | 1.2 x 1.3 |
| LA Canyons (a mod) | 951 | 582 | 145 | 11.8 M | 714 | 25.6 x 31.5 (every mesh) |
| Pacific Coast (a mod) | 1,481 | 1,178 | 295 | 15.3 M | 710 | 25.5 x 25.0 |
| SRP (Shibaura PA) | 2,978 | 4,548 | 1,137 | 21.1 M | 1,230 | 38.3 x 39.1 |

Kunos' tracks hold their cost in pictures; the large mods in meshes, two to three times the most of Kunos'.

On the Quest 3 (2026-12-13; from their models, `--models`, no other cars, the player's settings, `--max-picture 2048`,
eyes at 1.25, 599 MHz; memory 40 s in: `dumpsys meminfo`, the system's `MemAvailable`):

| track (layout) | pictures loaded | triangles loaded | app (of it the GPU's) | free | GPU frame |
|---|---|---|---|---|---|
| Barcelona (GP) | 804 MB (781 counted) | 2.5 M | 2.1 GB (1.6) | 2.0 GB | 31.1 ms |
| Highlands (long) | 1,370 MB (1,469 counted) | 4.9 M | 2.5 GB (2.0) | 2.4 GB | 29.2 ms |
| Nordschleife (endurance) | 1,483 MB (1,194 counted) | 6.6 M | 2.8 GB (2.4) | 1.7 GB | 30.4 ms |

Every Kunos track fits whole with room to spare and draws in the same time as Barcelona: none wants a pack. (SRP,
streamed: 3.7 GB, 1.7 GB free.) The headers' count is within a fifth of what a drive loads. A track wants its pack on
the Quest past any of: its pictures (RGBA, as the drive's `--max-picture` has them) and meshes over 2.5 GB together (the
most of Kunos': Laguna Seca, 2.1 GB); over 10 M triangles (Kunos': 8.5 M); its ground over 10 km across (Kunos': 6.7 km);
over 2 M triangles drawn from anywhere (meshes with no draw distance, or one of 2 km or more: Kunos' 0.18 to 0.75 M,
Nordschleife's 1.41 M). The two large mods above pass the second and third; SRP the first three. The last caught Madrid
Street Circuit v0.6: Kunos-sized (3.05 M triangles, 1 GB of pictures) but no draw distances at all, so all of it drawn
from its pit lane, three times Spa's triangles there (1.01 M to 0.34 M); its later release has 0.46 M so drawn.

Pacific Coast (Cruise) from its models on the Quest, the same way: loaded in 4.7 s (8.2 M triangles drawn of the 15.3 M
its models hold, 1,008 MB of pictures), then 15 fps: the GPU 57.8 ms a frame (eyes 43.1, motion 12.5), 1,748 draws and
2.3 M triangles a frame; the app 4.4 GB with 0.5 GB of it swapped out, 0.6 GB free. It drives, but it wants its pack:
its cost is drawing what the whole track holds, not its pictures.

Its headset pack (`--for-headset --max-picture 2048`: 961 MB against 1,481 MB of models; built in 49 s on the PC, 4.9
minutes of its cores) in the track's folder, the same drive streamed: started in 2.2 s and 0.9 s more for 875 of its 883
cells; the app 2.0 GB, nothing swapped, 2.6 GB free. The frame did not move: 16 fps, the GPU 54 to 59 ms (eyes 42.6,
motion 12.9), 2.2 M triangles a frame in 3,379 draws (its pieces), and the CPU's recording 27.2 ms against 10.5. Its
meshes ask to be drawn to 10 km, so nearly every cell is wanted from anywhere. With the eyes at 0.70 instead of 1.25 the
eyes took 29.9 ms: about 24 ms of it does not follow the pixels (Kunos' tracks: about 10). The track's cost is its
triangles in view, which the pack does not cut: that is the draw distance rule's work (step 6 below), or made levels for
a track's meshes as for other cars'.

## Packing on the headset

The headset's launcher packs a track that wants it, on the headset itself (docs/LAUNCHER.md "Packing" and "Jobs"):

- **Which**: each track of the library is read for its cost as it is read (on a thread of its own: its models'
  headers, as `--track-cost` does), and wants its pack past the thresholds above (`stream::pack_need`,
  src/openac/stream/pack_jobs.h: `kHeadsetMostBytes` 2,560 MiB of RGBA pictures and meshes together, the most of its
  layouts; `kHeadsetMostTriangles` 10 M; `kHeadsetMostGround` 10 km). A track with no model the pack would read does
  not. What it found is kept in `packs.json` in the player's folder, a track by its folder, with its models' names,
  sizes and times: read again only when they change.
- **The pack**: as `--import-track --for-headset` builds it (ASTC, no original pictures, 2,048 texels at most, cell
  levels on), built in `<player's folder>/cache/tracks/<track>.packing`, then placed in the track's folder as
  `open-ac.pack` (renamed where the folder is a path; copied in 8 MB pieces and renamed through the documents
  provider on the Quest), then opened from there and checked fresh against the models it was built from. LA Canyons
  (1.2 GB, 11.8 M triangles) packed on the Quest in 111 s with cell levels (85 s without; ASTC 73 to 91 s of either).
- **Its models removed** (the Quest's own folder only): once that pack is built, placed and opened fresh, the `.kn5`
  files it was built from, each only while its size and its print still match the pack's record of it
  (`stream::remove_packed_models`); the layouts, AI lines and every other file stay. A pack that failed, was cancelled,
  or does not open fresh removes nothing. A track whose models are gone is never packed again over its pack (the pack
  says what it was built from; `pack_track` refuses): a newer open-ac that packs better asks for the track to be added
  again. On a PC (`--panel`) the pack goes in the cache (`track_pack_path`) and the models stay.
- **When**: Pack on the track's screen, by the player (no packing on arrival: pressing Pack is simple enough, the user
  decided 2026-12-15). One pack at a
  time, with the mods' installs (`launcher::JobQueue`); a drive waits for them. The room it needs is checked first
  (the models' bytes and the pack's, or twice the pack's: the larger). A drive started on the Quest ends the launcher
  and the pack with it: the packs queued are kept in `packs.json` and start again the next time, what the last one left
  in the cache removed.

## Pictures as the GPU holds them

Decoded to RGBA, SRP's pictures took most of the Quest's memory (above: 3.2 GB on its GPU while parked). The Quest's
GPU samples ASTC, so a pack built for a headset (`--import-track <track> --for-headset`, into the cache's
`<track>.headset.pack`) holds each picture as the GPU will: its mip chain, made as the renderer makes it
(`gt3r::render::for_each_mip`), each level ASTC 4x4 blocks (Arm's astc-encoder, `third_party/astc-encoder`, Apache 2.0;
its medium setting), at most 2048 texels a side, and leaves the pictures' files out.

ASTC 4x4 against the DXT the pictures come as, over 40 of SRP's pictures (PSNR of the colours against the decoded
DXT; a flat picture counted as 60 dB):

| Block | Bits a texel | Median | Worst tenth | 8.6 Mtexels encoded in (12 threads) |
|---|---|---|---|---|
| 4x4 | 8 | 59.1 dB | 46.7 dB | 0.07 s fast, 0.13 s medium |
| 5x5 | 5.1 | 42.7 dB | 36.0 dB | 0.11 s |
| 6x6 | 3.6 | 39.5 dB | 32.0 dB | 0.19 s |
| 8x8 | 2 | 35.4 dB | 26.6 dB | 0.28 s |

4x4 is close to exact because DXT is itself 4x4 blocks of two colours. Against RGBA it is a quarter of the memory
(with the mips that RGBA held without, about a third).

A picture's smaller levels depend on its alpha test (an alpha-tested picture keeps its cover: `scene::Texture::alpha_test`),
and the alpha test on which cells draw it, so the pack is built as before, then read cell by cell as the streamer reads
them, and a form is made for each alpha test each picture is drawn with (`TrackPack::Form`; pack version 3, version 2
still read). For an alpha-tested picture the encoder weighs alpha four times the colours and the cover is kept for a
threshold 8/255 higher: the cover lifts texels to just over the threshold, and the blocks' error (up to 6/255 in a
block of four colours) took them back under it.

A track's CSP config can change those alpha tests as a drive reads the cells (Okutama Touge 2's cherry trees:
`ksAlphaRef` 0.5 to 0.35), so the pack is prepared for the cells with the config's changes and without (its switch may
be off): the track's own `ext_config.ini`, else the configs project's (`PackOptions::csp_configs`). Where a pack has no
form for an alpha test and not the picture's file (packed before this, or the config changed since), the streamer draws
the form of the nearest threshold (`TrackPack::nearest_form`); until 2026-12-19 such a picture was drawn white.

The streamer uploads a form's blocks as they are where the GPU samples ASTC 4x4 (from the levels no larger than
`--max-picture`); elsewhere (PCs' GPUs) it reads them back to RGBA. A pack held whole (`--from-pack`) needs the
pictures' files.

| SRP | pack | pictures | built in | at most in memory |
|---|---|---|---|---|
| For a PC | 2,304 MB | the files, 1,000 MB | 11 s | 1.8 GB |
| For a headset | 2,216 MB | 2,272 forms, 911 MB (with their mips) | 61 s (47 s the forms) | 1.8 GB |

✔ Read back on the PC (RTX 3060 Ti, Heiwajima PA S, 1600x900): 59.4 dB against the pack of files; 0.01% of pixels more
than 8 levels apart.

## The streamer

`--stream` (with `--track`; it reads the pack `--from-pack` would): `src/app/track_stream.h`.

1. The cells wanted (`stream/cell_choice.h`): the cells kept whole; each cell whose drawn pieces can be seen from the
   eyes (the box of the spheres about each piece's mesh's middle, as wide as its draw distance, plus 100 m for what is
   covered while it loads); the physical cells within 150 m across the ground of each car. The ground's first, then the
   nearest.
2. Threads read wanted cells from the pack in that order; a cell's ground (`stream/streamed_ground.h`) is in as soon as
   it is read, a cell wanted for a car's ground only: a cell drawn has its collision made for its meshes' wet looks and
   let go (a grid of every cell seen held Los Angeles Canyons' freeroam at 2,528 cells and 5 GB; a cell read for its
   drawing and later under a car has its collision read then). A collision's grid is in squares of its triangles'
   middle size across, 4 m at least, 64 m at most (its 36 x 25 km terrain of 30 m triangles in 4 m squares: 34M
   squares, 2.5 GB; the same lap from the AI driver either way). Its peak on the PC 5.9 -> 2.6 GB, its ground in
   3.4 s, not 10.6. Its pictures are then read, the nearest cell's first, each once however many cells use it, and held on
   the GPU while any cell drawn uses it. Pictures read and not yet uploaded are held to 256 MB: more wait to be read.
3. Each frame uploads pictures, then cells whose pictures are all on the GPU, to 48 MB a frame; a cell's item goes at
   the end of the drive's items. Cells unwanted for 3 s are let go: the last streamed item moves into the place of
   each one's. The track's shadow cascades that reach where cells came or went are drawn again.
4. A start waits for the ground under the car; once the GPU is there, for the cells drawn within 300 m of the eyes.
   A car put back on the road waits for its ground there.
   A run faster than its time (`--report`) asks for its cells each frame as a drawn drive does, and waits for the
   ground under the car: without that its car drove past the cells read at the start and fell.
5. Where meshes' distances tie (the eyes inside both), they are drawn in the order of the models' meshes (the pieces
   keep their mesh's): for see-through sheets over the ground (a groove's) the later on top. The game's order there is
   not measured.
6. Joined draws (`ForwardRenderer::set_join_draws`, `--join-draws on|off`, on by default): a cell's pieces of one
   material lie side by side (as many runs of one material as materials in a cell, at Pacific Coast), and the models are
   laid out joined (`GpuModel::Layout::Joined`: indices from the buffer's first vertex, no wireframe lines), so the eyes
   draw a run of them that look alike (same picture, material and `MeshSurface`: `same_look`) in one call, each piece
   still culled on its own first; the joined run's sphere is about all of them. Pieces keep their names (configs name
   them). Pacific Coast on the Quest (eyes 1.0): 3,655 draws to 2,444 at its busiest place, the eyes 21.7 to 20.8 ms
   and 22.4 to 21.2 at the next, the frame recorded in 19.6 to 20 ms instead of 22 to 23.4. The same pictures (12 views
   on the desktop, none a pixel apart). Space warp's motion pass joins them too (in each model's order, with the same
   numbers for the motion): 6.9 to 5.9 ms and 6.3 to 5.7, its motion and depth the same to the byte; the frame 2 ms
   less in all (32.9 to 30.8, 33.2 to 31.3 ms: two runs each).

✔ SRP, Shibaura's parking area, the Abarth (PC, RTX 3060 Ti, 1600x900): the ground in at once, the first picture's cells
(677 of the 956 wanted) drawn 1.1 s later, the rest within two seconds. Flown 3 km north at 60 m/s 60 m up: no cell
within 300 m ever waiting to be drawn; 850 to 965 cells and 900 to 1,100 pictures held, 1.9 to 2.0 GB on the GPU
(pictures as RGBA, before mipmaps); the process at most 2.3 GB. Of the 956 cells wanted at the parking area 755 are more
than 2 km away (3.8M triangles, most of the pictures): pieces of meshes kilometres wide whose draw distance is measured
from their mesh's middle (above). Magione streamed: the same picture as from its models but for 3 pixels (the mirrors'
draw distance for the ground's meshes: streamed pieces are not marked as ground yet).

✘ then ✔ **The walls' surface.** A cell's collision numbers its triangles by the track's surfaces and then WALL
(`sim::TrackCollision` adds it: a physical mesh named for WALL, or for nothing else that fits); the streamed ground's own
table had the track's surfaces alone. A wheel or the body against a barrier read a surface past the table's end: its
friction and damping whatever memory lay there. On SRP, hitting a barrier sent the car flying and spinning, or its
numbers went to NaN and the headset showed nothing but the dark sky, or nothing happened, as that memory had it; reading
the surface's name crashed report runs. Both tables now come from `sim::with_wall`, and a number past a table is its
WALL (`sim::surface_in`). At Shibaura (`--place 2416.5,-2.1,-7839.2,-16`, traffic seeds 9 to 26 at full throttle): before, 9
of 18 runs crashed and one flung the car at 10 million m/s then NaN within 0.1 s of a 28 km/h hit on the left; after,
none, nor in 20 runs of the Miata into the barriers by `--place 2444.0,-2.2,-7857.2,-10` (up to 53 km/h).

A car whose physics goes wild anyway (not a number, over 120 m/s, or turning faster than 50 rad/s) is put back where it
last was on its wheels, at rest, and said in the log; a wreck of the traffic's is cleared (src/app/drive.cpp `keep_sane`).

SRP's pictures include BC7 (DXGI 97 to 99), now read (`third_party/bcdec`, the same texels as Pillow's reader).

✔ On the Quest 3 (2026-12-10): SRP sent as its folder without its models (141 MB) and its pack (2.3 GB) in the app's
`cache/tracks`; a pack stands for the models a track's folder does not hold (a model there must be the one it was
built from). From Shibaura's parking area with the player's settings (`--max-picture 2048`, 2x MSAA, space warp):
the ground in at once, 745 of 956 cells drawn 1.9 s later; parked, 36 fps with none late, the GPU 20.8 ms a frame
(86%), 0.46M triangles in 341 draws; the app 3.7 GB (3.2 GB of it the GPU's), 1.7 GB left free. Pictures are held as
RGBA: on the move the free memory is the risk until step 4.

## Steps

1. ✔ The pack: built from a track's models, read back; its numbers on SRP (cells, pieces, sizes, time to build).
2. ✔ A stock track drawn from its pack, held whole: the same pictures as read from its models.
3. ✔ The streamer on SRP on the PC: cells in and out, the ground streamed, the start waiting.
4. Pictures on the GPU as the pack holds them: ✔ ASTC 4x4 for the Quest, made when its pack is built (above); BC on
   PCs (their pictures' own DXT levels, or made) still to do: a PC's memory is not short yet.
5. The Quest: the pack sent by the Headset screen; memory and frame time measured on SRP.
6. The draw distance rule: ✔ measured (above); applied to the pieces.
7. Made levels of cells (above): ✔ in the pack (version 5; 4 read too), chosen by a pixel's error; foliage's still to
   do (fewer, larger cards far away), then draws merged per cell and material.

Open: streamed pieces marked as ground (`MeshSurface::ground`, the mirrors' draw distance); a racing line made over a streamed
ground (it is made at the start, over only the ground in then); a track's animations; SRP's white walls drawn
too bright (`isAdditive`, large `sunSpecular`: lighting's work, not streaming's).
