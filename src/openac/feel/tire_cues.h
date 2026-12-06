#pragma once
// The tires at their limits, felt through the controllers (docs/FEEL.md): how far each tire is toward and past its
// peak of grip, as three cues on the hand on its side (the left tires' on the left hand):
// - lock-up: a tire braking past its peak slip (any tire);
// - wheelspin: a tire driving past it;
// - sliding: a rear tire past its peak slip angle (the front's is felt as the steering going light).
// Each rises faintly over the last of the slip before the peak (a warning: the limit is near), then strongly past it.

#include <array>

namespace openac::feel {

struct TireInput {
    bool contact = false;
    double peak_x = 0, peak_y = 0; // the slips over those of peak grip (sim::WheelState): along (+ driving), across
};

struct TireCueSettings {
    float lockup = 0.5f, spin = 0.5f, slide = 0.5f; // strengths 0..1
    // Each cue's amplitude at full strength and full size (its band: the actuator is weaker above 80 Hz).
    float lockup_most = 0.3f, spin_most = 0.35f, slide_most = 0.5f;
    float warn_from = 0.7f;  // the share of the peak slip where a cue starts
    float warn_level = 0.25f; // its size at the peak
    float past_full = 1;     // full this far past the peak (in peak slips)
    float speed_least = 1, speed_full = 4; // m/s: nothing slower, all from here (a car at rest slips without meaning)
};

// Each hand's cues (amplitudes 0..1, strengths applied) and the pace of the wheelspin's pulses (Hz).
struct TireCues {
    float lockup[2] = {}, spin[2] = {}, slide[2] = {};
    float spin_rate[2] = {15, 15};
};

// A cue's size (0..1) for a slip `x` over the peak's.
float limit_cue(double x, const TireCueSettings& s);

// The tires LF, RF, LR, RR, at the car's `speed` (m/s).
TireCues tire_cues(const std::array<TireInput, 4>& tires, double speed, const TireCueSettings& s);

} // namespace openac::feel
