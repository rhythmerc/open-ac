#include "controller_feel.h"

#if GT3R_XR

#include "base/log.h"

#include <SDL3/SDL.h>

#include <algorithm>

#include <vector>

namespace openac::app {

void ControllerFeel::update(gt3r::xr::Session& session, float turn, float lock, double torque, bool lock_on, bool push_on,
                            const feel::WheelLockSettings& s, const feel::SteeringPushSettings& push) {
    using Session = gt3r::xr::Session;
    const double now = double(SDL_GetTicksNS()) / 1e9;
    const double dt = last_ > 0 ? std::min(now - last_, 0.1) : 0.0;
    last_ = now;
    feel::WheelLockFeel f = lock_.update(turn, lock, lock_on, dt, s);
    const feel::SteeringPushFeel p = push_.update(turn, torque, push_on, dt, push);
    for (int h = 0; h < 2; ++h)
        if (p.amplitude[h] > f.amplitude[h]) f.amplitude[h] = p.amplitude[h], f.hz = p.hz;
    for (int h = 0; h < 2; ++h) {
        if (!asked_[h]) parametric_[h] = session.haptic_parametric_properties(h), asked_[h] = true;
        const Session::HapticParametric& p = parametric_[h];
        if (!p.available) {
            // The plain vibration: renewed each frame while there is something to feel, the click a short full one.
            if (f.click) session.vibrate(h, f.click_amplitude, 0, 0.03f);
            else if (f.amplitude[h] > 0) session.vibrate(h, f.amplitude[h], f.hz, 0.06f), plain_on_[h] = true;
            else if (plain_on_[h]) session.stop_vibration(h), plain_on_[h] = false;
            continue;
        }
        feel::StreamTiming timing;
        if (p.ideal_frame > 0) timing.frame = p.ideal_frame;
        if (p.first_frame > 0) timing.first = p.first_frame;
        const float lo = p.min_hz > 0 ? p.min_hz : 55, hi = p.max_hz > lo ? p.max_hz : 200;
        const auto frame = stream_[h].update(now, f.amplitude[h], f.hz > 0 ? f.hz : s.hz, f.click, f.click_amplitude,
                                             f.click_sharpness, timing, lo, hi);
        if (!frame) continue;
        // (The streams' starts and ends, to tell the runtime's own log apart: it warns of a stream run dry.)
        if (frame->type != feel::StreamFrame::Type::Middle)
            LOG_INFO("feel: %s stream %s, sent to %.1f ms", h ? "right" : "left",
                     frame->type == feel::StreamFrame::Type::First ? (f.click ? "starts (click)" : "starts") : "ends",
                     frame->piece.amplitude.back().seconds * 1000);
        std::vector<Session::HapticPoint> a, q;
        std::vector<Session::HapticClick> c;
        for (const auto& x : frame->piece.amplitude) a.push_back({x.seconds, x.value});
        for (const auto& x : frame->piece.frequency) q.push_back({x.seconds, x.value});
        for (const auto& x : frame->piece.clicks) c.push_back({x.seconds, x.amplitude, x.sharpness});
        const Session::HapticFrame type = frame->type == feel::StreamFrame::Type::First    ? Session::HapticFrame::First
                                          : frame->type == feel::StreamFrame::Type::Middle ? Session::HapticFrame::Middle
                                                                                           : Session::HapticFrame::Last;
        if (!session.haptic_parametric(h, a.data(), int(a.size()), q.data(), int(q.size()), c.data(), int(c.size()), type,
                                       frame->piece.min_hz, frame->piece.max_hz))
            stream_[h].reset(); // (the runtime refused it: the next frame starts again)
    }
}

void ControllerFeel::stop(gt3r::xr::Session& session) {
    for (int h = 0; h < 2; ++h) {
        if (stream_[h].running() || plain_on_[h]) session.stop_vibration(h);
        stream_[h].reset(), plain_on_[h] = false;
    }
    lock_ = {}, push_ = {};
}

} // namespace openac::app

#endif // GT3R_XR
