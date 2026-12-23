#include "openac/sound/car_sound.h"

#include "openac/base/game_folder.h"
#include "openac/formats/ac/ac_text.h"
#include "openac/sim/car_spec.h"

#include "base/file.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace openac::sound {

namespace gr = gt3r::render;

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kSoundSpeed = 343; // m/s

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string base_name(std::string p) {
    while (!p.empty() && (p.back() == '/' || p.back() == '\\')) p.pop_back();
    const size_t s = p.find_last_of("/\\");
    return s == std::string::npos ? p : p.substr(s + 1);
}

} // namespace

std::string car_bank(const std::string& car_folder_name, std::vector<std::string> files, const std::string& guids) {
    std::vector<std::string> banks;
    for (std::string& f : files)
        if (f.size() > 5 && lower(f.substr(f.size() - 5)) == ".bank") banks.push_back(std::move(f));
    std::sort(banks.begin(), banks.end());
    auto named = [&](const std::string& name) -> std::string {
        for (const std::string& b : banks)
            if (lower(b) == lower(name) + ".bank") return b;
        return {};
    };
    if (std::string b = named(car_folder_name); !b.empty()) return b;
    for (size_t at = guids.find("bank:/"); at != std::string::npos; at = guids.find("bank:/", at + 6)) {
        const size_t end = guids.find_first_of("\r\n", at);
        const std::string name = guids.substr(at + 6, end == std::string::npos ? std::string::npos : end - at - 6);
        if (lower(name) == "common" || lower(name) == "showroom") continue;
        if (std::string b = named(name); !b.empty()) return b;
    }
    return banks.empty() ? std::string() : banks.front();
}

