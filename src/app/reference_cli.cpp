#include "reference_cli.h"

#include "car_files.h"
#include "openac/formats/ac/kn5.h"
#include "openac/formats/ac/track.h"
#include "openac/sim/car_sim.h"
#include "openac/sim/start_place.h"
#include "openac/sim/track_collision.h"

#include "base/file.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>

namespace openac::app {

namespace {

struct Trace {
    std::map<std::string, size_t> column;
    std::vector<std::vector<double>> rows;
    bool auto_clutch = false; // the game's aid was on (the header's "aids")
    double at(size_t row, const char* name) const {
        const auto c = column.find(name);
        return c == column.end() ? 0 : rows[row][c->second];
    }
};

std::optional<Trace> read_trace(const std::string& path) {
    std::ifstream f(path);
    if (!f) return std::nullopt;
    Trace t;
    std::string line;
    bool header = true;
    while (std::getline(f, line)) {
        if (line.find("auto clutch 1") != std::string::npos) t.auto_clutch = true;
        if (line.empty() || line[0] == '#') continue;
        std::stringstream s(line);
        std::string cell;
        if (header) {
            for (size_t i = 0; std::getline(s, cell, ','); ++i) t.column[cell] = i;
            header = false;
            continue;
        }
        std::vector<double> row;
        while (std::getline(s, cell, ',')) row.push_back(std::atof(cell.c_str()));
        if (row.size() == t.column.size()) t.rows.push_back(std::move(row));
    }
    return t.rows.empty() ? std::nullopt : std::optional<Trace>(std::move(t));
}

} // namespace

int reference_replay(const ReferenceOptions& opt) {
    const auto trace = read_trace(opt.trace);
    if (!trace) {
        std::fprintf(stderr, "reference: no rows in %s\n", opt.trace.c_str());
        return 1;
    }
    const auto layout = ac::track_layout(opt.track, opt.layout);
    if (!layout) {
        std::fprintf(stderr, "reference: no layout %s in %s\n", opt.layout.c_str(), opt.track.c_str());
        return 1;
    }
    std::vector<sim::Surface> surfaces;
    for (const std::string& f : {layout->root + "/../../../system/data/surfaces.ini", layout->data_dir() + "/surfaces.ini"})
        if (const auto text = gt3r::read_host_file(f)) sim::read_surfaces(std::string(text->begin(), text->end()), surfaces);
    sim::TrackCollision ground(surfaces);
    std::vector<ac::TrackPlace> places;
    std::vector<std::string> notes;
    for (const ac::TrackLayout::Model& m : layout->models) {
        const auto bytes = gt3r::read_host_file(layout->root + "/" + m.file);
        if (!bytes) continue;
        const ac::Kn5 model = ac::Kn5::parse(*bytes, false);
        ground.add_model(model, {m.position[0], m.position[1], m.position[2]}, notes);
        const auto p = ac::track_places(model);
        places.insert(places.end(), p.begin(), p.end());
    }
    ground.build();
    const auto files = sim::car_data_files(opt.car);
    if (!files) {
        std::fprintf(stderr, "reference: no car data in %s\n", opt.car.c_str());
        return 1;
    }
    sim::CarSpec spec = sim::read_car_spec(*files, base_name(opt.car));
    sim::read_car_hull(spec, opt.car);
    std::printf("reference: %s, steering lock %.0f degrees, ratio %.2f\n", spec.name.c_str(), spec.steer_lock, spec.steer_ratio);
    for (const std::string& n : spec.notes) std::printf("  note: %s\n", n.c_str());
    sim::CarSim car(spec, ground);
    car.set_aids(opt.aids);
    // The game's practice starts in the pits.
    sim::V3 at{0, 0, 0}, way{0, 0, 1};
    for (const char* name : {"AC_START_0", "AC_PIT_0"})
        for (const ac::TrackPlace& p : places)
            if (p.name == name) at = {p.position()[0], p.position()[1], p.position()[2]}, way = {p.forward()[0], 0, p.forward()[2]};
    if (const auto hit = sim::ground_under(ground, at)) at = hit->point;
    car.place(at, way);

    FILE* out = std::fopen(opt.out.c_str(), "w");
    if (!out) {
        std::fprintf(stderr, "reference: cannot write %s\n", opt.out.c_str());
        return 1;
    }
    std::fprintf(out, "# open-ac on the inputs of %s\n# car %s\n", opt.trace.c_str(), spec.name.c_str());
    std::fprintf(out, "t,status,gas,brake,clutch,steer,gear,rpm,speed_kmh,vx,vy,vz,lvx,lvy,lvz,wx,wy,wz,gx,gy,gz,heading,"
                      "pitch,roll,cg_height,boost,x,y,z");
    for (const char* k : {"slip", "load", "omega", "travel", "fx", "fy", "angle", "ratio", "camber"})
        for (int w = 0; w < 4; ++w) std::fprintf(out, ",%s%d", k, w);
    std::fprintf(out, "\n");

    size_t row = 0;
    while (row + 1 < trace->rows.size() && trace->at(row + 1, "t") <= opt.from) ++row;
    const double begin = std::max(opt.from, trace->at(0, "t"));
    sim::Controls c;
    c.auto_shift = false, c.auto_clutch = trace->auto_clutch;
    int shifting = 0;
    // In neutral at a row: +1 or -1 when from one gear to the next in CHANGE_UP_TIME or CHANGE_DN_TIME.
    auto paddle = [&](size_t r) {
        const auto gear = [&](size_t i) { return int(std::lround(trace->at(i, "gear"))) - 1; };
        size_t a = r, b = r;
        while (a > 0 && gear(a) == 0) --a;
        while (b + 1 < trace->rows.size() && gear(b) == 0) ++b;
        const int way = gear(b) - gear(a);
        const double out = trace->at(b, "t") - trace->at(a, "t"), time = way > 0 ? spec.shift.up_time : spec.shift.down_time;
        return gear(a) > 0 && gear(b) > 0 && std::abs(way) == 1 && std::fabs(out - time) < 0.02 ? way : 0;
    };
    auto inputs = [&](size_t r) {
        c.throttle = trace->at(r, "gas"), c.brake = trace->at(r, "brake");
        c.steer = trace->at(r, "steer");                        // (the steering wheel's turn over the car's lock)
        c.select_gear = int(std::lround(trace->at(r, "gear"))) - 1; // (the game's: 0 reverse, 1 neutral, 2 first)
        // The clutch: with the game's automatic one, ours by the same law (a recorded engagement knows nothing of our
        // engine's speed, and a launch's bogs it); else the pedal, from the game's engagement.
        c.clutch = trace->auto_clutch ? 0 : 1 - trace->at(r, "clutch");
        // A paddle's shift, out of gear for the car's own time: made as ours, with its throttle cut, clutch
        // and blip (the blip is in the trace's gas too).
        c.shift = 0;
        const int way = c.select_gear == 0 ? paddle(r) : 0;
        if (way != 0 || (shifting != 0 && c.select_gear == 0)) {
            if (shifting == 0) c.shift = way;
            shifting = way != 0 ? way : shifting, c.select_gear = sim::Controls::kKeepGear;
        } else shifting = 0;
        // The game's tires as warm as they were: its grip goes by their core for the most part, and by their tread.
        for (int w = 0; w < 4; ++w) {
            const auto of = [&](const char* name) { return trace->at(r, (name + std::to_string(w)).c_str()); };
            if (of("press") <= 0) continue;
            const double tread = (of("tempi") + of("tempm") + of("tempo")) / 3;
            car.set_tyre_state(size_t(w), tread > 0 ? 0.75 * of("core") + 0.25 * tread : of("core"), of("press"));
        }
    };
    inputs(row);
    for (int i = 0; i < int(opt.settle / sim::CarSim::kStep); ++i) car.step(c);
    sim::V3 last_v = car.state().velocity;
    for (double t = begin; t <= opt.to; t += sim::CarSim::kStep) {
        while (row + 1 < trace->rows.size() && trace->at(row + 1, "t") <= t) ++row;
        if (row + 1 >= trace->rows.size()) break;
        inputs(row);
        car.step(c);
        const sim::CarState& s = car.state();
        const sim::M3 R = s.rotation.matrix(), Rt = R.transposed();
        const sim::V3 lv = Rt * s.velocity, lw = Rt * s.angular_velocity;
        const sim::V3 la = Rt * ((s.velocity - last_v) / sim::CarSim::kStep) / 9.81;
        last_v = s.velocity;
        const sim::V3 fwd = R.column(2), left = R.column(0);
        const double ground_y = [&] {
            const auto hit = sim::ground_under(ground, s.position);
            return hit ? hit->point.y : 0.0;
        }();
        std::fprintf(out, "%.5f,2,%.4f,%.4f,%.4f,%.5f,%d,%.0f,%.4f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.4f,%.4f,%.4f,"
                          "%.6f,%.6f,%.6f,%.5f,%.4f,%.4f,%.4f,%.4f",
                     t, c.throttle, c.brake, s.clutch, c.steer, s.gear + 1, s.rpm(), sim::length(s.velocity) * 3.6, s.velocity.x,
                     s.velocity.y, s.velocity.z, lv.x, lv.y, lv.z, lw.x, lw.y, lw.z, la.x, la.y, la.z, std::atan2(fwd.x, fwd.z),
                     std::asin(std::clamp(fwd.y, -1.0, 1.0)), std::asin(std::clamp(left.y, -1.0, 1.0)), s.position.y - ground_y,
                     s.boost, s.position.x, s.position.y, s.position.z);
        for (int k = 0; k < 9; ++k)
            for (int w = 0; w < 4; ++w) {
                const sim::WheelState& h = s.wheels[size_t(w)];
                const sim::AxleSpec& axle = w < 2 ? spec.front : spec.rear;
                const double v[] = {std::hypot(h.peak_x, h.peak_y), h.load, h.omega, h.travel + axle.bumpstop_dn, h.fx, h.fy,
                                    h.slip_angle, h.slip_ratio, h.camber};
                std::fprintf(out, ",%.5g", v[k]);
            }
        std::fprintf(out, "\n");
    }
    std::fclose(out);
    std::printf("reference: %s\n", opt.out.c_str());
    return 0;
}

} // namespace openac::app
