#include "openac/render/clouds.h"

#include <algorithm>
#include <cmath>
#include <thread>

namespace openac::render {

namespace {

uint32_t mix32(uint32_t x) {
    x ^= x >> 16, x *= 0x7feb352du;
    x ^= x >> 15, x *= 0x846ca68bu;
    return x ^ (x >> 16);
}
uint32_t hash3(int x, int y, int z, unsigned seed) {
    return mix32(uint32_t(x) * 0x8da6b343u ^ mix32(uint32_t(y) * 0xd8163841u ^ mix32(uint32_t(z) * 0xcb1ab31fu ^ seed)));
}
int wrap(int i, int period) { return ((i % period) + period) % period; }
float unit(uint32_t h) { return float(h >> 8) * (1.0f / 16777216.0f); }
float fade(float t) { return t * t * t * (t * (t * 6 - 15) + 10); }
float lerp(float a, float b, float t) { return a + (b - a) * t; }
float clamp01(float x) { return std::clamp(x, 0.0f, 1.0f); }
float remap(float x, float a, float b, float c, float d) { return c + (x - a) / (b - a) * (d - c); }
float smoothstep(float a, float b, float x) {
    const float t = clamp01((x - a) / (b - a));
    return t * t * (3 - 2 * t);
}
double wrap_metres(double v, double period) { return v - period * std::floor(v / period); }
uint32_t rgba(float r, float g, float b, float a) {
    auto byte = [](float v) { return uint32_t(std::lround(clamp01(v) * 255)); };
    return byte(r) | byte(g) << 8 | byte(b) << 16 | byte(a) << 24;
}
float channel(uint32_t texel, int c) { return float((texel >> (8 * c)) & 255u) * (1.0f / 255.0f); }

// Gradient at a lattice point: one of the twelve towards a cube's edges.
float gradient(uint32_t h, float x, float y, float z) {
    switch (h % 12u) {
    case 0: return x + y;
    case 1: return -x + y;
    case 2: return x - y;
    case 3: return -x - y;
    case 4: return x + z;
    case 5: return -x + z;
    case 6: return x - z;
    case 7: return -x - z;
    case 8: return y + z;
    case 9: return -y + z;
    case 10: return y - z;
    default: return -y - z;
    }
}

// Each texel's four channels from f(x, y, z, period-free unit coordinates), its rows shared among threads.
template <class F> void fill_threads(std::vector<uint32_t>& out, int rows, int per_row, F&& f) {
    const int n = std::clamp(int(std::thread::hardware_concurrency()), 1, 8);
    std::vector<std::thread> threads;
    for (int t = 0; t < n; ++t)
        threads.emplace_back([&, t] {
            for (int r = t; r < rows; r += n)
                for (int i = 0; i < per_row; ++i) out[size_t(r) * size_t(per_row) + size_t(i)] = f(r, i);
        });
    for (std::thread& t : threads) t.join();
}

// Values by their rank among all of them, 0 to 1: evenly spread, their order kept (so a share c of a texture is above
// 1 - c, and a weather's coverage is about the share of the sky it covers).
std::vector<float> equalized(const std::vector<float>& v) {
    std::vector<uint32_t> order(v.size());
    for (size_t i = 0; i < v.size(); ++i) order[i] = uint32_t(i);
    std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return v[a] < v[b]; });
    std::vector<float> out(v.size());
    const float last = float(std::max<size_t>(v.size(), 2) - 1);
    for (size_t r = 0; r < order.size(); ++r) out[order[r]] = float(r) / last;
    return out;
}
void set_channel(std::vector<uint32_t>& texels, int c, const std::vector<float>& v) {
    const uint32_t keep = ~(255u << (8 * c));
    for (size_t i = 0; i < texels.size(); ++i)
        texels[i] = (texels[i] & keep) | uint32_t(std::lround(clamp01(v[i]) * 255)) << (8 * c);
}

// The map's texel at (u, v) (units of its side, repeating), bilinear.
void sample_map(const CloudTextures& t, float u, float v, float out[4]) {
    const int n = t.map_size;
    const float x = u * float(n) - 0.5f, y = v * float(n) - 0.5f;
    const int x0 = int(std::floor(x)), y0 = int(std::floor(y));
    const float fx = x - float(x0), fy = y - float(y0);
    for (int c = 0; c < 4; ++c) {
        auto at = [&](int i, int j) { return channel(t.map[size_t(wrap(j, n)) * size_t(n) + size_t(wrap(i, n))], c); };
        out[c] = lerp(lerp(at(x0, y0), at(x0 + 1, y0), fx), lerp(at(x0, y0 + 1), at(x0 + 1, y0 + 1), fx), fy);
    }
}

