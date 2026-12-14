#include "openac/sim/racing_line.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace openac::sim {

namespace {

constexpr double kStep = 2;        // m between points, about
constexpr double kLoopGap = 40;    // m: a line whose ends are nearer than this is a lap
constexpr double kBendSpan = 6;    // m either side a bend is taken over: a recorded line wavers
constexpr double kHeightSpan = 12; // m either side slopes and crests are
// The road past the AI file's edges (docs/RACE.md "The road's width"): looked for across the road every so often, ...
constexpr double kWidenEvery = 10; // m along the line
constexpr double kAcrossStep = 0.5; // m between the looks across
constexpr double kFurthest = 30;   // m past an edge, at most
constexpr double kStepUp = 0.06;   // m above or below the road's own slope: a kerb, a step, another level
constexpr double kStandsAt[] = {0.25, 0.6}; // m above the road: looked along for a rail or a wall standing on it
constexpr double kStandsOff = 0.1; // m: the edge kept off one
// ... and taken only where it holds along a stretch, comes in gradually and is worth having.
constexpr double kSteady = 80;     // m either side it must be found
constexpr double kTaper = 0.1;     // m wider for each m along, at most
constexpr double kLeast = 2;       // m
constexpr double kWidest = 15;     // m

double turn_between(const V3& a, const V3& b) { // + to the left (from above, +x left of +z)
    return std::atan2(a.z * b.x - a.x * b.z, a.x * b.x + a.z * b.z);
}

} // namespace

size_t RacingLine::index(long i) const {
    const long n = long(points_.size());
    return size_t(loop_ ? ((i % n) + n) % n : std::clamp(i, 0L, n - 1));
}

double RacingLine::wrap(double a) const {
    if (!loop_) return std::clamp(a, 0.0, length_);
    a = std::fmod(a, length_);
    return a < 0 ? a + length_ : a;
}

double RacingLine::value(const std::vector<double>& of, double along) const {
    const double x = wrap(along) / step_;
    const long i = long(x);
    const double t = x - double(i);
    return of[index(i)] * (1 - t) + of[index(i + 1)] * t;
}

LinePoint RacingLine::at(double along) const {
    const double x = wrap(along) / step_;
    const long i = long(x);
    const double t = x - double(i), u = 1 - t;
    const LinePoint &a = points_[index(i)], &b = points_[index(i + 1)];
    LinePoint p;
    p.position = a.position * u + b.position * t;
    p.forward = normalize(a.forward * u + b.forward * t);
    p.bend = a.bend * u + b.bend * t, p.slope = a.slope * u + b.slope * t, p.bank = a.bank * u + b.bank * t;
    p.crest = a.crest * u + b.crest * t, p.grip = a.grip * u + b.grip * t, p.kerb = a.kerb * u + b.kerb * t;
    p.left = a.left * u + b.left * t, p.right = a.right * u + b.right * t;
    return p;
}

double RacingLine::project(const V3& at, long first, long count) const {
    double best = std::numeric_limits<double>::infinity(), along = 0;
    for (long k = first; k < first + count; ++k) {
        if (!loop_ && (k < 0 || k + 1 >= long(points_.size()))) continue;
        const size_t i = index(k);
        const V3 &a = points_[i].position, &b = points_[index(k + 1)].position;
        const double dx = b.x - a.x, dz = b.z - a.z, d2 = dx * dx + dz * dz;
        const double t = d2 > 0 ? std::clamp(((at.x - a.x) * dx + (at.z - a.z) * dz) / d2, 0.0, 1.0) : 0.0;
        // Height counts too: a road may cross over itself.
        const double ex = at.x - a.x - dx * t, ez = at.z - a.z - dz * t, ey = at.y - a.y - (b.y - a.y) * t;
        const double e = ex * ex + ez * ez + ey * ey;
        if (e < best) best = e, along = (double(i) + t) * step_;
    }
    return wrap(along);
}

double RacingLine::find(const V3& at) const { return project(at, 0, long(points_.size())); }

