#pragma once
// Car against car: where two cars' hulls touch, and the impulses that part them. A hull is taken as what it covers seen from
// above and its height, as the car lies, so a touch pushes level, or up and down for a car on top of another. docs/RACE.md
// "Contact".

#include "openac/sim/car_sim.h"

#include <array>
#include <vector>

namespace openac::sim {

// What a car covers.
struct Footprint {
    struct P {
        double x = 0, z = 0;
    };
    std::vector<P> outline; // convex, counterclockwise with x to the right and z up
    double low = 0, high = 0;
    // The box's sides that are up and down, as it lies: a place on each, and their normal, up.
    V3 top, bottom, up{0, 1, 0};
};
void footprint(const CarSim& car, Footprint& out);

// The level distance between two (below 0: how deep they are in each other, the shortest way out), no more than exact: apart
// past a corner it may be a little less than the true one.
double apart(const Footprint& a, const Footprint& b);

struct Touch {
    V3 normal;                   // from the first car to the second, unit
    std::array<V3, 6> points{};  // where: the ends of what is side by side, or the corners of what one lies on the other with
    std::array<double, 6> depth{};
    int count = 0;               // 0: they do not touch
};
Touch touch(const Footprint& a, const Footprint& b, double height); // `height`: the touch's, as far as both are there

// One step's touch between two cars, to be solved with the others of the step.
struct Contact {
    CarSim* a = nullptr;
    CarSim* b = nullptr;
    Touch touch;
    double approach = 0; // m/s, the fastest of its points, after solve(): as they met
    double slide = 0;    // m/s along each other there
};
// Changes the cars' speeds so that none of them goes further into another: bodywork that takes up most of a hit
// (kGiveBack of the speed comes back), and rubs (kRub).
inline constexpr double kGiveBack = 0.15, kRub = 0.25;
void solve(std::vector<Contact>& contacts);

} // namespace openac::sim
