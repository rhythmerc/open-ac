#include "openac/net/car_state.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace openac::net {

namespace {

using gt3r::Bytes;
using gt3r::ByteSpan;
using gt3r::u16;
using gt3r::u32;
using gt3r::u64;
using gt3r::u8;

constexpr double kTau = 6.283185307179586;

void put8(Bytes& b, u8 v) { b.push_back(v); }
void put16(Bytes& b, u16 v) { put8(b, u8(v)), put8(b, u8(v >> 8)); }
void put32(Bytes& b, u32 v) { put16(b, u16(v)), put16(b, u16(v >> 16)); }
void put_f32(Bytes& b, double v) {
    const float f = float(v);
    u32 u;
    std::memcpy(&u, &f, 4);
    put32(b, u);
}
void put_f64(Bytes& b, double v) {
    u64 u;
    std::memcpy(&u, &v, 8);
    put32(b, u32(u)), put32(b, u32(u >> 32));
}
// A value in steps of `step`, as a signed 16-bit number (held at its ends).
void put_s16(Bytes& b, double v, double step) { put16(b, u16(int16_t(std::clamp(std::lround(v / step), -32767l, 32767l)))); }
void put_u16(Bytes& b, double v, double step) { put16(b, u16(std::clamp(std::lround(v / step), 0l, 65535l))); }
void put_u8(Bytes& b, double v, double step) { put8(b, u8(std::clamp(std::lround(v / step), 0l, 255l))); }

struct Reader {
    ByteSpan d;
    size_t at = 0;
    u8 u8_() { return gt3r::read_le<u8>(d, at++); }
    u16 u16_() { u16 v = gt3r::rd16(d, at); at += 2; return v; }
    double s16(double step) { return double(int16_t(u16_())) * step; }
    double us16(double step) { return double(u16_()) * step; }
    double f32_() {
        const u32 u = gt3r::rd32(d, at);
        at += 4;
        float f;
        std::memcpy(&f, &u, 4);
        return f;
    }
    double f64_() {
        const u64 u = gt3r::rd64(d, at);
        at += 8;
        double v;
        std::memcpy(&v, &u, 8);
        return v;
    }
};

sim::Quat conj(const sim::Quat& q) { return {q.w, -q.x, -q.y, -q.z}; }

// The rotation `q` taken `k` of the way from none (0 none, 1 all of it).
sim::Quat part(sim::Quat q, double k) {
    if (q.w < 0) q = {-q.w, -q.x, -q.y, -q.z};
    const double s = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
    if (s < 1e-9) return {};
    const double angle = 2 * std::atan2(s, q.w);
    return sim::Quat::axis_angle({q.x, q.y, q.z}, angle * k);
}

} // namespace

Bytes pack(const CarSnapshot& s) {
    Bytes b;
    b.reserve(kSnapshotBytes);
    put_f64(b, s.time);
    put_f32(b, s.position.x), put_f32(b, s.position.y), put_f32(b, s.position.z);
    sim::Quat q = s.rotation.normalized();
    if (q.w < 0) q = {-q.w, -q.x, -q.y, -q.z};
    put_s16(b, q.w, 1 / 32767.0), put_s16(b, q.x, 1 / 32767.0), put_s16(b, q.y, 1 / 32767.0), put_s16(b, q.z, 1 / 32767.0);
    put_s16(b, s.velocity.x, 0.01), put_s16(b, s.velocity.y, 0.01), put_s16(b, s.velocity.z, 0.01);
    put_s16(b, s.angular_velocity.x, 0.001), put_s16(b, s.angular_velocity.y, 0.001), put_s16(b, s.angular_velocity.z, 0.001);
    put_s16(b, s.steer, 1 / 32767.0);
    put_u8(b, s.throttle, 1 / 255.0), put_u8(b, s.brake, 1 / 255.0), put_u8(b, s.clutch, 1 / 255.0), put_u8(b, s.handbrake, 1 / 255.0);
    put8(b, u8(int8_t(std::clamp(s.gear, -1, 20))));
    put_u16(b, s.rpm, 1);
    put_u8(b, s.boost, 0.02);
    u8 flags = (s.lights ? 1 : 0) | (s.horn ? 2 : 0);
    for (int i = 0; i < 4; ++i) flags |= s.wheels[size_t(i)].contact ? u8(4 << i) : 0;
    put8(b, flags);
    for (const CarSnapshot::Wheel& w : s.wheels) {
        put_s16(b, w.omega, 0.05);
        put_s16(b, w.travel, 2e-5);
        put_s16(b, w.steer, 1e-4);
        put_u16(b, w.load, 10);
        put_s16(b, w.slip_ratio, 0.001);
        put_s16(b, w.slip_angle, 0.0005);
        put8(b, u8(int8_t(std::clamp(w.surface, -1, 127))));
    }
    return b;
}

