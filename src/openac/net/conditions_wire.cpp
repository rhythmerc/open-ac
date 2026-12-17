#include "openac/net/conditions_wire.h"

#include <cmath>
#include <cstring>

namespace openac::net::conditions_wire {

namespace {

using gt3r::Bytes;
using gt3r::ByteSpan;
using gt3r::u32;
using gt3r::u8;

void put32(Bytes& b, u32 v) {
    for (int i = 0; i < 4; ++i) b.push_back(u8(v >> (8 * i)));
}
void putf(Bytes& b, float f) {
    u32 v;
    std::memcpy(&v, &f, 4);
    put32(b, v);
}

struct Reader {
    ByteSpan d;
    size_t at = 0;
    bool ok = true;
    u8 u8_() { return (ok = ok && at + 1 <= d.size()) ? d[at++] : 0; }
    u32 u32_() { return (ok = ok && at + 4 <= d.size()) ? (at += 4, gt3r::rd32(d, at - 4)) : 0; }
    float f() {
        const u32 v = u32_();
        float out;
        std::memcpy(&out, &v, 4);
        return std::isfinite(out) ? out : 0.0f;
    }
};

double time_near(u32 low, double now) { // (the session time from its low 32 bits, the one nearest `now`)
    const double span = 4294967296.0;
    double t = std::floor(now / span) * span + low;
    if (t - now > span / 2) t -= span;
    if (now - t > span / 2) t += span;
    return t;
}

} // namespace

Bytes pack(const Conditions& c) {
    Bytes b;
    b.push_back(kConditions), b.push_back(c.made ? 1 : 0);
    putf(b, c.rain), putf(b, c.cover), putf(b, c.fog_km), putf(b, c.wind), putf(b, c.storm);
    putf(b, float(c.hours)), put32(b, u32(std::llround(c.time) & 0xffffffffll)), putf(b, c.time_speed);
    putf(b, c.wetness), putf(b, c.water);
    const std::string d = c.density.substr(0, 16);
    b.push_back(u8(d.size())), b.insert(b.end(), d.begin(), d.end());
    return b;
}

std::optional<Conditions> read(ByteSpan body, double now) {
    Reader r{body};
    if (r.u8_() != kConditions) return std::nullopt;
    Conditions c;
    c.made = r.u8_() & 1;
    c.rain = r.f(), c.cover = r.f(), c.fog_km = r.f(), c.wind = r.f(), c.storm = r.f();
    c.hours = r.f(), c.time = time_near(r.u32_(), now), c.time_speed = r.f();
    c.wetness = r.f(), c.water = r.f();
    const size_t n = r.u8_();
    if (!r.ok || r.at + n > body.size()) return std::nullopt;
    c.density.assign(reinterpret_cast<const char*>(body.data() + r.at), n);
    return c;
}

double hours_at(const Conditions& c, double now) {
    const double h = c.hours + (now - c.time) / 3.6e6 * c.time_speed;
    return h - 24 * std::floor(h / 24);
}

} // namespace openac::net::conditions_wire
