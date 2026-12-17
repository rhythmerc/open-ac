#include "openac/sim/car_sim.h"
#include "openac/sim/wet_grip.h"

#include "openac/formats/ac/ac_text.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace openac::sim {

namespace {

// Our numbers (docs/PHYSICS.md "Our choices").
constexpr double kGravity = 9.81;       // m/s²
constexpr double kAirDensity = 1.22;    // kg/m³
constexpr double kSlipFloor = 3;        // m/s: the least speed slips are measured against
constexpr double kPeakSlipRatio = 0.12; // the slip ratio of peak longitudinal grip
constexpr double kClutchStiffness = 2000; // N m s/rad: a locked clutch's coupling
constexpr double kShiftTime = 0.12;     // s with the clutch out at a shift
constexpr double kBodyStiffness = 400;  // N/m per kg of the car: the body against the ground and walls
constexpr double kBodyDamping = 40;     // N s/m per kg
constexpr double kBodyFriction = 0.5;
// Of the tire's radius: the most a surface may stand above the bottom of a tire on the ground the step before, for the
// tire to roll onto it (a kerb is less). Higher (a rail's top, a wall's) it meets the tire side-on: the ground is the next
// surface below. A tire in the air lands on anything.
constexpr double kClimb = 0.75;
constexpr double kPi = 3.14159265358979323846;

double rad(double degrees) { return degrees * kPi / 180; }
double lut(const Lut& l, double x) { return ac::lut_at(l, float(x)); }

// Solves a x = b in place (n <= 5), partial pivoting.
void solve(int n, double a[5][5], double b[5]) {
    for (int c = 0; c < n; ++c) {
        int p = c;
        for (int r = c + 1; r < n; ++r)
            if (std::fabs(a[r][c]) > std::fabs(a[p][c])) p = r;
        if (p != c) {
            for (int k = 0; k < n; ++k) std::swap(a[c][k], a[p][k]);
            std::swap(b[c], b[p]);
        }
        if (std::fabs(a[c][c]) < 1e-12) continue;
        for (int r = c + 1; r < n; ++r) {
            const double f = a[r][c] / a[c][c];
            for (int k = c; k < n; ++k) a[r][k] -= f * a[c][k];
            b[r] -= f * b[c];
        }
    }
    for (int r = n - 1; r >= 0; --r) {
        double s = b[r];
        for (int k = r + 1; k < n; ++k) s -= a[r][k] * b[k];
        b[r] = std::fabs(a[r][r]) < 1e-12 ? 0 : s / a[r][r];
    }
}

struct Contact {
    bool on = false;
    V3 point, normal, heading, side; // world; heading and side in the ground's plane
    double vx = 0, vy = 0, denom = 1;
    double peak_x = 0, peak_y = 0;   // N
    int surface = -1;
};

} // namespace

CarSim::CarSim(CarSpec spec, const Ground& ground) : spec_(std::move(spec)), ground_(ground) {
    const double m = spec_.mass;
    const double to_front = spec_.wheelbase * (1 - spec_.cg_front), to_rear = spec_.wheelbase * spec_.cg_front;
    for (int i = 0; i < 4; ++i) {
        const bool front = i < 2, left = i % 2 == 0;
        const AxleSpec& ax = front ? spec_.front : spec_.rear;
        corners_[size_t(i)] = {V3{(left ? 0.5 : -0.5) * ax.track, ax.basey, front ? to_front : -to_rear}, &ax,
                               front ? steering_axis(ax, ax.tyre.radius) : SteeringAxis{},
                               m * kGravity * (front ? spec_.cg_front : 1 - spec_.cg_front) / 2, front, left};
    }
    const double w = spec_.inertia_box[0], h = spec_.inertia_box[1], l = spec_.inertia_box[2];
    const V3 d{m / 12 * (h * h + l * l), m / 12 * (w * w + l * l), m / 12 * (w * w + h * h)};
    inertia_ = diagonal(d);
    inertia_inv_ = diagonal({1 / d.x, 1 / d.y, 1 / d.z});
    s_.engine_omega = rad(spec_.idle_rpm * 6);
}

