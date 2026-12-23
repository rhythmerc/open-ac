// The driver (sim/racing_line, pace, driver): a line's bends, banks and places, what a car can do and its speeds round a
// line, and laps driven on a flat oval of our own.

#include "small_car.h"
#include "test_framework.h"

#include "openac/sim/field.h"
#include "openac/sim/wet_grip.h"

#include <cmath>

using namespace openac;
using namespace openac::sim;

namespace {

constexpr double kPi = 3.14159265358979;

// An oval driven to the left: two straights of `straight` m and two half circles of radius `r`, a point every 1.5 m, from
// the middle of a straight along +z.
ac::AiLine oval(double straight = 300, double r = 60) {
    ac::AiLine line;
    const double total = 2 * straight + 2 * kPi * r;
    for (double s = 0; s < total - 1; s += 1.5) {
        double d = s + straight / 2, x = 0, z = 0;
        if (d >= total) d -= total;
        if (d < straight) x = 0, z = d;
        else if ((d -= straight) < kPi * r) x = r - r * std::cos(d / r), z = straight + r * std::sin(d / r);
        else if ((d -= kPi * r) < straight) x = 2 * r, z = straight - d;
        else d -= straight, x = r + r * std::cos(d / r), z = -r * std::sin(d / r);
        ac::AiLine::Point p;
        p.position = {float(x), 0, float(z)}, p.distance = float(s), p.left = 4, p.right = 6;
        line.points.push_back(p);
    }
    return line;
}

struct Run {
    double laps = 0, worst = 0; // the laps driven, the most off the line after the first 5 s, m
    bool stuck = false;
};
Run drive(CarSim& car, Driver& driver, const RacingLine& line, double seconds) {
    Run r;
    double last = driver.along(), way = 0;
    for (int i = 0, n = int(seconds / CarSim::kStep); i < n; ++i) {
        car.step(driver.step(car));
        way += std::remainder(driver.along() - last, line.length()), last = driver.along();
        if (i * CarSim::kStep > 5) r.worst = std::max(r.worst, std::fabs(driver.off_line()));
        r.stuck |= driver.stuck();
    }
    r.laps = way / line.length();
    return r;
}

} // namespace

TEST(driver_line_round_an_oval) {
    const auto line = RacingLine::make(oval(), nullptr);
    CHECK(line && line->loop());
    CHECK(std::fabs(line->length() - (600 + 120 * kPi)) < 1);
    // Straight, then to the left at 1 / 60 m.
    CHECK(std::fabs(line->at(50).bend) < 1e-4 && std::fabs(line->at(150 + 90).bend - 1 / 60.0) < 5e-4);
    CHECK(std::fabs(line->at(50).left - 4) < 0.01 && std::fabs(line->at(50).right - 6) < 0.01);
    // A place 2 m to the left (+x, going +z) of the first straight.
    const V3 p{2, 0, 150 + 40};
    const double at = line->find(p);
    CHECK(std::fabs(at - 40) < 0.5 && std::fabs(line->left_of(p, at) - 2) < 0.01);
    CHECK(std::fabs(line->near(p, 60) - at) < 1e-6);
    CHECK(std::fabs(line->wrap(-10) - (line->length() - 10)) < 1e-6);
    // A road from one end to the other is none.
    ac::AiLine road = oval();
    road.points.resize(150);
    const auto open = RacingLine::make(road, nullptr);
    CHECK(open && !open->loop() && open->wrap(1e6) == open->length());
    ac::AiLine few;
    few.points.resize(2);
    CHECK(!RacingLine::make(few, nullptr));
}

TEST(driver_line_past_its_start) {
    // A lap recorded on past its first point goes round once all the same.
    ac::AiLine line = oval();
    const size_t n = line.points.size();
    for (size_t i = 0; i < 12; ++i) {
        ac::AiLine::Point p = line.points[i];
        p.position[0] += 0.4f, p.distance = line.points[n - 1].distance + 1.5f * float(i + 1);
        line.points.push_back(p);
    }
    const auto r = RacingLine::make(line, nullptr);
    CHECK(r && r->loop() && std::fabs(r->length() - (600 + 120 * kPi)) < 2);
}

