#include "args_file.h"
#include "openac/launcher/session.h"

#include "drive.h"
#include "headset.h"

#include "openac/base/user_data.h"

#include "base/file.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace openac::app {

namespace {

using Lines = std::vector<std::string>;

// `lines` without the arguments of these names: `valued` each with its value after it, `flags` alone.
Lines without(const Lines& lines, const Lines& valued, const Lines& flags) {
    auto in = [](const Lines& names, const std::string& l) { return std::find(names.begin(), names.end(), l) != names.end(); };
    Lines out;
    for (size_t i = 0; i < lines.size(); ++i) {
        // And its value, if it has one: a valued name followed by another flag has none (--traffic alone: as many as its
        // density wants), and the flag stays.
        if (in(valued, lines[i])) i += i + 1 < lines.size() && !lines[i + 1].starts_with("--");
        else if (!in(flags, lines[i])) out.push_back(lines[i]);
    }
    return out;
}

// The look's lines: its preset (Vanilla too: Enhanced is the default), or each switch; then a rain set by hand (after
// the look: it turns rain on). kLookLines are their names.
const Lines kLookLines = {"--preset", "--lighting", "--csp-configs", "--headlamps", "--clouds", "--rain", "--wet", "--puddles", "--ripples", "--rain-drops",
                          "--spray", "--splashes", "--windscreen", "--side-glass", "--steady-reflections", "--car-lamp-glints", "--cabin-bounce", "--moonlit-sky", "--sun-glare", "--sun-haze", "--sky-shade", "--simulated-sky", "--cloud-shade", "--exposure", "--hard-sun", "--night-exposure", "--tonemapping", "--car-wet"};
void add_look(Lines& out, const light::Look& look, const std::optional<light::RainState>& forced) {
    auto add = [&](const char* key, const std::string& value) { out.push_back(key), out.push_back(value); };
    if (const std::string name = look.name(); name != "custom") {
        add("--preset", name);
        if (look.headlamps == light::Look::Headlamps::High) add("--headlamps", "high"); // (the preset's are on)
    } else {
        add("--lighting", look.linear ? "linear" : "display");
        add("--csp-configs", look.csp_configs ? "on" : "off");
        add("--headlamps", light::Look::name_of(look.headlamps));
        add("--clouds", light::Look::name_of(look.clouds));
        add("--rain", look.rain ? "on" : "off");
        add("--wet", look.wet ? "on" : "off");
        add("--puddles", look.puddles ? "on" : "off");
        add("--ripples", look.ripples ? "on" : "off");
        add("--rain-drops", look.rain_drops ? "on" : "off");
        add("--spray", look.spray ? "on" : "off");
        add("--splashes", look.splashes ? "on" : "off");
        add("--windscreen", look.windscreen ? "on" : "off");
        add("--side-glass", look.side_glass ? "on" : "off");
        add("--steady-reflections", look.steady_reflections ? "on" : "off");
        add("--car-lamp-glints", look.car_glints ? "on" : "off");
        add("--cabin-bounce", look.cabin_bounce ? "on" : "off");
        add("--moonlit-sky", look.moonlit_sky ? "on" : "off");
        add("--sun-glare", look.sun_glare ? "on" : "off");
        add("--sun-haze", look.sun_haze ? "on" : "off");
        add("--sky-shade", look.sky_shade ? "on" : "off");
        add("--simulated-sky", look.simulated_sky ? "on" : "off");
        add("--cloud-shade", look.cloud_shade ? "on" : "off");
        add("--exposure", look.exposure ? "on" : "off");
        add("--hard-sun", look.hard_sun ? "on" : "off");
        add("--night-exposure", look.night_exposure ? "on" : "off");
        add("--car-wet", look.car_wet ? "on" : "off");
    }
    if (!look.filmic) add("--tonemapping", "neutral");
    if (forced) {
        char rain[64];
        std::snprintf(rain, sizeof rain, "%g,%g,%g", double(forced->intensity), double(forced->wetness), double(forced->water));
        add("--rain", rain);
    }
}

} // namespace

