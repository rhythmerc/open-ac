// open-ac: the launcher, the drive, and tools for looking at Assetto Corsa's files.
//
//   open-ac [--content <assettocorsa folder>]            the launcher (launcher.h): a car, a track and the session
//                                                        chosen, then driven; its other arguments go to every drive
//                                                        (open-ac --xr: they drive in a headset). Also --launcher
//   open-ac --launcher --shot <out.png> [--screen car | track | mode | folder | starting | reading | empty | game-files
//            | headset | sign-in | settings] [--size 1280x800] [--panel] [--no-base-files] [--headset <state>]
//            [--steam-state <state>] [--click x,y]... [--hover x,y]
//                                                        a picture of it, its window not shown (--panel: as on the Quest;
//                                                        --no-base-files: the headset's without Assetto Corsa's base files;
//                                                        --headset: a made-up headset on the cable; --steam-state: the
//                                                        headset's Steam made up, launcher.h). open-ac --launcher --panel:
//                                                        the headset's launcher, Steam included, in a window
//   open-ac --drive-check <laps> --track <folder> [--layout <name>] [--cars <name>,<name>... | all] [--trace [<s>]]
//            [--together] [--seed <n>] [--strength <percent>] [--wind <km/h>[,<degrees>]]
//            [--rain <intensity>,<wetness>,<water>]  (the road as wet as that all along)
//            [--rain-stop <seconds>]                     a check: the forced rain lifted that far into the drive (as
//                                                        the pause's Rain set to none), to see the glass clear
//                                                        the layout (else each) lapped by the driver of docs/RACE.md in
//                                                        each car, without a window: their times and what went wrong
//   open-ac --reference <ac.csv> --track <folder> --layout <name> --car <folder> [--out <ours.csv>] [--from <t>] [--to <t>]
//                                                        a drive logged in Assetto Corsa driven again on its inputs, its
//                                                        trace in the same columns (reference_cli.h; tools/ac-reference.py)
//   open-ac --traffic-check --track <folder> [--layout <name>] [--lanes <fast_lane.aip>] [--traffic-seconds <s>]
//                                                        the layout's traffic lanes (docs/TRAFFIC.md) read, and how they
//                                                        sit on its road (traffic_check.h); then the traffic run
//                                                        that long around a player driving them
//   open-ac --pause-shot <out.png> --screen <state> [--panel] [--size 1600x900]
//                                                        (--screen debug-drive|debug-display|debug-display-half|debug-light|debug-exposure|debug-wheel:
//                                                        the headset's debug panel, every option shown)
//                                                        a picture of the pause screen or the results (pause_shot.h)
//   open-ac --headset-files [--send-car <folder> | --send-track <folder> | --send-base <install folder>]
//                                                        what is on a Quest on the cable, and one item sent to it
//                                                        (headset_files.h)
//   open-ac --import-track <track folder> [--cell <m>] [--cell-levels on|off] [--pack <out.pack>] [--for-headset [--max-picture <texels>]]
//                                                        the track's pack (docs/STREAMING.md) built, and what is in it;
//                                                        --for-headset: its pictures as ASTC blocks (at most 2048) and
//                                                        not their files, into the cache's <track>.headset.pack
//   --from-pack | --pack <file.pack>                     (a drive) the track read from its pack (the app's cache's, or
//                                                        that file) instead of its models
//   --stream                                             (a drive) and streamed from it (docs/STREAMING.md), not held whole
//                                                        (a track with a pack, its folder's open-ac.pack or the cache's,
//                                                        is streamed without asking)
//   --models                                             (a drive) the track's models even when it has a pack
//   --traffic-density light|normal|heavy                 (a drive) a traffic car to each 240, 120 or 60 m of lane
//   --traffic-seed <n>                                   (a drive) the same traffic again (its drivers, skins, choices)
//   --free-roam                                          (a drive) no clock: the HUD's free roam, no best lap kept
//   --transmission manual                                (a drive) the gearbox shifted by the player (DRIVING.md)
//   --abs off|factory|on, --tc off|factory|on             (a drive, --reference) ABS, traction control: none, the car's own
//                                                        (the default), one for any car (PHYSICS.md "Electronics")
//   --traffic [<cars>] [--traffic-lanes <fast_lane.aip>] [--traffic-cars <name>,<name>...]
//                                                        (a drive) traffic on the layout's lanes, as many as its
//                                                        density wants (or at most <cars> at once), drawn as those cars
//                                                        (docs/TRAFFIC.md)
//   open-ac --steam login | list | fetch <path> --out <folder> [--compare <install>] | logout
//                                                        Assetto Corsa's files from Steam (steam_cli.h)
//   open-ac --csp-fetch check | update | track <id> [--folder <dir>]
//                                                        Custom Shaders Patch's configs, fetched (configs_cli.h)
//   open-ac --install-mod <archive> [--folder <dir>] [--list]
//                                                        a mod's archive (zip, 7z, RAR) installed (mods_cli.h)
//   open-ac --track-cost <track folder | install>        what tracks cost held whole, from their headers
//                                                        (track_cost_cli.h)
//   open-ac --net-check host | connect <address>         two machines linked as multiplayer links them: round trips,
//                                                        loss, the session clock (net_check_cli.h)
//   open-ac --update-check [quest | manager-linux | manager-windows] [--have <version>] [--channel <c>] [--download]
//                                                        the releases looked at as the launcher looks (OPENAC_UPDATE_URL
//                                                        another list), the offered one's file downloaded into a
//                                                        folder of its own (launcher_update.h)
//   open-ac <model.kn5 | car folder>                     the model, turning; drag to orbit, wheel to zoom
//   open-ac <car folder> --unpack <out folder>           the car's data.acd unpacked into a folder
//   open-ac <model.kn5 | car folder> --nodes             the model's node tree, printed
//   open-ac --bank <file.bank> [--bank-values rpms=6000,throttle=1]
//                                                        an FMOD bank's samples and events (and what they play then)
//   open-ac --sound-from <telemetry.csv> <car folder> <out.wav> [--from-wall <s>] [--seconds <s>]
//            [--listen-at x,y,z [--listen-right x,y,z]]  heard from there, outside, the car where the telemetry has it
//            [--levels engine=0,tyres=0,...] [--hold-parameters air_pressure=1,...] [--sound-trace <csv>]
//                                                        the car's sounds over a recorded drive (sound_from.h)
//   open-ac --sound-sweep <car folder> <out.wav> [--sweep-rpm <top> | --sound-hold <rpm>,<throttle>]
//                                                        the car's sounds over a scripted run (or held at an rpm and
//                                                        throttle), from the seat and beside
//   options: --shot <out.png> --shot-frame <n>           the picture of frame n written, then quit
//            --shot-motion <out.png | out.f32>           (a track) and its space warp motion vectors (scene_view.h)
//   --dynamic-resolution                                 (headset) the eyes drawn smaller while frames don't keep up, up to
//                                                        --eye-scale; --dynamic-check: another size every 8 frames
//   --no-dynamic-upscale                                 (headset, with it and --taa) the compositor stretches what is
//                                                        drawn smaller, where TAA enlarges it to the eyes' size (the default)
//   --least-resolution <percent>                         (headset) the least dynamic resolution goes to, percent of the
//                                                        size chosen, a side (50; the pause screen's Minimum Resolution)
//   --dynamic-hold <percent>                             (headset) dynamic resolution held at so many percent of the size
//                                                        chosen, a side (TAA's part of it), whatever the load (for comparisons)
//   --warp-edges                                         space warp's motion steady at edges in depth: the side moving
//                                                        slower keeps its place (headset; --shot-motion)
//   --warp-near-only                                     with --warp-edges, only things within 3 m keep theirs
//   --warp-margin <1..8>                                 how far past their outline, motion texels, at most (1)
//   --warp-reach <0..2>                                  texels past it for each texel a frame they and what is
//                                                        beside them move apart (0.4)
//   --warp-limit <texels>                                with --warp-edges, the farthest the scenery is moved past the
//                                                        car, motion texels a frame (12; 0: any)
//   open-ac --track <track folder> [--layout <name>] [--car <car folder>] [--place AC_PIT_3 | <metres> | x,y,z,degrees]
//            [--game <install folder>]                  (--game: the install whose sounds, fonts, weathers, surfaces
//                                                        and settings it reads; without, the car's);
//            [--glide <km/h>]                           (--place: a place the track names, metres along its AI line, or a
//                                                  point and a heading put on the ground under it;
//                                                  --glide: carried along that line at this speed;
//            [--follow <km/h>]                           --follow: driven along it by itself, at up to this speed)
//            [--cam x,y,z --look x,y,z]                  a track and a car (scene_view.h)
//            [--cam-to x,y,z [--cam-speed m/s]]          the camera flown on from --cam to there
//            [--sweep <views.txt> --shot <folder>]       a picture from each of the cameras listed (tools/ac-sweep.py)
//            [--throttle 0..1 --brake 0..1 --steer -1..1] inputs held (for checks)
//            [--pause session | view | picture | results]  with --shot: paused, on that screen (docs/PAUSE.md; in a
//                                                        headset also wheel, debug; in free roam weather, traffic)
//            [--point u,v]                               in a headset, with --pause: the pointer's beam to this point of
//                                                        the panel (0..1), without a controller
//            [--race <laps>] [--opponent <car folder>[/skins/<skin>]]...  a race: the other cars on the grid, from its
//                                                        front, the car's own place passed over (docs/RACE.md)
//            [--strength <percent>]                      the other drivers' strength (100; docs/RACE.md "Strength")
//            [--host [--players <n>]]                    multiplayer: host a free roam for n players in all (2; up to 8)
//                                                        through the lobby service, its code printed; the drive started
//                                                        once they have joined (docs/MULTIPLAYER.md)
//            [--join <code>]                             join that lobby, the same track and layout; [--name <name>] ours as
//                                                        the others see it (the machine's user's); [--lobby-url <url>]
//            [--lobby-wait [--start-with <n>]]           in the lobby before the drive, as the launcher will be: the host
//                                                        starts it once n are in (--players), a guest drives once it has
//                                                        (lobby_wait_cli.h)
//            [--host --lobby-id <id> <code>]             the host's drive takes over the launcher's lobby, started
//            [--relay]                                   a guest's: through the service's relay only (it is tried anyway
//                                                        when the host can't be reached directly)
//            [--host --no-lobby [--port <n>]]            without the service: on port 47630, for [--connect <address>[:<port>]]
//            [--other-cars <level>,<pixels>[,<detail>]]  their most detailed level drawn (0: the main model), largest
//                                                        pictures (0,2048; the Quest's 1,1024) and the levels' distances
//                                                        scaled (1; the Quest's 0.5)
//            [--full-grid <0.1..1>]                      those distances scaled besides with 23 other cars or more, less with
//                                                        fewer, not with 11 (1; the Quest's 0.5)
//            [--light-car on|off]                        the player's car from its lighter model, where one was made (docs/LAUNCHER.md
//                                                        "Building LODs"): on on the Quest, else off
//            [--build-lods <car folder>]                 makes what the car lacks, as the launcher's job does (after
//                                                        --other-cars, whose levels it makes), and ends
//            [--made-levels on|off|<mrad>]               a car without lower levels given three made from its model,
//                                                        nothing moved by more than that angle (on: 0.7)
//            [--other-drivers 0|1|2]                     the drivers in them: none, their plainer level (_B; the Quest's),
//                                                        the models (2)
//            [--heard <n>]                               the other cars heard at once, the nearest (4; 0 none)
//            [--laps <folder>]                           where the best laps are kept (else the player's folder)
//            [--pad-steering name=number,...]  the stick's steering assist (docs/PAD_STEERING.md: Advanced Gamepad
//                                                        Assist's settings; `strength=0..1` its one slider first)
//            [--stick-assist <0..100>]                   the player's Stick Steering Assist (50: the defaults)
//            [--steer-rate <a second>] [--head-yaw <degrees>]  the steering turned on steadily; the head to the right
//            [--report <seconds>] [--frame-rate <hz>]    drive that long without a window, printing the car's state
//                                                        (in frames of 1/hz s, as a screen or headset would)
//            [--sound-out <wav>]                         and with it, the car's sounds heard from the driver's eyes
//            [--sound-trace <csv>] [--levels engine=0,...]  and each event's gain each frame; the game's levels
//            [--feel-trace <csv>]                        and each wheel each step: its surface, travel and slips
//            [--cockpit]                                 start in the car (C: chase, in the car, free)
//            [--no-hud] [--hud-check]                    no HUD; the HUD check's package in place of the essentials
//                                                        (in a headset too; there --no-debug-hud leaves out the debug
//                                                        numbers, apart from it)
//            [--weather 3_clear]                         the light and sky of content/weather/<name>
//            [--weather-look vanilla | enhanced]         the weather by name with the game's cloud pictures, or made
//                                                        (docs/LIGHTING.md "The Enhanced weather"): its colours blended
//                                                        from 3_clear's and 7_heavy_clouds' by --cloud-cover, under the
//                                                        procedural clouds (overcast while --rain <intensity> falls)
//            [--fog-km <km>]                             the fog at this visibility (12 to 0.5), over the weather's
//            [--storm <0..1>]                            the Enhanced weather's thunderstorm while it rains: lightning
//                                                        (a flash, near ones a bolt) and its thunder 3 s a km later
//                                                        (docs/RAIN.md "Storms"); --thunder-clips <folder>: hear it;
//                                                        --storm-strike <m>,<degrees>,<s>[,<hold s>]: one there then
//                                                        (a check; held: its bolt kept lit that long, for timing)
//            [--wind <km/h>[,<degrees>]]                 the Enhanced weather's wind near the ground (14.4 towards 60
//                                                        degrees from +z to +x), gusting; the cars feel it, the clouds
//                                                        drift 2.5 times as fast aloft (docs/PHYSICS.md "Wind")
//            [--time 10:00 | --sun-angle -48]            the time of day (0:00 to 23:59), or race.ini's SUN_ANGLE
//            [--time-speed 60]                           the clock's pace, the day's seconds a second (0: still); keys [ and ]
//                                                        move the time half an hour, \ steps the pace
//            [--preset vanilla | enhanced]               the enhancements over AC's picture, all off or all on
//                                                        (docs/LIGHTING.md); after it, each one alone:
//            [--lighting display | linear]               lit as AC draws (display space), or in linear light
//            [--csp-configs on | off]                    a track's CSP config: its materials' glow by the time of day
//            [--headlamps on | high | off]               each car's headlamps light what is ahead of it (high: the
//                                                        player's high beams); in a drive, the pad's Y or L steps them
//            [--car-lamp-glints on | off]                the lamps glint on the cars' paint, glass and chrome as their
//                                                        mirror shows them (docs/LIGHTING.md "Lamps on cars")
//            [--moonlit-sky on | off]                    the night sky and the moonlight by the moon's height
//            [--sun-glare on | off] [--sun-haze on | off] [--sky-shade on | off] the day's sun: its glare and disc, the haze
//                                                        towards it, the shade's blue (docs/LIGHTING.md "The day's sun")
//            [--simulated-sky on | off]                  the day's sky from the sunlight the air scatters (light/atmosphere.h)
//            [--cloud-shade on | off]                    the clouds' shadows where each falls on the track (docs/CLOUDS.md)
//            [--exposure on | off] [--hard-sun on | off] the eyes' exposure follows the light ahead; a harder sun, a deeper
//                                                       shade (docs/LIGHTING.md "Exposure"); [--exposure-tuning <strength>,
//                                                       <even at>,<darkest>,<lightest>,<window>,<seconds>]
//            [--exposure-by car | head | eyes]           met about the car, the way it points or the head looks; or in what
//                                                        the eyes see, the cabin too (the default)
//            [--tonemapping filmic | neutral] the player's; [--exposure-curve soft | white | aces | agx | aces-night] [--exposure-punch <0..2>] [--aces-hue <0..1>] [--aces-shade <0..1>] how the brightest is bent short of white
//            [--night-exposure on | off] [--night-exposure-tuning <strength>,<even at>,<darkest>,<lightest>,<seconds>]
//            [--night-curve off | soft | white | aces | agx | aces-night] the same by night, each its own
//            [--night-ambient <x>]                       the night's own ambient light times this
//            [--cabin-bounce on | off]                   the sun's light thrown back into the cars' cabins by the road
//                                                        about them (docs/LIGHTING.md "Cabins"; in linear light)
//            [--linear-ambient <0..1>] [--moonlight <x>] [--night-sky <x>] [--stars <x>] [--moon-glow <x>] levels by hand: the weather's ambient light by day in
//                                                        linear light (0.15), the moon's light and the night sky's brightness
//                                                        times x (docs/LIGHTING.md "Levels by hand")
//            [--clouds procedural | game | off]          the sky's clouds: our own (docs/CLOUDS.md), the game's pictures, none;
//                                                        their weather by hand: --cloud-cover <0..1>, --cloud-type <0 stratus
//                                                        .. 1 cumulus>, --cloud-density <x>, --cloud-base <m>, --cloud-thickness
//                                                        <m>, --cloud-wind <m/s>[,<degrees>]; --cloud-size <texels a face>
//                                                        (256), --cloud-slices <n> (32), --cloud-temporal on|off (each refresh
//                                                        at its own place in a texel, the last ones moved with the clouds:
//                                                        on), --cloud-follow on|off (the sky reading each band where its clouds
//                                                        have drifted since: on), --cloud-shadows on|off; the rain their heaviest let fall:
//                                                        --cloud-rain <0..1> (0.5 heavy)
//            [--rain on | off | <intensity>[,<wetness>,<water>]]  rain (docs/RAIN.md): the weather's, none, or this state now
//                                                        (wetness 1 and water the intensity where not given; the clouds made
//                                                        heavy enough); --wet on|off (the track darker, glossier, the road
//                                                        mirroring), --puddles on|off (with it: water standing in the road's
//                                                        dips and low edges, its drained parts damp), --ripples on|off (with
//                                                        them: the rain landing on the road farther off, its ripples in
//                                                        the water's mirror, its splashes in the lamps' light), --rain-drops on|off
//                                                        (falling streaks; --rain-lamps on|off: lit by the track's
//                                                        lamps too), --splashes on|off
//                                                        (drops landing: crowns, ripples on standing water; --splash-reach
//                                                        <m>: how far out, 9 to 36, 36; --splash-tuning name=number,...:
//                                                        their look by hand, docs/RAIN.md "Splashes"), --spray on|off
//                                                        (the haze behind the cars ahead), --windscreen on|off (drops on
//                                                        the car's windscreen), --side-glass on|off (and on its side,
//                                                        rear and quarter windows), --car-wet on|off (the cars wet: their
//                                                        paint mirroring more, tyres and trim darker and glossier),
//                                                        --wipers auto|off|slow|fast, --wet-grip
//                                                        on|off (the tyres' grip on a wet road), --rain-sound on|off,
//                                                        --rain-sound-spatial on|off (placed about the turning head; off:
//                                                        as the head faces ahead in the car),
//                                                        --wiper-sound on|off (the wipers' thocks and blades),
//                                                        --drawn-shelter on|off (the rain's shelter also from what is
//                                                        drawn, seen from above: a tunnel's ceiling with no collision)
//                                                        --glass-film on|off (heavy rain's film of water on the glass: on)
//   open-ac <model.kn5 | car folder> --xr                in a VR headset (GT3R_XR builds; headset.h): --views 1|2,
//            --msaa n, --frames n, --copies n, --gpu-time, --gpu-parts (each part of a frame timed on the GPU); --shot writes
//            both eyes, --shot-panel <png> the panel over them; --lights-per-tile n (the most lights a tile holds: 16; 0: none),
//            --lights-draw n (an experiment: the eyes' lights from each draw's own list of up to n, 1..16; 0: off),
//            --low-forms lean|whole (in the headset, the eyes' shaders with the lights at low resolution: lean, the
//            ground's look-up only on the ground and no search, ForwardRenderer::set_low_forms; whole: as before)
//            --specialize on|off (the eyes' shaders made without what the drive can never have: render::ShaderSwitches;
//            off: every part read from the uniforms, as compiled)
//            --lights-low on|off (in the headset, the lights added up at space warp's motion's texels: on;
//            --lights-low-share <0.01..1>: each frame's share as they are held steady, 0.15; 1: each frame's alone;
//            --lights-low-fine <x>x<y>: held steady at a grid that many times finer each way, an experiment (1x2: twice
//            the rows; 1x1: their own, the default); --lights-low-car on|off: the player's car's own lights held
//            steady as they move with it (on), or in the world as the rest; --ground-lights <levels>[,<size>[,<half
//            side>]]: the lights on the ground, maps fixed in the world about the eyes (5,512,32; 0: none),
//            --ground-show: the pixels that take them tinted by level, --ground-test <metres>: more slack to their
//            height (1e6: every pixel, for timing);
//            --lights-low-top <0..1>: a texel's brightest light, where it gives at least that share of its light, each
//            pixel adds up itself, an experiment, e.g. 0.3; 0: none, the default); --lights-car n: the cars' pixels
//            from each draw's own list of up to n lights instead (0: off);
//            --lights-bound on|off: a spot's first test against the sphere about its cone, not
//            its range's (on; docs/LIGHTING_COST.md);
//            --lights-cull-draws on|off: the meshes no light reaches drawn without the lights' code (on);
//            --cars-first on|off: the cars' opaque meshes drawn before the track's (on);
//            --lights-ground-cull on|off: the lights on the ground added up only within the eyes' views (on);
//            --lights-scale <1..4>: their texels a side times the motion's, 1; above, the motion drawn larger;
//            --lights-own-depth: a depth pass of their own instead, for comparisons), --mirror-lights n
//            (the most of a tile's lights a mirror's pixel takes: 4; 0: all), --still-head [--head-turn <degrees a frame>]
//            [--head-move <metres a frame>] [--head-rise <metres a frame>] [--still-world <frame>: the seat held from then]
//            (the eyes held straight ahead: for checks)
//   open-ac --track <track folder> --car <car folder> --xr   the drive in a VR headset, from the driver's seat;
//            --no-hud, --no-debug-hud (the drive's numbers), --max-picture n (pictures halved until they fit), --refresh 72|80|90|120, --eye-scale 0.7..1.3,
//            --foveation 0..3, --space-warp (half the refresh, the headset making the frames between),
//            --loading-hold <s> (the loading screen kept at least so long, to look at it),
//            --half-rate (without space warp: half the refresh, each frame shown twice, turned to the head the second time),
//            --warp-head-only (space warp's vectors zero: the head's motion alone, from depth),
//            --wheel-degrees 90..900 (the motion wheel's turn lock to lock, default 360),
//            --tutorial-always (the controls' hints beside the wheel every drive), --tutorial-seen (none: seen once),
//            --shift-tutorial-seen (the manual gearbox's hint seen once),
//            what the controllers carry with the motion wheel (feel/haptics.h): --no-lock-cue, --lock-strength 0..1
//            (the wheel's lock: on, 1), --no-steer-push, --steer-push 0..1 (the steering's force: on, 0.5),
//            --no-push-car-level (the push full at 8 N m, not at the car's own level), --no-push-light,
//            --push-light 0..1 (the push lighter past the front tires' grip: on, by 0.5),
//            --no-tire-cues, --lockup-cue, --spin-cue, --slide-cue 0..1 (the tires at their limits: on, 0.25 each),
//            --no-road-feel, --bump-cue, --surface-cue 0..1 (the road: on, 0.5 and 0.23), --no-impacts, --hit-cue,
//            --scrape-cue 0..1 (the body's hits and scrapes: on, 0.5 each), --no-shift-kick, --shift-cue 0..1 (a
//            gear going in: on, 0.5), --no-abs-pulse, --abs-cue 0..1 (the ABS at work, on the brake's hand: on,
//            0.5); with the stick steering, the same with stick- before each name but the lock's and the push's
//            (--stick-lockup-cue, --no-stick-tire-cues: the tires 0.35 each, the surfaces 0.3);
//            --steer-push-hz 55..200 (the push's frequency, 80), --other-hand 0..1 (the lock's and the push's
//            share on the hand away from the turn, 0.54),
//            the headset's options
//   --no-shadows                                         the sun casts no shadows (track scene and headset)
//   --dark-shadows on|off                                its shadows drawn while it gives no light too (off: left out)
//   --light-shadows on|off                               the cars' shadows from simpler meshes (docs/PLAN.md "What casts"): on on the
//                                                        Quest, else off
//   --moon-shadows on|off                                the moon's shadows by night (on)
//   --reflection-size n                                  the reflection map's side (default 128; 0: the sky alone)
//   --reflection-faces n                                 of its six faces, how many drawn again a frame (1 to 6; default 1)
//   --wet-lamps n                                        the side of the map of lamps a wet road mirrors (default 128; 0: none)
//   --grass on|off                                       a track's grass and bushes (its ksGrass meshes; default on)
//   --draw-distance nearest|ac                           a track's draw distances: ours, from each piece's nearest point
//                                                        (a headset's default; render/draw_reach.h), or AC's (a window's)
//   --mirror-size n                                      the mirrors' picture's width (default 512; 0: no mirrors)
//   --no-mirrors                                         the car's mirrors show no picture (headset; the panel's setting)
//   --mirror-perspective                                 each mirror its own reflection of the eyes' view, the car in it
//   --mirror-stereo                                      the mirrors' pictures drawn for each eye (headset)
//   --taa                                                temporal antialiasing, an experiment (render/temporal.h; track
//                                                        scene and headset; the panel's setting)
//   --taa-blend 0.01..1, --taa-clamp 0..10, --taa-soft   its new frame's share (0.3; the headset's 0.45), how far the last frames' colors may
//                                                        be from the new one's (1.25 standard deviations), the last
//                                                        frames read bilinearly (cheaper, blurs)
//   --taa-share-speed <px>, --taa-box-falloff <k>,      enlarging (headset; render::TemporalOptions): the new frame's whole
//   --taa-clip | --no-taa-clip                           share where the picture moves so many pixels a frame (8; 0: off),
//                                                        the clamp's samples counting exp(-k d^2) by nearness (2; 0: alike),
//                                                        the history clipped towards their mean (on)
//   --taa-sharpen 0..1, --taa-sharpen-fixed             (headset) the picture sharpened after TAA (AMD's RCAS; 1): that strong
//                                                        from 1.5 times the drawn size, none drawn whole; fixed: at every size (the
//                                                        pause screen's Sharpen)
//   --compositor-sharpen 0|1|2                           (headset) its compositor's sharpening in that one's place, for
//                                                        comparisons: 1 its cheap filter, 2 its best (0)
//   --taa-spread 0..1, --taa-bias -2..1                  its jitter's reach, of a pixel (0.5; without MSAA 1); added to
//                                                        the mip levels of the world's pictures while it is on (0)
//   --taa-car, --no-taa-car, --no-mirror-taa             the car too, or not (the default); not the mirrors' pictures
//   --taa auto, --taa-auto                               TAA Auto (headset, with --dynamic-resolution): 2x MSAA (at least)
//                                                        in TAA's place while the eyes would be below 0.8 of their size with
//                                                        it, TAA again once it would hold 0.85 (render/dynamic_resolution.h);
//                                                        --taa-auto-check: the two in turn every 60 frames (for checks)
//   --render-scale 0.25..1.5                             what is drawn over the window's size or the headset's eyes', a side (1):
//                                                        below 1 --taa enlarges it again, the jitter then over all of a pixel
//                                                        and the world's pictures read sharper; above 1 it is supersampled
//   --shot-count 4                                       the track scene's pictures of so many frames from --shot-frame on
//   --mirror-msaa 1|2                                    the mirrors' pictures' samples (1; 4 is taken as 2)
//   --msaa 1|2|4|8, --size 1600x900                      the track scene's samples (4) and window
//   --mute                                               no sound (track scene and headset)
//   --anisotropy 1|2|4|8|16                              anisotropic texture filtering (default 4)

