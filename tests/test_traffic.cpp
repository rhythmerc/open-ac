// Traffic: zip archives, and the traffic lanes a package holds (src/openac/formats/zip.h, traffic_lanes.h), from small
// packages put together here.

#include "openac/formats/traffic_lanes.h"
#include "openac/formats/traffic_planner.h"
#include "openac/formats/zip.h"
#include "test_framework.h"
#include "traffic_files.h"

#include "base/gzip.h"

#include <cmath>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace openac;
using gt3r::Bytes;
using namespace traffic_files;

namespace {

Bytes text(const std::string& s) { return Bytes(s.begin(), s.end()); }

} // namespace

TEST(zip_stored_and_deflated) {
    const Bytes hello = text("hello, hello, hello, hello"), empty;
    for (bool deflate : {false, true}) {
        const auto files = read_zip(zip_of({{"a/hello.txt", hello}, {"empty", empty}}, deflate));
        CHECK(files && files->size() == 2);
        CHECK((*files)[0].name == "a/hello.txt" && (*files)[0].data == hello && (*files)[1].data.empty());
    }
    CHECK(!read_zip(text("not a zip at all, long enough to look for its end record")));
    Bytes cut = zip_of({{"x", hello}}, false);
    cut.erase(cut.begin() + 40); // the data no longer where the directory says
    CHECK(!read_zip(cut));
}

TEST(traffic_lane_files) {
    const auto lane = parse_traffic_lane(lane_file(3), "fast_lane1.ai");
    CHECK(lane && lane->points.size() == 3 && lane->name == "fast_lane1.ai" && !lane->loop);
    CHECK(lane->points[1].position[0] == 30 && lane->points[1].radius == 501 && std::fabs(lane->points[2].camber - 0.01f) < 1e-6f);
    CHECK(!parse_traffic_lane(lane_file(1), "x") && !parse_traffic_lane(Bytes(6, 0), "x"));
    Bytes short_one = lane_file(3);
    short_one.resize(short_one.size() - 1);
    CHECK(!parse_traffic_lane(short_one, "x"));

    // The ends under 50 m apart: a loop. A last point without a bend: straight.
    Bytes ring = lane_file(5); // 0 .. 120 m, then its last point brought back to 20 m with no radius
    const float back = 20;
    std::memcpy(&ring[8 + 4 * 20], &back, 4);
    std::memset(&ring[8 + 4 * 20 + 12], 0, 4);
    const auto round = parse_traffic_lane(ring, "r");
    CHECK(round && round->loop && round->points.back().radius == 1000);

    // A racing line (version 7): the radius its 5th value, the camber the 8th times the 9th.
    Bytes v7;
    put32(v7, 7), put32(v7, 2), put32(v7, 0), put32(v7, 0);
    for (int i = 0; i < 2; ++i) putf(v7, 100.0f * i), putf(v7, 0), putf(v7, 0), putf(v7, 100.0f * i), put32(v7, uint32_t(i));
    put32(v7, 2);
    for (int i = 0; i < 2; ++i)
        for (int k = 0; k < 18; ++k) putf(v7, k == 4 ? 250.0f : k == 7 ? 0.05f : k == 8 ? -1.0f : 0.0f);
    const auto line = parse_traffic_lane(v7, "fast_lane.ai");
    CHECK(line && line->points.size() == 2 && line->points[0].radius == 250 && std::fabs(line->points[0].camber + 0.05f) < 1e-6f);
}

TEST(traffic_package) {
    const std::string config = "Track: test_track\n"
                               "Author: someone # a comment\n"
                               "Version: 3\n"
                               "Splines:\n"
                               "- Name: fast_lane1.ai\n"
                               "  Junctions:\n"
                               "#  - Name: an old one, left out\n"
                               "#    Start: 1\n"
                               "  - Name: 1 to 2\n"
                               "    Start: 2\n"
                               "    End: fast_lane2.ai@0\n"
                               "    Probability: 0.25\n"
                               "    IndicateWhenTaken: Left\n"
                               "    IndicateWhenNotTaken: Right\n"
                               "  ConnectEnd: fast_lane3.ai@1\n"
                               "- Name: fast_lane2.ai\n"
                               "  ConnectEnd: \"fast_lane1.ai@4\"\n"
                               "  IndicateEnd: Right\n"
                               "- Name: fast_lane3.ai\n";
    const Bytes aip = zip_of({{"config.yml", text(config)}, {"fast_lane1.ai", lane_file(6)}, {"fast_lane2.ai", lane_file(4, 3)},
                              {"fast_lane3.ai", lane_file(8, -500)}},
                             true);
    std::string error;
    const auto lanes = parse_traffic_package(aip, &error);
    CHECK(lanes && error.empty());
    CHECK(lanes->track == "test_track" && lanes->author == "someone" && lanes->version == 3 && lanes->lanes.size() == 3);
    CHECK(lanes->lane_named("fast_lane2.ai") == 1 && lanes->lane_named("nope") == -1);
    CHECK(lanes->junctions.size() == 3);
    // Lane 1's end first (its ConnectEnd), then its junction, then lane 2's end.
    const auto& end1 = lanes->junctions[0];
    CHECK(end1.lane_end && end1.from_lane == 0 && end1.from_point == 5 && end1.to_lane == 2 && end1.to_point == 1 && end1.chance == 1);
    CHECK(end1.signal_before == 150 && end1.signal_after == 10);
    const auto& branch = lanes->junctions[1];
    CHECK(!branch.lane_end && branch.name == "1 to 2" && branch.from_lane == 0 && branch.from_point == 2 && branch.to_lane == 1);
    CHECK(branch.to_point == 0 && branch.chance == 0.25f && branch.when_taken == TrafficLanes::Signal::left);
    CHECK(branch.when_not_taken == TrafficLanes::Signal::right && branch.signal_before == 75 && branch.signal_after == 50);
    const auto& end2 = lanes->junctions[2];
    CHECK(end2.lane_end && end2.from_lane == 1 && end2.from_point == 3 && end2.to_lane == 0 && end2.to_point == 4);
    CHECK(end2.when_taken == TrafficLanes::Signal::right);

    // Without a config: the lanes alone. A junction to a point that isn't there: none, and why.
    const auto bare = parse_traffic_package(zip_of({{"fast_lane1.ai", lane_file(2)}}, false));
    CHECK(bare && bare->lanes.size() == 1 && bare->junctions.empty());
    const std::string bad = "Splines:\n- Name: fast_lane1.ai\n  ConnectEnd: fast_lane1.ai@9\n";
    CHECK(!parse_traffic_package(zip_of({{"config.yml", text(bad)}, {"fast_lane1.ai", lane_file(2)}}, false), &error));
    CHECK(error.find("ConnectEnd") != std::string::npos);
    CHECK(!parse_traffic_package(zip_of({{"config.yml", text(config)}}, false), &error) && error.find("no lane") != std::string::npos);
}

