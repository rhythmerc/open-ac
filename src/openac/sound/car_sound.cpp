#include "openac/sound/car_sound.h"

#include "openac/formats/ac/ac_text.h"
#include "openac/sim/car_spec.h"

#include "base/file.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace openac::sound {

namespace gr = gt3r::render;

namespace {

constexpr float kPi = 3.14159265f;

std::string base_name(std::string p) {
    while (!p.empty() && (p.back() == '/' || p.back() == '\\')) p.pop_back();
    const size_t s = p.find_last_of("/\\");
    return s == std::string::npos ? p : p.substr(s + 1);
}

// The events played, where from and when (the SDK's emitter picture; docs/SOUND.md).
struct Wanted {
    const char* name;
    bool at_engine;
    int when; // 0 always, 1 inside, 2 outside
};
constexpr Wanted kEvents[] = {
    {"engine_int", true, 1}, {"engine_ext", true, 2}, {"transmission", true, 0}, {"wind", false, 0},
};

} // namespace

std::unique_ptr<CarSound> CarSound::load(const std::string& folder, Mixer& mixer) {
    const std::string sfx = folder + "/sfx";
    std::string bank_path;
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(sfx))
        if (!e.dir && e.name.size() > 5 && e.name.compare(e.name.size() - 5, 5, ".bank") == 0) bank_path = sfx + "/" + e.name;
    if (bank_path.empty()) {
        std::printf("no sound: %s has no sfx/*.bank\n", folder.c_str());
        return nullptr;
    }
    std::string error;
    auto bank = fmod::read_bank(bank_path, &error);
    if (!bank) {
        std::printf("no sound: %s: %s\n", bank_path.c_str(), error.c_str());
        return nullptr;
    }
    auto text = gt3r::read_host_file(sfx + "/GUIDs.txt");
    if (!text) text = gt3r::read_host_file(folder + "/../../sfx/GUIDs.txt");
    if (!text) {
        std::printf("no sound: no GUIDs.txt beside %s or in the game's content/sfx\n", bank_path.c_str());
        return nullptr;
    }
    const auto names = fmod::parse_guids(std::string(text->begin(), text->end()));

    std::unique_ptr<CarSound> s(new CarSound(mixer));
    s->bank_ = std::move(*bank);
    s->events_ = fmod::read_events(s->bank_);
    s->clips_.resize(s->bank_.samples.size());
    const std::string prefix = "event:/cars/" + base_name(folder) + "/";
    for (const Wanted& w : kEvents) {
        for (const auto& [guid, path] : names) {
            if (path != prefix + w.name) continue;
            for (const fmod::Event& e : s->events_) {
                if (e.id != guid) continue;
                Instance in;
                in.name = w.name, in.event = &e;
                in.emitter = w.at_engine ? AtEngine : AtCenter;
                in.when = When(w.when);
                in.voice.assign(e.placements.size(), 0);
                in.was_in.assign(e.placements.size(), 0);
                s->instances_.push_back(std::move(in));
            }
        }
    }
    if (const auto files = sim::car_data_files(folder)) {
        if (const auto it = files->find("sounds.ini"); it != files->end()) {
            const auto place = ac::AcIni::parse(it->second).get("ENGINE", "POSITION");
            if (place && place->rfind("front", 0) == 0) s->engine_place_ = Front;
            if (place && place->rfind("rear", 0) == 0) s->engine_place_ = Rear;
        }
    }
    std::printf("sound: %s, %zu samples; playing", base_name(bank_path).c_str(), s->bank_.samples.size());
    for (const Instance& in : s->instances_) std::printf(" %s", in.name.c_str());
    std::printf("\n");
    return s;
}

CarSound::~CarSound() { silence(); }

std::shared_ptr<const Clip> CarSound::clip(int sample) {
    if (sample < 0 || size_t(sample) >= clips_.size()) return nullptr;
    if (!clips_[size_t(sample)]) {
        const fmod::Sample& s = bank_.samples[size_t(sample)];
        auto c = std::make_shared<Clip>();
        c->pcm = bank_.pcm(s);
        c->channels = std::max(s.channels, 1), c->rate = s.rate ? s.rate : 44100;
        c->frames = gt3r::u32(c->pcm.size() / size_t(c->channels));
        if (s.loop && (*s.loop)[1] < c->frames && (*s.loop)[0] < (*s.loop)[1])
            c->loop_start = (*s.loop)[0], c->loop_end = (*s.loop)[1] + 1;
        clips_[size_t(sample)] = std::move(c);
    }
    return clips_[size_t(sample)];
}

