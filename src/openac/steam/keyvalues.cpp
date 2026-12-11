#include "openac/steam/keyvalues.h"

#include <cctype>
#include <cstring>

namespace openac::steam {

namespace {

bool same(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
    return true;
}

} // namespace

const KeyValue* KeyValue::find(std::string_view k) const {
    for (const KeyValue& c : children)
        if (same(c.key, k)) return &c;
    return nullptr;
}

const KeyValue* KeyValue::at(std::string_view path) const {
    const KeyValue* kv = this;
    while (kv && !path.empty()) {
        const size_t slash = path.find('/');
        kv = kv->find(path.substr(0, slash));
        path = slash == std::string_view::npos ? std::string_view() : path.substr(slash + 1);
    }
    return kv;
}

std::string KeyValue::get(std::string_view path, std::string_view fallback) const {
    const KeyValue* kv = at(path);
    return kv && kv->children.empty() ? kv->value : std::string(fallback);
}

// --- text ---

namespace {

struct TextReader {
    std::string_view t;
    size_t at = 0;

    void skip_space() {
        for (;;) {
            while (at < t.size() && std::isspace(static_cast<unsigned char>(t[at]))) ++at;
            if (at + 1 < t.size() && t[at] == '/' && t[at + 1] == '/') {
                while (at < t.size() && t[at] != '\n') ++at;
                continue;
            }
            return;
        }
    }

    // A token: a quoted or bare string (true), or '{' / '}' as `brace` (false). False at the end, brace 0.
    bool token(std::string& out, char& brace) {
        skip_space();
        brace = 0;
        out.clear();
        if (at >= t.size()) return false;
        const char c = t[at];
        if (c == '{' || c == '}') {
            brace = c;
            ++at;
            return false;
        }
        if (c == '"') {
            ++at;
            while (at < t.size() && t[at] != '"') {
                if (t[at] == '\\' && at + 1 < t.size()) {
                    const char e = t[++at];
                    out.push_back(e == 'n' ? '\n' : e == 't' ? '\t' : e);
                } else {
                    out.push_back(t[at]);
                }
                ++at;
            }
            if (at >= t.size()) throw FormatError("keyvalues: a quote is not closed");
            ++at;
            return true;
        }
        while (at < t.size() && !std::isspace(static_cast<unsigned char>(t[at])) && t[at] != '{' && t[at] != '}' &&
               t[at] != '"')
            out.push_back(t[at++]);
        return true;
    }

    void skip_condition() { // [$WIN32] after a value
        skip_space();
        if (at < t.size() && t[at] == '[') {
            while (at < t.size() && t[at] != ']') ++at;
            if (at < t.size()) ++at;
        }
    }

    void read_level(KeyValue& parent, bool top) {
        for (;;) {
            std::string key;
            char brace;
            if (!token(key, brace)) {
                if (brace == '}' && !top) return;
                if (brace == 0 && top) return;
                throw FormatError("keyvalues: a brace out of place");
            }
            KeyValue kv;
            kv.key = std::move(key);
            std::string value;
            if (token(value, brace)) {
                kv.value = std::move(value);
                skip_condition();
            } else if (brace == '{') {
                read_level(kv, false);
            } else {
                throw FormatError("keyvalues: a key without a value");
            }
            parent.children.push_back(std::move(kv));
        }
    }
};

} // namespace

KeyValue parse_text_keyvalues(std::string_view text) {
    KeyValue root;
    TextReader r{text};
    r.read_level(root, true);
    return root;
}

// --- binary ---

namespace {

struct BinaryReader {
    ByteSpan d;
    size_t at = 0;

    std::string cstring() {
        const size_t start = at;
        while (at < d.size() && d[at] != 0) ++at;
        if (at >= d.size()) throw FormatError("keyvalues: a name runs past the end");
        std::string s(reinterpret_cast<const char*>(d.data() + start), at - start);
        ++at;
        return s;
    }
    u64 le(int n) {
        if (at + n > d.size()) throw FormatError("keyvalues: a number runs past the end");
        u64 v = 0;
        for (int i = 0; i < n; ++i) v |= u64(d[at + i]) << (8 * i);
        at += n;
        return v;
    }

    void read_level(KeyValue& parent, int depth) {
        if (depth > 64) throw FormatError("keyvalues: nested too deep");
        for (;;) {
            if (at >= d.size()) return; // a missing last end, as some buffers have
            const u8 type = d[at++];
            if (type == 8 || type == 11) return;
            KeyValue kv;
            kv.key = cstring();
            switch (type) {
            case 0: read_level(kv, depth + 1); break;
            case 1: kv.value = cstring(); break;
            case 2:
            case 4:
            case 6: kv.value = std::to_string(s32(u32(le(4)))); break;
            case 3: {
                const u32 bits = u32(le(4));
                float f;
                std::memcpy(&f, &bits, 4);
                kv.value = std::to_string(f);
                break;
            }
            case 7: kv.value = std::to_string(le(8)); break;
            case 10: kv.value = std::to_string(s64(le(8))); break;
            default: throw FormatError("keyvalues: an unknown type");
            }
            parent.children.push_back(std::move(kv));
        }
    }
};

} // namespace

KeyValue parse_binary_keyvalues(ByteSpan data) {
    KeyValue root;
    BinaryReader r{data};
    r.read_level(root, 0);
    return root;
}

} // namespace openac::steam
