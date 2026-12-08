#include "openac/hud/best_laps.h"

#include "openac/base/json.h"

#include "base/file.h"

#include <cmath>

namespace openac::hud {

namespace {

constexpr int kVersion = 1;

// Times in whole milliseconds, as they are shown.
json::Value ms(double seconds) { return json::Value(double(std::llround(seconds * 1000))); }

// Times that go up (or stay) from 0; false when one is not a number or goes back.
bool read_times(const json::Value& v, bool rising, std::vector<double>& out) {
    for (const json::Value& t : v.as_array()) {
        const double s = t.as_number(-1) / 1000;
        if (!std::isfinite(s) || s < 0 || (rising && !out.empty() && s < out.back())) return false;
        out.push_back(s);
    }
    return true;
}

} // namespace

std::string best_lap_file(const std::string& folder, const std::string& car, const std::string& track, const std::string& layout) {
    return folder + "/" + car + "/" + track + (layout.empty() ? "" : "@" + layout) + ".json";
}

std::optional<TracedLap> read_best_lap(const std::string& file) {
    const auto bytes = gt3r::read_host_file(file);
    if (!bytes) return std::nullopt;
    const auto v = json::parse(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
    if (!v || (*v)["version"].as_number() != kVersion) return std::nullopt;
    TracedLap out;
    out.lap.time = (*v)["time_ms"].as_number() / 1000;
    if (!std::isfinite(out.lap.time) || out.lap.time <= 0) return std::nullopt;
    if (!read_times((*v)["sectors_ms"], false, out.lap.sectors)) out.lap.sectors.clear();
    out.length = (*v)["length_m"].as_number();
    if ((*v)["trace_step_m"].as_number() != kTraceStep || !read_times((*v)["trace_ms"], true, out.trace)) out.trace.clear();
    return out;
}

bool write_best_lap(const std::string& file, const TracedLap& lap) {
    json::Value v, sectors{json::Value::Array{}}, trace{json::Value::Array{}};
    for (const double s : lap.lap.sectors) sectors.push(ms(s));
    for (const double t : lap.trace) trace.push(ms(t));
    v.set("version", kVersion), v.set("time_ms", ms(lap.lap.time)), v.set("sectors_ms", std::move(sectors));
    v.set("length_m", lap.length), v.set("trace_step_m", kTraceStep), v.set("trace_ms", std::move(trace));
    const std::string text = v.write() + "\n", fresh = file + ".new";
    for (size_t slash = file.find('/', 1); slash != std::string::npos; slash = file.find('/', slash + 1))
        if (const std::string dir = file.substr(0, slash); !gt3r::host_is_directory(dir)) gt3r::host_make_dir(dir);
    return gt3r::write_host_file(fresh, gt3r::ByteSpan(reinterpret_cast<const gt3r::u8*>(text.data()), text.size())) &&
           gt3r::host_rename(fresh, file);
}

} // namespace openac::hud