TEST(driver_line_on_banked_ground) {
    // The ground rises 1 in 10 to the left (+x) of a line along +z.
    TrackCollision ground({{"ROAD", 0.9f}});
    const V3 a{-50, -5, -50}, b{50, 5, -50}, c{50, 5, 500}, d{-50, -5, 500};
    ground.add_triangle(a, b, c, 0), ground.add_triangle(a, c, d, 0), ground.build();
    ac::AiLine line;
    for (int i = 0; i < 200; ++i) {
        ac::AiLine::Point p;
        p.position = {0, 0.2f, float(i) * 2}, p.distance = float(i) * 2;
        line.points.push_back(p);
    }
    const auto r = RacingLine::make(line, &ground);
    CHECK(r && std::fabs(r->at(200).bank - std::atan(0.1)) < 1e-3);
    CHECK(std::fabs(r->at(200).grip - 0.9) < 1e-5 && std::fabs(r->at(200).position.y) < 1e-6);
}

TEST(driver_line_road_past_the_files_edges) {
    // A line along +z (+x its left), the file's road 4 m either side. Left, the road's own mesh goes on to 9 m, then on
    // past a 0.2 m step down to 14 m, then grass; right, run-off of the same surface but its own mesh.
    TrackCollision ground({{"ROAD", 1.0f}, {"GRASS", 0.6f, 0, false}});
    auto strip = [&](double x0, double x1, double y, int surface, int mesh) {
        const V3 a{x0, y, -50}, b{x1, y, -50}, c{x1, y, 500}, d{x0, y, 500};
        ground.add_triangle(a, b, c, surface, mesh), ground.add_triangle(a, c, d, surface, mesh);
    };
    strip(-4.2, 9, 0, 0, 0), strip(9, 14, -0.2, 0, 0), strip(14, 40, -0.2, 1, 1), strip(-30, -4.2, 0, 0, 2);
    ground.build();
    ac::AiLine line;
    for (int i = 0; i < 300; ++i) {
        ac::AiLine::Point p;
        p.position = {0, 0.2f, float(i) * 2}, p.distance = float(i) * 2, p.left = 4, p.right = 4;
        line.points.push_back(p);
    }
    const auto r = RacingLine::make(line, &ground);
    CHECK(r && !r->loop());
    const LinePoint mid = r->at(300);
    CHECK(mid.left > 8.4 && mid.left <= 9.01); // to the step, not past it
    CHECK(std::fabs(mid.right - 4) < 1e-9);    // not onto the run-off
    // Only where it holds for a stretch, coming in gradually: not at the road's ends.
    CHECK(std::fabs(r->at(20).left - 4) < 1e-9 && std::fabs(r->at(580).left - 4) < 1e-9);
    CHECK(r->at(100).left > 4 && r->at(100).left < mid.left);
    CHECK(r->widened() > 300 && r->widened() < 560 && std::fabs(r->widest() - (mid.left - 4)) < 0.01);
}

TEST(driver_line_road_to_its_rails_and_walls) {
    // A line along +z (+x its left), the file's road 6 m left and 4 m right. Left, a guardrail on posts (0.3 to 0.7 m up)
    // 3 m out along 200 to 400 m; the road's mesh ends at 6.2 m. Right, the road's own mesh goes on to 12 m, a wall at 8 m.
    TrackCollision ground({{"ROAD", 1.0f}});
    auto strip = [&](double x0, double x1, int mesh) {
        const V3 a{x0, 0, -50}, b{x1, 0, -50}, c{x1, 0, 700}, d{x0, 0, 700};
        ground.add_triangle(a, b, c, 0, mesh), ground.add_triangle(a, c, d, 0, mesh);
    };
    auto face = [&](double x, double y0, double y1, double z0, double z1) {
        const V3 a{x, y0, z0}, b{x, y1, z0}, c{x, y1, z1}, d{x, y0, z1};
        ground.add_triangle(a, b, c, 0, 9), ground.add_triangle(a, c, d, 0, 9);
    };
    strip(-12, 6.2, 0), strip(6.2, 12, 1);
    face(3, 0.3, 0.7, 200, 400), face(3.1, 0.3, 0.7, 200, 400), face(-8, 0, 1, -50, 700);
    ground.build();
    ac::AiLine line;
    for (int i = 0; i < 300; ++i) {
        ac::AiLine::Point p;
        p.position = {0, 0.2f, float(i) * 2}, p.distance = float(i) * 2, p.left = 6, p.right = 4;
        line.points.push_back(p);
    }
    const auto r = RacingLine::make(line, &ground);
    CHECK(r);
    // Brought in to the rail (less 0.1 m) along it, the file's edge away from it.
    CHECK(std::fabs(r->at(300).left - 2.9) < 0.01 && std::fabs(r->at(100).left - 6) < 1e-9 && std::fabs(r->at(500).left - 6) < 1e-9);
    CHECK(r->narrowed() > 195 && r->narrowed() < 225);
    // Widened up to the wall, not past it.
    CHECK(r->at(300).right > 7 && r->at(300).right < 8);
}

