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

TEST(shadow_maps_last_the_drive_through_them) {
    // At 120 km/h whichever way the road goes and the sun stands: the near map some 6 a second (11 to 19 by a grid's cells), and
    // its reach always within it but for the frames it waits for its turn.
    for (const float heading : {0.0f, 0.5f, 0.8f, 1.6f, 2.5f, 4.0f})
        for (const float height : {0.1f, 0.6f, 1.2f, 1.55f}) {
            ShadowTurns turns;
            const gr::Vec3 sun{std::cos(height), std::sin(height), 0.2f};
            const float speed = 33.3f;
            int near = 0, middle = 0;
            for (int f = 0; f <= 20 * int(kHz); ++f) {
                const float gone = speed * float(f) / kHz;
                const gr::Vec3 eye{-1200 + gone * std::cos(heading), 100, 2300 + gone * std::sin(heading)};
                const unsigned due = turns.due(eye, sun, kReach, 3);
                if (f) near += due & 1, middle += due >> 1 & 1;
                for (int i = 0; i < 3; ++i) {
                    const ShadowTurns::Cascade& c = turns.at(i);
                    const gr::Vec3 axes[3] = {c.right, c.up, c.sun};
                    for (int k = 0; k < 3; ++k) CHECK(std::fabs(gr::dot(eye, axes[k]) - c.middle[k]) <= kReach[i] * 0.25f + 2 * speed / kHz);
                }
            }
            CHECK(near <= 20 * 7 && middle <= 20 * 1.6f);
        }
}

TEST(shadow_maps_hold_for_a_head_moving_and_a_car_turning_back) {
    // Parked, the head leaning 30 cm to and fro: once where it leaves the cell's middle, if at all.
    ShadowTurns turns;
    int drawn = 0;
    for (int f = 0; f <= 20 * int(kHz); ++f) {
        const unsigned due = turns.due({2.6f + 0.3f * std::sin(float(f) * 0.2f), 1.2f, 0.1f}, {0.3f, 0.9f, 0.2f}, kReach, 3);
        if (f) drawn += due != 0;
    }
    CHECK(drawn <= 3);
    // Forwards 20 m, then back: no more a metre than forwards.
    ShadowTurns there;
    drawn = 0;
    for (int f = 0; f <= 400; ++f) {
        const float x = f < 200 ? 0.1f * float(f) : 0.1f * float(400 - f);
        const unsigned due = there.due({x, 1, 0}, {0.3f, 0.9f, 0.2f}, kReach, 3);
        if (f) drawn += due & 1;
    }
    CHECK(drawn <= 13);
}

TEST(shadow_maps_all_at_once_for_a_jump) {
    ShadowTurns turns;
    turns.due({0, 0, 0}, {0, 1, 0.1f}, kReach, 3);
    CHECK(turns.due({0, 0, 0}, {0, 1, 0.1f}, kReach, 3) == 0u);
    CHECK(turns.due({0, 0, 0}, {1, 0.4f, 0.1f}, kReach, 3) == 7u);
    turns.forget();
    CHECK(turns.due({0, 0, 0}, {1, 0.4f, 0.1f}, kReach, 3) == 7u);
}
