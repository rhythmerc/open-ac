#include "openac/feel/parametric_stream.h"

#include <algorithm>

namespace openac::feel {

std::optional<StreamFrame> ParametricStream::update(double now, float amplitude, float hz, bool click,
                                                    float click_amplitude, float click_sharpness,
                                                    const StreamTiming& timing, float lo_hz, float hi_hz) {
    amplitude = std::clamp(amplitude, 0.0f, 1.0f);
    const float value = hi_hz > lo_hz ? std::clamp((hz - lo_hz) / (hi_hz - lo_hz), 0.0f, 1.0f) : 0.5f;
    const double frame = std::max(timing.frame, 0.005);
    const double lead = kLeadFrames * frame;
    StreamFrame f;
    if (click || (!running_ && amplitude > 0)) {
        // A new stream: the values from its start to past the first frame's least, the click at its start.
        running_ = true, start_ = now;
        to_ = std::max(timing.first, lead) + frame;
        f.type = StreamFrame::Type::First;
        f.piece.amplitude = {{0, amplitude}, {to_, amplitude}};
        f.piece.frequency = {{0, value}};
        if (click) f.piece.clicks = {{0, std::clamp(click_amplitude, 0.0f, 1.0f), std::clamp(click_sharpness, 0.0f, 1.0f)}};
        f.piece.min_hz = lo_hz, f.piece.max_hz = hi_hz;
        last_amplitude_ = amplitude;
        return f;
    }
    if (!running_) return std::nullopt;
    const double t = now - start_;
    if (amplitude <= 0 && last_amplitude_ <= 0) {
        // Nothing to feel, and nothing sent ahead: the stream ends where it is sent to.
        running_ = false;
        f.type = StreamFrame::Type::Last;
        f.piece.amplitude = {{std::max(to_, t), 0.0f}};
        return f;
    }
    if (to_ - t >= lead) return std::nullopt; // enough ahead
    const double to = t + lead + frame;
    f.type = StreamFrame::Type::Middle;
    f.piece.amplitude = {{to, amplitude}};
    f.piece.frequency = {{to, value}};
    to_ = to, last_amplitude_ = amplitude;
    return f;
}

} // namespace openac::feel