void CarSim::set_wet(double wetness, double water) {
    wetness_ = std::max(wetness, 0.0), water_ = std::max(water, 0.0);
    for (size_t a = 0; a < 2; ++a) {
        const TyreKind kind = tyre_kind((a == 0 ? spec_.front : spec_.rear).tyre.name);
        wet_grip_[a] = wet_grip(wetness_, water_, kind), wet_kerb_[a] = wet_grip(wetness_, water_, kind, true);
    }
}

double CarSim::rest_height() const {
    double sum = 0;
    for (const Corner& c : corners_) sum += c.axle->tyre.radius - c.design.y - c.static_load / c.axle->tyre.rate;
    return sum / 4;
}

double CarSim::forward_speed() const { return dot(s_.velocity, s_.rotation.matrix().column(2)); }

void CarSim::place(const V3& ground_point, const V3& forward) {
    V3 f{forward.x, 0, forward.z};
    f = length(f) > 1e-6 ? normalize(f) : V3{0, 0, 1};
    s_ = CarState{};
    s_.rotation = Quat::axis_angle({0, 1, 0}, std::atan2(f.x, f.z));
    // Tilted onto the ground there (its slope, when it is no steeper than 60 degrees), the car's up its normal.
    V3 up{0, 1, 0}, at = ground_point;
    if (const auto hit = ground_.cast(ground_point + V3{0, 2, 0}, {0, -1, 0}, 4); hit && hit->normal.y > 0.5) {
        at = hit->point;
        const V3 axis = cross(up, hit->normal);
        if (length(axis) > 1e-9) s_.rotation = Quat::axis_angle(axis, std::acos(std::clamp(hit->normal.y, -1.0, 1.0))) * s_.rotation;
        up = hit->normal;
    }
    s_.position = at + up * rest_height();
    s_.engine_omega = rad(spec_.idle_rpm * 6);
    shift_wait_ = 0;
}

double CarSim::spring_force(const SpringSpec& a, double preload, double travel) const {
    double f = preload + a.spring_rate * travel;
    if (travel > 0) f += 0.5 * a.progressive_rate * travel * travel;
    if (travel > a.bumpstop_up) f += a.bump_stop_rate * (travel - a.bumpstop_up);
    return f;
}

double CarSim::support(size_t i, double travel) const {
    const Corner& co = corners_[i];
    const AxleSpec& ax = *co.axle;
    double f = spring_force(ax, co.static_load, travel);
    if (ax.has_heave) f += 0.5 * spring_force(ax.heave, 0, 0.5 * (travel + s_.wheels[i ^ 1].travel));
    return std::max(0.0, f);
}

double CarSim::damper_force(const SpringSpec& a, double v) const {
    if (v >= 0) {
        const double t = a.damp_fast_bump_threshold;
        return v <= t ? a.damp_bump * v : a.damp_bump * t + a.damp_fast_bump * (v - t);
    }
    const double t = a.damp_fast_rebound_threshold, u = -v;
    return -(u <= t ? a.damp_rebound * u : a.damp_rebound * t + a.damp_fast_rebound * (u - t));
}

// The tire's own trail (pneumatic), from the brush model of a tire (a parabolic pressure over the contact patch):
// a third of the patch's half length a, falling to nothing as the combined slip θ (1 at the peak of grip) reaches
// 1: t = a/3 (1 - 3θ + 3θ² - θ³) / (1 - θ + θ²/3). The patch's half length is the chord of the deflected tire,
// √(2Rδ - δ²). (H. B. Pacejka, Tire and Vehicle Dynamics, the brush model.)
double CarSim::pneumatic_trail(const TyreSpec& t, double deflection, double kappa, double tan_alpha) const {
    const double d = std::clamp(deflection, 0.0, double(t.radius));
    const double a = std::sqrt(std::max(0.0, 2 * t.radius * d - d * d));
    const double sx = kappa / kPeakSlipRatio, sy = tan_alpha / std::tan(rad(std::max(1.0f, t.friction_limit_angle)));
    const double th = std::min(std::hypot(sx, sy), 1.0);
    return a / 3 * (1 - 3 * th + 3 * th * th - th * th * th) / (1 - th + th * th / 3);
}

