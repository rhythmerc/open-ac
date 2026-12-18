// Stick steering after Advanced Gamepad Assist (adam10603/AC-Advanced-Gamepad-Assist, assist.lua's calcCorrectedSteering
// and AGALib.lua's SmoothTowards and clampEased), MIT License, Copyright (c) 2023 Adam D.: its notice in
// THIRD-PARTY-NOTICES.md and third_party/advanced-gamepad-assist/LICENSE. Its constants are kept; docs/PAD_STEERING.md.
#include "openac/sim/pad_steering.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace openac::sim {

namespace {
constexpr double kPi = 3.14159265358979323846;
double rad(double degrees) { return degrees * kPi / 180; }
double deg(double radians) { return radians * 180 / kPi; }
double sign(double x) { return x > 0 ? 1.0 : x < 0 ? -1.0 : 0.0; }
double lerp(double a, double b, double t) { return a + (b - a) * t; }
double saturate(double x) { return std::clamp(x, 0.0, 1.0); }
double over(double from, double to, double x) { return saturate((x - from) / (to - from)); } // (from < to)

// Clamped with a parabola's ease into each bound over `window` (0 .. 1 of the range) about it, not a corner.
double clamp_eased(double v, double lo, double hi, double window) {
    const double w = window * (hi - lo), half = w * 0.5;
    if (w <= 0) return std::clamp(v, lo, hi);
    if (v < lo - half) return lo;
    if (v > hi + half) return hi;
    if (v < lo + half) {
        const double t = (v - (lo - half)) / w;
        return lo + t * t * half;
    }
    if (v > hi - half) {
        const double t = (v - (hi - half) - w) / w;
        return hi - t * t * half;
    }
    return v;
}

struct Named {
    const char* name;
    double PadSteeringOptions::* value;
};
constexpr Named kNames[] = {
    {"dead_zone", &PadSteeringOptions::dead_zone},
    {"gamma", &PadSteeringOptions::gamma},
    {"rate", &PadSteeringOptions::steering_rate},
    {"rate_at_speed", &PadSteeringOptions::rate_at_speed},
    {"target", &PadSteeringOptions::target_slip},
    {"countersteer", &PadSteeringOptions::countersteer},
    {"limit", &PadSteeringOptions::limit_reduction},
    {"self_steer", &PadSteeringOptions::self_steer},
    {"damping", &PadSteeringOptions::damping},
    {"self_max", &PadSteeringOptions::self_steer_max},
    {"predict", &PadSteeringOptions::predict},
    {"return", &PadSteeringOptions::return_time},
};
} // namespace

PadSteeringOptions PadSteeringOptions::from_strength(double s, PadSteeringOptions o) {
    s = saturate(s);
    o.rate_at_speed = (1 - s) * 0.2 - 0.1;
    o.self_steer = s * 0.5 + 0.12;
    o.damping = o.self_steer;
    o.self_steer_max = 90;
    o.limit_reduction = 3 * s + 3.5;
    o.countersteer = (1 - s) * 0.2 + 0.1;
    o.target_slip = 0.95 - (s - 0.5) * 0.04;
    return o;
}

std::string pad_steering_text(const PadSteeringOptions& o) {
    std::string text;
    for (const Named& n : kNames) {
        char item[48];
        std::snprintf(item, sizeof item, "%s%s=%g", text.empty() ? "" : ",", n.name, o.*n.value);
        text += item;
    }
    return text;
}

bool read_pad_steering(std::string_view text, PadSteeringOptions& o) {
    PadSteeringOptions read = o;
    while (!text.empty()) {
        const size_t comma = text.find(',');
        const std::string_view item = text.substr(0, comma);
        text = comma == std::string_view::npos ? std::string_view{} : text.substr(comma + 1);
        const size_t equals = item.find('=');
        if (equals == std::string_view::npos) return false;
        const std::string_view name = item.substr(0, equals);
        const std::string number(item.substr(equals + 1));
        char* end = nullptr;
        const double v = std::strtod(number.c_str(), &end);
        if (number.empty() || *end != '\0' || !std::isfinite(v)) return false;
        if (name == "strength") {
            read = PadSteeringOptions::from_strength(v, read);
            continue;
        }
        const Named* found = nullptr;
        for (const Named& n : kNames)
            if (name == n.name) found = &n;
        if (!found) return false;
        read.*found->value = v;
    }
    o = read;
    return true;
}

double PadSteering::Toward::step(double to, double dt, double rate_scale) {
    const double lin = linearity * linearity;
    const double r = rate * rate_scale / (1 - 1 / (lin + 1 / 0.75)) * 0.5;
    const double d = std::fabs(to - state) / range;
    state += sign(to - state) * std::min(d, dt * (d * (1 - lin) + lin) * r) * range;
    return state;
}

void PadSteering::reset() {
    stick_.state = size_.state = self_.state = counter_.state = 0;
    limit_.state = 32;
    yaw_ = yaw_accel_ = 0, have_yaw_ = false;
    free_ = 0, hands_off_ = false;
}

double PadSteering::shaped(double stick) const {
    const double a = std::fabs(std::clamp(stick, -1.0, 1.0));
    const double past = std::max(0.0, a - opt_.dead_zone) / std::max(1e-6, 1 - opt_.dead_zone);
    return std::copysign(std::pow(past, opt_.gamma), stick);
}

