#pragma once
// The controllers' vibration test (the headset panel's Vibration test): a feel::TestSignal played on one hand or both,
// three ways, where the runtime takes them (else as the plain vibration):
// - a waveform (xr::Session::haptic_waveform), queued a set time ahead of what plays (kAhead unless set), topped up
//   each frame;
// - parametric (xr::Session::haptic_parametric): feel::parametric_piece's points every kStep seconds, streamed kAhead
//   ahead (at least three of the runtime's frames ahead; the first frame at least as long as it asks), a frame when
//   at least one of the runtime's frames' worth is due;
// - the plain vibration (an amplitude, and a frequency Meta's runtime ignores), renewed each frame.

#if GT3R_XR

#include "openac/feel/measure.h"
#include "openac/feel/test_signal.h"
#include "xr/xr_session.h"

namespace openac::app {

class VibrationTest {
public:
    static constexpr double kAhead = 0.06; // s queued ahead of what plays (the waveform's unless start says)
    static constexpr double kStep = 0.01;  // s between parametric points

    enum class Way { Waveform, Parametric, Plain };
    // From now, in place of what plays. `hands`: 1 left, 2 right, 3 both; `sharpness` (0..1): the parametric clicks';
    // `ahead`: s of waveform queued ahead of what plays.
    void start(const feel::TestSignal& s, int hands, Way way, float sharpness = 0.5f, double ahead = kAhead);
    // The measuring run (feel::measure_sequence) on the left hand, in place of what plays; each step logged as it
    // starts ("vibration measure: <time> s <what>"). `fitted`: a click at `fitted_rate` samples a second (may be empty;
    // played where the runtime's rate is the same).
    void start_measure(const std::vector<float>& fitted, double fitted_rate);
    // The mixing run (feel::mix_sequence) on the left hand, logged the same way, each click of a mixed step too
    // ("vibration mix: <time> s click ..."). Steps on a second output the runtime has not bound are logged, not played.
    void start_mix();
    // A waveform played once on `hands`, in place of what plays (where the runtime's rate is `rate`).
    void play_waveform(gt3r::xr::Session& session, int hands, const std::vector<float>& samples, double rate);
    bool measuring() const { return measuring_; }
    double measure_progress() const { return measure_length_ > 0 ? std::clamp(measure_t_ / measure_length_, 0.0, 1.0) : 0; }
    void stop(gt3r::xr::Session& session);
    // Each frame: each hand's queue topped up (or its plain vibration renewed); ends after the signal.
    void update(gt3r::xr::Session& session);
    bool playing() const { return playing_; }
    // What the last update found: each hand's waveform rate (0: none), and of the samples given, the share taken.
    float rate(int hand) const { return rate_[hand]; }
    float taken() const { return given_ > 0 ? float(double(taken_) / double(given_)) : 1.0f; }
    // Each hand's parametric properties (asked at its first parametric play), and whether the runtime refused a frame.
    const gt3r::xr::Session::HapticParametric& parametric(int hand) const { return parametric_[hand]; }
    bool refused(int hand) const { return refused_[hand]; }

private:
    feel::TestSignal signal_;
    int hands_ = 0;
    Way way_ = Way::Waveform;
    float sharpness_ = 0.5f;
    double ahead_ = kAhead;
    bool playing_ = false;
    double start_ = -1;                // s (SDL's clock) at the first update
    double last_ = 0;                  // the last update's time into the signal
    long long sent_[2] = {};           // samples taken by the runtime, each hand
    float rate_[2] = {};
    long long given_ = 0, taken_ = 0;
    double streamed_[2] = {-1, -1}; // s of the signal sent as parametric points, each hand (-1: none)
    bool asked_[2] = {}, refused_[2] = {};
    gt3r::xr::Session::HapticParametric parametric_[2];

    bool measuring_ = false;
    std::vector<float> fitted_;
    double fitted_rate_ = 0, measure_t_ = 0, measure_length_ = 0;
    std::vector<feel::MeasureStep> steps_;
    size_t next_step_ = 0;
    bool mix_ = false;
    // The mixed step playing (steps_' index; -1 none): its start (s into the run), samples sent, clicks fired.
    long long mixing_ = -1;
    double mixing_start_ = 0;
    long long mixing_sent_ = 0;
    size_t mixing_clicks_ = 0;
    void update_mixing(gt3r::xr::Session& session, double t);

    bool stream_parametric(gt3r::xr::Session& session, int hand, double t); // false: not offered or refused
    void update_measure(gt3r::xr::Session& session, double t);
};

} // namespace openac::app

#endif // GT3R_XR
