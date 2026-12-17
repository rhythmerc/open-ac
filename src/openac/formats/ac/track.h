#pragma once
// An Assetto Corsa track's folder (`content/tracks/<name>`): its layouts, the models each layout is drawn from, and the
// places the game names in them (starting grid, pits). docs/formats/assetto_corsa.md "Tracks".

#include "openac/base/types.h"
#include "openac/formats/ac/kn5.h"
#include "openac/formats/traffic_lanes.h"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace openac::ac {

struct TrackLayout {
    std::string root;   // the track's folder
    std::string layout; // the layout's folder name; empty for a track of one layout
    struct Model {
        std::string file;                   // a .kn5 in the track's folder
        std::array<float, 3> position{};    // [MODEL_n] POSITION
        std::array<float, 3> rotation{};    // [MODEL_n] ROTATION (read, not applied: every stock one is 0)
    };
    std::vector<Model> models;
    std::string data_dir() const; // <root>[/<layout>]/data: surfaces.ini, ...
    std::string ai_dir() const;   // <root>[/<layout>]/ai: fast_lane.ai, pit_lane.ai
    // Where its traffic lanes may be, best first (docs/TRAFFIC.md "Where the lanes come from"): the player's traffic
    // folder's (`<content>/traffic/<track>/<layout>`, then the track's), its ai and data folders, then the track's.
    std::vector<TrafficPlace> traffic_places() const;
};

// The layouts of the track at `root`: its subfolders holding a data folder, by name; empty for a track of one layout.
std::vector<std::string> track_layouts(const std::string& root);
// The layout `layout` (empty: the only one, or the first). None when the folder holds no model for it. `absent_too`:
// its models as named, whether their files are there or not (a track sent with its pack alone: stream/track_pack.h).
std::optional<TrackLayout> track_layout(const std::string& root, const std::string& layout, bool absent_too = false);

// The direction towards the sun (world, unit, +Y up) at the race's `sun_angle` (race.ini [LIGHTING] SUN_ANGLE: degrees,
// 16 an hour, 0 at 13:00, held within -80 .. 80) on a layout with this data/lighting.ini: [LIGHTING] SUN_PITCH_ANGLE
// (how far the 13:00 sun leans from overhead, degrees) towards SUN_HEADING_ANGLE (degrees); without the file or
// a key, 45 and 0, as AC has it. docs/formats/assetto_corsa.md "Tracks".
std::array<float, 3> sun_direction(std::string_view lighting_ini, float sun_angle);
std::array<float, 3> track_sun(const TrackLayout& layout, float sun_angle);
// The same path at any sun angle, around its whole circle: the sun sets at 90 and rises at -90 (270).
struct SunPath {
    float pitch = 45, heading = 0; // degrees
    std::array<float, 3> at(float sun_angle) const;
    // The axis the path turns about (unit, the way it turns: a sun angle's increase turns the sky about it so).
    std::array<float, 3> axis() const;
};
SunPath sun_path(std::string_view lighting_ini);
SunPath track_sun_path(const TrackLayout& layout);
// SUN_ANGLE for a time of day (hours since midnight).
inline float sun_angle_at(float hours) { return 16.0f * (hours - 13.0f); }

// A place the game names in a track's models: AC_START_n (the grid), AC_PIT_n (the pit boxes), AC_HOTLAP_START_n,
// AC_TIME_n_L / _R (timing lines). Its matrix as the model's node gives it (row vectors, the place in 12..14).
struct TrackPlace {
    std::string name;
    std::array<float, 16> matrix{};
    std::array<float, 3> position() const { return {matrix[12], matrix[13], matrix[14]}; }
    std::array<float, 3> forward() const { return {matrix[8], matrix[9], matrix[10]}; } // its +z
};
// The places in a model (nodes whose names start with "AC_"), in the model's order.
std::vector<TrackPlace> track_places(const Kn5& model);
// The places in the model file at `path`, its pictures and meshes passed over unread: quick on a track of hundreds of
// megabytes. Empty when the file cannot be read as a model.
std::vector<TrackPlace> read_track_places(const std::string& path);

// A layout's line around the lap (`ai/fast_lane.ai`): points in order, each with its distance along the line from the
// first (metres). docs/formats/assetto_corsa.md "Tracks".
struct AiLine {
    struct Point {
        std::array<float, 3> position{};
        float distance = 0;
        // What the line's recording has here (all 0 in a file without it): the speed of the car that recorded it, m/s, and
        // the road's width to its left and right, m.
        float speed = 0, left = 0, right = 0;
    };
    std::vector<Point> points;
    float length() const { return points.empty() ? 0.0f : points.back().distance; }
    // The place `metres` along the line (wrapped around its length) and the line's direction there (unit, level).
    std::array<float, 3> at(float metres, std::array<float, 3>* forward = nullptr) const;
};
// None when the bytes are not a line of at least two points.
std::optional<AiLine> parse_ai_line(const gt3r::Bytes& bytes);
std::optional<AiLine> read_ai_line(const TrackLayout& layout); // its ai/fast_lane.ai

} // namespace openac::ac
