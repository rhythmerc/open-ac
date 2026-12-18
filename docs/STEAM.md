# Assetto Corsa's files from Steam

open-ac logs into the player's Steam account and downloads Assetto Corsa's files from Steam's content servers, so a
headset needs no PC for the game's own cars and tracks. Each player downloads their own licensed copy from Valve; open-ac
hosts nothing. Mods are not on Steam and still come from a PC or the headset's own downloads.

The headset's launcher signs in and downloads (below, "In the launcher"); a PC's has no Steam, since its install is
there. `open-ac --steam` (src/app/steam_cli.h) runs the same steps from the command line.

## What it does

- **Login**: by QR code, approved in the Steam phone app. open-ac never sees a password or a Steam Guard code. The login
  gives a refresh token (a JWT for the account, good for about 210 days), kept in the app's own folder
  (`steam/login.json`, readable by its owner only).
- **The account**: its licenses, then each license's package information, then the app's (Assetto Corsa, 244210): its
  depots and their current manifests. A DLC's depot is owned when one of the account's packages lists the DLC's app.
- **A depot's files**: the depot's key from Steam (given only to an account that owns the depot), the manifest's
  request code, then the manifest and its chunks from a content server over HTTPS. Manifests are kept in
  `steam/manifests/` under the app's folder.
- **Any file alone**: a manifest lists every file with its chunks, so one car's or track's files download without the
  rest of the depot.

- **The catalog**: every car and track the account owns, from the manifests of its depots. A later depot's file wins
  over an earlier one's at the same path (paths compared without case): the base depot carries each DLC car's and
  track's ui files, the DLC's depot the rest. A folder counts as a car or a track only when the account gets a model
  (`.kn5`) at its top. The catalog's ui files, the first skin's (by name) preview, livery and ui_skin.json, and each
  layout's ui_track.json, preview and outline, about 40 MB for 178 cars and 21 tracks, are downloaded into
  `steam/catalog/` laid out as a content folder, with each layout's `data` folder made empty so the layouts read.
- **A download**: a car's or a track's files into `<content>/cars/.<id>.part/`, renamed to `<id>` when whole
  (HEADSET_TRANSFER.md "Arriving whole"); the base files (`base_files()` in openac/base/game_folder.h) the same way into
  the game folder. Chunks come eight at a time from the least loaded servers, each tried twice on each; files are
  written as their chunks arrive, in order, with at most 96 MB held. One download at a time; the queue is kept in
  `steam/downloads.json` and goes on at the next start (on the Quest the launcher ends when a drive starts).

```
open-ac --steam login [--qr-png <file>]     the QR code (in the terminal, and as a picture)
open-ac --steam list                        the depots, which the account owns, their cars and tracks
open-ac --steam files <path>                the files under a path, with their depots
open-ac --steam fetch <path> --out <folder> [--compare <install folder>] [--threads <n>]
open-ac --steam get car|track <id> --out <content folder>
open-ac --steam get base --out <game folder>
                                            a download as the launcher does it, the catalog first
open-ac --steam logout
```

`OPENAC_STEAM_TRACE=1` prints each message to and from Steam.

## Assetto Corsa on Steam

Measured on 2026-12-11 with an account that owns the game and 11 of its 13 DLC:

- **Depots**: the base game in depot 244211 (27.5 GB, 23,490 files, 176 car folders, 21 track folders), and each DLC in
  a depot of its own whose id is the DLC's app id (`dlcappid`): 347990, 404430, 423630, 467980, 493190, 509350, 526060,
  540710, 540711, 619680, 675590 (1.1 to 2.8 GB each), 1387540 and 1552200. Steam gave the keys of the 11 owned ones and
  refused the other two (access denied).
- **Ownership**: a DLC's depot is not among the depots its package lists; the package lists the DLC's app. A depot is
  the account's when a license's package lists it or lists its `dlcappid`. Steam's answer to the key request settles it.
