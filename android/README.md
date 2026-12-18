# The Meta Quest app

open-ac for Meta Quest 3 (and 2, Pro, 3S), arm64: drives a car of your Assetto Corsa install on one of its tracks from
the driver's seat (docs/DRIVING.md "In a headset"). It drives what you put in the headset's open-ac folder. The app's icon opens the
launcher (docs/LAUNCHER.md), a panel in the headset's home; Drive turns it immersive (OpenXR). In the drive, the left
controller's menu button opens the pause screen (docs/PAUSE.md), whose Exit (after End session's results) goes back.

## Two activities

A hybrid app, as Meta calls it (Horizon OS 69 or later): `LauncherActivity`, a resizable 2D panel (category
`com.oculus.intent.category.2D`, 1024 x 640 dp), and `OpenAcActivity`, immersive (`com.oculus.intent.category.VR`).
- Each has its own process: SDL's Android glue and the native app hold one activity a process. Both run `libmain.so`;
  the launcher's activity passes it `--launcher`.
- To the drive: the launcher writes the session into `args.txt`, keeping the headset's settings there, starts the
  immersive activity and ends.
- Back: the drive starts the headset's home with the panel as a pending intent in its extra
  `extra_launch_in_home_pending_intent`, and ends. Closed from the headset's own menu, the drive opens nothing: SDL's
  quit ends its frame loop (the runtime need not end the session), and the process ends once the native app has
  returned (`AppActivity.main`), else its sound went on unseen.

## Building

In the `melee-xr` distrobox (`source ~/projects/xr-toolchain/env.sh`: the Android SDK with NDK 27.0.12077973 and CMake
3.22.1, JDK 17):

```bash
android/fetch-sdl.sh
cd android && ./gradlew assembleDebug
```

`fetch-sdl.sh` checks out SDL at the commit the engine pins for VR builds
(`engine/revisited-engine/cmake/Dependencies.cmake`) into `android/third_party/SDL-xr` and applies the engine's
patches for those builds (multiview render passes among them). That one tree gives both SDL's Java glue and the native
library. The top-level `CMakeLists.txt` builds the app as `libmain.so` (with `GT3R_XR`), which SDL's activity
(`org.openac.app.AppActivity`) loads; the Khronos OpenXR loader comes from its Maven package. The native code is
built optimized with debug info in debug APKs too. The APK is `app/build/outputs/apk/debug/app-debug.apk`,
application id `org.openac.app`.

## Putting it on a headset

The headset in developer mode, on USB (`adb devices` lists it):

```bash
tools/quest.sh install
tools/quest.sh push ~/.local/share/Steam/steamapps/common/assettocorsa abarth500 magione
tools/quest.sh launcher
```

`push` copies the car's and the track's folders to the open-ac folder, `/sdcard/Documents/open-ac/cars` and `tracks`
in the headset's storage. The game's own files the drive reads beside them go to the app's storage, in the install's layout
(`Android/data/org.openac.app/files/assettocorsa/`): `system/data/surfaces.ini`, the weathers (`content/weather`), the
cloud pictures (`content/texture/clouds/cloud*C.dds`), the fonts the cars' readouts use (`content/fonts`), the common
sound bank (`content/sfx/common.bank` and `GUIDs.txt`, which also names each car's events) and the sound levels
(`cfg/audio.ini`); the drive reads them there (`--game`, src/openac/base/game_folder.h). Nothing else reads them, and
they stay on the headset. The app's icon is
in the headset's library (Unknown Sources). Without `args.txt`, a drive started without the launcher is the first car
on the first track there, by name, with pictures at most 2048 pixels a side and a new install's settings
(docs/PAUSE.md).

## The open-ac folder

The cars and tracks are in a folder of the headset's shared storage, `Documents/open-ac` (its `cars/` and `tracks/`,
and `base/` for a player who brings the game's files by hand), so that they stay when the app is uninstalled and
reach it however they come: copied from a PC over
USB (its file transfer, MTP, which needs no developer mode; or adb), or downloaded on the headset. Android lets an app
read such a folder only through its documents provider, by an access the player gives once: the launcher's first
screen, **Choose the folder**, opens the system's folder picker at `Documents/open-ac`; the folder chosen there is kept
(`session.json`) and used from then on, by both activities. An access taken back in Android's settings, or a folder
gone, brings the screen back.

When there is no such folder yet, the app makes it before the picker opens, so that a new player only confirms it: an
app may not make a folder at the top of the shared storage, but it may add files to `Documents` without any
permission, through Android's media store, and a `README.txt` saying what goes in the folder makes it. A folder named
`open-ac` chosen with neither `cars/` nor `tracks/` in it gets both, for a PC to fill; any folder chosen gets a
`.nomedia`, which keeps the skins' pictures out of the headset's gallery.

### The game's files by hand

The game's own files come from Steam or from open-ac Manager on a PC. Without either, copy them into a `base/` folder
beside `cars/` and `tracks/` (`Documents/open-ac/base`), each where Assetto Corsa's install has it:

- `system/data/surfaces.ini`
- `cfg/audio.ini`
- `content/sfx/common.bank` and `content/sfx/GUIDs.txt`
- the folders `content/fonts`, `content/weather` and `content/texture/clouds`

With every one of them there, and the app without them, the launcher copies them to the app's storage when it reads the
open-ac folder: when the folder is chosen, when the launcher starts, and on Look again (press it once the copying onto the
headset is over). `base/` is left as it was, and can be removed afterwards.

Native code names the folder's files by paths that start with its tree URI
(`content://com.android.externalstorage.documents/tree/primary%3ADocuments%2Fopen-ac/cars/abarth500/data.acd`); the
engine's file functions (`base/file.h`, `platform/document_tree.h`) open them through `DocumentTree.java`, which finds
each name's document (`..` included) and remembers it.

`tools/quest.sh run <arguments...>` writes them, one a line, to `args.txt` in the app's storage and starts the drive,
without the launcher:
they are the desktop app's (src/app/main.cpp), and a path that does not start with `/` (or `content://`) is in the
app's storage or else in the open-ac folder. For example, a pass per eye and no shadows, at 90 Hz:

```bash
tools/quest.sh run --xr --track tracks/magione --car cars/abarth500 \
    --max-picture 2048 --views 1 --no-shadows --refresh 90
```

`tools/quest.sh run` with nothing removes `args.txt` again.

## What it reports

- `open-ac.log` in the app's storage: what the app prints (what it loaded, the eyes' size, the refresh, the passes); `open-ac.prev.log` the run before's. The launcher's: `launcher.log`, `launcher.prev.log`.
- logcat (`SDL` tag), every 5 seconds: `headset: 72 fps (72 Hz), 0 late; update 1.20 ms, record 0.90 ms, 340 draws`:
  the frames shown in the last 5 seconds, those that came more than one and a half intervals after the one before,
  the time the inputs and the physics took a frame, the time recording the GPU's work took, and the draws.
- The panel over the dashboard shows the same frame rate and times, under the speed, gear, rpm and clutch.

`tools/quest.sh log` prints both. The GPU's own time comes from the headset's tools (OVR Metrics Tool's overlay, or
`adb logcat -s VrApi`, whose lines give the frame rate and the GPU's load).
