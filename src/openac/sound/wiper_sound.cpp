#include "openac/sound/wiper_sound.h"

#include "openac/ui/rml.h"

#include "base/file.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

// stb_vorbis's declarations (its implementation: sound/stb_vorbis.cpp).
#define STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"

// What each part is made from, and where the facts come from, is in docs/RAIN.md "Wiper sound". The levels, the pitch's
// curve and the mix are ours, set by ear; marked so where they are set. The recordings are cut by tools/wiper_clips.py.

namespace openac::sound {

namespace {

constexpr double kPi = 3.141592653589793, kTau = 2 * kPi;

// A small, fast generator (xorshift), the same numbers for the same seed (as rain_sound.cpp's).
struct Random {
    uint32_t s;
    explicit Random(unsigned seed) : s(seed * 2654435761u + 1u) {
        for (int i = 0; i < 4; ++i) next();
    }
    uint32_t next() {
        s ^= s << 13, s ^= s >> 17, s ^= s << 5;
        return s;
    }
    double unit() { return double(next() >> 8) * (1.0 / 16777216.0); } // 0..1
    double between(double a, double b) { return a + (b - a) * unit(); }
};

// A second-order filter (the widely published forms): 0 low-pass, 1 high-pass, 2 band-pass (0 dB at its peak).
struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    Biquad(int kind, double hz, double q, int rate) {
        const double w = kTau * std::clamp(hz, 5.0, 0.45 * rate) / rate, c = std::cos(w), alpha = std::sin(w) / (2 * q);
        double b[3];
        const double a0 = 1 + alpha;
        if (kind == 0) b[0] = (1 - c) / 2, b[1] = 1 - c, b[2] = (1 - c) / 2;
        else if (kind == 1) b[0] = (1 + c) / 2, b[1] = -(1 + c), b[2] = (1 + c) / 2;
        else b[0] = alpha, b[1] = 0, b[2] = -alpha;
        b0 = b[0] / a0, b1 = b[1] / a0, b2 = b[2] / a0, a1 = -2 * c / a0, a2 = (1 - alpha) / a0;
    }
    double run(double in) {
        const double out = b0 * in + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1, x1 = in, y2 = y1, y1 = out;
        return out;
    }
};
// Filtered round a circle: run twice over the loop, the second pass kept, so it ends where it began.
void filter(std::vector<float>& x, int kind, double hz, double q, int rate) {
    Biquad f(kind, hz, q, rate);
    const size_t n = x.size();
    std::vector<float> y(n);
    for (size_t i = 0; i < 2 * n; ++i) {
        const double out = f.run(x[i % n]);
        if (i >= n) y[i - n] = float(out);
    }
    x.swap(y);
}

double rms(const std::vector<float>& x) {
    double s = 0;
    for (float v : x) s += double(v) * v;
    return std::sqrt(s / double(std::max<size_t>(x.size(), 1)));
}

// White noise filtered to between `low` and `high` Hz round the loop, at an rms of 1.
std::vector<float> band(size_t n, double low, double high, int rate, Random& rng) {
    std::vector<float> x(n);
    for (float& v : x) v = float(rng.between(-1, 1));
    filter(x, 1, low, 0.7071, rate), filter(x, 0, high, 0.7071, rate), filter(x, 0, high, 0.7071, rate);
    const double scale = 1 / std::max(rms(x), 1e-9);
    for (float& v : x) v = float(v * scale);
    return x;
}

// A whole number of cycles in `seconds` nearest `hz` (so a loop of them is seamless).
double fit(double hz, double seconds) { return std::max(1.0, std::round(hz * seconds)) / seconds; }

Clip to_clip(const std::vector<float>& x, int rate) {
    float peak = 1e-9f;
    for (float v : x) peak = std::max(peak, std::fabs(v));
    Clip c;
    c.channels = 1, c.rate = rate, c.frames = gt3r::u32(x.size());
    c.pcm.resize(x.size());
    const double scale = 0.9 * 32767 / peak;
    for (size_t i = 0; i < x.size(); ++i) c.pcm[i] = gt3r::s16(std::lround(std::clamp(x[i] * scale, -32767.0, 32767.0)));
    return c;
}

float clip_rms(const Clip& c) {
    double s = 0;
    for (gt3r::s16 v : c.pcm) s += double(v) * double(v);
    return float(std::sqrt(s / double(std::max<size_t>(c.pcm.size(), 1))) / 32768.0);
}

float smooth(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

// Slow swells (sines fitting the loop whole), by as much as `depth`: the blade's pressure along its sweep.
void swell(std::vector<float>& x, double depth, int rate, Random& rng) {
    const double seconds = double(x.size()) / rate;
    double f[3], phase[3];
    for (int k = 0; k < 3; ++k) f[k] = fit(rng.between(0.5, 3), seconds), phase[k] = rng.unit() * kTau;
    for (size_t i = 0; i < x.size(); ++i) {
        const double t = double(i) / rate;
        double s = 0;
        for (int k = 0; k < 3; ++k) s += std::sin(kTau * f[k] * t + phase[k]) / 3;
        x[i] = float(x[i] * (1 + depth * s));
    }
}

// The blade pushing water across the glass: a soft, dull hiss (ours).
void swish(std::vector<float>& x, int rate, Random& rng) {
    x = band(x.size(), 400, 2500, rate, rng);
    swell(x, 0.3, rate, rng);
}

// The blade on dry glass: broadband with tones in it, from the blade's vibration across and against the glass (Zhang
// 2010), shaken at the arm's own frequency (about 29 Hz in the blade rig of Frontiers 2024, chatter being under 100 Hz).
void scrape(std::vector<float>& x, int rate, Random& rng) {
    const double seconds = double(x.size()) / rate, chatter = fit(29, seconds);
    x = band(x.size(), 700, 6000, rate, rng);
    std::vector<float> ring = band(x.size(), 20, 20000, rate, rng); // (white: rung below)
    filter(ring, 2, 1200, 5, rate);
    const double scale = 0.6 / std::max(rms(ring), 1e-9);
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = float((x[i] + ring[i] * scale) * (1 + 0.45 * std::sin(kTau * chatter * double(i) / rate)));
    swell(x, 0.25, rate, rng);
}

} // namespace

int wiper_strokes(double was, double now, double turn) {
    if (now <= 0) return was > 0 && was < turn ? 1 : 0; // parked (a cycle ended: its turn passed in a long frame)
    if (was <= 0 || now < was) return now >= turn ? 2 : 1; // a cycle begun
    return was < turn && now >= turn ? 1 : 0;
}

float wiper_water(float drops, float intensity) {
    const float film = 0.7f * smooth(0.05f, 0.4f, intensity);
    return 1 - std::exp(-std::max(drops, 0.0f) / 0.15f) * (1 - film);
}

WiperMix wiper_mix(const WiperHeard& h) {
    WiperMix m;
    const float dry = 1 - std::clamp(h.water, 0.0f, 1.0f), v = std::max(h.speed, 0.0f);
    if (!h.moving) return m;
    // The thock: its peak 0.12 before the level against the rain below (its loudest 20 ms at -29 dBFS: the level the
    // rest is set against), a little louder on
    // dry glass (ours). The far end's 4 dB quieter (measured, at both speeds), at the fast speed its energy about 300 Hz
    // against 165 (measured), at the slow about the same (0.95: measured 220 against 236).
    m.thock = (h.fast ? 0.09f : 0.12f) * (0.8f + 0.4f * dry);
    // (Played higher it is shorter and its loudest 20 ms less: 0.85 at the fast speed comes out 4 dB under.)
    m.far_thock = h.fast ? 0.85f : 0.63f, m.far_pitch = h.fast ? 1.6f : 0.95f;
    // The blade as it moves: dry, about 41 dB under a thock's loudest 20 ms between 1 and 6 kHz (measured: 34 to 42
    // dB); over water 7 dB under that (ours: not measured; wetness counting for more than speed, Zhang 2010).
    const float move = smooth(0.03f, 0.3f, v) * std::sqrt(std::min(v, 1.5f));
    m.scrape = 0.00035f * dry * move;
    m.swish = 0.00016f * (1 - dry) * move;
    // The chirp: its loudest 20 ms 30 dB under a thock's (measured), on dry glass, at the slower speeds (at the fast one
    // none stands apart from the thocks).
    m.chirp = h.fast ? 0.0f : 0.0016f * dry * dry;
    // The recordings: the slow speed's near thock's peak, a little louder on dry glass as the thock made in code, the
    // rest as recorded against it; at each speed as loud in rms over its cycles as the sound made in code was (by ear
    // at that level in the headset: 9 dB over the rain below), wet or dry (within 1 dB: the wiper_recordings test).
    // The recordings' thocks louder at the fast speed, against the made ones' quieter there, so turned down there 3.5
    // dB more. The squeak as the glass dries, 18 dB under that thock at its driest (ours: the recording's was louder
    // than its thocks, the chirp measured on the user's car 30 dB under), at the slower speeds; none on glass wetter
    // than 0.6 (the drying glass of the recording's end).
    const float recorded = h.fast ? 0.036f : 0.054f;
    m.recorded = recorded * (0.8f + 0.4f * dry);
    m.squeak = h.fast ? 0.0f : 0.125f * recorded * smooth(0.4f, 0.9f, dry);
    if (!h.inside) m.swish *= 0.5f, m.scrape *= 0.5f, m.chirp *= 0.5f, m.thock *= 0.35f, m.recorded *= 0.35f, m.squeak *= 0.5f;
    // All of it against the rain heard from the seat: 9 dB up (by ear in the headset: at the recording's level the
    // wipers were lost under the rain).
    constexpr float kOverRain = 2.8f;
    m.swish *= kOverRain, m.scrape *= kOverRain, m.chirp *= kOverRain, m.thock *= kOverRain, m.recorded *= kOverRain, m.squeak *= kOverRain;
    return m;
}

Clip make_wiper_loop(WiperLoop kind, int rate, unsigned seed) {
    Random rng(seed * 7919u + unsigned(kind) * 104729u);
    std::vector<float> x(size_t(2 * rate), 0.0f);
    switch (kind) {
    case WiperLoop::Swish: swish(x, rate, rng); break;
    case WiperLoop::Scrape: scrape(x, rate, rng); break;
    case WiperLoop::Count: break;
    }
    return to_clip(x, rate);
}

Clip make_wiper_chirp(int rate, unsigned seed) {
    // The rubber's chirp on dry glass, as measured: a tone from 2.04 rising to 2.2 kHz, within 10 dB of its loudest for
    // 150 to 300 ms; a little of its second harmonic and of noise about it (ours).
    Random rng(seed * 2654435761u + 17u);
    const double length = 0.3, f0 = rng.between(2000, 2080);
    std::vector<float> x(size_t(length * rate));
    Biquad grit(2, f0, 4, rate);
    double phase = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        const double t = double(i) / rate, u = t / length;
        phase += kTau * f0 * (1 + 0.08 * u) / rate;
        const double env = std::sin(kPi * std::min(u * 1.6, 1.0)) * (u < 0.625 ? 1.0 : std::exp(-(u - 0.625) * 8));
        x[i] = float(env * (std::sin(phase) + 0.2 * std::sin(2 * phase) + 0.15 * grit.run(rng.between(-1, 1))));
    }
    return to_clip(x, rate);
}

