#pragma once
// The Quest app's side of Android (android/README.md): two activities, each hosting this program in a process of its
// own: the launcher's panel and the immersive drive. Nothing here outside Android.

#include <SDL3/SDL_platform_defines.h>

#if defined(SDL_PLATFORM_ANDROID)

#include <optional>
#include <string>
#include <vector>

namespace openac::app {

// The program's arguments, for `given`, its activity's own ("--launcher", "--launched" or none). The launcher gets
// those; a drive also args.txt's lines (a path there may be written from the app's storage or the open-ac folder's
// content; `--env NAME=VALUE` sets an environment variable), or without the file the first car on the first track (by
// name) in the open-ac folder; none when there is neither. What the program prints goes from here on to open-ac.log (the launcher's to
// launcher.log) in the app's storage, the run before's kept as open-ac.prev.log (launcher.prev.log).
std::vector<std::string> android_arguments(const std::vector<std::string>& given);

// The other activity started; this one ends when the program does. From the launcher: the drive args.txt describes.
void start_drive_activity();
// From the drive: the launcher's panel, in the headset's home.
void open_launcher_activity();

// The game's own files the drive reads beside the cars and tracks (sounds, fonts, weathers, surfaces, settings:
// openac/base/game_folder.h), in an install's layout in the app's storage: assettocorsa/ there.
std::string app_game_folder();

// The open-ac folder (its cars/ and tracks/, android/README.md): a folder in the device's storage the player gave the
// app access to once, in the system's folder picker. Its files are read through Android's documents provider by paths
// that start with its tree URI ("content://.../tree/primary%3ADocuments%2Fopen-ac/cars/...", the engine's
// platform/document_tree.h); the launcher keeps it as the session's folder.
//
// The picker opened, at `start` (the folder picked before, when it is still there) or else at Documents/open-ac, which is
// made first when there is none (AppActivity.java).
void pick_folder(const std::string& start);
struct FolderPick {
    enum Kind { Picked, GivenUp, NotKept, NoPicker } kind;
    std::string tree; // Picked: the folder's tree URI
};
// The picker's answer, once (none while it is open).
std::optional<FolderPick> take_folder_pick();
// The open-ac folder's name and where it is, for the player ("open-ac", "open-ac in Documents"); the path itself for
// one that is not in a picked folder.
std::string folder_shown(const std::string& folder);

} // namespace openac::app

#endif
