![open-ac](https://github.com/rhythmerc/open-ac/blob/main/design/logo/open-ac-lockup-night.svg)

An open driving simulator compatible with Assetto Corsa cars and tracks, made for standalone VR headsets (Meta Quest 3).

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
