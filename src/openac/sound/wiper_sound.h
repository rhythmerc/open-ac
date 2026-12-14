#pragma once
// The wipers' sound (docs/RAIN.md "Wiper sound"): recordings of a car's wipers (assets/sounds/wipers, cut from two CC0
// recordings on Freesound by tools/wiper_clips.py), timed by the wipers' own animation, over a little made in code. A
// wiper system is heard as blade scrape, motor whine and reversal thud (Amman, Otto and Jones 1993, Ford's listening
// tests); what is played:
// - a thock as each stroke begins and as the wipers come to rest, the near end's, the far end's and the rest's apart,
//   at each speed (recorded);
// - each stroke's sweep between: the motor's hum rising and falling over it, the blade on the glass (recorded, a clip
//   of the speed nearest the stroke's, played a little faster or slower to fill it);
// - on drying glass at the slow speed, the rubber's squeak after the far end's thock (recorded);
// - the blade's swish over water and its scrape on dry glass (made in code: what the water on the glass changes).
// Without the recordings (not found), the thocks and the chirp are made in code as before them (the motor left out: on
// the user's car, measured from the driver's seat on dry glass, it is not heard over the parked car).
// Its loops (about 30 ms on the desktop) and the recordings (decoded once) are made on Drive's thread and played through
// the car's mixer: each frame only gains and speeds change and a few one-shot voices begin, so the audio thread mixes a
// few more voices and nothing else.

#include "openac/sound/mixer.h"

#include <memory>
#include <string>
#include <vector>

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
    float cycle = 0;   // seconds a cycle (out and back) takes at this speed (0: not known, 45 a minute slow, 65 fast)
    float turn = 0.5f; // where in the cycle (0..1) the blades turn back at the far end (render::WiperStroke's)
};

// Strokes begun from `was` to `now` through a cycle (0 parked, else 0..1 out and back, as Drive runs it) that turns back
// at `turn`: one as it leaves park, one as it passes the turn.
int wiper_strokes(double was, double now, double turn);

// How wet the glass a blade meets is, 0..1: from the drops a slot of it has taken since a blade last passed
// (render::Windscreen's clock less the cell's wiped), 1 - e^(-drops / 0.15); and, as the rain falling at `intensity`
// (light::RainState's) keeps a film on glass just wiped, at least 0.7 of the way there from 0.4 (0 from 0.05). Ours.
float wiper_water(float drops, float intensity);

// How loud each part is (an rms of the mix, 0..1; a thock's and the chirp's their peaks), for what the wipers do: the
// thock leaving park; the one at the far end `far_thock` of it, played `far_pitch` higher (made in code). `recorded`:
// the recordings' (the slow speed's near thock's peak; the rest as recorded against it), `squeak` the recorded squeak's
// peak.
struct WiperMix {
    float swish = 0, scrape = 0, chirp = 0, thock = 0, far_thock = 1, far_pitch = 1, recorded = 0, squeak = 0;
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

// The recordings (assets/sounds/wipers, named as tools/wiper_clips.py writes them), mono: each stroke's sweep without
// its thock at the slow and the fast speed (0.667 and 0.462 s: 45 and 65 cycles a minute), out from park and back, in
// takes; the thocks; the rubber's squeak on drying glass.
enum class WiperThock { SlowNear, SlowFar, FastNear, FastFar, Park, Count };
struct WiperClips {
    static constexpr int kSpeeds = 2, kTakes = 2;
    std::shared_ptr<const Clip> strokes[kSpeeds][2][kTakes]; // [slow, fast][out, back][take]
    std::shared_ptr<const Clip> thocks[int(WiperThock::Count)];
    std::shared_ptr<const Clip> squeak;
    float thock_peak = 1; // the slow speed's near thock's peak, 0..1 (the level the rest is set against)
};
// The clips in `folder`; null when one is missing or does not decode.
std::shared_ptr<const WiperClips> load_wiper_clips(const std::string& folder);
// The app's own (the assets' sounds/wipers), loaded the first time asked for and kept.
std::shared_ptr<const WiperClips> wiper_clips();

// Which of `count` clips, `seconds[i]` long, fits a stroke `stroke` seconds long best (the nearest in ratio), and the
// speed to play it at to fill it, within 0.8 to 1.25 (a little higher or lower; past those it is cut short or ends
// early).
struct WiperFit {
    int index = 0;
    float speed = 1;
};
WiperFit wiper_fit(const float* seconds, int count, float stroke);

// What the recordings play on a frame of the wipers: a thock, and with it the stroke begun (none as they come to rest).
struct WiperCue {
    WiperThock thock = WiperThock::SlowNear;
    bool stroke = false;
    bool out = false;  // the stroke out from park (else back from the far end)
    float seconds = 0; // how long that stroke takes (the cycle's share up to its turn, or after it)
};
// When the thocks and strokes come, from what the wipers do each frame: leaving park, a near thock and a stroke out;
// passing the turn at the far end, a far thock and a stroke back; parked again, held a frame to see whether the next
// cycle begins at once (at a steady speed they are parked a frame between cycles: its start is the near end's turn, the
// one near thock), else the rest's thock.
class WiperSchedule {
public:
    // This frame's cues into `out`, cleared first.
    void step(const WiperHeard& h, std::vector<WiperCue>& out);

private:
    bool moving_ = false, arriving_ = false;
};

class WiperSound {
public:
    // With the app's recordings (wiper_clips()), else (not found) the thocks and the chirp made in code.
    explicit WiperSound(Mixer& mixer, unsigned seed = 1);
    // With these (null: made in code).
    WiperSound(Mixer& mixer, std::shared_ptr<const WiperClips> clips, unsigned seed);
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
    std::shared_ptr<const WiperClips> clips_;
    WiperSchedule schedule_;
    std::vector<WiperCue> cues_;
    float chirp_in_ = -1, chirp_gain_ = 0; // seconds until the chirp (-1: none due), and its gain
    int voices_[kLoops] = {};
    int stroke_voice_ = 0;  // the recorded stroke playing
    unsigned takes_ = 0;    // strokes played (their takes in turn)
    WiperHeard last_;      // the last heard while moving (held over a frame parked between cycles)
    float parked_ = 1;     // seconds parked
    float water_ = 1;      // the water met, smoothed
    unsigned random_, next_thock_ = 0;
};

} // namespace openac::sound