std::unique_ptr<CarSound> CarSound::load(const std::string& folder, Mixer& mixer, const std::string& game, bool other) {
    const std::string game_sfx = game_folder(game, folder) + "/content/sfx";
    const std::string sfx = folder + "/sfx";
    auto text = gt3r::read_host_file(sfx + "/GUIDs.txt");
    if (!text) text = gt3r::read_host_file(game_sfx + "/GUIDs.txt");
    std::vector<std::string> banks;
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(sfx))
        if (!e.dir) banks.push_back(e.name);
    const std::string bank_name = car_bank(base_name(folder), std::move(banks), text ? std::string(text->begin(), text->end()) : "");
    if (bank_name.empty()) {
        std::printf("no sound: %s has no sfx/*.bank\n", folder.c_str());
        return nullptr;
    }
    const std::string bank_path = sfx + "/" + bank_name;
    std::string error;
    auto bank = fmod::read_bank(bank_path, &error);
    if (!bank) {
        std::printf("no sound: %s: %s\n", bank_path.c_str(), error.c_str());
        return nullptr;
    }
    if (!text) {
        std::printf("no sound: no GUIDs.txt beside %s or in the game's content/sfx\n", bank_path.c_str());
        return nullptr;
    }
    const auto names = fmod::parse_guids(std::string(text->begin(), text->end()));

    std::unique_ptr<CarSound> s(new CarSound(mixer));
    auto source = [&s](fmod::Bank b) {
        auto src = std::make_shared<Source>();
        src->bank = std::move(b);
        src->events = fmod::read_events(src->bank, &s->routing_);
        src->clips.resize(src->bank.samples.size());
        return src;
    };
    s->sources_.push_back(source(std::move(*bank)));
    Source& car = *s->sources_.back();

    // The events played: what drives each, where it sounds from and when (the SDK's emitter picture; docs/SOUND.md).
    struct Wanted {
        const char* name;
        Kind kind;
        Emitter emitter;
        When when;
    };
    static constexpr Wanted kEvents[] = {
        {"engine_int", Engine, AtEngine, Inside},      {"engine_ext", Engine, AtEngine, Outside},
        {"transmission", Transmission, AtEngine, Always}, {"wind", Wind, AtCenter, Always},
        {"turbo", Turbo, AtEngine, Always},            {"limiter", Limiter, AtEngine, Always},
        {"gear_int", Gear, AtEngine, Inside},          {"gear_ext", Gear, AtEngine, Outside},
        {"backfire_int", Backfire, AtExhaust, Inside}, {"backfire_ext", Backfire, AtExhaust, Outside},
        {"wheel", Wheel, AtWheel, Always},             {"skid_int", Skid, AtWheel, Inside},
        {"skid_ext", Skid, AtWheel, Outside},          {"bodywork", Bodywork, AtCenter, Always},
        {"horn", Horn, AtCenter, Always},
    };
    const std::string prefix = "event:/cars/" + base_name(folder) + "/";
    auto find = [](const Source& src, const std::vector<std::pair<fmod::Guid, std::string>>& paths, const std::string& path) {
        const std::string wanted = lower(path); // (a mod's may differ in case from its folder: Arf_CRV in arf_crv)
        const fmod::Event* event = nullptr;
        for (const auto& [guid, p] : paths)
            if (lower(p) == wanted)
                for (const fmod::Event& e : src.events)
                    if (e.id == guid) event = &e;
        return event;
    };
    // Another car's: what is heard of it from outside, beside one's own.
    const auto heard_of_others = [](Kind k, When w) {
        return w != Inside && (k == Engine || k == Turbo || k == Limiter || k == Gear || k == Backfire || k == Skid);
    };
    for (const Wanted& w : kEvents)
        if (!other || heard_of_others(w.kind, w.when))
            if (const fmod::Event* event = find(car, names, prefix + w.name)) s->add(car, *event, w.name, w.kind, w.emitter, w.when);
    if (other) {
        // Its events made for the player's own car (the turbo, the limiter, the shifts, the skids: none placed in
        // space) are heard from where it is, as its engine is; not everywhere at full volume.
        std::optional<fmod::Spatializer> engine;
        for (const Instance& in : s->instances_)
            if (in.kind == Engine && in.placed) engine = in.placed;
        if (!engine) engine = fmod::Spatializer{fmod::Spatializer::LinearSquared, 6, 350, 0.3f, 120};
        for (Instance& in : s->instances_)
            if (!in.placed) in.placed = engine;
        // Its events' recordings read now, the rest of the bank let go.
        for (const Instance& in : s->instances_)
            for (const fmod::Instrument& i : in.event->instruments)
                for (const int sample : i.samples) s->clip(car, sample);
        car.bank.bytes = {};
    }
    // The game's common bank: the surfaces under each wheel, the body's hits and scrapes on the track.
    const std::string common = game_sfx + "/common.bank";
    if (auto cb = other ? std::nullopt : fmod::read_bank(common, &error)) {
        const auto common_text = gt3r::read_host_file(game_sfx + "/GUIDs.txt");
        const auto common_names = common_text ? fmod::parse_guids(std::string(common_text->begin(), common_text->end()))
                                              : std::vector<std::pair<fmod::Guid, std::string>>{};
        s->sources_.push_back(source(std::move(*cb)));
        Source& c = *s->sources_.back();
        for (const auto& [guid, path] : common_names) {
            if (path.rfind("event:/surfaces/", 0) != 0) continue;
            if (const fmod::Event* event = find(c, common_names, path)) {
                s->add(c, *event, "surface", Surface, AtWheel, Always);
                for (size_t k = s->instances_.size() - 4; k < s->instances_.size(); ++k) s->instances_[k].surface = path.substr(16);
            }
        }
        if (const fmod::Event* hit = find(c, common_names, "event:/collisions/track/hit")) s->add(c, *hit, "hit", Hit, AtImpact, Always);
        if (const fmod::Event* scrape = find(c, common_names, "event:/collisions/track/scrape"))
            s->add(c, *scrape, "scrape", Scrape, AtBody, Always);
        if (const fmod::Event* hit = find(c, common_names, "event:/collisions/car/hit")) s->add(c, *hit, "car_hit", CarHit, AtImpact, Always);
        if (const fmod::Event* scrape = find(c, common_names, "event:/collisions/car/scrape"))
            s->add(c, *scrape, "car_scrape", CarScrape, AtCar, Always);
    }
    if (const auto files = sim::car_data_files(folder)) {
        if (const auto it = files->find("sounds.ini"); it != files->end()) {
            const ac::AcIni ini = ac::AcIni::parse(it->second);
            const auto place = ini.get("ENGINE", "POSITION");
            if (place && place->rfind("front", 0) == 0) s->engine_place_ = Front;
            if (place && place->rfind("rear", 0) == 0) s->engine_place_ = Rear;
            s->skid_entry = ini.number("SKIDS", "ENTRY_POINT", s->skid_entry);
            s->skid_volume = ini.number("SKIDS", "MIX_VOLUME", s->skid_volume);
            s->backfire_max_gas = ini.number("BACKFIRE", "MAXGAS", s->backfire_max_gas);
            s->backfire_min_rpm = ini.number("BACKFIRE", "MINRPM", s->backfire_min_rpm);
            s->backfire_max_rpm = ini.number("BACKFIRE", "MAXRPM", s->backfire_max_rpm);
            s->backfire_trigger_gas = ini.number("BACKFIRE", "TRIGGERGAS", s->backfire_trigger_gas);
        }
    }
    // Each event through the game's mixer groups (the car's bank routes its events into the common bank's).
    for (Instance& in : s->instances_) in.group_gain = fmod::db_to_gain(s->routing_.volume_db(in.event->input));
    if (const auto levels = gt3r::read_host_file(game_folder(game, folder) + "/cfg/audio.ini")) {
        const ac::AcIni ini = ac::AcIni::parse(std::string(levels->begin(), levels->end()));
        s->level_master = ini.number("LEVELS", "MASTER", 1), s->level_engine = ini.number("LEVELS", "ENGINE", 1);
        s->level_wind = ini.number("LEVELS", "WIND", 1), s->level_tyres = ini.number("LEVELS", "TYRES", 1);
        s->level_surfaces = ini.number("LEVELS", "SURFACES", 1);
    }
    size_t kept = 0;
    for (const auto& c : car.clips) kept += c ? c->pcm.size() * 2 : 0;
    if (other) std::printf("sound of other cars: %s, %.1f MB kept; playing", base_name(bank_path).c_str(), double(kept) / 1048576.0);
    else std::printf("sound: %s, %zu samples; playing", base_name(bank_path).c_str(), car.bank.samples.size());
    std::string last;
    for (const Instance& in : s->instances_)
        if (in.name != last) std::printf(" %s", in.name.c_str()), last = in.name;
    std::printf("\n");
    return s;
}

