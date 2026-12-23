#include "openac/sim/driver.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace openac::sim {

namespace {

constexpr double kGravity = 9.81, kPi = 3.14159265358979323846;
constexpr double kFirstBend = 1.0 / 150; // 1/m: the first bend off a start (the end of looking for clear road)
constexpr double kReturnRate = 1.6;  // 1/s: how fast it comes back to the line
constexpr double kReturnDamp = 0.95;
constexpr double kTurnTime = 0.18;   // s the car's turning is brought right in
constexpr double kCatch = 4;         // 1/s: how fast a slide is brought in
constexpr double kSpeedGain = 1.8;   // 1/s
constexpr double kAhead = 0.12;      // s: the bend it steers for, ahead of the car (the steering and tires take as long)
constexpr double kHands = 1000;      // degrees of the steering wheel a second, at most
constexpr double kLift = 1.5;        // m/s²: slowed by, running wide
constexpr double kGapLeast = 1, kGapTime = 0.12; // m, s: kept to the car ahead
constexpr double kGapStands = 1.5; // m more behind one that stands, less to none at 10 m/s: room to steer round it
constexpr double kPlayerGap = 3.2, kPlayerTime = 0.5; // and to the player, who may brake earlier than a driver would
constexpr double kGapBrakes = 0.85;  // the share of its brakes' most it counts on to slow for it (about what its plan brakes with)
constexpr double kSlows = 1;         // m/s²: from so much on another is taken to brake
constexpr double kLook = 0.25, kGoesOn = 0.5; // s between two looks at where one ahead will be; and one braking goes on so for so long
constexpr int kLooks = 16;
constexpr double kSpeedsUp = 2;      // m/s²: at most, one ahead
constexpr double kReturns = 2;       // s on: a bend it slows for by then has one off the line come back to it
constexpr double kClosing = 0.3;     // s: more room for each m/s it comes up on one faster
constexpr double kLate = 0.3;        // of what it counts on to slow by: from afar it does not slow for less
constexpr double kPastBrake = 5;     // m/s²: and for one it passes that it comes up on fast, going in behind it
constexpr double kAway = 60;         // m off the grid with the throttle down whatever the wheels spin (in the dry)
constexpr double kRevs = 400;        // rpm under the revs it holds on the grid: the throttle all the way down
constexpr double kCloses = 5;        // m/s faster than one it passes: the plan looked at for going in behind it
constexpr double kNear = 10;         // m: nearer, it is beside it or as good as
constexpr double kInside = 1.5;      // m inside the road's edge it comes back onto it
constexpr double kRejoin = 4.5;      // s before one coming is there: it does not go onto the road then (less, the longer it has waited)
constexpr double kBlocked = 3;       // s stopped behind one that stands, before it backs away to go round it ...
constexpr double kBacks = 7;         // ... with so much clear behind, m
constexpr double kPlan = 0.1;        // s between two plans
constexpr double kMostSlip = 0.96;   // of the front tires' peak force asked at most
constexpr double kGasOn = 0.1, kGasOnWet = 1.5; // s from no throttle to full in the wet, and more for each unit of grip lost
constexpr double kBrakeOff = 0.1, kBrakeOffWet = 1.0; // and from full braking to none

double rad(double d) { return d * kPi / 180; }
double angle(double a) { return std::remainder(a, 2 * kPi); }

} // namespace

Driver::Driver(const RacingLine& line, const CarLimits& limits, const Pace& pace) : line_(line), limits_(limits), pace_(pace), planner_(line, limits, pace) {
    c_.auto_shift = false;
    care_.assign(line.size(), 1.0);
}