// Where a layout's lanes come from (docs/TRAFFIC.md "Where the lanes come from"): a package before lane files, lane
// files before the traffic planner's, never the racing line; within each the player's traffic folder (the layout's,
// then the track's) before the track's own (the layout's, then the track's).
TEST(traffic_lanes_found) {
    const std::filesystem::path content = gt3r::test::temp_dir("traffic-found");
    const std::filesystem::path track = content / "tracks" / "track", mine = content / "traffic" / "track";
    const auto put = [](const std::filesystem::path& file, const Bytes& b) {
        std::filesystem::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
    };
    CHECK(traffic_folder(track.string()) == (content / "traffic" / "track").string());
    CHECK(traffic_folder("content://tree/x/document/x%2Fcontent/tracks/srp/") == "content://tree/x/document/x%2Fcontent/traffic/srp");
    const auto places = traffic_places({(mine / "gp").string(), mine.string()}, {(track / "gp" / "ai").string(), (track / "ai").string()},
                                       {(track / "gp" / "data").string(), (track / "data").string()});
    const auto found = [&](TrafficLanes::Kind kind, const std::filesystem::path& path) {
        const auto f = find_traffic_lanes(places);
        return f && f->kind == kind && f->path == path.string();
    };
    std::string error;
    CHECK(!read_traffic_lanes(places, &error) && error.find("no traffic lanes") != std::string::npos);
    // The racing line alone (one fast_lane.ai in the layout's ai folder): no traffic; read as a lane only when given.
    Bytes v7;
    put32(v7, 7), put32(v7, 3), put32(v7, 0), put32(v7, 0);
    for (int i = 0; i < 3; ++i) putf(v7, 100.0f * i), putf(v7, 0), putf(v7, 0), putf(v7, 100.0f * i), put32(v7, uint32_t(i));
    put32(v7, 3);
    for (int i = 0; i < 3 * 18; ++i) putf(v7, 0);
    put(track / "gp" / "ai" / "fast_lane.ai", v7);
    put(track / "gp" / "ai" / "pit_lane.ai", v7);
    CHECK(!find_traffic_lanes(places) && !read_traffic_lanes(places));
    const auto line = read_traffic_path((track / "gp" / "ai" / "fast_lane.ai").string());
    CHECK(line && line->kind == TrafficLanes::Kind::racing_line && line->lanes.size() == 1 && lanes_credit(*line) == "The racing line \xC2\xB7 0 km");
    // The traffic planner's, the track's.
    const std::string grid = R"({"lanes":[{"id":1,"name":"L","points":[[0,0,0],[0,0,50],[0,0,100]]}]})";
    put(track / "data" / "traffic.json", text(grid));
    CHECK(found(TrafficLanes::Kind::planner, track / "data" / "traffic.json"));
    // Lane files in the track's ai folder: a config.yml or more than one (two here).
    put(track / "ai" / "fast_lane1.ai", lane_file(2)), put(track / "ai" / "fast_lane2.ai", lane_file(3));
    CHECK(found(TrafficLanes::Kind::files, track / "ai"));
    const auto loose = read_traffic_lanes(places);
    CHECK(loose && loose->kind == TrafficLanes::Kind::files && loose->lanes.size() == 2);
    // The player's: one lane file is lanes there; the planner's for the layout, after lane files all the same.
    put(mine / "gp" / "traffic.json", text(grid));
    CHECK(found(TrafficLanes::Kind::files, track / "ai"));
    put(mine / "fast_lane1.ai", lane_file(4));
    CHECK(found(TrafficLanes::Kind::files, mine));
    // A package: the track's, before any lane files; the player's for the track before it, the player's for the
    // layout before that.
    put(track / "ai" / "fast_lane.aip", zip_of({{"fast_lane1.ai", lane_file(2)}}, false));
    CHECK(found(TrafficLanes::Kind::package, track / "ai" / "fast_lane.aip"));
    put(mine / "fast_lane.aip", zip_of({{"fast_lane1.ai", lane_file(2)}, {"fast_lane2.ai", lane_file(3)}}, false));
    CHECK(found(TrafficLanes::Kind::package, mine / "fast_lane.aip"));
    put(mine / "gp" / "fast_lane.aip", zip_of({{"a.ai", lane_file(2)}, {"b.ai", lane_file(2)}, {"c.ai", lane_file(2)}}, false));
    const auto best = read_traffic_lanes(places);
    CHECK(best && best->kind == TrafficLanes::Kind::package && best->lanes.size() == 3 && best->from == (mine / "gp" / "fast_lane.aip").string());
    // One that doesn't read is the answer all the same.
    put(mine / "gp" / "fast_lane.aip", text("not a zip"));
    CHECK(!read_traffic_lanes(places, &error) && error.find("zip") != std::string::npos);
}

