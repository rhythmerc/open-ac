#pragma once

// The driver at a car's wheel: the game's driver models (content/driver/<name>.kn5) posed in the car by its
// `driver_base_pos.knh`, the model named by its data's `driver3d.ini` [MODEL] NAME. docs/formats/assetto_corsa.md
// "The driver".

#include "openac/formats/ac/kn5.h"

#include <array>
#include <map>
#include <string>

namespace openac::ac {

// A `.knh`: a tree of nodes, each a name, its matrix (row vectors, as a kn5 transform's) and its children. By name, the
// first of each. Throws FormatError.
std::map<std::string, std::array<float, 16>> parse_knh(ByteSpan file);

// A `.ksanim` (a car's animations folder): each node it moves, by name, at one of its frames (`at` 0..1 of the way through
// them, the nearest; 0.5 the middle). Version 1: a matrix a frame; version 2: a rotation (quaternion x, y, z, w), a
// place and a scale. Throws FormatError.
std::map<std::string, std::array<float, 16>> ksanim_frame(ByteSpan file, double at);

// `driver` with each of its transform nodes named in `pose` given the pose's matrix: its meshes then stand as the driver
// sits in that car. Without its pictures' data (their names kept).
Kn5 posed_driver(const Kn5& driver, const std::map<std::string, std::array<float, 16>>& pose);

} // namespace openac::ac