void Driver::remember(double v, double share) {
    if (minded_ > 0 || touched_ > 0) return;
    const double before = std::clamp(3.5 * v, 50.0, 250.0), after = 15, ease = 30;
    minded_ = before;
    const long n = long(care_.size()), first = long((along_ - before) / line_.step()), last = long((along_ + after) / line_.step());
    for (long k = first; k <= last; ++k) {
        if (!line_.loop() && (k < 0 || k >= n)) continue;
        const double in = std::min(double(k - first), double(last - k)) * line_.step() / ease;
        double& c = care_[size_t(((k % n) + n) % n)];
        c = std::max(0.6, c * (1 - share * std::clamp(in, 0.0, 1.0)));
    }
}

void Driver::placed(const CarSim& car, bool start) {
    along_ = line_.find(car.state().position);
    whims_ = Whims(nature_);
    others_.clear(), planner_.clear(), planned_ = kPlan, gone_ = 0, follows_ = false, touched_ = 0;
    const CarReach r = car_reach(car.spec());
    half_ = r.side, long_ = r.front + r.back;
    count_ = 0, steer_ = 0, gas_most_ = brake_most_ = 1, front_load_ = 0, gas_was_ = brake_was_ = 0;
    doing_ = Doing::Racing, slow_ = reverse_ = stuck_ = blocked_ = 0, far_ = 0, driven_ = 0, since_shift_ = 1, starting_ = start;
}

void Driver::see(const std::vector<Other>& others) {
    // Who is followed stays so until the next plan.
    std::vector<Other> last;
    last.swap(others_);
    others_ = others;
    for (Other& o : others_) {
        const auto was = std::find_if(last.begin(), last.end(), [&](const Other& l) { return l.who == o.who; });
        o.minded = was == last.end() || was->minded;
    }
    gone_ = 0;
}

double Driver::aim() const {
    if (doing_ != Doing::Racing) return off_;
    return planner_.active() ? planner_.at(along_ + speed_).off : off_ * 0.25;
}

const Controls& Driver::step(const CarSim& car) {
    if (along_ < 0) placed(car);
    c_.shift = 0, c_.clutch = 0;
    if (count_ == 0) decide(car);
    count_ = (count_ + 1) % kEvery;
    return c_;
}

const Controls& Driver::wait(const CarSim& car, bool revs) {
    c_ = {}, c_.auto_shift = false, c_.brake = 1, c_.clutch = 1;
    if (revs) c_.throttle = std::clamp((nature_.revs * car.spec().limiter_rpm - car.state().rpm()) / kRevs, 0.0, 1.0);
    return c_;
}

int Driver::gear(const CarSim& car, double v, double busy) const {
    const CarSpec& spec = car.spec();
    const int top = int(spec.gears.size()), now = car.state().gear;
    if (now < 1) return std::min(1, top);
    const double limit = spec.limiter_rpm;
    // Up when the next gear pushes as hard, or the limiter is near; down when the one below pushes clearly harder.
    if (now < top && (limits_.rpm(v, now) > 0.97 * limit || (limits_.engine(v, now + 1) >= limits_.engine(v, now) && limits_.rpm(v, now) > 0.6 * limit)))
        return now + 1;
    // Not into a gear high in its revs while the tires are busy turning: its engine braking would take the rear round.
    if (now > 1 && limits_.rpm(v, now - 1) < (0.92 - 0.3 * std::clamp(busy, 0.0, 1.0)) * limit && limits_.engine(v, now - 1) > 1.06 * limits_.engine(v, now)) return now - 1;
    return now;
}

