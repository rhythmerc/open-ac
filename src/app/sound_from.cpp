#include "sound_from.h"

#include "openac/sim/car_spec.h"
#include "openac/sound/car_sound.h"
#include "openac/sound/mixer.h"

#include "base/file.h"
#include "formats/png_writer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <sstream>
#include <vector>

namespace openac::app {

namespace gr = gt3r::render;

namespace {

// One row: its wall clock and each column's numbers (a column of several, space-separated: each).
struct Row {
    double wall = 0;
    std::map<std::string, std::vector<double>> v;
    double one(const std::string& k, double fallback = 0) const {
        const auto it = v.find(k);
        return it != v.end() && !it->second.empty() ? it->second[0] : fallback;
    }
    double at(const std::string& k, size_t i, double fallback = 0) const {
        const auto it = v.find(k);
        return it != v.end() && i < it->second.size() ? it->second[i] : fallback;
    }
};

std::vector<std::string> split(const std::string& s, char c) {
    std::vector<std::string> out;
    std::string cur;
    for (char ch : s) {
        if (ch == c) out.push_back(cur), cur.clear();
        else if (ch != '\r') cur += ch;
    }
    out.push_back(cur);
    return out;
}

std::vector<Row> read_rows(const std::string& text) {
    std::vector<Row> rows;
    std::istringstream in(text);
    std::string line;
    if (!std::getline(in, line)) return rows;
    const std::vector<std::string> names = split(line, ',');
    while (std::getline(in, line)) {
        const std::vector<std::string> f = split(line, ',');
        if (f.size() != names.size()) continue; // a row cut short (the last, as the game closed)
        Row r;
        for (size_t i = 0; i < f.size(); ++i) {
            std::vector<double> nums;
            for (const std::string& x : split(f[i], ' '))
                if (!x.empty()) nums.push_back(std::atof(x.c_str()));
            if (names[i] == "wall") r.wall = nums.empty() ? 0 : nums[0];
            else r.v[names[i]] = std::move(nums);
        }
        if (r.wall > 0) rows.push_back(std::move(r));
    }
    return rows;
}

} // namespace

int sound_from(const SoundFromOptions& o) {
    const auto text = gt3r::read_host_file(o.telemetry);
    if (!text) {
        std::fprintf(stderr, "cannot read %s\n", o.telemetry.c_str());
        return 1;
    }
    const std::vector<Row> rows = read_rows(std::string(text->begin(), text->end()));
    if (rows.size() < 2) {
        std::fprintf(stderr, "%s: no rows\n", o.telemetry.c_str());
        return 1;
    }
    const auto files = sim::car_data_files(o.car);
    if (!files) {
        std::fprintf(stderr, "%s: no data\n", o.car.c_str());
        return 1;
    }
    const sim::CarSpec spec = sim::read_car_spec(*files, o.car);
    sound::Mixer mixer(48000);
    auto sound = sound::CarSound::load(o.car, mixer);
    if (!sound) return 1;
    for (const std::string& kv : split(o.levels, ',')) {
        const auto eq = kv.find('=');
        if (eq == std::string::npos) continue;
        if (!sound->set_level(kv.substr(0, eq), float(std::atof(kv.c_str() + eq + 1))))
            std::fprintf(stderr, "note: no level %s\n", kv.substr(0, eq).c_str());
    }
    for (const std::string& kv : split(o.held, ',')) {
        const auto eq = kv.find('=');
        if (eq != std::string::npos) sound->held[kv.substr(0, eq)] = float(std::atof(kv.c_str() + eq + 1));
    }
    std::FILE* trace = o.trace.empty() ? nullptr : std::fopen(o.trace.c_str(), "w");
    if (trace) std::fprintf(trace, "seconds,event,gain,started,doppler\n"), sound->trace = trace;

    // The car in its own frame (x left, y up, z ahead), carried ahead by the distance it has gone (so the listener,
    // riding along, moves with it: no Doppler shift between them).
    const float to_front = spec.wheelbase * (1 - spec.cg_front), to_rear = spec.wheelbase * spec.cg_front;
    const gr::Vec3 hubs[4] = {{0.5f * spec.front.track, spec.front.basey, to_front},
                              {-0.5f * spec.front.track, spec.front.basey, to_front},
                              {0.5f * spec.rear.track, spec.rear.basey, -to_rear},
                              {-0.5f * spec.rear.track, spec.rear.basey, -to_rear}};
    const double weight = spec.mass * 9.81;
    const double start = o.start > 0 ? o.start : rows.front().wall;
    const double seconds = o.seconds > 0 ? o.seconds : rows.back().wall - start;
    constexpr int kFps = 60;
    const size_t block = size_t(mixer.rate() / kFps);
    std::vector<float> buffer(2 * block);
    std::vector<gt3r::s16> pcm;
    size_t at = 0;
    double travelled = 0;
    std::array<double, 4> last_travel{};
    bool first = true;
    float peak = 0;
    gr::Vec3 heading{0, 0, 1};
    for (int f = 0; f < int(seconds * kFps); ++f) {
        const double wall = start + double(f) / kFps;
        while (at + 1 < rows.size() && rows[at + 1].wall <= wall) ++at;
        const Row& r = rows[at];
        sound::CarSoundState st;
        st.rpm = r.one("RPM"), st.throttle = r.one("Gas"), st.brake = r.one("Brake");
        st.gear = int(r.one("Gear", 1)) - 1; // the game's 0 is reverse, 1 neutral
        st.boost = r.one("TurboBoost");
        st.speed_kmh = r.one("SpeedKMH");
        st.limiter_rpm = spec.limiter_rpm;
        travelled += st.speed_kmh / 3.6 / kFps;
        // The car's frame in the world: along the track, or (placed) where the telemetry has it, ahead the way it
        // moves (its last heading kept when it stands).
        gr::Vec3 ahead{0, 0, float(travelled)};
        if (o.placed) {
            const gr::Vec3 v{float(r.at("Velocity", 0)), float(r.at("Velocity", 1)), float(r.at("Velocity", 2))};
            if (gr::length(v) > 0.5f) heading = gr::normalize(gr::Vec3{v.x, 0, v.z});
            ahead = {float(r.at("WorldPosition", 0)), float(r.at("WorldPosition", 1)), float(r.at("WorldPosition", 2))};
            st.velocity = v;
        } else {
            st.velocity = {0, 0, float(st.speed_kmh / 3.6)};
        }
        const gr::Vec3 z = o.placed ? heading : gr::Vec3{0, 0, 1}, x = gr::normalize(gr::cross({0, 1, 0}, z));
        const auto in_car = [&](const gr::Vec3& p) { return ahead + x * p.x + gr::Vec3{0, p.y, 0} + z * p.z; };
        st.forward = z;
        st.center = ahead, st.front_axle = in_car({0, spec.front.basey, to_front});
        st.rear_axle = in_car({0, spec.rear.basey, -to_rear});
        double front = 0, rear = 0;
        for (size_t i = 0; i < 4; ++i) {
            const bool is_front = i < 2;
            const sim::AxleSpec& axle = is_front ? spec.front : spec.rear;
            sound::WheelSoundState& w = st.wheels[i];
            const double load = r.at("Load", i);
            const double radius = r.at("TyreRadius", i, axle.tyre.radius), omega = r.at("WheelAngularSpeed", i);
            w.hub = in_car(hubs[i]), w.contact = load > 10;
            w.load_share = load / std::max(weight * (is_front ? spec.cg_front : 1 - spec.cg_front) / 2, 1.0);
            w.slip_ratio = r.at("SlipRatio", i), w.slip_angle = r.at("SlipAngle", i);
            w.peak_angle = axle.tyre.friction_limit_angle;
            w.rolling_kmh = std::fabs(omega) * radius * 3.6;
            (is_front ? front : rear) += std::fabs(omega) * radius / 2;
            const double travel = r.at("SuspensionTravel", i);
            if (!first) st.suspension_speed = std::max(st.suspension_speed, std::fabs(travel - last_travel[i]) * kFps);
            last_travel[i] = travel;
        }
        st.drivetrain_kmh = std::max(front, rear) * 3.6;
        st.inside = !o.placed;
        first = false;
        // The driver's seat: left of the middle (x is the car's left), at the eyes' height; the right ear to the right.
        const sound::Listener ear = o.placed ? sound::Listener{{o.at[0], o.at[1], o.at[2]}, gr::normalize(gr::Vec3{o.right[0], o.right[1], o.right[2]})}
                                             : sound::Listener{gr::Vec3{0.35f, 0.6f, 0.0f} + ahead, {-1, 0, 0}};
        sound->update(st, ear, 1.0 / kFps);
        mixer.mix(buffer.data(), block);
        for (float x : buffer) peak = std::max(peak, std::fabs(x)), pcm.push_back(gt3r::s16(std::lround(std::clamp(x, -1.0f, 1.0f) * 32767)));
    }
    if (trace) sound->trace = nullptr, std::fclose(trace);
    std::printf("%.1f s from %s: peak %.2f; started %s\n", seconds, o.telemetry.c_str(), double(peak), sound->report().c_str());
    if (!gt3r::write_host_file(o.out, gt3r::encode_wav(48000, 2, pcm))) {
        std::fprintf(stderr, "cannot write %s\n", o.out.c_str());
        return 1;
    }
    return 0;
}

} // namespace openac::app