#include "openac/base/user_data.h"
#include "openac/configs/service.h"
#include "openac/formats/ac/ac_text.h"
#include "openac/formats/ac/acd.h"
#include "openac/formats/ac/kn5.h"
#include "openac/formats/ac/kn5_model.h"
#include "openac/formats/ac/track.h"
#include "openac/light/day.h"
#include "openac/formats/fmod/bank.h"
#include "openac/formats/fmod/events.h"
#include "openac/stream/track_pack.h"
#include "openac/sim/car_spec.h"
#include "openac/sound/car_sound.h"

#include "android_app.h"
#include "args_file.h"
#include "drive.h"
#include "drive_check.h"
#include "reference_cli.h"
#include "traffic_check.h"
#include "headset.h"
#include "headset_menu.h"
#include "launched.h"
#include "launcher.h"
#include "launcher_update.h"
#include "headset_files.h"
#include "steam_cli.h"
#include "configs_cli.h"
#include "pause_shot.h"
#include "mods_cli.h"
#include "track_cost_cli.h"
#include "car_files.h"
#include "car_lod_files.h"
#include "lobby_wait_cli.h"
#include "net_check_cli.h"
#include "rain_sound_cli.h"
#include "scene_view.h"
#include "shader_builder.h"
#include "sound_from.h"