CarSound::~CarSound() { silence(); }

std::unique_ptr<CarSound> CarSound::copy() const {
    std::unique_ptr<CarSound> c(new CarSound(*this));
    for (Instance& in : c->instances_) {
        in.playing = in.fresh = false, in.time = 0, in.started = 0, in.quiet = 0;
        std::fill(in.voice.begin(), in.voice.end(), 0), std::fill(in.was_in.begin(), in.was_in.end(), 0);
    }
    c->trace = nullptr, c->trace_time_ = 0, c->last_gear_ = 0, c->gear_seen_ = false, c->backfire_armed_ = false;
    c->ear_seen_ = false;
    c->random_.seed(unsigned(12345 + 7919 * ++copies_)); // (each its own random pitches)
    return c;
}

bool CarSound::set_level(const std::string& name, float value) {
    float* level = name == "master"     ? &level_master
                   : name == "engine"   ? &level_engine
                   : name == "wind"     ? &level_wind
                   : name == "tyres"    ? &level_tyres
                   : name == "surfaces" ? &level_surfaces
                   : name == "other"    ? &level_other
                                        : nullptr;
    if (level) *level = value;
    return level != nullptr;
}

void CarSound::add(Source& source, const fmod::Event& event, const char* name, Kind kind, Emitter emitter, When when) {
    for (int wheel = 0; wheel < (emitter == AtWheel ? 4 : 1); ++wheel) {
        Instance in;
        in.name = name, in.source = &source, in.event = &event, in.kind = kind, in.emitter = emitter, in.when = when;
        in.wheel = emitter == AtWheel ? wheel : -1, in.placed = event.spatializer;
        in.voice.assign(event.placements.size(), 0);
        in.was_in.assign(event.placements.size(), 0);
        in.rate_of.assign(event.placements.size(), 1.0f);
        instances_.push_back(std::move(in));
    }
}

