#include "openac/traffic/traffic.h"

#include <algorithm>
#include <cmath>

namespace openac::traffic {

namespace {

constexpr float kGravity = 9.80665f;
constexpr float kCell = 100; // m, the grid's cells

float distance(const std::array<float, 3>& a, const std::array<float, 3>& b) {
    return std::hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]);
}

} // namespace

std::vector<std::string> default_cars(const std::function<bool(const std::string&)>& has) {
    std::vector<std::string> out;
    for (const char* k : {"ks_toyota_ae86", "ks_mazda_miata", "ks_toyota_gt86", "ks_nissan_370z", "ks_audi_a1s1", "abarth500",
                          "ks_maserati_quattroporte", "ks_porsche_cayenne"})
        if (out.size() < 4 && has(k)) out.push_back(k);
    return out;
}

float density_spacing(const std::string& name) { return name == "light" ? 240.f : name == "heavy" ? 60.f : 120.f; }

Traffic::Traffic(const TrafficLanes& lanes, Params params, uint32_t seed)
    : lanes_(lanes), params_(params), rng_(0x9E3779B97F4A7C15ull ^ (uint64_t(seed) * 0xD1B54A32D192ED03ull)) {
    for (size_t l = 0; l < lanes.lanes.size(); ++l) {
        const auto& lane = lanes.lanes[l];
        const int first = int(points_.size());
        lane_first_.push_back(first);
        const int n = int(lane.points.size());
        for (int i = 0; i < n; ++i) {
            Point p;
            p.position = lane.points[i].position;
            p.camber = lane.points[i].camber;
            p.lane = int(l), p.index = i;
            p.prev = i > 0 ? first + i - 1 : (lane.loop ? first + n - 1 : -1);
            p.next = i + 1 < n ? first + i + 1 : (lane.loop ? first : -1);
            points_.push_back(p);
        }
        // The bend: the curvature (1 / radius) averaged over the 5 points either side, within the lane.
        for (int i = 0; i < n; ++i) {
            double sum = 0;
            int count = 0;
            for (int k = std::max(0, i - 5); k <= std::min(n - 1, i + 5); ++k)
                sum += 1.0 / std::max(lane.points[k].radius, 1.0f), ++count;
            const double radius = count > 0 ? count / sum : 1000.0;
            points_[first + i].bend_speed = float(std::min(std::sqrt(kGravity * params_.cornering * radius), 100.0));
        }
    }
    // Junctions, by the point they leave from (a lane's joined end as one taken always).
    std::vector<int> order(lanes.junctions.size());
    for (size_t k = 0; k < order.size(); ++k) order[k] = int(k);
    auto from_of = [&](int k) { return lane_first_[lanes.junctions[k].from_lane] + lanes.junctions[k].from_point; };
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return from_of(a) < from_of(b); });
    for (int k : order) {
        const auto& j = lanes.junctions[k];
        Point& from = points_[from_of(k)];
        if (from.first_branch < 0) from.first_branch = int(branches_.size());
        ++from.branches;
        branches_.push_back({lane_first_[j.to_lane] + j.to_point, j.lane_end ? 1.0f : j.chance, k});
    }

    // The grid.
    if (!points_.empty()) {
        float x0 = points_[0].position[0], x1 = x0, z0 = points_[0].position[2], z1 = z0;
        for (const Point& p : points_)
            x0 = std::min(x0, p.position[0]), x1 = std::max(x1, p.position[0]), z0 = std::min(z0, p.position[2]),
            z1 = std::max(z1, p.position[2]);
        grid_x0_ = x0, grid_z0_ = z0;
        grid_w_ = int((x1 - x0) / kCell) + 1, grid_h_ = int((z1 - z0) / kCell) + 1;
        std::vector<int> count(size_t(grid_w_) * grid_h_ + 1, 0);
        auto cell_of = [&](const Point& p) {
            return size_t(int((p.position[2] - z0) / kCell)) * grid_w_ + size_t(int((p.position[0] - x0) / kCell));
        };
        for (const Point& p : points_) ++count[cell_of(p) + 1];
        for (size_t c = 1; c < count.size(); ++c) count[c] += count[c - 1];
        cell_first_ = count;
        cell_points_.assign(points_.size(), 0);
        for (size_t i = 0; i < points_.size(); ++i) cell_points_[size_t(count[cell_of(points_[i])]++)] = int(i);
    }
    heading_first_.assign(points_.size(), -1);

    // A lane that ends on another going its way (within 2 m, its heading within 45 degrees) but isn't joined on: it
    // goes on onto that lane, from its first point ahead (on SRP's package lane 2 on 18, 10 on 12, j24 on j5, and
    // two no junction leads to).
    for (size_t l = 0; l < lane_first_.size() && !cell_first_.empty(); ++l) {
        const int last = lane_first_[l] + int(lanes.lanes[l].points.size()) - 1;
        Point& end = points_[size_t(last)];
        if (end.next >= 0 || end.branches > 0 || end.prev < 0) continue;
        const auto& before = points_[size_t(end.prev)].position;
        std::array<float, 3> dir{end.position[0] - before[0], end.position[1] - before[1], end.position[2] - before[2]};
        const float dl = std::hypot(dir[0], dir[1], dir[2]);
        if (dl <= 0) continue;
        for (float& v : dir) v /= dl;
        int best = -1;
        float best_d = 2;
        const int gx = int((end.position[0] - grid_x0_) / kCell), gz = int((end.position[2] - grid_z0_) / kCell);
        for (int z = std::max(gz - 1, 0); z <= std::min(gz + 1, grid_h_ - 1); ++z)
            for (int x = std::max(gx - 1, 0); x <= std::min(gx + 1, grid_w_ - 1); ++x) {
                const size_t cell = size_t(z) * grid_w_ + x;
                for (int k = cell_first_[cell]; k < cell_first_[cell + 1]; ++k) {
                    const int i = cell_points_[size_t(k)];
                    const Point& p = points_[size_t(i)];
                    if (p.lane == int(l) || p.next < 0) continue;
                    const float d = distance(p.position, end.position);
                    if (d >= best_d) continue;
                    const auto& q = points_[size_t(p.next)].position;
                    const float qx = q[0] - p.position[0], qy = q[1] - p.position[1], qz = q[2] - p.position[2];
                    const float ql = std::hypot(qx, qy, qz);
                    if (ql > 0 && (qx * dir[0] + qy * dir[1] + qz * dir[2]) / ql > 0.7f) best = i, best_d = d;
                }
            }
        if (best < 0) continue;
        // Its first point ahead of the end.
        for (int n = 0; n < 8 && points_[size_t(best)].next >= 0; ++n) {
            const auto& p = points_[size_t(best)].position;
            if ((p[0] - end.position[0]) * dir[0] + (p[1] - end.position[1]) * dir[1] + (p[2] - end.position[2]) * dir[2] > 0.1f) break;
            best = points_[size_t(best)].next;
        }
        end.next = best;
        ++ends_carried_on_;
    }

    double total = 0;
    for (const Point& p : points_)
        if (p.next >= 0) total += distance(p.position, points_[p.next].position);
    if (!points_.empty()) step_ = total / double(points_.size());
}

