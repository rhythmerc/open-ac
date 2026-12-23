#include "openac/sim/pace.h"

#include "openac/sim/car_sim.h"

#include "openac/formats/ac/ac_text.h"

#include <algorithm>
#include <cmath>

namespace openac::sim {

namespace {

constexpr double kGravity = 9.81, kAirDensity = 1.22, kPi = 3.14159265358979323846; // (car_sim.cpp's)

constexpr double kLeastPress = 3.5; // m/s²: what must still press the car down over a crest

double lut(const Lut& l, double x) { return ac::lut_at(l, float(x)); }

double peak(const TyreSpec& t, float d, float exponent, double load) {
    return load <= 0 ? 0 : d * t.fz0 * std::pow(load / std::max(1.0f, t.fz0), double(exponent));
}
// What a wheel's camber and the speed its tread slides at at its peak leave of its grip: a camber that leans the way the
// tire pushes adds (the outside wheel of a turn), one that leans the other takes (car_sim.cpp tyre_at).
double camber_factor(const AxleSpec& a, double helps) {
    const double c = std::fabs(a.static_camber * kPi / 180);
    return std::max(0.1, 1 + helps * c * a.tyre.dcamber0 + c * c * a.tyre.dcamber1);
}
double sliding_factor(const AxleSpec& a, double v) {
    return 1 / (1 + a.tyre.speed_sensitivity * v * kPeakSlip * std::tan(std::max(1.0f, a.tyre.friction_limit_angle) * kPi / 180));
}

} // namespace

CarLimits::CarLimits(const CarSpec& spec) : spec_(spec) {
    const double m = spec.mass, wb = std::max(0.5f, spec.wheelbase), to_front = wb * (1 - spec.cg_front), to_rear = wb * spec.cg_front;
    double height = 0; // of the center of gravity over the ground
    for (const AxleSpec* a : {&spec.front, &spec.rear}) height += 0.5 * (a->tyre.radius - a->basey);
    // The air at 1 m/s: the drag, and the lift on each axle (the drag's height over the ground shifts load too).
    const double q = 0.5 * kAirDensity;
    double lift_front = 0, lift_rear = 0;
    for (const WingSpec& w : spec.wings) {
        const double area = w.chord * w.span, lift = -q * area * lut(w.cl, w.angle) * w.cl_gain, drag = q * area * lut(w.cd, w.angle) * w.cd_gain;
        drag_ += drag;
        lift_front += lift * (to_rear + w.position[2]) / wb + drag * (height + w.position[1]) / wb;
        lift_rear += lift * (to_front - w.position[2]) / wb - drag * (height + w.position[1]) / wb;
    }
    const auto roll = [](const AxleSpec& a) { return (a.spring_rate + 2.0 * a.arb) * a.track * a.track; };
    const double roll_front = roll(spec.front) / std::max(1.0, roll(spec.front) + roll(spec.rear));
    const double drive_front = spec.drive == CarSpec::Drive::Fwd ? 1 : spec.drive == CarSpec::Drive::Rwd ? 0 : std::clamp(double(spec.awd_front_share), 0.0, 1.0);
    // (straight ahead each wheel's thrust leans its way: a little against, a little for)
    const double straight_f = camber_factor(spec.front, 0), straight_r = camber_factor(spec.rear, 0);
    // (each of an axle's two wheels its share of MAX_TORQUE: car_sim.cpp)
    full_brake_ = 2 * spec.brake_max_torque * (spec.brake_front_share / spec.front.tyre.radius + (1 - spec.brake_front_share) / spec.rear.tyre.radius) / m;
    for (int i = 0; i < kSpeeds; ++i)
        for (int j = 0; j < kPresses; ++j) {
            const double v = i * kSpeedStep, press = (j + 1) * kPressStep;
            const double slides_f = sliding_factor(spec.front, v), slides_r = sliding_factor(spec.rear, v);
            const double camber_f = straight_f * slides_f, camber_r = straight_r * slides_r;
            const double front = std::max(0.0, m * press * spec.cg_front - lift_front * v * v);
            const double rear = std::max(0.0, m * press * (1 - spec.cg_front) - lift_rear * v * v);
            // Across: the load moves to the outside wheels with the turn itself, so it is found by going round.
            double a = press;
            for (int k = 0; k < 12; ++k) {
                const auto axle = [&](const AxleSpec& ax, double load, double share, double slides) {
                    const double over = std::min(m * a * height * share / std::max(0.5f, ax.track), load / 2);
                    const double lean = ax.static_camber < 0 ? 1 : -1; // (its top leaning in: the outside wheel's helps)
                    return (peak(ax.tyre, ax.tyre.dy_ref, ax.tyre.ls_expy, load / 2 + over) * camber_factor(ax, lean) +
                            peak(ax.tyre, ax.tyre.dy_ref, ax.tyre.ls_expy, load / 2 - over) * camber_factor(ax, -lean)) * slides;
                };
                const double f = axle(spec.front, front, roll_front, slides_f) / (m * spec.cg_front);
                const double r = axle(spec.rear, rear, 1 - roll_front, slides_r) / (m * (1 - spec.cg_front));
                a = 0.5 * (a + std::min(f, r));
            }
            across_[size_t(i)][size_t(j)] = a;
            // Braking: each axle has its share of the brakes' force; the load moves forward.
            double b = press;
            const double fs = spec.brake_front_share / spec.front.tyre.radius, rs = (1 - spec.brake_front_share) / spec.rear.tyre.radius;
            for (int k = 0; k < 12; ++k) {
                const double over = m * b * height / wb;
                const double pf = 2 * peak(spec.front.tyre, spec.front.tyre.dx_ref, spec.front.tyre.ls_expx, (front + over) / 2) * camber_f;
                const double pr = 2 * peak(spec.rear.tyre, spec.rear.tyre.dx_ref, spec.rear.tyre.ls_expx, std::max(0.0, rear - over) / 2) * camber_r;
                double most = full_brake_ * m;
                if (fs > 0) most = std::min(most, pf * (fs + rs) / fs);
                if (rs > 0) most = std::min(most, pr * (fs + rs) / rs);
                b = 0.5 * (b + most / m);
            }
            brake_[size_t(i)][size_t(j)] = b;
            // Driving: the same the other way, over the driven axles.
            double d = press / 2;
            for (int k = 0; k < 12; ++k) {
                const double over = m * d * height / wb;
                const double pf = 2 * peak(spec.front.tyre, spec.front.tyre.dx_ref, spec.front.tyre.ls_expx, std::max(0.0, front - over) / 2) * camber_f;
                const double pr = 2 * peak(spec.rear.tyre, spec.rear.tyre.dx_ref, spec.rear.tyre.ls_expx, (rear + over) / 2) * camber_r;
                double most = 1e9;
                if (drive_front > 0) most = std::min(most, pf / drive_front);
                if (drive_front < 1) most = std::min(most, pr / (1 - drive_front));
                d = 0.5 * (d + most / m);
            }
            drive_[size_t(i)][size_t(j)] = d;
        }
    drag_ /= m;
    ratio_radius_ = std::max(0.05, drive_front * spec.front.tyre.radius + (1 - drive_front) * spec.rear.tyre.radius);
    for (top_ = 5; top_ < 125 && engine(top_) > drag(top_) + rolling(top_); top_ += 0.5) {}
    for (int i = 0; i < kSpeeds; ++i) pulls_[size_t(i)] = engine(i * kSpeedStep);
}

double CarLimits::look(const Table& t, double v, double press) {
    const double x = std::clamp(v / kSpeedStep, 0.0, kSpeeds - 1.001), y = std::clamp(press / kPressStep - 1, 0.0, kPresses - 1.001);
    const size_t i = size_t(x), j = size_t(y);
    const double s = x - double(i), u = y - double(j);
    const double a = (t[i][j] * (1 - u) + t[i][j + 1] * u) * (1 - s) + (t[i + 1][j] * (1 - u) + t[i + 1][j + 1] * u) * s;
    return press < kPressStep ? a * std::max(press, 0.0) / kPressStep : a; // (nothing where nothing presses it down)
}

double CarLimits::across(double v, double press) const { return look(across_, v, press); }
double CarLimits::brake(double v, double press) const { return look(brake_, v, press); }
double CarLimits::drive(double v, double press) const { return look(drive_, v, press); }
double CarLimits::drag(double v) const { return drag_ * v * v; }

double CarLimits::rolling(double v) const {
    const double weight = spec_.mass * kGravity / 2, front = weight * spec_.cg_front, rear = weight - front;
    return 2 * (rolling_resistance(spec_.front.tyre, front, v) + rolling_resistance(spec_.rear.tyre, rear, v)) / spec_.mass;
}

double CarLimits::rpm(double v, int gear) const {
    if (gear < 1 || size_t(gear) > spec_.gears.size()) return 0;
    return v / ratio_radius_ * spec_.gears[size_t(gear - 1)] * spec_.final_drive * 60 / (2 * kPi);
}

double CarLimits::engine(double v, int gear) const {
    if (gear < 1 || size_t(gear) > spec_.gears.size()) return 0;
    double n = rpm(v, gear);
    if (n >= spec_.limiter_rpm) return 0;
    if (gear == 1) n = std::max(n, double(spec_.autoclutch_max_rpm)); // (the clutch slipping)
    double boost = 0;
    for (const TurboSpec& t : spec_.turbos) {
        double b = t.max_boost * std::min(1.0, std::pow(n / std::max(1.0f, t.reference_rpm), double(t.gamma)));
        if (t.wastegate > 0) b = std::min(b, double(t.wastegate));
        boost += b;
    }
    const double torque = std::min(lut(spec_.torque, n) * (1 + boost), double(spec_.clutch_max_torque));
    return torque * spec_.gears[size_t(gear - 1)] * spec_.final_drive / ratio_radius_ / spec_.mass;
}

double CarLimits::engine(double v) const {
    double most = 0;
    for (int g = 1; g <= int(spec_.gears.size()); ++g) most = std::max(most, engine(v, g));
    return most;
}

double CarLimits::pulls(double v) const {
    const double x = std::clamp(v / kSpeedStep, 0.0, kSpeeds - 1.001);
    return pulls_[size_t(x)] + (pulls_[size_t(x) + 1] - pulls_[size_t(x)]) * (x - std::floor(x));
}

double CarLimits::coast(double v, int gear) const {
    if (gear < 1 || size_t(gear) > spec_.gears.size()) return 0;
    const double torque = spec_.coast_torque * std::max(0.0, (rpm(v, gear) - spec_.idle_rpm) / std::max(1.0, double(spec_.coast_rpm - spec_.idle_rpm)));
    return torque * spec_.gears[size_t(gear - 1)] * spec_.final_drive / ratio_radius_ / spec_.mass;
}

double wet_step(double grip) {
    return grip >= 1 ? 1.0 : std::max(kWetStep, std::floor(grip / kWetStep + 1e-6) * kWetStep);
}

Pace make_pace(const CarLimits& car, const RacingLine& line, const PaceOptions& opt) {
    const long n = long(line.size());
    const double ds = line.step();
    const double corners = opt.corners * opt.strength, brakes = opt.brakes * opt.strength;
    Pace out;
    out.strength = opt.strength, out.grip = std::min(opt.grip, 1.0), out.kerb = std::min(opt.kerb, 1.0);
    const double top = std::min(car.top_speed(), std::max(opt.most, 2.0));
    out.speed.assign(size_t(n), top), out.push.assign(size_t(n), 0);
    // What the road asks at a speed: how hard the car is pressed on it, and what its tires must hold across.
    struct Asked {
        double press, across;
    };
    auto asked = [](const LinePoint& p, double v) {
        const double turn = v * v * p.bend; // + toward the left; the bank's left side up leans the car to the right
        const double c = std::cos(p.bank), s = std::sin(p.bank);
        return Asked{kGravity * c / std::sqrt(1 + p.slope * p.slope) - v * v * p.crest - turn * s, std::fabs(turn * c + kGravity * s)};
    };
    // The share of the tires left for braking or driving beside what the turn takes.
    auto left = [&](const LinePoint& p, double v, const Asked& a) {
        const double most = car.across(v, a.press) * out.on(p) * corners;
        const double used = most > 0 ? std::min(a.across / most, 1.0) : 1.0;
        return std::sqrt(1 - used * used);
    };
    for (long i = 0; i < n; ++i) {
        const LinePoint& p = line.point(size_t(i));
        auto holds = [&](double v) {
            const Asked a = asked(p, v);
            return a.press > kLeastPress && a.across <= car.across(v, a.press) * out.on(p) * corners;
        };
        // The slowest speed that does not hold, found going up: with downforce a faster one may hold again, out of reach.
        double lo = 2, hi = 2;
        while (hi < top && holds(hi)) lo = hi, hi += 2;
        if (hi < top)
            for (int k = 0; k < 12; ++k) {
                const double mid = 0.5 * (lo + hi);
                (holds(mid) ? lo : hi) = mid;
            }
        else lo = top;
        out.speed[size_t(i)] = lo;
    }
    const int rounds = line.loop() ? 2 : 1;
    auto at = [&](long i) { return size_t(((i % n) + n) % n); };
    // Back round the lap: no faster than the brakes can undo by the next point.
    for (long k = rounds * n - 1; k > 0; --k) {
        const size_t i = at(k - 1), j = at(k);
        const LinePoint& p = line.point(i);
        const double v = out.speed[j];
        const Asked a = asked(p, v);
        const double slows = car.brake(v, a.press) * out.on(p) * brakes * left(p, v, a) + car.drag(v) + kGravity * p.slope;
        out.speed[i] = std::min(out.speed[i], std::sqrt(std::max(v * v + 2 * std::max(slows, 0.2) * ds, 0.0)));
    }
    // And forward: no faster than the engine and the driven tires get there.
    for (long k = 1; k < rounds * n; ++k) {
        const size_t i = at(k), j = at(k - 1);
        const LinePoint& p = line.point(j);
        const double v = out.speed[j];
        const Asked a = asked(p, v);
        const double pushes = std::min(car.engine(v), car.drive(v, a.press) * out.on(p) * brakes * left(p, v, a)) - car.drag(v) - car.rolling(v) - kGravity * p.slope;
        out.speed[i] = std::min(out.speed[i], std::sqrt(std::max(v * v + 2 * pushes * ds, 4.0)));
    }
    for (long i = 0; i < n; ++i) {
        const long next = line.loop() ? i + 1 : std::min(i + 1, n - 1);
        const double v0 = out.speed[size_t(i)], v1 = out.speed[at(next)];
        out.push[size_t(i)] = (v1 * v1 - v0 * v0) / (2 * ds);
        if (next != i) out.lap += 2 * ds / std::max(v0 + v1, 0.5);
    }
    return out;
}

} // namespace openac::sim
