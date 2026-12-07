#include "openac/base/json.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace openac::json {

namespace {

const std::string kEmptyString;
const Value::Array kEmptyArray;
const Value::Object kEmptyObject;
const Value kNull;

constexpr int kMaxDepth = 64;

struct Parser {
    std::string_view s;
    size_t i = 0;
    std::string error;

    bool fail(const char* why) {
        if (error.empty()) {
            size_t line = 1, col = 1;
            for (size_t k = 0; k < i && k < s.size(); ++k) s[k] == '\n' ? (++line, col = 1) : ++col;
            error = "line " + std::to_string(line) + ", column " + std::to_string(col) + ": " + why;
        }
        return false;
    }
    void space() {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
    }
    bool word(std::string_view w) {
        if (s.substr(i, w.size()) != w) return false;
        i += w.size();
        return true;
    }
    static void utf8(std::string& out, unsigned c) {
        if (c < 0x80) {
            out += char(c);
        } else if (c < 0x800) {
            out += char(0xC0 | (c >> 6)), out += char(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            out += char(0xE0 | (c >> 12)), out += char(0x80 | ((c >> 6) & 0x3F)), out += char(0x80 | (c & 0x3F));
        } else {
            out += char(0xF0 | (c >> 18)), out += char(0x80 | ((c >> 12) & 0x3F)), out += char(0x80 | ((c >> 6) & 0x3F));
            out += char(0x80 | (c & 0x3F));
        }
    }
    bool hex4(unsigned& c) {
        if (i + 4 > s.size()) return fail("a short \\u escape");
        c = 0;
        for (int k = 0; k < 4; ++k) {
            const char h = s[i++];
            c <<= 4;
            if (h >= '0' && h <= '9') c |= unsigned(h - '0');
            else if (h >= 'a' && h <= 'f') c |= unsigned(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') c |= unsigned(h - 'A' + 10);
            else return fail("a bad \\u escape");
        }
        return true;
    }
    bool string(std::string& out) {
        ++i; // the opening quote
        while (true) {
            if (i >= s.size()) return fail("an unterminated string");
            const char c = s[i++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return fail("a control character in a string");
            if (c != '\\') {
                out += c;
                continue;
            }
            if (i >= s.size()) return fail("an unterminated escape");
            switch (s[i++]) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                unsigned c1 = 0;
                if (!hex4(c1)) return false;
                if (c1 >= 0xD800 && c1 < 0xDC00 && s.substr(i, 2) == "\\u") {
                    i += 2;
                    unsigned c2 = 0;
                    if (!hex4(c2)) return false;
                    if (c2 < 0xDC00 || c2 >= 0xE000) return fail("a lone surrogate");
                    c1 = 0x10000 + ((c1 - 0xD800) << 10) + (c2 - 0xDC00);
                } else if (c1 >= 0xD800 && c1 < 0xE000) {
                    return fail("a lone surrogate");
                }
                utf8(out, c1);
                break;
            }
            default: return fail("an unknown escape");
            }
        }
    }
    bool number(double& out) {
        const size_t start = i;
        if (i < s.size() && s[i] == '-') ++i;
        if (i >= s.size() || !(s[i] >= '0' && s[i] <= '9')) return fail("a bad number");
        if (s[i] == '0') ++i;
        else while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
        if (i < s.size() && s[i] == '.') {
            ++i;
            if (i >= s.size() || !(s[i] >= '0' && s[i] <= '9')) return fail("a bad number");
            while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
        }
        if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
            ++i;
            if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
            if (i >= s.size() || !(s[i] >= '0' && s[i] <= '9')) return fail("a bad number");
            while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
        }
        out = std::strtod(std::string(s.substr(start, i - start)).c_str(), nullptr);
        return true;
    }
    bool value(Value& out, int depth) {
        if (depth > kMaxDepth) return fail("nested too deeply");
        space();
        if (i >= s.size()) return fail("a value expected");
        const char c = s[i];
        if (c == '{') {
            ++i;
            Value::Object o;
            space();
            if (i < s.size() && s[i] == '}') return ++i, out = Value(std::move(o)), true;
            while (true) {
                space();
                if (i >= s.size() || s[i] != '"') return fail("a key expected");
                std::string key;
                if (!string(key)) return false;
                space();
                if (i >= s.size() || s[i] != ':') return fail("':' expected");
                ++i;
                Value v;
                if (!value(v, depth + 1)) return false;
                o.emplace_back(std::move(key), std::move(v));
                space();
                if (i < s.size() && s[i] == ',') { ++i; continue; }
                if (i < s.size() && s[i] == '}') { ++i; break; }
                return fail("',' or '}' expected");
            }
            out = Value(std::move(o));
            return true;
        }
        if (c == '[') {
            ++i;
            Value::Array a;
            space();
            if (i < s.size() && s[i] == ']') return ++i, out = Value(std::move(a)), true;
            while (true) {
                Value v;
                if (!value(v, depth + 1)) return false;
                a.push_back(std::move(v));
                space();
                if (i < s.size() && s[i] == ',') { ++i; continue; }
                if (i < s.size() && s[i] == ']') { ++i; break; }
                return fail("',' or ']' expected");
            }
            out = Value(std::move(a));
            return true;
        }
        if (c == '"') {
            std::string str;
            if (!string(str)) return false;
            out = Value(std::move(str));
            return true;
        }
        if (word("true")) return out = Value(true), true;
        if (word("false")) return out = Value(false), true;
        if (word("null")) return out = Value(), true;
        double n = 0;
        if (!number(n)) return false;
        out = Value(n);
        return true;
    }
};

void write_string(std::string& out, const std::string& s) {
    out += '"';
    for (const char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                char esc[8];
                std::snprintf(esc, sizeof esc, "\\u%04x", unsigned(c));
                out += esc;
            } else {
                out += c;
            }
        }
    }
    out += '"';
}

} // namespace

