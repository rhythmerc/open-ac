#pragma once
// Pictures of the pause screen (ui/pause_view.h) without a drive, for looking at it: a made-up session on a round track.

#include <string>

namespace openac::app {

// `screen`: session, new (a new best), invalid, out, first (no best yet), untimed, view, assists, picture, wheel, results,
// results-new, results-first, results-none or results-long; race-pause (a race's pause), race or race-finishing (a race's
// results); free roam's: roam (the Weather tab, the Enhanced weather dry: Clouds), roam-rain (raining: Storm in the
// Clouds' place), roam-vanilla (the game's weather), roam-traffic (the Traffic tab), roam-no-lanes (Weather alone),
// roam-settings (the settings, no Weather in them). `headset`: as its
// panel has it, over a plain gray; else over a gray window of `width` x `height`. 0 when it was written to `out`.
int pause_shot(const std::string& out, const std::string& screen, bool headset, int width, int height);

} // namespace openac::app
