#include "openac/sound/thunder.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace openac::sound {

namespace gr = gt3r::render;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr float kSound = 343;        // m/s
constexpr float kBend = 55000;       // m: the arc sound's paths bend over in a storm (Glassner, after Few)
constexpr float kEar = 1.2f;         // m: the ears over the ground

struct Random {
    uint32_t s;
    explicit Random(unsigned seed) : s(seed * 2654435761u + 0x9e3779b9u) {
        if (!s) s = 1;
    }
    float uniform() { // 0..1
        s ^= s << 13, s ^= s >> 17, s ^= s << 5;
        return float(s >> 8) / float(1u << 24);
    }
    float between(float a, float b) { return a + (b - a) * uniform(); }
    gr::Vec3 level_way() {
        const float a = between(0, 2 * float(kPi));
        return {std::cos(a), 0, std::sin(a)};
    }
};

// A second-order low-pass (the widely published biquad form), run over `x` in place.
void low_pass(std::vector<float>& x, float hz, int rate, float q = 0.7071f) {
    const double f = std::clamp(double(hz), 5.0, 0.45 * rate);
    const double w = 2 * kPi * f / rate, c = std::cos(w), al = std::sin(w) / (2 * q);
    const double a0 = 1 + al, b0 = (1 - c) / 2 / a0, b1 = (1 - c) / a0, b2 = b0, a1 = -2 * c / a0, a2 = (1 - al) / a0;
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    for (float& v : x) {
        const double y = b0 * v + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1, x1 = v, y2 = y1, y1 = y, v = float(y);
    }
}

void high_pass(std::vector<float>& x, float hz, int rate) {
    const double w = 2 * kPi * hz / rate, c = std::cos(w), al = std::sin(w) / (2 * 0.7071);
    const double a0 = 1 + al, b0 = (1 + c) / 2 / a0, b1 = -(1 + c) / a0, b2 = b0, a1 = -2 * c / a0, a2 = (1 - al) / a0;
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    for (float& v : x) {
        const double y = b0 * v + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1, x1 = v, y2 = y1, y1 = y, v = float(y);
    }
}

float smoothstep(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

// A channel: its segments' middles and lengths (metres; the ear at the origin, kEar up).
struct Segment {
    gr::Vec3 at;
    float length;
    float strength; // its share of the energy (the main channel 1, branches less)
};

// A walk of `metres` in 3 m steps from `from`, its way `way` (unit) wandering: each step within `spread` of the walk's
// slowly turning mean (the channel's tortuosity at two scales: steps and tens of metres), kept out of the ground.
gr::Vec3 walk(std::vector<Segment>& out, gr::Vec3 from, gr::Vec3 way, float metres, float spread, float strength, Random& rng, bool level) {
    constexpr float kStep = 3;
    gr::Vec3 mean = way;
    for (float done = 0; done < metres; done += kStep) {
        if (rng.uniform() < 0.08f) { // (the mean turns every few tens of metres)
            gr::Vec3 turn{rng.between(-1, 1), level ? rng.between(-0.25f, 0.25f) : rng.between(-0.2f, 0.4f), rng.between(-1, 1)};
            mean = gr::normalize(way + turn * 0.6f);
        }
        gr::Vec3 step{rng.between(-1, 1), rng.between(-1, 1), rng.between(-1, 1)};
        if (level) step.y *= 0.4f;
        const gr::Vec3 d = gr::normalize(mean + step * spread);
        gr::Vec3 to = from + d * kStep;
        if (to.y < 0) to.y = -to.y;
        // (a channel through the clouds weakens towards its tips, so its thunder dies away rather than stops)
        out.push_back({(from + to) * 0.5f, kStep, level ? strength * (1 - 0.8f * done / metres) : strength});
        from = to;
    }
    return from;
}

} // namespace

float air_absorption(float hz) {
    static const float f[] = {63, 125, 250, 500, 1000, 2000, 4000, 8000};
    static const float a[] = {0.1f, 0.3f, 1.1f, 2.8f, 5.0f, 9.0f, 22.9f, 76.6f};
    if (hz <= f[0]) return a[0] * hz / f[0];
    for (int i = 0; i < 7; ++i)
        if (hz <= f[i + 1]) {
            const float t = std::log(hz / f[i]) / std::log(f[i + 1] / f[i]);
            return std::exp(std::log(a[i]) + t * (std::log(a[i + 1]) - std::log(a[i])));
        }
    return a[7] * (hz / f[7]) * (hz / f[7]); // (past 8 kHz: as the square of the frequency, roughly)
}