// The shape noise's texel at (u, v, w) (units of its side, repeating), trilinear.
void sample_shape(const CloudTextures& t, float u, float v, float w, float out[4]) {
    const int n = t.shape_size;
    const float p[3] = {u * float(n) - 0.5f, v * float(n) - 0.5f, w * float(n) - 0.5f};
    int i0[3];
    float f[3];
    for (int a = 0; a < 3; ++a) i0[a] = int(std::floor(p[a])), f[a] = p[a] - float(i0[a]);
    for (int c = 0; c < 4; ++c) out[c] = 0;
    for (int k = 0; k < 8; ++k) {
        const int dx = k & 1, dy = (k >> 1) & 1, dz = k >> 2;
        const float weight = (dx ? f[0] : 1 - f[0]) * (dy ? f[1] : 1 - f[1]) * (dz ? f[2] : 1 - f[2]);
        const uint32_t texel = t.shape[(size_t(wrap(i0[2] + dz, n)) * size_t(n) + size_t(wrap(i0[1] + dy, n))) * size_t(n) +
                                       size_t(wrap(i0[0] + dx, n))];
        for (int c = 0; c < 4; ++c) out[c] += weight * channel(texel, c);
    }
}

// The layer's height profile (cloud_march.frag's `profile`): how much cloud there may be at a height h (0 the layer's
// floor, 1 its top) for a kind (0 stratus .. 1 cumulus): rising over its lowest few percent, falling from about half
// way to its own top (a sheet's at a fifth of the layer, a heap's at the top).
float profile(float h, float type) {
    if (h <= 0 || h >= 1) return 0;
    const float top = 0.2f + 0.8f * type;
    return smoothstep(0, 0.04f + 0.11f * type, h) * (1 - smoothstep(top * (0.4f + 0.2f * type), top, h));
}

} // namespace

float tiling_perlin(float x, float y, float z, int period, unsigned seed) {
    const int xi = int(std::floor(x)), yi = int(std::floor(y)), zi = int(std::floor(z));
    const float xf = x - float(xi), yf = y - float(yi), zf = z - float(zi);
    auto g = [&](int dx, int dy, int dz) {
        const uint32_t h = hash3(wrap(xi + dx, period), wrap(yi + dy, period), wrap(zi + dz, period), seed);
        return gradient(h, xf - float(dx), yf - float(dy), zf - float(dz));
    };
    const float u = fade(xf), v = fade(yf), w = fade(zf);
    return lerp(lerp(lerp(g(0, 0, 0), g(1, 0, 0), u), lerp(g(0, 1, 0), g(1, 1, 0), u), v),
                lerp(lerp(g(0, 0, 1), g(1, 0, 1), u), lerp(g(0, 1, 1), g(1, 1, 1), u), v), w);
}

float tiling_worley(float x, float y, float z, int period, unsigned seed) {
    const int xi = int(std::floor(x)), yi = int(std::floor(y)), zi = int(std::floor(z));
    float nearest = 4;
    for (int dz = -1; dz <= 1; ++dz)
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                const int cx = xi + dx, cy = yi + dy, cz = zi + dz;
                const uint32_t h = hash3(wrap(cx, period), wrap(cy, period), wrap(cz, period), seed);
                const float px = float(cx) + unit(h), py = float(cy) + unit(mix32(h ^ 0x68e31da4u)),
                            pz = float(cz) + unit(mix32(h ^ 0xb5297a4du));
                const float d2 = (px - x) * (px - x) + (py - y) * (py - y) + (pz - z) * (pz - z);
                nearest = std::min(nearest, d2);
            }
    return clamp01(1 - std::sqrt(nearest));
}

