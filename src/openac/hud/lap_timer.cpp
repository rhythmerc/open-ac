#include "openac/hud/lap_timer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace openac::hud {

namespace {

constexpr double kNearLine = 30.0;  // m: further off the line than this, the next search covers all of it
constexpr double kWindow = 60.0;    // m each way along the line searched near the last place
constexpr double kNoLineLap = 10.0; // s: without an AI line, the shortest crossing that ends a lap
constexpr double kSameLine = 1.0;   // m: laps on lines whose lengths differ by more are not compared

} // namespace

std::vector<Gate> timing_gates(const std::vector<ac::TrackPlace>& places) {
    std::vector<Gate> out;
    for (int n = 0;; ++n) {
        const std::string left = "AC_TIME_" + std::to_string(n) + "_L", right = "AC_TIME_" + std::to_string(n) + "_R";
        const ac::TrackPlace *l = nullptr, *r = nullptr;
        for (const ac::TrackPlace& p : places) {
            if (p.name == left) l = &p;
            if (p.name == right) r = &p;
        }
        if (!l || !r) break;
        Gate g;
        g.left = {l->position()[0], l->position()[2]};
        g.right = {r->position()[0], r->position()[2]};
        // Forward has the left end on its left (+x is left of +z). The way the nodes are turned says nothing: on some stock
        // tracks they face across the road or back along it.
        const double fx = g.right[1] - g.left[1], fz = g.left[0] - g.right[0];
        const double len = std::hypot(fx, fz);
        if (len > 1e-6) g.forward = {fx / len, fz / len};
        out.push_back(g);
    }
    return out;
}

double LineProgress::project(size_t from, size_t count, double x, double z, double& best_d2) const {
    const auto& pts = line_->points;
    const size_t segments = pts.size() - 1;
    double best = -1;
    for (size_t k = 0; k < count; ++k) {
        const size_t i = (from + k) % segments;
        const auto &a = pts[i], &b = pts[i + 1];
        const double ax = a.position[0], az = a.position[2], dx = b.position[0] - ax, dz = b.position[2] - az;
        const double len2 = dx * dx + dz * dz;
        const double t = len2 > 0 ? std::clamp(((x - ax) * dx + (z - az) * dz) / len2, 0.0, 1.0) : 0.0;
        const double px = ax + dx * t - x, pz = az + dz * t - z, d2 = px * px + pz * pz;
        if (d2 < best_d2) best_d2 = d2, best = a.distance + (b.distance - a.distance) * t;
    }
    return best;
}

double LineProgress::find(double x, double z) {
    along_ = -1;
    return update(x, z);
}

double LineProgress::update(double x, double z) {
    const auto& pts = line_->points;
    const size_t segments = pts.size() - 1;
    double d2 = 1e300;
    if (along_ >= 0) {
        // The segments within kWindow of the last place, both ways round.
        const auto it = std::lower_bound(pts.begin(), pts.end(), along_,
                                         [](const ac::AiLine::Point& p, double d) { return p.distance < d; });
        const size_t at = std::min(size_t(it - pts.begin()), segments - 1);
        size_t back = 0, ahead = 0;
        for (double run = 0; back < segments && run < kWindow; ++back) {
            const size_t i = (at + segments - back - 1) % segments;
            run += pts[i + 1].distance - pts[i].distance;
        }
        for (double run = 0; ahead < segments && run < kWindow; ++ahead) {
            const size_t i = (at + ahead) % segments;
            run += pts[i + 1].distance - pts[i].distance;
        }
        const double found = project((at + segments - back) % segments, std::min(back + ahead, segments), x, z, d2);
        if (found >= 0 && d2 <= kNearLine * kNearLine) return along_ = found;
    }
    d2 = 1e300;
    const double found = project(0, segments, x, z, d2);
    return along_ = std::max(found, 0.0);
}

