#pragma once
// The controllers' test signals (the headset panel's Vibration test): waveforms from -1 to 1, to feel how a
// controller's actuator answers over frequency and to a sharp attack. Each sample is computed from its index alone, so
// a signal can be made in pieces of any size (docs/FEEL.md).

namespace openac::feel {

struct TestSignal {
    enum class Kind { Tone, Sweep, Clicks };
    Kind kind = Kind::Tone;
    float hz = 160;          // Tone and Clicks: the frequency; Sweep: where it starts
    float to_hz = 500;       // Sweep: where it ends (evenly in octaves over its time)
    float amplitude = 0.5f;  // 0..1
    float seconds = 2;
    float click_cycles = 2;  // Clicks: each a burst of this many cycles, shaped (a Hann window), four a second
};

// Samples [first, first + count) of the signal at `rate` samples a second into `out` (0 past its end). Tones and
// sweeps rise and fall over 5 ms at their ends.
void render(const TestSignal& s, double rate, long long first, float* out, int count);
// Its length in samples at `rate` a second.
long long length(const TestSignal& s, double rate);
// The signal's frequency `t` seconds in (Sweep: where the sweep is).
double frequency_at(const TestSignal& s, double t);

} // namespace openac::feel