std::vector<std::string> read_lines(const std::string& path) {
    Lines lines;
    const auto text = gt3r::read_host_file(path);
    if (!text) return lines;
    std::string line;
    for (const gt3r::u8 c : *text) {
        if (c != '\n' && c != '\r') {
            line += char(c);
            continue;
        }
        if (!line.empty()) lines.push_back(line);
        line.clear();
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
}

std::vector<std::string> upgraded(std::vector<std::string> lines) {
    const auto at = [&](const char* key) { return std::find(lines.begin(), lines.end(), key); };
    const auto lighting = at("--lighting");
    // (A look saved a switch a line has them all: the cars' lamps too, which a hand-written --lighting alone does not.)
    if (at("--preset") != lines.end() || lighting == lines.end() || lighting + 1 == lines.end() || at("--car-lamp-glints") == lines.end()) return lines;
    const std::string as = *(lighting + 1) == "linear" ? "on" : "off";
    const auto bounce = at("--cabin-bounce");
    if (at("--moonlit-sky") == lines.end() && bounce != lines.end() && bounce + 1 != lines.end()) *(bounce + 1) = as;
    for (const char* key : {"--cabin-bounce", "--moonlit-sky", "--sun-glare", "--sun-haze", "--sky-shade", "--simulated-sky", "--cloud-shade", "--exposure"})
        if (at(key) == lines.end()) lines.push_back(key), lines.push_back(as);
    return lines;
}

std::string args_file() { return user_data_folder() + "/args.txt"; }

std::string opponent_arg(const OtherCar& c) { return c.skin.empty() ? c.car : c.car + "/skins/" + c.skin; }

OtherCar opponent_of(const std::string& arg) {
    std::string path = arg;
    while (path.size() > 1 && path.back() == '/') path.pop_back();
    const size_t at = path.rfind("/skins/");
    if (at == std::string::npos) return {path, ""};
    return {path.substr(0, at), path.substr(at + 7)};
}

std::vector<std::string> with_drive(const std::vector<std::string>& lines, const DriveOptions& d, bool place) {
    Lines valued = {"--track", "--layout", "--car", "--skin", "--game", "--weather", "--time", "--sun-angle", "--lighting", "--preset", "--csp-configs", "--headlamps",
                    "--clouds", "--rain", "--wet", "--puddles", "--ripples", "--rain-drops", "--spray", "--splashes", "--windscreen", "--side-glass", "--steady-reflections", "--car-lamp-glints", "--cabin-bounce", "--moonlit-sky", "--sun-glare", "--sun-haze", "--sky-shade", "--simulated-sky", "--cloud-shade", "--exposure", "--hard-sun", "--night-exposure", "--tonemapping", "--car-wet", "--wet-grip", "--rain-sound", "--rain-sound-spatial", "--drawn-shelter", "--wipers", "--wiper-sound",
                    "--weather-look", "--cloud-cover", "--fog-km", "--wind", "--storm", "--time-speed", "--race", "--opponent", "--traffic", "--traffic-lanes", "--traffic-cars", "--traffic-density", "--transmission", "--abs", "--tc", "--tc-level", "--stability", "--stick-assist"};
    const Lines flags = {"--free-roam"};
    if (place) valued.insert(valued.end(), {"--place", "--glide", "--follow"});
    Lines out = without(lines, valued, flags);
    auto add = [&](const char* key, const std::string& value) {
        if (!value.empty()) out.push_back(key), out.push_back(value);
    };
    add("--track", d.track), add("--layout", d.layout), add("--car", d.car), add("--skin", d.skin), add("--game", d.game), add("--weather", d.weather);
    if (place) add("--place", d.place);
    const int minutes = int(std::lround(double(d.hours) * 60)) % (24 * 60);
    char time[16];
    std::snprintf(time, sizeof time, "%d:%02d", minutes / 60, minutes % 60);
    add("--time", time);
    if (d.manual) add("--transmission", "manual");
    if (d.aids.abs != sim::Aid::Factory) add("--abs", sim::aid_name(d.aids.abs));
    if (d.aids.traction_control != sim::Aid::Factory) add("--tc", sim::aid_name(d.aids.traction_control));
    if (d.aids.tc_level) add("--tc-level", std::to_string(d.aids.tc_level));
    if (d.aids.stability) add("--stability", std::to_string(d.aids.stability));
    if (d.stick_assist != 50) add("--stick-assist", std::to_string(d.stick_assist));
    add_look(out, d.look, d.rain.forced);
    // The weather: made (after the look and the rain: it sets the look's clouds, and a forced rain covers the sky), or
    // by name under the game's cloud pictures; the fog over it.
    const auto number = [](float v) {
        char text[32];
        std::snprintf(text, sizeof text, "%g", double(v));
        return std::string(text);
    };
    if (d.made && d.look.clouds == light::Look::Clouds::Procedural) add("--weather-look", "enhanced"), add("--cloud-cover", number(d.made->cover));
    else {
        if (d.look.clouds == light::Look::Clouds::Game) add("--weather-look", "vanilla");
        if (d.clouds.weather.coverage) add("--cloud-cover", number(*d.clouds.weather.coverage));
    }
    if (d.fog_km) add("--fog-km", number(*d.fog_km));
    if (d.storm) add("--storm", number(*d.storm));
    if (d.wind) add("--wind", d.wind_heading ? number(*d.wind) + "," + number(*d.wind_heading) : number(*d.wind));
    if (d.time_speed > 0) add("--time-speed", number(d.time_speed));
    if (!d.rain.grip) add("--wet-grip", "off");
    if (!d.rain.sound) add("--rain-sound", "off");
    if (!d.rain.sound_spatial) add("--rain-sound-spatial", "off");
    if (!d.rain.drawn_shelter) add("--drawn-shelter", "off");
    if (!d.rain.wiper_sound) add("--wiper-sound", "off");
    if (d.rain.wipers != light::RainOptions::Wipers::Auto) add("--wipers", light::name_of(d.rain.wipers));
    if (d.race_laps > 0) add("--race", std::to_string(d.race_laps));
    if (d.free_roam) out.push_back("--free-roam");
    for (const OtherCar& c : d.opponents) add("--opponent", opponent_arg(c));
    if (d.traffic.cars > 0) {
        out.push_back("--traffic");
        if (d.traffic.cars != TrafficOptions::kAll) out.push_back(std::to_string(d.traffic.cars));
        add("--traffic-lanes", d.traffic.lanes);
        std::string kinds;
        for (const std::string& k : d.traffic.kinds) kinds += (kinds.empty() ? "" : ",") + k;
        add("--traffic-cars", kinds);
        if (d.traffic.density != "normal") add("--traffic-density", d.traffic.density);
    }
    return out;
}

void read_look(const std::vector<std::string>& lines, DriveOptions& d) {
    const auto value_of = [&](const char* key) {
        std::string v;
        for (size_t i = 0; i + 1 < lines.size(); ++i)
            if (lines[i] == key) v = lines[i + 1];
        return v;
    };
    if (const auto l = light::Look::preset(value_of("--preset"))) d.look = *l;
    if (const std::string l = value_of("--lighting"); !l.empty()) d.look.linear = l == "linear";
    if (const std::string c = value_of("--csp-configs"); !c.empty()) d.look.csp_configs = c == "on";
    if (const auto h = light::Look::headlamps_named(value_of("--headlamps"))) d.look.headlamps = *h;
    if (const auto c = light::Look::clouds_named(value_of("--clouds"))) d.look.clouds = *c;
    // --rain: on, off, or a state (the last given wins, as on the command line).
    for (size_t i = 0; i + 1 < lines.size(); ++i) {
        if (lines[i] != "--rain") continue;
        const std::string& v = lines[i + 1];
        if (v == "on" || v == "off") d.look.rain = v == "on", d.rain.forced.reset();
        else if (const auto r = light::rain_named(v.c_str())) d.look.rain = true, d.rain.forced = r;
    }
    if (const std::string c = value_of("--wet"); !c.empty()) d.look.wet = c == "on";
    if (const std::string c = value_of("--puddles"); !c.empty()) d.look.puddles = c == "on";
    if (const std::string c = value_of("--steady-reflections"); !c.empty()) d.look.steady_reflections = c == "on";
    if (const std::string c = value_of("--ripples"); !c.empty()) d.look.ripples = c == "on";
    if (const std::string c = value_of("--rain-drops"); !c.empty()) d.look.rain_drops = c == "on";
    if (const std::string c = value_of("--spray"); !c.empty()) d.look.spray = c == "on";
    if (const std::string c = value_of("--splashes"); !c.empty()) d.look.splashes = c == "on";
    if (const std::string c = value_of("--windscreen"); !c.empty()) d.look.windscreen = c == "on";
    if (const std::string c = value_of("--side-glass"); !c.empty()) d.look.side_glass = c == "on";
    if (const std::string c = value_of("--cabin-bounce"); !c.empty()) d.look.cabin_bounce = c == "on";
    if (const std::string m = value_of("--moonlit-sky"); !m.empty()) d.look.moonlit_sky = m == "on";
    if (const std::string c = value_of("--sun-glare"); !c.empty()) d.look.sun_glare = c == "on";
    if (const std::string c = value_of("--sun-haze"); !c.empty()) d.look.sun_haze = c == "on";
    if (const std::string c = value_of("--sky-shade"); !c.empty()) d.look.sky_shade = c == "on";
    if (const std::string c = value_of("--simulated-sky"); !c.empty()) d.look.simulated_sky = c == "on";
    if (const std::string c = value_of("--cloud-shade"); !c.empty()) d.look.cloud_shade = c == "on";
    if (const std::string c = value_of("--exposure"); !c.empty()) d.look.exposure = c == "on";
    if (const std::string c = value_of("--tonemapping"); !c.empty()) d.look.filmic = c != "neutral";
    if (const std::string c = value_of("--hard-sun"); !c.empty()) d.look.hard_sun = c == "on";
    if (const std::string c = value_of("--night-exposure"); !c.empty()) d.look.night_exposure = c == "on";
    if (const std::string c = value_of("--car-lamp-glints"); !c.empty()) d.look.car_glints = c == "on";
    if (const std::string c = value_of("--car-wet"); !c.empty()) d.look.car_wet = c == "on";
    if (const auto w = light::wipers_named(value_of("--wipers"))) d.rain.wipers = *w;
    if (const std::string c = value_of("--wet-grip"); !c.empty()) d.rain.grip = c == "on";
    if (const std::string c = value_of("--rain-sound"); !c.empty()) d.rain.sound = c == "on";
    if (const std::string c = value_of("--rain-sound-spatial"); !c.empty()) d.rain.sound_spatial = c == "on";
    if (const std::string c = value_of("--drawn-shelter"); !c.empty()) d.rain.drawn_shelter = c == "on";
    if (const std::string c = value_of("--wiper-sound"); !c.empty()) d.rain.wiper_sound = c == "on";
    if (const std::string c = value_of("--cloud-cover"); !c.empty()) d.clouds.weather.coverage = float(std::atof(c.c_str()));
    if (const std::string c = value_of("--fog-km"); !c.empty()) d.fog_km = float(std::atof(c.c_str()));
    if (const std::string c = value_of("--storm"); !c.empty()) d.storm = std::clamp(float(std::atof(c.c_str())), 0.0f, 1.0f);
    if (const std::string c = value_of("--wind"); !c.empty()) {
        float speed = 0, heading = 0;
        const int n = std::sscanf(c.c_str(), "%f,%f", &speed, &heading);
        if (n >= 1) d.wind = std::max(speed, 0.0f);
        if (n >= 2) d.wind_heading = heading;
    }
    if (const std::string c = value_of("--time-speed"); !c.empty()) d.time_speed = std::max(float(std::atof(c.c_str())), 0.0f);
    if (const auto w = light::weather_look_named(value_of("--weather-look"))) use_weather_look(*w, d.look, d.clouds, d.rain, d.made);
}

void use_weather_look(light::WeatherLook w, light::Look& look, light::CloudOptions& clouds, const light::RainOptions& rain,
                      std::optional<light::MadeWeather>& made) {
    if (w == light::WeatherLook::Vanilla) {
        look.clouds = light::Look::Clouds::Game, made.reset();
        return;
    }
    look.clouds = light::Look::Clouds::Procedural;
    const float cover = light::cover_with_rain(clouds.weather.coverage.value_or(light::MadeWeather{}.cover), rain.forced ? rain.forced->intensity : 0.0f);
    made = light::MadeWeather{cover};
    clouds.weather.coverage = cover;
}

void reset_pause_weather(DriveOptions& d) {
    const launcher::Session defaults;
    d.weather = defaults.weather;
    d.rain.forced.reset(); // the original default is dry
    d.fog_km = defaults.fog_km;
    d.wind = defaults.wind;
    d.storm = defaults.storm;
    d.clouds.weather.coverage = defaults.clouds;
    d.hours = float(defaults.time) / 60;
    d.time_speed = float(defaults.time_speed);
    // Preserve all independently selected lighting and rain-rendering options.
    use_weather_look(*light::weather_look_named(defaults.weather_look), d.look, d.clouds, d.rain, d.made);
}

std::vector<std::string> with_debug_drive(const Lines& lines, const DriveOptions& d) {
    // Persist only options the debug UI actually exposes. Omit native defaults so
    // the official parser remains the source of truth on a fresh install/reset.
    auto out = without(lines, {"--full-grid", "--custom-light-levels", "--splash-tuning", "--splash-reach"}, {});
    auto add = [&](const char* k, std::string v) { out.push_back(k); out.push_back(std::move(v)); };
    const DriveOptions defaults;
    auto n = [](float v) { char b[48]; std::snprintf(b, sizeof b, "%.9g", double(v)); return std::string(b); };
    if (d.other_cars.full_grid != defaults.other_cars.full_grid) add("--full-grid", n(d.other_cars.full_grid));
    if (d.rain.splash != defaults.rain.splash) add("--splash-tuning", render::splash_tuning_text(d.rain.splash));
    if (d.rain.splash_reach != defaults.rain.splash_reach) add("--splash-reach", n(d.rain.splash_reach));
    if (d.light_levels != defaults.light_levels) {
        const auto& l = d.light_levels; const auto& e = l.exposure; const auto& q = e.night;
        std::string v;
        for (float f : {l.ambient,l.ambient_exposed,l.moon,l.night_sky,l.stars,l.moon_glow,l.night_ambient,
                e.strength,e.target,e.darkest,e.lightest,e.window,e.seconds,float(e.by_head),float(e.by_eyes),
                float(e.curve),e.punch,e.hue,e.shade,q.strength,q.target,q.darkest,q.lightest,q.seconds,float(q.curve)}) {
            if (!v.empty()) v += ","; v += n(f);
        }
        add("--custom-light-levels", v);
    }
    return out;
}

std::vector<std::string> with_headset(const std::vector<std::string>& lines, const HeadsetOptions& h) {
    Lines out = without(
        lines,
        {"--refresh", "--eye-scale", "--wheel-degrees", "--warp-margin", "--warp-reach", "--warp-limit", "--taa-blend", "--taa-clamp", "--taa-bias", "--texture-bias",
         "--render-scale", "--sharpening", "--msaa", "--mirror-msaa", "--reflection-size", "--reflection-faces", "--grass", "--lock-warning",
         "--steer-push-hz", "--other-hand", "--lights-scale", "--fade-sky", "--record-races", "--least-resolution", "--dynamic-least", "--taa-sharpen",
         "--dynamic-hold", "--saved-dynamic-hold", "--taa-share-speed", "--taa-box-falloff", "--compositor-sharpen", "--anisotropy",
         "--draw-distance", "--moon-shadows", "--light-shadows", "--lights-per-tile", "--lights-low", "--low-forms",
         "--specialize", "--ground-enabled", "--lights-low-fine"},
        {"--space-warp", "--half-rate", "--warp-head-only", "--dynamic-resolution", "--dynamic-upscale", "--no-dynamic-upscale", "--no-hud", "--debug-hud", "--no-debug-hud", "--no-mirrors", "--mirror-perspective", "--mirror-stereo", "--warp-edges", "--warp-near-only",
         "--taa", "--taa-auto", "--taa-soft", "--taa-car", "--no-taa-car", "--taa-sharpen-fixed", "--no-mirror-taa", "--tutorial-always", "--tutorial-seen", "--shift-tutorial-seen",
         "--no-warp-edges", "--taa-clip", "--no-taa-clip", "--ground-show"});
    out = without(out, feel::haptic_value_keys(), feel::haptic_switch_keys());
    auto add = [&](const char* key, const std::string& value) {
        if (!value.empty()) out.push_back(key), out.push_back(value);
    };
    add("--refresh", std::to_string(h.refresh_hz));
    char scale[32];
    std::snprintf(scale, sizeof scale, "%g", double(h.eye_scale));
    add("--eye-scale", scale);
    add("--wheel-degrees", std::to_string(h.wheel_degrees));
    if (h.space_warp) out.push_back("--space-warp");
    if (h.half_rate) out.push_back("--half-rate");
    if (h.warp_head_only) out.push_back("--warp-head-only");
    if (h.dynamic_resolution) out.push_back("--dynamic-resolution");
    if (!h.dynamic_upscale) out.push_back("--no-dynamic-upscale");
    add("--least-resolution", std::to_string(h.dynamic_least));
    if (!h.hud) out.push_back("--no-hud");
    out.push_back(h.debug_hud ? "--debug-hud" : "--no-debug-hud");
    if (!h.mirrors) out.push_back("--no-mirrors");
    if (h.mirror_perspective) out.push_back("--mirror-perspective");
    if (h.mirror_stereo) out.push_back("--mirror-stereo");
    out.push_back(h.space_warp_edges ? "--warp-edges" : "--no-warp-edges");
    if (h.space_warp_near_only) out.push_back("--warp-near-only");
    add("--warp-margin", std::to_string(h.space_warp_margin));
    char reach[32];
    std::snprintf(reach, sizeof reach, "%g", double(h.space_warp_reach));
    add("--warp-reach", reach);
    std::snprintf(reach, sizeof reach, "%g", double(h.space_warp_limit));
    add("--warp-limit", reach);
    if (h.taa) out.push_back("--taa");
    if (h.taa && h.taa_auto) out.push_back("--taa-auto");
    if (!h.taa_sharp) out.push_back("--taa-soft");
    std::snprintf(reach, sizeof reach, "%g", double(h.taa_blend));
    add("--taa-blend", reach);
    std::snprintf(reach, sizeof reach, "%g", double(h.taa_clamp));
    add("--taa-clamp", reach);
    std::snprintf(reach, sizeof reach, "%g", double(h.texture_bias));
    add("--texture-bias", reach);
    std::snprintf(reach, sizeof reach, "%g", double(h.render_scale));
    add("--render-scale", reach);
    if (h.lights_scale != 1) { // (written only when chosen: the panel's "Lights' detail")
        std::snprintf(reach, sizeof reach, "%g", double(h.lights_scale));
        add("--lights-scale", reach);
    }
    if (!h.fade_sky) add("--fade-sky", "off"); // (as chosen on the debug panel)
    add("--record-races", h.record_races ? "on" : "off");
    std::snprintf(reach, sizeof reach, "%g", double(h.taa_sharpen));
    add("--taa-sharpen", reach);
    if (!h.taa_sharpen_by_size) out.push_back("--taa-sharpen-fixed");
    if (h.taa_car) out.push_back("--taa-car");
    if (!h.taa_mirrors) out.push_back("--no-mirror-taa");
    add("--msaa", std::to_string(h.msaa));
    add("--mirror-msaa", std::to_string(h.mirror_msaa));
    add("--reflection-size", std::to_string(h.reflection_size));
    add("--reflection-faces", std::to_string(h.reflection_faces));
    add("--grass", h.grass ? "on" : "off");
    char lock[32];
    std::snprintf(lock, sizeof lock, "%g", double(h.steer_push_hz));
    add("--steer-push-hz", lock);
    std::snprintf(lock, sizeof lock, "%g", double(h.other_hand));
    add("--other-hand", lock);
    for (const std::string& l : feel::haptic_args(h.haptics)) out.push_back(l);
    auto n = [](float v) { char b[48]; std::snprintf(b, sizeof b, "%.9g", double(v)); return std::string(b); };
    // Hold is independent of whether dynamic resolution is currently enabled.
    if (h.dynamic_hold) add("--saved-dynamic-hold", std::to_string(h.dynamic_hold));
    add("--taa-share-speed", n(h.taa_share_speed)); add("--taa-box-falloff", n(h.taa_box_falloff));
    if (!h.taa_clip) out.push_back("--no-taa-clip");
    add("--compositor-sharpen", std::to_string(h.compositor_sharpen)); add("--anisotropy", std::to_string(h.anisotropy));
    add("--draw-distance", h.draw_nearest ? "nearest" : "ac");
    add("--moon-shadows", h.moon_shadows ? "on" : "off"); add("--light-shadows", h.light_shadows ? "on" : "off");
    add("--lights-per-tile", std::to_string(h.lights_per_tile)); add("--lights-low", h.lights_low ? "on" : "off");
    add("--low-forms", h.low_forms ? "lean" : "whole"); add("--specialize", h.specialized ? "on" : "off");
    add("--ground-enabled", h.ground_lights ? "on" : "off");
    add("--lights-low-fine", std::to_string(h.lights_low_fine[0]) + "x" + std::to_string(h.lights_low_fine[1]));
    if (h.ground_show) out.push_back("--ground-show");
    if (h.tutorial_always) out.push_back("--tutorial-always");
    if (h.tutorial_seen) out.push_back("--tutorial-seen");
    if (h.shift_tutorial_seen) out.push_back("--shift-tutorial-seen");
    return out;
}

namespace {

// The lines of the pause screen's settings (headset_settings.cpp player_settings, use_settings) read as the command
// line reads them, over HeadsetOptions' own.
HeadsetOptions setting_options(const Lines& lines) {
    HeadsetOptions h;
    h.reflection_size = quest_defaults().reflection_size;
    const auto number = [](const std::string& v, float lo, float hi) { return std::clamp(float(std::atof(v.c_str())), lo, hi); };
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string& a = lines[i];
        const bool valued = i + 1 < lines.size();
        const std::string v = valued ? lines[i + 1] : "";
        if (a == "--no-hud") h.hud = false;
        else if (read_debug_hud_arg(a, h.debug_hud)) {}
        else if (a == "--no-mirrors") h.mirrors = false;
        else if (a == "--mirror-perspective") h.mirror_perspective = true;
        else if (a == "--mirror-stereo") h.mirror_stereo = true;
        else if (a == "--taa") h.taa = true;
        else if (a == "--taa-sharpen-fixed") h.taa_sharpen_by_size = false;
        else if (a == "--dynamic-resolution") h.dynamic_resolution = true;
        else if (a == "--space-warp") h.space_warp = true;
        else if (a == "--tutorial-always") h.tutorial_always = true;
        else if (const int took = feel::read_haptic_arg(h.haptics, a, valued ? &v : nullptr)) i += size_t(took - 1);
        else if (!valued) continue;
        else if (a == "--taa-sharpen") h.taa_sharpen = number(v, 0, 1), ++i;
        else if (a == "--grass") h.grass = v != "off", ++i;
        else if (a == "--least-resolution") h.dynamic_least = std::clamp(std::atoi(v.c_str()), 50, 100), ++i;
        // (--dynamic-least, until 2026-12-19, held an older default, 70%, that no player could choose: left out.)
        else if (a == "--wheel-degrees") h.wheel_degrees = std::clamp(std::atoi(v.c_str()), 90, 360), ++i;
        else if (a == "--msaa") h.msaa = std::atoi(v.c_str()), ++i;
        else if (a == "--reflection-size") h.reflection_size = std::atoi(v.c_str()), ++i;
    }
    return h;
}

std::string figure(float v) {
    char text[32];
    std::snprintf(text, sizeof text, "%g", double(v));
    return text;
}

} // namespace

