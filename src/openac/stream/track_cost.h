#pragma once
// What a track would cost a drive that reads it from its models (held whole): its pictures as the GPU would hold them,
// its meshes, how far they spread. Read from the models' headers alone: each picture's header, each mesh's counts and
// bounds, nothing decoded, the rest skipped. What decides whether a track wants its pack (docs/STREAMING.md "Which
// tracks want a pack").

#include "openac/base/types.h"

#include <string>
#include <vector>

namespace openac::stream {

// One model's.
struct ModelCost {
    std::string file;
    u64 bytes = 0;        // the file's size
    bool readable = true; // false: not a model this reads (an encrypted one, cut short); the rest is what was read
    std::string why;      // when not readable
    struct Picture {
        std::string name;
        u64 size = 0;    // its file's bytes as stored
        u32 width = 0, height = 0;
        bool known = false; // its size read from its header (DDS, PNG, JPEG)
    };
    std::vector<Picture> pictures;
    u64 meshes = 0, vertices = 0, triangles = 0;
    u64 far_triangles = 0; // of the meshes drawn with no draw distance, or one of 2 km or more: drawn from anywhere
    // The meshes' bounds across the ground (x, z) in the track's frame, from their spheres' centers; min > max: none.
    float min_x = 1e30f, max_x = -1e30f, min_z = 1e30f, max_z = -1e30f;
    // Its physical meshes' (the ground driven on: named 1ROAD, 2GRASS, ...), from their spheres (radii taken to 500 m
    // at most: one huge plane under a whole map is not what is driven on).
    float ground_min_x = 1e30f, ground_max_x = -1e30f, ground_min_z = 1e30f, ground_max_z = -1e30f;
};

// Reads `file`'s headers; `position` is where the layout places it ([MODEL_n] POSITION).
ModelCost model_cost(const std::string& file, const float position[3] = nullptr);

// One layout's: the models it is drawn from, their pictures counted once by name and size.
struct LayoutCost {
    std::string layout; // "" a track of one
    std::vector<ModelCost> models;
    u64 file_bytes = 0, pictures = 0, picture_file_bytes = 0, unknown_pictures = 0;
    u64 texels = 0; // the pictures', each halved until it fits the size asked for
    u64 meshes = 0, vertices = 0, triangles = 0;
    u64 far_triangles = 0; // ModelCost::far_triangles
    float width = 0, depth = 0;               // meters across x and z, every mesh (far scenery too)
    float ground_width = 0, ground_depth = 0; // the ground driven on
    bool readable = true;       // every model read
    // As a GPU holds them with their mips: RGBA (a PC's pictures decoded, and the Quest's from models) and ASTC 4x4
    // (a headset's pack).
    u64 rgba_bytes() const { return texels * 4 * 4 / 3; }
    u64 astc_bytes() const { return texels * 4 / 3; }
    // Its meshes as a GPU holds them: 44-byte vertices and 16-bit indices (as the model stores them).
    u64 mesh_bytes() const { return vertices * 44 + triangles * 6; }
};

// Every layout of the track at `root` (tracks of one layout: one, named ""). `max_picture`: pictures counted halved until
// neither side is larger (a drive's --max-picture); 0 as they are.
std::vector<LayoutCost> track_cost(const std::string& root, int max_picture = 0);

} // namespace openac::stream
