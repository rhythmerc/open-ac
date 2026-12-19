// The race's referee: lights, laps, places, gaps and the finish (src/openac/race).

#include "openac/race/kept.h"
#include "openac/race/race.h"
#include "openac/race/recording.h"
#include "test_framework.h"

#include <cmath>

using namespace openac::race;

namespace {

// Cars going round a lap of `length` at their own speeds from their places, `dt` a step, for `seconds`.
void run(Race& race, std::vector<double>& along, const std::vector<double>& speed, double length, double seconds, double dt = 0.05) {
    for (double t = 0; t < seconds; t += dt) {
        if (race.started())
            for (size_t i = 0; i < along.size(); ++i) along[i] = std::fmod(along[i] + speed[i] * dt, length);
        race.step(dt, along);
    }
}

} // namespace

TEST(race_lights_then_go) {
    Race race({3, 2, 100, 2});
    std::vector<double> along{95, 90};
    race.step(1, along);
    CHECK(race.phase() == Phase::Grid && race.lights() == 0);
    race.step(1.5, along);
    CHECK(race.phase() == Phase::Lights && race.lights() == 1);
    race.step(3.5, along);
    CHECK(race.lights() == 5 && !race.started());
    along = {99, 99}; // moved early: not counted
    race.step(0.1, along);
    for (int i = 0; i < 30 && !race.started(); ++i) race.step(0.1, along);
    CHECK(race.started() && race.lights() == 0);
    CHECK(race.time() >= 0 && race.time() < 0.15);
    CHECK(race.car(0).distance == -5 && race.car(1).distance == -10);
    CHECK(race.car(0).position == 1 && race.car(1).position == 2);
    CHECK(race.car(0).grid == 1 && race.car(1).grid == 2);
    // Still behind the line, a second apart at 5 m/s: their gap is that second.
    for (int i = 0; i < 40; ++i) along = {std::fmod(along[0] + 0.5, 100), std::fmod(along[1] + 0.5, 100)}, race.step(0.1, along);
    int laps = 0;
    CHECK(std::fabs(race.gap(1, 0, laps) - 1.0) < 0.06 && laps == 0);
}

TEST(race_laps_places_and_finish) {
    Race race({3, 3, 100, 0});
    std::vector<double> along{95, 90, 85};
    run(race, along, {10, 9, 5}, 100, 70);
    CHECK(race.won());
    const Car &a = race.car(0), &b = race.car(1), &c = race.car(2);
    CHECK(a.finished && b.finished && c.finished);
    CHECK(a.position == 1 && b.position == 2 && c.position == 3);
    CHECK(std::fabs(a.best - 10) < 0.06 && std::fabs(b.best - 100 / 9.0) < 0.06);
    CHECK(std::fabs(a.finish - 30.5) < 0.06);   // 305 m at 10 m/s
    CHECK(std::fabs(b.finish - 310 / 9.0) < 0.06);
    int laps = 0;
    CHECK(std::fabs(race.gap(1, 0, laps) - (310 / 9.0 - 30.5)) < 0.06 && laps == 0);
    race.gap(2, 1, laps);
    CHECK(laps == 1);                             // finished a lap down, at its next line after the winner
    CHECK(std::fabs(c.finish - 215 / 5.0) < 0.06);
    CHECK(c.lap == 3);
    // The results: the winner's time, the next one's gap, the last a lap down.
    const Result r = race.result({"A", "B", "C"}, 1);
    CHECK(r.laps == 3 && r.placings.size() == 3);
    CHECK(r.placings[0].car == "A" && std::fabs(r.placings[0].time - 30.5) < 0.06 && r.placings[0].grid == 1);
    CHECK(r.placings[1].me && std::fabs(r.placings[1].time - (310 / 9.0 - 30.5)) < 0.06);
    CHECK(r.placings[2].laps_down == 1 && r.placings[2].time == 0 && r.placings[2].finished);
    CHECK(std::fabs(r.placings[1].best - 100 / 9.0) < 0.06);
}

// Left once won: those still racing finished at their pace, at the line each crosses next.
TEST(race_finished_for_those_left) {
    Race race({3, 3, 100, 0});
    std::vector<double> along{95, 90, 85};
    const std::vector<double> speed{10, 9, 5};
    while (!race.started()) run(race, along, speed, 100, 0.05);
    run(race, along, speed, 100, 32);
    CHECK(race.car(0).finished && !race.car(1).finished && !race.car(2).finished);
    race.finish_rest();
    const Car &b = race.car(1), &c = race.car(2);
    CHECK(b.finished && b.estimated && c.finished && c.estimated && !race.car(0).estimated);
    CHECK(std::fabs(b.finish - 310 / 9.0) < 0.1); // as if it had gone on
    CHECK(std::fabs(c.finish - 215 / 5.0) < 0.1 && c.distance == 200);
    CHECK(b.position == 2 && c.position == 3);
    const Result r = race.result({"A", "B", "C"}, 0);
    CHECK(r.placings[1].estimated && std::fabs(r.placings[1].time - (310 / 9.0 - 30.5)) < 0.1);
    CHECK(r.placings[2].laps_down == 1 && r.placings[2].estimated);
    // Kept for the launcher, and read back as it was.
    const Kept kept{"Abarth 500", "Magione", r};
    const auto back = read_kept(write_kept(kept));
    CHECK(back && *back == kept);
    CHECK(!read_kept("{}") && !read_kept("not json"));
}

