#include "openac/feel/torque_levels.h"

#include "openac/feel/steering_push.h"
#include "openac/physics_hash.h"
#include "openac/sim/car_sim.h"
#include "openac/sim/track_collision.h"

#include "base/file.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <sstream>

namespace openac::feel {

namespace {

constexpr double kSettle = 2;     // s held straight at the speed first (the wheels spun up, the gear found)
constexpr double kTurning = 14;   // s at most turning in after
constexpr double kGripRate = 0.12; // the front tires' grip asked for rises so much a second, to kGripMost
constexpr double kGripMost = 1.3;
constexpr double kSteerGain = 1.5; // the steering's change a second for the grip asked for and not had (as a ratio)
constexpr double kLeastKmh = 20;   // a level made slower than this is not one
constexpr float kApart = 5;        // km/h at least between the speeds kept

uint64_t fnv(const std::string& s, uint64_t h) {
    for (const char c : s) h = (h ^ uint8_t(c)) * 0x100000001b3ull;
    return (h ^ 0xff) * 0x100000001b3ull; // (each piece ended, so "ab","c" and "a","bc" differ)
}

struct Reading {
    float kmh, level; // the speed the car was at when it made its level (a car past its top speed slows), and the level
};

// One speed asked for: the level and the speed it was made at, or none when the front tires never reached their grip
// (nor the wheel its lock).
std::optional<Reading> level_at(const sim::CarSpec& spec, const sim::Ground& ground, double kmh) {
    sim::CarSim car(spec, ground);
    car.place({0, 0, 0}, {0, 0, 1});
    car.set_motion({0, 0, kmh / 3.6}, {0, 0, 0});
    sim::CarState rolling = car.state(); // (the wheels turning with the road, not spun up from rest)
    for (size_t k = 0; k < 4; ++k) rolling.wheels[k].omega = kmh / 3.6 / std::max(0.05f, (k < 2 ? spec.front : spec.rear).tyre.radius);
    car.set_state(rolling);
    // In the gear the speed wants (the lowest with the engine under 85% of its limiter), not shifting up to it.
    const float radius = std::max(0.05f, (spec.drive == sim::CarSpec::Drive::Fwd ? spec.front : spec.rear).tyre.radius);
    int gear = int(spec.gears.size());
    for (size_t g = 0; g < spec.gears.size(); ++g)
        if (kmh / 3.6 / radius * spec.gears[g] * spec.final_drive * 60 / (2 * 3.14159265) < 0.85 * spec.limiter_rpm) {
            gear = int(g) + 1;
            break;
        }
    CarTorqueLevel level;
    sim::Controls c;
    double steer = 0.005, grip_most = 0, speed_at_level = 0;
    const double dt = sim::CarSim::kStep;
    for (int i = 0; i < int((kSettle + kTurning) / dt); ++i) {
        const double t = i * dt, v = car.forward_speed() * 3.6;
        c.throttle = std::clamp(0.3 + 0.1 * (kmh - v), 0.0, 1.0), c.brake = v > kmh + 4 ? 0.2 : 0;
        c.select_gear = i == 0 && gear > 0 ? gear : sim::Controls::kKeepGear;
        const sim::CarState& s = car.state();
        FrontTire f[2];
        for (size_t k = 0; k < 2; ++k)
            f[k].contact = s.wheels[k].contact, f[k].load = s.wheels[k].load, f[k].peak_x = s.wheels[k].peak_x, f[k].peak_y = s.wheels[k].peak_y;
        const float grip = front_grip_used(f[0], f[1]);
        if (t >= kSettle) {
            // The wheel turned in so the front tires' grip used follows what is asked, rising steadily.
            const double asked = std::min(kGripMost, kGripRate * (t - kSettle));
            steer = std::clamp(steer * std::exp(kSteerGain * (asked - grip) * dt), 0.005, 1.0);
            c.steer = steer;
            const float before = level.level();
            level.update(s.steering_torque, grip, sim::length(s.velocity), dt);
            if (level.level() > before) speed_at_level = v;
            grip_most = std::max(grip_most, double(grip));
            if (grip > kGripMost || std::fabs(s.wheels[2].peak_y) > 1.5 || std::fabs(s.wheels[3].peak_y) > 1.5) break;
        }
        car.step(c);
    }
    if (level.level() <= 0 || speed_at_level < kLeastKmh || (grip_most < 0.9 && steer < 1)) return std::nullopt;
    return Reading{float(std::round(speed_at_level)), level.level()};
}

} // namespace

float TorqueLevels::at(double speed) const {
    if (kmh.empty()) return 0;
    const float v = float(speed * 3.6);
    if (v <= kmh.front()) return level.front();
    for (size_t i = 1; i < kmh.size(); ++i)
        if (v <= kmh[i]) return level[i - 1] + (level[i] - level[i - 1]) * (v - kmh[i - 1]) / (kmh[i] - kmh[i - 1]);
    return level.back();
}

TorqueLevels estimate_torque_levels(const sim::CarSpec& spec) {
    const sim::FlatGround ground;
    std::vector<Reading> readings;
    for (const float kmh : kTorqueLevelSpeeds)
        if (const auto r = level_at(spec, ground, kmh)) readings.push_back(*r);
    std::sort(readings.begin(), readings.end(), [](const Reading& a, const Reading& b) { return a.kmh < b.kmh; });
    TorqueLevels out;
    for (const Reading& r : readings) {
        if (!out.kmh.empty() && r.kmh - out.kmh.back() < kApart) continue; // (a car past its top speed, again)
        out.kmh.push_back(r.kmh), out.level.push_back(std::round(r.level * 1000) / 1000); // (to the thousandth, as kept)
    }
    return out;
}

std::string torque_levels_key(const std::map<std::string, std::string>& files, const std::string& setup) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (const auto& [name, text] : files) h = fnv(text, fnv(name, h));
    h = fnv(setup, fnv("setup", h));
    char key[64];
    std::snprintf(key, sizeof key, "%s-%016llx", OPENAC_PHYSICS_HASH, static_cast<unsigned long long>(h));
    return key;
}

