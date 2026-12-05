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
            constexpr double kStrike = 0.0005, kRingDown = 3.0; // s to full; e-folds over the burst (to 5%)
            const double shape = s.click_struck ? std::min(tau / kStrike, 1.0) * std::exp(-kRingDown * tau / d)
                                                : 0.5 * (1 - std::cos(kTwoPi * tau / d));
            // Struck: from its peak (a cosine), so the strike itself is the strongest moment.
            const double wave = s.click_struck ? std::cos(kTwoPi * s.hz * tau) : std::sin(kTwoPi * s.hz * tau);
            v = tau < d ? wave * shape : 0;
            break;
        }
        }
        if (s.kind != TestSignal::Kind::Clicks) v *= std::clamp(std::min(t, seconds - t) / kEdge, 0.0, 1.0);
        out[i] = float(amp * v);
    }
}

ParametricPiece parametric_piece(const TestSignal& s, double from, double to, double step, float sharpness) {
    constexpr double kEdge = 0.005, kPeriod = 0.25; // as render's
    ParametricPiece out;
    const double length = std::max(double(s.seconds), 0.0);
    to = std::min(to, length);
    const bool first = from <= 0;
    from = std::max(from, 0.0);
    if (to <= from && !first) return out;
    std::vector<double> times;
    if (first) times.push_back(0);
    step = std::max(step, 1e-3);
    for (double k = std::floor(from / step) + 1; k * step < to; ++k) times.push_back(k * step);
    for (double e : {kEdge, length - kEdge, to})
        if (e > from && e <= to) times.push_back(e);
    std::sort(times.begin(), times.end());
    times.erase(std::unique(times.begin(), times.end(), [](double a, double b) { return b - a < 1e-6; }), times.end());

    const bool clicks = s.kind == TestSignal::Kind::Clicks, sweep = s.kind == TestSignal::Kind::Sweep;
    const float lo = std::min(s.hz, s.to_hz), hi = std::max(s.hz, s.to_hz);
    for (double t : times) {
        const double edge = std::clamp(std::min(t, length - t) / kEdge, 0.0, 1.0);
        out.amplitude.push_back({t, clicks ? 0.0f : float(edge) * std::clamp(s.amplitude, 0.0f, 1.0f)});
        if (sweep && hi > lo)
            out.frequency.push_back({t, std::clamp((float(frequency_at(s, t)) - lo) / (hi - lo), 0.0f, 1.0f)});
    }
    if (!clicks && !(sweep && hi > lo) && first) out.frequency.push_back({0, 0.5f});
    if (clicks)
        for (double k = std::ceil(from / kPeriod); k * kPeriod < to; ++k)
            if (first || k * kPeriod > from)
                out.clicks.push_back({k * kPeriod, std::clamp(s.amplitude, 0.0f, 1.0f), std::clamp(sharpness, 0.0f, 1.0f)});
    if (!clicks) out.min_hz = sweep ? lo : s.hz, out.max_hz = sweep ? hi : s.hz;
    return out;
}

} // namespace openac::feel
