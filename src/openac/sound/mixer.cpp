#include "openac/sound/mixer.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace openac::sound {

namespace {

// The filter's coefficients at the mixer's rate: the widely published second-order forms (a low-pass; shelves with a
// slope of 1).
std::array<float, 5> coefficients(const Filter& f, int rate) {
    const double hz = std::clamp(double(f.hz), 10.0, 0.45 * rate);
    const double w = 2 * 3.14159265358979 * hz / rate, c = std::cos(w), sn = std::sin(w);
    double b0, b1, b2, a0, a1, a2;
    if (f.kind == Filter::LowPass) {
        const double alpha = sn / (2 * std::max(double(f.q), 0.1));
        b0 = (1 - c) / 2, b1 = 1 - c, b2 = (1 - c) / 2, a0 = 1 + alpha, a1 = -2 * c, a2 = 1 - alpha;
    } else {
        const double A = std::pow(10.0, std::clamp(double(f.db), -60.0, 60.0) / 40), alpha = sn / 2 * std::sqrt(2.0);
        const double k = 2 * std::sqrt(A) * alpha;
        if (f.kind == Filter::LowShelf) {
            b0 = A * ((A + 1) - (A - 1) * c + k), b1 = 2 * A * ((A - 1) - (A + 1) * c), b2 = A * ((A + 1) - (A - 1) * c - k);
            a0 = (A + 1) + (A - 1) * c + k, a1 = -2 * ((A - 1) + (A + 1) * c), a2 = (A + 1) + (A - 1) * c - k;
        } else {
            b0 = A * ((A + 1) + (A - 1) * c + k), b1 = -2 * A * ((A - 1) + (A + 1) * c), b2 = A * ((A + 1) + (A - 1) * c - k);
            a0 = (A + 1) - (A - 1) * c + k, a1 = 2 * ((A - 1) - (A + 1) * c), a2 = (A + 1) - (A - 1) * c - k;
        }
    }
    return {float(b0 / a0), float(b1 / a0), float(b2 / a0), float(a1 / a0), float(a2 / a0)};
}

} // namespace

int Mixer::play(std::shared_ptr<const Clip> clip, bool loop, double start_frame, float left, float right, float speed,
                float attack) {
    std::lock_guard<std::mutex> g(lock_);
    Voice v;
    if (attack > 0) v.env = 0, v.env_step = 1 / (attack * float(rate_));
    v.id = next_++;
    v.loop = loop;
    v.pos = clip && clip->frames ? std::clamp(start_frame, 0.0, double(clip->frames - 1)) : 0;
    v.clip = std::move(clip);
    v.left = left, v.right = right, v.speed = speed;
    v.at_speed = speed; // its first block ramps the gain up from silence, not the speed
    voices_.push_back(std::move(v));
    return voices_.back().id;
}

void Mixer::set(int id, float left, float right, float speed) {
    std::lock_guard<std::mutex> g(lock_);
    for (Voice& v : voices_)
        if (v.id == id && !v.stopping) v.left = left, v.right = right, v.speed = speed;
}

void Mixer::stop(int id, float release) {
    std::lock_guard<std::mutex> g(lock_);
    for (Voice& v : voices_) {
        if (v.id != id || v.stopping) continue;
        v.stopping = true;
        if (release > 0) v.env_step = -std::max(v.env, 1e-3f) / (release * float(rate_));
        else v.left = v.right = 0;
    }
}

void Mixer::filter(int id, const std::vector<Filter>& filters) {
    std::lock_guard<std::mutex> g(lock_);
    for (Voice& v : voices_) {
        if (v.id != id || v.filters == filters) continue;
        if (v.filters.size() != filters.size()) v.state.assign(filters.size(), {0, 0, 0, 0});
        v.filters = filters;
        v.coef.resize(filters.size());
        for (size_t k = 0; k < filters.size(); ++k) v.coef[k] = coefficients(filters[k], rate_);
    }
}

bool Mixer::playing(int id) const {
    std::lock_guard<std::mutex> g(lock_);
    for (const Voice& v : voices_)
        if (v.id == id) return true;
    return false;
}

size_t Mixer::voices() const {
    std::lock_guard<std::mutex> g(lock_);
    return voices_.size();
}

void Mixer::set_level(float level) {
    std::lock_guard<std::mutex> g(lock_);
    level_ = std::clamp(level, 0.0f, 1.0f);
}

