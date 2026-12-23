#include "openac/light/exposure.h"

#include <algorithm>
#include <cmath>

namespace openac::light {

namespace gr = gt3r::render;

namespace {
// Lights' logarithms and their weights: the mean, and that of the darker half (by weight).
struct Meter {
    std::vector<std::pair<float, double>> met;
    void add(float light, double weight) { met.emplace_back(light, weight); }
    float mean(float* shade) {
        double sum = 0, weights = 0;
        for (const auto& [l, w] : met) sum += w * l, weights += w;
        if (shade) *shade = 0;
        if (weights <= 0) return 0;
        if (shade) {
            std::sort(met.begin(), met.end());
            double dark = 0, left = weights / 2;
            for (size_t i = 0; i < met.size() && left > 0; ++i) dark += std::min(met[i].second, left) * met[i].first, left -= met[i].second;
            *shade = float(dark / (weights / 2));
        }
        return float(sum / weights);
    }
};
} // namespace

float metered(const std::vector<gr::Vec3>& texels, int side, const gr::Vec3& ahead, float window, float black, float* shade) {
    if (shade) *shade = 0;
    if (side <= 0 || texels.size() < size_t(6 * side * side)) return 0;
    const gr::Vec3 to = gr::normalize(ahead);
    const float reach = std::max(window, 1.0f) * 3.14159265f / 180;
    Meter m;
    m.met.reserve(texels.size());
    for (int f = 0; f < 6; ++f)
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x) {
                const float s = (float(x) + 0.5f) / float(side) * 2 - 1, t = (float(y) + 0.5f) / float(side) * 2 - 1;
                const gr::Vec3 d = f == 0   ? gr::Vec3{1, -t, -s}
                                   : f == 1 ? gr::Vec3{-1, -t, s}
                                   : f == 2 ? gr::Vec3{s, 1, t}
                                   : f == 3 ? gr::Vec3{s, -1, -t}
                                   : f == 4 ? gr::Vec3{s, -t, 1}
                                            : gr::Vec3{-s, -t, -1};
                const float far2 = gr::dot(d, d), away = std::acos(std::clamp(gr::dot(d, to) / std::sqrt(far2), -1.0f, 1.0f)) / reach;
                const double w = std::exp(-double(away) * away) / (double(far2) * std::sqrt(far2)); // (times the texel's solid angle)
                const gr::Vec3& c = texels[size_t((f * side + y) * side + x)];
                const float light = 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z;
                // (The very dark and what is past white held: a black tunnel mouth or the sun alone does not decide.)
                m.add(std::log2(std::clamp(light, black, 1.0f)), w);
            }
    return m.mean(shade);
}

float metered_eye(const std::vector<gr::Vec3>& texels, int side, const gr::Mat4& world_from_clip, const gr::Vec3& eye, const gr::Vec3& ahead,
                  float window, float black, float* shade) {
    if (shade) *shade = 0;
    if (side <= 0 || texels.size() < size_t(side * side)) return 0;
    const gr::Vec3 to = gr::normalize(ahead);
    const float reach = std::max(window, 1.0f) * 3.14159265f / 180;
    Meter m;
    m.met.reserve(texels.size());
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x) {
            const float cx = (float(x) + 0.5f) / float(side) * 2 - 1, cy = 1 - (float(y) + 0.5f) / float(side) * 2;
            const auto row = [&](int r) { return world_from_clip.at(r, 0) * cx + world_from_clip.at(r, 1) * cy + world_from_clip.at(r, 2) * 0.5f + world_from_clip.at(r, 3); };
            const float w = row(3);
            const gr::Vec3 d = gr::normalize(gr::Vec3{row(0) / w, row(1) / w, row(2) / w} - eye);
            const float along = std::clamp(gr::dot(d, to), -1.0f, 1.0f), away = std::acos(along) / reach;
            const double weight = std::exp(-double(away) * away) * std::pow(std::max(along, 0.0f), 3.0f); // (times the texel's solid angle)
            const gr::Vec3& c = texels[size_t(y * side + x)];
            m.add(std::log2(std::clamp(0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z, black, 1.0f)), weight);
        }
    return m.mean(shade);
}

ExposureTuning ExposureTuning::toned(bool filmic) const {
    ExposureTuning t = *this;
    if (t.curve == Curve::Set) t.curve = filmic ? Curve::Aces : Curve::White;
    if (t.night.curve == Curve::Set) t.night.curve = filmic ? Curve::AcesNight : Curve::White;
    return t;
}

float ExposureTuning::shader_curve(Curve curve, float punch, float far) {
    if (int(curve) < 0 || far <= 0) return 0;
    if (curve == Curve::AcesNight) return -1 - far;
    const int steps = curve == Curve::Agx ? int(std::lround(std::clamp(punch, 0.0f, 2.0f) * 5)) : 0;
    return far + 2 * float(int(curve) + steps);
}

