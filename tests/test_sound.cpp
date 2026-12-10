// The mixer (sound/mixer.h) and the 3D panner's rolloff (formats/fmod/events.h).
#include "test_framework.h"

#include "openac/formats/fmod/events.h"
#include "openac/sound/car_sound.h"
#include "openac/sound/mixer.h"

#include <cmath>
#include <memory>
#include <string>
#include <vector>

using namespace openac;

namespace {

// A mono clip counting up 0, 1000, 2000, ... (one step a frame), at the mixer's own rate.
std::shared_ptr<sound::Clip> ramp_clip(int frames, int rate) {
    auto c = std::make_shared<sound::Clip>();
    c->rate = rate, c->frames = gt3r::u32(frames);
    for (int i = 0; i < frames; ++i) c->pcm.push_back(gt3r::s16(i * 1000));
    return c;
}

float at(int frame) { return float(frame * 1000) / 32768.0f; }

} // namespace

TEST(sound_mixer_plays_loops_and_stops) {
    sound::Mixer m(1000);
    std::vector<float> out(2 * 8);
    // Once, at its own speed: the clip's frames, the gain ramping from 0 over the first block.
    const int once = m.play(ramp_clip(4, 1000), false, 0, 1, 1, 1);
    m.mix(out.data(), 4);
    CHECK(out[0] == 0 && std::fabs(out[2 * 3] - at(3) * 0.75f) < 1e-4f);
    m.mix(out.data(), 4); // past its end: silent, then gone
    CHECK(out[0] == 0 && !m.playing(once));

    // Looped at twice the speed: frames 0, 2, 0, 2, ... (no ramp: the second block); the right side at half gain.
    const int loop = m.play(ramp_clip(4, 1000), true, 0, 1, 0.5f, 2);
    m.mix(out.data(), 2);
    m.mix(out.data(), 4);
    CHECK(std::fabs(out[0]) < 1e-4f && std::fabs(out[2] - at(2)) < 1e-4f && std::fabs(out[4]) < 1e-4f);
    CHECK(std::fabs(out[3] - at(2) * 0.5f) < 1e-4f);
    // Half speed: halfway between frames.
    m.set(loop, 1, 1, 0.5f);
    m.mix(out.data(), 4);
    m.mix(out.data(), 2);
    CHECK(m.playing(loop) && m.voices() == 1);
    // Stopped: faded over the next block (still sounding at its start), then gone.
    m.stop(loop);
    m.mix(out.data(), 4);
    CHECK(out[0] != 0 || out[2] != 0);
    CHECK(!m.playing(loop) && m.voices() == 0);
}

TEST(sound_mixer_uses_a_clips_own_loop) {
    sound::Mixer m(1000);
    auto c = ramp_clip(6, 1000);
    c->loop_start = 2, c->loop_end = 4; // frames 2 and 3 repeat
    m.play(c, true, 0, 1, 1, 1);
    std::vector<float> out(2 * 8);
    m.mix(out.data(), 1);    // frame 0 (silent: the ramp's start)
    m.mix(out.data(), 8);    // frames 1, 2, 3, 2, 3, 2, 3, 2
    CHECK(std::fabs(out[0] - at(1)) < 1e-4f && std::fabs(out[2 * 3] - at(2)) < 1e-4f && std::fabs(out[2 * 4] - at(3)) < 1e-4f);
}

TEST(sound_mixer_envelopes) {
    sound::Mixer m(1000);
    auto c = std::make_shared<sound::Clip>();
    c->rate = 1000, c->frames = 4, c->pcm = {16384, 16384, 16384, 16384}; // 0.5 throughout
    std::vector<float> out(2 * 10);
    // Rising over 10 ms (10 frames): a tenth more each frame, after the first block's gain ramp.
    const int id = m.play(c, true, 0, 1, 1, 1, 0.01f);
    m.mix(out.data(), 1);
    m.mix(out.data(), 10);
    CHECK(std::fabs(out[0] - 0.5f * 0.2f) < 1e-4f && std::fabs(out[2 * 4] - 0.5f * 0.6f) < 1e-4f && std::fabs(out[2 * 9] - 0.5f) < 1e-4f);
    // Released over 5 ms: half way down after 2.5 frames, silent and gone after 5.
    m.stop(id, 0.005f);
    m.mix(out.data(), 10);
    CHECK(std::fabs(out[0] - 0.5f * 0.8f) < 1e-4f && out[2 * 6] == 0);
    CHECK(!m.playing(id));
}

