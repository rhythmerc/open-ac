#include "openac/sim/pad_steering.h"

#include <algorithm>
#include <cmath>

namespace openac::sim {

namespace {
constexpr double kPi = 3.14159265358979323846;
double rad(double degrees) { return degrees * kPi / 180; }
} // namespace

double PadSteering::shaped(double stick) const {
    const double a = std::fabs(std::clamp(stick, -1.0, 1.0));
    const double past = std::max(0.0, a - opt_.dead_zone) / std::max(1e-6, 1 - opt_.dead_zone);
    return std::copysign(std::pow(past, opt_.gamma), stick);
}

double PadSteering::update(double stick, double dt, const CarSim& car) {
    const double to = shaped(stick), step = opt_.rate * dt;
    if (hands_off_) {
        if (to == 0) return free_ *= opt_.return_time > 0 ? std::exp(-dt / opt_.return_time) : 0.0;
        hands_off_ = false;
    }
    limited_ += std::clamp(to - limited_, -step, step);
    eased_ += (limited_ - eased_) * (opt_.ease > 0 ? 1 - std::exp(-dt / opt_.ease) : 1.0);

    // Angles of the front wheels, + left (CarSim's): the full lock, and the front axle's way in the body's frame (+z
    // ahead, +x left).
    const CarSpec& spec = car.spec();
    const CarState& s = car.state();
    const double lock = rad(spec.steer_lock / std::max(1.0f, spec.steer_ratio));
    const V3 axle = (s.wheels[0].hub + s.wheels[1].hub) * 0.5;
    const V3 v = s.velocity + cross(s.angular_velocity, axle - s.position);
    const M3 to_body = s.rotation.matrix().transposed();
    const V3 b = to_body * v;
    const double t = std::clamp((b.z - opt_.low_speed) / std::max(1e-6, opt_.high_speed - opt_.low_speed), 0.0, 1.0);
    const double blend = t * t * (3 - 2 * t);
    const double way = b.z > 0 ? std::atan2(b.x, b.z) : 0.0;
    const double peak = rad(spec.front.tyre.friction_limit_angle) * opt_.target_slip;

    // The rear tires' slide (LR, RR), and how far the stick's middle follows the front axle's way.
    const double rear = (std::fabs(s.wheels[2].slip_angle) + std::fabs(s.wheels[3].slip_angle)) * 0.5 /
                        std::max(1e-6, rad(spec.rear.tyre.friction_limit_angle));
    const double u = std::clamp((rear - opt_.slide_from) / std::max(1e-6, opt_.slide_full - opt_.slide_from), 0.0, 1.0);
    const double follow = std::max(std::fabs(eased_), u * u * (3 - 2 * u));

    const double fixed = -eased_ * lock;                 // the stick over the full lock (right is - here)
    const double relative = way * follow - eased_ * peak; // about the front axle's way, or part way to straight ahead
    const double angle = std::clamp(fixed + (relative - fixed) * blend, -lock, lock);
    return lock > 0 ? -angle / lock : 0.0;
}

} // namespace openac::sim
