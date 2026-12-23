// FMOD Studio banks (formats/fmod/bank.h, events.h): a bank put together here, chunk by chunk, with two samples; an
// event on it; and GUIDs.txt.
#include "test_framework.h"

#include "openac/formats/fmod/bank.h"
#include "openac/formats/fmod/events.h"
#include "openac/sound/car_sound.h"
#include "openac/sound/mixer.h"

#include "base/file.h"

#include <cmath>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

using namespace openac;
using gt3r::Bytes;
using gt3r::u32;
using gt3r::u64;

namespace {

void put32(Bytes& b, u32 v) {
    for (int i = 0; i < 4; ++i) b.push_back(gt3r::u8(v >> (8 * i)));
}
void put64(Bytes& b, u64 v) {
    put32(b, u32(v)), put32(b, u32(v >> 32));
}
void tag(Bytes& b, const char* t) {
    b.insert(b.end(), t, t + 4);
}
Bytes chunk(const char* id, const Bytes& payload) {
    Bytes b;
    tag(b, id), put32(b, u32(payload.size()));
    b.insert(b.end(), payload.begin(), payload.end());
    if (payload.size() & 1) b.push_back(0);
    return b;
}
Bytes list(const char* id, const char* type, const Bytes& children) {
    Bytes p;
    tag(p, type);
    p.insert(p.end(), children.begin(), children.end());
    return chunk(id, p);
}

// A sample's header word: no records after it unless `more`; rate code 8 (44,100 Hz); mono or stereo; its data's offset
// (a multiple of 32); its frames.
u64 sample_word(bool more, bool stereo, u32 offset, u32 frames) {
    return u64(more) | u64(8) << 1 | u64(stereo) << 5 | u64(offset / 32) << 7 | u64(frames) << 34;
}

Bytes test_bank(const Bytes& more_proj = {}) {
    // Sample 0: mono, 3 frames, its own loop (frames 1 to 2). Sample 1: stereo, 2 frames, at the next 32 bytes.
    Bytes heads;
    put64(heads, sample_word(true, false, 0, 3));
    put32(heads, 8u << 1 | 3u << 25); // one record: the loop (kind 3), 8 bytes, none after it
    put32(heads, 1), put32(heads, 2);
    put64(heads, sample_word(false, true, 32, 2));
    Bytes names;
    put32(names, 8), put32(names, 13);
    for (const char* s : {"idle", "on_7500"}) names.insert(names.end(), s, s + std::strlen(s) + 1);
    Bytes data(64, 0);
    const gt3r::s16 mono[3] = {100, -200, 300}, stereo[4] = {1, 2, 3, 4};
    std::memcpy(data.data(), mono, sizeof mono);
    std::memcpy(data.data() + 32, stereo, sizeof stereo);
    Bytes fsb;
    tag(fsb, "FSB5");
    for (u32 v : {1u, 2u, u32(heads.size()), u32(names.size()), u32(data.size()), 2u}) put32(fsb, v);
    fsb.resize(0x3C, 0);
    fsb.insert(fsb.end(), heads.begin(), heads.end());
    fsb.insert(fsb.end(), names.begin(), names.end());
    fsb.insert(fsb.end(), data.begin(), data.end());
    Bytes snd(6, 0); // the FSB5 a little way in
    snd.insert(snd.end(), fsb.begin(), fsb.end());

    const auto file = fmod::Guid::parse("{9731fc90-0000-4000-8000-000000000001}");
    Bytes wav(file->bytes.begin(), file->bytes.end());
    put32(wav, 12), put32(wav, 1u << 16); // bank 0, sample 1
    put32(wav, 0), wav.push_back(0), wav.push_back(0);
    Bytes proj = list("LIST", "WAVS", chunk("WAV ", wav));
    proj.insert(proj.end(), more_proj.begin(), more_proj.end());
    Bytes body = list("LIST", "PROJ", proj);
    const Bytes s = chunk("SND ", snd);
    body.insert(body.end(), s.begin(), s.end());
    return list("RIFF", "FEV ", body);
}

fmod::Guid guid(int n) {
    char t[64];
    std::snprintf(t, sizeof t, "{00000000-0000-4000-8000-%012x}", n);
    return *fmod::Guid::parse(t);
}
void put(Bytes& b, const fmod::Guid& g) {
    b.insert(b.end(), g.bytes.begin(), g.bytes.end());
}
void putf(Bytes& b, float f) {
    u32 v;
    std::memcpy(&v, &f, 4);
    put32(b, v);
}
void put16(Bytes& b, unsigned v) {
    b.push_back(gt3r::u8(v)), b.push_back(gt3r::u8(v >> 8));
}
void head(Bytes& b, size_t n, size_t size) { // an array's: 2n + 1, then each element's size
    put16(b, unsigned(2 * n + 1));
    if (n) put16(b, unsigned(size));
}
Bytes object(const char* type, const Bytes& chunks) {
    Bytes l;
    tag(l, type);
    return chunk("LIST", (l.insert(l.end(), chunks.begin(), chunks.end()), l));
}
Bytes cat(std::initializer_list<Bytes> parts) {
    Bytes b;
    for (const Bytes& p : parts) b.insert(b.end(), p.begin(), p.end());
    return b;
}

enum : int { E = 1, P_RPMS, P_THROTTLE, MASTER, GROUP, MAP, CURVE_T, CURVE_F, I0, I1, FILE0, SHEET, TIMELINE, REGION, MOD_A, MOD_R,
             LOWPASS, EQ, CURVE_C, CHILD };

Bytes parameter(int id, const char* name, float max) {
    Bytes b;
    put(b, guid(id)), put32(b, 0), b.push_back(0);
    put16(b, unsigned(std::strlen(name)));
    b.insert(b.end(), name, name + std::strlen(name));
    putf(b, 0), putf(b, max), putf(b, 0);
    head(b, 1, 16), put(b, guid(id));
    return object("PARM", chunk("PRMB", b));
}
Bytes bus_chunk(float db, int effect = 0) {
    Bytes b(5, 0);
    if (effect) head(b, 1, 16), put(b, guid(effect));
    else head(b, 0, 0);
    head(b, 0, 0), put16(b, 8), putf(b, db);
    return chunk("BUS ", b);
}
Bytes curve(int id, std::initializer_list<std::array<float, 3>> points) {
    Bytes b;
    put(b, guid(id)), put(b, guid(id)), head(b, points.size(), 16);
    for (const auto& p : points) putf(b, p[0]), putf(b, p[1]), putf(b, p[2]), put32(b, 0);
    return chunk("CURV", b);
}
Bytes controller(int curve, int target, int param, u32 property) {
    Bytes b;
    put(b, guid(curve)), put(b, guid(target)), put(b, guid(param)), put(b, guid(curve)), put32(b, property);
    return chunk("CTRL", b);
}
Bytes inst_chunk(float db, float semitones, int autopitch, float root, bool loops) {
    Bytes inst(123, 0);
    auto f = [&](size_t at, float v) { std::memcpy(inst.data() + at, &v, 4); };
    f(16, db), f(20, semitones), f(33, 100), f(69, root);
    if (loops) std::memset(inst.data() + 24, 0xFF, 4), inst[28] = 1;
    if (autopitch) std::memcpy(inst.data() + 53, guid(autopitch).bytes.data(), 16);
    std::memcpy(inst.data() + 83, guid(GROUP).bytes.data(), 16);
    return chunk("INST", inst);
}
Bytes instrument(int id, const fmod::Guid& file, float db, float semitones, int autopitch, float root, bool loops = true) {
    Bytes waib;
    put(waib, guid(id)), put(waib, file);
    return object("WAIT", cat({chunk("WAIB", waib), inst_chunk(db, semitones, autopitch, root, loops)}));
}
// A multi instrument that plays once, choosing of one.
Bytes multi(int id, int child, float db, float semitones, int autopitch, float root) {
    Bytes muib, plst;
    put(muib, guid(id));
    put32(plst, 2), put32(plst, 1), head(plst, 1, 20), put(plst, guid(child)), putf(plst, 100);
    return object("MUIT", cat({chunk("MUIB", muib), chunk("PLST", plst), inst_chunk(db, semitones, autopitch, root, false)}));
}

// One event: rpms (0..10,000) and throttle; "idle" from 0 to 3000 rpm at -2 dB, its pitch rpm / 1000; "on_7500" from
// 4000 to 10,000, an octave up, fading in to 5000 rpm. Both through a group whose volume follows throttle (-80 dB at
// 0.1 and below, 0 at 0.95 and above, the fader's map between) into the event's master at -4 dB.
// `in_multi`: "on_7500" chosen by a multi instrument in its place, looping itself (1) or playing once (2).
Bytes event_proj(bool effects = false, int in_multi = 0) {
    Bytes evtb;
    put(evtb, guid(E)), evtb.resize(evtb.size() + 16 + 32, 0), put(evtb, guid(MASTER));
    put32(evtb, 0x7FFFFFFF), put32(evtb, 128), put32(evtb, 0), evtb.push_back(0);
    head(evtb, 2, 16), put(evtb, guid(P_RPMS)), put(evtb, guid(P_THROTTLE));
    put32(evtb, 0), putf(evtb, 150); // Doppler 150 %
    Bytes pmlb;
    put(pmlb, guid(SHEET)), put(pmlb, guid(P_RPMS)), put(pmlb, guid(E)), head(pmlb, 2, 24);
    put(pmlb, guid(I0)), putf(pmlb, 0), putf(pmlb, 3000);
    put(pmlb, guid(I1)), putf(pmlb, 4000), putf(pmlb, 6000);
    Bytes mbsb;
    put(mbsb, guid(MASTER)), mbsb.resize(42, 0);
    Bytes gbsb;
    put(gbsb, guid(GROUP)), put16(gbsb, 24), put(gbsb, guid(MASTER)), put32(gbsb, 3), put32(gbsb, ~0u);
    Bytes prop;
    put32(prop, 0), put32(prop, 0x00010002), put(prop, guid(MAP)), head(prop, 1, 16), put(prop, guid(CURVE_T)), put16(prop, 1);
    Bytes lcnt;
    put32(lcnt, 1);
    Bytes map;
    put(map, guid(MAP)), head(map, 3, 8);
    for (float v : {-42.0f, -80.0f, 0.0f, 0.0f, 10.0f, 10.0f}) putf(map, v);
    // The second sample's audio file (FILE0 for the first): the bank's own WAV chunk names sample 1.
    Bytes wav0;
    put(wav0, guid(FILE0)), put32(wav0, 12), put32(wav0, 0), put32(wav0, 0), wav0.push_back(0), wav0.push_back(0);
    const fmod::Guid file1 = *fmod::Guid::parse("{9731fc90-0000-4000-8000-000000000001}");
    const Bytes on = in_multi ? instrument(CHILD, file1, 0, 0, 0, 1, in_multi == 1) : instrument(I1, file1, 0, 12, 0, 1);
    const Bytes multis = in_multi ? list("LIST", "MUIS", multi(I1, CHILD, 0, 12, 0, 1)) : Bytes{};
    return cat({multis, list("LIST", "WAVS", chunk("WAV ", wav0)), list("LIST", "EVTS", object("EVNT", chunk("EVTB", evtb))),
                list("LIST", "PMLS", object("PMLO", chunk("PMLB", pmlb))),
                list("LIST", "PRMS", cat({parameter(P_RPMS, "rpms", 10000), parameter(P_THROTTLE, "throttle", 1)})),
                list("LIST", "MBSS", object("MBUS", cat({chunk("MBSB", mbsb), bus_chunk(-4, effects ? LOWPASS : 0)}))),
                list("LIST", "GBSS", object("GBUS", cat({chunk("GBSB", gbsb), bus_chunk(0, effects ? EQ : 0), object("PRPS", cat({chunk("LCNT", lcnt), chunk("PROP", prop)}))}))),
                list("LIST", "MPGS", chunk("MAP ", map)),
                list("LIST", "CRVS", cat({curve(CURVE_T, {{0.1f, -42, 0}, {0.95f, 0, 0}}), curve(CURVE_F, {{4000, 0, 0}, {5000, 1, 0}})})),
                list("LIST", "CTRS", cat({controller(CURVE_T, GROUP, P_THROTTLE, 0), controller(CURVE_F, I1, P_RPMS, 4)})),
                list("LIST", "WAIS", cat({instrument(I0, guid(FILE0), -2, 0, P_RPMS, 1000), on}))});
}

// A low-pass (3100 Hz, resonance 1) on the master, its cutoff following throttle (22,000 Hz at 0, 1000 at 1); a
// three-band EQ (+5 / -2 / -18 dB, crossovers 400 and 2000 Hz) on the group.
Bytes effects_proj() {
    auto effect = [](int id, u32 kind, std::initializer_list<float> values) {
        Bytes b;
        put(b, guid(id)), b.resize(20, 0), put32(b, kind), b.push_back(0);
        Bytes v;
        put32(v, u32(values.size()));
        for (float x : values) put32(v, 0), putf(v, x);
        return object("BEFF", cat({chunk("BEFB", b), chunk("PMEF", v)}));
    };
    return cat({list("LIST", "BEFX", cat({effect(LOWPASS, 3, {3100, 1}), effect(EQ, 28, {5, -2, -18, 400, 2000, 0})})),
                list("LIST", "CRVS", curve(CURVE_C, {{0, 22000, 0}, {1, 1000, 0}})),
                list("LIST", "CTRS", controller(CURVE_C, LOWPASS, P_THROTTLE, 1000))});
}

// The event's timeline: "on_7500" once from 1 s for 0.5 s, the loop region from 0 to 2 s (48 kHz frames). "idle" with an
// envelope (attack 0.05 s, release 0.1 s) and up to 3 semitones of random pitch.
Bytes timeline_proj(u32 region_end = 96000) {
    Bytes tlnb;
    put(tlnb, guid(TIMELINE)), put(tlnb, guid(E));
    head(tlnb, 0, 0);
    head(tlnb, 1, 24), put(tlnb, guid(I1)), put32(tlnb, 48000), put32(tlnb, 24000);
    head(tlnb, 0, 0);
    head(tlnb, 1, 22), put(tlnb, guid(REGION)), put32(tlnb, 0), put16(tlnb, 0);
    head(tlnb, 0, 0);
    Bytes trnb;
    put(trnb, guid(REGION)), put(trnb, guid(REGION)), put32(trnb, region_end), put32(trnb, region_end), put32(trnb, 1);
    Bytes adsr(76, 0), random(50, 0);
    auto f = [](Bytes& b, size_t at, float v) { std::memcpy(b.data() + at, &v, 4); };
    std::memcpy(adsr.data(), guid(MOD_A).bytes.data(), 16), std::memcpy(adsr.data() + 16, guid(I0).bytes.data(), 16);
    f(adsr, 42, -42), f(adsr, 54, 0.05f), f(adsr, 58, 1), f(adsr, 62, 1), f(adsr, 66, 0.1f);
    std::memcpy(random.data(), guid(MOD_R).bytes.data(), 16), std::memcpy(random.data() + 16, guid(I0).bytes.data(), 16);
    random[32] = 1, random[36] = 1;
    f(random, 42, -3), f(random, 46, 3);
    return cat({list("LIST", "TLNS", object("TMLN", cat({chunk("TLNB", tlnb), object("TRNS", object("TRAN", chunk("TRNB", trnb)))}))),
                list("LIST", "MODS", cat({chunk("MODU", adsr), chunk("MODU", random)}))});
}

bool near(float a, float b) { return std::fabs(a - b) < 1e-3f; }

} // namespace

