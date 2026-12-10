// Dynamic resolution (render/dynamic_resolution.h): driven by a made-up GPU whose time is geometry and pixels, told two
// frames after a frame is drawn, as a command buffer's times are.
#include "test_framework.h"

#include "openac/render/dynamic_resolution.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <functional>

using namespace openac;

namespace {

// Two refreshes at 72 Hz: space warp's budget.
constexpr double kBudget = 1000.0 / 36;

struct Run {
    int late = 0, changes = 0, frames = 0;
    float least = 10, last = 0;
    double size = 0; // the mean
    double full_at = -1; // seconds until it was first at the size chosen
};
// `seconds` of frames of `fixed(t)` ms and `pixels` ms at the headset's own size (the compositor's share included). One that
// does not fit takes twice as long to show.
Run run(render::DynamicResolution& d, double seconds, const std::function<double(double)>& fixed, double pixels = 6.6, bool tells = true) {
    Run r;
    std::deque<std::pair<double, float>> told;
    for (double t = 0; t < seconds;) {
        const float before = d.size();
        const double gpu = fixed(t) + pixels * before * before, ms = gpu > kBudget ? 2 * kBudget : kBudget;
        told.push_back({gpu, before});
        if (told.size() > 2) {
            if (tells) d.drawn(told.front().first, told.front().second);
            told.pop_front();
        }
        d.frame(ms, kBudget, 5);
        t += ms / 1000;
        r.late += ms > kBudget * 1.5, r.changes += d.size() != before, ++r.frames;
        if (r.full_at < 0 && d.share() == 1.0f) r.full_at = t;
        r.least = std::min(r.least, d.size()), r.last = d.size(), r.size += (d.size() - r.size) / r.frames;
    }
    return r;
}
std::function<double(double)> steady(double ms) {
    return [ms](double) { return ms; };
}

} // namespace

TEST(dynamic_resolution_stays_at_the_size_chosen_while_frames_fit) {
    render::DynamicResolution d;
    d.set_most(1.2f);
    const Run r = run(d, 60, steady(16)); // 25.5 ms at 1.2
    CHECK(r.changes == 0 && d.share() == 1.0f);
}

TEST(dynamic_resolution_goes_once_to_the_size_that_fits) {
    render::DynamicResolution d;
    d.set_most(1.2f);
    // 27.7 ms at 1.2, 26.4 at 1.1: the readings of the old size still to come must not take it down again.
    const Run r = run(d, 120, steady(18.2));
    CHECK(r.changes <= 2 && r.least > 1.0f && r.last < 1.15f && r.late == 0);
}

TEST(dynamic_resolution_follows_the_load_along_a_track) {
    render::DynamicResolution d;
    d.set_most(1.2f);
    // A lap of 60 s with a heavy stretch of 10: 24.5 ms at 1.2, 28 there.
    const Run r = run(d, 600, [](double t) { return 15 + 3.5 * std::clamp(5 - std::fabs(std::fmod(t, 60) - 30), 0.0, 1.0); });
    CHECK(r.late <= 10 && r.size > 1.14 && r.least > 0.9f && d.share() == 1.0f);
}

TEST(dynamic_resolution_leaves_a_single_slow_frame_alone) {
    render::DynamicResolution d;
    d.set_most(1.2f);
    int n = 0;
    const Run r = run(d, 60, [&](double) { return ++n % 50 == 0 ? 18.1 : 14.0; });
    CHECK(r.changes == 0);
}

TEST(dynamic_resolution_comes_back_up_when_there_is_room) {
    render::DynamicResolution d;
    d.set_most(1.2f);
    run(d, 10, steady(21));
    CHECK(d.size() < 1.0f);
    run(d, 10, steady(13));
    CHECK(d.share() == 1.0f);
}

TEST(dynamic_resolution_goes_by_missed_frames_without_the_gpus_time) {
    render::DynamicResolution d;
    d.set_most(1.2f);
    run(d, 10, steady(19.5), 6.6, false); // 29 ms at 1.2, the budget at 1.12
    CHECK(d.size() < 1.15f);
    // Each step up it tries misses frames for a moment, and it tries less and less often.
    const Run then = run(d, 300, steady(19.5), 6.6, false);
    CHECK(then.late < 300 * 36 / 100);
}

TEST(dynamic_resolution_leaves_frames_the_cpu_misses_alone) {
    render::DynamicResolution d;
    d.set_most(1.0f);
    for (int i = 0; i < 400; ++i) d.drawn(14, 1.0f), d.frame(2 * kBudget, kBudget, 40); // the GPU has room
    CHECK(d.share() == 1.0f);
    render::DynamicResolution untimed;
    untimed.set_most(1.0f);
    for (int i = 0; i < 400; ++i) untimed.frame(2 * kBudget, kBudget, 40); // the GPU's time unknown, the CPU's over
    CHECK(untimed.share() == 1.0f);
}

