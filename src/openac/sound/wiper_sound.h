#pragma once
// The wipers' sound (docs/RAIN.md "Wiper sound"), made in code: no recordings in it. A wiper system is heard as blade
// scrape, motor whine and reversal thud (Amman, Otto and Jones 1993, Ford's listening tests). Measured from the driver's
// seat of a car on dry glass (docs/RAIN.md, "Measured"), the motor is not heard over the parked car, so it is left out;
// what is heard:
// - a thock as each stroke begins, the two of a cycle unlike: the one at the far end 4 dB quieter, and at the fast speed
//   higher (its energy about 300 Hz against 165);
// - after that one, at the slower speeds on dry glass, a short chirp of the rubber, 2.0 rising to 2.2 kHz;
// - the blade on the glass between: faint (about 41 dB under a thock dry), a swish over water, a scrape on dry glass.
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
                         // (told apart by `out`: under a half, leaving park)
    float water = 1;     // the water on the glass where the blades pass (wiper_water): 0 dry .. 1 wet through
    bool inside = true;  // heard from inside the car
    // Each ear's gain for the windscreen's place from the head (sound/listener.h ear_gains; both 1: ahead, or not placed).
    float left = 1, right = 1;
};

// Strokes begun from `was` to `now` through a cycle (0 parked, else 0..1 out and back, as Drive runs it) that turns back
// at `turn`: one as it leaves park, one as it passes the turn.
int wiper_strokes(double was, double now, double turn);

// How wet the glass a blade meets is, 0..1: from the drops a slot of it has taken since a blade last passed
// (render::Windscreen's clock less the cell's wiped), 1 - e^(-drops / 0.15); and, as the rain falling at `intensity`
// (light::RainState's) keeps a film on glass just wiped, at least 0.7 of the way there from 0.4 (0 from 0.05). Ours.
float wiper_water(float drops, float intensity);

// How loud each part is (an rms of the mix, 0..1; a thock's and the chirp's their peaks), for what the wipers do: the
// thock leaving park; the one at the far end `far_thock` of it, played `far_pitch` higher.
struct WiperMix {
    float swish = 0, scrape = 0, chirp = 0, thock = 0, far_thock = 1, far_pitch = 1;
};
WiperMix wiper_mix(const WiperHeard& h);
// The chirp after the far end's thock, seconds (measured: 0.34).
constexpr float kWiperChirpDelay = 0.34f;

// A loop of interleaved mono at `rate`, seamless, from `seed`; a thock, the `index`th of kThocks, mono.
enum class WiperLoop {
    Swish,  // the blade over wet glass
    Scrape, // the blade over dry glass
    Count
};
Clip make_wiper_loop(WiperLoop kind, int rate, unsigned seed);
constexpr int kThocks = 4;
Clip make_wiper_thock(int index, int rate, unsigned seed);
// The rubber's chirp on dry glass (0.3 s, mono).
Clip make_wiper_chirp(int rate, unsigned seed);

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
    std::shared_ptr<const Clip> thocks_[kThocks], chirp_;
    float chirp_in_ = -1, chirp_gain_ = 0; // seconds until the chirp (-1: none due), and its gain
    int voices_[kLoops] = {};
    WiperHeard last_;      // the last heard while moving (held over a frame parked between cycles)
    float parked_ = 1;     // seconds parked
    float water_ = 1;      // the water met, smoothed
    unsigned random_, next_thock_ = 0;
};

} // namespace openac::sound
