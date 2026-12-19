#include "openac/sim/passing.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace openac::sim {

namespace {

constexpr double kGravity = 9.81;
constexpr double kEdge = 0.3;        // m of road left beside the car
constexpr double kBeside = 0.6;      // m between two side by side
constexpr double kClear = 1.2;       // m ahead and behind, before one may move across
constexpr double kWorth = 4;         // m further on, for a pass to be begun
constexpr double kAnother = 6;       // and for the other side than the one it is on
// The shares of the grip used: the pace's own (PaceOptions), and on a way past another more, as one who means to pass does.
constexpr double kCorners = 0.94, kBrakes = 0.88, kPassCorners = 0.97, kPassBrakes = 0.96;
constexpr double kPull = 12;         // m behind another: from there a way past it may leave its way at once
constexpr double kKeep = 1;          // s: one beside it is taken to stay there for so long at least
constexpr double kTrust = 2.5;       // s: until then another is not taken to have moved out of the way
constexpr double kAcross = 2.5;      // m/s²: how hard it moves across the road
constexpr double kTightest = 8;      // m: the tightest turn it makes, slow
constexpr double kTurns = 0.005;     // 1/m: a bend, to those going into it
constexpr double kDrift = 0.8;       // s: how soon another is where it is going to
constexpr double kStraight = 0.001;  // 1/m: the line's bend, straight ahead
constexpr double kBend = 1.0 / 150;  // 1/m: and a bend it must be on the line for
constexpr double kNoLane = std::numeric_limits<double>::quiet_NaN();
constexpr double kSeekAhead = 150;   // m: clear road ahead looked for across the road, at most ...
constexpr double kSeekCost = 4;      // ... less this for each meter across it is
constexpr double kStops = 0.3;       // m: the least it stops short of one it goes in behind
// Defending (docs/RACE.md "Defending"): one move to the next bend's inside, begun so that it is made before braking.
constexpr double kCoverLook = 400;   // m: how far ahead a bend is looked for
constexpr double kCoverSlower = 8;   // m/s slower at its apex than the car is now, for an inside worth covering
constexpr double kCoverMove = 1.5;   // s: the move across, before braking
constexpr double kCoverEarly = 2;    // s: and no sooner than this before it must begin
constexpr double kCoverNear = 3;     // m behind (and half a second of closing more): a car a little inside is left its room
constexpr double kCoverAcross = 3;   // m: the most it moves in, from where it was (a car's width and some)

// m it can have moved across after so far and so long.
double across(double way, double t) { return std::min(0.5 * kAcross * t * t, way * way / (2 * kTightest)); }

} // namespace

double Planner::place(size_t other, double t, double& off, const Other& o) const {
    const double x = std::clamp(t / kTime, 0.0, kTimes - 1.001);
    const size_t i = size_t(x);
    off = o.aim + (o.off - o.aim) * std::exp(-t / kDrift);
    double at = places_[other][i] + (places_[other][i + 1] - places_[other][i]) * (x - double(i));
    if (const double last = (kTimes - 1) * kTime; t > last) at += (places_[other][kTimes - 1] - places_[other][kTimes - 2]) / kTime * (t - last);
    return at;
}