TEST(dynamic_resolution_has_a_least_size_and_sits_out_pauses) {
    render::DynamicResolution d;
    d.set_most(1.2f);
    run(d, 60, steady(40));
    CHECK(std::fabs(d.size() - render::DynamicResolution::kLeast) < 1e-5f);
    d.set_most(0.6f); // chosen below that: no higher, and no lower
    CHECK(d.share() == 1.0f);
    run(d, 60, steady(40));
    CHECK(d.share() == 1.0f);
    d.set_most(1.0f);
    for (int i = 0; i < 100; ++i) d.frame(400, kBudget, 5), d.drawn(60, 1.0f); // loads, and what is told of them
    CHECK(d.share() == 1.0f);
}

// How long after `heavy` seconds of `to` ms (else `from`) it is back at the size chosen; below 0: not within a minute.
static double back_after(render::DynamicResolution& d, double heavy, double from, double to) {
    run(d, 20, steady(from));
    run(d, heavy, steady(to));
    if (d.share() == 1.0f) return 0;
    const Run r = run(d, 60, steady(from));
    return r.full_at;
}

// Melee and Galaxy Quest both climbed in small steps at first and stayed low long after a heavy moment.
TEST(dynamic_resolution_is_back_soon_after_a_heavy_moment) {
    for (const double heavy : {0.3, 1.0, 5.0}) {
        render::DynamicResolution d;
        d.set_most(1.2f);
        const double some = back_after(d, heavy, 14, 19.5);
        CHECK(some >= 0 && some < 1.2);
        render::DynamicResolution e;
        e.set_most(1.2f);
        const double much = back_after(e, heavy, 14, 26); // frames missed at any size
        CHECK(much >= 0 && much < 5);
    }
}

TEST(dynamic_resolution_learns_how_much_the_pixels_cost) {
    // Nearly all geometry, nearly all pixels: 28 ms at 1.2 each, over and over, with 24 between.
    for (const double pixels : {3.0, 6.6, 12.0}) {
        render::DynamicResolution d;
        d.set_most(1.2f);
        const double fixed = 28 - pixels * 1.44;
        const auto laps = [&](double t) { return fixed - (std::fmod(t, 20) < 10 ? 4 : 0) + 0.2 * std::sin(40 * t); };
        run(d, 200, laps, pixels);
        const Run r = run(d, 200, laps, pixels);
        CHECK(std::fabs(d.fixed() - fixed / pixels) < 0.25 * fixed / pixels);
        // Ten heavy stretches, each there at once: down and up again, five frames late (three to judge by, told two later).
        CHECK(r.changes <= 30 && r.late <= 50);
    }
}

// Frames missed though their times fit (the compositor had more to do): below that size for a while, then back.
TEST(dynamic_resolution_brakes_for_misses_the_times_do_not_explain) {
    render::DynamicResolution d;
    d.set_most(1.2f);
    const auto frames = [&](double seconds, bool missing) {
        for (int i = 0; i < int(seconds * 36); ++i) d.drawn(25, d.size()), d.frame(missing && i % 12 == 0 ? 2 * kBudget : kBudget, kBudget, 5);
    };
    frames(5, false);
    CHECK(d.share() == 1.0f);
    frames(2, true);
    CHECK(d.size() < 1.2f && d.size() > 1.1f);
    frames(1, false);
    CHECK(d.size() < 1.2f);
    frames(5, false);
    CHECK(d.share() == 1.0f);
}

// A long hold after missed frames (the brake's, up to 30 s) is not carried into another way of showing frames.
TEST(dynamic_resolution_starts_again_when_frames_are_shown_another_way) {
    const auto held = [](render::DynamicResolution& d) {
        d.set_most(1.2f);
        for (int i = 0; i < 5 * 36; ++i) d.drawn(25, d.size()), d.frame(kBudget, kBudget, 5);
        for (int k = 0; k < 3; ++k) // misses the times do not explain: down, and held longer each time
            for (int i = 0; i < 2 * 36; ++i) d.drawn(25, d.size()), d.frame(i % 12 == 0 ? 2 * kBudget : kBudget, kBudget, 5);
        CHECK(d.size() < 1.2f);
    };
    const auto frames = [](render::DynamicResolution& d, double seconds, double budget, bool missing = false) {
        for (int i = 0; i < int(seconds * 1000 / budget); ++i)
            d.drawn(25 * budget / kBudget, d.size()), d.frame(missing && i < 3 ? 2 * budget : budget, budget, 5);
    };
    render::DynamicResolution same;
    held(same);
    frames(same, 2, kBudget);
    CHECK(same.size() < 1.2f); // (still held)
    render::DynamicResolution restarted;
    held(restarted);
    restarted.restart();
    frames(restarted, 2, kBudget, true); // the change's own misses
    CHECK(restarted.share() == 1.0f);
    render::DynamicResolution faster; // another refresh rate: another budget
    held(faster);
    frames(faster, 2, 1000.0 / 40, true);
    CHECK(faster.share() == 1.0f);
}
