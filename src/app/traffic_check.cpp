#include "traffic_check.h"

#include "openac/formats/ac/kn5.h"
#include "openac/formats/ac/track.h"
#include "openac/formats/traffic_lanes.h"
#include "openac/sim/track_collision.h"
#include "openac/traffic/traffic.h"

#include "base/file.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <exception>
#include <memory>
#include <vector>

namespace openac::app {

namespace {

// The traffic around a player who drives the lanes at 100 km/h (a traffic car of its own, as fast as the bends let it),
// `seconds` at 36 steps a second: every 30 s how many cars, how fast, how many stopped, and the closest two.
void run_traffic(const TrafficLanes& lanes, double seconds) {
    traffic::Traffic t(lanes, {}, 1);
    std::printf("traffic: %d lane ends not joined on go on onto the lane they end on\n", t.ends_carried_on());
    std::printf("traffic: %zu of %zu lane points (%.0f%%) with a lane beside them to change onto; the junctions' signals: "
                "up x forward is the right %d times, the left %d; the oncoming lanes on its side at %d points, the other at %d: "
                "up x forward taken as the %s\n",
                t.points_beside(), t.points(), t.points() ? 100.0 * double(t.points_beside()) / double(t.points()) : 0.0,
                t.handed_votes_right(), t.handed_votes_left(), t.oncoming_cross(), t.oncoming_other(), t.cross_is_right() ? "right" : "left");
    // The most cars each density would want anywhere (a car each of its spacing of lane within 1 km).
    for (const char* density : {"light", "normal", "heavy"}) {
        traffic::Params p;
        p.spacing = traffic::density_spacing(density);
        std::printf("traffic: %s wants at most %d cars\n", density, traffic::Traffic(lanes, p, 1).most_wanted());
    }
    // The player: the longest lane's start.
    int longest = 0;
    for (size_t l = 0; l < lanes.lanes.size(); ++l)
        if (lanes.lanes[l].points.size() > lanes.lanes[size_t(longest)].points.size()) longest = int(l);
    traffic::Params solo = t.params();
    solo.spawn_near = solo.spawn_far = 0;
    traffic::Traffic player(lanes, solo, 2);
    player.place(longest, 0, 27.8f, 27.8f);
    const double dt = 1.0 / 36;
    size_t overlaps = 0, steps = 0, car_steps = 0, signalling = 0;
    double closest = 1e9, closest_all = 1e9, busy = 0, worst_step = 0;
    double lane_speed[4] = {}, lane_count[4] = {}, driver_speed[5] = {}, driver_count[5] = {};
    std::vector<double> step_times;
    for (double time = 0; time < seconds; time += dt) {
        player.step(dt);
        if (player.cars().empty()) {
            std::printf("the player's way ended at %.0f s\n", time);
            break;
        }
        const auto& me = player.cars()[0];
        traffic::Focus f;
        f.position = me.position;
        f.velocity = {me.forward[0] * me.speed, me.forward[1] * me.speed, me.forward[2] * me.speed};
        const auto t0 = std::chrono::steady_clock::now();
        t.step(dt, &f);
        const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        busy += took;
        if (time > 5) worst_step = std::max(worst_step, took), step_times.push_back(took);
        ++steps;
        const auto& cars = t.cars();
        // The closest two cars (centres; under 2 m is one inside another).
        for (size_t i = 0; i < cars.size(); ++i)
            for (size_t k = i + 1; k < cars.size(); ++k) {
                const auto &a = cars[i].position, &b = cars[k].position;
                const double d = std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
                closest = std::min(closest, d), closest_all = std::min(closest_all, d);
                if (d < 2 && overlaps < 5) // (the first few: which lanes, changing or not)
                    std::printf("  %4.0f s: cars %u and %u %.2f m apart: on %s@%d and %s@%d, %s and %s, %.0f and %.0f km/h\n", time,
                                cars[i].id, cars[k].id, d, lanes.lanes[size_t(cars[i].lane)].name.c_str(), cars[i].point,
                                lanes.lanes[size_t(cars[k].lane)].name.c_str(), cars[k].point,
                                cars[i].change_start >= 0 ? "changing" : "in lane", cars[k].change_start >= 0 ? "changing" : "in lane",
                                cars[i].speed * 3.6, cars[k].speed * 3.6);
                overlaps += d < 2;
            }
        car_steps += cars.size();
        for (const auto& c : cars) {
            signalling += c.signal != TrafficLanes::Signal::none;
            // Speeds by lane (the lanes beside it on the fast side: 0 the fast lane) and by driver, past the first minute.
            if (time < 60) continue;
            const int faster = t.lanes_faster(c), slower = t.lanes_slower(c);
            const int by_lane = faster == 0 ? (slower == 0 ? 0 : 1) : (slower > 0 ? 2 : 3), by_driver = std::clamp(c.driver + 1, 0, 4);
            lane_speed[by_lane] += c.speed, lane_count[by_lane] += 1;
            driver_speed[by_driver] += c.speed, driver_count[by_driver] += 1;
        }
        if (std::fmod(time + dt / 2, 30.0) < dt) {
            double mean = 0;
            float slow = 1e9f;
            int stopped = 0;
            for (const auto& c : cars) mean += c.speed, slow = std::min(slow, c.speed), stopped += c.speed < 1;
            if (!cars.empty()) mean /= double(cars.size());
            std::printf("  %4.0f s: the player on %s at %.0f km/h; %zu cars (wanted %d), %.0f km/h on average, slowest %.0f, "
                        "%d stopped; closest two %.1f m apart\n",
                        time, lanes.lanes[size_t(me.lane)].name.c_str(), me.speed * 3.6, cars.size(), t.wanted(), mean * 3.6,
                        cars.empty() ? 0.0 : slow * 3.6, stopped, closest);
            closest = 1e9;
        }
    }
    std::sort(step_times.begin(), step_times.end());
    const double p99 = step_times.empty() ? 0.0 : step_times[size_t(0.99 * double(step_times.size() - 1))];
    std::printf("traffic: %zu steps, %.3f ms a step on average (99%% under %.2f, the most %.2f), %zu with two cars inside each other "
                "(pairs, summed), the closest two %.2f m apart, %.1f%% of car-steps signalling\n",
                steps, steps ? busy * 1000 / double(steps) : 0.0, p99 * 1000, worst_step * 1000, overlaps, closest_all,
                car_steps ? 100.0 * double(signalling) / double(car_steps) : 0.0);
    const double minutes = double(steps) / 36 / 60;
    std::printf("traffic: %zu lane changes, %.1f a minute (%.2f a car a minute)\n", t.lane_changes(), minutes > 0 ? double(t.lane_changes()) / minutes : 0.0,
                car_steps ? double(t.lane_changes()) / (double(car_steps) / 36 / 60) : 0.0);
    const char* lanes_named[4] = {"one lane", "fast lane", "middle lanes", "slow lane"};
    std::printf("traffic: speeds (after the first minute) by lane:");
    for (int k = 0; k < 4; ++k)
        std::printf(" %s %.0f km/h (%.0f%%)%s", lanes_named[k], lane_count[k] ? lane_speed[k] / lane_count[k] * 3.6 : 0.0,
                    car_steps ? 100.0 * lane_count[k] / (lane_count[0] + lane_count[1] + lane_count[2] + lane_count[3] + 1e-9) : 0.0, k < 3 ? "," : "\n");
    const char* drivers_named[5] = {"placed", "slow", "everyday", "brisk", "fast"};
    std::printf("traffic: speeds by driver:");
    for (int k = 1; k < 5; ++k)
        std::printf(" %s %.0f km/h (%.0f%%)%s", drivers_named[k], driver_count[k] ? driver_speed[k] / driver_count[k] * 3.6 : 0.0,
                    100.0 * driver_count[k] / (driver_count[1] + driver_count[2] + driver_count[3] + driver_count[4] + 1e-9), k < 4 ? "," : "\n");
}

} // namespace

int traffic_check(const TrafficCheckOptions& opt) {
    const auto layout = ac::track_layout(opt.track, opt.layout);
    if (!layout) {
        std::printf("no track at %s\n", opt.track.c_str());
        return 1;
    }
    std::string error;
    const auto lanes = opt.lanes.empty() ? read_traffic_lanes(layout->traffic_dirs(), &error) : [&]() -> std::optional<TrafficLanes> {
        const auto bytes = gt3r::read_host_file(opt.lanes);
        if (!bytes) return error = "cannot read " + opt.lanes, std::nullopt;
        return parse_traffic_package(*bytes, &error);
    }();
    if (!lanes) {
        std::printf("no traffic lanes: %s\n", error.c_str());
        return 1;
    }
    size_t points = 0;
    double metres = 0;
    for (const auto& l : lanes->lanes) {
        points += l.points.size();
        for (size_t i = 1; i < l.points.size(); ++i) {
            const auto &a = l.points[i - 1].position, &b = l.points[i].position;
            metres += std::hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]);
        }
    }
    size_t ends = 0;
    for (const auto& j : lanes->junctions) ends += j.lane_end;
    std::printf("lanes: %zu (%zu points, %.0f km), junctions: %zu and %zu lane ends joined on; for %s by %s, version %d\n",
                lanes->lanes.size(), points, metres / 1000, lanes->junctions.size() - ends, ends,
                lanes->track.empty() ? "(no track named)" : lanes->track.c_str(), lanes->author.c_str(), lanes->version);
    if (!lanes->track.empty() && lanes->track != std::string(opt.track.substr(opt.track.find_last_of("/\\") + 1)))
        std::printf("note: the package is for %s\n", lanes->track.c_str());

    // How far each junction jumps: from its point to where it leads.
    std::vector<std::pair<double, size_t>> jumps;
    for (size_t k = 0; k < lanes->junctions.size(); ++k) {
        const auto& j = lanes->junctions[k];
        const auto &a = lanes->lanes[j.from_lane].points[j.from_point].position, &b = lanes->lanes[j.to_lane].points[j.to_point].position;
        jumps.push_back({std::hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]), k});
    }
    std::sort(jumps.rbegin(), jumps.rend());
    for (size_t k = 0; k < std::min<size_t>(jumps.size(), 5); ++k) {
        const auto& j = lanes->junctions[jumps[k].second];
        std::printf("  widest junction %-14s %s@%d -> %s@%d: %.1f m\n", j.name.c_str(), lanes->lanes[j.from_lane].name.c_str(), j.from_point,
                    lanes->lanes[j.to_lane].name.c_str(), j.to_point, jumps[k].first);
    }

    // The road: the layout's physical meshes.
    std::vector<sim::Surface> surfaces;
    for (const std::string& f : {layout->root + "/../../../system/data/surfaces.ini", layout->data_dir() + "/surfaces.ini"})
        if (const auto text = gt3r::read_host_file(f)) sim::read_surfaces(std::string(text->begin(), text->end()), surfaces);
    auto ground = std::make_unique<sim::TrackCollision>(surfaces);
    std::vector<std::string> notes;
    for (const auto& m : layout->models) {
        const auto bytes = gt3r::read_host_file(layout->root + "/" + m.file);
        if (!bytes) continue;
        try {
            ground->add_model(ac::Kn5::parse(*bytes, false), {m.position[0], m.position[1], m.position[2]}, notes);
        } catch (const std::exception& e) {
            std::printf("note: %s: %s\n", m.file.c_str(), e.what());
        }
    }
    ground->build();
    std::printf("road: %zu triangles\n", ground->triangles());

    // Each point's height over what is under it (a ray from 3 m above, 8 m down, walls passed through), and the
    // longest stretch of a lane not on it: from 0 to 1 m above (a lane recorded by driving runs about half a metre up,
    // at the car's middle).
    size_t on_all = 0, missing_all = 0;
    std::vector<double> all_heights;
    for (const auto& l : lanes->lanes) {
        std::vector<double> heights;
        size_t on = 0, missing = 0, off_road = 0;
        double run = 0, worst = 0, worst_at = 0, along = 0;
        for (size_t i = 0; i < l.points.size(); ++i) {
            const auto& p = l.points[i].position;
            if (i > 0) {
                const auto& q = l.points[i - 1].position;
                along += std::hypot(p[0] - q[0], p[2] - q[2]);
            }
            sim::V3 from{p[0], p[1] + 3.0, p[2]};
            std::optional<sim::RayHit> hit;
            for (int tries = 0; tries < 4; ++tries) {
                hit = ground->cast(from, {0, -1, 0}, 8.0 - (p[1] + 3.0 - from.y));
                if (!hit || !ground->surface(hit->surface).wall) break;
                from = hit->point + sim::V3{0, -0.01, 0};
                hit.reset();
            }
            bool good = false;
            if (hit) {
                const double h = p[1] - hit->point.y;
                heights.push_back(h);
                good = h > -0.05 && h < 1.0;
                if (good) ++on;
                if (good && !ground->surface(hit->surface).valid_track) ++off_road;
            } else {
                ++missing;
            }
            if (good) run = 0;
            else if (i > 0) {
                const auto& q = l.points[i - 1].position;
                run += std::hypot(p[0] - q[0], p[2] - q[2]);
                if (run > worst) worst = run, worst_at = along;
            }
        }
        std::sort(heights.begin(), heights.end());
        const double median = heights.empty() ? 0 : heights[heights.size() / 2];
        std::printf("%-20s %6zu pts %s on the road %5.1f%%, none under %4.1f%%, off valid track %4.1f%%, height %+.2f m",
                    l.name.c_str(), l.points.size(), l.loop ? "loop" : "    ", 100.0 * on / l.points.size(),
                    100.0 * missing / l.points.size(), 100.0 * off_road / l.points.size(), median);
        if (worst > 0) std::printf(", longest off %.0f m at %.0f m", worst, worst_at);
        std::printf("\n");
        on_all += on, missing_all += missing;
        all_heights.insert(all_heights.end(), heights.begin(), heights.end());
    }
    std::sort(all_heights.begin(), all_heights.end());
    auto pct = [&](double f) { return all_heights.empty() ? 0.0 : all_heights[size_t(f * (all_heights.size() - 1))]; };
    std::printf("all: on the road %.1f%%, none under %.1f%%; heights 5%% %+.2f, median %+.2f, 95%% %+.2f m\n", 100.0 * on_all / points,
                100.0 * missing_all / points, pct(0.05), pct(0.5), pct(0.95));
    if (opt.seconds > 0) run_traffic(*lanes, opt.seconds);
    return 0;
}

} // namespace openac::app
