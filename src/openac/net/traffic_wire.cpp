#include "openac/net/traffic_wire.h"

#include <algorithm>
#include <cmath>

namespace openac::net::traffic_wire {

namespace {

using gt3r::Bytes;
using gt3r::ByteSpan;
using gt3r::u16;
using gt3r::u32;
using gt3r::u8;
using traffic::Told;

// A game message's body at most: the session's message less its own header (Session::send_message).
constexpr size_t kMost = 1090;

void put8(Bytes& b, u8 v) { b.push_back(v); }
void put16(Bytes& b, u16 v) { put8(b, u8(v)), put8(b, u8(v >> 8)); }
void put32(Bytes& b, u32 v) { put16(b, u16(v)), put16(b, u16(v >> 16)); }
void put_u16(Bytes& b, double v, double step) { put16(b, u16(std::clamp(std::lround(v / step), 0l, 65535l))); }
void put_s16(Bytes& b, double v, double step) { put16(b, u16(int16_t(std::clamp(std::lround(v / step), -32767l, 32767l)))); }
void put_u8(Bytes& b, double v, double step) { put8(b, u8(std::clamp(std::lround(v / step), 0l, 255l))); }

struct Reader {
    ByteSpan d;
    size_t at = 0;
    bool ok = true;
    bool has(size_t n) { return ok = ok && at + n <= d.size(); }
    u8 u8_() { return has(1) ? d[at++] : 0; }
    u16 u16_() { return has(2) ? (at += 2, gt3r::rd16(d, at - 2)) : 0; }
    u32 u32_() { return has(4) ? (at += 4, gt3r::rd32(d, at - 4)) : 0; }
    float s16(double step) { return float(double(int16_t(u16_())) * step); }
    float us16(double step) { return float(double(u16_()) * step); }
    float us8(double step) { return float(double(u8_()) * step); }
};

// The session time sent as its low 32 bits of ms; read back as the one nearest `now`.
double time_near(u32 low, double now) {
    const double span = 4294967296.0;
    const double base = std::floor(now / span) * span;
    double t = base + low;
    if (t - now > span / 2) t -= span;
    if (now - t > span / 2) t += span;
    return t;
}

enum Flag : u8 { kBraking = 1, kHazards = 2, kChanging = 16, kDriver = 32, kWeaves = 64 };

void put_car(Bytes& b, const Told& t, bool driver) {
    put32(b, t.id), put32(b, u32(t.point));
    put_u16(b, t.along, 0.01), put_u16(b, t.speed, 0.01);
    put8(b, u8((t.braking ? kBraking : 0) | (t.hazards ? kHazards : 0) | (u8(t.signal) & 3) << 2 | (t.changing ? kChanging : 0) |
               (driver ? kDriver : 0) | (driver && t.weaves ? kWeaves : 0)));
    if (t.changing) {
        for (const float c : t.change_from) put_s16(b, c, 0.01);
        put_u8(b, t.change_done, 1.0 / 255), put_u8(b, t.change_span, 0.05);
    }
    if (driver) {
        put8(b, u8(int8_t(t.driver))), put_u16(b, t.top_speed, 0.01), put_u16(b, t.pull, 0.001), put_u16(b, t.headway, 0.001);
        put_u8(b, t.politeness, 0.01), put_u8(b, t.keep_slow, 0.01), put_u16(b, t.grip, 0.001), put_u16(b, t.signal_lead, 0.001);
    }
}

Told read_car(Reader& r) {
    Told t;
    t.id = r.u32_(), t.point = int(r.u32_());
    t.along = r.us16(0.01), t.speed = r.us16(0.01);
    const u8 f = r.u8_();
    t.braking = f & kBraking, t.hazards = f & kHazards, t.changing = f & kChanging;
    const int signal = (f >> 2) & 3;
    t.signal = signal == 1 ? TrafficLanes::Signal::left : signal == 2 ? TrafficLanes::Signal::right : TrafficLanes::Signal::none;
    if (t.changing) {
        for (float& c : t.change_from) c = r.s16(0.01);
        t.change_done = r.us8(1.0 / 255), t.change_span = r.us8(0.05);
    }
    if (f & kDriver) {
        t.driver = int(int8_t(r.u8_())), t.top_speed = r.us16(0.01), t.pull = r.us16(0.001), t.headway = r.us16(0.001);
        t.politeness = r.us8(0.01), t.keep_slow = r.us8(0.01), t.grip = r.us16(0.001), t.signal_lead = r.us16(0.001);
        t.weaves = f & kWeaves;
    }
    return t;
}

} // namespace

std::vector<Bytes> cars(const std::vector<Told>& told, double time) {
    std::vector<Bytes> out;
    Bytes b;
    size_t count_at = 0;
    for (const Told& t : told) {
        if (b.empty() || b.size() + 40 > kMost || b[count_at] == 255) {
            if (!b.empty()) out.push_back(std::move(b));
            b = {kCars};
            put32(b, u32(std::fmod(std::max(time, 0.0), 4294967296.0)));
            count_at = b.size(), put8(b, 0);
        }
        put_car(b, t, false);
        ++b[count_at];
    }
    if (!b.empty()) out.push_back(std::move(b));
    return out;
}

std::optional<Cars> read_cars(ByteSpan body, double now) {
    Reader r{body};
    if (r.u8_() != kCars) return std::nullopt;
    Cars c;
    c.time = time_near(r.u32_(), now);
    for (int n = r.u8_(); n > 0 && r.ok; --n) {
        Told t = read_car(r);
        if (r.ok) c.told.push_back(t);
    }
    if (!r.ok) return std::nullopt;
    return c;
}

Bytes give(int to, const Told& t, double time) {
    Bytes b{kGive, u8(to)};
    put32(b, u32(std::fmod(std::max(time, 0.0), 4294967296.0)));
    put_car(b, t, true);
    return b;
}

std::optional<Give> read_give(ByteSpan body, double now) {
    Reader r{body};
    if (r.u8_() != kGive) return std::nullopt;
    Give g;
    g.to = r.u8_(), g.time = time_near(r.u32_(), now), g.told = read_car(r);
    if (!r.ok) return std::nullopt;
    return g;
}

Bytes ids(const std::vector<u32>& list) {
    Bytes b{kGone};
    put16(b, u16(list.size()));
    for (const u32 v : list) put32(b, v);
    return b;
}

std::vector<u32> read_ids(ByteSpan body) {
    Reader r{body};
    std::vector<u32> out;
    if (r.u8_() != kGone) return out;
    for (int n = r.u16_(); n > 0 && r.ok; --n)
        if (const u32 v = r.u32_(); r.ok) out.push_back(v);
    return out;
}

Bytes id(Kind kind, u32 v) {
    Bytes b{kind};
    put32(b, v);
    return b;
}

std::optional<u32> read_id(ByteSpan body) {
    Reader r{body};
    r.u8_();
    const u32 v = r.u32_();
    if (!r.ok) return std::nullopt;
    return v;
}

Bytes bump(u32 id_, float speed, bool stop) {
    Bytes b{kBump};
    put32(b, id_), put_u16(b, speed, 0.01), put8(b, stop ? 1 : 0);
    return b;
}

std::optional<Bump> read_bump(ByteSpan body) {
    Reader r{body};
    if (r.u8_() != kBump) return std::nullopt;
    Bump m;
    m.id = r.u32_(), m.speed = r.us16(0.01), m.stop = r.u8_() != 0;
    if (!r.ok) return std::nullopt;
    return m;
}

Bytes wreck(u32 id_, const CarSnapshot& s) {
    Bytes b{kWreck};
    put32(b, id_);
    const Bytes p = pack(s);
    b.insert(b.end(), p.begin(), p.end());
    return b;
}

std::optional<std::pair<u32, CarSnapshot>> read_wreck(ByteSpan body) {
    Reader r{body};
    if (r.u8_() != kWreck) return std::nullopt;
    const u32 v = r.u32_();
    if (!r.ok || body.size() != 5 + kSnapshotBytes) return std::nullopt;
    const auto s = unpack({body.data() + 5, kSnapshotBytes});
    if (!s) return std::nullopt;
    return std::pair{v, *s};
}

Bytes setup(u32 signature, const std::string& density) {
    Bytes b{kSetup};
    put32(b, signature);
    put8(b, u8(std::min<size_t>(density.size(), 32)));
    b.insert(b.end(), density.begin(), density.begin() + std::ptrdiff_t(std::min<size_t>(density.size(), 32)));
    return b;
}

std::optional<Setup> read_setup(ByteSpan body) {
    Reader r{body};
    if (r.u8_() != kSetup) return std::nullopt;
    Setup s;
    s.signature = r.u32_();
    const size_t n = r.u8_();
    if (!r.has(n)) return std::nullopt;
    s.density.assign(reinterpret_cast<const char*>(body.data() + r.at), n);
    return s;
}

} // namespace openac::net::traffic_wire
