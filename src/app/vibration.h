#pragma once
// The controllers' vibration test (the headset panel's Vibration test): a feel::TestSignal played on one hand or both,
// as a waveform when the runtime takes one (xr::Session::haptic_waveform, queued kAhead seconds ahead of what plays,
// topped up each frame), else, or when asked, as the plain vibration (an amplitude and a frequency, renewed each frame).

#if GT3R_XR

#include "openac/feel/test_signal.h"

namespace gt3r::xr {
class Session;
}

namespace openac::app {

class VibrationTest {
public:
    static constexpr double kAhead = 0.06; // s queued ahead of what plays

    // From now, in place of what plays. `hands`: 1 left, 2 right, 3 both; `plain`: the plain vibration even where a
    // waveform could play.
    void start(const feel::TestSignal& s, int hands, bool plain);
    void stop(gt3r::xr::Session& session);
    // Each frame: each hand's queue topped up (or its plain vibration renewed); ends after the signal.
    void update(gt3r::xr::Session& session);
    bool playing() const { return playing_; }
    // What the last update found: each hand's waveform rate (0: none), and of the samples given, the share taken.
    float rate(int hand) const { return rate_[hand]; }
    float taken() const { return given_ > 0 ? float(double(taken_) / double(given_)) : 1.0f; }

private:
    feel::TestSignal signal_;
    int hands_ = 0;
    bool plain_ = false, playing_ = false;
    double start_ = -1;                // s (SDL's clock) at the first update
    double last_ = 0;                  // the last update's time into the signal
    long long sent_[2] = {};           // samples taken by the runtime, each hand
    float rate_[2] = {};
    long long given_ = 0, taken_ = 0;
};

} // namespace openac::app

#endif // GT3R_XR
