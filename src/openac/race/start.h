#pragma once
// Where a race starts and finishes: the layout's timing line 0 (AC_TIME_0_L and _R), as a distance along the line the
// cars drive. docs/RACE.md "The race".

#include "openac/formats/ac/track.h"
#include "openac/sim/racing_line.h"

#include <vector>

namespace openac::race {

// The start line's distance along `line`; without timing lines, the pole's place (AC_START_0), else 0.
double start_along(const sim::RacingLine& line, const std::vector<ac::TrackPlace>& places);

} // namespace openac::race