void Driver::decide(const CarSim& car) {
    const double dt = CarSim::kStep * kEvery;
    const CarState& s = car.state();
    const CarSpec& spec = car.spec();
    const M3 R = s.rotation.matrix();
    const V3 left = R.column(0), up = R.column(1), forward = R.column(2);
    const double vx = dot(s.velocity, forward), vy = dot(s.velocity, left), turning = dot(s.angular_velocity, up);
    const double v = length(s.velocity);

    touched_ = std::max(0.0, touched_ - dt);

    // Where it is.
    const double was = along_;
    along_ = line_.near(s.position, along_);
    off_ = line_.left_of(s.position, along_);
    if (std::fabs(off_) > 40) along_ = line_.find(s.position), off_ = line_.left_of(s.position, along_);
    double on = along_ - was;
    if (line_.loop()) on = std::remainder(on, line_.length());
    far_ += on, minded_ = std::max(0.0, minded_ - std::max(on, 0.0)), driven_ += std::max(on, 0.0);
    whims_.at(driven_);
    if (starting_ && std::fabs(line_.at(along_).bend) > kFirstBend) starting_ = false; // (into the first bend)
    if (whims_.wrong) touched_ = std::max(touched_, 2.0); // (meant to be no better the next time)
    stuck_ = far_ > 5 ? (far_ = 0, 0) : stuck_ + (up.y < 0.3 && v < 2 ? 8 : 1) * dt; // (on its side or roof: sooner)

    const LinePoint here = line_.at(along_), ahead = line_.at(along_ + v * kAhead);
    // The way the car goes (standing, the way it faces) against the line's.
    const bool moving = v > 3;
    const V3 way = moving ? s.velocity : forward;
    const double off_way = angle(std::atan2(way.x, way.z) - std::atan2(here.forward.x, here.forward.z)); // + to the left
    const double facing = angle(std::atan2(forward.x, forward.z) - std::atan2(here.forward.x, here.forward.z));
    const double wide = std::max(off_ > 0 ? here.left : here.right, 3.0);

    // What it does: races; comes back after leaving the road or turning round; backs out of what it is stuck against.
    const bool lost = std::fabs(facing) > rad(70) || std::fabs(off_) > wide + 3;
    if (doing_ == Doing::Racing && lost) doing_ = Doing::Returning, remember(std::max(v, 20.0), 0.08);
    else if (doing_ == Doing::Returning && std::fabs(facing) < rad(25) && std::fabs(off_) < std::max(1.5, wide - 1)) doing_ = Doing::Racing;
    slow_ = v < 1 && c_.throttle > 0.2 && doing_ != Doing::Reversing ? slow_ + dt : 0;
    if (slow_ > 2.5) doing_ = Doing::Reversing, reverse_ = 2.5, slow_ = 0;
    if (doing_ == Doing::Reversing && (reverse_ -= dt) <= 0 && v < 1.5) doing_ = Doing::Returning;

    const double lock = rad(spec.steer_lock / std::max(1.0f, spec.steer_ratio));
    // Among others: the way past or behind them, made anew a few times a second.
    speed_ = std::max(vx, 0.0), planned_ += dt;
    for (Other& o : others_) o.along = line_.wrap(o.along + o.speed * dt), o.speed = std::max(o.speed - o.slows * dt, std::min(o.speed, 0.0));
    if (doing_ != Doing::Racing) planner_.clear(), planned_ = kPlan;
    else if (planned_ >= kPlan) {
        planned_ = 0;
        const double slope = moving ? std::tan(std::clamp(off_way, -1.0, 1.0)) : 0.0;
        planner_.make({along_, off_, slope, speed_, long_, half_, whims_.off, nature_.sets_up, nature_.turns_in, nature_.drifts, starting_ ? nature_.seeks : 0.0,
                       starting_ ? 0.0 : nature_.defends}, others_, care_);
    }
    const bool planned = doing_ == Doing::Racing && planner_.active();
    const Planner::At now = planned ? planner_.at(along_) : Planner::At{}, soon = planned ? planner_.at(along_ + v * kAhead) : Planner::At{};
    const double there = std::clamp(whims_.off, std::min(0.0, half_ + 0.2 - here.right), std::max(0.0, here.left - half_ - 0.2)); // without one: near the line
    const double astray = off_ - (planned ? now.off : there); // m left of where it means to be

    double want_steer = 0, want_speed = line_.value(pace_.speed, along_ + v * 0.05), push = line_.value(pace_.push, along_ + v * 0.05);
    const double cares = care(along_ + v * 0.05);
    want_speed *= cares, push *= cares * cares;
    if (planned) want_speed = planner_.at(along_ + v * 0.05).speed, push = planner_.at(along_ + v * 0.05).push;
    want_speed *= whims_.speed;
    double over = 0; // how much more the turn asks of the front tires than they have, running wide
    double slide = 0, spins = 0, locks = 0; // the rear tires' slide, the worst wheelspin and locking, 1 at the peak of grip
    for (size_t i = 0; i < 4; ++i) {
        const WheelState& w = s.wheels[i];
        if (i >= 2) slide = std::max(slide, std::fabs(w.peak_y));
    }
    // By axle, each wheel as much as it carries: a light one spinning or locked gives little away.
    for (size_t a = 0; a < 4; a += 2) {
        const WheelState &l = s.wheels[a], &r = s.wheels[a + 1];
        const double load = l.load + r.load;
        if (load < 200) continue;
        const double slips = (std::clamp(l.peak_x, -3.0, 3.0) * l.load + std::clamp(r.peak_x, -3.0, 3.0) * r.load) / load;
        spins = std::max(spins, slips), locks = std::max(locks, -slips);
    }
    const double front_to = spec.wheelbase * (1 - spec.cg_front), rear_to = spec.wheelbase * spec.cg_front;

    if (doing_ == Doing::Racing) {
        // Wide of the line or sliding, at speed (not on the way to the line from its grid place): minded the next time.
        if (driven_ > 150 && v > 8 && !planned && (std::fabs(off_) > 2 || slide > 1.8)) remember(v, 0.04);
        // The turn that brings it back to the line and along it: a damped spring across the line, over the line's own bend.
        const double rate = std::min(kReturnRate, v / 6 + 0.2), u = std::max(v, 4.0);
        const double off = std::clamp(astray, -3.0, 3.0);
        double bend = (planned ? soon.bend : ahead.bend) - (rate * rate * off + 2 * kReturnDamp * rate * u * std::sin(std::clamp(off_way - std::atan(now.slope), -1.2, 1.2))) / (u * u);
        // The front tires' force for that turn, with the bank's pull and what brings the car's own turning to it; the slip
        // that gives it, from the way the front wheels move. In a slide that is opposite lock.
        const double across = spec.mass * (u * u * bend + kGravity * std::sin(here.bank));
        const double inertia = spec.mass / 12 * (spec.inertia_box[0] * spec.inertia_box[0] + spec.inertia_box[2] * spec.inertia_box[2]);
        const double settle = std::min(1.0, v / 8) / kTurnTime;
        double force = (across * rear_to + inertia * (v * bend - turning) * settle) / spec.wheelbase;
        // The rear tires at their peak or past it give no more: the front ones then hold the car's turning to what the two
        // axles' forces bend its way by, less the more the rear is out, and so let it straighten.
        if (const double give = std::clamp((slide - 0.85) / 0.4, 0.0, 1.0); give > 0 && v > 5) {
            const double rear = s.wheels[2].fy + s.wheels[3].fy, front = s.wheels[0].fy + s.wheels[1].fy;
            const double out = std::atan2(vy - rear_to * turning, std::max(vx, 3.0)), peak = rad(std::max(1.0f, spec.rear.tyre.friction_limit_angle));
            const double past = out - std::clamp(out, -0.8 * peak, 0.8 * peak);
            const double turn = (rear + front) / (spec.mass * v) + kCatch * past;
            force += ((rear * rear_to + inertia * (turn - turning) * settle) / front_to - force) * give;
        }
        const TyreSpec& t = spec.front.tyre;
        double most = 0;
        const double load = s.wheels[0].load + s.wheels[1].load;
        front_load_ = front_load_ <= 0 ? load : front_load_ + (load - front_load_) * std::min(1.0, dt / 0.04);
        most = 2 * t.dy_ref * t.fz0 * std::pow(std::max(front_load_ / 2, 50.0) / std::max(1.0f, t.fz0), double(t.ls_expy)) * here.grip;
        if (pace_.grip < 1) most *= car.grip_left(0) + (car.grip_left(0, true) - car.grip_left(0)) * here.kerb; // (as wet as the road is now)
        const double share = std::clamp(force / std::max(most, 1.0), -kMostSlip, kMostSlip);
        if (astray * bend < 0) over = std::clamp(std::fabs(force) / std::max(most, 1.0) - kMostSlip, 0.0, 0.5) * 2 * std::clamp((std::fabs(astray) - 0.3) / 0.7, 0.0, 1.0);
        const double slip = std::copysign(1 - std::cbrt(1 - std::fabs(share)), share); // of the peak's (tyre_force)
        const double moves = std::atan2(vy + front_to * turning, std::max(vx, 3.0));
        want_steer = moves * std::min(1.0, v / 3) + std::atan(slip * kPeakSlip * std::tan(rad(std::max(1.0f, t.friction_limit_angle))));
        if (v < 6) { // slow: the wheels' own geometry
            const double k = std::clamp((v - 2) / 4, 0.0, 1.0);
            want_steer = want_steer * k + std::atan(bend * spec.wheelbase) * (1 - k);
        }
        // Off the line it goes slower than the line's pace: the bend it has to make is tighter.
        want_speed *= 1 - 0.04 * std::clamp(std::fabs(astray) - 0.7, 0.0, 4.0);
    } else {
        // Beside the road it waits for those coming: slowing, and keeping its distance from the road as it does.
        const double beyond = std::fabs(off_) - wide;
        bool comes = false;
        if (doing_ == Doing::Returning && beyond > -1 && beyond < 6)
            for (const Other& o : others_) {
                double to = along_ - o.along;
                if (line_.loop()) to = std::remainder(to, line_.length());
                comes |= to > -long_ && to < 12 + std::max(kRejoin - 0.15 * waited_, 2.0) * o.speed && o.speed > 5 && std::fabs(o.off) < wide + 1;
            }
        // Back to the road: toward a place ahead just inside its edge on the side it is on, slowly; racing again there, it
        // goes on across as the plan lets it, not slowly across the others' way.
        const LinePoint to = line_.at(along_ + std::clamp(std::fabs(off_) * 1.2, 10.0, 40.0));
        const double edge = comes ? off_ : (off_ > 0 ? 1 : -1) * std::max(std::max(off_ > 0 ? to.left : to.right, 3.0) - kInside, 0.0);
        const V3 d = to.position + to.to_left() * edge - s.position;
        const double x = dot(d, left), z = dot(d, forward);
        const double aim = std::atan2(x, z);
        want_steer = std::clamp(aim, -lock, lock);
        want_speed = std::min(want_speed, std::fabs(aim) > rad(40) ? 5.0 : 12.0), push = 0;
        if (doing_ == Doing::Reversing) want_steer = -want_steer;
        if (beyond > -1 && beyond < 4) want_speed = std::min(want_speed, 5.0); // (slow enough to stop before it)
        waited_ = comes ? waited_ + dt : 0;
        if (comes) want_speed = 0, stuck_ = std::min(stuck_, 10.0);
    }
    // Behind another car: no faster than lets it slow to that one's speed before it is too close (less hard in the wet).
    const double gap_brake = kGapBrakes * pace_.strength * pace_.wet() * limits_.brake(v, kGravity), past_brake = kPastBrake * pace_.wet();
    bool waits = false, stands = false; // (behind one that stands)
    // What they leave it, m/s²: apart from the pace's own (`push` is for its speed, often far above the one behind another:
    // a bend's braking taken from there has it lift down every straight).
    const double free_speed = want_speed;
    double behind = std::numeric_limits<double>::infinity();
    follows_ = false;
    for (const Other& o : others_) {
        double to = o.along - along_;
        if (line_.loop()) to = std::remainder(to, line_.length());
        if (to <= 0) continue;
        bool ahead = false; // one it passes that the plan takes it in behind
        // Into a bend one aside of the line comes back to it: it is taken to be there as well, where the two would meet.
        const bool returns = o.pace && line_.value(o.pace->speed, o.along + kReturns * std::max(o.speed, 0.0)) < 0.9 * o.speed;
        const auto clear_of = [&](double then) { return std::min({std::fabs(then - o.off), std::fabs(then - o.aim), returns ? std::fabs(then) : 1e9}); };
        const double gap = to - (long_ + o.length) / 2, aside = std::fabs(off_ - o.off) - half_ - o.half, vy_line = v * std::sin(off_way);
        if (planned && !o.minded) {
            // One it passes: only when it would be into it before it is beside it, going across as it goes; or, coming up
            // on it fast, as the plan takes it (back to the line for a bend, where the road narrows).
            const double parts = (off_ > o.off ? 1 : -1) * vy_line, meets = gap / std::max(vx - o.speed, 0.1);
            if (gap < 0.3) continue;
            if (aside > 0.15 || aside + parts * meets > 0.15) {
                const double meets_at = gap + o.speed * meets, then = planner_.at(along_ + std::min(meets_at, 120.0)).off;
                if (o.person || gap < kNear || vx < o.speed + kCloses || clear_of(then) >= half_ + o.half + 0.2) continue;
                ahead = true;
            }
        } else if (gap < -1) continue;
        else if (aside > 0.3) { // beside its way, and there still when it would reach it
            const double reach = vx * std::max(gap, 0.0) / std::max(vx - o.speed, 1.0), then = planned ? planner_.at(along_ + std::min(reach, 120.0)).off : 0;
            if (clear_of(then) > half_ + o.half + 0.2) continue;
        }
        if (!planned && doing_ == Doing::Racing && (o.off < std::min(off_, 0.0) - half_ - o.half - 0.3 || o.off > std::max(off_, 0.0) + half_ + o.half + 0.3)) continue;
        const double u = std::max(o.speed, 0.0), kept = kGapLeast + kGapStands * std::clamp(1 - u / 10, 0.0, 1.0);
        const double least = planned && !o.minded ? 0.3 : !o.person ? kept : o.speed < 3 ? 6.5 : kPlayerGap, time = planned && !o.minded ? 0.0 : o.person ? kPlayerTime : kGapTime;
        double room = gap - least - time * std::max(vx, 0.0);
        if (!planned || o.minded) // Those between the two need their room as well: it sees a queue form before the one ahead has to brake for it.
            for (const Other& b : others_) {
                double there = b.along - along_;
                if (line_.loop()) there = std::remainder(there, line_.length());
                if (there > 0 && there < to - 1 && (!planned || b.minded) && std::fabs(b.off - o.off) < b.half + o.half) room -= b.length + kept + kGapTime * u;
            }
        // Where that one will be over the next seconds: at its pace, braking for its bends and for those in its way. What the
        // car may speed up by at most, to be behind it all the while (below 0: it has to slow by so much).
        const double by = ahead ? past_brake : gap_brake, hardest = limits_.brake(v, kGravity) * pace_.wet();
        double may = std::numeric_limits<double>::infinity(), goes = u, on = 0;
        // Braking, and slower already than its pace has it here (turning in from off the line): as much slower in the bend.
        const double share = !o.pace ? 1 : o.share * (o.slows > kSlows ? std::clamp(u / std::max(line_.value(o.pace->speed, o.along) * o.share, 1.0), 0.7, 1.0) : 1.0);
        for (int i = 1; i <= kLooks; ++i) {
            double next = goes + kSpeedsUp * kLook;
            if (o.pace) next = std::min(next, std::max(line_.value(o.pace->speed, o.along + on + goes * kLook) * share, 0.0));
            else next = u;
            for (const Other& c : others_) { // what it comes up on
                double there = c.along - o.along;
                if (line_.loop()) there = std::remainder(there, line_.length());
                if (&c == &o || there <= 0 || std::min(std::fabs(c.off - o.off), std::fabs(c.off - o.aim)) > c.half + o.half + 0.3) continue;
                const double free = there + std::max(c.speed, 0.0) * i * kLook - on - (c.length + o.length) / 2 - kept;
                next = std::min(next, std::max(c.speed, 0.0) + std::sqrt(2 * hardest * std::max(free, 0.0)));
            }
            // Braking now, it goes on a while; a person, nobody knows how far.
            if (o.slows > kSlows && (o.person || !o.pace || i * kLook <= kGoesOn)) next = std::min(next, goes - o.slows * kLook);
            next = std::max({next, goes - std::max(hardest, o.slows) * kLook, 0.0});
            on += (goes + next) / 2 * kLook, goes = next;
            // Nearer than it keeps, it falls back over a second, and only contact is kept from sooner.
            const double t = i * kLook, keeps = t < 1 ? std::min(least, 0.5) : least + time * goes + kClosing * std::max(vx - goes, 0.0) + (gap - room - least - time * std::max(vx, 0.0));
            const double reaches = gap + on - keeps;
            const double lets = vx * t > 2 * reaches && reaches > 0 ? -vx * vx / (2 * reaches) : 2 * (reaches - vx * t) / (t * t);
            // What is some way off, or some time, has it neither lift a little early nor hold back: it brakes when it has to.
            const double late = kLate * by * std::clamp(std::max(t - 0.5, (gap / std::max(vx, 1.0) - 0.3) / 0.7), 0.0, 1.0);
            if (late <= 0 || lets <= -late) may = std::min(may, lets);
        }
        // One it meant to pass, and has to go in behind after all: as if that one could stop gaining road at once.
        if (ahead) {
            const double slow = std::max(u - 0.5 * o.slows, 0.0), all = std::max(room, 0.5), lets = std::sqrt(slow * slow + 2 * by * std::max(room, 0.0));
            if (lets < vx + 1) may = std::min(may, kSpeedGain * (lets - vx) - (vx > slow ? std::min((vx * vx - slow * slow) / (2 * all), 9.0) : 0.0));
        }
        behind = std::min(behind, may);
        const double most = std::max(0.0, std::min(vx + may / kSpeedGain, u + std::sqrt(2 * by * std::max(room, 0.0))));
        if (most >= want_speed) continue;
        want_speed = most;
        if (!ahead) follows_ = true, waits = most < 2, stands |= waits && std::fabs(o.speed) < 0.5; // (else not held up by it: others are not to take it to be slow)
    }
    if (waits) stuck_ = std::min(stuck_, 10.0);
    // Stopped behind one that stands, too near to go round it: back from it, with room behind.
    blocked_ = stands && v < 0.5 && doing_ == Doing::Racing ? blocked_ + dt : 0;
    if (blocked_ > kBlocked && std::none_of(others_.begin(), others_.end(), [&](const Other& o) {
            double back = along_ - o.along;
            if (line_.loop()) back = std::remainder(back, line_.length());
            return back > 0 && back < long_ + kBacks && std::fabs(o.off - off_) < half_ + o.half + 0.3;
        }))
        doing_ = Doing::Reversing, reverse_ = 2.5, blocked_ = 0;
    const double hands = rad(kHands / std::max(1.0f, spec.steer_ratio)) * dt;
    steer_ = std::clamp(std::clamp(want_steer, -lock, lock), steer_ - hands, steer_ + hands);
    c_.steer = lock > 0 ? -steer_ / lock : 0;

    // The pedals: the push the pace has here, and what brings the speed to it.
    since_shift_ += dt;
    if (doing_ == Doing::Reversing) {
        c_.brake = 0, c_.throttle = 0;
        if (reverse_ <= 0 || (s.gear >= 0 && v > 1)) c_.brake = 0.6;
        else if (s.gear != -1) {
            if (since_shift_ > 0.15) c_.shift = -1, since_shift_ = 0;
        } else c_.throttle = v < 4 ? 0.5 : 0;
        return;
    }
    double wants = std::min(push + kSpeedGain * (free_speed - vx), behind);
    // Running wide with the front tires at their most: only less speed tightens the turn.
    if (wants > -kLift) wants += (-kLift - wants) * std::min(1.0, 3 * over);
    const double needs = wants + limits_.drag(v) + limits_.rolling(v) + kGravity * here.slope; // from the engine or the brakes
    const double full = std::max(limits_.engine(v, std::max(s.gear, 1)), 0.5), coasts = limits_.coast(v, s.gear);
    double gas = std::clamp((needs + coasts) / (full + coasts), 0.0, 1.0);
    double brake = needs < -coasts ? std::clamp((-needs - coasts) / std::max(limits_.full_brake(), 0.5), 0.0, 1.0) : 0.0;
    if (vx < 2 && want_speed > 3) brake = 0;
    // In the wet the throttle goes on gently, more so the less grip there is, and the brake comes off as gently into the
    // turn (from 1 m/s up: not pulling away), before what wheelspin, locking and a slide leave of either.
    if (const double loss = 1 - pace_.grip; loss > 0 && v > 1) {
        gas = std::min(gas, gas_was_ + dt / (kGasOn + kGasOnWet * loss));
        if (const double held = brake_was_ - dt / (kBrakeOff + kBrakeOffWet * loss); held > brake) brake = held, gas = 0;
    }
    // Feet: off the throttle as the driven wheels spin or the rear slides, off the brake as a wheel locks, then on again.
    gas_most_ = std::clamp(gas_most_ + (spins > 0.95 ? -8 * std::min(spins - 0.95, 1.0) - 1 : 2.5) * dt, 0.08, 1.0);
    if (spins > 0.95) gas_most_ = std::min(gas_most_, gas + 0.02);
    brake_most_ = std::clamp(brake_most_ + (locks > 0.95 ? -10 * std::min(locks - 0.95, 1.0) - 1 : 6) * dt, 0.1, 1.0);
    if (locks > 0.95) brake_most_ = std::min(brake_most_, brake + 0.02);
    if (starting_ && driven_ < kAway && doing_ == Doing::Racing && pace_.grip >= 1 && want_speed > vx + 1) gas = gas_most_ = 1;
    gas = std::min(gas, gas_most_), brake = std::min(brake, brake_most_);
    if (v > 6 && slide > 0.8) {
        // The rear near its limit or past it: toward the throttle that neither drives nor holds the wheels, off the brake.
        const double even = coasts / (full + coasts), give = std::clamp((slide - 0.8) / 0.7, 0.0, 1.0);
        gas += (even - gas) * give, brake *= 1 - 0.85 * give;
    }
    if (waits && v < 1) gas = 0, brake = std::max(brake, 0.5);
    // Gone round: stop.
    if (v > 3 && std::fabs(std::atan2(vy, vx)) > rad(45)) gas = 0, brake = 1;
    // A shift down in a car without a blip of its own: the engine brought up to the gear's revs while out of gear.
    if (spec.shift.blip_level <= 0 && since_shift_ < s.shift_time + 0.04 && shifted_ < 0 && s.gear > 0 && s.rpm() < limits_.rpm(v, s.gear)) gas = std::max(gas, 0.7);
    c_.throttle = gas, c_.brake = brake, gas_was_ = gas, brake_was_ = brake;
    const double busy = std::fabs(ahead.bend) * v * v / std::max(limits_.across(v, kGravity), 1.0);
    if (const int g = gear(car, std::max(vx, 0.0), busy); g != s.gear && since_shift_ > (s.gear < 1 ? 0.15 : std::max(0.3, s.shift_time + 0.05))) c_.shift = shifted_ = g > s.gear ? 1 : -1, since_shift_ = 0;
}

} // namespace openac::sim