float Traffic::roll() {
    rng_ ^= rng_ >> 12, rng_ ^= rng_ << 25, rng_ ^= rng_ >> 27;
    return float((rng_ * 0x2545F4914F6CDD1Dull) >> 40) / float(1 << 24);
}

uint32_t Traffic::place(int lane, int point, float speed, float top) {
    Car c;
    c.id = next_id_++;
    c.kind = int(roll() * 1e6f);
    c.top_speed = top > 0 ? top : params_.top_speed * (1 - params_.speed_spread / 2 + params_.speed_spread * roll());
    c.speed = speed;
    c.way.push_back({lane_first_[lane] + point, 0, -1, false});
    plan(c);
    pose(c);
    cars_.push_back(std::move(c));
    return cars_.back().id;
}

void Traffic::bump(uint32_t id, float speed, bool stop) {
    for (Car& c : cars_)
        if (c.id == id) {
            c.speed = std::max(speed, 0.0f);
            if (stop && c.hold_until <= time_) c.hold_until = time_ + 1 + 2 * double(roll());
            return;
        }
}

void Traffic::plan(Car& c) {
    while (!c.way.empty() && c.way.back().odometer < c.odometer + params_.look_ahead) {
        Car::Step& last = c.way.back();
        const Point& p = points_[last.point];
        int next = p.next;
        for (int b = 0; b < p.branches; ++b) {
            const Branch& br = branches_[p.first_branch + b];
            const bool taken = roll() < br.chance;
            last.junction = br.junction, last.taken = taken;
            if (taken) {
                next = br.to;
                break;
            }
        }
        if (next < 0) break; // the lane ends
        c.way.push_back({next, last.odometer + distance(p.position, points_[next].position), -1, false});
    }
}

