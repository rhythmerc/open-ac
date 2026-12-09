#include "openac/sim/field.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>

namespace openac::sim {

namespace {

constexpr double kSide = 2.2;     // m: closer than this across the road is in the way
constexpr double kSeeAhead = 150; // m

} // namespace

Field::Field(const RacingLine& line, const Ground& ground, int threads) : line_(line), ground_(ground) {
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
        Pace pace = make_pace(limits, line_);
        kinds_.push_back(std::make_unique<Kind>(Kind{spec, limits, std::move(pace)}));
        kind = kinds_.end() - 1;
    }
    auto car = std::make_unique<Car>(**kind, line_, ground_);
    car->at = at, car->forward = forward;
    car->sim.place(at, forward), car->driver.placed(car->sim);
    cars_.push_back(std::move(car));
    return cars_.size() - 1;
}

void Field::reset(double hold) {
    finish();
    hold_ = hold, player_along_ = -1;
    for (auto& c : cars_) c->sim.place(c->at, c->forward), c->driver.placed(c->sim), c->put_back = 0;
}

void Field::look(const CarState* player, double player_length) {
    seen_.clear();
    for (const auto& c : cars_) {
        const V3& v = c->sim.state().velocity;
        const double along = c->driver.along();
        seen_.push_back({along, line_.left_of(c->sim.state().position, along), dot(v, line_.at(along).forward), c->sim.spec().inertia_box[2],
                         c->driver.doing() == Driver::Doing::Racing});
    }
    if (player) {
        const V3& at = player->position;
        player_along_ = player_along_ < 0 ? line_.find(at) : line_.near(at, player_along_);
        double off = line_.left_of(at, player_along_);
        if (std::fabs(off) > 40) player_along_ = line_.find(at), off = line_.left_of(at, player_along_);
        seen_.push_back({player_along_, off, dot(player->velocity, line_.at(player_along_).forward), player_length, false});
    }
    // Each one's way: from where it is to the line. The nearest ahead on it is the one it keeps its distance from.
    for (size_t i = 0; i < seen_.size(); ++i) {
        const Seen& me = seen_[i];
        double gap = std::numeric_limits<double>::infinity(), speed = 0;
        for (size_t k = 0; k < seen_.size(); ++k) {
            const Seen& o = seen_[k];
            if (k == i) continue;
            double to = o.along - me.along;
            if (line_.loop()) to = std::remainder(to, line_.length());
            if (to < 0 || to > kSeeAhead || (to == 0 && k > i)) continue;
            if (!o.to_line && (o.off < std::min(me.off, 0.0) - kSide || o.off > std::max(me.off, 0.0) + kSide)) continue;
            to -= (o.length + me.length) / 2;
            if (to < gap) gap = to, speed = o.speed;
        }
        if (i < cars_.size()) cars_[i]->driver.behind(gap, speed);
        else player_gap_ = gap, player_gap_speed_ = speed;
    }
}

void Field::move(size_t i) {
    Car& c = *cars_[i];
    Controls standing;
    standing.brake = 1;
    double hold = hold_;
    for (int s = 0; s < steps_; ++s, hold -= CarSim::kStep) c.sim.step(hold > 0 ? standing : c.driver.step(c.sim));
    if (c.driver.stuck()) {
        const double along = c.driver.along();
        // Where nobody is.
        for (size_t k = 0; k < seen_.size(); ++k)
            if (double to = seen_[k].along - along; k != i && std::fabs(line_.loop() ? std::remainder(to, line_.length()) : to) < 12) return;
        const LinePoint p = line_.at(along);
        c.sim.place(p.position, p.forward), c.driver.placed(c.sim), ++c.put_back;
    }
}

void Field::work_on() {
    const auto begun = std::chrono::steady_clock::now();
    size_t did = 0;
    for (size_t i; (i = next_.fetch_add(1)) < cars_.size(); ++did) move(i);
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

void Field::start(int steps, const CarState* player, double player_length) {
    finish();
    if (steps <= 0 || cars_.empty()) return;
    look(player, player_length);
    {
        const std::lock_guard lock(mutex_);
        steps_ = steps, left_ = cars_.size(), next_ = 0, work_ = 0, ++stretch_;
    }
    go_.notify_all();
}

void Field::finish() {
    {
        const std::lock_guard lock(mutex_);
        if (steps_ == 0) return;
    }
    work_on();
    std::unique_lock lock(mutex_);
    done_.wait(lock, [&] { return left_ == 0 && busy_ == 0; });
    hold_ = std::max(0.0, hold_ - steps_ * CarSim::kStep);
    steps_ = 0;
}

} // namespace openac::sim
