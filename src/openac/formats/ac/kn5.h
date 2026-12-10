#pragma once

// An Assetto Corsa model (`.kn5`): its pictures, its materials and a tree of nodes, some of them meshes.
// docs/formats/assetto_corsa.md "Models".

#include "openac/base/types.h"

#include <array>
#include <map>
#include <string>
#include <vector>

namespace openac::ac {

struct Kn5 {
    struct Texture {
        std::string name;
        Bytes data; // the picture's file as stored: DDS, PNG or JPEG
        size_t offset = 0, size = 0; // where that file is in the model's (read with or without the pictures)
    };
    struct Material {
        std::string name, shader;   // shader: ksPerPixel, ksPerPixelReflection, ksWindscreen, ...
        u8 blend = 0;               // 0 opaque, 1 alpha blended, 2 alpha to coverage
        bool alpha_tested = false;
        u32 depth_mode = 0;
        std::map<std::string, std::array<float, 4>> values; // its shader's numbers by name (ksDiffuse, ...): the first
                                                            // lane the number; a color's or a pair's lanes in the rest
        std::map<std::string, std::string> textures;        // slot (txDiffuse, txNormal, ...) -> a texture's name
        float value(const std::string& key, float otherwise) const {
            const auto it = values.find(key);
            return it == values.end() ? otherwise : it->second[0];
        }
    };
    struct Vertex {
        float pos[3], normal[3], uv[2], tangent[3];
    };
    struct Node {
        enum Kind : u32 { Transform = 1, Mesh = 2, SkinnedMesh = 3 };
        Kind kind = Transform;
        std::string name;
        int parent = -1;                        // index into nodes, -1 for the root
        bool active = true;
        std::array<float, 16> matrix{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}; // Transform: row vectors, the
                                                                                       // place in 12..14
        // Mesh, SkinnedMesh: in the frame of its parent.
        bool casts_shadows = true, visible = true, transparent = false, renderable = true;
        std::vector<Vertex> vertices;
        std::vector<u16> indices; // triangles
        u32 material = 0, layer = 0;
        float lod_in = 0, lod_out = 0;
        std::array<float, 4> sphere{}; // its bounding sphere: center, radius
        // SkinnedMesh: the bones' node names and matrices (row vectors), and each vertex's four weights and bone numbers.
        std::vector<std::string> bones;
        std::vector<std::array<float, 16>> bone_matrices;
        std::vector<std::array<float, 8>> skin; // per vertex: weights[4], bones[4]
    };
    u32 version = 0;
    std::vector<Texture> textures;
    std::vector<Material> materials;
    std::vector<Node> nodes; // depth first, parents before their children

    // Throws FormatError. `pictures` false: the textures' names only (their data left empty).
    static Kn5 parse(ByteSpan file, bool pictures = true);
    static bool looks_like(ByteSpan file);
    // A tree of nodes alone, as a model's file has it after its materials, added to `into.nodes` under `parent` (its
    // meshes' materials numbered in `into.materials`). Throws FormatError.
    static void parse_nodes(ByteSpan data, Kn5& into, int parent = -1);

    // A node's matrix composed with its parents' (row vectors: a point p maps to p x world).
    std::array<float, 16> world(int node) const;
    int find(const std::string& name) const; // the first node of that name, -1 none
};

} // namespace openac::ac
