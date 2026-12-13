#include "openac/formats/ac/weather.h"

#include "openac/formats/ac/ac_text.h"

#include "base/file.h"

#include <algorithm>
#include <cmath>
#include <random>

namespace openac::ac {

namespace {

std::optional<std::string> read_file(const std::string& path) {
    const auto b = gt3r::read_host_file(path);
    if (!b) return std::nullopt;
    return std::string(b->begin(), b->end());
}

// "r,g,b,strength" (some files end a value with spaces or a tab).
std::optional<std::array<float, 4>> four(const AcIni& ini, std::string_view section, std::string_view key) {
    const auto v = ini.get(section, key);
    if (!v) return std::nullopt;
    std::array<float, 4> out{};
    size_t at = 0;
    for (float& x : out) {
        const size_t end = v->find(',', at);
        const auto n = leading_number(std::string_view(*v).substr(at, end == std::string::npos ? std::string::npos : end - at));
        if (!n) return std::nullopt;
        x = *n;
        if (end == std::string::npos && &x != &out[3]) return std::nullopt;
        at = end + 1;
    }
    return out;
}

} // namespace

std::optional<Weather> parse_weather(std::string_view color_curves_ini, std::string_view weather_ini) {
    const AcIni cc = AcIni::parse(color_curves_ini), wi = AcIni::parse(weather_ini);
    Weather w;
    bool any = false;
    auto curve = [&](const char* section, Weather::Curve& c) {
        const auto low = four(cc, section, "LOW"), high = four(cc, section, "HIGH");
        if (low) c.low = *low, any = true;
        if (high) c.high = *high, any = true;
        if (low && !high) c.high = *low;
        if (high && !low) c.low = *high;
    };
    curve("HORIZON", w.horizon);
    curve("SKY", w.sky);
    curve("SUN", w.sun);
    curve("AMBIENT", w.ambient);
    if (!any) return std::nullopt;
    w.angle_gamma = std::max(cc.number("HEADER", "ANGLE_GAMMA", 1.0f), 0.1f);
    w.hdr_off_mult = cc.number("HEADER", "HDR_OFF_MULT", 1.0f);
    if (const auto fog = wi.vec3("FOG", "COLOR")) w.fog_color = *fog;
    w.fog_blend = std::clamp(wi.number("FOG", "BLEND", 0.0f), 0.0f, 1.0f);
    w.fog_distance = std::max(wi.number("FOG", "DISTANCE", 0.0f), 0.0f);
    Weather::Clouds& c = w.clouds;
    c.cover = std::clamp(wi.number("CLOUDS", "COVER", 0.0f), 0.0f, 1.0f);
    c.cutoff = std::clamp(wi.number("CLOUDS", "CUTOFF", 0.0f), 0.0f, 1.0f);
    c.color = std::max(wi.number("CLOUDS", "COLOR", 0.0f), 0.0f);
    c.width = std::max(wi.number("CLOUDS", "WIDTH", 0.0f), 0.0f);
    c.height = std::max(wi.number("CLOUDS", "HEIGHT", 0.0f), 0.0f);
    c.radius = wi.number("CLOUDS", "RADIUS", 1.0f);
    if (!(c.radius > 0)) c.radius = 1;
    c.number = int(std::clamp(wi.number("CLOUDS", "NUMBER", 0.0f), 0.0f, 1000.0f));
    c.speed = std::max(wi.number("CLOUDS", "BASE_SPEED_MULT", 0.0f), 0.0f);
    return w;
}

std::optional<Weather> read_weather(const std::string& folder) {
    const auto cc = read_file(folder + "/colorCurves.ini");
    if (!cc) return std::nullopt;
    return parse_weather(*cc, read_file(folder + "/weather.ini").value_or(""));
}

WeatherLight weather_light(const Weather& w, float elevation) {
    constexpr float kDeg = 3.14159265f / 180.0f;
    // Our reading (matched to AC's picture): the share of the way from low to high is 1 - (1 - the sun's height's
    // sine)^ANGLE_GAMMA, so a higher gamma keeps the low colours close to the horizon.
    const float t = 1.0f - std::pow(1.0f - std::clamp(std::sin(elevation * kDeg), 0.0f, 1.0f), w.angle_gamma);
    auto at = [&](const Weather::Curve& c) {
        std::array<float, 3> out{};
        const float s = (c.low[3] + (c.high[3] - c.low[3]) * t) * w.hdr_off_mult / 255.0f;
        for (size_t i = 0; i < 3; ++i) out[i] = (c.low[i] + (c.high[i] - c.low[i]) * t) * s;
        return out;
    };
    WeatherLight l;
    l.horizon = at(w.horizon), l.sky = at(w.sky), l.sun = at(w.sun), l.ambient = at(w.ambient);
    for (size_t i = 0; i < 3; ++i) l.fog[i] = w.fog_color[i] * w.hdr_off_mult;
    l.fog_blend = w.fog_blend, l.fog_distance = w.fog_distance;
    l.sky_fog = w.fog_distance > 0 ? std::min(1.0f, 900.0f / w.fog_distance) : 0.0f;
    return l;
}

std::vector<CloudPlace> cloud_places(const Weather::Clouds& clouds, int pictures, unsigned seed) {
    std::vector<CloudPlace> out;
    if (pictures <= 0 || clouds.width <= 0 || clouds.height <= 0) return out;
    // From the generator's own numbers (its sequence is the same everywhere; the standard library's distributions and
    // shuffle are not), so every build draws the same sky.
    std::mt19937 random(seed);
    auto unit = [&random] { return float(double(random()) / 4294967296.0); }; // 0 <= u < 1
    const float lowest = std::sin(12.0f * 3.14159265f / 180.0f);
    for (int i = 0; i < clouds.number; ++i) {
        const float around = (float(i) + unit()) / float(clouds.number) * 6.2831853f;
        const float up = lowest + (1.0f - lowest) * unit();
        const float level = std::sqrt(std::max(1.0f - up * up, 0.0f));
        CloudPlace p;
        p.centre = {level * std::cos(around), up, level * std::sin(around)};
        p.width = clouds.width / clouds.radius, p.height = clouds.height / clouds.radius;
        p.picture = std::min(int(unit() * float(pictures)), pictures - 1);
        out.push_back(p);
    }
    for (size_t i = out.size(); i > 1; --i) std::swap(out[i - 1], out[size_t(random() % i)]);
    return out;
}

} // namespace openac::ac
