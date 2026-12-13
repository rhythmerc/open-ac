#include "openac/sound/rain_sound.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace openac::sound {

namespace {

constexpr double kTau = 6.283185307179586;

// A small, fast generator (xorshift), the same numbers for the same seed.
struct Random {
    uint32_t s;
    explicit Random(unsigned seed) : s(seed * 2654435761u + 1u) {}
    uint32_t next() {
        s ^= s << 13, s ^= s >> 17, s ^= s << 5;
        return s;
    }
    double unit() { return double(next() >> 8) * (1.0 / 16777216.0); } // 0..1
    double between(double a, double b) { return a + (b - a) * unit(); }
};

// One side's samples: noise shaped by two one-pole filters (above `low` Hz, below `high`), times `noise`; and drops, each
// a decaying ring at a frequency between f0 and f1 Hz, `rate` a second, their sizes spread over 30 dB, lasting `t0` to
// `t1` seconds (their time constant); `near` a second of louder, lower ones.
struct Recipe {
    double noise = 0, low = 200, high = 6000;
    double rate = 0, f0 = 1000, f1 = 6000, t0 = 0.001, t1 = 0.005;
    double near = 0, near_f0 = 500, near_f1 = 2500, near_t = 0.012;
};

void side(std::vector<double>& out, int rate, const Recipe& r, Random& rng) {
    const size_t n = out.size();
    // The hiss.
    if (r.noise > 0) {
        const double a_low = std::exp(-kTau * r.low / rate), a_high = std::exp(-kTau * r.high / rate);
        double lp = 0, lp2 = 0, hp_in = 0, hp = 0;
        for (size_t i = 0; i < n; ++i) {
            const double w = rng.between(-1, 1);
            lp = w + (lp - w) * a_high, lp2 = lp + (lp2 - lp) * a_high; // below `high`, twice
            hp = a_low * (hp + lp2 - hp_in), hp_in = lp2;                // above `low`
            out[i] += r.noise * hp;
        }
    }
    // The drops: each a sine ringing down.
    const auto drops = [&](double per_second, double f0, double f1, double t0, double t1, double size) {
        const size_t count = size_t(per_second * double(n) / rate);
        for (size_t k = 0; k < count; ++k) {
            const size_t at = size_t(rng.unit() * double(n));
            const double f = f0 * std::pow(f1 / f0, rng.unit()), tau = t0 + (t1 - t0) * rng.unit();
            const double amp = size * std::pow(10.0, -1.5 * rng.unit()); // over 30 dB
            const size_t len = std::min(size_t(5 * tau * rate), n);
            // A damped resonator (two multiplies a sample): y[i] = 2 d cos(w) y[i-1] - d^2 y[i-2].
            const double w = kTau * f / rate, d = std::exp(-1.0 / (tau * rate)), c = 2 * d * std::cos(w), d2 = d * d;
            const double phase = rng.unit() * kTau;
            double y1 = amp * std::sin(phase), y2 = amp * std::sin(phase - w) / d;
            for (size_t i = 0; i < len; ++i) {
                out[(at + i) % n] += y1 * std::min(1.0, double(i) / 8);
                const double y = c * y1 - d2 * y2;
                y2 = y1, y1 = y;
            }
        }
    };
    if (r.rate > 0) drops(r.rate, r.f0, r.f1, r.t0, r.t1, 0.25);
    if (r.near > 0) drops(r.near, r.near_f0, r.near_f1, r.near_t * 0.5, r.near_t * 1.5, 0.6);
}

Recipe recipe(RainLoop kind) {
    Recipe r;
    switch (kind) {
    case RainLoop::Around: // fine drops landing everywhere, a few near
        r.noise = 0.25, r.low = 400, r.high = 7000;
        r.rate = 1800, r.f0 = 1500, r.f1 = 9000, r.t0 = 0.0008, r.t1 = 0.004;
        r.near = 25, r.near_f0 = 700, r.near_f1 = 3000, r.near_t = 0.01;
        break;
    case RainLoop::Roof: // drops on a thin panel: lower, longer, many
        r.noise = 0.35, r.low = 60, r.high = 500;
        r.rate = 700, r.f0 = 250, r.f1 = 1400, r.t0 = 0.008, r.t1 = 0.03;
        break;
    case RainLoop::Tyres: // water thrown up by the tyres: a broad hiss
        r.noise = 1, r.low = 150, r.high = 2500;
        break;
    }
    return r;
}

} // namespace

