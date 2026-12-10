#pragma once
// A model written in the `.kn5` layout Kn5::parse reads (docs/formats/assetto_corsa.md "Models"): for the track packs'
// pieces (openac/stream/track_pack.h) and for tests that build their own models.

#include "openac/formats/ac/kn5.h"

namespace openac::ac {

// The whole model, version 6: its pictures (each Texture's data), materials and nodes. Its nodes must form one tree
// whose root is nodes[0], parents before their children.
Bytes write_kn5(const Kn5& m);

// Its materials alone, as the file has them after the pictures (their count first).
void write_kn5_materials(const std::vector<Kn5::Material>& materials, Bytes& out);
// The tree under nodes[root], as the file has it after the materials (Kn5::parse_nodes reads it back).
void write_kn5_nodes(const Kn5& m, size_t root, Bytes& out);

} // namespace openac::ac
