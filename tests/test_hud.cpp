// The HUD's data (hud/*): lap timing on a round track of our own, 100 m across, with a start line and two splits a
// third of the way round each, and its AI line. The car is moved round it directly (no physics): at a steady speed,
// off the track, backing over the line, around a split.

#include "test_framework.h"

#include "openac/hud/best_laps.h"
#include "openac/hud/lap_timer.h"
#include "openac/hud/snapshot.h"
#include "openac/hud/track_map.h"

#include "base/file.h"

#include <cmath>
#include <functional>

using namespace openac;
using namespace openac::hud;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kR = 100;               // the track's radius, m
constexpr double kLap = 2 * kPi * kR;    // its length round the middle
constexpr double kDt = 0.002;            // the physics' step

// The middle of the track `metres` round from the start, going anticlockwise seen from above (+x first).
std::array<double, 2> on_track(double metres, double out = 0) {
    const double a = -kPi / 2 + metres / kR;
    return {(kR + out) * std::cos(a), (kR + out) * std::sin(a)};
}

// The line across the track `metres` round, 30 m long, crossed going round.
Gate gate_at(double metres) {
    const double a = -kPi / 2 + metres / kR;
    Gate g;
    g.left = {(kR - 15) * std::cos(a), (kR - 15) * std::sin(a)};
    g.right = {(kR + 15) * std::cos(a), (kR + 15) * std::sin(a)};
    g.forward = {-std::sin(a), std::cos(a)};
    return g;
}

ac::AiLine round_line() {
    ac::AiLine line;
    const int n = 629;
    float distance = 0;
    for (int i = 0; i <= n; ++i) {
        const auto p = on_track(kLap * i / n);
        ac::AiLine::Point pt;
        pt.position = {float(p[0]), 0.0f, float(p[1])};
        if (i > 0) {
            const auto& q = line.points.back().position;
            distance += std::hypot(pt.position[0] - q[0], pt.position[2] - q[2]);
        }
        pt.distance = distance;
        line.points.push_back(pt);
    }
    return line;
}

std::vector<Gate> round_gates() { return {gate_at(0), gate_at(kLap / 3), gate_at(2 * kLap / 3)}; }

// The car moved from `from` metres round to `to` at `speed` (m/s), `out` metres outside the middle where `off` says,
// with `wheels` off the track there.
struct Run {
    LapTimer& timer;
    double time = 0, at = 0;
    void drive(double to, double speed, const std::function<double(double)>& out = nullptr, int wheels = 0,
               const std::function<bool(double)>& off = nullptr) {
        const double dir = to >= at ? 1 : -1;
        while ((to - at) * dir > 0) {
            at += dir * std::min(speed * kDt, std::abs(to - at));
            time += kDt;
            const auto p = on_track(at, out ? out(at) : 0);
            timer.step(time, p[0], p[1], off && off(at) ? wheels : 0);
        }
    }
};

bool near(double a, double b, double within) { return std::abs(a - b) <= within; }

} // namespace

TEST(hud_lap_times_and_sectors_at_a_steady_speed) {
    const ac::AiLine line = round_line();
    LapTimer timer(round_gates(), &line);
    Run run{timer, 0, -20};
    run.drive(-1, 20);
    CHECK(timer.state().out_lap());
    CHECK(!timer.state().delta);
    run.drive(kLap / 2, 20);
    CHECK(timer.state().lap == 1);
    CHECK(near(timer.state().time, kLap / 2 / 20, 0.003));
    CHECK(timer.state().sectors.size() == 1);
    CHECK(near(timer.state().sectors[0], kLap / 3 / 20, 0.003));
    CHECK(near(*timer.state().progress, 0.5, 0.002));
    run.drive(kLap + 10, 20);
    const LapState& s = timer.state();
    CHECK(s.lap == 2);
    CHECK(s.last && s.best);
    CHECK(near(s.last->time, kLap / 20, 0.003));
    CHECK(s.last->sectors.size() == 3);
    for (double t : s.last->sectors) CHECK(near(t, kLap / 3 / 20, 0.003));
    CHECK(s.last->valid);
    CHECK(near(s.best_at, 1 + kLap / 20, 0.003));
    CHECK(lap_time_text(s.last->time) == "31.416");
}

