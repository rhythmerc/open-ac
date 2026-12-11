// Traffic: zip archives, and the traffic lanes a package holds (src/openac/formats/zip.h, traffic_lanes.h), from small
// packages put together here.

#include "openac/formats/traffic_lanes.h"
#include "openac/formats/zip.h"
#include "test_framework.h"

#include "base/gzip.h"

#include <cmath>
#include <cstring>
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
