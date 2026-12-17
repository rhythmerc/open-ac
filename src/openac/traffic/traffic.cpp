#include "openac/traffic/traffic.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace openac::traffic {

namespace {

constexpr float kGravity = 9.80665f;
constexpr float kCell = 100; // m, the grid's cells

float distance(const std::array<float, 3>& a, const std::array<float, 3>& b) {
    return std::hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]);
}

float dot(const std::array<float, 3>& a, const std::array<float, 3>& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

std::array<float, 3> minus(const std::array<float, 3>& a, const std::array<float, 3>& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }

} // namespace

std::vector<std::string> default_cars(const std::function<bool(const std::string&)>& has, const std::vector<std::string>& street,
                                      const std::string& driven) {
    std::vector<std::string> out;
    for (const char* k : {"ks_toyota_ae86", "ks_mazda_miata", "ks_toyota_gt86", "ks_nissan_370z", "ks_audi_a1s1", "abarth500",
                          "ks_maserati_quattroporte", "ks_porsche_cayenne"})
        if (out.size() < 4 && has(k)) out.push_back(k);
    if (out.empty()) out.assign(street.begin(), street.begin() + std::ptrdiff_t(std::min<size_t>(4, street.size())));
    if (out.empty() && !driven.empty()) out.push_back(driven);
    return out;
}

float density_spacing(const std::string& name) { return name == "light" ? 240.f : name == "heavy" ? 60.f : 120.f; }

