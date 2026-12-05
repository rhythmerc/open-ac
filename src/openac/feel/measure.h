#pragma once
// The controllers' measuring run (the Vibration test's Measure): a fixed sequence of vibrations on one hand, spaced
// so a recording of the controller (held against a microphone) can be cut apart, and the actuator's answer and the
// parametric clicks compared with waveforms (docs/FEEL.md).

#include <string>
#include <vector>

namespace openac::feel {

struct MeasureStep {
    // Mixed: a waveform (`samples`) with parametric clicks (`amplitude`, `sharpness`) during it, at `clicks` s from its
    // start: the waveform given at once, or `streamed` (topped up each frame a little ahead of where it plays, as a
    // layer would be); the clicks on the waveform's vibration output, or on a `second` bound to the same controller.
    enum class Kind { Waveform, Click, Tone, Mixed };
    Kind kind = Kind::Waveform;
    double at = 0;              // s from the run's start
    std::string what;           // its name in the log
    std::vector<float> samples; // Waveform, Mixed: at the run's rate, -1..1
    float amplitude = 1, sharpness = 0.5f, hz = 80, seconds = 0; // Click (amplitude, sharpness); Tone (all); Mixed
    std::vector<double> clicks; // Mixed
    bool streamed = false, second = false; // Mixed
};

// The run at `rate` waveform samples a second; `fitted` (a click at that rate, may be empty) is played three times at
// its end. In order of time:
// - a log sweep from 30 to 900 Hz over 1 s at amplitude 0.5 (the actuator's answer over frequency);
// - three single-sample impulses at 1;
// - the parametric clicks at amplitude 1, three at each sharpness 0, 0.5 and 1, then three at 0.5 at amplitude 0.5;
// - waveform clicks at 80 Hz, a single cycle at 1: three struck, three swelling and fading;
// - 80 Hz tones of 0.5 s, a waveform's then a parametric one at amplitude 0.5, the same at 1 (the two ways' levels);
// - the fitted click, three times.
// Each step 0.7 s or more after the last.
std::vector<MeasureStep> measure_sequence(double rate, const std::vector<float>& fitted);
// The mixing run (the Vibration test's Mix test): whether a parametric click plays over a waveform on the same
// controller, and the waveform after it. At `rate` waveform samples a second, in order of time:
// - three parametric clicks alone (sharpness 0.5 at 1);
// - a waveform tone alone (250 Hz, 1.5 s at 0.3);
// - the tone with two clicks, 0.5 and 1 s in, twice each way: given at once or streamed, the clicks on the same
//   vibration output or on a second.
// Each step 0.7 s or more after the last, the tones 2.3 s.
std::vector<MeasureStep> mix_sequence(double rate);
// When the run ends (s from its start).
double measure_length(const std::vector<MeasureStep>& steps);

// A waveform from text: its rate, then its samples (-1..1), separated by white space ('#' to the line's end: a
// comment). Empty when malformed; `rate` set when read.
std::vector<float> read_waveform(const std::string& text, double& rate);

} // namespace openac::feel