LapTimer::LapTimer(std::vector<Gate> gates, const ac::AiLine* line, Options options)
    : gates_(std::move(gates)), options_(options) {
    state_.sector_count = int(gates_.size());
    if (line && line->points.size() >= 2 && line->length() > 0) {
        progress_.emplace(*line);
        if (!gates_.empty()) {
            const Gate& g = gates_[0];
            LineProgress at_start(*line);
            start_along_ = at_start.update((g.left[0] + g.right[0]) / 2, (g.left[1] + g.right[1]) / 2);
        }
    }
}

double LapTimer::lap_distance(double along) const {
    const double length = progress_->length();
    double d = std::fmod(along - start_along_, length);
    return d < 0 ? d + length : d;
}

void LapTimer::restart() {
    placed_ = false;
    state_.lap = 0, state_.time = 0, state_.valid = true, state_.invalid = Invalid::None, state_.wheels_off = 0;
    state_.sectors.clear(), state_.delta.reset(), state_.delta_trend = 0, trend_from_.reset();
    next_gate_ = 0, lap_far_ = 0;
    trace_.clear();
}

void LapTimer::set_best(TracedLap best) {
    const double length = progress_ ? progress_->length() : 0;
    if (std::abs(best.length - length) > kSameLine) best.length = length, best.trace.clear();
    if (best.lap.sectors.size() != gates_.size()) best.lap.sectors.clear();
    state_.best = best.lap, state_.best_before.reset();
    before_ = best, best_ = std::move(best);
}

void LapTimer::new_session() {
    restart();
    state_.laps.clear(), state_.last.reset(), state_.session_best.reset();
    state_.best_at = -std::numeric_limits<double>::infinity(), state_.best_before.reset();
    session_best_.reset(), before_ = best_;
}

std::vector<double> LapTimer::splits() const {
    std::vector<double> out;
    for (size_t i = 1; progress_ && i < gates_.size(); ++i) {
        LineProgress at = *progress_;
        const Gate& g = gates_[i];
        out.push_back(lap_distance(at.find((g.left[0] + g.right[0]) / 2, (g.left[1] + g.right[1]) / 2)) / progress_->length());
    }
    return out;
}

std::vector<LapGap> lap_gap(const TracedLap& lap, const TracedLap& to, size_t most) {
    std::vector<LapGap> out;
    const size_t n = std::min(lap.trace.size(), to.trace.size());
    if (n < 2 || most < 3 || lap.length <= 0 || std::abs(lap.length - to.length) > kSameLine) return out;
    const size_t every = n / (most - 1) + 1;
    for (size_t i = 0; i < n; i += every) out.push_back({std::min(double(i) * kTraceStep / lap.length, 1.0), lap.trace[i] - to.trace[i]});
    out.push_back({1.0, lap.lap.time - to.lap.time});
    return out;
}

void LapTimer::start_lap(double at) {
    lap_start_ = at;
    state_.time = 0, state_.valid = true, state_.invalid = Invalid::None, state_.wheels_off = 0;
    state_.sectors.clear();
    next_gate_ = gates_.size() > 1 ? 1 : 0;
    lap_far_ = 0;
    trace_.assign(1, 0.0);
    state_.delta_trend = 0, trend_from_.reset(); // (the delta starts again from nothing)
}

void LapTimer::finish_lap(double at) {
    Lap lap;
    lap.time = at - lap_start_;
    lap.sectors = state_.sectors;
    if (next_gate_ == 0) {
        double done = 0;
        for (double s : lap.sectors) done += s;
        lap.sectors.push_back(lap.time - done);
    } else {
        state_.valid = false, state_.invalid = Invalid::MissedSplit;
    }
    lap.valid = state_.valid;
    state_.last = lap, state_.laps.push_back(lap);
    if (!lap.valid) return;
    const TracedLap traced{lap, progress_ ? progress_->length() : 0, trace_};
    if (!session_best_ || lap.time < session_best_->lap.time) session_best_ = traced, state_.session_best = lap;
    if (!state_.best || lap.time < state_.best->time) {
        state_.best_before = state_.best ? std::optional<double>(state_.best->time) : std::nullopt;
        state_.best = lap, state_.best_at = at;
        best_ = traced;
    }
}