// The traffic planner's grid (docs/formats/traffic.md "traffic.json"): a crossroads 20 m square at the middle. East
// (+x, no role: the third's limit) and West (-x, the fourth role's, kept to its lane) cross North (+z, the first
// role's); Ends comes down from the north and ends inside it. East may not turn onto North; an area sets 30 km/h on
// part of East.
TEST(traffic_planner_grid) {
    const std::string grid = R"({
      "rules": {"laneRoles": [{"name": "Parking", "priority": -8, "speedLimit": 40}, {"name": "Secondary", "priority": -4, "speedLimit": 60},
                              {"name": "Main", "priority": 0, "speedLimit": 80}, {"name": "Highway", "priority": 4, "speedLimit": 110}]},
      "lanes": [
        {"id": 1, "name": "East", "priorityOffset": 0, "params": [], "loop": false, "points": [[-150, 0, -2], [-60, 0, -2], [60, 0, -2], [150, 0, -2]]},
        {"id": 2, "name": "West", "role": 4, "params": {"allowLaneChanges": false}, "loop": false, "points": [[150, 0, 2], [0, 0, 2], [-150, 0, 2]]},
        {"id": 3, "name": "North", "role": 1, "params": [], "loop": false, "points": [[-2, 0, -150], [-2, 0, 150]]},
        {"id": 4, "name": "Ends", "params": [], "loop": false, "points": [[2, 0, 150], [2, 0, 70], [2, 0, 0]]},
        {"id": 5, "name": "Dot", "params": [], "loop": false, "points": [[500, 0, 500]]}
      ],
      "areas": [{"id": 1, "name": "Slow", "params": {"speedLimit": 30, "customSpeedLimit": true},
                 "shapes": [[[100, 0, -10], [140, 0, -10], [140, 0, 10], [100, 0, 10]]]}],
      "intersections": [{"id": 1, "name": "Cross", "points": [[-10, 0, -10], [10, 0, -10], [10, 0, 10], [-10, 0, 10]],
                         "disallowedTrajectories": [[1, 3]]}]
    })";
    std::string error;
    const auto lanes = parse_traffic_planner(grid, &error);
    CHECK(lanes && error.empty() && lanes->kind == TrafficLanes::Kind::planner);
    // The four lanes (the one-point one left out) and five ways across: West onto North; North onto East and West;
    // Ends onto East and West.
    CHECK(lanes->lanes.size() == 9 && lanes->junctions.size() == 10);
    const auto& east = lanes->lanes[0];
    CHECK(east.name == "East" && east.lane_changes && !lanes->lanes[1].lane_changes);
    // Every 1.5 m or so, half a metre over the ground.
    CHECK(east.points.size() >= 199 && east.points.size() <= 201 && std::fabs(east.points[10].position[1] - 0.5f) < 1e-4f);
    const auto limit_at = [&](float x) {
        for (const auto& p : east.points)
            if (std::fabs(p.position[0] - x) < 1) return p.speed_limit * 3.6f;
        return -1.0f;
    };
    CHECK(std::fabs(limit_at(-100) - 80) < 0.01f && std::fabs(limit_at(120) - 30) < 0.01f);
    CHECK(std::fabs(lanes->lanes[1].points[0].speed_limit * 3.6f - 110) < 0.01f && std::fabs(lanes->lanes[2].points[0].speed_limit * 3.6f - 40) < 0.01f);
    // Ends is cut where it comes in.
    const auto& ends = lanes->lanes[3];
    CHECK(ends.points.back().position[2] > 10 && ends.points.back().position[2] < 12);
    // The straight one is the lane itself; East has no way off it (no U-turn onto West, not allowed onto North).
    for (const auto& j : lanes->junctions) CHECK(j.from_lane != 0);
    // West onto North: a left turn (up x forward, the tracks' left), as likely as the straighter way on weighs it.
    const TrafficLanes::Junction* west_north = nullptr;
    for (const auto& j : lanes->junctions)
        if (j.from_lane == 1 && !j.lane_end) west_north = &j;
    CHECK(west_north && west_north->when_taken == TrafficLanes::Signal::left && std::fabs(west_north->chance - 1.1f / 3.2f) < 1e-4f);
    const auto& way = lanes->lanes[size_t(west_north->to_lane)];
    CHECK(way.name == "Cross: West to North" && !way.lane_changes);
    CHECK(way.points.front().position[0] < 10 && way.points.back().position[2] > 0 && way.points.back().position[2] < 12);
    const auto onto = std::find_if(lanes->junctions.begin(), lanes->junctions.end(), [&](const TrafficLanes::Junction& j) { return j.lane_end && j.from_lane == west_north->to_lane; });
    CHECK(onto != lanes->junctions.end() && onto->to_lane == 2 && onto->from_point == int(way.points.size()) - 1);
    CHECK(std::fabs(way.points[way.points.size() / 2].speed_limit * 3.6f - 40) < 0.01f); // (the slower of the two)
    // Ends has no lane on: its two ways are all, one taken half the time, then the other always.
    std::vector<float> from_ends;
    for (const auto& j : lanes->junctions)
        if (j.from_lane == 3) {
            from_ends.push_back(j.chance);
            CHECK(j.from_point == int(ends.points.size()) - 1);
        }
    CHECK(from_ends.size() == 2 && std::fabs(from_ends[0] - 0.5f) < 1e-4f && from_ends[1] == 1);
    // North onto East: a left turn; onto West: a right one.
    for (const auto& j : lanes->junctions)
        if (j.from_lane == 2 && !j.lane_end)
            CHECK(j.when_taken == (lanes->lanes[size_t(j.to_lane)].name == "Cross: North to East" ? TrafficLanes::Signal::left : TrafficLanes::Signal::right));

    CHECK(!parse_traffic_planner("{\"lanes\": []}", &error) && error.find("no lane") != std::string::npos);
    CHECK(!parse_traffic_planner("[1, 2", &error) && error.find("JSON") != std::string::npos);
}

