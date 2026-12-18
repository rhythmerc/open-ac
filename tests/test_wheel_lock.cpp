#include "test_framework.h"

#include "openac/feel/parametric_stream.h"
#include "openac/feel/steering_push.h"
#include "openac/feel/wheel_lock.h"

#include <cmath>
#include <vector>

using openac::feel::ParametricStream;
using openac::feel::StreamFrame;
using openac::feel::StreamTiming;
using openac::feel::WheelLockCue;
using openac::feel::WheelLockFeel;
using openac::feel::WheelLockSettings;

// Turning towards the lock at a steady speed (36 frames a second): nothing before it, however near; one click on
// reaching it; past it, a push on the hand on that side (the other half as much), growing to full.
// Holding still near or past the lock: nothing. Back inside past the rearming degrees, reaching it clicks again.
TEST(wheel_lock_cue) {
    WheelLockSettings s;
    WheelLockCue cue;
    const float lock = 180, dt = 1.0f / 36;
    const auto turn_to = [&](float from, float to, float speed) { // degrees a second; the last frame's feel
        WheelLockFeel last;
        int clicks = 0;
        const float step = (to > from ? 1 : -1) * speed * dt;
        for (float a = from; (to > from) ? a < to : a > to; a += step) {
            last = cue.update(a, lock, true, dt, s);
            clicks += last.click;
        }
        last = cue.update(to, lock, true, dt, s);
        return std::make_pair(last, clicks + int(last.click));
    };
    auto [far, c0] = turn_to(0, 150, 200);
    CHECK(far.amplitude[0] == 0 && far.amplitude[1] == 0 && c0 == 0);
    auto [near, c1] = turn_to(150, 179.5f, 200);
    CHECK(near.amplitude[0] == 0 && near.amplitude[1] == 0 && c1 == 0);
    auto [past, c2] = turn_to(179.5f, 190, 200);
    CHECK(c2 == 1 && past.amplitude[1] > s.lock_amplitude && past.amplitude[1] < 1);
    CHECK(std::fabs(past.amplitude[0] - past.amplitude[1] * s.other_hand) < 1e-6f && past.hz == s.hz);
    auto [deep, c3] = turn_to(190, 180 + s.past_full + 5, 200);
    CHECK(c3 == 0 && std::fabs(deep.amplitude[1] - 1) < 1e-6f);
    // Held still past the lock: fades to nothing within a fraction of a second.
    WheelLockFeel still;
    for (int i = 0; i < 18; ++i) still = cue.update(180 + s.past_full + 5, lock, true, dt, s);
    CHECK(still.amplitude[0] == 0 && still.amplitude[1] == 0 && !still.click);
    // Turning back (away from the lock) is not a push.
    auto [back, c4] = turn_to(200, 178.5f, 100);
    CHECK(back.amplitude[1] == 0 && c4 == 0);
    auto [again, c5] = turn_to(178.5f, 181, 100); // within the rearming degrees: no click
    CHECK(c5 == 0);
    turn_to(181, 170, 100);
    auto [left, c6] = turn_to(-160, -185, 200); // the other way: the left hand
    CHECK(c6 == 1 && left.amplitude[0] > 0 && left.amplitude[1] < left.amplitude[0]);
    // Let go past the lock, take hold again past it: a click (the hands meet the lock anew), and still: nothing else.
    CHECK(cue.update(-200, lock, false, dt, s).amplitude[0] == 0);
    const WheelLockFeel regrab = cue.update(-200, lock, true, dt, s);
    CHECK(regrab.click && regrab.amplitude[0] == 0 && regrab.click_amplitude == 1 && regrab.click_sharpness == 0.5f);
    // Strength scales the click too.
    WheelLockSettings half = s;
    half.strength = 0.5f;
    WheelLockCue other;
    CHECK(other.update(181, lock, true, dt, half).click_amplitude == 0.5f);
}

// A stream fed at 36 frames a second keeps the rules a runtime checks, and its lead: frames start with First (two
// amplitude points, the first at 0, at least the first frame's least long), times never go back, the frequency and
// clicks never past the amplitude's last point, Middle and Last only on a running stream; what is sent stays at least
// two of the runtime's frames ahead of now (it reads one and a half ahead); a click starts a new stream with the click at its start; nothing to feel ends it.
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
        if (running && amp > 0) CHECK(sent_to - (now - start) >= 2 * timing.frame); // past what the runtime reads
        CHECK(running == stream.running());
    }
    CHECK(firsts == 3 && clicks == 2 && lasts == 1 && !stream.running());
}

