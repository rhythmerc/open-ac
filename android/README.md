# The Meta Quest app

open-ac for Meta Quest 3 (and 2, Pro, 3S): an immersive OpenXR app, arm64, that drives a car of your Assetto Corsa
install on one of its tracks from the driver's seat (docs/DRIVING.md "In a headset"). It drives what you put in its
storage; the left controller's menu button opens a panel that chooses among those cars, tracks and weathers.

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
(`org.openac.app.OpenAcActivity`) loads; the Khronos OpenXR loader comes from its Maven package. The native code is
built optimized with debug info in debug APKs too. The APK is `app/build/outputs/apk/debug/app-debug.apk`,
application id `org.openac.app`.

## Putting it on a headset

The headset in developer mode, on USB (`adb devices` lists it):

```bash
tools/quest.sh install
tools/quest.sh push ~/.local/share/Steam/steamapps/common/assettocorsa abarth500 magione
tools/quest.sh run
```

`push` copies the car's and the track's folders, `system/data/surfaces.ini`, the weathers (`content/weather`) and the
cloud pictures (`content/texture/clouds/cloud*C.dds`), the
fonts the cars' readouts use (`content/fonts`), the common sound bank (`content/sfx/common.bank` and `GUIDs.txt`, which
also names each car's events) and the sound levels (`cfg/audio.ini`) to the app's storage (by way of
`/data/local/tmp`: adb cannot make folders in an app's storage itself),
`/sdcard/Android/data/org.openac.app/files/assettocorsa/` (the install's own layout). Nothing else reads them, and
they stay on the headset. Without `args.txt` the app drives the first car on the first track there, by name, with
pictures at most 2048 pixels a side. The app also starts from the headset's library (Unknown Sources).

`tools/quest.sh run <arguments...>` writes them, one a line, to `args.txt` in the app's storage and starts the app:
they are the desktop app's (src/app/main.cpp), and a path that does not start with `/` is in the app's storage. For
example, a pass per eye and no shadows, at 90 Hz:

```bash
tools/quest.sh run --xr --track assettocorsa/content/tracks/magione --car assettocorsa/content/cars/abarth500 \
    --max-picture 2048 --views 1 --no-shadows --refresh 90
```

`tools/quest.sh run` with nothing removes `args.txt` again.

## What it reports

- `open-ac.log` in the app's storage: what the app prints (what it loaded, the eyes' size, the refresh, the passes); `open-ac.prev.log` the run before's.
- logcat (`SDL` tag), every 5 seconds: `headset: 72 fps (72 Hz), 0 late; update 1.20 ms, record 0.90 ms, 340 draws`:
  the frames shown in the last 5 seconds, those that came more than one and a half intervals after the one before,
  the time the inputs and the physics took a frame, the time recording the GPU's work took, and the draws.
- The panel over the dashboard shows the same frame rate and times, under the speed, gear, rpm and clutch.

`tools/quest.sh log` prints both. The GPU's own time comes from the headset's tools (OVR Metrics Tool's overlay, or
`adb logcat -s VrApi`, whose lines give the frame rate and the GPU's load).
