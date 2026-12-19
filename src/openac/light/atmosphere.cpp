#include "openac/light/atmosphere.h"

#include "openac/light/day.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <thread>

namespace openac::light {

namespace {

constexpr float kPi = 3.14159265f;
// The earth's air (Bruneton and Neyret, with Bruneton's ozone of 2017): kilometres, and per kilometre.
constexpr float kGround = 6360, kTop = 6460, kEyes = 0.2f; // (the eyes' height: a track's hills)
constexpr float kAirHeight = 8, kHazeHeight = 1.2f, kHazeScattered = 3.996e-3f, kHazeTaken = 4.44e-3f, kAlbedo = 0.3f;
const gr::Vec3 kAir{5.802e-3f, 13.558e-3f, 33.1e-3f}, kOzone{2.6e-3f, 1.881e-3f, 0.17e-3f};
// (The ozone's where a display's red and blue are, about 610 and 465 nm, not Bruneton's 680 and 440: it takes the most
// about 600 nm, which is what keeps the sky overhead blue as the sun sets. At 680 nm's it went grey.)

gr::Vec3 times(const gr::Vec3& a, const gr::Vec3& b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
gr::Vec3 faded(const gr::Vec3& depth) { return {std::exp(-depth.x), std::exp(-depth.y), std::exp(-depth.z)}; }
float bright(const gr::Vec3& c) { return 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z; }
float smooth(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3 - 2 * x);
}

struct Air {
    float air, haze;   // how dense, of the ground's
    gr::Vec3 taken;    // what a kilometre takes of the light
    gr::Vec3 scattered; // and what of it scatters, all ways
};
Air air_at(float height) {
    Air a{};
    a.air = std::exp(-height / kAirHeight), a.haze = std::exp(-height / kHazeHeight);
    const float ozone = std::max(0.0f, 1 - std::fabs(height - 25) / 15);
    a.scattered = kAir * a.air + gr::Vec3{1, 1, 1} * (kHazeScattered * a.haze);
    a.taken = kAir * a.air + gr::Vec3{1, 1, 1} * (kHazeTaken * a.haze) + kOzone * ozone;
    return a;
}
// From `r` (from the earth's middle) going up by `mu`: how far out of the air, and to the ground (negative: past it).
float to_top(float r, float mu) { return -r * mu + std::sqrt(std::max(r * r * (mu * mu - 1) + kTop * kTop, 0.0f)); }
float to_ground(float r, float mu) {
    const float d = r * r * (mu * mu - 1) + kGround * kGround;
    return mu < 0 && d >= 0 ? -r * mu - std::sqrt(d) : -1;
}

// A table over a height in the air and the sun's height there, read between its entries.
struct Table {
    static constexpr int kHeights = 24, kMus = 96;
    std::array<gr::Vec3, size_t(kHeights) * kMus> v{};
    static float height_of(int i) { const float f = float(i) / (kHeights - 1); return (kTop - kGround) * f * f; }
    // (the sun's height evenly in its root, so the horizon's, where the light goes, has the most)
    static float mu_of(int i) { const float f = 2 * float(i) / (kMus - 1) - 1; return f * std::fabs(f); }
    gr::Vec3 at(float height, float mu) const {
        const float h = std::sqrt(std::clamp(height / (kTop - kGround), 0.0f, 1.0f)) * (kHeights - 1);
        const float m = (0.5f + 0.5f * std::copysign(std::sqrt(std::min(std::fabs(mu), 1.0f)), mu)) * (kMus - 1);
        const int h0 = std::min(int(h), kHeights - 2), m0 = std::min(int(m), kMus - 2);
        const float fh = h - float(h0), fm = m - float(m0);
        const auto e = [&](int a, int b) { return v[size_t(a) * kMus + size_t(b)]; };
        return (e(h0, m0) * (1 - fm) + e(h0, m0 + 1) * fm) * (1 - fh) + (e(h0 + 1, m0) * (1 - fm) + e(h0 + 1, m0 + 1) * fm) * fh;
    }
};

// The sunlight left at a height, the sun at `mu` (none where the earth is in the way, going over the sun's own width).
Table make_sunlight() {
    Table t;
    for (int i = 0; i < Table::kHeights; ++i)
        for (int j = 0; j < Table::kMus; ++j) {
            const float r = kGround + std::max(Table::height_of(i), 0.001f), mu = Table::mu_of(j);
            const float horizon = -std::sqrt(std::max(1 - kGround * kGround / (r * r), 0.0f));
            const float length = to_top(r, mu);
            gr::Vec3 depth{0, 0, 0};
            constexpr int kSteps = 48;
            for (int s = 0; s < kSteps; ++s) {
                const float a = float(s) / kSteps, b = float(s + 1) / kSteps, d = length * 0.5f * (a * a + b * b);
                depth = depth + air_at(std::max(std::sqrt(r * r + d * d + 2 * r * d * mu) - kGround, 0.0f)).taken * (length * (b * b - a * a));
            }
            t.v[size_t(i) * Table::kMus + size_t(j)] = faded(depth) * smooth((mu - horizon) / 0.0093f + 0.5f);
        }
    return t;
}

// The light scattered twice and more at a place, over the sunlight's, as if it came from all round (Hillaire's).
Table make_many(const Table& sunlight) {
    Table t;
    for (int i = 0; i < Table::kHeights; ++i)
        for (int j = 0; j < Table::kMus; ++j) {
            const float r = kGround + std::max(Table::height_of(i), 0.01f), sun = Table::mu_of(j), flat = std::sqrt(std::max(1 - sun * sun, 0.0f));
            gr::Vec3 second{0, 0, 0}, again{0, 0, 0};
            constexpr int kUps = 8, kRounds = 4, kSteps = 12;
            for (int u = 0; u < kUps; ++u)
                for (int a = 0; a < kRounds; ++a) {
                    const float mu = 2 * (float(u) + 0.5f) / kUps - 1, side = std::sqrt(1 - mu * mu) * std::cos(kPi * (float(a) + 0.5f) / kRounds);
                    const float ground = to_ground(r, mu), length = ground > 0 ? ground : to_top(r, mu);
                    gr::Vec3 through{1, 1, 1};
                    for (int s = 0; s < kSteps; ++s) {
                        const float f0 = float(s) / kSteps, f1 = float(s + 1) / kSteps, d = length * 0.5f * (f0 * f0 + f1 * f1), dt = length * (f1 * f1 - f0 * f0);
                        const float at = std::sqrt(r * r + d * d + 2 * r * d * mu), height = std::max(at - kGround, 0.0f);
                        const float here = std::clamp((r * sun + d * (mu * sun + side * flat)) / at, -1.0f, 1.0f);
                        const Air air = air_at(height);
                        const gr::Vec3 lit = times(through, air.scattered) * dt;
                        second = second + times(lit, sunlight.at(height, here)) * (1 / (4 * kPi)), again = again + lit;
                        through = times(through, faded(air.taken * dt));
                    }
                    if (ground > 0) {
                        const float here = std::clamp((r * sun + ground * (mu * sun + side * flat)) / kGround, -1.0f, 1.0f);
                        second = second + times(through, sunlight.at(0, here)) * (std::max(here, 0.0f) * kAlbedo / kPi);
                    }
                }
            constexpr float kOne = 1.0f / (kUps * kRounds);
            const auto all = [&](float s, float f) { return s * kOne / (1 - std::min(f * kOne, 0.95f)); }; // (each time's share of the last)
            t.v[size_t(i) * Table::kMus + size_t(j)] = {all(second.x, again.x), all(second.y, again.y), all(second.z, again.z)};
        }
    return t;
}

float haze_phase(float c) {
    constexpr float g = Atmosphere::kHaze;
    return (1 - g * g) / (4 * kPi * std::pow(1 + g * g - 2 * g * c, 1.5f));
}

// The sun heights the table has: evenly in the root of the angle from the horizon, 14 degrees under it to overhead.
constexpr float kLowest = -0.4f;
float sun_degrees(int i) { const float s = kLowest + (1 - kLowest) * float(i) / (Atmosphere::kSuns - 1); return 90 * s * std::fabs(s); }

float display(float light) { return std::pow(std::max(light, 0.0f), 1 / 2.2f); }
gr::Vec3 display(const gr::Vec3& c) { return {display(c.x), display(c.y), display(c.z)}; }
gr::Vec3 decoded(const gr::Vec3& c) { return {std::pow(std::max(c.x, 0.0f), 2.2f), std::pow(std::max(c.y, 0.0f), 2.2f), std::pow(std::max(c.z, 0.0f), 2.2f)}; }

} // namespace

Atmosphere::Atmosphere() : table_(size_t(kAcross) * kUp * kSuns * 4), haze_(size_t(kSuns) * 6) {
    const Table sunlight = make_sunlight(), many = make_many(sunlight);
    const auto slice = [&](int k) {
        const float degrees = sun_degrees(k), sun = std::sin(degrees * kPi / 180), flat = std::cos(degrees * kPi / 180);
        const float r = kGround + kEyes;
        std::vector<gr::Vec3> rest(size_t(kAcross) * kUp), haze(size_t(kAcross) * kUp);
        double logs = 0, weights = 0;
        gr::Vec3 haze_sum{0, 0, 0};
        for (int j = 0; j < kUp; ++j)
            for (int i = 0; i < kAcross; ++i) {
                const float v = float(j) / (kUp - 1), u = float(i) / (kAcross - 1), mu = v * v, around = 1 - 2 * u * u;
                const float side = std::sqrt(std::max(1 - mu * mu, 0.0f)) * around, c = std::clamp(mu * sun + side * flat, -1.0f, 1.0f);
                const float air_phase = 3 / (16 * kPi) * (1 + c * c), length = to_top(r, mu);
                gr::Vec3 through{1, 1, 1}, a{0, 0, 0}, h{0, 0, 0};
                constexpr int kSteps = 28;
                for (int s = 0; s < kSteps; ++s) {
                    const float f0 = float(s) / kSteps, f1 = float(s + 1) / kSteps, d = length * 0.5f * (f0 * f0 + f1 * f1), dt = length * (f1 * f1 - f0 * f0);
                    const float at = std::sqrt(r * r + d * d + 2 * r * d * mu), height = std::max(at - kGround, 0.0f);
                    const float here = std::clamp((r * sun + d * c) / at, -1.0f, 1.0f);
                    const Air air = air_at(height);
                    const gr::Vec3 took = faded(air.taken * dt), kept = times(through, gr::Vec3{1 - took.x, 1 - took.y, 1 - took.z});
                    const gr::Vec3 per{kept.x / air.taken.x, kept.y / air.taken.y, kept.z / air.taken.z}; // (the step's, as its light goes)
                    const gr::Vec3 direct = times(per, sunlight.at(height, here));
                    a = a + times(direct, kAir * (air.air * air_phase)) + times(per, times(many.at(height, here), air.scattered));
                    h = h + direct * (kHazeScattered * air.haze);
                    through = times(through, took);
                }
                const size_t at = size_t(j) * kAcross + size_t(i);
                rest[at] = a, haze[at] = h, haze_sum = haze_sum + h;
                // (Its mean over the sky: evenly in height and in the angle around, the table's own places weighed for it.)
                const double w = std::max(double(v), 0.5 / kUp) / std::sqrt(std::max(1.0 - double(u) * u, 0.02));
                logs += w * std::log(std::max(double(bright(a + h * haze_phase(c))), 1e-12)), weights += w;
            }
        const float level = float(std::exp(-logs / weights));
        const float red = std::max(haze_sum.x, 1e-12f);
        float* tint = &haze_[size_t(k) * 6];
        tint[0] = 1, tint[1] = haze_sum.y / red, tint[2] = haze_sum.z / red;
        const gr::Vec3 down = sunlight.at(kEyes, sun);
        tint[3] = down.x, tint[4] = down.y, tint[5] = down.z;
        for (size_t t = 0; t < rest.size(); ++t) {
            float* out = &table_[(size_t(k) * rest.size() + t) * 4];
            out[0] = rest[t].x * level, out[1] = rest[t].y * level, out[2] = rest[t].z * level, out[3] = haze[t].x * level;
        }
    };
    const int n = std::clamp(int(std::thread::hardware_concurrency()), 1, 8);
    std::vector<std::thread> threads;
    for (int t = 0; t < n; ++t)
        threads.emplace_back([&, t] { for (int k = t; k < kSuns; k += n) slice(k); });
    for (std::thread& t : threads) t.join();
}

float Atmosphere::sun_at(float height) {
    const float degrees = std::asin(std::clamp(height, -1.0f, 1.0f)) * 180 / kPi, s = std::copysign(std::sqrt(std::fabs(degrees) / 90), degrees);
    const float i = std::clamp((s - kLowest) / (1 - kLowest), 0.0f, 1.0f) * (kSuns - 1);
    return (i + 0.5f) / kSuns;
}

namespace {
gr::Vec3 between(const std::vector<float>& v, float at, size_t first) {
    const float k = at * Atmosphere::kSuns - 0.5f;
    const size_t a = size_t(std::clamp(int(k), 0, Atmosphere::kSuns - 2));
    const float f = k - float(a);
    const auto e = [&](size_t c) { return v[a * 6 + first + c] * (1 - f) + v[(a + 1) * 6 + first + c] * f; };
    return {e(0), e(1), e(2)};
}
} // namespace

gr::Vec3 Atmosphere::haze_colour(float sun_height) const { return between(haze_, sun_at(sun_height), 0); }
gr::Vec3 Atmosphere::sunlight(float sun_height) const { return between(haze_, sun_at(sun_height), 3); }

gr::Vec3 Atmosphere::sky(float sun_height, float height, float around) const {
    const float mu = std::clamp(height, 0.0f, 1.0f), c = std::clamp(around, -1.0f, 1.0f);
    const float p[3] = {std::sqrt(0.5f - 0.5f * c) * (kAcross - 1), std::sqrt(mu) * (kUp - 1), sun_at(sun_height) * kSuns - 0.5f};
    const int n[3] = {kAcross, kUp, kSuns};
    int i0[3];
    float f[3], out[4] = {};
    for (int a = 0; a < 3; ++a) i0[a] = std::clamp(int(p[a]), 0, n[a] - 2), f[a] = p[a] - float(i0[a]);
    for (int k = 0; k < 8; ++k) {
        const int d[3] = {k & 1, (k >> 1) & 1, k >> 2};
        const float w = (d[0] ? f[0] : 1 - f[0]) * (d[1] ? f[1] : 1 - f[1]) * (d[2] ? f[2] : 1 - f[2]);
        const size_t at = ((size_t(i0[2] + d[2]) * kUp + size_t(i0[1] + d[1])) * kAcross + size_t(i0[0] + d[0])) * 4;
        for (size_t q = 0; q < 4; ++q) out[q] += w * table_[at + q];
    }
    const float toward = mu * sun_height + std::sqrt(std::max((1 - mu * mu) * (1 - sun_height * sun_height), 0.0f)) * c;
    return gr::Vec3{out[0], out[1], out[2]} + haze_colour(sun_height) * (out[3] * haze_phase(toward));
}

const Atmosphere& atmosphere() {
    static const Atmosphere a;
    return a;
}

void simulate_sky(render::Lighting& l, float clear) {
    render::Lighting::Sky& s = l.sky;
    const float share = std::clamp(clear, 0.0f, 1.0f) * (1 - s.fog) * smooth(1.5f * (1 - s.night) - 0.25f);
    s.simulated = nullptr;
    if (share <= 0.001f) return;
    const gr::Vec3 to_sun = gr::normalize(gr::dot(s.glow, s.glow) > 0 ? s.glow : l.sun);
    const Atmosphere& air = atmosphere();
    // As bright on the whole as the weather's own sky: its colours' mean up the sky (sky.glsl's gradient), by its logarithm.
    double logs = 0;
    constexpr int kUps = 8;
    for (int i = 0; i < kUps; ++i) {
        const float up = std::sqrt((float(i) + 0.5f) / kUps);
        const gr::Vec3 c = (s.horizon * (1 - up) + s.overhead * up) * 1.5f;
        logs += std::log(std::max(bright(decoded({std::min(c.x, 1.0f), std::min(c.y, 1.0f), std::min(c.z, 1.0f)})), 1e-6f)) / kUps;
    }
    const float level = float(std::exp(logs));
    s.simulated = &air.table(), s.sim_share = share, s.sim_level = level, s.sim_sun = Atmosphere::sun_at(to_sun.y), s.sim_haze = air.haze_colour(to_sun.y);
    // What else takes the sky's colours: the clouds, the shade and the cube's fallback by its means (over the gradient's
    // 1.5), the far haze by the air's a little up the sky away from the sun, as bright as the weather's.
    const auto mean = [&](float height) {
        gr::Vec3 sum{0, 0, 0};
        for (int a = 0; a < 6; ++a) sum = sum + air.sky(to_sun.y, height, std::cos(kPi * (float(a) + 0.5f) / 6)) * (level / 6);
        return sum;
    };
    const auto towards = [&](const gr::Vec3& from, const gr::Vec3& to, float by) { return from + (to - from) * by; };
    const auto held = [](gr::Vec3 c) { const float most = std::max({c.x, c.y, c.z, 1.0f}); return c * (1 / most); };
    s.horizon = towards(s.horizon, held(display(mean(0.02f))) * (1 / 1.5f), share);
    s.overhead = towards(s.overhead, held(display(mean(0.9f))) * (1 / 1.5f), share);
    // (Towards the sun, the colour of the sky just over the horizon there, at its brightest channel's most.)
    const gr::Vec3 glow = sun_glow(s), near = display(air.sky(to_sun.y, 0.03f, 0.95f));
    const float most = std::max({glow.x, glow.y, glow.z});
    l.haze_colour = towards(glow, near * (most / std::max({near.x, near.y, near.z, 1e-6f})), share);
    const gr::Vec3 away = air.sky(to_sun.y, 0.12f, -0.6f);
    const gr::Vec3 fog = display(away * (bright(decoded(l.fog)) / std::max(bright(away), 1e-6f)));
    l.fog = towards(l.fog, held(fog), 0.7f * share);
}

} // namespace openac::light
