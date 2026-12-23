#pragma once
// One hand's vibration as a waveform (docs/FEEL.md): the cues each drawn in its own band and added, so any of them
// can play at once:
// - the push (the steering's force and the wheel's lock): a tone at its frequency;
// - lock-up: a judder, a 110 Hz tone cut by uneven pulses about 18 a second;
// - wheelspin: a 220 Hz tone pulsing at the spin's pace;
// - sliding: a 400 Hz tone roughened by slow noise;
// - the road: a 160 Hz tone, its size the bumps' (given as they come from the physics, add_bumps), and the surface's
//   texture on it as pulses (up to SurfaceFeel::kPulsesUpTo a second), or above that a tone of its own pace (to 300 Hz);
// - a scrape: a grind, a 250 Hz tone roughened by quick noise;
// - a hit's thump (given as it comes, thump): a 70 Hz tone dying away;
// - a shift's kick (given as it comes, kick, with when it is felt): a 90 Hz knock, a cycle's rise and a 25 ms fall;
// - the ABS's pulse: regular knocks, kAbsPace a second, each a 120 Hz burst of 25 ms;
// - the rev limiter: a quicker, sharper stutter, kLimiterPace a second, each a 180 Hz burst of 18 ms, from its start.
// Their sum is kept within -1..1 by a soft limit (straight up to 0.7).

#include <cstdint>
#include <vector>

namespace openac::feel {

struct MixTargets {
    float push = 0, push_hz = 80;
    float lockup = 0;
    float spin = 0, spin_rate = 15; // Hz: the pulses' pace
    float slide = 0;
    float surface = 0, surface_hz = 0;
    float scrape = 0;
    float abs = 0;
    float limiter = 0;
};

class VibrationMix {
public:
    // The next `count` samples at `rate` a second into `out`, the targets moving straight from the last call's to
    // `to` across them.
    void render(const MixTargets& to, double rate, float* out, int count);
    // The bumps' amplitudes as the physics makes them, `rate` a second: played from the next render on, as they come
    // (a little held to bridge the frames; the oldest dropped past kBumpsHeld behind).
    void add_bumps(const float* amplitude, int count, double rate);
    static constexpr double kBumpsHeld = 0.1; // s
    // A hit's thump from the next render on: `amplitude` dying away to a third over `seconds` (the stronger of it and
    // one still dying away).
    void thump(float amplitude, float seconds);
    // A shift's kick of `amplitude` from `delay` seconds into the next render on (the stronger of it and one waiting).
    void kick(float amplitude, double delay);
    static constexpr double kAbsPace = 14; // the ABS's knocks a second
    static constexpr double kLimiterPace = 25; // the rev limiter's
    void reset() { *this = VibrationMix(); }
    // Whether the last call's targets were all quiet.
    bool quiet() const;

private:
    MixTargets last_;
    std::vector<float> bumps_;
    double bumps_at_ = 0, bumps_rate_ = 500; // where playing is in bumps_ (fractional), and their rate
    float bump_ = 0;                          // the last played
    double road_phase_ = 0, surface_phase_ = 0;
    double push_phase_ = 0, lockup_phase_ = 0, judder_phase_ = 0, spin_phase_ = 0, pulse_phase_ = 0, slide_phase_ = 0;
    double judder_rate_ = 18;
    float thump_ = 0, thump_fall_ = 0; // the thump's amplitude now, and its fall a second (as a rate of decay)
    double thump_phase_ = 0, scrape_phase_ = 0;
    float kick_ = 0;            // a kick's amplitude, waiting or playing
    double kick_wait_ = -1;     // s until it starts (-1: none waiting)
    double kick_age_ = -1;      // s since it started (-1: none playing)
    double abs_phase_ = 0;      // where in the ABS's knock cycle (0..1)
    double limiter_phase_ = 0;  // where in the rev limiter's
    float grit_ = 0;         // the scrape's quick noise, low-passed
    float noise_ = 0;        // the sliding's slow noise, low-passed
    uint32_t seed_ = 12345;
    float next_random();     // -1..1
};

} // namespace openac::feel