void Mixer::mix(float* out, size_t frames) {
    std::fill(out, out + 2 * frames, 0.0f);
    std::lock_guard<std::mutex> g(lock_);
    const float n = float(std::max<size_t>(frames, 1));
    for (Voice& v : voices_) {
        const Clip& c = *v.clip;
        if (c.frames == 0 || c.channels < 1) {
            v.stopping = true, v.at_left = v.at_right = 0;
            continue;
        }
        const size_t end = v.loop && c.loop_end > c.loop_start && c.loop_end <= c.frames ? c.loop_end : c.frames;
        const size_t start = v.loop && end == c.loop_end ? c.loop_start : 0;
        const double step0 = double(v.at_speed) * c.rate / rate_, step1 = double(v.speed) * c.rate / rate_;
        bool ended = false;
        for (size_t i = 0; i < frames; ++i) {
            const float t = float(i) / n;
            v.env = std::clamp(v.env + v.env_step, 0.0f, 1.0f);
            const float gl = (v.at_left + (v.left - v.at_left) * t) * v.env, gr = (v.at_right + (v.right - v.at_right) * t) * v.env;
            const size_t a = size_t(v.pos);
            size_t b = a + 1;
            if (b >= end) b = v.loop ? start : a;
            const float f = float(v.pos - double(a));
            const gt3r::s16* pa = &c.pcm[a * size_t(c.channels)];
            const gt3r::s16* pb = &c.pcm[b * size_t(c.channels)];
            float l = (float(pa[0]) + (float(pb[0]) - float(pa[0])) * f) / 32768.0f;
            const bool mono = c.channels == 1;
            float r = mono ? l : (float(pa[1]) + (float(pb[1]) - float(pa[1])) * f) / 32768.0f;
            for (size_t k = 0; k < v.coef.size(); ++k) { // transposed direct form II, each side (a mono clip's once)
                const std::array<float, 5>& q = v.coef[k];
                std::array<float, 4>& z = v.state[k];
                const float yl = q[0] * l + z[0];
                z[0] = q[1] * l - q[3] * yl + z[1], z[1] = q[2] * l - q[4] * yl;
                l = yl;
                if (mono) continue;
                const float yr = q[0] * r + z[2];
                z[2] = q[1] * r - q[3] * yr + z[3], z[3] = q[2] * r - q[4] * yr;
                r = yr;
            }
            if (mono) r = l;
            out[2 * i] += l * gl, out[2 * i + 1] += r * gr;
            v.pos += step0 + (step1 - step0) * t;
            if (v.pos >= double(end)) {
                if (!v.loop || end <= start) {
                    ended = true;
                    break;
                }
                v.pos = double(start) + std::fmod(v.pos - double(start), double(end - start));
            }
        }
        v.at_left = v.left, v.at_right = v.right, v.at_speed = v.speed;
        if (ended) v.stopping = true, v.at_left = v.at_right = 0;
    }
    // Stopped voices are gone once their gain has reached nothing.
    std::erase_if(voices_, [](const Voice& v) { return v.stopping && ((v.at_left == 0 && v.at_right == 0) || v.env <= 0); });
    // A soft knee at 0.9: what is under it unchanged, peaks above rounded off toward full scale (never past it). The
    // whole at its level first.
    for (size_t i = 0; i < 2 * frames; ++i) {
        if (level_ != 1 || at_level_ != 1) out[i] *= at_level_ + (level_ - at_level_) * float(i / 2) / n;
        const float x = out[i], a = std::fabs(x);
        if (a > 0.9f) out[i] = std::copysign(0.9f + 0.1f * std::tanh((a - 0.9f) / 0.1f), x);
    }
    at_level_ = level_;
}

struct AudioOutput::Impl {
    Mixer* mixer = nullptr;
    SDL_AudioStream* stream = nullptr;
    std::vector<float> buffer;
    // How the device is kept fed, logged every 10 s: the asks, the mix's time, and the asks that came after all that
    // was given before had played (the sound broken up).
    Uint64 since = 0, last = 0, mixing = 0, most = 0;
    double owed = 0; // s of sound given and not yet due at `last`
    int asks = 0, late = 0;
    size_t given = 0;
};

namespace {
void SDLCALL feed(void* user, SDL_AudioStream* stream, int additional, int) {
    auto* impl = static_cast<AudioOutput::Impl*>(user);
    const size_t frames = size_t(std::max(additional, 0)) / (2 * sizeof(float));
    if (frames == 0) return;
    const Uint64 t0 = SDL_GetTicksNS();
    if (impl->last) {
        impl->owed -= double(t0 - impl->last) * 1e-9;
        if (impl->owed < -0.002) ++impl->late; // (2 ms of slack for the clocks' jitter)
        impl->owed = std::max(impl->owed, 0.0);
    } else {
        impl->since = t0;
    }
    impl->buffer.resize(2 * frames);
    impl->mixer->mix(impl->buffer.data(), frames);
    SDL_PutAudioStreamData(stream, impl->buffer.data(), int(impl->buffer.size() * sizeof(float)));
    const Uint64 t1 = SDL_GetTicksNS();
    impl->mixing += t1 - t0, impl->most = std::max(impl->most, t1 - t0), ++impl->asks, impl->given += frames;
    impl->owed += double(frames) / impl->mixer->rate(), impl->last = t0;
    if (t1 - impl->since >= 10000000000ull) {
        std::printf("sound: %d asks of %.0f frames, mixed in %.2f ms (at most %.2f), %d late, %zu voices\n", impl->asks,
                    double(impl->given) / impl->asks, double(impl->mixing) / impl->asks / 1e6, double(impl->most) / 1e6, impl->late,
                    impl->mixer->voices());
        std::fflush(stdout);
        impl->since = t1, impl->mixing = impl->most = 0, impl->asks = impl->late = 0, impl->given = 0;
    }
}
} // namespace

std::unique_ptr<AudioOutput> AudioOutput::open(Mixer& mixer) {
    if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        std::printf("no sound: %s\n", SDL_GetError());
        return nullptr;
    }
    std::unique_ptr<AudioOutput> out(new AudioOutput);
    out->impl_ = std::make_unique<Impl>();
    out->impl_->mixer = &mixer;
    const SDL_AudioSpec spec{SDL_AUDIO_F32, 2, mixer.rate()};
    out->impl_->stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, feed, out->impl_.get());
    if (!out->impl_->stream) {
        std::printf("no sound: %s\n", SDL_GetError());
        return nullptr;
    }
    SDL_ResumeAudioStreamDevice(out->impl_->stream);
    std::printf("sound: %s, %d Hz\n", SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "?", mixer.rate());
    return out;
}

void AudioOutput::pause(bool paused) {
    if (paused) SDL_PauseAudioStreamDevice(impl_->stream), impl_->last = 0, impl_->owed = 0; // (a pause is not late)
    else SDL_ResumeAudioStreamDevice(impl_->stream);
}

AudioOutput::~AudioOutput() {
    if (impl_ && impl_->stream) SDL_DestroyAudioStream(impl_->stream);
}

} // namespace openac::sound