double RacingLine::near(const V3& at, double from, double reach) const {
    const long half = long(reach / step_) + 1;
    return project(at, long(wrap(from) / step_) - half, 2 * half + 1);
}

double RacingLine::left_of(const V3& p, double along) const {
    const LinePoint l = at(along);
    return dot(p - l.position, l.to_left());
}

void RacingLine::widen(const Ground& ground) {
    const long n = std::max(1L, std::lround(length_ / kWidenEvery));
    const double every = length_ / double(n);
    const long samples = loop_ ? n : n + 1;
    // How far the road goes on past each edge: across the same physical mesh as the road at the edge, on a surface that
    // counts as track (not the pit lane, not a wall), with no step from the road's own slope.
    std::vector<double> past[2] = {std::vector<double>(size_t(samples)), std::vector<double>(size_t(samples))};
    for (long i = 0; i < samples; ++i) {
        const LinePoint p = at(double(i) * every);
        const V3 to_left = p.to_left();
        auto look = [&](double x) -> std::optional<RayHit> {
            auto hit = ground.cast(p.position + to_left * x + V3{0, 3, 0}, {0, -1, 0}, 8);
            if (!hit || hit->mesh < 0 || hit->surface < 0 || hit->normal.y < 0.5) return std::nullopt;
            const Surface& s = ground.surface(hit->surface);
            if (!s.valid_track || s.pitlane || s.wall) return std::nullopt;
            return hit;
        };
        for (int side = 0; side < 2; ++side) {
            const double dir = side ? 1 : -1, edge = side ? p.left : -p.right;
            if (dir * edge < 2 * kAcrossStep) continue;
            const auto a = look(edge - 2 * dir * kAcrossStep), b = look(edge - dir * kAcrossStep);
            if (!a || !b || a->mesh != b->mesh) continue;
            double x = edge - dir * kAcrossStep, y = b->point.y, slope = (b->point.y - a->point.y) / kAcrossStep;
            while (dir * (x - edge) < kFurthest) {
                const auto c = look(x + dir * kAcrossStep);
                if (!c || c->mesh != b->mesh || std::fabs(c->point.y - (y + slope * kAcrossStep)) > kStepUp) break;
                // Nothing standing between the two looks: a rail or a wall is thinner than the step between them.
                bool stands = false;
                for (const double up : kStandsAt) {
                    const auto w = ground.cast(p.position + to_left * x + V3{0, y - p.position.y + up, 0}, to_left * dir, kAcrossStep + 0.05);
                    stands |= w && w->normal.y < 0.7;
                }
                if (stands) break;
                slope = (c->point.y - y) / kAcrossStep, y = c->point.y, x += dir * kAcrossStep;
            }
            past[side][size_t(i)] = std::max(0.0, dir * (x - edge));
        }
    }
    auto sample = [&](const std::vector<double>& of, long i) { return loop_ ? of[size_t(((i % samples) + samples) % samples)] : (i < 0 || i >= samples ? 0.0 : of[size_t(i)]); };
    const long k = std::lround(kSteady / every);
    std::vector<double> added(points_.size());
    for (int side = 0; side < 2; ++side) {
        std::vector<double> w(static_cast<size_t>(samples));
        for (long i = 0; i < samples; ++i) {
            double least = kWidest;
            for (long j = -k; j <= k; ++j) least = std::min(least, sample(past[side], i + j));
            w[size_t(i)] = least >= kLeast ? least : 0;
        }
        for (int round = 0; round < (loop_ ? 2 : 1); ++round) // (around twice: a loop's end tapers into its start)
            for (long i = 0; i < samples; ++i) {
                const double before = i > 0 || loop_ ? w[size_t((i - 1 + samples) % samples)] : 0;
                w[size_t(i)] = std::min(w[size_t(i)], before + kTaper * every);
            }
        for (int round = 0; round < (loop_ ? 2 : 1); ++round)
            for (long i = samples - 1; i >= 0; --i) {
                const double after = i + 1 < samples || loop_ ? w[size_t((i + 1) % samples)] : 0;
                w[size_t(i)] = std::min(w[size_t(i)], after + kTaper * every);
            }
        for (size_t j = 0; j < points_.size(); ++j) {
            const double x = double(j) * step_ / every;
            const long i = long(x);
            const double t = x - double(i), more = sample(w, i) * (1 - t) + sample(w, i + 1) * t;
            (side ? points_[j].left : points_[j].right) += more;
            added[j] = std::max(added[j], more);
        }
    }
    for (const double more : added)
        if (more > 0.01) widened_ += step_, widest_ = std::max(widest_, more);

    // A rail or a wall standing within the edges: walked to from the line along the road's surface, looked along at
    // kStandsAt above it; the edge brought in to it, less kStandsOff. Each look holds for the stretch to either side.
    std::vector<double> stands[2] = {std::vector<double>(size_t(samples), 1e9), std::vector<double>(size_t(samples), 1e9)};
    for (long i = 0; i < samples; ++i) {
        const double along = double(i) * every;
        const LinePoint p = at(along);
        const V3 to_left = p.to_left();
        auto height = [&](double x) -> std::optional<double> {
            const auto h = ground.cast(p.position + to_left * x + V3{0, 3, 0}, {0, -1, 0}, 8);
            return h && h->normal.y >= 0.5 ? std::optional<double>(h->point.y) : std::nullopt;
        };
        for (int side = 0; side < 2; ++side) {
            const double dir = side ? 1 : -1, edge = side ? p.left : p.right;
            double x = 0;
            std::optional<double> y = height(0);
            while (y && std::fabs(x) < edge) {
                const double next = x + dir * kAcrossStep;
                const std::optional<double> ny = height(next);
                const V3 run = to_left * (dir * kAcrossStep) + V3{0, ny ? *ny - *y : 0.0, 0};
                const double len = sim::length(run);
                double found = 1e9;
                for (const double up : kStandsAt)
                    if (const auto w = ground.cast(p.position + to_left * x + V3{0, *y - p.position.y + up, 0}, run / len, len); w && w->normal.y < 0.7)
                        found = std::min(found, std::fabs(x) + w->distance * kAcrossStep / len);
                if (found < 1e9) {
                    stands[side][size_t(i)] = found;
                    break;
                }
                x = next, y = ny;
            }
        }
    }
    std::vector<char> brought(points_.size());
    for (int side = 0; side < 2; ++side)
        for (size_t j = 0; j < points_.size(); ++j) {
            const long i = long(double(j) * step_ / every);
            auto look = [&](long k) { return loop_ ? stands[side][size_t(((k % samples) + samples) % samples)] : k < 0 || k >= samples ? 1e9 : stands[side][size_t(k)]; };
            const double wall = std::min(look(i), look(i + 1)) - kStandsOff;
            double& edge = side ? points_[j].left : points_[j].right;
            if (wall < edge) edge = std::max(wall, 0.0), brought[j] = 1;
        }
    for (const char b : brought) narrowed_ += b ? step_ : 0;
}

