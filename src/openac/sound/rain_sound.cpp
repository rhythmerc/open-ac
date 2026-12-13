#include "openac/sound/rain_sound.h"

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

// A drop's speed as it lands, m/s, by its diameter in mm (Atlas et al.'s fit to Gunn and Kinzer's measurements).
double fall_speed(double d) { return std::max(0.0, 9.65 - 10.3 * std::exp(-0.6 * d)); }
// Marshall and Palmer: N(D) = 8000 exp(-lambda D) drops per m^3 per mm of diameter, lambda = 4.1 R^-0.21 per mm.
double mp_lambda(double rate) { return 4.1 * std::pow(std::max(rate, 0.05), -0.21); }
constexpr double kLargest = 6; // mm: larger drops break up
// Drops landing a second on a square metre with a diameter of `d0` mm and more: the integral of N(D) v(D).
double flux(double rate, double d0) {
    const double lambda = mp_lambda(rate);
    double sum = 0;
    constexpr double step = 0.01;
    for (double d = d0 + step / 2; d < kLargest; d += step) sum += 8000 * std::exp(-lambda * d) * fall_speed(d) * step;
    return sum;
}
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

// --- Sound round a circle of time: a loop's frames, each side ---

struct Loop {
    int rate;
    size_t n;
    std::vector<float> side[2];
    Loop(int rate_, size_t frames) : rate(rate_), n(frames) { side[0].assign(n, 0), side[1].assign(n, 0); }
    void add(size_t at, size_t i, float v, float left, float right) {
        const size_t k = (at + i) % n;
        side[0][k] += v * left, side[1][k] += v * right;
    }
};

// An even-power pan between the sides: 0 left, 1 right.
void pan(double p, float& left, float& right) {
    p = std::clamp(p, 0.0, 1.0);
    left = float(std::cos(p * kPi / 2)), right = float(std::sin(p * kPi / 2));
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
void filter_both(Loop& l, int kind, double hz, double q = 0.7071) {
    const Biquad f = Biquad::make(kind, hz, q, l.rate);
    filter_circular(l.side[0], f), filter_circular(l.side[1], f);
}

double rms(const std::vector<float>& x) {
    double s = 0;
    for (float v : x) s += double(v) * v;
    return std::sqrt(s / double(std::max<size_t>(x.size(), 1)));
}

// A hiss, each side its own, between `low` and `high` Hz, at `level` (rms), swelling and easing slowly (`gusts`: by as
// much as that share) with sines that fit the loop a whole number of times (so it stays seamless).
void hiss(Loop& l, double low, double high, double level, double gusts, Random& rng) {
    Loop h(l.rate, l.n);
    for (int s = 0; s < 2; ++s)
        for (float& v : h.side[s]) v = float(rng.between(-1, 1));
    filter_both(h, 1, low), filter_both(h, 0, high), filter_both(h, 0, high);
    const double seconds = double(l.n) / l.rate;
    double f[3], phase[3];
    for (int k = 0; k < 3; ++k) f[k] = std::max(1.0, std::round(rng.between(0.06, 0.35) * seconds)) / seconds, phase[k] = rng.unit() * kTau;
    for (int s = 0; s < 2; ++s) {
        const double scale = level / std::max(rms(h.side[s]), 1e-9);
        for (size_t i = 0; i < l.n; ++i) {
            const double t = double(i) / l.rate;
            double swell = 0;
            for (int k = 0; k < 3; ++k) swell += std::sin(kTau * f[k] * t + phase[k] + s * 0.7) / 3;
            l.side[s][i] += float(h.side[s][i] * scale * (1 + gusts * swell));
        }
    }
}

// A drop's impact on something firm: its force rises as the square root of the time to its peak at 0.2 D / v, then falls
// away to nothing by 2 D / v (Gordillo, Sun and Cheng 2018: the peak 0.85 rho D^2 v^2); what is heard of it, as of a
// firm surface moving with the force, its rate of change: a sharp click and a softer, longer pull back (0.1 to 1 ms for
// rain: bright, to about 10 kHz). `contact` is D / v, seconds; `amp` the click's peak.
void click(Loop& l, size_t at, double amp, double contact, float left, float right) {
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
        l.add(at, i, float(scale * (now - was)), left, right);
        was = now;
    }
}

