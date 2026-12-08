#pragma once
// The Quest app's side of Android (android/README.md): two activities, each hosting this program in a process of its
// own: the launcher's panel and the immersive drive. Nothing here outside Android.

#include <SDL3/SDL_platform_defines.h>

#if defined(SDL_PLATFORM_ANDROID)

#include <string>
#include <vector>

namespace openac::app {

// The program's arguments, for `given`, its activity's own ("--launcher", "--launched" or none). The launcher gets
// those; a drive also args.txt's lines (a path there may be written from the app's storage; `--env NAME=VALUE` sets an
// environment variable), or without the file the first car on the first track (by name) under assettocorsa/ there;
// none when there is neither. What the program prints goes from here on to open-ac.log (the launcher's to
// launcher.log) in the app's storage, the run before's kept as open-ac.prev.log (launcher.prev.log).
std::vector<std::string> android_arguments(const std::vector<std::string>& given);

// The other activity started; this one ends when the program does. From the launcher: the drive args.txt describes.
void start_drive_activity();
// From the drive: the launcher's panel, in the headset's home.
void open_launcher_activity();

} // namespace openac::app

#endif
