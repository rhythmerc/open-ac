#pragma once

// An Assetto Corsa model (Kn5) as the engine's scene::Model: one mesh of every visible mesh node, its vertices in the
// model's frame, a primitive per material, the materials' diffuse pictures as textures.

#include "openac/formats/ac/kn5.h"
#include "openac/formats/ac/picture.h"
#include "openac/render/surface.h"
#include "scene/model.h"

#include <functional>
#include <map>
#include <optional>
#include <string_view>
#include <string>
#include <vector>

namespace openac::ac {

struct Kn5ModelOptions {
    u32 max_picture = 2048;        // textures halved until neither side is over this
    const std::vector<bool>* take = nullptr; // the nodes to take (Kn5::nodes' order); null: all active ones
    // Pictures that replace the model's own of the same file name (a skin's folder), by lower-case name.
    const std::map<std::string, Bytes>* replace = nullptr;
    const Kn5* pictures = nullptr; // another model holding the pictures this one names (a car's first level); null: itself
    bool texels = true;            // false: the textures named only, their pictures not read
    // With texels false: a picture the model names is taken even when its data was not read (a track pack's cell, its
    // pictures loaded apart: openac/stream/track_pack.h).
    bool unread = false;
    // A picture neither the model nor `pictures` holds, by lower-case name (a model a CSP config inserts: its track's,
    // docs/CSP_CONFIGS.md); none: left out with a note.
    std::function<std::optional<Picture>(const std::string&)> more_pictures;
};

// `notes` gets a line for each part left out (skinned meshes, pictures that cannot be read). `surfaces`, when given, gets
// one entry per mesh of the model (its node's shadow flag and its material's detail pictures, which are then read into
// the model's textures too; docs/formats/assetto_corsa.md "Materials").
gt3r::scene::Model kn5_model(const Kn5& m, const Kn5ModelOptions& opt, std::vector<std::string>& notes,
                             std::vector<render::MeshSurface>* surfaces = nullptr);

// Its thin parts' triangles moved to the end of its indices (each part: triangles joined by their corners' places; thin:
// a rod, under 0.75 m of spread across and 8 times that along (5 m at least), leaning 10 to 70 degrees: a bridge's
// stay), the rest in
// their order; returns how many indices they are (render::MeshSurface::thin_tail).
gt3r::u32 thin_parts_last(gt3r::scene::Mesh& mesh);
// Whether a mesh's thin parts are sorted last (kn5_model): those on a list of a few tracks' meshes by name.
bool thin_listed(std::string_view mesh);

// The active nodes: a node and its children are taken while every node above them is active.
std::vector<bool> active_nodes(const Kn5& m);

} // namespace openac::ac
