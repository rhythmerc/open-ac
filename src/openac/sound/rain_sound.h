#pragma once
// Rain's sound (docs/RAIN.md "Sound"), made in code from the physics of drops: no recordings. Each sound is the sum of
// single drops, as many as fall at the rain's rate, of the sizes rain has (Marshall and Palmer's spread) at the speeds
// they fall (Gunn and Kinzer's, as Atlas fitted them), each heard as what it hits makes of it:
// - on the road and the ground around: the impact's click (a cycle of the force's rise and fall) and its splash's crown
//   (a short burst of noise), quieter the farther it lands, with the rain beyond as a hiss;
// - on standing water: the bubble it traps ringing (Minnaert's frequency, its pitch rising as it nears the surface, as
//   van den Doel modelled it);
// - on the car's roof, heard from inside: the panel's own modes rung by each drop where it lands; on its glass (the
//   windscreen, each side window, the rear glass), each its own ticks;
// - the tyres on a wet road: the water they throw against the wheel arches and the car's floor, a crackle of fine drops,
//   and a slosh of standing water.
// Synthesized once, on a thread, as seamless loops (each the second of two passes over drops placed round a circle of
// time, so its end runs into its start), at a light and a heavy rate, crossfaded by the rain's; drops on puddles near the
// eyes come one at a time. Each loop has a channel for each place it is heard from, played as a voice of its own panned
// from there to the listener's ears each frame (sound/listener.h): the rain about the eyes from four ways of the world,
// so that it stays put as the head turns; the roof's halves over the head, each glass panel where it is on the car, the
// spray at each side's wheels.

#include "openac/sound/listener.h"
#include "openac/sound/mixer.h"

#include <memory>
#include <vector>