// As make_pace does it, on the way's own bends from the speed the car has.
void Planner::speeds(const Self& me, Way& w) const {
    const double corners = w.passes ? kPassCorners : kCorners, brakes = w.passes ? kPassBrakes : kBrakes;
    std::array<double, kPoints> slows{}, pushes{};
    for (int i = 0; i < kPoints; ++i) {
        const LinePoint& p = road_[size_t(i)];
        const double b = w.bend[size_t(i)], lean = kGravity * std::sin(p.bank) * (b < 0 ? -1 : 1), top = limits_.top_speed();
        double v = std::min(top, 45.0), press = kGravity;
        for (int k = 0; k < 4; ++k) {
            press = std::max(kGravity * std::cos(p.bank) - v * v * (p.crest + b * std::sin(p.bank)), 3.0);
            const double holds = std::max(limits_.across(v, press) * pace_.on(p) * corners * pace_.strength - lean, 0.5);
            v = std::min(top, 0.5 * (v + std::sqrt(holds / std::max(std::fabs(b), 1e-5))));
        }
        w.speed[size_t(i)] = v * care_[size_t(i)];
    }
    // What comes after it: the pace has it.
    w.speed[kPoints - 1] = std::min(w.speed[kPoints - 1], line_.value(pace_.speed, from_ + (kPoints - 1) * step_) * care_[kPoints - 1]);
    auto left = [&](int i, double v, double press) {
        const LinePoint& p = road_[size_t(i)];
        const double most = limits_.across(v, press) * pace_.on(p) * corners * pace_.strength, used = std::min(std::fabs(v * v * w.bend[size_t(i)] + kGravity * std::sin(p.bank)) / std::max(most, 0.1), 1.0);
        return std::sqrt(1 - used * used);
    };
    auto press = [&](int i, double v) { return std::max(kGravity - v * v * road_[size_t(i)].crest, 2.0); };
    for (int i = kPoints - 1; i > 0; --i) {
        const double v = w.speed[size_t(i)], on = press(i - 1, v);
        const double by = limits_.brake(v, on) * pace_.on(road_[size_t(i - 1)]) * brakes * pace_.strength * left(i - 1, v, on) + limits_.drag(v) + kGravity * road_[size_t(i - 1)].slope;
        w.speed[size_t(i - 1)] = std::min(w.speed[size_t(i - 1)], std::sqrt(v * v + 2 * std::max(by, 0.2) * step_));
    }
    if (me.speed > w.speed[0] + 2) w.holds = false;
    w.time[0] = 0;
    double v = std::max(me.speed, 2.0); // as it really goes: from the speed it has
    for (int i = 1; i < kPoints; ++i) {
        const double on = press(i - 1, v);
        const double by = std::min(limits_.pulls(v), limits_.drive(v, on) * pace_.on(road_[size_t(i - 1)]) * brakes * pace_.strength * left(i - 1, v, on)) - limits_.drag(v) - limits_.rolling(v) - kGravity * road_[size_t(i - 1)].slope;
        const double next = std::min(w.speed[size_t(i)], std::sqrt(std::max(v * v + 2 * by * step_, 4.0)));
        w.time[size_t(i)] = w.time[size_t(i - 1)] + 2 * step_ / std::max(v + next, 1.0);
        v = next;
    }
}