TEST(fmod_events) {
    const auto bank = fmod::parse_bank(test_bank(event_proj()));
    CHECK(bank.has_value());
    if (!bank) return;
    const auto events = fmod::read_events(*bank);
    CHECK(events.size() == 1);
    if (events.size() != 1) return;
    const fmod::Event& e = events[0];
    CHECK(e.id == guid(E) && e.parameters.size() == 2 && e.parameter("throttle") == 1);
    CHECK(e.parameters[0].name == "rpms" && e.parameters[0].max == 10000);
    CHECK(e.placements.size() == 2 && e.instruments.size() == 2 && e.buses.size() == 2);
    if (e.placements.size() != 2 || e.instruments.size() != 2) return;
    const fmod::Instrument& idle = e.instruments[size_t(e.placements[0].instrument)];
    CHECK(idle.samples.size() == 1 && idle.samples[0] == 0 && idle.loops && idle.autopitch == 0 && idle.autopitch_root == 1000);
    const fmod::Instrument& on = e.instruments[size_t(e.placements[1].instrument)];
    CHECK(on.samples.size() == 1 && on.samples[0] == 1 && on.pitch == 12 && on.autopitch == -1);

    auto at = [&](float rpm, float throttle) { return fmod::evaluate(e, {rpm, throttle}); };
    auto v = at(500, 1);
    CHECK(v.size() == 1 && near(v[0].gain, std::pow(10.0f, -6.0f / 20)) && near(v[0].rate, 0.5f));
    v = at(4500, 1); // half faded in, an octave up
    CHECK(v.size() == 1 && near(v[0].gain, 0.5f * std::pow(10.0f, -4.0f / 20)) && near(v[0].rate, 2));
    CHECK(at(3500, 1).empty());
    v = at(500, 0); // the group's fader at its bottom
    CHECK(v.size() == 1 && v[0].gain == 0);
    v = at(500, 0.525f); // the curve halfway (-21 on the fader), the map's -40 dB
    CHECK(v.size() == 1 && near(v[0].gain, std::pow(10.0f, -46.0f / 20)));
}

