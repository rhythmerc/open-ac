#include "openac/formats/fmod/bank.h"

#include "base/file.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace openac::fmod {

using gt3r::ByteSpan;
using gt3r::rd16;
using gt3r::rd32;
using gt3r::rd64;
using gt3r::u32;
using gt3r::u64;
using gt3r::u8;

namespace {

int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// The text's 32 digits in order, as the bytes they spell (the first three fields big-endian in the text).
std::optional<std::array<u8, 16>> digits(std::string_view t) {
    std::array<u8, 16> out{};
    int n = 0;
    for (char c : t) {
        if (c == '-') continue;
        const int v = hex_digit(c);
        if (v < 0 || n >= 32) return std::nullopt;
        out[size_t(n / 2)] = u8(out[size_t(n / 2)] << 4 | v);
        ++n;
    }
    if (n != 32) return std::nullopt;
    return out;
}

bool read_tree(ByteSpan d, size_t from, size_t end, std::vector<Chunk>& out, int depth) {
    size_t o = from;
    while (o + 8 <= end) {
        Chunk c;
        c.id.assign(reinterpret_cast<const char*>(d.data() + o), 4);
        const size_t n = rd32(d, o + 4);
        if (n > end - (o + 8)) return false;
        if ((c.id == "RIFF" || c.id == "LIST") && n >= 4) {
            c.type.assign(reinterpret_cast<const char*>(d.data() + o + 8), 4);
            c.offset = o + 12, c.size = n - 4;
            if (depth > 16 || !read_tree(d, c.offset, c.offset + c.size, c.children, depth + 1)) return false;
        } else {
            c.offset = o + 8, c.size = n;
        }
        out.push_back(std::move(c));
        o += 8 + n + (n & 1);
    }
    return true;
}

void collect(const Chunk& c, const char* id, std::vector<const Chunk*>& out) {
    if (c.id == id) out.push_back(&c);
    for (const Chunk& k : c.children) collect(k, id, out);
}

bool fail(std::string* error, const char* why) {
    if (error) *error = why;
    return false;
}

// The FSB5 in the SND chunk: its samples. docs/formats/fmod_bank.md "Samples".
bool read_samples(Bank& b, const Chunk& snd, std::string* error) {
    const ByteSpan d(b.bytes);
    // The FSB5 starts a little way in (aligned): its magic within the chunk.
    size_t f = snd.offset;
    const size_t end = snd.offset + snd.size;
    while (f + 4 <= end && std::memcmp(d.data() + f, "FSB5", 4) != 0) ++f;
    if (f + 0x3C > end) return fail(error, "no FSB5 in the bank's SND chunk");
    const u32 version = rd32(d, f + 4), count = rd32(d, f + 8), headers = rd32(d, f + 12), names = rd32(d, f + 16),
              data = rd32(d, f + 20);
    b.codec = int(rd32(d, f + 24));
    if (version != 1) return fail(error, "an FSB5 of another version than 1");
    const size_t head = f + 0x3C, name_table = head + headers, data_start = name_table + names;
    if (size_t(headers) + names + data > end - head) return fail(error, "the FSB5's parts run past its chunk");
    size_t p = head;
    std::vector<u32> offsets;
    for (u32 k = 0; k < count; ++k) {
        if (p + 8 > name_table) return fail(error, "the FSB5's sample headers run past their size");
        const u64 raw = rd64(d, p);
        p += 8;
        Sample s;
        // The rate's code (8: 44,100 Hz, every sample of the install) and the channels' (0 mono, 1 stereo); others not
        // read (0).
        const int rate_code = int(raw >> 1 & 0xF), channel_code = int(raw >> 5 & 3);
        s.rate = rate_code == 8 ? 44100 : 0;
        s.channels = channel_code == 0 ? 1 : channel_code == 1 ? 2 : 0;
        offsets.push_back(u32((raw >> 7 & 0x7FFFFFF) << 5));
        s.frames = u32(raw >> 34 & 0x3FFFFFFF);
        // Extra records: a word (bit 0 another follows, bits 1..24 the size, 25..31 the kind), then the record.
        bool more = raw & 1;
        while (more) {
            if (p + 4 > name_table) return fail(error, "the FSB5's sample records run past their size");
            const u32 w = rd32(d, p);
            p += 4;
            more = w & 1;
            const size_t size = w >> 1 & 0xFFFFFF;
            const int kind = int(w >> 25 & 0x7F);
            if (size > name_table - p) return fail(error, "an FSB5 sample record runs past its size");
            if (kind == 3 && size == 8) s.loop = std::array<u32, 2>{rd32(d, p), rd32(d, p + 4)};
            p += size;
        }
        if (names >= 4 * size_t(count) && k < count) {
            const size_t at = name_table + rd32(d, name_table + 4 * size_t(k));
            if (at < data_start) {
                const char* c = reinterpret_cast<const char*>(d.data() + at);
                s.name.assign(c, strnlen(c, data_start - at));
            }
        }
        b.samples.push_back(std::move(s));
    }
    for (size_t k = 0; k < b.samples.size(); ++k) {
        Sample& s = b.samples[k];
        const size_t from = offsets[k], to = k + 1 < offsets.size() ? offsets[k + 1] : data;
        if (from > to || to > data) return fail(error, "an FSB5 sample's data runs past the data");
        s.offset = data_start + from;
        s.size = std::min(to - from, size_t(s.frames) * size_t(s.channels) * 2);
    }
    return true;
}

} // namespace

