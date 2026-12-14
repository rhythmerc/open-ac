#include "openac/render/rain_drops.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace openac::render {

int rain_drop_count(float intensity, float speed) {
    if (intensity <= 0.005f) return 0;
    // 20,000 drops at 0.6 (heavy rain), fewer as it eases; a third as many at 60 m/s.
    const float n = 20000.0f * std::pow(std::min(intensity / 0.6f, 1.2f), 0.7f) / (1.0f + std::max(speed, 0.0f) / 30.0f);
    return int(std::lround(n));
}

float rain_fall_speed(float intensity) {
    // About 3 m/s for a drizzle's drops, 8.5 m/s for a downpour's.
    const float t = std::clamp(intensity / 0.5f, 0.0f, 1.0f);
    return 3.0f + 5.5f * t * t * (3 - 2 * t);
}

int rain_splash_count(float intensity, float speed) {
    if (intensity <= 0.005f) return 0;
    // 6,000 slots at 0.6 (10,000 splashes a second in the square about the eyes), fewer as it eases; a fifth at 50 m/s.
    const float n = 6000.0f * std::pow(std::min(intensity / 0.6f, 1.2f), 0.7f) / (1.0f + std::max(speed, 0.0f) / 12.0f);
    return int(std::lround(n));
}

SplashLayout splash_layout(float intensity, float speed, float reach, const SplashTuning& tuning, float near_period, float far_period) {
    SplashLayout l;
    const int near = rain_splash_count(intensity, speed);
    if (near <= 0 && rain_splash_count(intensity, 0) <= 0) return l;
    using L = SplashLayout;
    reach = std::clamp(reach, L::kNear, L::kFarthest);
    speed = std::max(speed, 0.0f);
    // The near square: today's count over its side, each slot once `near_period`.
    const float side = 2 * L::kNear;
    L::Ring& first = l.ring[0];
    first.outer = L::kNear, first.period = near_period, first.rate = float(near) / (near_period * side * side);
    // Each ring fades out where the next fades in (the last towards the reach), from its fraction of the edge.
    const float fade = std::clamp(tuning.fade, 0.3f, 0.95f), outer_fade = std::clamp(tuning.outer_fade, 0.3f, 0.95f);
    first.fade_out = outer_fade * first.outer;
    l.section[0] = {-L::kNear, -L::kNear, L::kNear, L::kNear, 0, near, 0};
    l.rings = l.sections = 1, l.total = near;
    // The rings: each out to twice the last's edge (the last to the reach), a quarter as dense from the near square's
    // rate standing, fewer as the eyes go faster by as much as the near square's at half (then a quarter) the speed.
    const float standing = float(rain_splash_count(intensity, 0)) / (near_period * side * side);
    float edge = L::kNear;
    for (int k = 1; k < L::kRings && edge < reach - 1e-3f; ++k) {
        L::Ring& r = l.ring[k];
        const float scale = float(1 << k);
        r.inner = edge, r.outer = std::min(edge * 2, reach), r.scale = tuning.ring_size[k - 1], r.period = far_period, r.ripples = false;
        r.rate = standing / (scale * scale) / (1 + speed / (12 * scale));
        r.fade_in = fade * r.inner, r.fade_out = outer_fade * r.outer;
        l.ring[k - 1].fade_out = r.fade_in;
        // The pinwheel of four rectangles about the square within (from where this ring fades in).
        const float a = r.fade_in, b = r.outer;
        const float rects[4][4] = {{-a, a, b, b}, {a, -b, b, a}, {-b, -b, a, -a}, {-b, -a, -a, b}};
        for (const auto& q : rects) {
            const int n = int(std::lround(r.rate * (q[2] - q[0]) * (q[3] - q[1]) * far_period));
            l.section[l.sections++] = {q[0], q[1], q[2], q[3], l.total, n, k};
            l.total += n;
        }
        edge = r.outer, l.rings = k + 1;
    }
    return l;
}

namespace {

struct TuningName {
    const char* name;
    float SplashTuning::*value;
    int ring; // a ring_size's (-1: none)
};
constexpr TuningName kTuning[] = {{"beam", &SplashTuning::beam, -1},           {"beamrange", &SplashTuning::beam_range, -1},
                                  {"crowns", &SplashTuning::crown_alpha, -1}, {"unlit", &SplashTuning::crown_unlit, -1},
                                  {"ripples", &SplashTuning::ripple_alpha, -1},
                                  {"lamps", &SplashTuning::ground_light, -1},  {"sky", &SplashTuning::haze_light, -1},
                                  {"knee", &SplashTuning::knee, -1},           {"ring2", nullptr, 0},
                                  {"ring3", nullptr, 1},                       {"fainter", &SplashTuning::ring_fainter, -1},
                                  {"fade", &SplashTuning::fade, -1},           {"outer", &SplashTuning::outer_fade, -1},
                                  {"height", &SplashTuning::crown_height, -1}, {"width", &SplashTuning::crown_width, -1}};

float& tuned(SplashTuning& t, const TuningName& n) { return n.value ? t.*n.value : t.ring_size[n.ring]; }

} // namespace

std::string splash_tuning_text(const SplashTuning& t) {
    std::string text;
    SplashTuning copy = t;
    for (const TuningName& n : kTuning) {
        char item[48];
        std::snprintf(item, sizeof item, "%s%s=%g", text.empty() ? "" : ",", n.name, double(tuned(copy, n)));
        text += item;
    }
    return text;
}

bool read_splash_tuning(std::string_view text, SplashTuning& t) {
    SplashTuning read = t;
    while (!text.empty()) {
        const size_t comma = text.find(','), equals = text.find('=');
        const std::string_view item = text.substr(0, comma);
        text = comma == std::string_view::npos ? std::string_view{} : text.substr(comma + 1);
        if (equals >= item.size()) return false;
        const std::string_view name = item.substr(0, equals);
        const std::string number(item.substr(equals + 1));
        char* end = nullptr;
        const float v = std::strtof(number.c_str(), &end);
        if (number.empty() || *end != '\0' || !std::isfinite(v)) return false;
        const TuningName* found = nullptr;
        for (const TuningName& n : kTuning)
            if (name == n.name) found = &n;
        if (!found) return false;
        tuned(read, *found) = v;
    }
    t = read;
    return true;
}

float splash_ring_weight(const SplashLayout::Ring& ring, float r) {
    const auto smooth = [](float a, float b, float x) {
        const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
        return t * t * (3 - 2 * t);
    };
    const float in = ring.inner > 0 ? smooth(ring.fade_in, ring.inner, r) : 1.0f;
    return in * (1 - smooth(ring.fade_out, ring.outer, r));
}

} // namespace openac::render