TEST(driver_pace_is_the_cars_own) {
    const auto line = RacingLine::make(oval(), nullptr);
    auto files = small_car_files();
    const CarLimits plain(read_car_spec(files, "plain"));
    files["cl.lut"] = "-10|1.5\n10|1.5\n";
    const CarLimits winged(read_car_spec(files, "winged"));
    // The tires give about 1.1 g; wings add to it with speed.
    CHECK(plain.across(20, 9.81) > 9 && plain.across(20, 9.81) < 11.5);
    CHECK(std::fabs(plain.across(40, 9.81) - plain.across(5, 9.81)) < 0.6); // (the drag lightens the front a little)
    CHECK(winged.across(40, 9.81) > plain.across(40, 9.81) + 1);
    CHECK(plain.brake(30, 9.81) > 6 && plain.brake(30, 9.81) <= plain.full_brake() + 1e-9);
    const Pace p = make_pace(plain, *line), w = make_pace(winged, *line);
    const double bend = line->value(p.speed, 150 + 90);
    CHECK(std::fabs(bend * bend / 60 - 0.94 * plain.across(bend, 9.81)) < 0.4);
    CHECK(line->value(p.speed, 60) > bend + 5); // faster on the straight, and braking for the bend by its end
    CHECK(line->value(p.push, 140) < -3);
    CHECK(w.lap < p.lap);
    PaceOptions slow;
    slow.most = 15;
    const Pace s = make_pace(plain, *line, slow);
    CHECK(std::fabs(s.lap - line->length() / 15) < 0.5);
    // Weaker: a share of the grip, in the bends; the straight's top the same.
    PaceOptions weaker;
    weaker.strength = 0.8;
    const Pace k = make_pace(plain, *line, weaker);
    const double kbend = line->value(k.speed, 150 + 90);
    CHECK(k.strength == 0.8 && k.lap > p.lap && std::fabs(kbend * kbend / 60 - 0.8 * 0.94 * plain.across(kbend, 9.81)) < 0.4);
}

TEST(driver_laps_an_oval) {
    const auto line = RacingLine::make(oval(), nullptr);
    const FlatGround ground;
    for (const char* drive_type : {"FWD", "RWD"}) {
        auto files = small_car_files();
        std::string& d = files["drivetrain.ini"];
        d.replace(d.find("TYPE=FWD"), 8, std::string("TYPE=") + drive_type);
        CarSim car(read_car_spec(files, drive_type), ground);
        const CarLimits limits(car.spec());
        const Pace pace = make_pace(limits, *line);
        Driver driver(*line, limits, pace);
        const LinePoint from = line->at(0);
        car.place(from.position + from.to_left() * 3, from.forward); // a grid place beside the line
        driver.placed(car);
        const Run r = drive(car, driver, *line, 4 * pace.lap);
        CHECK(r.laps > 3.6 && r.laps < 4.05);
        CHECK(r.worst < 2 && !r.stuck);
    }
}

// The player on the grid: in first with the clutch held down, the throttle all the way down moves nothing; let go, it drives off.
TEST(car_stands_in_first_with_the_clutch_down) {
    const FlatGround ground;
    CarSim car(read_car_spec(small_car_files(), "car"), ground);
    car.place({0, 0, 0}, {0, 0, 1}, 1);
    Controls c;
    c.throttle = 1, c.brake = 1, c.clutch = 1;
    for (double t = 0; t < 1; t += CarSim::kStep) car.step(c);
    const V3 at = car.state().position;
    for (double t = 0; t < 5; t += CarSim::kStep) car.step(c);
    CHECK(car.state().gear == 1 && length(car.state().position - at) < 0.01);
    CHECK(car.state().rpm() > 0.8 * car.spec().limiter_rpm);
    c.brake = 0, c.clutch = 0;
    for (double t = 0; t < 2; t += CarSim::kStep) car.step(c);
    CHECK(car.forward_speed() > 4);
}