launcher::PlayerSettings player_settings_in(const std::vector<std::string>& lines) {
    launcher::PlayerSettings s = player_settings(setting_options(lines));
    // The lighting: the look's (none written: Enhanced, a drive's default).
    DriveOptions d;
    read_look(lines, d);
    s.enhanced_lighting = d.look.lighting_on(), s.filmic = d.look.filmic;
    // The assists: the last drive's, as with_drive wrote them.
    for (size_t i = 0; i + 1 < lines.size(); ++i)
        if (lines[i] == "--transmission" || lines[i] == "--abs" || lines[i] == "--tc") launcher::set_setting(s, lines[i].substr(2), lines[i + 1]);
        else if (lines[i] == "--stick-assist") launcher::set_setting(s, "stick", lines[i + 1]);
        else if (lines[i] == "--tc-level") launcher::set_setting(s, "tc_level", lines[i + 1]);
        else if (lines[i] == "--stability") launcher::set_setting(s, "stability", lines[i + 1]);
    return s;
}

std::vector<std::string> with_player_settings(const std::vector<std::string>& given, const launcher::PlayerSettings& to) {
    // The lighting first (its lines then before the settings' own, as they stay): the look's lines again with its
    // switches as `to` has them, the weather's and the rain's as they were.
    Lines lines = given;
    DriveOptions d;
    read_look(lines, d);
    if (to.enhanced_lighting != d.look.lighting_on() || to.filmic != d.look.filmic) {
        if (to.enhanced_lighting != d.look.lighting_on()) d.look.set_lighting(to.enhanced_lighting);
        d.look.filmic = to.filmic;
        lines = without(lines, kLookLines, {});
        add_look(lines, d.look, d.rain.forced);
    }
    HeadsetOptions h = setting_options(lines);
    use_settings(h, player_settings(h), to);
    // The lines read again, so a setting the arguments never had (the msaa, the reflections) stays out.
    Lines out = without(lines, {"--taa-sharpen", "--grass", "--least-resolution", "--dynamic-least", "--wheel-degrees"},
                        {"--no-hud", "--no-mirrors", "--mirror-perspective", "--mirror-stereo", "--taa-sharpen-fixed", "--dynamic-resolution",
                         "--space-warp", "--tutorial-always"});
    out = without(out, feel::haptic_value_keys(), feel::haptic_switch_keys());
    const auto add = [&](const char* key, const std::string& value) { out.push_back(key), out.push_back(value); };
    const auto flag = [&](bool on, const char* key) {
        if (on) out.push_back(key);
    };
    flag(!h.hud, "--no-hud"), flag(!h.mirrors, "--no-mirrors"), flag(h.mirror_perspective, "--mirror-perspective"), flag(h.mirror_stereo, "--mirror-stereo");
    add("--taa-sharpen", figure(h.taa_sharpen)), flag(!h.taa_sharpen_by_size, "--taa-sharpen-fixed");
    add("--grass", h.grass ? "on" : "off");
    flag(h.dynamic_resolution, "--dynamic-resolution"), add("--least-resolution", std::to_string(h.dynamic_least)), flag(h.space_warp, "--space-warp");
    add("--wheel-degrees", std::to_string(h.wheel_degrees));
    for (const std::string& l : feel::haptic_args(h.haptics)) out.push_back(l);
    flag(h.tutorial_always, "--tutorial-always");
    // The assists, as with_drive writes them (none for the defaults).
    out = without(out, {"--transmission", "--abs", "--tc", "--tc-level", "--stability", "--stick-assist"}, {});
    if (to.manual) add("--transmission", "manual");
    if (to.aids.abs != sim::Aid::Factory) add("--abs", sim::aid_name(to.aids.abs));
    if (to.aids.traction_control != sim::Aid::Factory) add("--tc", sim::aid_name(to.aids.traction_control));
    if (to.aids.tc_level) add("--tc-level", std::to_string(to.aids.tc_level));
    if (to.aids.stability) add("--stability", std::to_string(to.aids.stability));
    if (to.stick_assist != 50) add("--stick-assist", std::to_string(to.stick_assist));
    return out;
}

