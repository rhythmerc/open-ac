#include "rain_sound_cli.h"

#include "openac/sound/mixer.h"
#include "openac/sound/rain_sound.h"

#include "base/file.h"
#include "formats/png_writer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace openac::app {

namespace {

// What is heard at a time `t` seconds into a scene.
struct Moment {
    float intensity = 0, wetness = 0, water = 0, speed = 0;
    bool inside = false;
};

struct Scene {
    const char* name;
    double seconds;
    std::function<Moment(double)> at;
};

} // namespace

int rain_sound_cli(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "open-ac --rain-sound-clips <folder>\n");
        return 2;
    }
    const std::string folder = argv[2];
    const auto ramp = [](double t, double t0, double t1) { return float(std::clamp((t - t0) / (t1 - t0), 0.0, 1.0)); };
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
    };
    constexpr int kRate = 48000, kFps = 60;
    for (const Scene& s : scenes) {
        sound::Mixer mixer(kRate);
        sound::RainSound rain(mixer, 1);
        std::vector<float> block(2 * kRate / kFps);
        std::vector<gt3r::s16> pcm;
        float peak = 0;
        double sum = 0;
        for (int f = 0, n = int(s.seconds * kFps); f < n; ++f) {
            const Moment m = s.at(double(f) / kFps);
            rain.update({m.intensity, m.wetness, m.water, m.speed, m.inside, false}, 1.0f / kFps);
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

} // namespace openac::app