// The gentlest way within the room: it bends as little from the line's shape as it can, and is drawn back to the line.
void Planner::smooth(const Self& me, Way& w, const std::array<double, kPoints>& lo, const std::array<double, kPoints>& hi) const {
    const double back = std::pow(step_ / std::max(me.speed / 1.3, 8.0), 4), hold = 30;
    constexpr int n = kPoints - 2; // (the first two are where the car is and goes)
    const double o0 = me.off, o1 = me.off + std::clamp(me.slope, -0.3, 0.3) * step_;
    // Where it is drawn to: the line where a bend comes within its braking and turn-in, else across the road where it is
    // (a straight is as fast anywhere across it: a field keeps its places across the road off a start, not single file).
    // The bends are looked for on the line itself, past the plan's end: a bend's braking reaches further than the plan.
    constexpr double kLook = 5; // m between the line's points looked at
    std::array<double, kPoints> reach{};
    double furthest = 0;
    for (int i = 0; i < kPoints; ++i) {
        const double v = line_.value(pace_.speed, from_ + i * step_);
        reach[size_t(i)] = v * v / (2 * std::max(me.sets_up, 1.0)) + me.turns_in, furthest = std::max(furthest, i * step_ + reach[size_t(i)]);
    }
    const int looks = int(furthest / kLook) + 2;
    bends_.resize(size_t(looks));
    for (int k = 0; k < looks; ++k)
        bends_[size_t(k)] = std::clamp((std::fabs(line_.at(from_ + k * kLook).bend) - kStraight) / (kBend - kStraight), 0.0, 1.0);
    std::array<double, kPoints> line{};
    line.fill(std::clamp(me.drifts, 0.0, 1.0));
    for (int i = 0; i < kPoints; ++i) {
        const int k0 = int(i * step_ / kLook), k1 = std::min(looks - 1, int((i * step_ + reach[size_t(i)]) / kLook) + 1);
        for (int k = k0; k <= k1; ++k) line[size_t(i)] = std::max(line[size_t(i)], bends_[size_t(k)]);
    }
    std::array<double, n> x{};
    std::array<signed char, n> at{};
    for (int round = 0; round < 6; ++round) {
        // The sum of the squares of the second differences, as five diagonals; solved from both ends of none: LDLᵀ.
        std::array<double, n> d{}, e{}, f{}, b{};
        auto add = [&](int i, double ca, double cb, double cc, double fixed) { // (ca x[i-2] + cb x[i-1] + cc x[i] + fixed)²
            if (i >= 2) d[size_t(i - 2)] += ca * ca, e[size_t(i - 2)] += ca * cb, f[size_t(i - 2)] += ca * cc, b[size_t(i - 2)] -= ca * fixed;
            if (i >= 1) d[size_t(i - 1)] += cb * cb, e[size_t(i - 1)] += cb * cc, b[size_t(i - 1)] -= cb * fixed;
            d[size_t(i)] += cc * cc, b[size_t(i)] -= cc * fixed;
        };
        add(0, 0, 0, 1, o0 - 2 * o1);
        add(1, 0, -2, 1, o1);
        for (int i = 2; i < n; ++i) add(i, 1, -2, 1, 0);
        bool changed = round == 0;
        for (int i = 0; i < n; ++i) {
            const double l = lo[size_t(i + 2)], h = hi[size_t(i + 2)];
            double to = held_ + (me.drawn - held_) * line[size_t(i + 2)];
            if (cover_) to = cover_ > 0 ? std::min(h, std::max(to, cover_off_)) : std::max(l, std::min(to, cover_off_));
            // (Within the room others leave, or no further from it than where it is now: a lane it is going to is no excuse.)
            d[size_t(i)] += back, b[size_t(i)] += back * std::clamp(to, std::min(l, std::min(me.off, 0.0)), std::max(h, std::max(me.off, 0.0)));
            if (round > 0) {
                const signed char was = at[size_t(i)];
                if (x[size_t(i)] < l - 1e-3) at[size_t(i)] = -1;
                else if (x[size_t(i)] > h + 1e-3) at[size_t(i)] = 1;
                else if ((was < 0 && x[size_t(i)] > l + 1e-3) || (was > 0 && x[size_t(i)] < h - 1e-3)) at[size_t(i)] = 0;
                changed |= was != at[size_t(i)];
            }
            if (at[size_t(i)]) d[size_t(i)] += hold, b[size_t(i)] += hold * (at[size_t(i)] < 0 ? l : h);
        }
        if (!changed) break;
        for (int i = 0; i < n; ++i) {
            const double p = d[size_t(i)], l1 = e[size_t(i)] / p, l2 = f[size_t(i)] / p;
            if (i + 1 < n) d[size_t(i + 1)] -= l1 * e[size_t(i)], e[size_t(i + 1)] -= l1 * f[size_t(i)], b[size_t(i + 1)] -= l1 * b[size_t(i)];
            if (i + 2 < n) d[size_t(i + 2)] -= l2 * f[size_t(i)], b[size_t(i + 2)] -= l2 * b[size_t(i)];
        }
        for (int i = n - 1; i >= 0; --i) {
            double v = b[size_t(i)];
            if (i + 1 < n) v -= e[size_t(i)] * x[size_t(i + 1)];
            if (i + 2 < n) v -= f[size_t(i)] * x[size_t(i + 2)];
            x[size_t(i)] = v / d[size_t(i)];
        }
    }
    w.off[0] = o0, w.off[1] = o1;
    for (int i = 0; i < n; ++i) w.off[size_t(i + 2)] = x[size_t(i)];
    for (int i = 0; i < kPoints; ++i) {
        const int k = std::clamp(i, 1, kPoints - 2);
        const double own = (w.off[size_t(k - 1)] - 2 * w.off[size_t(k)] + w.off[size_t(k + 1)]) / (step_ * step_), line = road_[size_t(i)].bend;
        w.bend[size_t(i)] = line / std::max(1 - line * w.off[size_t(i)], 0.3) + own;
    }
}