void CarSim::tyre_force(const TyreSpec& t, double dx, double dy, double kappa, double tan_alpha, double& fx, double& fy) const {
    const double sx = kappa / kPeakSlipRatio, sy = tan_alpha / std::tan(rad(std::max(1.0f, t.friction_limit_angle)));
    const double s = std::hypot(sx, sy);
    if (s < 1e-9) {
        fx = fy = 0;
        return;
    }
    const double shape = s <= 1 ? 2 * s / (1 + s * s) : t.falloff_level + (1 - t.falloff_level) * std::exp(-(s - 1) * t.falloff_speed);
    fx = dx * shape * sx / s;
    fy = -dy * shape * sy / s;
}

double CarSim::engine_torque(double throttle, double rpm) {
    double th = std::clamp(throttle, 0.0, 1.0);
    if (rpm < spec_.idle_rpm) th = std::max(th, std::clamp((spec_.idle_rpm - rpm) / 300, 0.0, 1.0));
    if (rpm >= spec_.limiter_rpm) th = 0;
    double target = 0, lag = 0.99;
    for (const TurboSpec& t : spec_.turbos) {
        double b = t.max_boost * th * std::min(1.0, std::pow(std::max(rpm, 0.0) / std::max(1.0f, t.reference_rpm), double(t.gamma)));
        if (t.wastegate > 0) b = std::min(b, double(t.wastegate));
        target += b;
        lag = target > s_.boost ? t.lag_up : t.lag_down;
    }
    s_.boost = target + (s_.boost - target) * lag;
    const double full = lut(spec_.torque, rpm) * (1 + s_.boost);
    const double coast_span = std::max(1.0, double(spec_.coast_rpm - spec_.idle_rpm));
    const double coast = spec_.coast_torque * std::max(0.0, (rpm - spec_.idle_rpm) / coast_span);
    return th * full - (1 - th) * coast;
}

void CarSim::shift_logic(const Controls& c) {
    shift_wait_ = std::max(0.0, shift_wait_ - kStep);
    const int top = int(spec_.gears.size());
    auto set = [&](int g) {
        if (g == s_.gear || g > top || g < -1) return;
        s_.gear = g;
        shift_wait_ = kShiftTime;
    };
    const double v = forward_speed();
    if (!c.auto_shift) {
        // Down from neutral into reverse only near a standstill.
        if (c.shift != 0 && shift_wait_ <= 0 && (c.shift > 0 || s_.gear != 0 || std::fabs(v) < 1)) set(s_.gear + (c.shift > 0 ? 1 : -1));
        return;
    }
    if (c.reverse) {
        if (s_.gear != -1 && std::fabs(v) < 1) set(-1);
        return;
    }
    if (s_.gear < 0) set(0); // reverse let go: neutral, until the throttle drives on
    if (s_.gear <= 0) {
        if (c.throttle > 0.05 && v > -1) set(1);
        return;
    }
    if (shift_wait_ > 0 || top == 0) return;
    const double rpm = gear_rpm(s_.gear); // the car's speed, not the engine's (which lags a shift) or the wheels' (which spin)
    const double up = spec_.shift_up_rpm > 0 ? spec_.shift_up_rpm : 0.95 * spec_.limiter_rpm;
    const double down = spec_.shift_down_rpm > 0 ? spec_.shift_down_rpm : std::max(1.5 * spec_.idle_rpm, 0.5 * up);
    if (rpm > up && s_.gear < top && s_.clutch > 0.99) set(s_.gear + 1);
    else if (s_.gear > 1 && rpm < down && gear_rpm(s_.gear - 1) < 0.95 * up) set(s_.gear - 1);
}

