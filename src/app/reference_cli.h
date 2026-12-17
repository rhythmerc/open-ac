#pragma once
// The reference harness's open-ac side (docs/REFERENCE.md): a drive logged in Assetto Corsa (tools/ac-reference.py's
// ac.csv) driven again here on the same inputs, the pedals, the steering, the gear and the clutch's engagement as the
// game's telemetry shows them, from the place the game started the car (the layout's pit box), and written in the same
// columns.

#include "openac/sim/car_sim.h"

#include <string>

namespace openac::app {

struct ReferenceOptions {
    std::string trace;              // the game's log
    std::string track, layout, car; // folders; the layout's name
    std::string out;                // ours, the same columns
    double from = -1e30, to = 1e30; // the log's own clock (its t): where to begin and end
    double settle = 2;              // s at rest on its wheels before `from`
    sim::Aids aids;                 // as the game had them (the runner's meta.json)
};
// 0 when written.
int reference_replay(const ReferenceOptions& options);

} // namespace openac::app