// A short burst of noise ringing about `hz` (its band `q`), dying away over `tau` seconds: a splash's crown of fine
// drops, or a panel's dense upper modes.
void burst(Loop& l, size_t at, double amp, double hz, double q, double tau, float left, float right, Random& rng) {
    const Biquad f = Biquad::make(2, hz, q, l.rate);
    const size_t len = size_t(5 * tau * l.rate) + 1;
    const double decay = std::exp(-1 / (tau * l.rate)), rise = 1 / std::max(0.0002 * l.rate, 1.0);
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0, env = 1;
    for (size_t i = 0; i < len; ++i, env *= decay) {
        const double in = rng.between(-1, 1) * env * std::min(1.0, double(i) * rise);
        const double out = f.b0 * in + f.b1 * x1 + f.b2 * x2 - f.a1 * y1 - f.a2 * y2;
        x2 = x1, x1 = in, y2 = y1, y1 = out;
        l.add(at, i, float(amp * out * 2), left, right);
    }
}

// A bubble trapped by a drop on water, of `radius` m: Minnaert's frequency (3.28 / radius Hz for air in water at the
// surface), damped as van den Doel's model has it (d = 0.13 / r + 0.0072 r^-1.5 a second: a 1 mm bubble rings for about
// 3 ms, a 3 mm one 11 ms), its pitch rising as it rises (f (1 + xi d t), xi 0.1), its phase summed as the pitch moves.
void bubble(Loop& l, size_t at, double amp, double radius, float left, float right) {
    const double f0 = 3.28 / radius;
    if (f0 > 0.45 * l.rate) return;
    const double d = 0.13 / radius + 0.0072 * std::pow(radius, -1.5), rise = 0.1 * d;
    const size_t len = size_t(6 / d * l.rate) + 1;
    double phase = 0;
    for (size_t i = 0; i < len; ++i) {
        const double t = double(i) / l.rate;
        l.add(at, i, float(amp * std::sin(phase) * std::exp(-d * t)), left, right);
        phase += kTau * f0 * (1 + rise * t) / l.rate;
    }
}

// Somewhere on the ground about the eyes (1.2 m up) between `near` and `far` metres, as many drops a ring as its area:
// how far it is.
double ground_distance(double near, double far, Random& rng) { return std::sqrt(near * near + rng.unit() * (far * far - near * near)); }

// The rain on the ground about the eyes at `rate` mm/h: the drops within 12 m that make the most of it, `budget` a
// second (the largest; the rest too faint to tell apart), on the road (a firm click and a bright crown) and on the
// grass and earth (softer, duller), and the rain farther off as a hiss. Ours: two thirds of what is about the eyes
// firm, the hiss as loud as the drops near (beyond 12 m there are as many in each doubling of the distance, each
// quieter by the distance, part hidden).
void around(Loop& l, double rate, double budget, Random& rng) {
    constexpr double kNear = 1.2, kFar = 12;
    const double area = kPi * (kFar * kFar - kNear * kNear);
    const double d0 = least_size(rate, area, budget);
    const size_t count = size_t(std::min(budget, flux(rate, d0) * area) * double(l.n) / l.rate);
    for (size_t k = 0; k < count; ++k) {
        const size_t at = size_t(rng.unit() * double(l.n));
        const double d = drop_size(rate, d0, rng), v = fall_speed(d), r = ground_distance(kNear, kFar, rng);
        float left, right;
        pan(0.5 + 0.5 * std::sin(rng.unit() * kTau), left, right);
        // Its force at the peak goes as m v / (D / v), D^2 v^2: from a 0.5 mm drop to a 4 mm one, about 60 dB.
        const double amp = 2e-4 * d * d * v * v / r, contact = d * 1e-3 / std::max(v, 0.5);
        if (rng.unit() < 0.65) { // the road
            click(l, at, amp, contact, left, right);
            burst(l, at, 0.6 * amp, std::clamp(rng.between(2500, 6000) * std::sqrt(2 / d), 1200.0, 9000.0), 1.2, 0.0006 + 0.0005 * d,
                  left, right, rng);
        } else { // grass, earth: a slower, softer contact
            click(l, at, 0.4 * amp, contact * 3, left, right);
            burst(l, at, 0.3 * amp, rng.between(800, 2500), 0.9, 0.0015, left, right, rng);
        }
    }
    const double drops = std::max(0.5 * (rms(l.side[0]) + rms(l.side[1])), 1e-6);
    hiss(l, 250, 5000, drops, 0.25, rng);
    filter_both(l, 1, 120);
}

