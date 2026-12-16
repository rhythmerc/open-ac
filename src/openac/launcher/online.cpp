#include "openac/launcher/online.h"

#include <algorithm>
#include <cmath>

namespace openac::launcher {

namespace {

// The summary's integers: the session's fractions in thousandths, kilometres in tenths.
int thousandths(float v) { return int(std::lround(v * 1000)); }
int tenths(float v) { return int(std::lround(v * 10)); }

} // namespace

std::string lobby_mode(const std::string& session_mode) { return session_mode == "race" ? "race" : "free_roam"; }
std::string session_mode(const std::string& lobby_mode) { return lobby_mode == "race" ? "race" : "freeroam"; }

net::LobbySettings lobby_settings_of(const Session& s, int seats, const std::string& name) {
    net::LobbySettings l;
    l.seats = std::clamp(seats, 2, 8), l.mode = lobby_mode(s.mode), l.track = s.track, l.layout = s.layout, l.name = name;
    json::Value e{json::Value::Object{}};
    e.set("look", s.weather_look), e.set("weather", s.weather);
    e.set("rain", json::Value(thousandths(s.rain))), e.set("clouds", json::Value(thousandths(s.clouds)));
    e.set("fog", json::Value(tenths(s.fog_km))), e.set("wind", json::Value(tenths(s.wind))), e.set("storm", json::Value(thousandths(s.storm)));
    e.set("time", json::Value(s.time)), e.set("pace", json::Value(s.time_speed));
    if (s.mode == "race") e.set("laps", json::Value(s.laps)), e.set("ai", json::Value(s.opponents));
    else e.set("traffic", s.traffic_density);
    l.extra = std::move(e);
    return l;
}

void take_lobby_settings(Session& s, const net::LobbySettings& l) {
    s.mode = session_mode(l.mode);
    if (!l.track.empty()) s.track = l.track, s.layout = l.layout;
    const json::Value& e = l.extra;
    const auto text = [&](const char* key, std::string& to) {
        if (e[key].is_string()) to = e[key].as_string();
    };
    const auto number = [&](const char* key, auto&& set) {
        if (e[key].is_number()) set(e[key].as_number());
    };
    text("look", s.weather_look), text("weather", s.weather);
    number("rain", [&](double v) { s.rain = std::clamp(float(v / 1000), 0.0f, Session::kMostRain); });
    number("clouds", [&](double v) { s.clouds = std::clamp(float(v / 1000), 0.0f, 1.0f); });
    number("fog", [&](double v) { s.fog_km = std::clamp(float(v / 10), 0.5f, 12.0f); });
    number("wind", [&](double v) { s.wind = std::clamp(float(v / 10), 0.0f, Session::kMostWind); });
    number("storm", [&](double v) { s.storm = std::clamp(float(v / 1000), 0.0f, 1.0f); });
    number("time", [&](double v) { s.time = std::clamp(int(v), Session::kEarliest, Session::kLatest); });
    number("pace", [&](double v) { s.time_speed = int(v); });
    number("laps", [&](double v) { s.laps = std::clamp(int(v), 1, Session::kMostLaps); });
    number("ai", [&](double v) { s.opponents = std::clamp(int(v), 0, 31); });
    text("traffic", s.traffic_density);
}

} // namespace openac::launcher
