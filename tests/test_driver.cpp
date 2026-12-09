// The driver (sim/racing_line, pace, driver): a line's bends, banks and places, what a car can do and its speeds round a
// line, and laps driven on a flat oval of our own.

#include "small_car.h"
#include "test_framework.h"

#include "openac/sim/field.h"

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

namespace {

// Twelve cars, the second half faster, on a grid before the line's start: 8 m apart, 3 m either side of it.
void fill(Field& field, const RacingLine& line) {
    auto files = small_car_files();
    const auto slow = std::make_shared<CarSpec>(read_car_spec(files, "slow"));
    auto quick = std::make_shared<CarSpec>(*slow);
    for (auto& p : quick->torque) p.second *= 1.5f;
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
        field.reset(1);
        const V3 first = field.car(0).state().position;
        double least = 1e9, way = 0, last = field.driver(0).along();
        for (int f = 0; f < 36 * 60; ++f) {
            field.start(14, nullptr), field.finish();
            if (f == 30) CHECK(length(field.car(0).state().position - first) < 0.2); // held
            least = std::min(least, closest(field));
            way += std::remainder(field.driver(0).along() - last, line->length()), last = field.driver(0).along();
        }
        CHECK(way > line->length());
        CHECK(least > 3.5);
        for (size_t i = 0; i < field.size(); ++i) {
            CHECK(field.put_back(i) == 0);
            ends[run].push_back(field.car(i).state().position);
        }
        CHECK(field.work() > 0);
    }
    for (size_t i = 0; i < ends[0].size(); ++i) CHECK(length(ends[0][i] - ends[1][i]) == 0); // whatever the threads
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
            field.start(14, &player.state()), field.finish();
            for (size_t i = 0; i < field.size(); ++i) least = std::min(least, length(field.car(i).state().position - player.state().position));
        }
        const double first = field.driver(0).along();
        if (off == 0) CHECK(first > 60 && first < 78 && least > 4); // waits behind it
        else CHECK(least < 8 && std::fabs(field.car(0).forward_speed()) > 5);
        CHECK(field.put_back(0) == 0);
    }
}