float heard_cutoff(float metres) {
    const float km = std::max(metres, 1.0f) / 1000;
    float lo = 20, hi = 20000;
    if (air_absorption(hi) * km < 6) return hi;
    for (int i = 0; i < 40; ++i) {
        const float mid = std::sqrt(lo * hi);
        (air_absorption(mid) * km < 6 ? lo : hi) = mid;
    }
    return lo;
}

Clip make_thunder(float distance, bool ground, int rate, unsigned seed) {
    Random rng(seed * 7919u + unsigned(distance));
    const gr::Vec3 ear{0, kEar, 0};
    // Where it struck: `distance` away, some way round.
    const gr::Vec3 struck = rng.level_way() * distance;
    std::vector<Segment> channel;
    const float base = rng.between(1500, 2500); // the clouds' floor
    gr::Vec3 top;
    if (ground) {
        // Up from the ground to the clouds (each step within about 30 degrees of the walk's way), with a few branches
        // off it reaching down and out.
        const size_t first = channel.size();
        top = walk(channel, struck, {0, 1, 0}, base * 1.15f, 0.45f, 1, rng, false);
        const size_t trunk = channel.size() - first;
        const int branches = 3 + int(rng.uniform() * 4);
        for (int b = 0; b < branches; ++b) {
            const Segment from = channel[first + size_t(rng.between(0.3f, 0.95f) * float(trunk))];
            const gr::Vec3 out = gr::normalize(rng.level_way() + gr::Vec3{0, rng.between(-0.6f, 0.1f), 0});
            walk(channel, from.at, out, rng.between(150, 600), 0.6f, rng.between(0.25f, 0.5f), rng, false);
        }
    } else {
        top = struck + gr::Vec3{0, rng.between(3000, 5000), 0};
    }
    // Through the clouds: a long, mostly level channel (most flashes run kilometres within them), forking once or twice.
    const gr::Vec3 away = rng.level_way();
    const gr::Vec3 end = walk(channel, top, away, rng.between(2000, 6000), 0.5f, ground ? 0.7f : 1.0f, rng, true);
    walk(channel, (top + end) * 0.5f, gr::normalize(rng.level_way() + away * 0.3f), rng.between(1000, 3000), 0.5f, 0.5f, rng, true);

    // Each segment's wave: when it arrives, how loud, how long, and which band of the air's filtering it goes through.
    struct Wave {
        float t, amp, half, r;
    };
    std::vector<Wave> waves;
    waves.reserve(channel.size());
    float nearest = 1e30f, farthest = 0;
    for (const Segment& s : channel) {
        const gr::Vec3 d = s.at - ear;
        const float r = std::max(gr::length(d), 30.0f);
        // Refraction's shadow: the channel lower than the arc of kBend over the level distance is not heard (faded
        // over a band about it, not cut).
        const float level = std::hypot(d.x, d.z), shadow = level * level / (2 * kBend);
        const float heard = shadow < 1 ? 1.0f : smoothstep(0.5f * shadow, 1.5f * shadow, s.at.y);
        if (heard <= 0) continue;
        // An N-wave of a few ms at the channel, lengthening as it travels (Glassner's logarithmic growth, ours by ear).
        const float half = rng.between(0.002f, 0.0045f) * (1 + 0.22f * std::log(1 + r / 100));
        waves.push_back({r / kSound, s.strength * heard * s.length / r * rng.between(0.6f, 1.4f), half, r});
        nearest = std::min(nearest, r), farthest = std::max(farthest, r);
    }
    if (waves.empty()) return {};
    const float t0 = nearest / kSound;
    const float seconds = (farthest - nearest) / kSound + 4.5f; // (and the echoes' tail)
    const size_t n = size_t(seconds * float(rate));
    // The air's filtering in bands of distance (each its own low-pass at the cutoff its middle hears), then summed.
    constexpr int kBands = 10;
    const float lr0 = std::log(nearest), lr1 = std::log(std::max(farthest, nearest * 1.01f));
    std::vector<std::vector<float>> bands(kBands, std::vector<float>(n, 0.0f));
    for (const Wave& w : waves) {
        const int b = std::clamp(int((std::log(w.r) - lr0) / (lr1 - lr0) * kBands), 0, kBands - 1);
        std::vector<float>& x = bands[size_t(b)];
        const double start = double(w.t - t0) * rate;
        const int len = std::max(2, int(2 * w.half * float(rate)));
        for (int k = 0; k <= len; ++k) {
            const size_t at = size_t(start) + size_t(k);
            if (at >= n) break;
            x[at] += w.amp * (1 - 2 * float(k) / float(len)); // (the N: up at once, down through 0, back at once)
        }
    }
    std::vector<float> out(n, 0.0f);
    for (int b = 0; b < kBands; ++b) {
        const float r = std::exp(lr0 + (float(b) + 0.5f) / kBands * (lr1 - lr0));
        std::vector<float>& x = bands[size_t(b)];
        const float cut = heard_cutoff(r);
        low_pass(x, cut, rate), low_pass(x, cut, rate); // (fourth order)
        for (size_t i = 0; i < n; ++i) out[i] += x[i];
    }
    // Echoes: the low part again off the ground, the land and the clouds about, many taps over four seconds dying away
    // (a time constant of a second): a tail, not a cut, when the channel's last waves are in.
    std::vector<float> low = out;
    low_pass(low, 700, rate);
    for (int k = 0; k < 160; ++k) {
        const float delay = rng.between(0.05f, 4.0f), gain = rng.between(0.03f, 0.09f) * std::exp(-delay / 1.0f);
        const size_t shift = size_t(delay * float(rate));
        for (size_t i = shift; i < n; ++i) out[i] += gain * low[i - shift];
    }
    high_pass(out, 18, rate);
    // A compressor over it (as Fineberg, Walters and Reiss's: hard and fast), its threshold 18 dB under the loudest,
    // 8 to 1 over it, letting go over 0.4 s: a near crack brought within about 10 dB of the rumble after it.
    float peak = 0;
    for (float v : out) peak = std::max(peak, std::fabs(v));
    {
        const float threshold = peak * 0.126f, release = std::exp(-1.0f / (0.4f * float(rate)));
        float env = 0;
        for (float& v : out) {
            env = std::max(std::fabs(v), env * release);
            if (env > threshold) v *= threshold * std::pow(env / threshold, 1.0f / 8) / env;
        }
    }
    peak = 0;
    for (float v : out) peak = std::max(peak, std::fabs(v));
    Clip c;
    c.channels = 1, c.rate = rate, c.frames = gt3r::u32(n);
    c.pcm.resize(n);
    const float k = 1.2f, norm = 0.9f / std::tanh(k);
    for (size_t i = 0; i < n; ++i) {
        const float fade = std::min(1.0f, float(n - i) / (0.8f * float(rate))); // (the last 0.8 s faded out)
        const float v = norm * std::tanh(k * out[i] / std::max(peak, 1e-9f)) * fade;
        c.pcm[i] = gt3r::s16(std::lround(std::clamp(v, -1.0f, 1.0f) * 32767));
    }
    return c;
}

