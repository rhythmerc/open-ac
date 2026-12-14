#include "rain_sound_cli.h"

#include "openac/sound/mixer.h"
#include "openac/sound/rain_sound.h"
#include "openac/sound/wiper_sound.h"
#include "openac/render/windscreen.h"

#include "base/file.h"
#include "formats/png_writer.h"
#include "openac/light/storm.h"
#include "openac/sound/thunder.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace openac::app {

namespace gr = gt3r::render;

namespace {

// What is heard at a time `t` seconds into a scene.
struct Moment {
    float intensity = 0, wetness = 0, water = 0, speed = 0;
    bool inside = false;
    int wipers = 0;    // 0 off, 1 slow, 2 fast
    float pause = 0;   // seconds between their cycles (intermittent)
    bool rain = true;  // the rain heard (else the wipers alone)
    float yaw = 0;     // degrees the head is turned to the left
};

// A wiper as Drive runs one (its cycle 45 or 65 times a minute, the pause between), with a stroke of a blade on an arm:
// its points 0.35 m from the pivot on average, turned 100 degrees out and back as a crank-rocker does (a cosine), over a
// glass of 32 strips across the sweep each wiped as the blade passes (the drops they took since, the water it meets).
struct Wiper {
    double phase = 0;
    float wait = 0, clock = 0, wiped[32] = {};
    sound::WiperHeard heard;
    void step(const Moment& m, float seconds) {
        const double per_second = (m.wipers == 2 ? 65.0 : 45.0) / 60.0, was = phase;
        if (phase > 0 || (m.wipers > 0 && (wait -= seconds) <= 0)) {
            phase += seconds * per_second;
            if (phase >= 1) phase = 0, wait = m.pause;
        }
        clock += render::windscreen_drop_rate(m.intensity) * seconds;
        const auto out = [](double p) { return float(0.5 - 0.5 * std::cos(6.283185307 * p)); };
        const float a = out(was), b = phase > 0 ? out(phase) : 0.0f;
        double drops = 0;
        int strips = 0;
        for (int k = int(std::min(a, b) * 31); k <= int(std::max(a, b) * 31) && phase != was; ++k)
            drops += std::clamp(clock - wiped[k], 0.0f, 10.0f), ++strips, wiped[k] = clock;
        if (strips) heard.water = sound::wiper_water(float(drops / strips), m.intensity);
        heard.moving = phase > 0, heard.fast = m.wipers == 2, heard.out = b, heard.inside = m.inside;
        heard.speed = heard.moving ? float(0.35 * 1.745 * 3.14159265 * std::fabs(std::sin(6.283185307 * phase)) * per_second) : 0.0f;
        heard.strokes += sound::wiper_strokes(was, phase, 0.5);
        heard.cycle = float(1 / per_second), heard.turn = 0.5f;
    }
};

struct Scene {
    const char* name;
    double seconds;
    std::function<Moment(double)> at;
    std::vector<sound::RainLoop> alone = {}; // the rain's sounds heard (none: all)
    bool spatial = true;                     // placed by the head (else as it faces ahead)
};

} // namespace

