// The driver (sim/racing_line, pace, driver): a line's bends, banks and places, what a car can do and its speeds round a
// line, and laps driven on a flat oval of our own.

#include "small_car.h"
#include "test_framework.h"

#include "openac/sim/driver.h"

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
