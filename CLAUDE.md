# open-ac: notes for Claude

- **What this is**: an open racing simulator for Assetto Corsa's cars and tracks (README.md), for Meta Quest and PCs.
  Read `docs/PLAN.md` first.
- **Engine**: `engine/revisited-engine`, a submodule of our own repository (rhythmerc/revisited-engine). Change it there:
  commit and push in the engine's own checkout (`~/projects/revisited-engine`, its CLAUDE.md), then move the submodule
  here. Nothing specific to this game goes into the engine.
- **Content**: never commit Assetto Corsa's files or anyone's mods (cars, tracks, pictures, sounds, data packs), nor
  anything extracted from them. Tests build their own small files.
- **Build** (in the `gt4r` distrobox): `cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo -G Ninja && cmake --build build -j 12`.
- **Test**: `build/openac_tests` before every commit.
- **Run for a check**: `xvfb-run -a build/open-ac <car folder> --shot out.png --shot-frame 30`, then look at the picture.
- The repository is public.
