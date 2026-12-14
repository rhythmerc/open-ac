#include "openac/sound/rain_sound.h"

#include "openac/light/drops.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

// The physics each sound is made from, and where it comes from, is in docs/RAIN.md "Sound": drop sizes (Marshall and
// Palmer 1948), their fall speeds (Gunn and Kinzer 1949, Atlas et al. 1973's fit), a drop's impact (the force's rise and
// fall over the time the drop takes to flatten, D / v), the bubble it traps on water (Minnaert 1933; its damping and
// rising pitch as van den Doel 2005 models them), a panel's modes, and the tyres' spray on a wet road. The numbers that
// are ours (the loudness of each kind of surface, the mixes) are marked so there.

namespace openac::sound {

namespace gr = gt3r::render;

namespace {

constexpr double kPi = 3.141592653589793, kTau = 2 * kPi;

// A small, fast generator (xorshift), the same numbers for the same seed.
struct Random {
    uint32_t s;
    explicit Random(unsigned seed) : s(seed * 2654435761u + 1u) {
        for (int i = 0; i < 4; ++i) next();
    }
    uint32_t next() {
        s ^= s << 13, s ^= s >> 17, s ^= s << 5;
        return s;
    }
    double unit() { return double(next() >> 8) * (1.0 / 16777216.0); } // 0..1
    double between(double a, double b) { return a + (b - a) * unit(); }
    double exponential(double mean) { return -mean * std::log(1 - unit() * 0.999999); }
};

// --- Rain as drops ---

using light::fall_speed;
using light::mp_lambda;
constexpr double kLargest = light::kLargestDrop;
// Drops landing a second on a square metre with a diameter of `d0` mm and more.
double flux(double rate, double d0) { return light::drops_landing(rate, d0); }
// The least diameter that lets `per_second` drops land a second on `area` m^2 (at least 0.3 mm: smaller ones are too
// faint to count, their part left to the hiss).
double least_size(double rate, double area, double per_second) {
    double lo = 0.3, hi = kLargest;
    if (flux(rate, lo) * area <= per_second) return lo;
    for (int i = 0; i < 40; ++i) {
        const double mid = (lo + hi) / 2;
        (flux(rate, mid) * area > per_second ? lo : hi) = mid;
    }
    return hi;
}
// A drop of `d0` mm and more as they land: N(D) v(D) (more large ones land than hang in the air, being faster).
double drop_size(double rate, double d0, Random& rng) {
    const double lambda = mp_lambda(rate);
    for (;;) {
        const double d = d0 + rng.exponential(1 / lambda);
        if (d < kLargest && rng.unit() * 9.65 < fall_speed(d)) return d;
    }
}

// --- Sound round a circle of time: a loop's frames, each channel ---

// Where a sound goes in a loop: into two of its channels (the same one twice for one alone), each at its gain.
struct Place {
    int a = 0, b = 1;
    float ga = 0.70710678f, gb = 0.70710678f;
};

struct Loop {
    int rate;
    size_t n;
    std::vector<std::vector<float>> side; // each channel's frames
    Loop(int rate_, size_t frames, int channels = 2) : rate(rate_), n(frames), side(size_t(channels), std::vector<float>(frames, 0.0f)) {}
    int channels() const { return int(side.size()); }
    void add(size_t at, size_t i, float v, const Place& p) {
        const size_t k = (at + i) % n;
        side[size_t(p.a)][k] += v * p.ga, side[size_t(p.b)][k] += v * p.gb;
    }
};

// An even-power pan between two channels (0 and 1): 0 all the first, 1 all the second.
Place pan(double p) {
    p = std::clamp(p, 0.0, 1.0);
    return {0, 1, float(std::cos(p * kPi / 2)), float(std::sin(p * kPi / 2))};
}
// One channel alone.
Place only(int channel) { return {channel, channel, 1, 0}; }
// Round four channels a quarter turn apart, `quarters` (0..4) round from the first: shared at an even power between
// the two it lies between.
Place ring(double quarters) {
    const double q = std::fmod(std::max(quarters, 0.0), 4.0);
    const int a = std::min(int(q), 3);
    const double t = q - a;
    return {a, (a + 1) % 4, float(std::cos(t * kPi / 2)), float(std::sin(t * kPi / 2))};
}

// A second-order filter (the widely published forms), run over a circular signal twice so that it ends where it began.
struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    static Biquad make(int kind, double hz, double q, int rate) { // 0 low-pass, 1 high-pass, 2 band-pass (0 dB peak)
        const double w = kTau * std::clamp(hz, 5.0, 0.45 * rate) / rate, c = std::cos(w), alpha = std::sin(w) / (2 * q);
        double b[3], a0 = 1 + alpha;
        if (kind == 0) b[0] = (1 - c) / 2, b[1] = 1 - c, b[2] = (1 - c) / 2;
        else if (kind == 1) b[0] = (1 + c) / 2, b[1] = -(1 + c), b[2] = (1 + c) / 2;
        else b[0] = alpha, b[1] = 0, b[2] = -alpha;
        Biquad f;
        f.b0 = b[0] / a0, f.b1 = b[1] / a0, f.b2 = b[2] / a0, f.a1 = -2 * c / a0, f.a2 = (1 - alpha) / a0;
        return f;
    }
};
void filter_circular(std::vector<float>& x, const Biquad& f) {
    const size_t n = x.size();
    std::vector<float> y(n);
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    for (size_t i = 0; i < 2 * n; ++i) {
        const double in = x[i % n], out = f.b0 * in + f.b1 * x1 + f.b2 * x2 - f.a1 * y1 - f.a2 * y2;
        x2 = x1, x1 = in, y2 = y1, y1 = out;
        if (i >= n) y[i - n] = float(out);
    }
    x.swap(y);
}
void filter_both(Loop& l, int kind, double hz, double q = 0.7071) { // (every channel)
    const Biquad f = Biquad::make(kind, hz, q, l.rate);
    for (std::vector<float>& side : l.side) filter_circular(side, f);
}

double rms(const std::vector<float>& x) {
    double s = 0;
    for (float v : x) s += double(v) * v;
    return std::sqrt(s / double(std::max<size_t>(x.size(), 1)));
}
// The channels' level on average.
double level_of(const Loop& l) {
    double sum = 0;
    for (const std::vector<float>& side : l.side) sum += rms(side);
    return sum / std::max(l.channels(), 1);
}

// A hiss, each side its own, between `low` and `high` Hz, at `level` (rms), swelling and easing slowly (`gusts`: by as
// much as that share) with sines that fit the loop a whole number of times (so it stays seamless).
void hiss(Loop& l, double low, double high, double level, double gusts, Random& rng) {
    Loop h(l.rate, l.n, l.channels());
    for (std::vector<float>& side : h.side)
        for (float& v : side) v = float(rng.between(-1, 1));
    filter_both(h, 1, low), filter_both(h, 0, high), filter_both(h, 0, high);
    const double seconds = double(l.n) / l.rate;
    double f[3], phase[3];
    for (int k = 0; k < 3; ++k) f[k] = std::max(1.0, std::round(rng.between(0.06, 0.35) * seconds)) / seconds, phase[k] = rng.unit() * kTau;
    for (int s = 0; s < l.channels(); ++s) {
        const double scale = level / std::max(rms(h.side[size_t(s)]), 1e-9);
        for (size_t i = 0; i < l.n; ++i) {
            const double t = double(i) / l.rate;
            double swell = 0;
            for (int k = 0; k < 3; ++k) swell += std::sin(kTau * f[k] * t + phase[k] + s * 0.7) / 3;
            l.side[size_t(s)][i] += float(h.side[size_t(s)][i] * scale * (1 + gusts * swell));
        }
    }
}

// A drop's impact on something firm: its force rises as the square root of the time to its peak at 0.2 D / v, then falls
// away to nothing by 2 D / v (Gordillo, Sun and Cheng 2018: the peak 0.85 rho D^2 v^2); what is heard of it, as of a
// firm surface moving with the force, its rate of change: a sharp click and a softer, longer pull back (0.1 to 1 ms for
// rain: bright, to about 10 kHz). `contact` is D / v, seconds; `amp` the click's peak.
void click(Loop& l, size_t at, double amp, double contact, const Place& p) {
    const double peak = 0.2 * contact, end = 2 * contact;
    const size_t len = size_t(std::max(end * l.rate, 3.0)) + 1;
    const auto force = [&](double t) {
        if (t <= 0) return 0.0;
        if (t < peak) return std::sqrt(t / peak);
        if (t >= end) return 0.0;
        return 0.5 * (1 + std::cos(kPi * (t - peak) / (end - peak)));
    };
    // (Its change over a sample, scaled so the rise's step is about 1 whatever the rate: the click's peak `amp`.)
    const double scale = amp / std::max(force(1.0 / l.rate), 1e-6);
    double was = 0;
    for (size_t i = 0; i < len; ++i) {
        const double now = force(double(i + 1) / l.rate);
        l.add(at, i, float(scale * (now - was)), p);
        was = now;
    }
}

// A short burst of noise ringing about `hz` (its band `q`), dying away over `tau` seconds: a splash's crown of fine
// drops, or a panel's dense upper modes.
void burst(Loop& l, size_t at, double amp, double hz, double q, double tau, const Place& p, Random& rng) {
    const Biquad f = Biquad::make(2, hz, q, l.rate);
    const size_t len = size_t(5 * tau * l.rate) + 1;
    const double decay = std::exp(-1 / (tau * l.rate)), rise = 1 / std::max(0.0002 * l.rate, 1.0);
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0, env = 1;
    for (size_t i = 0; i < len; ++i, env *= decay) {
        const double in = rng.between(-1, 1) * env * std::min(1.0, double(i) * rise);
        const double out = f.b0 * in + f.b1 * x1 + f.b2 * x2 - f.a1 * y1 - f.a2 * y2;
        x2 = x1, x1 = in, y2 = y1, y1 = out;
        l.add(at, i, float(amp * out * 2), p);
    }
}

// A bubble trapped by a drop on water, of `radius` m: Minnaert's frequency (3.28 / radius Hz for air in water at the
// surface), damped as van den Doel's model has it (d = 0.13 / r + 0.0072 r^-1.5 a second: a 1 mm bubble rings for about
// 3 ms, a 3 mm one 11 ms), its pitch rising as it rises (f (1 + xi d t), xi 0.1), its phase summed as the pitch moves.
void bubble(Loop& l, size_t at, double amp, double radius, const Place& p) {
    const double f0 = 3.28 / radius;
    if (f0 > 0.45 * l.rate) return;
    const double d = 0.13 / radius + 0.0072 * std::pow(radius, -1.5), rise = 0.1 * d;
    const size_t len = size_t(6 / d * l.rate) + 1;
    double phase = 0;
    for (size_t i = 0; i < len; ++i) {
        const double t = double(i) / l.rate;
        l.add(at, i, float(amp * std::sin(phase) * std::exp(-d * t)), p);
        phase += kTau * f0 * (1 + rise * t) / l.rate;
    }
}

// Somewhere on the ground about the eyes (1.2 m up) between `near` and `far` metres, as many drops a ring as its area:
// how far it is.
double ground_distance(double near, double far, Random& rng) { return std::sqrt(near * near + rng.unit() * (far * far - near * near)); }

// The rain on the ground about the eyes at `rate` mm/h: the drops within 12 m that make the most of it, `budget` a
// second (the largest; the rest too faint to tell apart), on the road (a firm click and a bright crown) and on the
// grass and earth (softer, duller), and the rain farther off as a hiss; each drop in the loop's four channels by its
// way round the eyes, the hiss each channel's own. Ours: two thirds of what is about the eyes firm, the hiss as loud as
// the drops near (beyond 12 m there are as many in each doubling of the distance, each quieter by the distance, part
// hidden).
void around(Loop& l, double rate, double budget, Random& rng) {
    constexpr double kNear = 1.2, kFar = 12;
    const double area = kPi * (kFar * kFar - kNear * kNear);
    const double d0 = least_size(rate, area, budget);
    const size_t count = size_t(std::min(budget, flux(rate, d0) * area) * double(l.n) / l.rate);
    for (size_t k = 0; k < count; ++k) {
        const size_t at = size_t(rng.unit() * double(l.n));
        const double d = drop_size(rate, d0, rng), v = fall_speed(d), r = ground_distance(kNear, kFar, rng);
        const Place at_ = ring(rng.unit() * 4);
        // Its force at the peak goes as m v / (D / v), D^2 v^2: from a 0.5 mm drop to a 4 mm one, about 60 dB.
        const double amp = 2e-4 * d * d * v * v / r, contact = d * 1e-3 / std::max(v, 0.5);
        if (rng.unit() < 0.65) { // the road
            click(l, at, amp, contact, at_);
            burst(l, at, 0.6 * amp, std::clamp(rng.between(2500, 6000) * std::sqrt(2 / d), 1200.0, 9000.0), 1.2, 0.0006 + 0.0005 * d,
                  at_, rng);
        } else { // grass, earth: a slower, softer contact
            click(l, at, 0.4 * amp, contact * 3, at_);
            burst(l, at, 0.3 * amp, rng.between(800, 2500), 0.9, 0.0015, at_, rng);
        }
    }
    const double drops = std::max(level_of(l), 1e-6);
    hiss(l, 250, 5000, drops, 0.25, rng);
    filter_both(l, 1, 120);
}

// Rain on standing water about the eyes, by the drop's size (Medwin, Nystuen and others 1992): 0.8 to 1.1 mm, a weak
// click and then, every time, a louder bubble of about 0.2 mm ringing at 13 to 16 kHz ("type I"); 1.1 to 2.2 mm, the
// click alone; 2.2 mm and more, a loud click and a bubble of 2 to 10 kHz, lower the larger the drop ("type II"). Each
// bubble as loud as its radius to the power 1.5 (van den Doel). A fine hiss of the rest. Ours: how many large drops
// ring (four in five) and the bubbles' loudness against the clicks. Each drop in one of the loop's four channels, the
// quarter of the way round the eyes it lands in.
void puddles(Loop& l, double rate, double budget, Random& rng) {
    constexpr double kNear = 1.2, kFar = 8;
    const double area = kPi * (kFar * kFar - kNear * kNear);
    const double d0 = least_size(rate, area, budget);
    const size_t count = size_t(std::min(budget, flux(rate, d0) * area) * double(l.n) / l.rate);
    for (size_t k = 0; k < count; ++k) {
        const size_t at = size_t(rng.unit() * double(l.n));
        const double d = drop_size(rate, d0, rng), v = fall_speed(d), r = ground_distance(kNear, kFar, rng);
        const Place at_ = only(std::min(int(rng.unit() * 4), 3)); // (each in one channel: their rings too alike shared)
        const double amp = 2e-4 * d * d * v * v / r;
        click(l, at, 0.3 * amp, d * 1e-3 / std::max(v, 0.5), at_);
        const size_t later = size_t(rng.between(0.5e-3, 2e-3) * l.rate); // (the bubble pinched off after the impact)
        if (d >= 0.8 && d <= 1.1) {
            const double radius = rng.between(0.2e-3, 0.25e-3);
            bubble(l, at + later, 2.5 * amp * std::pow(radius / 1e-3, 1.5) / (d * d), radius, at_);
        } else if (d >= 2.2 && rng.unit() < 0.8) {
            const double hz = std::clamp(10000 - (d - 2.2) * 3000 + rng.between(-1000, 1000), 2000.0, 10000.0);
            const double radius = 3.28 / hz;
            bubble(l, at + later, 3 * amp * std::pow(radius / 1e-3, 1.5), radius, at_);
        }
    }
    const double drops = std::max(level_of(l), 1e-6);
    hiss(l, 1200, 9000, 0.4 * drops, 0.15, rng);
    filter_both(l, 1, 150);
}

// The drops on the car's roof (1.8 m^2) at `rate` mm/h, as heard inside, `budget` a second at most (the largest). A
// steel roof is dense with modes above a few hundred hertz (some 0.8 a hertz) and moves there as the force drives it (a
// plate's mobility is even): each drop heard as its impact's click, and a short burst of the panel's upper modes; below
// that a few drum modes (12, 60 to 400 Hz, a loss factor of 0.08: the damping pads and the headliner's) rung by where it
// lands (their shapes there, sin(m pi x) sin(n pi y)). The headliner takes the highs (a low-pass at 4 kHz). Its two
// channels its left and right halves: a drop in each by where across it lands, each mode in both. Ours: the panel's
// numbers are typical of a car's, not one car's (docs/RAIN.md).
void roof(Loop& l, double rate, double budget, Random& rng) {
    constexpr double kRoof = 1.8;
    const double d0 = least_size(rate, kRoof, budget);
    const size_t count = size_t(std::min(budget, flux(rate, d0) * kRoof) * double(l.n) / l.rate);
    struct Hit {
        size_t at;
        double x, y, amp;
    };
    std::vector<Hit> hits;
    hits.reserve(count);
    for (size_t k = 0; k < count; ++k) {
        const size_t at = size_t(rng.unit() * double(l.n));
        const double d = drop_size(rate, d0, rng), v = fall_speed(d);
        const double amp = 1e-3 * d * d * v * v, contact = d * 1e-3 / std::max(v, 0.5);
        const double x = rng.unit(), y = rng.unit();
        hits.push_back({at, x, y, amp});
        const Place p = pan(x);
        click(l, at, 0.5 * amp, contact, p);
        burst(l, at, 0.35 * amp, rng.between(500, 2500), 0.8, 0.002, p, rng);
    }
    constexpr int kModes = 12;
    std::vector<float> drive(l.n);
    for (int k = 0; k < kModes; ++k) {
        const double u = (k + rng.unit()) / kModes;
        const double hz = 60 * std::pow(400.0 / 60, u), eta = 0.08;
        const double m = 1 + k % 3, n = 1 + (k / 3) % 3;
        const double gain = 0.05 * rng.between(0.5, 1.0) * std::min(1.0, hz / 150);
        std::fill(drive.begin(), drive.end(), 0.0f);
        for (const Hit& h : hits) drive[h.at] += float(h.amp * std::sin(m * kPi * h.x) * std::sin(n * kPi * h.y));
        // The mode: a decaying ring (y[i] = 2 R cos w y[i-1] - R^2 y[i-2] + sin w x[i]), twice round the circle.
        const double w = kTau * hz / l.rate, R = std::exp(-kPi * hz * eta / l.rate), c = 2 * R * std::cos(w), r2 = R * R, s = std::sin(w);
        const Place p = pan(rng.between(0.3, 0.7));
        double y1 = 0, y2 = 0;
        for (size_t i = 0; i < 2 * l.n; ++i) {
            const double y = c * y1 - r2 * y2 + s * drive[i % l.n];
            y2 = y1, y1 = y;
            if (i >= l.n) l.add(i - l.n, 0, float(gain * y), p);
        }
    }
    filter_both(l, 0, 4000), filter_both(l, 1, 45);
}

// The glass's areas as the loops are made (a channel each, RainGlass): a windscreen of 1.1 m^2, side windows of 0.4,
// a rear glass of 0.6. Each loop's level is set by what lands on the car's own (RainHeard::glass_drops).
constexpr double kGlassArea[kRainGlass] = {1.1, 0.4, 0.4, 0.6};
// The roof's level from inside, and the windscreen's as made (1.1 m^2 of level ground's drops), in heavy rain (10 mm/h):
// their powers split as their loops' are as made from the same drops (54 to 46 in 100), together the level the roof and
// windscreen had as one sound (0.045). Ours.
constexpr float kRoofLevel = 0.033f, kGlassLevel = 0.0305f;

// The drops on the car's glass at `rate` mm/h as heard inside, `budget` a second a square metre at most (the largest),
// each panel's in its own channel: each a click and a bright tick ringing about 2 kHz (as Farnell's glass), higher on
// the smaller panes (a smaller plate's modes are higher), nothing between them and the ear (a low-pass at 6 kHz). Ours:
// the ticks' rings (1.8 to 2.6 kHz on the windscreen, 2.3 to 3.2 on the side windows, 2.0 to 2.8 on the rear glass).
void glass(Loop& l, double rate, double budget, Random& rng) {
    static constexpr double kRing[kRainGlass][2] = {{1800, 2600}, {2300, 3200}, {2300, 3200}, {2000, 2800}};
    for (int g = 0; g < kRainGlass; ++g) {
        const double area = kGlassArea[g], d0 = least_size(rate, area, budget * area);
        const size_t count = size_t(std::min(budget * area, flux(rate, d0) * area) * double(l.n) / l.rate);
        for (size_t k = 0; k < count; ++k) {
            const size_t at = size_t(rng.unit() * double(l.n));
            const double d = drop_size(rate, d0, rng), v = fall_speed(d);
            const double amp = 1e-3 * d * d * v * v, contact = d * 1e-3 / std::max(v, 0.5);
            click(l, at, 0.5 * amp, contact, only(g));
            burst(l, at, 0.4 * amp, rng.between(kRing[g][0], kRing[g][1]), 2.3, 0.003, only(g), rng);
        }
    }
    filter_both(l, 0, 6000), filter_both(l, 1, 45);
}

// The tyres on a wet road at 30 m/s: the water they throw against the wheel arches and the floor, fine drops landing
// as a crackle (20,000 a second, each a click of 0.04 to 0.15 ms), over a hiss of 1 to 7 kHz (a wet road's tyre noise
// gains most above 1 kHz); or off standing water, a slosh of larger splashes (300 a second, 200 to 1200 Hz) over a
// lower hiss swelling at 3 to 8 Hz. Its two channels the left and right wheels'. Ours: the mixes.
void tyres(Loop& l, bool water, Random& rng) {
    const size_t count = size_t((water ? 300.0 : 20000.0) * double(l.n) / l.rate);
    for (size_t k = 0; k < count; ++k) {
        const size_t at = size_t(rng.unit() * double(l.n));
        const Place p = pan(rng.unit());
        const double amp = rng.exponential(1.0);
        if (water) burst(l, at, 0.05 * amp, rng.between(200, 1200), 0.8, rng.between(0.008, 0.03), p, rng);
        else click(l, at, 0.02 * amp, rng.between(0.04e-3, 0.15e-3), p);
    }
    const double drops = std::max(level_of(l), 1e-6);
    if (water) {
        Loop h(l.rate, l.n, l.channels());
        hiss(h, 100, 1500, drops, 0, rng);
        const double seconds = double(l.n) / l.rate;
        double f[3], phase[3];
        for (int k = 0; k < 3; ++k) f[k] = std::max(1.0, std::round(rng.between(3, 8) * seconds)) / seconds, phase[k] = rng.unit() * kTau;
        for (size_t s = 0; s < l.side.size(); ++s)
            for (size_t i = 0; i < l.n; ++i) {
                double swell = 0;
                for (int k = 0; k < 3; ++k) swell += std::sin(kTau * f[k] * double(i) / l.rate + phase[k] + double(s)) / 3;
                l.side[s][i] += float(h.side[s][i] * (1 + 0.6 * swell));
            }
        filter_both(l, 1, 70);
    } else {
        hiss(l, 1000, 7000, drops, 0.1, rng);
        filter_both(l, 1, 400);
    }
}

// The loudest moments rounded off past `crest` times the level (a near drop's click is far above the rest: left as it
// is, the level the loop can be played at would be set by a few of them). Each channel by its own level.
void limit(Loop& l, double crest) {
    for (std::vector<float>& side : l.side) {
        const double c = std::max(crest * rms(side), 1e-9);
        for (float& v : side) v = float(c * std::tanh(v / c));
    }
}

Clip to_clip(const Loop& l) {
    const int channels = l.channels();
    float peak = 1e-9f;
    for (const std::vector<float>& side : l.side)
        for (float v : side) peak = std::max(peak, std::fabs(v));
    Clip c;
    c.channels = channels, c.rate = l.rate, c.frames = gt3r::u32(l.n);
    c.pcm.resize(l.n * size_t(channels));
    const double scale = 0.9 * 32767 / peak;
    for (size_t i = 0; i < l.n; ++i)
        for (int k = 0; k < channels; ++k)
            c.pcm[i * size_t(channels) + size_t(k)] = gt3r::s16(std::lround(std::clamp(l.side[size_t(k)][i] * scale, -32767.0, 32767.0)));
    return c;
}

float clip_rms(const Clip& c) {
    double s = 0;
    for (gt3r::s16 v : c.pcm) s += double(v) * double(v);
    return float(std::sqrt(s / double(std::max<size_t>(c.pcm.size(), 1))) / 32768.0);
}

float smooth(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

} // namespace

int rain_loop_channels(RainLoop kind) {
    switch (kind) {
    case RainLoop::AroundLight: case RainLoop::AroundHeavy: case RainLoop::Puddles: return 4;
    case RainLoop::GlassLight: case RainLoop::GlassHeavy: return kRainGlass;
    default: return 2;
    }
}

Clip make_rain_loop(RainLoop kind, double seconds, int rate, unsigned seed) {
    Loop l(rate, size_t(std::max(seconds, 0.5) * rate), rain_loop_channels(kind));
    Random rng(seed * 7919u + unsigned(kind) * 104729u);
    switch (kind) {
    case RainLoop::AroundLight: around(l, 2, 1500, rng); break;
    case RainLoop::AroundHeavy: around(l, 16, 5000, rng); break;
    case RainLoop::Puddles: puddles(l, 6, 1500, rng); break;
    case RainLoop::RoofLight: roof(l, 2, 1500, rng); break;
    case RainLoop::RoofHeavy: roof(l, 16, 5000, rng); break;
    case RainLoop::GlassLight: glass(l, 2, 1000, rng); break;
    case RainLoop::GlassHeavy: glass(l, 16, 3000, rng); break;
    case RainLoop::Tyres: tyres(l, false, rng); break;
    case RainLoop::TyresWater: tyres(l, true, rng); break;
    case RainLoop::Count: break;
    }
    limit(l, 8);
    return to_clip(l);
}

Clip make_rain_plink(int index, int rate, unsigned seed) {
    // A large drop (2.5 to 4.5 mm) on a puddle a metre or two away: its click, and its bubble (type II: from index 0's
    // high plink at 8 kHz to the last's lower one at 2 kHz).
    Random rng(seed * 31337u + unsigned(index) * 7u);
    const double t = (index + rng.unit()) / kPlinks;
    Loop l(rate, size_t(0.08 * rate), 1);
    const double d = 2.5 + 2 * t, v = fall_speed(d);
    click(l, 0, 0.3, d * 1e-3 / v, only(0));
    bubble(l, size_t(0.0008 * rate), 1.0, 3.28 / (8000 - 6000 * t), only(0));
    burst(l, 0, 0.15, rng.between(2500, 5000), 1.2, 0.002, only(0), rng);
    return to_clip(l);
}

RainCabin typical_cabin(const gr::Vec3& eyes) {
    RainCabin c;
    // (The roof's part over the head heard most, being nearest: its halves each side of the head, within the roof.)
    c.roof[0] = {std::min(eyes.x + 0.25f, 0.65f), eyes.y + 0.3f, eyes.z}, c.roof[1] = {std::max(eyes.x - 0.25f, -0.65f), eyes.y + 0.3f, eyes.z};
    c.glass[Windscreen] = {0, eyes.y - 0.05f, eyes.z + 0.7f}, c.facing[Windscreen] = gr::normalize({0, 0.82f, 0.57f});
    c.glass[LeftGlass] = {0.72f, eyes.y, eyes.z - 0.15f}, c.facing[LeftGlass] = gr::normalize({0.96f, 0.29f, 0});
    c.glass[RightGlass] = {-0.72f, eyes.y, eyes.z - 0.15f}, c.facing[RightGlass] = gr::normalize({-0.96f, 0.29f, 0});
    c.glass[RearGlass] = {0, eyes.y + 0.05f, eyes.z - 1.4f}, c.facing[RearGlass] = gr::normalize({0, 0.71f, -0.71f});
    for (int g = 0; g < kRainGlass; ++g) c.area[g] = float(kGlassArea[g]);
    c.wheels[0] = {0.75f, eyes.y - 0.75f, eyes.z}, c.wheels[1] = {-0.75f, eyes.y - 0.75f, eyes.z};
    return c;
}

float panel_flux(const gr::Vec3& facing, const gr::Vec3& velocity) {
    constexpr float kFall = 6.5f; // m/s
    return std::max(0.0f, facing.y + gr::dot(velocity, facing) / kFall);
}

void place_cabin(RainHeard& h, const RainCabin& c, const gr::Mat4& car, const gr::Vec3& velocity) {
    h.roofed = c.roofed;
    for (int k = 0; k < 2; ++k) h.roof[k] = car.transform_point(c.roof[k]), h.wheels[k] = car.transform_point(c.wheels[k]);
    for (int g = 0; g < kRainGlass; ++g) {
        h.glass[g] = car.transform_point(c.glass[g]);
        float flux = panel_flux(c.facing[g], velocity);
        // The rear glass in the car's wake: the air's eddies carry some rain onto it still (a tenth of what it takes at
        // rest). Ours.
        if (g == RearGlass) flux = std::max(flux, 0.1f * panel_flux(c.facing[g], {0, 0, 0}));
        h.glass_drops[g] = c.area[g] * flux;
    }
}

gr::Vec3 rain_heard_from(RainLoop kind, int c, const RainHeard& h) {
    static const gr::Vec3 ways[4] = {{0, -1.2f, 6}, {6, -1.2f, 0}, {0, -1.2f, -6}, {-6, -1.2f, 0}};
    c = std::clamp(c, 0, rain_loop_channels(kind) - 1);
    switch (kind) {
    case RainLoop::AroundLight: case RainLoop::AroundHeavy: case RainLoop::Puddles: return ways[c];
    case RainLoop::RoofLight: case RainLoop::RoofHeavy: return h.roof[c] - h.ear.position;
    case RainLoop::GlassLight: case RainLoop::GlassHeavy: return h.glass[c] - h.ear.position;
    default: return h.wheels[c] - h.ear.position;
    }
}

RainSound::RainSound(Mixer& mixer, unsigned seed) : mixer_(mixer), random_(seed * 2246822519u + 3266489917u) {
    const double lengths[kLoops] = {8, 6, 6, 9, 6, 7, 5, 5, 6};
    for (int k = 0; k < kLoops; ++k) {
        const Clip all = make_rain_loop(RainLoop(k), lengths[k], mixer.rate(), seed);
        // Each channel a mono clip of its own, at its own peak.
        for (int c = 0; c < all.channels; ++c) {
            auto clip = std::make_shared<Clip>();
            clip->channels = 1, clip->rate = all.rate, clip->frames = all.frames;
            clip->pcm.resize(all.frames);
            int peak = 1;
            for (size_t i = 0; i < all.frames; ++i) peak = std::max(peak, std::abs(int(all.pcm[i * size_t(all.channels) + size_t(c)])));
            const double scale = 0.9 * 32767 / peak;
            for (size_t i = 0; i < all.frames; ++i)
                clip->pcm[i] = gt3r::s16(std::lround(std::clamp(all.pcm[i * size_t(all.channels) + size_t(c)] * scale, -32767.0, 32767.0)));
            loop_rms_[k][c] = std::max(clip_rms(*clip), 1e-4f);
            loops_[k][c] = std::move(clip);
        }
    }
    for (int k = 0; k < kPlinks; ++k) plinks_.push_back(std::make_shared<Clip>(make_rain_plink(k, mixer.rate(), seed)));
    plink_voices_.reserve(16);
}

RainSound::~RainSound() { silence(); }

void RainSound::silence() {
    for (auto& loop : voices_)
        for (int& v : loop)
            if (v) mixer_.stop(v, 0.3f), v = 0;
    for (const Plink& p : plink_voices_) mixer_.stop(p.voice, 0.05f);
    plink_voices_.clear();
    plink_next_ = 0;
}

void RainSound::update(const RainHeard& h, float seconds) {
    const float rate = light::rain_rate(std::max(h.intensity, 0.0f)), wet = std::clamp(h.wetness, 0.0f, 1.0f);
    const float water = smooth(0.05f, 0.6f, h.water);
    // How loud each is, as an rms of the mix in each ear (0..1). Sound power goes with the rate (as many more drops, of a
    // like spread of sizes), the level with its square root; held closer (to the power 0.35: a drizzle 11 dB under a
    // downpour, not 15), 1 at 10 mm/h (heavy rain). Ours: that and each one's share. A sound of n channels, each heard
    // from its own place, is each channel at 1 / sqrt(n) of it (their powers add).
    const float level = std::pow(rate / 10, 0.35f), open = h.sheltered ? 0.2f : 1.0f;
    // Between the light loop (2 mm/h) and the heavy one (16), by the rate's logarithm, at an even power.
    const float heavy = std::clamp(std::log(std::max(rate, 1e-3f) / 2) / std::log(8.0f), 0.0f, 1.0f);
    const float to_light = std::cos(heavy * 1.5707963f), to_heavy = std::sin(heavy * 1.5707963f);
    // The tyres' spray: as the speed to the power 1.75 (a wet road's tyre noise rises by about 35 dB a tenfold of
    // speed), from rolling at 1 to 4 m/s, at most 2.2 times its level at 30 m/s; higher the faster.
    const float spray = std::min(std::pow(std::max(h.speed, 0.0f) / 30, 1.75f), 2.2f) * smooth(1, 4, h.speed);
    const float pitch = std::clamp(std::sqrt(std::max(h.speed, 1.0f) / 30), 0.6f, 1.35f);
    // In an open car the rain about the eyes is heard as outside, and no roof; its glass (a windscreen) still.
    const bool covered = h.inside && h.roofed;
    const float cabin = h.inside && !h.sheltered ? 1.0f : 0.0f, roofed = h.roofed ? cabin : 0.0f;
    float target[kLoops][kMostChannels] = {};
    for (int c = 0; c < 4; ++c) {
        const float around = 0.035f * level * open * (covered ? 0.15f : 1.0f) / 2;
        target[int(RainLoop::AroundLight)][c] = around * to_light, target[int(RainLoop::AroundHeavy)][c] = around * to_heavy;
        target[int(RainLoop::Puddles)][c] = 0.025f * level * water * open * (covered ? 0.2f : 1.0f) / 2;
    }
    // The roof and the glass from inside: the roof as hard as it rains (level ground's share, at any speed); each glass
    // panel by the drops landing on it (its area and the way it faces the rain coming at the car: the sound's power as
    // their number), at most 9 times the windscreen's as made (1.1 m^2 of level ground's). The windscreen a little quieter
    // with fewer drops on it (just wiped: a drop landing on bare glass clicks, on a drop or a film it also splashes; 2.5
    // dB from bare to wet through, ours by ear, not measured).
    for (int c = 0; c < 2; ++c) {
        const float roof = kRoofLevel * level * roofed * 0.70710678f;
        target[int(RainLoop::RoofLight)][c] = roof * to_light, target[int(RainLoop::RoofHeavy)][c] = roof * to_heavy;
        const float tyres = (h.inside ? 0.6f : 1.0f) * spray * 0.70710678f;
        target[int(RainLoop::Tyres)][c] = 0.022f * wet * tyres, target[int(RainLoop::TyresWater)][c] = 0.028f * water * tyres;
    }
    for (int g = 0; g < kRainGlass; ++g) {
        const float drops = std::sqrt(std::clamp(h.glass_drops[g] / float(kGlassArea[Windscreen]), 0.0f, 9.0f));
        const float bare = g == Windscreen ? 0.75f + 0.25f * std::clamp(h.windscreen_wet, 0.0f, 1.0f) : 1.0f;
        const float glass = kGlassLevel * level * cabin * drops * bare;
        target[int(RainLoop::GlassLight)][g] = glass * to_light, target[int(RainLoop::GlassHeavy)][g] = glass * to_heavy;
    }
    std::vector<Filter> filters;
    for (int k = 0; k < kLoops; ++k) {
        const bool tyre = k == int(RainLoop::Tyres) || k == int(RainLoop::TyresWater);
        const bool panel = k == int(RainLoop::RoofLight) || k == int(RainLoop::RoofHeavy) || k == int(RainLoop::GlassLight) ||
                           k == int(RainLoop::GlassHeavy);
        const float speed = tyre ? pitch : 1.0f;
        // Inside, what comes through the car's body and glass: 15 dB less and the highs lost (the mass law's 6 dB an
        // octave more: a windscreen's loss about 34 dB at 1 kHz, 40 at 2). The tyres' spray comes through the floor
        // and arches, less muffled.
        filters.clear();
        if (h.inside && !panel && (covered || tyre)) filters.push_back({Filter::LowPass, tyre ? 2000.0f : 800.0f, 0.7071f, 0});
        if (h.sheltered && !h.inside && !tyre) filters.push_back({Filter::LowPass, 2500.0f, 0.7071f, 0});
        for (int c = 0; c < rain_loop_channels(RainLoop(k)); ++c) {
            int& voice = voices_[k][c];
            float gain = std::min(target[k][c] * std::max(kind_level[k], 0.0f) / loop_rms_[k][c], 4.0f);
            if (gain < 1e-3f) {
                if (voice) mixer_.stop(voice, 1.0f), voice = 0;
                continue;
            }
            const gr::Vec3 from = rain_heard_from(RainLoop(k), c, h);
            const EarGains e = ear_gains(h.ear, from);
            // A panel nearer the ear louder, as 1 / sqrt(r^2 + a^2): a large panel's level close to it changes less than
            // a small source's would (a 0.3 m for the glass, 0.5 for the roof), 1 at the windscreen's distance from the
            // seat (0.8 m) and at the roof's halves' from a head under its middle; at most twice. Ours.
            if (panel && gr::length(from) > 0) {
                const bool glass = k == int(RainLoop::GlassLight) || k == int(RainLoop::GlassHeavy);
                const float r = gr::length(from), a = glass ? 0.3f : 0.5f, at = glass ? 0.854f : 0.651f;
                gain = std::min(gain * at / std::sqrt(r * r + a * a), 2 * gain);
            }
            if (!voice || !mixer_.playing(voice))
                voice = mixer_.play(loops_[k][c], true, double(loops_[k][c]->frames) * (0.37 * k + 0.23 * c), gain * e.left, gain * e.right,
                                    speed, 1.0f);
            else
                mixer_.set(voice, gain * e.left, gain * e.right, speed);
            mixer_.filter(voice, filters);
        }
    }
    // Drops on puddles within a metre or two, one at a time: as many as the standing water and the rate let fall there,
    // at most 25 a second; outside and in the open only. Each heard from where it landed.
    std::erase_if(plink_voices_, [&](const Plink& p) { return !mixer_.playing(p.voice); });
    for (const Plink& p : plink_voices_) {
        const EarGains e = ear_gains(h.ear, p.toward - (h.ear.position - p.from));
        mixer_.set(p.voice, p.loud * e.left, p.loud * e.right, p.speed);
    }
    const float plinks = covered || h.sheltered ? 0.0f : std::min(25.0f, 14 * water * level);
    const auto unit = [&] {
        random_ = random_ * 1664525u + 1013904223u;
        return float(random_ >> 8) * (1.0f / 16777216.0f);
    };
    if (plinks <= 0) {
        plink_next_ = 0;
        return;
    }
    // (Each the next after a random wait, as drops land: an exponential spread of waits about 1 / their rate.)
    plink_next_ -= std::clamp(seconds, 0.0f, 0.25f);
    while (plink_next_ <= 0) {
        plink_next_ += -std::log(1 - 0.999f * unit()) / plinks;
        if (plink_voices_.size() >= 12) continue;
        const int which = std::min(int(unit() * kPlinks), kPlinks - 1);
        const float way = unit() * 6.2831853f, out = 1 + unit(), u = unit(), loud = 0.07f * (0.2f + 0.8f * u * u) * std::min(level, 1.3f);
        Plink p{0, {out * std::cos(way), -1.2f, out * std::sin(way)}, h.ear.position, loud, 0.9f + 0.25f * unit()};
        const EarGains e = ear_gains(h.ear, p.toward);
        p.voice = mixer_.play(plinks_[size_t(which)], false, 0, loud * e.left, loud * e.right, p.speed);
        plink_voices_.push_back(p);
    }
}

} // namespace openac::sound