- **Every DLC car's card is in the base depot**: for a DLC car, depot 244211 holds `ui/badge.png`, `ui/dlc_preview.png`
  and `ui/dlc_ui_car.json` (about 240 KB); the DLC's depot holds the car itself. So the catalog, DLC the player does not
  own included, comes from the base depot alone. Where both depots have a file (`ui/badge.png`), the DLC's is taken.
- **Downloads match the install**: `abarth500` (115 files), `ks_mclaren_p1` (DLC, 108 files) and the track `magione`
  (49 files) were byte for byte the files of a Steam install.
- **Speed**: the line's, not the code's: 3.7 MB/s over the wire where a plain HTTPS speed test got 4.2 MB/s. Over the
  wire is about half the files' size (`magione`: 137 MB for 323 MB). Decrypting and decompressing took 2 to 3% of the
  time.

## The protocol

Facts from Steam's own message definitions (SteamDatabase/Protobufs) and open clients read for them (ValvePython
`steam`, node-steam-user, MIT). open-ac's code is its own.

- **Connection**: Steam's directory (`ISteamDirectory/GetCMListForConnect/v1/?cmtype=websockets`) lists connection
  managers; open-ac opens `wss://<endpoint>/cmsocket/`. Each binary frame is one message: its kind (EMsg) with the
  protobuf flag (0x80000000), the header's length, the header (CMsgProtoBufHeader), the body. A Multi (EMsg 1) holds
  several, gzipped when `size_unzipped` is set: each a 4-byte length and the message.
- **Before the log on**: ClientHello (9805), then service calls without an account (9804, `target_job_name` such as
  `Authentication.BeginAuthSessionViaQR#1`); answers come as ServiceMethodResponse (147) to the call's `jobid_source`.
  About a minute after connecting, a connection not logged on gets a ClientLogOnResponse (751) with no result and is
  closed. The QR login lives at Steam's end, so its polls go on over a new connection.
- **QR login**: BeginAuthSessionViaQR (platform SteamClient) gives a challenge URL (`https://s.team/q/1/<n>`, the QR
  code's text), a client id, a request id and a poll interval (5 s). PollAuthSessionStatus gives a new challenge URL
  about every 20 seconds, then, once approved, the refresh token and the account's name.
- **Only the scanner approves**: the challenge URL opened on the phone does nothing. Tried on an iPhone (iOS 18.7,
  Safari, the Steam app installed): the link tapped, a tap answered 302 to it, a script redirect, an Android
  `intent://` naming the Steam app's package, and `steammobile://`; none brought up the approval. Android untried.
- **Log on**: ClientLogon (5514) with the refresh token as `access_token` and the account's SteamID (the JWT's `sub`) in
  the header; the answer (751) gives the session id for later headers, the heartbeat interval and the cell. Then Steam
  sends the license list (780).
- **Product information**: ClientPICSAccessTokenRequest (8905), then ClientPICSProductInfoRequest (8903); answers may
  come in parts (`response_pending`). A package's buffer is binary KeyValues after 4 bytes; an app's is text KeyValues.
  An app's `depots/<id>/manifests/public/gid` is the current manifest.
- **Content**: ClientGetDepotDecryptionKey (5438, a 32-byte AES key), `ContentServerDirectory.GetManifestRequestCode#1`
  and `ContentServerDirectory.GetServersForSteamPipe#1`. From a server: `/depot/<depot>/manifest/<gid>/5/<code>` and
  `/depot/<depot>/chunk/<sha1 hex>`.