// Held on the grid in first with the clutch down, the lights coming on: still, at its driver's revs; away sooner than
// from idle.
TEST(driver_starts_with_the_revs_up) {
    const auto line = RacingLine::make(oval(), nullptr);
    const FlatGround ground;
    double went[2]{};
    for (const bool revs : {false, true}) {
        CarSim car(read_car_spec(small_car_files(), "car"), ground);
        const CarLimits limits(car.spec());
        const Pace pace = make_pace(limits, *line);
        Driver driver(*line, limits, pace);
        const LinePoint from = line->at(0);
        car.place(from.position, from.forward, 1), driver.placed(car);
        for (double t = 0; t < 3; t += CarSim::kStep) car.step(driver.wait(car, revs));
        CHECK(std::fabs(car.forward_speed()) < 0.01 && driver.controls().brake == 1);
        CHECK(car.state().gear == 1);
        if (revs) CHECK(std::fabs(car.state().rpm() - Nature{}.revs * car.spec().limiter_rpm) < 300);
        const V3 first = car.state().position;
        for (; length(car.state().position - first) < 40 && went[revs] < 20; went[revs] += CarSim::kStep) car.step(driver.step(car));
        CHECK(driver.controls().clutch == 0);
    }
    CHECK(went[1] < went[0] - 0.05 && went[1] > 2);
}

TEST(driver_comes_back) {
    const auto line = RacingLine::make(oval(), nullptr);
    const FlatGround ground;
    CarSim car(read_car_spec(small_car_files(), "small"), ground);
    const CarLimits limits(car.spec());
    const Pace pace = make_pace(limits, *line);
    Driver driver(*line, limits, pace);
    // Facing the wrong way, 20 m off the road.
    const LinePoint from = line->at(60);
    car.place(from.position - from.to_left() * 20, -from.forward);
    driver.placed(car);
    const Run r = drive(car, driver, *line, 25 + pace.lap);
    CHECK(r.laps > 0.7 && !r.stuck);
    CHECK(driver.doing() == Driver::Doing::Racing && std::fabs(driver.off_line()) < 1.5);
}

TEST(driver_pace_in_the_wet) {
    // The grip planned for in steps, at or under the grip there is; dry stays dry.
    CHECK(wet_step(1) == 1 && wet_step(1.2) == 1 && std::fabs(wet_step(0.739) - 0.72) < 1e-9 && std::fabs(wet_step(0.72) - 0.72) < 1e-9);
    CHECK(wet_step(0) == kWetStep);
    // A car's wet grip is its worse axle's: slicks behind, road tyres in front.
    auto files = small_car_files();
    const CarSpec road = read_car_spec(files, "road");
    CarSpec mixed = road;
    mixed.rear.tyre.name = "Slick";
    CHECK(wet_grip(road, 1, 0.5) == wet_grip(1, 0.5, TyreKind::Treaded));
    CHECK(wet_grip(mixed, 1, 0.5) == wet_grip(1, 0.5, TyreKind::Slick) && wet_grip(mixed, 1, 0.5, true) < wet_grip(mixed, 1, 0.5));

    const auto line = RacingLine::make(oval(), nullptr);
    const CarLimits limits(road);
    const Pace dry = make_pace(limits, *line);
    PaceOptions same;
    same.grip = same.kerb = 1;
    const Pace again = make_pace(limits, *line, same);
    CHECK(again.speed == dry.speed && again.lap == dry.lap); // (dry exactly as before)
    LinePoint p;
    p.grip = 0.9;
    CHECK(dry.on(p) == 0.9 && dry.wet() == 1);
    // Wet: the bend at the grip left, less the margin; braking sooner for it; slower round, the straight's top the same.
    PaceOptions wet;
    wet.grip = 0.7, wet.kerb = 0.6;
    const Pace w = make_pace(limits, *line, wet);
    const double share = 0.7 * (1 - kWetMargin * 0.3), bend = line->value(w.speed, 150 + 90);
    CHECK(w.grip == 0.7 && w.kerb == 0.6 && std::fabs(w.wet() - share) < 1e-12);
    CHECK(std::fabs(bend * bend / 60 - share * 0.94 * limits.across(bend, 9.81)) < 0.4);
    CHECK(w.lap > dry.lap * 1.08 && w.lap < dry.lap * 1.3);
    CHECK(line->value(w.speed, 100) < line->value(dry.speed, 100) - 1); // the brakes on before the dry pace's
    CHECK(std::fabs(bend / line->value(dry.speed, 150 + 90) - std::sqrt(share)) < 0.02);
    // A kerb under the line takes the kerb's grip.
    p.grip = 1, p.kerb = 1;
    CHECK(std::fabs(w.on(p) - 0.6 * (1 - kWetMargin * 0.4)) < 1e-12);
    p.kerb = 0.5;
    CHECK(std::fabs(w.on(p) - 0.65 * (1 - kWetMargin * 0.35)) < 1e-12);
}

