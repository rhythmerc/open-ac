# Mods from their archives

Community cars and tracks come as archives: zip, 7z or RAR (4 or 5). open-ac installs one into the content folder (the
folder with `cars/` and `tracks/`: an install's `content/`, or the Quest's open-ac folder), as Content Manager does,
without the player unpacking it.

- **In the launcher**: Add a mod, in the header of the car's, track's and mode's screens (the Quest's beside Settings;
  its Add your cars and tracks screen too). The system's file dialog picks the archive, opening in the Downloads folder
  (a PC's from SDL: the XDG user folder on Linux, FOLDERID_Downloads on Windows, else `~/Downloads`; on the Quest
  Android's picker, any file, its picker knows types, not extensions, at `primary:Download` of the external storage's
  documents provider, its `EXTRA_INITIAL_URI`). The archive is queued in Jobs as an install ("Mod"), one heavy job at a
  time with the packs (docs/LAUNCHER.md "Jobs"), Drive waiting meanwhile: its bar, Cancel (what was written stays, the
  file being written removed), Retry when it fails. Done, its line says what was placed by name and what was left in
  the archive, until it is dismissed, and the library is read again.
- **From the command line**: `open-ac --install-mod <archive> [--folder <dir>]`; `--list` says what it holds and writes
  nothing. Without `--folder`: the launcher's folder, else Steam's install.

## How an archive is read

Its files are listed (libarchive: zip, 7z, RAR; liblzma for 7z's LZMA and LZMA2), what they hold found by its folders,
then taken out one by one as the archive gives them, never held whole: a 1.3 GB track goes in in about 12 seconds on a
PC. Archives are packed every which way: a `content/` tree; `cars/` or `tracks/` alone; the car's or the track's folder
alone; any of these under a folder of the release's own (`MODS/<pack> - Main/content/...`); several cars, a track and
skins in one; archives within it. So nothing is taken from where things sit; a folder is:

- **a car**: `data.acd` or `data/car.ini`, and a `.kn5` model, beside each other (a track's signs below are looked
  for first: a track has a `data/` of `.ini` files too);
- **a track**: a `.kn5`, a `models*.ini` or its pack alone (`open-ac.pack`, docs/STREAMING.md), and `ui/ui_track.json` (or a layout's `ui/<layout>/ui_track.json`) or
  `data/surfaces.ini` (or a layout's `<layout>/data/surfaces.ini`) under it;
- **a skin**: a folder of files in a car's `skins/`, where no car of the archive holds it. It goes into that car's
  `skins/`, its car in the archive or in the folder already; else it is left out ("no such car").

A folder's name is its id (`cars/<id>`, `tracks/<id>`). The outermost match wins: what is inside a car is the car's (its
`extension/` for CSP, its skins, its LODs). An archive within it that is not inside something found is taken out into
the app's own folder (`<user data>/mod-scratch`) and installed in turn, two deep at most, then removed. Everything else
is left in the archive and named: readmes, install guides, JSGME's `description.jsgme`, optional extras meant for the
game's own folders (`content/objects3D`), CSP's `extension/` at the release's top.

What is there already is updated, not removed first: files of the same name are replaced, others kept (a car's made
levels, RACE.md, stay; so do skins added since). The archive's paths are cleaned (`\` to `/`, `./` dropped) and one that
would leave its folder (`..`, a drive's letter) is skipped.

## In the code

- `src/openac/mods/mod_archive.h`: an archive listed and taken out, through SDL's streams (a picked Android document,
  `content://`, reads as a path does; the Quest's open-ac folder is written through its documents provider).
- `src/openac/mods/install.h`: `find_contents` (what the files hold) and `install_archive`.
- `src/app/mods_cli.h`: `--install-mod`. The launcher: `add_mod` (src/app/launcher.cpp), its install a job of
  `launcher::JobQueue` (src/app/launcher_jobs.h); `install_archive` stops when asked between two pieces of a file.
- A picture of an install in Jobs: `--launcher --shot out.png --screen car --jobs-state installing|done --sheet jobs`.
- tests/test_mods.cpp writes its own zip and 7z archives (RAR cannot be written).
