// Traffic: zip archives, and the traffic lanes a package holds (src/openac/formats/zip.h, traffic_lanes.h), from small
// packages put together here.

#include "openac/formats/traffic_lanes.h"
#include "openac/formats/zip.h"
#include "test_framework.h"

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

namespace {

void put16(Bytes& b, uint32_t v) { b.push_back(uint8_t(v)), b.push_back(uint8_t(v >> 8)); }
void put32(Bytes& b, uint32_t v) { put16(b, v & 0xffff), put16(b, v >> 16); }
void putf(Bytes& b, float f) {
    uint32_t v;
    std::memcpy(&v, &f, 4);
    put32(b, v);
}

// A zip of these files, each stored or (`deflate`) deflated; no checksums (nothing here reads them).
Bytes zip_of(const std::vector<std::pair<std::string, Bytes>>& files, bool deflate) {
    Bytes out, dir;
    for (const auto& [name, data] : files) {
        Bytes packed = data;
        if (deflate) {
            const Bytes z = gt3r::deflate_zlib(data); // zlib's 2-byte head and 4-byte tail around the raw stream
            packed.assign(z.begin() + 2, z.end() - 4);
        }
        const uint32_t local = uint32_t(out.size());
        put32(out, 0x04034b50), put16(out, 20), put16(out, 0), put16(out, deflate ? 8 : 0), put32(out, 0), put32(out, 0);
        put32(out, uint32_t(packed.size())), put32(out, uint32_t(data.size())), put16(out, uint16_t(name.size())), put16(out, 0);
        out.insert(out.end(), name.begin(), name.end());
        out.insert(out.end(), packed.begin(), packed.end());
        put32(dir, 0x02014b50), put16(dir, 20), put16(dir, 20), put16(dir, 0), put16(dir, deflate ? 8 : 0), put32(dir, 0);
        put32(dir, 0), put32(dir, uint32_t(packed.size())), put32(dir, uint32_t(data.size()));
        put16(dir, uint16_t(name.size())), put16(dir, 0), put16(dir, 0), put16(dir, 0), put16(dir, 0), put32(dir, 0);
        put32(dir, local);
        dir.insert(dir.end(), name.begin(), name.end());
    }
    const uint32_t at = uint32_t(out.size());
    out.insert(out.end(), dir.begin(), dir.end());
    put32(out, 0x06054b50), put16(out, 0), put16(out, 0), put16(out, uint16_t(files.size())), put16(out, uint16_t(files.size()));
    put32(out, uint32_t(dir.size())), put32(out, at), put16(out, 0);
    return out;
}

// A traffic tool's lane (version -1): points along x from `x0`, 30 m apart, at height 1, radius 500 + i, camber 0.01.
Bytes lane_file(int points, float x0 = 0) {
    Bytes b;
    put32(b, 0xffffffffu), put32(b, uint32_t(points));
    for (int i = 0; i < points; ++i) putf(b, x0 + 30.0f * i), putf(b, 1), putf(b, 0), putf(b, 500.0f + i), putf(b, 0.01f);
    return b;
}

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

// The layout's package first, then the track's (one for all its layouts).
TEST(traffic_package_found) {
    const std::filesystem::path track = gt3r::test::temp_dir("traffic-found") / "track";
    const auto put = [](const std::filesystem::path& file, const Bytes& b) {
        std::filesystem::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
    };
    const std::vector<std::string> dirs{(track / "gp" / "ai").string(), (track / "ai").string()};
    std::string error;
    CHECK(!read_traffic_lanes(dirs, &error) && error.find("no fast_lane.aip") != std::string::npos);
    put(track / "ai" / "fast_lane.aip", zip_of({{"fast_lane1.ai", lane_file(2)}}, false));
    const auto whole = read_traffic_lanes(dirs);
    CHECK(whole && whole->lanes.size() == 1);
    put(track / "gp" / "ai" / "fast_lane.aip", zip_of({{"fast_lane1.ai", lane_file(2)}, {"fast_lane2.ai", lane_file(3)}}, false));
    const auto own = read_traffic_lanes(dirs);
    CHECK(own && own->lanes.size() == 2);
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

TEST(traffic_junctions_and_ends) {
    // Lane a (600 m) branches at its point 100 onto b (beside it, 3 m over) a quarter of the time, signalling left;
    // a's end is joined onto c; b and c end.
    TrafficLanes lanes;
    lanes.lanes.push_back(straight("a", 600));
    lanes.lanes.push_back(straight("b", 900, 3, 5000, 160));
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
            CHECK(std::hypot(c.position[0] - f.position[0] - 100, c.position[2]) <= 1000.5f);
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