Clip make_wiper_thock(int index, int rate, unsigned seed) {
    // A stroke begun: a low thump (the motor and the linkage taking up the load, its pitch falling from 160 to 95 Hz),
    // the linkage's knock under the scuttle (two of its modes, 260 and 700 Hz: what small speakers, a headset's, still
    // play of it) and the blade's lip flipping over (a short burst about 2 kHz). Each of kThocks a little apart in pitch.
    // Ours.
    Random rng(seed * 31337u + unsigned(index) * 7u);
    const double v = rng.between(0.92, 1.08), knock = rng.between(0.6, 0.85);
    std::vector<float> x(size_t(0.3 * rate));
    Biquad lip(2, 2000 * v, 1, rate);
    double phase = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        const double t = double(i) / rate, k = std::max(t - 0.002, 0.0);
        phase += kTau * (95 + 65 * std::exp(-t / 0.015)) * v / rate;
        double s = std::sin(phase) * (1 - std::exp(-t / 0.002)) * std::exp(-t / 0.04);
        if (t > 0.002) s += knock * std::sin(kTau * 260 * v * k) * std::exp(-k / 0.02) + 0.35 * std::sin(kTau * 700 * v * k) * std::exp(-k / 0.01);
        s += 0.3 * lip.run(rng.between(-1, 1) * std::exp(-t / 0.006));
        x[i] = float(s);
    }
    return to_clip(x, rate);
}

