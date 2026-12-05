// The controllers' test signals (feel/test_signal.h).
#include "test_framework.h"

#include "openac/feel/test_signal.h"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace openac;

namespace {

std::vector<float> whole(const feel::TestSignal& s, double rate) {
    std::vector<float> v(size_t(feel::length(s, rate)));
    feel::render(s, rate, 0, v.data(), int(v.size()));
    return v;
}

// Upward zero crossings between samples a and b.
int crossings(const std::vector<float>& v, size_t a, size_t b) {
    int n = 0;
    for (size_t i = a + 1; i < b; ++i) n += v[i - 1] < 0 && v[i] >= 0;
    return n;
}

} // namespace

TEST(feel_tone_frequency_amplitude_and_edges) {
    feel::TestSignal s;
    s.hz = 100, s.amplitude = 0.5f, s.seconds = 1;
    const std::vector<float> v = whole(s, 2000);
    CHECK(v.size() == size_t(2000));
    CHECK(crossings(v, 0, v.size()) == 100 - 1); // (the first starts at 0, not crossing up into it)
    float peak = 0;
    for (float x : v) peak = std::max(peak, std::fabs(x));
    CHECK(std::fabs(peak - 0.5f) < 1e-3f);
    CHECK(std::fabs(v.front()) < 1e-6f);
    CHECK(std::fabs(v.back()) < 0.02f); // faded out (its last sample half a millisecond from the end)
}

TEST(feel_signal_in_pieces_is_the_same) {
    feel::TestSignal s;
    s.kind = feel::TestSignal::Kind::Sweep, s.hz = 20, s.to_hz = 500, s.seconds = 2;
    const std::vector<float> v = whole(s, 2000);
    std::vector<float> p(v.size());
    for (size_t at = 0; at < p.size(); at += 37) feel::render(s, 2000, (long long)at, p.data() + at, int(std::min<size_t>(37, p.size() - at)));
    CHECK(v == p);
}

TEST(feel_sweep_rises_in_octaves) {
    feel::TestSignal s;
    s.kind = feel::TestSignal::Kind::Sweep, s.hz = 20, s.to_hz = 320, s.seconds = 4; // four octaves, one a second
    CHECK(std::fabs(feel::frequency_at(s, 1) - 40) < 1e-6);
    CHECK(std::fabs(feel::frequency_at(s, 4) - 320) < 1e-6);
    const std::vector<float> v = whole(s, 4000);
    // The last second (160 to 320 Hz) has about (320 - 160) / ln 2 = 231 cycles.
    CHECK(std::abs(crossings(v, 12000, 16000) - 231) <= 2);
}

TEST(feel_clicks_are_bursts_four_a_second) {
    feel::TestSignal s;
    s.kind = feel::TestSignal::Kind::Clicks, s.hz = 200, s.click_cycles = 2, s.seconds = 1;
    const std::vector<float> v = whole(s, 2000);
    // Each burst 2 cycles of 200 Hz: 10 ms, 20 samples; silence until the next a quarter second later.
    for (int c = 0; c < 4; ++c) {
        float in = 0, out = 0;
        for (int i = 0; i < 20; ++i) in = std::max(in, std::fabs(v[size_t(c * 500 + i)]));
        for (int i = 21; i < 500; ++i) out = std::max(out, std::fabs(v[size_t(c * 500 + i)]));
        CHECK(in > 0.3f);
        CHECK(out == 0.0f);
    }
}
