#pragma once
// A race's grid: which car and skin stands on each of a track's places, from the session's few choices. The launcher
// shows it and gives the same to the drive. docs/RACE.md.

#include "openac/launcher/library.h"
#include "openac/launcher/session.h"

#include <functional>
#include <string>
#include <vector>

namespace openac::launcher {

struct GridCar {
    std::string car, skin; // folders' names; skin "" when the car has none
    bool player = false;
    bool operator==(const GridCar&) const = default;
};

// How many cars a layout's grid holds: its starting places (`starts`: AC_START_0 on, as read from its models; below 0 before
// they are), no more than its pit boxes (`boxes`; 0: not said). At least 1.
int grid_places(int starts, int boxes);

// The cars `car` races with, the nearest in power for their weight first and itself last: those of its group (Car::group)
// within a tenth of its own; fewer than seven, filled up to seven with the nearest of its kind (Car::kind). With fewer than
// two the reach widens, to a fifth at most: a grid with few like it has more of those and of itself, not faster or slower
// ones. A car whose file gives no power or weight races its whole group, and is in no other car's field.
std::vector<std::string> race_class(const Library& library, const std::string& car);

// The session's grid, the first place first: the player on their place and Session::opponents others, as Session::fill
// has them, each car's skins taken in turn after the player's. `skins` gives a car's (skin_ids).
std::vector<GridCar> race_grid(const Session& s, const Library& library,
                               const std::function<std::vector<std::string>(const std::string& car)>& skins);

// The opponents and the player's place held to what a grid of `places` takes.
void fit_grid(Session& s, int places);

// The place (the track's name for it) the player starts from: theirs on the grid, or without one Session::start's.
std::string start_place(const Session& s, const std::vector<GridCar>& grid);

} // namespace openac::launcher
