#include "openac/launcher/session.h"

#include "openac/base/json.h"
#include "openac/base/user_data.h"
#include "openac/traffic/traffic.h"

#include "base/file.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>

namespace openac::launcher {

std::string start_place(const std::string& start) {
    return start == "pits" ? "AC_PIT_0" : start == "grid" ? "AC_START_0" : "AC_HOTLAP_START_0";
}

std::string clock(int minutes) {
    char out[16];
    std::snprintf(out, sizeof out, "%d:%02d", minutes / 60, minutes % 60);
    return out;
}

std::string kilometres_shown(float km) {
    char out[16];
    if (km >= 9.95f) std::snprintf(out, sizeof out, "%d", int(std::lround(km)));
    else std::snprintf(out, sizeof out, "%.1f", double(km));
    std::string t = out;
    if (t.size() > 2 && t.compare(t.size() - 2, 2, ".0") == 0) t.resize(t.size() - 2);
    return t;
}

float fog_ruler(float km) { return 100 * std::log(std::clamp(km, 0.5f, 12.0f) / 12) / std::log(0.5f / 12); }

float fog_on_ruler(int at) {
    for (const float preset : {8.0f, 2.7f, 0.9f})
        if (std::fabs(float(at) - fog_ruler(preset)) <= 2) return preset;
    const float km = 12 * std::pow(0.5f / 12, std::clamp(float(at), 0.0f, 100.0f) / 100);
    return km >= 9.95f ? std::round(km) : std::max(std::round(km * 10) / 10, 0.5f);
}

std::string pace_shown(int time_speed) { return time_speed <= 0 ? "Still" : std::to_string(time_speed) + "\xC3\x97"; }

std::string weather_line(const Session& s, const std::string& weather_name) {
    std::string sky;
    if (s.weather_look == "vanilla") sky = weather_name;
    else {
        const auto percent = [](float share) { return std::to_string(int(std::lround(share * 100))) + "%"; };
        sky = s.rain > 0 ? (s.storm > 0 ? "Storm, rain " : "Rain ") + percent(s.rain / Session::kMostRain) : "Clouds " + percent(s.clouds);
        if (s.fog_km < 3.05f) sky += ", fog " + kilometres_shown(s.fog_km) + " km";
    }
    std::string line = sky.empty() ? clock(s.time) : sky + ", " + clock(s.time);
    if (s.time_speed > 0) line += ", " + pace_shown(s.time_speed);
    return line;
}

std::vector<std::string> traffic_cars_of(const Session& s, const Library& installed) {
    const auto there = [&](const std::string& id) {
        const Car* c = installed.car(id);
        return c && c->here;
    };
    std::vector<std::string> out;
    if (s.traffic_fill == "chosen")
        for (const std::string& c : s.traffic_cars)
            if (there(c)) out.push_back(c);
    if (!out.empty()) return out;
    std::vector<const Car*> street;
    for (const Car& c : installed.cars)
        if (c.here && c.kind == "Street") street.push_back(&c);
    std::stable_sort(street.begin(), street.end(), [](const Car* a, const Car* b) { return a->name < b->name; });
    std::vector<std::string> ids;
    for (const Car* c : street) ids.push_back(c->id);
    return traffic::default_cars(there, ids, there(s.car) ? s.car : std::string());
}

void settle(Session& s, const Library& library) {
    const auto has = [](const auto& list, const std::string& id) {
        return std::any_of(list.begin(), list.end(), [&](const auto& e) { return e.id == id; });
    };
    if (!library.car(s.car)) s.car = library.cars.empty() ? "" : library.cars.front().id, s.skin.clear();
    const std::vector<Skin> skins = s.car.empty() ? std::vector<Skin>() : car_skins(library.car_folder(s.car));
    if (!has(skins, s.skin)) s.skin = skins.empty() ? "" : skins.front().id;
    if (!library.track(s.track)) {
        s.track = library.track("magione") ? "magione" : library.tracks.empty() ? "" : library.tracks.front().id;
        s.layout.clear();
    }
    if (const Track* t = library.track(s.track); t && !has(t->layouts, s.layout)) s.layout = t->layouts.front().id;
    if (!has(library.weathers, s.weather))
        s.weather = has(library.weathers, "3_clear") ? "3_clear" : library.weathers.empty() ? "" : library.weathers.front().id;
    s.time = s.time > 1439 ? Session::kLatest : std::max(s.time, Session::kEarliest);
    if (s.start != "pits" && s.start != "grid") s.start = "hotlap";
    if (s.transmission != "manual") s.transmission = "auto";
    if (s.weather_look != "vanilla") s.weather_look = "enhanced";
    s.rain = std::clamp(s.rain, 0.0f, Session::kMostRain), s.clouds = std::clamp(s.clouds, 0.0f, 1.0f);
    s.fog_km = std::clamp(s.fog_km, 0.5f, 12.0f);
    s.wind = std::clamp(s.wind, 0.0f, Session::kMostWind), s.storm = std::clamp(s.storm, 0.0f, 1.0f);
    if (std::find(std::begin(Session::kTimeSpeeds), std::end(Session::kTimeSpeeds), s.time_speed) == std::end(Session::kTimeSpeeds)) s.time_speed = 0;
    if (s.mode != "race" && s.mode != "freeroam") s.mode = "hotlap";
    if (s.traffic_fill != "chosen") s.traffic_fill = "default";
    if (s.traffic_density != "off" && s.traffic_density != "light" && s.traffic_density != "heavy") s.traffic_density = "normal";
    s.traffic_cars.erase(std::remove_if(s.traffic_cars.begin(), s.traffic_cars.end(), [&](const std::string& c) { return !library.car(c); }),
                         s.traffic_cars.end());
    if (s.fill != "car" && s.fill != "chosen") s.fill = "class";
    s.laps = std::clamp(s.laps, 1, Session::kMostLaps);
    s.opponents = std::max(s.opponents, 0), s.place = std::max(s.place, 1);
    s.strength = std::clamp(s.strength, Session::kWeakest, Session::kStrongest);
}

Session read_session(const std::string& path) {
    Session s;
    const auto bytes = gt3r::read_host_file(path);
    if (!bytes) return s;
    const auto v = json::parse(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
    if (!v) return s;
    const auto text = [&](const char* key, std::string& to) {
        if ((*v)[key].is_string()) to = (*v)[key].as_string();
    };
    text("folder", s.folder), text("car", s.car), text("skin", s.skin), text("track", s.track), text("layout", s.layout);
    text("mode", s.mode), text("weather", s.weather), text("start", s.start), text("weather_look", s.weather_look);
    text("transmission", s.transmission);
    text("car_query", s.car_query), text("track_query", s.track_query), text("car_kind", s.car_kind), text("car_brand", s.car_brand), text("track_country", s.track_country);
    for (const auto& [k, val] : (*v)["skins_by_car"].as_object()) if (val.is_string()) s.skins_by_car[k] = val.as_string();
    for (const auto& [k, val] : (*v)["layouts_by_track"].as_object()) if (val.is_string()) s.layouts_by_track[k] = val.as_string();
    if (!s.car.empty() && !s.skin.empty()) s.skins_by_car[s.car] = s.skin;
    if (!s.track.empty()) s.layouts_by_track[s.track] = s.layout;
    const auto amount = [&](const char* key, float& to) { to = float((*v)[key].as_number(to)); };
    amount("rain", s.rain), amount("clouds", s.clouds), amount("fog_km", s.fog_km), amount("wind", s.wind), amount("storm", s.storm);
    s.time_speed = int((*v)["time_speed"].as_number(s.time_speed));
    text("fill", s.fill), text("traffic_fill", s.traffic_fill), text("traffic_density", s.traffic_density);
    const auto count = [&](const char* key, int& to) { to = int(std::clamp((*v)[key].as_number(to), 0.0, 999.0)); };
    count("laps", s.laps), count("opponents", s.opponents), count("place", s.place), count("strength", s.strength);
    if ((*v)["traffic"].is_number() && (*v)["traffic"].as_number(1) <= 0) s.traffic_density = "off"; // (a count once: 0 none)
    if ((*v)["traffic_cars"].is_array())
        for (const json::Value& c : (*v)["traffic_cars"].as_array())
            if (c.is_string()) s.traffic_cars.push_back(c.as_string());
    if ((*v)["chosen"].is_array())
        for (const json::Value& c : (*v)["chosen"].as_array())
            if (c.is_string()) s.chosen.push_back(c.as_string());
    s.time = int(std::clamp((*v)["time"].as_number(s.time), 0.0, 24.0 * 60));
    return s;
}

bool write_session(const std::string& path, const Session& s) {
    json::Value v;
    v.set("folder", s.folder), v.set("car", s.car), v.set("skin", s.skin), v.set("track", s.track), v.set("layout", s.layout);
    v.set("car_query", s.car_query), v.set("track_query", s.track_query), v.set("car_kind", s.car_kind), v.set("car_brand", s.car_brand), v.set("track_country", s.track_country);
    json::Value skins(json::Value::Object{}), layouts(json::Value::Object{});
    for (const auto& [k, val] : s.skins_by_car) skins.set(k, val);
    for (const auto& [k, val] : s.layouts_by_track) layouts.set(k, val);
    v.set("skins_by_car", skins), v.set("layouts_by_track", layouts);
    v.set("mode", s.mode), v.set("weather", s.weather), v.set("time", s.time), v.set("start", s.start);
    const auto amount = [](float x) { return std::round(double(x) * 1e4) / 1e4; }; // (0.35, not 0.3499999940395355)
    v.set("weather_look", s.weather_look), v.set("rain", amount(s.rain)), v.set("clouds", amount(s.clouds)), v.set("fog_km", amount(s.fog_km));
    v.set("wind", amount(s.wind)), v.set("storm", amount(s.storm));
    v.set("time_speed", s.time_speed);
    v.set("laps", s.laps), v.set("opponents", s.opponents), v.set("place", s.place), v.set("strength", s.strength), v.set("fill", s.fill);
    json::Value chosen{json::Value::Array{}};
    for (const std::string& c : s.chosen) chosen.push(c);
    v.set("chosen", chosen);
    v.set("traffic_fill", s.traffic_fill), v.set("traffic_density", s.traffic_density);
    json::Value traffic_cars{json::Value::Array{}};
    for (const std::string& c : s.traffic_cars) traffic_cars.push(c);
    v.set("traffic_cars", traffic_cars);
    const std::string text = v.write(2) + "\n";
    return replace_user_file(path, text);
}

} // namespace openac::launcher