// The steering's push: the torque's size, on the hand it pushes against (the other a share), whatever the hands do;
// nothing without a torque or with the wheel let go.
TEST(steering_push) {
    using openac::feel::steering_push;
    using openac::feel::SteeringPushFeel;
    using openac::feel::SteeringPushSettings;
    SteeringPushSettings s;
    s.strength = 1;
    const SteeringPushFeel half = steering_push(-4, true, s); // to the left: the right hand
    CHECK(std::fabs(half.amplitude[1] - s.most * 0.5f) < 1e-6f && half.hz == s.hz);
    CHECK(std::fabs(half.amplitude[0] - half.amplitude[1] * s.other_hand) < 1e-6f);
    CHECK(std::fabs(steering_push(-16, true, s).amplitude[1] - s.most) < 1e-6f); // no more past torque_full
    const SteeringPushFeel left = steering_push(6, true, s);                       // to the right: the left hand
    CHECK(left.amplitude[0] > left.amplitude[1] && left.amplitude[0] > half.amplitude[1]);
    CHECK(steering_push(0, true, s).amplitude[1] == 0 && steering_push(-4, false, s).amplitude[1] == 0);
    s.strength = 0.5f;
    CHECK(std::fabs(steering_push(-4, true, s).amplitude[1] - s.most * 0.25f) < 1e-6f);
    // Full at the car's own level (never under torque_full), and lighter by the lightness.
    s.strength = 1;
    CHECK(std::fabs(steering_push(-8, true, s, 16).amplitude[1] - s.most * 0.5f) < 1e-6f);
    CHECK(std::fabs(steering_push(-4, true, s, 4).amplitude[1] - s.most * 0.5f) < 1e-6f);
    CHECK(std::fabs(steering_push(-8, true, s, 0, 0.5f).amplitude[1] - s.most * 0.5f) < 1e-6f);
}

// The push going light past the front tires' grip: nothing taken off up to light_from, `light` taken off from
// light_full; the grip used weighed by load, a tire off the ground left out.
TEST(steering_push_lightness) {
    using namespace openac::feel;
    SteeringPushSettings s;
    CHECK(push_lightness(0.5f, s) == 1 && push_lightness(s.light_from, s) == 1);
    CHECK(std::fabs(push_lightness(1.0f, s) - (1 - s.light * 0.5f)) < 1e-5f);
    CHECK(std::fabs(push_lightness(3.0f, s) - (1 - s.light)) < 1e-6f);
    s.light = 0;
    CHECK(push_lightness(3.0f, s) == 1);
    FrontTire a{true, 3000, 0, 1.2}, b{true, 1000, 0.3, 0.4};
    CHECK(std::fabs(front_grip_used(a, b) - float((3000 * 1.2 + 1000 * 0.5) / 4000)) < 1e-5f);
    b.contact = false;
    CHECK(std::fabs(front_grip_used(a, b) - 1.2f) < 1e-6f);
    a.contact = false;
    CHECK(front_grip_used(a, b) == 0);
}

// The car's torque level: the most smoothed torque while moving within the grip; not while slow or past the grip;
// a spike shorter than the smoothing counts for little.
TEST(car_torque_level) {
    using openac::feel::CarTorqueLevel;
    CarTorqueLevel l;
    for (int i = 0; i < 100; ++i) l.update(12, 0.5f, 20, 0.01);
    CHECK(std::fabs(l.level() - 12) < 0.1f);
    for (int i = 0; i < 100; ++i) l.update(4, 0.5f, 20, 0.01);
    CHECK(std::fabs(l.level() - 12) < 0.1f); // held
    l.reset();
    for (int i = 0; i < 100; ++i) l.update(12, 1.5f, 20, 0.01);
    for (int i = 0; i < 100; ++i) l.update(12, 0.5f, 2, 0.01);
    CHECK(l.level() == 0);
    l.reset();
    for (int i = 0; i < 100; ++i) l.update(6, 0.5f, 20, 0.01);
    l.update(30, 0.5f, 20, 0.01); // one frame's spike
    CHECK(l.level() < 7.5f);
}
