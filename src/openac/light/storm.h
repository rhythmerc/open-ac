#pragma once
// Thunderstorms (docs/RAIN.md "Storms"): strikes of lightning about the car, each at a distance and a bearing, its flash
// seen at once and its thunder heard distance / 343 m/s later. Most are far: their thunder low booms and rumble, no bolt
// seen, at most a faint flicker of the clouds; the near ones a bolt, a bright flash and a hard crack. The Enhanced
// weather's alone, while it rains (the game's weathers have none).
//
// Ours, from the climatology of thunderstorms: a storm's flashes come from one or two a minute to 20 or 30 in a severe
// one, most of them within the clouds; a flash to the ground is a few return strokes some 40 to 60 ms apart; thunder
// carries 15 to 25 km, so under a strong storm it rolls almost without a break. Strikes fall evenly over the ground
// round the car out to kHeardReach, so most are far (a ring's area grows with its radius); a stronger storm comes
// closer, and more of it is over the car (its core: kCoreShare of its strikes at full strength within kCoreReach, more
// of them to the ground), so that at full strength a crack and its bolt come every minute or so. Flashes near enough
// to be seen come no closer together than kLeastSeenApart (a later one is taken farther off): no strobe.

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace openac::light {

inline constexpr float kSoundSpeed = 343;     // m/s, in air at 20 degrees
inline constexpr float kHeardReach = 18000;   // m: thunder farther is not heard over the rain
inline constexpr float kBoltReach = 6000;     // m: a bolt to the ground nearer is seen under the clouds' base
inline constexpr float kCrackReach = 1500;    // m: thunder nearer is a crack (the channel's near part close by)

// The thunder a strike makes as heard, by how far it is: a crack and its rumble, a rolling peal, a low rumble.
enum class ThunderKind { Near, Mid, Far };

struct Strike {
    double at = 0;        // s on the storm's clock: its first stroke's flash
    float distance = 0;   // m from the car, level
    float bearing = 0;    // degrees from +z towards +x: where it is
    bool ground = false;  // to the ground (a bolt); else within the clouds
    float energy = 1;     // its strength, about 0.6 to 1.6: its flash's and its thunder's
    int strokes = 1;      // its flashes: 1 to 4 (a flash to the ground: its return strokes)
    std::array<float, 4> stroke_at{}; // each stroke's time after `at`, s (the first 0)
    int variant = 0;      // which of the thunders of its kind it makes (0..kThunderVariants-1)
    unsigned seed = 0;    // its own (the bolt's shape)

    // Seen as a bolt: to the ground, within kBoltReach.
    bool bolt() const { return ground && distance < kBoltReach; }
    // When its thunder starts to be heard, s on the storm's clock.
    double thunder_at() const { return at + double(distance) / kSoundSpeed; }
    ThunderKind thunder() const { return distance < kCrackReach ? ThunderKind::Near : distance < kBoltReach ? ThunderKind::Mid : ThunderKind::Far; }
    // Its flash's brightness at the car `t` s on the storm's clock, about 0..1.5: each stroke a sharp rise falling over
    // some 60 ms (its continuing current), as bright as its energy over the square of its distance (half for one within
    // the clouds, which they muffle), so that a strike 10 km off is a faint flicker.
    float flash(double t) const;
    // Its bolt's own light `t` s on the storm's clock, 0..1, whatever its distance: each return stroke re-lighting the
    // same channel (up at once, falling over about 60 ms), and after the last the channel lingering faint (an eighth,
    // falling over 100 ms: seen for some 150 to 200). The branches (`branches` true) are the leader's, lit by the first stroke alone.
    float channel(double t, bool branches = false) const;
    // When its bolt is dark again, s after `at`.
    double channel_ends() const { return double(stroke_at[size_t(std::clamp(strokes, 1, 4) - 1)]) + 0.6; }
};
inline constexpr int kThunderVariants = 3;

// How bright a flash is at a distance, before its strokes' shape: 1 at 1.5 km and nearer, falling as 1 / distance^2.
float flash_reach(float distance);

// The storm's strikes over time, the same for the same seed and strength.
class Storm {
public:
    explicit Storm(uint32_t seed = 1) : rng_(seed ? seed : 1) {}
    // How strong it is, 0 (none) to 1: how often it strikes (kRarest to kMost a minute, as the strength to the power
    // 1.5: half strength some 10) and how close it comes (to within lerp(kFarthestNear, kNearestNear) at the closest;
    // its core's share as the strength squared).
    void set_strength(float strength);
    float strength() const { return strength_; }
    // The strikes from where the clock was to `seconds` later (their flash in that time), the clock then there.
    std::vector<Strike> step(double seconds);
    double clock() const { return clock_; }

    static constexpr float kRarest = 1, kMost = 26;                 // strikes a minute, at strength 0+ and 1
    static constexpr float kCoreShare = 0.4f, kCoreReach = 3000;    // the share over the car at full strength; m
    static constexpr float kGroundShare = 0.25f, kCoreGround = 0.4f; // to the ground, of all; of the core's
    static constexpr double kLeastSeenApart = 2.5;                  // s between flashes within kBoltReach
    static constexpr float kFarthestNear = 6000, kNearestNear = 250; // m: the nearest strikes come, at strength 0+ and 1

private:
    float uniform(); // 0..1
    Strike next(double after);
    uint32_t rng_;
    float strength_ = 0;
    double clock_ = 0;
    double next_at_ = -1; // the next strike's time (-1: not drawn yet)
    double last_seen_ = -1e9; // the last strike's within kBoltReach
    Strike pending_;
};

} // namespace openac::light