void Planner::try_way(const Self& me, const std::vector<Other>& others, int side, bool early, Way& w) {
    w.minds.assign(others.size(), 0), w.passes = side != 0;
    w.off.fill(0);
    for (int i = 0; i < kPoints; ++i) w.bend[size_t(i)] = road_[size_t(i)].bend;
    w.holds = true;
    speeds(me, w);
    for (int round = 0; round < 2; ++round) {
        w.holds = true;
        std::array<double, kPoints> lo, hi;
        for (int i = 0; i < kPoints; ++i) {
            const LinePoint& p = road_[size_t(i)];
            lo[size_t(i)] = std::min(0.0, me.half + kEdge - p.right), hi[size_t(i)] = std::max(0.0, p.left - me.half - kEdge);
        }
        for (size_t k = 0; k < others.size(); ++k) {
            const Other& o = others[k];
            const double ahead = places_[k][0], both = (me.length + o.length) / 2, room = me.half + o.half + kBeside;
            int by = side;
            // Beside it; or so close behind, out of its way, that it could not go in behind: it stays on its side.
            const bool beside = std::fabs(ahead) < both + 0.3 || (ahead > 0 && ahead < both + 1.5 + 0.12 * me.speed && std::fabs(me.off - o.off) > me.half + o.half);
            if (beside) by = me.off > o.off ? 1 : -1;
            else if (ahead < 0) { // behind: in the way only when it is right there, beside the car's way
                if (-ahead > both + kClear + std::max(0.0, o.speed - me.speed) * 0.5 ||  std::fabs(me.off - o.off) < 0.7 * room) continue;
                by = me.off > o.off ? 1 : -1;
            } else if (by == 0 || w.minds[k]) {
                w.minds[k] = 1;
                continue;
            }
            for (int i = 0; i < kPoints; ++i) {
                double off = 0;
                const double t = w.time[size_t(i)], d = place(k, t, off, o) - i * step_;
                const bool pulls = early && side && !beside && ahead > 0 && d > both && ahead - both < kPull; // (behind it still: out of its way already)
                if (std::fabs(d) > both + kClear && !((beside || ahead < 0) && t < kKeep) && !pulls) continue;
                // It has to stay on the road as well: at a bend's inside it is pressed outward.
                const LinePoint& p = road_[size_t(i)];
                if (o.pace) off += (std::clamp(off, o.half + kEdge - p.right, std::max(p.left - o.half - kEdge, o.half + kEdge - p.right)) - off) * std::min(1.0, t / kDrift);
                // Room it means to give is not there before it is given.
                if (t < kTrust) off = by > 0 ? std::max(off, o.off) : std::min(off, o.off);
                double &l = lo[size_t(i)], &h = hi[size_t(i)];
                // Down the player's inside only when at their door before the bend: they may turn in.
                if (o.person && o.speed > 5 && ahead > 0 && !beside && p.bend * by > kTurns && d > 0.4 * both) w.minds[k] = 1, w.holds = false;
                if (by > 0) l = std::max(l, off + room);
                else h = std::min(h, off - room);
                // Into one ahead before it could be beside it.
                if (ahead > 0 && !beside && d < both + 0.3) {
                    const double reach = me.off + me.slope * me.speed * std::min(t, 0.5) + by * across(i * step_, t);
                    if ((reach - off) * by < room - 0.2) w.minds[k] = 1, w.holds = false;
                }
                if (l <= h) continue;
                // No room: the one further back gives way.
                if (ahead > 0) w.minds[k] = 1, w.holds = false;
                const double middle = (l + h) / 2;
                l = h = middle;
            }
        }
        // No sooner than it can get there, moving across as gently as this: pressed for room at once it would jerk.
        for (int i = 0; i < kPoints; ++i) {
            const double t = w.time[size_t(i)], free = me.off + std::clamp(me.slope, -0.3, 0.3) * std::min(i * step_, me.speed * 0.5), reach = across(i * step_, t);
            lo[size_t(i)] = std::min(lo[size_t(i)], free + reach), hi[size_t(i)] = std::max(hi[size_t(i)], free - reach);
        }
        smooth(me, w, lo, hi);
        speeds(me, w);
    }
    // How far it gets in the time looked ahead; behind those it follows, no further than they let it.
    const double t = (kTimes - 1) * kTime;
    const int i = int(std::lower_bound(w.time.begin(), w.time.end(), t) - w.time.begin());
    if (i >= kPoints) w.gets = (kPoints - 1) * step_ + (t - w.time[kPoints - 1]) * w.speed[kPoints - 1];
    else w.gets = i == 0 ? 0 : step_ * (i - 1 + (t - w.time[size_t(i - 1)]) / std::max(w.time[size_t(i)] - w.time[size_t(i - 1)], 1e-6));
    for (size_t k = 0; k < others.size(); ++k) {
        if (!w.minds[k] || places_[k][0] < 0) continue;
        const double free = w.gets, both = (me.length + others[k].length) / 2, end = places_[k][kTimes - 1];
        const double last = (places_[k][kTimes - 1] - places_[k][kTimes - 2]) / kTime;
        // Not in the way where this way meets it: then it is not followed.
        bool meets = false;
        for (int p = 0; p < kPoints && !meets; ++p) {
            double off = 0;
            const double d = place(k, w.time[size_t(p)], off, others[k]) - p * step_;
            meets = d < both + 2.5 + 0.35 * w.speed[size_t(p)] && d > -both && std::fabs(w.off[size_t(p)] - off) < me.half + others[k].half + 0.3;
        }
        if (!meets && free < end - both) w.minds[k] = 0;
        else w.gets = std::min(w.gets, std::max(0.0, end - both - 2.5 - 0.35 * last));
    }
}