// The traffic that drives (src/openac/traffic/traffic.h), on lanes made up here.

#include "openac/traffic/traffic.h"
#include "openac/hud/track_map.h"

namespace {

// A straight lane along +x at z, `length` m, a point each 1.5 m, every point's radius `radius`.
TrafficLanes::Lane straight(const std::string& name, float length, float z = 0, float radius = 5000, float x0 = 0) {
    TrafficLanes::Lane l;
    l.name = name;
    for (float x = 0; x <= length; x += 1.5f) l.points.push_back({{x0 + x, 0.5f, z}, radius, 0});
    return l;
}

} // namespace

TEST(traffic_free_road_and_following) {
    TrafficLanes lanes;
    lanes.lanes.push_back(straight("a", 3000));
    traffic::Traffic t(lanes);
    t.place(0, 0, 0, 25);
    for (int i = 0; i < 30 * 36; ++i) t.step(1 / 36.0);
    CHECK(t.cars().size() == 1 && std::fabs(t.cars()[0].speed - 25) < 0.3f); // up to its top speed and held there
    CHECK(t.cars()[0].forward[0] > 0.99f && std::fabs(t.cars()[0].position[2]) < 1e-3f);

    // A slow car ahead: the faster one closes up and keeps about its gap (3 m + 1.5 s), never touching.
    t.clear();
    t.place(0, 200, 10, 10);
    t.place(0, 0, 25, 25);
    double least = 1e9;
    for (int i = 0; i < 60 * 36; ++i) {
        t.step(1 / 36.0);
        const auto& c = t.cars();
        if (c.size() == 2) least = std::min(least, double(c[0].position[0] - c[1].position[0]) - t.params().car_length);
    }
    CHECK(t.cars().size() == 2 && least > 2);
    const double gap = t.cars()[0].position[0] - t.cars()[1].position[0] - t.params().car_length;
    CHECK(std::fabs(t.cars()[1].speed - 10) < 0.2f && gap > 15 && gap < 21);
    CHECK(!t.cars()[1].braking);

    // One stopped ahead: the other stops behind it, bumpers apart.
    t.clear();
    t.place(0, 300, 0, 0.01f);
    t.place(0, 0, 25, 25);
    for (int i = 0; i < 60 * 36; ++i) t.step(1 / 36.0);
    const double stopped = t.cars()[0].position[0] - t.cars()[1].position[0] - t.params().car_length;
    CHECK(t.cars()[1].speed < 0.1f && stopped > 1.5 && stopped < 4 && t.cars()[1].braking);
}

TEST(traffic_bends) {
    // 600 m straight, 150 m of a 50 m radius, then straight again.
    TrafficLanes lanes;
    lanes.lanes.push_back(straight("a", 1500));
    for (auto& p : lanes.lanes[0].points)
        if (p.position[0] >= 600 && p.position[0] <= 750) p.radius = 50;
    traffic::Traffic t(lanes);
    t.place(0, 0, 25, 25);
    const float most = std::sqrt(9.80665f * 0.65f * 50); // 17.9 m/s
    float in_bend = 0, at_500 = 0;
    for (int i = 0; i < 80 * 36 && !t.cars().empty(); ++i) {
        t.step(1 / 36.0);
        const auto& c = t.cars()[0];
        if (c.position[0] > 610 && c.position[0] < 740) in_bend = std::max(in_bend, c.speed);
        if (c.position[0] < 500) at_500 = c.speed;
    }
    CHECK(in_bend > 0 && in_bend < most + 0.5f && at_500 > 24); // slowed for it, and not long before
}

TEST(traffic_speed_limits) {
    // 40 km/h on the middle of a straight 2 km lane: a car that wants 25 m/s (90 km/h: an everyday driver) keeps to it
    // there, slowing before it (not long before), and a faster driver goes as much faster through it as it is.
    TrafficLanes lanes;
    lanes.lanes.push_back(straight("a", 2000));
    for (auto& p : lanes.lanes[0].points) p.speed_limit = p.position[0] >= 800 && p.position[0] <= 1200 ? 40 / 3.6f : 0;
    for (float want : {25.0f, 30.0f}) {
        traffic::Traffic t(lanes);
        t.place(0, 0, want, want);
        float in_zone = 0, at_500 = 0;
        for (int i = 0; i < 120 * 36 && !t.cars().empty(); ++i) {
            t.step(1 / 36.0);
            const auto& c = t.cars()[0];
            if (c.position[0] > 810 && c.position[0] < 1190) in_zone = std::max(in_zone, c.speed);
            if (c.position[0] < 500) at_500 = c.speed;
        }
        const float limit = 40 / 3.6f * want / 25;
        CHECK(in_zone > limit - 0.5f && in_zone < limit + 0.3f && at_500 > want - 1);
    }
}