namespace {

// A clip of the recordings: its Ogg Vorbis file decoded whole (the engine's stb_vorbis), mono; null when it is not
// there or does not decode.
std::shared_ptr<const Clip> load_clip(const std::string& path) {
    const std::optional<gt3r::Bytes> bytes = ui::read_file(path); // (the recordings may be the program's own)
    if (!bytes || bytes->empty()) return nullptr;
    int channels = 0, rate = 0;
    short* pcm = nullptr;
    const int frames = stb_vorbis_decode_memory(bytes->data(), int(bytes->size()), &channels, &rate, &pcm);
    std::shared_ptr<Clip> c;
    if (frames > 0 && channels == 1 && rate > 0) {
        c = std::make_shared<Clip>();
        c->channels = 1, c->rate = rate, c->frames = gt3r::u32(frames);
        c->pcm.assign(pcm, pcm + frames);
    }
    std::free(pcm);
    return c;
}

float clip_peak(const Clip& c) {
    int peak = 1;
    for (gt3r::s16 v : c.pcm) peak = std::max(peak, std::abs(int(v)));
    return float(peak) / 32768.0f;
}

} // namespace

std::shared_ptr<const WiperClips> load_wiper_clips(const std::string& folder) {
    auto w = std::make_shared<WiperClips>();
    const auto get = [&](const std::string& name, std::shared_ptr<const Clip>& into) {
        into = load_clip(folder.empty() ? name + ".ogg" : folder + "/" + name + ".ogg");
        return into != nullptr;
    };
    static const char* speeds[WiperClips::kSpeeds] = {"slow", "fast"};
    static const char* ways[2] = {"out", "back"};
    for (int s = 0; s < WiperClips::kSpeeds; ++s)
        for (int d = 0; d < 2; ++d)
            for (int t = 0; t < WiperClips::kTakes; ++t)
                if (!get(std::string("stroke-") + speeds[s] + "-" + ways[d] + "-" + std::to_string(t + 1), w->strokes[s][d][t])) return nullptr;
    static const char* thocks[int(WiperThock::Count)] = {"thock-slow-near", "thock-slow-far", "thock-fast-near", "thock-fast-far", "thock-park"};
    for (int k = 0; k < int(WiperThock::Count); ++k)
        if (!get(thocks[k], w->thocks[k])) return nullptr;
    if (!get("chirp", w->squeak)) return nullptr;
    w->thock_peak = clip_peak(*w->thocks[int(WiperThock::SlowNear)]);
    return w;
}