TEST(hud_delta_against_the_best_lap) {
    const ac::AiLine line = round_line();
    LapTimer timer(round_gates(), &line);
    Run run{timer, 0, -10};
    run.drive(kLap, 20);           // the first lap, at 20 m/s: the best
    run.drive(kLap + kLap / 2, 25); // half the next at 25 m/s
    const LapState& s = timer.state();
    CHECK(s.delta);
    // Half a lap: 15.708 s at 20 m/s against 12.566 s at 25.
    std::printf("    delta at half a lap: %+.4f s\n", *s.delta);
    CHECK(near(*s.delta, kLap / 2 / 25 - kLap / 2 / 20, 0.01));
    run.drive(2 * kLap + 5, 25);
    CHECK(near(s.best->time, kLap / 25, 0.003)); // the faster lap is the best now
    CHECK(near(s.last->sectors[1], kLap / 3 / 25, 0.003));
}

TEST(hud_lap_off_the_track_does_not_count) {
    const ac::AiLine line = round_line();
    LapTimer timer(round_gates(), &line);
    Run run{timer, 0, -10};
    run.drive(kLap, 20); // a clean lap: 31.4 s
    // A faster lap with three wheels off for 20 m (two are allowed: a moment with two off still counts).
    run.drive(kLap + 100, 30, nullptr, 2, [](double m) { return std::fmod(m, kLap) > 50; });
    CHECK(timer.state().valid);
    run.drive(kLap + 300, 30, nullptr, 3, [](double m) { const double r = std::fmod(m, kLap); return r > 200 && r < 220; });
    CHECK(!timer.state().valid);
    CHECK(timer.state().invalid == Invalid::WheelsOff);
    CHECK(timer.state().wheels_off == 3);
    run.drive(2 * kLap + 5, 30);
    const LapState& s = timer.state();
    CHECK(s.last && !s.last->valid);
    CHECK(near(s.best->time, kLap / 20, 0.003)); // the clean one stays the best
    CHECK(s.valid);                              // the next lap starts counting again
}

TEST(hud_backing_over_the_line_starts_the_lap_again) {
    const ac::AiLine line = round_line();
    LapTimer timer(round_gates(), &line);
    Run run{timer, 0, -10};
    run.drive(30, 10);
    CHECK(timer.state().lap == 1);
    run.drive(-5, 5); // back over the line: not a crossing
    CHECK(timer.state().lap == 1);
    run.drive(20, 10); // over it again: the lap starts anew, not finished
    CHECK(timer.state().lap == 1);
    CHECK(!timer.state().last);
    CHECK(near(timer.state().time, 2.0, 0.003));
}

TEST(hud_missing_a_split_does_not_count) {
    const ac::AiLine line = round_line();
    LapTimer timer(round_gates(), &line);
    Run run{timer, 0, -10};
    // Round the first split's outer end: 20 m outside the middle (5 m past the line's end) from 180 to 240 m.
    run.drive(kLap + 5, 20, [](double m) { return m > 180 && m < 240 ? 20.0 : 0.0; });
    const LapState& s = timer.state();
    CHECK(s.lap == 2);
    CHECK(s.last && !s.last->valid);
    CHECK(!s.best);
    CHECK(s.invalid == Invalid::None); // the new lap's
}

TEST(hud_restart_keeps_the_best) {
    const ac::AiLine line = round_line();
    LapTimer timer(round_gates(), &line);
    Run run{timer, 0, -10};
    run.drive(kLap + 5, 20);
    CHECK(timer.state().best);
    timer.restart();
    Run again{timer, run.time + 1, -10};
    again.drive(-1, 20);
    CHECK(timer.state().out_lap());
    CHECK(timer.state().best);
    again.drive(20, 20);
    CHECK(timer.state().lap == 1);
    CHECK(timer.state().delta);
}