TEST(traffic_junctions_and_ends) {
    // Lane a (600 m) branches at its point 100 onto b (on its left, 8 m over: too far to change lanes onto) a quarter
    // of the time, signalling left; a's end is joined onto c; b and c end.
    TrafficLanes lanes;
    lanes.lanes.push_back(straight("a", 600));
    lanes.lanes.push_back(straight("b", 900, -8, 5000, 160));
    lanes.lanes.push_back(straight("c", 900, 0, 5000, 610));
    TrafficLanes::Junction branch;
    branch.from_lane = 0, branch.from_point = 100, branch.to_lane = 1, branch.to_point = 0, branch.chance = 0.25f;
    branch.when_taken = TrafficLanes::Signal::left;
    lanes.junctions.push_back(branch);
    TrafficLanes::Junction end;
    end.from_lane = 0, end.from_point = int(lanes.lanes[0].points.size()) - 1, end.to_lane = 2, end.to_point = 0;
    end.lane_end = true;
    lanes.junctions.push_back(end);

    int took = 0, went_on = 0, signalled_right = 0, signalled_left_before = 0;
    traffic::Traffic t(lanes, {}, 7);
    for (int run = 0; run < 400; ++run) {
        t.clear();
        t.place(0, 0, 20, 20);
        bool left_before = false;
        for (int i = 0; i < 40 * 10 && !t.cars().empty(); ++i) {
            t.step(0.1);
            const auto& c = t.cars()[0];
            if (c.lane == 0 && c.position[0] > 90 && c.position[0] < 145 && c.signal == TrafficLanes::Signal::left) left_before = true;
            if (c.signal == TrafficLanes::Signal::right) ++signalled_right;
            if (c.lane == 1 && c.point > 10) {
                ++took, signalled_left_before += left_before;
                break;
            }
            if (c.lane == 2 && c.point > 10) {
                ++went_on;
                break;
            }
        }
    }
    CHECK(took + went_on == 400 && took > 70 && took < 130); // a quarter, give or take
    CHECK(signalled_left_before == took && signalled_right == 0);

    // A lane's end not joined on: the car is gone there.
    t.clear();
    t.place(1, 0, 20, 20);
    for (int i = 0; i < 60 * 10; ++i) t.step(0.1);
    CHECK(t.cars().empty() && t.ends_carried_on() == 0);

    // One that ends on another lane going its way (0.5 m beside it): it goes on along that one.
    TrafficLanes onto;
    onto.lanes.push_back(straight("short", 300, 0.5f));
    onto.lanes.push_back(straight("long", 1500, 0, 5000, -100));
    traffic::Traffic u(onto);
    CHECK(u.ends_carried_on() == 1);
    u.place(0, 0, 20, 20);
    for (int i = 0; i < 30 * 10; ++i) u.step(0.1);
    CHECK(u.cars().size() == 1 && u.cars()[0].lane == 1 && u.cars()[0].position[0] > 500);
}

TEST(traffic_around_the_focus) {
    // Four long parallel lanes; the focus in the middle, going along x: cars put on them out of reach of sight's
    // nearest 400 m, at most what the lanes want, none left past 1 km.
    TrafficLanes lanes;
    for (int k = 0; k < 4; ++k) lanes.lanes.push_back(straight("l" + std::to_string(k), 6000, 4.0f * k, 5000, -3000));
    traffic::Traffic t(lanes, {}, 3);
    traffic::Focus f;
    f.velocity = {20, 0, 0};
    float nearest_new = 1e9f, first_nearest = 1e9f;
    std::vector<uint32_t> seen;
    t.step(1 / 36.0, &f);
    const size_t first_count = t.cars().size();
    for (const auto& c : t.cars()) {
        seen.push_back(c.id);
        first_nearest = std::min(first_nearest, std::hypot(c.position[0] - f.position[0], c.position[2] - f.position[2]));
    }
    for (int i = 0; i < 30 * 36; ++i) {
        f.position[0] += 20 / 36.0f;
        t.step(1 / 36.0, &f);
        for (const auto& c : t.cars()) {
            if (std::find(seen.begin(), seen.end(), c.id) == seen.end()) {
                seen.push_back(c.id);
                nearest_new = std::min(nearest_new, std::hypot(c.position[0] - f.position[0], c.position[2] - f.position[2]));
            }
            CHECK(std::hypot(c.position[0] - f.position[0] - 100, c.position[2]) <= 1002); // (taken away the step after)
        }
    }
    // 4 lanes x about 2 km within 1 km, one car each 120 m: about 66, held to 60; all there from the first step, none
    // within 60 m then, and from then on put on 400 m away or more.
    CHECK(t.wanted() == 60 && int(t.cars().size()) > 40 && int(t.cars().size()) <= 60);
    CHECK(first_count > 40 && first_nearest >= 59 && nearest_new >= 380);
}

TEST(traffic_keeps_behind_the_player) {
    // The player stopped across the lane 300 m on: a car comes up and stops behind it; with `solid` off it drives through.
    TrafficLanes lanes;
    lanes.lanes.push_back(straight("a", 3000));
    traffic::Params p;
    p.max_cars = 0; // (none put on: only the one placed)
    traffic::Traffic t(lanes, p);
    traffic::Focus f;
    f.position = {300, 0.5f, 1.0f}; // a metre off the lane's middle
    t.place(0, 0, 25, 25);
    for (int i = 0; i < 40 * 36; ++i) t.step(1 / 36.0, &f);
    CHECK(t.cars().size() == 1 && t.cars()[0].speed < 0.1f);
    const float gap = 300 - t.cars()[0].position[0] - t.params().car_length;
    CHECK(gap > 1.5f && gap < 4);
    f.solid = false;
    for (int i = 0; i < 10 * 36; ++i) t.step(1 / 36.0, &f);
    CHECK(!t.cars().empty() && t.cars()[0].position[0] > 320);
}

