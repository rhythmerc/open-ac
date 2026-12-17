# Sending cars and tracks to the headset

open-ac on a PC sends cars, tracks and Assetto Corsa's base files to a Quest over its USB cable, as files (MTP: the
headset's "file transfer"). It needs no developer mode on the headset. Sending over ADB comes later; the Headset screen
is built for it, with nothing of it shown yet. This is the plan; the headset's side (the folder, its screens) is built
(docs/LAUNCHER.md).

## On the headset

- **Cars and tracks**: `Documents/open-ac/cars/<id>/` and `Documents/open-ac/tracks/<id>/` in the headset's shared
  storage, the folder the headset's launcher reads through its folder grant (android/README.md "The open-ac folder").
  Over MTP it is `/Documents/open-ac/...` on the storage "Internal shared storage". A player who chose another folder on
  the headset has it in the app's `session.json` (its `folder`, a tree URI such as
  `content://com.android.externalstorage.documents/tree/primary%3ADocuments%2Fopen-ac`): the PC reads that file over MTP
  and sends there. With none chosen yet, the PC makes `Documents/open-ac/cars` and `tracks`.
- **A track's traffic**: the PC's `traffic/<id>/` (docs/MODS.md "Traffic") goes with the track, first, into the
  headset's `traffic/<id>/`, beside its `tracks/`, the same way (a `.part` folder renamed into place). Its bytes count
  in the track's.