std::optional<Guid> Guid::parse(std::string_view t) {
    if (!t.empty() && t.front() == '{') t.remove_prefix(1);
    if (!t.empty() && t.back() == '}') t.remove_suffix(1);
    const auto b = digits(t);
    if (!b) return std::nullopt;
    Guid g;
    g.bytes = *b;
    std::reverse(g.bytes.begin(), g.bytes.begin() + 4);
    std::reverse(g.bytes.begin() + 4, g.bytes.begin() + 6);
    std::reverse(g.bytes.begin() + 6, g.bytes.begin() + 8);
    return g;
}

Guid Guid::at(ByteSpan d, size_t o) {
    if (o > d.size() || d.size() - o < 16) throw gt3r::FormatError("read past end of buffer");
    Guid g;
    std::memcpy(g.bytes.data(), d.data() + o, 16);
    return g;
}

std::string Guid::str() const {
    std::array<u8, 16> b = bytes;
    std::reverse(b.begin(), b.begin() + 4);
    std::reverse(b.begin() + 4, b.begin() + 6);
    std::reverse(b.begin() + 6, b.begin() + 8);
    char out[40];
    std::snprintf(out, sizeof out, "{%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x}", b[0], b[1], b[2], b[3], b[4],
                  b[5], b[6], b[7], b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
    return out;
}

size_t GuidHash::operator()(const Guid& g) const {
    u64 a, c;
    std::memcpy(&a, g.bytes.data(), 8);
    std::memcpy(&c, g.bytes.data() + 8, 8);
    return size_t(a ^ (c * 0x9E3779B97F4A7C15ull));
}

const Chunk* Chunk::child(std::string_view key) const {
    for (const Chunk& c : children)
        if (c.type.empty() ? c.id == key : c.type == key) return &c;
    return nullptr;
}

std::optional<Bank> parse_bank(gt3r::Bytes bytes, std::string* error) {
    Bank b;
    b.bytes = std::move(bytes);
    const ByteSpan d(b.bytes);
    std::vector<Chunk> top;
    if (d.size() < 12 || std::memcmp(d.data(), "RIFF", 4) != 0 || std::memcmp(d.data() + 8, "FEV ", 4) != 0) {
        fail(error, "not an FMOD Studio bank (RIFF FEV)");
        return std::nullopt;
    }
    try {
        if (!read_tree(d, 0, d.size(), top, 0) || top.empty()) {
            fail(error, "the bank's chunks run past its end");
            return std::nullopt;
        }
        b.root = std::move(top.front());
        std::vector<const Chunk*> found;
        collect(b.root, "SND ", found);
        if (found.empty()) {
            fail(error, "the bank has no samples (SND chunk)");
            return std::nullopt;
        }
        if (!read_samples(b, *found.front(), error)) return std::nullopt;
        // WAV chunks: the audio file's GUID, a u32 (12 on every bank seen), the bank's number and the sample's (u16 each).
        found.clear();
        collect(b.root, "WAV ", found);
        for (const Chunk* w : found)
            if (w->size >= 24) b.audio_files.emplace_back(Guid::at(d, w->offset), u32(rd16(d, w->offset + 22)));
    } catch (const gt3r::FormatError& e) {
        fail(error, e.what());
        return std::nullopt;
    }
    return b;
}

std::optional<Bank> read_bank(const std::string& path, std::string* error) {
    auto bytes = gt3r::read_host_file(path);
    if (!bytes) {
        fail(error, "cannot be read");
        return std::nullopt;
    }
    return parse_bank(std::move(*bytes), error);
}

std::vector<gt3r::s16> Bank::pcm(const Sample& s) const {
    std::vector<gt3r::s16> out;
    if (codec != 2 || s.offset > bytes.size() || bytes.size() - s.offset < s.size) return out;
    out.resize(s.size / 2);
    std::memcpy(out.data(), bytes.data() + s.offset, out.size() * 2);
    return out;
}

const Sample* Bank::sample_of(const Guid& g) const {
    for (const auto& [file, index] : audio_files)
        if (file == g) return index < samples.size() ? &samples[index] : nullptr;
    return nullptr;
}

std::vector<std::pair<Guid, std::string>> parse_guids(std::string_view text) {
    std::vector<std::pair<Guid, std::string>> out;
    while (!text.empty()) {
        const size_t nl = text.find('\n');
        std::string_view line = text.substr(0, nl);
        text = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.remove_suffix(1);
        const size_t sp = line.find(' ');
        if (sp == std::string_view::npos) continue;
        if (const auto g = Guid::parse(line.substr(0, sp))) {
            std::string_view path = line.substr(sp + 1);
            while (!path.empty() && path.front() == ' ') path.remove_prefix(1);
            out.emplace_back(*g, std::string(path));
        }
    }
    return out;
}

} // namespace openac::fmod