float ExposureTuning::shader_curve_at(float at_night, bool by_day) const {
    const Curve dark = night.curve;
    if (int(dark) < 0) return by_day ? shader_curve(curve, punch, 1 - at_night) : 0.0f;
    if (!by_day) return shader_curve(dark, punch, at_night);
    if (dark == curve) return shader_curve(curve, punch, 1);
    if (curve == Curve::Aces && dark == Curve::AcesNight) return at_night > 0 ? -3 - at_night : shader_curve(curve, punch, 1);
    return at_night < 0.5f ? shader_curve(curve, punch, 1 - 2 * at_night) : shader_curve(dark, punch, 2 * at_night - 1);
}

int ExposureTuning::curves_at(float at_night, bool by_day) const {
    const auto bits = [](Curve c) { return int(c) < 0 ? 0 : c == Curve::AcesNight ? 32 | 4 : 1 << int(c); };
    return at_night > 0 || !by_day ? bits(curve) | bits(night.curve) : bits(curve);
}

float ExposureTuning::toe_let_up(float stops, float shade_stops) const {
    const float further = std::clamp(1 + kFurtherBy * (kShaded - stops), 1.0f, kFurther);
    return std::clamp(shade, 0.0f, 1.0f) * std::clamp(shade_stops / kShaded, 0.0f, 1.0f) * further;
}

gr::Vec3 unexposed(const gr::Vec3& shown, float gain, float curve, float toe) {
    if (gain <= 0) return shown;
    const bool toeless = curve < 0;
    const int which = toeless ? 2 : curve > 5.5f ? 3 : curve > 3.5f ? 2 : curve > 1.5f ? 1 : 0;
    const float steps = which == 3 ? std::floor((curve - 6) / 2) : 0, punch = 0.2f * steps;
    const float whole = curve - 2 * (float(which) + steps); // how far it is bent
    // expose.glsl's curve of one grey (ACES's and AgX's matrices leave a grey as it is).
    const auto bent = [&](float x) {
        float y = x, far = whole;
        if (toeless) {
            const float t = std::clamp((x - 0.18f) / 0.18f, 0.0f, 1.0f), high = t * t * (3 - 2 * t);
            far = curve < -2.5f ? std::lerp(1.0f, high, -3 - curve) : high * (-1 - curve);
        }
        if (which == 3) {
            const float v = std::exp2(-0.29864f + punch * (0.94146f - 0.124875f * punch)) * x;
            const float l = std::clamp((std::log2(std::max(v, 1e-10f)) + 12.47393f) / 16.5f, 0.0f, 1.0f);
            const float film = (((((15.5f * l - 40.14f) * l + 31.96f) * l - 6.868f) * l + 0.4298f) * l + 0.1191f) * l - 0.00232f;
            y = std::pow(std::clamp(film, 1e-6f, 1.0f), 2.2f * (1 + 0.35f * punch));
        } else if (which == 2) {
            const float v = 1.465f * x;
            y = std::clamp((v * (v + 0.0245786f + 0.1248f * toe) - 0.000090537f) / (v * (0.983729f * v + 0.4329510f) + 0.238081f + 0.1824f * toe), 0.0f, 1.0f);
        } else if (x > 0.6f) {
            const float w = which == 1 ? (std::max(gain, 1.0f) - 0.6f) * 2.5f : 8.5f, t = (x - 0.6f) * 2.5f;
            y = 0.6f + 0.4f * std::min(t * (1 + t / (w * w)) / (1 + t), 1.0f);
        }
        return x + (y - x) * far;
    };
    // By the brightest channel, as the curve goes by it for the most part; ACES and AgX by the light.
    const float at = which >= 2 ? 0.2126f * shown.x + 0.7152f * shown.y + 0.0722f * shown.z : std::max({shown.x, shown.y, shown.z});
    if (at <= 0) return {0, 0, 0};
    float lo = 0, hi = 16;
    for (int k = 0; k < 24; ++k) {
        const float mid = (lo + hi) / 2;
        (bent(mid) < std::min(at, 0.999f) ? lo : hi) = mid;
    }
    return shown * (hi / at / gain);
}

void Exposure::step(double seconds, const ExposureTuning& tuning, float by_day, float by_night) {
    if (!met_) return;
    const ExposureTuning::Night& n = tuning.night;
    const float to = by_day * std::clamp((tuning.target - light_) * tuning.strength, -tuning.darkest, tuning.lightest) +
                     by_night * std::clamp((n.target - light_) * n.strength, -n.darkest, n.lightest);
    const float shade_to = std::clamp((tuning.target - shade_) * tuning.strength, -tuning.darkest, tuning.lightest);
    if (!begun_) {
        stops_ = to, shade_stops_ = shade_to, begun_ = true;
        return;
    }
    // (As an eye: quicker to the light than to the dark.)
    const double time = std::max(double(by_night > by_day ? n.seconds : tuning.seconds), 0.01) * (to < stops_ ? 0.5 : 1.0);
    const float share = float(1 - std::exp(-std::max(seconds, 0.0) / time));
    stops_ += (to - stops_) * share, shade_stops_ += (shade_to - shade_stops_) * share;
}

} // namespace openac::light