double PadSteering::update(double stick, double dt, const CarSim& car, double brake) {
    const double raw = shaped(stick);
    if (hands_off_) {
        if (raw == 0) return free_ *= opt_.return_time > 0 ? std::exp(-dt / opt_.return_time) : 0.0;
        hands_off_ = false;
    }
    dt = std::max(dt, 1e-6);

    // The car in its body's frame (+x left, +y up, +z ahead): the front and rear axles' and the wheels' middle's
    // velocities. Angles in degrees, + left; the steering + right (Controls').
    const CarSpec& spec = car.spec();
    const CarState& s = car.state();
    const double lock = std::max(1.0, double(spec.steer_lock) / std::max(1.0f, spec.steer_ratio));
    const M3 to_body = s.rotation.matrix().transposed();
    const V3 v = to_body * s.velocity, w = to_body * s.angular_velocity;
    const auto local = [&](const V3& world) { return to_body * (world - s.position); };
    const V3 front = local((s.wheels[0].hub + s.wheels[1].hub) * 0.5), rear = local((s.wheels[2].hub + s.wheels[3].hub) * 0.5);
    const V3 middle = local((s.wheels[0].hub + s.wheels[1].hub + s.wheels[2].hub + s.wheels[3].hub) * 0.25);
    const V3 fv = v + cross(w, front), rv = v + cross(w, rear), mv = v + cross(w, middle);
    const double f_angle = deg(std::atan2(fv.x, std::fabs(fv.z))), r_angle = deg(std::atan2(rv.x, std::fabs(rv.z)));
    const double travel = deg(std::atan2(mv.x, mv.z));
    const double speed = std::hypot(mv.x, mv.z), f_speed = std::hypot(fv.x, fv.z), forward = std::max(0.0, mv.z);
    const double wheelbase = std::max(0.2, double(spec.wheelbase) / 2.5);
    if (have_yaw_) yaw_accel_ += ((w.y - yaw_) / dt - yaw_accel_) * (1 - std::exp(-dt / 0.05));
    yaw_ = w.y, have_yaw_ = true;

    // The stick smoothed, at a rate by speed (and quicker back to the middle when slow).
    const double rate = std::pow(lock / std::min(65 / (std::max(forward, 8.0) - 7.3) + 3.5, lock), opt_.rate_at_speed) *
                        opt_.steering_rate;
    double centering = 1;
    if (rate > 0 && rate < 0.5) {
        const double now = stick_.state;
        if ((std::fabs(raw) < std::fabs(now) && sign(raw) == sign(now)) || sign(raw) != sign(now))
            centering = (rate * 0.5 + 0.25) / rate;
    }
    const double initial = stick_.step(raw, dt, rate * centering);
    const double size = size_.step(std::fabs(raw), dt, rate * centering);
    const double fade_in = over(2 * wheelbase, 6 * wheelbase, f_speed);
    const double side = sign(initial), mid_fade = over(10 * wheelbase, 20 * wheelbase, speed);

    // The self-steer (of the lock, + right): into the rear's slide, less the yaw rate, and with `predict` less the
    // front axle's swing to come from the yaw's acceleration.
    const double exponent = 1 + (1 - std::log10(10 * (opt_.self_steer * 0.9 + 0.1)));
    const double base = std::copysign(std::pow(std::min(1.0, std::fabs(r_angle) / 72), exponent), -r_angle) * 72 / lock;
    const double cap = saturate(opt_.self_steer_max / lock);
    double self = (cap > 0 ? clamp_eased(base, -cap, cap, std::min(1.0, 4 / (2 * cap))) : 0.0) +
                  w.y * opt_.damping * 0.15 * (30 / lock);
    if (opt_.predict > 0)
        self += (deg(std::atan2(fv.x + yaw_accel_ * opt_.predict * front.z, std::fabs(fv.z))) - f_angle) / lock;
    const double self_steer = std::clamp(self_.step(self, dt), -2.0, 2.0) * fade_in;

    // The limit (degrees from straight ahead): turning in, the target slip past the front axle's way, shrinking as the
    // car oversteers by at most `sub`; countersteering, the rear axle's way and a little.
    const double target = std::max(1.0f, spec.front.tyre.friction_limit_angle) * opt_.target_slip;
    const double most = lerp(target * 0.4, target * 0.75, saturate(opt_.limit_reduction / 10));
    const double sub = lerp(most, most * 0.9, std::clamp(brake, 0.0, 1.0));
    const double away = clamp_eased(side * f_angle, -lock - 15, sub, sub * 0.4 / (lock + 15 + sub));
    const bool countering = side != (rv.x < 0 ? -1.0 : 1.0) && std::fabs(initial) > 1e-6;
    const double counter_now = countering ? clamp_eased((std::fabs(r_angle) - 4.5) / 5.5, 0, 1, 0.6) : 0.0;
    const double back = lerp(0.8, 0.3, over(2, 10, std::fabs(f_angle - r_angle)));
    const double counter = counter_.step(counter_now, dt, counter_now < counter_.state ? back : 1.0) * mid_fade;
    const double inward = target - away;
    const double softer = lerp(over(0, 30, -side * r_angle) / 3 + 2.0 / 3, 1, opt_.countersteer);
    const double against = target * (opt_.countersteer * softer * 0.7 + 0.1) - side * r_angle;
    const double want = lerp(std::clamp(inward, 0.0, lock), std::clamp(against, 0.0, lock), counter);
    const double backwards = std::pow(std::sin(std::clamp(rad(travel * 2 / 3), -kPi / 2, kPi / 2)), 16);
    const double limit = lerp(limit_.step(want, dt) / lock, 1, backwards);

    const double steered = std::clamp(initial * limit + self_steer * (1 - size), -1.0, 1.0);
    return std::clamp(lerp(initial, steered, fade_in), -1.0, 1.0);
}

} // namespace openac::sim
