#include "openac/sim/nature.h"

#include <algorithm>
#include <cmath>

namespace openac::sim {

namespace {

constexpr double kStretch = 170, kDrift = 110; // m: over which the pace and the place across the road change

double mixed(uint32_t a, uint32_t b, uint32_t c) {
    uint64_t x = (uint64_t(a) << 32 | b) ^ uint64_t(c) * 0x9E3779B97F4A7C15ull;
    x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9ull, x = (x ^ x >> 27) * 0x94D049BB133111EBull, x ^= x >> 31;
    return double(x >> 11) * 0x1.0p-53;
}

double eased(double x) { return x * x * x * (x * (6 * x - 15) + 10); }

} // namespace

Nature Nature::of(uint32_t seed) {
    Nature n;
    n.seed = seed;
    auto between = [&](uint32_t what, double lo, double hi) { return lo + (hi - lo) * mixed(seed, what, 1); };
    n.pace = between(1, 0.97, 1.0), n.varies = between(2, 0.004, 0.015), n.wanders = between(3, 0.12, 0.45), n.errs = between(4, 0.04, 0.2), n.starts = between(5, 0.15, 0.4), n.revs = between(13, 0.4, 0.8);
    n.sets_up = between(6, 5, 9), n.turns_in = between(7, 25, 70), n.drifts = 0.35 * std::pow(mixed(seed, 8, 1), 2); // (most hold)
    n.seeks = mixed(seed, 9, 1) < 0.25 ? 0 : between(10, 20, 80); // (a quarter never)
    n.defends = mixed(seed, 11, 1) < 0.2 ? 0 : between(12, 0.4, 1.0); // (a fifth never)
    return n;
}

double Whims::draw(uint32_t of, uint32_t n) const { return mixed(n_.seed, of, n + 2); }

double Whims::noise(uint32_t of, double x) const {
    const double i = std::floor(x), s = eased(x - i), a = 2 * draw(of, uint32_t(i)) - 1, b = 2 * draw(of, uint32_t(i) + 1) - 1;
    return a + (b - a) * s;
}

void Whims::at(double way) {
    speed = n_.pace * (1 + n_.varies * noise(10, way / kStretch)), off = n_.wanders * noise(11, way / kDrift), wrong = false;
    if (n_.errs <= 0) return;
    const uint32_t k = uint32_t(mistakes);
    if (next_ < 0) next_ = way + 1000 / n_.errs * -std::log(1 - 0.999 * draw(20, k)) + 300; // (none in the first bends)
    if (way >= next_ && to_ <= from_) {
        // Mostly small; now and then a large one.
        const double how = std::pow(draw(21, k), 2);
        from_ = way, to_ = way + 120 + 130 * draw(22, k);
        too_fast_ = draw(23, k) < 0.6 ? 0.025 + 0.06 * how : 0, astray_ = too_fast_ > 0 ? 0 : (0.6 + 1.2 * how) * (draw(24, k) < 0.5 ? -1 : 1);
    }
    if (to_ <= from_) return;
    if (way >= to_) {
        to_ = from_ = 0, next_ = -1, ++mistakes;
        return;
    }
    const double in = std::min(way - from_, to_ - way) / 40, s = eased(std::clamp(in, 0.0, 1.0));
    speed *= 1 + too_fast_ * s, off += astray_ * s, wrong = true;
}

} // namespace openac::sim