void CarSound::stop(Instance& in) {
    for (int& v : in.voice)
        if (v) mixer_.stop(v), v = 0;
    std::fill(in.was_in.begin(), in.was_in.end(), 0);
}

void CarSound::silence() {
    for (Instance& in : instances_) stop(in);
}

void CarSound::update(const CarSoundState& st, const Listener& ear) {
    const gr::Vec3 engine = engine_place_ == Front  ? st.front_axle
                            : engine_place_ == Rear ? st.rear_axle + gr::normalize(st.front_axle - st.rear_axle) * 0.5f
                                                    : st.center;
    for (Instance& in : instances_) {
        if ((in.when == Inside && !st.inside) || (in.when == Outside && st.inside)) {
            stop(in);
            continue;
        }
        const fmod::Event& e = *in.event;
        const gr::Vec3 at = in.emitter == AtEngine ? engine : st.center;
        const gr::Vec3 to = at - ear.position;
        const float distance = gr::length(to);
        const gr::Vec3 dir = distance > 1e-3f ? to * (1 / distance) : gr::Vec3{0, 0, 0};
        // The event's parameters from the car and the listener; any other at its starting value.
        std::vector<float> values(e.parameters.size());
        for (size_t k = 0; k < values.size(); ++k) {
            const fmod::Parameter& p = e.parameters[k];
            float v = p.initial;
            if (p.name == "rpms") v = float(st.rpm);
            else if (p.name == "throttle") v = float(st.throttle);
            else if (p.name == "speed") v = float(st.speed_kmh);
            else if (p.name == "drivetrain_speed") v = float(st.drivetrain_kmh);
            else if (p.name == "Distance") v = distance;
            else if (p.name == "Event Cone Angle")
                v = distance > 1e-3f ? std::acos(std::clamp(-gr::dot(dir, st.forward), -1.0f, 1.0f)) * 180 / kPi : 0;
            values[k] = std::clamp(v, std::min(p.min, p.max), std::max(p.min, p.max));
        }
        // Placed in space: the panner's distance rolloff; across the ears by the side it is on, less so the wider
        // it sounds (its least extent, or its size seen from here).
        float gain = volume, left = 1, right = 1;
        if (e.spatializer) {
            const fmod::Spatializer& sp = *e.spatializer;
            gain *= sp.gain(distance);
            const float seen = distance > 1e-3f ? 2 * std::atan2(sp.sound_size / 2, distance) * 180 / kPi : 360;
            const float extent = std::clamp(std::max(sp.min_extent, seen), 0.0f, 360.0f);
            const float pan = gr::dot(dir, ear.right) * (1 - extent / 360);
            const float a = (pan + 1) * kPi / 4;
            left = std::cos(a) * 1.41421356f, right = std::sin(a) * 1.41421356f;
        }
        std::vector<char> now(e.placements.size(), 0);
        for (const fmod::Voice& v : fmod::evaluate(e, values)) {
            const size_t p = size_t(v.placement);
            const fmod::Instrument& inst = e.instruments[size_t(v.instrument)];
            now[p] = 1;
            int& id = in.voice[p];
            if (id && !mixer_.playing(id)) id = 0;
            const float g = gain * v.gain;
            if (id) {
                mixer_.set(id, g * left, g * right, v.rate);
                continue;
            }
            // A looping instrument plays while its parameter is in its range; one that plays once, on entering it.
            if (!inst.loops && in.was_in[p]) continue;
            if (inst.samples.empty() || std::uniform_real_distribution<float>(0, 100)(random_) >= inst.probability) continue;
            const int sample = inst.samples[std::uniform_int_distribution<size_t>(0, inst.samples.size() - 1)(random_)];
            const auto c = clip(sample);
            if (!c || c->frames == 0) continue;
            id = mixer_.play(c, inst.loops, double(inst.start_offset) / 100 * c->frames, g * left, g * right, v.rate);
        }
        for (size_t p = 0; p < now.size(); ++p) {
            if (now[p] || !in.voice[p]) continue;
            if (e.instruments[size_t(e.placements[p].instrument)].loops) mixer_.stop(in.voice[p]);
            in.voice[p] = 0;
        }
        in.was_in = std::move(now);
    }
}

} // namespace openac::sound
