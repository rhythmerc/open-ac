#pragma once
// The wipers' sound (docs/RAIN.md "Wiper sound"), made in code: no recordings. A wiper system is heard as three things
// (Amman, Otto and Jones 1993, Ford's listening tests: blade scrape, motor whine and reversal thud; the thud ruling the
// slow speed, the whine the fast):
// - its motor's whine: the commutator's and the gears' tones, its pitch rising as the blades go out and falling as they
//   come back, more even and nearer the top at the fast speed (ours, by ear);
// - a thock as each stroke begins: the linkage and the motor taking up the load, the blade's lip flipping over;
// - the blade on the glass: a soft swish over water, a scrape on dry glass (wetness changes it far more than speed does:
//   Zhang 2010), and where the glass is dry and the blade slow (as it turns at each end) the rubber's stick-slip, a
//   chatter and a squeal (Huang 2014: below about 0.7 m/s).
// Its loops and thocks are made once (about 30 ms on the desktop: Drive makes them on a thread) and played through the
// car's mixer: each frame only gains and speeds change, so the audio thread mixes a few more voices and nothing else.

#include "openac/sound/mixer.h"

#include <memory>

namespace openac::sound {

// What the wipers are doing, each frame.
struct WiperHeard {
    bool moving = false; // in their cycle (not parked)
    float out = 0;       // how far out the blades are: 0 parked .. 1 the far end of their sweep
    float speed = 0;     // the blades' speed over the glass (their points' mean), m/s
    bool fast = false;   // at the fast speed
    int strokes = 0;     // strokes begun since the last update, each a thock: leaving park, and turning back at the far end
    float water = 1;     // the water on the glass where the blades pass (wiper_water): 0 dry .. 1 wet through
    bool inside = true;  // heard from inside the car
};

// Strokes begun from `was` to `now` through a cycle (0 parked, else 0..1 out and back, as Drive runs it) that turns back
// at `turn`: one as it leaves park, one as it passes the turn.
int wiper_strokes(double was, double now, double turn);

// How wet the glass a blade meets is, 0..1: from the drops a slot of it has taken since a blade last passed
// (render::Windscreen's clock less the cell's wiped), 1 - e^(-drops / 0.15); and, as the rain falling at `intensity`
// (light::RainState's) keeps a film on glass just wiped, at least 0.7 of the way there from 0.4 (0 from 0.05). Ours.
float wiper_water(float drops, float intensity);

// The motor's pitch, the speed its loop plays at, as far `out` (0..1) as the blades are: 0.80 to 1 at the slow speed,
// 0.96 to 1.06 at the fast. Ours, by ear.
float wiper_hum_pitch(float out, bool fast);

// How loud each part is (an rms of the mix, 0..1; the thock its peak) and the motor's pitch, for what the wipers do.
struct WiperMix {
    float hum = 0, pitch = 1, swish = 0, scrape = 0, squeal = 0, thock = 0;
};
WiperMix wiper_mix(const WiperHeard& h);

// A loop of interleaved mono at `rate`, seamless, from `seed`; a thock, the `index`th of kThocks, mono.
enum class WiperLoop {
    Hum,    // the motor: its commutator, gears and brushes
    Swish,  // the blade over wet glass
    Scrape, // the blade over dry glass
    Squeal, // the rubber's stick-slip on dry glass
    Count
};
Clip make_wiper_loop(WiperLoop kind, int rate, unsigned seed);
constexpr int kThocks = 4;
Clip make_wiper_thock(int index, int rate, unsigned seed);

class WiperSound {
public:
    explicit WiperSound(Mixer& mixer, unsigned seed = 1);
    ~WiperSound(); // its voices stopped
    WiperSound(const WiperSound&) = delete;
    WiperSound& operator=(const WiperSound&) = delete;
    // Each frame, `seconds` since the last.
    void update(const WiperHeard& heard, float seconds);
    void silence(); // every voice stopped

private:
    static constexpr int kLoops = int(WiperLoop::Count);
    Mixer& mixer_;
    std::shared_ptr<const Clip> loops_[kLoops];
    float loop_rms_[kLoops] = {};
    std::shared_ptr<const Clip> thocks_[kThocks];
    int voices_[kLoops] = {};
    WiperHeard last_;      // the last heard while moving (held over a frame parked between cycles)
    float parked_ = 1;     // seconds parked
    float water_ = 1;      // the water met, smoothed
    unsigned random_, next_thock_ = 0;
};

} // namespace openac::sound
