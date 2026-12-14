#pragma once
// Where a car starts on a track: a place the track names (AC_PIT_n, AC_START_n, AC_HOTLAP_START_n) with ground under it.

#include "openac/formats/ac/track.h"
#include "openac/sim/track_collision.h"

#include <functional>
#include <optional>
#include <vector>

namespace openac::sim {

// The ground a car put at `at` stands on: the first hit down from `above` over it to `below` under it. (Places stand
// up to 8 m over their ground: Black Cat County's last pit boxes. docs/formats/assetto_corsa.md "Tracks".)
std::optional<RayHit> ground_under(const Ground& ground, const V3& at, double above = 3, double below = 20);

// Whether `name` is one of the places a car starts from: AC_PIT_n, AC_START_n, AC_HOTLAP_START_n.
bool is_start_place(const std::string& name);

// `wanted` when it has ground under it (ground_under), else the nearest of `places` that is a starting place and has;
// nullptr when none has. `ready(at)` is called before the ground at each is looked at (a streamed track's loaded there).
const ac::TrackPlace* start_with_ground(const std::vector<ac::TrackPlace>& places, const ac::TrackPlace& wanted, const Ground& ground,
                                        const std::function<void(const V3&)>& ready = {});

} // namespace openac::sim