// Rain on standing water about the eyes, by the drop's size (Medwin, Nystuen and others 1992): 0.8 to 1.1 mm, a weak
// click and then, every time, a louder bubble of about 0.2 mm ringing at 13 to 16 kHz ("type I"); 1.1 to 2.2 mm, the
// click alone; 2.2 mm and more, a loud click and a bubble of 2 to 10 kHz, lower the larger the drop ("type II"). Each
// bubble as loud as its radius to the power 1.5 (van den Doel). A fine hiss of the rest. Ours: how many large drops
// ring (four in five) and the bubbles' loudness against the clicks.
void puddles(Loop& l, double rate, double budget, Random& rng) {
    constexpr double kNear = 1.2, kFar = 8;
    const double area = kPi * (kFar * kFar - kNear * kNear);
    const double d0 = least_size(rate, area, budget);
    const size_t count = size_t(std::min(budget, flux(rate, d0) * area) * double(l.n) / l.rate);
    for (size_t k = 0; k < count; ++k) {
        const size_t at = size_t(rng.unit() * double(l.n));
        const double d = drop_size(rate, d0, rng), v = fall_speed(d), r = ground_distance(kNear, kFar, rng);
        float left, right;
        pan(0.5 + 0.5 * std::sin(rng.unit() * kTau), left, right);
        const double amp = 2e-4 * d * d * v * v / r;
        click(l, at, 0.3 * amp, d * 1e-3 / std::max(v, 0.5), left, right);
        const size_t later = size_t(rng.between(0.5e-3, 2e-3) * l.rate); // (the bubble pinched off after the impact)
        if (d >= 0.8 && d <= 1.1) {
            const double radius = rng.between(0.2e-3, 0.25e-3);
            bubble(l, at + later, 2.5 * amp * std::pow(radius / 1e-3, 1.5) / (d * d), radius, left, right);
        } else if (d >= 2.2 && rng.unit() < 0.8) {
            const double hz = std::clamp(10000 - (d - 2.2) * 3000 + rng.between(-1000, 1000), 2000.0, 10000.0);
            const double radius = 3.28 / hz;
            bubble(l, at + later, 3 * amp * std::pow(radius / 1e-3, 1.5), radius, left, right);
        }
    }
    const double drops = std::max(0.5 * (rms(l.side[0]) + rms(l.side[1])), 1e-6);
    hiss(l, 1200, 9000, 0.4 * drops, 0.15, rng);
    filter_both(l, 1, 150);
}