namespace openac::sound {

// A loop of `seconds` at `rate`, seamless, from `seed`: interleaved, a channel for each place it is heard from
// (rain_loop_channels).
enum class RainLoop {
    AroundLight, AroundHeavy, // the rain on the ground about the eyes, at 2 and 16 mm/h: four channels, the drops landing
                              // toward the world's +z, +x, -z and -x (each shared with its neighbours by the way it lies)
    Puddles,                  // on standing water about the eyes, at 6 mm/h: four channels, as the rain about them
    RoofLight, RoofHeavy,     // on the car's roof heard from inside, at 2 and 16 mm/h: two channels, its left and right
                              // halves
    GlassLight, GlassHeavy,   // on the car's glass heard from inside, at 2 and 16 mm/h: a channel each panel (RainGlass)
    Tyres,                    // the tyres' spray off a wet road against the car (at 30 m/s): two channels, the left and
                              // right wheels'
    TyresWater,               // and off standing water
    Count
};
int rain_loop_channels(RainLoop kind);
Clip make_rain_loop(RainLoop kind, double seconds, int rate, unsigned seed);
// One drop on a puddle near the eyes, of the `index`th of a spread of sizes (0..kPlinks-1), mono.
constexpr int kPlinks = 12;
Clip make_rain_plink(int index, int rate, unsigned seed);

// The car's glass, as the rain is heard on it: the windscreen, the side windows on the car's left and right, the rear
// glass.
enum RainGlass { Windscreen, LeftGlass, RightGlass, RearGlass, kRainGlass };

// The player's car as the rain is heard on it, in its own frame (x to its left, y up, z ahead; metres): the roof's two
// halves over the head, each glass panel's middle, the way it faces out of the car (unit) and its area (m^2), and the
// middles of each side's wheels.
struct RainCabin {
    gt3r::render::Vec3 roof[2];                 // left, right
    gt3r::render::Vec3 glass[kRainGlass];
    gt3r::render::Vec3 facing[kRainGlass];
    float area[kRainGlass] = {};
    gt3r::render::Vec3 wheels[2];               // left, right
    bool roofed = true; // a roof over the eyes (else an open car: the rain about the eyes heard as outside, no roof)
};
// A car of a common saloon's size about the driver's `eyes` (in its frame, its middle at x 0, the road 1.1 m under the
// eyes): a windscreen of 1.1 m^2 0.7 m ahead raked 55 degrees from upright, side windows of 0.4 m^2 0.72 m out leaning
// in 17 degrees, a rear glass of 0.6 m^2 1.4 m behind at 45 degrees, the roof 0.3 m over the eyes (its halves the part
// over the head, nearest and so heard most: 0.25 m to each side of it, within the roof's 1.3 m). For a car whose own
// glass is not known; its roof and wheels for any car.
RainCabin typical_cabin(const gt3r::render::Vec3& eyes);

// Drops landing a second on a square metre of a panel facing `facing` (unit) on a car moving at `velocity` (m/s; both
// in the car's frame), as a share of those landing on level ground at rest: the rain's velocity against the car (falling
// at 6.5 m/s, a 2 mm drop's, the sizes most heard) into the panel, n.y + v.n / 6.5, none on a panel the rain does not
// reach. A roof 1 at any speed; a windscreen more the faster; the rear glass less; a side window more as the car slides
// toward that side.
float panel_flux(const gt3r::render::Vec3& facing, const gt3r::render::Vec3& velocity);

// What the rain sound is heard from, each frame.
struct RainHeard {
    float intensity = 0;  // light::RainState's
    float wetness = 0;    // the road's film, 0..1
    float water = 0;      // standing water, 0..1
    float speed = 0;      // the car's, m/s
    bool inside = false;  // heard from inside the car (the roof's drumming; the rest muffled)
    bool sheltered = false; // the eyes under a roof or a bridge: no rain falls about them
    // Who hears it (none given: at the world's middle facing its +z, x to the left).
    Listener ear{{0, 0, 0}, {-1, 0, 0}, {0, 0, 1}};
    // Where the car's sounds come from, in the world (place_cabin; none given: from the listener, in both ears alike).
    gt3r::render::Vec3 roof[2], glass[kRainGlass], wheels[2];
    // Drops landing on each glass panel a second, as many as land on so many square metres of level ground at rest (its
    // area times its panel_flux).
    float glass_drops[kRainGlass] = {1.1f * 0.82f, 0.4f * 0.29f, 0.4f * 0.29f, 0.6f * 0.71f};
    // The share of the windscreen holding drops, 0 (just wiped) to 1 (as many as it holds).
    float windscreen_wet = 1;
    bool roofed = true; // the car has a roof over the eyes (RainCabin::roofed)
};
// RainHeard's places and glass drops for `cabin` placed by `car` (its frame -> the world), moving at `velocity` (m/s,
// in the car's frame).
void place_cabin(RainHeard& heard, const RainCabin& cabin, const gt3r::render::Mat4& car, const gt3r::render::Vec3& velocity);
// The way a loop's channel is heard from, from the listener (world, any length): the rain about the eyes from its way of
// the world (on the ground a little below the eyes, 6 m out), the car's from where it is on the car.
gt3r::render::Vec3 rain_heard_from(RainLoop kind, int channel, const RainHeard& heard);

class RainSound {
public:
    explicit RainSound(Mixer& mixer, unsigned seed = 1);
    ~RainSound(); // its voices stopped
    RainSound(const RainSound&) = delete;
    RainSound& operator=(const RainSound&) = delete;
    // Each frame, `seconds` since the last.
    void update(const RainHeard& heard, float seconds);
    void silence(); // every voice stopped (they start again on the next update that has rain)
    // Each kind's level over what the rain gives it (1), for checks: one kind of sound alone.
    float kind_level[int(RainLoop::Count)] = {1, 1, 1, 1, 1, 1, 1, 1, 1};

private:
    static constexpr int kLoops = int(RainLoop::Count), kMostChannels = 4;
    Mixer& mixer_;
    // Each loop's channels, a mono clip each, and each one's level as made (its pcm's, 0..1).
    std::shared_ptr<const Clip> loops_[kLoops][kMostChannels];
    float loop_rms_[kLoops][kMostChannels] = {};
    std::vector<std::shared_ptr<const Clip>> plinks_;
    int voices_[kLoops][kMostChannels] = {};
    struct Plink {
        int voice;
        gt3r::render::Vec3 toward, from; // where it landed from the eyes, and where the eyes were, world
        float loud, speed;
    };
    std::vector<Plink> plink_voices_;
    float plink_next_ = 0; // seconds to the next drop on a puddle near
    unsigned random_;
};

} // namespace openac::sound