std::optional<CarSnapshot> unpack(ByteSpan d) {
    if (d.size() != kSnapshotBytes) return std::nullopt;
    Reader r{d};
    CarSnapshot s;
    s.time = r.f64_();
    s.position.x = r.f32_(), s.position.y = r.f32_(), s.position.z = r.f32_();
    s.rotation.w = r.s16(1 / 32767.0), s.rotation.x = r.s16(1 / 32767.0), s.rotation.y = r.s16(1 / 32767.0), s.rotation.z = r.s16(1 / 32767.0);
    s.rotation = s.rotation.normalized();
    s.velocity.x = r.s16(0.01), s.velocity.y = r.s16(0.01), s.velocity.z = r.s16(0.01);
    s.angular_velocity.x = r.s16(0.001), s.angular_velocity.y = r.s16(0.001), s.angular_velocity.z = r.s16(0.001);
    s.steer = r.s16(1 / 32767.0);
    s.throttle = r.u8_() / 255.0, s.brake = r.u8_() / 255.0, s.clutch = r.u8_() / 255.0, s.handbrake = r.u8_() / 255.0;
    s.gear = int8_t(r.u8_());
    s.rpm = r.us16(1);
    s.boost = r.u8_() * 0.02;
    const u8 flags = r.u8_();
    s.lights = flags & 1, s.horn = flags & 2;
    for (int i = 0; i < 4; ++i) {
        CarSnapshot::Wheel& w = s.wheels[size_t(i)];
        w.contact = flags & (4 << i);
        w.omega = r.s16(0.05);
        w.travel = r.s16(2e-5);
        w.steer = r.s16(1e-4);
        w.load = r.us16(10);
        w.slip_ratio = r.s16(0.001);
        w.slip_angle = r.s16(0.0005);
        w.surface = int8_t(r.u8_());
    }
    if (!std::isfinite(s.time) || !std::isfinite(s.position.x) || !std::isfinite(s.position.y) || !std::isfinite(s.position.z))
        return std::nullopt;
    return s;
}

CarSnapshot snapshot(const sim::CarSim& car, const sim::Controls& c, bool lights, double time) {
    const sim::CarState& st = car.state();
    CarSnapshot s;
    s.time = time;
    s.position = st.position, s.velocity = st.velocity, s.angular_velocity = st.angular_velocity, s.rotation = st.rotation;
    s.steer = c.steer, s.throttle = c.throttle, s.brake = c.brake, s.clutch = c.clutch, s.handbrake = c.handbrake;
    s.gear = st.gear, s.rpm = st.rpm(), s.boost = st.boost;
    s.lights = lights, s.horn = c.horn;
    for (size_t i = 0; i < 4; ++i) {
        const sim::WheelState& w = st.wheels[i];
        s.wheels[i] = {w.omega, w.travel, w.steer, w.load, w.slip_ratio, w.slip_angle, w.surface, w.contact};
    }
    return s;
}

