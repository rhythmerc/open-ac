# Updates

The launcher updates open-ac itself: the Quest's app and open-ac Manager on Linux and Windows. The game for a PC is
not released (RELEASE.md), so it never looks for updates.

## Where they come from

Releases are the GitHub releases of rhythmerc/open-ac, built by CI from a tag (RELEASE.md "Publishing"). The
launcher reads `https://api.github.com/repos/rhythmerc/open-ac/releases?per_page=30`. `$OPENAC_UPDATE_URL` points it
at another list: a local server for trying the flow. Each build looks for its own file in a release:

| Build | File |
| --- | --- |
| The Quest's app | `open-ac-<version>-quest.apk` |
| open-ac Manager, Linux | `open-ac-manager-<version>-x86_64.AppImage` |
| open-ac Manager, Windows | `open-ac-manager-<version>-windows-x64.zip` |

A release without the build's file is passed over. Drafts are skipped, as are tags that are not versions.

## Versions

A version is `x.y.z` with an optional `-label`, such as `0.2.0-beta.1`: a preview. Versions compare by their numbers,
then a release comes after its previews, and previews compare label part by label part (`beta.10` after `beta.9`,
`rc.1` after `beta.1`).

The program's version (`OPENAC_VERSION`) is `project(OpenAC VERSION x.y.z)` with `OPENAC_VERSION_SUFFIX` after it,
which CI sets from the tag. A preview's program therefore names its release exactly.

Only a release's build looks for updates (`OPENAC_UPDATES`: the release APK, `tools/release.sh`). A debug APK is
signed by its machine's debug key, and Android refuses an update signed by another key. `$OPENAC_UPDATE_URL` turns it
on in any build.

## The channel

Settings' "Updates" row steps through Previews, Releases and Off. Previews is the default: previews and releases
are both offered. Releases offers releases alone. Off never looks. The channel is kept in `update.json` in the
updater's folder.

## The flow

`update::Updater` (src/openac/update) looks when the launcher starts, then every 6 hours while it runs, and when the
player asks (Settings' "Check now").

- **Found**: the header shows "Update 0.2.0". Its sheet shows the version, the file's size and what is new: the
  release's notes, up to 12 lines, with Markdown's marks taken out: only its "Changelog" section when it has one
  ("Changes" and "What's new" too; up to the next heading of its level), not how to install it or its limitations. The sheet's Later closes it; Update downloads.
- **Downloading**: the header shows "Updating" over a bar, and the sheet shows how much has come and Cancel. The file
  comes into `<asset>.part` in the updater's folder (`<user data>/update`). A download that stopped goes on from
  where it stopped (an HTTP Range request). The Quest's launcher ends when a drive starts, so this matters there.
- **Checked**: the file's size, and its SHA-256 against GitHub's digest for it, before `.part` becomes the file.
  "Failed: the file came damaged" otherwise, and Retry.
- **Ready**: the header shows "Install 0.2.0" ("Restart to update" on a PC). The sheet shows Downloaded, Later and
  Install.
- **No room**: a download wants twice the file free on the Quest (the installer copies it) and the file plus a tenth
  and 16 MB on a PC. Otherwise the sheet shows what it needs and what is free, in red, with Update grayed out. On the
  Quest, Storage goes to Settings.
- **Failed**: "Failed: the connection dropped" (or the server's answer, or "it could not be written"), and Retry.
- **New**: the first start on the version that was downloaded shows "New in 0.2.0" in the header. Its sheet shows the
  notes once; closing it is enough. The folder is emptied.

## Installing

- **Quest**: `LauncherActivity.installApk` gives the APK to Android's PackageInstaller in a session. Android shows
  its own confirmation, then replaces open-ac and starts it again. The first time, installs from open-ac are not yet
  allowed (`REQUEST_INSTALL_PACKAGES`, `canRequestPackageInstalls`): the sheet's button becomes "Allow installs",
  which opens the system's page for it. When the player comes back having allowed it, the install goes on.
- **Linux**: the new AppImage is written beside the running one (`$APPIMAGE`), renamed over it, made executable and
  started in its place.
- **Windows**: `open-ac-manager.exe` is taken out of the zip beside the running program. The running one is renamed
  to `.old` (a running program can be renamed, not written over), the new one put in its place and started, and this
  one ends. The next start removes `.old`.

The first update of a Quest whose open-ac came from a PC's debug build needs open-ac uninstalled first, because the
key differs.

## Lobbies

A host puts its version in its lobby's summary (`ver`). A guest on any other version, or whose host has none (older
than this), leaves at once (`src/app/launcher_lobby.cpp`). The Join screen then shows one of:

- **A newer host**: "Lobby on open-ac 0.3.0" in orange, and Join becomes "Update to 0.3.0", which opens the update's
  sheet (or looks first).
- **An older host**: "Lobby on an older open-ac" in red, and Join is grayed out.

## Trying it

`open-ac --update-check [quest | manager-linux | manager-windows] [--have <version>] [--channel releases | previews]
[--download]` looks at the releases as the launcher does, for that build, and prints what is offered with its notes.
With `--download` it downloads and checks the file into `<user data>/update-check`. With `OPENAC_UPDATE_URL` pointing
at a list served locally whose file is any real GitHub release's, this tries GitHub's redirect, resuming and the
digest.

## Pictures

`open-ac --launcher --shot out.png --update-state <state> [--sheet update] [--panel]`, with state one of:

- `offered`, `going`, `ready`, `allow`, `room`, `failed`, `new`.
- For the About row in Settings' General tab (`--screen settings-general`): `current`, `checking`, `offline`.

The same for `open-ac-manager --shot out.png --update-state <state> [--sheet update]`. A lobby on another version:
`--screen join --lobby-state newer | older`.
