#pragma once

// open-ac --traffic-check --track <folder> [--layout <name>] [--lanes <fast_lane.aip>]: a track's traffic lanes
// (docs/TRAFFIC.md) read, and how they sit on its road, without a window.

#include <string>

namespace openac::app {

struct TrafficCheckOptions {
    std::string track, layout; // the track's folder; its layout (empty: the only one, or the first)
    std::string lanes;         // a package to read in place of the layout's ai/fast_lane.aip
    double seconds = 0;        // then the traffic run this long around a player driving the lanes (docs/TRAFFIC.md)
};
// Prints the lanes, their junctions, and each lane's height over the road; 0 when every lane read.
int traffic_check(const TrafficCheckOptions& options);

} // namespace openac::app