TEST(driver_laps_in_the_wet) {
    // Slicks on a road wet through with water standing: a lap at the wet pace, clean, and slower than dry.
    const auto line = RacingLine::make(oval(), nullptr);
    const FlatGround ground;
    CarSpec slick = read_car_spec(small_car_files(), "slick");
    slick.front.tyre.name = slick.rear.tyre.name = "Slick";
    double laps[2] = {};
    for (int wet = 0; wet < 2; ++wet) {
        CarSim car(slick, ground);
        car.set_wet(wet, wet * 0.5);
        const CarLimits limits(car.spec());
        PaceOptions options;
        options.grip = wet_step(wet_grip(car.spec(), wet, wet * 0.5)), options.kerb = wet_step(wet_grip(car.spec(), wet, wet * 0.5, true));
        const Pace pace = make_pace(limits, *line, options);
        CHECK(car.grip_left(0) == (wet ? wet_grip(1, 0.5, TyreKind::Slick) : 1.0));
        Driver driver(*line, limits, pace);
        const LinePoint from = line->at(0);
        car.place(from.position, from.forward);
        driver.placed(car);
        const Run r = drive(car, driver, *line, 120);
        CHECK(r.worst < 1.5 && !r.stuck);
        laps[wet] = r.laps;
    }
    CHECK(laps[1] < laps[0] * 0.9 && laps[1] > laps[0] * 0.5);
}

namespace {

// Twelve cars, the second half faster, on a grid before the line's start: 8 m apart, 3 m either side of it.
void fill(Field& field, const RacingLine& line) {
    auto files = small_car_files();
    const auto slow = std::make_shared<CarSpec>(read_car_spec(files, "slow"));
    auto quick = std::make_shared<CarSpec>(*slow);
    for (auto& p : quick->torque) p.second *= 1.5f;
    for (AxleSpec* a : {&quick->front, &quick->rear}) a->tyre.dy_ref *= 1.2f, a->tyre.dx_ref *= 1.2f;
    for (int i = 0; i < 12; ++i) {
        const LinePoint p = line.at(line.wrap(-8.0 * i));
        field.add(i < 6 ? slow : quick, p.position + p.to_left() * (i % 2 ? -3 : 3), p.forward);
    }
}

// The least room between two cars' middles.
double closest(const Field& field) {
    double least = 1e9;
    for (size_t i = 0; i < field.size(); ++i)
        for (size_t k = 0; k < i; ++k) least = std::min(least, length(field.car(i).state().position - field.car(k).state().position));
    return least;
}

} // namespace

TEST(field_drives_together) {
    const auto line = RacingLine::make(oval(), nullptr);
    const FlatGround ground;
    std::vector<V3> ends[2];
    for (int run = 0; run < 2; ++run) {
        Field field(*line, ground, run * 3);
        fill(field, *line);
        field.reset(1, 7);
        const V3 first = field.car(0).state().position;
        double least = 1e9, way = 0, last = field.driver(0).along();
        for (int f = 0; f < 36 * 60; ++f) {
            field.start(14, nullptr), field.finish();
            if (f == 30) CHECK(length(field.car(0).state().position - first) < 0.2); // held
            least = std::min(least, closest(field));
            way += std::remainder(field.driver(0).along() - last, line->length()), last = field.driver(0).along();
        }
        CHECK(way > line->length());
        CHECK(least > 1.7); // beside each other: no nearer than they are wide
        for (size_t i = 0; i < field.size(); ++i) {
            CHECK(field.put_back(i) == 0);
            ends[run].push_back(field.car(i).state().position);
        }
        CHECK(field.work() > 0);
        // The second half's faster cars have come past some of the others, and nobody was hit hard.
        int past = 0;
        for (size_t i = 6; i < field.size(); ++i)
            for (size_t k = 0; k < 6; ++k) past += std::remainder(field.driver(i).along() - field.driver(k).along(), line->length()) > 5;
        CHECK(past >= 3);
        for (size_t i = 0; i < field.size(); ++i) CHECK(field.hardest(i) < 3);
    }
    for (size_t i = 0; i < ends[0].size(); ++i) CHECK(length(ends[0][i] - ends[1][i]) == 0); // whatever the threads
}

