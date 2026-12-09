#include "openac/sim/contact.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace openac::sim {

namespace {

using P = Footprint::P;
constexpr int kRounds = 8;
constexpr double kLeave = 0.005;     // m: left in each other, so that a touch lasts
constexpr double kPart = 10;         // 1/s: how fast the rest is parted
constexpr double kPartMost = 0.8;    // m/s
constexpr double kOnTop = 0.5;       // m: deeper in each other than this, they are beside each other
constexpr double kBeside = 0.1;      // m: no deeper in each other than this from the side, they are beside each other too
constexpr double kGiveFrom = 1;      // m/s: slower hits give nothing back

double turn(const P& o, const P& a, const P& b) { return (a.x - o.x) * (b.z - o.z) - (a.z - o.z) * (b.x - o.x); }

// The edge of `a` that `b` is furthest outside of (or least inside), and how far.
double best_edge(const std::vector<P>& a, const std::vector<P>& b, size_t& edge, P& out) {
    double best = -std::numeric_limits<double>::infinity();
    for (size_t i = 0; i < a.size(); ++i) {
        const P &p = a[i], &q = a[(i + 1) % a.size()];
        const double dx = q.x - p.x, dz = q.z - p.z, l = std::hypot(dx, dz);
        if (l < 1e-6) continue;
        const P n{dz / l, -dx / l}; // (outward)
        double least = std::numeric_limits<double>::infinity();
        for (const P& o : b) least = std::min(least, (o.x - p.x) * n.x + (o.z - p.z) * n.z);
        if (least > best) best = least, edge = i, out = n;
    }
    return best;
}

double height(const V3& on, const V3& up, const P& p) { return on.y - (up.x * (p.x - on.x) + up.z * (p.z - on.z)) / up.y; }

// One on top of the other: what they share, seen from above, and how deep the one above is in the other at its corners.
Touch on_top(const Footprint& a, const Footprint& b) {
    Touch t;
    const bool b_over = a.low + a.high < b.low + b.high;
    const Footprint &under = b_over ? a : b, &over = b_over ? b : a;
    t.normal = {0, b_over ? 1.0 : -1.0, 0};
    thread_local std::vector<P> shared, cut;
    shared = over.outline;
    for (size_t e = 0; e < under.outline.size() && !shared.empty(); ++e) {
        const P &p = under.outline[e], &q = under.outline[(e + 1) % under.outline.size()];
        cut.clear();
        for (size_t i = 0; i < shared.size(); ++i) {
            const P &u = shared[i], &v = shared[(i + 1) % shared.size()];
            const double du = turn(p, q, u), dv = turn(p, q, v);
            if (du >= 0) cut.push_back(u);
            if ((du > 0 && dv < 0) || (du < 0 && dv > 0)) cut.push_back({u.x + (v.x - u.x) * du / (du - dv), u.z + (v.z - u.z) * du / (du - dv)});
        }
        shared.swap(cut);
    }
    // The furthest out in a few directions all round: enough to lie on.
    const size_t room = t.points.size();
    for (size_t k = 0; k < room && !shared.empty(); ++k) {
        const double x = std::cos(6.283185307179586 * double(k) / double(room)), z = std::sin(6.283185307179586 * double(k) / double(room));
        const P c = *std::max_element(shared.begin(), shared.end(), [&](const P& u, const P& v) { return u.x * x + u.z * z < v.x * x + v.z * z; });
        const double roof = height(under.top, under.up, c), floor = height(over.bottom, over.up, c);
        bool had = roof <= floor;
        for (int i = 0; i < t.count && !had; ++i) had = std::hypot(t.points[size_t(i)].x - c.x, t.points[size_t(i)].z - c.z) < 0.05;
        if (!had) t.points[size_t(t.count)] = {c.x, (roof + floor) / 2, c.z}, t.depth[size_t(t.count++)] = roof - floor;
    }
    return t;
}

} // namespace

