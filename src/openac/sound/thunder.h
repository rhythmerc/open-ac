#pragma once
// Thunder (docs/RAIN.md "Storms"), made in code: no recordings. Ribner and Roy's quasilinear model of a tortuous channel
// (JASA 72(6), 1982: "a tortuous line emitting N-shaped pressure waves from points all along its length"), as Glassner
// built it ("The Digital Ceraunoscope", IEEE CG&A 20(3), 2000): the channel a random walk of 3 m segments, each emitting
// an N-wave of a few milliseconds, heard distance / 343 m/s later and 1 / distance as loud. Where the channel runs across
// the line to the ear its waves arrive together (a clap); where it runs along it they spread into rumble; its lowest part
// hidden from a far ear by refraction (paths bent over an arc of 55 km in a storm: at 3 km the lowest 82 m). Each wave
// low-passed by the air over its path (ISO 9613-2's octave absorption at 20 degrees, 70% humidity: 5 dB/km at 1 kHz,
// 22.9 at 4 kHz), so a near strike's nearest metres crack and a far one is low booms. Echoes off the ground and terrain:
// many taps of the low part (after the random multi-tap echoes of Farnell's "Designing Sound", practical 17); a fast
// compressor (after Fineberg, Walters and Reiss, "Advances in Thunder Sound Synthesis", AES 152, 2022).
//
// Ours, the code; the clips made once on a thread (Drive), a few of each kind, and played as a strike's thunder comes.

#include "openac/sound/listener.h"
#include "openac/sound/mixer.h"

#include <memory>
#include <vector>

namespace openac::sound {

// The air's absorption at `hz`, dB/km (ISO 9613-2 Table 2 at 20 degrees C, 70% humidity, between its octaves).
float air_absorption(float hz);
// The frequency above which the air over `metres` takes 6 dB or more: what is left of a sharp wave there (Hz).
float heard_cutoff(float metres);

// A strike's thunder heard from `distance` metres (level) from where it struck: to the ground (a channel up from it to
// the clouds and on through them), or within the clouds alone; mono at `rate`, its first wave at its start (the delay
// from the flash is the player's), peaks held to about 0.9.
Clip make_thunder(float distance, bool ground, int rate, unsigned seed);

// The thunders, made once and played as strikes come.
class Thunder {
public:
    // The kinds' clips (light::ThunderKind's order: near, mid, far), `variants` of each, made at kDesigned's distances.
    // About a second on a desktop's core: make it on a thread.
    explicit Thunder(Mixer& mixer, int variants = 3, unsigned seed = 1);
    ~Thunder(); // its voices stopped
    Thunder(const Thunder&) = delete;
    Thunder& operator=(const Thunder&) = delete;
    static constexpr float kDesigned[3] = {500, 3000, 10000}; // m
    static constexpr int kRate = 24000;

    // A thunder starting now: of kind `kind` (0 near, 1 mid, 2 far), its `variant`, from `distance` metres the way
    // `toward` (world, from the ears); `level` over its own (1).
    void play(int kind, int variant, float distance, const gt3r::render::Vec3& toward, float level = 1);
    // Each frame: each voice's ears from where the head is now, quieter inside a car (`inside`), the whole times `level`.
    void update(const Listener& ear, bool inside, float level = 1);
    void silence();
    size_t playing() const;

private:
    Mixer& mixer_;
    int variants_;
    std::vector<std::shared_ptr<const Clip>> clips_; // kind * variants_ + variant
    struct Voice {
        int id;
        gt3r::render::Vec3 toward;
        float gain;
    };
    std::vector<Voice> voices_;
    Listener ear_;
    bool inside_ = false;
    float level_ = 1;
};

} // namespace openac::sound