// A car with a tenth less weight gets past the one ahead, and nobody is hit hard.
TEST(field_passes_one_a_little_slower) {
    const auto line = RacingLine::make(oval(), nullptr);
    const FlatGround ground;
    Field field(*line, ground, 2);
    const auto faster = std::make_shared<const CarSpec>(read_car_spec(small_car_files(), "small"));
    auto slow = *faster;
    slow.mass *= 1.1;
    const auto slower = std::make_shared<const CarSpec>(slow);
    const LinePoint a = line->at(line->wrap(-20)), b = line->at(line->wrap(-32));
    field.add(slower, a.position, a.forward), field.add(faster, b.position, b.forward);
    field.reset(1, 0);
    double ahead = 12, last[2] = {field.driver(0).along(), field.driver(1).along()}, passed = -1, t = 0;
    for (; t < 400 && passed < 0; t += 14 * CarSim::kStep) {
        field.start(14, nullptr), field.finish();
        const double d0 = std::remainder(field.driver(0).along() - last[0], line->length()), d1 = std::remainder(field.driver(1).along() - last[1], line->length());
        last[0] += d0, last[1] += d1, ahead += d0 - d1;
        if (ahead < -5) passed = t;
    }
    CHECK(passed > 0);
    for (size_t i = 0; i < 2; ++i) CHECK(field.hardest(i) < 3 && field.put_back(i) == 0);
}

TEST(field_minds_the_player) {
    const auto line = RacingLine::make(oval(), nullptr);
    const FlatGround ground;
    for (const double off : {0.0, 4.5}) { // in the way on the line, and beside it
        Field field(*line, ground, 2);
        fill(field, *line);
        CarSim player(read_car_spec(small_car_files(), "player"), ground);
        const LinePoint p = line->at(80);
        player.place(p.position + p.to_left() * off, p.forward);
        double least = 1e9;
        for (int f = 0; f < 36 * 40; ++f) {
            field.start(14, &player), field.finish();
            for (size_t i = 0; i < field.size(); ++i) least = std::min(least, length(field.car(i).state().position - player.state().position));
        }
        // Standing in the way or beside it, the player is driven round, not into.
        CHECK(least > 1.8 && least < 8 && std::fabs(field.car(0).forward_speed()) > 5);
        for (size_t i = 0; i < field.size(); ++i) CHECK(field.hardest(i) < 4); // (they may touch each other, side by side)
        CHECK(field.put_back(0) == 0);
    }
}

// Racing together: another machine's player, standing in the way, seen (Field::see_also) but not moved here: driven round,
// not into; the same field without it drives through where it stands.
TEST(field_minds_another_machines_player) {
    const auto line = RacingLine::make(oval(), nullptr);
    const FlatGround ground;
    const LinePoint p = line->at(80);
    double least[2] = {1e9, 1e9};
    for (int seen = 0; seen < 2; ++seen) {
        Field field(*line, ground, 2);
        fill(field, *line);
        if (seen) field.see_also({{p.position, {}, p.forward}});
        for (int f = 0; f < 36 * 40; ++f) {
            field.start(14, nullptr), field.finish();
            for (size_t i = 0; i < field.size(); ++i) least[seen] = std::min(least[seen], length(field.car(i).state().position - p.position));
        }
        CHECK(std::fabs(field.car(0).forward_speed()) > 5);
    }
    CHECK(least[0] < 1.2);                     // (unseen: right over it)
    CHECK(least[1] > 1.8 && least[1] < 8);     // (seen: round it)
}

// Stopped right behind one that stands, too near to steer round it: it backs away and goes round, with nobody behind it.
TEST(driver_backs_away_from_one_that_stands) {
    const auto line = RacingLine::make(oval(), nullptr);
    const FlatGround ground;
    Field field(*line, ground, 0);
    const LinePoint at = line->at(30), stands = line->at(36.5);
    field.add(std::make_shared<CarSpec>(read_car_spec(small_car_files(), "car")), at.position, at.forward);
    field.see_also({{stands.position, {}, stands.forward}});
    double least = 1e9, past = -1e9;
    for (int f = 0; f < 36 * 30; ++f) {
        field.start(14, nullptr), field.finish();
        least = std::min(least, length(field.car(0).state().position - stands.position));
        past = std::max(past, std::remainder(field.driver(0).along() - 36.5, line->length()));
    }
    CHECK(least > 1.8 && field.put_back(0) == 0);
    CHECK(past > 100);
}

