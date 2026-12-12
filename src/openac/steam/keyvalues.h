#pragma once
// Valve's KeyValues, as Steam's product information carries them: an app's as text, a package's in the binary form.
// Numbers in the binary form become their decimal text.

#include <string>
#include <string_view>
#include <vector>

#include "openac/base/types.h"

namespace openac::steam {

struct KeyValue {
    std::string key;
    std::string value; // a leaf's
    std::vector<KeyValue> children;

    // The first child of that key (case ignored, as Valve's own reader does); null when there is none.
    const KeyValue* find(std::string_view k) const;
    // Down a path of keys separated by '/'; null when any is missing.
    const KeyValue* at(std::string_view path) const;
    // A leaf's value along a path, or `fallback`.
    std::string get(std::string_view path, std::string_view fallback = {}) const;
};

// The root's children, from text ("key" "value" and "key" { ... }). Throws FormatError when it is not well formed.
KeyValue parse_text_keyvalues(std::string_view text);
// The binary form (a type byte, a name, then the value; 8 ends a level). Throws FormatError when it is not well formed.
KeyValue parse_binary_keyvalues(ByteSpan data);

} // namespace openac::steam