std::string CarSound::report() const {
    std::vector<std::pair<std::string, int>> n;
    for (const Instance& in : instances_) {
        if (!n.empty() && n.back().first == in.name) n.back().second += in.started;
        else n.push_back({in.name, in.started});
    }
    std::string out;
    for (const auto& [name, count] : n) out += (out.empty() ? "" : ", ") + name + " " + std::to_string(count);
    return out;
}

std::shared_ptr<const Clip> CarSound::clip(Source& src, int sample) {
    std::vector<std::shared_ptr<const Clip>>& clips_ = src.clips;
    if (sample < 0 || size_t(sample) >= clips_.size()) return nullptr;
    if (!clips_[size_t(sample)] && src.bank.bytes.empty()) return nullptr; // (another car's: only its events' kept)
    if (!clips_[size_t(sample)]) {
        const fmod::Sample& s = src.bank.samples[size_t(sample)];
        auto c = std::make_shared<Clip>();
        c->pcm = src.bank.pcm(s);
        c->channels = std::max(s.channels, 1), c->rate = s.rate ? s.rate : 44100;
        c->frames = gt3r::u32(c->pcm.size() / size_t(c->channels));
        if (s.loop && (*s.loop)[1] < c->frames && (*s.loop)[0] < (*s.loop)[1])
            c->loop_start = (*s.loop)[0], c->loop_end = (*s.loop)[1] + 1;
        clips_[size_t(sample)] = std::move(c);
    }
    return clips_[size_t(sample)];
}

// Its voices let go: a recording that plays once rings to its end; a looping one, which has none, is stopped (let go
// as it was, it would play for the rest of the drive: many cars' backfires are a looping pop on a timeline of 2 s).
void CarSound::let_go(Instance& in) {
    for (size_t p = 0; p < in.voice.size(); ++p) {
        const fmod::Instrument& inst = in.event->instruments[size_t(in.event->placements[p].instrument)];
        if (in.voice[p] && inst.loops) mixer_.stop(in.voice[p], inst.release);
        in.voice[p] = 0;
    }
}

// From its timeline's start; the recordings of an earlier start that play once ring on.
void CarSound::start(Instance& in) {
    let_go(in);
    std::fill(in.was_in.begin(), in.was_in.end(), 0);
    in.time = 0, in.playing = true, in.fresh = true;
}

void CarSound::stop(Instance& in) {
    for (size_t p = 0; p < in.voice.size(); ++p) {
        if (!in.voice[p]) continue;
        mixer_.stop(in.voice[p], in.event->instruments[size_t(in.event->placements[p].instrument)].release);
        in.voice[p] = 0;
    }
    std::fill(in.was_in.begin(), in.was_in.end(), 0);
    in.playing = false;
}

void CarSound::silence() {
    for (Instance& in : instances_) stop(in);
    ear_seen_ = false, ear_velocity_ = {}; // (where the listener was is old news when it is heard again)
}