void LapTimer::step(double time, double x, double z, int wheels_off) {
    if (!placed_ || time < last_time_) {
        placed_ = true, last_time_ = time, last_x_ = x, last_z_ = z;
        if (progress_) state_.progress = lap_distance(progress_->update(x, z)) / progress_->length();
        return;
    }
    // The timing lines the car's center crossed since the last step, going their way.
    const double mx = x - last_x_, mz = z - last_z_;
    for (int i = 0; i < int(gates_.size()); ++i) {
        const Gate& g = gates_[size_t(i)];
        if (mx * g.forward[0] + mz * g.forward[1] <= 0) continue;
        const double ex = g.right[0] - g.left[0], ez = g.right[1] - g.left[1];
        const double den = mx * ez - mz * ex;
        if (std::abs(den) < 1e-12) continue;
        const double qx = g.left[0] - last_x_, qz = g.left[1] - last_z_;
        const double t = (qx * ez - qz * ex) / den, u = (qx * mz - qz * mx) / den;
        if (t < 0 || t > 1 || u < 0 || u > 1) continue;
        const double at = last_time_ + (time - last_time_) * t;
        if (i == 0) {
            if (state_.out_lap()) {
                state_.lap = 1;
                start_lap(at);
            } else {
                const bool far = progress_ ? lap_far_ >= 0.5 * progress_->length() : at - lap_start_ >= kNoLineLap;
                if (far) finish_lap(at), ++state_.lap;
                start_lap(at); // not far: the line crossed again just after it (backing over it): the lap starts anew
            }
        } else if (!state_.out_lap() && i == next_gate_) {
            double done = 0;
            for (double s : state_.sectors) done += s;
            state_.sectors.push_back(at - lap_start_ - done);
            next_gate_ = (i + 1) % int(gates_.size());
        }
    }
    const double dt = time - last_time_;
    last_time_ = time, last_x_ = x, last_z_ = z;

    if (!state_.out_lap()) {
        state_.time = time - lap_start_;
        state_.wheels_off = std::max(state_.wheels_off, wheels_off);
        if (state_.valid && wheels_off > options_.wheels_off_allowed) state_.valid = false, state_.invalid = Invalid::WheelsOff;
    }
    trace(x, z);
    if (!state_.delta) {
        state_.delta_trend = 0, trend_from_.reset();
    } else {
        if (trend_from_ && dt > 0) {
            constexpr double kTrendTime = 0.5; // s
            const double rate = (*state_.delta - *trend_from_) / dt;
            state_.delta_trend += (rate - state_.delta_trend) * std::min(1.0, dt / kTrendTime);
        }
        trend_from_ = state_.delta;
    }
}

void LapTimer::trace(double x, double z) {
    state_.delta.reset();
    if (!progress_) return;
    const double length = progress_->length();
    double d = lap_distance(progress_->update(x, z));
    state_.progress = d / length;
    if (state_.out_lap()) return;
    // Just over the start, the car can still be a little short of it along the line.
    if (d > length - kWindow && lap_far_ < kWindow) d = 0;
    if (d > lap_far_ + kWindow) return; // a jump along the line (off the track, or a shortcut): not traced
    lap_far_ = std::max(lap_far_, d);
    const size_t reached = size_t(d / kTraceStep);
    while (trace_.size() <= reached) trace_.push_back(state_.time);
    if (best_ && reached + 1 < best_->trace.size()) {
        const std::vector<double>& best = best_->trace;
        const double f = d / kTraceStep - double(reached);
        const double best_here = best[reached] + (best[reached + 1] - best[reached]) * f;
        state_.delta = state_.time - best_here;
    }
}

std::string lap_time_text(double seconds) {
    const long ms = std::lround(std::max(seconds, 0.0) * 1000);
    char out[32];
    if (ms >= 60000) std::snprintf(out, sizeof out, "%ld:%02ld.%03ld", ms / 60000, ms / 1000 % 60, ms % 1000);
    else std::snprintf(out, sizeof out, "%ld.%03ld", ms / 1000, ms % 1000);
    return out;
}

} // namespace openac::hud