std::shared_ptr<const WiperClips> wiper_clips() {
    static std::mutex lock;
    static bool tried = false;
    static std::shared_ptr<const WiperClips> clips;
    std::lock_guard<std::mutex> hold(lock);
    if (!tried) {
        tried = true;
        clips = load_wiper_clips(ui::asset("sounds/wipers"));
        if (!clips) std::fprintf(stderr, "the wipers' recordings are not all there (%s): their sound made in code\n", ui::asset("sounds/wipers").c_str());
    }
    return clips;
}

WiperFit wiper_fit(const float* seconds, int count, float stroke) {
    WiperFit fit;
    if (count <= 0 || stroke <= 0) return fit;
    float best = 1e30f;
    for (int i = 0; i < count; ++i) {
        const float off = std::fabs(std::log(std::max(seconds[i], 1e-3f) / stroke));
        if (off < best) best = off, fit.index = i;
    }
    fit.speed = std::clamp(seconds[fit.index] / stroke, 0.8f, 1.25f);
    return fit;
}

void WiperSchedule::step(const WiperHeard& h, std::vector<WiperCue>& out) {
    out.clear();
    const float cycle = h.cycle > 0 ? h.cycle : 60.0f / (h.fast ? 65.0f : 45.0f), turn = std::clamp(h.turn, 0.2f, 0.8f);
    const WiperThock near_end = h.fast ? WiperThock::FastNear : WiperThock::SlowNear, far_end = h.fast ? WiperThock::FastFar : WiperThock::SlowFar;
    // Parked a second frame after a cycle: at rest.
    if (arriving_ && !h.moving && h.strokes == 0) out.push_back({WiperThock::Park, false, false, 0}), arriving_ = false;
    for (int i = 0; i < h.strokes; ++i) {
        // Of two in a frame the second is the far end's; of one, the far end's when out past a half or as the cycle
        // ended (its turn passed in a long frame).
        const bool at_far = h.strokes > 1 ? i == 1 : (!h.moving || h.out >= 0.5f);
        if (at_far) out.push_back({far_end, true, false, cycle * (1 - turn)});
        else out.push_back({near_end, true, true, cycle * turn}), arriving_ = false;
    }
    if (moving_ && !h.moving) arriving_ = true;
    moving_ = h.moving;
}