Clip make_rain_loop(RainLoop kind, double seconds, int rate, unsigned seed) {
    const size_t frames = size_t(std::max(seconds, 0.5) * rate), fade = size_t(0.25 * rate);
    const Recipe r = recipe(kind);
    Random rng(seed * 7919u + unsigned(kind));
    std::vector<double> sides[2];
    double peak = 1e-9;
    for (std::vector<double>& s : sides) {
        s.assign(frames + fade, 0.0);
        side(s, rate, r, rng);
        // Seamless: the part past the end crossfaded into the start, at an even power (the two are unrelated noise).
        for (size_t i = 0; i < fade; ++i) {
            const double t = (double(i) + 0.5) / double(fade);
            s[i] = s[i] * std::sqrt(t) + s[frames + i] * std::sqrt(1 - t);
        }
        s.resize(frames);
        for (double v : s) peak = std::max(peak, std::fabs(v));
    }
    Clip c;
    c.channels = 2, c.rate = rate, c.frames = gt3r::u32(frames);
    c.pcm.resize(frames * 2);
    const double scale = 0.7 * 32767 / peak;
    for (size_t i = 0; i < frames; ++i)
        for (size_t k = 0; k < 2; ++k) c.pcm[i * 2 + k] = gt3r::s16(std::lround(std::clamp(sides[k][i] * scale, -32767.0, 32767.0)));
    return c;
}

RainSound::RainSound(Mixer& mixer, unsigned seed) : mixer_(mixer) {
    const RainLoop kinds[3] = {RainLoop::Around, RainLoop::Roof, RainLoop::Tyres};
    const double lengths[3] = {6, 5, 4};
    for (int k = 0; k < 3; ++k) loops_[k] = std::make_shared<Clip>(make_rain_loop(kinds[k], lengths[k], mixer.rate(), seed));
}

RainSound::~RainSound() { silence(); }

void RainSound::silence() {
    for (int& v : voices_)
        if (v) mixer_.stop(v, 0.3f), v = 0;
}

void RainSound::update(float intensity, float wetness, float speed, bool inside) {
    const auto smooth = [](float a, float b, float x) {
        const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
        return t * t * (3 - 2 * t);
    };
    const float rain = std::sqrt(std::clamp(intensity / 0.5f, 0.0f, 1.6f)); // 1: heavy rain
    const float rolling = smooth(2, 40, speed);
    // The levels: the rain around (inside, through the car: quieter and muffled), the roof (inside only), the tyres.
    float gain[3] = {0.3f * rain * (inside ? 0.35f : 1.0f), inside ? 0.28f * rain : 0.0f, 0.3f * std::clamp(wetness, 0.0f, 1.0f) * rolling * (inside ? 0.5f : 1.0f)};
    const float speeds[3] = {1, 1, 0.75f + 0.5f * std::min(speed, 70.0f) / 70};
    for (int k = 0; k < 3; ++k) {
        if (gain[k] < 1e-3f) {
            if (voices_[k]) mixer_.stop(voices_[k], 1.0f), voices_[k] = 0;
            continue;
        }
        if (!voices_[k] || !mixer_.playing(voices_[k]))
            voices_[k] = mixer_.play(loops_[k], true, double(loops_[k]->frames) * 0.37 * k, gain[k], gain[k], speeds[k], 1.0f);
        else
            mixer_.set(voices_[k], gain[k], gain[k], speeds[k]);
        // Inside, what comes through the car's body: the highs lost.
        std::vector<Filter> f;
        if (inside && k != 1) f.push_back({Filter::LowPass, k == 0 ? 1100.0f : 1500.0f, 0.7071f, 0});
        mixer_.filter(voices_[k], f);
    }
}

} // namespace openac::sound
