#include "vibration.h"

#if GT3R_XR

#include "base/log.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace openac::app {

void VibrationTest::start(const feel::TestSignal& s, int hands, Way way, float sharpness, double ahead) {
    signal_ = s, hands_ = hands & 3, way_ = way, sharpness_ = sharpness, playing_ = hands_ != 0;
    ahead_ = std::clamp(ahead, 0.005, 0.5);
    start_ = -1, last_ = 0, given_ = 0, taken_ = 0;
    sent_[0] = sent_[1] = 0;
    streamed_[0] = streamed_[1] = -1;
    refused_[0] = refused_[1] = false;
}

bool VibrationTest::stream_parametric(gt3r::xr::Session& session, int h, double t) {
    using Session = gt3r::xr::Session;
    if (!asked_[h]) parametric_[h] = session.haptic_parametric_properties(h), asked_[h] = true;
    if (!parametric_[h].available || refused_[h]) return false;
    const Session::HapticParametric& p = parametric_[h];
    const double length = double(signal_.seconds);
    if (streamed_[h] >= length) return true;
    const bool first = streamed_[h] < 0;
    // Three of the runtime's frames ahead, a frame sent when one is due: what the runtime has stays a frame or more
    // ahead of where it plays (the Quest 3's wants the next frame a frame early: at two ahead, and the first frame only
    // its least, every stream ran dry once at its first frame's end).
    double to = std::min(length, t + std::max(kAhead, 3 * p.ideal_frame));
    if (first) to = std::min(length, std::max(to, p.first_frame));
    else if (to < length && to - streamed_[h] < std::max(kStep, p.ideal_frame)) return true; // not yet worth a frame
    const feel::ParametricPiece piece = feel::parametric_piece(signal_, first ? 0 : streamed_[h], to,
                                                               std::max(kStep, (to - std::max(streamed_[h], 0.0)) / 400),
                                                               sharpness_);
    std::vector<Session::HapticPoint> amplitude, frequency;
    std::vector<Session::HapticClick> taps;
    for (const auto& a : piece.amplitude) amplitude.push_back({a.seconds, a.value});
    for (const auto& f : piece.frequency) frequency.push_back({f.seconds, f.value});
    for (const auto& c : piece.clicks) taps.push_back({c.seconds, c.amplitude, c.sharpness});
    const Session::HapticFrame frame = first ? (to >= length ? Session::HapticFrame::Whole : Session::HapticFrame::First)
                                             : (to >= length ? Session::HapticFrame::Last : Session::HapticFrame::Middle);
    if (!session.haptic_parametric(h, amplitude.data(), int(amplitude.size()), frequency.data(), int(frequency.size()),
                                   taps.data(), int(taps.size()), frame, piece.min_hz, piece.max_hz)) {
        refused_[h] = true;
        return false;
    }
    streamed_[h] = to;
    return true;
}

void VibrationTest::stop(gt3r::xr::Session& session) {
    for (int h = 0; h < 2; ++h)
        if (hands_ & (1 << h)) session.stop_vibration(h), session.stop_vibration(h, 1);
    playing_ = measuring_ = false, mixing_ = -1;
}

void VibrationTest::start_mix() {
    start_measure({}, 0);
    mix_ = true;
}

void VibrationTest::start_measure(const std::vector<float>& fitted, double fitted_rate) {
    hands_ = 1, playing_ = measuring_ = true, mix_ = false, mixing_ = -1;
    fitted_ = fitted, fitted_rate_ = fitted_rate;
    start_ = -1, measure_t_ = 0, measure_length_ = 0, next_step_ = 0;
    steps_.clear();
}

void VibrationTest::play_waveform(gt3r::xr::Session& session, int hands, const std::vector<float>& samples, double rate) {
    if (playing_) stop(session);
    for (int h = 0; h < 2; ++h)
        if ((hands & (1 << h)) && !samples.empty() && std::fabs(double(session.haptic_rate(h)) - rate) < 0.5)
            session.haptic_waveform(h, samples.data(), int(std::min<size_t>(samples.size(), 4000)), true);
}

