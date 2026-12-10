#pragma once
// Voices mixed into stereo: each a clip of 16-bit PCM played at a speed (resampled, straight between frames), looped
// or once, with a gain per side. Gains and speeds change smoothly over each mixed block, so a change never clicks.
// The game thread starts, changes and stops voices; the audio thread mixes (AudioOutput, SDL's playback device).

#include "base/bytes.h"

#include <array>
#include <cstddef>
#include <memory>
#include <mutex>
#include <vector>

namespace openac::sound {

struct Clip {
    std::vector<gt3r::s16> pcm; // interleaved
    int channels = 1, rate = 44100;
    gt3r::u32 frames = 0;
    gt3r::u32 loop_start = 0, loop_end = 0; // the frames a loop repeats, [start, end); end 0: the whole clip
};

// A second-order filter on a voice: a low-pass at `hz` with resonance `q` (0.7071: no peak), or a shelf raising or
// cutting by `db` what is below (LowShelf) or above (HighShelf) `hz`.
struct Filter {
    enum Kind { LowPass, LowShelf, HighShelf } kind = LowPass;
    float hz = 1000, q = 0.7071f, db = 0;
    bool operator==(const Filter&) const = default;
};

class Mixer {
public:
    explicit Mixer(int rate = 48000) : rate_(rate) {}
    int rate() const { return rate_; }

    // A new voice from `start_frame` of the clip; its id (never reused). It rises from silence over `attack` seconds
    // (0: over the next block).
    int play(std::shared_ptr<const Clip> clip, bool loop, double start_frame, float left, float right, float speed,
             float attack = 0);
    void set(int voice, float left, float right, float speed);
    // The voice's filters, in order (none: as recorded). Their state carries on when they change.
    void filter(int voice, const std::vector<Filter>& filters);
    void stop(int voice, float release = 0); // fades out over `release` seconds (0: the next block), then ends
    bool playing(int voice) const;
    size_t voices() const;

    // The whole mix's level, 0..1 (to it over the next block): a fade.
    void set_level(float level);

    // The next `frames` of the mix, interleaved stereo, -1..1 (peaks over 0.9 rounded off).
    void mix(float* out, size_t frames);

private:
    struct Voice {
        int id = 0;
        std::shared_ptr<const Clip> clip;
        bool loop = false, stopping = false, started = false;
        double pos = 0;
        float left = 0, right = 0, speed = 1;      // the targets
        float at_left = 0, at_right = 0, at_speed = 1; // where the last block ended
        float env = 1, env_step = 0; // the envelope (0..1) and its change per output frame
        std::vector<Filter> filters;
        std::vector<std::array<float, 5>> coef;  // per filter: b0, b1, b2, a1, a2 (over a0)
        std::vector<std::array<float, 4>> state; // per filter: each side's two delays
    };
    int rate_;
    mutable std::mutex lock_;
    std::vector<Voice> voices_;
    int next_ = 1;
    float level_ = 1, at_level_ = 1;
};

// The system's playback device fed by a mixer, from SDL's audio thread. Null when there is no device.
class AudioOutput {
public:
    static std::unique_ptr<AudioOutput> open(Mixer& mixer);
    ~AudioOutput();
    void pause(bool paused); // the device asks for nothing meanwhile: the mixer stands still
    struct Impl;

private:
    AudioOutput() = default;
    std::unique_ptr<Impl> impl_;
};

} // namespace openac::sound
