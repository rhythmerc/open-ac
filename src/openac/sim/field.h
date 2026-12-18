#pragma once
// A race's other cars: each a whole car (CarSim, the player's physics) with a driver of its own, moved on together by a few
// threads. What each sees of the others is where they were as the stretch of steps began, carried on at their speeds. Cars near
// enough to touch within the stretch are moved step by step together (contact.h), the rest each on its own, so the outcome is the
// same however many threads there are. docs/RACE.md "The grid drives", "Contact".

#include "openac/sim/contact.h"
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
    // The line and the ground outlive it. `threads`: how many work beside the one that calls finish(). `strength`: the
    // drivers' (PaceOptions::strength), the same all race.
    Field(const RacingLine& line, const Ground& ground, int threads, double strength = 1);
    ~Field();
    Field(const Field&) = delete;
    Field& operator=(const Field&) = delete;

    // A car at rest on the ground at `at`, facing `forward`; cars of one spec share its limits and pace. Its number. Before the
    // first start().
    size_t add(std::shared_ptr<const CarSpec> spec, const V3& at, const V3& forward);
    size_t size() const { return cars_.size(); }
    // Every car back on its first place, standing for `hold` seconds from now on. `seed`: who drives them, the same for the same
    // one (0: all alike, without mistakes).
    void reset(double hold = 0, uint32_t seed = 0);
    // They go now (the start), however long they were to stand.
    void go() { hold_ = std::min(hold_, 0.0); }
    // The lights are coming on: those standing bring their engines up (without it, 2 s before the hold is over).
    void ready() { ready_ = true; }

    // Begins to move every car on by `steps` of CarSim::kStep; `player` is seen by the others (null: nobody). Then as many of
    // the player's own steps, each followed by beside(), which moves the cars near enough to touch it and lets them; then
    // finish(), which takes part in the work, before anything else is asked of it.
    void start(int steps, CarSim* player);
    // The air about every car from the next start() on (CarSim::set_wind); between finish() and start().
    void set_wind(const V3& air) {
        for (auto& c : cars_) c->sim.set_wind(air);
    }
    // The road as wet as this from the next start() on (CarSim::set_wet, each 0..1); between finish() and start(). Each kind
    // of car's pace is made again for the grip its tyres keep when that has changed by a step (kWetStep): docs/RACE.md "In
    // the wet".
    void set_wet(double wetness, double water);
    void beside();
    void finish();

    // Cars seen by the drivers as the player's is but moved elsewhere (driving together: the other machines' players, as
    // predicted here), from the next start() on: each one's place, speed and heading, and its size. Not touched here.
    struct Seeing {
        V3 position, velocity, forward;
        double length = 4.4, half = 0.95; // m: nose to tail, and half its width
    };
    void see_also(std::vector<Seeing> cars) {
        if (cars.size() != also_.size()) also_along_.assign(cars.size(), -1);
        also_ = std::move(cars);
    }

    // The cars around the player's, as the last stretch began: for a driver of theirs (Driver::see).
    const std::vector<Other>& player_sees() const { return player_sees_; }

    const CarSim& car(size_t i) const { return cars_[i]->sim; }
    const Driver& driver(size_t i) const { return cars_[i]->driver; }
    int put_back(size_t i) const { return cars_[i]->put_back; } // how often it was, stuck
    // How often another car or the player's hit it at 0.5 m/s or more, and the hardest, m/s.
    int hits(size_t i) const { return cars_[i]->hits; }
    double hardest(size_t i) const { return cars_[i]->hardest; }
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
        const Pace* pace = nullptr;
        V3 at, forward;
        int put_back = 0, hits = 0;
        double hardest = 0;
    };
    struct Seen { // as a stretch begins
        Other as;
        double length = 0;
    };
    PaceOptions pace_options(const CarSpec& spec) const; // a kind's, for the road as wet as it is
    void look();
    void group();
    CarSim& sim(size_t i) { return i < cars_.size() ? cars_[i]->sim : *player_; }
    void step(const std::vector<size_t>& cars, int s); // the s-th of the stretch, the player's own step apart
    void move(const std::vector<size_t>& cars);
    void free(size_t i); // put back on the line if it is stuck
    void work_on();
    void thread();

    const RacingLine& line_;
    const Ground& ground_;
    double strength_ = 1;
    double wetness_ = 0, water_ = 0;
    std::vector<std::unique_ptr<Kind>> kinds_;
    std::vector<std::unique_ptr<Car>> cars_;
    std::vector<Seen> seen_; // (the player's last)
    std::vector<Footprint> prints_;
    std::vector<std::vector<size_t>> groups_; // that may touch within the stretch; the player's number is the cars'
    std::vector<size_t> beside_;              // the player's
    size_t group_count_ = 0;
    std::vector<long> touched_; // for each two: the step they last touched at
    CarSim* player_ = nullptr;
    long taken_ = 0;   // steps before this stretch
    int besides_ = 0;  // of this stretch's, beside()'s
    double player_along_ = -1, hold_ = 0;
    bool ready_ = false; // ready()
    std::vector<Other> player_sees_, sees_;
    std::vector<Seeing> also_;       // see_also()'s, seen after the player (in seen_) and never moved
    std::vector<double> also_along_; // each one's place on the line, kept as the player's is
    std::vector<double> went_; // each one's speed as the last stretch began
    int went_steps_ = 0;       // and its steps
    int steps_ = 0;

    std::vector<std::thread> threads_;
    std::mutex mutex_;
    std::condition_variable go_, done_;
    unsigned stretch_ = 0; // counts up at each start()
    size_t left_ = 0;      // groups not yet moved on
    int busy_ = 0;         // threads in work_on()
    bool quit_ = false;
    std::atomic<size_t> next_{0};
    std::atomic<long long> work_{0}; // ns
};

} // namespace openac::sim