RemoteCar::Pose RemoteCar::carried(double t) const {
    const double age = std::clamp((t - newest_.time) / 1000, -0.1, kCarryMax);
    Pose p;
    p.position = newest_.position + newest_.velocity * age;
    const double spin = sim::length(newest_.angular_velocity);
    p.rotation = spin > 1e-9 ? (sim::Quat::axis_angle(newest_.angular_velocity, spin * age) * newest_.rotation).normalized()
                             : newest_.rotation;
    return p;
}

void RemoteCar::receive(const CarSnapshot& s, double now) {
    if (have_ && s.time <= newest_.time) return;
    if (!have_) {
        newest_ = s, have_ = true, last_t_ = now;
        error_position_ = {}, error_rotation_ = {};
        return;
    }
    const sim::CarState shown = at(now);
    newest_ = s;
    // Its machine's answer to touches before this state is in it now; their travel goes into the blend.
    std::erase_if(nudges_, [&](const Nudge& n) { return n.time + kNudgeKept < s.time; });
    nudged_ = {};
    const Pose after = carried(now);
    const sim::V3 e = shown.position - after.position;
    if (sim::length(e) > kSnapAt) {
        error_position_ = {}, error_rotation_ = {};
    } else {
        error_position_ = e;
        error_rotation_ = (shown.rotation * conj(after.rotation)).normalized();
    }
    error_at_ = now;
}

sim::CarState RemoteCar::at(double t) {
    sim::CarState st;
    if (!have_) return st;
    const Pose c = carried(t);
    const double k = std::exp(-std::max(0.0, t - error_at_) / 1000 / kBlend);
    const double dt = std::clamp((t - last_t_) / 1000, 0.0, 0.1);
    sim::V3 extra, turning;
    for (const Nudge& n : nudges_) extra += n.velocity, turning += n.turning;
    nudged_ += extra * dt;
    st.position = c.position + error_position_ * k + nudged_;
    st.rotation = (part(error_rotation_, k) * c.rotation).normalized();
    st.velocity = newest_.velocity + extra, st.angular_velocity = newest_.angular_velocity + turning;
    st.engine_omega = newest_.rpm * kTau / 60, st.gear = newest_.gear, st.boost = newest_.boost;
    st.time = t / 1000;
    last_t_ = t;
    for (size_t i = 0; i < 4; ++i) {
        const CarSnapshot::Wheel& w = newest_.wheels[i];
        sim::WheelState& o = st.wheels[i];
        turn_[i] = std::fmod(turn_[i] + w.omega * dt, kTau);
        o.omega = w.omega, o.travel = w.travel, o.steer = w.steer, o.load = w.load, o.turn = turn_[i];
        o.slip_ratio = w.slip_ratio, o.slip_angle = w.slip_angle, o.surface = w.surface, o.contact = w.contact;
    }
    return st;
}

void RemoteCar::nudge(const sim::V3& velocity, const sim::V3& turning, double t) {
    if (!have_) return;
    nudges_.push_back({t, velocity, turning});
}

double touch_remote(sim::CarSim& mine, sim::CarSim& theirs, RemoteCar& remote, double t_ms, bool hit) {
    const sim::V3 d = theirs.state().position - mine.state().position;
    if (d.x * d.x + d.z * d.z > 9.0 * 9.0 || std::fabs(d.y) > 4) return -1;
    sim::Footprint a, b;
    sim::footprint(mine, a), sim::footprint(theirs, b);
    const sim::Touch t = sim::touch(a, b, (mine.state().position.y + theirs.state().position.y) / 2);
    if (t.count == 0) return -1;
    std::vector<sim::Contact> contacts{{&mine, &theirs, t}};
    const sim::CarState kept = theirs.state();
    sim::solve(contacts);
    remote.nudge(theirs.state().velocity - kept.velocity, theirs.state().angular_velocity - kept.angular_velocity, t_ms);
    theirs.set_state(kept);
    mine.touched(t.points[0], t.normal, contacts[0].approach, contacts[0].slide, hit && contacts[0].approach > 0);
    return std::max(0.0, contacts[0].approach);
}

} // namespace openac::net