int rain_sound_cli(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "open-ac --rain-sound-clips <folder>\n");
        return 2;
    }
    const std::string folder = argv[2];
    const auto ramp = [](double t, double t0, double t1) { return float(std::clamp((t - t0) / (t1 - t0), 0.0, 1.0)); };
    // The head turning: ahead, to the left, back, to the right (degrees to the left), each move eased over 2 s.
    const auto turning = [](double t) {
        const auto ease = [](double t, double t0) {
            const double x = std::clamp((t - t0) / 2, 0.0, 1.0);
            return x * x * (3 - 2 * x);
        };
        return float(90 * (ease(t, 2) - ease(t, 6) - ease(t, 8)));
    };
    using L = sound::RainLoop;
    const std::vector<Scene> scenes = {
        {"outside-drizzle", 10, [](double) { return Moment{0.1f, 0.6f, 0.05f, 0, false}; }},
        {"outside-light", 10, [](double) { return Moment{0.3f, 1, 0.25f, 0, false}; }},
        {"outside-heavy", 10, [](double) { return Moment{0.6f, 1, 0.6f, 0, false}; }},
        {"inside-light", 10, [](double) { return Moment{0.3f, 1, 0.25f, 0, true}; }},
        {"inside-heavy", 10, [](double) { return Moment{0.6f, 1, 0.6f, 0, true}; }},
        // Pulling away in heavy rain to 200 km/h, from inside.
        {"inside-driving", 16, [&](double t) { return Moment{0.5f, 1, 0.5f, 55 * ramp(t, 1, 14), true}; }},
        // Passing by outside: the tyres on a wet road.
        {"outside-driving", 12, [&](double t) { return Moment{0.3f, 1, 0.3f, 8 + 40 * ramp(t, 1, 10), false}; }},
        // The rain coming on, outside, from nothing to a downpour.
        {"outside-coming-on", 20, [&](double t) { return Moment{0.7f * ramp(t, 1, 18), 1, 0, 0, false}; }},
        // The wipers (sound/wiper_sound.h), from inside a parked car: in a drizzle every 5 s, in light rain slow, in heavy
        // rain fast, on a dry windscreen (slow and fast), and alone (no rain heard) slow in light rain and fast.
        {"wipers-drizzle", 16, [](double) { return Moment{0.08f, 0.6f, 0.05f, 0, true, 1, 5}; }},
        {"wipers-light", 10, [](double) { return Moment{0.3f, 1, 0.25f, 0, true, 1}; }},
        {"wipers-heavy", 10, [](double) { return Moment{0.6f, 1, 0.6f, 0, true, 2}; }},
        {"wipers-dry", 10, [](double) { return Moment{0, 0, 0, 0, true, 1}; }},
        {"wipers-dry-fast", 10, [](double) { return Moment{0, 0, 0, 0, true, 2}; }},
        {"wipers-alone-slow", 10, [](double) { return Moment{0.3f, 1, 0.25f, 0, true, 1, 0, false}; }},
        {"wipers-alone-fast", 10, [](double) { return Moment{0.6f, 1, 0.6f, 0, true, 2, 0, false}; }},
        // The head turning in heavy rain, parked (its sounds placed about it).
        {"turning-inside", 12, [&](double t) { return Moment{0.5f, 1, 0.5f, 0, true, 0, 0, true, turning(t)}; }},
        {"turning-inside-fixed", 12, [&](double t) { return Moment{0.5f, 1, 0.5f, 0, true, 0, 0, true, turning(t)}; }, {}, false},
        {"turning-glass", 12, [&](double t) { return Moment{0.5f, 1, 0.5f, 0, true, 0, 0, true, turning(t)}; }, {L::GlassLight, L::GlassHeavy}},
        {"turning-roof", 12, [&](double t) { return Moment{0.5f, 1, 0.5f, 0, true, 0, 0, true, turning(t)}; }, {L::RoofLight, L::RoofHeavy}},
        {"turning-outside", 12, [&](double t) { return Moment{0.5f, 1, 0.5f, 0, false, 0, 0, true, turning(t)}; }},
    };
    const gr::Vec3 eyes{0.37f, 1.1f, -0.2f};
    const sound::RainCabin cabin = sound::typical_cabin(eyes);
    constexpr int kRate = 48000, kFps = 60;
    for (const Scene& s : scenes) {
        sound::Mixer mixer(kRate);
        sound::RainSound rain(mixer, 1);
        if (!s.alone.empty())
            for (int k = 0; k < int(sound::RainLoop::Count); ++k)
                rain.kind_level[k] = std::find(s.alone.begin(), s.alone.end(), sound::RainLoop(k)) != s.alone.end() ? 1.0f : 0.0f;
        sound::WiperSound wipers(mixer, 1);
        Wiper wiper;
        std::vector<float> block(2 * kRate / kFps);
        std::vector<gt3r::s16> pcm;
        float peak = 0;
        double sum = 0;
        for (int f = 0, n = int(s.seconds * kFps); f < n; ++f) {
            const Moment m = s.at(double(f) / kFps);
            if (m.rain) {
                sound::RainHeard h{m.intensity, m.wetness, m.water, m.speed, m.inside, false};
                // The car at the world's middle facing its +z (x its left), the head turned `yaw` to the left.
                const float yaw = (s.spatial ? m.yaw : 0.0f) * 3.14159265f / 180;
                h.ear = {eyes, {-std::cos(yaw), 0, std::sin(yaw)}, {std::sin(yaw), 0, std::cos(yaw)}};
                sound::place_cabin(h, cabin, gr::Mat4::identity(), {0, 0, m.speed});
                rain.update(h, 1.0f / kFps);
            }
            wiper.step(m, 1.0f / kFps);
            wipers.update(wiper.heard, 1.0f / kFps);
            wiper.heard.strokes = 0;
            mixer.mix(block.data(), block.size() / 2);
            for (float x : block) {
                peak = std::max(peak, std::fabs(x)), sum += double(x) * x;
                pcm.push_back(gt3r::s16(std::lround(std::clamp(x, -1.0f, 1.0f) * 32767)));
            }
        }
        const std::string out = folder + "/" + s.name + ".wav";
        if (!gt3r::write_host_file(out, gt3r::encode_wav(kRate, 2, pcm))) {
            std::fprintf(stderr, "cannot write %s\n", out.c_str());
            return 1;
        }
        std::printf("%-20s %4.0f s  peak %.2f  rms %.3f (%.1f dBFS)\n", s.name, s.seconds, double(peak),
                    std::sqrt(sum / double(std::max<size_t>(pcm.size(), 1))),
                    10 * std::log10(sum / double(std::max<size_t>(pcm.size(), 1)) + 1e-12));
    }
    return 0;
}

