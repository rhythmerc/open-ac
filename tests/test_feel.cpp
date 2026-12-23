// The controllers' test signals (feel/test_signal.h).
#include "test_framework.h"

#include "openac/feel/test_signal.h"

#include <algorithm>
#include <cmath>
#include <string>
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

#include "openac/feel/tire_cues.h"
#include "openac/feel/vibration_mix.h"

// The tires' cues: nothing below 0.7 of the peak slip, a quarter at it, full a peak slip past it; on the hand of the
// tire's side; lock-up and wheelspin by the slip along, sliding by a rear tire's across; nothing at rest.
TEST(feel_tire_cues) {
    feel::TireCueSettings s;
    CHECK(feel::limit_cue(0.69, s) == 0.0f && feel::limit_cue(0.71, s) < 0.01f && std::fabs(feel::limit_cue(1, s) - 0.25f) < 1e-6f);
    CHECK(std::fabs(feel::limit_cue(0.85, s) - 0.125f) < 1e-6f && feel::limit_cue(2, s) == 1.0f && feel::limit_cue(5, s) == 1.0f);
    std::array<feel::TireInput, 4> t;
    for (auto& x : t) x.contact = true;
    t[0].peak_x = -2;  // the left front locked
    t[3].peak_x = 1.5; // the right rear spinning
    t[1].peak_y = 3;   // the right front sliding: not a sliding cue
    t[2].peak_y = -2;  // the left rear sliding
    const feel::TireCues c = feel::tire_cues(t, 30, s);
    CHECK(std::fabs(c.lockup[0] - s.lockup * s.lockup_most) < 1e-6f && c.lockup[1] == 0.0f);
    CHECK(c.spin[0] == 0.0f && std::fabs(c.spin[1] - s.spin * s.spin_most * (0.25f + 0.75f * 0.5f)) < 1e-6f);
    CHECK(std::fabs(c.spin_rate[1] - 20.0f) < 1e-6f);
    CHECK(std::fabs(c.slide[0] - s.slide * s.slide_most) < 1e-6f && c.slide[1] == 0.0f);
    const feel::TireCues rest = feel::tire_cues(t, 0.5, s);
    CHECK(rest.lockup[0] == 0.0f && rest.spin[1] == 0.0f && rest.slide[0] == 0.0f);
    t[0].contact = false;
    CHECK(feel::tire_cues(t, 30, s).lockup[0] == 0.0f);
}

namespace {

double band_level(const std::vector<float>& x, double hz, double rate) { // the size of one frequency (Goertzel)
    const double w = 2 * 3.141592653589793 * hz / rate, k = 2 * std::cos(w);
    double a = 0, b = 0;
    for (float v : x) {
        const double c = v + k * a - b;
        b = a, a = c;
    }
    return std::sqrt(a * a + b * b - k * a * b) / double(x.size());
}

std::vector<float> mixed(const feel::MixTargets& t, double rate = 2000, int warm = 200, int n = 4000) {
    feel::VibrationMix m;
    std::vector<float> w(static_cast<size_t>(warm)), x(static_cast<size_t>(n));
    m.render(t, rate, w.data(), warm); // (the targets reached)
    m.render(t, rate, x.data(), n);
    return x;
}

} // namespace

// The mix: silent with nothing to play; each cue in its own band; the push a tone at its frequency and size; the
// targets reached straight across a call; the sum within -1..1 however much is asked.
TEST(feel_vibration_mix) {
    feel::VibrationMix m;
    std::vector<float> x(400, 1.0f);
    m.render({}, 2000, x.data(), 400);
    CHECK(m.quiet() && std::all_of(x.begin(), x.end(), [](float v) { return v == 0.0f; }));
    feel::MixTargets push;
    push.push = 0.1f, push.push_hz = 80;
    const auto p = mixed(push);
    CHECK(std::fabs(*std::max_element(p.begin(), p.end()) - 0.1f) < 0.002f);
    CHECK(band_level(p, 80, 2000) > 10 * band_level(p, 110, 2000));
    feel::VibrationMix ramp;
    std::vector<float> r(2000);
    ramp.render(push, 2000, r.data(), 2000); // from nothing to 0.1 over the second
    CHECK(std::fabs(*std::max_element(r.begin(), r.begin() + 200)) < 0.012f && *std::max_element(r.end() - 100, r.end()) > 0.09f);
    const auto band = [](const std::vector<float>& v) {
        const double l = band_level(v, 110, 2000), s = band_level(v, 220, 2000), d = band_level(v, 400, 2000);
        return l > s && l > d ? 110 : s > d ? 220 : 400;
    };
    feel::MixTargets lockup, spin, slide;
    lockup.lockup = 0.3f, spin.spin = 0.3f, slide.slide = 0.3f;
    CHECK(band(mixed(lockup)) == 110 && band(mixed(spin)) == 220 && band(mixed(slide)) == 400);
    feel::MixTargets all;
    all.push = all.lockup = all.spin = all.slide = 1;
    const auto a = mixed(all);
    CHECK(std::all_of(a.begin(), a.end(), [](float v) { return std::fabs(v) <= 1.0f; }));
    CHECK(*std::max_element(a.begin(), a.end()) > 0.9f);
}

