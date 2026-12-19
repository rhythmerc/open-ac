# Custom Shaders Patch's configs project

Custom Shaders Patch's community keeps configs for hundreds of tracks and cars, Kunos' own among them, in one
project: [ac-custom-shaders-patch/acc-extension-config](https://github.com/ac-custom-shaders-patch/acc-extension-config).
They hold each track's lights by night, its glowing materials and the conditions that switch them (docs/formats/csp.md),
and models some of them add (light poles, signs). open-ac fetches them at run time into the player's own folder, and
never ships them: they are their authors' work, credited in the launcher's Settings. The project has no license file
of its own; its Weather FX base is public domain (its `weather-controllers/base/LICENSE`).

Code: `src/openac/configs` (`repo.h`: the project's list, what to fetch; `service.h`: the fetching, on a thread of its
own). Tests: `tests/test_configs.cpp`, against a GitHub made up there.

## What is fetched

Measured on 2026-12-12 (commit 2b786743):

| | Files | Size | Fetched |
|---|---|---|---|
| The set: every file under `config/` but the models | 885 | 4.4 MB | whole, when the folder has none; 18 s on six connections |
| A track's extras: the models (`.kn5`) its config names | 1 to 10 a track | 5 KB to 220 MB a track | when the track is chosen (Imola's poles: 280 KB, 0.6 s) |
| `textures/` (car configs' textures), `lua/`, `fonts/` and the rest | | 250 MB | not yet |

The set counts 350 tracks (`config/tracks/<track>.ini`) and 408 cars (`config/cars/kunos/<car>.ini`,
`config/cars/mods/...`) with a config, and the shared files they include (`config/tracks/common/conditions.ini`).

A track's extras are the values ending in `.kn5` in its config that name a file beside the configs:
`[MODEL_REPLACEMENT_0]` ... `INSERT=imola__lights.kn5` is `config/tracks/imola__lights.kn5`. One model
(`ks_highlands__buildings.kn5`, 107 MB) is kept in Git LFS: GitHub's raw host gives its pointer, and the file comes from
`media.githubusercontent.com` (its size checked against the pointer's).

## How

- **A check**: one request to GitHub's API (`/repos/<repo>/branches/master`): the newest commit. When it is the held
  set's, nothing more. Otherwise the commit's tree (`/git/trees/<commit>?recursive=1`, every file with its blob's id and
  size) says which files changed: the set's, and the extras held. GitHub's API allows 60 requests an hour without an
  account; a check at each start of the launcher is one.
- **The first set** comes by itself at the first check. **An update** waits for the player (the launcher's Settings).
- **Each file** comes from `raw.githubusercontent.com/<repo>/<commit>/<path>`, pinned to the commit so a set never
  mixes two; its git blob id (SHA-1 of `blob <size>\0` and the file) must be the one the tree lists. Written beside its
  place (`.part`) and renamed into it.
- **The folder**: `<user data>/csp-configs` (openac/base/user_data.h), the project's paths under it, with `held.json`
  (the commit, each file held with its blob id; a Git LFS file's size) and `tree.json` (the held commit's list, for a
  track's extras later).
- One job at a time: the set (or its update), or a track's extras. A track chosen before there is a set waits for it.
  A job that fails keeps what arrived and is tried again by the player.

```
open-ac --csp-fetch check              is the copy the newest? (the set fetched when there is none)
open-ac --csp-fetch update             brought to the newest
open-ac --csp-fetch track <id>         a track's extras
                      [--folder <dir>]   another copy than the player's
```

## In a drive

A track's CSP config (docs/formats/csp.md, under the "CSP configs" switch, docs/LIGHTING.md) is its own
`extension/ext_config.ini` when it has one; without one, the project's `config/tracks/<track>.ini` in the player's copy
(the name compared without case). The track's own first is open-ac's choice: CSP's wiki does not say which wins when
both are there. The drive's log names the file read. Measured: Kunos' Brands Hatch has none of its own; with the
project's, 12 material adjustments, 20 lights and 21 conditions, its stands and pits lit at night.

The models a config inserts (`[MODEL_REPLACEMENT_...]`, docs/formats/csp.md), the track's extras, are drawn with it
when they have been fetched (a note names one that has not, and what it would replace stays: Highlands' town): on the track's own models in the host model's job (that
model, 400 MB at Imola, parsed once for both), and beside a pack with the pack's pictures. Measured: Imola's
`imola__lights.kn5`, 17 meshes, 3,357 triangles, and the 44 of the config's lights that are on its meshes; Brands
Hatch's three (one its floodlight towers, whose 50 lights light the straight at night) and 14 nodes hidden; Magione's
held whole and streamed from its pack as from its models. They are
drawn only, not in a pack's cells: a streamed track loads its inserts whole at the start (a small file each, so far).

## In the launcher

The PC's and the headset's launcher both start the service: a check as they open, the set fetched when there is none,
and the chosen track's extras asked for as it is chosen (its config may name none).

- **Downloads**: the configs' jobs join Steam's in the queue, marked CSP (Steam's STEAM): "CSP configs" (every track and
  car; the header "Downloading CSP configs"), "<track>" (Track extras (CSP)), "CSP track extras" (every track). The
  headset's header has the queue; a PC's opens it from Drive's hint.
- **Drive's hint**, over Drive while it is highlighted (the pointer on it) and waits, saying for what: the game's files, the car or the track from Steam
  (needed: no skip), CSP's first set or the chosen track's extras (optional: **Drive without them**, for that car and
  track). Several at once: "Waiting for 2 downloads", their names, one bar by size. An optional one that failed leaves
  Drive on, the hint in amber with **Try again**. Pressing the hint (or the grayed Drive) opens the queue. The pointer
  may go up onto the hint to press it: the hint's padding below keeps the highlight on the way.
- **Settings** (the headset's): **CSP configs**: Up to date (Check), *n* updates (Update: changes wait for the player),
  Checking, Not downloaded (Download), Can't reach GitHub (Try again), the set's download failed (Try again); **Track
  extras**: what is held, and Get all (every track's, 560 MB or so); the credit under **About**.
- Pictures: `--csp-state first | checking | current | updates | offline | failed | extras | extras-failed` with
  `--launcher --shot` (as for `--steam-state`, docs/LAUNCHER.md); `--hover x,y` puts the pointer there (on Drive: the hint).

The wireframe the user approved (2026-12-12) set these: optional waits skippable, updates by the player's choice, Get
all kept.
