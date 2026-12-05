#include "openac/feel/test_signal.h"

#include <algorithm>
#include <cmath>

namespace openac::feel {

namespace {

constexpr double kTwoPi = 6.283185307179586;
constexpr double kEdge = 0.005;      // tones' and sweeps' rise and fall, s
constexpr double kClickPeriod = 0.25; // a click every this many seconds

} // namespace

long long length(const TestSignal& s, double rate) { return rate > 0 ? (long long)std::ceil(std::max(s.seconds, 0.0f) * rate) : 0; }

double frequency_at(const TestSignal& s, double t) {
    if (s.kind != TestSignal::Kind::Sweep || s.seconds <= 0 || s.hz <= 0 || s.to_hz <= 0) return s.hz;
    return s.hz * std::pow(double(s.to_hz) / s.hz, std::clamp(t / s.seconds, 0.0, 1.0));
}

void render(const TestSignal& s, double rate, long long first, float* out, int count) {
    const long long end = length(s, rate);
    const double seconds = s.seconds, amp = std::clamp(s.amplitude, 0.0f, 1.0f);
    for (int i = 0; i < count; ++i) {
        const long long n = first + i;
        if (n < 0 || n >= end || rate <= 0 || s.hz <= 0) {
            out[i] = 0;
            continue;
        }
        const double t = double(n) / rate;
        double v = 0;
        switch (s.kind) {
        case TestSignal::Kind::Tone:
            v = std::sin(kTwoPi * s.hz * t);
            break;
        case TestSignal::Kind::Sweep: {
            // Evenly in octaves: f(t) = f0 k^(t/T); its phase, the integral, f0 T (k^(t/T) - 1) / ln k.
            const double k = double(std::max(s.to_hz, 1.0f)) / s.hz;
            const double phase = std::fabs(k - 1) < 1e-9 ? s.hz * t : s.hz * seconds * (std::pow(k, t / seconds) - 1) / std::log(k);
            v = std::sin(kTwoPi * phase);
            break;
        }
        case TestSignal::Kind::Clicks: {
            const double tau = std::fmod(t, kClickPeriod), d = std::max(s.click_cycles, 0.5f) / s.hz;
            v = tau < d ? std::sin(kTwoPi * s.hz * tau) * 0.5 * (1 - std::cos(kTwoPi * tau / d)) : 0;
            break;
        }
        }
        if (s.kind != TestSignal::Kind::Clicks) v *= std::clamp(std::min(t, seconds - t) / kEdge, 0.0, 1.0);
        out[i] = float(amp * v);
    }
}

} // namespace openac::feel
