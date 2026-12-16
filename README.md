# open-ac

An open racing simulator for Assetto Corsa's cars and tracks, made for standalone VR headsets (Meta Quest) as well as
PCs. It reads the cars and tracks from the player's own Assetto Corsa install and mods; none of them are part of this
project.

A flat manager (mods, cars, tracks, sessions; a panel on the Quest) starts the drive, in a headset or on a screen.

Status: the beginning. The launcher ([docs/LAUNCHER.md](docs/LAUNCHER.md)) starts hot laps, and puts a
race's cars on the grid (they do not drive yet); the plan is [docs/PLAN.md](docs/PLAN.md).

## Building

```bash
git clone --recursive https://github.com/rhythmerc/open-ac.git
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j 12
build/openac_tests
```

The engine is [Revisited Engine](https://github.com/rhythmerc/revisited-engine) (`engine/revisited-engine`), the
general-purpose layers of [GT3 Revisited](https://github.com/matt-pulsipher/GT3-revisited)'s engine.

## Running

```bash
build/open-ac                                                     # the launcher: a car, a track, Drive
build/open-ac --track <assettocorsa>/content/tracks/<track> --car <assettocorsa>/content/cars/<car>  # that drive
build/open-ac <assettocorsa>/content/cars/<car>                   # the car's model; drag to turn, wheel to zoom
build/open-ac <assettocorsa>/content/cars/<car> --unpack <folder>  # its data.acd unpacked
build/open-ac-manager                                             # cars, tracks and base files sent to a Quest on its cable
```

## License

MIT ([LICENSE](LICENSE)); third-party code keeps its own license ([THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)).