const std::string& Value::as_string() const { return is_string() ? string_ : kEmptyString; }
const Value::Array& Value::as_array() const { return is_array() ? array_ : kEmptyArray; }
const Value::Object& Value::as_object() const { return is_object() ? object_ : kEmptyObject; }

const Value& Value::operator[](std::string_view key) const {
    for (const auto& [k, v] : as_object())
        if (k == key) return v;
    return kNull;
}

bool Value::has(std::string_view key) const {
    for (const auto& kv : as_object())
        if (kv.first == key) return true;
    return false;
}

Value& Value::set(const std::string& key, Value v) {
    if (is_null()) type_ = Type::Object;
    for (auto& [k, existing] : object_)
        if (k == key) return existing = std::move(v);
    object_.emplace_back(key, std::move(v));
    return object_.back().second;
}

void Value::push(Value v) {
    if (is_null()) type_ = Type::Array;
    array_.push_back(std::move(v));
}

std::string Value::write(int indent) const {
    std::string out;
    write_to(out, indent, 0);
    return out;
}

void Value::write_to(std::string& out, int indent, int depth) const {
    const auto newline = [&](int d) {
        if (indent <= 0) return;
        out += '\n';
        out.append(size_t(indent * d), ' ');
    };
    switch (type_) {
    case Type::Null: out += "null"; break;
    case Type::Bool: out += bool_ ? "true" : "false"; break;
    case Type::Number: {
        if (!std::isfinite(number_)) {
            out += "null";
        } else if (number_ == std::floor(number_) && std::abs(number_) < 1e15) {
            out += std::to_string(static_cast<long long>(number_));
        } else {
            char n[32];
            std::snprintf(n, sizeof n, "%.17g", number_);
            // The shortest that reads back the same.
            for (int p = 1; p <= 17; ++p) {
                char t[32];
                std::snprintf(t, sizeof t, "%.*g", p, number_);
                if (std::strtod(t, nullptr) == number_) {
                    std::snprintf(n, sizeof n, "%s", t);
                    break;
                }
            }
            out += n;
        }
        break;
    }
    case Type::String: write_string(out, string_); break;
    case Type::Array:
        out += '[';
        for (size_t k = 0; k < array_.size(); ++k) {
            if (k) out += ',';
            newline(depth + 1);
            array_[k].write_to(out, indent, depth + 1);
        }
        if (!array_.empty()) newline(depth);
        out += ']';
        break;
    case Type::Object:
        out += '{';
        for (size_t k = 0; k < object_.size(); ++k) {
            if (k) out += ',';
            newline(depth + 1);
            write_string(out, object_[k].first);
            out += indent > 0 ? ": " : ":";
            object_[k].second.write_to(out, indent, depth + 1);
        }
        if (!object_.empty()) newline(depth);
        out += '}';
        break;
    }
}

std::optional<Value> parse(std::string_view text, std::string* error) {
    Parser p{text};
    if (p.s.substr(0, 3) == "\xEF\xBB\xBF") p.i = 3; // a byte order mark
    Value v;
    if (!p.value(v, 0)) {
        if (error) *error = p.error;
        return std::nullopt;
    }
    p.space();
    if (p.i != text.size()) {
        p.fail("text after the value");
        if (error) *error = p.error;
        return std::nullopt;
    }
    return v;
}

} // namespace openac::json