#include "openac/feel/road.h"

// The road: the bumps follow the suspension's quick movement and not its slow (the body's pitch and roll), nothing
// off the ground; their amplitude grows with their size and levels off; a surface's texture at the speed over its
// spacing, nothing at rest or where the surface has none.
TEST(feel_road) {
    const double rate = 500;
    feel::Bumps slow, quick, air;
    float s = 0, q = 0, a = 0;
    for (int i = 0; i < 1000; ++i) {
        const double t = i / rate;
        s = std::max(i > 500 ? s : 0.0f, slow.step(0.5 * std::sin(6.2832 * 1 * t), true, rate));   // 1 Hz
        q = std::max(i > 500 ? q : 0.0f, quick.step(0.5 * std::sin(6.2832 * 40 * t), true, rate)); // 40 Hz
        a = air.step(0.5 * std::sin(6.2832 * 40 * t), false, rate);
    }
    CHECK(q > 0.4f && q < 0.6f && s < 0.02f && a < 1e-6f);
    feel::RoadSettings r;
    CHECK(feel::bumps_amplitude(0, r) == 0.0f);
    CHECK(std::fabs(feel::bumps_amplitude(r.bumps_knee, r) - 0.5f * r.bumps * r.bumps_most) < 1e-6f);
    CHECK(feel::bumps_amplitude(100, r) < r.bumps * r.bumps_most);
    const feel::SurfaceFeel kerb = feel::surface_feel(1, 1.5f, 30, r);
    CHECK(std::fabs(kerb.hz - 20) < 1e-4f && std::fabs(kerb.amplitude - r.surfaces * r.surfaces_most) < 1e-6f);
    CHECK(std::fabs(feel::surface_feel(0.25f, 1.5f, 30, r).amplitude - 0.5f * r.surfaces * r.surfaces_most) < 1e-6f);
    CHECK(feel::bumps_amplitude(0.035f, r) < 0.01f); // the tarmac's ripple
    CHECK(feel::surface_feel(0, 1.5f, 30, r).amplitude == 0.0f && feel::surface_feel(1, 0, 30, r).amplitude == 0.0f);
    CHECK(feel::surface_feel(1, 1.5f, 0.5, r).amplitude == 0.0f);
}

// The mix's road: the bumps played as they are given, a 160 Hz tone their size, fading once they stop coming; only
// kBumpsHeld of them kept waiting; a surface's slow texture as pulses on the same tone, a quick one a tone of its own.
TEST(feel_vibration_mix_road) {
    feel::VibrationMix m;
    std::vector<float> b(100, 0.2f), out(400);
    m.add_bumps(b.data(), 100, 500); // 0.2 s of them
    m.render({}, 2000, out.data(), 360); // 0.18 s
    CHECK(std::fabs(*std::max_element(out.begin() + 40, out.begin() + 360) - 0.2f) < 0.01f);
    CHECK(band_level(std::vector<float>(out.begin(), out.begin() + 360), 160, 2000) > 0.05);
    std::vector<float> after(400);
    m.render({}, 2000, after.data(), 400); // past them: fading
    CHECK(std::fabs(after.back()) < 0.01f);
    feel::VibrationMix held;
    std::vector<float> many(500, 0.1f);
    held.add_bumps(many.data(), 500, 500); // a second's: only the last 0.1 s kept
    std::vector<float> o(400);
    held.render({}, 2000, o.data(), 400);
    CHECK(std::fabs(o[100]) > 0.0f && std::fabs(o[399]) < 0.06f);
    feel::MixTargets slow, quick;
    slow.surface = 0.3f, slow.surface_hz = 20;
    quick.surface = 0.3f, quick.surface_hz = 250;
    const auto ps = mixed(slow), pq = mixed(quick);
    CHECK(band_level(ps, 160, 2000) > 3 * band_level(ps, 250, 2000));
    CHECK(band_level(pq, 250, 2000) > 3 * band_level(pq, 160, 2000));
}

