#pragma once

// An Assetto Corsa car's data pack (`data.acd`): its data folder's files in one file, each byte offset by a key that
// the car's folder name gives. docs/formats/assetto_corsa.md "The data pack".

#include "openac/base/types.h"

#include <map>
#include <string>
#include <string_view>

namespace openac::ac {

// The key of the pack in the folder `folder` (the car's folder name, any case): eight numbers from its letters, each
// 0..255, written in decimal and joined by '-'.
std::string acd_key(std::string_view folder);

// The files of a pack, by name as stored (`car.ini`, `power.lut`, ...), with the key taken off. Throws FormatError
// when the pack is cut short.
std::map<std::string, std::string> read_acd(ByteSpan pack, std::string_view key);

// A pack made of `files` with `key` (the inverse of read_acd; for tests).
Bytes write_acd(const std::map<std::string, std::string>& files, std::string_view key);

} // namespace openac::ac
