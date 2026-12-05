#include "controller_feel.h"

#if GT3R_XR

#include <SDL3/SDL.h>

#include <vector>

namespace openac::app {

void ControllerFeel::update(gt3r::xr::Session& session, float turn, float lock, bool held, const feel::WheelLockSettings& s) {
    using Session = gt3r::xr::Session;
    const feel::WheelLockFeel f = lock_.update(turn, lock, held, s);
    const double now = double(SDL_GetTicksNS()) / 1e9;
    for (int h = 0; h < 2; ++h) {
        if (!asked_[h]) parametric_[h] = session.haptic_parametric_properties(h), asked_[h] = true;
        const Session::HapticParametric& p = parametric_[h];
        if (!p.available) {
            // The plain vibration: renewed each frame while there is something to feel, the click a short full one.
            if (f.click) session.vibrate(h, f.click_amplitude, 0, 0.03f);
            else if (f.amplitude > 0) session.vibrate(h, f.amplitude, f.hz, 0.06f), plain_on_[h] = true;
            else if (plain_on_[h]) session.stop_vibration(h), plain_on_[h] = false;
            continue;
        }
        feel::StreamTiming timing;
        if (p.ideal_frame > 0) timing.frame = p.ideal_frame;
        if (p.first_frame > 0) timing.first = p.first_frame;
        const float lo = p.min_hz > 0 ? p.min_hz : 55, hi = p.max_hz > lo ? p.max_hz : 200;
        const auto frame = stream_[h].update(now, f.amplitude, f.hz, f.click, f.click_amplitude, f.click_sharpness, timing, lo, hi);
        if (!frame) continue;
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
    lock_ = {};
}

} // namespace openac::app

#endif // GT3R_XR
