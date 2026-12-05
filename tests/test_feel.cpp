// The controllers' test signals (feel/test_signal.h).
#include "test_framework.h"

#include "openac/feel/measure.h"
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

// A stream of pieces, as the vibration test sends them, must keep the rules a runtime checks (XR_EXT_haptic_parametric):
// the first piece's amplitude (two points at least) and frequency start at 0; times never go back; clicks strictly
// forward, across pieces too; every value 0..1; the frequency and clicks never past the amplitude's last point.
TEST(feel_parametric_stream) {
    using openac::feel::ParametricPiece;
    using openac::feel::TestSignal;
    for (TestSignal::Kind kind : {TestSignal::Kind::Tone, TestSignal::Kind::Sweep, TestSignal::Kind::Clicks}) {
        TestSignal s;
        s.kind = kind, s.hz = 80, s.to_hz = 400, s.amplitude = 0.7f, s.seconds = 1.3f;
        double from = 0, last_amp = -1, last_freq = -1, last_click = -1;
        int pieces = 0;
        for (double to : {0.12, 0.19, 0.2, 0.47, 0.5, 0.75, 1.0, 1.29, 1.3}) {
            const ParametricPiece p = openac::feel::parametric_piece(s, from, to, 0.01, 0.4f);
            CHECK(!p.amplitude.empty());
            if (pieces == 0) {
                CHECK(p.amplitude.size() >= 2 && p.amplitude[0].seconds == 0);
                CHECK(kind == TestSignal::Kind::Clicks || (!p.frequency.empty() && p.frequency[0].seconds == 0));
                CHECK(kind == TestSignal::Kind::Clicks ? p.min_hz == 0 && p.max_hz == 0 : p.min_hz > 0 && p.max_hz >= p.min_hz);
            }
            for (const auto& a : p.amplitude) {
                CHECK(a.seconds >= last_amp && a.seconds <= to + 1e-9 && a.value >= 0 && a.value <= 1);
                last_amp = a.seconds;
            }
            for (const auto& f : p.frequency) {
                CHECK(f.seconds >= last_freq && f.value >= 0 && f.value <= 1);
                last_freq = f.seconds;
            }
            for (const auto& c : p.clicks) {
                CHECK(c.seconds > last_click && c.amplitude == 0.7f && c.sharpness == 0.4f);
                last_click = c.seconds;
            }
            CHECK(last_freq <= last_amp && last_click <= last_amp);
            CHECK(std::abs(last_amp - std::min(to, double(s.seconds))) < 1e-9); // to its end (a float's seconds)
            from = to, ++pieces;
        }
        if (kind == TestSignal::Kind::Clicks) CHECK(std::abs(last_click - 1.25) < 1e-9); // 0, 0.25 .. 1.25: six
    }
    // A tone's ends: up over the first 5 ms, down to nothing at its end.
    TestSignal tone;
    tone.seconds = 0.5f;
    const ParametricPiece whole = openac::feel::parametric_piece(tone, 0, 0.5, 0.01, 0.5f);
    CHECK(whole.amplitude.front().value == 0 && whole.amplitude.back().value < 1e-6);
    CHECK(whole.frequency.size() == 1 && whole.min_hz == tone.hz && whole.max_hz == tone.hz);
    // A sweep's frequency runs from 0 at its start to 1 at its end (80 to 400 Hz, the range).
    TestSignal sweep;
    sweep.kind = TestSignal::Kind::Sweep, sweep.hz = 80, sweep.to_hz = 400, sweep.seconds = 1;
    const ParametricPiece all = openac::feel::parametric_piece(sweep, 0, 1, 0.01, 0.5f);
    CHECK(std::abs(all.frequency.front().value) < 1e-4 && std::abs(all.frequency.back().value - 1) < 1e-4);
}

// A struck click is at full strength within its first half millisecond and rings down to about 5% by its end.
TEST(feel_struck_click) {
    openac::feel::TestSignal s;
    s.kind = openac::feel::TestSignal::Kind::Clicks, s.hz = 80, s.click_cycles = 2, s.amplitude = 1, s.seconds = 0.25f;
    s.click_struck = true;
    const double rate = 48000;
    std::vector<float> out(static_cast<size_t>(rate * 0.25));
    openac::feel::render(s, rate, 0, out.data(), int(out.size()));
    const auto peak = [&](double from, double to) {
        float m = 0;
        for (long long i = (long long)(from * rate); i < (long long)(to * rate); ++i) m = std::max(m, std::fabs(out[size_t(i)]));
        return m;
    };
    CHECK(peak(0, 0.001) > 0.9f);                       // the strike: at its peak within a millisecond
    CHECK(peak(0.0225, 0.025) < 0.08f);                 // the burst's last 2.5 ms (it lasts 25 ms)
    CHECK(peak(0.0251, 0.25) == 0.0f);                  // then nothing until the next
}

// The measuring run: steps in time order, 0.7 s or more apart, waveforms within the runtime's one-call 4000 samples and
// -1..1; the fitted click three times at the end, only when given. A waveform reads from text: its rate, then samples.
TEST(feel_measure_sequence) {
    const double rate = 2000;
    const auto plain = openac::feel::measure_sequence(rate, {});
    const auto with = openac::feel::measure_sequence(rate, {0.5f, -0.5f, 0.25f});
    CHECK(with.size() == plain.size() + 3 && with.back().what == "fitted click");
    for (size_t i = 0; i < with.size(); ++i) {
        const auto& s = with[i];
        if (i > 0) CHECK(s.at - with[i - 1].at >= 0.7 - 1e-9);
        if (s.kind == openac::feel::MeasureStep::Kind::Waveform) {
            CHECK(!s.samples.empty() && s.samples.size() <= 4000);
            for (float v : s.samples) CHECK(v >= -1 && v <= 1);
        }
    }
    CHECK(openac::feel::measure_length(with) < 30);
    // The mixing run: in order, its waveforms whole in one call, the clicks within the tone.
    const auto mix = openac::feel::mix_sequence(rate);
    int mixed = 0;
    for (size_t i = 0; i < mix.size(); ++i) {
        const auto& s = mix[i];
        if (i > 0) CHECK(s.at - mix[i - 1].at >= 0.7 - 1e-9);
        if (s.kind == openac::feel::MeasureStep::Kind::Mixed) {
            ++mixed;
            CHECK(s.samples.size() <= 4000 && s.clicks.size() == 2 && s.clicks.back() < s.seconds);
            if (i > 0) CHECK(s.at - mix[i - 1].at >= s.seconds + 0.7 - 1e-9);
        }
    }
    CHECK(mixed == 8 && openac::feel::measure_length(mix) < 30);
    double r = 0;
    const auto w = openac::feel::read_waveform("# a click\n2000\n0.5 -0.25\n1.5 # clipped\n", r);
    CHECK(r == 2000 && w.size() == 3 && w[0] == 0.5f && w[1] == -0.25f && w[2] == 1.0f);
    CHECK(openac::feel::read_waveform("2000 x", r).empty() && openac::feel::read_waveform("0 1", r).empty());
}