#include "openac/feel/impacts.h"

// A hit: nothing under hit_least; a click growing with the speed, full scale at hit_full (at the middle strength); a
// thump only from the firmer ones, longer the harder; the far hand's share less as the hit is further to the side.
TEST(feel_impacts) {
    const feel::ImpactSettings s;
    const feel::HitFeel none = feel::hit_feel(0.4f, 0, s);
    CHECK(none.click[0] == 0.0f && none.click[1] == 0.0f && none.thump_seconds == 0.0f);
    const feel::HitFeel tap = feel::hit_feel(0.6f, 0, s), firm = feel::hit_feel(3, 0, s), hard = feel::hit_feel(20, 0, s);
    CHECK(tap.click[0] > 0.1f && tap.click[0] < 0.3f && tap.thump_seconds == 0.0f);
    CHECK(firm.click[0] > tap.click[0] && firm.thump[0] > 0 && firm.thump_seconds < hard.thump_seconds);
    CHECK(std::fabs(hard.click[0] - 1) < 1e-5f && std::fabs(hard.thump_seconds - s.thump_long) < 1e-5f);
    CHECK(firm.click[0] == firm.click[1]);
    const feel::HitFeel left = feel::hit_feel(3, 1, s), right = feel::hit_feel(3, -0.5f, s);
    CHECK(left.click[0] == firm.click[0] && std::fabs(left.click[1] - 0.4f * firm.click[0]) < 1e-5f);
    CHECK(right.click[1] == firm.click[1] && std::fabs(right.click[0] - 0.7f * firm.click[1]) < 1e-5f);
    feel::ImpactSettings off = s;
    off.hits = 0;
    CHECK(feel::hit_feel(20, 0, off).click[0] == 0.0f);
    // A scrape: only while touching and sliding past scrape_least, growing to scrape_most × strength.
    CHECK(feel::scrape_feel(false, 10, 0, s).amplitude[0] == 0.0f && feel::scrape_feel(true, 0.3f, 0, s).amplitude[0] == 0.0f);
    const feel::ScrapeFeel slow = feel::scrape_feel(true, 1, 0, s), fast = feel::scrape_feel(true, 30, -1, s);
    CHECK(slow.amplitude[0] > 0 && slow.amplitude[0] < fast.amplitude[1]);
    CHECK(std::fabs(fast.amplitude[1] - s.scrapes * s.scrape_most) < 1e-5f && fast.amplitude[0] < fast.amplitude[1]);
}

// The mix's thump: a 70 Hz tone at its amplitude dying away to a third over its time; the scrape a 250 Hz grind.
TEST(feel_vibration_mix_impacts) {
    feel::VibrationMix m;
    m.thump(0.5f, 0.1f);
    CHECK(!m.quiet());
    std::vector<float> out(1000);
    m.render({}, 2000, out.data(), 1000);
    const auto peak = [&](int from, int to) { return *std::max_element(out.begin() + from, out.begin() + to); };
    CHECK(std::fabs(peak(0, 40) - 0.5f) < 0.03f);                   // (within its first 20 ms)
    CHECK(std::fabs(peak(190, 230) - 0.5f / 3) < 0.03f);            // a third at 0.1 s
    CHECK(band_level(std::vector<float>(out.begin(), out.begin() + 200), 70, 2000) > 0.1);
    CHECK(peak(900, 1000) < 0.01f);
    m.render({}, 2000, out.data(), 200);
    CHECK(m.quiet()); // (under 0.001 by 0.6 s)
    m.thump(0.2f, 0.1f);
    m.thump(0.1f, 1); // (weaker than the one dying away: kept)
    m.render({}, 2000, out.data(), 240);
    CHECK(std::fabs(peak(180, 220) - 0.2f / 3) < 0.02f);
    feel::MixTargets t;
    t.scrape = 0.4f;
    const auto g = mixed(t);
    CHECK(band_level(g, 250, 2000) > 3 * band_level(g, 160, 2000));
}

