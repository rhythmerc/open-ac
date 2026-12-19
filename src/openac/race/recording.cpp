#include "openac/race/recording.h"

#include "openac/base/json.h"

#include "base/file.h"
#include "openac_version.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace openac::race {

namespace {

constexpr int kVersion = 1;
constexpr double kHeadingScale = 10000, kSpeedScale = 100, kLeftScale = 100; // a step: 0.1 mrad, 1 cm/s, 1 cm

void put32(std::vector<uint8_t>& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(uint8_t(v >> (8 * i)));
}
void put(std::vector<uint8_t>& out, float v) {
    uint32_t bits;
    std::memcpy(&bits, &v, 4);
    put32(out, bits);
}
void put16(std::vector<uint8_t>& out, double v) {
    const uint16_t bits = uint16_t(int16_t(std::lround(std::clamp(std::isfinite(v) ? v : 0.0, -32767.0, 32767.0))));
    out.push_back(uint8_t(bits)), out.push_back(uint8_t(bits >> 8));
}
void put8(std::vector<uint8_t>& out, double v) { out.push_back(uint8_t(int8_t(std::lround(std::clamp(std::isfinite(v) ? v : 0.0, -127.0, 127.0))))); }

float get(const uint8_t* p) {
    const uint32_t bits = uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
    float v;
    std::memcpy(&v, &bits, 4);
    return v;
}
double get16(const uint8_t* p) { return int16_t(uint16_t(p[0] | p[1] << 8)); }
double get8(const uint8_t* p) { return int8_t(*p); }

} // namespace

void Recording::add(double time, const std::vector<RecordedCar>& now) {
    if (cars.empty() || now.size() != cars.size() || samples_.size() + sample_bytes() > kMost) return;
    put(samples_, float(time));
    for (const RecordedCar& c : now) {
        put(samples_, c.x), put(samples_, c.y), put(samples_, c.z), put(samples_, c.distance);
        put16(samples_, c.heading * kHeadingScale), put16(samples_, c.speed * kSpeedScale), put16(samples_, c.left * kLeftScale);
        put8(samples_, c.throttle * 127), put8(samples_, c.brake * 127), put16(samples_, c.steer * 32767), put8(samples_, c.gear);
        put8(samples_, c.side), put8(samples_, (c.seen ? 1 : 0) | (c.follows ? 2 : 0)), put8(samples_, 0);
    }
}

double Recording::time(size_t i) const { return i < size() ? double(get(&samples_[i * sample_bytes()])) : 0; }

RecordedCar Recording::car(size_t i, size_t which) const {
    if (i >= size() || which >= cars.size()) return {};
    const uint8_t* p = &samples_[i * sample_bytes() + 4 + which * kCarBytes];
    RecordedCar c;
    c.x = get(p), c.y = get(p + 4), c.z = get(p + 8), c.distance = get(p + 12);
    c.heading = float(get16(p + 16) / kHeadingScale), c.speed = float(get16(p + 18) / kSpeedScale), c.left = float(get16(p + 20) / kLeftScale);
    c.throttle = float(get8(p + 22) / 127), c.brake = float(get8(p + 23) / 127), c.steer = float(get16(p + 24) / 32767);
    c.gear = int(get8(p + 26)), c.side = int(get8(p + 27)), c.seen = p[28] & 1, c.follows = p[28] & 2;
    return c;
}

std::vector<uint8_t> Recording::write() const {
    json::Value v, list{json::Value::Array{}};
    v.set("open_ac_race", kVersion), v.set("version", OPENAC_VERSION), v.set("track", track), v.set("layout", layout);
    v.set("length_m", length), v.set("laps", laps), v.set("seed", double(seed)), v.set("strength", strength), v.set("rate", kRate);
    v.set("car_bytes", double(kCarBytes));
    for (const Who& w : cars) {
        json::Value c;
        c.set("car", w.car), c.set("name", w.name), c.set("driver", w.driver), c.set("position", w.position);
        c.set("finish_s", w.finish), c.set("best_s", w.best);
        list.push(std::move(c));
    }
    v.set("cars", std::move(list));
    const std::string head = v.write() + "\n";
    std::vector<uint8_t> out(head.begin(), head.end());
    out.insert(out.end(), samples_.begin(), samples_.end());
    return out;
}

std::optional<Recording> Recording::read(const std::vector<uint8_t>& file) {
    const auto end = std::find(file.begin(), file.end(), uint8_t('\n'));
    if (end == file.end()) return std::nullopt;
    const auto v = json::parse(std::string(file.begin(), end));
    if (!v || (*v)["open_ac_race"].as_number() != kVersion || (*v)["car_bytes"].as_number() != double(kCarBytes)) return std::nullopt;
    Recording r;
    r.track = (*v)["track"].as_string(), r.layout = (*v)["layout"].as_string(), r.length = (*v)["length_m"].as_number();
    r.laps = int((*v)["laps"].as_number()), r.seed = uint32_t((*v)["seed"].as_number()), r.strength = (*v)["strength"].as_number(1);
    for (const json::Value& c : (*v)["cars"].as_array())
        r.cars.push_back({c["car"].as_string(), c["name"].as_string(), c["driver"].as_string(), int(c["position"].as_number()), c["finish_s"].as_number(),
                          c["best_s"].as_number()});
    if (r.cars.empty()) return std::nullopt;
    r.samples_.assign(end + 1, file.end());
    r.samples_.resize(r.samples_.size() / r.sample_bytes() * r.sample_bytes()); // (the last cut short: without it)
    return r;
}

bool keep_recording(const std::string& folder, const std::string& name, const std::vector<uint8_t>& bytes, size_t most) {
    const std::string file = folder + "/" + name, fresh = file + ".new";
    if (!gt3r::host_make_dir(folder) || !gt3r::write_host_file(fresh, gt3r::ByteSpan(bytes.data(), bytes.size())) || !gt3r::host_rename(fresh, file)) return false;
    std::vector<std::string> kept;
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(folder))
        if (!e.dir && e.name.ends_with(".race")) kept.push_back(e.name);
    std::sort(kept.begin(), kept.end());
    for (size_t i = 0; i + most < kept.size(); ++i) gt3r::host_remove(folder + "/" + kept[i]);
    return true;
}

} // namespace openac::race
