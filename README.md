![open-ac](https://github.com/rhythmerc/open-ac/blob/main/design/logo/open-ac-lockup-night.svg)

An open driving simulator compatible with Assetto Corsa cars and tracks, made for standalone VR headsets (Meta Quest 3).

## Support

<a href="https://ko-fi.com/rhythmerc">
<img width="225px" alt="image" src="https://github.com/user-attachments/assets/1935573a-d586-4e4b-a9bf-4e04d3b3c7ed" />
</a>

## Installation

### Quest 3
1. Visit the release page from your Quest browser at https://github.com/rhythmerc/open-ac/releases/latest
2. Download `open-ac-X.X.X-quest.apk` from the latest release.
3. Open the **Files** app and go to **Downloads**. Tap the three dots next to `open-ac-X.X.X-quest.apk`, then Open with, then Package installer.
4. The first time, the headset asks whether Files may install apps: allow it, then choose Install.

## Adding Assetto Corsa content

open-ac offers two paths for loading content onto the headset: a direct Steam login path, and a manager app for PC (Windows/Linux).

### Steam Login (recommended)

On first launch, open-ac will walk you through signing into your Steam account using a mobile phone with the Steam app. open-ac does not see and cannot store your password -- login is safely handled through Steam's QR code API.

This path is recommended to keep the installation entirely untethered from a computer. Assetto Corsa is large -- about 40 GB with DLCs. Logging in with Steam allows open-ac to selectively download tracks and cars as requested instead of downloading them all at once, saving storage space on the headset.

### Manager App

On your computer with Assetto Corsa installed, download `open-ac-manager-x.x.x-x86_64.AppImage` for Linux, or `open-ac-manager-x.x.x-windows-x64.zip` for Windows. Then open the manager app, which will walk you through the rest of the process.

## Adding mod content

open-ac directly supports installing AC mod packages for cars and tracks. Within open-ac, click `Add a mod` in the header, then select your mod .zip/.7z/.rar (etc.). open-ac will extract and install the mod automatically.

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