// The player's car, let go at 12 m/s into the back of one standing on the grid.
TEST(field_lets_the_player_hit) {
    const auto line = RacingLine::make(oval(), nullptr);
    const FlatGround ground;
    std::vector<V3> ends[2];
    for (int run = 0; run < 2; ++run) {
        Field field(*line, ground, run * 3);
        fill(field, *line);
        field.reset(1000);
        CarSim player(read_car_spec(small_car_files(), "player"), ground);
        const V3 back = field.car(11).state().position, way = line->at(line->wrap(-88)).forward;
        player.place(back - way * 12, way), player.set_motion(way * 12, {});
        double hit = 0, deepest = 0;
        Footprint a, b;
        for (int f = 0; f < 36 * 4; ++f) {
            field.start(14, &player);
            for (int s = 0; s < 14; ++s) {
                Controls c;
                c.clutch = 1;
                player.step(c), field.beside();
                hit = std::max(hit, player.state().impact), player.clear_impact();
            }
            field.finish();
            footprint(player, a), footprint(field.car(11), b);
            deepest = std::max(deepest, -apart(a, b));
        }
        CHECK(hit > 8 && hit < 12.5);
        CHECK(deepest < 0.05);
        CHECK(field.hits(11) >= 1 && field.hits(11) <= 3 && field.hardest(11) == hit && field.hits(0) == 0);
        const double moved = dot(field.car(11).state().position - back, way);
        CHECK(moved > 0.5 && moved < 12); // braked, it is pushed on and stops
        CHECK(dot(player.state().position - field.car(11).state().position, way) < -3.5);
        for (size_t i = 0; i < field.size(); ++i) ends[run].push_back(field.car(i).state().position);
        ends[run].push_back(player.state().position);
    }
    for (size_t i = 0; i < ends[0].size(); ++i) CHECK(length(ends[0][i] - ends[1][i]) == 0);
}

TEST(planner_follows_passes_and_leaves_room) {
    const auto line = RacingLine::make(oval(), nullptr);
    const CarSpec spec = read_car_spec(small_car_files(), "small");
    const CarLimits limits(spec);
    const Pace pace = make_pace(limits, *line);
    const std::vector<double> care(line->size(), 1.0);
    Planner p(*line, limits, pace);
    std::vector<Other> others;
    Planner::Self me;
    me.along = line->wrap(-120), me.speed = 25; // on the straight
    p.make(me, others, care);
    CHECK(!p.active());
    me.off = 1.5; // alone and wide is the driver's own business
    p.make(me, others, care);
    CHECK(!p.active());
    me.off = 0;
    Other o;
    o.along = line->wrap(-100), o.speed = 24, o.pace = &pace; // as fast as it: followed
    others = {o};
    p.make(me, others, care);
    CHECK(p.active() && p.side() == 0 && others[0].minded);
    others[0].speed = 12, others[0].pace = nullptr; // slow, and too near to get out of its way: it brakes
    p.make(me, others, care);
    CHECK(p.side() == 0 && others[0].minded);
    others[0].along = line->wrap(-75); // from further off it goes past
    p.make(me, others, care);
    CHECK(p.side() != 0 && !others[0].minded);
    CHECK(p.at(line->wrap(-35)).off * p.side() > 1.7);
    others[0].along = line->wrap(-119), others[0].off = 1.2, others[0].aim = 0, others[0].speed = 25; // beside it, coming over: room is left
    p.clear(), p.make(me, others, care);
    CHECK(p.at(line->wrap(-85)).off < -0.8);
    for (double s = -120; s < -60; s += 2) CHECK(p.at(line->wrap(s)).off > -(6 - 0.85)); // on the road
}

// One close behind before a bend: the bend's inside covered, once, before braking; a car already inside is left its room.
TEST(planner_defends_the_inside) {
    const auto line = RacingLine::make(oval(), nullptr);
    const CarSpec spec = read_car_spec(small_car_files(), "small");
    const CarLimits limits(spec);
    const Pace pace = make_pace(limits, *line);
    const std::vector<double> care(line->size(), 1.0);
    Planner p(*line, limits, pace);
    Planner::Self me;
    me.along = 10, me.speed = 35, me.defends = 1; // 140 m from the bend
    const int side = line->at(150).bend > 0 ? 1 : -1;
    Other o;
    o.along = line->wrap(me.along - 12), o.speed = 36, o.pace = &pace;
    std::vector<Other> others{o};
    p.make(me, others, care);
    CHECK(p.covers() == side && p.defended() == 1 && p.side() == 0);
    CHECK(p.at(130).off * side > 1.5); // across by the braking
    p.make(me, others, care);
    CHECK(p.defended() == 1); // the same move, not another
    me.along = 60;
    p.clear(), p.make(me, others = {o}, care);
    CHECK(p.covers() == 0); // braking already: too late
    me.along = 10;
    o.off = 1.5 * side, o.along = line->wrap(me.along - 7);
    p.clear(), p.make(me, others = {o}, care);
    CHECK(p.covers() == 0); // there already
    o.off = 0, o.along = line->wrap(me.along - 60);
    p.clear(), p.make(me, others = {o}, care);
    CHECK(p.covers() == 0); // too far back
    o.along = line->wrap(me.along - 12), me.defends = 0;
    p.clear(), p.make(me, others = {o}, care);
    CHECK(p.covers() == 0); // one who never does
}