float Traffic::bend_brake(const Car& c) const {
    // The braking that brings it down to each bend's speed by the time it is there; the most of them.
    float most = 0;
    const double v2 = double(c.speed) * c.speed;
    for (size_t k = 1; k < c.way.size(); ++k) {
        const double d = c.way[k].odometer - c.odometer;
        if (d > params_.look_ahead) break;
        const double vb = points_[c.way[k].point].bend_speed;
        if (vb * vb < v2) most = std::max(most, float((v2 - vb * vb) / (2 * std::max(d, 1.0))));
    }
    return most;
}

double Traffic::gap_ahead(const Car& c, float& leader_speed) const {
    double best = 1e9;
    for (size_t k = 1; k < c.way.size(); ++k) {
        const double d = c.way[k].odometer - c.odometer;
        if (d > params_.look_ahead) break;
        for (int i = heading_first_[c.way[k].point]; i >= 0; i = heading_next_[size_t(i)]) {
            const Car& o = cars_[size_t(i)];
            if (&o == &c) continue;
            const double ahead = d - (o.way[1].odometer - o.odometer); // where it is along this car's way
            if (ahead <= 0) continue;
            const double gap = ahead - params_.car_length;
            if (gap < best) best = gap, leader_speed = o.speed;
        }
    }
    // Cars of other lanes on its way: lanes run together before a junction joins them, or two lanes come into one.
    // A car within 2.5 m across this car's way ahead, heading along it, is ahead of it there. The player's car within
    // 2.2 m, any way it faces.
    const double reach = std::min<double>(params_.look_ahead, best + params_.car_length);
    for (size_t n = 0; n <= cars_.size(); ++n) {
        const bool player = n == cars_.size();
        if (player && !player_) break;
        Car stand_in;
        if (player) {
            stand_in.position = player_at_;
            stand_in.way.resize(2);
        }
        const Car& o = player ? stand_in : cars_[n];
        if (&o == &c || o.way.size() < 2) continue;
        const float dx = o.position[0] - c.position[0], dy = o.position[1] - c.position[1], dz = o.position[2] - c.position[2];
        if (dx * c.forward[0] + dy * c.forward[1] + dz * c.forward[2] < -params_.car_length) continue; // behind
        if (dx * dx + dy * dy + dz * dz > (reach + 10) * (reach + 10)) continue;
        // The nearest step of the way (each 2nd point, then those either side).
        size_t near = 0;
        float near_d = 1e30f;
        for (size_t k = 0; k < c.way.size(); k += 2) {
            if (c.way[k].odometer - c.odometer > reach + 5) break;
            const float d = distance(points_[c.way[k].point].position, o.position);
            if (d < near_d) near_d = d, near = k;
        }
        if (near_d > 10) continue;
        for (size_t k = near > 2 ? near - 2 : 0; k + 1 < c.way.size() && k <= near + 2; ++k) {
            const auto& a = points_[c.way[k].point].position;
            const auto& b = points_[c.way[k + 1].point].position;
            const float sx = b[0] - a[0], sy = b[1] - a[1], sz = b[2] - a[2], len2 = sx * sx + sy * sy + sz * sz;
            if (len2 < 1e-6f) continue;
            const float u = ((o.position[0] - a[0]) * sx + (o.position[1] - a[1]) * sy + (o.position[2] - a[2]) * sz) / len2;
            if (u < 0 || u > 1) continue;
            const float px = a[0] + sx * u - o.position[0], py = a[1] + sy * u - o.position[1], pz = a[2] + sz * u - o.position[2];
            const float across = player ? 2.2f : 2.5f;
            if (px * px + py * py + pz * pz > across * across) continue;
            const float len = std::sqrt(len2);
            float speed = o.speed;
            if (player) { // its speed along this way
                speed = std::max(0.0f, (player_velocity_[0] * sx + player_velocity_[1] * sy + player_velocity_[2] * sz) / len);
            } else if ((o.forward[0] * sx + o.forward[1] * sy + o.forward[2] * sz) / len < 0.5f) {
                continue; // across or against it
            }
            const double ahead = c.way[k].odometer + u * (c.way[k + 1].odometer - c.way[k].odometer) - c.odometer;
            if (ahead > 0 && ahead - params_.car_length < best) best = ahead - params_.car_length, leader_speed = speed;
            break;
        }
    }
    return best;
}