// A multi instrument that plays once: of instruments that loop, it goes on while in range as they do (some cars' engine
// notes); of ones that play once, once.
TEST(fmod_multi_instrument_loops_as_its_own) {
    for (const int kind : {1, 2}) {
        const auto bank = fmod::parse_bank(test_bank(event_proj(false, kind)));
        CHECK(bank.has_value());
        if (!bank) return;
        const auto events = fmod::read_events(*bank);
        CHECK(events.size() == 1);
        if (events.size() != 1) return;
        const auto v = fmod::evaluate(events[0], {6000, 1});
        CHECK(v.size() == 1);
        if (v.size() != 1) return;
        const fmod::Instrument& on = events[0].instruments[size_t(v[0].instrument)];
        CHECK(on.samples == std::vector<int>{1} && on.loops == (kind == 1));
    }
}

TEST(fmod_timeline) {
    const auto bank = fmod::parse_bank(test_bank(cat({event_proj(), timeline_proj()})));
    CHECK(bank.has_value());
    if (!bank) return;
    const auto events = fmod::read_events(*bank);
    CHECK(events.size() == 1);
    if (events.size() != 1) return;
    const fmod::Event& e = events[0];
    CHECK(near(e.doppler, 1.5f) && e.loop && near((*e.loop)[0], 0) && near((*e.loop)[1], 2) && near(e.timeline_end, 1.5f));
    CHECK(e.placements.size() == 3);
    if (e.placements.size() != 3) return;
    const fmod::Event::Placement& t = e.placements[2];
    CHECK(t.parameter == fmod::kTimeline && near(t.start, 1) && near(t.length, 0.5f));
    const fmod::Instrument& idle = e.instruments[size_t(e.placements[0].instrument)];
    CHECK(near(idle.attack, 0.05f) && near(idle.release, 0.1f) && near(idle.random_pitch, 3));
    // At 3500 rpm (neither sheet range): only the timeline's, and only from 1 s to 1.5 s.
    CHECK(fmod::evaluate(e, {3500, 1}, 0.5f).empty());
    const auto v = fmod::evaluate(e, {3500, 1}, 1.25f);
    CHECK(v.size() == 1 && v[0].placement == 2);
    CHECK(fmod::evaluate(e, {3500, 1}, 1.6f).empty());
}