int Planner::defend(const Self& me, const std::vector<Other>& others) {
    // The next bend, from a straight, and where it bends most.
    double at = -1;
    for (double d = 0; d <= kCoverLook && at < 0; d += 5)
        if (std::fabs(line_.at(me.along + d).bend) > kBend) at = d;
    if (at <= 0) return 0;
    const int side = line_.at(me.along + at).bend > 0 ? 1 : -1;
    double end = at, most = 0;
    for (; end <= at + 300; end += 5) {
        const double b = line_.at(me.along + end).bend * side;
        if (b < kBend / 2) break;
        most = std::max(most, b);
    }
    double apex = at; // (where it first bends nearly its most)
    while (apex < end && line_.at(me.along + apex).bend * side < 0.9 * most) apex += 5;
    // Slow enough to brake for, and the move made before the braking, not long before.
    const double v = me.speed, u = line_.value(pace_.speed, me.along + apex);
    if (u > v - kCoverSlower) return 0;
    const double brakes = (v * v - u * u) / (2 * limits_.brake(v, kGravity) * pace_.wet() * kBrakes * pace_.strength);
    const double left = apex - brakes - v * kCoverMove;
    if (left < 0 || left > v * kCoverEarly) return 0;
    // One close behind, not yet beside it, nor already on the inside.
    bool threat = false;
    for (size_t k = 0; k < others.size(); ++k) {
        const Other& o = others[k];
        const double gap = -places_[k][0] - (me.length + o.length) / 2, inside = (o.off - me.off) * side;
        if (gap < 0.5 || gap > me.defends * std::max(v, 10.0)) continue;
        if (inside > (me.half + o.half) / 2 || (inside > 0.3 && gap < kCoverNear + 0.5 * std::max(0.0, o.speed - v))) return 0;
        threat = true;
    }
    if (!threat) return 0;
    cover_to_ = line_.wrap(me.along + apex), cover_off_ = me.off + side * kCoverAcross;
    return side;
}