- **A manifest**: a zip of one file, which holds sections each a magic and a length: the payload (0x71F617D0, the file
  list), the metadata (0x1F4812BE), the signature (0x1B81B817), then an end (0x32C415AB). File names are encrypted when
  the metadata says so: base64 of the AES form below. Folders in names are `\`; a mapping with flag 64 is a folder.
- **AES**: AES-256 with the depot's key; the first 16 bytes are the IV encrypted in ECB, the rest CBC with PKCS#7
  padding.
- **A chunk**: decrypted, then either Valve's LZMA wrapper ("VZa", 4 bytes, 5 bytes of LZMA properties, the raw LZMA
  stream, then the plain bytes' CRC-32, their size and "zv") or a zip of one file. Its manifest gives its plain size and
  SHA-1, both checked; a file's SHA-1 is checked once its chunks are in. Assetto Corsa's chunks are all LZMA.

## In the launcher

The headset's launcher (docs/LAUNCHER.md) runs `steam::Service` (src/openac/steam/service.h) on a thread of its own:

- **First start**: the open-ac folder, then, unless the game's files are there already (LAUNCHER.md "First start on the
  headset"), Sign in with Steam, its code beside four steps (the Steam app's scanner, the headset off with the
  proximity sensor covered, the phone's camera capturing the code through a lens, approve) and a drawing of where the
  sensor is. "Prefer not to login? Transfer files from a PC" (the second sentence the button) goes on to what a PC has
  to send.
- **Signed in**: the catalog's cars and tracks the library lacks are in the lists, dimmed, with their size. Pointed at,
  a card shows a download mark over its picture; pressing it chooses it and queues its download. Waiting, going (a bar
  over the picture) and failed show on the card, the stage and the station. Drive is grayed until the chosen car and
  track, and the game's files, are here. A race's other cars are the ones downloaded.
- **An account without the game**: after the phone approves, the code's card says "Signed in as <name>, Checking for
  Assetto Corsa" until Steam has given the account's licenses and the game's depots (before any manifest). Owning none
  of its depots (or no license at all), the card says "No Assetto Corsa on this account" with Use another account (signed
  out, a new code at once) and Check again (Steam asked again, as for a game bought since); Settings' Steam row says
  "Doesn't own Assetto Corsa" with Use another account and Sign out. Nothing is tried again by itself. A login kept
  from before, found without the game while the game's files are missing, brings the sign-in screen back in that state.
- **Reading the library**: after signing in, "Reading your Steam library" in the header with how far it is (the depots'
  manifests, then the catalog's files), and on the car's screen while nothing is downloaded yet. The catalog is kept
  (`steam/catalog/`, `steam/catalog.json`: each item's size, the DLC counted): each later start shows it at once and
  reads it again behind it. Signing out removes it, the manifests and the login; what was downloaded stays.
- **The lists**: three cards to a row on the Quest. Beside the cars' search, Filters (its count when any is set) opens a
  panel of class and brand, the list following each press, with Clear and "Show 12 cars"; a press away closes it. Then
  Downloaded only, a box to tick (on the tracks too, beside the countries).
- **Nothing chosen**: a car and a track are chosen for the player only from what is downloaded. With none yet, the
  stage says "Choose a car" with how many the account owns and how many are on the headset, and the stations "Choose
  one".
- **The game's files** come from Steam by themselves once signed in, when no PC sent them; the folder screen shows them
  arriving.
- **The header**: "N downloading" with its bar opens the downloads (each with Cancel, a failed one with Retry, the speed
  and time left); Settings has the account (Sign out; "Steam needs reauthentication" when its login ended, Sign in
  again; signing in from there has Back), the folder and the room used.

## Libraries

Mbed TLS 3.6 (Apache-2.0; TLS, AES, SHA-1, base64), the LZMA SDK's decoder (public domain, third_party/lzma), QR Code
generator (MIT, third_party/qrcodegen), zlib through the engine. TLS checks servers against the system's certificate
authorities: a Linux distribution's bundle, or Android's `/system/etc/security/cacerts`. Windows' store is not read yet.

## Open

- The headset: its login's QR code is drawn where a phone cannot see it. The way chosen: the player takes the headset
  off, covers the proximity sensor so the picture stays on, and scans through a lens. Untried on a Quest.
- Downloads stop while a drive runs on the Quest (the launcher's process ends) and go on at the next start.
- Windows' certificate store; a refresh token's renewal before it ends; zstd chunks ("VSZa"), if a depot has them.
