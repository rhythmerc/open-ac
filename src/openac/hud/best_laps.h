#pragma once
// The player's best lap of each car on each layout, kept between drives with its sectors and its trace: a file each,
// <folder>/<car>/<track>[@<layout>].json (the folders' names; <folder> is <player folder>/laps). docs/HUD.md "Timing".

#include "openac/hud/lap_timer.h"

#include <optional>
#include <string>

namespace openac::hud {

std::string best_lap_file(const std::string& folder, const std::string& car, const std::string& track, const std::string& layout);

// None when there is none, or it cannot be read.
std::optional<TracedLap> read_best_lap(const std::string& file);
// Its folders made; the file before it stays until the new one is whole. False when it cannot be written.
bool write_best_lap(const std::string& file, const TracedLap& lap);

} // namespace openac::hud