std::vector<std::string> reset_quest_args(const Lines& lines, const std::string& section,
                                          const launcher::PlayerSettings& current) {
    auto h = setting_options(lines);
    reset_quest_section(h, section);
    auto to = player_settings(h);
    launcher::apply_assists(to, launcher::assists_of(current));
    to.enhanced_lighting = current.enhanced_lighting; to.filmic = current.filmic;
    if (section == "reset_view") {
        const auto look = DriveOptions{}.look;
        to.enhanced_lighting = look.lighting_on(); to.filmic = look.filmic;
    }
    auto out = with_player_settings(lines, to);
    if (section == "reset_wheel") {
        out = without(out, feel::haptic_value_keys(), feel::haptic_switch_keys());
        for (const auto& l : feel::haptic_args(h.haptics)) out.push_back(l);
        out = without(out, {"--steer-push-hz", "--other-hand"}, {});
    }
    if (section == "reset_view") {
        out = without(out, {}, {"--no-hud", "--no-mirrors", "--mirror-perspective", "--mirror-stereo", "--tutorial-always"});
    }
    if (section == "reset_picture") {
        out = without(out, {"--dynamic-hold", "--saved-dynamic-hold", "--taa-sharpen"}, {"--half-rate", "--taa-sharpen-fixed"});
        out.insert(out.end(), {"--taa-sharpen", "1"});
    }
    return out;
}