std::array<double, 4> CarSim::drive_share() const {
    if (spec_.drive == CarSpec::Drive::Rwd) return {0, 0, 0.5, 0.5};
    if (spec_.drive == CarSpec::Drive::Fwd) return {0.5, 0.5, 0, 0};
    const double f = std::clamp(double(spec_.awd_front_share), 0.0, 1.0);
    return {f / 2, f / 2, (1 - f) / 2, (1 - f) / 2};
}

double CarSim::gear_rpm(int gear) const {
    const double g = gear > 0 && size_t(gear) <= spec_.gears.size() ? spec_.gears[size_t(gear - 1)] : gear < 0 ? spec_.reverse : 0;
    const std::array<double, 4> share = drive_share();
    double radius = 0;
    for (size_t i = 0; i < 4; ++i) radius += share[i] * corners_[i].axle->tyre.radius;
    return forward_speed() / std::max(0.05, radius) * g * spec_.final_drive * 60 / (2 * kPi);
}

void CarSim::step(const Controls& c) {
    const double dt = kStep, m = spec_.mass;
    const M3 R = s_.rotation.matrix();
    const V3 up = R.column(1);
    shift_logic(c);

    V3 force{0, -kGravity * m, 0}, torque{};
    auto apply = [&](const V3& f, const V3& at) {
        force += f;
        torque += cross(at - s_.position, f);
    };

    // Suspension: each wheel's ray from the top of its travel along the body's down; the travel where the spring
    // and the tire carry the same load (the hub has no mass of its own).
    std::array<Contact, 4> ct{};
    std::array<double, 4> load{};
    for (size_t i = 0; i < 4; ++i) {
        const Corner& co = corners_[i];
        const AxleSpec& ax = *co.axle;
        const TyreSpec& t = ax.tyre;
        WheelState& w = s_.wheels[i];
        const V3 design = s_.position + R * co.design;
        const double reach = ax.bumpstop_up + ax.bumpstop_dn + 2 * t.radius;
        const V3 from = design + up * (ax.bumpstop_up + t.radius);
        auto hit = ground_.cast(from, -up, reach);
        if (w.contact) {
            const double bottom = w.hub.y - t.radius;
            for (int k = 0; k < 4 && hit && hit->point.y - bottom > kClimb * t.radius; ++k) {
                const double past = hit->distance + 0.02;
                hit = ground_.cast(from - up * past, -up, reach - past);
                if (hit) hit->distance += past;
            }
            if (hit && hit->point.y - bottom > kClimb * t.radius) hit.reset();
        }
        double travel = -ax.bumpstop_dn, deflection = 0;
        if (hit) {
            const double x = ax.bumpstop_up + 2 * t.radius - hit->distance; // the tire's deflection at travel 0
            double lo = -ax.bumpstop_dn, hi = std::max(lo, x);
            if (support(i, lo) < t.rate * (x - lo)) {
                for (int k = 0; k < 40; ++k) {
                    const double mid = 0.5 * (lo + hi);
                    (support(i, mid) < t.rate * (x - mid) ? lo : hi) = mid;
                }
            }
            travel = 0.5 * (lo + hi);
            if (support(i, -ax.bumpstop_dn) >= t.rate * (x + ax.bumpstop_dn)) travel = -ax.bumpstop_dn;
            deflection = x - travel;
        }
        w.travel_speed = std::clamp((travel - w.travel) / dt, -3.0, 3.0);
        w.travel = travel;
        w.deflection = std::max(0.0, deflection);
        w.contact = hit && deflection > 0;
        w.hub = s_.position + R * (co.design + V3{0, travel, 0});
        if (!w.contact) {
            w.surface = -1;
            continue;
        }
        Contact& k = ct[i];
        k.on = true;
        k.point = hit->point;
        k.normal = hit->normal;
        k.surface = hit->surface;
        w.surface = hit->surface;
        load[i] = t.rate * w.deflection + damper_force(ax, w.travel_speed);
    }
    for (size_t a = 0; a < 4; a += 2) { // anti-roll bars: the travel's difference across an axle
        const AxleSpec& ax = *corners_[a].axle;
        const double arb = ax.arb * (s_.wheels[a].travel - s_.wheels[a + 1].travel);
        if (ct[a].on) load[a] += arb;
        if (ct[a + 1].on) load[a + 1] -= arb;
        if (!ax.has_heave) continue;
        // The heave damper: on the wheels' mean travel speed, half at each.
        const double heave = 0.5 * damper_force(ax.heave, 0.5 * (s_.wheels[a].travel_speed + s_.wheels[a + 1].travel_speed));
        if (ct[a].on) load[a] += heave;
        if (ct[a + 1].on) load[a + 1] += heave;
    }

    // The contact patches: heading, slip speeds, peak forces.
    const double steer = -std::clamp(c.steer, -1.0, 1.0) * rad(spec_.steer_lock / std::max(1.0f, spec_.steer_ratio));
    for (size_t i = 0; i < 4; ++i) {
        WheelState& w = s_.wheels[i];
        w.steer = i < 2 ? steer : 0;
        w.load = std::max(0.0, load[i]);
        Contact& k = ct[i];
        if (!k.on) continue;
        const TyreSpec& t = corners_[i].axle->tyre;
        const V3 h = R * V3{std::sin(w.steer), 0, std::cos(w.steer)};
        k.heading = normalize(h - k.normal * dot(h, k.normal));
        k.side = cross(k.normal, k.heading);
        const V3 v = s_.velocity + cross(s_.angular_velocity, k.point - s_.position);
        k.vx = dot(v, k.heading), k.vy = dot(v, k.side);
        k.denom = std::max(std::fabs(k.vx), kSlipFloor);
        const Surface& surf = ground_.surface(k.surface);
        const double camber = std::fabs(rad(corners_[i].axle->static_camber));
        const double camber_factor = 1 - (camber * t.dcamber0 + camber * camber * t.dcamber1);
        const double fz = w.load / std::max(1.0f, t.fz0);
        const double friction = surf.friction * (wetness_ > 0 || water_ > 0 ? (surf.key.find("KERB") != std::string::npos ? wet_kerb_ : wet_grip_)[i < 2 ? 0 : 1] : 1.0);
        k.peak_x = t.dx_ref * t.fz0 * std::pow(fz, double(t.ls_expx)) * camber_factor * friction;
        k.peak_y = t.dy_ref * t.fz0 * std::pow(fz, double(t.ls_expy)) * camber_factor * friction;
    }
    auto fx_at = [&](size_t i, double omega) {
        const Contact& k = ct[i];
        if (!k.on) return 0.0;
        const TyreSpec& t = corners_[i].axle->tyre;
        double fx, fy;
        tyre_force(t, k.peak_x, k.peak_y, (omega * t.radius - k.vx) / k.denom, k.vy / k.denom, fx, fy);
        return fx;
    };

    // Wheel spin, implicit in each tire's longitudinal force (linearized about the present spin), the driven wheels
    // and the engine solved together while the clutch holds.
    std::array<double, 4> fx0{}, stiff{}, inertia{}, omega{};
    for (size_t i = 0; i < 4; ++i) {
        const double w0 = s_.wheels[i].omega;
        fx0[i] = fx_at(i, w0);
        stiff[i] = std::max(0.0, (fx_at(i, w0 + 0.05) - fx_at(i, w0 - 0.05)) / 0.1);
        const TyreSpec& t = corners_[i].axle->tyre;
        inertia[i] = t.angular_inertia + dt * t.radius * stiff[i];
    }
    const std::array<double, 4> share = drive_share();
    const double gear_ratio = s_.gear > 0 && size_t(s_.gear) <= spec_.gears.size() ? spec_.gears[size_t(s_.gear - 1)] : s_.gear < 0 ? spec_.reverse : 0;
    const double ratio = gear_ratio * spec_.final_drive;
    const double rpm = s_.rpm();
    double engage = std::clamp((rpm - spec_.autoclutch_min_rpm) / std::max(1.0f, spec_.autoclutch_max_rpm - spec_.autoclutch_min_rpm), 0.0, 1.0);
    engage = std::min(engage, 1 - std::clamp(c.clutch, 0.0, 1.0));
    if (shift_wait_ > 0 || ratio == 0) engage = 0;
    s_.clutch = engage;
    const double t_engine = engine_torque(c.throttle, rpm);
    const double ie = std::max(0.01f, spec_.engine_inertia);
    const double t_clutch_max = spec_.clutch_max_torque * engage;
    auto wheel_free = [&](size_t i, double drive) {
        const TyreSpec& t = corners_[i].axle->tyre;
        return s_.wheels[i].omega + dt * (drive - t.radius * fx0[i]) / inertia[i];
    };
    double t_clutch = 0, engine_omega = s_.engine_omega;
    bool locked = false;
    if (engage > 0) {
        // Unknowns: the engine's spin, then the wheels'. The clutch torque c (we - ratio * sum(share * w)).
        double a[5][5] = {}, b[5] = {};
        const double k = kClutchStiffness;
        a[0][0] = ie + dt * k;
        b[0] = ie * s_.engine_omega + dt * t_engine;
        for (size_t i = 0; i < 4; ++i) {
            a[0][i + 1] = -dt * k * ratio * share[i];
            const TyreSpec& t = corners_[i].axle->tyre;
            a[i + 1][0] = -dt * ratio * share[i] * k;
            for (size_t j = 0; j < 4; ++j) a[i + 1][j + 1] = dt * ratio * share[i] * k * ratio * share[j];
            a[i + 1][i + 1] += inertia[i];
            b[i + 1] = inertia[i] * s_.wheels[i].omega - dt * t.radius * fx0[i];
        }
        solve(5, a, b);
        double spin = 0;
        for (size_t i = 0; i < 4; ++i) spin += share[i] * b[i + 1];
        t_clutch = k * (b[0] - ratio * spin);
        if (std::fabs(t_clutch) <= t_clutch_max) {
            locked = true;
            engine_omega = b[0];
            for (size_t i = 0; i < 4; ++i) omega[i] = b[i + 1];
        } else {
            t_clutch = std::copysign(t_clutch_max, t_clutch);
        }
    }
    if (!locked) {
        engine_omega = s_.engine_omega + dt * (t_engine - t_clutch) / ie;
        for (size_t i = 0; i < 4; ++i) omega[i] = wheel_free(i, ratio * share[i] * t_clutch);
    }
    // Brakes and rolling resistance: friction toward a stop, never past it.
    const double brake = std::clamp(c.brake, 0.0, 1.0), hand = std::clamp(c.handbrake, 0.0, 1.0);
    for (size_t i = 0; i < 4; ++i) {
        const TyreSpec& t = corners_[i].axle->tyre;
        double friction = spec_.brake_max_torque * brake * (i < 2 ? spec_.brake_front_share : 1 - spec_.brake_front_share) / 2;
        if (i >= 2) friction += spec_.handbrake_torque * hand / 2;
        if (ct[i].on) friction += t.radius * (t.rolling_resistance_0 + t.rolling_resistance_1 * ct[i].vx * ct[i].vx);
        const double d = dt * friction / inertia[i];
        omega[i] = std::fabs(omega[i]) <= d ? 0 : omega[i] - std::copysign(d, omega[i]);
    }
    s_.engine_omega = std::max(0.0, engine_omega);

    // The tires' forces at the new spin, and the suspension's along the body's up.
    for (size_t i = 0; i < 4; ++i) {
        WheelState& w = s_.wheels[i];
        w.omega = omega[i];
        w.turn = std::fmod(w.turn + omega[i] * dt, 2 * kPi);
        const Contact& k = ct[i];
        if (!k.on) {
            w.fx = w.fy = w.slip_ratio = w.slip_angle = w.trail = w.aligning = w.peak_x = w.peak_y = 0;
            continue;
        }
        const TyreSpec& t = corners_[i].axle->tyre;
        w.slip_ratio = (omega[i] * t.radius - k.vx) / k.denom;
        w.slip_angle = std::atan(k.vy / k.denom);
        w.peak_x = w.slip_ratio / kPeakSlipRatio;
        w.peak_y = (k.vy / k.denom) / std::tan(rad(std::max(1.0f, t.friction_limit_angle)));
        tyre_force(t, k.peak_x, k.peak_y, w.slip_ratio, k.vy / k.denom, w.fx, w.fy);
        if (corners_[i].front) {
            // The aligning moment: the lateral force at the trail behind the steering axis (docs/PHYSICS.md).
            w.trail = pneumatic_trail(t, w.deflection, w.slip_ratio, k.vy / k.denom) + corners_[i].axis.trail;
            w.aligning = -w.fy * w.trail;
        }
        V3 f = k.heading * w.fx + k.side * w.fy + up * w.load;
        const Surface& surf = ground_.surface(k.surface);
        if (surf.damping > 0) f -= k.heading * (k.vx * surf.damping * w.load / std::max(1.0, std::fabs(k.vx)));
        apply(f, k.point);
    }

    // At the steering wheel: the front tires' aligning through the steering ratio (+ right; theirs + left).
    s_.steering_torque = -(s_.wheels[0].aligning + s_.wheels[1].aligning) / std::max(1.0f, spec_.steer_ratio);

    // Aerodynamics, from each wing's own motion through the air (the wind's taken off it: docs/PHYSICS.md "Wind"): its
    // drag against it, its downforce (negative: lift) against the body's up as far as that is across it. In still air
    // neither can push a car along, whichever way up it flies; a wind faster than the car behind it can.
    for (const WingSpec& wing : spec_.wings) {
        const V3 arm = R * V3{wing.position[0], wing.position[1], wing.position[2]};
        const V3 motion = s_.velocity + cross(s_.angular_velocity, arm) - wind_;
        const double v2 = dot(motion, motion);
        if (v2 < 0.01) continue;
        const double q = 0.5 * kAirDensity * v2 * wing.chord * wing.span;
        const double cl = lut(wing.cl, wing.angle) * wing.cl_gain, cd = lut(wing.cd, wing.angle) * wing.cd_gain;
        const V3 way = motion / std::sqrt(v2);
        apply(way * (-q * cd) - (up - way * dot(up, way)) * (q * cl), s_.position + arm);
    }

    // The body against the ground and walls: rays from the center of gravity to points on a box.
    {
        const double w = spec_.inertia_box[0] / 2, l = spec_.inertia_box[2] / 2;
        const double low = std::min(corners_[0].design.y, corners_[2].design.y);
        const double high = low - spec_.front.tyre.radius + spec_.inertia_box[1];
        s_.body_touching = s_.ground_touching = s_.car_touching = false, s_.body_slide = s_.car_slide = 0;
        // (the rays' box along the world's axes: mostly nothing is in it)
        const double bottom = std::min({low, high, 0.0}), top = std::max({low, high, 0.0});
        const V3 middle = s_.position + up * ((bottom + top) / 2);
        auto half = [&](const V3& row) { return std::fabs(row.x) * w + std::fabs(row.y) * (top - bottom) / 2 + std::fabs(row.z) * l; };
        const V3 size{half(R.r[0]), half(R.r[1]), half(R.r[2])};
        const bool clear = ground_.nothing_in(middle - size, middle + size);
        if (clear) body_was_touching_ = {};
        for (int p = 0; p < 12 && !clear; ++p) {
            const bool was = body_was_touching_[size_t(p)];
            body_was_touching_[size_t(p)] = false;
            const double x = (p & 1) ? w : -w, y = (p & 2) ? high : low;
            const double z = p < 8 ? ((p & 4) ? l : -l) : 0;
            const V3 tip = s_.position + R * V3{x, y, z};
            const V3 d = tip - s_.position;
            const double len = length(d);
            const auto hit = ground_.cast(s_.position, d / len, len);
            if (!hit) continue;
            const double depth = len - hit->distance;
            const V3 vp = s_.velocity + cross(s_.angular_velocity, tip - s_.position);
            const double vn = dot(vp, hit->normal);
            const double fn = std::max(0.0, kBodyStiffness * m * depth - kBodyDamping * m * vn);
            const V3 vt = vp - hit->normal * vn;
            const double st = length(vt);
            V3 f = hit->normal * fn;
            if (st > 1e-4) f -= vt / st * std::min(kBodyFriction * fn, kBodyDamping * m * st);
            apply(f, tip);
            body_was_touching_[size_t(p)] = true;
            if (!s_.body_touching || st > s_.body_slide) s_.body_point = hit->point;
            s_.body_touching = s_.ground_touching = true, s_.body_slide = std::max(s_.body_slide, st);
            if (!was && -vn > s_.impact) {
                s_.impact = -vn, s_.impact_point = hit->point, s_.impact_by_car = false;
                const double v = length(s_.velocity);
                s_.impact_angle = v > 1e-3 ? std::acos(std::clamp(dot(s_.velocity / v, -hit->normal), -1.0, 1.0)) * 180 / 3.141592653589793 : 0;
            }
        }
    }

    // The body's motion, held at rest (kPinSpeed): the level speed and the turn about the vertical shrink implicitly,
    // the change at most what the car's weight could make.
    const bool pinned = std::hypot(s_.velocity.x, s_.velocity.z) < kPinSpeed && !(engage > 0 && c.throttle >= 0.05);
    s_.velocity += force * (dt / m);
    if (pinned) {
        const double keep = kPinTime / (kPinTime + dt), most = kGravity * dt;
        V3 cut{s_.velocity.x * (1 - keep), 0, s_.velocity.z * (1 - keep)};
        const double n = length(cut);
        if (n > most) cut = cut * (most / n);
        s_.velocity -= cut;
    }
    const M3 Rt = R.transposed();
    const M3 iw = R * inertia_ * Rt, iw_inv = R * inertia_inv_ * Rt;
    s_.angular_velocity += iw_inv * (torque - cross(s_.angular_velocity, iw * s_.angular_velocity)) * dt;
    if (pinned) s_.angular_velocity.y *= kPinTime / (kPinTime + dt);
    s_.position += s_.velocity * dt;
    s_.rotation = s_.rotation.integrated(s_.angular_velocity, dt);
    s_.time += dt;
}