void Planner::make(const Self& me, std::vector<Other>& others, const std::vector<double>& care) {
    from_ = me.along, step_ = std::clamp((me.speed * me.speed / 14 + 40) / kPoints, 2.0, 9.0);
    places_.resize(others.size());
    bool near = false;
    const double mine = std::max(me.speed, line_.value(pace_.speed, me.along + me.speed));
    for (size_t k = 0; k < others.size(); ++k) {
        Other& o = others[k];
        double x = o.along - me.along, v = std::max(o.speed, 0.0);
        if (line_.loop()) x = std::remainder(x, line_.length());
        places_[k][0] = x;
        for (int i = 1; i < kTimes; ++i) {
            if (o.pace) v = std::min(v + 5 * kTime, line_.value(o.pace->speed, me.along + x + v * 0.5 * kTime) * o.share);
            x += v * kTime, places_[k][size_t(i)] = x;
        }
        const double gap = places_[k][0] - (me.length + o.length) / 2;
        near |= places_[k][0] > -(me.length + o.length) / 2 - 8 && (gap < 15 + 0.5 * me.speed || gap < 6 * (mine - o.speed));
    }
    // Defending: held to the bend's apex; the car passes nobody meanwhile.
    if (cover_) {
        double past = me.along - cover_to_;
        if (line_.loop()) past = std::remainder(past, line_.length());
        if (past > 0) cover_ = 0;
    }
    if (!cover_ && me.defends > 0 && side_ == 0 && (cover_ = defend(me, others))) ++defended_;
    near |= cover_ != 0;
    if (me.seeks > 0) {
        const LinePoint& here = line_.at(me.along);
        auto clear = [&](double x) {
            double free = kSeekAhead;
            for (size_t k = 0; k < others.size(); ++k) {
                const Other& o = others[k];
                const double ahead = places_[k][0], room = me.half + o.half + kBeside, both = (me.length + o.length) / 2;
                if (ahead > free || std::fabs(x - o.off) >= room && std::fabs(x - o.aim) >= room) continue;
                // One beside it there, or coming up behind it: that lane is taken.
                if (ahead < both + kClear) {
                    if (ahead > -both - kClear - 2 * std::max(0.0, o.speed - me.speed)) free = -kSeekAhead;
                    continue;
                }
                free = ahead;
            }
            return free - kSeekCost * std::fabs(x - me.off);
        };
        const double lo = me.half + kEdge + 0.5 - here.right, hi = std::max(lo, here.left - me.half - kEdge - 0.5), now = clear(me.off);
        if (!std::isnan(seek_) && (std::fabs(seek_ - me.off) < 0.5 || clear(seek_) < now + 0.5 * me.seeks)) seek_ = kNoLane; // there, or no better now
        double best = me.off, most = now;
        for (double x = lo; x <= hi; x += 0.5)
            if (const double c = clear(x); c > most) most = c, best = x;
        if (most > now + me.seeks && (std::isnan(seek_) || most > clear(seek_) + 0.5 * me.seeks)) seek_ = best;
    } else seek_ = kNoLane;
    held_ = std::isnan(seek_) ? me.off : seek_;
    // Begun for others only, and kept until it is back on the line: alone and wide, the driver sees to it (and remembers it).
    if (!near && (!active_ || (std::fabs(me.off - me.drawn) < 0.6 && std::fabs(me.slope) < 0.05))) return clear();
    active_ = true;
    for (int i = 0; i < kPoints; ++i) road_[size_t(i)] = line_.at(from_ + i * step_), care_[size_t(i)] = line_.value(care, from_ + i * step_);
    if (!near) others.clear(), places_.clear();
    try_way(me, others, 0, false, way_);
    int best = 0;
    size_t first = kNobody, at = 0; // the one it follows
    double nearest = std::numeric_limits<double>::infinity();
    for (size_t k = 0; k < others.size(); ++k)
        if (way_.minds[k] && places_[k][0] > 0 && places_[k][0] < nearest) nearest = places_[k][0], first = others[k].who, at = k;
    if (first != kNobody && !cover_) {
        // A pass is not given up for a place behind the one it passes that it could not slow to its speed in: it goes on
        // past it, on a side with room if there is one.
        const int was = whom_ == first ? side_ : 0;
        const Other& o = others[at];
        const double room = places_[at][0] - (me.length + o.length) / 2 - kStops, u = std::max(o.speed - 0.5 * o.slows, 0.0);
        const bool stops = !was || me.speed <= u || (room > 0 && (me.speed * me.speed - u * u) / (2 * room) <= limits_.brake(me.speed, kGravity) * pace_.wet() * kBrakes * pace_.strength);
        double most = stops ? way_.gets : -std::numeric_limits<double>::infinity();
        // Each side as late as there is room for it, and its own way from close behind: up the inside into a bend, or round
        // the outside.
        for (const auto& [side, early] : {std::pair{1, false}, {-1, false}, {1, true}, {-1, true}}) {
            try_way(me, others, side, early, tried_);
            if (!tried_.holds || (!stops && tried_.minds[at])) continue;
            const double gets = tried_.gets - (was == side ? 0 : was ? kAnother : kWorth);
            if (gets > most) most = gets, best = side, std::swap(way_, tried_);
        }
    }
    side_ = best, whom_ = best ? first : kNobody;
    for (size_t k = 0; k < others.size(); ++k) others[k].minded = way_.minds[k];
}

double Planner::slower() const {
    if (!cover_ || !active_) return 1;
    double least = 1;
    for (int i = 0; i < kPoints; ++i) {
        double d = from_ + i * step_ - cover_to_;
        if (line_.loop()) d = std::remainder(d, line_.length());
        if (d > 0) break;
        least = std::min(least, way_.speed[size_t(i)] / std::max(line_.value(pace_.speed, from_ + i * step_) * care_[size_t(i)], 1.0));
    }
    return std::max(least, 0.2);
}

Planner::At Planner::at(double along) const {
    double d = along - from_;
    if (line_.loop()) d = std::remainder(d, line_.length());
    const double x = std::clamp(d / step_, 0.0, kPoints - 1.001);
    const size_t i = size_t(x);
    const double s = x - double(i);
    At a;
    a.off = way_.off[i] + (way_.off[i + 1] - way_.off[i]) * s, a.slope = (way_.off[i + 1] - way_.off[i]) / step_;
    a.bend = way_.bend[i] + (way_.bend[i + 1] - way_.bend[i]) * s;
    a.speed = way_.speed[i] + (way_.speed[i + 1] - way_.speed[i]) * s;
    a.push = std::min((way_.speed[i + 1] * way_.speed[i + 1] - way_.speed[i] * way_.speed[i]) / (2 * step_), 4.0);
    return a;
}

} // namespace openac::sim
