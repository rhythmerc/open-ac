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

## Open: what a draw distance is measured from

`MeshSurface::lod_in` / `lod_out` are measured today from the middle of the mesh's box. On tracks whose meshes are small
that matches the game. On a mesh kilometres across it decides whether it is seen at all. To measure in the game: a test
track (`tools/make-test-track.py`) with long meshes of known draw distances, driven along. The pack keeps each piece's
original mesh's middle, so either rule can be applied to the pieces.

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
  and a skinned mesh are not cut: they are kept whole and always loaded.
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
| pieces | 48,172 in 3,944 cells | 978 in 10 cells |
| triangles | 21.06M, 7.80M of them physical | 2.04M, 0.37M physical |
| a cell | median 988 triangles, 80 KB; at most 154,469 triangles, 6.2 MB | |
| kept whole | 0.37M triangles, 25 MB | 0.19M triangles, 14 MB |
| farthest draw distance | 10,000 m | 800 m |

✔ Magione from its pack, from the grid with the Abarth (1600x900): the same 1,704,496 triangles and 367,952 physical
ones as from its models; 105 pixels of 1.44 million differ by more than 8 levels, single pixels on edges. Its pieces
take 360 draws against 340. Held whole, each cell decodes the pictures it uses itself: 2,986 MB of pictures in memory
against 701 (the GPU's copies are shared by their texels' hash); the streamer shares them.

## The streamer

1. The cells wanted: those of the layout's models whose box is within their farthest draw distance of the eyes, plus a
   margin for the distance covered while a cell loads (from the speed). The physical cells under and around each car.
2. Threads read wanted cells from the pack, nearest first, and make them ready to draw; the frame uploads ready ones
   within a budget of bytes a frame.
3. Cells not wanted for a while are let go, the farthest first when the memory budget is reached.
4. A start waits until the cells around its place are loaded. A car never drives over a cell that is not loaded: its
   physical cells come first.
5. Pictures are shared between cells and kept while any loaded cell draws them.

## Steps

1. ✔ The pack: built from a track's models, read back; its numbers on SRP (cells, pieces, sizes, time to build).
2. ✔ A stock track drawn from its pack, held whole: the same pictures as read from its models.
3. The streamer on SRP on the PC: cells in and out, the ground streamed, the start waiting.
4. Pictures on the GPU as stored (BC on PCs) and ASTC on the Quest, converted when the pack is built.
5. The Quest: the pack sent by the Headset screen; memory and frame time measured on SRP.
6. The draw distance rule measured (above), applied to the pieces.
