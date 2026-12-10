#pragma once
// How fast a car can go: what its tires, downforce, brakes and engine allow at a speed, and from that its speed at every
// point of a line. From the car's own numbers, with the simulation's own formulas (car_sim.cpp). docs/RACE.md "The driver".

#include "openac/sim/car_spec.h"
#include "openac/sim/racing_line.h"

#include <array>
#include <vector>

namespace openac::sim {

// What a car can do, m/s², each with its weight on the road `press` (m/s²: 9.81 on the level, more through a dip or with
// the bank) on a surface of grip 1.
class CarLimits {
public:
    explicit CarLimits(const CarSpec& spec);
    double across(double v, double press) const; // the weaker axle's tires at their peak
    double brake(double v, double press) const;  // until the first axle locks, or the brakes' all
    double drive(double v, double press) const;  // the driven tires' most, whatever the engine gives
    double drag(double v) const;                 // what the air takes
    double rolling(double v) const;              // and the tires' rolling
    // The engine at full throttle: the most it pushes at a speed over its gears, and in one gear (1..; 0 past the limiter).
    double engine(double v) const;
    double engine(double v, int gear) const;
    double pulls(double v) const;                // engine(v), from a table
    double coast(double v, int gear) const;      // the engine's own braking, throttle shut
    double full_brake() const { return full_brake_; }
    double rpm(double v, int gear) const;
    double top_speed() const { return top_; }

private:
    static constexpr int kSpeeds = 65, kPresses = 12;
    static constexpr double kSpeedStep = 2, kPressStep = 3; // m/s; m/s² from kPressStep up
    using Table = std::array<std::array<double, kPresses>, kSpeeds>;
    static double look(const Table& t, double v, double press);
    CarSpec spec_;
    Table across_{}, brake_{}, drive_{};
    std::array<double, kSpeeds> pulls_{};
    double drag_ = 0, full_brake_ = 0, ratio_radius_ = 0.3, top_ = 0;
};

struct PaceOptions {
    double corners = 0.94; // the share of the tires' grip used across, and braking
    double brakes = 0.88;
    double most = 1000; // m/s: no faster than this
    double strength = 1; // the drivers': both shares times this (docs/RACE.md "Strength")
};

struct Pace {
    std::vector<double> speed; // m/s, at each point of the line
    std::vector<double> push;  // m/s² along the line there (- braking)
    double lap = 0;            // s: the whole line at those speeds
    double strength = 1;       // PaceOptions::strength it was made with
};
Pace make_pace(const CarLimits& car, const RacingLine& line, const PaceOptions& options = {});

} // namespace openac::sim
