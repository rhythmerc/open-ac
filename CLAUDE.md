# open-ac: notes for Claude

- **What this is**: an open racing simulator for Assetto Corsa's cars and tracks (README.md), for Meta Quest and PCs.
  Read `docs/PLAN.md` and `docs/APPROACH.md` first.
- **Engine**: `engine/revisited-engine`, a submodule of our own repository (rhythmerc/revisited-engine). Change it there:
  commit and push in the engine's own checkout (`~/projects/revisited-engine`, its CLAUDE.md), then move the submodule
  here. Nothing specific to this game goes into the engine.
- **Content**: never commit Assetto Corsa's files or anyone's mods (cars, tracks, pictures, sounds, data packs), nor
  anything extracted from them. Tests build their own small files.
- **Behavior from facts** (`docs/APPROACH.md`): never use Assetto Corsa's or Custom Shaders Patch's program code in any
  form (disassembly, decompiler output, ports or translations, anyone's). Key meanings come from public documentation
  and open projects read for facts; behavior from measuring the game driving (the reference harness). Record facts in
  `docs/`, implement from them.
- **Never read**: thesupersupersigma/rustyAC and rustyACVanilla, taskbar198/acdecomp, SimonTek27/ksengine,
  ColleyLi/projectd-core, Kn5Decrypt or any other tool that removes CSP's encryption, and any source that says it
  matches the game "exactly", "bit for bit", or was checked against its executable. Stop reading as soon as a
  source turns out to be one of these.
- **Read for facts, never copy code**: Content Manager (gro-ove/actools, MS-PL), AssettoServer and librecorsa
  (AGPL-3.0), the CSP wiki (no license). CSP's Lua SDK and shaders are MIT: usable with notices. CSP's Traffic Planner
  (`extension/lua/tools/csp-traffic-tool`) is CC0: read freely (docs/formats/traffic.md).
- **Build** (in the `gt4r` distrobox): `cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo -G Ninja && cmake --build build -j 12`.
- **Test**: `build/openac_tests` before every commit.
- **Windows** (cross, in the `melee-xr` distrobox): `cmake -S . -B build-mingw -G Ninja
  -DCMAKE_TOOLCHAIN_FILE=engine/revisited-engine/cmake/mingw-w64.cmake -DCMAKE_BUILD_TYPE=Release -DGT3R_FETCH_SDL=ON
  -DCMAKE_EXE_LINKER_FLAGS='-static -static-libgcc -static-libstdc++'`, then `cmake --build build-mingw`. Its tests and
  pictures run under a Proton's `files/bin/wine` (`xvfb-run` in `melee-xr` for pictures; paths as `Z:/...`).
- **VR** (in the `melee-xr` distrobox, `~/projects/xr-toolchain/env.sh`): configure with `-DGT3R_XR=ON` (a local
  SDL: `-DFETCHCONTENT_SOURCE_DIR_SDL3=<path>`); with Monado's headless headset running
  (`XRT_COMPOSITOR_NULL=1 SIMULATED_ENABLE=1 monado-service`), `SDL_VIDEO_DRIVER=offscreen build-xr/open-ac <car folder>
  --xr --frames 120 --shot eyes.png --shot-frame 30` (src/app/headset.h).
  The loading screen (docs/DRIVING.md) held to look at: `--loading-hold <s>`.
- **Quest app** (android/README.md): in the `melee-xr` distrobox, `android/fetch-sdl.sh`, then
  `cd android && ./gradlew assembleDebug`; `tools/quest.sh install | push | run | log` over adb. On the desktop VR
  build the same drive runs with `--track <track> --car <car> --xr`.
- **Shaders**: GLSL in `src/openac/render/shaders`, compiled into committed headers by its `compile_shaders.py`.
- **Launcher** (docs/LAUNCHER.md): `open-ac` alone; `--track`/`--car` (and `tools/quest.sh run`) skip it. A picture:
  `xvfb-run -a build-xr/open-ac --launcher --shot out.png --screen car|track|mode|folder|starting|reading|empty|game-files|results [--panel] [--no-base-files]`.
  The Quest's launcher builds the drive's shaders ahead (docs/LAUNCHER.md "Building shaders"): `--shader-cache <file>|off`, pictures `--shaders-share <percent>`.
  "Building LODs for X" (docs/LAUNCHER.md "Building LODs"): a mod car over 350K triangles gets a lighter main model (`--light-car on|off`, `--build-lods <car folder>`), one without lower levels those.
- **Headset transfer** (docs/HEADSET_TRANSFER.md): the PC launcher's Headset screen sends over MTP (KDE's kmtpd so
  far); its states as pictures: `--screen headset --headset <state>`; `open-ac --headset-files` tries the real one.
  `open-ac-manager` is that screen alone (and Content folder), for players without a PC drive (`src/manager`; its
  pictures: `open-ac-manager --shot out.png --headset <state>`).