#include "openac/feel/drivetrain.h"
#include "openac/feel/haptics.h"
#include "openac/sim/car_sim.h"

// The profiles as args.txt carries them: Motion's under the names they always had, Stick's with stick- before them
// (none for the wheel's lock and push); read back as written; a strength without its value not taken.
TEST(feel_haptic_profiles_as_lines) {
    feel::Haptics h;
    CHECK(!h.stick.lock_cue && !h.stick.steer_push && h.stick.lockup_cue > h.motion.lockup_cue);
    h.motion.abs_pulse = false, h.motion.shift_cue = 0.2f;
    h.stick.tire_cues = false, h.stick.hit_cue = 0.75f, h.stick.abs_cue = 0;
    const std::vector<std::string> lines = feel::haptic_args(h);
    const auto has = [&](const char* key) { return std::find(lines.begin(), lines.end(), key) != lines.end(); };
    CHECK(has("--no-abs-pulse") && has("--no-stick-tire-cues") && has("--stick-hit-cue") && has("--lockup-cue"));
    CHECK(!has("--stick-lock-strength") && !has("--no-stick-lock-cue") && !has("--stick-steer-push") && !has("--no-tire-cues"));
    feel::Haptics back;
    for (size_t i = 0; i < lines.size();) {
        const std::string* next = i + 1 < lines.size() ? &lines[i + 1] : nullptr;
        const int took = feel::read_haptic_arg(back, lines[i], next);
        CHECK(took > 0);
        i += size_t(std::max(took, 1));
    }
    CHECK(back == h);
    // An older args.txt's lines: Motion's.
    feel::Haptics old;
    const std::string v = "0.4";
    CHECK(feel::read_haptic_arg(old, "--steer-push", &v) == 2 && old.motion.steer_push_strength == 0.4f);
    CHECK(feel::read_haptic_arg(old, "--no-steer-push", nullptr) == 1 && !old.motion.steer_push);
    CHECK(feel::read_haptic_arg(old, "--hit-cue", nullptr) == 0 && feel::read_haptic_arg(old, "--stick-assist", &v) == 0);
    const std::string big = "3";
    CHECK(feel::read_haptic_arg(old, "--stick-abs-cue", &big) == 2 && old.stick.abs_cue == 1.0f);
}

// The shift kick: from one forward gear to another only, as the clutch takes hold again, firmer under throttle; none
// for the first gear seen, neutral or reverse; none while off (the gear still followed).
TEST(feel_shift_kick) {
    feel::ShiftWatch w;
    feel::ShiftKickSettings s;
    CHECK(w.update(1, 1, 0.12, true, s).amplitude == 0); // (the first seen)
    const feel::ShiftKick up = w.update(2, 1, 0.26, true, s);
    CHECK(std::fabs(up.amplitude - s.strength * s.most) < 1e-6f && up.delay == 0.26);
    CHECK(w.update(2, 1, 0.12, true, s).amplitude == 0); // (no change)
    const feel::ShiftKick coasting = w.update(3, 0, 0.12, true, s);
    CHECK(std::fabs(coasting.amplitude - s.strength * s.most * s.coasting) < 1e-6f);
    CHECK(w.update(0, 1, 0.12, true, s).amplitude == 0 && w.update(1, 1, 0.12, true, s).amplitude == 0);
    CHECK(w.update(-1, 0, 0.12, true, s).amplitude == 0);
    w.update(2, 0, 0.12, true, s);
    CHECK(w.update(3, 1, 0.12, false, s).amplitude == 0 && w.update(4, 1, 0.12, true, s).amplitude > 0);
    s.strength = 0;
    CHECK(w.update(3, 1, 0.12, true, s).amplitude == 0);
}

