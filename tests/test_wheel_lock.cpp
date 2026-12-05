#include "test_framework.h"

#include "openac/feel/parametric_stream.h"
#include "openac/feel/wheel_lock.h"

#include <cmath>
#include <vector>

using openac::feel::ParametricStream;
using openac::feel::StreamFrame;
using openac::feel::StreamTiming;
using openac::feel::WheelLockCue;
using openac::feel::WheelLockFeel;
using openac::feel::WheelLockSettings;

// Nothing far from the lock; the warning rising over its last degrees; one click on reaching it (either way), none
// while past it or just back inside, again once back past the rearming degrees; past it, growing to full.
TEST(wheel_lock_cue) {
    WheelLockSettings s;
    WheelLockCue cue;
    const float lock = 180;
    CHECK(cue.update(0, lock, true, s).amplitude == 0);
    CHECK(cue.update(150, lock, true, s).amplitude == 0); // 30 degrees before: before the warning
    const WheelLockFeel near = cue.update(170, lock, true, s), nearer = cue.update(178, lock, true, s);
    CHECK(near.amplitude > 0 && nearer.amplitude > near.amplitude && nearer.amplitude < s.warning_amplitude);
    CHECK(!near.click && !nearer.click && near.hz == s.warning_hz);
    const WheelLockFeel at = cue.update(180.5f, lock, true, s);
    CHECK(at.click && at.click_amplitude == 1 && at.click_sharpness == 0.5f);
    CHECK(std::fabs(at.amplitude - s.past_amplitude) < 0.02f && at.hz == s.past_hz);
    CHECK(!cue.update(190, lock, true, s).click);
    CHECK(std::fabs(cue.update(180 + s.past_full + 10, lock, true, s).amplitude - 1) < 1e-6f);
    CHECK(!cue.update(178.5f, lock, true, s).click && !cue.update(180.2f, lock, true, s).click); // within the rearming
    cue.update(170, lock, true, s);
    CHECK(cue.update(-181, lock, true, s).click); // the other way
    // Let go past the lock, take hold again past it: a click (the hands meet the lock anew).
    CHECK(cue.update(200, lock, false, s).amplitude == 0);
    CHECK(cue.update(200, lock, true, s).click);
    // Strength scales it all.
    WheelLockSettings half = s;
    half.strength = 0.5f;
    WheelLockCue other;
    const WheelLockFeel h = other.update(181, lock, true, half);
    CHECK(h.click_amplitude == 0.5f && std::fabs(h.amplitude - 0.5f * at.amplitude) < 0.02f);
}

// A stream fed at 36 frames a second keeps the rules a runtime checks, and its lead: frames start with First (two
// amplitude points, the first at 0, at least the first frame's least long), times never go back, the frequency and
// clicks never past the amplitude's last point, Middle and Last only on a running stream; what is sent stays at least
// a frame ahead of now; a click starts a new stream with the click at its start; nothing to feel ends it.
TEST(parametric_stream_rules) {
    const StreamTiming timing{0.036, 0.072};
    ParametricStream stream;
    bool running = false;
    double start = 0, last_amp = 0, last_freq = 0, sent_to = 0;
    int firsts = 0, lasts = 0, clicks = 0;
    for (int i = 0; i < 400; ++i) {
        const double now = 10 + i / 36.0;
        // 0 for 1 s, a rise for 3 s, a click at 2 s and 3 s, steady, 0 from 7 s.
        const double t = i / 36.0;
        const float amp = t < 1 ? 0 : t < 4 ? float((t - 1) / 3) : t < 7 ? 1.0f : 0;
        const bool click = i == 72 || i == 108;
        const auto f = stream.update(now, amp, 80 + 40 * float(t / 11), click, 1, 0.5f, timing, 55, 200);
        if (f) {
            const auto& p = f->piece;
            CHECK(!p.amplitude.empty());
            for (const auto& a : p.amplitude) CHECK(a.value >= 0 && a.value <= 1);
            for (const auto& fq : p.frequency) CHECK(fq.value >= 0 && fq.value <= 1);
            if (f->type == StreamFrame::Type::First) {
                ++firsts, running = true, start = now, last_amp = last_freq = 0;
                CHECK(p.amplitude.size() >= 2 && p.amplitude[0].seconds == 0);
                CHECK(!p.frequency.empty() && p.frequency[0].seconds == 0);
                CHECK(p.amplitude.back().seconds >= timing.first);
                CHECK(p.min_hz == 55 && p.max_hz == 200);
                CHECK(click == !p.clicks.empty());
                if (click) {
                    ++clicks;
                    CHECK(p.clicks[0].seconds == 0);
                }
            } else {
                CHECK(running && p.clicks.empty() && p.min_hz == 0 && p.max_hz == 0);
                if (f->type == StreamFrame::Type::Last) ++lasts, running = false;
            }
            for (const auto& a : p.amplitude) {
                CHECK(a.seconds >= last_amp);
                last_amp = a.seconds;
            }
            for (const auto& fq : p.frequency) {
                CHECK(fq.seconds >= last_freq);
                last_freq = fq.seconds;
            }
            CHECK(last_freq <= last_amp);
            sent_to = last_amp;
        }
        if (running && amp > 0) CHECK(sent_to - (now - start) >= timing.frame - 1e-9);
        CHECK(running == stream.running());
    }
    CHECK(firsts == 3 && clicks == 2 && lasts == 1 && !stream.running());
}
