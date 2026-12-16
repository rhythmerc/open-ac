# Releases

A release is open-ac Manager for the PC (HEADSET_TRANSFER.md "open-ac Manager") beside the Quest's APK
(android/README.md). The game itself is not released for a PC yet.

## open-ac Manager

`tools/release.sh` builds each file into `dist/`, both in the `melee-xr` box (appimagetool needs `file`, which
`gt4r` lacks):

- **Linux**: `tools/release.sh linux` gives `open-ac-manager-<version>-x86_64.AppImage`.
  - SDL, libstdc++ and libgcc are built into the program.
  - GLib/GIO (for KDE's MTP service) and glibc come from the player's system. The program needs the glibc of the
    machine it was built on or newer: 2.39 from `melee-xr`'s Ubuntu 24.04.
  - appimagetool 1.9.1 and the AppImage runtime of 2025-11-08 are fetched once into `~/.cache/open-ac-tools` and
    checked against their SHA-256.
- **Windows**: `tools/release.sh windows` (MinGW-w64) gives
  `open-ac-manager-<version>-windows-x64.zip`: `open-ac-manager.exe`, linked statically, beside `LICENSE.txt` and
  `THIRD-PARTY-NOTICES.txt`.

The version is `project(OpenAC VERSION ...)` in CMakeLists.txt.

Both are built with:

- `OPENAC_EMBED_ASSETS=ON`: the app's own files (`assets/`) inside the program.
- `OPENAC_BUILD_TESTS=OFF`.
- `OPENAC_DEBUG_PANEL=OFF`.

## The app's own files inside the program

With `OPENAC_EMBED_ASSETS`, `cmake/embed_assets.cmake` writes every file under `assets/` into a C++ source as an
array. The program reads them under the folder name `openac-built-in` (`ui::kBuiltInAssets`), which is on no disk.
`ui::read_file` serves those paths from the arrays, and every reader of the assets reads through it:

- RmlUi's documents, style sheets, pictures and fonts.
- The HUD's built-in packages and theme.
- The wipers' recordings.

`$OPENAC_ASSETS` or an `assets` folder beside the program still comes first, so a release's screens can be tried
with changed files. Without the option (a build for working on open-ac), the source tree's `assets/` is read, so a
changed screen shows without building again.

## The logo

`design/logo`: the mark is a rev counter whose red line is a thermostat's cold end, the needle in it, and a snowflake
for its unit.

- `open-ac-icon.svg`: the app's icon, the mark on the night ground. It is the AppImage's icon.
- `open-ac-mark-night.svg`, `open-ac-mark-light.svg`: the mark alone for night and light grounds.
- `open-ac-lockup-night.svg`, `open-ac-lockup-light.svg`: the mark with "open-ac" in Archivo ExtraBold. The font is
  inside the file (SIL Open Font License, assets/fonts/Archivo-OFL.txt).
- `packaging/open-ac.ico`, the Windows programs' icon (`packaging/open-ac.rc`), is `open-ac-icon.svg` drawn at 256,
  64, 48, 32, 24 and 16 pixels, each a PNG in the icon file. To make it again:
  1. Draw the SVG at those sizes twice, once on black and once on white.
  2. Take each pixel's alpha from the difference between the two.