void Traffic::pose(Car& c) const {
    const int i1 = c.way[0].point;
    const Point& p1 = points_[i1];
    c.lane = p1.lane, c.point = p1.index;
    if (c.way.size() < 2) {
        c.position = p1.position, c.camber = p1.camber;
        return;
    }
    const Point& p2 = points_[c.way[1].point];
    const Point& p0 = points_[p1.prev >= 0 ? p1.prev : i1];
    const Point& p3 = c.way.size() > 2 ? points_[c.way[2].point] : p2;
    const double len = c.way[1].odometer - c.way[0].odometer;
    const float t = len > 0 ? float(std::clamp((c.odometer - c.way[0].odometer) / len, 0.0, 1.0)) : 0.0f;
    // A cubic through p1 and p2 whose ends lean towards p0 and p3, scaled by the steps' lengths (a long junction step
    // between short ones doesn't swing wide).
    const float l01 = distance(p0.position, p1.position), l12 = float(len), l23 = distance(p2.position, p3.position);
    const float s1 = l01 + l12 > 0 ? l12 / (l01 + l12) : 0.5f, s2 = l12 + l23 > 0 ? l12 / (l12 + l23) : 0.5f;
    const float h00 = 2 * t * t * t - 3 * t * t + 1, h10 = t * t * t - 2 * t * t + t, h01 = -2 * t * t * t + 3 * t * t,
                h11 = t * t * t - t * t;
    const float d00 = 6 * t * t - 6 * t, d10 = 3 * t * t - 4 * t + 1, d01 = -6 * t * t + 6 * t, d11 = 3 * t * t - 2 * t;
    std::array<float, 3> tangent{};
    for (int a = 0; a < 3; ++a) {
        const float m1 = (p2.position[a] - p0.position[a]) * s1, m2 = (p3.position[a] - p1.position[a]) * s2;
        c.position[a] = h00 * p1.position[a] + h10 * m1 + h01 * p2.position[a] + h11 * m2;
        tangent[a] = d00 * p1.position[a] + d10 * m1 + d01 * p2.position[a] + d11 * m2;
    }
    const float tl = std::hypot(tangent[0], tangent[1], tangent[2]);
    if (tl > 1e-6f) c.forward = {tangent[0] / tl, tangent[1] / tl, tangent[2] / tl};
    c.camber = p1.camber + (p2.camber - p1.camber) * t;
}