TEST(sound_rolloff) {
    fmod::Spatializer s;
    s.min_distance = 6, s.max_distance = 350;
    s.rolloff = fmod::Spatializer::Linear;
    CHECK(s.gain(3) == 1 && std::fabs(s.gain(178) - 0.5f) < 1e-4f && s.gain(400) == 0);
    s.rolloff = fmod::Spatializer::LinearSquared;
    CHECK(std::fabs(s.gain(178) - 0.25f) < 1e-4f);
    s.rolloff = fmod::Spatializer::Inverse;
    CHECK(std::fabs(s.gain(12) - 0.5f) < 1e-4f && s.gain(1000) > 0);
    s.rolloff = fmod::Spatializer::InverseTapered;
    CHECK(std::fabs(s.gain(12) - 0.5f) < 1e-4f && s.gain(349) < 0.001f && s.gain(400) == 0);
}

TEST(sound_mixer_filters) {
    // A tone at a quarter of the rate (1, 0, -1, 0, ...) through a low-pass at a fortieth of it: almost gone; a steady
    // level through it unchanged.
    sound::Mixer m(48000);
    auto c = std::make_shared<sound::Clip>();
    c->rate = 48000, c->frames = 4, c->pcm = {16384, 0, -16384, 0};
    const int tone = m.play(c, true, 0, 1, 1, 1);
    m.filter(tone, {{sound::Filter::LowPass, 1200, 0.7071f, 0}});
    std::vector<float> out(2 * 4800);
    m.mix(out.data(), 4800);
    m.mix(out.data(), 4800);
    float peak = 0;
    for (size_t i = 0; i < out.size(); ++i) peak = std::max(peak, std::fabs(out[i]));
    CHECK(peak < 0.5f * 0.01f);
    m.stop(tone);
    m.mix(out.data(), 4800);
    // A low shelf cutting 12 dB: a steady level a quarter as loud.
    c = std::make_shared<sound::Clip>();
    c->rate = 48000, c->frames = 4, c->pcm = {16384, 16384, 16384, 16384};
    const int dc = m.play(c, true, 0, 1, 1, 1);
    m.filter(dc, {{sound::Filter::LowShelf, 400, 0.7071f, -12}});
    m.mix(out.data(), 4800);
    m.mix(out.data(), 4800);
    CHECK(std::fabs(out[2 * 4799] - 0.5f * std::pow(10.0f, -12.0f / 20)) < 1e-3f);
}

// A car's bank among others its sfx folder carries, whatever order the folder lists them in (a headset's content://
// listing is not by name).
TEST(car_bank_is_the_cars_own) {
    const std::string guids = "{1} bank:/showroom\r\n{2} bank:/my_swap\r\n{3} bank:/common\r\n{4} event:/cars/k24/engine_ext\r\n";
    // Named as the folder, first or last.
    CHECK(sound::car_bank("k24", {"ks_a.bank", "k24.bank", "z.bank", "GUIDs.txt"}, guids) == "k24.bank");
    CHECK(sound::car_bank("K24", {"z.bank", "ks_a.bank", "k24.BANK"}, "") == "k24.BANK");
    // Else the one GUIDs.txt names, the game's common and showroom aside.
    CHECK(sound::car_bank("other", {"z.bank", "showroom.bank", "My_Swap.bank", "ks_a.bank"}, guids) == "My_Swap.bank");
    // Else the first by name; none.
    CHECK(sound::car_bank("other", {"z.bank", "ks_a.bank"}, "") == "ks_a.bank");
    CHECK(sound::car_bank("other", {"GUIDs.txt"}, guids).empty());
}
