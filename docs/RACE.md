# Races

So far a race is its grid: the launcher fills it, and the other cars stand on it in the drive. They do not drive, cannot be
hit and make no sound; nobody sits in them; nothing starts, counts or ends the race's laps. The player drives as on a hot
lap, from their place, with the same pause screen and results ([PAUSE.md](PAUSE.md)).

## The grid

`src/openac/launcher/grid.h` makes it from the session's choices; the launcher lists it and the drive gets the same one.

- **Places**: the layout's `AC_START_n`, no more than its pit boxes (`ui_track.json` `pitboxes`). The session keeps the
  opponents asked for: a smaller track takes fewer, the next larger one all of them again.
- **Same car**: the player's.
- **Same class**: the cars that share the player's car's class, from the one after it in the list on, round and round. The
  class is the first tag that starts with `#` in `ui_car.json` (docs/formats/assetto_corsa.md "Pictures and texts for
  choosing"). A car alone in its class races up to seven of its kind (street, race) with the nearest power for their
  weight, within half as much again.
- **Choose cars**: each place's, beginning with the grid as it stood.
- **Skins**: each car's in turn, the player's own first, so the same car comes in every livery before one comes twice.

## The drive

`--race <laps>`, and an `--opponent <car folder>[/skins/<skin>]` for each other car, from the front of the grid, the
player's place (`--place AC_START_n`) passed over. On the Quest they are lines of `args.txt`.

`src/app/other_cars.h`: each car is stood on its place by its own physics (`sim::CarSim::place`), then drawn where that put
it. It is drawn at the detail level `data/lods.ini` has for its distance from the eyes (`formats/ac/car_lods.h`), without
the cabin only its driver sees, its meshes of one material joined into one draw. A car that several drive is read once; its
pictures are shared between its levels and skins.

They are drawn as the track is, not as the player's car is: their shadows are in the track's shadow maps, and they show in
mirrors and reflections. Cars that move will need more of the renderer (shadows and motion vectors of their own).

`--other-cars <level>,<pixels>`: the most detailed level drawn, and their largest pictures. 0,2048 on a PC; 1,1024 on the
Quest, where the second level stands in for the main model from nearby too.

✔ On a Quest 3, the Miata on Magione's grid with 11 different cars, parked, TAA over 2x MSAA, space warp, dynamic
resolution, perspective stereo mirrors:

| | frames a second | eyes at | GPU time of a frame, ms | draws | recording, ms | pictures, MB |
|---|---|---|---|---|---|---|
| 12th, alone | 36 | 1.20 | 22 | 325 | 2.2 | 617 |
| 12th, 11 cars, 1,1024 | 36 | 1.10 | 25.6 | 547 | 4.4 | 617 + 358 |
| 12th, 11 cars, 0,2048 | 36 | 1.05 | 26.3 | 547 | 4.4 | 617 + 520 |
| first, alone | 36 | 1.20 | 25.0 | 250 to 290 | 2.6 | 617 |
| first, 11 cars behind, 1,1024 | 36 | 1.20 | 26.3 | 260 | 4.2 | 617 + 358 |