#include "base/app_identity.h"
#include "base/file.h"
#include "formats/png_writer.h"
#include "render/camera.h"
#include "render/gpu_context.h"
#include "render/gpu_model.h"
#include "render/view3d.h"

#include "openac_version.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace {

namespace ac = openac::ac;
namespace render = gt3r::render;

std::string file_name(const std::string& path) {
    std::string p = path;
    while (p.size() > 1 && (p.back() == '/' || p.back() == '\\')) p.pop_back();
    const size_t cut = p.find_last_of("/\\");
    return cut == std::string::npos ? p : p.substr(cut + 1);
}

bool ends_with(const std::string& s, const char* suffix) {
    const size_t n = std::strlen(suffix);
    return s.size() >= n && SDL_strcasecmp(s.c_str() + s.size() - n, suffix) == 0;
}

// A car folder's model: <folder>/<folder name>.kn5, else its first .kn5.
std::string model_in(const std::string& folder) {
    const std::string own = folder + "/" + file_name(folder) + ".kn5";
    if (gt3r::host_path_exists(own)) return own;
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(folder))
        if (!e.dir && ends_with(e.name, ".kn5")) return folder + "/" + e.name;
    return {};
}

// --import-track: the track's pack built (into the app's cache, or `out`), then its numbers.
int import_track(const std::string& root, const openac::stream::PackOptions& opt, std::string out) {
    if (out.empty()) {
        out = openac::stream::track_pack_path(root);
        if (opt.astc && out.size() > 5) out = out.substr(0, out.size() - 5) + ".headset.pack";
    }
    if (out.empty()) {
        std::fprintf(stderr, "no folder for the pack: give --pack <file>\n");
        return 1;
    }
    openac::stream::PackBuilt b;
    try {
        int shown = -1;
        b = openac::stream::build_track_pack(root, out, opt, [&](gt3r::u64 done, gt3r::u64 of) {
            const int pc = of ? int(100 * done / of) : 100;
            if (pc / 10 != shown / 10 || pc < shown) std::printf("  %d%%\n", pc), std::fflush(stdout), shown = pc;
        });
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
    for (const std::string& n : b.notes) std::printf("note: %s\n", n.c_str());
    std::printf("%s: %.0f MB in %.1f s\n", out.c_str(), double(b.bytes) / 1e6, b.seconds);
    std::printf("%zu models; %zu pictures (%.0f MB; %zu more found again), %zu materials\n", b.sources, b.pictures,
                double(b.picture_bytes) / 1e6, b.pictures_shared, b.materials);
    if (opt.astc)
        std::printf("%zu pictures prepared as ASTC 4x4 (one for each alpha test drawn with), %.0f MB in %.1f s%s\n", b.forms,
                    double(b.form_bytes) / 1e6, b.form_seconds, opt.originals ? "" : "; their files left out");
    std::printf("%zu meshes cut, %zu whole, %zu left out; %zu pieces in %zu cells; %.2fM triangles (%.2fM physical)\n", b.meshes,
                b.whole, b.left_out, b.pieces, b.cells, double(b.triangles) / 1e6, double(b.physical_triangles) / 1e6);
    if (b.levels)
        std::printf("%zu made levels of cells (for %s m), %.2fM triangles in all\n", b.levels,
                    [&] {
                        std::string t;
                        for (const float d : opt.level_distances) t += (t.empty() ? "" : ", ") + std::to_string(int(d));
                        return t;
                    }().c_str(),
                    double(b.level_triangles) / 1e6);
    if (b.blocks) {
        std::string levels;
        for (const auto& l : opt.blocks) levels += (levels.empty() ? "" : ", ") + std::to_string(int(l.size)) + " m from " + std::to_string(int(l.from)) + " m off";
        std::printf("%zu blocks (%s)\n", b.blocks, levels.c_str());
    }
    const auto pack = openac::stream::TrackPack::open(out);
    if (!pack) return 1;
    // The cells: how much each holds, and the whole ones.
    std::vector<gt3r::u64> bytes, tris, pieces;
    gt3r::u64 whole_bytes = 0, whole_tris = 0;
    float reach = 0;
    for (const auto& c : pack->cells()) {
        if (c.is_block()) continue;
        if (c.whole) {
            whole_bytes += c.size, whole_tris += c.triangles;
            continue;
        }
        bytes.push_back(c.size), tris.push_back(c.triangles), pieces.push_back(c.pieces), reach = std::max(reach, c.reach);
    }
    auto at = [](std::vector<gt3r::u64> v, double q) {
        if (v.empty()) return gt3r::u64(0);
        std::sort(v.begin(), v.end());
        return v[std::min(v.size() - 1, size_t(q * double(v.size())))];
    };
    std::printf("cells of %.0f m: %zu; triangles median %llu, 90%% %llu, most %llu; pieces median %llu, most %llu; "
                "MB median %.2f, most %.1f; farthest reach %.0f m\n",
                pack->cell_size(), tris.size(), (unsigned long long)at(tris, 0.5), (unsigned long long)at(tris, 0.9),
                (unsigned long long)at(tris, 1), (unsigned long long)at(pieces, 0.5), (unsigned long long)at(pieces, 1),
                double(at(bytes, 0.5)) / 1e6, double(at(bytes, 1)) / 1e6, double(reach));
    std::printf("whole: %.2fM triangles, %.0f MB\n", double(whole_tris) / 1e6, double(whole_bytes) / 1e6);
    return 0;
}

int unpack(const std::string& folder, const std::string& out) {
    const auto pack = gt3r::read_host_file(folder + "/data.acd");
    if (!pack) {
        std::fprintf(stderr, "%s/data.acd cannot be read\n", folder.c_str());
        return 1;
    }
    const auto files = ac::read_acd(*pack, ac::acd_key(file_name(folder)));
    gt3r::host_make_dir(out);
    for (const auto& [name, text] : files) {
        const std::string path = out + "/" + name;
        if (!gt3r::write_host_file(path, gt3r::ByteSpan(reinterpret_cast<const gt3r::u8*>(text.data()), text.size()))) {
            std::fprintf(stderr, "%s cannot be written\n", path.c_str());
            return 1;
        }
    }
    std::printf("%zu files into %s\n", files.size(), out.c_str());
    return 0;
}

} // namespace

// --menu-shot: the headset's settings panel, open on the drive's choices, over grey into a PNG (the canvas's size).
static int menu_shot(const openac::app::DriveOptions& d, const std::string& out) {
    const int w = 1280, h = 720;
    SDL_Surface* surface = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer* r = surface ? SDL_CreateSoftwareRenderer(surface) : nullptr;
    if (!r) {
        std::fprintf(stderr, "no software renderer: %s\n", SDL_GetError());
        return 1;
    }
    {
        openac::app::HeadsetMenu menu(r, d);
        openac::app::HeadsetMenu::Live live;
        live.refresh_hz = 72, live.refresh_rates = {72, 80, 90, 96, 100, 120, 144, 180, 200, 207}; // (a Quest 3's)
        live.eye_width = 1680, live.eye_height = 1760, live.car_wheel_degrees = 240; // (a Quest 3's eyes; a small lock)
        for (int i = 0; i < 3; ++i) { // (the first frames lay it out)
            SDL_SetRenderDrawColor(r, 90, 100, 110, 255);
            SDL_RenderClear(r);
            menu.draw(w, h, 1.0 / 72, {}, live, "", false);
            SDL_RenderPresent(r);
        }
    }
    SDL_DestroyRenderer(r);
    std::vector<gt3r::u32> px(size_t(w * h));
    for (int y = 0; y < h; ++y)
        std::memcpy(&px[size_t(y * w)], static_cast<const gt3r::u8*>(surface->pixels) + y * surface->pitch, size_t(w) * 4);
    SDL_DestroySurface(surface);
    if (!gt3r::write_host_file(out, gt3r::encode_png(gt3r::u32(w), gt3r::u32(h), px))) {
        std::fprintf(stderr, "%s cannot be written\n", out.c_str());
        return 1;
    }
    std::printf("the panel written to %s\n", out.c_str());
    return 0;
}

// --bank: the bank's samples, and the events GUIDs.txt names that the bank holds.
// Each event's parameters, its instruments along them and, given values ("rpms=6000,throttle=1"), what sounds.
static void list_events(const openac::fmod::Bank& bank, const std::vector<std::pair<openac::fmod::Guid, std::string>>& names,
                        const std::string& values) {
    using namespace openac::fmod;
    for (const Event& e : read_events(bank)) {
        std::string name = e.id.str();
        for (const auto& [g, n] : names)
            if (g == e.id) name = n;
        std::printf("%s\n", name.c_str());
        for (const Parameter& p : e.parameters) std::printf("    parameter %-12s %g..%g\n", p.name.c_str(), double(p.min), double(p.max));
        if (e.loop) std::printf("    loops %g..%g s\n", double((*e.loop)[0]), double((*e.loop)[1]));
        if (e.doppler > 0) std::printf("    doppler %g\n", double(e.doppler));
        if (e.spatializer)
            std::printf("    placed: %g to %g m, extent %g degrees, size %g m\n", double(e.spatializer->min_distance), double(e.spatializer->max_distance),
                        double(e.spatializer->min_extent), double(e.spatializer->sound_size));
        for (const Event::Placement& pl : e.placements) {
            const Instrument& i = e.instruments[size_t(pl.instrument)];
            const std::string sample = i.samples.empty() ? "-" : bank.samples[size_t(i.samples.front())].name;
            std::printf("    %-28s %s %g..%g  %+.1f dB%s", sample.c_str(),
                        pl.parameter >= 0 ? e.parameters[size_t(pl.parameter)].name.c_str() : pl.parameter == kTimeline ? "time" : "?",
                        double(pl.start), double(pl.start + pl.length), double(i.volume_db), i.loops ? " loops" : "");
            if (i.autopitch >= 0) std::printf(" root %g", double(i.autopitch_root));
            if (i.samples.size() > 1) std::printf(" (%zu samples)", i.samples.size());
            if (i.attack > 0 || i.release > 0) std::printf(" attack %gs release %gs", double(i.attack), double(i.release));
            if (i.random_pitch > 0) std::printf(" pitch ±%g", double(i.random_pitch));
            for (const Automation& a : i.automations) std::printf(" [%d by %d]", a.property, a.parameter);
            std::printf("\n");
        }
        if (values.empty() || e.placements.empty()) continue;
        std::vector<float> v(e.parameters.size(), 0.0f);
        for (size_t at = 0; at < values.size();) {
            const size_t comma = std::min(values.find(',', at), values.size()), eq = values.find('=', at);
            if (eq < comma) {
                const int k = e.parameter(values.substr(at, eq - at));
                if (k >= 0) v[size_t(k)] = std::strtof(values.c_str() + eq + 1, nullptr);
            }
            at = comma + 1;
        }
        for (const Voice& voice : evaluate(e, v)) {
            const Instrument& i = e.instruments[size_t(voice.instrument)];
            std::printf("      sounds %-28s gain %.3f (%+.1f dB) rate %.3f\n", i.samples.empty() ? "-" : bank.samples[size_t(i.samples.front())].name.c_str(),
                        double(voice.gain), voice.gain > 0 ? 20 * std::log10(double(voice.gain)) : -99.0, double(voice.rate));
            for (const auto& f : voice.filters)
                if (f.kind == Effect::LowPass) std::printf("        low-pass %.0f Hz, resonance %g\n", double(f.values[0]), double(f.values[1]));
                else std::printf("        EQ %+g / %+g / %+g dB, crossovers %g and %g Hz\n", double(f.values[0]), double(f.values[1]),
                                 double(f.values[2]), double(f.values[3]), double(f.values[4]));
        }
    }
}