TEST(traffic_density_and_area_map) {
    CHECK(traffic::density_spacing("light") == 240 && traffic::density_spacing("normal") == 120 && traffic::density_spacing("heavy") == 60);
    CHECK(traffic::density_spacing("?") == 120);
    { // As many as it wants at most anywhere: a 5 km straight lane, 2 km of it within 1 km of its middle.
        TrafficLanes lanes;
        lanes.lanes.push_back(straight("a", 5000));
        traffic::Params p;
        p.spacing = 60, p.max_cars = 10;
        const int most = traffic::Traffic(lanes, p).most_wanted();
        CHECK(most >= 2000 / 60 && most <= 2200 / 60 + 1); // (the grid's cells: a little more)
        p.spacing = 240;
        CHECK(traffic::Traffic(lanes, p).most_wanted() <= most / 4 + 1);
    }
    CHECK(hud::make_area_map({}) == nullptr && hud::make_area_map({{{0, 0}}}) == nullptr);
    std::vector<std::array<float, 2>> road;
    for (int i = 0; i <= 100; ++i) road.push_back({float(i), 5}); // 100 m along x, a point a metre
    const auto map = hud::make_area_map({road, {{0, 0}}}, 10, 300);
    CHECK(map && map->area() && map->roads.size() == 1 && map->radius == 300);
    CHECK(map->roads[0].size() == 11 && map->roads[0].back()[0] == 100); // every 10 m, the end kept
    CHECK(map->boxes[0] == (std::array<float, 4>{0, 5, 100, 5}));
    const std::vector<std::string> has = traffic::default_cars([](const std::string& k) { return k != "ks_toyota_ae86"; });
    CHECK(has.size() == 4 && has[0] == "ks_mazda_miata" && has[3] == "ks_audi_a1s1");
}

TEST(traffic_bumped) {
    // A car hit: stopped, hazards on, for 1 to 3 s, then away again.
    TrafficLanes lanes;
    lanes.lanes.push_back(straight("a", 3000));
    traffic::Traffic t(lanes);
    const uint32_t id = t.place(0, 0, 20, 20);
    t.step(0.1);
    t.bump(id, 12, true);
    double stopped_for = 0;
    for (int i = 0; i < 100; ++i) {
        t.step(0.05);
        if (t.cars()[0].hazards) {
            stopped_for += 0.05;
            CHECK(t.cars()[0].speed < 12);
        }
    }
    CHECK(stopped_for >= 1 && stopped_for <= 3.1 && t.cars()[0].speed > 3 && !t.cars()[0].hazards);
    // Pushed along without a hit: only faster.
    t.bump(id, 30, false);
    CHECK(t.cars()[0].speed == 30 && !t.cars()[0].hazards);
}

namespace {

// Three lanes along +x, 3.6 m apart: the left of a car going +x is -z (up x forward points left, as in the tracks'
// world), so with Japan's keep-left the slow lane is the one at z -7.2 and the fast lane the one at z 0.
TrafficLanes three_lanes(float length = 4000) {
    TrafficLanes lanes;
    lanes.lanes.push_back(straight("slow", length, -7.2f));
    lanes.lanes.push_back(straight("middle", length, -3.6f));
    lanes.lanes.push_back(straight("fast", length, 0));
    return lanes;
}

double closest_pair(const std::vector<traffic::Car>& cars) {
    double least = 1e9;
    for (size_t i = 0; i < cars.size(); ++i)
        for (size_t k = i + 1; k < cars.size(); ++k) {
            const auto &a = cars[i].position, &b = cars[k].position;
            least = std::min(least, double(std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2])));
        }
    return least;
}

const traffic::Car* car_of(const traffic::Traffic& t, uint32_t id) {
    for (const auto& c : t.cars())
        if (c.id == id) return &c;
    return nullptr;
}

} // namespace

TEST(traffic_lanes_beside) {
    const TrafficLanes lanes = three_lanes();
    traffic::Traffic t(lanes);
    CHECK(t.points_beside() > t.points() / 2);
    t.place(0, 100, 20, 20), t.place(1, 100, 20, 20), t.place(2, 100, 20, 20);
    t.step(0.01);
    CHECK(t.lanes_faster(t.cars()[0]) == 2 && t.lanes_faster(t.cars()[1]) == 1 && t.lanes_faster(t.cars()[2]) == 0);
    // Driving on the right: the other way round.
    traffic::Params right;
    right.keep_left = false;
    traffic::Traffic u(lanes, right);
    u.place(0, 100, 20, 20), u.place(2, 100, 20, 20);
    u.step(0.01);
    CHECK(u.lanes_faster(u.cars()[0]) == 0 && u.lanes_faster(u.cars()[1]) == 2);
    // A lane 8 m over is not beside it.
    TrafficLanes apart;
    apart.lanes.push_back(straight("a", 1000, 0));
    apart.lanes.push_back(straight("b", 1000, 8));
    CHECK(traffic::Traffic(apart).points_beside() == 0);
}

TEST(traffic_passes_and_keeps_left) {
    // A slow car (15 m/s) on the slow lane 300 m ahead of a fast one (30 m/s): the fast one signals right, moves out,
    // passes and comes back to the slow lane; never within a car's width of it.
    const TrafficLanes lanes = three_lanes();
    traffic::Traffic t(lanes, {}, 5);
    const uint32_t slow = t.place(0, 200, 15, 15), fast = t.place(0, 0, 30, 30);
    bool signalled_right = false, passed_right = false;
    double least = 1e9;
    int lane_after = -1;
    for (int i = 0; i < 90 * 36; ++i) {
        t.step(1 / 36.0);
        const traffic::Car *s = car_of(t, slow), *f = car_of(t, fast);
        if (!s || !f) break;
        least = std::min(least, closest_pair(t.cars()));
        if (f->changes == 0 && f->signal == TrafficLanes::Signal::right) signalled_right = true;
        if (std::fabs(f->position[0] - s->position[0]) < 2 && f->lane != 0) passed_right = true;
        if (f->position[0] > s->position[0] + 200) lane_after = f->lane;
    }
    const traffic::Car* f = car_of(t, fast);
    CHECK(f && signalled_right && passed_right && f->changes >= 2 && lane_after == 0);
    CHECK(least > 3);
    CHECK(f && t.lane_changes() == size_t(f->changes)); // the slow one, free, stays on the slow lane
}