WiperSound::WiperSound(Mixer& mixer, unsigned seed) : WiperSound(mixer, wiper_clips(), seed) {}

WiperSound::WiperSound(Mixer& mixer, std::shared_ptr<const WiperClips> clips, unsigned seed)
    : mixer_(mixer), clips_(std::move(clips)), random_(seed * 2246822519u + 3266489917u) {
    for (int k = 0; k < kLoops; ++k) {
        auto clip = std::make_shared<Clip>(make_wiper_loop(WiperLoop(k), mixer.rate(), seed));
        loop_rms_[k] = std::max(clip_rms(*clip), 1e-4f);
        loops_[k] = std::move(clip);
    }
    if (clips_) return;
    for (int k = 0; k < kThocks; ++k) thocks_[k] = std::make_shared<Clip>(make_wiper_thock(k, mixer.rate(), seed));
    chirp_ = std::make_shared<Clip>(make_wiper_chirp(mixer.rate(), seed));
}

WiperSound::~WiperSound() { silence(); }

void WiperSound::silence() {
    for (int& v : voices_)
        if (v) mixer_.stop(v, 0.1f), v = 0;
    if (stroke_voice_) mixer_.stop(stroke_voice_, 0.1f), stroke_voice_ = 0;
}

void WiperSound::update(const WiperHeard& h, float seconds) {
    const float dt = std::clamp(seconds, 0.0f, 0.25f);
    // Between cycles at a steady speed the wipers are parked a frame: held over it as they were, so the motor runs on.
    parked_ = h.moving ? 0 : parked_ + dt;
    WiperHeard s = h;
    if (h.moving) last_ = h;
    else if (parked_ < 0.15f) s = last_, s.strokes = h.strokes, s.inside = h.inside;
    water_ += (std::clamp(s.water, 0.0f, 1.0f) - water_) * (1 - std::exp(-dt / 0.08f));
    s.water = water_;
    const WiperMix m = wiper_mix(s);
    const float target[kLoops] = {m.swish, m.scrape};
    for (int k = 0; k < kLoops; ++k) {
        const float gain = std::min(target[k] / loop_rms_[k], 4.0f);
        // The scrape a little higher the faster the blade (ours).
        const float speed = k == int(WiperLoop::Scrape) ? 0.9f + 0.15f * std::min(s.speed / 1.5f, 1.0f) : 1.0f;
        if (gain < 1e-5f) { // (the blade is quiet: its loops' gains are small)
            if (voices_[k]) mixer_.stop(voices_[k], 0.08f), voices_[k] = 0;
            continue;
        }
        if (!voices_[k] || !mixer_.playing(voices_[k]))
            voices_[k] = mixer_.play(loops_[k], true, double(loops_[k]->frames) * 0.29 * k, gain * h.left, gain * h.right, speed, 0.04f);
        else
            mixer_.set(voices_[k], gain * h.left, gain * h.right, speed);
    }
    if (clips_) {
        // The recordings, as the schedule has them: each thock (a little apart in pitch, 3% either way: ours), and with it
        // its stroke, of the speed whose clip is nearest its length (its takes in turn), fitted to it and 4% longer (a
        // frame late, the next thock leaves no gap: ours), the last stroke let go (over 30 ms) as the next begins. The
        // squeak after the far end's thock on drying glass.
        schedule_.step(h, cues_);
        WiperHeard r = s; // (as moving: the rest's thock and a cycle's end come parked)
        r.moving = true;
        const WiperMix mr = wiper_mix(r);
        const float gain = mr.recorded / std::max(clips_->thock_peak, 1e-3f);
        for (const WiperCue& c : cues_) {
            if (gain <= 0) break;
            random_ = random_ * 1664525u + 1013904223u;
            const float pitch = 0.97f + 0.06f * float(random_ >> 8) * (1.0f / 16777216.0f);
            mixer_.play(clips_->thocks[int(c.thock)], false, 0, gain * h.left, gain * h.right, pitch);
            if (!c.stroke) continue;
            const int way = c.out ? 0 : 1, take = int(takes_++ % WiperClips::kTakes);
            float seconds[WiperClips::kSpeeds];
            for (int k = 0; k < WiperClips::kSpeeds; ++k) {
                const Clip& clip = *clips_->strokes[k][way][take];
                seconds[k] = float(clip.frames) / float(clip.rate);
            }
            const WiperFit fit = wiper_fit(seconds, WiperClips::kSpeeds, c.seconds);
            if (stroke_voice_) mixer_.stop(stroke_voice_, 0.03f);
            stroke_voice_ = mixer_.play(clips_->strokes[fit.index][way][take], false, 0, gain * h.left, gain * h.right, 0.96f * fit.speed);
            if (!c.out && mr.squeak > 0) chirp_in_ = kWiperChirpDelay, chirp_gain_ = mr.squeak / 0.89f;
        }
        if (chirp_in_ >= 0 && (chirp_in_ -= dt) < 0) {
            if (s.moving && mr.squeak > 0) mixer_.play(clips_->squeak, false, 0, chirp_gain_ * h.left, chirp_gain_ * h.right, 1.0f);
            chirp_in_ = -1;
        }
        return;
    }
    // A thock each stroke begun (one of kThocks in turn, a little apart in pitch), its peak the mix's: leaving park, or at
    // the far end (out past a half; of two in one frame, the second), quieter and pitched as the mix has it; the chirp
    // after the far end's.
    for (int i = 0; i < h.strokes && m.thock > 0; ++i) {
        random_ = random_ * 1664525u + 1013904223u;
        const bool far = h.strokes > 1 ? i == 1 : h.out >= 0.5f;
        float pitch = 0.95f + 0.1f * float(random_ >> 8) * (1.0f / 16777216.0f), gain = m.thock / 0.9f;
        if (far) {
            pitch *= m.far_pitch, gain *= m.far_thock;
            if (m.chirp > 0) chirp_in_ = kWiperChirpDelay, chirp_gain_ = m.chirp / 0.9f;
        }
        mixer_.play(thocks_[next_thock_++ % kThocks], false, 0, gain * h.left, gain * h.right, pitch);
    }
    if (chirp_in_ >= 0 && (chirp_in_ -= dt) < 0) {
        if (s.moving && m.chirp > 0) mixer_.play(chirp_, false, 0, chirp_gain_ * h.left, chirp_gain_ * h.right, 1.0f);
        chirp_in_ = -1;
    }
}

} // namespace openac::sound
