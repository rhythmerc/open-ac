#pragma once
// What the forward renderer draws of a mesh beyond scene::Mesh: whether it casts the sun's shadow, and the pictures its
// material layers over the base picture (scene::Primitive::texture). One per mesh, in scene::Model::meshes' order (the
// order of gt3r::render::GpuModel::meshes()).

namespace openac::render {

struct MeshSurface {
    bool casts_shadows = true;
    bool in_shadow_mesh = false; // its model's shadow mesh has it (render/shadow_mesh.h): that one casts for it
    float shadow_ref = -1;     // the alpha its shadow's pixels must pass; below 0: the same as the mesh's own
    bool takes_shadows = true; // false: the sun lights it through whatever stands before it (AC's trees)
    // Drawn only from `lod_in` to `lod_out` metres away (the mesh's centre from the eyes, weighed by the view's FOV:
    // Views::lod_scale); lod_out 0: at any distance. A model's file gives each mesh a bounding sphere: AC measures from
    // its centre (lod_middle), and draws a mesh whose radius passes lod_out as far as the radius (lod_out raised to it).
    float lod_in = 0, lod_out = 0;
    bool drawn_at(float distance) const { return lod_out <= 0 || (distance >= lod_in && distance < lod_out); }
    // Where those distances are measured from, in the mesh's own frame, when not its box's middle: its file's sphere's
    // centre; a piece cut from a larger mesh, the whole mesh's (docs/STREAMING.md).
    bool lod_from = false;
    float lod_middle[3] = {};
    // Our own draw distances (render/draw_reach.h), a track's alone: lod_out as its file has it; measured: its box's half
    // sides, in the mesh's frame, and how far from its nearest point it is drawn (0: it has a stand-in farther off, and
    // swaps with it by lod_in and lod_out).
    float lod_file = 0;
    bool measured = false;
    float reach_half[3] = {}, reach = 0;
    // It lies on the ground (on the track's physical ground or facing up; a streamed piece: facing up), any draw distance:
    // the eyes' lights at low resolution then take the lights on the ground (ForwardRenderer::set_low_forms).
    bool ground_lit = false;
    // Its place in its track's models' order, 1 up (0: the order of the items and their meshes): pieces of a pack drawn
    // in many items keep the order of the meshes they were cut from where distances tie.
    unsigned order = 0;
    // The ground: a track's mesh lying on its physical ground (any surface of surfaces.ini but walls: the road, kerbs,
    // grass, sand ...) or facing mostly up (terrain with none). The mirrors keep its own draw distances.
    bool ground = false;
    // Its thin parts (ac::thin_parts_last: a bridge's stay): so many indices at the
    // end of its one primitive. Still in the world, they are drawn into the motion pass last and leave the depth there to
    // what is behind them (ForwardRenderer::draw_motion): the lights at low resolution are added up at that, not at a
    // wire across a texel of a bridge's tower (docs/LIGHTING.md).
    unsigned thin_tail = 0;
    // Cards of grass or bushes beside the track (a ksGrass material): left out while the renderer's grass is off
    // (ForwardRenderer::set_grass).
    bool grass = false;
    // Detail pictures (texture indices into the model's textures; -1 none). With a mask: the four details weighted by
    // the mask's red, green, blue and alpha at the mesh's UVs (their weights sum to 1), each tiled over the ground: at
    // the model's x and z in metres times its scale. Without one: detail[0] alone, at the mesh's UVs times scale[0].
    // Either way the base's colour is multiplied by them, then by `gain`; with a mask, the weighted details' alpha
    // times the base's and `gain` weighs the sun's specular.
    int mask = -1;
    int detail[4] = {-1, -1, -1, -1};
    float scale[4] = {1, 1, 1, 1};
    // With a mask: each detail tiled over the mesh's UVs instead, u times its `scale` and v times its `scale_v`.
    bool at_uvs = false;
    float scale_v[4] = {1, 1, 1, 1};
    // Without a mask: detail[0] is instead a picture of shades over the ground (grass), at the model's x and z in metres
    // times scale[0] and scale_v[0]: the base's colour times 1 + gain (it - 0.5).
    bool variation = false;
    float gain = 1;
    // A slot the material leaves empty (a detail, the detail normal map), read as black as the game does
    // (docs/formats/assetto_corsa.md).
    static constexpr int kBlack = -2;
    // With a mask, ksMultilayer_fresnel_nm's detail normal map (texture index or kBlack): at the mesh's UVs, u times
    // nm_scale[0] and v times nm_scale[1], a normal in the frame of the UVs (red along u, green along v, blue out)
    // in place of the mesh's.
    bool detail_normals = false;
    int detail_nm = kBlack;
    float nm_scale[2] = {1, 1};
    bool layered() const { return detail[0] != -1; }
    // The sun's specular weight by the view, in place of the material's: glare_c + glare_tarmac (1 - cos)^glare_exp at a
    // view `cos` from the normal, at most glare_max.
    bool glare = false;
    float glare_c = 0, glare_tarmac = 0, glare_exp = 5, glare_max = 0;
    // A picture of weights at the mesh's UVs (texture index; -1 none): red times the sun's specular, green times its
    // exponent, blue the reflection's weight (in place of the base picture's alpha).
    int maps = -1;
    // A picture its emission is multiplied by, at the mesh's UVs (texture index; -1 none: the emission over all of it):
    // its colour, or with emissive_red its red alone. emissive_plain: the emission is not also times the base picture.
    int emissive = -1;
    bool emissive_red = false, emissive_plain = false;
    // What is around mirrored in it: its share fresnel_c + (1 - fresnel_c) (1 - cos)^fresnel_exp at a view `cos` from
    // the normal, at most fresnel_max (at least fresnel_c; 0: no reflection); on an opaque mesh times the base
    // picture's alpha.
    float fresnel_c = 0, fresnel_exp = 5, fresnel_max = 0;
    // A car's mirror (its mirrors.ini): it shows what is behind, unlit (ForwardRenderer::draw_mirror), once that is
    // drawn.
    bool mirror = false;
    // A car's windscreen (render/windscreen.h): drawn again over itself with the rain's drops on it.
    bool windscreen = false;
    // Its plane, in the mesh's own frame (half_w 0: none): the middle of its glass, the way the glass faces, the
    // directions along its sides and their half-lengths.
    float mirror_centre[3] = {}, mirror_normal[3] = {}, mirror_right[3] = {}, mirror_up[3] = {};
    float mirror_half_w = 0, mirror_half_h = 0;
    // Drawn into the mirrors' own reflections (ForwardRenderer::draw_mirror, perspective); false for the cabin as seen
    // from inside, which a plainer stand-in takes the place of there.
    bool in_mirrors = true;
    // What rain does to it (render/wet.h): a road's (darker, glossier, mirroring), a rough ground's (grass, sand: darker)
    // or anything else's (a little darker, a little glossier). Layered: AC's multilayer shader with no name saying what
    // it is, which tracks use for their tarmac and for their terrain alike: a road where the ground under it is paved,
    // else (off the ground, or no ground to try) rough ground.
    enum class Wet : unsigned char { Plain, Road, Rough, Layered };
    Wet wet = Wet::Plain;
    // Its emission set each frame from outside (Lighting::glow_adjust: a track's material adjustment), by
    // its place in that list; -1: its material's own.
    int adjust = -1;
};

// Whether two meshes' surfaces are drawn alike, but for where they are drawn from (lod_in, lod_out, lod_from,
// lod_middle, lod_file, measured, reach_half, reach) and their order: pieces side by side drawn in one call (ForwardRenderer's joined draws). A field added
// to MeshSurface goes here too.
inline bool same_look(const MeshSurface& a, const MeshSurface& b) {
    auto same = [](const float* x, const float* y, int n) {
        for (int k = 0; k < n; ++k)
            if (x[k] != y[k]) return false;
        return true;
    };
    auto same_int = [](const int* x, const int* y, int n) {
        for (int k = 0; k < n; ++k)
            if (x[k] != y[k]) return false;
        return true;
    };
    return a.casts_shadows == b.casts_shadows && a.shadow_ref == b.shadow_ref && a.takes_shadows == b.takes_shadows && a.ground == b.ground &&
           a.grass == b.grass && a.mask == b.mask && same_int(a.detail, b.detail, 4) && same(a.scale, b.scale, 4) && a.at_uvs == b.at_uvs &&
           same(a.scale_v, b.scale_v, 4) && a.detail_normals == b.detail_normals && a.detail_nm == b.detail_nm &&
           same(a.nm_scale, b.nm_scale, 2) && a.variation == b.variation && a.gain == b.gain && a.glare == b.glare && a.glare_c == b.glare_c &&
           a.glare_tarmac == b.glare_tarmac && a.glare_exp == b.glare_exp && a.glare_max == b.glare_max && a.maps == b.maps &&
           a.emissive == b.emissive && a.emissive_red == b.emissive_red && a.emissive_plain == b.emissive_plain && a.fresnel_c == b.fresnel_c &&
           a.fresnel_exp == b.fresnel_exp && a.fresnel_max == b.fresnel_max && !a.mirror && !b.mirror && !a.windscreen && !b.windscreen &&
           a.in_mirrors == b.in_mirrors && a.wet == b.wet && a.adjust == b.adjust && a.ground_lit == b.ground_lit;
}
// (Grows when MeshSurface does: a reminder to add its new field to same_look. thin_tail is not of its look: the eyes draw
// a joined run whole, the motion pass each mesh's own ranges.)
static_assert(sizeof(MeshSurface) == 272, "a field added to MeshSurface: add it to same_look");

} // namespace openac::render
