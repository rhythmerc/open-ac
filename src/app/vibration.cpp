#include "vibration.h"

#if GT3R_XR

#include "xr/xr_session.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace openac::app {

void VibrationTest::start(const feel::TestSignal& s, int hands, bool plain) {
    signal_ = s, hands_ = hands & 3, plain_ = plain, playing_ = hands_ != 0;
    start_ = -1, last_ = 0, given_ = 0, taken_ = 0;
    sent_[0] = sent_[1] = 0;
}

void VibrationTest::stop(gt3r::xr::Session& session) {
    for (int h = 0; h < 2; ++h)
        if (hands_ & (1 << h)) session.stop_vibration(h);
    playing_ = false;
}

void VibrationTest::update(gt3r::xr::Session& session) {
    if (!playing_) return;
    const double now = double(SDL_GetTicksNS()) / 1e9;
    if (start_ < 0) start_ = now;
    const double t = now - start_;
    bool more = t < double(signal_.seconds) + kAhead;
    for (int h = 0; h < 2; ++h) {
        if (!(hands_ & (1 << h))) continue;
        const float rate = rate_[h] = session.haptic_rate(h);
        if (rate > 0 && !plain_) {
            // Up to kAhead past where it plays now (the runtime takes fewer when its queue is full).
            const long long end = feel::length(signal_, rate);
            const long long want = std::min(end, (long long)((t + kAhead) * rate));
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
