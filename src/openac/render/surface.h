#pragma once
// What the forward renderer draws of a mesh beyond scene::Mesh: whether it casts the sun's shadow, and the pictures its
// material layers over the base picture (scene::Primitive::texture). One per mesh, in scene::Model::meshes' order (the
// order of gt3r::render::GpuModel::meshes()).

namespace openac::render {

struct MeshSurface {
    bool casts_shadows = true;
    // Drawn only from `lod_in` to `lod_out` metres away (the mesh's centre from the eyes); lod_out 0: at any distance.
    float lod_in = 0, lod_out = 0;
    bool drawn_at(float distance) const { return lod_out <= 0 || (distance >= lod_in && distance < lod_out); }
    // The ground: a track's mesh lying on its physical ground (any surface of surfaces.ini but walls: the road, kerbs,
    // grass, sand ...) or facing mostly up (terrain with none). The mirrors keep its own draw distances.
    bool ground = false;
    // Detail pictures (texture indices into the model's textures; -1 none). With a mask: the four details weighted by
    // the mask's red, green, blue and alpha at the mesh's UVs (their weights sum to 1), each tiled over the ground: at
    // the model's x and z in metres times its scale. Without one: detail[0] alone, at the mesh's UVs times scale[0].
    // Either way the base's colour is multiplied by them, then by `gain`; with a mask, the weighted details' alpha
    // weighs the sun's specular.
    int mask = -1;
    int detail[4] = {-1, -1, -1, -1};
    float scale[4] = {1, 1, 1, 1};
    float gain = 1;
    bool layered() const { return detail[0] >= 0; }
    // A picture of weights at the mesh's UVs (texture index; -1 none): red times the sun's specular, green times its
    // exponent, blue the reflection's weight (in place of the base picture's alpha).
    int maps = -1;
    // What is around mirrored in it: its share fresnel_c + (1 - fresnel_c) (1 - cos)^fresnel_exp at a view `cos` from
    // the normal, at most fresnel_max (at least fresnel_c; 0: no reflection); on an opaque mesh times the base
    // picture's alpha.
    float fresnel_c = 0, fresnel_exp = 5, fresnel_max = 0;
    // A car's mirror (its mirrors.ini): it shows what is behind, unlit (ForwardRenderer::draw_mirror), once that is
    // drawn.
    bool mirror = false;
    // Its plane, in the mesh's own frame (half_w 0: none): the middle of its glass, the way the glass faces, the
    // directions along its sides and their half-lengths.
    float mirror_centre[3] = {}, mirror_normal[3] = {}, mirror_right[3] = {}, mirror_up[3] = {};
    float mirror_half_w = 0, mirror_half_h = 0;
    // Drawn into the mirrors' own reflections (ForwardRenderer::draw_mirror, perspective); false for the cabin as seen
    // from inside, which a plainer stand-in takes the place of there.
    bool in_mirrors = true;
};

} // namespace openac::render