TEST(race_gap_in_seconds_and_jumps) {
    Race race({10, 2, 1000, 0});
    std::vector<double> along{990, 970};
    run(race, along, {20, 20}, 1000, 30);
    int laps = 0;
    CHECK(std::fabs(race.gap(1, 0, laps) - 1.0) < 0.06 && laps == 0);
    CHECK(race.car(0).lap == 1 && race.car(1).lap == 1);
    const double was = race.car(1).distance;
    along[1] = std::fmod(along[1] + 300, 1000); // put back further on: no distance gained
    race.step(0.05, along);
    CHECK(std::fabs(race.car(1).distance - was) < 1e-9);
    // A lap down while racing.
    Race lapped({10, 2, 100, 0});
    std::vector<double> at{99, 98};
    run(lapped, at, {20, 8}, 100, 20);
    lapped.gap(1, 0, laps);
    CHECK(laps >= 1);
}

// Racing together: a car another machine owns finished as its owner says, which puts right what was counted here; and a
// car not yet seen (its along below 0) counted from where it is first seen.
TEST(race_told_finish_and_unseen_cars) {
    Race race({2, 3, 100, 0});
    std::vector<double> along{95, 90, -1};
    run(race, along, {10, 9, 0}, 100, 8); // (car 2 not seen yet: the lights out meanwhile)
    CHECK(race.started() && race.car(2).distance == 0 && race.car(2).position == 3);
    along[2] = 85;
    run(race, along, {10, 9, 8}, 100, 25);
    CHECK(race.won() && race.car(0).finished && race.winner_is(0));
    // Car 1 crossed the line here at its own time; its owner says it was there first.
    CHECK(race.car(1).finished && race.car(1).position == 2);
    race.told_finish(1, race.car(0).finish - 0.2, 2, 9.5);
    CHECK(race.car(1).position == 1 && race.winner_is(1) && race.car(1).best == 9.5);
    // A car told it finished a lap down: at the line it says.
    race.told_finish(2, 30, 1, 0);
    CHECK(race.car(2).finished && race.car(2).lap == 1 && race.car(2).position == 3);
    const Result r = race.result({"A", "B", "C"}, 0);
    CHECK(r.placings[0].car == "B" && r.placings[1].car == "A" && std::fabs(r.placings[1].time - 0.2) < 1e-9);
    CHECK(r.placings[2].car == "C" && r.placings[2].laps_down == 1);
}

TEST(race_recording) {
    Recording r;
    r.track = "ring", r.layout = "short", r.length = 1707, r.laps = 3, r.seed = 42, r.strength = 0.95;
    r.cars = {{"gt", "GT \"86\"", "player", 1, 186.158, 61.229}, {"z4", "Z4", "ai", 2, 189.7, 0}};
    RecordedCar me, other;
    me.x = 1234.5f, me.y = -3, me.z = 88, me.distance = -12, me.heading = -3.1f, me.speed = 41.25f, me.left = -2.5f;
    me.throttle = 1, me.brake = 0.5f, me.steer = -0.25f, me.gear = 3;
    other.gear = -1, other.side = -1, other.follows = true, other.seen = false;
    r.add(-2, {me, other}), r.add(-1.9, {other, me});
    r.add(0, {me}); // (not every car: not taken)
    CHECK(r.size() == 2);
    std::vector<uint8_t> file = r.write();
    file.resize(file.size() + 7); // (one cut short)
    const auto back = Recording::read(file);
    CHECK(back && back->size() == 2 && back->track == "ring" && back->layout == "short" && back->laps == 3 && back->seed == 42);
    if (!back) return;
    CHECK(back->cars.size() == 2 && back->cars[0].name == "GT \"86\"" && back->cars[0].finish == 186.158 && back->cars[1].driver == "ai");
    CHECK(std::fabs(double(back->time(1)) - (-1.9)) < 1e-6);
    const RecordedCar a = back->car(0, 0), b = back->car(0, 1);
    CHECK(a.x == 1234.5f && a.distance == -12 && a.gear == 3 && a.side == 0 && a.seen && !a.follows);
    CHECK(std::fabs(double(a.heading) - (-3.1)) < 1e-3);
    CHECK(std::fabs(double(a.speed) - (41.25)) < 0.01);
    CHECK(std::fabs(double(a.left) - (-2.5)) < 0.01);
    CHECK(std::fabs(double(a.steer) - (-0.25)) < 1e-3);
    CHECK(std::fabs(double(a.throttle) - (1)) < 0.01);
    CHECK(std::fabs(double(a.brake) - (0.5)) < 0.01);
    CHECK(b.gear == -1 && b.side == -1 && b.follows && !b.seen);
    CHECK(!Recording::read({}) && !Recording::read({'{', '}', '\n'}));
}
