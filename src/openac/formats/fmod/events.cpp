#include "openac/formats/fmod/events.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace openac::fmod {

using gt3r::ByteSpan;
using gt3r::rd16;
using gt3r::rd32;
using gt3r::u32;

namespace {

float f32(ByteSpan d, size_t o) {
    const u32 v = rd32(d, o);
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}

// An array: a u16 of 2n + 1, then (n > 0) a u16 of each element's size and the elements.
struct Array {
    size_t count = 0, size = 0, at = 0, end = 0;
};
Array array_at(ByteSpan d, size_t o) {
    Array a;
    const unsigned h = rd16(d, o);
    a.count = h >> 1;
    if (a.count == 0) {
        a.at = a.end = o + 2;
        return a;
    }
    a.size = rd16(d, o + 2);
    a.at = o + 4, a.end = a.at + a.count * a.size;
    if (a.end > d.size()) throw gt3r::FormatError("an array runs past the bank's end");
    return a;
}

// The chunks of each object list: a LIST of `type` holding the object's chunks.
void objects(const Chunk& c, std::string_view type, std::vector<const Chunk*>& out) {
    if (c.type == type) out.push_back(&c);
    for (const Chunk& k : c.children) objects(k, type, out);
}

struct Controller {
    Guid curve, target, parameter;
    int property = 0;
};

struct Index {
    std::unordered_map<Guid, ValueMap, GuidHash> maps;
    std::unordered_map<Guid, Curve, GuidHash> curves;
    std::unordered_map<Guid, Guid, GuidHash> map_of_curve;
    std::vector<Controller> controllers;
    std::unordered_map<Guid, Parameter, GuidHash> parameters;
    struct BusRecord {
        Guid parent;
        bool has_parent = false;
        float volume_db = 0;
        std::vector<Guid> effects;
    };
    std::unordered_map<Guid, BusRecord, GuidHash> buses;
    std::unordered_map<Guid, Guid, GuidHash> group_of_input; // IBSB: an input bus, +18 the group it feeds
    struct InstRecord {
        Instrument inst;
        Guid bus, autopitch;
        bool has_autopitch = false;
        std::vector<Guid> children; // a multi instrument's
    };
    std::unordered_map<Guid, InstRecord, GuidHash> instruments;
    struct Sheet {
        Guid parameter, event;
        std::vector<std::pair<Guid, std::array<float, 2>>> placements;
    };
    std::vector<Sheet> sheets;
    struct EventRecord {
        Guid id, master, timeline, input;
        std::vector<Guid> parameters;
        float doppler = 0;
    };
    std::vector<EventRecord> events;
    std::unordered_map<Guid, Spatializer, GuidHash> spatializers;
    std::unordered_map<Guid, Effect, GuidHash> filters; // low-passes and three-band EQs
    std::unordered_map<Guid, std::vector<float>, GuidHash> curve_frames; // each curve's positions read as timeline frames (s)
    struct Timeline {
        Guid event;
        std::vector<std::pair<Guid, std::array<float, 2>>> placements; // seconds
        std::vector<std::pair<Guid, float>> regions;                   // a loop region and its start (s)
    };
    std::vector<Timeline> timelines;
    std::unordered_map<Guid, float, GuidHash> region_end; // s
    struct Envelope {
        float attack = 0, release = 0, random_pitch = 0;
    };
    std::unordered_map<Guid, Envelope, GuidHash> modulated; // by the instrument they shape
};

// The timeline's positions: frames at 48 kHz.
constexpr float kTimelineRate = 48000;

// An instrument's INST chunk (123 bytes, the same in wave and multi instruments).
void read_inst(ByteSpan d, const Chunk& c, Index::InstRecord& r) {
    if (c.size < 123) return;
    const size_t o = c.offset;
    Instrument& i = r.inst;
    i.volume_db = f32(d, o + 16);
    i.pitch = f32(d, o + 20);
    i.loops = rd32(d, o + 24) != 0;
    i.probability = f32(d, o + 33);
    const Guid ap = Guid::at(d, o + 53);
    r.has_autopitch = ap != Guid{};
    r.autopitch = ap;
    i.autopitch_root = f32(d, o + 69);
    i.autopitch_min = f32(d, o + 73);
    r.bus = Guid::at(d, o + 83);
    i.start_offset = f32(d, o + 115);
}

// The PRPS of an object: each PROP's property, its map and its curves.
void read_props(ByteSpan d, const Chunk& list, Index& ix) {
    for (const Chunk& p : list.children) {
        if (p.type != "PRPS") continue;
        for (const Chunk& prop : p.children) {
            if (prop.id != "PROP" || prop.size < 26) continue;
            const Guid map = Guid::at(d, prop.offset + 8);
            const Array a = array_at(d, prop.offset + 24);
            if (a.size != 16) continue;
            for (size_t k = 0; k < a.count; ++k) ix.map_of_curve[Guid::at(d, a.at + 16 * k)] = map;
        }
    }
}

Index index_bank(const Bank& bank) {
    const ByteSpan d(bank.bytes);
    Index ix;
    std::vector<const Chunk*> v;
    auto each = [&](std::string_view list, std::string_view chunk_id, auto&& fn) {
        v.clear();
        objects(bank.root, list, v);
        for (const Chunk* l : v)
            for (const Chunk& c : l->children)
                if (c.id == chunk_id) fn(*l, c);
    };
    // MPGS holds MAP chunks directly; CRVS CURV; CTRS CTRL.
    each("MPGS", "MAP ", [&](const Chunk&, const Chunk& c) {
        const Array a = array_at(d, c.offset + 16);
        ValueMap m;
        if (a.size == 8)
            for (size_t k = 0; k < a.count; ++k) m.pairs.emplace_back(f32(d, a.at + 8 * k), f32(d, a.at + 8 * k + 4));
        ix.maps[Guid::at(d, c.offset)] = std::move(m);
    });
    each("CRVS", "CURV", [&](const Chunk&, const Chunk& c) {
        const Array a = array_at(d, c.offset + 32);
        Curve cv;
        if (a.size == 16)
            for (size_t k = 0; k < a.count; ++k)
                cv.points.push_back({f32(d, a.at + 16 * k), f32(d, a.at + 16 * k + 4), f32(d, a.at + 16 * k + 8)});
        // On a timeline the positions are u32 frames at 48 kHz, not floats.
        std::vector<float>& frames = ix.curve_frames[Guid::at(d, c.offset)];
        if (a.size == 16)
            for (size_t k = 0; k < a.count; ++k) frames.push_back(float(rd32(d, a.at + 16 * k)) / kTimelineRate);
        ix.curves[Guid::at(d, c.offset)] = std::move(cv);
    });
    each("CTRS", "CTRL", [&](const Chunk&, const Chunk& c) {
        if (c.size >= 68)
            ix.controllers.push_back({Guid::at(d, c.offset + 48), Guid::at(d, c.offset + 16), Guid::at(d, c.offset + 32), int(rd32(d, c.offset + 64))});
    });
    each("PARM", "PRMB", [&](const Chunk&, const Chunk& c) {
        Parameter p;
        p.id = Guid::at(d, c.offset);
        // +17 its kind (0 the game's own, 1 distance, 2 the cone angle); +21 its name's length, the name (no end
        // zero), then its least, greatest and starting value.
        const size_t n = rd16(d, c.offset + 21);
        if (23 + n + 12 > c.size) return;
        p.name.assign(reinterpret_cast<const char*>(d.data() + c.offset + 23), n);
        p.min = f32(d, c.offset + 23 + n), p.max = f32(d, c.offset + 27 + n), p.initial = f32(d, c.offset + 31 + n);
        p.builtin = d[c.offset + 17] != 0;
        ix.parameters[p.id] = p;
    });
    // Buses: a group's parent at +18 of its GBSB; a master has none. Their volume after the BUS chunk's two arrays.
    auto bus_volume = [&](const Chunk& l, Index::BusRecord& r) {
        const Chunk* b = l.child("BUS ");
        if (!b || b->size < 9) return;
        const Array effects = array_at(d, b->offset + 5);
        if (effects.size == 16)
            for (size_t k = 0; k < effects.count; ++k) r.effects.push_back(Guid::at(d, effects.at + 16 * k));
        const size_t o = array_at(d, effects.end).end;
        if (o + 6 <= b->offset + b->size) r.volume_db = f32(d, o + 2);
    };
    // Effects: BEFB its GUID and at +20 its kind (27 the 3D panner, 3 a low-pass); PMEF its values (the panner's: 168
    // bytes, the rolloff at +94, the distances at +102 and +110, the sound's size at +126, its least extent at +134).
    // A low-pass (kind 3) and a three-band EQ (28): PMEF u32 how many values, then each a u32 (0 a float, 1 an
    // integer) and the value: the low-pass's cutoff and resonance; the EQ's low, middle and high gains, its low and high
    // crossovers, its slope.
    each("BEFF", "BEFB", [&](const Chunk& l, const Chunk& c) {
        const Chunk* pm = l.child("PMEF");
        if (c.size < 24 || !pm) return;
        const u32 kind = rd32(d, c.offset + 20);
        if (kind == 3 || kind == 28) {
            Effect fx;
            fx.kind = kind == 3 ? Effect::LowPass : Effect::ThreeEq;
            const size_t n = std::min<size_t>(pm->size >= 4 ? rd32(d, pm->offset) : 0, 6);
            for (size_t k = 0; k < n && pm->offset + 12 + 8 * k <= pm->offset + pm->size; ++k) {
                const size_t at = pm->offset + 4 + 8 * k;
                fx.values[k] = rd32(d, at) == 1 ? float(rd32(d, at + 4)) : f32(d, at + 4);
            }
            if ((fx.kind == Effect::LowPass && n >= 1) || (fx.kind == Effect::ThreeEq && n >= 5)) ix.filters[Guid::at(d, c.offset)] = fx;
            read_props(d, l, ix);
            return;
        }
        if (kind != 27 || pm->size < 138) return;
        const size_t o = pm->offset;
        Spatializer s;
        s.rolloff = int(rd32(d, o + 94));
        s.min_distance = f32(d, o + 102), s.max_distance = f32(d, o + 110);
        s.sound_size = f32(d, o + 126), s.min_extent = f32(d, o + 134);
        ix.spatializers[Guid::at(d, c.offset)] = s;
    });
    each("GBUS", "GBSB", [&](const Chunk& l, const Chunk& c) {
        Index::BusRecord r;
        r.parent = Guid::at(d, c.offset + 18), r.has_parent = true;
        bus_volume(l, r);
        ix.buses[Guid::at(d, c.offset)] = r;
        read_props(d, l, ix);
    });
    each("IBUS", "IBSB", [&](const Chunk&, const Chunk& c) {
        if (c.size >= 34) ix.group_of_input[Guid::at(d, c.offset)] = Guid::at(d, c.offset + 18);
    });
    each("MBUS", "MBSB", [&](const Chunk& l, const Chunk& c) {
        Index::BusRecord r;
        bus_volume(l, r);
        ix.buses[Guid::at(d, c.offset)] = r;
        read_props(d, l, ix);
    });
    // Instruments: a wave instrument's WAIB (its GUID, its audio file's), a multi's MUIB and PLST (its instruments).
    each("WAIT", "WAIB", [&](const Chunk& l, const Chunk& c) {
        Index::InstRecord r;
        r.inst.id = Guid::at(d, c.offset);
        const Guid file = Guid::at(d, c.offset + 16);
        for (size_t k = 0; k < bank.audio_files.size(); ++k)
            if (bank.audio_files[k].first == file && bank.audio_files[k].second < bank.samples.size())
                r.inst.samples.push_back(int(bank.audio_files[k].second));
        if (const Chunk* inst = l.child("INST")) read_inst(d, *inst, r);
        read_props(d, l, ix);
        ix.instruments[r.inst.id] = std::move(r);
    });
    each("MUIT", "MUIB", [&](const Chunk& l, const Chunk& c) {
        Index::InstRecord r;
        r.inst.id = Guid::at(d, c.offset);
        if (const Chunk* pl = l.child("PLST"); pl && pl->size >= 12) {
            const Array a = array_at(d, pl->offset + 8);
            if (a.size >= 16)
                for (size_t k = 0; k < a.count; ++k) r.children.push_back(Guid::at(d, a.at + a.size * k));
        }
        if (const Chunk* inst = l.child("INST")) read_inst(d, *inst, r);
        read_props(d, l, ix);
        ix.instruments[r.inst.id] = std::move(r);
    });
    // Parameter sheets: the sheet's parameter and event, then its placements (GUID, start, length).
    each("PMLO", "PMLB", [&](const Chunk&, const Chunk& c) {
        if (c.size < 50) return;
        Index::Sheet s;
        s.parameter = Guid::at(d, c.offset + 16), s.event = Guid::at(d, c.offset + 32);
        const Array a = array_at(d, c.offset + 48);
        if (a.size == 24)
            for (size_t k = 0; k < a.count; ++k)
                s.placements.push_back({Guid::at(d, a.at + 24 * k), {f32(d, a.at + 24 * k + 16), f32(d, a.at + 24 * k + 20)}});
        ix.sheets.push_back(std::move(s));
    });
    // Timelines: TLNB its GUID, its event's, then five arrays: instruments that loop and instruments that play once
    // (24 bytes each: GUID, u32 start, u32 length), one not read, loop regions (22 bytes: GUID, u32 start), one not
    // read. A loop region's end is its transition's (TRNB +32, from the region at +0).
    each("TMLN", "TLNB", [&](const Chunk& l, const Chunk& c) {
        Index::Timeline t;
        t.event = Guid::at(d, c.offset + 16);
        size_t o = c.offset + 32;
        const size_t end = c.offset + c.size;
        for (int k = 0; k < 5 && o + 2 <= end; ++k) {
            const Array a = array_at(d, o);
            if (a.end > end) break;
            for (size_t i = 0; i < a.count; ++i) {
                const size_t e = a.at + a.size * i;
                if ((k == 0 || k == 1) && a.size >= 24)
                    t.placements.push_back({Guid::at(d, e), {float(rd32(d, e + 16)) / kTimelineRate, float(rd32(d, e + 20)) / kTimelineRate}});
                if (k == 3 && a.size >= 20) t.regions.push_back({Guid::at(d, e), float(rd32(d, e + 16)) / kTimelineRate});
            }
            o = a.end;
        }
        ix.timelines.push_back(std::move(t));
        if (const Chunk* trns = l.child("TRNS"))
            for (const Chunk& tran : trns->children)
                if (const Chunk* b = tran.child("TRNB"); b && b->size >= 36)
                    ix.region_end[Guid::at(d, b->offset)] = float(rd32(d, b->offset + 32)) / kTimelineRate;
    });
    // Modulators: MODU its GUID, +16 what it shapes, +32 the property (0 volume, 1 pitch), +36 its kind (0 an envelope:
    // +54 its attack, +66 its release, in seconds; 1 random: +46 how far, semitones).
    each("MODS", "MODU", [&](const Chunk&, const Chunk& c) {
        if (c.size < 50) return;
        const Guid target = Guid::at(d, c.offset + 16);
        const u32 property = rd32(d, c.offset + 32), kind = rd32(d, c.offset + 36);
        Index::Envelope& e = ix.modulated[target];
        if (kind == 0 && property == 0 && c.size >= 70) e.attack = f32(d, c.offset + 54), e.release = f32(d, c.offset + 66);
        if (kind == 1 && property == 1) e.random_pitch = std::fabs(f32(d, c.offset + 46));
    });
    each("EVNT", "EVTB", [&](const Chunk&, const Chunk& c) {
        if (c.size < 95) return;
        Index::EventRecord e;
        e.id = Guid::at(d, c.offset), e.master = Guid::at(d, c.offset + 64), e.timeline = Guid::at(d, c.offset + 32);
        e.input = Guid::at(d, c.offset + 48);
        const Array a = array_at(d, c.offset + 93);
        if (a.size == 16)
            for (size_t k = 0; k < a.count; ++k) e.parameters.push_back(Guid::at(d, a.at + 16 * k));
        // After the parameters: u32 0, then f32 its Doppler scale in % (0: none).
        if (a.end + 8 <= c.offset + c.size) e.doppler = f32(d, a.end + 4) / 100;
        ix.events.push_back(std::move(e));
    });
    return ix;
}

// An object's automations in the event; a controller on the event's timeline (its GUID for the parameter) follows its
// clock.
std::vector<Automation> automations_of(const Index& ix, const Guid& target, const Event& e, const Guid& timeline) {
    std::vector<Automation> out;
    for (const Controller& c : ix.controllers) {
        if (c.target != target) continue;
        Automation a;
        a.property = c.property;
        for (size_t k = 0; k < e.parameters.size(); ++k)
            if (e.parameters[k].id == c.parameter) a.parameter = int(k);
        if (const auto cv = ix.curves.find(c.curve); cv != ix.curves.end()) a.curve = cv->second;
        if (c.parameter == timeline && timeline != Guid{}) {
            a.parameter = kTimeline;
            if (const auto f = ix.curve_frames.find(c.curve); f != ix.curve_frames.end() && f->second.size() == a.curve.points.size())
                for (size_t k = 0; k < f->second.size(); ++k) a.curve.points[k].position = f->second[k];
        }
        if (const auto m = ix.map_of_curve.find(c.curve); m != ix.map_of_curve.end())
            if (const auto vm = ix.maps.find(m->second); vm != ix.maps.end()) a.map = vm->second;
        out.push_back(std::move(a));
    }
    return out;
}

} // namespace

