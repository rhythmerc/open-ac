#pragma once

// A track's traffic lanes, as traffic servers have them (docs/formats/traffic.md): lines one car wide, each a list of
// points, joined at junctions where a car may leave one lane for another. They come in a package `fast_lane.aip` (a zip
// of lane files and a config.yml naming the junctions), as those files loose, as Custom Shaders Patch's traffic
// planner's traffic.json (formats/traffic_planner.h), or as a layout's racing line alone; in the player's traffic
// folder (`<content>/traffic/<track>`) or the track's own (docs/TRAFFIC.md "Where the lanes come from").

#include "base/bytes.h"

#include <array>
#include <utility>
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
        float speed_limit = 0;           // m/s, the road's limit here; 0: none named (a server's lanes)
    };
    struct Lane {
        std::string name; // its file's name, e.g. fast_lane12.ai
        std::vector<Point> points;
        bool loop = false; // its last point leads back to its first (they are less than 50 m apart)
        bool lane_changes = true; // cars may change onto it and off it where another lane runs beside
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
    // What they were read as: a package (fast_lane.aip), lane files (loose), the traffic planner's (traffic.json) or the
    // racing line; and the file or folder.
    enum class Kind { package, files, planner, racing_line };
    Kind kind = Kind::package;
    std::string from;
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

// Lane files as a package holds them, by name (config.yml and *.ai; others left out), as one: what a package or a
// folder of them gives.
std::optional<TrafficLanes> parse_traffic_files(const std::vector<std::pair<std::string, gt3r::Bytes>>& files, std::string* error = nullptr);

// A folder's lane files (fast_lane*.ai and its config.yml, as a traffic server reads them without a package): how many
// fast_lane*.ai it has, and whether a config.yml; and them read.
int traffic_lane_files(const std::string& folder, bool* config = nullptr);
std::optional<TrafficLanes> read_traffic_folder(const std::string& folder, std::string* error = nullptr);

// Whatever `path` is: a package (.aip), the traffic planner's traffic.json (.json), one lane file (.ai: a racing line,
// say) or a folder of lane files.
std::optional<TrafficLanes> read_traffic_path(const std::string& path, std::string* error = nullptr);

// Where a layout's lanes may be, best first (docs/TRAFFIC.md "Where the lanes come from"): `traffic` the player's
// folders for them (`<content>/traffic/<track>/<layout>`, then `<content>/traffic/<track>`), `ai` the layout's ai folder
// then the track's, `data` its data folder then the track's. A package first, in each in turn; then lane files (in the
// track's own folders, a config.yml or more than one: a single fast_lane.ai there is the racing line); then a
// traffic.json; last the layout's racing line, its own ai folder's fast_lane.ai.
struct TrafficPlace {
    TrafficLanes::Kind kind = TrafficLanes::Kind::package;
    std::string path;     // the file, or the folder of lane files
    bool players = false; // in the player's traffic folder
};
std::vector<TrafficPlace> traffic_places(const std::vector<std::string>& traffic, const std::vector<std::string>& ai,
                                         const std::vector<std::string>& data);
// The best of them there, read; none (`error`: where it looked) without any. One there that doesn't read is the answer
// all the same (the error says why), not passed over for the next.
std::optional<TrafficLanes> read_traffic_lanes(const std::vector<TrafficPlace>& places, std::string* error = nullptr);
// Whether any of them is there (nothing read: the launcher asks it of every layout).
std::optional<TrafficPlace> find_traffic_lanes(const std::vector<TrafficPlace>& places);

// The player's traffic folder for a track at `track_root` (`<content>/tracks/<id>`): `<content>/traffic/<id>`, by the
// path's own text (a headset's picked folder has content:// paths).
std::string traffic_folder(const std::string& track_root);

// Whose the lanes are and how much road they make, as the launcher and the pause screen credit them: "Lanes by <author> ·
// 104 lanes, 564 km" (without "Lanes by ..." when the package names none; "The racing line · 42 km" for that).
std::string lanes_credit(const TrafficLanes& lanes);

} // namespace openac
