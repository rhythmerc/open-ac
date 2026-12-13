#pragma once
// Rain's sound (docs/RAIN.md "Sound"), made in code: no recordings. Three loops, each a few seconds of noise and drops
// synthesized once at the start, played through a Mixer:
// - the rain all around: a hiss of fine drops and many small, bright ones landing near, louder the harder it rains;
//   muffled inside a car;
// - its drumming on the roof, heard from inside;
// - the tyres' hiss on a wet road, louder and higher with the car's speed.

#include "openac/sound/mixer.h"

#include <memory>

namespace openac::sound {

// A loop of `seconds` of interleaved stereo at `rate`, seamless (its end crossfaded into its start), from `seed`.
enum class RainLoop { Around, Roof, Tyres };
Clip make_rain_loop(RainLoop kind, double seconds, int rate, unsigned seed);

class RainSound {
public:
    explicit RainSound(Mixer& mixer, unsigned seed = 1);
    ~RainSound(); // its voices stopped
    RainSound(const RainSound&) = delete;
    RainSound& operator=(const RainSound&) = delete;
    // Each frame: how hard it rains (light::RainState::intensity), how wet the road is (its wetness), the car's speed
    // (m/s), and whether it is heard from inside the car (the roof's drumming; the rest muffled).
    void update(float intensity, float wetness, float speed, bool inside);
    void silence(); // every voice stopped (they start again on the next update that has rain)

private:
    Mixer& mixer_;
    std::shared_ptr<const Clip> loops_[3];
    int voices_[3] = {};
};

} // namespace openac::sound