CloudTextures make_cloud_textures(int shape_size, int map_size, unsigned seed) {
    static unsigned made = 0;
    CloudTextures t;
    t.id = ++made;
    const int n = t.shape_size = std::clamp(shape_size, 32, 128);
    t.shape.resize(size_t(n) * size_t(n) * size_t(n));
    std::vector<float> raw(t.shape.size());
    // Shape: each texel's middle in units of the cube's side.
    fill_threads(t.shape, n * n, n, [&](int row, int i) {
        const float x = (float(i) + 0.5f) / float(n), y = (float(row % n) + 0.5f) / float(n), z = (float(row / n) + 0.5f) / float(n);
        float w[5];
        for (int o = 0; o < 5; ++o) {
            const int cells = 4 << o; // 4, 8, 16, 32, 64
            w[o] = tiling_worley(x * float(cells), y * float(cells), z * float(cells), cells, seed + 11u * unsigned(o + 1));
        }
        float perlin = 0, amp = 1, sum = 0;
        for (int o = 0; o < 3; ++o) {
            const int cells = 4 << o;
            perlin += amp * tiling_perlin(x * float(cells), y * float(cells), z * float(cells), cells, seed + 101u * unsigned(o + 1));
            sum += amp, amp *= 0.5f;
        }
        const float p = clamp01(0.5f + 0.75f * perlin / sum);
        const float g = 0.625f * w[0] + 0.25f * w[1] + 0.125f * w[2];
        const float b = 0.625f * w[1] + 0.25f * w[2] + 0.125f * w[3];
        const float a = 0.625f * w[2] + 0.25f * w[3] + 0.125f * w[4];
        // Perlin noise raised by the billows (1 at their middles, Perlin's own between them), then widened by the
        // finer billows' sum.
        const size_t at = size_t(row) * size_t(n) + size_t(i);
        raw[at] = remap(remap(p, 0, 1, g, 1), (0.625f * b + 0.375f * a) - 1, 1, 0, 1);
        return rgba(0, g, b, a);
    });
    set_channel(t.shape, 0, equalized(raw));
    // The map: where clouds gather, Worley's cells (about 2.4 km across) over Perlin's patches (12 km); their kind's
    // stray, Perlin's at 16 km.
    const int m = t.map_size = std::clamp(map_size, 64, 1024);
    t.map.resize(size_t(m) * size_t(m));
    std::vector<float> mapped(t.map.size());
    const int cells = int(CloudTextures::kMapPeriod / 2400), patches = int(CloudTextures::kMapPeriod / 12000),
              kinds = int(CloudTextures::kMapPeriod / 16000), strays = int(CloudTextures::kMapPeriod / 9600);
    fill_threads(t.map, m, m, [&](int row, int i) {
        const float x = (float(i) + 0.5f) / float(m), z = (float(row) + 0.5f) / float(m);
        const float w = 0.7f * tiling_worley(x * float(cells), z * float(cells), 0.5f, cells, seed + 7u) +
                        0.3f * tiling_worley(x * float(2 * cells), z * float(2 * cells), 0.5f, 2 * cells, seed + 8u);
        const float p = tiling_perlin(x * float(patches), z * float(patches), 0.5f, patches, seed + 9u) +
                        0.5f * tiling_perlin(x * float(2 * patches), z * float(2 * patches), 0.5f, 2 * patches, seed + 10u);
        const float k = tiling_perlin(x * float(kinds), z * float(kinds), 0.5f, kinds, seed + 12u);
        mapped[size_t(row) * size_t(m) + size_t(i)] = 0.6f * w + 0.4f * (0.5f + 0.6f * p);
        // Where the heaps are read, strayed: up and down, and sideways (CloudTextures::kStrayUp).
        const float up = tiling_perlin(x * float(strays), z * float(strays), 0.5f, strays, seed + 13u),
                    aside = tiling_perlin(x * float(strays + 2), z * float(strays + 2), 0.5f, strays + 2, seed + 14u);
        return rgba(0, clamp01(0.5f + 0.7f * k), clamp01(0.5f + 0.7f * up), clamp01(0.5f + 0.7f * aside));
    });
    set_channel(t.map, 0, equalized(mapped));
    return t;
}

void CloudSky::step(double seconds) {
    const double a = double(weather.wind_heading) * 3.14159265358979 / 180;
    drift_x += std::sin(a) * double(weather.wind) * seconds;
    drift_z += std::cos(a) * double(weather.wind) * seconds;
    // (kept small: every period divides this one)
    const double whole = double(CloudTextures::kMapPeriod) * double(CloudTextures::kShapePeriod) * double(CloudTextures::kDetailPeriod);
    drift_x = wrap_metres(drift_x, whole), drift_z = wrap_metres(drift_z, whole);
}

CloudSky::Offsets CloudSky::offsets(double x, double z) const {
    // The clouds at x are the noise's at x less the drift (carried with the wind). The detail drifts a fifth faster
    // than the shapes it wears, so their edges churn as they go.
    Offsets o{};
    const double px = x - drift_x, pz = z - drift_z;
    o.map[0] = float(wrap_metres(px, CloudTextures::kMapPeriod)), o.map[1] = float(wrap_metres(pz, CloudTextures::kMapPeriod));
    o.shape[0] = float(wrap_metres(px, CloudTextures::kShapePeriod)), o.shape[1] = float(wrap_metres(pz, CloudTextures::kShapePeriod));
    o.detail[0] = float(wrap_metres(x - 1.2 * drift_x, CloudTextures::kDetailPeriod));
    o.detail[1] = float(wrap_metres(z - 1.2 * drift_z, CloudTextures::kDetailPeriod));
    return o;
}

