# The launcher

Where a session is chosen: the car, the track and the mode, then Drive. On a PC a window; on the Quest a panel in the
headset's home, which the app's icon opens. The look is Showroom's night theme (docs/DESIGN.md).

## Screens

- **Car**: the chosen car's name, power, its weight, class and what it has of ABS and traction control ("1340 kg ·
  Street · ABS · TC": its electronics.ini's `PRESENT`, what Factory gives it), its picture and skins; beside it every
  car of the install, found by name, class and brand. The assists are the player's, not the car's: the header's
  Assists. The track's name and figure are a size under the other screens'; on the Quest its picture takes what its
  name and layouts leave.
- **Track**: the chosen track's name, length and picture with its outline over it, and under it a Layout stepper (its
  arrows go round the track's layouts, the layout's name and "2 of 7" between them); beside it every track, found by
  name and country. A layout with no place to start at in its models (no pit box, grid spot nor hot lap start: a drive
  there starts at the track's origin, as on SRP's main layout) is left out, and the chosen one moved off it, once the
  track's models are read for their places (on a thread, as the track is chosen: SRP's seven in 2 s, 0.1 s read before);
  a track with no such place in any layout keeps them all.
- **Mode**: on the left, the mode as three cards (Hot lap "Alone, on the clock", Race "AI grid, laps", Free roam "Open
  roads, traffic"), the chosen one with the accent's edge; the weather; the time of day. Each setting is a row: its
  icon, its name, a ruler (a hairline with ticks and a needle, `<ruler>`, ui/launcher_elements.h) or words, and its
  figure at the right. The mode's own settings on the right.
  - Weather, **Vanilla | Enhanced** (Enhanced first for a new player; docs/LIGHTING.md "The Enhanced weather"):
    - Enhanced: **Rain**, 0 to 100% of a downpour (0.7: 71% is 0.5, heavy rain); **Clouds**, 0 to 100% of the sky,
      held at 100 and dimmed while it rains, its own again when the rain is 0; **Fog**, how far one sees, 12 km down
      to 0.5 on a ruler even in its logarithm, taking the game's Clear (8 km), Light Fog (2.7) and Heavy Fog (0.9)
      near theirs; one decimal under 10 km; **Wind**, near the ground, 0 to 60 km/h (14.4 for a new player: the clouds'
      drift before it could be set; docs/PHYSICS.md "Wind"). **Storm** (0 to 100%: how often lightning strikes and how near; docs/RAIN.md "Storms") under Rain while it rains, in the clouds' place (they are held overcast then).
      On the headset's panel the rows are 39 dp high (44 before Wind) so the four and the clock's two fit.
    - Vanilla: the game's weathers by name, a row for each sky (fog, clear, clouds: `launcher::weather_kind`).
  - Time of day: **Time**, a strip of the 24 hours, solid while the sun is up and dotted at night (the drive's own sun,
    `light::daylight`: on the game's paths it rises about 7:18 and sets about 18:42 at every track), a sun or a moon
    beside it, the hour as HH:MM, in quarters of an hour; **Multiplier**, the clock's pace: Still, 1×, 10×, 60×, 600×.
  - The session's bar's mode line follows them: "Rain 71%, 22:30, 60×", "Clouds 35%, fog 2.7 km, 16:45" (the fog
    where it is under 3 km), or the game's weather's name.
  - Hot lap: where the car starts: the hot lap's start (a run-up to the line), the first pit box or the first grid place,
    shown on the layout's line. A track without one of the places does not offer it.
  - Race ([RACE.md](RACE.md)): what fills the grid (the same car, the same class, or cars chosen one by one), the laps (by
    fives from 20), the opponents, the player's place and the other drivers' strength (70 to 100%: RACE.md "Strength"); then the grid itself, each place with its car and livery. A place
    pressed is where the player starts; with Choose cars it opens the list of cars for it.
  - Free roam ([TRAFFIC.md](TRAFFIC.md)): no clock, and traffic on the layout's lanes: its density (Off, Light, Normal,
    Heavy: a car to each 240, 120 or 60 m of lane, as many as that makes: no cap) and what it is drawn as: Default
    (four everyday cars on the disk, `traffic::default_cars`; without any, four of the player's own Street cars, by name;
    without those, the car driven) or Choose cars, a list of the cars on the disk to mark any number in, those marked
    first (Steam's catalog's not downloaded are not offered: a drive can't draw them). The cars shown are the ones the
    drive is given, always (`launcher::traffic_cars_of`); with the density Off they are grayed and can't be chosen, and whose lanes isn't shown. Under them whose lanes they are and how much road they hold, from the package, then where
    the car starts, where the track has more than one place (on the headset one line, an arrow either side of the place, so
    the cars have the room). With the racing line alone (and traffic not Off), a warning is
    there instead, "Missing traffic data"; its Details, over the screen, say what that does to the traffic and open Add a mod
    (not in a lobby). Content that arrives has the lanes read again, so a traffic mod installed clears it. A layout without lanes has no traffic to set: the panel is
    the hot lap's places to start, and under them "No traffic data found for this track -- install a traffic mod to
    enable it." (Add a mod: docs/MODS.md "Traffic").
    The drive is `--free-roam` with `--traffic`, `--traffic-density` and `--traffic-cars`: on the PC the HUD's
    free roam (speed and gear, the pedals, the map of the area round the car, no lap or times),
    on the Quest no HUD; no best lap kept, and the pause screen's untimed drive.
- **The session's bar**, always below: the three choices so far, each opening its screen, and Drive.
- **First start on the headset**: the open-ac folder first (Content folder, below), always. Then Assetto Corsa's base
  files: when the app has them already, or the folder has them in `base/` (android/README.md "The game's files by
  hand"), nothing more is asked; else Sign in with Steam, with "Transfer files from a PC" under it for those who'd
  rather not, whether or not the folder has cars and tracks. While the files are missing and no account is signed in,
  each start asks again. They arrive from a PC while the code is up: the launcher goes on by itself.
- **Content folder**: on a PC where Assetto Corsa is installed, found by itself in Steam's libraries and asked for when
  it is not. On the Quest the open-ac folder in the headset's storage, chosen once in the system's folder picker
  (android/README.md "The open-ac folder"); a folder with cars and tracks in it is used as soon as it is chosen.
- **Add your cars and tracks** (the Quest's): the open-ac folder chosen, with no cars or tracks in it yet. It is kept,
  and the screen says how to fill it: from open-ac on a PC, or by hand into its `cars/` and `tracks/`. Look again reads
  it again.
- **One more step on your PC** (the Quest's): cars and tracks there, but not Assetto Corsa's base files, the game's own
  files a drive needs beside them (`base_files()` in openac/base/game_folder.h; to the player one set, never which of
  them is missing). open-ac Manager on a PC sends them (HEADSET_TRANSFER.md "open-ac Manager"); the launcher looks for them every 3 seconds and moves on to the car's
  screen when they are there. Look again reads the open-ac folder again, for files put in its `base/` by hand. Until
  then Drive is **Finish on your PC**, which opens this screen.
- **Headset** (a PC's): the Quest on the USB cable, its room, and its cars and tracks beside this PC's, to send
  ([HEADSET_TRANSFER.md](HEADSET_TRANSFER.md)). Its item in the header, on every screen, says how the headset is: none,
  file access off, needs base files, its free room, or sending. Sending goes on while the player drives. The same
  screen alone is `open-ac-manager` (HEADSET_TRANSFER.md "open-ac Manager").
- **Sign in with Steam** (the Quest's, after the open-ac folder): its code to scan with the Steam app; the
  catalog's cars and tracks join the lists, downloaded when pressed ([STEAM.md](STEAM.md) "In the launcher").
- **Assists** (in the header, beside Settings, on the car, track and mode screens): a sheet under it of the player's
  Transmission (Auto | Manual), ABS and Traction control (Off | Factory | On), for every car (DRIVING.md); the same as
  Settings' Assists tab. A PC keeps them in `settings.json` (an older session's transmission read once), the Quest in
  `args.txt` as the drive's `--transmission`, `--abs` and `--tc`.
- **The header crowded** (the headset's state, an update, Jobs, a lobby and the links at once): it measures itself, and
  past its width leaves out its least needed words a step at a time: first the job's name (its bar under Jobs), then
  the headset's state (its bar under its name), the lobby's label, faces and count, with narrower gaps; last the name
  beside the mark. It starts from none again once it holds other items.
- **Settings** (in the header: the Quest's beside Jobs, a PC's beside Content folder): tabs in the pause screen's
  language ([PAUSE.md](PAUSE.md) "Settings"), its rows and choices in a card. View, Assists, Picture and (the Quest's) Wheel are
  the pause screen's own settings, each kept at once for the next drive: a PC's in `settings.json`, the Quest's in
  `args.txt`, only their own lines changed (`with_player_settings`; the debug panel's finer settings kept). General:
  the Steam account, the open-ac folder and the room used (the Quest's), CSP's configs and the track extras
  ([CSP_CONFIGS.md](CSP_CONFIGS.md) "In the launcher"), About. Tracks are packed from their own screens only
  ([STREAMING.md](STREAMING.md) "Packing on the headset").
- **Add a mod** (in the header; the Quest's beside Settings): a mod's archive picked in the system's file dialog, which
  opens in the Downloads folder, and queued in Jobs as an install into the content folder ([MODS.md](MODS.md)). Jobs
  opens; nothing else is shown when it is done.
- **Jobs** (the header's item, a sheet over the screen): everything that works in the background, a row each: its icon
  (a box for a pack, an arrow for a download or an install), its name and kind (Pack, Mod, Car, Steam download, CSP configs,
  Track extras (CSP)), a bar while it goes, and a line: how far ("Packing pictures: 61 of 161", "1.2 of 3.4 GB"),
  "Pending", "Failed: why" in the caution's color, or "Done: 2.1 GB" (the pack's size) in the accent's (an
  install's: what it placed by name and what it left in the archive: "Done: LA Canyons, 2 skins for Alfa Romeo Giulia ·
  Left in the archive: Install Guide.pdf +1"). Going and waiting ones have Cancel; failed ones Retry and Dismiss; done
  ones Dismiss. Every job that ended stays, done or failed, until it is dismissed or Clear finished takes them all.
  Over them: "2 going, 1 waiting · 15 GB free"; the list scrolls when they are more than it holds. The header's item,
  "Jobs" underlined as Add a mod and Settings are, and beside it what goes ("Packing LA Canyons", its bar under those
  words), else how many wait, failed or are done.
  - Heavy jobs, mods installed, tracks packed, cars' LODs and the headset's shaders built (below), go one at a time in
    one queue (`launcher::JobQueue`, on a thread of its own); downloads (Steam's, CSP's) go beside them. While a mod or a pack waits or goes, Drive is grayed, its hint
    "Waiting for Jobs: packing LA Canyons" (pressed, it opens Jobs). Downloads do not hold Drive this way (a car or
    track the drive needs does, through Drive's hint), and neither do LODs and shaders: Drive pressed before the
    drive's are there, the starting screen says "Building LODs for Honda CR-V" or "Building shaders" with its bar and
    Cancel, and the drive starts when they are done.
- **Packing** (the headset's: [STREAMING.md](STREAMING.md) "Packing on the headset"): a track that wants its pack has,
  on its screen, an amber band, "Packing required", with Pack (queued at once) and Why?, its picture lower to make room;
  its card a "Packing required" mark, and a bar while it packs; the list a To pack only box. While it packs the band says how
  far; if it failed, why, with Retry. Drive is grayed, its hint "Pack it first" with Pack now. Why? opens the pack's
  explanation: "Pack LA Canyons?", Smoother and Lighter far away (distant scenery in two simpler levels of detail; a
  pack is not smaller than the models now that it holds them), what is deleted, then "Estimated pack size: **2.5 GB** (models now 1.3 GB)" and "Estimated time
  to pack: **7 min**" (on a Quest 3: `PackNeed::quest_seconds`, from timings there); only when the room is short, in
  `danger` red, "**5.0 GB** free space needed during build" and Pack greyed; Pack queues it and opens Jobs, Not now closes it. A packed track says "Packed for the headset · 2.1 GB" under its picture, and "packed" on
  its card.
- **Drive's hint**: over Drive while the pointer is on it and it waits (the headset's pointer hovers too; on a
  touchscreen, which does not, pressing grayed Drive shows it), why: a download, Steam's or CSP's (the optional ones
  skippable), a heavy job in Jobs, or a track to pack first. For Jobs: "Waiting for Jobs", the job going ("Packing
  Black Cat County") with its bar and percentage, "+2 more" when more wait, and Open Jobs; for a pack: "Pack it
  first", why, and Pack now.
- **Reading your cars and tracks**: while the library is read, on a thread of its own (on the Quest each folder listed
  is a call to Android's documents provider, 40 to 120 ms; the cars and tracks are read eight at a time).

The choice is kept in `session.json` in the player's folder (openac/base/user_data.h) between runs. A drive is given
the weather as `--weather-look vanilla` (with `--weather <name>`) or `--weather-look enhanced --cloud-cover <0..1>
--fog-km <km>` (and `--rain <intensity>` while it rains: the cover then 1), and `--time`, `--time-speed`; on the Quest
the same in `args.txt`, where the debug panel's Weather (Vanilla | Enhanced) comes back to the launcher as its own.

## Online

Driving together ([MULTIPLAYER.md](MULTIPLAYER.md)), from the launcher's header: **Solo | ONLINE Host · Join**. Solo is
the launcher as it was; Host and Join keep the Car, Track and Mode screens and add the lobby's.

- **Host**: the Lobby screen. Before it opens: six empty code slots, the host alone among the players with the open
  seats under, and the lobby's panel: **Name** (the host's name and "'s lobby" until changed, 20 characters at most),
  **Visibility** (Private, held: the arrows grayed, public lobbies to come), **Seats** (2 to 8, never fewer than are in),
  **Wait for ready** (Off or On). **Open lobby** opens it with the session's track, layout, mode and conditions; then
  the code, large, with Copy, and the players as they join. **Start** once someone has joined ("Waiting for players"
  under it until then; then "2 of 3 ready"), with Wait for ready only once every guest is ready; **Close lobby** in the
  panel. While it is open the host's Track, Mode and lobby changes reach the service as they are made
  (`LobbyStage::set_settings`), and Hot lap is not offered (online: Free roam and Race).
- **Join**: six slots and a keypad (the headset's; a keyboard types, Ctrl+V and Paste paste); **Join** once six are
  in, its failure under the slots in red ("No lobby with that code"). Joined: the Lobby screen with the host's code,
  name, players and settings, locked; the guest's Track and Mode are the host's, locked (a padlock beside their
  labels, the Track screen the host's pick and the players), its Car its own. The button: **Ready** (then **Not
  ready**, "Waiting for MARLO" under it), or "You don't have this track". **Leave lobby** in the panel.
- **Each player's row**: its car (red with a slashed circle and "stand-in" when we lack it: ours is drawn in its
  place), and where it is: Ready (a dot), Not ready (a ring), Driving, Installing (a meter), No track. Each launcher
  says its own to the service (`net::PlayerStatus`, the service's member status: where, ready, its car, whether it has
  the track), at once when it changes; a guest's call every 3 s keeps it in the lobby while the host's drive doesn't
  list it.
- Away from the Lobby screen the header shows the lobby: its code, the players' initials, how many are in, and
  **Close lobby** or **Leave lobby**. Solo, Host and Join stay put while in a lobby.
- Started: each player's drive, the lobby handed over to it (`LobbyStage::hand_over`): the host's with `--host
  --lobby-id <id> <code> --players <seats>`, a guest's with `--join <code>`, both with `--name`; on the Quest the same
  lines in `args.txt`. The guest's session is the host's and is not kept in `session.json` (its own comes back on
  leaving, its car as last chosen). The traffic is the host's (its density and chosen cars; shared as MULTIPLAYER.md
  "Traffic" says).
- **Back to the lobby**: a drive started from the lobby goes back to it when it ends (the host's End drive for
  everyone, a guest's Back to lobby, the window closed): the host's lobby taken back by its launcher, open again with
  everyone still in it (`LobbyStageOptions::lobby_id`), a guest's joined again in its seat (not ready again). The
  host's drive ending ends everyone's: their drives see the host gone and leave for the lobby too. The Quest's
  launcher isn't there while the headset drives: the lobby it handed over is kept in `lobby-return.json`, and the
  launcher goes back to it when it starts (`LauncherLobby::come_back`).
- **Join drive**: a guest in a lobby whose free roam goes on without it (back from it, or joined while the others
  drive) sees the drivers as Driving and **Join drive**, which starts its drive into theirs; a race's says "Race on".
- Our name: `--name`, else the computer's user's, else (on the headset) the Steam account's.
- A guest on another open-ac than the host's leaves at once. A newer host's lobby offers the update; an older one's
  can't be joined ([UPDATES.md](UPDATES.md) "Lobbies").
- Guests look at the lobby every 3 s (the service tells them of joins and the start at once, of settings not); the
  host every 10 s. The calls are on threads of their own: the launcher's frames never wait (`src/app/launcher_lobby.h`).

Pictures: `--screen lobby | join | car | track | mode --lobby-state <state>`, a lobby made up: the host's `host`
(before it opens), `opening`, `open` (four in: ready, installing, no track and a stand-in), `open-alone`, `waiting`
(Wait for ready, not everyone ready), `back` (back from a drive); a guest's `typing` (five characters), `joining`,
`failed`, `joined`, `ready` (Ready pressed), `playing` (the others driving: Join drive), `newer`, `older` (a host on another version).

## Updates

The Quest's app and open-ac Manager update themselves ([UPDATES.md](UPDATES.md)). The header shows the update only
while there is something to do: Update 0.2.0, Updating (over a bar), Install 0.2.0 or Restart to update, and New in
0.2.0 after it went in. The item opens the Update sheet. In Settings' General tab, the About row says how the last look went (Up to date,
Couldn't check: offline, 0.2.0 is out) with Check now or Update. The Updates row steps through Previews, Releases and
Off. Pictures: `--update-state <state> [--sheet update]`.

A race from the lobby (docs/MULTIPLAYER.md "Races"): the host's drive waits for those in the lobby (at most 45 s, then
races with those who came), the players on the grid's first places by their numbers (the host first), the AI cars
behind. Its results then have no Retry, and Continue goes on to the lobby ("Continue to the lobby").

What we lack and Steam's catalog has (not downloaded yet; with Steam signed in) is got from the lobby: another
player's car is a stand-in with a Download link in their row ("Download · 900 MB", then "Downloading 40%"); the host's
track is a guest's main button, Get track (its size under it), then Installing with its share, which our row and the
others' show as Installing with a meter. A car or track not in the catalog (a mod) stays lacked: a stand-in, No track.

Still to come: the race's grid shown in the lobby (where the players start: Front, Back, Mixed), public lobbies.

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

### Building LODs

A headset needs cheaper models than some mods bring. "Building LODs for X" is one job a car, which makes what it lacks
(`src/app/car_lod_files.h`) and keeps it in the car's folder:

- **The player's own model**, where it has over 350,000 triangles: simplified as seen from the driver's eyes
  (`simplify_for_eye`) until it fits, nothing moved by more than 1 mrad; its faces turned from the driver are kept, for
  its shadow and the views from outside. Assetto Corsa's own cars have 71K to 337K and stay as they are. A CR-V mod of
  713K comes to 349K in a second on the PC. `<model>_openac_lod_main.kn5`, its pictures the model's own. A drive reads it with
  `--light-car on` (the Quest's default; a PC draws the whole model), and the whole model where there is none.
- **The lower levels** of a car with a single model, for when others drive it ([RACE.md](RACE.md)). A drive still makes
  those it lacks itself.

When: once a mod with cars in it is installed, and when a car without them is chosen for the first time, or is on the grid
of the race about to be driven. The chosen car's goes before the other jobs that wait. Drive pressed sooner waits for the
session's own cars alone: the others' are given up, and built when they are wanted again. If it fails, the drive goes
with the whole model. On the Quest only; on a PC with `--light-car on`. By hand: `open-ac --build-lods <car folder>`.
Picture: `--jobs-state lods [--sheet jobs]`.

### Building shaders

The Quest's GPU driver takes about 13 seconds to build the shaders a drive draws the eyes with, and keeps nothing between
runs. The launcher builds them while the player chooses (`src/app/shader_builder.h`: a thread and a GPU device of their own), as one of its Jobs.
Drive pressed sooner: the starting screen says Building shaders until they are done, with Cancel.

- They go into `shaders.cache` in the app's own storage, which the drive's device reads its pipelines from (the engine's
  `GpuOptions::pipeline_cache`; `--shader-cache <file> | off`). `shaders.cache.built` says what it was built for: the shaders of this
  build, the samples a pixel, the Tonemapping and the system's build (whose GPU driver may be another). The same: nothing is built.
- Three sets: Enhanced by day, by dusk and night, and Vanilla. A drive makes what it lacks itself, as before, and keeps it there too.
- On a PC the drivers keep their own.
- Pictures: `--panel --shaders-share <percent>` (the job made up) with `--screen car` or `starting`.

## Without it

- A drive named on the command line starts straight away: `open-ac --track <folder> --car <folder> ...`.
- On the Quest, `tools/quest.sh run [arguments]` starts the drive's activity itself. `tools/quest.sh launcher` opens
  the launcher.
- `open-ac [arguments]` with nothing to open is the launcher, and gives the arguments to every drive it starts:
  `open-ac --xr` drives in a headset.
- A picture of a screen, for a check: `xvfb-run -a build-xr/open-ac --launcher --shot out.png --screen track`
  (`car`, `track`, `mode`, `folder`, `starting`, `reading`, `empty`, `game-files`, `headset`, `sign-in`, `settings`
  (`settings-picture`, `settings-wheel`, `settings-general`: a tab),
  `results`: a race's, as a
  drive left them in the player's folder; `--panel` as the Quest has it, Steam signed in and its header shown
  (`--steam-state none`: without Steam); `--no-base-files` as a headset without the
  base files has it; `--headset <state>`, a PC's headset on the cable made up (HEADSET_TRANSFER.md "In the code");
  `--steam-state <state>`, the headset's Steam made up with the catalog kept in the player's folder: `signed-out`,
  `signing-in`, `connecting`, `signed-in`, `expired`, `offline`, `not-owned`, `reading`, `downloading`; `--size 1280x800`; `--click x,y`
  clicks there first, to open a drop-down; several in turn; the Mode screen's prints what does not fit).
  `--wheel x,y,lines` turns the wheel there after the clicks. Jobs and packing made up: `--jobs-state packing|installing|mixed|done|many`, `--pack-state wants|short|packed|going|failed|fits` (short: too little room to pack)
  (the chosen track's; of the others every third wants its pack, every fifth is packed), `--sheet jobs|confirm|assists|traffic`.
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
- The headset's panel is 1024 x 640 dp, and the Quest draws the same text 2 to 5% wider than a PC (seen on the Mode
  screen's words). Its Mode screen is laid out to hold its text 8% wider and 16 dp to spare under its left side, the game's
  weathers a row to a sky (`LauncherView::cut_off`, the test `launcher_mode_fits`).
- `src/openac/launcher/job_queue.h`: the heavy jobs' queue. `src/app/launcher_jobs.h`: what each job does, and the
  library's tracks scanned for whether they want their pack (kept in `packs.json` in the player's folder, with the packs
  queued: a drive started on the Quest ends the launcher, and the pack it was building starts again the next time).
- `src/app/launcher.h`: the window and the drive's process. The screens are drawn at twice the window's size a side and
  halved, for smooth edges, and only when something changed.
- On the Quest: `LauncherActivity` (the panel, in the process `:launcher`) and `OpenAcActivity` (the drive). Back to the
  panel goes through the headset's home, which opens the panel it is handed (android/README.md).
