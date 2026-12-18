#include "drive_check.h"

#include "car_files.h"
#include "openac/formats/ac/kn5.h"
#include "openac/formats/ac/track.h"
#include "openac/hud/lap_timer.h"
#include "openac/race/race.h"
#include "openac/race/start.h"
#include "openac/sim/field.h"
#include "openac/sim/start_place.h"
#include "openac/sim/wet_grip.h"
#include "openac/sim/wind.h"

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
    car.set_wet(opt.wetness, opt.water);
    const sim::CarLimits limits(car.spec());
    sim::PaceOptions pace_options;
    pace_options.strength = opt.strength;
    pace_options.grip = sim::wet_step(sim::wet_grip(car.spec(), opt.wetness, opt.water));
    pace_options.kerb = sim::wet_step(sim::wet_grip(car.spec(), opt.wetness, opt.water, true));
    const sim::Pace pace = sim::make_pace(limits, *road.line, pace_options);
    sim::Driver driver(*road.line, limits, pace);
    const sim::LinePoint from = road.line->at(0);
    sim::V3 at = from.position, way = from.forward;
    for (const ac::TrackPlace& p : road.places)
        if (p.name == "AC_START_0") at = {p.position()[0], p.position()[1], p.position()[2]}, way = {p.forward()[0], 0, p.forward()[2]};
    if (const auto hit = sim::ground_under(*road.ground, at)) at = hit->point; // (as Drive::reset)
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
    const sim::Wind wind{sim::ms_of(opt.wind), opt.wind_heading};
    for (double now = 0; now < most; ++steps) { // (a clock of its own: a car put back begins its own anew)
        car.set_wind(wind.at(now));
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

// Each hit's last seconds, the two cars side by side (--trace).
class HitStory {
public:
    HitStory(const sim::RacingLine& line, const std::vector<std::string>& names, size_t frames) : line_(line), names_(names), keep_(frames) {}

    void frame(const sim::Field& field, const std::vector<sim::Footprint>& prints, double now) {
        const size_t n = field.size();
        was_.resize(n), had_.resize(n);
        for (size_t i = 0; i < n; ++i) {
            const sim::Driver& d = field.driver(i);
            if (was_[i].size() > keep_) was_[i].erase(was_[i].begin());
            const char does = d.doing() != sim::Driver::Doing::Racing ? 'L' : d.follows() ? 'f' : ' ';
            const sim::CarState& s = field.car(i).state();
            Was w{d.along(), d.off_line(), d.aim(), field.car(i).forward_speed(), s.velocity.y, d.passing(), does};
            for (size_t k = 0; k < 4; ++k) w.load[k] = s.wheels[k].load, w.travel[k] = s.wheels[k].travel;
            w.body = s.body_touching ? s.body_point.y - s.position.y : -9;
            was_[i].push_back(w);
        }
        // One thrown up: what it did before.
        flew_.resize(n, -1e9), back_.resize(n);
        for (size_t i = 0; i < n; ++i)
            if (was_[i].back().up > 3 && now - flew_[i] > 5) flew_[i] = now, tell_flight(i, now, "thrown up", 24, 1);
        // One put back: what it did before it stuck.
        for (size_t i = 0; i < n; ++i)
            if (field.put_back(i) != back_[i]) back_[i] = field.put_back(i), tell_flight(i, now, "put back", was_[i].size(), 18);
        for (size_t i = 0; i < n; ++i)
            for (size_t k = i + 1; k < n; ++k)
                if (field.hits(i) != had_[i] && field.hits(k) != had_[k] && sim::apart(prints[i], prints[k]) < 0.6) tell(i, k, now);
        for (size_t i = 0; i < n; ++i) had_[i] = field.hits(i);
    }

private:
    struct Was {
        double along, off, aim, speed, up;
        int side;
        char does; // L: lost, f: follows
        double load[4] = {}, travel[4] = {}; // N; m
        double body = -9; // m above the center of gravity where the body touches (-9: it does not)
    };

    void tell(size_t i, size_t k, double now) const {
        const double along = was_[i].back().along;
        const sim::LinePoint p = line_.at(along);
        std::printf("%.1f s, %.0f m, road %.1f + %.1f, bend %.4f: %zu %s and %zu %s\n", now, along, p.left, p.right, p.bend, i + 1, names_[i % names_.size()].c_str(), k + 1,
                    names_[k % names_.size()].c_str());
        for (size_t s = 0; s < was_[i].size(); s += 5) {
            const Was &a = was_[i][s], &b = was_[k][s];
            std::printf("  %5.2f  %6.1f m  off %5.2f to %5.2f  %5.1f m/s %+d%c | %+6.1f m  off %5.2f to %5.2f  %5.1f m/s %+d%c\n", -double(was_[i].size() - 1 - s) / 36, a.along, a.off, a.aim,
                        a.speed, a.side, a.does, b.along - a.along, b.off, b.aim, b.speed, b.side, b.does);
        }
    }

    void tell_flight(size_t i, double now, const char* what, size_t frames, size_t every) const {
        const double along = was_[i].size() > 1 ? was_[i][was_[i].size() - 2].along : was_[i].back().along;
        const sim::LinePoint p = line_.at(along);
        std::printf("%.1f s, %.0f m, road %.1f + %.1f, bend %.4f: %zu %s %s\n", now, along, p.left, p.right, p.bend, i + 1, names_[i % names_.size()].c_str(), what);
        for (size_t s = was_[i].size() > frames ? was_[i].size() - frames : 0; s < was_[i].size(); s += every) {
            const Was& a = was_[i][s];
            std::printf("  %5.2f  %6.1f m  off %5.2f to %5.2f  %5.1f m/s  up %5.2f m/s %+d%c  loads %5.0f %5.0f %5.0f %5.0f  travel %5.3f %5.3f %5.3f %5.3f  body %5.2f\n",
                        -double(was_[i].size() - 1 - s) / 36, a.along, a.off, a.aim, a.speed, a.up, a.side, a.does, a.load[0], a.load[1], a.load[2], a.load[3],
                        a.travel[0], a.travel[1], a.travel[2], a.travel[3], a.body);
        }
    }

    const sim::RacingLine& line_;
    const std::vector<std::string>& names_;
    size_t keep_;
    std::vector<double> flew_;
    std::vector<int> back_;
    std::vector<std::vector<Was>> was_;
    std::vector<int> had_;
};

// The grid's places filled with the cars, all driving `laps` of the line at once. The cars not clean: put back, or less than
// half a lap on.
constexpr double kFlies = 3; // m/s up: a car thrown into the air (a kerb's or a crest's lift is less)

int run_together(const Road& road, const DriveCheckOptions& opt) {
    sim::Field field(*road.line, *road.ground, int(std::clamp(std::thread::hardware_concurrency(), 2u, 8u)) - 1, opt.strength);
    std::vector<std::shared_ptr<const sim::CarSpec>> specs;
    std::vector<std::string> names;
    for (const std::string& folder : opt.cars)
        if (const auto files = sim::car_data_files(folder)) {
            names.push_back(base_name(folder));
            auto spec = std::make_shared<sim::CarSpec>(sim::read_car_spec(*files, names.back()));
            sim::read_car_hull(*spec, folder), specs.push_back(std::move(spec));
        }
    if (specs.empty()) return 0;
    for (int n = 0;; ++n) {
        const std::string name = "AC_START_" + std::to_string(n);
        const auto p = std::find_if(road.places.begin(), road.places.end(), [&](const ac::TrackPlace& q) { return q.name == name; });
        if (p == road.places.end()) break;
        sim::V3 at{p->position()[0], p->position()[1], p->position()[2]};
        if (const auto hit = sim::ground_under(*road.ground, at)) at = hit->point;
        field.add(specs[size_t(n) % specs.size()], at, {p->forward()[0], 0, p->forward()[2]});
    }
    field.set_wet(opt.wetness, opt.water);
    // A race of the laps, from the lights; until they go out the cars stand.
    field.reset(1e9, opt.seed);
    const size_t n = field.size();
    const double length = road.line->length(), start = race::start_along(*road.line, road.places);
    race::Race race({opt.laps, n, length, 1});
    race.restart(opt.seed);
    std::vector<double> round(n);
    std::vector<double> way(n), last(n), deepest(n), rose(n), rose_at(n); // m/s up at most, and where along the line
    std::vector<sim::Footprint> prints(n);
    std::vector<int> passes(n);
    std::vector<std::vector<char>> leads(n, std::vector<char>(n)); // whether one is ahead of another, 6 m apart since
    for (size_t i = 0; i < n; ++i) last[i] = field.driver(i).along(), way[i] = road.line->loop() ? std::remainder(last[i] - last[0], road.line->length()) : last[i] - last[0];
    for (size_t i = 0; i < n; ++i)
        for (size_t k = 0; k < n; ++k) leads[i][k] = way[i] > way[k];
    HitStory story{*road.line, names, size_t(opt.trace * 36)};
    double now = 0, work = 0;
    long frames = 0;
    const int steps = 14; // (a frame at 36 a second)
    const double most = 12 * 60.0 * opt.laps + 60;
    // The start: how the cars spread across the road in its first seconds (each car's distance off the line; one in file:
    // another within 25 m ahead of it, less than 1.5 m across from it).
    double green = -1;
    const double looks[] = {2, 4, 6, 8, 11, 15};
    size_t looked = 0;
    const auto look_at_start = [&](double since) {
        int on_line = 0, in_file = 0;
        double lo = 1e9, hi = -1e9, left = 0, right = 0;
        for (size_t i = 0; i < n; ++i) {
            const double off = field.driver(i).off_line();
            on_line += std::fabs(off) < 1, lo = std::min(lo, off), hi = std::max(hi, off);
            for (size_t k = 0; k < n; ++k) {
                const double ahead = road.line->loop() ? std::remainder(field.driver(k).along() - field.driver(i).along(), length)
                                                       : field.driver(k).along() - field.driver(i).along();
                if (k != i && ahead > 0 && ahead < 25 && std::fabs(field.driver(k).off_line() - off) < 1.5) {
                    ++in_file;
                    break;
                }
            }
        }
        const sim::LinePoint p = road.line->at(field.driver(race.order().empty() ? 0 : race.order()[0]).along());
        left = p.left, right = p.right;
        std::printf("start +%2.0f s: across %4.1f to %4.1f m of the line (the road at the leader %.1f right to %.1f left); within 1 m of the line %2d, in file %2d of %zu\n",
                    since, lo, hi, -right, left, on_line, in_file, n);
    };
    const sim::Wind wind{sim::ms_of(opt.wind), opt.wind_heading};
    for (double first = 0; (road.line->loop() || first < opt.laps * road.line->length()) && now < most; ++frames) {
        field.set_wind(wind.at(now));
        field.start(steps, nullptr), field.finish();
        now += steps * sim::CarSim::kStep, work += field.work();
        if (road.line->loop()) {
            for (size_t i = 0; i < n; ++i) round[i] = std::fmod(std::fmod(field.driver(i).along() - start, length) + length, length);
            const bool was = race.started();
            race.step(steps * sim::CarSim::kStep, round);
            if (race.phase() == race::Phase::Lights) field.ready();
            if (race.started() && !was) field.go(), green = now;
            if (green >= 0 && looked < std::size(looks) && now - green >= looks[looked]) look_at_start(looks[looked++]);
            if (race.won() && std::all_of(race.order().begin(), race.order().end(), [&](size_t i) { return race.car(i).finished; })) break;
        } else if (now > 5) {
            field.go();
        }
        for (size_t i = 0; i < n; ++i) {
            const double on = field.driver(i).along() - last[i];
            way[i] += road.line->loop() ? std::remainder(on, road.line->length()) : on, last[i] = field.driver(i).along();
            first = std::max(first, way[i]);
        }
        for (size_t i = 0; i < n; ++i)
            for (size_t k = 0; k < n; ++k)
                if (way[i] > way[k] + 6 && !leads[i][k]) leads[i][k] = 1, leads[k][i] = 0, ++passes[i];
        for (size_t i = 0; i < n; ++i) sim::footprint(field.car(i), prints[i]);
        for (size_t i = 0; i < n; ++i)
            if (const double up = field.car(i).state().velocity.y; up > rose[i]) rose[i] = up, rose_at[i] = field.driver(i).along();
        if (opt.trace > 0) story.frame(field, prints, now);
        for (size_t i = 0; i < n; ++i)
            for (size_t k = 0; k < i; ++k) { // the deepest one was in another
                const sim::V3 d = field.car(i).state().position - field.car(k).state().position;
                if (std::hypot(d.x, d.z) > 8 || std::fabs(d.y) > 2) continue;
                const double in = -sim::apart(prints[i], prints[k]);
                deepest[i] = std::max(deepest[i], in), deepest[k] = std::max(deepest[k], in);
            }
    }
    int bad = 0;
    double all = 0;
    int passed = 0, defended = 0, flew = 0;
    for (size_t i = 0; i < n; ++i) {
        const bool ok = field.put_back(i) == 0 && way[i] > road.line->length() / 2;
        bad += !ok, all += field.hits(i), passed += passes[i], defended += field.driver(i).defended(), flew += rose[i] > kFlies;
        std::printf("%2zu %-36s %s %5.2f laps  passed %2d  mistakes %2d  put back %d  hit %d times, at most %.1f m/s  %.2f m into another  rose %.1f m/s at %.0f m\n", i + 1, names[i % names.size()].c_str(), ok ? "ok  " : "FAIL", way[i] / road.line->length(), passes[i], field.driver(i).whims().mistakes,
                    field.put_back(i), field.hits(i), field.hardest(i), deepest[i], rose[i], rose_at[i]);
    }
    if (race.won()) {
        std::printf("the race, %d laps:\n", opt.laps);
        for (size_t p = 0; p < n; ++p) {
            const size_t i = race.order()[p];
            const race::Car& c = race.car(i);
            int down = 0;
            const double gap = p > 0 ? race.gap(i, race.order()[p - 1], down) : 0;
            std::printf("  P%-2zu %2zu %-36s %s  best %s  %s\n", p + 1, i + 1, names[i % names.size()].c_str(),
                        c.finished ? hud::lap_time_text(c.finish).c_str() : "  (on track)", hud::lap_time_text(c.best).c_str(),
                        p == 0 ? "" : down > 0 ? ("+" + std::to_string(down) + " lap" + (down > 1 ? "s" : "")).c_str() : ("+" + std::to_string(gap).substr(0, 5)).c_str());
        }
    }
    std::printf("%zu cars together for %.0f s, %d not clean, %d passes, %d defenses, %.0f hits, %d flew; %.2f ms of physics a frame\n", n, now, bad, passed, defended, all / 2, flew, work / double(std::max(frames, 1L)) * 1e3);
    return bad;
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
        std::printf("%.0f m%s, %zu timing lines; the road wider than the AI file's edges along %.0f m (up to %.1f m more), brought in to a rail or wall along %.0f m\n", road->line->length(),
                    road->line->loop() ? "" : " from end to end", hud::timing_gates(road->places).size(), road->line->widened(), road->line->widest(), road->line->narrowed());
        if (opt.together) {
            failed += run_together(*road, opt);
            continue;
        }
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
