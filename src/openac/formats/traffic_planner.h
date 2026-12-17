#pragma once

// Custom Shaders Patch's traffic planner's grid, `traffic.json` (beside a layout's surfaces.ini), read as traffic lanes
// (docs/formats/traffic.md "traffic.json"). The planner (x4fab's, in CSP's extension/lua/tools/csp-traffic-tool,
// public domain: CC0) keeps each lane as a few points (some 18 m apart) on a smooth curve, and its intersections as
// outlines on the ground: a lane is joined to another only inside one, a car coming in on one lane leaving on any other
// that goes out of it (as its rules allow), along a curve between the two.
//
// Read as lanes like a server's: each lane's curve taken every 1.5 m, half a metre over the road as recorded lanes run;
// a branch from each lane coming into an intersection onto a short lane of its own along the curve to each one it may
// leave on, joined on to that one's way out; each point's speed limit from its lane's role, or an area's. A lane that
// begins or ends inside an intersection is cut at its edge. Not read: who gives way (priorities), traffic lights.

#include "openac/formats/traffic_lanes.h"

#include <optional>
#include <string>
#include <string_view>

namespace openac {

// None, and `error` why, when it isn't the planner's JSON or has no lane of two points or more.
std::optional<TrafficLanes> parse_traffic_planner(std::string_view json, std::string* error = nullptr);

} // namespace openac
