#pragma once
// Rain's sound (docs/RAIN.md "Sound"), made in code from the physics of drops: no recordings. Each sound is the sum of
// single drops, as many as fall at the rain's rate, of the sizes rain has (Marshall and Palmer's spread) at the speeds
// they fall (Gunn and Kinzer's, as Atlas fitted them), each heard as what it hits makes of it:
// - on the road and the ground around: the impact's click (a cycle of the force's rise and fall) and its splash's crown
//   (a short burst of noise), quieter the farther it lands, with the rain beyond as a hiss;
// - on standing water: the bubble it traps ringing (Minnaert's frequency, its pitch rising as it nears the surface, as
//   van den Doel modelled it);
// - on the car's roof and windscreen, heard from inside: the panel's own modes rung by each drop where it lands, and
//   the glass's ticks;
// - the tyres on a wet road: the water they throw against the wheel arches and the car's floor, a crackle of fine drops,
//   and a slosh of standing water.
// Synthesized once, on a thread, as seamless loops (each the second of two passes over drops placed round a circle of
// time, so its end runs into its start), at a light and a heavy rate, crossfaded by the rain's; drops on puddles near the
// eyes come one at a time.

#include "openac/sound/mixer.h"

#include <memory>
#include <vector>

namespace openac::sound {

// The rain's rate, mm/h, for CSP's intensity (light::RainState::intensity; 0.1 a drizzle, 0.3 light rain, 0.5 heavy):
// 40 intensity^2 (0.4, 3.6 and 10 mm/h; the meteorological classes: light below 2.5, heavy above 7.6). Ours.
float rain_rate(float intensity);

// A loop of `seconds` of interleaved stereo at `rate`, seamless, from `seed`.
enum class RainLoop {
    AroundLight, AroundHeavy, // the rain on the ground about the eyes, at 2 and 16 mm/h
    Puddles,                  // on standing water about the eyes, at 6 mm/h
    RoofLight, RoofHeavy,     // on the car's roof and windscreen heard from inside, at 2 and 16 mm/h
    Tyres,                    // the tyres' spray off a wet road against the car (at 30 m/s)
    TyresWater,               // and off standing water
    Count
};
Clip make_rain_loop(RainLoop kind, double seconds, int rate, unsigned seed);
// One drop on a puddle near the eyes, of the `index`th of a spread of sizes (0..kPlinks-1), mono.
constexpr int kPlinks = 12;
Clip make_rain_plink(int index, int rate, unsigned seed);

// What the rain sound is heard from, each frame.
struct RainHeard {
    float intensity = 0;  // light::RainState's
    float wetness = 0;    // the road's film, 0..1
    float water = 0;      // standing water, 0..1
    float speed = 0;      // the car's, m/s
    bool inside = false;  // heard from inside the car (the roof's drumming; the rest muffled)
    bool sheltered = false; // the eyes under a roof or a bridge: no rain falls about them
};

class RainSound {
public:
    explicit RainSound(Mixer& mixer, unsigned seed = 1);
    ~RainSound(); // its voices stopped
    RainSound(const RainSound&) = delete;
    RainSound& operator=(const RainSound&) = delete;
    // Each frame, `seconds` since the last.
    void update(const RainHeard& heard, float seconds);
    void silence(); // every voice stopped (they start again on the next update that has rain)

private:
    static constexpr int kLoops = int(RainLoop::Count);
    Mixer& mixer_;
    std::shared_ptr<const Clip> loops_[kLoops];
    float loop_rms_[kLoops] = {}; // each loop's level as made (its pcm's, 0..1)
    std::vector<std::shared_ptr<const Clip>> plinks_;
    int voices_[kLoops] = {};
    std::vector<int> plink_voices_;
    float plink_next_ = 0; // seconds to the next drop on a puddle near
    unsigned random_;
};

} // namespace openac::sound
