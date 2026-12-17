#include "openac/net/race_wire.h"

#include "openac/net/session.h"

#include <cmath>
#include <cstring>

namespace openac::net::race_wire {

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
void puts(Bytes& b, const std::string& s) {
    const std::string t = s.substr(0, 64);
    b.push_back(u8(t.size())), b.insert(b.end(), t.begin(), t.end());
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
    std::string s() {
        const size_t n = u8_();
        if (!ok || at + n > d.size()) return ok = false, std::string();
        std::string out(reinterpret_cast<const char*>(d.data() + at), n);
        at += n;
        return out;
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

Bytes ai(const Ai& a) {
    Bytes b{kRaceAi, u8(a.index)};
    puts(b, a.car), puts(b, a.skin), puts(b, a.name);
    return b;
}

std::optional<Ai> read_ai(ByteSpan body) {
    Reader r{body};
    if (r.u8_() != kRaceAi) return std::nullopt;
    Ai a;
    a.index = r.u8_(), a.car = r.s(), a.skin = r.s(), a.name = r.s();
    if (!r.ok) return std::nullopt;
    return a;
}

Bytes start(const Start& s) {
    Bytes b{kRaceStart, u8(std::clamp(s.laps, 0, 255))};
    put32(b, s.seed), put32(b, u32(std::llround(s.time) & 0xffffffffll)), b.push_back(u8(std::clamp(s.ai, 0, 255)));
    return b;
}

std::optional<Start> read_start(ByteSpan body, double now) {
    Reader r{body};
    if (r.u8_() != kRaceStart) return std::nullopt;
    Start s;
    s.laps = r.u8_(), s.seed = r.u32_(), s.time = time_near(r.u32_(), now), s.ai = r.u8_();
    if (!r.ok || s.laps < 1) return std::nullopt;
    return s;
}

std::vector<Bytes> cars(const std::vector<std::pair<int, CarSnapshot>>& cars) {
    std::vector<Bytes> out;
    constexpr size_t kEach = 1 + kSnapshotBytes;
    const size_t fit = (Session::kMaxGameMessage - 2) / kEach;
    for (size_t i = 0; i < cars.size(); i += fit) {
        const size_t n = std::min(fit, cars.size() - i);
        Bytes b{kRaceCars, u8(n)};
        for (size_t k = i; k < i + n; ++k) {
            b.push_back(u8(cars[k].first));
            const Bytes s = pack(cars[k].second);
            b.insert(b.end(), s.begin(), s.end());
        }
        out.push_back(std::move(b));
    }
    return out;
}

std::vector<std::pair<int, CarSnapshot>> read_cars(ByteSpan body) {
    std::vector<std::pair<int, CarSnapshot>> out;
    if (body.size() < 2 || body[0] != kRaceCars) return out;
    const size_t n = body[1];
    size_t at = 2;
    for (size_t k = 0; k < n && at + 1 + kSnapshotBytes <= body.size(); ++k, at += 1 + kSnapshotBytes)
        if (const auto s = unpack(body.subspan(at + 1, kSnapshotBytes))) out.push_back({body[at], *s});
    return out;
}

Bytes finish(const Finish& f) {
    Bytes b{kRaceFinish, u8(f.ai ? 1 : 0), u8(std::clamp(f.who, 0, 255))};
    putf(b, float(f.time)), b.push_back(u8(std::clamp(f.line, 0, 255))), putf(b, float(f.best));
    return b;
}

std::optional<Finish> read_finish(ByteSpan body) {
    Reader r{body};
    if (r.u8_() != kRaceFinish) return std::nullopt;
    Finish f;
    f.ai = r.u8_() & 1, f.who = r.u8_(), f.time = r.f(), f.line = r.u8_(), f.best = r.f();
    if (!r.ok) return std::nullopt;
    return f;
}

} // namespace openac::net::race_wire