TEST(fmod_effects) {
    const auto bank = fmod::parse_bank(test_bank(cat({event_proj(true), effects_proj()})));
    CHECK(bank.has_value());
    if (!bank) return;
    const auto events = fmod::read_events(*bank);
    CHECK(events.size() == 1);
    if (events.size() != 1) return;
    // "idle" at 500 rpm: through the group's EQ, then the master's low-pass (halfway along its curve at throttle 0.5).
    const auto v = fmod::evaluate(events[0], {500, 0.5f});
    CHECK(v.size() == 1 && v[0].filters.size() == 2);
    if (v.size() != 1 || v[0].filters.size() != 2) return;
    const auto& eq = v[0].filters[0];
    CHECK(eq.kind == fmod::Effect::ThreeEq && eq.values[0] == 5 && eq.values[1] == -2 && eq.values[2] == -18 && eq.values[3] == 400 &&
          eq.values[4] == 2000);
    const auto& lp = v[0].filters[1];
    CHECK(lp.kind == fmod::Effect::LowPass && near(lp.values[0], 11500) && lp.values[1] == 1);
}

TEST(fmod_curve) {
    fmod::Curve c;
    c.points = {{0, 0, 0}, {10, 1, 0.5f}, {20, 0, 0}};
    CHECK(c.at(-1) == 0 && near(c.at(5), 0.5f) && c.at(25) == 0);
    CHECK(c.at(15) > 0.5f); // bent: the value stays near its start longer (from 1 to 0 here)
    CHECK(near(c.at(15), 1 - std::pow(0.5f, std::sqrt(2.0f)))); // the share of the way to the power 2^s
    c.points = {{0, 0, -1}, {10, 1, 0}};
    CHECK(near(c.at(2.5f), std::sqrt(0.25f))); // -1: the square root
    fmod::ValueMap m;
    CHECK(m.at(3) == 3);
    m.pairs = {{-42, -80}, {0, 0}};
    CHECK(near(m.at(-21), -40) && m.at(-50) == -80 && m.at(5) == 0);
}