float Curve::at(float x) const {
    if (points.empty()) return 0;
    if (x <= points.front().position) return points.front().value;
    for (size_t i = 0; i + 1 < points.size(); ++i) {
        const Point &a = points[i], &b = points[i + 1];
        if (x > b.position) continue;
        const float span = b.position - a.position;
        float t = span > 0 ? (x - a.position) / span : 1.0f;
        // The shape: t to the power 2^s (0 straight), as measured against the game: docs/formats/fmod_bank.md.
        const float s = std::clamp(a.shape, -1.0f, 1.0f);
        t = std::pow(std::clamp(t, 0.0f, 1.0f), std::exp2(s));
        return a.value + (b.value - a.value) * t;
    }
    return points.back().value;
}

float ValueMap::at(float v) const {
    if (pairs.empty()) return v;
    if (v <= pairs.front().first) return pairs.front().second;
    for (size_t i = 0; i + 1 < pairs.size(); ++i) {
        const auto &a = pairs[i], &b = pairs[i + 1];
        if (v > b.first) continue;
        const float span = b.first - a.first;
        return span > 0 ? a.second + (b.second - a.second) * (v - a.first) / span : b.second;
    }
    return pairs.back().second;
}

// The rolloffs as FMOD documents them for its 3D panner. Inverse: min / distance, not reaching 0. Inverse tapered: the
// inverse until it meets the linear-squared, then the linear-squared.
float Spatializer::gain(float distance) const {
    const float lo = std::max(min_distance, 0.001f), hi = std::max(max_distance, lo + 0.001f);
    if (distance <= lo) return 1;
    const float linear = std::max(0.0f, (hi - distance) / (hi - lo));
    const float inverse = lo / distance;
    switch (rolloff) {
    case Linear: return linear;
    case Inverse: return inverse;
    case InverseTapered: return std::min(inverse, linear * linear);
    default: return linear * linear;
    }
}

