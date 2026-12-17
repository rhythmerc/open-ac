#include "openac/race/race.h"

#include <algorithm>
#include <cmath>

namespace openac::race {

namespace {
constexpr double kMark = 10;   // m between the places where each car's time is kept, for the gaps
constexpr double kJump = 60;   // m: a car that moved further in a step was put back somewhere
constexpr double kLight = 1;   // s between the lights
} // namespace

Race::Race(const Options& options) : opt_(options) { restart(1); }

void Race::restart(uint32_t seed) {
    cars_.assign(opt_.cars, Car{});
    tracks_.assign(opt_.cars, Track{});
    order_.resize(opt_.cars);
    for (size_t i = 0; i < order_.size(); ++i) order_[i] = i, cars_[i].position = int(i) + 1;
    phase_ = Phase::Grid, lit_ = 0, winner_ = -1, now_ = 0, go_ = 1e9;
    // The fifth light's hold: 0.4 to 2.4 s, unknown to the driver.
    uint32_t x = seed * 2654435761u + 0x9e3779b9u;
    x ^= x >> 15, x *= 0x2c1b3c6du, x ^= x >> 12;
    hold_ = 0.4 + 2.0 * double(x % 1000) / 1000;
}

// The marks start a lap before the start line, so that cars still behind it on the grid have their gaps too.
double Race::at(size_t i, double distance) const {
    const std::vector<double>& t = tracks_[i].at;
    const double k = (distance + opt_.length) / kMark;
    if (k < 0) return go_;
    const size_t n = size_t(k);
    if (n >= t.size()) return -1;
    if (n + 1 < t.size()) return t[n] + (t[n + 1] - t[n]) * (k - double(n));
    // Past its last mark: between that and where it is now.
    const double past = (cars_[i].distance + opt_.length) / kMark - double(n);
    if (distance > cars_[i].distance) return -1;
    return past > 1e-9 ? t[n] + (now_ - t[n]) * (k - double(n)) / past : t[n];
}

void Race::step(double dt, const std::vector<double>& along) {
    const double was = now_;
    now_ += dt;
    // The lights: one a second, the fifth held a while, then all out.
    if (phase_ != Phase::Racing) {
        const double t = now_ - opt_.before;
        lit_ = t < 0 ? 0 : std::min(5, int(t / kLight) + 1);
        phase_ = lit_ > 0 ? Phase::Lights : Phase::Grid;
        if (t >= 4 * kLight + hold_) {
            phase_ = Phase::Racing, lit_ = 0;
            for (Car& c : cars_) c.grid = c.position;
            go_ = std::max(was, opt_.before + 4 * kLight + hold_);
        }
    }
    for (size_t i = 0; i < cars_.size() && i < along.size(); ++i) {
        Car& c = cars_[i];
        Track& k = tracks_[i];
        const double a = along[i];
        if (a < 0) continue; // (not seen: a car of another machine's not here yet, or gone)
        if (k.last_along < 0) { // the first: a car behind the line is on the lap before the first
            c.distance = a > opt_.length / 2 ? a - opt_.length : a;
            k.last_along = a;
            continue;
        }
        double on = std::remainder(a - k.last_along, opt_.length);
        k.last_along = a;
        if (std::fabs(on) > kJump || phase_ != Phase::Racing) on = 0;
        if (c.finished) continue; // (its distance stays its finish line's)
        const double from = c.distance;
        c.distance += on;
        // Its times at the marks it passed, between this step's ends.
        auto when = [&](double d) { return on > 0 ? was + (now_ - was) * std::clamp((d - from) / on, 0.0, 1.0) : now_; };
        if (phase_ == Phase::Racing) {
            const double base = opt_.length; // (the marks' first is a lap before the line)
            if (k.at.empty()) // where it stood at the start: there then
                while (double(k.at.size()) * kMark <= from + base) k.at.push_back(go_);
            while (double(k.at.size()) * kMark <= c.distance + base) k.at.push_back(when(double(k.at.size()) * kMark - base));
        }
        // Lines crossed: a lap's time, and the finish.
        const int done = int(std::floor(from / opt_.length)), now_done = int(std::floor(c.distance / opt_.length));
        for (int n = done + 1; n <= now_done; ++n) {
            if (n < 1) continue;
            const double t = when(n * opt_.length), start = n == 1 ? go_ : at(i, (n - 1) * opt_.length);
            c.last = t - start, c.best = c.best > 0 ? std::min(c.best, c.last) : c.last;
            if (n >= opt_.laps || winner_ >= 0) {
                c.finished = true, c.finish = t - go_, c.distance = n * opt_.length;
                if (winner_ < 0) winner_ = int(i);
                break;
            }
        }
        c.lap = std::clamp(int(std::floor(std::max(c.distance, 0.0) / opt_.length)) + 1, 1, opt_.laps);
    }
    reorder();
}

void Race::reorder() {
    // By the distance covered (a car that finished: to its line), then by who got there first.
    std::stable_sort(order_.begin(), order_.end(), [&](size_t a, size_t b) {
        const Car &x = cars_[a], &y = cars_[b];
        if (x.distance != y.distance) return x.distance > y.distance;
        if (x.finished != y.finished) return x.finished;
        return x.finished && x.finish < y.finish;
    });
    for (size_t p = 0; p < order_.size(); ++p) cars_[order_[p]].position = int(p) + 1;
}

void Race::finish_rest() {
    if (winner_ < 0) return;
    const double race_time = now_ - go_;
    for (size_t i = 0; i < cars_.size(); ++i) {
        Car& c = cars_[i];
        if (c.finished) continue;
        // Its pace over the last lap's length of road (a first lap from the grid is longer than a lap).
        const double from = c.distance - opt_.length, then = at(i, from);
        const double speed = then >= 0 && now_ - then > 1e-3 ? opt_.length / (now_ - then) : 0;
        if (speed <= 0.1) continue;
        const double line = (std::floor(c.distance / opt_.length) + 1) * opt_.length;
        c.finish = race_time + (line - c.distance) / speed;
        c.distance = line, c.finished = c.estimated = true;
        c.lap = std::clamp(int(line / opt_.length), 1, opt_.laps);
    }
    reorder();
}

void Race::told_finish(size_t i, double finish, int line, double best) {
    if (i >= cars_.size() || line < 1) return;
    Car& c = cars_[i];
    c.finished = true, c.estimated = false, c.finish = finish, c.distance = line * opt_.length;
    if (best > 0) c.best = best;
    c.lap = std::clamp(line, 1, opt_.laps);
    // The winner: the first to the last lap's line.
    winner_ = -1;
    for (size_t k = 0; k < cars_.size(); ++k) {
        const Car& w = cars_[k];
        if (w.finished && w.distance >= opt_.laps * opt_.length - 1e-6 && (winner_ < 0 || w.finish < cars_[size_t(winner_)].finish)) winner_ = int(k);
    }
    reorder();
}

Result Race::result(const std::vector<std::string>& names, size_t me) const {
    Result r;
    r.laps = opt_.laps;
    for (const size_t i : order_) {
        const Car& c = cars_[i];
        Placing p;
        p.car = i < names.size() ? names[i] : "", p.me = i == me;
        p.position = c.position, p.grid = c.grid, p.finished = c.finished, p.estimated = c.estimated, p.best = c.best;
        if (winner_ >= 0) {
            const double behind = gap(i, size_t(winner_), p.laps_down);
            p.time = int(i) == winner_ ? c.finish : c.finished && p.laps_down == 0 ? behind : 0;
        }
        r.placings.push_back(std::move(p));
    }
    return r;
}

double Race::gap(size_t behind, size_t ahead, int& laps) const {
    const Car &b = cars_[behind], &a = cars_[ahead];
    const double down = a.distance - b.distance;
    laps = down >= opt_.length - 1e-6 ? int(std::floor(down / opt_.length + 1e-6)) : 0;
    if (laps > 0) return 0;
    if (a.finished && b.finished) return b.finish - a.finish;
    const double t = at(ahead, b.distance);
    return t < 0 ? 0 : std::max(0.0, now_ - t);
}

} // namespace openac::race