void remember_debug_selection(const DriveOptions& d) {
    const auto file = user_data_folder() + "/session.json";
    if (user_data_folder().empty()) return;
    auto s = launcher::read_session(file);
    const auto id = [](std::string p) { while (!p.empty() && p.back()=='/') p.pop_back(); return p.substr(p.rfind('/')+1); };
    s.car = id(d.car); s.skin = id(d.skin); s.track = id(d.track); s.layout = d.layout;
    if (!s.car.empty()) s.skins_by_car[s.car] = s.skin;
    if (!s.track.empty()) s.layouts_by_track[s.track] = s.layout;
    s.weather=d.weather; s.time=std::clamp(int(std::lround(d.hours*60)), 0, 1439);
    s.time_speed=int(d.time_speed); s.weather_look=d.made ? "enhanced" : "vanilla";
    s.rain=d.rain.forced ? d.rain.forced->intensity : 0;
    if (d.made) s.clouds=d.made->cover;
    if (d.fog_km) s.fog_km=*d.fog_km;
    if (d.wind) s.wind=*d.wind;
    if (d.storm) s.storm=*d.storm;
    launcher::write_session(file, s);
}

void remember_session_weather(const DriveOptions& d) {
    const auto file = user_data_folder() + "/session.json";
    auto s = launcher::read_session(file);
    const auto id = [](std::string p) { while (!p.empty() && p.back()=='/') p.pop_back(); return p.substr(p.rfind('/')+1); };
    if (s.car != id(d.car) || s.track != id(d.track)) return;
    const auto before = s;
    s.weather = d.weather; s.time = std::clamp(int(std::lround(d.hours*60)), 0, 1439);
    s.time_speed = int(d.time_speed);
    s.weather_look = d.look.clouds == light::Look::Clouds::Game ? "vanilla" : "enhanced";
    if (s.weather_look == "enhanced") {
        s.rain = d.rain.forced ? d.rain.forced->intensity : 0;
        if (d.made && s.rain <= 0) s.clouds = d.made->cover;
        if (d.fog_km) s.fog_km = *d.fog_km; if (d.storm) s.storm = *d.storm; if (d.wind) s.wind = *d.wind;
    }
    if (d.free_roam) s.traffic_density = d.traffic.cars == 0 ? "off" : d.traffic.density;
    if (!(s == before)) launcher::write_session(file, s);
}

