#include "openac/race/start.h"

#include "openac/hud/lap_timer.h"

#include <algorithm>

namespace openac::race {

double start_along(const sim::RacingLine& line, const std::vector<ac::TrackPlace>& places) {
    const auto pole = std::find_if(places.begin(), places.end(), [](const ac::TrackPlace& p) { return p.name == "AC_START_0"; });
    const auto gates = hud::timing_gates(places);
    // The gate is level: its height the pole's, which is near it (the line's find weighs height, for roads over roads).
    if (!gates.empty()) {
        const hud::Gate& g = gates[0];
        const double y = pole != places.end() ? pole->position()[1] : line.at(0).position.y;
        return line.find({(g.left[0] + g.right[0]) / 2, y, (g.left[1] + g.right[1]) / 2});
    }
    if (pole != places.end()) return line.find({pole->position()[0], pole->position()[1], pole->position()[2]});
    return 0;
}

} // namespace openac::race