TEST(traffic_changes_smoothly) {
    // A change takes a few seconds, the car's nose turned into it, not a jump.
    const TrafficLanes lanes = three_lanes();
    traffic::Traffic t(lanes, {}, 9);
    t.place(1, 100, 25, 25); // the middle lane, free: back to the slow lane
    float z = -3.6f, most_step = 0, most_turn = 0;
    double began = -1, ended = -1;
    for (int i = 0; i < 30 * 36; ++i) {
        t.step(1 / 36.0);
        const auto& c = t.cars()[0];
        most_step = std::max(most_step, std::fabs(c.position[2] - z)), z = c.position[2];
        most_turn = std::max(most_turn, -c.forward[2]);
        if (began < 0 && c.position[2] < -3.65f) began = i / 36.0;
        if (ended < 0 && c.position[2] < -7.15f) ended = i / 36.0;
    }
    CHECK(t.cars()[0].lane == 0 && std::fabs(t.cars()[0].position[2] + 7.2f) < 0.01f);
    CHECK(began >= 0 && ended - began > 2 && ended - began < 4.5);
    CHECK(most_step < 0.1f && most_turn > 0.02f && most_turn < 0.2f); // (towards -z, the left, as it moves over)
}

TEST(traffic_no_change_before_a_junction) {
    // Junctions on the slow lane each 150 m (never taken): no change off it is begun within 30 m before one.
    TrafficLanes lanes = three_lanes();
    for (int p = 100; p + 20 < int(lanes.lanes[0].points.size()); p += 100) {
        TrafficLanes::Junction j;
        j.from_lane = 0, j.from_point = p, j.to_lane = 1, j.to_point = p + 10, j.chance = 0;
        lanes.junctions.push_back(j);
    }
    traffic::Traffic t(lanes, {}, 11);
    for (int k = 0; k < 6; ++k) t.place(0, 150 + 120 * k, 12.0f + k, 12.0f + k); // slow ones ahead
    for (int k = 0; k < 6; ++k) t.place(0, 20 * k, 28, 28);
    int bad = 0, made = 0;
    std::vector<std::pair<uint32_t, std::pair<int, float>>> before; // id, (changes, x)
    for (int i = 0; i < 120 * 36; ++i) {
        before.clear();
        for (const auto& c : t.cars())
            if (c.lane == 0) before.push_back({c.id, {c.changes, c.position[0]}});
        t.step(1 / 36.0);
        for (const auto& c : t.cars())
            for (const auto& b : before)
                if (b.first == c.id && c.changes > b.second.first) {
                    // It left the slow lane at x: the next junction (each 150 m from 150 m) more than 30 m on.
                    const float x = b.second.second, next = 150.0f * std::ceil((x + 0.01f) / 150.0f);
                    ++made, bad += next - x < 29;
                }
    }
    CHECK(made > 3 && bad == 0);
}

TEST(traffic_drivers_differ) {
    // The traffic's own drivers on three lanes round a focus going along them: some far faster than the rest, the fast
    // lane quicker than the slow one, lane changes made, none inside another.
    const TrafficLanes lanes = three_lanes(8000);
    traffic::Traffic t(lanes, {}, 13);
    traffic::Focus f;
    f.position = {1000, 0.5f, -3.6f}, f.velocity = {25, 0, 0};
    f.solid = false;
    double least = 1e9, sum[3] = {}, count[3] = {};
    float fastest = 0, slowest = 1e9f;
    for (int i = 0; i < 180 * 36; ++i) {
        f.position[0] += 25 / 36.0f;
        t.step(1 / 36.0, &f);
        if (i < 10 * 36) continue;
        least = std::min(least, closest_pair(t.cars()));
        for (const auto& c : t.cars()) {
            fastest = std::max(fastest, c.top_speed), slowest = std::min(slowest, c.top_speed);
            if (c.change_start < 0) sum[c.lane] += c.speed, ++count[c.lane];
        }
    }
    CHECK(fastest > 125 / 3.6f && slowest < 72 / 3.6f);
    CHECK(count[0] > 0 && count[2] > 0 && sum[2] / count[2] > sum[0] / count[0] + 1);
    CHECK(t.lane_changes() > 20 && least > 2.5);
}

TEST(traffic_obstacles_and_removed) {
    // A wreck stopped on the slow lane: a car comes up behind it, changes out and passes; one taken away is gone.
    const TrafficLanes lanes = three_lanes();
    traffic::Params p;
    p.max_cars = 0;
    traffic::Traffic t(lanes, p, 17);
    traffic::Focus f;
    f.position = {0, 0.5f, 30}; // (the player off the road, beside the car)
    f.others.push_back({{600, 0.5f, -7.2f}, {0, 0, 0}});
    const uint32_t id = t.place(0, 0, 25, 25);
    double least = 1e9;
    for (int i = 0; i < 40 * 36 && t.cars().size() == 1; ++i) {
        t.step(1 / 36.0, &f);
        const auto& c = t.cars()[0];
        f.position[0] = c.position[0];
        least = std::min(least, double(std::hypot(c.position[0] - 600, c.position[2] + 7.2f)));
    }
    CHECK(t.cars().size() == 1 && t.cars()[0].position[0] > 700 && t.cars()[0].changes >= 1 && least > 3);
    t.remove(id);
    CHECK(t.cars().empty());
    // One lane (none beside): it stops behind the wreck.
    TrafficLanes one;
    one.lanes.push_back(straight("a", 3000));
    traffic::Traffic u(one, p);
    traffic::Focus g;
    g.position = {-500, 0.5f, -20};
    g.others.push_back({{300, 0.5f, 0.5f}, {0, 0, 0}});
    u.place(0, 0, 25, 25);
    for (int i = 0; i < 40 * 36; ++i) u.step(1 / 36.0, &g);
    CHECK(u.cars()[0].speed < 0.1f && 300 - u.cars()[0].position[0] - p.car_length > 1.5f);
}

#include "openac/net/traffic_wire.h"