std::string torque_levels_text(const std::string& key, const TorqueLevels& levels) {
    std::string out = "open-ac torque levels " + key + "\n";
    char line[64];
    for (size_t i = 0; i < levels.kmh.size(); ++i)
        std::snprintf(line, sizeof line, "%g %.3f\n", double(levels.kmh[i]), double(levels.level[i])), out += line;
    return out;
}

std::optional<TorqueLevels> parse_torque_levels(const std::string& text, const std::string& key) {
    std::istringstream in(text);
    std::string first;
    if (!std::getline(in, first) || first != "open-ac torque levels " + key) return std::nullopt;
    TorqueLevels out;
    float kmh = 0, level = 0;
    while (in >> kmh >> level) {
        if (!out.kmh.empty() && kmh <= out.kmh.back()) return std::nullopt;
        out.kmh.push_back(kmh), out.level.push_back(level);
    }
    if (!in.eof()) return std::nullopt;
    return out;
}

TorqueLevels car_torque_levels(const sim::CarSpec& spec, const std::map<std::string, std::string>& files,
                               const std::string& setup, const std::string& cache_file, bool* cached) {
    const std::string key = torque_levels_key(files, setup);
    if (!cache_file.empty())
        if (const auto bytes = gt3r::read_host_file(cache_file))
            if (auto kept = parse_torque_levels(std::string(bytes->begin(), bytes->end()), key)) {
                if (cached) *cached = true;
                return *kept;
            }
    if (cached) *cached = false;
    TorqueLevels levels = estimate_torque_levels(spec);
    if (!cache_file.empty()) {
        if (const auto slash = cache_file.find_last_of("/\\"); slash != std::string::npos) gt3r::host_make_dir(cache_file.substr(0, slash));
        const std::string text = torque_levels_text(key, levels);
        const std::string fresh = cache_file + ".new";
        if (gt3r::write_host_file(fresh, gt3r::ByteSpan(reinterpret_cast<const gt3r::u8*>(text.data()), text.size())) &&
            !gt3r::host_rename(fresh, cache_file))
            gt3r::host_remove(fresh);
    }
    return levels;
}

} // namespace openac::feel
