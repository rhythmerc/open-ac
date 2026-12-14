#pragma once
// Cars driven round a layout by the driver (sim/driver.h), without a window: their laps, and what went wrong.

#include <string>
#include <vector>

namespace openac::app {

struct DriveCheckOptions {
    std::string track, layout;      // the track's folder; its layout (empty: the only one, or each)
    std::vector<std::string> cars;  // folders
    int laps = 5;
    bool together = false; // all at once from the grid (sim::Field), the cars over again until its places are full
    unsigned seed = 1;              // together: who drives (sim::Field::reset; 0: all alike)
    double strength = 1;            // theirs (sim::PaceOptions::strength)
    double trace = 0;               // print the car's state every so many seconds (one car)
    float wind = 0, wind_heading = 60; // the air about the cars (--wind <km/h>[,<degrees>]; sim/wind.h), gusting
    float wetness = 0, water = 0;   // the road (--rain <intensity>,<wetness>,<water>; sim/wet_grip.h), all along
};
// Prints a line a car; how many did not lap cleanly, or -1 without a track.
int drive_check(const DriveCheckOptions& options);

} // namespace openac::app
