# The launcher

Where a session is chosen: the car, the track and the mode, then Drive. On a PC a window; on the Quest a panel in the
headset's home, which the app's icon opens. The look is Showroom's night theme (docs/DESIGN.md).

## Screens

- **Car**: the chosen car's name, power, weight and picture, its skins; beside it every car of the install, found by
  name, class and brand.
- **Track**: the chosen track's name, length and picture with its outline over it, its layouts; beside it every track,
  found by name and country.
- **Mode**: Hot lap, Race or Free roam, the weather, the time of day (8:00 to 18:00, as the game has it) and the mode's own settings
  on the right.
  - Hot lap: where the car starts: the hot lap's start (a run-up to the line), the first pit box or the first grid place,
    shown on the layout's line. A track without one of the places does not offer it.
  - Race ([RACE.md](RACE.md)): what fills the grid (the same car, the same class, or cars chosen one by one), the laps (by
    fives from 20), the opponents, the player's place and the other drivers' strength (70 to 100%: RACE.md "Strength"); then the grid itself, each place with its car and livery. A place
    pressed is where the player starts; with Choose cars it opens the list of cars for it.
  - Free roam ([TRAFFIC.md](TRAFFIC.md)): no clock, and traffic on the layout's lanes: its density (Off, Light, Normal,
    Heavy: a car to each 240, 120 or 60 m of lane, as many as that makes: no cap) and what it is drawn as: Default
    (four everyday cars the install has, `traffic::default_cars`) or Choose cars, a list of every car to mark any number
    in, those marked first. Under them whose lanes they are and how much road they hold, from the package, then where
    the car starts, where the track has more than one place. A layout without lanes has no traffic to set: the panel is
    the hot lap's places to start, and under them a line that the layout has no lanes, and where they go.
    The drive is `--free-roam` with `--traffic`, `--traffic-density` and `--traffic-cars`: on the PC the HUD's
    free roam (speed and gear, the pedals, the map of the area round the car, no lap or times),
    on the Quest no HUD; no best lap kept, and the pause screen's untimed drive.
- **The session's bar**, always below: the three choices so far, each opening its screen, and Drive.
- **Content folder**: on a PC where Assetto Corsa is installed, found by itself in Steam's libraries and asked for when
  it is not. On the Quest the open-ac folder in the headset's storage, chosen once in the system's folder picker
  (android/README.md "The open-ac folder"); a folder with cars and tracks in it is used as soon as it is chosen.
