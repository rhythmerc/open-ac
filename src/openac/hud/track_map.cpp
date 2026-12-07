#include "openac/hud/track_map.h"

#include "openac/formats/ac/track.h"

#include <algorithm>
#include <cmath>

namespace openac::hud {

std::array<float, 2> TrackMap::at(double fraction, size_t* before) const {
    if (points.empty()) return {};
    const size_t n = points.size();
    double f = std::fmod(fraction, 1.0);
    if (f < 0) f += 1;
    const double k = f * double(n); // points are evenly spaced round the lap
    const size_t i = std::min(size_t(k), n - 1);
    const float t = float(k - double(i));
    const auto& a = points[i];
    const auto& b = points[(i + 1) % n];
    if (before) *before = i;
    return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t};
}

std::shared_ptr<const TrackMap> make_track_map(const ac::AiLine& line, double start_along, const Gate& start, double spacing) {
    const double length = line.length();
    if (line.points.size() < 3 || !(length > 0)) return nullptr;
    if (!(spacing > 0)) spacing = std::max(2.0, length / 600);
    const size_t n = std::max<size_t>(3, size_t(std::lround(length / spacing)));
    auto map = std::make_shared<TrackMap>();
    map->length = float(length);
    map->points.reserve(n);
    for (size_t k = 0; k < n; ++k) {
        const auto p = line.at(float(start_along + length * double(k) / double(n)));
        map->points.push_back({p[0], p[2]});
    }
    map->start_left = {float(start.left[0]), float(start.left[1])};
    map->start_right = {float(start.right[0]), float(start.right[1])};
    return map;
}

} // namespace openac::hud
