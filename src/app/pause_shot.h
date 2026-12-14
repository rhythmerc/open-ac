#pragma once
// Pictures of the pause screen (ui/pause_view.h) without a drive, for looking at it: a made-up session on a round track.

#include <string>

namespace openac::app {

// `screen`: session, new (a new best), invalid, out, first (no best yet), untimed, view, picture, wheel, weather (the Enhanced weather's,
// dry: Clouds), weather-rain (raining: Storm in Clouds' place), results,
// results-new, results-first, results-none or results-long; race or race-finishing (a race's results). `headset`: as its
// panel has it, over a plain gray; else over a gray window of `width` x `height`. 0 when it was written to `out`.
int pause_shot(const std::string& out, const std::string& screen, bool headset, int width, int height);

} // namespace openac::app