TEST(hud_timing_without_an_ai_line) {
    LapTimer timer(round_gates(), nullptr);
    Run run{timer, 0, -10};
    run.drive(kLap + 5, 20);
    CHECK(timer.state().lap == 2);
    CHECK(near(timer.state().last->time, kLap / 20, 0.003));
    CHECK(!timer.state().delta);
    CHECK(!timer.state().progress);
}

TEST(hud_timing_gates_from_places) {
    auto place = [](const char* name, float x, float z) {
        ac::TrackPlace p;
        p.name = name;
        p.matrix = {0, 0, 1, 0, 0, 1, 0, 0, -1, 0, 0, 0, x, 0, z, 1}; // turned to face -x, which says nothing
        return p;
    };
    const auto gates = timing_gates({place("AC_TIME_1_R", 50, 10), place("AC_TIME_0_L", 0, -10), place("AC_START_0", 0, 0),
                                     place("AC_TIME_0_R", 0, 10), place("AC_TIME_1_L", 50, -10), place("AC_TIME_3_L", 9, 9)});
    CHECK(gates.size() == 2); // line 3 without line 2 is not one of them
    CHECK(gates[0].left[0] == 0 && gates[0].left[1] == -10 && gates[0].right[1] == 10);
    CHECK(gates[1].left[0] == 50);
    // Forward is where the left end is on the left: +x here.
    CHECK(near(gates[0].forward[0], 1, 1e-9) && near(gates[0].forward[1], 0, 1e-9));
    CHECK(timing_gates({place("AC_TIME_1_L", 0, 0), place("AC_TIME_1_R", 1, 0)}).empty());
}

TEST(hud_lap_time_text) {
    CHECK(lap_time_text(101.902) == "1:41.902");
    CHECK(lap_time_text(41.9024) == "41.902");
    CHECK(lap_time_text(59.9996) == "1:00.000");
    CHECK(lap_time_text(3600.5) == "60:00.500");
}

// The delta's trend: going at 25 m/s where the best lap went at 20, the delta falls 0.25 s each second.
TEST(hud_delta_trend) {
    const ac::AiLine line = round_line();
    LapTimer timer(round_gates(), &line);
    Run run{timer, 0, -10};
    run.drive(kLap, 20);
    run.drive(kLap + kLap / 2, 25);
    std::printf("    trend at 25 m/s against 20: %+.4f s/s\n", timer.state().delta_trend);
    CHECK(near(timer.state().delta_trend, 1 - 25.0 / 20, 0.01));
    run.drive(kLap + kLap / 2 + 100, 20); // back to the best lap's pace: no more gained
    CHECK(near(timer.state().delta_trend, 0, 0.01));
}

// The HUD API's timing values from the timer's: the sectors' states, the new best, the out lap.
TEST(hud_snapshot_timing) {
    const ac::AiLine line = round_line();
    LapTimer timer(round_gates(), &line);
    Run run{timer, 0, -10};
    Snapshot v;
    run.drive(-1, 20);
    fill_timing(v, timer.state(), timer.now());
    CHECK(v.lap.out_lap && v.lap.number == 0 && v.lap.distance == 0);
    CHECK(v.timing.sectors.size() == 3 && v.timing.sectors[0].state == "pending");
    CHECK(!v.delta.known && v.timing.best == 0);
    CHECK(v.track.sectors == 3 && v.track.position > 0.98);

    run.drive(kLap / 2, 20); // the first lap, half way: no best to compare with
    fill_timing(v, timer.state(), timer.now());
    CHECK(v.lap.number == 1 && !v.lap.out_lap);
    CHECK(v.timing.sectors[0].state == "done" && near(v.timing.sectors[0].time, kLap / 3 / 20, 0.003));
    CHECK(v.timing.sectors[1].state == "current" && near(v.timing.sectors[1].time, kLap / 6 / 20, 0.003));
    CHECK(v.timing.sectors[2].state == "pending" && v.timing.sectors[2].time == 0);
    CHECK(near(v.lap.distance, 0.5, 0.002));

    run.drive(kLap + 5, 20); // the first lap done: a new best, for 4 s
    fill_timing(v, timer.state(), timer.now());
    CHECK(v.timing.new_best && near(v.timing.best, kLap / 20, 0.003) && v.timing.last == v.timing.best);
    CHECK(v.timing.best_gain == 0); // the first best: nothing to beat
    run.drive(kLap + kLap / 2, 25);
    fill_timing(v, timer.state(), timer.now());
    CHECK(!v.timing.new_best);
    CHECK(v.timing.sectors[0].state == "faster" && v.timing.sectors[0].delta < -0.5);
    CHECK(v.delta.known && v.delta.seconds < 0 && v.delta.trend < 0);
    run.drive(2 * kLap + 5, 25); // the second lap, faster: a new best, by its gain
    fill_timing(v, timer.state(), timer.now());
    std::printf("    the second best's gain: %.3f s\n", v.timing.best_gain);
    CHECK(v.timing.new_best && v.timing.best_gain < -1);

    // Off the track for a while: the lap no longer counts, and says why.
    LapTimer t2(round_gates(), &line);
    Run off{t2, 0, -10};
    off.drive(50, 20, nullptr, 3, [](double) { return true; });
    fill_timing(v, t2.state(), t2.now());
    CHECK(!v.lap.valid && v.lap.invalid_reason == "wheels_off");
}

