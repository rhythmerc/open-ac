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

✔ The same on Brands Hatch Indy (866 MB of the track's and the player's pictures), up to 23 cars of 13 kinds:

| | frames a second | eyes at | GPU time of a frame, ms | draws | recording, ms | the cars' pictures, MB |
|---|---|---|---|---|---|---|
| 24th, alone | 36 | 1.20 | 23.0 | 378 | 2.9 | |
| 12th, 11 cars ahead | 36 | 1.18 | 25.9 | 594 | 4.8 | 358 |
| 24th, 23 cars ahead | 36 | 1.12 | 25.7 | 784 | 5.8 | 482 |
| 12th, 11 cars ahead and 12 behind | 36 | 1.12 | 26.4 | 594 | 6.1 | 482 |

## Plan

| | What | Done when |
|---|---|---|
| 1 | The grid chosen and standing | ✅ |
| 2 | A driver that laps any car on any track | every car and circuit at hand: five laps without leaving the road, without a window |
| 3 | The grid drives | 24 cars lap together on the Quest at 36 fps (12 if their physics does not fit), with shadows and no smearing |
| 4 | Contact, and room for each other | a full grid races ten laps without a pile-up; a car can be passed, and passes |
| 5 | The race itself | lights, positions, laps counted, a finish and its results |
| 6 | Other cars heard, and drivers in them | a car alongside is heard where it is |
| 7 | Strength | the player chooses how fast they are; a race is close at the right setting |

**2. The driver** (`src/openac/sim`, no graphics). `--follow`'s is a start only: on Magione it laps the Abarth 500 (1:41), but
the Miata, the 911 GT3 R and the F2004 leave the road on the first lap and stay there, as the Miata does on the Eiger. It
takes 0.8 g across and 6 m/s² of braking for every car, and cannot come back.
- The speed for each place on the lap is worked out for each car from its own grip, downforce, brakes and power, once, at
  loading. The AI line's own speeds are another car's: a check, not the source.
- Steering and pedals that correct a slide, gears from `ai.ini`, and a way back to the road after leaving it.
- A run without a window laps every car on every circuit and lists the failures. Lap times are compared with the game's own
  AI, measured through the reference harness.

**3. The grid drives.**
- Each car has the player's full physics, not a simpler one: same cars, same grip, and contact works between equals. Parked,
  a car takes about 20 µs a step on a PC (1% of a core). On the Quest the whole update is 0.7 to 0.9 ms a frame with one car
  parked, and was about 0.4 ms in a drive: at most about 10 ms of one core a frame for 11 more at 36 fps and 20 ms for 23. On
  two or three other threads, not the one that draws. Measured there before anything is built on it: it decides between 24
  cars and 12.
- Moving cars in the renderer, which takes everything that moves for the player's car: one shadow map is fitted around all of
  it, and reflections are taken from its middle. The other cars get shadows of their own (the nearest few; a soft blot under
  the rest), motion vectors for TAA and space warp, and wheels that turn and steer.
- They keep their distance from the car ahead. Contact is the next step.

**4. Contact, and room for each other.** The largest step, and the one to tune by driving.
- Car against car: each car's `colliders.ini` boxes, as an impulse at the point of touch, with the hit's sound and vibration.
  No damage.
- Each driver knows who is ahead, behind and alongside, and has the road's width to use: leaves a car's width, moves off the
  line to pass, brakes earlier behind another, gives way when it is not going to work.

**5. The race itself.** Lights and a held grid; each car's laps by the timer the player's has (`hud::LapTimer`); positions and
gaps in the HUD API (1.1, which only adds); the flag for everyone once the leader is done; results by place. Restart puts the
whole grid back.

**6. Heard and seen.** The nearest few cars' engines and tires from their own banks, by distance and with the Doppler shift; a
driver at the wheel at the near detail levels.

**7. Strength.** One setting in the launcher, as a share of what the car can do, with a little spread between drivers.

Not in this plan: pit stops, fuel and tire wear, damage, flags and penalties, qualifying, online.
