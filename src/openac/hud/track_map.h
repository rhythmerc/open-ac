#pragma once
// The layout's line as the HUD's map draws it (<hud-map>, docs/HUD.md): the AI line seen from above, from the start
// line round, at a few hundred evenly spaced points, and the start line's ends. Made once a drive.

#include "openac/hud/lap_timer.h"

#include <array>
#include <memory>
#include <vector>

namespace openac::ac {
struct AiLine;
}

namespace openac::hud {

struct TrackMap {
    std::vector<std::array<float, 2>> points; // x and z, m: round the lap from the start line (the first not repeated)
    float length = 0;                         // round the lap, m
    std::array<float, 2> start_left{}, start_right{}; // the start line's ends

    // The place `fraction` (0..1) of the way round from the start line, between point `*before` and the next.
    std::array<float, 2> at(double fraction, size_t* before = nullptr) const;
};

// The map of `line`, from `start_along` m along it (the start line's place: LapTimer::start_along), with the start
// line `start`; points every `spacing` m (0: the lap's length over 600, at least 2 m). None for a line of under
// three points or no length.
std::shared_ptr<const TrackMap> make_track_map(const ac::AiLine& line, double start_along, const Gate& start, double spacing = 0);

} // namespace openac::hud
