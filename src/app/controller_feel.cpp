#include "controller_feel.h"

#if GT3R_XR

#include "base/log.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace openac::app {

void ControllerFeel::update(gt3r::xr::Session& session, float turn, float lock, const openac::sim::CarState* car,
                            const feel::TorqueLevels& levels, bool lock_on, bool push_on, bool tires_on, const feel::WheelLockSettings& s,
                            const feel::SteeringPushSettings& push, const feel::TireCueSettings& tire_settings,
                            const Road& road, const Impacts& impacts, const Drivetrain& drivetrain) {
    using Session = gt3r::xr::Session;
    const double now = double(SDL_GetTicksNS()) / 1e9;
    const double dt = last_ > 0 ? std::min(now - last_, 0.1) : 0.0;
    last_ = now;
    feel::WheelLockFeel f = lock_.update(turn, lock, lock_on, dt, s);
    // The push: a share of the car's torque level at its speed, going light past the front tires' grip.
    float full_at = 0, lightness = 1;
    if (car) {
        feel::FrontTire front[2];
        for (size_t i = 0; i < 2; ++i) {
            const sim::WheelState& w = car->wheels[i];
            front[i].contact = w.contact, front[i].load = w.load, front[i].peak_x = w.peak_x, front[i].peak_y = w.peak_y;
        }
        const float grip_used = feel::front_grip_used(front[0], front[1]);
        if (push.car_level) full_at = levels.at(sim::length(car->velocity));
        lightness = feel::push_lightness(grip_used, push);
    }
    const feel::SteeringPushFeel p =
        feel::steering_push(car ? car->steering_torque : 0.0, push_on && car, push, full_at, lightness);
    for (int h = 0; h < 2; ++h)
        if (p.amplitude[h] > f.amplitude[h]) f.amplitude[h] = p.amplitude[h], f.hz = p.hz;
    feel::TireCues tires;
    if (car && tires_on) {
        std::array<feel::TireInput, 4> in;
        for (size_t i = 0; i < 4; ++i) {
            const sim::WheelState& w = car->wheels[i];
            in[i].contact = w.contact, in[i].peak_x = w.peak_x, in[i].peak_y = w.peak_y;
        }
        tires = feel::tire_cues(in, sim::length(car->velocity), tire_settings);
    }
    // The road: each step's bumps (the filters run whether felt or not, so they are settled when felt), and the
    // surfaces' textures.
    float bumps_most[2] = {};
    feel::SurfaceFeel surface[2];
    for (int h = 0; h < 2; ++h) {
        bump_amplitudes_[h].clear();
        for (const feel::WheelStep& w : road.steps) {
            const float size = bumps_[h].step(w.travel_speed[h], w.contact[h], road.step_rate);
            const float a = road.on && car ? feel::bumps_amplitude(size, road.settings) : 0.0f;
            bump_amplitudes_[h].push_back(a), bumps_most[h] = std::max(bumps_most[h], a);
        }
        if (road.on && car)
            surface[h] = feel::surface_feel(road.surface_gain[h], road.surface_length[h], sim::length(car->velocity), road.settings);
    }
    // The body: a hit's click and thump, and its scrape.
    const feel::HitFeel hit =
        impacts.on && car ? feel::hit_feel(impacts.hit, impacts.hit_side, impacts.settings) : feel::HitFeel{};
    const feel::ScrapeFeel scrape = impacts.on && car ? feel::scrape_feel(impacts.touching, impacts.scrape,
                                                                         impacts.scrape_side, impacts.settings)
                                                      : feel::ScrapeFeel{};
    // The drivetrain: a gear gone in (felt as the clutch takes hold), and the share of the frame's steps the ABS let a
    // brake go.
    const feel::ShiftKick kick = shift_.update(car ? car->gear : 0, drivetrain.throttle, car ? car->shift_time : 0,
                                               drivetrain.shift_on && car, drivetrain.shift);
    int released = 0;
    for (const feel::WheelStep& w : road.steps) released += w.abs_release;
    const double abs_share = road.steps.empty() ? 0.0 : double(released) / double(road.steps.size());
    const float abs = abs_.update(abs_share, dt, drivetrain.abs_on && car, drivetrain.abs);
    const float revs = revs_.update(car ? car->rpm() : 0, drivetrain.top_rpm, drivetrain.throttle, dt, drivetrain.revs_on && car, drivetrain.revs);
    for (int h = 0; h < 2; ++h) {
        if (!asked_[h]) parametric_[h] = session.haptic_parametric_properties(h), asked_[h] = true;
        const Session::HapticParametric& pp = parametric_[h];
        const float rate = session.haptic_rate(h);
        if (rate > 0) {
            // The waveform: a click first (the lock's or a hit's, the stronger; the waveform held back while it
            // plays), then the cues.
            const bool hit_click = hit.click[h] > 0 && (!f.click || hit.click[h] > f.click_amplitude);
            if ((f.click || hit_click) && pp.available) {
                const Session::HapticPoint amplitude[2] = {{0, 0}, {0.05, 0}};
                const Session::HapticClick click = hit_click ? Session::HapticClick{0, hit.click[h], kHitSharpness}
                                                             : Session::HapticClick{0, f.click_amplitude, f.click_sharpness};
                session.haptic_parametric(h, amplitude, 2, nullptr, 0, &click, 1, Session::HapticFrame::Whole);
                hold_until_[h] = now + kClickHold, queued_to_[h] = 0;
            }
            if (hit.thump[h] > 0) mix_[h].thump(hit.thump[h], hit.thump_seconds), active_until_[h] = now + hit.thump_seconds * 3 + 0.2;
            if (kick.amplitude > 0) {
                // (from where the next render starts: what is queued plays first)
                mix_[h].kick(kick.amplitude, now + kick.delay - std::max(queued_to_[h], now));
                active_until_[h] = std::max(active_until_[h], now + kick.delay + 0.3);
            }
            feel::MixTargets t;
            t.push = f.amplitude[h] * kWaveformOfParametric, t.push_hz = f.hz > 0 ? f.hz : s.hz;
            t.lockup = tires.lockup[h], t.spin = tires.spin[h], t.spin_rate = tires.spin_rate[h], t.slide = tires.slide[h];
            t.surface = surface[h].amplitude, t.surface_hz = surface[h].hz;
            t.scrape = scrape.amplitude[h];
            t.abs = h == 0 ? abs : 0.0f; // (the brake's hand: the left trigger brakes)
            t.limiter = h == 1 ? revs : 0.0f; // (the throttle's)
            // (The bumps felt from the felt floor, 0.03: the road's smallest ripples are no reason to keep sending.)
            if (t.push > 0 || t.lockup > 0 || t.spin > 0 || t.slide > 0 || t.surface > 0 || t.scrape > 0 || t.abs > 0 || t.limiter > 0 ||
                bumps_most[h] >= 0.03f)
                active_until_[h] = now + 0.2;
            if (now >= active_until_[h]) {
                // Quiet a while (the mix faded to nothing first): nothing sent, and the next cue starts afresh.
                mix_[h].reset(), queued_to_[h] = 0;
                continue;
            }
            mix_[h].add_bumps(bump_amplitudes_[h].data(), int(bump_amplitudes_[h].size()), road.step_rate);
            if (now < hold_until_[h]) continue;
            // Topped up to kAhead past now; started again (in place of what plays) when nothing is queued.
            const bool fresh = queued_to_[h] <= now;
            if (fresh) queued_to_[h] = now;
            const int n = int(std::min((now + kAhead - queued_to_[h]) * rate, 4000.0));
            if (n <= 0) continue;
            buffer_.resize(size_t(n));
            mix_[h].render(t, rate, buffer_.data(), n);
            const int took = session.haptic_waveform(h, buffer_.data(), n, fresh);
            queued_to_[h] += double(took) / rate;
            continue;
        }
        if (!pp.available) {
            // The plain vibration: renewed each frame while there is something to feel, a click a short full one.
            if (f.click || hit.click[h] > 0 || kick.amplitude > 0)
                session.vibrate(h, std::max({f.click ? f.click_amplitude : 0.0f, hit.click[h], kick.amplitude}), 0, 0.03f);
            else if (f.amplitude[h] > 0) session.vibrate(h, f.amplitude[h], f.hz, 0.06f), plain_on_[h] = true;
            else if (plain_on_[h]) session.stop_vibration(h), plain_on_[h] = false;
            continue;
        }
        feel::StreamTiming timing;
        if (pp.ideal_frame > 0) timing.frame = pp.ideal_frame;
        if (pp.first_frame > 0) timing.first = pp.first_frame;
        const float lo = pp.min_hz > 0 ? pp.min_hz : 55, hi = pp.max_hz > lo ? pp.max_hz : 200;
        // (A hit's click in the lock's place when stronger.)
        const bool hit_click = hit.click[h] > 0 && (!f.click || hit.click[h] > f.click_amplitude);
        const bool kick_click = kick.amplitude > 0 && !f.click && !hit_click; // (a shift's: the weakest of them)
        const auto frame = stream_[h].update(now, f.amplitude[h], f.hz > 0 ? f.hz : s.hz, f.click || hit_click || kick_click,
                                             hit_click ? hit.click[h] : kick_click ? kick.amplitude : f.click_amplitude,
                                             hit_click || kick_click ? kHitSharpness : f.click_sharpness, timing, lo, hi);
        if (!frame) continue;
        // (The streams' starts and ends, to tell the runtime's own log apart: it warns of a stream run dry.)
        if (frame->type != feel::StreamFrame::Type::Middle)
            LOG_INFO("feel: %s stream %s, sent to %.1f ms", h ? "right" : "left",
                     frame->type == feel::StreamFrame::Type::First ? (f.click || hit_click ? "starts (click)" : "starts") : "ends",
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
        if (stream_[h].running() || plain_on_[h] || queued_to_[h] > 0) session.stop_vibration(h);
        stream_[h].reset(), plain_on_[h] = false;
        mix_[h].reset(), bumps_[h] = {}, queued_to_[h] = hold_until_[h] = active_until_[h] = 0;
    }
    lock_ = {}, shift_.reset(), abs_.reset(), revs_.reset();
}

} // namespace openac::app

#endif // GT3R_XR