// Driving together (docs/MULTIPLAYER.md "Traffic"): two machines' traffic on the same lanes, each player's own put on
// around them and told to the other through the wire (net/traffic_wire.h): no car driven by both, each where its owner
// has it, none put on near either player; as the players meet, cars given to the nearer; a player gone, theirs adopted.
TEST(traffic_together) {
    namespace wire = net::traffic_wire;
    TrafficLanes lanes;
    for (int k = 0; k < 4; ++k) lanes.lanes.push_back(straight("l" + std::to_string(k), 12000, 4.0f * k, 5000, -6000));
    traffic::Traffic a(lanes, {}, 5, 0), b(lanes, {}, 6, 1u << 24);
    CHECK(a.signature() == b.signature());
    TrafficLanes other = lanes;
    other.lanes[0].points[3].position[0] += 1;
    CHECK(traffic::Traffic(other, {}, 5).signature() != a.signature());
    traffic::Focus fa, fb;
    fa.position = {-2000, 0, 6}, fa.velocity = {20, 0, 0};
    fb.position = {2000, 0, 6}, fb.velocity = {20, 0, 0};
    double now = 0;
    const double dt = 1 / 36.0;
    int given = 0, told = 0;
    std::vector<uint32_t> seen;
    float nearest_new = 1e9f;
    // What each tells the other, now (as through the session: unreliable batches unharmed here).
    const auto deliver = [&](traffic::Traffic& from, traffic::Traffic& to, int from_id, int to_id, bool all) {
        for (const auto& [whom, t] : from.given()) {
            const auto g = wire::read_give(wire::give(whom, t, now), now);
            CHECK(g && g->to == whom && g->told.id == t.id && g->told.driver == t.driver && std::fabs(g->told.top_speed - t.top_speed) < 0.01f);
            if (g) to.hear(g->told, g->to == to_id ? -1 : g->to, 0);
            ++given;
        }
        for (const uint32_t id : wire::read_ids(wire::ids(from.gone())))
            if (const traffic::Car* c = to.car(id); c && c->owner >= 0) to.forget(id);
        for (const gt3r::Bytes& m : wire::cars(from.to_tell(all), now - 40)) { // (40 ms on the way)
            const auto c = wire::read_cars(m, now);
            CHECK(c.has_value());
            if (!c) continue;
            for (const traffic::Told& t : c->told) to.hear(t, from_id, (now - c->time) / 1000), ++told;
        }
    };
    const auto mine = [](const traffic::Traffic& t) {
        std::vector<uint32_t> ids;
        for (const auto& c : t.cars())
            if (c.owner < 0) ids.push_back(c.id);
        return ids;
    };
    const auto run = [&](double seconds) {
        for (double s = 0; s < seconds; s += dt) {
            now += dt * 1000;
            for (traffic::Focus* f : {&fa, &fb})
                for (int k = 0; k < 3; ++k) f->position[size_t(k)] += f->velocity[size_t(k)] * float(dt);
            fa.players = {{1, fb.position, fb.velocity}}, fb.players = {{0, fa.position, fa.velocity}};
            a.step(dt, &fa), b.step(dt, &fb);
            const bool all = std::fmod(now, 500) < dt * 1000;
            deliver(a, b, 0, 1, all), deliver(b, a, 1, 0, all);
            // New cars: put on away from both players.
            for (const traffic::Traffic* t : {&a, &b})
                for (const auto& c : t->cars())
                    if (c.owner < 0 && std::find(seen.begin(), seen.end(), c.id) == seen.end()) {
                        seen.push_back(c.id);
                        if (now > 2000)
                            for (const traffic::Focus* f : {&fa, &fb})
                                nearest_new = std::min(nearest_new, std::hypot(c.position[0] - f->position[0], c.position[2] - f->position[2]));
                    }
            // No car driven by both.
            const std::vector<uint32_t> ma = mine(a), mb = mine(b);
            for (const uint32_t id : ma) CHECK(std::find(mb.begin(), mb.end(), id) == mb.end());
        }
    };
    run(30);
    // Apart: each with its own cars round it, the other's told and where its owner has them (within a car's length).
    CHECK(mine(a).size() > 40 && mine(b).size() > 40 && told > 1000);
    for (const uint32_t id : mine(a)) CHECK(id < (1u << 24));
    for (const uint32_t id : mine(b)) CHECK(id >= (1u << 24) && id < (2u << 24));
    int compared = 0;
    double worst = 0;
    for (const auto& c : a.cars())
        if (c.owner < 0)
            if (const traffic::Car* there = b.car(c.id)) {
                CHECK(there->owner == 0);
                worst = std::max(worst, double(std::hypot(c.position[0] - there->position[0], c.position[2] - there->position[2])));
                ++compared;
            }
    CHECK(compared > 40 && worst < 4.5);
    std::printf("  apart: %zu and %zu cars each, %d compared, %.2f m apart at worst\n", mine(a).size(), mine(b).size(), compared, worst);
    // Together: b turns and drives back past a, a stopped.
    fa.velocity = {0, 0, 0}, fb.velocity = {-30, 0, 0};
    run(80);
    CHECK(given > 10);
    CHECK(nearest_new >= 380);
    // Each car nearest b (by the margin) is b's on both machines.
    int near_b = 0;
    for (const auto& c : a.cars()) {
        const float da = std::hypot(c.position[0] - fa.position[0], c.position[2] - fa.position[2]);
        const float db = std::hypot(c.position[0] - fb.position[0], c.position[2] - fb.position[2]);
        if (db + std::max(100.0f, 0.2f * da) < da - 50) {
            CHECK(c.owner == 1);
            ++near_b;
        }
    }
    CHECK(near_b > 5);
    std::printf("  met: %d given, nearest put on %.0f m from a player, %d of b's near it\n", given, double(nearest_new), near_b);
    // b gone: its cars a's.
    a.adopt(1);
    for (const auto& c : a.cars()) CHECK(c.owner < 0);
}
