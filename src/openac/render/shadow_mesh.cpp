#include "openac/render/shadow_mesh.h"

#include <meshoptimizer.h>

#include <algorithm>

namespace openac::render {

gt3r::scene::Mesh shadow_mesh(const gt3r::scene::Model& model, std::vector<MeshSurface>& surfaces, float moves) {
    using gt3r::u32;
    gt3r::scene::Mesh out;
    out.name = "shadow", out.lod = kShadowMeshLod;
    for (size_t mi = 0; mi < model.meshes.size() && mi < surfaces.size(); ++mi) {
        const gt3r::scene::Mesh& mesh = model.meshes[mi];
        MeshSurface& s = surfaces[mi];
        if (mesh.lod != 0 || mesh.vertices.empty() || !s.casts_shadows || s.grass || s.lod_in > 0 || s.lod_out > 0) continue;
        if (std::any_of(mesh.primitives.begin(), mesh.primitives.end(),
                        [](const gt3r::scene::Primitive& p) { return (p.flags & (gt3r::scene::kAlphaBlend | gt3r::scene::kAlphaTest)) != 0; }))
            continue;
        // Its vertices where they stand in the model, those at one place as one.
        std::vector<gt3r::scene::Vertex> at(mesh.vertices.size());
        const auto& t = mesh.transform; // column-major
        for (size_t v = 0; v < at.size(); ++v)
            for (size_t k = 0; k < 3; ++k)
                at[v].pos[k] = t[k] * mesh.vertices[v].pos[0] + t[4 + k] * mesh.vertices[v].pos[1] + t[8 + k] * mesh.vertices[v].pos[2] + t[12 + k];
        std::vector<u32> ix;
        for (const gt3r::scene::Primitive& p : mesh.primitives)
            ix.insert(ix.end(), mesh.indices.begin() + p.first_index, mesh.indices.begin() + p.first_index + p.index_count);
        s.in_shadow_mesh = true;
        if (ix.empty()) continue;
        std::vector<u32> welded(at.size());
        const size_t places = meshopt_generateVertexRemap(welded.data(), nullptr, at.size(), at.data(), at.size(), sizeof(at[0]));
        meshopt_remapIndexBuffer(ix.data(), ix.data(), ix.size(), welded.data());
        meshopt_remapVertexBuffer(at.data(), at.data(), at.size(), sizeof(at[0]), welded.data());
        std::vector<u32> less(ix.size());
        less.resize(meshopt_simplify(less.data(), ix.data(), ix.size(), &at[0].pos[0], places, sizeof(at[0]), 0, moves,
                                     meshopt_SimplifyErrorAbsolute | meshopt_SimplifyPrune, nullptr));
        const u32 base = u32(out.vertices.size());
        out.vertices.resize(base + places);
        out.vertices.resize(base + meshopt_optimizeVertexFetch(out.vertices.data() + base, less.data(), less.size(), at.data(), places, sizeof(at[0])));
        for (const u32 i : less) out.indices.push_back(base + i);
    }
    if (!out.indices.empty()) {
        gt3r::scene::Primitive p;
        p.index_count = u32(out.indices.size());
        out.primitives = {p};
    }
    return out;
}

} // namespace openac::render