// The car's sounds over a scripted run into a WAV (16-bit stereo): the rpm from idle to `top` (the limiter when 0) at
// full throttle over 5 s,
// held 1 s, then off the throttle falling back over 3 s (or with `hold_rpm` > 0, that rpm and throttle all along), up a
// gear at 2 s and down one at 7.5 s, the horn from 8 to 8.8 s;
// heard from the seat, then again from 8 m to the car's side.
static int sound_sweep(const std::string& car, const std::string& out_path, float top, float hold_rpm, float hold_throttle) {
    namespace gr = gt3r::render;
    openac::sound::Mixer mixer(48000);
    auto sound = openac::sound::CarSound::load(car, mixer);
    if (!sound) return 1;
    // From the car's idle to its limiter (engine.ini [ENGINE_DATA] MINIMUM, LIMITER) unless given.
    float idle = 1000;
    if (const auto files = openac::sim::car_data_files(car)) {
        if (const auto it = files->find("engine.ini"); it != files->end()) {
            const ac::AcIni ini = ac::AcIni::parse(it->second);
            idle = ini.number("ENGINE_DATA", "MINIMUM", idle);
            if (top <= 0) top = ini.number("ENGINE_DATA", "LIMITER", 0);
        }
    }
    if (top <= idle) top = 8000;
    std::printf("sweep %.0f to %.0f rpm\n", double(idle), double(top));
    std::vector<gt3r::s16> pcm;
    const int fps = 60;
    const size_t block = size_t(mixer.rate() / fps);
    std::vector<float> buffer(2 * block);
    for (int pass = 0; pass < 2; ++pass) {
        const bool inside = pass == 0;
        float peak = 0;
        double sum = 0;
        size_t n = 0;
        for (int f = 0; f < 9 * fps; ++f) {
            const double t = double(f) / fps;
            openac::sound::CarSoundState st;
            st.rpm = t < 5 ? idle + (top - idle) * t / 5 : t < 6 ? top : top - (top - idle) * std::min(1.0, (t - 6) / 3);
            st.throttle = t < 6 ? 1 : 0;
            if (hold_rpm > 0) st.rpm = hold_rpm, st.throttle = hold_throttle;
            st.gear = hold_rpm > 0 ? 3 : t < 2 ? 2 : t < 7.5 ? 3 : 2; // up a gear at 2 s, down at 7.5 s
            st.horn = hold_rpm <= 0 && t >= 8 && t < 8.8;
            st.limiter_rpm = top;
            for (size_t w = 0; w < 4; ++w) {
                st.wheels[w].hub = {w % 2 ? -0.8f : 0.8f, 0.3f, w < 2 ? 1.5f : -1.2f};
                st.wheels[w].contact = true, st.wheels[w].load_share = 1;
            }
            st.speed_kmh = st.drivetrain_kmh = st.rpm / top * 200;
            st.center = {0, 0.5f, 0}, st.front_axle = {0, 0.3f, 1.5f}, st.rear_axle = {0, 0.3f, -1.2f}, st.forward = {0, 0, 1};
            st.inside = inside;
            // The seat: the driver's eyes; outside: 8 m off the car's left, facing it (its right ear toward the car's rear).
            const openac::sound::Listener ear = inside ? openac::sound::Listener{{0, 1.0f, -0.3f}, {-1, 0, 0}}
                                                       : openac::sound::Listener{{8, 1.2f, 0}, {0, 0, -1}};
            sound->update(st, ear, 1.0 / fps);
            mixer.mix(buffer.data(), block);
            for (float x : buffer) {
                peak = std::max(peak, std::fabs(x)), sum += double(x) * x, ++n;
                pcm.push_back(gt3r::s16(std::lround(x * 32767)));
            }
        }
        std::printf("%s: peak %.2f, rms %.1f dB; started: %s\n", inside ? "inside" : "outside", double(peak),
                    10 * std::log10(sum / double(n) + 1e-12), sound->report().c_str());
        sound->silence();
        mixer.mix(buffer.data(), block);
    }
    gt3r::Bytes wav;
    auto put32 = [&](gt3r::u32 v) { for (int i = 0; i < 4; ++i) wav.push_back(gt3r::u8(v >> (8 * i))); };
    auto put16 = [&](unsigned v) { wav.push_back(gt3r::u8(v)), wav.push_back(gt3r::u8(v >> 8)); };
    auto tag = [&](const char* t) { wav.insert(wav.end(), t, t + 4); };
    const gt3r::u32 bytes = gt3r::u32(pcm.size() * 2);
    tag("RIFF"), put32(36 + bytes), tag("WAVE"), tag("fmt "), put32(16), put16(1), put16(2), put32(gt3r::u32(mixer.rate()));
    put32(gt3r::u32(mixer.rate() * 4)), put16(4), put16(16), tag("data"), put32(bytes);
    const auto* b = reinterpret_cast<const gt3r::u8*>(pcm.data());
    wav.insert(wav.end(), b, b + bytes);
    if (!gt3r::write_host_file(out_path, wav)) {
        std::fprintf(stderr, "cannot write %s\n", out_path.c_str());
        return 1;
    }
    return 0;
}

static int list_bank(const std::string& path, const std::string& values) {
    std::string error;
    const auto bank = openac::fmod::read_bank(path, &error);
    if (!bank) {
        std::fprintf(stderr, "%s: %s\n", path.c_str(), error.c_str());
        return 1;
    }
    std::printf("%s: codec %d, %zu samples, %zu audio files\n", path.c_str(), bank->codec, bank->samples.size(), bank->audio_files.size());
    for (const openac::fmod::Sample& s : bank->samples) {
        std::printf("  %-32s %5d Hz %d ch %8.3f s", s.name.c_str(), s.rate, s.channels, s.rate ? double(s.frames) / s.rate : 0.0);
        if (s.loop) std::printf("  loop %u..%u", (*s.loop)[0], (*s.loop)[1]);
        std::printf("\n");
    }
    // GUIDs.txt beside the bank (a mod's), else the game's (content/sfx, from content/cars/<car>/sfx).
    const size_t slash = path.find_last_of('/');
    const std::string folder = slash == std::string::npos ? std::string(".") : path.substr(0, slash);
    auto text = gt3r::read_host_file(folder + "/GUIDs.txt");
    if (!text) text = gt3r::read_host_file(folder + "/../../../sfx/GUIDs.txt");
    std::vector<std::pair<openac::fmod::Guid, std::string>> names;
    if (text) names = openac::fmod::parse_guids(std::string(text->begin(), text->end()));
    list_events(*bank, names, values);
    return 0;
}

static const char* const kUsage =
    "open-ac                                       the launcher: choose a car and a track, then drive\n"
    "open-ac --track <folder> --car <folder>       that drive, without the launcher (--xr: in a headset)\n"
    "open-ac <model.kn5 | car folder>              the model\n"
    "The rest: src/app/main.cpp\n";