TEST(fmod_bank_samples) {
    std::string error;
    const auto bank = fmod::parse_bank(test_bank(), &error);
    CHECK(bank.has_value());
    if (!bank) {
        std::printf("  %s\n", error.c_str());
        return;
    }
    CHECK(bank->root.type == "FEV " && bank->root.child("PROJ") && bank->root.child("SND "));
    CHECK(bank->codec == 2 && bank->samples.size() == 2);
    const fmod::Sample& a = bank->samples[0];
    CHECK(a.name == "idle" && a.rate == 44100 && a.channels == 1 && a.frames == 3);
    CHECK(a.loop && (*a.loop)[0] == 1 && (*a.loop)[1] == 2);
    const auto pa = bank->pcm(a);
    CHECK(pa.size() == 3 && pa[0] == 100 && pa[1] == -200 && pa[2] == 300);
    const fmod::Sample& b = bank->samples[1];
    CHECK(b.name == "on_7500" && b.channels == 2 && b.frames == 2 && !b.loop);
    const auto pb = bank->pcm(b);
    CHECK(pb.size() == 4 && pb[3] == 4);
    const auto file = fmod::Guid::parse("{9731fc90-0000-4000-8000-000000000001}");
    CHECK(bank->sample_of(*file) == &bank->samples[1]);

    Bytes bad = test_bank();
    bad[8] = 'X';
    CHECK(!fmod::parse_bank(bad));
    bad = test_bank();
    bad.resize(bad.size() - 40); // cut short
    CHECK(!fmod::parse_bank(bad));
}

