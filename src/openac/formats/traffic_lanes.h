#pragma once

// A track's traffic lanes, as traffic servers have them (docs/formats/traffic.md): lines one car wide, each a list of
// points, joined at junctions where a car may leave one lane for another. They come in a package `fast_lane.aip` (a zip
// of lane files and a config.yml naming the junctions) in the layout's ai folder.

#include "base/bytes.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace openac {

struct TrafficLanes {
    enum class Signal { none, left, right };

    struct Point {
        std::array<float, 3> position{}; // the track's frame
        float radius = 0;                // the bend's radius here, m (large on straights)
        float camber = 0;                // the road's lean across, radians
    };
    struct Lane {
        std::string name; // its file's name, e.g. fast_lane12.ai
        std::vector<Point> points;
        bool loop = false; // its last point leads back to its first (they are less than 50 m apart)
    };
    // A way from one lane's point onto another's (or the same lane's). `lane_end`: the lane's end joined on (its last
    // point's only way on, taken always); otherwise a branch taken with `chance` by a car passing `from_point`.
    struct Junction {
        std::string name;
        int from_lane = 0, from_point = 0, to_lane = 0, to_point = 0;
        float chance = 1;
        bool lane_end = false;
        Signal when_taken = Signal::none, when_not_taken = Signal::none;
        float signal_before = 75, signal_after = 50; // m: the signal from this far before the junction to this far past
    };

    std::string track, author; // as the package names them (empty when it does not)
    int version = 0;
    std::vector<Lane> lanes;
    std::vector<Junction> junctions;

    int lane_named(const std::string& name) const; // -1 when none is
};

// One lane file: either kind, a racing line (version 7: its 18 values each point, of which the radius and camber
// are kept) or a traffic tool's (version -1: position, radius and camber alone). None when the bytes are neither or
// hold fewer than two points.
std::optional<TrafficLanes::Lane> parse_traffic_lane(const gt3r::Bytes& bytes, const std::string& name);

// A package's lanes and its config.yml's junctions. `error`, when given, says why it gives none: not a zip, no lane
// file, a lane that won't read, a junction naming a lane or point that isn't there.
std::optional<TrafficLanes> parse_traffic_package(const gt3r::Bytes& aip, std::string* error = nullptr);

// The first of these folders' fast_lane.aip: the layout's ai folder, then the track's (one package for every layout of
// it); none without one.
std::optional<TrafficLanes> read_traffic_lanes(const std::vector<std::string>& ai_dirs, std::string* error = nullptr);

// Whose the lanes are and how much road they make, as the launcher and the pause screen credit them: "Lanes by <author> ·
// 104 lanes, 564 km" (without "Lanes by ..." when the package names none).
std::string lanes_credit(const TrafficLanes& lanes);

} // namespace openac
