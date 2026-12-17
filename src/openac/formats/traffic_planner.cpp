#include "openac/formats/traffic_planner.h"

#include "openac/base/json.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <utility>
#include <vector>

// The meanings here are the traffic planner's (docs/formats/traffic.md "traffic.json"): its lanes' curve
// (CubicInterpolatingLane), roles and areas (TrafficLane, TrafficArea), intersections and the ways through them
// (TrafficIntersection, IntersectionSide, TurnTrajectory).

namespace openac {

namespace {

using V3 = std::array<float, 3>;

V3 operator-(const V3& a, const V3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V3 operator+(const V3& a, const V3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
V3 operator*(const V3& a, float s) { return {a[0] * s, a[1] * s, a[2] * s}; }
float dot(const V3& a, const V3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
float length(const V3& a) { return std::sqrt(dot(a, a)); }
V3 unit(const V3& a) {
    const float l = length(a);
    return l > 1e-6f ? a * (1 / l) : V3{0, 0, 1};
}

constexpr float kStep = 1.5f;         // m between the lanes' points, as recorded lanes have them
constexpr float kOverRoad = 0.5f;     // m: recorded lanes run about this high over the road (the recording car's middle)
constexpr float kDefaultLimit = 90;   // km/h: a lane's when its role names none
constexpr int kDefaultRole = 3;       // a lane without a role has the third ("Main")
constexpr float kIntersectionY = 5;   // m up or down from an intersection's outline that is still in it
constexpr float kAreaY = 10;          // and an area's

std::optional<V3> point_of(const json::Value& v) {
    const auto& a = v.as_array();
    if (a.size() < 3 || !a[0].is_number() || !a[1].is_number() || !a[2].is_number()) return std::nullopt;
    V3 p{float(a[0].as_number()), float(a[1].as_number()), float(a[2].as_number())};
    for (float c : p)
        if (!std::isfinite(c)) return std::nullopt;
    return p;
}

// An outline on the ground (X and Z), with how far up or down from it still counts (its first point's height, give or
// take the threshold and the outline's own rise).
struct Shape {
    std::vector<std::array<float, 2>> xz;
    std::vector<float> y;
    float y_center = 0, y_threshold = 0;
    float x0 = 1e30f, x1 = -1e30f, z0 = 1e30f, z1 = -1e30f;

    bool contains(const V3& p) const {
        if (xz.size() < 3 || std::abs(p[1] - y_center) > y_threshold) return false;
        if (p[0] < x0 || p[0] > x1 || p[2] < z0 || p[2] > z1) return false;
        bool in = false;
        for (size_t i = 0, j = xz.size() - 1; i < xz.size(); j = i++) {
            const auto &a = xz[i], &b = xz[j];
            if ((a[1] > p[2]) != (b[1] > p[2]) && p[0] < (b[0] - a[0]) * (p[2] - a[1]) / (b[1] - a[1]) + a[0]) in = !in;
        }
        return in;
    }
    // Which side (edge i: point i to i + 1) the step from `a` to `b` crosses; the nearest to its middle when none.
    int side_crossed(const V3& a, const V3& b) const {
        const auto cross2 = [](float ax, float az, float bx, float bz) { return ax * bz - az * bx; };
        int nearest = 0;
        float best = 1e30f;
        for (size_t i = 0; i < xz.size(); ++i) {
            const auto &p = xz[i], &q = xz[(i + 1) % xz.size()];
            const float rx = q[0] - p[0], rz = q[1] - p[1], sx = b[0] - a[0], sz = b[2] - a[2];
            const float den = cross2(rx, rz, sx, sz);
            if (std::abs(den) > 1e-9f) {
                const float t = cross2(a[0] - p[0], a[2] - p[1], sx, sz) / den, u = cross2(a[0] - p[0], a[2] - p[1], rx, rz) / den;
                if (t >= 0 && t <= 1 && u >= 0 && u <= 1) return int(i);
            }
            const float mx = (a[0] + b[0]) / 2 - (p[0] + q[0]) / 2, mz = (a[2] + b[2]) / 2 - (p[1] + q[1]) / 2;
            if (mx * mx + mz * mz < best) best = mx * mx + mz * mz, nearest = int(i);
        }
        return nearest;
    }
};

Shape shape_of(const json::Value& points, float threshold) {
    Shape s;
    float y0 = 1e30f, y1 = -1e30f;
    for (const json::Value& v : points.as_array()) {
        const auto p = point_of(v);
        if (!p) continue;
        if (s.xz.empty()) s.y_center = (*p)[1];
        s.xz.push_back({(*p)[0], (*p)[2]});
        s.x0 = std::min(s.x0, (*p)[0]), s.x1 = std::max(s.x1, (*p)[0]);
        s.z0 = std::min(s.z0, (*p)[2]), s.z1 = std::max(s.z1, (*p)[2]);
        y0 = std::min(y0, (*p)[1]), y1 = std::max(y1, (*p)[1]);
    }
    s.y_threshold = threshold + (s.xz.empty() ? 0 : y1 - y0);
    return s;
}

// A lane's curve as the planner draws it (a cubic through each two points, its tangents from the points either side
// over the distances between), taken every `step` m. Points within a metre of the one before are left out first.
std::vector<V3> resample(const std::vector<V3>& given, bool loop, float step) {
    std::vector<V3> p;
    for (const V3& v : given)
        if (p.empty() || length(v - p.back()) >= 1) p.push_back(v);
    const int n = int(p.size());
    if (n < (loop ? 3 : 2)) return {};
    const int edges = loop ? n : n - 1;
    std::vector<float> len(size_t(n), 0);
    for (int i = 0; i < n; ++i) len[size_t(i)] = length(p[size_t((i + 1) % n)] - p[size_t(i)]);
    if (!loop) len[size_t(n - 1)] = len[size_t(n - 2)];
    const auto tangent = [&](int i) -> V3 {
        if (!loop && i <= 0) return (p[1] - p[0]) * (1 / std::max(len[0], 1e-5f));
        if (!loop && i >= n - 1) return (p[size_t(n - 1)] - p[size_t(n - 2)]) * (1 / std::max(len[size_t(n - 2)], 1e-5f));
        const int prev = (i - 1 + n) % n, next = (i + 1) % n;
        return (p[size_t(next)] - p[size_t(prev)]) * (1 / std::max(len[size_t(i)] + len[size_t(prev)], 1e-5f));
    };
    // Dense along each edge first, then evenly by distance along that.
    std::vector<V3> dense;
    std::vector<float> at;
    float total = 0;
    constexpr int kSub = 24;
    for (int i = 0; i < edges; ++i) {
        const V3 &a = p[size_t(i)], &b = p[size_t((i + 1) % n)];
        const V3 ta = tangent(i), tb = tangent((i + 1) % n);
        const float l = len[size_t(i)];
        for (int k = 0; k < kSub; ++k) {
            const float t = float(k) / kSub, t2 = t * t, t3 = t2 * t;
            const V3 v = n < 4 ? a + (b - a) * t
                               : a * (2 * t3 - 3 * t2 + 1) + ta * ((t3 - 2 * t2 + t) * l) + b * (-2 * t3 + 3 * t2) + tb * ((t3 - t2) * l);
            if (!dense.empty()) total += length(v - dense.back());
            dense.push_back(v), at.push_back(total);
        }
    }
    const V3 end = loop ? p[0] : p[size_t(n - 1)];
    total += length(end - dense.back());
    dense.push_back(end), at.push_back(total);
    const int count = std::max(1, int(std::ceil(total / step)));
    std::vector<V3> out;
    size_t k = 0;
    for (int i = 0; i < (loop ? count : count + 1); ++i) {
        const float d = total * float(i) / float(count);
        while (k + 2 < at.size() && at[k + 1] < d) ++k;
        const float span = at[k + 1] - at[k], t = span > 0 ? std::clamp((d - at[k]) / span, 0.0f, 1.0f) : 0;
        out.push_back(dense[k] + (dense[k + 1] - dense[k]) * t);
    }
    return out;
}

// The bend's radius at each point: the circle through the points 3 either side (over the ground), large on straights.
void set_radii(TrafficLanes::Lane& lane) {
    const int n = int(lane.points.size());
    for (int i = 0; i < n; ++i) {
        const auto pick = [&](int j) {
            if (lane.loop) return lane.points[size_t((j % n + n) % n)].position;
            return lane.points[size_t(std::clamp(j, 0, n - 1))].position;
        };
        const V3 a = pick(i - 3), b = lane.points[size_t(i)].position, c = pick(i + 3);
        const float ab = std::hypot(b[0] - a[0], b[2] - a[2]), bc = std::hypot(c[0] - b[0], c[2] - b[2]),
                    ca = std::hypot(a[0] - c[0], a[2] - c[2]);
        const float area2 = std::abs((b[0] - a[0]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[0] - a[0]));
        lane.points[size_t(i)].radius = area2 > 1e-4f ? std::min(ab * bc * ca / (2 * area2), 10000.0f) : 10000;
    }
}

// Where a lane goes through an intersection: from its last point before it (`in`, -1 when it begins inside) to its
// first after (`out`, -1 when it ends inside), and the outline's sides it crosses there.
struct Link {
    int lane = 0;
    int in = -1, out = -1;
    int in_side = -1, out_side = -1;
    V3 in_dir{}, out_dir{};
};

V3 direction_at(const std::vector<V3>& p, int i) {
    const int n = int(p.size());
    const int a = std::max(0, i - 1), b = std::min(n - 1, i + 1);
    return unit(p[size_t(b)] - p[size_t(a)]);
}

std::nullopt_t fail(std::string* error, const std::string& why) {
    if (error) *error = why;
    return std::nullopt;
}

} // namespace

std::optional<TrafficLanes> parse_traffic_planner(std::string_view text, std::string* error) {
    std::string why;
    const auto doc = json::parse(text, &why);
    if (!doc || !doc->is_object()) return fail(error, "not JSON: " + why);
    if (!(*doc)["lanes"].is_array()) return fail(error, "no lanes (not the traffic planner's traffic.json)");

    // Roles: numbered from 1 in the rules' list; a lane without one has the third.
    std::vector<float> role_limit;
    for (const json::Value& r : (*doc)["rules"]["laneRoles"].as_array()) role_limit.push_back(float(r["speedLimit"].as_number(kDefaultLimit)));

    struct Source {
        int id = 0;
        std::string name;
        bool loop = false, changes = true;
        float limit = kDefaultLimit; // km/h
        std::vector<V3> points;      // taken every 1.5 m
    };
    std::vector<Source> lanes;
    std::map<int, int> by_id;
    for (const json::Value& l : (*doc)["lanes"].as_array()) {
        Source s;
        s.id = int(l["id"].as_number(-1));
        s.name = l["name"].as_string();
        if (s.name.empty()) s.name = "Lane #" + std::to_string(s.id);
        s.loop = l["loop"].as_bool();
        s.changes = l["params"]["allowLaneChanges"].as_bool(true);
        const int role = l.has("role") ? int(l["role"].as_number(kDefaultRole)) : kDefaultRole;
        if (role >= 1 && role <= int(role_limit.size())) s.limit = role_limit[size_t(role - 1)];
        std::vector<V3> given;
        for (const json::Value& v : l["points"].as_array())
            if (const auto p = point_of(v)) given.push_back(*p);
        s.points = resample(given, s.loop, kStep);
        if (s.points.size() < 2) continue; // (as the planner: a lane of too few points is left out)
        by_id[s.id] = int(lanes.size());
        lanes.push_back(std::move(s));
    }
    if (lanes.empty()) return fail(error, "no lane of two points or more");

    // Each point's limit: its lane's, or an area's it is in (one that sets its own).
    std::vector<std::vector<float>> limit(lanes.size());
    for (size_t l = 0; l < lanes.size(); ++l) limit[l].assign(lanes[l].points.size(), lanes[l].limit);
    for (const json::Value& area : (*doc)["areas"].as_array()) {
        const json::Value& params = area["params"];
        if (!params["customSpeedLimit"].as_bool()) continue;
        const float area_limit = float(params["speedLimit"].as_number(kDefaultLimit));
        for (const json::Value& outline : area["shapes"].as_array()) {
            const Shape shape = shape_of(outline, kAreaY);
            for (size_t l = 0; l < lanes.size(); ++l)
                for (size_t i = 0; i < lanes[l].points.size(); ++i)
                    if (shape.contains(lanes[l].points[i])) limit[l][i] = area_limit;
        }
    }

    // The intersections: where each lane goes through each.
    struct Intersection {
        std::string name;
        Shape shape;
        std::vector<Link> links;
        std::set<std::pair<int, int>> disallowed; // lane ids, from and to
        std::map<std::pair<int, int>, std::pair<float, float>> handles; // the curve's handles (from, to), as set
    };
    std::vector<Intersection> intersections;
    std::vector<int> keep_from(lanes.size(), 0), keep_to(lanes.size(), -1);
    for (size_t l = 0; l < lanes.size(); ++l) keep_to[l] = int(lanes[l].points.size()) - 1;
    for (const json::Value& def : (*doc)["intersections"].as_array()) {
        Intersection in;
        in.name = def["name"].as_string();
        if (in.name.empty()) in.name = "Intersection #" + std::to_string(int(def["id"].as_number(0)));
        in.shape = shape_of(def["points"], kIntersectionY);
        if (in.shape.xz.size() < 3) continue;
        for (const json::Value& d : def["disallowedTrajectories"].as_array()) {
            const auto& a = d.as_array();
            if (a.size() >= 2) in.disallowed.insert({int(a[0].as_number()), int(a[1].as_number())});
        }
        for (const json::Value& t : def["trajectoryAttributes"].as_array()) {
            const auto& a = t.as_array();
            if (a.size() >= 3 && (a[2].has("cb") || a[2].has("ce")))
                in.handles[{int(a[0].as_number()), int(a[1].as_number())}] = {float(a[2]["cb"].as_number(0.5)), float(a[2]["ce"].as_number(0.5))};
        }
        for (size_t l = 0; l < lanes.size(); ++l) {
            const auto& p = lanes[l].points;
            const int n = int(p.size());
            if (n < 2) continue;
            // (the outline's box against the lane's first: most lanes are nowhere near)
            bool near = false;
            for (const V3& v : p)
                if (v[0] >= in.shape.x0 && v[0] <= in.shape.x1 && v[2] >= in.shape.z0 && v[2] <= in.shape.z1) { near = true; break; }
            if (!near) continue;
            for (int i = 0; i < n;) {
                if (!in.shape.contains(p[size_t(i)])) { ++i; continue; }
                int e = i;
                while (e + 1 < n && in.shape.contains(p[size_t(e + 1)])) ++e;
                Link k;
                k.lane = int(l);
                k.in = i > 0 ? i - 1 : -1;
                k.out = e + 1 < n ? e + 1 : -1;
                if (k.in >= 0) k.in_side = in.shape.side_crossed(p[size_t(k.in)], p[size_t(i)]), k.in_dir = direction_at(p, k.in);
                if (k.out >= 0) k.out_side = in.shape.side_crossed(p[size_t(e)], p[size_t(k.out)]), k.out_dir = direction_at(p, k.out);
                if (k.in < 0 && k.out >= 0) keep_from[l] = std::max(keep_from[l], k.out); // (begins inside: from its way out)
                if (k.out < 0 && k.in >= 0) keep_to[l] = std::min(keep_to[l], k.in);       // (ends inside: to its way in)
                if (k.in >= 0 || k.out >= 0) in.links.push_back(k);
                i = e + 1;
            }
        }
        if (!in.links.empty()) intersections.push_back(std::move(in));
    }

    TrafficLanes out;
    out.kind = TrafficLanes::Kind::planner;
    std::vector<int> index(lanes.size(), -1); // each lane's in `out`; -1: left out (inside an intersection throughout)
    for (size_t l = 0; l < lanes.size(); ++l) {
        TrafficLanes::Lane lane;
        lane.name = lanes[l].name;
        lane.lane_changes = lanes[l].changes;
        const bool cut = keep_from[l] > 0 || keep_to[l] < int(lanes[l].points.size()) - 1;
        lane.loop = lanes[l].loop && !cut;
        for (int i = keep_from[l]; i <= keep_to[l]; ++i) {
            TrafficLanes::Point pt;
            pt.position = lanes[l].points[size_t(i)];
            pt.position[1] += kOverRoad;
            pt.speed_limit = limit[l][size_t(i)] / 3.6f;
            lane.points.push_back(pt);
        }
        if (lane.points.size() < 2) continue;
        set_radii(lane);
        index[l] = int(out.lanes.size());
        out.lanes.push_back(std::move(lane));
    }
    if (out.lanes.empty()) return fail(error, "no lane outside the intersections");
    // A point of lane `l` by its index in the resampled lane; -1 when it was cut away.
    const auto kept = [&](int l, int i) {
        return index[size_t(l)] < 0 || i < keep_from[size_t(l)] || i > keep_to[size_t(l)] ? -1 : i - keep_from[size_t(l)];
    };

    // The ways through each intersection, as the planner allows them.
    for (const Intersection& in : intersections) {
        // Its sides that lanes both come in by and go out by, with those lanes in order: the ones coming in from the
        // nearest the ones going out, the ones going out from the nearest the ones coming in (inside lanes first).
        struct Side {
            std::vector<int> entries, exits; // links
            V3 entry_dir{}, exit_dir{}, entries_at{}, exits_at{};
        };
        std::map<int, Side> sides;
        for (size_t k = 0; k < in.links.size(); ++k) {
            const Link& lk = in.links[k];
            if (lk.in >= 0) sides[lk.in_side].entries.push_back(int(k));
            if (lk.out >= 0) sides[lk.out_side].exits.push_back(int(k));
        }
        const auto in_at = [&](int k) { return lanes[size_t(in.links[size_t(k)].lane)].points[size_t(in.links[size_t(k)].in)]; };
        const auto out_at = [&](int k) { return lanes[size_t(in.links[size_t(k)].lane)].points[size_t(in.links[size_t(k)].out)]; };
        for (auto it = sides.begin(); it != sides.end();) {
            Side& s = it->second;
            if (s.entries.empty() || s.exits.empty()) { it = sides.erase(it); continue; }
            for (int k : s.entries) s.entry_dir = s.entry_dir + in.links[size_t(k)].in_dir, s.entries_at = s.entries_at + in_at(k);
            for (int k : s.exits) s.exit_dir = s.exit_dir + in.links[size_t(k)].out_dir, s.exits_at = s.exits_at + out_at(k);
            s.entry_dir = unit(s.entry_dir), s.exit_dir = unit(s.exit_dir);
            s.entries_at = s.entries_at * (1.0f / float(s.entries.size())), s.exits_at = s.exits_at * (1.0f / float(s.exits.size()));
            std::stable_sort(s.entries.begin(), s.entries.end(), [&](int a, int b) { return length(in_at(a) - s.exits_at) < length(in_at(b) - s.exits_at); });
            std::stable_sort(s.exits.begin(), s.exits.end(), [&](int a, int b) { return length(out_at(a) - s.entries_at) < length(out_at(b) - s.entries_at); });
            ++it;
        }
        std::set<std::pair<int, int>> barred; // links, from and to
        for (const auto& [si, s] : sides) {
            if (s.entries.size() < 2) continue;
            // No U-turn across another lane.
            for (size_t i = 1; i < s.entries.size(); ++i)
                for (int x : s.exits) barred.insert({s.entries[i], x});
            for (const auto& [xi, x] : sides) {
                if (x.exits.size() < 2) continue;
                // A turn only from the lane nearest that way.
                if (dot(s.entry_dir, x.exit_dir) < 0.5f) {
                    const size_t turner = length(in_at(s.entries.front()) - x.exits_at) < length(in_at(s.entries.back()) - x.exits_at) ? 0 : s.entries.size() - 1;
                    for (size_t i = 0; i < s.entries.size(); ++i)
                        if (i != turner)
                            for (int e : x.exits) barred.insert({s.entries[i], e});
                }
                // No changing lanes on the way through (the planner lets it pass when nothing else is in the
                // intersection: our traffic doesn't give way, so never).
                if (s.entries.size() == x.exits.size() && dot(s.entry_dir, x.exit_dir) > -0.5f)
                    for (size_t i = 0; i < s.entries.size(); ++i)
                        for (size_t j = 0; j < x.exits.size(); ++j)
                            if (i != j) barred.insert({s.entries[i], x.exits[j]});
            }
        }

        for (size_t e = 0; e < in.links.size(); ++e) {
            const Link& from = in.links[e];
            if (from.in < 0) continue;
            const int a = kept(from.lane, from.in);
            if (a < 0) continue;
            struct Way {
                int link;
                float weight;
            };
            std::vector<Way> ways;
            bool own = false; // its own lane goes on through
            for (size_t x = 0; x < in.links.size(); ++x) {
                const Link& to = in.links[x];
                if (to.out < 0 || barred.count({int(e), int(x)})) continue;
                if (x == e) { own = kept(to.lane, to.out) >= 0; continue; }
                if (to.lane == from.lane) continue;
                if (in.disallowed.count({lanes[size_t(from.lane)].id, lanes[size_t(to.lane)].id})) continue;
                if (dot(from.in_dir, to.out_dir) < -0.5f) continue; // (no U-turns)
                if (kept(to.lane, to.out) < 0) continue;
                // As the planner picks: more likely the straighter.
                ways.push_back({int(x), dot(from.in_dir, to.out_dir) + 1.1f});
            }
            float left = own ? 2.1f : 0;
            for (const Way& w : ways) left += w.weight;
            for (const Way& w : ways) {
                const Link& to = in.links[size_t(w.link)];
                const int b = kept(to.lane, to.out);
                const V3 p1 = lanes[size_t(from.lane)].points[size_t(from.in)], p2 = lanes[size_t(to.lane)].points[size_t(to.out)];
                const float gap = length(p2 - p1);
                float cb = 0.5f, ce = 0.5f;
                if (const auto h = in.handles.find({lanes[size_t(from.lane)].id, lanes[size_t(to.lane)].id}); h != in.handles.end())
                    cb = h->second.first, ce = h->second.second;
                // The way across: a Bézier curve from one to the other, its handles half the gap long along each
                // (TurnTrajectory), its points within it.
                const V3 c1 = p1 + from.in_dir * (gap * cb), c2 = p2 - to.out_dir * (gap * ce);
                TrafficLanes::Lane way;
                way.name = in.name + ": " + lanes[size_t(from.lane)].name + " to " + lanes[size_t(to.lane)].name;
                way.lane_changes = false;
                const int steps = std::max(3, int(std::ceil(gap / kStep)));
                const int from_out = index[size_t(from.lane)], to_out = index[size_t(to.lane)];
                const float limit_here = std::min(out.lanes[size_t(from_out)].points[size_t(a)].speed_limit, out.lanes[size_t(to_out)].points[size_t(b)].speed_limit);
                for (int i = 1; i < steps; ++i) {
                    const float t = float(i) / float(steps), u = 1 - t;
                    TrafficLanes::Point pt;
                    pt.position = p1 * (u * u * u) + c1 * (3 * u * u * t) + c2 * (3 * u * t * t) + p2 * (t * t * t);
                    pt.position[1] += kOverRoad;
                    pt.speed_limit = limit_here;
                    way.points.push_back(pt);
                }
                set_radii(way);
                const int way_lane = int(out.lanes.size());
                const int last = int(way.points.size()) - 1;
                out.lanes.push_back(std::move(way));
                // Signalled as a turn: left when it turns the way up x forward points (the tracks' world's left).
                const V3 d1 = from.in_dir, d2 = to.out_dir;
                const float turn = d1[2] * d2[0] - d1[0] * d2[2]; // (up x d1) . d2
                const float angle = std::acos(std::clamp(dot(d1, d2), -1.0f, 1.0f));
                const TrafficLanes::Signal signal = angle < 0.5f ? TrafficLanes::Signal::none : turn > 0 ? TrafficLanes::Signal::left : TrafficLanes::Signal::right;
                TrafficLanes::Junction j;
                j.name = out.lanes.back().name;
                j.from_lane = from_out, j.from_point = a, j.to_lane = way_lane, j.to_point = 0;
                j.chance = left > 0 ? std::clamp(w.weight / left, 0.0f, 1.0f) : 1;
                j.when_taken = signal, j.signal_before = 50, j.signal_after = 10;
                left -= w.weight;
                out.junctions.push_back(j);
                TrafficLanes::Junction on;
                on.name = j.name + " end";
                on.from_lane = way_lane, on.from_point = last, on.to_lane = to_out, on.to_point = b;
                on.lane_end = true;
                out.junctions.push_back(on);
            }
        }
    }
    return out;
}

} // namespace openac