float db_to_gain(float db) { return db <= -80 ? 0.0f : std::pow(10.0f, db / 20); }

int Event::parameter(std::string_view name) const {
    for (size_t k = 0; k < parameters.size(); ++k)
        if (parameters[k].name == name) return int(k);
    return -1;
}

void Routing::add(const Routing& other) {
    for (const auto& [k, v] : other.group_of_input) group_of_input.emplace(k, v);
    for (const auto& [k, v] : other.groups) groups.emplace(k, v);
}

float Routing::volume_db(const Guid& input) const {
    const auto in = group_of_input.find(input);
    if (in == group_of_input.end()) return 0;
    float db = 0;
    Guid at = in->second;
    for (int depth = 0; depth < 16; ++depth) { // up to the master (no parent); a loop stops
        const auto g = groups.find(at);
        if (g == groups.end()) break;
        db += g->second.volume_db;
        if (!g->second.has_parent) break;
        at = g->second.parent;
    }
    return db;
}

std::vector<Event> read_events(const Bank& bank, Routing* routing) {
    std::vector<Event> out;
    Index ix;
    try {
        ix = index_bank(bank);
        if (routing) {
            for (const auto& [k, v] : ix.group_of_input) routing->group_of_input.emplace(k, v);
            for (const auto& [id, b] : ix.buses) routing->groups.emplace(id, Routing::Group{b.parent, b.has_parent, b.volume_db});
        }
    } catch (const gt3r::FormatError&) {
        return out;
    }
    for (const Index::EventRecord& er : ix.events) {
        Event e;
        e.id = er.id, e.doppler = er.doppler, e.input = er.input;
        for (const Guid& g : er.parameters) {
            const auto p = ix.parameters.find(g);
            Parameter param = p != ix.parameters.end() ? p->second : Parameter{};
            param.id = g;
            e.parameters.push_back(param);
        }
        auto param_index = [&](const Guid& g) {
            for (size_t k = 0; k < e.parameters.size(); ++k)
                if (e.parameters[k].id == g) return int(k);
            return -1;
        };
        auto bus_index = [&](const Guid& g, auto&& self) -> int {
            for (size_t k = 0; k < e.buses.size(); ++k)
                if (e.buses[k].id == g) return int(k);
            const auto r = ix.buses.find(g);
            if (r == ix.buses.end() || e.buses.size() > 64) return -1;
            Bus bus{g, -1, r->second.volume_db, automations_of(ix, g, e, er.timeline), {}};
            for (const Guid& fx : r->second.effects)
                if (const auto f = ix.filters.find(fx); f != ix.filters.end()) {
                    Effect effect = f->second;
                    effect.automations = automations_of(ix, fx, e, er.timeline);
                    bus.effects.push_back(std::move(effect));
                }
            e.buses.push_back(std::move(bus));
            const int k = int(e.buses.size()) - 1;
            if (g == er.master) e.master = k;
            if (r->second.has_parent && r->second.parent != g) {
                const int parent = self(r->second.parent, self);
                e.buses[size_t(k)].parent = parent;
            }
            return k;
        };
        auto instrument_index = [&](const Guid& g) -> int {
            for (size_t k = 0; k < e.instruments.size(); ++k)
                if (e.instruments[k].id == g) return int(k);
            const auto r = ix.instruments.find(g);
            if (r == ix.instruments.end()) return -1;
            Instrument inst = r->second.inst;
            for (const Guid& child : r->second.children)
                if (const auto c = ix.instruments.find(child); c != ix.instruments.end()) {
                    inst.samples.insert(inst.samples.end(), c->second.inst.samples.begin(), c->second.inst.samples.end());
                    // One that plays once of instruments that loop: the one chosen goes on as long as it is in range.
                    inst.loops = inst.loops || c->second.inst.loops;
                }
            inst.autopitch = r->second.has_autopitch ? param_index(r->second.autopitch) : -1;
            inst.bus = bus_index(r->second.bus, bus_index);
            inst.automations = automations_of(ix, g, e, er.timeline);
            if (const auto m = ix.modulated.find(g); m != ix.modulated.end())
                inst.attack = m->second.attack, inst.release = m->second.release, inst.random_pitch = m->second.random_pitch;
            e.instruments.push_back(std::move(inst));
            return int(e.instruments.size()) - 1;
        };
        bus_index(er.master, bus_index);
        if (const auto m = ix.buses.find(er.master); m != ix.buses.end())
            for (const Guid& fx : m->second.effects)
                if (const auto sp = ix.spatializers.find(fx); sp != ix.spatializers.end()) e.spatializer = sp->second;
        for (const Index::Sheet& s : ix.sheets) {
            if (s.event != er.id) continue;
            for (const auto& [g, range] : s.placements) {
                const int i = instrument_index(g);
                if (i >= 0) e.placements.push_back({i, param_index(s.parameter), range[0], range[1]});
            }
        }
        for (const Index::Timeline& t : ix.timelines) {
            if (t.event != er.id) continue;
            for (const auto& [g, range] : t.placements) {
                const int i = instrument_index(g);
                if (i < 0) continue;
                e.placements.push_back({i, kTimeline, range[0], range[1]});
                e.timeline_end = std::max(e.timeline_end, range[0] + range[1]);
            }
            for (const auto& [g, start] : t.regions)
                if (const auto end = ix.region_end.find(g); end != ix.region_end.end() && end->second > start)
                    e.loop = std::array<float, 2>{start, end->second};
        }
        out.push_back(std::move(e));
    }
    return out;
}