// The ABS's pulse: as strong as the ABS lets go (all of it from a third of the time), at once; fading over kFall once
// it stops; nothing while off.
TEST(feel_abs_pulse) {
    feel::AbsPulse p;
    feel::AbsPulseSettings s;
    CHECK(p.update(0, 0.028, true, s) == 0);
    CHECK(std::fabs(p.update(feel::AbsPulseSettings::kFull, 0.028, true, s) - s.strength * s.most) < 1e-6f);
    const float half = p.update(0, feel::AbsPulseSettings::kFall / 2, true, s);
    CHECK(std::fabs(half - s.strength * s.most / 2) < 1e-3f);
    CHECK(p.update(0, feel::AbsPulseSettings::kFall, true, s) == 0);
    CHECK(std::fabs(p.update(feel::AbsPulseSettings::kFull / 2, 0.028, true, s) - s.strength * s.most / 2) < 1e-3f);
    CHECK(p.update(1, 0.028, false, s) < s.strength * s.most / 2); // (off: fading, not rising)
}

// The rev limiter's stutter: at once within 50 rpm of the engine's top with the throttle open, held across the engine's
// bounce, gone a tenth of a second or so after; none under it, off the throttle, off, or with no top known.
TEST(feel_rev_limit) {
    feel::RevLimit r;
    feel::RevLimitSettings s;
    const float full = s.strength * s.most;
    CHECK(r.update(6700, 6800, 1, 0.028, true, s) == 0);
    CHECK(r.update(6760, 6800, 0, 0.028, true, s) == 0);
    CHECK(std::fabs(r.update(6760, 6800, 1, 0.028, true, s) - full) < 1e-6f);
    CHECK(std::fabs(r.update(6600, 6800, 1, 0.028, true, s) - full) < 1e-6f); // (bouncing off it)
    const float fading = r.update(6000, 6800, 1, 0.057, true, s);
    CHECK(fading > 0 && fading < full);
    CHECK(r.update(6000, 6800, 1, 0.028, true, s) == 0);
    CHECK(r.update(6800, 6800, 1, 0.028, false, s) == 0 && r.update(6800, 0, 1, 0.028, true, s) == 0);
    feel::VibrationMix m;
    feel::MixTargets t;
    t.limiter = 0.35f;
    std::vector<float> out(2000);
    m.render(t, 2000, out.data(), 100);
    m.render(t, 2000, out.data(), 2000);
    int bursts = 0, still = 100;
    for (const float x : out) {
        if (std::fabs(x) > 0.05f) bursts += still >= 20, still = 0;
        else ++still;
    }
    CHECK(std::abs(bursts - int(feel::VibrationMix::kLimiterPace)) <= 1 && !m.quiet());
}

// The mix's kick: silent until its delay, then a 90 Hz knock at its amplitude gone within a fifth of a second; the
// ABS's pulse kAbsPace knocks a second, each a 120 Hz burst, silent between.
TEST(feel_vibration_mix_drivetrain) {
    feel::VibrationMix m;
    m.kick(0.4f, 0.1);
    CHECK(!m.quiet());
    std::vector<float> out(1000);
    m.render({}, 2000, out.data(), 1000);
    const auto peak = [&](int from, int to) {
        float p = 0;
        for (int i = from; i < to; ++i) p = std::max(p, std::fabs(out[size_t(i)]));
        return p;
    };
    CHECK(peak(0, 199) == 0.0f);                            // (before 0.1 s)
    CHECK(std::fabs(peak(200, 260) - 0.4f) < 0.04f);        // the knock
    CHECK(band_level(std::vector<float>(out.begin() + 200, out.begin() + 300), 90, 2000) > 0.02);
    CHECK(peak(600, 1000) < 0.001f);
    CHECK(m.quiet());
    feel::MixTargets t;
    t.abs = 0.3f;
    const auto a = mixed(t, 2000, 200, 2000); // (a second)
    int knocks = 0;
    bool in = false;
    for (size_t i = 0; i < a.size(); ++i) {
        // A knock: a run of samples over a tenth of its amplitude, apart from the next by a quiet stretch.
        const bool loud = std::fabs(a[i]) > 0.03f;
        bool quiet_ahead = true;
        for (size_t k = i; k < std::min(a.size(), i + 20); ++k) quiet_ahead &= std::fabs(a[k]) <= 0.03f;
        if (loud && !in) ++knocks, in = true;
        else if (in && quiet_ahead) in = false;
    }
    CHECK(std::abs(knocks - int(feel::VibrationMix::kAbsPace)) <= 1);
    CHECK(*std::max_element(a.begin(), a.end()) > 0.25f && *std::max_element(a.begin(), a.end()) <= 0.3f);
    CHECK(band_level(a, 120, 2000) > 2 * band_level(a, 220, 2000));
}