float cloud_density(const CloudSky& sky, double x, double z, const gr::Vec3& at) {
    const CloudWeather& w = sky.weather;
    if (!sky.textures || sky.textures->map.empty() || sky.textures->shape.empty() || w.coverage <= 0 || w.thickness <= 0) return 0;
    const float h = (at.y - w.base) / w.thickness;
    if (h <= 0 || h >= 1) return 0;
    const CloudSky::Offsets o = sky.offsets(x, z);
    float map[4];
    sample_map(*sky.textures, (at.x + o.map[0]) / CloudTextures::kMapPeriod, (at.z + o.map[1]) / CloudTextures::kMapPeriod, map);
    // The map's local coverage; going overcast, holes close everywhere (past 1: none left).
    const float cover = std::clamp(w.coverage * (0.35f + 1.3f * map[0]) + 0.6f * smoothstep(0.7f, 1, w.coverage), 0.0f, 1.4f);
    const float type = clamp01(w.type + (map[1] - 0.5f) * 0.6f);
    const float shape = profile(h, type);
    if (shape <= 0) return 0;
    float n[4];
    const float up = (map[2] - 0.5f) * CloudTextures::kStrayUp, aside = (map[3] - 0.5f) * CloudTextures::kStrayAside;
    sample_shape(*sky.textures, (at.x + o.shape[0] + aside) / CloudTextures::kShapePeriod, (at.y + up) / CloudTextures::kShapePeriod,
                 (at.z + o.shape[1] - aside) / CloudTextures::kShapePeriod, n);
    return clamp01(remap(n[0] * shape, 1 - cover, 1, 0, 1));
}

float cloud_cover_at(const CloudSky& sky, double x, double z) {
    const CloudWeather& w = sky.weather;
    if (!sky.textures || sky.textures->map.empty()) return w.coverage;
    if (w.coverage <= 0) return 0;
    const CloudSky::Offsets o = sky.offsets(x, z);
    float map[4];
    sample_map(*sky.textures, o.map[0] / CloudTextures::kMapPeriod, o.map[1] / CloudTextures::kMapPeriod, map);
    return std::clamp(w.coverage * (0.35f + 1.3f * map[0]) + 0.6f * smoothstep(0.7f, 1, w.coverage), 0.0f, 1.4f);
}

float cloud_light_through(const CloudSky& sky, double x, double z, const gr::Vec3& to_light, int steps) {
    const CloudWeather& w = sky.weather;
    if (w.coverage <= 0 || steps <= 0) return 1;
    const float up = std::max(to_light.y, 0.05f); // (a low sun's way through is long: taken as 3 degrees up at least)
    const float t0 = w.base / up, t1 = (w.base + w.thickness) / up, dt = (t1 - t0) / float(steps);
    float depth = 0;
    for (int i = 0; i < steps; ++i) {
        const float t = t0 + (float(i) + 0.5f) * dt;
        depth += cloud_density(sky, x, z, {to_light.x * t, w.base + (float(i) + 0.5f) / float(steps) * w.thickness, to_light.z * t});
    }
    return std::exp(-depth * dt * w.density * kCloudExtinction);
}

void cloud_jitter(unsigned n, float& x, float& y) {
    // (in double: n * 1/g loses its fraction in a float after a few thousand refreshes)
    const double g = 1.32471795724474602596, a1 = 1 / g, a2 = 1 / (g * g);
    const double k = double(n % (1u << 24));
    x = float(std::fmod(0.5 + a1 * k, 1.0) - 0.5), y = float(std::fmod(0.5 + a2 * k, 1.0) - 0.5);
}

float cloud_shell_distance(float dy, float height) {
    const float r = CloudTextures::kPlanet, c = height * (2 * r + height), b = r * dy;
    return c / (std::sqrt(b * b + c) + b);
}

gr::Vec3 cloud_history_dir(const gr::Vec3& d, float height, float farthest, float shift_x, float shift_z) {
    const float t = std::min(cloud_shell_distance(d.y, height), farthest);
    return gr::normalize(gr::Vec3{d.x * t + shift_x, d.y * t, d.z * t + shift_z});
}

} // namespace openac::render