void CarSound::play(Instance& in, const std::vector<float>& values, float gain, float left, float right, float doppler,
                    double dt) {
    const fmod::Event& e = *in.event;
    if (!in.playing) start(in);
    else if (!in.fresh) in.time += float(dt);
    // An event started by something happening (a shift, a backfire, a hit) plays what is in range when it starts;
    // one that runs along (the engine, the turbo) plays a recording that plays once only when its parameter moves
    // into its range (the turbo's blow-off as the boost falls).
    const bool triggered = in.kind == Gear || in.kind == Backfire || in.kind == Hit || in.kind == CarHit;
    const bool first = in.fresh;
    in.fresh = false;
    // The loop region: back to its start, and what starts in it plays again. Not an event started by something
    // happening: it plays through once (held in its region it would never be done).
    if (e.loop && !triggered && in.time >= (*e.loop)[1]) {
        const float a = (*e.loop)[0], b = (*e.loop)[1];
        in.time = a + std::fmod(in.time - a, b - a);
        for (size_t p = 0; p < e.placements.size(); ++p)
            if (e.placements[p].parameter == fmod::kTimeline && e.placements[p].start >= a && !e.instruments[size_t(e.placements[p].instrument)].loops)
                in.was_in[p] = 0, in.voice[p] = 0; // the last play rings to its end
    }
    std::vector<char> now(e.placements.size(), 0);
    for (const fmod::Voice& v : fmod::evaluate(e, values, in.time)) {
        const size_t p = size_t(v.placement);
        const fmod::Instrument& inst = e.instruments[size_t(v.instrument)];
        now[p] = 1;
        int& id = in.voice[p];
        if (id && !mixer_.playing(id)) id = 0;
        // The buses' filters: a low-pass as is (its resonance over the square root of 2: 1 is no peak); a three-band
        // EQ as its middle band's gain, a low shelf by the low band's gain over it, a high shelf by the high band's.
        std::vector<Filter> filters;
        float eq = 1;
        for (const fmod::Voice::Filter& f : v.filters) {
            if (f.kind == fmod::Effect::LowPass) {
                if (f.values[0] < 20000) filters.push_back({Filter::LowPass, f.values[0], std::max(f.values[1], 0.5f) * 0.7071f, 0});
                continue;
            }
            const float low = f.values[0], mid = f.values[1], high = f.values[2];
            eq *= fmod::db_to_gain(mid);
            if (std::fabs(low - mid) > 0.1f) filters.push_back({Filter::LowShelf, f.values[3], 0.7071f, low - mid});
            if (std::fabs(high - mid) > 0.1f) filters.push_back({Filter::HighShelf, f.values[4], 0.7071f, high - mid});
        }
        const float g = gain * v.gain * eq, rate = v.rate * doppler;
        if (id) {
            mixer_.set(id, g * left, g * right, rate * in.rate_of[p]);
            mixer_.filter(id, filters);
            continue;
        }
        // A looping instrument plays while its parameter (or the clock) is in its range; one that plays once, on
        // entering it.
        if (!inst.loops && (in.was_in[p] || (first && !triggered && e.placements[p].parameter != fmod::kTimeline))) continue;
        if (inst.samples.empty() || std::uniform_real_distribution<float>(0, 100)(random_) >= inst.probability) continue;
        const int sample = inst.samples[std::uniform_int_distribution<size_t>(0, inst.samples.size() - 1)(random_)];
        const auto c = clip(*in.source, sample);
        if (!c || c->frames == 0) continue;
        in.rate_of[p] = inst.random_pitch > 0
                            ? std::pow(2.0f, std::uniform_real_distribution<float>(-inst.random_pitch, inst.random_pitch)(random_) / 12)
                            : 1.0f;
        // A wheel's looping recording starts a quarter of it further on than the wheel before's, so that the four
        // wheels sound as four, not one four times as loud (open-ac's own: docs/SOUND.md).
        double offset = double(inst.start_offset) / 100;
        if (inst.loops && in.wheel > 0) offset = std::fmod(offset + 0.25 * in.wheel, 1.0);
        id = mixer_.play(c, inst.loops, offset * c->frames, g * left, g * right, rate * in.rate_of[p], inst.attack);
        if (!filters.empty()) mixer_.filter(id, filters);
        ++in.started;
    }
    for (size_t p = 0; p < now.size(); ++p) {
        if (now[p] || !in.voice[p]) continue;
        const fmod::Instrument& inst = e.instruments[size_t(e.placements[p].instrument)];
        if (inst.loops) mixer_.stop(in.voice[p], inst.release);
        in.voice[p] = 0;
    }
    in.was_in = std::move(now);
}