void VibrationTest::update_measure(gt3r::xr::Session& session, double t) {
    constexpr int kHand = 0; // the left: the right holds the pointer
    const double rate = rate_[kHand] = session.haptic_rate(kHand);
    if (steps_.empty()) {
        if (rate <= 0) {
            LOG_WARN("vibration measure: the left controller takes no waveforms");
            measuring_ = playing_ = false;
            return;
        }
        steps_ = mix_ ? feel::mix_sequence(rate)
                      : feel::measure_sequence(rate, std::fabs(fitted_rate_ - rate) < 0.5 ? fitted_ : std::vector<float>());
        measure_length_ = feel::measure_length(steps_);
        LOG_INFO("vibration measure: %zu steps over %.1f s at %.0f samples a second%s", steps_.size(), measure_length_, rate,
                 mix_ ? (session.haptic_layer() ? " (mixing; a second output bound)" : " (mixing; no second output)") : "");
    }
    measure_t_ = t;
    using Session = gt3r::xr::Session;
    for (; next_step_ < steps_.size() && steps_[next_step_].at <= t; ++next_step_) {
        const feel::MeasureStep& s = steps_[next_step_];
        bool ok = true;
        if (s.kind == feel::MeasureStep::Kind::Waveform) {
            ok = session.haptic_waveform(kHand, s.samples.data(), int(std::min<size_t>(s.samples.size(), 4000)), true) > 0;
        } else if (s.kind == feel::MeasureStep::Kind::Mixed) {
            if (s.second && !session.haptic_layer()) {
                LOG_INFO("vibration measure: %.3f s %s (no second output: skipped)", t, s.what.c_str());
                continue;
            }
            mixing_ = (long long)next_step_, mixing_start_ = t, mixing_sent_ = 0, mixing_clicks_ = 0;
            if (!s.streamed) {
                const int n = int(std::min<size_t>(s.samples.size(), 4000));
                mixing_sent_ = session.haptic_waveform(kHand, s.samples.data(), n, true);
                ok = mixing_sent_ > 0;
                LOG_INFO("vibration mix: %.3f s waveform given at once: %lld of %d samples taken", t, mixing_sent_, n);
            }
        } else if (s.kind == feel::MeasureStep::Kind::Click) {
            const Session::HapticPoint amplitude[2] = {{0, 0}, {0.05, 0}};
            const Session::HapticClick click{0, s.amplitude, s.sharpness};
            ok = session.haptic_parametric(kHand, amplitude, 2, nullptr, 0, &click, 1, Session::HapticFrame::Whole);
        } else {
            feel::TestSignal tone;
            tone.hz = s.hz, tone.amplitude = s.amplitude, tone.seconds = s.seconds;
            const feel::ParametricPiece p = feel::parametric_piece(tone, 0, s.seconds, kStep, 0.5f);
            std::vector<Session::HapticPoint> a, f;
            for (const auto& x : p.amplitude) a.push_back({x.seconds, x.value});
            for (const auto& x : p.frequency) f.push_back({x.seconds, x.value});
            ok = session.haptic_parametric(kHand, a.data(), int(a.size()), f.data(), int(f.size()), nullptr, 0,
                                           Session::HapticFrame::Whole, p.min_hz, p.max_hz);
        }
        LOG_INFO("vibration measure: %.3f s %s%s", t, s.what.c_str(), ok ? "" : " (refused)");
    }
    update_mixing(session, t);
    if (t >= measure_length_) {
        LOG_INFO("vibration measure: done");
        measuring_ = playing_ = false;
    }
}