// A best lap from before the session: the delta from the first timed lap on, the session's laps beside it, and what a
// new session is driven against.
TEST(hud_saved_best_and_the_sessions_laps) {
    const ac::AiLine line = round_line();
    const std::string file = best_lap_file((gt3r::test::temp_dir("hud-best-laps") / "laps").string(), "some_car", "round", "gp");
    CHECK(file.ends_with("/some_car/round@gp.json") && best_lap_file("laps", "c", "t", "") == "laps/c/t.json");
    CHECK(!read_best_lap(file));
    {
        LapTimer timer(round_gates(), &line);
        Run run{timer, 0, -10};
        run.drive(kLap + 5, 20);
        CHECK(timer.best() && timer.session_best() && !timer.best_before_session());
        CHECK(write_best_lap(file, *timer.best()) && write_best_lap(file, *timer.best())); // (over the one there)
    }
    const auto saved = read_best_lap(file);
    CHECK(saved.has_value());
    if (!saved) return;
    CHECK(near(saved->lap.time, kLap / 20, 0.003) && saved->lap.sectors.size() == 3);
    CHECK(near(double(saved->trace.size()), kLap / kTraceStep, 2));

    LapTimer timer(round_gates(), &line);
    timer.set_best(*saved);
    CHECK(timer.state().best && timer.state().laps.empty() && !timer.state().session_best);
    Run run{timer, 0, -10};
    run.drive(kLap / 2, 18);
    CHECK(timer.state().delta && near(*timer.state().delta, kLap / 2 / 18 - kLap / 2 / 20, 0.01)); // on the first lap
    run.drive(kLap, 18);
    run.drive(2 * kLap, 25, nullptr, 4, [](double at) { return at > kLap + 30 && at < kLap + 40; }); // faster, off the track
    run.drive(3 * kLap + 1, 19);
    const LapState& s = timer.state();
    CHECK(s.laps.size() == 3 && s.laps[0].valid && !s.laps[1].valid && s.laps[2].valid);
    CHECK(near(s.session_best->time, kLap / 19, 0.003) && near(s.best->time, kLap / 20, 0.003)); // not beaten
    const auto gap = lap_gap(*timer.session_best(), *timer.best_before_session(), 50);
    CHECK(gap.size() >= 10 && gap.size() <= 51);
    CHECK(gap.front().at == 0 && near(gap.front().seconds, 0, 0.002) && gap.back().at == 1);
    CHECK(near(gap.back().seconds, kLap / 19 - kLap / 20, 0.005));
    CHECK(near(gap[gap.size() / 2].seconds, gap[gap.size() / 2].at * gap.back().seconds, 0.01)); // steadily slower
    const std::vector<double> splits = timer.splits();
    CHECK(splits.size() == 2 && near(splits[0], 1 / 3.0, 0.002) && near(splits[1], 2 / 3.0, 0.002));

    run.drive(4 * kLap + 5, 25); // a new best
    CHECK(near(s.best->time, kLap / 25, 0.02) && near(*s.best_before, saved->lap.time, 1e-9));
    CHECK(near(timer.best_before_session()->lap.time, saved->lap.time, 1e-9));
    timer.new_session();
    CHECK(s.laps.empty() && !s.last && !s.session_best && s.out_lap() && !timer.session_best());
    CHECK(near(s.best->time, kLap / 25, 0.02) && near(timer.best_before_session()->lap.time, kLap / 25, 0.02));

    // A lap of another line or other splits keeps its time, not what cannot be compared.
    TracedLap other = *saved;
    other.length += 40, other.lap.sectors.pop_back();
    timer.set_best(other);
    CHECK(s.best->sectors.empty() && timer.best()->trace.empty() && s.best->time == saved->lap.time);
    CHECK(lap_gap(*saved, other).empty());
    // A file that is not one.
    const std::string text = "{\"version\": 1, \"time_ms\": -3}";
    CHECK(gt3r::write_host_file(file, gt3r::ByteSpan(reinterpret_cast<const gt3r::u8*>(text.data()), text.size())) && !read_best_lap(file));
}

