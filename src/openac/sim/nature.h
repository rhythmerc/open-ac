#pragma once
// What makes one driver unlike another, and one lap unlike the next: their pace, how they wander about the line, and the
// mistakes they make. All of it follows from the seed and the way driven. docs/RACE.md "Each their own".

#include <cstdint>

namespace openac::sim {

struct Nature {
    uint32_t seed = 0;
    double pace = 1;     // the share of the car's speed they take
    double varies = 0;   // how much that changes from one stretch to the next, of it
    double wanders = 0;  // m: how far off the line they get without meaning to
    double errs = 0;     // mistakes for each km
    double starts = 0;   // s after the start before they go
    double revs = 0.6;   // the engine's on the grid, of its limiter: higher, the better they get away
    // Their way among others on a straight (Planner): they go back to the line as a bend comes within its braking at
    // `sets_up` m/s² and `turns_in` m more (lower and more: sooner), and before that are drawn to it by `drifts` of the
    // way (0: they hold where they are across the road).
    double sets_up = 7, turns_in = 40, drifts = 0;
    double seeks = 0; // m more clear road ahead for them to move across to it on a straight (round the back of a queue); 0 never
    double defends = 0; // s: one so close behind is kept from the next bend's inside (Planner); 0 never
    static Nature of(uint32_t seed); // one drawn; the plain one above drives the same lap every time
};

// Those things along the way driven (m, only going up).
class Whims {
public:
    explicit Whims(const Nature& n = {}) : n_(n) {}
    const Nature& nature() const { return n_; }
    void at(double way);

    double speed = 1;     // the share of the pace here: above 1 where they carry too much into a bend
    double off = 0;       // m left of where they mean to be
    bool wrong = false;   // a mistake is being made
    int mistakes = 0;     // so far

private:
    double noise(uint32_t of, double x) const; // -1..1, smooth, a new value at each whole x
    double draw(uint32_t of, uint32_t n) const; // 0..1
    Nature n_;
    double next_ = -1, from_ = 0, to_ = 0, too_fast_ = 0, astray_ = 0; // the next mistake's place, and the one being made
};

} // namespace openac::sim