void footprint(const CarSim& car, Footprint& out) {
    const CarState& s = car.state();
    const M3 R = s.rotation.matrix();
    thread_local std::vector<P> at;
    at.clear();
    std::array<float, 3> lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    out.low = std::numeric_limits<double>::infinity(), out.high = -out.low;
    for (const auto& h : car.spec().hull) {
        const V3 p = s.position + R * V3{h[0], h[1], h[2]};
        for (size_t k = 0; k < 3; ++k) lo[k] = std::min(lo[k], h[k]), hi[k] = std::max(hi[k], h[k]);
        at.push_back({p.x, p.z}), out.low = std::min(out.low, p.y), out.high = std::max(out.high, p.y);
    }
    int up = 1;
    for (int k = 0; k < 3; ++k)
        if (std::fabs(R.column(k).y) > std::fabs(R.column(up).y) + 1e-9) up = k;
    const V3 axis = R.column(up);
    const bool over = axis.y < 0; // (upside down)
    const V3 middle = s.position + R * V3{(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2};
    const double half = (hi[size_t(up)] - lo[size_t(up)]) / 2;
    out.up = over ? -axis : axis, out.top = middle + out.up * half, out.bottom = middle - out.up * half;
    std::sort(at.begin(), at.end(), [](const P& a, const P& b) { return a.x < b.x || (a.x == b.x && a.z < b.z); });
    // The points' convex outline: along the bottom, then back along the top.
    std::vector<P>& o = out.outline;
    o.clear();
    for (const P& p : at) {
        while (o.size() >= 2 && turn(o[o.size() - 2], o.back(), p) <= 1e-9) o.pop_back();
        o.push_back(p);
    }
    const size_t bottom = o.size() + 1;
    for (size_t i = at.size(); i-- > 0;) {
        if (i + 1 == at.size()) continue;
        while (o.size() >= bottom && turn(o[o.size() - 2], o.back(), at[i]) <= 1e-9) o.pop_back();
        o.push_back(at[i]);
    }
    if (o.size() > 1) o.pop_back();
}

double apart(const Footprint& a, const Footprint& b) {
    if (a.outline.size() < 3 || b.outline.size() < 3) return std::numeric_limits<double>::infinity();
    size_t edge = 0;
    P n;
    return std::max(best_edge(a.outline, b.outline, edge, n), best_edge(b.outline, a.outline, edge, n));
}

Touch touch(const Footprint& a, const Footprint& b, double height) {
    Touch t;
    const double low = std::max(a.low, b.low), high = std::min(a.high, b.high);
    if (high <= low || a.outline.size() < 3 || b.outline.size() < 3) return t;
    size_t ea = 0, eb = 0;
    P na, nb;
    const double da = best_edge(a.outline, b.outline, ea, na);
    if (da >= 0) return t;
    const double db = best_edge(b.outline, a.outline, eb, nb);
    if (db >= 0) return t;
    if (const double in = -std::max(da, db); in > kBeside) {
        const Touch over = on_top(a, b);
        const double deepest = *std::max_element(over.depth.begin(), over.depth.end());
        if (deepest < std::min(kOnTop, in)) return over; // (none of it touching too)
    }
    // The edge of one that the other is least inside of, and the other's edge that faces it, cut to its ends.
    const bool of_b = db > da + 1e-4;
    const std::vector<P>&ref = of_b ? b.outline : a.outline, &other = of_b ? a.outline : b.outline;
    const size_t e = of_b ? eb : ea;
    const P n = of_b ? nb : na, p = ref[e], q = ref[(e + 1) % ref.size()];
    const double l = std::hypot(q.x - p.x, q.z - p.z);
    const P way{(q.x - p.x) / l, (q.z - p.z) / l};
    size_t facing = 0;
    double most = std::numeric_limits<double>::infinity();
    for (size_t i = 0; i < other.size(); ++i) {
        const P &u = other[i], &v = other[(i + 1) % other.size()];
        const double m = std::hypot(v.x - u.x, v.z - u.z);
        if (m < 1e-6) continue;
        const double d = ((v.z - u.z) * n.x - (v.x - u.x) * n.z) / m;
        // (with its deeper end: of two that face alike, the one that is in)
        const double deep = std::min((u.x - p.x) * n.x + (u.z - p.z) * n.z, (v.x - p.x) * n.x + (v.z - p.z) * n.z);
        if (d + deep < most) most = d + deep, facing = i;
    }
    P u = other[facing], v = other[(facing + 1) % other.size()];
    const double su = (u.x - p.x) * way.x + (u.z - p.z) * way.z, sv = (v.x - p.x) * way.x + (v.z - p.z) * way.z;
    auto cut = [&](double to) {
        const double k = std::fabs(sv - su) > 1e-9 ? std::clamp((to - su) / (sv - su), 0.0, 1.0) : 0.0;
        return P{u.x + (v.x - u.x) * k, u.z + (v.z - u.z) * k};
    };
    const double from = std::clamp(std::min(su, sv), 0.0, l), to = std::clamp(std::max(su, sv), 0.0, l);
    const double y = std::clamp(height, low, high);
    t.normal = of_b ? V3{-n.x, 0, -n.z} : V3{n.x, 0, n.z};
    for (const double at : {from, to}) {
        const P c = cut(at);
        const double depth = -((c.x - p.x) * n.x + (c.z - p.z) * n.z);
        if (depth <= 0 || (t.count == 1 && to - from < 0.02)) continue;
        t.points[size_t(t.count)] = {c.x + n.x * depth / 2, y, c.z + n.z * depth / 2}, t.depth[size_t(t.count++)] = depth;
    }
    return t;
}

void solve(std::vector<Contact>& contacts) {
    struct Point {
        Contact* c;
        M3 ia, ib; // the cars' inverse inertia, world
        V3 at, n;
        double wants = 0; // m/s apart along the normal
        double give = 0;  // m/s for each N s
        double pushed = 0;
        V3 rubbed;
    };
    thread_local std::vector<Point> points;
    points.clear();
    auto apart_speed = [](const Point& p) { return p.c->b->velocity_at(p.at) - p.c->a->velocity_at(p.at); };
    auto give = [](const Point& p, const V3& way) {
        const CarSim &a = *p.c->a, &b = *p.c->b;
        const V3 ra = p.at - a.state().position, rb = p.at - b.state().position;
        return 1 / double(a.spec().mass) + 1 / double(b.spec().mass) + dot(cross(p.ia * cross(ra, way), ra) + cross(p.ib * cross(rb, way), rb), way);
    };
    for (Contact& c : contacts) {
        c.approach = c.slide = 0;
        const M3 ia = c.a->inverse_inertia(), ib = c.b->inverse_inertia();
        for (int i = 0; i < c.touch.count; ++i) {
            Point p{&c, ia, ib, c.touch.points[size_t(i)], c.touch.normal, 0, 0, 0, {}};
            const V3 v = apart_speed(p);
            const double vn = dot(v, p.n);
            p.give = give(p, p.n);
            p.wants = std::max(vn < -kGiveFrom ? -kGiveBack * vn : 0.0, std::min(kPartMost, kPart * std::max(0.0, c.touch.depth[size_t(i)] - kLeave)));
            c.approach = std::max(c.approach, -vn), c.slide = std::max(c.slide, length(v - p.n * vn));
            points.push_back(p);
        }
    }
    for (int round = 0; round < kRounds; ++round)
        for (Point& p : points) {
            V3 v = apart_speed(p);
            const double was = p.pushed;
            p.pushed = std::max(0.0, was + (p.wants - dot(v, p.n)) / p.give);
            const V3 push = p.n * (p.pushed - was);
            p.c->a->push(-push, p.at), p.c->b->push(push, p.at);
            v = apart_speed(p);
            const V3 along = v - p.n * dot(v, p.n);
            const double speed = length(along);
            if (speed < 1e-6) continue;
            V3 rub = p.rubbed - along / give(p, along / speed);
            if (const double l = length(rub), most = kRub * p.pushed; l > most) rub = rub * (most / l);
            const V3 more = rub - p.rubbed;
            p.rubbed = rub;
            p.c->a->push(-more, p.at), p.c->b->push(more, p.at);
        }
}

} // namespace openac::sim
