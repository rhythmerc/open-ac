// FMOD Studio banks (formats/fmod/bank.h): a bank put together here, chunk by chunk, with two samples; and GUIDs.txt.
#include "test_framework.h"

#include "openac/formats/fmod/bank.h"

#include <cstring>
#include <string>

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

Bytes test_bank() {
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
    Bytes body = list("LIST", "PROJ", proj);
    const Bytes s = chunk("SND ", snd);
    body.insert(body.end(), s.begin(), s.end());
    return list("RIFF", "FEV ", body);
}

} // namespace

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