int main(int argc, char** argv) {
    gt3r::set_app_identity({"open-ac", OPENAC_VERSION, "open-ac"});
#if defined(SDL_PLATFORM_ANDROID)
    const std::vector<std::string> android_args = openac::app::android_arguments({argv + 1, argv + argc});
    if (android_args.empty()) return 1;
    std::vector<char*> android_argv;
    for (const std::string& a : android_args) android_argv.push_back(const_cast<char*>(a.c_str()));
    argc = int(android_argv.size());
    argv = android_argv.data();
    for (int i = 1; i < argc; ++i) std::printf("%s%s", argv[i], i + 1 < argc ? " " : "\n");
#endif
    if (argc > 1 && std::string(argv[1]) == "--headset-files") return openac::app::headset_files(argc, argv);
    if (argc > 1 && std::string(argv[1]) == "--steam") return openac::app::steam_cli(argc, argv);
    if (argc > 1 && std::string(argv[1]) == "--csp-fetch") return openac::app::configs_cli(argc, argv);
    if (argc > 1 && std::string(argv[1]) == "--install-mod") return openac::app::mods_cli(argc, argv);
    if (argc > 1 && std::string(argv[1]) == "--track-cost") return openac::app::track_cost_cli(argc, argv);
    if (argc > 1 && std::string(argv[1]) == "--net-check") return openac::app::net_check_cli(argc, argv);
    if (argc > 1 && std::string(argv[1]) == "--update-check") return openac::app::update_check_cli(argc, argv);
    if (argc > 1 && std::string(argv[1]) == "--rain-sound-clips") return openac::app::rain_sound_cli(argc, argv);
    if (argc > 1 && std::string(argv[1]) == "--thunder-clips") return openac::app::thunder_clips_cli(argc, argv);
    std::string path, shot, unpack_to, menu_shot_out, pause_shot_out, laps, races;
    std::string import_from, import_pack;
    float import_cell = 256;
    bool import_levels = true;
    bool for_headset = false;
    bool from_pack = false;
    int shot_frame = 60;
    bool xr = false, nodes = false, to_launcher = false, sized = false;
    openac::app::LauncherOptions launcher;
    std::string bank_path, bank_values, sweep_car, sweep_out;
    openac::app::SoundFromOptions from;
    float sweep_top = 0, hold_rpm = 0, hold_throttle = 0;
    int max_picture = 4096;
    openac::app::DriveCheckOptions check;
    bool checks = false;
    bool traffic_checks = false;
    openac::app::TrafficCheckOptions traffic_check;
    openac::app::ReferenceOptions reference;
    std::string check_cars = "all";
    openac::app::HeadsetOptions headset;
    openac::app::SceneOptions scene;
    std::optional<openac::light::WeatherLook> weather_look; // --weather-look, used once every argument is read
    auto vec3 = [](const char* s) {
        std::array<float, 3> v{};
        std::sscanf(s, "%f,%f,%f", &v[0], &v[1], &v[2]);
        return v;
    };
    // The pause screen's settings as the player left them, under what the arguments say; a check's picture is not theirs.
    if (std::none_of(argv + 1, argv + argc, [](const char* a) { return !std::strcmp(a, "--shot") || !std::strcmp(a, "--report"); }) &&
        !openac::user_data_folder().empty()) {
        scene.settings = openac::user_data_folder() + "/settings.json";
        // A new player (no file yet): launcher::PlayerSettings's own (TAA alone, reflections of the sky); else what the
        // file does not say stays as it is.
        const bool known = gt3r::host_path_exists(scene.settings);
        openac::app::use_settings(scene, openac::launcher::read_settings(scene.settings, known ? openac::app::player_settings(scene)
                                                                                               : openac::launcher::PlayerSettings{}));
    }
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const int first = i;
        if (a == "--launcher") to_launcher = true;
        else if (a == "--content" && i + 1 < argc) launcher.folder = argv[++i];
        else if (a == "--screen" && i + 1 < argc) launcher.screen = argv[++i];
        else if (a == "--panel") launcher.headset = true;
        else if (a == "--no-base-files") launcher.no_base_files = true;
        else if (a == "--headset" && i + 1 < argc) launcher.headset_state = argv[++i];
        else if (a == "--steam-state" && i + 1 < argc) launcher.steam_state = argv[++i];
        else if (a == "--csp-state" && i + 1 < argc) launcher.csp_state = argv[++i];
        else if (a == "--jobs-state" && i + 1 < argc) launcher.jobs_state = argv[++i];
        else if (a == "--pack-state" && i + 1 < argc) launcher.pack_state = argv[++i];
        else if (a == "--sheet" && i + 1 < argc) launcher.sheet = argv[++i];
        else if (a == "--lobby-state" && i + 1 < argc) launcher.lobby_state = argv[++i];
        else if (a == "--shaders-share" && i + 1 < argc) launcher.shaders_share = float(std::atof(argv[++i]));
        else if (a == "--update-state" && i + 1 < argc) launcher.update_state = argv[++i];
        else if (a == "--wheel" && i + 1 < argc) {
            auto& w = launcher.wheel.emplace();
            std::sscanf(argv[++i], "%d,%d,%f", &w.x, &w.y, &w.lines);
        } else if (a == "--hover" && i + 1 < argc) {
            auto& h = launcher.hover.emplace(-1, -1);
            std::sscanf(argv[++i], "%d,%d", &h.first, &h.second);
        } else if (a == "--click" && i + 1 < argc) {
            auto& [x, y] = launcher.clicks.emplace_back(-1, -1);
            std::sscanf(argv[++i], "%d,%d", &x, &y);
        } else if (a == "--launched") openac::app::set_launched(true);
        else if (a == "--xr") xr = true;
        else if (a == "--track" && i + 1 < argc) scene.track = argv[++i];
        else if (a == "--layout" && i + 1 < argc) scene.layout = argv[++i];
        else if (a == "--car" && i + 1 < argc) scene.car = argv[++i];
        else if (a == "--skin" && i + 1 < argc) scene.skin = argv[++i];
        else if (a == "--game" && i + 1 < argc) scene.game = argv[++i];
        else if (a == "--weather" && i + 1 < argc) scene.weather = argv[++i];
        else if (a == "--weather-look" && i + 1 < argc) {
            if (const auto w = openac::light::weather_look_named(argv[++i])) weather_look = *w;
            else std::fprintf(stderr, "--weather-look %s: vanilla or enhanced\n", argv[i]);
        } else if (a == "--fog-km" && i + 1 < argc) scene.fog_km = float(std::atof(argv[++i]));
        else if (a == "--storm" && i + 1 < argc) scene.storm = std::clamp(float(std::atof(argv[++i])), 0.0f, 1.0f);
        else if (a == "--storm-strike" && i + 1 < argc) {
            std::array<float, 4> v{};
            if (std::sscanf(argv[++i], "%f,%f,%f,%f", &v[0], &v[1], &v[2], &v[3]) >= 3) scene.storm_strike = v;
        }
        else if (a == "--wind" && i + 1 < argc) {
            float speed = 0, heading = 0;
            const int n = std::sscanf(argv[++i], "%f,%f", &speed, &heading);
            if (n >= 1) scene.wind = check.wind = std::max(speed, 0.0f);
            if (n >= 2) scene.wind_heading = check.wind_heading = heading;
        }
        else if (a == "--time" && i + 1 < argc) {
            int hh = 0, mm = 0;
            std::sscanf(argv[++i], "%d:%d", &hh, &mm);
            scene.hours = openac::light::day_hours(float(hh) + float(mm) / 60.0f);
        } else if (a == "--sun-angle" && i + 1 < argc) scene.hours = openac::light::hours_at(float(std::atof(argv[++i])));
        else if (a == "--change-at" && i + 1 < argc) { // <seconds>:<vanilla | enhanced | filmic | neutral | rain | dry>,... (DriveOptions::changes)
            std::string rest = argv[++i];
            while (!rest.empty()) {
                const std::string one = rest.substr(0, rest.find(','));
                rest = one.size() < rest.size() ? rest.substr(one.size() + 1) : "";
                if (const size_t colon = one.find(':'); colon != std::string::npos) scene.changes.push_back({float(std::atof(one.c_str())), one.substr(colon + 1)});
            }
        }
        else if (a == "--time-speed" && i + 1 < argc) scene.time_speed = std::max(float(std::atof(argv[++i])), 0.0f);
        else if (a == "--lighting" && i + 1 < argc) scene.look.linear = std::string(argv[++i]) == "linear";
        else if (a == "--preset" && i + 1 < argc) {
            if (const auto l = openac::light::Look::preset(argv[++i])) scene.look = *l;
            else std::fprintf(stderr, "--preset %s: vanilla or enhanced\n", argv[i]);
        } else if (a == "--csp-configs" && i + 1 < argc) scene.look.csp_configs = std::string(argv[++i]) == "on";
        else if (a == "--headlamps" && i + 1 < argc) {
            if (const auto h = openac::light::Look::headlamps_named(argv[++i])) scene.look.headlamps = *h;
            else std::fprintf(stderr, "--headlamps %s: on, high or off\n", argv[i]);
        }
        else if (a == "--cloud-seed" && i + 1 < argc) scene.cloud_seed = unsigned(std::strtoul(argv[++i], nullptr, 10));
        else if (a == "--clouds" && i + 1 < argc) {
            if (const auto c = openac::light::Look::clouds_named(argv[++i])) scene.look.clouds = *c;
            else std::fprintf(stderr, "--clouds %s: procedural, game or off\n", argv[i]);
        } else if (a == "--cloud-cover" && i + 1 < argc) scene.clouds.weather.coverage = float(std::atof(argv[++i]));
        else if (a == "--cloud-type" && i + 1 < argc) scene.clouds.weather.type = float(std::atof(argv[++i]));
        else if (a == "--cloud-density" && i + 1 < argc) scene.clouds.weather.density = float(std::atof(argv[++i]));
        else if (a == "--cloud-base" && i + 1 < argc) scene.clouds.weather.base = float(std::atof(argv[++i]));
        else if (a == "--cloud-thickness" && i + 1 < argc) scene.clouds.weather.thickness = float(std::atof(argv[++i]));
        else if (a == "--cloud-wind" && i + 1 < argc) {
            float speed = 0, heading = 0;
            const int n = std::sscanf(argv[++i], "%f,%f", &speed, &heading);
            if (n >= 1) scene.clouds.weather.wind = speed;
            if (n >= 2) scene.clouds.weather.wind_heading = heading;
        } else if (a == "--cloud-size" && i + 1 < argc) scene.clouds.size = std::atoi(argv[++i]);
        else if (a == "--cloud-slices" && i + 1 < argc) scene.clouds.slices = std::atoi(argv[++i]);
        else if (a == "--cloud-temporal" && i + 1 < argc) scene.clouds.temporal = std::string(argv[++i]) == "on";
        else if (a == "--cloud-follow" && i + 1 < argc) scene.clouds.follow = std::string(argv[++i]) == "on";
        else if (a == "--cloud-shadows" && i + 1 < argc) scene.clouds.shadows = std::string(argv[++i]) == "on";
        else if (a == "--cloud-rain" && i + 1 < argc) scene.clouds.weather.rain = float(std::atof(argv[++i]));
        else if (a == "--rain" && i + 1 < argc) {
            const std::string v = argv[++i];
            if (v == "on" || v == "off") scene.look.rain = v == "on", scene.rain.forced.reset();
            else if (const auto r = openac::light::rain_named(v.c_str())) scene.look.rain = true, scene.rain.forced = r, check.wetness = r->wetness, check.water = r->water;
            else std::fprintf(stderr, "--rain %s: on, off or <intensity>[,<wetness>,<water>]\n", v.c_str());
        } else if (a == "--rain-stop" && i + 1 < argc) scene.rain.stop_after = std::atof(argv[++i]);
        else if (a == "--wet" && i + 1 < argc) scene.look.wet = std::string(argv[++i]) == "on";
        else if (a == "--puddles" && i + 1 < argc) scene.look.puddles = std::string(argv[++i]) == "on";
        else if (a == "--steady-reflections" && i + 1 < argc) scene.look.steady_reflections = std::string(argv[++i]) == "on";
        else if (a == "--cabin-bounce" && i + 1 < argc) scene.look.cabin_bounce = std::string(argv[++i]) == "on";
        else if (a == "--sun-glare" && i + 1 < argc) scene.look.sun_glare = std::string(argv[++i]) == "on";
        else if (a == "--sun-haze" && i + 1 < argc) scene.look.sun_haze = std::string(argv[++i]) == "on";
        else if (a == "--sky-shade" && i + 1 < argc) scene.look.sky_shade = std::string(argv[++i]) == "on";
        else if (a == "--simulated-sky" && i + 1 < argc) scene.look.simulated_sky = std::string(argv[++i]) == "on";
        else if (a == "--cloud-shade" && i + 1 < argc) scene.look.cloud_shade = std::string(argv[++i]) == "on";
        else if (a == "--moonlit-sky" && i + 1 < argc) scene.look.moonlit_sky = std::string(argv[++i]) == "on";
        else if (a == "--exposure" && i + 1 < argc) scene.look.exposure = std::string(argv[++i]) == "on";
        else if (a == "--tonemapping" && i + 1 < argc) scene.look.filmic = std::string(argv[++i]) != "neutral";
        else if (a == "--hard-sun" && i + 1 < argc) scene.look.hard_sun = std::string(argv[++i]) == "on";
        else if (a == "--night-exposure" && i + 1 < argc) scene.look.night_exposure = std::string(argv[++i]) == "on";
        else if (a == "--custom-light-levels" && i + 1 < argc) {
            auto l = scene.light_levels; auto& e = l.exposure; auto& q = e.night;
            float head=0, eyes=0, curve=0, night=0;
            if (std::sscanf(argv[++i], "%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f",
                &l.ambient,&l.ambient_exposed,&l.moon,&l.night_sky,&l.stars,&l.moon_glow,&l.night_ambient,
                &e.strength,&e.target,&e.darkest,&e.lightest,&e.window,&e.seconds,&head,&eyes,&curve,&e.punch,&e.hue,&e.shade,
                &q.strength,&q.target,&q.darkest,&q.lightest,&q.seconds,&night) == 25 &&
                curve >= -2 && curve <= 4 && night >= -2 && night <= 4) {
                e.by_head = head != 0; e.by_eyes = eyes != 0;
                e.curve = openac::light::ExposureTuning::Curve(int(curve));
                q.curve = openac::light::ExposureTuning::Curve(int(night)); scene.light_levels = l;
            }
        }
        else if (a == "--night-exposure-tuning" && i + 1 < argc) { // strength,target,darkest,lightest,seconds (light::ExposureTuning::Night)
            openac::light::ExposureTuning::Night& e = scene.light_levels.exposure.night;
            std::sscanf(argv[++i], "%f,%f,%f,%f,%f", &e.strength, &e.target, &e.darkest, &e.lightest, &e.seconds);
        }
        else if (a == "--exposure-tuning" && i + 1 < argc) { // strength,target,darkest,lightest,window,seconds (light::ExposureTuning)
            openac::light::ExposureTuning& e = scene.light_levels.exposure;
            std::sscanf(argv[++i], "%f,%f,%f,%f,%f,%f", &e.strength, &e.target, &e.darkest, &e.lightest, &e.window, &e.seconds);
        }
        else if (a == "--exposure-by" && i + 1 < argc) {
            const std::string by = argv[++i];
            scene.light_levels.exposure.by_head = by == "head", scene.light_levels.exposure.by_eyes = by == "eyes";
        }
        else if ((a == "--exposure-curve" || a == "--night-curve") && i + 1 < argc) {
            const std::string name = argv[++i];
            const bool by_night = a == "--night-curve";
            using Tuning = openac::light::ExposureTuning;
            int k = 0;
            while (k < Tuning::kCurves && name != Tuning::kCurveNames[k]) ++k;
            if (by_night && (k < Tuning::kCurves || name == "off")) scene.light_levels.exposure.night.curve = k < Tuning::kCurves ? Tuning::Curve(k) : Tuning::Curve::None;
            else if (k < Tuning::kCurves) scene.light_levels.exposure.curve = Tuning::Curve(k);
            else std::fprintf(stderr, "%s %s: %ssoft, white, aces, agx or aces-night\n", a.c_str(), name.c_str(), by_night ? "off, " : "");
        }
        else if (a == "--exposure-punch" && i + 1 < argc) scene.light_levels.exposure.punch = std::clamp(float(std::atof(argv[++i])), 0.0f, 2.0f);
        else if (a == "--aces-shade" && i + 1 < argc) scene.light_levels.exposure.shade = std::clamp(float(std::atof(argv[++i])), 0.0f, 1.0f);
        else if (a == "--aces-hue" && i + 1 < argc) scene.light_levels.exposure.hue = std::clamp(float(std::atof(argv[++i])), 0.0f, 1.0f);
        else if (a == "--linear-ambient" && i + 1 < argc) scene.light_levels.ambient = scene.light_levels.ambient_exposed = std::max(float(std::atof(argv[++i])), 0.0f);
        else if (a == "--night-ambient" && i + 1 < argc) scene.light_levels.night_ambient = std::max(float(std::atof(argv[++i])), 0.0f);
        else if (a == "--moonlight" && i + 1 < argc) scene.light_levels.moon = std::max(float(std::atof(argv[++i])), 0.0f);
        else if (a == "--stars" && i + 1 < argc) scene.light_levels.stars = std::max(float(std::atof(argv[++i])), 0.0f);
        else if (a == "--moon-glow" && i + 1 < argc) scene.light_levels.moon_glow = std::max(float(std::atof(argv[++i])), 0.0f);
        else if (a == "--night-sky" && i + 1 < argc) scene.light_levels.night_sky = std::max(float(std::atof(argv[++i])), 0.0f);
        else if (a == "--car-lamp-glints" && i + 1 < argc) scene.look.car_glints = std::string(argv[++i]) == "on";
        else if (a == "--car-wet" && i + 1 < argc) scene.look.car_wet = std::string(argv[++i]) == "on";
        else if (a == "--ripples" && i + 1 < argc) scene.look.ripples = std::string(argv[++i]) == "on";
        else if (a == "--rain-drops" && i + 1 < argc) scene.look.rain_drops = std::string(argv[++i]) == "on";
        else if (a == "--splashes" && i + 1 < argc) scene.look.splashes = std::string(argv[++i]) == "on";
        else if (a == "--windscreen" && i + 1 < argc) scene.look.windscreen = std::string(argv[++i]) == "on";
        else if (a == "--side-glass" && i + 1 < argc) scene.look.side_glass = std::string(argv[++i]) == "on";
        else if (a == "--wipers" && i + 1 < argc) {
            const auto w = openac::light::wipers_named(argv[++i]);
            if (!w) {
                std::fprintf(stderr, "--wipers: auto, off, slow or fast\n");
                return 2;
            }
            scene.rain.wipers = *w;
        }
        else if (a == "--spray" && i + 1 < argc) scene.look.spray = std::string(argv[++i]) == "on";
        else if (a == "--wet-grip" && i + 1 < argc) scene.rain.grip = std::string(argv[++i]) == "on";
        else if (a == "--splash-reach" && i + 1 < argc) scene.rain.splash_reach = float(std::atof(argv[++i]));
        else if (a == "--splash-tuning" && i + 1 < argc) {
            if (!openac::render::read_splash_tuning(argv[++i], scene.rain.splash)) {
                std::fprintf(stderr, "--splash-tuning: name=number,... (%s)\n", openac::render::splash_tuning_text({}).c_str());
                return 2;
            }
        }
        else if (a == "--rain-lamps" && i + 1 < argc) scene.rain.lamp_light = std::string(argv[++i]) == "on";
        else if (a == "--rain-sound" && i + 1 < argc) scene.rain.sound = std::string(argv[++i]) == "on";
        else if (a == "--rain-sound-spatial" && i + 1 < argc) scene.rain.sound_spatial = std::string(argv[++i]) == "on";
        else if (a == "--drawn-shelter" && i + 1 < argc) scene.rain.drawn_shelter = std::string(argv[++i]) == "on";
        else if (a == "--wiper-sound" && i + 1 < argc) scene.rain.wiper_sound = std::string(argv[++i]) == "on";
        else if (a == "--glass-film" && i + 1 < argc) scene.rain.glass_film = std::string(argv[++i]) == "on";
        else if (a == "--throttle" && i + 1 < argc) scene.throttle = std::atof(argv[++i]);
        else if (a == "--brake" && i + 1 < argc) scene.brake = std::atof(argv[++i]);
        else if (a == "--steer" && i + 1 < argc) scene.steer = std::atof(argv[++i]);
        else if (a == "--steer-rate" && i + 1 < argc) scene.steer_rate = std::atof(argv[++i]);
        else if (a == "--pad-steering" && i + 1 < argc) {
            if (!openac::sim::read_pad_steering(argv[++i], scene.pad_steering)) {
                std::fprintf(stderr, "--pad-steering: name=number,... (%s)\n", openac::sim::pad_steering_text({}).c_str());
                return 2;
            }
        }
        else if (a == "--head-yaw" && i + 1 < argc) scene.head_yaw = headset.head_yaw = float(std::atof(argv[++i]));
        else if (a == "--report" && i + 1 < argc) scene.report = std::atof(argv[++i]);
        else if (a == "--place" && i + 1 < argc) scene.place = argv[++i];
        else if (a == "--drive-check" && i + 1 < argc) check.laps = std::max(std::atoi(argv[++i]), 1), checks = true;
        else if (a == "--together") check.together = true;
        else if (a == "--traffic-check") traffic_checks = true;
        else if (a == "--reference" && i + 1 < argc) reference.trace = argv[++i];
        else if (a == "--out" && i + 1 < argc) reference.out = argv[++i];
        else if (a == "--from" && i + 1 < argc) reference.from = std::atof(argv[++i]);
        else if (a == "--to" && i + 1 < argc) reference.to = std::atof(argv[++i]);
        else if (a == "--lanes" && i + 1 < argc) traffic_check.lanes = argv[++i];
        else if (a == "--traffic-seconds" && i + 1 < argc) traffic_check.seconds = std::atof(argv[++i]);
        else if (a == "--cars" && i + 1 < argc) check_cars = argv[++i];
        else if (a == "--trace") // (alone, or before another flag: each hit's last 5 s)
            check.trace = i + 1 < argc && argv[i + 1][0] != '-' ? std::atof(argv[++i]) : 5;
        else if (a == "--seed" && i + 1 < argc) check.seed = unsigned(std::atoi(argv[++i]));
        else if (a == "--race" && i + 1 < argc) scene.race_laps = std::max(std::atoi(argv[++i]), 0);
        else if (a == "--traffic") // (alone, or before another flag: as many as its density wants)
            scene.traffic.cars = i + 1 < argc && argv[i + 1][0] != '-' ? std::max(std::atoi(argv[++i]), 0) : openac::app::TrafficOptions::kAll;
        else if (a == "--traffic-lanes" && i + 1 < argc) scene.traffic.lanes = argv[++i];
        else if (a == "--free-roam") scene.free_roam = true;
        else if (a == "--transmission" && i + 1 < argc) scene.manual = std::string(argv[++i]) == "manual";
        else if ((a == "--abs" || a == "--tc") && i + 1 < argc) {
            const std::optional<openac::sim::Aid> aid = openac::sim::aid_named(argv[++i]);
            if (!aid) return std::fprintf(stderr, "%s takes off, factory or on\n", a.c_str()), 2;
            (a == "--abs" ? scene.aids.abs : scene.aids.traction_control) = *aid;
        }
        else if (a == "--tc-level" && i + 1 < argc) scene.aids.tc_level = std::clamp(std::atoi(argv[++i]), 0, 7);
        else if (a == "--stability" && i + 1 < argc) scene.aids.stability = std::clamp(std::atoi(argv[++i]), 0, 100);
        else if (a == "--stick-assist" && i + 1 < argc) scene.stick_assist = std::clamp(std::atoi(argv[++i]), 0, 100);
        else if (a == "--traffic-density" && i + 1 < argc) scene.traffic.density = argv[++i];
        else if (a == "--traffic-seed" && i + 1 < argc) scene.traffic.seed = unsigned(std::strtoul(argv[++i], nullptr, 10));
        else if (a == "--traffic-cars" && i + 1 < argc)
            for (std::string list = argv[++i]; !list.empty();) {
                const size_t comma = list.find(',');
                if (comma != 0) scene.traffic.kinds.push_back(list.substr(0, comma));
                list = comma == std::string::npos ? "" : list.substr(comma + 1);
            }
        else if (a == "--opponent" && i + 1 < argc) scene.opponents.push_back(openac::app::opponent_of(argv[++i]));
        else if (a == "--other-cars" && i + 1 < argc)
            std::sscanf(argv[++i], "%d,%d,%f", &scene.other_cars.nearest_level, &scene.other_cars.max_picture, &scene.other_cars.detail);
        else if (a == "--light-car" && i + 1 < argc) scene.light_car = std::string(argv[++i]) != "off";
        else if (a == "--build-lods" && i + 1 < argc) {
            // (what the launcher's job does, for checks)
            const std::string car = argv[++i];
            try {
                const auto t0 = std::chrono::steady_clock::now();
                const std::atomic<bool> stop{false};
                const openac::app::LodsBuilt b = openac::app::build_lods(car, scene.other_cars, [](float) {}, stop);
                std::printf("%s: %zu triangles to %zu, %d lower levels, %.1f s\n", car.c_str(), b.before, b.after, b.levels,
                            std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
                return 0;
            } catch (const std::exception& e) {
                std::fprintf(stderr, "%s: %s\n", car.c_str(), e.what());
                return 1;
            }
        }
        else if (a == "--full-grid" && i + 1 < argc) scene.other_cars.full_grid = std::clamp(float(std::atof(argv[++i])), 0.1f, 1.0f);
        else if (a == "--made-levels" && i + 1 < argc) {
            const std::string v = argv[++i];
            scene.other_cars.made_levels = v == "off" ? 0.0f : v == "on" ? 0.0007f : float(std::atof(v.c_str())) * 0.001f;
        } else if (a == "--other-drivers" && i + 1 < argc) scene.other_cars.drivers = std::clamp(std::atoi(argv[++i]), 0, 2);
        else if (a == "--heard" && i + 1 < argc) scene.heard = std::max(std::atoi(argv[++i]), 0);
        else if (a == "--host") scene.multiplayer.host = true;
        else if (a == "--connect" && i + 1 < argc) scene.multiplayer.connect = argv[++i];
        else if (a == "--join" && i + 1 < argc) scene.multiplayer.join = argv[++i];
        else if (a == "--no-lobby") scene.multiplayer.lobby = false;
        else if (a == "--relay") scene.multiplayer.relay_only = true;
        else if (a == "--lobby-wait") scene.multiplayer.lobby_wait = true;
        else if (a == "--start-with" && i + 1 < argc) scene.multiplayer.start_with = std::atoi(argv[++i]);
        else if (a == "--lobby-id" && i + 2 < argc) scene.multiplayer.lobby_id = argv[++i], scene.multiplayer.lobby_code = argv[++i];
        else if (a == "--lobby-url" && i + 1 < argc) scene.multiplayer.lobby_url = argv[++i];
        else if (a == "--port" && i + 1 < argc) scene.multiplayer.port = std::clamp(std::atoi(argv[++i]), 1, 65535);
        else if (a == "--players" && i + 1 < argc) scene.multiplayer.players = std::clamp(std::atoi(argv[++i]), 2, 8);
        else if (a == "--name" && i + 1 < argc) scene.multiplayer.name = argv[++i];
        else if (a == "--race-seed" && i + 1 < argc) scene.race_seed = unsigned(std::max(std::atoi(argv[++i]), 0));
        else if (a == "--strength" && i + 1 < argc) scene.strength = check.strength = std::clamp(std::atof(argv[++i]), 50.0, 100.0) / 100;
        else if (a == "--grid-wait" && i + 1 < argc) scene.grid_wait = std::max(std::atof(argv[++i]), 0.0);
        else if (a == "--field-threads" && i + 1 < argc) scene.field_threads = std::atoi(argv[++i]);
        else if (a == "--glide" && i + 1 < argc) scene.glide = float(std::atof(argv[++i]));
        else if (a == "--follow" && i + 1 < argc) scene.follow = float(std::atof(argv[++i]));
        else if (a == "--sound-out" && i + 1 < argc) scene.sound_out = argv[++i];
        else if (a == "--sound-trace" && i + 1 < argc) scene.sound_trace = argv[++i];
        else if (a == "--feel-trace" && i + 1 < argc) scene.feel_trace = argv[++i];
        else if (a == "--frame-rate" && i + 1 < argc) scene.frame_rate = std::atof(argv[++i]);
        else if (a == "--cam" && i + 1 < argc) scene.camera = vec3(argv[++i]);
        else if (a == "--look" && i + 1 < argc) scene.look_at = vec3(argv[++i]);
        else if (a == "--cam-to" && i + 1 < argc) scene.camera_to = vec3(argv[++i]);
        else if (a == "--cam-speed" && i + 1 < argc) scene.camera_speed = float(std::atof(argv[++i]));
        else if (a == "--sweep" && i + 1 < argc) scene.sweep = argv[++i];
        else if (a == "--views" && i + 1 < argc) headset.views = std::atoi(argv[++i]);
        else if (a == "--msaa" && i + 1 < argc) scene.msaa = headset.msaa = std::atoi(argv[++i]);
        else if (a == "--size" && i + 1 < argc) sized = std::sscanf(argv[++i], "%dx%d", &scene.width, &scene.height) == 2;
        else if (a == "--taa") {
            scene.taa = headset.taa = true;
            if (i + 1 < argc && std::string(argv[i + 1]) == "auto") headset.taa_auto = true, ++i;
        } else if (a == "--taa-auto") scene.taa = headset.taa = headset.taa_auto = true;
        else if (a == "--taa-car") scene.taa_car = headset.taa_car = true;
        else if (a == "--no-taa-car") scene.taa_car = headset.taa_car = false;
        else if (a == "--no-mirror-taa") scene.taa_mirrors = headset.taa_mirrors = false;
        else if (a == "--mirror-msaa" && i + 1 < argc) scene.mirror_msaa = headset.mirror_msaa = std::atoi(argv[++i]) > 1 ? 2 : 1;
        else if (a == "--render-scale" && i + 1 < argc) scene.render_scale = headset.render_scale = std::clamp(float(std::atof(argv[++i])), 0.25f, 1.5f);
        else if (a == "--sharpening" && i + 1 < argc) ++i; // (an older args.txt's: the compositor's, no longer asked for)
        else if (a == "--shot-count" && i + 1 < argc) scene.shot_count = std::max(std::atoi(argv[++i]), 1);
        else if (a == "--taa-soft") scene.taa_sharp = headset.taa_sharp = false;
        else if (a == "--taa-blend" && i + 1 < argc)
            scene.taa_blend = headset.taa_blend = std::clamp(float(std::atof(argv[++i])), 0.01f, 1.0f);
        else if (a == "--taa-spread" && i + 1 < argc)
            scene.taa_spread = headset.taa_spread = std::clamp(float(std::atof(argv[++i])), 0.0f, 1.0f);
        else if ((a == "--texture-bias" || a == "--taa-bias") && i + 1 < argc)
            scene.texture_bias = headset.texture_bias = std::clamp(float(std::atof(argv[++i])), -2.0f, 1.0f);
        else if (a == "--taa-share-speed" && i + 1 < argc) headset.taa_share_speed = std::clamp(float(std::atof(argv[++i])), 0.0f, 100.0f);
        else if (a == "--taa-box-falloff" && i + 1 < argc) headset.taa_box_falloff = std::clamp(float(std::atof(argv[++i])), 0.0f, 4.0f);
        else if (a == "--taa-clip") headset.taa_clip = true;
        else if (a == "--no-taa-clip") headset.taa_clip = false;
        else if (a == "--taa-sharpen" && i + 1 < argc) headset.taa_sharpen = std::clamp(float(std::atof(argv[++i])), 0.0f, 1.0f);
        else if (a == "--taa-sharpen-fixed") headset.taa_sharpen_by_size = false;
        else if (a == "--compositor-sharpen" && i + 1 < argc) headset.compositor_sharpen = std::clamp(std::atoi(argv[++i]), 0, 2);
        else if (a == "--taa-clamp" && i + 1 < argc)
            scene.taa_clamp = headset.taa_clamp = std::clamp(float(std::atof(argv[++i])), 0.0f, 10.0f);
        else if (a == "--shader-cache" && i + 1 < argc) scene.shader_cache = headset.shader_cache = argv[++i];
        else if (a == "--anisotropy" && i + 1 < argc) scene.anisotropy = headset.anisotropy = std::atoi(argv[++i]);
        else if (a == "--foveation" && i + 1 < argc) headset.foveation = std::atoi(argv[++i]);
        else if (a == "--space-warp") headset.space_warp = true;
        else if (a == "--half-rate") headset.half_rate = true;
        else if (a == "--warp-head-only") headset.warp_head_only = true;
        else if (a == "--loading-hold" && i + 1 < argc) headset.loading_hold = std::atof(argv[++i]);
        else if (a == "--record-races" && i + 1 < argc) races = argv[++i]; // on, off or a folder
        else if (a == "--fade-sky" && i + 1 < argc) headset.fade_sky = std::string(argv[++i]) != "off";
        else if (a == "--exit-after" && i + 1 < argc) headset.exit_after = std::atof(argv[++i]);
        else if (a == "--frames" && i + 1 < argc) headset.frames = std::atoi(argv[++i]);
        else if (a == "--copies" && i + 1 < argc) headset.copies = std::atoi(argv[++i]);
        else if (a == "--gpu-time") headset.gpu_time = true;
        else if (a == "--gpu-parts") headset.gpu_parts = true;
        else if (a == "--lights-per-tile" && i + 1 < argc) scene.lights_per_tile = headset.lights_per_tile = std::atoi(argv[++i]);
        else if (a == "--lights-draw" && i + 1 < argc) scene.lights_draw = headset.lights_draw = std::atoi(argv[++i]);
        else if (a == "--mirror-lights" && i + 1 < argc) headset.mirror_lights = std::atoi(argv[++i]);
        else if (a == "--still-head") headset.still_head = true;
        else if (a == "--head-turn" && i + 1 < argc) headset.head_turn = float(std::atof(argv[++i]));
        else if (a == "--head-move" && i + 1 < argc) headset.head_move = float(std::atof(argv[++i]));
        else if (a == "--head-rise" && i + 1 < argc) headset.head_rise = float(std::atof(argv[++i]));
        else if (a == "--still-world" && i + 1 < argc) headset.still_world = std::atoi(argv[++i]);
        else if (a == "--lights-low" && i + 1 < argc) headset.lights_low = std::string(argv[++i]) != "off";
        else if (a == "--low-forms" && i + 1 < argc) headset.low_forms = std::string(argv[++i]) != "whole";
        else if (a == "--specialize" && i + 1 < argc) headset.specialized = std::string(argv[++i]) != "off";
        else if (a == "--lights-low-share" && i + 1 < argc) headset.lights_low_share = float(std::atof(argv[++i]));
        else if (a == "--ground-lights" && i + 1 < argc) {
            const char* v = argv[++i];
            int levels = 0, size = 512;
            float half = 32;
            std::sscanf(v, "%d,%d,%f", &levels, &size, &half);
            headset.ground_levels = levels, headset.ground_size = size, headset.ground_half = half;
        } else if (a == "--ground-test" && i + 1 < argc) headset.ground_test = float(std::atof(argv[++i]));
        else if (a == "--ground-rows" && i + 1 < argc) headset.ground_rows = float(std::atof(argv[++i]));
        else if (a == "--ground-enabled" && i + 1 < argc) headset.ground_lights = std::string(argv[++i]) != "off";
        else if (a == "--ground-show") headset.ground_show = true;
        else if (a == "--motion-centre" && i + 1 < argc) headset.motion_centre = std::string(argv[++i]) == "on";
        else if (a == "--motion-foliage" && i + 1 < argc) headset.motion_foliage = float(std::atof(argv[++i]));
        else if (a == "--join-draws" && i + 1 < argc) scene.join_draws = headset.join_draws = std::strcmp(argv[++i], "on") == 0;
        else if (a == "--lights-low-car" && i + 1 < argc) headset.lights_low_car = std::strcmp(argv[++i], "off") != 0;
        else if (a == "--lights-low-fine" && i + 1 < argc) {
            const char* v = argv[++i];
            int x = 1, y = 1;
            if (std::sscanf(v, "%dx%d", &x, &y) != 2) x = 1, y = std::atoi(v);
            headset.lights_low_fine[0] = std::clamp(x, 1, 4), headset.lights_low_fine[1] = std::clamp(y, 1, 4);
        }
        else if (a == "--lights-low-top" && i + 1 < argc) headset.lights_low_top = float(std::atof(argv[++i]));
        else if (a == "--lights-car" && i + 1 < argc) headset.lights_car = std::atoi(argv[++i]);
        else if (a == "--lights-cull-draws" && i + 1 < argc) headset.lights_cull_draws = std::strcmp(argv[++i], "on") == 0;
        else if (a == "--cars-first" && i + 1 < argc) headset.cars_first = std::strcmp(argv[++i], "on") == 0;
        else if (a == "--lights-bound" && i + 1 < argc) headset.lights_bound = std::strcmp(argv[++i], "on") == 0;
        else if (a == "--lights-ground-cull" && i + 1 < argc) headset.lights_ground_cull = std::strcmp(argv[++i], "on") == 0;
        else if (a == "--lights-own-depth") headset.lights_own_depth = true;
        else if (a == "--lights-scale" && i + 1 < argc) headset.lights_scale = std::clamp(float(std::atof(argv[++i])), 1.0f, 4.0f);
        else if (a == "--no-shadows") scene.shadows = headset.shadows = false;
        else if (a == "--dark-shadows" && i + 1 < argc) scene.dark_shadows = headset.dark_shadows = std::string(argv[++i]) == "on";
        else if (a == "--moon-shadows" && i + 1 < argc) scene.moon_shadows = headset.moon_shadows = std::string(argv[++i]) != "off";
        else if (a == "--light-shadows" && i + 1 < argc) scene.light_shadows = headset.light_shadows = std::string(argv[++i]) != "off";
        else if (a == "--shadow-reach" && i + 1 < argc) {
            float* r = scene.shadow_reach;
            if (std::sscanf(argv[++i], "%f,%f,%f", &r[0], &r[1], &r[2]) != 3 || !(r[0] > 0 && r[1] > r[0] && r[2] > r[1])) r[0] = 0;
            std::copy(r, r + 3, headset.shadow_reach);
        } else if (a == "--others-shadows" && i + 1 < argc) scene.others_shadows = headset.others_shadows = float(std::atof(argv[++i]));
        else if (a == "--wet-lamps" && i + 1 < argc) scene.wet_lamps = headset.wet_lamps = std::clamp(std::atoi(argv[++i]), 0, 1024);
        else if (a == "--reflection-proxy" && i + 1 < argc)
            scene.reflection_proxy = headset.reflection_proxy = std::clamp(float(std::atof(argv[++i])), 0.0f, 1000.0f);
        else if (a == "--reflection-size" && i + 1 < argc) scene.reflection_size = headset.reflection_size = std::clamp(std::atoi(argv[++i]), 0, 1024);
        else if (a == "--grass" && i + 1 < argc) scene.grass = headset.grass = std::strcmp(argv[++i], "off") != 0;
        else if (a == "--draw-distance" && i + 1 < argc) scene.draw_nearest = headset.draw_nearest = std::strcmp(argv[++i], "ac") != 0;
        else if (a == "--reflection-faces" && i + 1 < argc) scene.reflection_faces = headset.reflection_faces = std::clamp(std::atoi(argv[++i]), 1, 6);
        else if (a == "--mirror-size" && i + 1 < argc) scene.mirror_size = headset.mirror_size = std::clamp(std::atoi(argv[++i]), 0, 4096);
        else if (a == "--no-mirrors") scene.mirrors = headset.mirrors = false;
        else if (a == "--lock-warning" && i + 1 < argc) ++i; // (a setting no longer offered: a saved one let go)
        else if (const std::string next = i + 1 < argc ? argv[i + 1] : "";
                 const int took = openac::feel::read_haptic_arg(headset.haptics, a, i + 1 < argc ? &next : nullptr))
            i += took - 1;
        else if (a == "--tutorial-always") headset.tutorial_always = true;
        else if (a == "--tutorial-seen") headset.tutorial_seen = true;
        else if (a == "--shift-tutorial-seen") headset.shift_tutorial_seen = true;
        else if (a == "--other-hand" && i + 1 < argc) headset.other_hand = std::clamp(float(std::atof(argv[++i])), 0.0f, 1.0f);
        else if (a == "--steer-push-hz" && i + 1 < argc) headset.steer_push_hz = std::clamp(float(std::atof(argv[++i])), 55.0f, 200.0f);
        else if (a == "--mirror-perspective") scene.mirror_perspective = headset.mirror_perspective = true;
        else if (a == "--mirror-stereo") headset.mirror_stereo = true;
        else if (a == "--dynamic-resolution") headset.dynamic_resolution = true;
        else if (a == "--dynamic-check") headset.dynamic_resolution = headset.dynamic_check = true;
        else if (a == "--dynamic-upscale") headset.dynamic_upscale = true;
        else if (a == "--no-dynamic-upscale") headset.dynamic_upscale = false;
        else if (a == "--least-resolution" && i + 1 < argc) headset.dynamic_least = std::clamp(std::atoi(argv[++i]), 50, 100);
        else if (a == "--dynamic-least" && i + 1 < argc) ++i; // (an older args.txt's: its default of then, not the player's choice)
        else if (a == "--dynamic-hold" && i + 1 < argc) headset.dynamic_resolution = true, headset.dynamic_hold = std::clamp(std::atoi(argv[++i]), 0, 100);
        else if (a == "--saved-dynamic-hold" && i + 1 < argc) headset.dynamic_hold = std::clamp(std::atoi(argv[++i]), 0, 100);
        else if (a == "--taa-auto-check") scene.taa = headset.taa = headset.taa_auto_check = true;
        else if (a == "--no-warp-edges") scene.motion_edges = headset.space_warp_edges = false;
        else if (a == "--warp-edges") scene.motion_edges = headset.space_warp_edges = true;
        else if (a == "--warp-near-only") scene.motion_near_only = headset.space_warp_near_only = true;
        else if (a == "--warp-margin" && i + 1 < argc) scene.motion_margin = headset.space_warp_margin = std::clamp(std::atoi(argv[++i]), 1, 8);
        else if (a == "--warp-reach" && i + 1 < argc)
            scene.motion_reach = headset.space_warp_reach = std::clamp(float(std::atof(argv[++i])), 0.0f, 2.0f);
        else if (a == "--warp-limit" && i + 1 < argc)
            scene.motion_limit = headset.space_warp_limit = std::clamp(float(std::atof(argv[++i])), 0.0f, 64.0f);
        else if (a == "--shot" && i + 1 < argc) shot = argv[++i];
        else if (a == "--menu-shot" && i + 1 < argc) menu_shot_out = argv[++i];
        else if (a == "--pause-shot" && i + 1 < argc) pause_shot_out = argv[++i];
        else if (a == "--pause" && i + 1 < argc) scene.pause = headset.pause = argv[++i];
        else if (a == "--point" && i + 1 < argc) {
            std::array<float, 2> at{0.5f, 0.5f};
            std::sscanf(argv[++i], "%f,%f", &at[0], &at[1]);
            headset.point = at;
        } else if (a == "--laps" && i + 1 < argc) laps = argv[++i];
        else if (a == "--shot-panel" && i + 1 < argc) headset.shot_panel = argv[++i];
        else if (a == "--shot-frame" && i + 1 < argc) shot_frame = std::atoi(argv[++i]);
        else if (a == "--shot-motion" && i + 1 < argc) scene.shot_motion = argv[++i];
        else if (a == "--unpack" && i + 1 < argc) unpack_to = argv[++i];
        else if (a == "--import-track" && i + 1 < argc) import_from = argv[++i];
        else if (a == "--cell" && i + 1 < argc) import_cell = float(std::atof(argv[++i]));
        else if (a == "--cell-levels" && i + 1 < argc) {
            const char* v = argv[++i];
            import_levels = std::strcmp(v, "off") != 0;
            scene.cell_levels = !import_levels ? 0 : std::strcmp(v, "on") == 0 ? -1 : std::max(std::atoi(v), 1);
        }
        else if (a == "--for-headset") for_headset = true;
        else if (a == "--pack" && i + 1 < argc) import_pack = scene.pack = argv[++i];
        else if (a == "--from-pack") from_pack = true;
        else if (a == "--stream") from_pack = scene.stream = true;
        else if (a == "--models") scene.models = true;
        else if (a == "--draw-limit" && i + 1 < argc) scene.draw_limit = float(std::atof(argv[++i]));
        else if (a == "--blocks" && i + 1 < argc) scene.blocks = std::string(argv[++i]) != "off";
        else if (a == "--nodes") nodes = true;
        else if (a == "--bank" && i + 1 < argc) bank_path = argv[++i];
        else if (a == "--bank-values" && i + 1 < argc) bank_values = argv[++i];
        else if (a == "--mute") scene.sound = false, headset.sound = false;
        else if (a == "--sound-sweep" && i + 2 < argc) sweep_car = argv[++i], sweep_out = argv[++i];
        else if (a == "--sound-from" && i + 3 < argc) from.telemetry = argv[++i], from.car = argv[++i], from.out = argv[++i];
        else if (a == "--from-wall" && i + 1 < argc) from.start = std::atof(argv[++i]);
        else if (a == "--listen-at" && i + 1 < argc) from.placed = std::sscanf(argv[++i], "%f,%f,%f", &from.at[0], &from.at[1], &from.at[2]) == 3;
        else if (a == "--listen-right" && i + 1 < argc) std::sscanf(argv[++i], "%f,%f,%f", &from.right[0], &from.right[1], &from.right[2]);
        else if (a == "--seconds" && i + 1 < argc) from.seconds = std::atof(argv[++i]);
        else if (a == "--levels" && i + 1 < argc) from.levels = scene.sound_levels = argv[++i];
        else if (a == "--hold-parameters" && i + 1 < argc) from.held = argv[++i];
        else if (a == "--sweep-rpm" && i + 1 < argc) sweep_top = std::strtof(argv[++i], nullptr);
        else if (a == "--sound-hold" && i + 1 < argc) std::sscanf(argv[++i], "%f,%f", &hold_rpm, &hold_throttle);
        else if (a == "--cockpit") scene.cockpit = true;
        else if (a == "--fov" && i + 1 < argc) scene.fov = float(std::atof(argv[++i]));
        else if (a == "--no-hud") headset.hud = false, scene.hud = false;
        else if (openac::app::read_debug_hud_arg(a, headset.debug_hud)) {}
        else if (a == "--hud-check") scene.hud_check = headset.hud_check = true;
        else if (a == "--refresh" && i + 1 < argc) headset.refresh_hz = std::atoi(argv[++i]);
        else if (a == "--eye-scale" && i + 1 < argc) headset.eye_scale = float(std::atof(argv[++i]));
        else if (a == "--wheel-degrees" && i + 1 < argc) headset.wheel_degrees = std::clamp(std::atoi(argv[++i]), 90, 360);
        else if (a == "--max-picture" && i + 1 < argc) max_picture = std::atoi(argv[++i]);
        else if (a == "--help" || a == "-h") {
            std::printf("%s", kUsage);
            return 0;
        } else if (path.empty() && a.rfind("--", 0) != 0) path = a; // (an option there was once is left alone)
        // The launcher's own arguments aside, what it is given goes to every drive it starts.
        if (a != "--launcher" && a != "--content" && a != "--screen" && a != "--panel" && a != "--click" && a != "--no-base-files" &&
            a != "--headset" && a != "--steam-state" && a != "--lobby-state" && a != "--update-state" && a != "--shaders-share")
            launcher.drive.insert(launcher.drive.end(), argv + first, argv + i + 1);
    }
    if (weather_look) openac::app::use_weather_look(*weather_look, scene.look, scene.clouds, scene.rain, scene.made);
    if (!reference.trace.empty()) {
        reference.track = scene.track, reference.layout = scene.layout, reference.car = scene.car, reference.aids = scene.aids;
        if (reference.out.empty()) reference.out = reference.trace + ".ours.csv";
        return openac::app::reference_replay(reference);
    }
    if (traffic_checks) {
        traffic_check.track = scene.track, traffic_check.layout = scene.layout;
        return openac::app::traffic_check(traffic_check);
    }
    if (checks) {
        check.track = scene.track, check.layout = scene.layout;
        const std::filesystem::path cars = std::filesystem::path(scene.track).lexically_normal() / ".." / ".." / "cars";
        if (check_cars == "all") {
            std::error_code e;
            for (const auto& d : std::filesystem::directory_iterator(cars, e))
                if (d.is_directory()) check.cars.push_back(d.path().string());
            std::sort(check.cars.begin(), check.cars.end());
        } else {
            for (size_t at = 0; at <= check_cars.size();) {
                const size_t end = std::min(check_cars.find(',', at), check_cars.size());
                if (end > at) check.cars.push_back((cars / check_cars.substr(at, end - at)).string());
                at = end + 1;
            }
        }
        return openac::app::drive_check(check) == 0 ? 0 : 1;
    }
    if (!import_from.empty()) {
        openac::stream::PackOptions po;
        po.cell = import_cell;
        if (!import_levels) po.level_distances.clear();
        po.csp_configs = openac::configs::default_folder();
        if (for_headset) po.astc = true, po.originals = false, po.max_picture = gt3r::u32(std::min(max_picture, 2048));
        return import_track(import_from, po, import_pack);
    }
    if (from_pack && scene.pack.empty() && !scene.track.empty()) scene.pack = openac::stream::track_pack_path(scene.track);
    if (!pause_shot_out.empty()) return openac::app::pause_shot(pause_shot_out, launcher.screen, launcher.headset, scene.width, scene.height);
    // Nothing to open: the launcher.
    const bool nothing = path.empty() && scene.track.empty() && scene.car.empty() && bank_path.empty() && from.telemetry.empty() && sweep_car.empty();
    if (to_launcher || nothing) {
        launcher.program = argv[0], launcher.shot = shot;
        if (!shot.empty() && sized) launcher.width = scene.width, launcher.height = scene.height;
        return openac::app::run_launcher(launcher);
    }
    if (!scene.track.empty()) {
        scene.shot = shot;
        scene.shot_frame = shot_frame;
        if (!scene.car.empty() || !path.empty()) scene.car = scene.car.empty() ? path : scene.car;
        openac::app::DriveOptions d;
        d.track = scene.track, d.layout = scene.layout, d.pack = scene.pack, d.stream = scene.stream, d.cell_levels = scene.cell_levels, d.draw_limit = scene.draw_limit, d.blocks = scene.blocks, d.models = scene.models, d.car = scene.car, d.skin = scene.skin, d.place = scene.place, d.glide = scene.glide, d.follow = scene.follow;
        d.weather = scene.weather, d.made = scene.made, d.fog_km = scene.fog_km, d.wind = scene.wind, d.wind_heading = scene.wind_heading, d.storm = scene.storm, d.storm_strike = scene.storm_strike, d.hours = scene.hours, d.time_speed = scene.time_speed, d.changes = scene.changes, d.look = scene.look, d.light_levels = scene.light_levels;
        d.cloud_seed = scene.cloud_seed, d.clouds = scene.clouds, d.rain = scene.rain, d.pad_steering = scene.pad_steering, d.game = scene.game;
        d.traffic = scene.traffic, d.free_roam = scene.free_roam, d.manual = scene.manual, d.aids = scene.aids, d.stick_assist = scene.stick_assist;
#if defined(SDL_PLATFORM_ANDROID)
        if (xr) {
            const auto prefs = openac::launcher::read_preferences(openac::launcher::preferences_file());
            const auto it = prefs.pad_by_car.find(openac::app::base_name(d.car));
            if (it != prefs.pad_by_car.end()) d.custom_pad_steering = openac::sim::read_pad_steering(it->second, d.pad_steering);
        }
#endif
        d.race_laps = scene.race_laps, d.opponents = scene.opponents, d.other_cars = scene.other_cars, d.light_car = scene.light_car, d.field_threads = scene.field_threads, d.race_seed = scene.race_seed, d.strength = scene.strength, d.grid_wait = scene.grid_wait, d.heard = scene.heard;
        // In the lobby first, as the launcher will be (lobby_wait_cli.h).
        if (scene.multiplayer.lobby_wait && (scene.multiplayer.host || !scene.multiplayer.join.empty()) &&
            !openac::app::wait_in_lobby(scene.multiplayer, openac::app::base_name(scene.track), scene.layout,
                                        scene.race_laps > 0))
            return 1;
        d.multiplayer = scene.multiplayer;
        d.max_picture = max_picture;
        // A player's drive, not a check's: the best laps are kept.
        const bool check = !shot.empty() || scene.report > 0 || scene.throttle > 0 || scene.steer != 0 || scene.steer_rate != 0 || headset.frames > 0;
        if (laps.empty() && !check && !openac::user_data_folder().empty()) laps = openac::user_data_folder() + "/laps";
        scene.laps = d.laps = laps;
        // And, in a build with the debug panel, its races as driven (its Record races), a check's into the folder it names. A
        // release records none, whatever it is told.
#if defined(OPENAC_DEBUG_PANEL)
        if (races == "off" || (xr && races.empty())) headset.record_races = scene.record_races = false;
        if (races == "on" || races == "off" || races.empty())
            races = !check && !openac::user_data_folder().empty() ? openac::user_data_folder() + "/races" : "";
#else
        races.clear();
#endif
        scene.races = d.races = races;
        if (!menu_shot_out.empty()) return menu_shot(d, menu_shot_out);
        if (!xr) return openac::app::run_scene(scene);
        d.torque_levels = true; // (the controllers' steering push)
        if (headset.shader_cache.empty()) headset.shader_cache = openac::app::shader_cache_file();
        if (headset.shader_cache == "off") headset.shader_cache.clear();
        headset.shot = shot;
        headset.shot_frame = shot_frame;
        headset.shot_count = scene.shot_count;
        headset.throttle = scene.throttle, headset.steer = scene.steer;
#if defined(SDL_PLATFORM_ANDROID)
        headset.remember = [](const openac::app::DriveOptions& to, const openac::app::HeadsetOptions& h) {
            openac::app::save_args(openac::app::with_headset(openac::app::with_debug_drive(openac::app::with_drive(openac::app::saved_args(), to, false), to), h));
            openac::launcher::remember_car_assists(openac::app::base_name(to.car), {to.aids.traction_control, to.aids.tc_level, to.aids.stability, to.aids.abs, to.manual, to.stick_assist});
            openac::app::remember_session_weather(to);
        };
#endif
        bool left = false;
        headset.leave = [&left] { left = true; };
        // In the headset the reflection map is 256 texels a side, whatever was asked (the pause menu has no setting for it;
        // the debug panel can still change it): 128 and 512 looked alike on the Quest, 512 cost more.
        // The selected reflection size is persisted; do not override it on every drive.
        const int status = openac::app::run_headset_drive(d, headset);
#if defined(SDL_PLATFORM_ANDROID)
        // The launcher again, to say why (its own process is gone).
        const auto back = [](const std::string& why) {
            if (!openac::app::launched()) return;
            openac::app::leave_drive_error(why);
            openac::app::open_launcher_activity();
        };
        if (status == openac::app::kDriveUnread) back("The drive did not start: its car or track cannot be read (open-ac.log says why).");
        else if (status != 0) back("The drive did not start in the headset (open-ac.log says why).");
        else if (left) openac::app::open_launcher_activity();
#endif
        return status == 0 ? 0 : 1;
    }
    if (!bank_path.empty()) return list_bank(bank_path, bank_values);
    if (!from.telemetry.empty()) {
        from.trace = scene.sound_trace;
        return openac::app::sound_from(from);
    }
    if (!sweep_car.empty()) return sound_sweep(sweep_car, sweep_out, sweep_top, hold_rpm, hold_throttle);
    if (path.empty()) {
        std::fprintf(stderr, "%s", kUsage);
        return 2;
    }
    if (!unpack_to.empty()) return unpack(path, unpack_to);

    const std::string kn5_path = gt3r::host_is_directory(path) ? model_in(path) : path;
    const auto bytes = kn5_path.empty() ? std::nullopt : gt3r::read_host_file(kn5_path);
    if (!bytes) {
        std::fprintf(stderr, "no model at %s\n", path.c_str());
        return 1;
    }
    if (nodes) {
        try {
            const ac::Kn5 kn5 = ac::Kn5::parse(*bytes, false);
            std::vector<int> depth(kn5.nodes.size(), 0);
            for (size_t i = 0; i < kn5.nodes.size(); ++i) {
                const ac::Kn5::Node& n = kn5.nodes[i];
                if (n.parent >= 0) depth[i] = depth[size_t(n.parent)] + 1;
                const std::array<float, 16> w = kn5.world(int(i));
                std::printf("%*s%s%s%s", depth[i] * 2, "", n.name.c_str(), n.active ? "" : " (inactive)",
                            n.kind == ac::Kn5::Node::Transform ? "" : n.kind == ac::Kn5::Node::Mesh ? " [mesh]" : " [skinned]");
                if (n.kind == ac::Kn5::Node::Transform)
                    std::printf("  at (%.3f, %.3f, %.3f) x axis (%.2f, %.2f, %.2f) z axis (%.2f, %.2f, %.2f)", double(w[12]), double(w[13]),
                                double(w[14]), double(w[0]), double(w[1]), double(w[2]), double(w[8]), double(w[9]), double(w[10]));
                else if (n.material < kn5.materials.size()) {
                    const ac::Kn5::Material& mt = kn5.materials[n.material];
                    std::printf("  %zu triangles, %s (%s, blend %d%s)", n.indices.size() / 3, mt.name.c_str(), mt.shader.c_str(), int(mt.blend),
                                mt.alpha_tested ? ", alpha tested" : "");
                    if (const auto t = mt.textures.find("txDiffuse"); t != mt.textures.end()) std::printf(" %s", t->second.c_str());
                    if (n.lod_in != 0 || n.lod_out != 0) std::printf(", drawn %.0f..%.0f m", double(n.lod_in), double(n.lod_out));
                    if (!n.visible) std::printf(", not visible");
                    if (!n.renderable) std::printf(", not renderable");
                    if (n.layer != 0) std::printf(", layer %u", n.layer);
                }
                std::printf("\n");
            }
            std::printf("materials:\n");
            for (const ac::Kn5::Material& mt : kn5.materials) {
                std::printf("  %s (%s, blend %d%s):", mt.name.c_str(), mt.shader.c_str(), int(mt.blend), mt.alpha_tested ? ", alpha tested" : "");
                for (const auto& [k, v] : mt.values) std::printf(" %s=%g", k.c_str(), double(v[0]));
                for (const auto& [slot, tex] : mt.textures) std::printf(" %s:%s", slot.c_str(), tex.c_str());
                std::printf("\n");
            }
        } catch (const std::exception& e) {
            std::fprintf(stderr, "%s: %s\n", kn5_path.c_str(), e.what());
            return 1;
        }
        return 0;
    }
    std::vector<std::string> notes;
    gt3r::scene::Model model;
    try {
        model = ac::kn5_model(ac::Kn5::parse(*bytes), {}, notes);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s: %s\n", kn5_path.c_str(), e.what());
        return 1;
    }
    for (const std::string& n : notes) std::printf("note: %s\n", n.c_str());
    const render::ModelStats st = render::model_stats(model);
    std::printf("%s: %zu meshes, %zu triangles, %zu textures\n", file_name(kn5_path).c_str(), st.meshes, st.triangles, st.textures);
    if (xr) {
        headset.shot = shot;
        headset.shot_frame = shot_frame;
        headset.shot_count = scene.shot_count;
        return openac::app::run_headset(model, headset);
    }

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Window* window = SDL_CreateWindow("open-ac", 1280, 720, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!window) {
        std::fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
        return 1;
    }
    std::unique_ptr<render::GpuContext> gpu = render::GpuContext::create(window, render::GpuOptions{});
    if (!gpu) {
        std::fprintf(stderr, "no GPU device: %s\n", SDL_GetError());
        return 1;
    }
    int status = 0;
    {
        render::View3D view(*gpu);
        render::GpuModel gpu_model(*gpu, model);
        render::OrbitCamera camera;
        camera.frame(model.bounds_min, model.bounds_max);
        render::DrawOptions options;
        render::DrawItem item;
        item.model = &gpu_model;
        const std::vector<render::DrawItem> items{item};
        SDL_Renderer* r = gpu->renderer2d();
        Uint64 last = SDL_GetTicksNS();
        for (int frame = 0;; ++frame) {
            bool quit = false;
            for (SDL_Event e; SDL_PollEvent(&e);) {
                if (e.type == SDL_EVENT_QUIT) quit = true;
                else camera.handle_event(e);
            }
            if (quit) break;
            const Uint64 now = SDL_GetTicksNS();
            camera.update(gt3r::PadState{}, double(now - last) * 1e-9);
            last = now;
            int w = 0, h = 0;
            SDL_GetCurrentRenderOutputSize(r, &w, &h);
            SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
            SDL_RenderClear(r);
            view.draw(r, SDL_FRect{0, 0, float(w), float(h)}, camera, items, options);
            SDL_RenderPresent(r);
            gpu->frame_presented();
            if (!shot.empty() && frame >= shot_frame) {
                std::vector<gt3r::u32> rgba;
                int pw = 0, ph = 0;
                if (!view.read_picture(rgba, pw, ph) ||
                    !gt3r::write_host_file(shot, gt3r::encode_png(gt3r::u32(pw), gt3r::u32(ph), rgba))) {
                    std::fprintf(stderr, "the picture cannot be written to %s\n", shot.c_str());
                    status = 1;
                }
                break;
            }
        }
    }
    gpu.reset();
    SDL_DestroyWindow(window);
    SDL_Quit();
    return status;
}