void VibrationTest::update_mixing(gt3r::xr::Session& session, double t) {
    constexpr int kHand = 0;
    if (mixing_ < 0 || size_t(mixing_) >= steps_.size()) return;
    const feel::MeasureStep& s = steps_[size_t(mixing_)];
    const double in = t - mixing_start_, rate = rate_[kHand];
    if (s.streamed && rate > 0) {
        // Topped up to kAhead past where it plays, appended (the first block in place of what plays).
        const long long end = (long long)s.samples.size();
        const long long want = std::min(end, (long long)((in + kAhead) * rate));
        const int n = int(std::min<long long>(want - mixing_sent_, 4000));
        if (n > 0) {
            const int took = session.haptic_waveform(kHand, s.samples.data() + mixing_sent_, n, mixing_sent_ == 0);
            if (took < n) LOG_INFO("vibration mix: %.3f s waveform block: %d of %d samples taken", t, took, n);
            mixing_sent_ += took;
        }
    }
    using Session = gt3r::xr::Session;
    for (; mixing_clicks_ < s.clicks.size() && s.clicks[mixing_clicks_] <= in; ++mixing_clicks_) {
        const Session::HapticPoint amplitude[2] = {{0, 0}, {0.05, 0}};
        const Session::HapticClick click{0, s.amplitude, s.sharpness};
        const int output = s.second ? 1 : 0;
        const bool ok = session.haptic_parametric(kHand, amplitude, 2, nullptr, 0, &click, 1, Session::HapticFrame::Whole,
                                                  0, 0, output);
        LOG_INFO("vibration mix: %.3f s click on %s%s (%.0f samples of the waveform sent)", t,
                 output ? "the second output" : "the same output", ok ? "" : " (refused)", double(mixing_sent_));
    }
    if (in > double(s.seconds) + 0.2 && mixing_clicks_ >= s.clicks.size()) {
        if (s.second) session.stop_vibration(kHand, 1);
        mixing_ = -1;
    }
}

void VibrationTest::update(gt3r::xr::Session& session) {
    if (!playing_) return;
    const double now = double(SDL_GetTicksNS()) / 1e9;
    if (start_ < 0) start_ = now;
    const double t = now - start_;
    if (measuring_) {
        update_measure(session, t);
        return;
    }
    bool more = t < double(signal_.seconds) + ahead_;
    for (int h = 0; h < 2; ++h) {
        if (!(hands_ & (1 << h))) continue;
        const float rate = rate_[h] = session.haptic_rate(h);
        if (way_ == Way::Parametric && stream_parametric(session, h, t)) {
            more = more || streamed_[h] < double(signal_.seconds);
            continue;
        }
        if (rate > 0 && way_ == Way::Waveform) {
            // Up to ahead_ past where it plays now (the runtime takes fewer when its queue is full).
            const long long end = feel::length(signal_, rate);
            const long long want = std::min(end, (long long)((t + ahead_) * rate));
            const int n = int(std::min<long long>(want - sent_[h], 4000));
            if (n > 0) {
                std::vector<float> buf(static_cast<size_t>(n));
                feel::render(signal_, rate, sent_[h], buf.data(), n);
                const int took = session.haptic_waveform(h, buf.data(), n, sent_[h] == 0);
                sent_[h] += took, given_ += n, taken_ += took;
            }
            more = more || sent_[h] < end;
            continue;
        }
        // The plain vibration: renewed each frame for a little longer than a frame; clicks as they come.
        const double frame = std::clamp(t - last_, 0.005, 0.05);
        if (t >= double(signal_.seconds)) continue;
        const float hz = float(feel::frequency_at(signal_, t));
        if (signal_.kind == feel::TestSignal::Kind::Clicks) {
            const double period = 0.25, since = std::fmod(t, period);
            if (since < frame || last_ == 0)
                session.vibrate(h, signal_.amplitude, hz, std::max(signal_.click_cycles, 0.5f) / std::max(hz, 1.0f));
        } else {
            session.vibrate(h, signal_.amplitude, hz, float(frame * 2));
        }
    }
    last_ = t;
    if (!more) playing_ = false;
}

} // namespace openac::app

#endif // GT3R_XR
