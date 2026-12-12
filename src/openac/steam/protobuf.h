#pragma once
// Protocol Buffers' wire format, as far as Steam's messages need it: a writer for the fields we send and a reader for
// the ones we get back. Field numbers are the ones Steam's own .proto files give (docs/STEAM.md).

#include <string>
#include <string_view>
#include <vector>

#include "openac/base/types.h"

namespace openac::steam::pb {

class Writer {
public:
    void varint(u32 field, u64 v);
    void int32(u32 field, s32 v) { varint(field, u64(s64(v))); } // negative ones as ten bytes, as protobuf has them
    void boolean(u32 field, bool v) { varint(field, v ? 1 : 0); }
    void fixed32(u32 field, u32 v);
    void fixed64(u32 field, u64 v);
    void bytes(u32 field, ByteSpan v);
    void string(u32 field, std::string_view v) { bytes(field, ByteSpan(reinterpret_cast<const u8*>(v.data()), v.size())); }
    void message(u32 field, const Writer& m) { bytes(field, m.data()); }

    const Bytes& data() const { return out_; }

private:
    void raw_varint(u64 v);
    Bytes out_;
};

// One field as read: `value` for varints and fixed numbers, `bytes` for length-delimited ones.
struct Field {
    u32 number = 0;
    u32 wire = 0; // 0 varint, 1 fixed64, 2 length-delimited, 5 fixed32
    u64 value = 0;
    ByteSpan bytes;
};

// The fields of one message. Throws FormatError when it is not well formed.
class Message {
public:
    explicit Message(ByteSpan data);

    const std::vector<Field>& fields() const { return fields_; }
    bool has(u32 number) const { return find(number) != nullptr; }
    u64 number(u32 field, u64 fallback = 0) const; // varint or fixed, the last one (as protobuf reads repeats)
    s32 int32(u32 field, s32 fallback = 0) const { return s32(number(field, u64(s64(fallback)))); }
    float float32(u32 field, float fallback = 0) const;
    ByteSpan bytes(u32 field) const; // empty when absent
    std::string string(u32 field) const;
    Message message(u32 field) const { return Message(bytes(field)); }
    std::vector<ByteSpan> all_bytes(u32 field) const; // a repeated message, bytes or string field
    std::vector<u64> all_numbers(u32 field) const;    // a repeated number field, packed or not

private:
    const Field* find(u32 number) const;
    std::vector<Field> fields_;
};

} // namespace openac::steam::pb