std::vector<Voice> evaluate(const Event& e, const std::vector<float>& values, float time) {
    std::vector<Voice> out;
    auto value = [&](int p) { return p >= 0 && size_t(p) < values.size() ? values[size_t(p)] : 0.0f; };
    // Volumes in dB, pitch in semitones and fades (a share) from an object's automations.
    auto apply = [&](const std::vector<Automation>& autos, float& db, float& semis, float& fade) {
        for (const Automation& a : autos) {
            if (a.parameter < 0 && a.parameter != kTimeline) continue;
            const float v = a.map.at(a.curve.at(a.parameter == kTimeline ? time : value(a.parameter)));
            if (a.property == Automation::Volume) {
                if (v <= -80) fade = 0; // the fader's bottom: silence, whatever else adds
                db += v;
            }
            else if (a.property == Automation::Pitch) semis += v;
            else if (a.property == Automation::Fade) fade *= std::clamp(v, 0.0f, 1.0f);
        }
    };
    for (const Event::Placement& p : e.placements) {
        const float x = p.parameter == kTimeline ? time : value(p.parameter);
        if (x < p.start || x >= p.start + p.length) continue;
        const Instrument& inst = e.instruments[size_t(p.instrument)];
        float db = inst.volume_db, semis = inst.pitch, fade = 1;
        std::vector<Voice::Filter> filters;
        apply(inst.automations, db, semis, fade);
        for (int b = inst.bus, guard = 0; b >= 0 && guard < 64; b = e.buses[size_t(b)].parent, ++guard) {
            db += e.buses[size_t(b)].volume_db;
            apply(e.buses[size_t(b)].automations, db, semis, fade);
            for (const Effect& fx : e.buses[size_t(b)].effects) {
                Voice::Filter f{fx.kind, fx.values};
                for (const Automation& a : fx.automations) {
                    const int k = a.property - 1000;
                    if (k < 0 || k >= 6 || (a.parameter < 0 && a.parameter != kTimeline)) continue;
                    f.values[size_t(k)] = a.map.at(a.curve.at(a.parameter == kTimeline ? time : value(a.parameter)));
                }
                filters.push_back(f);
            }
        }
        float rate = std::pow(2.0f, semis / 12);
        if (inst.autopitch >= 0 && inst.autopitch_root > 0)
            rate *= std::max(0.0f, inst.autopitch_min + (1 - inst.autopitch_min) * value(inst.autopitch) / inst.autopitch_root);
        out.push_back({int(&p - e.placements.data()), p.instrument, db_to_gain(db) * fade, rate, std::move(filters)});
    }
    return out;
}

} // namespace openac::fmod
