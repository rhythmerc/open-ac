#pragma once
// A race's results kept in a file when the drive ends after the flag, for the launcher to show (docs/PAUSE.md "A
// race's"): the drive is left for them, so nobody is driven round in a headset.

#include "openac/race/race.h"

#include <optional>
#include <string>
#include <string_view>

namespace openac::race {

struct Kept {
    std::string car, track; // their names, as the results' heading has them
    Result result;
    bool operator==(const Kept&) const = default;
};

std::string write_kept(const Kept& kept);
std::optional<Kept> read_kept(std::string_view text); // nothing when it is not one

} // namespace openac::race