std::optional<RacingLine> RacingLine::make(const ac::AiLine& line, const Ground* ground) {
    std::vector<ac::AiLine::Point> raw;
    for (const ac::AiLine::Point& p : line.points) { // (a point twice in one place has no direction)
        if (!raw.empty() && std::hypot(p.position[0] - raw.back().position[0], p.position[2] - raw.back().position[2]) < 0.05f) continue;
        raw.push_back(p);
    }
    if (raw.size() < 3) return std::nullopt;
    auto level = [&](size_t a, size_t b) {
        return V3{raw[b].position[0] - raw[a].position[0], 0, raw[b].position[2] - raw[a].position[2]};
    };
    RacingLine out;
    const V3 first = normalize(level(0, 1));
    out.loop_ = sim::length(level(raw.size() - 1, 0)) < kLoopGap && raw.size() > 20;
    // A lap recorded past its start: its end taken off until the start is ahead of it.
    while (out.loop_ && raw.size() > 20 && dot(level(raw.size() - 1, 0), first) < 0.5) raw.pop_back();
    std::vector<double> at{0};
    for (size_t i = 1; i < raw.size(); ++i) at.push_back(at.back() + sim::length(level(i - 1, i)));
    if (out.loop_) at.push_back(at.back() + sim::length(level(raw.size() - 1, 0))), raw.push_back(raw.front());
    out.length_ = at.back();
    if (out.length_ < 20) return std::nullopt;
    const long n = std::max(8L, std::lround(out.length_ / kStep));
    out.step_ = out.length_ / double(n);
    out.points_.resize(size_t(out.loop_ ? n : n + 1));
    for (size_t i = 0, k = 0; i < out.points_.size(); ++i) {
        const double s = double(i) * out.step_;
        while (k + 2 < raw.size() && at[k + 1] < s) ++k;
        const ac::AiLine::Point &a = raw[k], &b = raw[k + 1];
        const double t = std::clamp((s - at[k]) / std::max(at[k + 1] - at[k], 1e-9), 0.0, 1.0);
        auto mix = [&](float x, float y) { return double(x) + (double(y) - double(x)) * t; };
        LinePoint& p = out.points_[i];
        p.position = {mix(a.position[0], b.position[0]), mix(a.position[1], b.position[1]), mix(a.position[2], b.position[2])};
        p.left = mix(a.left, b.left), p.right = mix(a.right, b.right);
    }
    const long count = long(out.points_.size());
    auto pos = [&](long i) -> const V3& { return out.points_[out.index(i)].position; };
    auto between = [&](long a, long b) { // the way from one to the other, level
        const V3 d = pos(b) - pos(a);
        return V3{d.x, 0, d.z};
    };
    for (long i = 0; i < count; ++i) out.points_[size_t(i)].forward = normalize(between(i - 1, i + 1));
    if (ground)
        for (LinePoint& p : out.points_)
            if (const auto hit = ground->cast(p.position + V3{0, 1.5, 0}, {0, -1, 0}, 6); hit && hit->normal.y > 0.3) {
                p.position.y = hit->point.y;
                p.bank = -std::asin(std::clamp(dot(hit->normal, p.to_left()), -1.0, 1.0));
                if (hit->surface >= 0) {
                    const Surface& surface = ground->surface(hit->surface);
                    p.grip = surface.friction, p.kerb = surface.key.find("KERB") != std::string::npos ? 1 : 0;
                }
            }
    // Bends, slopes and crests over a stretch either side; the bank's mean over the same as the bends'.
    const long b = std::max(1L, std::lround(kBendSpan / out.step_)), h = std::max(1L, std::lround(kHeightSpan / out.step_));
    std::vector<double> bank(out.points_.size());
    for (long i = 0; i < count; ++i) {
        LinePoint& p = out.points_[size_t(i)];
        const V3 in = between(i - b, i), away = between(i, i + b);
        const double run = 0.5 * (sim::length(in) + sim::length(away));
        if (run > 0 && sim::length(in) > 0 && sim::length(away) > 0) p.bend = turn_between(in, away) / run;
        const double l0 = sim::length(between(i - h, i)), l1 = sim::length(between(i, i + h));
        const double s0 = l0 > 0 ? (pos(i).y - pos(i - h).y) / l0 : 0, s1 = l1 > 0 ? (pos(i + h).y - pos(i).y) / l1 : 0;
        p.slope = 0.5 * (s0 + s1);
        if (l0 + l1 > 0) p.crest = (s0 - s1) / (0.5 * (l0 + l1));
        double sum = 0;
        for (long k = -b; k <= b; ++k) sum += out.points_[out.index(i + k)].bank;
        bank[size_t(i)] = sum / double(2 * b + 1);
    }
    for (size_t i = 0; i < bank.size(); ++i) out.points_[i].bank = bank[i];
    if (ground) out.widen(*ground);
    return out;
}

} // namespace openac::sim
