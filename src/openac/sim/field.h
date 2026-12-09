#pragma once
// A race's other cars: each a whole car (CarSim, the player's physics) with a driver of its own, moved on together by a few
// threads. What each sees of the others is where they were as the stretch of steps began, carried on at their speeds, so the
// outcome is the same however many threads there are. docs/RACE.md "The grid drives".

#include "openac/sim/driver.h"

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace openac::sim {

class Field {
public:
    // The line and the ground outlive it. `threads`: how many work beside the one that calls finish().
    Field(const RacingLine& line, const Ground& ground, int threads);
    ~Field();
    Field(const Field&) = delete;
    Field& operator=(const Field&) = delete;

    // A car at rest on the ground at `at`, facing `forward`; cars of one spec share its limits and pace. Its number. Before the
    // first start().
    size_t add(std::shared_ptr<const CarSpec> spec, const V3& at, const V3& forward);
    size_t size() const { return cars_.size(); }
    // Every car back on its first place, standing for `hold` seconds from now on.
    void reset(double hold = 0);

    // Begins to move every car on by `steps` of CarSim::kStep; `player` is seen by the others (null: nobody). Then finish(),
    // which takes part in the work, before anything else is asked of it.
    void start(int steps, const CarState* player, double player_length = 4.5);
    void finish();

    // The car ahead of the player's, as Driver::behind takes it (for a driver of theirs), as the last stretch began.
    double player_gap() const { return player_gap_; }
    double player_gap_speed() const { return player_gap_speed_; }

    const CarSim& car(size_t i) const { return cars_[i]->sim; }
    const Driver& driver(size_t i) const { return cars_[i]->driver; }
    int put_back(size_t i) const { return cars_[i]->put_back; } // how often it was, stuck
    double work() const { return double(work_) * 1e-9; } // s all threads together spent on the last stretch

private:
    struct Kind {
        std::shared_ptr<const CarSpec> spec;
        CarLimits limits;
        Pace pace;
    };
    struct Car {
        Car(const Kind& kind, const RacingLine& line, const Ground& ground) : sim(*kind.spec, ground), driver(line, kind.limits, kind.pace) {}
        CarSim sim;
        Driver driver;
        V3 at, forward;
        int put_back = 0;
    };
    struct Seen { // as a stretch begins
        double along = 0, off = 0, speed = 0, length = 0;
        bool to_line = false; // on its way to the line, or on it: in the way wherever it is across the road
    };
    void look(const CarState* player, double player_length);
    void move(size_t i);
    void work_on();
    void thread();

    const RacingLine& line_;
    const Ground& ground_;
    std::vector<std::unique_ptr<Kind>> kinds_;
    std::vector<std::unique_ptr<Car>> cars_;
    std::vector<Seen> seen_;
    double player_along_ = -1, hold_ = 0;
    double player_gap_ = std::numeric_limits<double>::infinity(), player_gap_speed_ = 0;
    int steps_ = 0;

    std::vector<std::thread> threads_;
    std::mutex mutex_;
    std::condition_variable go_, done_;
    unsigned stretch_ = 0; // counts up at each start()
    size_t left_ = 0;      // cars not yet moved on
    int busy_ = 0;         // threads in work_on()
    bool quit_ = false;
    std::atomic<size_t> next_{0};
    std::atomic<long long> work_{0}; // ns
};

} // namespace openac::sim
