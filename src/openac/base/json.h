#pragma once
// A small JSON reader and writer (RFC 8259): the HUD's package manifests and layouts. Objects keep their keys' order;
// numbers are doubles.

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace openac::json {

class Value {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };
    using Array = std::vector<Value>;
    using Object = std::vector<std::pair<std::string, Value>>;

    Value() = default;
    Value(bool b) : type_(Type::Bool), bool_(b) {}
    Value(double n) : type_(Type::Number), number_(n) {}
    Value(int n) : type_(Type::Number), number_(n) {}
    Value(const char* s) : type_(Type::String), string_(s) {}
    Value(std::string s) : type_(Type::String), string_(std::move(s)) {}
    Value(Array a) : type_(Type::Array), array_(std::move(a)) {}
    Value(Object o) : type_(Type::Object), object_(std::move(o)) {}

    Type type() const { return type_; }
    bool is_null() const { return type_ == Type::Null; }
    bool is_bool() const { return type_ == Type::Bool; }
    bool is_number() const { return type_ == Type::Number; }
    bool is_string() const { return type_ == Type::String; }
    bool is_array() const { return type_ == Type::Array; }
    bool is_object() const { return type_ == Type::Object; }

    bool as_bool(bool fallback = false) const { return is_bool() ? bool_ : fallback; }
    double as_number(double fallback = 0) const { return is_number() ? number_ : fallback; }
    const std::string& as_string() const; // "" when not a string
    const Array& as_array() const;        // empty when not an array
    const Object& as_object() const;      // empty when not an object

    // An object's member (the first of that key); null when there is none or this is not an object.
    const Value& operator[](std::string_view key) const;
    bool has(std::string_view key) const;
    // Sets an object's member (this made an object if it is null).
    Value& set(const std::string& key, Value v);
    void push(Value v); // onto an array (this made an array if it is null)

    // Compact, or indented by `indent` spaces a level.
    std::string write(int indent = 0) const;

private:
    void write_to(std::string& out, int indent, int depth) const;
    Type type_ = Type::Null;
    bool bool_ = false;
    double number_ = 0;
    std::string string_;
    Array array_;
    Object object_;
};

// The document in `text`; none, with `error` saying where and why, when it is not JSON.
std::optional<Value> parse(std::string_view text, std::string* error = nullptr);

} // namespace openac::json
