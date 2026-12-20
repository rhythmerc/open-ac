#include "openac/light/exposure.h"

#include <algorithm>
#include <cmath>

namespace openac::light {

namespace gr = gt3r::render;

float metered(const std::vector<gr::Vec3>& texels, int side, const gr::Vec3& ahead, float window) {
    if (side <= 0 || texels.size() < size_t(6 * side * side)) return 0;
    const gr::Vec3 to = gr::normalize(ahead);
    const float reach = std::max(window, 1.0f) * 3.14159265f / 180;
    double sum = 0, weights = 0;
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
                sum += w * std::log2(std::clamp(light, 0.0005f, 1.0f)), weights += w;
            }
    return weights > 0 ? float(sum / weights) : 0;
}

void Exposure::step(double seconds, const ExposureTuning& tuning) {
    if (!met_) return;
    const float to = std::clamp((tuning.target - light_) * tuning.strength, -tuning.darkest, tuning.lightest);
    if (!begun_) {
        stops_ = to, begun_ = true;
        return;
    }
    // (As an eye: quicker to the light than to the dark.)
    const double time = std::max(double(tuning.seconds), 0.01) * (to < stops_ ? 0.5 : 1.0);
    stops_ += (to - stops_) * float(1 - std::exp(-std::max(seconds, 0.0) / time));
}

} // namespace openac::light