void CarSound::update(const CarSoundState& st, const Listener& ear, double dt) {
    dt = std::max(dt, 0.0);
    trace_time_ += dt;
    auto traced = [&](const Instance& in, float g, float doppler) {
        if (!trace) return;
        std::fprintf(trace, "%.4f,%s%s%s%s,%.5f,%d,%.5f\n", trace_time_, in.name.c_str(), in.surface.empty() ? "" : "/",
                     in.surface.c_str(), in.wheel >= 0 ? std::to_string(in.wheel).c_str() : "", double(g), in.started,
                     double(doppler));
    };
    // The listener's own speed, for the Doppler shift (eased: a camera's or a head's steps are uneven). A step faster
    // than any car (the drive reset, the view recentered or moved) is a jump, not a speed.
    constexpr float kFastest = 120; // m/s
    if (ear_seen_ && dt > 1e-4) {
        const gr::Vec3 v = (ear.position - last_ear_) * float(1 / dt);
        if (gr::length(v) < kFastest) ear_velocity_ = ear_velocity_ + (v - ear_velocity_) * 0.3f;
    }
    last_ear_ = ear.position, ear_seen_ = true;
    const gr::Vec3 ahead = gr::normalize(st.front_axle - st.rear_axle);
    const gr::Vec3 engine = engine_place_ == Front ? st.front_axle : engine_place_ == Rear ? st.rear_axle + ahead * 0.5f : st.center;
    const gr::Vec3 exhaust = st.rear_axle - ahead * 0.5f;

    // Triggers. A gear change: the shift (up when to a higher gear). The limiter: while the engine is at it, and its
    // `decay` (s since) after. A backfire: the throttle let go to MAXGAS or less after reaching TRIGGERGAS, between
    // MINRPM and MAXRPM.
    bool shifted = false;
    if (gear_seen_ && st.gear != last_gear_) shifted = true, gear_state_ = st.gear > last_gear_ ? 1.0f : 0.0f;
    last_gear_ = st.gear, gear_seen_ = true;
    if (st.limiter_rpm > 0 && st.rpm >= st.limiter_rpm - 30) limiter_decay_ = 0;
    else limiter_decay_ = std::min(limiter_decay_ + float(dt), 10.0f);
    if (st.body_touching) scrape_decay_ = 0;
    else scrape_decay_ = std::min(scrape_decay_ + float(dt), 10.0f);
    if (st.car_touching) car_scrape_decay_ = 0;
    else car_scrape_decay_ = std::min(car_scrape_decay_ + float(dt), 10.0f);
    bool backfire = false;
    if (st.throttle >= backfire_trigger_gas) backfire_armed_ = true;
    if (backfire_armed_ && st.throttle <= backfire_max_gas) {
        backfire_armed_ = false;
        backfire = st.rpm >= backfire_min_rpm && st.rpm <= backfire_max_rpm;
    }

    for (Instance& in : instances_) {
        const fmod::Event& e = *in.event;
        const bool heard = !((in.when == Inside && !st.inside) || (in.when == Outside && st.inside));
        const WheelSoundState* wheel = in.wheel >= 0 ? &st.wheels[size_t(in.wheel)] : nullptr;
        bool active = heard;
        float gain = volume * level_master * in.group_gain *
                     (in.kind == Wind                      ? level_wind
                      : in.kind == Wheel || in.kind == Skid ? level_tyres
                      : in.kind == Surface                  ? level_surfaces
                      : in.kind == Engine || in.kind == Transmission || in.kind == Turbo || in.kind == Limiter ||
                              in.kind == Gear || in.kind == Backfire
                          ? level_engine
                          : level_other);
        switch (in.kind) {
        case Limiter: active = heard && limiter_decay_ < 1; break;
        case Horn: active = st.horn; break;
        case Surface: active = wheel && wheel->contact && wheel->surface == in.surface; break;
        case Scrape: active = scrape_decay_ < 1; break;
        case CarScrape: active = car_scrape_decay_ < 1; break;
        case Gear:
        case Backfire:
        case Hit:
        case CarHit:
            if (heard && (in.kind == Gear       ? shifted
                          : in.kind == Backfire ? backfire
                                                : st.impact_kmh > 0 && st.impact_by_car == (in.kind == CarHit)))
                start(in);
            // Done once its timeline has run (what plays once rings on).
            if (in.playing && in.time > std::max(e.timeline_end, 0.05f)) {
                let_go(in);
                in.playing = false;
            }
            active = in.playing;
            break;
        case Skid: {
            // open-ac's own: past the tire's grip (its slip angle of peak grip, a slip ratio of 0.1), on a loaded tire
            // (full from ENTRY_POINT of its share of the weight), at MIX_VOLUME.
            const double slide = wheel && wheel->contact
                                     ? std::hypot(wheel->slip_ratio / 0.1, wheel->slip_angle / std::max(wheel->peak_angle, 1.0))
                                     : 0;
            const double amount = std::clamp((slide - 0.8) / 0.8, 0.0, 1.0);
            const double loaded = wheel ? std::clamp(wheel->load_share / std::max(double(skid_entry), 0.05), 0.0, 1.0) : 0;
            gain *= float(skid_volume * amount * loaded);
            in.quiet = gain > 1e-3f ? 0 : in.quiet + float(dt);
            active = heard && (gain > 1e-3f || (in.playing && in.quiet < 0.5f));
            break;
        }
        default: break;
        }
        if (!active) {
            if (in.playing && in.kind != Gear && in.kind != Backfire && in.kind != Hit && in.kind != CarHit) stop(in);
            if (heard) traced(in, 0, 1);
            continue;
        }

        const gr::Vec3 at = in.emitter == AtEngine    ? engine
                            : in.emitter == AtExhaust ? exhaust
                            : in.emitter == AtBody    ? st.body_point
                            : in.emitter == AtImpact  ? st.impact_point
                            : in.emitter == AtCar     ? st.car_point
                            : wheel                   ? wheel->hub
                                                      : st.center;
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
            else if (p.name == "brake") v = float(st.brake);
            else if (p.name == "speed") v = float(in.kind == Scrape ? st.body_slide_kmh : in.kind == CarScrape ? st.car_slide_kmh : st.speed_kmh);
            else if (p.name == "drivetrain_speed") v = float(st.drivetrain_kmh);
            else if (p.name == "boost") v = float(st.boost);
            else if (p.name == "air_pressure") v = float(st.air_pressure);
            else if (p.name == "state") v = gear_state_;
            else if (p.name == "decay")
                v = in.kind == Limiter ? limiter_decay_ : in.kind == Scrape ? scrape_decay_ : in.kind == CarScrape ? car_scrape_decay_ : p.initial;
            else if (p.name == "susp_travel_speed") v = float(st.suspension_speed);
            else if (p.name == "impact_speed") v = float(st.impact_kmh);
            else if (p.name == "impact_angle") v = float(st.impact_angle);
            else if (p.name == "inflation") v = 1; // whole tires (0 is flat: the flapping and the burst)
            else if (p.name == "Distance") v = distance;
            else if (p.name == "Event Cone Angle")
                v = distance > 1e-3f ? std::acos(std::clamp(-gr::dot(dir, st.forward), -1.0f, 1.0f)) * 180 / kPi : 0;
            if (const auto h = held.find(p.name); h != held.end()) v = h->second;
            values[k] = std::clamp(v, std::min(p.min, p.max), std::max(p.min, p.max));
        }
        // Placed in space: the panner's distance rolloff; across the ears by the side it is on, less so the wider
        // it sounds (its least extent, or its size seen from here).
        float left = 1, right = 1;
        if (in.placed) {
            const fmod::Spatializer& sp = *in.placed;
            gain *= sp.gain(distance);
            const float seen = distance > 1e-3f ? 2 * std::atan2(sp.sound_size / 2, distance) * 180 / kPi : 360;
            const float extent = std::clamp(std::max(sp.min_extent, seen), 0.0f, 360.0f);
            const float pan = gr::dot(dir, ear.right) * (1 - extent / 360);
            const float a = (pan + 1) * kPi / 4;
            left = std::cos(a) * 1.41421356f, right = std::sin(a) * 1.41421356f;
        }
        // The Doppler shift: the emitter (moving with the car) and the listener along the line between them.
        float doppler = 1;
        if (e.doppler > 0 && distance > 1e-3f) {
            const float source = gr::dot(st.velocity, -dir) * e.doppler;    // toward the listener
            const float listener = gr::dot(ear_velocity_, dir) * e.doppler; // toward the emitter
            doppler = std::clamp((kSoundSpeed + listener) / std::max(kSoundSpeed - source, 1.0f), 0.5f, 2.0f);
        }
        traced(in, gain, doppler);
        play(in, values, gain, left, right, doppler, dt);
    }
}

} // namespace openac::sound