std::vector<std::string> saved_args() {
    if (gt3r::host_path_exists(args_file())) {
        auto lines = upgraded(read_lines(args_file()));
        if (std::find(lines.begin(), lines.end(), "--reflection-size") == lines.end())
            lines.insert(lines.end(), {"--reflection-size", "256"});
        if (std::find(lines.begin(), lines.end(), "--record-races") == lines.end())
            lines.insert(lines.end(), {"--record-races", "off"});
        return lines;
    }
    // A new install's settings (docs/PAUSE.md, launcher::PlayerSettings): the options themselves start plainer, for
    // checks. The headset's antialiasing: TAA over 2x MSAA, the car by MSAA alone, at its blend and upscaled (HeadsetOptions);
    // Sharpen: TAA's (HeadsetOptions::taa_sharpen, by default).
    const auto d = quest_defaults();
    return {"--xr", "--max-picture", "2048", "--taa", "--msaa", "2", "--render-scale", "1",
            "--reflection-size", std::to_string(d.reflection_size), "--dynamic-resolution", "--space-warp", "--record-races", "off"};
}

bool save_args(const std::vector<std::string>& lines) {
    std::string text;
    for (const std::string& l : lines) text += l + "\n";
    const std::string file = args_file();
    if (replace_user_file(file, text)) return true;
    std::fprintf(stderr, "%s cannot be written\n", file.c_str());
    return false;
}

} // namespace openac::app
