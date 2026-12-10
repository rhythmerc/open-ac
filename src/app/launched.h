#pragma once
// A drive the launcher started (--launched) tells it how far it is, on standard output: src/app/launcher.h reads it.

#include "openac/race/kept.h"

#include <optional>
#include <string>

namespace openac::app {

// What the launcher looks for at a line's start.
inline constexpr const char* kLaunchedMark = "@open-ac ";

void set_launched(bool on);
bool launched();
// "reading" (the track and the car), "starting" (the window and the GPU's copies), "ready" (the first picture is
// shown). Nothing without --launched.
void tell_launcher(const char* stage);

// A race's results when the drive is left for them (Drive::race_over), in the player's folder: the launcher takes them
// (and removes the file) when it next shows, and shows them.
bool keep_race_results(const race::Kept& kept);
std::optional<race::Kept> take_race_results();

} // namespace openac::app