void Traffic::spawn_around(const Focus& f, double dt) {
    std::array<float, 3> centre = f.position;
    const float v = std::hypot(f.velocity[0], f.velocity[2]);
    if (v > 1) centre[0] += f.velocity[0] / v * 100, centre[2] += f.velocity[2] / v * 100; // ahead of where it goes
    const float far2 = params_.despawn * params_.despawn;
    cars_.erase(std::remove_if(cars_.begin(), cars_.end(),
                               [&](const Car& c) {
                                   const float dx = c.position[0] - centre[0], dz = c.position[2] - centre[2];
                                   return dx * dx + dz * dz > far2;
                               }),
                cars_.end());

    spawn_wait_ -= dt;
    if (spawn_wait_ > 0 || cell_first_.empty()) return;
    spawn_wait_ = 0.5;
    // How many: the lane within `despawn` of the focus, one car each `spacing` metres of it.
    const int r = int(params_.despawn / kCell) + 1;
    const int cx = int((f.position[0] - grid_x0_) / kCell), cz = int((f.position[2] - grid_z0_) / kCell);
    size_t near_points = 0;
    std::vector<int> ring; // the points where a car may be put
    const bool first = !filled_;
    filled_ = true;
    const float near = first ? params_.first_near : params_.spawn_near, far = first ? params_.despawn : params_.spawn_far;
    const float near2 = near * near, ring2 = far * far;
    for (int z = std::max(cz - r, 0); z <= std::min(cz + r, grid_h_ - 1); ++z)
        for (int x = std::max(cx - r, 0); x <= std::min(cx + r, grid_w_ - 1); ++x) {
            const size_t cell = size_t(z) * grid_w_ + x;
            for (int k = cell_first_[cell]; k < cell_first_[cell + 1]; ++k) {
                const int i = cell_points_[size_t(k)];
                const auto& p = points_[size_t(i)].position;
                const float dx = p[0] - f.position[0], dz = p[2] - f.position[2], d2 = dx * dx + dz * dz;
                near_points += d2 <= far2;
                if (d2 >= near2 && d2 <= ring2) ring.push_back(i);
            }
        }
    wanted_ = std::min(params_.max_cars, int(double(near_points) * step_ / params_.spacing));

    // A few tries a time, each a lane point in the ring around the focus with no car near it.
    const int most_tries = first ? 40 * params_.max_cars : 24, most_added = first ? params_.max_cars : 3;
    for (int tries = 0, added = 0; tries < most_tries && added < most_added && int(cars_.size()) < wanted_ && !ring.empty(); ++tries) {
        const int pick = ring[std::min(size_t(roll() * float(ring.size())), ring.size() - 1)];
        const Point& p = points_[size_t(pick)];
        // No car within 25 m (and a car's length and gap) along the lane, and less than 2 m across it.
        const Point& toward = points_[size_t(p.next >= 0 ? p.next : pick)];
        const Point& from = points_[size_t(p.next >= 0 ? pick : (p.prev >= 0 ? p.prev : pick))];
        std::array<float, 3> dir{toward.position[0] - from.position[0], toward.position[1] - from.position[1], toward.position[2] - from.position[2]};
        const float dl = std::hypot(dir[0], dir[1], dir[2]);
        if (dl > 0) dir = {dir[0] / dl, dir[1] / dl, dir[2] / dl};
        bool clear = true;
        for (const Car& o : cars_) {
            const std::array<float, 3> d{o.position[0] - p.position[0], o.position[1] - p.position[1], o.position[2] - p.position[2]};
            const float along = d[0] * dir[0] + d[1] * dir[1] + d[2] * dir[2];
            const float across = std::hypot(d[0] - along * dir[0], d[1] - along * dir[1], d[2] - along * dir[2]);
            if (std::fabs(along) < params_.car_length + params_.standstill_gap + 25 && across < 2) {
                clear = false;
                break;
            }
        }
        if (!clear) continue;
        place(p.lane, p.index, 0);
        Car& c = cars_.back();
        c.speed = c.top_speed;
        for (size_t k = 0; k < c.way.size(); ++k) // (as fast as it could be there, for the bends ahead)
            c.speed = std::min(c.speed, float(std::sqrt(double(points_[c.way[k].point].bend_speed) * points_[c.way[k].point].bend_speed +
                                                        2.0 * params_.bend_brake * (c.way[k].odometer - c.odometer))));
        ++added;
    }
}