M3 CarSim::inverse_inertia() const {
    const M3 R = s_.rotation.matrix();
    return R * inertia_inv_ * R.transposed();
}

void CarSim::push(const V3& impulse, const V3& at) {
    s_.velocity += impulse / spec_.mass;
    const M3 R = s_.rotation.matrix();
    s_.angular_velocity += R * (inertia_inv_ * (R.transposed() * cross(at - s_.position, impulse)));
}

void CarSim::touched(const V3& at, const V3& normal, double approach, double slide, bool hit) {
    if (!s_.body_touching || slide > s_.body_slide) s_.body_point = at;
    s_.body_touching = true, s_.body_slide = std::max(s_.body_slide, slide);
    if (!s_.car_touching || slide > s_.car_slide) s_.car_point = at;
    s_.car_touching = true, s_.car_slide = std::max(s_.car_slide, slide);
    if (!hit || approach <= s_.impact) return;
    s_.impact = approach, s_.impact_point = at, s_.impact_by_car = true;
    const double v = length(s_.velocity);
    s_.impact_angle = v > 1e-3 ? std::acos(std::clamp(std::fabs(dot(s_.velocity / v, normal)), 0.0, 1.0)) * 180 / kPi : 0;
}

std::array<float, 16> CarSim::model_matrix() const {
    const M3 R = s_.rotation.matrix();
    const V3 t = s_.position + R * V3{spec_.graphics_offset[0], spec_.graphics_offset[1], spec_.graphics_offset[2]};
    return {float(R.r[0].x), float(R.r[1].x), float(R.r[2].x), 0, float(R.r[0].y), float(R.r[1].y), float(R.r[2].y), 0,
            float(R.r[0].z), float(R.r[1].z), float(R.r[2].z), 0, float(t.x), float(t.y), float(t.z), 1};
}

} // namespace openac::sim