TEST(natures_differ_and_repeat) {
    double least = 2, most = 0;
    int wrong = 0;
    for (uint32_t i = 1; i <= 24; ++i) {
        const Nature n = Nature::of(i);
        least = std::min(least, n.pace), most = std::max(most, n.pace);
        Whims a(n), b(n);
        double last = 0, jump = 0, off = 0;
        for (double way = 0; way < 20000; way += 1) {
            a.at(way), b.at(way);
            CHECK(a.speed == b.speed && a.off == b.off);
            if (way > 0) jump = std::max(jump, std::fabs(a.off - last));
            last = a.off, off = std::max(off, std::fabs(a.off));
            if (a.speed > 1.1 || a.speed < 0.94) CHECK(false);
        }
        CHECK(jump < 0.1 && off > 0.05 && off < 2.5);
        wrong += a.mistakes;
    }
    CHECK(most - least > 0.015 && wrong > 20 && wrong < 120);
    Whims plain;
    plain.at(5000);
    CHECK(plain.speed == 1 && plain.off == 0 && plain.mistakes == 0);
}

// One beside the road lets a train of others go by before it comes back.
TEST(driver_waits_to_rejoin) {
    const auto line = RacingLine::make(oval(), nullptr);
    const FlatGround ground;
    const CarSpec spec = read_car_spec(small_car_files(), "small");
    const CarLimits limits(spec);
    const Pace pace = make_pace(limits, *line);
    CarSim car(spec, ground);
    Driver driver(*line, limits, pace);
    const LinePoint at = line->at(20);
    car.place(at.position - at.to_left() * 11, at.forward), driver.placed(car); // 5 m off the right edge
    double coming = line->wrap(-100), came_back = -1;
    for (int i = 0; i < 500 * 20 && came_back < 0; ++i) {
        std::vector<Other> others;
        for (int k = 0; k < 3; ++k) {
            Other o;
            o.who = size_t(k), o.along = line->wrap(coming - 15 * k), o.speed = 25, o.pace = &pace;
            others.push_back(o);
        }
        if (i % 14 == 0) driver.see(others);
        coming = line->wrap(coming + 25 * CarSim::kStep);
        car.step(driver.step(car));
        if (driver.off_line() > -4.8) came_back = i * CarSim::kStep;
    }
    CHECK(came_back > (100 + 20 + 30) / 25.0 && came_back < 14); // not before the last is by
}

// The road wets mid-race: every car's grip falls with it and the drivers plan for it, the same whatever the threads; set
// dry again, all as it was.
TEST(field_races_in_the_wet) {
    const auto line = RacingLine::make(oval(), nullptr);
    const FlatGround ground;
    std::vector<V3> ends[3];
    double ways[3] = {};
    for (int run = 0; run < 3; ++run) {
        Field field(*line, ground, run == 1 ? 3 : 0);
        fill(field, *line);
        field.reset(1, 7);
        double way = 0, last = field.driver(0).along();
        for (int f = 0; f < 36 * 60; ++f) {
            if (f == 36 * 5) field.set_wet(run < 2 ? 1 : 0, run < 2 ? 0.5 : 0); // (run 2: dry all along)
            field.start(14, nullptr), field.finish();
            way += std::remainder(field.driver(0).along() - last, line->length()), last = field.driver(0).along();
        }
        if (run < 2) CHECK(field.car(0).grip_left(0) < 0.8);
        for (size_t i = 0; i < field.size(); ++i) {
            CHECK(field.put_back(i) == 0 && field.hardest(i) < 3);
            ends[run].push_back(field.car(i).state().position);
        }
        ways[run] = way;
    }
    for (size_t i = 0; i < ends[0].size(); ++i) CHECK(length(ends[0][i] - ends[1][i]) == 0);
    CHECK(ways[0] < ways[2] * 0.95 && ways[0] > line->length());
}