void Traffic::step(double dt, const Focus* focus) {
    time_ += dt;
    player_ = focus && focus->solid;
    if (focus) player_at_ = focus->position, player_velocity_ = focus->velocity;
    if (focus) spawn_around(*focus, dt);
    const int sub = std::max(1, int(std::ceil(dt / 0.05)));
    const double h = dt / sub;
    for (int s = 0; s < sub; ++s) {
        // Who is heading for which point.
        heading_next_.assign(cars_.size(), -1);
        for (size_t i = 0; i < cars_.size(); ++i)
            if (cars_[i].way.size() >= 2) {
                const int p = cars_[i].way[1].point;
                heading_next_[i] = heading_first_[p], heading_first_[p] = int(i);
            }
        std::vector<float> accel(cars_.size(), 0);
        for (size_t i = 0; i < cars_.size(); ++i) {
            const Car& c = cars_[i];
            if (c.way.size() < 2) continue;
            const float v = c.speed, v0 = std::max(std::min(c.top_speed, points_[c.way[0].point].bend_speed), 0.1f);
            float a = params_.accel * (1 - std::pow(v / v0, 4.0f));
            // A bend ahead: it lifts until braking for it takes `bend_brake`, then brakes as it needs.
            if (const float need = bend_brake(c); need >= params_.bend_brake) a = std::min(a, -need);
            float lead_v = 0;
            const double gap = gap_ahead(c, lead_v);
            if (gap < 1e8) {
                const float want = params_.standstill_gap +
                                   std::max(0.0f, v * params_.headway + v * (v - lead_v) / (2 * std::sqrt(params_.accel * params_.comfortable_brake)));
                const float s = float(std::max(gap, 0.1));
                a -= params_.accel * (want / s) * (want / s);
            }
            if (c.hold_until > time_) a = -params_.hard_brake; // hit: stopped a while
            accel[i] = std::clamp(a, -params_.hard_brake, params_.accel);
        }
        for (size_t i = 0; i < cars_.size(); ++i)
            if (cars_[i].way.size() >= 2) heading_first_[cars_[i].way[1].point] = -1;

        for (size_t i = 0; i < cars_.size(); ++i) {
            Car& c = cars_[i];
            if (c.way.size() < 2) continue;
            const float v1 = std::max(0.0f, c.speed + accel[i] * float(h));
            c.odometer += 0.5 * (c.speed + v1) * h;
            c.speed = v1, c.accel = accel[i];
            c.braking = accel[i] < -0.5f || v1 < 0.1f;
            while (c.way.size() >= 2 && c.odometer >= c.way[1].odometer) {
                c.way.erase(c.way.begin());
                const Car::Step& now = c.way[0];
                if (now.junction >= 0) {
                    const auto& j = lanes_.junctions[size_t(now.junction)];
                    c.signal_after = now.taken ? j.when_taken : j.when_not_taken;
                    c.signal_after_until = now.odometer + j.signal_after;
                }
            }
            plan(c);
        }
    }
    // The ways' ends: cars that reached one are gone.
    cars_.erase(std::remove_if(cars_.begin(), cars_.end(), [](const Car& c) { return c.way.size() < 2; }), cars_.end());
    for (Car& c : cars_) {
        pose(c);
        // Signalling: for a junction ahead it decided on, from its distance before; else the last one's, a while after.
        c.hazards = c.hold_until > time_;
        c.signal = c.odometer <= c.signal_after_until ? c.signal_after : TrafficLanes::Signal::none;
        for (size_t k = 1; k < c.way.size(); ++k) {
            const double d = c.way[k].odometer - c.odometer;
            if (c.way[k].junction < 0) continue;
            const auto& j = lanes_.junctions[size_t(c.way[k].junction)];
            if (d > j.signal_before) break;
            const auto s = c.way[k].taken ? j.when_taken : j.when_not_taken;
            if (s != TrafficLanes::Signal::none) {
                c.signal = s;
                break;
            }
        }
    }
}

} // namespace openac::traffic
