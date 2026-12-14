#include "openac/light/clouds.h"

#include <algorithm>

namespace openac::light {

render::CloudWeather cloud_weather(const ac::Weather& weather) {
    render::CloudWeather w;
    const ac::Weather::Clouds& c = weather.clouds;
    if (c.number <= 0 || c.cover <= 0) return w; // (coverage 0)
    const float sun = std::clamp(weather.sun.high[3] / 20.0f, 0.0f, 1.0f);   // 1: 3_clear's full sun, 0: none
    const float dim = std::clamp((11 - weather.ambient.high[3]) / 3.0f, 0.0f, 1.0f); // 7_heavy_clouds' 8: 1
    w.coverage = sun > 0 ? 0.95f - 0.6f * sun : 0.9f + 0.1f * dim;
    w.type = sun > 0 ? 0.3f + 0.6f * sun : 0.15f;
    w.density = 1 + dim;
    w.thickness = sun > 0 ? 1800 : 1200;
    w.base = sun > 0 ? 1500 : 900 - 200 * dim;
    w.wind = std::clamp(c.speed * 2500, 0.0f, 30.0f);
    return w;
}

void CloudOverrides::apply(render::CloudWeather& w) const {
    if (coverage) w.coverage = std::clamp(*coverage, 0.0f, 1.0f);
    if (type) w.type = std::clamp(*type, 0.0f, 1.0f);
    if (density) w.density = std::max(*density, 0.0f);
    if (base) w.base = std::max(*base, 50.0f);
    if (thickness) w.thickness = std::max(*thickness, 50.0f);
    if (wind) w.wind = std::max(*wind, 0.0f);
    if (wind_heading) w.wind_heading = *wind_heading;
    if (rain) w.rain = std::max(*rain, 0.0f);
}

float rain_cover(float rain) {
    if (rain <= 0) return 0;
    const float t = std::clamp((rain - 0.1f) / 0.4f, 0.0f, 1.0f);
    return 0.85f + 0.15f * t * t * (3 - 2 * t);
}

void raining_clouds(render::CloudWeather& w, float rain) {
    w.rain = std::max(rain, 0.0f);
    if (rain <= 0) return;
    const float heavy = std::clamp(rain / 0.5f, 0.0f, 1.0f);
    // (a sheet from 0.85 of the sky, as rain_cover's drizzle; heaps up to half of it)
    const float t = std::clamp((w.coverage - 0.5f) / 0.35f, 0.0f, 1.0f), sheet = t * t * (3 - 2 * t);
    w.type += (std::min(w.type, 0.3f + 0.1f * heavy) - w.type) * sheet;
    w.density = std::max(w.density, 1.5f + heavy);
    w.base += (std::min(w.base, 900 - 300 * heavy) - w.base) * sheet;
    w.thickness = std::max(w.thickness, 1500.0f);
}

} // namespace openac::light