TEST(fmod_guids) {
    const auto g = fmod::Guid::parse("{d1cd7211-834d-4f6c-8b03-5bca57d0e346}");
    CHECK(g && g->bytes[0] == 0x11 && g->bytes[3] == 0xd1 && g->bytes[4] == 0x4d && g->bytes[8] == 0x8b);
    CHECK(g->str() == "{d1cd7211-834d-4f6c-8b03-5bca57d0e346}");
    CHECK(!fmod::Guid::parse("{d1cd7211-834d}"));
    const auto lines = fmod::parse_guids("{d1cd7211-834d-4f6c-8b03-5bca57d0e346} bank:/abarth500\r\n"
                                         "not a line\n{2f697f63-6f14-4320-b3b3-b369da5eaffa} event:/cars/abarth500/engine_int\n");
    CHECK(lines.size() == 2 && lines[1].second == "event:/cars/abarth500/engine_int" && lines[0].first == *g);
}

// A car folder whose backfire is the test event.
struct PopperCar {
    std::filesystem::path root, car;
    PopperCar(const char* name, const Bytes& bank, const std::string& as = "popper") : root(std::filesystem::temp_directory_path() / name) {
        car = root / "content" / "cars" / "popper";
        std::filesystem::create_directories(car / "sfx");
        const std::string guids = guid(E).str() + " event:/cars/" + as + "/backfire_int\r\n";
        CHECK(gt3r::write_host_file((car / "sfx" / "popper.bank").string(), bank));
        CHECK(gt3r::write_host_file((car / "sfx" / "GUIDs.txt").string(), Bytes(guids.begin(), guids.end())));
    }
    ~PopperCar() { std::filesystem::remove_all(root); }
};

