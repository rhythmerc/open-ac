#include "openac/hud/snapshot.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace openac::hud {

namespace {

constexpr double kNewBestFor = 4; // s

// "." in `text` as the player's decimal separator.
std::string with_decimal(std::string text, const std::string& decimal) {
    if (decimal == ".") return text;
    if (const size_t dot = text.find('.'); dot != std::string::npos) text.replace(dot, 1, decimal);
    return text;
}

} // namespace

const std::map<std::string, std::set<std::string>>& api_fields() {
    static const std::map<std::string, std::set<std::string>> fields{
        {"session", {"kind", "track", "layout", "car", "time_left"}},
        {"lap", {"number", "time", "valid", "invalid_reason", "out_lap", "distance"}},
        {"timing", {"best", "last", "last_valid", "sectors", "new_best", "best_gain"}},
        {"delta", {"known", "seconds", "trend"}},
        {"car", {"speed", "gear", "rpm", "shift_rpm", "limit_rpm", "shift_lights", "limiter"}},
        {"inputs", {"throttle", "brake", "clutch", "steer", "lock", "spin"}},
        {"track", {"position", "sectors", "mapped"}},
        {"units", {"speed", "decimal"}},
        {"frame", {"known", "rate", "update", "record", "panel"}},
        {"race", {"active", "phase", "lights", "position", "cars", "lap", "laps", "final_lap", "change", "finished", "finish_shown",
                  "winner_gap", "winner_laps", "alongside", "standings"}},
    };
    return fields;
}

const std::set<std::string>& sector_fields() {
    static const std::set<std::string> fields{"time", "delta", "state"};
    return fields;
}

const std::set<std::string>& standing_fields() {
    static const std::set<std::string> fields{"position", "car", "interval", "laps_down", "lap", "me", "near", "gap_before", "finished"};
    return fields;
}

const std::set<std::string>& transform_names() {
    // Ours, and RmlUi's own.
    static const std::set<std::string> names{"laptime", "signed", "speed", "gear", "delta_fraction", "percent", "integer",
                                             "to_lower", "to_upper", "format", "round"};
    return names;
}

void fill_timing(Snapshot& s, const LapState& lap, double now) {
    s.lap.number = lap.lap;
    s.lap.out_lap = lap.out_lap();
    s.lap.time = lap.time;
    s.lap.valid = lap.valid;
    s.lap.invalid_reason = lap.invalid == Invalid::WheelsOff ? "wheels_off" : lap.invalid == Invalid::MissedSplit ? "missed_split" : "";
    s.lap.distance = lap.out_lap() ? 0 : lap.progress.value_or(0);

    s.timing.best = lap.best ? lap.best->time : 0;
    s.timing.last = lap.last ? lap.last->time : 0;
    s.timing.last_valid = !lap.last || lap.last->valid;
    s.timing.new_best = lap.best && now >= lap.best_at && now - lap.best_at < kNewBestFor;
    s.timing.best_gain = lap.best && lap.best_before ? lap.best->time - *lap.best_before : 0;
    s.timing.sectors.assign(size_t(std::max(lap.sector_count, 0)), SectorValues{});
    double done = 0;
    for (size_t i = 0; i < s.timing.sectors.size(); ++i) {
        SectorValues& v = s.timing.sectors[i];
        if (lap.out_lap()) break;
        if (i < lap.sectors.size()) {
            v.time = lap.sectors[i], done += v.time;
            if (lap.best && i < lap.best->sectors.size()) {
                v.delta = v.time - lap.best->sectors[i];
                v.state = v.delta < 0 ? "faster" : "slower";
            } else {
                v.state = "done";
            }
        } else if (i == lap.sectors.size()) {
            v.time = std::max(lap.time - done, 0.0), v.state = "current";
        }
    }

    s.delta.known = lap.delta.has_value();
    s.delta.seconds = lap.delta.value_or(0);
    s.delta.trend = lap.delta ? lap.delta_trend : 0;

    s.track.position = lap.progress.value_or(0);
    s.track.sectors = lap.sector_count;
}

std::string laptime_text(double seconds, const std::string& decimal) {
    if (!(seconds > 0)) return with_decimal("\u2013:\u2013\u2013.\u2013\u2013\u2013", decimal); // (en dashes: digits' width)
    const long ms = std::lround(seconds * 1000);
    char out[32];
    std::snprintf(out, sizeof out, "%ld:%02ld.%03ld", ms / 60000, ms / 1000 % 60, ms % 1000);
    return with_decimal(out, decimal);
}

std::string signed_text(double value, int digits, const std::string& decimal) {
    digits = std::clamp(digits, 0, 6);
    char out[48];
    std::snprintf(out, sizeof out, "%.*f", digits, std::abs(value));
    const double shown = std::atof(out);
    std::string text = with_decimal(out, decimal);
    if (shown == 0) return text;
    return (value < 0 ? "−" : "+") + text; // (the minus sign, as wide as the plus in the HUD's figures)
}

std::string speed_text(double mps, const std::string& unit) {
    const double v = std::abs(mps) * (unit == "mph" ? 3600.0 / 1609.344 : 3.6);
    return std::to_string(std::lround(v));
}

std::string gear_text(int gear) {
    return gear < 0 ? "R" : gear == 0 ? "N" : std::to_string(gear);
}

double delta_fraction(double seconds, double range) {
    if (!(range > 0)) return 0;
    return std::clamp(seconds / range, -1.0, 1.0);
}

std::string percent_text(double fraction) {
    return std::to_string(std::lround(std::clamp(fraction, 0.0, 1.0) * 100)) + "%";
}

std::string integer_text(double value, const std::string& decimal) {
    const long long n = std::llround(value);
    const std::string digits = std::to_string(n < 0 ? -n : n);
    const char group = decimal == "," ? '.' : ',';
    std::string out;
    for (size_t i = 0; i < digits.size(); ++i) {
        if (i > 0 && (digits.size() - i) % 3 == 0) out += group;
        out += digits[i];
    }
    return n < 0 ? "\u2212" + out : out;
}

} // namespace openac::hud
