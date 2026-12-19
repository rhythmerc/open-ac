#include "openac/sim/field.h"

#include "openac/sim/wet_grip.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>

namespace openac::sim {

namespace {

constexpr double kSeeAhead = 200, kSeeBehind = 25; // m
constexpr double kSeeBack = 200;                   // m, by one about to go onto the road
constexpr double kReady = 2;      // s before a hold is over: their engines brought up
constexpr long kApart = 50;       // steps apart before a touch is a hit again

} // namespace

Field::Field(const RacingLine& line, const Ground& ground, int threads, double strength) : line_(line), ground_(ground), strength_(strength) {
    for (int i = 0; i < threads; ++i) threads_.emplace_back([this] { thread(); });
}

Field::~Field() {
    finish();
    {
        const std::lock_guard lock(mutex_);
        quit_ = true;
    }
    go_.notify_all();
    for (std::thread& t : threads_) t.join();
}

size_t Field::add(std::shared_ptr<const CarSpec> spec, const V3& at, const V3& forward) {
    auto kind = std::find_if(kinds_.begin(), kinds_.end(), [&](const auto& k) { return k->spec == spec; });
    if (kind == kinds_.end()) {
        const CarLimits limits(*spec);
        Pace pace = make_pace(limits, line_, pace_options(*spec));
        kinds_.push_back(std::make_unique<Kind>(Kind{spec, limits, std::move(pace)}));
        kind = kinds_.end() - 1;
    }
    auto car = std::make_unique<Car>(**kind, line_, ground_);
    car->pace = &(*kind)->pace;
    car->at = at, car->forward = forward;
    car->sim.set_wet(wetness_, water_), car->sim.place(at, forward, 1), car->driver.placed(car->sim);
    cars_.push_back(std::move(car));
    return cars_.size() - 1;
}

void Field::set_wet(double wetness, double water) {
    if (wetness == wetness_ && water == water_) return;
    wetness_ = wetness, water_ = water;
    for (auto& c : cars_) c->sim.set_wet(wetness, water);
    // Each kind's pace for its tyres' grip, made again only as that passes a step (the road wets and dries over minutes):
    // the drivers and their plans keep reading the same Pace.
    for (auto& k : kinds_) {
        const PaceOptions options = pace_options(*k->spec);
        if (options.grip != k->pace.grip || options.kerb != k->pace.kerb) k->pace = make_pace(k->limits, line_, options);
    }
}

PaceOptions Field::pace_options(const CarSpec& spec) const {
    PaceOptions options;
    options.strength = strength_;
    options.grip = wet_step(wet_grip(spec, wetness_, water_)), options.kerb = wet_step(wet_grip(spec, wetness_, water_, true));
    return options;
}

void Field::reset(double hold, uint32_t seed) {
    finish();
    hold_ = hold, ready_ = false, player_along_ = -1, taken_ = 0;
    touched_.clear(), went_steps_ = 0;
    for (size_t i = 0; i < cars_.size(); ++i) cars_[i]->driver.set_nature(seed ? Nature::of(seed * 1000 + uint32_t(i)) : Nature{});
    for (auto& c : cars_) c->sim.place(c->at, c->forward, 1), c->driver.placed(c->sim), c->put_back = c->hits = 0, c->hardest = 0;
}

void Field::look() {
    seen_.clear();
    auto add = [&](const CarSim& sim, double along, double off) {
        const CarReach r = car_reach(sim.spec());
        Seen s;
        s.length = r.front + r.back;
        s.as.along = along, s.as.off = s.as.aim = off, s.as.speed = dot(sim.state().velocity, line_.at(along).forward);
        // As much of the road as it takes up: one turned across it (spun) is as wide as it is long.
        const LinePoint here = line_.at(along);
        const double across = std::fabs(dot(sim.state().rotation.matrix().column(2), here.to_left()));
        s.as.length = s.length, s.as.half = across < 0.35 ? r.side : r.side * std::sqrt(std::max(1 - across * across, 0.0)) + s.length / 2 * across, s.as.who = seen_.size();
        seen_.push_back(s);
    };
    for (const auto& c : cars_) {
        const Driver& d = c->driver;
        add(c->sim, d.along(), line_.left_of(c->sim.state().position, d.along()));
        Other& o = seen_.back().as;
        if (d.doing() != Driver::Doing::Racing) { // back onto the road, or off it: given the room the player is, for the same reason
            o.person = true, o.aim = o.off + std::clamp(0.8 * dot(c->sim.state().velocity, line_.at(o.along).to_left()), -2.5, 2.5);
            continue;
        }
        o.aim = d.aim(), o.pace = c->pace, o.share = d.care(o.along) * d.whims().speed;
        // Held up itself, it goes on as it is held up.
        if (d.follows()) o.share *= std::clamp(o.speed / std::max(line_.value(c->pace->speed, o.along) * o.share, 1.0), 0.2, 1.0);
        // Covering a bend's inside, it goes as slowly as its own way there.
        o.share *= d.covering();
    }
    if (player_) {
        const V3& at = player_->state().position;
        player_along_ = player_along_ < 0 ? line_.find(at) : line_.near(at, player_along_);
        double off = line_.left_of(at, player_along_);
        if (std::fabs(off) > 40) player_along_ = line_.find(at), off = line_.left_of(at, player_along_);
        add(*player_, player_along_, off);
        Other& o = seen_.back().as;
        o.person = true, o.aim = off + std::clamp(0.8 * dot(player_->state().velocity, line_.at(player_along_).to_left()), -2.5, 2.5);
    }
    // The other machines' players, seen as the player is (who they are is not known: a person driving).
    for (size_t i = 0; i < also_.size(); ++i) {
        const Seeing& a = also_[i];
        double& along = also_along_[i];
        along = along < 0 ? line_.find(a.position) : line_.near(a.position, along);
        double off = line_.left_of(a.position, along);
        if (std::fabs(off) > 40) along = line_.find(a.position), off = line_.left_of(a.position, along);
        Seen s;
        s.length = a.length;
        s.as.along = along, s.as.off = off, s.as.speed = dot(a.velocity, line_.at(along).forward);
        s.as.length = a.length, s.as.half = a.half, s.as.who = seen_.size();
        s.as.person = true, s.as.aim = off + std::clamp(0.8 * dot(a.velocity, line_.at(along).to_left()), -2.5, 2.5);
        seen_.push_back(s);
    }
    for (size_t i = 0; i < seen_.size(); ++i)
        if (went_steps_ > 0 && i < went_.size()) seen_[i].as.slows = std::clamp((went_[i] - seen_[i].as.speed) / (went_steps_ * CarSim::kStep), 0.0, 12.0);
    went_.clear();
    for (const Seen& s : seen_) went_.push_back(s.as.speed);
    // What each has around it. Of the player it knows only how fast they go: at the share of its own pace they have now.
    auto around = [&](size_t i, const Pace* own, bool waits, std::vector<Other>& out) {
        out.clear();
        for (size_t k = 0; k < seen_.size(); ++k) {
            double to = seen_[k].as.along - seen_[i].as.along;
            if (line_.loop()) to = std::remainder(to, line_.length());
            if (k == i || to < (waits ? -kSeeBack : -kSeeBehind) || to > kSeeAhead) continue;
            out.push_back(seen_[k].as);
            Other& o = out.back();
            if (k >= cars_.size() && own && o.speed > 3 && std::fabs(o.off) < 12) o.pace = own, o.share = std::clamp(o.speed / std::max(line_.value(own->speed, o.along), 1.0), 0.2, 1.1);
        }
    };
    for (size_t i = 0; i < cars_.size(); ++i) around(i, cars_[i]->pace, cars_[i]->driver.doing() != Driver::Doing::Racing, sees_), cars_[i]->driver.see(sees_);
    if (player_) around(cars_.size(), nullptr, true, player_sees_);
}

// Those whose hulls could meet before the stretch is over, and what they could push into, go together.
void Field::group() {
    const size_t n = cars_.size() + (player_ ? 1 : 0); // (see_also()'s are not moved here)
    const double t = steps_ * CarSim::kStep;
    prints_.resize(n), touched_.resize((cars_.size() + 1) * (cars_.size() + 1), -kApart);
    for (size_t i = 0; i < n; ++i) footprint(sim(i), prints_[i]);
    std::vector<size_t> with(n);
    for (size_t i = 0; i < n; ++i) with[i] = i;
    auto first = [&](size_t i) {
        while (with[i] != i) i = with[i];
        return i;
    };
    for (size_t i = 0; i < n; ++i)
        for (size_t k = i + 1; k < n; ++k) {
            const CarState &a = sim(i).state(), &b = sim(k).state();
            const V3 d = b.position - a.position;
            const double room = 0.15 + t * (length(b.velocity - a.velocity) + 2.5 * (length(a.angular_velocity) + length(b.angular_velocity)));
            if (std::hypot(d.x, d.z) > room + (seen_[i].length + seen_[k].length) * 0.65 || std::fabs(d.y) > 3 + room) continue;
            if (apart(prints_[i], prints_[k]) > room) continue;
            if (const size_t x = first(i), y = first(k); x != y) with[std::max(x, y)] = std::min(x, y);
        }
    beside_.clear(), group_count_ = 0;
    const size_t players = player_ ? first(n - 1) : n;
    for (size_t i = 0; i < n; ++i) {
        if (first(i) != i) continue;
        if (i != players && groups_.size() == group_count_) groups_.emplace_back();
        std::vector<size_t>& g = i == players ? beside_ : groups_[group_count_++];
        g.clear();
        for (size_t k = i; k < n; ++k)
            if (first(k) == i) g.push_back(k);
    }
}

void Field::step(const std::vector<size_t>& g, int s) {
    const double hold = hold_ - s * CarSim::kStep;
    for (const size_t i : g)
        if (i < cars_.size()) {
            CarSim& car = cars_[i]->sim;
            Driver& d = cars_[i]->driver;
            car.step(hold > -d.whims().nature().starts ? d.wait(car, ready_ || hold < kReady) : d.step(car));
        }
    if (g.size() < 2) return;
    thread_local std::vector<Contact> contacts;
    thread_local std::vector<std::pair<size_t, size_t>> who;
    contacts.clear(), who.clear();
    for (const size_t i : g) footprint(sim(i), prints_[i]);
    for (size_t x = 0; x < g.size(); ++x)
        for (size_t y = x + 1; y < g.size(); ++y) {
            CarSim &a = sim(g[x]), &b = sim(g[y]);
            const V3 d = b.state().position - a.state().position;
            if (std::hypot(d.x, d.z) > (seen_[g[x]].length + seen_[g[y]].length) * 0.65) continue;
            const Touch t = touch(prints_[g[x]], prints_[g[y]], (a.state().position.y + b.state().position.y) / 2);
            if (t.count > 0) contacts.push_back({&a, &b, t}), who.push_back({g[x], g[y]});
        }
    if (contacts.empty()) return;
    solve(contacts);
    const long now = taken_ + s;
    for (size_t c = 0; c < contacts.size(); ++c) {
        const Contact& t = contacts[c];
        long& last = touched_[who[c].first * (cars_.size() + 1) + who[c].second];
        const bool hit = now - last >= kApart && t.approach > 0;
        last = now;
        t.a->touched(t.touch.points[0], t.touch.normal, t.approach, t.slide, hit), t.b->touched(t.touch.points[0], t.touch.normal, t.approach, t.slide, hit);
        for (const size_t i : {who[c].first, who[c].second}) {
            if (i >= cars_.size()) continue;
            cars_[i]->driver.touched();
            if (hit && t.approach >= 0.5) ++cars_[i]->hits, cars_[i]->hardest = std::max(cars_[i]->hardest, t.approach);
        }
    }
}

void Field::free(size_t i) {
    Car& c = *cars_[i];
    if (!c.driver.stuck()) return;
    const double along = c.driver.along();
    // Where nobody is.
    for (size_t k = 0; k < seen_.size(); ++k) {
        double to = seen_[k].as.along - along;
        if (line_.loop()) to = std::remainder(to, line_.length());
        if (k != i && to < 12 && to > -12 - 4 * std::max(seen_[k].as.speed, 0.0)) return;
    }
    const LinePoint p = line_.at(along);
    c.sim.place(p.position, p.forward), c.driver.placed(c.sim, false), ++c.put_back;
}

void Field::move(const std::vector<size_t>& g) {
    for (int s = 0; s < steps_; ++s) step(g, s);
    for (const size_t i : g) free(i);
}

void Field::beside() {
    if (besides_ < steps_ && player_) step(beside_, besides_++);
}

void Field::work_on() {
    const auto begun = std::chrono::steady_clock::now();
    size_t did = 0;
    for (size_t i; (i = next_.fetch_add(1)) < group_count_; ++did) move(groups_[i]);
    work_ += std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - begun).count();
    const std::lock_guard lock(mutex_);
    left_ -= did;
}