TEST(hud_transforms_text) {
    CHECK(laptime_text(72.348) == "1:12.348");
    CHECK(laptime_text(41.9024) == "0:41.902");
    CHECK(laptime_text(0) == "\u2013:\u2013\u2013.\u2013\u2013\u2013");
    CHECK(laptime_text(72.348, ",") == "1:12,348");
    CHECK(signed_text(-0.214, 3) == "\u22120.214");
    CHECK(signed_text(0.2144, 3) == "+0.214");
    CHECK(signed_text(-0.0004, 3) == "0.000"); // nothing to sign
    CHECK(signed_text(1.25, 1, ",") == "+1,3" || signed_text(1.25, 1, ",") == "+1,2");
    CHECK(speed_text(142 / 3.6, "kmh") == "142");
    CHECK(speed_text(100 * 1609.344 / 3600, "mph") == "100");
    CHECK(speed_text(-5, "kmh") == "18"); // backing: the speed, without a sign
    CHECK(gear_text(-1) == "R" && gear_text(0) == "N" && gear_text(5) == "5");
    CHECK(integer_text(6240.4) == "6,240" && integer_text(850) == "850" && integer_text(1234567) == "1,234,567");
    CHECK(integer_text(6240, ",") == "6.240" && integer_text(-1500) == "\u22121,500");
    CHECK(delta_fraction(-0.25, 0.5) == -0.5 && delta_fraction(3, 0.5) == 1 && delta_fraction(1, 0) == 0);
    CHECK(percent_text(0.424) == "42%" && percent_text(2) == "100%");
}

// The map: the AI line from the start line round, evenly spaced; a place round the lap on it.
TEST(hud_track_map) {
    const ac::AiLine line = round_line();
    LapTimer timer(round_gates(), &line);
    const auto map = make_track_map(line, timer.start_along(), timer.gates()[0], 5);
    CHECK(map != nullptr);
    if (!map) return;
    std::printf("    %zu points round %.1f m\n", map->points.size(), double(map->length));
    CHECK(std::abs(double(map->points.size()) - kLap / 5) <= 1);
    const auto start = on_track(0), half = on_track(kLap / 2);
    const auto a = map->at(0), b = map->at(0.5), c = map->at(1.25);
    CHECK(near(a[0], start[0], 0.5) && near(a[1], start[1], 0.5));
    CHECK(near(b[0], half[0], 1) && near(b[1], half[1], 1));
    const auto quarter = on_track(kLap / 4);
    CHECK(near(c[0], quarter[0], 1) && near(c[1], quarter[1], 1));
    size_t before = 0;
    map->at(0.5, &before);
    CHECK(before + 1 >= map->points.size() / 2 && before <= map->points.size() / 2);
    ac::AiLine two;
    two.points.resize(2);
    CHECK(make_track_map(two, 0, timer.gates()[0]) == nullptr);
}