Traffic::Traffic(const TrafficLanes& lanes, Params params, uint32_t seed, uint32_t first_id)
    : lanes_(lanes), params_(params), next_id_(first_id + 1), rng_(0x9E3779B97F4A7C15ull ^ (uint64_t(seed) * 0xD1B54A32D192ED03ull)) {
    for (size_t l = 0; l < lanes.lanes.size(); ++l) {
        const auto& lane = lanes.lanes[l];
        const int first = int(points_.size());
        lane_first_.push_back(first);
        const int n = int(lane.points.size());
        for (int i = 0; i < n; ++i) {
            Point p;
            p.position = lane.points[i].position;
            p.camber = lane.points[i].camber;
            p.limit = lane.points[i].speed_limit;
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
    find_beside();
}

void Traffic::find_beside() {
    if (points_.empty()) return;
    auto dir_of = [&](int i) {
        const Point& p = points_[size_t(i)];
        const int a = p.next >= 0 ? i : (p.prev >= 0 ? p.prev : i), b = p.next >= 0 ? p.next : i;
        std::array<float, 3> d = minus(points_[size_t(b)].position, points_[size_t(a)].position);
        const float l = std::hypot(d[0], d[1], d[2]);
        return l > 1e-6f ? std::array<float, 3>{d[0] / l, d[1] / l, d[2] / l} : std::array<float, 3>{0, 0, 1};
    };
    // Which way is right: a junction signalled left or right leads to that side of the lane it leaves.
    for (const auto& j : lanes_.junctions) {
        if (j.lane_end || j.when_taken == TrafficLanes::Signal::none) continue;
        const int from = lane_first_[size_t(j.from_lane)] + j.from_point, to = lane_first_[size_t(j.to_lane)] + j.to_point;
        const auto dir = dir_of(from);
        const auto d = minus(points_[size_t(to)].position, points_[size_t(from)].position);
        const float s = d[0] * dir[2] - d[2] * dir[0]; // (up x forward) . d
        if (std::fabs(s) < 0.5f) continue;
        ((s > 0) == (j.when_taken == TrafficLanes::Signal::right) ? votes_right_ : votes_left_)++;
    }

    // Points by place in cells of 8 m (sorted by their cell), for the lanes beside each point.
    constexpr float kFine = 8;
    const auto cell_key = [&](int ix, int iz) { return (int64_t(iz) << 32) | uint32_t(ix); };
    std::vector<std::pair<int64_t, int>> fine(points_.size());
    for (size_t i = 0; i < points_.size(); ++i)
        fine[i] = {cell_key(int((points_[i].position[0] - grid_x0_) / kFine), int((points_[i].position[2] - grid_z0_) / kFine)), int(i)};
    std::sort(fine.begin(), fine.end());

    // Oncoming traffic is on the fast lanes' side, whichever side a country drives on: the nearest lane coming the
    // other way, 6 to 40 m across (each 40th point), is on one side of up x forward or the other.
    for (size_t i = 0; i < points_.size(); i += 40) {
        const Point& p = points_[i];
        const auto dir = dir_of(int(i));
        const int ix = int((p.position[0] - grid_x0_) / kFine), iz = int((p.position[2] - grid_z0_) / kFine);
        float best = 1e9f, side = 0;
        for (int z = iz - 5; z <= iz + 5; ++z)
            for (int x = ix - 5; x <= ix + 5; ++x) {
                const int64_t key = cell_key(x, z);
                for (auto it = std::lower_bound(fine.begin(), fine.end(), std::pair<int64_t, int>{key, -1}); it != fine.end() && it->first == key; ++it) {
                    const Point& q = points_[size_t(it->second)];
                    const auto d = minus(q.position, p.position);
                    if (q.lane == p.lane || std::fabs(d[1]) > 3) continue;
                    const float along = dot(d, dir);
                    if (std::fabs(along) > 4) continue;
                    const float across = std::hypot(d[0] - along * dir[0], d[2] - along * dir[2]);
                    if (across < 6 || across > 40 || across >= best || dot(dir_of(it->second), dir) > -0.866f) continue;
                    best = across, side = d[0] * dir[2] - d[2] * dir[0];
                }
            }
        if (best < 1e9f) (side > 0 ? oncoming_cross_ : oncoming_other_)++;
    }
    // Which way is right: the junctions' signals when they say clearly, else the oncoming lanes' side with the side of
    // the road driven on (Params::keep_left), else as the tracks' world has it: up x forward points left (on SRP's
    // package the oncoming lanes are on that side at 7581 of the 7589 points that have one near).
    if (std::abs(votes_right_ - votes_left_) >= 3) cross_is_right_ = votes_right_ > votes_left_;
    else if (std::max(oncoming_cross_, oncoming_other_) >= 20) cross_is_right_ = (oncoming_cross_ > oncoming_other_) == params_.keep_left;
    const float along_most = std::max(2.0f, float(step_) * 1.2f);
    for (size_t i = 0; i < points_.size(); ++i) {
        Point& p = points_[i];
        if (!lanes_.lanes[size_t(p.lane)].lane_changes) continue; // (a lane kept to: none beside to change onto)
        const auto dir = dir_of(int(i));
        const int ix = int((p.position[0] - grid_x0_) / kFine), iz = int((p.position[2] - grid_z0_) / kFine);
        float best[2] = {1e9f, 1e9f}; // across, for the left and the right
        for (int z = iz - 1; z <= iz + 1; ++z)
            for (int x = ix - 1; x <= ix + 1; ++x) {
                const int64_t key = cell_key(x, z);
                for (auto it = std::lower_bound(fine.begin(), fine.end(), std::pair<int64_t, int>{key, -1}); it != fine.end() && it->first == key; ++it) {
                    const Point& q = points_[size_t(it->second)];
                    if (q.lane == p.lane || !lanes_.lanes[size_t(q.lane)].lane_changes) continue;
                    const auto d = minus(q.position, p.position);
                    if (std::fabs(d[1]) > 1) continue;
                    const float along = dot(d, dir);
                    if (std::fabs(along) > along_most) continue;
                    const float across = std::hypot(d[0] - along * dir[0], d[2] - along * dir[2]);
                    if (across < params_.beside_near || across > params_.beside_far) continue;
                    if (dot(dir_of(it->second), dir) < 0.866f) continue;
                    const bool right = (d[0] * dir[2] - d[2] * dir[0] > 0) == cross_is_right_;
                    const float score = across + std::fabs(along); // the nearest across, at about the same place along
                    if (score < best[right]) best[right] = score, (right ? p.right : p.left) = it->second;
                }
            }
    }
    // How far each lane beside stays beside: on along this lane while the next point has a point of the same lane
    // beside it.
    for (size_t l = 0; l < lane_first_.size(); ++l) {
        const int first = lane_first_[l], n = int(lanes_.lanes[l].points.size());
        for (int k = n - 1; k >= 0; --k) {
            Point& p = points_[size_t(first + k)];
            const Point* next = k + 1 < n ? &points_[size_t(first + k + 1)] : nullptr;
            const float step = next ? distance(p.position, next->position) : 0;
            for (int side = 0; side < 2; ++side) {
                const int nb = side ? p.right : p.left;
                float& run = side ? p.run_right : p.run_left;
                if (nb < 0) continue;
                const int next_nb = next ? (side ? next->right : next->left) : -1;
                const float next_run = next ? (side ? next->run_right : next->run_left) : -1;
                run = next_nb >= 0 && points_[size_t(next_nb)].lane == points_[size_t(nb)].lane ? next_run + step : 0;
            }
        }
    }
    for (Point& p : points_) {
        points_beside_ += p.run_left >= params_.change_run || p.run_right >= params_.change_run;
        for (int fast = 0; fast < 2; ++fast) {
            int at = int(&p - points_.data());
            uint8_t count = 0;
            for (; count < 3; ++count) {
                at = (params_.keep_left == bool(fast)) ? points_[size_t(at)].right : points_[size_t(at)].left;
                if (at < 0) break;
            }
            (fast ? p.faster : p.slower) = count;
        }
    }
}

int Traffic::most_wanted() const {
    if (cell_first_.empty()) return 0;
    const int r = int(params_.despawn / kCell) + 1;
    const float far2 = params_.despawn * params_.despawn / (kCell * kCell);
    size_t most = 0;
    for (int z = 0; z < grid_h_; ++z)
        for (int x = 0; x < grid_w_; ++x) {
            size_t near = 0;
            for (int dz = -r; dz <= r; ++dz)
                for (int dx = -r; dx <= r; ++dx) {
                    const int cx = x + dx, cz = z + dz;
                    if (cx < 0 || cz < 0 || cx >= grid_w_ || cz >= grid_h_ || float(dx * dx + dz * dz) > far2) continue;
                    const size_t cell = size_t(cz) * size_t(grid_w_) + size_t(cx);
                    near += size_t(cell_first_[cell + 1] - cell_first_[cell]);
                }
            most = std::max(most, near);
        }
    return int(std::ceil(double(most) * step_ / params_.spacing));
}

int Traffic::lanes_faster(const Car& c) const { return c.way.empty() ? 0 : points_[size_t(c.way[0].point)].faster; }
int Traffic::lanes_slower(const Car& c) const { return c.way.empty() ? 0 : points_[size_t(c.way[0].point)].slower; }

float Traffic::roll() {
    rng_ ^= rng_ >> 12, rng_ ^= rng_ << 25, rng_ ^= rng_ >> 27;
    return float((rng_ * 0x2545F4914F6CDD1Dull) >> 40) / float(1 << 24);
}

void Traffic::roll_driver(Car& c) {
    float sum = 0;
    for (const Driver& d : params_.drivers) sum += d.share;
    float pick = roll() * sum;
    size_t k = 0;
    while (k + 1 < params_.drivers.size() && pick >= params_.drivers[k].share) pick -= params_.drivers[k].share, ++k;
    const Driver& d = params_.drivers[k];
    c.driver = int(k);
    c.top_speed = d.top_speed * (1 - d.spread / 2 + d.spread * roll());
    c.pull = d.accel * (0.9f + 0.2f * roll());
    c.headway = d.headway * (0.85f + 0.3f * roll());
    c.grip = std::sqrt(d.cornering / params_.cornering);
    c.politeness = d.politeness, c.keep_slow = d.keep_slow, c.weaves = d.weaves;
    c.signal_lead = params_.change_signal * (1 + roll()) * (d.weaves ? 0.5f : 1);
}

uint32_t Traffic::place(int lane, int point, float speed, float top) {
    Car c;
    c.id = next_id_++;
    c.kind = int(roll() * 1e6f);
    if (top > 0) {
        c.top_speed = top, c.pull = params_.accel, c.headway = params_.headway, c.signal_lead = params_.change_signal;
    } else {
        roll_driver(c);
    }
    c.next_choice = time_ + roll();
    c.speed = speed;
    c.way.push_back({lane_first_[lane] + point, 0, -1, false});
    plan(c);
    pose(c);
    cars_.push_back(std::move(c));
    return cars_.back().id;
}

void Traffic::remove(uint32_t id) {
    cars_.erase(std::remove_if(cars_.begin(), cars_.end(), [&](const Car& c) { return c.id == id; }), cars_.end());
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
        const double vb = most_at(c, c.way[k].point);
        if (vb * vb < v2) most = std::max(most, float((v2 - vb * vb) / (2 * std::max(d, 1.0))));
    }
    return most;
}

float Traffic::want_speed(const Car& c) const {
    const Point& p = points_[size_t(c.way[0].point)];
    const float lane = c.weaves ? 1 : 1 - params_.slow_lane * float(p.faster);
    return std::max(std::min(c.top_speed * lane, most_at(c, c.way[0].point)), 0.1f);
}

float Traffic::most_at(const Car& c, int point) const {
    const Point& p = points_[size_t(point)];
    const float bend = p.bend_speed * c.grip;
    return p.limit > 0 ? std::min(bend, c.top_speed * p.limit / (90 / 3.6f)) : bend;
}

float Traffic::idm(const Car& c, float v, float v0, double gap, float lead_v) const {
    float a = c.pull * (1 - std::pow(v / std::max(v0, 0.1f), 4.0f));
    if (gap < 1e8) {
        const float want = params_.standstill_gap +
                           std::max(0.0f, v * c.headway + v * (v - lead_v) / (2 * std::sqrt(c.pull * params_.comfortable_brake)));
        const float s = float(std::max(gap, 0.1));
        a -= c.pull * (want / s) * (want / s);
    }
    return std::max(a, -3 * params_.hard_brake);
}

Traffic::Around Traffic::around(int point, double along, const Car* self) const {
    Around out;
    const float length = params_.car_length;
    auto consider = [&](double rel, float speed, const Car* who) {
        if (std::fabs(rel) < length + 0.5) out.beside = true;
        if (rel > 0) {
            if (rel - length < out.ahead_gap) out.ahead_gap = std::max(rel - length, 0.0), out.ahead_speed = speed;
        } else if (-rel - length < out.behind_gap) {
            out.behind_gap = std::max(-rel - length, 0.0), out.behind_speed = speed, out.behind = who;
        }
    };
    // The cars heading for the lane's points 150 m on and 100 m back (by their ways).
    const auto cars_heading = [&](int k, double d) {
        for (int i = heading_first_[size_t(k)]; i >= 0; i = heading_next_[size_t(i)]) {
            const Car& o = cars_[size_t(i)];
            if (&o != self) consider(d - (o.way[1].odometer - o.odometer) - along, o.speed, &o);
        }
    };
    double d = 0;
    for (int k = point, n = 0; k >= 0 && d < along + 150 && n < 400; ++n) {
        cars_heading(k, d);
        const int next = points_[size_t(k)].next;
        if (next < 0 || next == point) break;
        d += distance(points_[size_t(k)].position, points_[size_t(next)].position);
        k = next;
    }
    d = 0;
    for (int k = point, n = 0; n < 400;) {
        const int prev = points_[size_t(k)].prev;
        if (prev < 0 || prev == point) break;
        d -= distance(points_[size_t(k)].position, points_[size_t(prev)].position);
        k = prev;
        if (d < along - 100) break;
        cars_heading(k, d);
    }
    // By where they are: cars changing lanes (whose ways are already on another lane), the player and the obstacles.
    const Point& p = points_[size_t(point)];
    const Point& q = points_[size_t(p.next >= 0 ? p.next : point)];
    auto dir = minus(q.position, p.position);
    const float dl = std::hypot(dir[0], dir[1], dir[2]);
    if (dl <= 1e-6f) return out;
    for (float& v : dir) v /= dl;
    auto by_place = [&](const std::array<float, 3>& at, float speed, float across_most, const Car* who) {
        const auto d = minus(at, p.position);
        const float a = dot(d, dir);
        if (a - along > 150 || a - along < -100) return;
        if (std::hypot(d[0] - a * dir[0], d[1] - a * dir[1], d[2] - a * dir[2]) > across_most) return;
        consider(a - along, speed, who);
    };
    for (const Car& o : cars_)
        if (&o != self && o.change_start >= 0 && o.lane != p.lane) by_place(o.position, o.speed, 2.5f, &o);
    for (const Obstacle& o : stand_ins_) by_place(o.position, std::max(0.0f, dot(o.velocity, dir)), 2.2f, nullptr);
    return out;
}

void Traffic::choose_lane(Car& c, float gap_now, float lead_now) {
    c.next_choice = time_ + 0.5 + 0.5 * double(roll());
    if (c.change_to != 0 || c.hold_until > time_ || c.way.size() < 2) return;
    // Not just before a junction it has decided on.
    for (size_t k = 1; k < c.way.size() && c.way[k].odometer - c.odometer < params_.change_before_junction; ++k)
        if (c.way[k].junction >= 0) return;
    const Point& here = points_[size_t(c.way[0].point)];
    const float v = c.speed, v0 = std::max(std::min(c.top_speed, most_at(c, c.way[0].point)), 0.1f);
    const float a_now = idm(c, v, v0, gap_now, lead_now);
    // The car behind it now, and what it would have without it.
    const Around own = around(c.way[0].point, c.odometer - c.way[0].odometer, &c);
    float behind_gain = 0;
    if (own.behind) {
        const Car& o = *own.behind;
        const float ov0 = want_speed(o);
        behind_gain = idm(o, o.speed, ov0, own.behind_gap + params_.car_length + gap_now, lead_now) - idm(o, o.speed, ov0, own.behind_gap, v);
    }
    const bool fast_is_right = params_.keep_left;
    float best = -1e9f;
    int best_side = 0;
    for (int side : {-1, 1}) {
        const int n = side < 0 ? here.left : here.right;
        const float run = side < 0 ? here.run_left : here.run_right;
        if (n < 0 || run < params_.change_run) continue;
        const double along = dot(minus(c.position, points_[size_t(n)].position), [&] {
            const Point& np = points_[size_t(n)];
            const Point& nq = points_[size_t(np.next >= 0 ? np.next : n)];
            auto d = minus(nq.position, np.position);
            const float l = std::hypot(d[0], d[1], d[2]);
            return l > 1e-6f ? std::array<float, 3>{d[0] / l, d[1] / l, d[2] / l} : std::array<float, 3>{0, 0, 1};
        }());
        const Around there = around(n, along, &c);
        if (there.beside) continue;
        // Safe: neither it nor the car it pulls in front of brakes harder than `change_brake` for it.
        const float a_there = idm(c, v, v0, there.ahead_gap, there.ahead_speed);
        if (a_there < -params_.change_brake) continue;
        float new_behind_gain = 0;
        if (there.behind_gap < 1e8) {
            Car stand_in; // the player or an obstacle: as an everyday driver
            const Car& o = there.behind ? *there.behind : stand_in;
            const float ov = there.behind ? o.speed : there.behind_speed, ov0 = there.behind ? want_speed(o) : std::max(ov, 0.1f);
            const float after = idm(o, ov, ov0, there.behind_gap, v);
            if (after < -params_.change_brake) continue;
            if (there.behind) // (only a traffic car's loss counts against the gain)
                new_behind_gain = after - idm(o, ov, ov0, there.behind_gap + params_.car_length + there.ahead_gap, there.ahead_speed);
        }
        float gain = a_there - a_now + c.politeness * (new_behind_gain + behind_gain);
        if (!c.weaves) gain += ((side > 0) == fast_is_right ? -1 : 1) * c.keep_slow;
        if (gain > (c.weaves ? 0.5f : 1.0f) * params_.change_gain && gain > best) best = gain, best_side = side;
    }
    if (best_side != 0) c.change_to = best_side, c.change_at = time_ + c.signal_lead;
}

void Traffic::change_lane(Car& c) {
    const Point& here = points_[size_t(c.way[0].point)];
    int n = c.change_to < 0 ? here.left : here.right;
    if (n < 0) {
        c.change_to = 0;
        return;
    }
    // Its new way: from the point beside it, at as far along as the car is.
    double along = 0;
    for (int tries = 0; tries < 20; ++tries) {
        const Point& np = points_[size_t(n)];
        if (np.next < 0) break;
        const auto seg = minus(points_[size_t(np.next)].position, np.position);
        const float l = std::hypot(seg[0], seg[1], seg[2]);
        along = l > 1e-6f ? dot(minus(c.position, np.position), seg) / l : 0;
        if (along < l) break;
        n = np.next;
    }
    along = std::max(along, 0.0);
    const std::array<float, 3> was = c.position;
    std::vector<Car::Step> old = std::move(c.way);
    c.way = {{n, c.odometer - along, -1, false}};
    plan(c);
    if (c.way.size() < 2) { // (nowhere to go there)
        c.way = std::move(old), c.change_to = 0;
        return;
    }
    c.change_start = -1;
    pose(c);
    c.change_from = minus(was, c.position);
    const float t = std::min(c.speed / 30, 1.0f);
    const double length = (params_.change_time_slow + (params_.change_time_fast - params_.change_time_slow) * t) * (c.weaves ? 0.75 : 1.0);
    c.change_start = time_, c.change_until = time_ + length;
    c.next_choice = c.change_until + params_.change_rest * (c.weaves ? 0.3 : 0.5 + double(roll()));
    ++c.changes, ++lane_changes_;
    pose(c);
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
    // A car within 2.5 m across this car's way ahead, heading along it, is ahead of it there (a car changing lanes is so
    // on both its lanes). The player's car and the obstacles within 2.2 m, any way they face.
    const double reach = std::min<double>(params_.look_ahead, best + params_.car_length);
    Car stand_in;
    stand_in.way.resize(2);
    for (size_t n = 0; n < cars_.size() + stand_ins_.size(); ++n) {
        const bool player = n >= cars_.size();
        if (player) stand_in.position = stand_ins_[n - cars_.size()].position;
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
                const auto& pv = stand_ins_[n - cars_.size()].velocity;
                speed = std::max(0.0f, (pv[0] * sx + pv[1] * sy + pv[2] * sz) / len);
            } else if ((o.forward[0] * sx + o.forward[1] * sy + o.forward[2] * sz) / len < 0.5f) {
                continue; // across or against it
            }
            const double ahead = c.way[k].odometer + u * (c.way[k + 1].odometer - c.way[k].odometer) - c.odometer;
            if (ahead > 0 && ahead - params_.car_length < best) best = ahead - params_.car_length, leader_speed = speed;
            break;
        }
    }
    // Changing lanes, it is still partly on the lane it leaves: a car ahead of where it is (within 2.2 m across its nose),
    // heading its way, is ahead of it too.
    if (c.change_start >= 0)
        for (const Car& o : cars_) {
            if (&o == &c) continue;
            const auto d = minus(o.position, c.position);
            const float along = dot(d, c.forward);
            if (along <= 0 || along - params_.car_length >= best || dot(o.forward, c.forward) < 0.5f) continue;
            const float across = std::hypot(d[0] - along * c.forward[0], d[1] - along * c.forward[1], d[2] - along * c.forward[2]);
            if (across < 2.2f) best = std::max(along - params_.car_length, 0.0f), leader_speed = o.speed;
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
    // Told again: where it was shown before, less and less.
    if (c.heard_error[0] != 0 || c.heard_error[1] != 0 || c.heard_error[2] != 0) {
        const float k = float(std::exp(-(time_ - c.heard_at) / 0.25));
        for (int a = 0; a < 3; ++a) c.position[a] += c.heard_error[a] * k;
        if (k < 0.01f) c.heard_error = {};
    }
    // Changing lanes: where it was against its new lane, less and less (smoothly), its nose along the way it goes.
    if (c.change_start >= 0 && c.change_until > c.change_start) {
        const double span = c.change_until - c.change_start;
        const float u = float(std::clamp((time_ - c.change_start) / span, 0.0, 1.0));
        const float left = 1 - u * u * (3 - 2 * u), rate = float(6 * u * (1 - u) / span);
        std::array<float, 3> way{};
        for (int a = 0; a < 3; ++a)
            c.position[a] += c.change_from[a] * left, way[a] = c.forward[a] * std::max(c.speed, 1.0f) - c.change_from[a] * rate;
        const float wl = std::hypot(way[0], way[1], way[2]);
        if (wl > 1e-6f) c.forward = {way[0] / wl, way[1] / wl, way[2] / wl};
    }
}

