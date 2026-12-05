#pragma once
// The controllers' test signals (the headset panel's Vibration test): waveforms from -1 to 1, to feel how a
// controller's actuator answers over frequency and to a sharp attack. Each sample is computed from its index alone, so
// a signal can be made in pieces of any size (docs/FEEL.md).

#include <vector>

namespace openac::feel {

struct TestSignal {
    enum class Kind { Tone, Sweep, Clicks };
    Kind kind = Kind::Tone;
    float hz = 160;          // Tone and Clicks: the frequency; Sweep: where it starts
    float to_hz = 500;       // Sweep: where it ends (evenly in octaves over its time)
    float amplitude = 0.5f;  // 0..1
    float seconds = 2;
    float click_cycles = 2;  // Clicks: each a burst of this many cycles, four a second
    bool click_struck = false; // Clicks: at full strength at once (0.5 ms, from a peak of the wave) and ringing down to
                               // 5% over the burst, not swelling and fading (a Hann window)
};

// Samples [first, first + count) of the signal at `rate` samples a second into `out` (0 past its end). Tones and
// sweeps rise and fall over 5 ms at their ends.
void render(const TestSignal& s, double rate, long long first, float* out, int count);
// Its length in samples at `rate` a second.
long long length(const TestSignal& s, double rate);
// The signal's frequency `t` seconds in (Sweep: where the sweep is).
double frequency_at(const TestSignal& s, double t);

// The signal as parametric vibration (an amplitude and a frequency over time, each 0..1 and drawn straight between its
// points, and clicks; times in seconds from its start), the piece from `from` to `to` seconds, for a stream of frames:
// - points every `step` seconds and at the 5 ms edges' ends, after `from` and up to `to` (the first piece from 0);
// - a tone at its frequency exactly (the range set to it, the frequency 0.5); a sweep over its range (the frequency's
//   0..1 taken as linear in Hz across it); clicks as clicks (four a second, at `sharpness`) over no amplitude.
// The frequency points and clicks never pass the amplitude's last point; clicks are strictly in order across pieces.
struct ParametricPiece {
    struct Point {
        double seconds = 0;
        float value = 0;
    };
    struct Click {
        double seconds = 0;
        float amplitude = 0, sharpness = 0;
    };
    std::vector<Point> amplitude, frequency;
    std::vector<Click> clicks;
    float min_hz = 0, max_hz = 0; // the range the frequency's 0..1 spans (0: the controller's own; clicks)
};
ParametricPiece parametric_piece(const TestSignal& s, double from, double to, double step, float sharpness);

} // namespace openac::feel