- **Add your cars and tracks** (the Quest's): the open-ac folder chosen, with no cars or tracks in it yet. It is kept,
  and the screen says how to fill it: from open-ac on a PC, or by hand into its `cars/` and `tracks/`. Look again reads
  it again.
- **One more step on your PC** (the Quest's): cars and tracks there, but not Assetto Corsa's base files, the game's own
  files a drive needs beside them (`base_files()` in openac/base/game_folder.h; to the player one set, never which of
  them is missing). open-ac on a PC sends them; the launcher looks for them every 3 seconds and moves on to the car's
  screen when they are there. Until then Drive is **Finish on your PC**, which opens this screen.
- **Headset** (a PC's): the Quest on the USB cable, its room, and its cars and tracks beside this PC's, to send
  ([HEADSET_TRANSFER.md](HEADSET_TRANSFER.md)). Its item in the header, on every screen, says how the headset is: none,
  file access off, needs base files, its free room, or sending. Sending goes on while the player drives.
- **Sign in with Steam** (the Quest's, first): its code to scan with the Steam app, then the open-ac folder; the
  catalog's cars and tracks join the lists, downloaded when pressed ([STEAM.md](STEAM.md) "In the launcher").
- **Settings** (the Quest's, in its header beside the downloads): the Steam account, the open-ac folder, the room used,
  CSP's configs and the track extras ([CSP_CONFIGS.md](CSP_CONFIGS.md) "In the launcher").
- **Add a mod** (in the header; the Quest's beside Settings): a mod's archive picked in the system's file dialog and
  installed into the content folder; the Mod screen shows it going in, then what was added or updated and what was left
  out ([MODS.md](MODS.md)).
- **Drive's hint**: over Drive while it is highlighted and waits, why (a download, Steam's or CSP's); the optional ones skippable.
- **Reading your cars and tracks**: while the library is read, on a thread of its own (on the Quest each folder listed
  is a call to Android's documents provider, 40 to 120 ms; the cars and tracks are read eight at a time).

The choice is kept in `session.json` in the player's folder (openac/base/user_data.h) between runs.

## Starting the drive

| | PC | Quest |
|---|---|---|
| The drive is | this program again, with the session's arguments and `--launched` | the immersive activity, described by `args.txt` |
| While it starts | the launcher shows how far it is, and Cancel | the system's own loading screen (a panel cannot stay beside it) |
| While it runs | the launcher's window is hidden | the launcher is not running |
| Back | Exit, from the pause screen or the results ([PAUSE.md](PAUSE.md)); or close the drive's window | Exit, the same |
| It fails | the launcher says why | the launcher opens again and says so; `open-ac.log` has why |

Its own process keeps a drive's memory and failures out of the launcher, and on Android SDL runs one activity a process.
A drive tells the launcher its stage on standard output (src/app/launched.h).

## Without it

- A drive named on the command line starts straight away: `open-ac --track <folder> --car <folder> ...`.
- On the Quest, `tools/quest.sh run [arguments]` starts the drive's activity itself. `tools/quest.sh launcher` opens
  the launcher.
- `open-ac [arguments]` with nothing to open is the launcher, and gives the arguments to every drive it starts:
  `open-ac --xr` drives in a headset.
- A picture of a screen, for a check: `xvfb-run -a build-xr/open-ac --launcher --shot out.png --screen track`
  (`car`, `track`, `mode`, `folder`, `starting`, `reading`, `empty`, `game-files`, `headset`, `sign-in`, `settings`,
  `mod` with `--mod-state working|done|failed`;
  `results`: a race's, as a
  drive left them in the player's folder; `--panel` as the Quest has it; `--no-base-files` as a headset without the
  base files has it; `--headset <state>`, a PC's headset on the cable made up (HEADSET_TRANSFER.md "In the code");
  `--steam-state <state>`, the headset's Steam made up with the catalog kept in the player's folder: `signed-out`,
  `signing-in`, `connecting`, `signed-in`, `expired`, `offline`, `reading`, `downloading`; `--size 1280x800`; `--click x,y`
  clicks there first, to open a drop-down; several in turn).
- `open-ac --launcher --panel`: the headset's launcher in a PC's window, Steam included (its base files are not
  downloaded there).

## How it is made

- `src/openac/launcher`: the library (cars, tracks, weathers from the content folder), the session and a race's grid.
- `src/openac/ui/launcher_view.h`, `assets/launcher`: the screens, an RmlUi document bound to a data model.
- `<picture>` (ui/picture_element.h) shows the game's pictures: read, cropped and scaled on threads of their own when
  they come into view. The cars' previews are on near-black; they are screened over the card's color, so the car stands
  on the card.
- `<start-map>` (ui/start_map.h) draws the layout's AI line and the car's place. The places are read from the track's
  models with everything else in them passed over (`ac::read_track_places`).
- The headset's pointer is a finger that is never still: pulling the trigger turns the hand. A press holds the list
  still, and stays a press, until the pointer is 32 dp from where it went down (about 2 degrees; 64 dp in the first
  0.2 s); then the list scrolls from there without a jump. The thumbstick scrolls what is pointed at. On a PC's
  touchscreen: 12 and 24 dp. The slider and the scroll bars follow at once.
- `src/app/launcher.h`: the window and the drive's process. The screens are drawn at twice the window's size a side and
  halved, for smooth edges, and only when something changed.
- On the Quest: `LauncherActivity` (the panel, in the process `:launcher`) and `OpenAcActivity` (the drive). Back to the
  panel goes through the headset's home, which opens the panel it is handed (android/README.md).