// A car's backfire made of a looping recording (as many of the game's are: a pop on a timeline of 2 s), begun again before
// it is over and then run out: its voices stop. Let go as they were, each would play for the rest of the drive.
TEST(car_sound_stops_a_looping_backfire) {
    const PopperCar popper("openac_test_backfire", test_bank(event_proj()));
    sound::Mixer mixer(48000);
    auto s = sound::CarSound::load(popper.car.string(), mixer);
    CHECK(s != nullptr);
    if (!s) return;
    sound::CarSoundState st;
    st.rpm = 6000, st.inside = true; // ("on_7500" loops there)
    const sound::Listener ear;
    std::vector<float> out(2 * 480);
    size_t most = 0;
    const auto step = [&](double throttle) {
        st.throttle = throttle;
        s->update(st, ear, 0.01), mixer.mix(out.data(), 480);
        most = std::max(most, mixer.voices());
    };
    for (int i = 0; i < 10; ++i) step(1), step(0); // the throttle let go ten times in 0.2 s
    CHECK(s->report() == "backfire_int 10" && most <= 2); // (the one before fading out as the next begins)
    for (int i = 0; i < 20; ++i) step(0);
    CHECK(mixer.voices() == 0);
}

// A mod whose GUIDs.txt writes its name in another case than its folder's: its events found all the same.
TEST(car_sound_finds_events_whatever_their_case) {
    const PopperCar popper("openac_test_sound_case", test_bank(event_proj()), "Popper");
    sound::Mixer mixer(48000);
    auto s = sound::CarSound::load(popper.car.string(), mixer);
    CHECK(s != nullptr);
    if (!s) return;
    sound::CarSoundState st;
    st.rpm = 6000, st.inside = true;
    std::vector<float> out(2 * 480);
    for (const double throttle : {1.0, 0.0}) st.throttle = throttle, s->update(st, {}, 0.01), mixer.mix(out.data(), 480);
    CHECK(s->report() == "backfire_int 1");
}

// A backfire whose timeline has a loop region up to its end (1.5 s): played through once, not round and round.
TEST(car_sound_ends_a_backfire_with_a_loop_region) {
    const PopperCar popper("openac_test_backfire_region", test_bank(cat({event_proj(), timeline_proj(72000)})));
    sound::Mixer mixer(48000);
    auto s = sound::CarSound::load(popper.car.string(), mixer);
    CHECK(s != nullptr);
    if (!s) return;
    sound::CarSoundState st;
    st.rpm = 6000, st.inside = true;
    const sound::Listener ear;
    std::vector<float> out(2 * 480);
    const auto step = [&](double throttle) {
        st.throttle = throttle;
        s->update(st, ear, 0.01), mixer.mix(out.data(), 480);
    };
    step(1), step(0);
    for (int i = 0; i < 100; ++i) step(0);
    CHECK(mixer.voices() > 0); // (1 s in: under way)
    for (int i = 0; i < 100; ++i) step(0);
    CHECK(mixer.voices() == 0);
}
