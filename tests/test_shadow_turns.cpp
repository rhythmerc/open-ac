// When the track's shadow maps are drawn again (render/shadow_turns.h), over made-up drives and clocks.
#include "test_framework.h"

#include "openac/render/shadow_turns.h"

#include <cmath>

using namespace openac;
using render::ShadowTurns;

namespace {

constexpr float kReach[3] = {12, 60, 300};
constexpr float kHz = 36;

struct Drawn { int all = 0, most = 0, each[3] = {}; };

// `seconds` of frames after the first, the eyes at `speed` m/s and the sun turning at `rate` radians a second.
Drawn run(float seconds, float speed, float rate, bool streaming = false) {
    ShadowTurns turns;
    Drawn out;
    for (int f = 0; f <= int(seconds * kHz); ++f) {
        const float t = float(f) / kHz, a = 0.6f + rate * t;
        const gr::Vec3 eye{700 + speed * t * 0.8f, 5, 500 + speed * t * 0.6f}, sun{std::cos(a), std::sin(a), 0.2f};
        if (streaming && f % 4 == 0) for (int i = 0; i < 3; ++i) turns.stale(i);
        const unsigned due = turns.due(eye, sun, kReach, 3);
        int n = 0;
        for (int i = 0; i < 3; ++i) {
            if (due >> i & 1) ++n, ++out.each[i];
            // What a map is drawn for is never far from the sun as it is.
            CHECK(gr::length(gr::normalize(sun) - turns.at(i).sun) <= ShadowTurns::kJump);
        }
        if (f == 0) {
            CHECK(due == 7u);
            out = {};
            continue;
        }
        out.all += n, out.most = std::max(out.most, n);
    }
    return out;
}

// The sun's turn at a clock's pace.
float pace(float times) { return times * 2 * 3.14159265f / 86400; }

} // namespace

TEST(shadow_maps_still_while_nothing_moves) { CHECK(run(10, 0, 0).all == 0); }

TEST(shadow_maps_hold_under_a_fast_clock) {
    // The clock ten times as fast (free roam's): each map about every 1.4, 2.7 and 7 s, where every one was every frame.
    const Drawn ten = run(30, 0, pace(10));
    CHECK(ten.most == 1);
    CHECK(ten.all >= 20 && ten.all <= 45);
    CHECK(ten.each[0] > ten.each[1] && ten.each[1] > ten.each[2] && ten.each[2] >= 3);
    // However fast, one a frame, and every map has its turn.
    const Drawn rushed = run(10, 60, pace(600));
    CHECK(rushed.most == 1 && rushed.all <= 360);
    CHECK(rushed.each[0] > 50 && rushed.each[1] > 50 && rushed.each[2] > 50);
}

TEST(shadow_maps_one_a_frame_at_speed) {
    const Drawn fast = run(20, 80, 0);
    CHECK(fast.most == 1);
    CHECK(fast.each[2] < 60);
    // A streamed track's blocks coming and going too: what the maps hold is mostly right meanwhile.
    CHECK(run(20, 80, 0, true).most == 1);
}

TEST(shadow_maps_all_at_once_for_a_jump) {
    ShadowTurns turns;
    turns.due({0, 0, 0}, {0, 1, 0.1f}, kReach, 3);
    CHECK(turns.due({0, 0, 0}, {0, 1, 0.1f}, kReach, 3) == 0u);
    CHECK(turns.due({0, 0, 0}, {1, 0.4f, 0.1f}, kReach, 3) == 7u);
    turns.forget();
    CHECK(turns.due({0, 0, 0}, {1, 0.4f, 0.1f}, kReach, 3) == 7u);
}
