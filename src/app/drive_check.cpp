#include "drive_check.h"

#include "car_files.h"
#include "openac/formats/ac/kn5.h"
#include "openac/formats/ac/track.h"
#include "openac/hud/lap_timer.h"
#include "openac/sim/driver.h"

#include "base/file.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <thread>

namespace openac::app {

namespace {

struct Road {
    std::unique_ptr<sim::TrackCollision> ground;
    std::vector<ac::TrackPlace> places;
    std::optional<ac::AiLine> file;
    std::optional<sim::RacingLine> line;
};

std::optional<Road> read_road(const ac::TrackLayout& layout) {
    std::vector<sim::Surface> surfaces;
    for (const std::string& f : {layout.root + "/../../../system/data/surfaces.ini", layout.data_dir() + "/surfaces.ini"})
        if (const auto text = gt3r::read_host_file(f)) sim::read_surfaces(std::string(text->begin(), text->end()), surfaces);
    Road r;
    r.ground = std::make_unique<sim::TrackCollision>(surfaces);
    std::vector<std::string> notes;
    for (const ac::TrackLayout::Model& m : layout.models) {
        const auto bytes = gt3r::read_host_file(layout.root + "/" + m.file);
        if (!bytes) continue;
        try {
            const ac::Kn5 model = ac::Kn5::parse(*bytes, false);
            r.ground->add_model(model, {m.position[0], m.position[1], m.position[2]}, notes);
            const auto places = ac::track_places(model);
            r.places.insert(r.places.end(), places.begin(), places.end());
        } catch (const std::exception& e) {
            std::printf("note: %s: %s\n", m.file.c_str(), e.what());
        }
    }
    r.ground->build();
    r.file = ac::read_ai_line(layout);
    if (r.file) r.line = sim::RacingLine::make(*r.file, r.ground.get());
    return r.line ? std::optional<Road>(std::move(r)) : std::nullopt;
}

struct Result {
    std::string text;
    bool clean = false;
};

Result run(const Road& road, const std::string& folder, const DriveCheckOptions& opt) {
    Result out;
    char line[400];
    const std::string name = base_name(folder);
    const auto files = sim::car_data_files(folder);
    if (!files) {
        std::snprintf(line, sizeof line, "%-36s no data", name.c_str());
        return {line, true};
    }
    sim::CarSim car(sim::read_car_spec(*files, name), *road.ground);
    const sim::CarLimits limits(car.spec());
    const sim::Pace pace = sim::make_pace(limits, *road.line);
    sim::Driver driver(*road.line, limits, pace);
    const sim::LinePoint from = road.line->at(0);
    sim::V3 at = from.position, way = from.forward;
    for (const ac::TrackPlace& p : road.places)
        if (p.name == "AC_START_0") at = {p.position()[0], p.position()[1], p.position()[2]}, way = {p.forward()[0], 0, p.forward()[2]};
    if (const auto hit = road.ground->cast(at + sim::V3{0, 3, 0}, {0, -1, 0}, 10)) at = hit->point; // (as Drive::reset)
    car.place(at, way);
    driver.placed(car);
    hud::LapTimer timer(hud::timing_gates(road.places), &*road.file);
    // Off: all four wheels off the track, as a stretch of time. Its place is where the first began.
    int offs = 0, later = 0, put_back = 0, hits = 0;
    double off_time = 0, first_off = -1, worst = 0, next = 0, clear = 1, rms = 0, first_speed = 0;
    long steps = 0;
    const double most = (pace.lap * 1.6 + 30) * opt.laps + 60;
    std::array<bool, 4> wheel_off{};
    double end = most;
    const auto begun = std::chrono::steady_clock::now();
    for (double now = 0; now < most; ++steps) { // (a clock of its own: a car put back begins its own anew)
        car.step(driver.step(car));
        now += sim::CarSim::kStep;
        const sim::CarState& s = car.state();
        int off = 0;
        for (size_t i = 0; i < 4; ++i) {
            if (s.wheels[i].contact && s.wheels[i].surface >= 0) wheel_off[i] = !road.ground->surface(s.wheels[i].surface).valid_track;
            off += wheel_off[i];
        }
        timer.step(now, s.position.x, s.position.z, off);
        if (off == 4) {
            if (clear > 0.5) {
                ++offs, later += timer.state().laps.size() >= 1;
                if (first_off < 0) first_off = driver.along(), first_speed = car.forward_speed();
            }
            off_time += sim::CarSim::kStep, clear = 0;
        } else clear += sim::CarSim::kStep;
        if (s.impact > 2) ++hits;
        car.clear_impact();
        worst = std::max(worst, std::fabs(driver.off_line())), rms += driver.off_line() * driver.off_line();
        if (driver.stuck()) {
            const sim::LinePoint p = road.line->at(driver.along());
            car.place(p.position, p.forward), driver.placed(car), ++put_back;
            if (put_back > 5) break;
        }
        if (opt.trace > 0 && now >= next) {
            next += opt.trace;
            const double al = driver.along();
            const sim::LinePoint p = road.line->at(al);
            std::printf("%7.2f s %6.0f m  %6.1f km/h of %6.1f  off %5.2f  bend %7.4f bank %5.1f crest %7.4f  gear %d %5.0f rpm  gas %.2f brake %.2f steer %5.2f  slip F %5.2f R %5.2f  x %5.2f %5.2f  turn %5.2f  %s off %d %s\n",
                        now, al, car.forward_speed() * 3.6, road.line->value(pace.speed, al) * 3.6, driver.off_line(), p.bend, p.bank * 57.3, p.crest, s.gear, s.rpm(),
                        driver.controls().throttle, driver.controls().brake, driver.controls().steer, s.wheels[0].peak_y, s.wheels[2].peak_y, s.wheels[0].peak_x, s.wheels[2].peak_x, s.angular_velocity.y,
                        s.wheels[0].surface >= 0 ? road.ground->surface(s.wheels[0].surface).key.c_str() : "air", off,
                        driver.doing() == sim::Driver::Doing::Racing ? "" : driver.doing() == sim::Driver::Doing::Returning ? "returning" : "reversing");
        }
        if (int(timer.state().laps.size()) >= opt.laps || (!road.line->loop() && driver.along() > road.line->length() - 15)) {
            end = now;
            break;
        }
    }
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count();
    const auto& laps = timer.state().laps;
    const double best = timer.state().session_best ? timer.state().session_best->time : 0;
    const bool done = int(laps.size()) >= opt.laps || (!road.line->loop() && end < most);
    out.clean = done && offs == 0 && put_back == 0;
    std::snprintf(line, sizeof line, "%-36s %s laps %zu best %9s  pace %9s  offs %2d (%4.1f s; after a lap %d)  put back %d  hits %2d  off line %.2f rms %5.2f most  %4.1f us a step",
                  name.c_str(), out.clean ? "ok  " : "FAIL", laps.size(), best > 0 ? hud::lap_time_text(best).c_str() : "-", hud::lap_time_text(pace.lap).c_str(), offs,
                  off_time, later, put_back, hits, std::sqrt(rms / double(std::max(steps, 1L))), worst, wall / double(std::max(steps, 1L)) * 1e6);
    out.text = line;
    if (first_off >= 0) std::snprintf(line, sizeof line, "  first off at %.0f m, %.0f km/h", first_off, first_speed * 3.6), out.text += line;
    return out;
}

} // namespace

int drive_check(const DriveCheckOptions& opt) {
    std::vector<std::string> layouts{opt.layout};
    if (opt.layout.empty())
        if (const auto all = ac::track_layouts(opt.track); !all.empty()) layouts = all;
    int failed = 0, read = 0;
    for (const std::string& name : layouts) {
        const auto layout = ac::track_layout(opt.track, name);
        const auto road = layout ? read_road(*layout) : std::nullopt;
        std::printf("== %s %s: ", base_name(opt.track).c_str(), name.c_str());
        if (!road) {
            std::printf("no models or no AI line\n");
            continue;
        }
        ++read;
        std::printf("%.0f m%s, %zu timing lines\n", road->line->length(), road->line->loop() ? "" : " from end to end", hud::timing_gates(road->places).size());
        std::atomic<size_t> next{0};
        std::mutex print;
        int bad = 0;
        auto work = [&] {
            for (size_t i; (i = next++) < opt.cars.size();) {
                const Result r = run(*road, opt.cars[i], opt);
                const std::lock_guard lock(print);
                std::printf("%s\n", r.text.c_str()), std::fflush(stdout);
                bad += !r.clean;
            }
        };
        std::vector<std::thread> threads;
        for (size_t i = 1; i < std::min<size_t>(opt.cars.size(), std::max(2u, std::thread::hardware_concurrency()) - 1); ++i) threads.emplace_back(work);
        work();
        for (std::thread& t : threads) t.join();
        std::printf("%zu cars, %d not clean\n", opt.cars.size(), bad);
        failed += bad;
    }
    return read ? failed : -1;
}

} // namespace openac::app