int thunder_clips_cli(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "open-ac --thunder-clips <folder>\n");
        return 1;
    }
    const std::string folder = argv[2];
    gt3r::host_make_dir(folder);
    const auto write = [&](const std::string& name, int rate, int channels, const std::vector<gt3r::s16>& pcm) {
        const std::string out = folder + "/" + name + ".wav";
        if (!gt3r::write_host_file(out, gt3r::encode_wav(rate, channels, pcm))) return std::fprintf(stderr, "cannot write %s\n", out.c_str()), false;
        std::printf("%-34s %5.1f s\n", name.c_str(), double(pcm.size()) / channels / rate);
        return true;
    };
    struct One {
        const char* name;
        float distance;
        bool ground;
        unsigned seed;
    };
    const One ones[] = {{"thunder-gen-near-crack-300m", 300, true, 1},  {"thunder-gen-near-crack-600m", 600, true, 2},
                        {"thunder-gen-mid-2km", 2000, true, 3},         {"thunder-gen-mid-4km", 4000, true, 4},
                        {"thunder-gen-distant-9km", 9000, true, 5},     {"thunder-gen-distant-15km", 15000, true, 6},
                        {"thunder-gen-intracloud-5km", 5000, false, 7}};
    for (const One& o : ones) {
        const sound::Clip c = sound::make_thunder(o.distance, o.ground, sound::Thunder::kRate, o.seed);
        if (!write(o.name, c.rate, 1, c.pcm)) return 1;
    }
    // A minute of a storm at full and at half strength, parked (after a minute and a half of it unheard: the thunder of
    // the strikes before already rolling), each strike listed; its peak, how much of it the mixer's limiter took (over
    // 0.9) and its loudness each half second. At full strength the first seed whose minute has a crack and its bolt.
    for (const float strength : {1.0f, 0.5f}) {
        constexpr int kRate = 48000, kFps = 60, kBefore = 90;
        sound::Mixer mixer(kRate);
        sound::Thunder thunder(mixer, 3, 1);
        // (the first seed whose minute heard has a crack and its bolt, at full strength: a minute that shows one)
        uint32_t seed = 1;
        for (; strength == 1 && seed < 50; ++seed) {
            light::Storm trial(seed);
            trial.set_strength(strength);
            const std::vector<light::Strike> all = trial.step(kBefore + 55);
            if (std::any_of(all.begin(), all.end(), [&](const light::Strike& k) { return k.at > kBefore && k.bolt() && k.thunder() == light::ThunderKind::Near; })) break;
        }
        light::Storm storm(seed);
        storm.set_strength(strength);
        std::vector<light::Strike> coming;
        const sound::Listener ear{{0, 1.1f, 0}, {-1, 0, 0}, {0, 0, 1}};
        std::vector<float> block(2 * kRate / kFps);
        std::vector<gt3r::s16> pcm;
        float peak = 0;
        size_t limited = 0;
        std::vector<double> loudness; // each half second's, dB
        double sum = 0;
        int counted = 0;
        std::printf("a storm at %.0f%% (seed %u):\n", double(strength) * 100, seed);
        for (int f = 0; f < (kBefore + 60) * kFps; ++f) {
            const bool heard = f >= kBefore * kFps;
            for (const light::Strike& s : storm.step(1.0 / kFps)) coming.push_back(s);
            for (size_t i = 0; i < coming.size();) {
                const light::Strike& s = coming[i];
                if (s.thunder_at() > storm.clock()) {
                    ++i;
                    continue;
                }
                const float a = s.bearing * 3.14159265f / 180;
                thunder.play(int(s.thunder()), s.variant, s.distance, {std::sin(a), 0, std::cos(a)}, s.energy);
                if (heard)
                    std::printf("  %5.1f s: a strike %5.0f m off at %3.0f degrees%s, heard %4.1f s later\n", s.at - kBefore, double(s.distance),
                                double(s.bearing), s.bolt() ? " (a bolt)" : s.ground ? "" : " (in the clouds)", s.thunder_at() - s.at);
                coming.erase(coming.begin() + long(i));
            }
            thunder.update(ear, false);
            mixer.mix(block.data(), block.size() / 2);
            if (!heard) continue;
            for (float x : block) {
                peak = std::max(peak, std::fabs(x)), limited += std::fabs(x) > 0.9f;
                sum += double(x) * x;
                pcm.push_back(gt3r::s16(std::lround(std::clamp(x, -1.0f, 1.0f) * 32767)));
            }
            if (++counted == kFps / 2) loudness.push_back(10 * std::log10(sum / double(block.size() * size_t(counted)) + 1e-12)), sum = 0, counted = 0;
        }
        std::sort(loudness.begin(), loudness.end());
        std::printf("  peak %.2f, %zu samples limited; loudness each half second %.1f dB (a tenth) %.1f (half) %.1f (most)\n", double(peak), limited,
                    loudness[loudness.size() / 10], loudness[loudness.size() / 2], loudness.back());
        if (!write(strength == 1 ? "thunder-gen-storm-minute-100" : "thunder-gen-storm-minute-50", kRate, 2, pcm)) return 1;
    }
    return 0;
}

} // namespace openac::app