// The drops on the car's roof (1.8 m^2) and windscreen (1.1 m^2) at `rate` mm/h, as heard inside. A steel roof is
// dense with modes above a few hundred hertz (some 0.8 a hertz) and moves there as the force drives it (a plate's
// mobility is even): each drop heard as its impact's click, and a short burst of the panel's upper modes; below that a
// few drum modes (12, 60 to 400 Hz, a loss factor of 0.08: the damping pads and the headliner's) rung by where it lands
// (their shapes there, sin(m pi x) sin(n pi y)). Each drop on the glass ticks brighter, from ahead, ringing about 2
// kHz. The headliner takes the highs (a low-pass at 4 kHz). Ours: the panel's numbers are typical of a car's, not one
// car's (docs/RAIN.md).
void roof(Loop& l, double rate, double budget, Random& rng) {
    constexpr double kRoof = 1.8, kGlass = 1.1;
    const double d0 = least_size(rate, kRoof + kGlass, budget);
    const size_t count = size_t(std::min(budget, flux(rate, d0) * (kRoof + kGlass)) * double(l.n) / l.rate);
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
        if (rng.unit() < kRoof / (kRoof + kGlass)) {
            const double x = rng.unit(), y = rng.unit();
            hits.push_back({at, x, y, amp});
            float left, right;
            pan(0.2 + 0.6 * x, left, right);
            click(l, at, 0.5 * amp, contact, left, right);
            burst(l, at, 0.35 * amp, rng.between(500, 2500), 0.8, 0.002, left, right, rng);
        } else { // the windscreen, ahead and across
            float left, right;
            pan(rng.between(0.25, 0.75), left, right);
            click(l, at, 0.5 * amp, contact, left, right);
            burst(l, at, 0.4 * amp, rng.between(1800, 2600), 2.3, 0.003, left, right, rng);
        }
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
        float left, right;
        pan(rng.between(0.3, 0.7), left, right);
        double y1 = 0, y2 = 0;
        for (size_t i = 0; i < 2 * l.n; ++i) {
            const double y = c * y1 - r2 * y2 + s * drive[i % l.n];
            y2 = y1, y1 = y;
            if (i >= l.n) l.add(i - l.n, 0, float(gain * y), left, right);
        }
    }
    filter_both(l, 0, 4000), filter_both(l, 1, 45);
}

// The tyres on a wet road at 30 m/s: the water they throw against the wheel arches and the floor, fine drops landing
// as a crackle (20,000 a second, each a click of 0.04 to 0.15 ms), over a hiss of 1 to 7 kHz (a wet road's tyre noise
// gains most above 1 kHz); or off standing water, a slosh of larger splashes (300 a second, 200 to 1200 Hz) over a
// lower hiss swelling at 3 to 8 Hz. Ours: the mixes.
void tyres(Loop& l, bool water, Random& rng) {
    const size_t count = size_t((water ? 300.0 : 20000.0) * double(l.n) / l.rate);
    for (size_t k = 0; k < count; ++k) {
        const size_t at = size_t(rng.unit() * double(l.n));
        float left, right;
        pan(rng.unit(), left, right);
        const double amp = rng.exponential(1.0);
        if (water) burst(l, at, 0.05 * amp, rng.between(200, 1200), 0.8, rng.between(0.008, 0.03), left, right, rng);
        else click(l, at, 0.02 * amp, rng.between(0.04e-3, 0.15e-3), left, right);
    }
    const double drops = std::max(0.5 * (rms(l.side[0]) + rms(l.side[1])), 1e-6);
    if (water) {
        Loop h(l.rate, l.n);
        hiss(h, 100, 1500, drops, 0, rng);
        const double seconds = double(l.n) / l.rate;
        double f[3], phase[3];
        for (int k = 0; k < 3; ++k) f[k] = std::max(1.0, std::round(rng.between(3, 8) * seconds)) / seconds, phase[k] = rng.unit() * kTau;
        for (int s = 0; s < 2; ++s)
            for (size_t i = 0; i < l.n; ++i) {
                double swell = 0;
                for (int k = 0; k < 3; ++k) swell += std::sin(kTau * f[k] * double(i) / l.rate + phase[k] + s) / 3;
                l.side[s][i] += float(h.side[s][i] * (1 + 0.6 * swell));
            }
        filter_both(l, 1, 70);
    } else {
        hiss(l, 1000, 7000, drops, 0.1, rng);
        filter_both(l, 1, 400);
    }
}

// The loudest moments rounded off past `crest` times the level (a near drop's click is far above the rest: left as it
// is, the level the loop can be played at would be set by a few of them).
void limit(Loop& l, double crest) {
    const double level = 0.5 * (rms(l.side[0]) + rms(l.side[1])), c = std::max(crest * level, 1e-9);
    for (std::vector<float>& side : l.side)
        for (float& v : side) v = float(c * std::tanh(v / c));
}

