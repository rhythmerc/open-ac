#include "openac/steam/protobuf.h"

#include <cstring>

namespace openac::steam::pb {

void Writer::raw_varint(u64 v) {
    while (v >= 0x80) {
        out_.push_back(u8(v | 0x80));
        v >>= 7;
    }
    out_.push_back(u8(v));
}

void Writer::varint(u32 field, u64 v) {
    raw_varint(u64(field) << 3 | 0);
    raw_varint(v);
}

void Writer::fixed32(u32 field, u32 v) {
    raw_varint(u64(field) << 3 | 5);
    for (int i = 0; i < 4; ++i) out_.push_back(u8(v >> (8 * i)));
}

void Writer::fixed64(u32 field, u64 v) {
    raw_varint(u64(field) << 3 | 1);
    for (int i = 0; i < 8; ++i) out_.push_back(u8(v >> (8 * i)));
}

void Writer::bytes(u32 field, ByteSpan v) {
    raw_varint(u64(field) << 3 | 2);
    raw_varint(v.size());
    out_.insert(out_.end(), v.begin(), v.end());
}

namespace {

u64 read_varint(ByteSpan d, size_t& at) {
    u64 v = 0;
    for (int shift = 0; shift < 64; shift += 7) {
        if (at >= d.size()) throw FormatError("protobuf: a number runs past the end");
        const u8 b = d[at++];
        v |= u64(b & 0x7f) << shift;
        if (!(b & 0x80)) return v;
    }
    throw FormatError("protobuf: a number longer than ten bytes");
}

u64 read_le(ByteSpan d, size_t& at, int n) {
    if (at + n > d.size()) throw FormatError("protobuf: a fixed number runs past the end");
    u64 v = 0;
    for (int i = 0; i < n; ++i) v |= u64(d[at + i]) << (8 * i);
    at += n;
    return v;
}

} // namespace

Message::Message(ByteSpan d) {
    size_t at = 0;
    while (at < d.size()) {
        const u64 key = read_varint(d, at);
        Field f;
        f.number = u32(key >> 3);
        f.wire = u32(key & 7);
        switch (f.wire) {
        case 0: f.value = read_varint(d, at); break;
        case 1: f.value = read_le(d, at, 8); break;
        case 5: f.value = read_le(d, at, 4); break;
        case 2: {
            const u64 n = read_varint(d, at);
            if (n > d.size() - at) throw FormatError("protobuf: a field runs past the end");
            f.bytes = d.subspan(at, size_t(n));
            at += size_t(n);
            break;
        }
        default: throw FormatError("protobuf: an unknown wire type");
        }
        fields_.push_back(f);
    }
}

const Field* Message::find(u32 number) const {
    const Field* last = nullptr;
    for (const Field& f : fields_)
        if (f.number == number) last = &f;
    return last;
}

u64 Message::number(u32 field, u64 fallback) const {
    const Field* f = find(field);
    return f && f->wire != 2 ? f->value : fallback;
}

float Message::float32(u32 field, float fallback) const {
    const Field* f = find(field);
    if (!f || f->wire != 5) return fallback;
    const u32 bits = u32(f->value);
    float v;
    std::memcpy(&v, &bits, 4);
    return v;
}

ByteSpan Message::bytes(u32 field) const {
    const Field* f = find(field);
    return f && f->wire == 2 ? f->bytes : ByteSpan();
}

std::string Message::string(u32 field) const {
    const ByteSpan b = bytes(field);
    return std::string(reinterpret_cast<const char*>(b.data()), b.size());
}

std::vector<ByteSpan> Message::all_bytes(u32 field) const {
    std::vector<ByteSpan> out;
    for (const Field& f : fields_)
        if (f.number == field && f.wire == 2) out.push_back(f.bytes);
    return out;
}

std::vector<u64> Message::all_numbers(u32 field) const {
    std::vector<u64> out;
    for (const Field& f : fields_) {
        if (f.number != field) continue;
        if (f.wire != 2) {
            out.push_back(f.value);
            continue;
        }
        size_t at = 0; // packed: varints one after another
        while (at < f.bytes.size()) out.push_back(read_varint(f.bytes, at));
    }
    return out;
}

} // namespace openac::steam::pb