Thunder::Thunder(Mixer& mixer, int variants, unsigned seed) : mixer_(mixer), variants_(std::max(variants, 1)) {
    for (int kind = 0; kind < 3; ++kind)
        for (int v = 0; v < variants_; ++v)
            clips_.push_back(std::make_shared<Clip>(make_thunder(kDesigned[kind], kind < 2 || v != 1, kRate, seed * 101u + unsigned(kind * 13 + v))));
}

Thunder::~Thunder() { silence(); }

void Thunder::silence() {
    for (const Voice& v : voices_) mixer_.stop(v.id, 0.1f);
    voices_.clear();
}

size_t Thunder::playing() const { return voices_.size(); }

void Thunder::play(int kind, int variant, float distance, const gr::Vec3& toward, float level) {
    kind = std::clamp(kind, 0, 2), variant = std::clamp(variant, 0, variants_ - 1);
    const std::shared_ptr<const Clip>& clip = clips_[size_t(kind * variants_ + variant)];
    if (!clip || clip->frames == 0) return;
    // Each kind as loud as its distance makes it (the clips are each made to the same peak): 1 / distance, the air's
    // absorption of the far ones' high part already in them; within a kind, 1 / distance from its own and as the root
    // of the strike's energy, never past the kind's own (headroom: a strong storm's rumbles overlap, several at once,
    // under a crack, and the mixer's limiter starts at 0.9).
    static constexpr float kKind[3] = {0.85f, 0.5f, 0.26f};
    const float gain = kKind[kind] * std::min(1.0f, std::clamp(kDesigned[kind] / std::max(distance, 100.0f), 0.4f, 1.3f) * std::sqrt(std::max(level, 0.0f)));
    const EarGains e = ear_gains(ear_, toward);
    const float g = gain * level_ * (inside_ ? 0.6f : 1.0f);
    voices_.push_back({mixer_.play(clip, false, 0, e.left * g, e.right * g, 1), toward, gain});
}

void Thunder::update(const Listener& ear, bool inside, float level) {
    ear_ = ear, inside_ = inside, level_ = level;
    voices_.erase(std::remove_if(voices_.begin(), voices_.end(), [&](const Voice& v) { return !mixer_.playing(v.id); }), voices_.end());
    for (const Voice& v : voices_) {
        const EarGains e = ear_gains(ear, v.toward);
        const float g = v.gain * level * (inside ? 0.6f : 1.0f);
        mixer_.set(v.id, e.left * g, e.right * g, 1);
    }
}

} // namespace openac::sound