void Traffic::spawn_around(const Focus& f, double dt) {
    std::array<float, 3> centre = f.position;
    const float v = std::hypot(f.velocity[0], f.velocity[2]);
    if (v > 1) centre[0] += f.velocity[0] / v * 100, centre[2] += f.velocity[2] / v * 100; // ahead of where it goes
    const float far2 = params_.despawn * params_.despawn;
    const bool together = !f.players.empty();
    // (driving together: ours far from every player; another's are its owner's to take away)
    const auto near_player = [&](const std::array<float, 3>& p, float r) {
        for (const OtherPlayer& o : f.players)
            if (const float dx = p[0] - o.position[0], dz = p[2] - o.position[2]; dx * dx + dz * dz < r * r) return true;
        return false;
    };
    cars_.erase(std::remove_if(cars_.begin(), cars_.end(),
                               [&](const Car& c) {
                                   if (c.owner >= 0) return false;
                                   const float dx = c.position[0] - centre[0], dz = c.position[2] - centre[2];
                                   if (dx * dx + dz * dz <= far2 || near_player(c.position, params_.despawn)) return false;
                                   if (together) gone_.push_back(c.id);
                                   return true;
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
                if (d2 >= near2 && d2 <= ring2 && !(together && near_player(p, params_.spawn_near))) ring.push_back(i);
            }
        }
    wanted_ = std::min(params_.max_cars, int(double(near_points) * step_ / params_.spacing));
    // (driving together: everyone's cars within reach counted, ours and the others')
    int counted = int(cars_.size());
    if (together) {
        counted = 0;
        for (const Car& c : cars_)
            counted += (c.position[0] - f.position[0]) * (c.position[0] - f.position[0]) + (c.position[2] - f.position[2]) * (c.position[2] - f.position[2]) <= far2;
    }
    // More than that (the spacing made wider, or fewer cars allowed, as the drive goes on): the farthest of its own taken
    // away, one a time, and only out past `spawn_near` (out of sight, as cars are put on), the rest left to drive on out of reach.
    if (counted > wanted_) {
        const float near_out = params_.spawn_near * params_.spawn_near;
        size_t far_one = cars_.size();
        float far_d2 = near_out;
        for (size_t i = 0; i < cars_.size(); ++i) {
            const float dx = cars_[i].position[0] - f.position[0], dz = cars_[i].position[2] - f.position[2], d2 = dx * dx + dz * dz;
            if (cars_[i].spawned && cars_[i].owner < 0 && d2 > far_d2 && !(together && near_player(cars_[i].position, params_.spawn_near)))
                far_d2 = d2, far_one = i;
        }
        if (far_one < cars_.size()) {
            if (together) gone_.push_back(cars_[far_one].id);
            cars_.erase(cars_.begin() + std::ptrdiff_t(far_one));
        }
        return;
    }

    // A few tries a time, each a lane point in the ring around the focus with no car near it.
    const int most_tries = first ? 40 * params_.max_cars : 24, most_added = first ? params_.max_cars : 3;
    for (int tries = 0, added = 0; tries < most_tries && added < most_added && counted < wanted_ && !ring.empty(); ++tries) {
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
        c.spawned = true;
        c.speed = want_speed(c);
        for (size_t k = 0; k < c.way.size(); ++k) { // (as fast as it could be there, for the bends ahead)
            const double vb = most_at(c, c.way[k].point);
            c.speed = std::min(c.speed, float(std::sqrt(vb * vb + 2.0 * params_.bend_brake * (c.way[k].odometer - c.odometer))));
        }
        ++added, ++counted;
    }
}

void Traffic::step(double dt, const Focus* focus) {
    time_ += dt;
    stand_ins_.clear();
    if (focus && focus->solid) stand_ins_.push_back({focus->position, focus->velocity});
    if (focus) stand_ins_.insert(stand_ins_.end(), focus->others.begin(), focus->others.end());
    if (focus)
        for (const OtherPlayer& p : focus->players) stand_ins_.push_back({p.position, p.velocity}); // (kept behind as ours)
    if (focus) spawn_around(*focus, dt);
    // Lane changes over: the car on its new lane alone.
    for (Car& c : cars_)
        if (c.change_start >= 0 && time_ >= c.change_until) c.change_start = -1, c.change_to = 0;
    const int sub = std::max(1, int(std::ceil(dt / 0.05)));
    const double h = dt / sub;
    std::vector<int> listed; // the points heading_first_ holds cars for
    const auto list_heading = [&] {
        heading_next_.assign(cars_.size(), -1);
        listed.clear();
        for (size_t i = 0; i < cars_.size(); ++i)
            if (cars_[i].way.size() >= 2) {
                const int p = cars_[i].way[1].point;
                heading_next_[i] = heading_first_[p], heading_first_[p] = int(i);
                listed.push_back(p);
            }
    };
    const auto unlist_heading = [&] {
        for (int p : listed) heading_first_[size_t(p)] = -1;
        listed.clear();
    };
    for (int s = 0; s < sub; ++s) {
        // Who is heading for which point.
        list_heading();
        // Lane changes signalled long enough: made if still safe, else not.
        if (s == 0)
            for (Car& c : cars_) {
                if (c.owner >= 0 || c.change_to == 0 || c.change_start >= 0 || time_ < c.change_at || c.way.size() < 2) continue;
                const int side = c.change_to;
                float lead_v = 0;
                const double gap = gap_ahead(c, lead_v);
                c.change_to = 0;
                choose_lane(c, float(std::min(gap, 1e9)), lead_v); // (weighed again: the same side, or none)
                if (c.change_to != side) {
                    c.change_to = 0;
                    continue;
                }
                change_lane(c);
                // (listed on its new lane before the next car weighs its own change: two don't take one gap)
                if (c.change_start >= 0) unlist_heading(), list_heading();
            }
        std::vector<float> accel(cars_.size(), 0);
        for (size_t i = 0; i < cars_.size(); ++i) {
            Car& c = cars_[i];
            if (c.way.size() < 2 || c.owner >= 0) continue; // (another's: carried on at its speed as told)
            const float v = c.speed, v0 = want_speed(c);
            float a = c.pull * (1 - std::pow(v / v0, 4.0f));
            // A bend ahead: it lifts until braking for it takes `bend_brake`, then brakes as it needs.
            if (const float need = bend_brake(c); need >= params_.bend_brake) a = std::min(a, -need);
            float lead_v = 0;
            const double gap = gap_ahead(c, lead_v);
            if (gap < 1e8) {
                const float want = params_.standstill_gap +
                                   std::max(0.0f, v * c.headway + v * (v - lead_v) / (2 * std::sqrt(c.pull * params_.comfortable_brake)));
                const float s = float(std::max(gap, 0.1));
                a -= c.pull * (want / s) * (want / s);
            }
            if (c.hold_until > time_) a = -params_.hard_brake; // hit: stopped a while
            accel[i] = std::clamp(a, -params_.hard_brake, std::max(c.pull, params_.accel));
            // Now and then, weighs changing lanes (signalling first: made when the signal has been on a while).
            if (s == 0 && time_ >= c.next_choice && c.change_start < 0) choose_lane(c, float(std::min(gap, 1e9)), lead_v);
        }
        unlist_heading();

        for (size_t i = 0; i < cars_.size(); ++i) {
            Car& c = cars_[i];
            if (c.way.size() < 2) continue;
            const float v1 = std::max(0.0f, c.speed + accel[i] * float(h));
            c.odometer += 0.5 * (c.speed + v1) * h;
            c.speed = v1, c.accel = accel[i];
            if (c.owner < 0) c.braking = accel[i] < -0.5f || v1 < 0.1f;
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
    // The ways' ends: cars that reached one are gone (another's when not told of a while).
    cars_.erase(std::remove_if(cars_.begin(), cars_.end(),
                               [&](const Car& c) { return c.way.size() < 2 || (c.owner >= 0 && time_ - c.heard > kHeardFor); }),
                cars_.end());
    if (focus && !focus->players.empty()) hand_over(*focus);
    for (Car& c : cars_) {
        pose(c);
        if (c.owner >= 0) continue; // (its lamps as told)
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
        // A lane change, about to be made or under way.
        if (c.change_to != 0) c.signal = c.change_to < 0 ? TrafficLanes::Signal::left : TrafficLanes::Signal::right;
        // News for the others: onto another lane, a lane change begun, braking, hazards or a signal on or off.
        const uint32_t key = uint32_t(points_[size_t(c.way[0].point)].lane) * 64u + (c.change_start >= 0 ? 32u : 0u) + (c.braking ? 16u : 0u) +
                             (c.hazards ? 8u : 0u) + uint32_t(c.signal);
        if (key != c.told_key) c.news = true, c.told_key = key;
    }
}

Told Traffic::tell(const Car& c, bool driver) const {
    Told t;
    t.id = c.id, t.point = c.way.empty() ? 0 : c.way[0].point, t.along = c.way.empty() ? 0 : float(c.odometer - c.way[0].odometer);
    t.speed = c.speed, t.braking = c.braking, t.hazards = c.hazards, t.signal = c.signal;
    if (c.change_start >= 0 && c.change_until > c.change_start && time_ < c.change_until) {
        t.changing = true, t.change_from = c.change_from, t.change_span = float(c.change_until - c.change_start);
        t.change_done = float(std::clamp((time_ - c.change_start) / (c.change_until - c.change_start), 0.0, 1.0));
    }
    if (driver) {
        t.driver = c.driver, t.top_speed = c.top_speed, t.pull = c.pull, t.headway = c.headway, t.politeness = c.politeness;
        t.keep_slow = c.keep_slow, t.grip = c.grip, t.signal_lead = c.signal_lead, t.weaves = c.weaves;
    }
    return t;
}

void Traffic::hear(const Told& t, int owner, double age) {
    if (t.point < 0 || size_t(t.point) >= points_.size()) return;
    for (const auto& f : forgotten_)
        if (f.first == t.id && time_ - f.second < 5) return;
    auto it = std::find_if(cars_.begin(), cars_.end(), [&](const Car& c) { return c.id == t.id; });
    if (it != cars_.end() && it->owner < 0 && owner >= 0) return; // ours: what we drive is what it does
    const bool known = it != cars_.end();
    if (!known) {
        cars_.emplace_back();
        it = cars_.end() - 1;
        it->id = t.id, it->kind = int(t.id % 1000003u);
    }
    Car& c = *it;
    const std::array<float, 3> was = c.position;
    c.owner = owner, c.heard = time_;
    c.speed = std::max(t.speed, 0.0f), c.braking = t.braking, c.hazards = t.hazards, c.signal = t.signal;
    c.way = {{t.point, 0, -1, false}};
    c.odometer = double(t.along) + double(c.speed) * std::max(age, 0.0);
    // (its way planned from there: carried on along it, the points passed dropped)
    for (int guard = 0; guard < 1000; ++guard) {
        plan(c);
        if (c.way.size() < 2 || c.odometer < c.way[1].odometer) break;
        while (c.way.size() >= 2 && c.odometer >= c.way[1].odometer) c.way.erase(c.way.begin());
    }
    if (c.way.size() < 2) { // (the lane ends there: nothing to carry it on)
        cars_.erase(it);
        return;
    }
    c.change_to = 0, c.change_start = -1;
    if (t.changing && t.change_span > 0) {
        c.change_from = t.change_from, c.change_start = time_ - double(t.change_done) * t.change_span - std::max(age, 0.0);
        c.change_until = c.change_start + t.change_span;
    }
    if (owner < 0) { // given to us: its driver, to drive on as it did
        c.driver = t.driver, c.top_speed = t.top_speed > 0 ? t.top_speed : want_speed(c), c.pull = t.pull, c.headway = t.headway;
        c.politeness = t.politeness, c.keep_slow = t.keep_slow, c.grip = t.grip, c.signal_lead = t.signal_lead, c.weaves = t.weaves;
        c.next_choice = time_ + 1 + roll(), c.hold_until = t.hazards ? time_ + 1 : 0;
        c.spawned = true;
    }
    c.heard_error = {};
    pose(c);
    // What told it moved it by, blended out (a jump of more than 5 m taken at once).
    if (known) {
        const std::array<float, 3> e = minus(was, c.position);
        if (std::hypot(e[0], e[1], e[2]) < 5) c.heard_error = e, c.heard_at = time_, pose(c);
    }
}

std::vector<std::pair<int, Told>> Traffic::given() { return std::exchange(given_, {}); }

std::vector<uint32_t> Traffic::gone() { return std::exchange(gone_, {}); }

std::vector<Told> Traffic::to_tell(bool all) {
    std::vector<Told> out;
    for (Car& c : cars_)
        if (c.owner < 0 && c.way.size() >= 2 && (all || c.news)) out.push_back(tell(c)), c.news = false;
    return out;
}

const Car* Traffic::car(uint32_t id) const {
    for (const Car& c : cars_)
        if (c.id == id) return &c;
    return nullptr;
}

void Traffic::adopt(int owner) {
    for (Car& c : cars_)
        if (c.owner == owner && owner >= 0) {
            roll_driver(c);
            c.owner = -1, c.spawned = true, c.next_choice = time_ + 1 + roll(), c.change_to = 0;
        }
}

void Traffic::forget(uint32_t id) {
    remove(id);
    std::erase_if(forgotten_, [&](const auto& f) { return time_ - f.second > 5; });
    forgotten_.push_back({id, time_});
}

uint32_t Traffic::signature() const {
    uint32_t h = 2166136261u;
    const auto mix = [&](uint32_t v) {
        for (int b = 0; b < 4; ++b) h = (h ^ ((v >> (8 * b)) & 0xFF)) * 16777619u;
    };
    mix(uint32_t(points_.size()));
    for (const Point& p : points_)
        for (const float x : p.position) mix(uint32_t(int32_t(std::lround(x * 10)))); // (to 10 cm)
    return h;
}

void Traffic::hand_over(const Focus& f) {
    for (Car& c : cars_) {
        if (c.owner >= 0) continue;
        const float me = std::hypot(c.position[0] - f.position[0], c.position[2] - f.position[2]);
        const OtherPlayer* nearest = nullptr;
        float best = me - std::max(100.0f, 0.2f * me); // (clearly nearer: no car passed back and forth)
        for (const OtherPlayer& p : f.players)
            if (const float d = std::hypot(c.position[0] - p.position[0], c.position[2] - p.position[2]); d < best) best = d, nearest = &p;
        if (!nearest) continue;
        given_.push_back({nearest->id, tell(c, true)});
        c.owner = nearest->id, c.heard = time_; // (theirs from here: told by them, or dropped)
    }
}

} // namespace openac::traffic