Clip to_clip(const Loop& l, int channels) {
    float peak = 1e-9f;
    for (int s = 0; s < channels; ++s)
        for (float v : l.side[s]) peak = std::max(peak, std::fabs(v));
    Clip c;
    c.channels = channels, c.rate = l.rate, c.frames = gt3r::u32(l.n);
    c.pcm.resize(l.n * size_t(channels));
    const double scale = 0.9 * 32767 / peak;
    for (size_t i = 0; i < l.n; ++i)
        for (int k = 0; k < channels; ++k)
            c.pcm[i * size_t(channels) + size_t(k)] = gt3r::s16(std::lround(std::clamp(l.side[k][i] * scale, -32767.0, 32767.0)));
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

float rain_rate(float intensity) { return 40 * intensity * intensity; }

Clip make_rain_loop(RainLoop kind, double seconds, int rate, unsigned seed) {
    Loop l(rate, size_t(std::max(seconds, 0.5) * rate));
    Random rng(seed * 7919u + unsigned(kind) * 104729u);
    switch (kind) {
    case RainLoop::AroundLight: around(l, 2, 1500, rng); break;
    case RainLoop::AroundHeavy: around(l, 16, 5000, rng); break;
    case RainLoop::Puddles: puddles(l, 6, 1500, rng); break;
    case RainLoop::RoofLight: roof(l, 2, 2500, rng); break;
    case RainLoop::RoofHeavy: roof(l, 16, 8000, rng); break;
    case RainLoop::Tyres: tyres(l, false, rng); break;
    case RainLoop::TyresWater: tyres(l, true, rng); break;
    case RainLoop::Count: break;
    }
    limit(l, 8);
    return to_clip(l, 2);
}

Clip make_rain_plink(int index, int rate, unsigned seed) {
    // A large drop (2.5 to 4.5 mm) on a puddle a metre or two away: its click, and its bubble (type II: from index 0's
    // high plink at 8 kHz to the last's lower one at 2 kHz).
    Random rng(seed * 31337u + unsigned(index) * 7u);
    const double t = (index + rng.unit()) / kPlinks;
    Loop l(rate, size_t(0.08 * rate));
    const double d = 2.5 + 2 * t, v = fall_speed(d);
    click(l, 0, 0.3, d * 1e-3 / v, 1, 0);
    bubble(l, size_t(0.0008 * rate), 1.0, 3.28 / (8000 - 6000 * t), 1, 0);
    burst(l, 0, 0.15, rng.between(2500, 5000), 1.2, 0.002, 1, 0, rng);
    return to_clip(l, 1);
}

RainSound::RainSound(Mixer& mixer, unsigned seed) : mixer_(mixer), random_(seed * 2246822519u + 3266489917u) {
    const double lengths[kLoops] = {9, 7, 8, 11, 6, 5, 6};
    for (int k = 0; k < kLoops; ++k) {
        auto clip = std::make_shared<Clip>(make_rain_loop(RainLoop(k), lengths[k], mixer.rate(), seed));
        loop_rms_[k] = std::max(clip_rms(*clip), 1e-4f);
        loops_[k] = std::move(clip);
    }
    for (int k = 0; k < kPlinks; ++k) plinks_.push_back(std::make_shared<Clip>(make_rain_plink(k, mixer.rate(), seed)));
}

RainSound::~RainSound() { silence(); }

void RainSound::silence() {
    for (int& v : voices_)
        if (v) mixer_.stop(v, 0.3f), v = 0;
    for (int v : plink_voices_) mixer_.stop(v, 0.05f);
    plink_voices_.clear();
    plink_next_ = 0;
}

void RainSound::update(const RainHeard& h, float seconds) {
    const float rate = rain_rate(std::max(h.intensity, 0.0f)), wet = std::clamp(h.wetness, 0.0f, 1.0f);
    const float water = smooth(0.05f, 0.6f, h.water);
    // How loud each is, as an rms of the mix (0..1). Sound power goes with the rate (as many more drops, of a like
    // spread of sizes), the level with its square root; held closer (to the power 0.35: a drizzle 11 dB under a
    // downpour, not 15), 1 at 10 mm/h (heavy rain). Ours: that and each one's share.
    const float level = std::pow(rate / 10, 0.35f), open = h.sheltered ? 0.2f : 1.0f;
    // Between the light loop (2 mm/h) and the heavy one (16), by the rate's logarithm, at an even power.
    const float heavy = std::clamp(std::log(std::max(rate, 1e-3f) / 2) / std::log(8.0f), 0.0f, 1.0f);
    const float to_light = std::cos(heavy * 1.5707963f), to_heavy = std::sin(heavy * 1.5707963f);
    // The tyres' spray: as the speed to the power 1.75 (a wet road's tyre noise rises by about 35 dB a tenfold of
    // speed), from rolling at 1 to 4 m/s, at most 2.2 times its level at 30 m/s; higher the faster.
    const float spray = std::min(std::pow(std::max(h.speed, 0.0f) / 30, 1.75f), 2.2f) * smooth(1, 4, h.speed);
    const float pitch = std::clamp(std::sqrt(std::max(h.speed, 1.0f) / 30), 0.6f, 1.35f);
    const float inside = h.inside ? 1.0f : 0.0f;
    float target[kLoops] = {};
    target[int(RainLoop::AroundLight)] = 0.035f * level * to_light * open * (h.inside ? 0.15f : 1.0f);
    target[int(RainLoop::AroundHeavy)] = 0.035f * level * to_heavy * open * (h.inside ? 0.15f : 1.0f);
    target[int(RainLoop::Puddles)] = 0.025f * level * water * open * (h.inside ? 0.2f : 1.0f);
    target[int(RainLoop::RoofLight)] = 0.045f * level * to_light * inside * (h.sheltered ? 0.0f : 1.0f);
    target[int(RainLoop::RoofHeavy)] = 0.045f * level * to_heavy * inside * (h.sheltered ? 0.0f : 1.0f);
    target[int(RainLoop::Tyres)] = 0.022f * wet * spray * (h.inside ? 0.6f : 1.0f);
    target[int(RainLoop::TyresWater)] = 0.028f * water * spray * (h.inside ? 0.6f : 1.0f);
    for (int k = 0; k < kLoops; ++k) {
        const float gain = std::min(target[k] / loop_rms_[k], 4.0f);
        const bool tyre = k == int(RainLoop::Tyres) || k == int(RainLoop::TyresWater);
        const float speed = tyre ? pitch : 1.0f;
        if (gain < 1e-3f) {
            if (voices_[k]) mixer_.stop(voices_[k], 1.0f), voices_[k] = 0;
            continue;
        }
        if (!voices_[k] || !mixer_.playing(voices_[k]))
            voices_[k] = mixer_.play(loops_[k], true, double(loops_[k]->frames) * 0.37 * k, gain, gain, speed, 1.0f);
        else
            mixer_.set(voices_[k], gain, gain, speed);
        // Inside, what comes through the car's body and glass: 15 dB less and the highs lost (the mass law's 6 dB an
        // octave more: a windscreen's loss about 34 dB at 1 kHz, 40 at 2). The tyres' spray comes through the floor
        // and arches, less muffled.
        std::vector<Filter> f;
        const bool roof = k == int(RainLoop::RoofLight) || k == int(RainLoop::RoofHeavy);
        if (h.inside && !roof) f.push_back({Filter::LowPass, tyre ? 2000.0f : 800.0f, 0.7071f, 0});
        if (h.sheltered && !h.inside && !tyre) f.push_back({Filter::LowPass, 2500.0f, 0.7071f, 0});
        mixer_.filter(voices_[k], f);
    }
    // Drops on puddles within a metre or two, one at a time: as many as the standing water and the rate let fall there,
    // at most 25 a second; outside and in the open only.
    std::erase_if(plink_voices_, [&](int v) { return !mixer_.playing(v); });
    const float plinks = h.inside || h.sheltered ? 0.0f : std::min(25.0f, 14 * water * level);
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
        const float side = unit(), u = unit(), loud = 0.07f * (0.2f + 0.8f * u * u) * std::min(level, 1.3f);
        const float left = loud * std::cos(side * 1.5707963f), right = loud * std::sin(side * 1.5707963f);
        plink_voices_.push_back(mixer_.play(plinks_[size_t(which)], false, 0, left, right, 0.9f + 0.25f * unit()));
    }
}

} // namespace openac::sound