- **Releases** (docs/RELEASE.md): open-ac Manager, its assets built in (`-DOPENAC_EMBED_ASSETS=ON`):
  `tools/release.sh linux` (an AppImage) and `tools/release.sh windows` (a zip with the exe), both in `melee-xr`,
  into `dist/`. The logo: `design/logo`.
- **Updates** (docs/UPDATES.md): the launcher updates the Quest's app and open-ac Manager from GitHub releases (a
  release's build only: `OPENAC_UPDATES`; `OPENAC_UPDATE_URL` another list); a tag `v<x.y.z>[-label]` publishes one
  (`.github/workflows/release.yml`); `open-ac --update-check [quest] [--have <v>] [--download]` looks as the launcher
  does; pictures: `--update-state <state> [--sheet update]`.
- **Stick steering** (docs/PAD_STEERING.md): Advanced Gamepad Assist's method (MIT, credited); `--pad-steering
  name=number,...`, the headset's debug panel Wheel › Stick steering; the player's strength: Assists' Stick Steering Assist
  (`--stick-assist <0..100>`, 50).
- **Races** (docs/RACE.md): `--race <laps>` and an `--opponent <car folder>[/skins/<skin>]` a car; they race from the lights to the flag, counted by `src/openac/race` (`--race-seed <n>`: the same drivers again; `--strength <percent>`: theirs). A build with the debug panel records each race (`--record-races off|<folder>`), and
  `tools/race-report.py <file> | --quest` goes through one. The others' detail levels nearer in a full grid: `--full-grid <0.1..1>` (docs/RACE.md "Full grids"). The AI driver without a
  window: `open-ac --drive-check 2 --track <folder> --cars all` (in `gt4r`; `--together`: a full grid races the laps, and its result).
- **Streaming** (docs/STREAMING.md): `open-ac --track-cost <track | install> [--max-picture n]` what tracks cost held
  whole (from their headers); `open-ac --import-track <track folder>` builds its pack in the cache; a drive with
  `--from-pack` reads it held whole, `--stream` streams it (`--cam x,y,z --look x,y,z --cam-to x,y,z --cam-speed m/s`:
  a camera flown over it, the stream's numbers printed each 2 s).
- **Draw distances** (docs/STREAMING.md "Our own draw distances"): a headset draws a track read whole by each piece's nearest point, a window by AC's
  rule: `--draw-distance nearest|ac`.
- **Traffic** (docs/TRAFFIC.md): `--traffic [<cars>] [--traffic-lanes <file.aip>] [--traffic-density light|normal|heavy] [--traffic-seed <n>]` in a drive, `--free-roam` the launcher's mode; lanes from `<content>/traffic/<track>[/<layout>]` (installed by Add a mod), else the track's own `ai/` or `data/`: a traffic
  server's `fast_lane.aip` or loose `fast_lane*.ai`, CSP's Traffic Planner's `traffic.json`, last the racing line
  (docs/TRAFFIC.md "Where the lanes come from", docs/formats/traffic.md); `open-ac --traffic-check --track <folder> [--layout <name>] [--lanes <file.aip>]` checks one.
- **Lighting** (docs/LIGHTING.md): vanilla AC's picture is the floor (`tools/baseline.py check` before each commit of
  lighting work, in `melee-xr`); `--time` any hour, `--time-speed`; night, moon and stars are ours (`src/openac/light`); enhancements
  behind switches: `--preset vanilla|enhanced` (enhanced the default), `--csp-configs on|off` (docs/formats/csp.md), `--headlamps on|high|off` (the pad's Y steps them in a drive), `--car-lamp-glints on|off` (lamps glinting in the cars' paint, glass
  and chrome: "Lamps on cars"), `--cabin-bounce on|off` (sunlight thrown back into cabins: "Cabins"), `--exposure on|off`, `--hard-sun on|off` ("Exposure"; off in both presets), `--tonemapping filmic|neutral` (the player's, "Exposure"), `--sun-glare`, `--sun-haze`, `--sky-shade`, `--simulated-sky`, `--cloud-shade on|off` ("The day's sun"), `--linear-ambient <0..1>`, `--moonlight <x>`, `--night-sky <x>` ("Levels by hand"), `--moon-shadows on|off`, `--light-shadows on|off` (the cars' shadows from simpler meshes, docs/PLAN.md "What casts"), `--lights-low on|off` (`--lights-scale`: their detail; `--low-forms lean|whole`: their shaders, lean the ground's look-up on the ground alone); a place to
  start: `--place x,y,z,degrees`.
- **Rain** (docs/RAIN.md): `--rain on|off|<intensity>[,<wetness>,<water>]` (the weather's, none, or forced now), from the
  clouds' `--cloud-rain` (only with the procedural clouds: `--clouds procedural`); `--wet`, `--puddles`, `--ripples`,
  `--rain-drops`, `--rain-lamps`, `--splashes`, `--splash-reach <m>`, `--spray`, `--wet-grip`, `--rain-sound`,
  `--rain-sound-spatial`, `--drawn-shelter`, `--wet-lamps <side>`, `--dark-shadows on|off`, `--car-wet on|off` (the cars wet: "Wet cars");
  `--storm <0..1>` lightning and thunder (Enhanced; `open-ac --thunder-clips <folder>` writes thunder to hear).
- **Reference harness** (docs/REFERENCE.md): `tools/ac-reference.py all --car <car> --test <test>` drives the vanilla
  copy through a virtual pad on the test ground, logs its telemetry, replays the inputs in open-ac (`--reference`) and
  compares (`~/.cache/open-ac-reference/<car>/<test>/compare.png`). Steam must run; one AC at a time.
- **AC with CSP** (the reference for the modded look): `tools/ac-sweep.py --csp [--content <folder>] --out <dir> --track <t>`
  runs AC with the player's Custom Shaders Patch in its own copy (`~/.cache/open-ac-csp`), then open-ac, side by side;
  `--content`: mods unpacked outside the install (`open-ac --install-mod <archive> --folder <dir>`). Steam must run.
  Both in linear light: CSP through a post-processing filter that adds nothing (`--pp-neutral`; CSP's linear light needs
  post-processing on), open-ac `--lighting linear`; `--csp-display` the old way. `--csp-set file.ini:SECTION.KEY=value`:
  a CSP setting in the copy. Ours under the Enhanced weather, whose sun is placed as CSP's (docs/LIGHTING.md "The sun's
  place"); a Lua app in the copy writes CSP's sun, time and track place to `csp_sun.txt`.
- **CSP configs** (docs/CSP_CONFIGS.md): Custom Shaders Patch's configs project fetched at run time, never committed:
  `open-ac --csp-fetch check | update | track <id> [--folder <dir>]`; the launcher's states as pictures: `--csp-state <state>`.
- **Steam** (docs/STEAM.md): `open-ac --steam login` (a QR code for the Steam phone app), then `list`, `files <path>`,
  `fetch <path> --out <folder> --compare <install>`: Assetto Corsa's files from the player's own account.
- **Mods** (docs/MODS.md): `open-ac --install-mod <archive> [--folder <dir>] [--list]` (zip, 7z, RAR via libarchive);
  the launcher's Add a mod; its screen as a picture: `--screen mod --mod-state working|done|failed`.
- **Multiplayer** (docs/MULTIPLAYER.md): each player's car theirs, every guest linked to the host, which leads and passes cars on.
  Links and the session clock: the engine's `net::Node`; `open-ac --net-check host [--port n]` and `--net-check connect
  <address>` (`--loss`, `--latency`, `--jitter`) link two processes or machines. A drive together: `--host [--players n]`
  on one (a lobby code printed), `--join <code>` on the others (`--lobby-wait`: in the lobby first, as the launcher will be, `--start-with <n>`;
  `--relay`: through the service's relay only; `--no-lobby` /
  `--connect <address>`: without the service; `src/openac/net`: lobby client, the cars' states, prediction, contact). Lobbies through the lobby service
  (`~/projects/lobby-service`, rhythmerc/lobby-service; XeleeNet's server, open-ac its `game=open-ac`).
- **Changes in a drive, by the clock** (for checks): `--change-at 5:vanilla,12:enhanced` (also `filmic`, `neutral`, `rain`, `dry`), as the pause menu makes them.
- **Pause and results** (docs/PAUSE.md): `open-ac --pause-shot out.png --screen <state> [--panel]` without a drive; `--pause <screen>` with
  `--shot` over one (`--shot-panel` for the headset's panel).
- **Run for a check**: on the GPU, so in the `melee-xr` distrobox: `env -u WAYLAND_DISPLAY SDL_VIDEO_DRIVER=x11 xvfb-run -a build-xr/open-ac
  <car folder> --shot out.png --shot-frame 30`, then look at the picture. `gt4r` has no GPU driver: it compiles and runs the unit tests.
- The repository is public.
