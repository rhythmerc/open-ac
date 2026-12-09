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