- **Assetto Corsa's base files**: in the app's own folder, `Android/data/org.openac.app/files/assettocorsa/`, the seven
  paths of `base_files()` (openac/base/game_folder.h; about 137 MB). The player never sees them there.
  - Android makes `Android/data/org.openac.app` the first time the app starts, so the headset needs open-ac opened once
    before the base files can go. The PC does not make that folder itself.
  - Android's MTP service may write in `Android/data` (measured on the Quest 3, Android 14). Files it writes there are
    0664, group `ext_data_rw`, and the folder's default ACL keeps the app able to read and write them
    ([vold, PrepareAppDirFromRoot](https://android.googlesource.com/platform/system/vold/+/refs/heads/android14-release/Utils.cpp)).
    The app reads them: on a Quest 3, a drive on base files sent this way has its sound.
- **What MTP does on the Quest 3**:
  - It is off until the player clicks Meta's "USB Detected" notification, once each time the cable goes in.
    Meta's Remote Desktop can take the cable first; then unplug, replug and click again.
  - About 210 MB/s.
  - It works with the headset asleep.
  - Android's MTP service renames files and folders (ObjectFileName, a `rename(2)` that never overwrites), moves them
    within a storage, deletes folders with what is in them, and refuses a file larger than the free space
    ([MtpServer.cpp](https://android.googlesource.com/platform/frameworks/av/+/refs/heads/android14-release/media/mtp/MtpServer.cpp),
    [MtpDatabase.java](https://android.googlesource.com/platform/frameworks/base/+/refs/heads/android14-release/media/java/android/mtp/MtpDatabase.java)).

## Arriving whole

A car, a track or the base files show on the headset only once every file of them is there.

- **Sending a folder**:
  1. The files go into a folder beside the final one, named with a leading dot: `cars/.<id>.part/`. The headset's
     library skips names that start with a dot (`folders_in` in openac/launcher/library.cpp).
  2. When the last file is there, the folder is renamed to `<id>`.
  3. The base files go the same way: `files/.assettocorsa.part/`, then `assettocorsa`. The headset's launcher looks
     for them every 3 seconds, so it never sees half of them.
- **Replacing a folder**: a rename never overwrites. Sending a car the headset already has renames the old folder to
  `.<id>.old`, the new one into place, then deletes the old one.
- **The cable out**:
  - A `.part` folder stays on the headset. When the cable is back, the PC lists that folder and sends only the files
    it lacks.
  - A file whose size differs from the PC's is the one that was cut: it is deleted and sent again.
  - The queue is kept in memory, so it survives the cable but not quitting open-ac. A `.part` folder left by an
    earlier run is finished by sending that car again, or deleted on the next connection when nothing is queued for it.

## Reading what is there

- **Listing**: one listing of `cars/` and one of `tracks/` gives the ids on the headset. The PC sets these against its
  own library by id:
  - **On headset**: on both.
  - **Only here**: on the PC only.
  - **Only on headset**: on the headset only.

  A car on both is taken as the same car; telling an updated car apart comes later.
- **Sizes**:
  - An item on both has its PC folder's size.
  - An item only on the headset is listed file by file in the background, once a connection. Android's MTP lists one
    object at a time.
  - Until that listing is done, the capacity legend's figures are marked as counting.
- **Room on the headset**: all of it from one source, the storage's capacity and free bytes, read again after each
  item.
  - **GB free**, both the header's figure and the big number, is the free space minus what is still to arrive.
  - **The bar**: Cars, Tracks, Other apps (the capacity less the free space, cars and tracks), Transferring (what is
    still to arrive), and the free space after it.
  - **The footer**: "leaves X GB free" is GB free minus the chosen items.
  - **Not enough room**: a send that would leave less than 0.5 GB free is not started. The design's failure card
    gives how much is short.

## open-ac Manager

`open-ac-manager` is the PC's side of the headset alone: the Headset screen and the folder it sends from (Content
folder), in a window called "open-ac Manager". It has no session, no drive, no CSP configs and no mods. It is the
program a player without a PC drive uses; the full `open-ac` on a PC has the same Headset screen behind its header's
item.

- It starts on the Headset screen, or on "Where is Assetto Corsa?" when it has no cars and tracks. The header's item
  goes back from there.
- It keeps the folder where `open-ac` keeps it (`session.json` in the player's folder): either finds the other's.
- A build without a route to a headset (macOS, or Linux without GIO) shows "Plug in your headset" always.
- The headset's own screens (Empty, One more step on your PC) send the player to open-ac Manager.
- A picture: `open-ac-manager --shot out.png [--screen headset | folder | reading] [--headset <state>] [--size <w>x<h>]`
  (states as in "In the code").

## The PC's Headset screen

As in the designs:

- **The header's item**: on every screen of the PC launcher, beside Content folder. Its states:
  - "Headset": none plugged in.
  - "Quest 3 file access off": in amber.
  - "Quest 3 needs base files": in amber.
  - "Quest 3 22.8 GB free".
  - "Quest 3 sending 62%": with a thin bar under it.

  It opens the Headset screen. In open-ac Manager the header holds the item and Content folder alone.
- **None plugged in**: "Plug in your headset", with how many cars and tracks are on this PC.
- **File access off**: the Quest is on the USB bus without its MTP interface. The screen shows the three steps (the
  Notifications bell, USB Detected, waiting), and "Nothing happened?" with the replug.
- **Connected**:
  - The room on the headset.
  - The base files band.
  - Cars and Tracks with All, On headset, Only here and Only on headset, and search.
  - Cards that are chosen to send.
  - The footer: the chosen items, what is transferring (the item, its percent, "1.2 of 1.9 GB · 4s left"), and
    "Send 2 · 2.5 GB".
- **The base files band**:
  - Missing: "Send base files", which needs nothing else chosen.
  - Sending: cars and tracks wait behind it, "Waiting on base files".
  - There: a quiet "Base files ready" line.
  - No install on this PC: "Select AC folder".
- **Sending goes on** while the player picks a drive and while they drive: on a PC the drive is a process of its own
  and the launcher waits beside it.
- **Failures**: in the footer's transferring place.
  - "Another program has the headset": with Try again.
  - "Not enough room".
  - "The cable came out": "3/7 arrived", the others go when it is back.
- **Remove and Back up** on a card come after sending works:
  - Remove deletes on the headset, after asking.
  - Back up copies an only-on-headset item to the PC's content folder.

The Quest is recognized by its USB vendor, 0x2833 (Oculus VR). Measured on a Quest 3 (2026-12-09, USB 3):

- **File access off**: product 0x5018. Its interfaces are Link's (XRSP, Crosswind, Highwind), USB networking (NCM) and
  ADB (ff/42/01).
- **File access on**: product 0x5012, with an interface named "MTP" first. Its class is ff/ff/00, vendor-specific, as
  Android gives MTP; 06/01/01 is its PTP
  ([MtpDescriptors.cpp](https://android.googlesource.com/platform/frameworks/av/+/refs/heads/android14-release/media/mtp/MtpDescriptors.cpp)).
  Link's interfaces are vendor-specific too, so the MTP interface is told by its name.
- 0x5013 was seen once, while switching, with no interface names.

## Linux

The desktop usually opens an MTP device as soon as it appears and holds it until it is unplugged. A second program
opening it with libmtp gets "busy". open-ac uses the desktop's own service when one holds the device, and never takes
it away (no USB resets, no stopping the service).

- **KDE Plasma: kmtpd**, on the session bus as `org.kde.kmtpd5`, used only when that name already has an owner.
  Calling it starts it, and it then opens every MTP device. Its interfaces are in kio-extras, `mtp/shared/*.xml`
  ([kio-extras](https://invent.kde.org/network/kio-extras/-/tree/master/mtp/shared)).
  - Devices at `/modules/kmtpd/device<N>`, with `udi`, the device's sysfs path, from which the vendor is read. Its
    storages at `.../storage<M>`, with `freeSpaceInBytes` and `maxCapacity`.
  - Paths are the storage's, from `/`.
  - Listing: `getFilesAndFolders2` gives a lister whose `entry` signals carry `(uuustxs)`: id, parent, storage, name,
    size, modification time, and the MIME type (`inode/directory` for a folder).
  - `createFolder(path)`: the parent must exist. Its answer is the new folder's id, -1 when one is there already; its
    interface file types it `i`, but kmtpd 26.08 sends a `u` (-1 as 0xFFFFFFFF).
  - `sendFileFromFileDescriptor(fd, path)` takes a regular file's descriptor. Progress comes as `copyProgress`, the
    end as `copyFinished(result)`. These signals belong to the storage, so one file goes at a time.
  - `setFileName(path, name)` renames a file or folder.
  - `deleteObject(path)`.
  - No move, and no cancel of a file once sent: a cancel takes effect between files.
  - It remembers paths for 60 seconds, so the PC lists a folder again after renaming in it.
- **GNOME: gvfs**: it mounts an MTP device on its own when it appears (`mtp://<serial>/<storage>/...`), and its
  backend holds the device while mounted
  ([gvfsbackendmtp.c](https://gitlab.gnome.org/GNOME/gvfs/-/blob/master/daemon/gvfsbackendmtp.c)). When a mount
  exists, open-ac goes through GIO:
  - `g_file_copy` with progress.
  - `g_file_set_display_name` renames, folders too.
  - `g_file_query_filesystem_info` gives the free space and the size.
  - Unmounting would release the device, but libmtp then resets it (below): not done.
- **Neither: libmtp**, opened once with `LIBMTP_Open_Raw_Device_Uncached` and held for the whole run
  ([libmtp.h](https://github.com/libmtp/libmtp/blob/master/src/libmtp.h.in)).
  - `LIBMTP_Get_Files_And_Folders` lists a folder.
  - `LIBMTP_Create_Folder` makes one.
  - `LIBMTP_Send_File_From_File` sends a file. Its progress callback cancels the file when it returns non-zero.
  - `LIBMTP_Set_File_Name` renames.
  - `LIBMTP_Delete_Object` deletes.
  - `LIBMTP_Get_Storage` reads the room.
  - The Quest 3 is not in libmtp's list of devices, so it is found by probing.
  - Releasing an Android device makes libmtp reset its USB (`DEVICE_FLAGS_ANDROID_BUGS`, `FORCE_RESET_ON_CLOSE`).
    open-ac releases it only when it quits or the cable goes out.
  - Another program holding the device makes the open fail ("busy" on stderr, `LIBMTP_ERROR_CONNECTING`): the
    "Another program has the headset" failure.
- **Permissions**: kmtpd, running as the desktop's user, opens the Quest with no rules of open-ac's own. Whether libmtp
  can without them (its interface is vendor-specific, so only libmtp's own udev probe marks it as MTP) is checked with
  the libmtp route.
- **The Quest on the bus**, plugged in with file access off: `/sys/bus/usb/devices/*/idVendor` 2833, and no
  interface folder `<dev>:1.N` whose `interface` reads "MTP". sysfs is read every 2 seconds while the launcher is open,
  without opening the device.
- **Libraries**: GIO (GLib) for D-Bus and gvfs, and libmtp. Both are LGPL, linked dynamically and found with
  pkg-config, behind the option `OPENAC_MTP`. A build without them has no Headset screen. The `gt4r` box has both;
  `melee-xr` lacks libmtp's development files.

## Windows

Windows Portable Devices, the COM API Explorer's own device folders use. Nothing to install. MinGW-w64 11 (the boxes',
Ubuntu 24.04's) lacks its headers: newer mingw-w64's, public domain, are in `third_party/mingw-w64-wpd`. Built in
`src/openac/transfer/wpd_device.cpp`; not yet tried with a Quest on a Windows PC.

- **Finding it**: `IPortableDeviceManager::GetDevices` (after `RefreshDeviceList`), every 2 seconds. The Quest is the
  device whose id names Oculus's vendor (`vid_2833`); its friendly name ("Quest 3") is shown. Without one, a Quest on
  the USB bus (Configuration Manager's present `USB\VID_2833...` devices) is "file access off".
- `IPortableDevice::Open` (its free-threaded kind), then `IPortableDeviceContent`. The storage is the device's first
  functional object of the storage category. Paths become object ids by listing each folder down to them; the ids are
  kept while the device is open and dropped after any failure (one may have gone on the headset since).
  - `EnumObjects`, each object's name (`WPD_OBJECT_ORIGINAL_FILE_NAME`), content type and size, lists a folder.
  - `CreateObjectWithPropertiesOnly` makes a folder.
  - `CreateObjectWithPropertiesAndData` sends a file: an `IStream` written in the size it asks for, then `Commit`;
    stopped by the data stream's `Cancel`. The progress is the PC's own writes.
  - `IPortableDeviceResources::GetStream` reads one (the session).
  - `Delete` with recursion, else what is in a folder first.
  - The room is `WPD_STORAGE_FREE_SPACE_IN_BYTES` and `WPD_STORAGE_CAPACITY`.
- **Renaming**: setting `WPD_OBJECT_ORIGINAL_FILE_NAME`. Android allows only that property to be set. One report has it
  failing on an Android 13 phone: the check below tries it. If it fails, a whole folder could arrive by `Move` instead:
  from `Documents/open-ac/.incoming/<id>` into `cars/`.
- **Threads**: COM is set up on each thread that calls it (multithreaded; a thread already set up another way is used
  as it is).
- Every failed call is logged with Windows' code and words (below).

### When it does not work

- The manager logs what it sees and does to `headset-log.txt` in its folder (`%APPDATA%\open-ac` on Windows,
  `~/.local/share/open-ac` on Linux): the headset found and lost, what was read, each item sent and how it ended, and
  on Windows every failed call. Past 1 MB it starts again, the old one kept as `headset-log.old.txt`.
- `open-ac-manager --headset-check` ("Check headset.bat" in the Windows zip) writes `headset-check.txt` there and opens
  it in Notepad: the Windows version; the Quest's USB devices with their class, driver and problem code; the portable
  devices; and with a Quest there, it opened, its top folders, `Documents/open-ac` and the app's folder listed (timed),
  the session read, then a test folder (`Documents/.open-ac-check`) made, a 4 MB file (its speed), an empty one and a
  text file sent, read back, renamed, the folder renamed into place as an item is, and removed.

macOS has no MTP of its own. libmtp works there, but the system's image capture service holds Android devices: not
planned.

## In the code

- `src/openac/transfer`, all the plan's logic, tested on a PC with no headset:
  - `device.h`: a headset's storage as a small interface: list a folder, make one, send a file (progress, cancel),
    rename, delete, the room.
  - `headset_files.h`: what is on the headset, and one item sent: staging and replacing (`.part`, `.old`), resuming
    after the cable, the room's figures.
  - `headset_link.h`: the headset looked for every 2 seconds, read, and sent to on a thread of its own; the queue
    (base files first, then the chosen items in order), sizes counted (this PC's folders, then the headset's own items
    one at a time while nothing is sent), and the failures. The launcher takes a snapshot of it at most ten times a
    second.
  - Its tests run against a device kept in memory, which can lose its cable mid-file.
- **The routes**: one source file each, built only where they apply: `kmtp_device` (D-Bus through GIO, with
  `desktop_finder` reading sysfs for a Quest it does not hold), then `gio` (gvfs), `libmtp`; `wpd_device` on Windows. With file access
  just turned on, kmtpd takes a few seconds to open the Quest: for 10 seconds that is still "file access off" (its
  third step, waiting), then "Another program has the headset".
- **The launcher**: the header's item and the Headset screen in `LauncherView`. A picture of each state:
  `open-ac --launcher --shot out.png --screen headset --headset <state>`, the headset made up (none, access,
  unreachable, reading, connected, base-missing, no-install, no-app, base-sending, sending, cable-out, no-room).
- `open-ac --headset-files [--send-car <folder> | --send-track <folder> | --send-base <install>]`: what is on the
  headset, and one item sent, from the command line.

## Steps

1. **Measure, with the headset on the cable**:
   - The Quest 3's product ids and interfaces with file access off, on, and with ADB.
   - Its MTP manufacturer, model and storage name.
   - Through kmtpd: making a folder, sending into `Documents/open-ac/cars/.x.part`, renaming it, and how kmtpd answers
     other calls while a file is going.
   - A file sent into `Android/data/org.openac.app/files`: read by the app.
2. **The transfer core** with the in-memory device and its tests.
3. **On this PC, through kmtpd**:
   - The header's item.
   - The Headset screen's none, file access and connected states.
   - Sending the base files, then cars and tracks.
   - Tried with the headset.
4. **The failures**: busy, not enough room, the cable out and its resume.
5. **The libmtp and gvfs routes**.
6. **Remove and Back up**.
7. **Windows**.
8. **Later**: ADB (the Transfer switch), and on the headset "Install from file…".