void Field::thread() {
    unsigned seen = 0;
    std::unique_lock lock(mutex_);
    for (;;) {
        go_.wait(lock, [&] { return quit_ || stretch_ != seen; });
        if (quit_) return;
        seen = stretch_, ++busy_;
        lock.unlock();
        work_on();
        lock.lock();
        if (--busy_ == 0 && left_ == 0) done_.notify_all();
    }
}

void Field::start(int steps, CarSim* player) {
    finish();
    if (steps <= 0 || cars_.empty()) return;
    player_ = player, besides_ = 0;
    look();
    {
        const std::lock_guard lock(mutex_);
        steps_ = steps;
        group();
        left_ = group_count_, next_ = 0, work_ = 0, ++stretch_;
    }
    go_.notify_all();
}

void Field::finish() {
    {
        const std::lock_guard lock(mutex_);
        if (steps_ == 0) return;
    }
    while (player_ && besides_ < steps_) beside();
    work_on();
    std::unique_lock lock(mutex_);
    done_.wait(lock, [&] { return left_ == 0 && busy_ == 0; });
    for (const size_t i : beside_)
        if (i < cars_.size()) free(i);
    hold_ = std::max(-10.0, hold_ - steps_ * CarSim::kStep), taken_ += steps_, went_steps_ = steps_, player_ = nullptr;
    steps_ = 0;
}

} // namespace openac::sim
