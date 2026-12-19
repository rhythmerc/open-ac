#version 450
#extension GL_GOOGLE_include_directive : require
// The forward renderer's fragment shader (render/forward.h). The texture times the vertex colour (and times its
// material's detail pictures, render/surface.h), lit by one sun (diffuse and Blinn-Phong specular, both dimmed by its
// shadow maps) and an ambient light (another where the vertex's own car hides the sky; all of it on what faces up, half on what faces down), weighted by the material's own numbers, plus its
// emission (the picture's own colour times it: a lit dial shows its markings; and times an emissive picture's); a material with a
// fresnel reflection (render/surface.h) adds what is around it mirrored about its normal (the reflection map, a cube
// of the track drawn around the car; before it is drawn, the sky: sky.glsl), more of it the more glancing the view;
// then the fog towards the fog's colour with the depth. An opaque mesh writes alpha 1 (or maps.w): its picture's alpha is a
// mask for other uses (a car's paint keeps its reflection weight there). Lit in display space, as AC draws without its
// post-processing: the pictures' values as stored, the result written as it is (raised to the power 2.2 for a target
// that encodes sRGB itself, which takes it back); or in linear light (the pictures decoded, the result encoded for the
// target). CUTOUT: alpha-tested and blended meshes, whose pixels at or below the
// threshold are discarded; opaque meshes are drawn without it, so the GPU can reject hidden pixels before shading them.
// A mirror shows its picture (render/forward.h draw_mirror) in place of the texture, with no light of its own. Colours and lighting are worked in half
// precision (mediump: twice as fast on mobile GPUs); positions, texture coordinates and the shadow maps' in full.
// The lights (add_lights) in three forms, the renderer choosing one a pass (render/forward.h EyeLights): each pixel
// adding up its tile's (as built, and the mirrors' and the reflection map's); LIGHTS_LOW: taken from the lights at low
// resolution alone; NO_LIGHTS: none (a frame without lights). The two others leave out the code they do not run: the
// shader the smaller, the more of it the GPU keeps running at once (on the Quest 3, 6 ms of the eyes' 22 at 1.25 for
// the lights at low resolution, as it waits on its pictures). LIGHTS_LOW's own code is written for the fewest waits
// and registers (add_lights; docs/LIGHTING.md "Lights at low resolution", its cost in the eyes). RIPPLES (with any of
// the eyes' forms but DRAW_LIGHTS and CUTOUT): a wet road's opaque meshes while rain lands on them, past the splashes
// about the eyes (rain_landing): a form of its own, so no other mesh holds its code or its registers.

#define NM_RED -1.0
layout(location = 0) in mediump vec3 v_normal;
layout(location = 1) in vec2 v_uv;
layout(location = 2) in mediump vec4 v_color;
layout(location = 4) in vec3 v_world;
layout(location = 5) in vec3 v_model_light; // xy: across the ground in the model's own frame (forward.vert); z: the light the clouds let through
#define v_model v_model_light.xy
layout(location = 6) in mediump vec3 v_bent;
layout(location = 7) flat in int v_view;

layout(set = 2, binding = 0) uniform mediump sampler2D u_texture;
layout(set = 2, binding = 1) uniform mediump sampler2D u_mask; // the details' weights, or the material's txMaps
layout(set = 2, binding = 2) uniform mediump sampler2D u_detail_r;
layout(set = 2, binding = 3) uniform mediump sampler2D u_detail_g;
layout(set = 2, binding = 4) uniform mediump sampler2D u_detail_b;
layout(set = 2, binding = 5) uniform mediump sampler2D u_detail_a;
layout(set = 2, binding = 6) uniform sampler2DArrayShadow u_shadow; // a layer per cascade
layout(set = 2, binding = 7) uniform mediump samplerCube u_reflection; // the track around the car, as drawn
layout(set = 2, binding = 8) uniform mediump sampler2DArray u_mirror;  // a mirror's picture: a layer an eye, or one; on a
                                                                        // wet road (puddle_at.z > 0), the puddles' map

layout(set = 3, binding = 0) uniform FragmentUniforms {
    vec4 sun;      // xyz: towards the sun (world, unit); w: its strength
    vec4 ambient;  // rgb: the ambient light
    vec4 material; // x ambient, y diffuse, z specular weights; w specular exponent
    vec4 emission; // rgb: emitted light; w: alpha test threshold (< 0: none)
    vec4 target;   // x: the power the lit colour is raised to as it is written; y: 1 when the mesh is blended (else its
                   // alpha is a mask); z: 1 when the target has several samples and an alpha-tested mesh's alpha is its
                   // pixels' cover; w: 1 when lit in linear light (the picture decoded)
    vec4 layers;   // x: 0 the texture alone, 1 times detail r at the UVs times scale.x, 2 times the four details weighed by
                   // the mask, each at the model's x and z (metres) times its scale, their alpha times the texture's and the gain the specular's weight,
                   // 3 the same with each at the UVs times its scale and scale_v, 4 times 1 + gain (detail r - 0.5) at
                   // the model's x and z times scale.x and scale_v.x; y: gain; z: 0; w: the reflection map's side once it is drawn (else 0: the sky's
                   // colours; -1: those alone for good, none under the horizon)
    vec4 scale;    // the details' multipliers (r, g, b, a)
    vec4 sun_color; // rgb: the sun's colour (times sun.w); w: added to the pictures' mip level (0; below: sharper)
    vec4 horizon;  // rgb: the sky's colour at the horizon (display space); w: the most of the fog's share (0: none)
    vec4 overhead; // rgb: the sky's colour straight up (display space); w: the fog's distance, metres
    vec4 fog;      // rgb: the fog's colour; w: 1 when it thickens with the distance, 0 with the depth along the view
    vec4 fresnel;  // the reflection's share: x + (1 - x) (1 - n.v)^y, at most z (z 0: none); w: 1 when the picture's
                   // alpha weighs it (an opaque mesh's mask), 0 nothing
    vec4 maps;     // x: 1 when u_mask holds the material's txMaps at the UVs: red times the specular, green times its
                   // exponent, blue the reflection's weight (in place of the picture's alpha); y: a mirror, its picture
                   // (u_mirror) in place of the texture: 1 at the UVs, 2 where the point falls in mirror_vp; z: its
                   // layer (< 0: the eye drawn's); w: the alpha an opaque mesh writes (1; for
                   // render/temporal.h a moving item's 0; in a mirror's
                   // picture, alpha-tested meshes' too, the depth with 2, a moving item's -1)
    vec4 sky_sun;     // rgb: the sun's colour in the sky (display space); w: 1 when the mesh takes no shadows
    vec4 sky_ambient; // rgb: the ambient light's in the sky (display space); w: the share of the sky the fog hides
    vec4 scale_v;     // layers.x 3: the details' multipliers along v; layers.x 2 with z 1: u_detail_nm at the UVs times xy
    vec4 glare;       // the specular's weight by the view, added to material.z: x + w (1 - n.v)^y, at most z (z 0: none)
    vec4 emissive;    // x: the emission times u_detail_a at the UVs: 1 its colour, 2 its red (0: not); y: 1 when the
                      // emission is not times the picture; z: above 0.5 when the emission is of a brightness past the
                      // display's (a CSP config's): its brightest channel held to z (1; in the reflection map, more:
                      // Lighting::car_glints), the others in proportion, so it keeps its hue;
                      // w: 1 on a car (moving or travelling), which takes no light from the lights on the ground
    vec4 lights;      // the lights' grid (render/lights.h): xy its corner's x and z, z a tile's side, w tiles a side (0: no lights)
    vec4 water;       // a wet road's water (render/wet.h), whatever weighs the material's own (its txMaps, its details' or
                      // picture's alpha): x its mirror over the material's, 0.02 + 0.98 (1 - n.v)^5 at most x (0: none);
                      // y the least weight of the specular (the sun's and the lights'; 0: none); z: 1 to add the lamps
                      // it mirrors (u_wet_lamps) at its share
    vec4 puddle_at;   // puddles (render/wet.h PuddleShading; docs/RAIN.md "Puddles"), their map in u_mirror's layer 0 (r: the
                      // road's height from w, g: the water's depth there, mm; layer 1 the pavement's hollows, mm, a tile of
                      // 16 m repeated over the world, mipmapped): xy its corner (world x and z), z one over
                      // its side, metres (0: none), w the height its heights are from (world y)
    vec4 puddle_by;   // x: the water's depth past which it stands; y: past which its film is whole (below it, damp); z:
                      // damp, the water's mirror, its specular's least weight and the exponent times this; w: damp, the colour
                      // times this
    vec4 puddle_look; // standing water: x the colour times this; y its exponent; z its mirror at most; w its specular's
                      // least weight
    vec4 car;         // a car's (docs/LIGHTING.md "Lamps on cars", docs/RAIN.md "Wet cars"): x the lamps' glints' exponent
                      // at most (1: none), the material's own squared times 1.6 below it; y their weight (0: none); z
                      // wet, its colour times 1 - z (the sky it sees)^2; w 0
    vec4 cabin;       // rgb: the ambient light where the car itself hides all the sky (Lighting::cabin_ambient,
                      // cabin_bounce; `ambient` where it hides none)
    vec4 haze;        // rgb: the haze's colour towards the sun (display space); w: how far it goes to it (0: not)
    vec4 haze_way;    // xyz: towards the sun (world, unit)
    vec4 window;      // a window of the track's (docs/LIGHTING.md "Windows"): w 0 its reflection looked up as everything's; below 0
                      // by its direction alone; above 0 in a map of its own (u_reflection), drawn from xyz (world), what it
                      // shows first taken as w metres off
#ifdef RIPPLES
    vec4 glints;      // rain landing on a wet road, with the puddles (Lighting::Landing; docs/RAIN.md "Rain landing on the
                      // road far off"): x the drops a square metre holds at once (0: none); y the time in their lives
                      // (seconds over a life); z a splash's light, m^2 of white facing the lamp; w the finest cells, metres
    vec4 ripples;     // x: the eyes' distance (metres) inside which the splashes about them (shaders/splash.*) stand for the
                      // rain landing (0: none), faded out over the next 3 m; y a ripple's tilt at most; z its crest's radius
                      // at most, metres; w the share of a drop's life it splashes
#endif
#ifdef CARS
    vec4 coat;        // what mirrors light in a car's material (docs/LIGHTING.md "Car paint"): x 0 as AC draws it, 1 a
                      // lacquer's clear coat, 2 metal, 3 glass; y the coat's and the glass's share met square on; z its
                      // weight; w its gloss at least (wet)
    vec4 coat_light;  // x the sun's glint's strength; y the lamps' broad highlight, times this; z the brightness past which
                      // highlights bend to white (1: cut off); w how far a glint widens where the surface turns in a pixel
    vec4 coat_from;   // xyz the player's car's middle (world), which the reflection is drawn about; w 1 to look it up from
                      // the point itself
    vec4 coat_sharp;  // x the sharpest mirror's exponent, y the sun's glint's; z what is around, as bright as it is shown times this
#endif
};

// The lights besides the sun (render/lights.h LightGrid): five vec4s a light, and the grid's tiles, each a word
// (count << 24 | where its list starts after the tiles), then the lists.
layout(std430, set = 2, binding = 17) readonly buffer LightData { uvec4 light_data[]; }; // render::LightGrid::data
layout(std430, set = 2, binding = 18) readonly buffer LightTiles { uint light_tiles[]; };
// The lights at low resolution (light_low.frag; ShadowUniforms low_take.x 1), a layer an eye: their colour and specular
// weight; their directions and the rest (each times their brightness); and the depth they were added up at (decoded).
// With LOW_TOP, the light that gives the texel the most is left out of the first two, and the depth's y is that
// light, plus 1 (0: none), which each pixel adds up itself.
layout(set = 2, binding = 9) uniform mediump sampler2DArray u_low_lit;
layout(set = 2, binding = 10) uniform mediump sampler2DArray u_low_towards;
layout(set = 2, binding = 11) uniform highp sampler2DArray u_low_depth;
// The lights on the ground (render/forward.h set_ground_lights): maps over the world's x and z about the eyes, a layer a
// level, each level twice the last's side: the lights as the low resolution's (their colour and specular weight; their
// one direction and the rest), added up on the ground's top surface, and that surface's height (from the level's
// ShadowUniforms ground_level w).
layout(set = 2, binding = 12) uniform mediump sampler2DArray u_ground_lit;
layout(set = 2, binding = 13) uniform mediump sampler2DArray u_ground_towards;
layout(set = 2, binding = 14) uniform highp sampler2DArray u_ground_height;
// The lamps a wet road mirrors (render/wet_lamps.h): their highlights on water towards the eyes, by the direction
// mirrored (the upper half of the sphere folded as an octahedron's onto the square); one layer.
layout(set = 2, binding = 15) uniform mediump sampler2D u_detail_nm; // layers.x 2 with scale_v.z 1: the detail normal map
// The lamps a wet road mirrors (render/wet_lamps.h): a storage image (read by hand, filtered between its 4 texels), so
// the shader keeps to SDL's 16 samplers a stage.
layout(set = 2, binding = 16, rgba16f) uniform readonly mediump image2DArray u_wet_lamps;
mediump vec3 wet_lamp(vec2 at) {
    const ivec2 n = imageSize(u_wet_lamps).xy;
    const vec2 p = at * vec2(n) - 0.5, f = fract(p);
    const ivec2 a = clamp(ivec2(floor(p)), ivec2(0), n - 1), b = min(a + 1, n - 1);
    const mediump vec3 c00 = imageLoad(u_wet_lamps, ivec3(a.x, a.y, 0)).rgb, c10 = imageLoad(u_wet_lamps, ivec3(b.x, a.y, 0)).rgb;
    const mediump vec3 c01 = imageLoad(u_wet_lamps, ivec3(a.x, b.y, 0)).rgb, c11 = imageLoad(u_wet_lamps, ivec3(b.x, b.y, 0)).rgb;
    return mix(mix(c00, c10, f.x), mix(c01, c11, f.x), f.y);
}

layout(set = 3, binding = 1) uniform ShadowUniforms {
    mat4 shadow_vp[5]; // world -> each layer's map (x, y -1..1, depth 0..1 from the sun's side)
    vec4 shadow_texel; // each layer's texel, metres (the first four's)
    vec4 shadow;       // x: the track's cascades (0: no shadows); y: 1 / the map's size; z, w: faded out from z to w
                       // metres away
    vec4 moving;       // x: the layer of the moving models' map (the car's), -1 none
    vec4 travelling;   // x: the layer of the travelling models' map (other cars'), -1 none; y: its texel, metres; faded out
                       // from z to w metres away
    vec4 eye_at[2];    // the pass's eyes (world), each view's
    vec4 low;          // the lights at low resolution: xy one over the size the eyes are drawn at (pixels); zw their size
    vec4 low_take;     // x: 1 when the lights are taken from them (else each pixel adds up its tile's); y: the eyes' pixels
                       // a texel of theirs spans, times 1.5 (x 0: the most of its tile's lights a pixel takes, 0 all: a
                       // mirror's); w: 1 when the light is the moon's (its shadows read once)
    vec4 ground;       // the lights on the ground: x their levels (0: none); y one over level 0's half side; zw the
                       // levels' middle (world x and z)
    vec4 ground_level[6]; // each level's: xy its corner (world x and z), z one over its side, w the height its map's is from
    vec4 ground_more;  // x: metres a pixel may be off the ground's height beyond a level's slack and still take them;
                       // y: the metres from a map's height of 0 to 1 (its w the base); z: 1, or -1 where the maps' rows
                       // run against the world's z (+-2: and its columns against x); w: 1 to tint the pixels that take them
    vec4 cube_at[6];   // the reflection's faces (+x -x +y -y +z -z): where the car is now from where each was drawn;
                       // [0].w the radius of the sphere what they show is taken as on, metres (0: looked up as drawn)
};

#ifdef DRAW_LIGHTS
// DRAW_LIGHTS (an experiment, `--lights-draw <n>`): the lights the draw's mesh is reached by, brightest near the eyes
// first (render/forward.h set_lights_draw), as uniforms: the same three uvec4s a light as LightData's.
layout(set = 3, binding = 3) uniform DrawLights {
    uvec4 draw_count; // x: the lights listed
    uvec4 draw_light[16 * 3];
};
#endif

// A mirror's own reflection (maps.y 2): world -> its picture's clip space, per layer.
layout(set = 3, binding = 2) uniform MirrorUniforms {
    mat4 mirror_vp[2];
};

layout(location = 0) out vec4 o_color;

#include "sky.glsl"

// From the pixel's place to the eye that sees it.
vec3 to_eye() { return eye_at[v_view].xyz - v_world; }

// One layer's light at a point (its map's x, y in uv, depth in z): four bilinear comparisons half a texel apart, a 3 x 3
// texel footprint.
float filtered(int layer, vec3 c) {
    // The moon's (night, which AC does not draw): one bilinear comparison, its dim light's edge less seen.
    if (low_take.w > 0.5) return texture(u_shadow, vec4(c.xy, float(layer), c.z));
    const float h = 0.5 * shadow.y;
    float lit = texture(u_shadow, vec4(c.xy + vec2(-h, -h), float(layer), c.z));
    lit += texture(u_shadow, vec4(c.xy + vec2(h, -h), float(layer), c.z));
    lit += texture(u_shadow, vec4(c.xy + vec2(-h, h), float(layer), c.z));
    lit += texture(u_shadow, vec4(c.xy + vec2(h, h), float(layer), c.z));
    return lit * 0.25;
}

// The same over a 4 x 4 texel footprint, each texel weighted by a tent two texels each way from the point (its centre's
// distance, both axes): four bilinear comparisons, each placed between two texels so its two weights are the tent's and
// weighted by their sum. The moving items' map, whose texels are a few millimetres and seen up close from the cabin, its
// edge softened over about a centimetre.
float filtered_wide(int layer, vec3 c) {
    if (low_take.w > 0.5) return texture(u_shadow, vec4(c.xy, float(layer), c.z)); // (the moon's: as filtered)
    const float size = 1.0 / shadow.y;
    const vec2 u = c.xy * size, b = floor(u + 0.5), s = u + 0.5 - b;
    const vec2 w0 = 3.0 - 2.0 * s, w1 = 1.0 + 2.0 * s;                 // each pair of texels' share, out of 4
    const vec2 o0 = (2.0 - s) / w0 - 1.5, o1 = s / w1 + 0.5;          // where between its two texels, from b
    float lit = w0.x * w0.y * texture(u_shadow, vec4((b + vec2(o0.x, o0.y)) * shadow.y, float(layer), c.z));
    lit += w1.x * w0.y * texture(u_shadow, vec4((b + vec2(o1.x, o0.y)) * shadow.y, float(layer), c.z));
    lit += w0.x * w1.y * texture(u_shadow, vec4((b + vec2(o0.x, o1.y)) * shadow.y, float(layer), c.z));
    lit += w1.x * w1.y * texture(u_shadow, vec4((b + vec2(o1.x, o1.y)) * shadow.y, float(layer), c.z));
    return lit * (1.0 / 16.0);
}

// The point in a layer's map, moved along its normal by a texel or two first (more where the surface turns from the
// sun), clear of the depths its own surface left there. False when the layer does not hold it.
bool in_layer(int layer, float texel, vec3 n, float ndotl, out vec3 c) {
    const vec3 p = v_world + n * (texel * (1.0 + 2.0 * (1.0 - ndotl)));
    const vec4 q = shadow_vp[layer] * vec4(p, 1.0);
    c = vec3(q.x * 0.5 + 0.5, 0.5 - q.y * 0.5, q.z);
    const float edge = 2.0 * shadow.y;
    return !(any(lessThan(c.xy, vec2(edge))) || any(greaterThan(c.xy, vec2(1.0 - edge))) || c.z > 1.0 || c.z < 0.0);
}

// How much of the sun reaches this point (0..1): the least of the moving and the travelling models' maps where they hold it and the first of
// the track's cascades that holds it. The moving map first: where it is all shadow (in a car, most of the cabin under its
// own roof) the cascades cannot change it and are not read.
float sunlight(vec3 n, float ndotl) {
    float lit = 1.0;
    vec3 c;
    const int m = int(moving.x);
    if (m >= 0 && in_layer(m, shadow_texel[m], n, ndotl, c)) lit = filtered_wide(m, c);
    if (lit <= 0.0) return lit;
    const int count = int(shadow.x);
    const float dist = length(to_eye());
    const int t = int(travelling.x);
    if (t >= 0 && dist < travelling.w && in_layer(t, travelling.y, n, ndotl, c))
        lit = min(lit, mix(filtered(t, c), 1.0, smoothstep(travelling.z, travelling.w, dist)));
    if (count > 0 && dist < shadow.w)
        for (int i = 0; i < count; ++i)
            if (in_layer(i, shadow_texel[i], n, ndotl, c)) {
                lit = min(lit, mix(filtered(i, c), 1.0, smoothstep(shadow.z, shadow.w, dist)));
                break;
            }
    return lit;
}

// Sums `v` over the 2 x 2 pixels shaded together: each one's neighbours' from the fine derivatives (all four must get
// here, none discarded before).
highp vec4 quad_sum(highp vec4 v) {
    const float sx = (int(gl_FragCoord.x) & 1) == 0 ? 1.0 : -1.0, sy = (int(gl_FragCoord.y) & 1) == 0 ? 1.0 : -1.0;
    const highp vec4 pair = 2.0 * v + sx * dFdxFine(v);
    return 2.0 * pair + sy * dFdyFine(pair);
}

#ifdef RIPPLES
// Four 32-bit hashes of four (Jarzynski and Olano's pcg4d, "Hash Functions for GPU Rendering", JCGT 2020).
uvec4 pcg4d(uvec4 v) {
    v = v * 1664525u + 1013904223u;
    v.x += v.y * v.w, v.y += v.z * v.x, v.z += v.x * v.y, v.w += v.y * v.z;
    v ^= v >> 16u;
    v.x += v.y * v.w, v.y += v.z * v.x, v.z += v.x * v.y, v.w += v.y * v.z;
    return v;
}

// Rain landing on a wet road (docs/RAIN.md "Rain landing on the road far off"): at `w` (metres, the road's plane turned
// as the puddles' hollows are), seen through the pixel's footprint (`jx`, `jy`: the metres a pixel spans across and up
// the screen). The road is cut into cells at least four times the longer side a pixel spans (glints.w, doubled as often
// as that takes; so a drop's crest and splash keep to its cell's pixels). Each cell takes a drop a life (glints.y) at a
// time, from a moment of its own, at a place hashed from the cell and the life (fixed in the world, so the same for
// both eyes); as often as glints.x drops a square metre at once makes (a cell holding more than one at once: one drop
// for all of them). Each drop:
// - throws up a splash for the first part of its life (ripples.w), catching the lamps' light whichever way it comes: a
//   Gaussian of its own size seen through the pixel's footprint (sigma 0.4 pixels), as bright as its light over the
//   road it covers, a few pixels near and a part of one far off, its sum the same (`glint`, of the lamps' light);
// - rings out over its life: a crest growing to ripples.z across as the square root of its age, tilting the water's
//   surface across it by up to ripples.y (`tilt`). Narrower than a pixel, the crest is drawn as wide as one, its tilt
//   less by how much wider to the power 0.75, the rest of its slopes taken as a rougher surface (`rough`) about it;
//   and across the road where the crests are finer than a pixel, the water as rough as their many slopes make it (a
//   light rain's and heavier: a crest's own; a drizzle's in proportion).
void rain_landing(vec2 w, vec2 jx, vec2 jy, out vec2 tilt, out float rough, out float glint) {
    tilt = vec2(0.0), rough = 0.0, glint = 0.0;
    const float span = sqrt(max(dot(jx, jx), dot(jy, jy)));
    const float level = max(ceil(log2(4.0 * span / glints.w)), 0.0), cell = glints.w * exp2(level);
    rough = (1.0 - min(0.008 / span, 1.0)) * min(glints.x * (1.0 / 60.0), 1.0);
    const vec2 id = floor(w / cell);
    // (Each cell's lives start at its own moment: the cells' phases a quasi-random sequence, not a hash.)
    const float cycle = glints.y + fract(dot(id, vec2(0.7548777, 0.5698403)));
    const float many = glints.x * cell * cell; // drops the cell holds at once
    const vec4 h = vec4(pcg4d(uvec4(ivec4(ivec2(id), int(floor(cycle)), int(level)))) >> 8u) * (1.0 / 16777216.0);
    if (h.x >= many) return;
    const float age = fract(cycle), more = max(many, 1.0);
    const vec2 d = w - (id + 0.3 + 0.4 * h.yz) * cell;
    const float splash = 1.0 - age / ripples.w;
    if (splash > 0.0) {
        const float s2 = 0.5 * 0.012 * 0.012; // (a splash's crown and drops: about 1.2 cm about where it struck)
        const float a = s2 + 0.16 * (jx.x * jx.x + jy.x * jy.x), b = 0.16 * (jx.x * jx.y + jy.x * jy.y),
                    c = s2 + 0.16 * (jx.y * jx.y + jy.y * jy.y);
        const float det = a * c - b * b;
        glint = glints.z * more * (0.3 + 1.4 * h.w) * splash * splash *
                exp(-0.5 * (c * d.x * d.x - 2.0 * b * d.x * d.y + a * d.y * d.y) / det) / (6.2831853 * sqrt(det));
    }
    const float r = length(d), wide = max(span, 0.008); // (a crest about 8 mm wide)
    const float x = (r - min(ripples.z * sqrt(age), 0.3 * cell)) / wide, crest = exp(-x * x);
    const float fade = sqrt(more) * (1.0 - age) * (1.0 - age), sharp = 0.008 / wide;
    tilt = d * (ripples.y * fade * pow(sharp, 0.75) * 2.33 * x * crest / max(r, 1e-4));
    rough += fade * (1.0 - sharp) * crest;
}
#endif

// How far apart in depth the lights at low resolution's texels about the pixel may be and still be taken as its
// surface: the depth's change across a texel of theirs, and 2%. Worked out before anything is discarded (the
// derivatives), for add_lights; where nothing is (LIGHTS_LOW's opaque meshes), add_lights works it out itself, so that
// it is not held through the material's code.
float low_slack = 0.0;
bool ground_shown = false; // (ShadowUniforms ground_more.w: the pixels that took the lights on the ground, tinted by level)
float ground_tint = 0.0;

// The lights of the pixel's tile at `p` facing `n`, seen along `v`: their diffuse light (render/lights.h light_at) and
// their highlights (Blinn-Phong at the material's `exponent`, times each light's weight); and their glints
// (`lamp_glints`: the same at `glint_exp`, for the caller to normalize and weigh as the material's mirror:
// docs/LIGHTING.md "Lamps on cars").
// Lights cast no shadows: where the vertex sees little sky (a cabin under its roof, render/sky_visibility.h), a light
// counts as far as its direction falls within the cone of sky it sees (as the reflection does below), and a part of
// it (kLightBounce) for what the cabin's own surfaces throw back.
// With the lights at low resolution (low_take.x 1), taken from their texels about the pixel (where it falls in the eye
// drawn, as they are drawn over the same view; the filtered ones read with the depths, not after them, the GPU's wait
// shared): filtered where all four are at its depth (and on a blended mesh,
// glass: what is behind it), else the one nearest in depth (a pole thinner than their texels, over what is behind
// it); each pixel lighting its own normal by their one direction as far as they agree on it, by half the rest (light
// from all round). Kept to a few dozen operations a pixel: the eyes' shading is bound by them on the Quest. A pixel
// with none within a quarter of its depth (a thing over a far farther one, or one their pass leaves out: under about
// two of their texels) adds up its tile's itself, its 2 x 2 pixels sharing them as below; under LIGHTS_LOW, which has
// no tile's lights, it takes the nearest in depth of the sixteen beside the four (the road just past the hood's outline;
// a pole thinner than their texels; the road far ahead, its texels each over a long stretch of it), but none where
// even those are not within a quarter of its depth and it is behind its four (seen past what their pass drew) or before
// them (a bridge's stay their pass leaves out: ac::thin_parts_last).
// Else shared over the 2 x 2 pixels shaded together (not in the cut-out shader, which discards before): each lights
// itself by every fourth light of the tile, and the four add up what they found, so a pixel pays for a quarter of
// them (the lights' detail is so blurred over 2 x 2 pixels). A quad over two tiles takes all of its tile's lights alike.
const mediump float kLightBounce = 0.15;
// The glints' code (`glint_exp`, `lamp_glints`) in the cars' form alone (CARS, bound for the cars' meshes: Lighting::
// car_glints, car_wetness): the track's pixels pay nothing for it (the shared form's registers cost every pixel).
#ifdef CARS
#define CAR_ONLY(s) s
#else
#define CAR_ONLY(s)
#endif
// One light's diffuse light and highlight at p added to lit and shine (its uvec4s A, B, C: render/lights.h), once it
// is known to reach p's sphere (`to_mid`, `mid` worked out). A macro, not a function: the Quest 3's driver makes no
// pipeline of a light loop that calls one with out parameters.
#define LIGHT_BODY(A, B, C) \
    const mediump vec2 rg = unpackHalf2x16(B.x), b_outer = unpackHalf2x16(B.y), dir_xy = unpackHalf2x16(B.z), dir_z_inner = unpackHalf2x16(B.w); \
    const vec2 line_xy = unpackHalf2x16(C.x), line_z_range = unpackHalf2x16(C.y); \
    const mediump float full = abs(unpackHalf2x16(C.z).x); \
    const mediump vec4 more = unpackUnorm4x8(C.w); \
    const mediump vec3 color = vec3(rg, b_outer.x), dir = vec3(dir_xy, dir_z_inner.x); \
    const vec3 line = vec3(line_xy, line_z_range.x); \
    const float range = line_z_range.y; \
    vec3 from = mid; \
    const float len2 = dot(line, line); \
    if ((C.z & 0x8000u) != 0u) from += line; /* a spot's apex from its bounding sphere's middle (LightTiles::bound_spots) */ \
    else if (len2 > 0.0) from += line * (clamp(dot(p - mid, line) / len2 + 0.5, 0.0, 1.0) - 0.5); \
    const vec3 to = from - p; \
    const float d = length(to); \
    if (d >= range) continue; \
    const mediump vec3 l = to / max(d, 1e-4); \
    mediump float strength = 1.0 - smoothstep(full, range, d); \
    if (b_outer.y < 1.5) strength *= smoothstep(b_outer.y, dir_z_inner.y, -dot(l, dir)); \
    if (more.w > 0.0) strength *= 1.0 - smoothstep(more.z * 0.5 - 0.25, more.z * 0.5 - 0.25 + more.w * 0.25, -l.y - dir.y); /* a beam's flat top */ \
    if (covered) strength *= mix(kLightBounce, 1.0, smoothstep(edge - 0.15, edge + 0.15, dot(l, bent))); \
    const mediump float facing = dot(n, l); \
    lit.rgb += color * (strength * (1.0 + (max(facing, 0.0) - 1.0) * more.x)); \
    if (more.y > 0.0 && facing > 0.0) { \
        const mediump float nh = max(dot(n, normalize(l + v)), 0.0); \
        shine.rgb += color * (strength * more.y * 4.0 * pow(nh, exponent)); \
        CAR_ONLY(glint += color * (strength * more.y * 4.0 * pow(nh, glint_exp));) \
    }

void add_lights(vec3 p, mediump vec3 n, mediump vec3 v, mediump float exponent, mediump float glint_exp, mediump float open_sky,
                inout mediump vec3 diffuse, inout mediump vec3 shines, inout mediump vec3 lamp_glints) {
#if defined(LIGHTS_LOW) && !defined(LOW_TOP)
    // The lights at low resolution alone, as below but in the fewest waits on pictures and the fewest registers (the
    // eyes are short of them: what any pixel might need, every pixel pays for). One wait for both the depths of the
    // four texels about the pixel and, where it may take them, the heights of the lights on the ground; then one read
    // of the light, from where the pixel takes it: the ground's maps, the four filtered, or the one nearest in depth
    // (before, a pixel at an outline read the four filtered with the depths and then the nearest, a wait more, and
    // each pixel on the ground waited on its heights before the depths). The form is drawn only where low_take.x is 1
    // (ForwardRenderer::draw, as push_shadow_uniforms), so that is not asked again here: asked, it cost the Quest 3's
    // eyes 0.3 ms. On the Quest 3, by night at Barcelona's grid (eyes 1.25), the eyes 28.2 -> 27.3 ms; the picture the
    // same.
    const vec3 at = vec3(gl_FragCoord.xy * low.xy, float(v_view));
#ifdef CUTOUT
    const float slack = low_slack;
#else
    const float slack = fwidth(gl_FragCoord.z) * low_take.y + gl_FragCoord.z * 0.02;
#endif
    const vec4 depths = textureGather(u_low_depth, at, 0); // ((0, 1), (1, 1), (1, 0), (0, 0))
    // On the ground (its map's height within a slack of the pixel's), the lights on the ground at its own place: their
    // texels fixed in the world, as fine at a grazing angle as square on.
    bool on_ground = false;
    vec3 st = vec3(0.0);
    float level = 0.0;
    if (ground.x > 0.5 && emissive.w < 0.5) {
        const vec2 rel = p.xz - ground.zw;
        level = max(ceil(log2(max(max(abs(rel.x), abs(rel.y)) * ground.y, 1e-6))), 0.0);
        if (level < ground.x) {
            const vec4 lv = ground_level[int(level)];
            st = vec3((p.xz - lv.xy) * lv.z, level);
            if (ground_more.z < 0.0) st.y = 1.0 - st.y;
            if (abs(ground_more.z) > 1.5) st.x = 1.0 - st.x;
            // All four of its texels' heights near the pixel's (not a wall's foot, between its top and the ground).
            const vec4 h = lv.w + textureGather(u_ground_height, st, 0) * ground_more.y;
            const vec4 off = abs(p.y - h);
            on_ground = max(max(off.x, off.y), max(off.z, off.w)) <= 0.25 + 0.002 / lv.z + ground_more.x;
        }
    }
    mediump vec4 lit, towards;
    if (on_ground) {
        ground_shown = ground_more.w > 0.5, ground_tint = level;
        lit = textureLod(u_ground_lit, st, 0.0), towards = textureLod(u_ground_towards, st, 0.0);
    } else {
        const vec4 apart = abs(depths - gl_FragCoord.z);
        if (target.y > 0.5 || all(lessThanEqual(apart, vec4(slack)))) {
            lit = textureLod(u_low_lit, at, 0.0), towards = textureLod(u_low_towards, at, 0.0); // (one level: as texture)
        } else {
            // The one nearest in depth; none of the four within a quarter of its depth: the nearest of the sixteen
            // beside them (the road just past the hood's outline, whose four are the hood's; a fence's wire beside its
            // post), one gather at a time; still none, and behind them all: seen past what their pass drew, no light.
            // Before all four by more than 5% of its distance (a bridge's stay their pass leaves out, ac::thin_parts_last,
            // over the lit tower behind it): none either.
            float best = min(min(apart.x, apart.y), min(apart.z, apart.w));
            ivec2 o = apart.x == best ? ivec2(0, 1) : apart.y == best ? ivec2(1, 1) : apart.z == best ? ivec2(1, 0) : ivec2(0, 0);
            bool unlit = all(greaterThan(vec4(gl_FragCoord.z), depths * 1.05));
            if (!unlit && best > 0.25 * gl_FragCoord.z) {
                const bool behind = all(lessThan(vec4(gl_FragCoord.z), depths)); // (reversed depth: farther, less)
#define LOW_BESIDE(dx, dy)                                                                                                        \
    {                                                                                                                             \
        const vec4 d = abs(textureGatherOffset(u_low_depth, at, ivec2(dx, dy), 0) - gl_FragCoord.z);                              \
        const float m = min(min(d.x, d.y), min(d.z, d.w));                                                                        \
        if (m < best) best = m, o = ivec2(dx, dy) + (d.x == m ? ivec2(0, 1) : d.y == m ? ivec2(1, 1) : d.z == m ? ivec2(1, 0) : ivec2(0, 0)); \
    }
                LOW_BESIDE(-2, 0)
                LOW_BESIDE(2, 0)
                LOW_BESIDE(0, -2)
                LOW_BESIDE(0, 2)
#undef LOW_BESIDE
                unlit = best > 0.25 * gl_FragCoord.z && behind;
            }
            const ivec3 t = ivec3(clamp(ivec2(floor(at.xy * low.zw - 0.5)) + o, ivec2(0), ivec2(low.zw) - 1), v_view);
            lit = texelFetch(u_low_lit, t, 0), towards = texelFetch(u_low_towards, t, 0);
            if (unlit) lit = vec4(0.0), towards = vec4(0.0);
        }
    }
    // (light_low.frag: each times the brightness, divided by it here once.)
    const mediump float per = 1.0 / max(dot(lit.rgb, vec3(0.2126, 0.7152, 0.0722)), 1e-4);
    const mediump float facing = dot(n, towards.xyz);
    mediump float k = (towards.w + max(facing, 0.0)) * per;
    const mediump float len2 = dot(towards.xyz, towards.xyz);
    const mediump vec3 l = len2 > 1e-8 ? towards.xyz * inversesqrt(len2) : n;
    // Under cover, the light from their one direction as far as that falls within the sky it sees; that from all round
    // as far as the sky it sees takes in (its share, as light from all over the sky would: open_sky), not by their one
    // direction, which points up where they shine from all sides of the car.
    if (open_sky < 0.99) {
        const mediump float edge = sqrt(1.0 - open_sky);
        k = (towards.w * mix(kLightBounce, 1.0, open_sky) +
             max(facing, 0.0) * mix(kLightBounce, 1.0, smoothstep(edge - 0.15, edge + 0.15, dot(l, normalize(v_bent))))) * per;
    }
    diffuse += lit.rgb * k;
    if (lit.a > 0.0 && facing > 0.0) {
        const mediump float nh = max(dot(n, normalize(l + v)), 0.0);
        shines += lit.rgb * (lit.a * per * pow(nh, exponent));
        CAR_ONLY(lamp_glints += lit.rgb * (lit.a * per * pow(nh, glint_exp));)
    }
#elif !defined(NO_LIGHTS)
    const bool covered = open_sky < 0.99;
    const mediump float edge = sqrt(1.0 - open_sky);
    const mediump vec3 bent = covered ? normalize(v_bent) : vec3(0.0, 1.0, 0.0);
#ifdef DRAW_LIGHTS
    { // The draw's own list, uniform over it: each pixel all of them (no tiles, no 2 x 2 sharing).
    mediump vec4 lit = vec4(0.0), shine = vec4(0.0);
    mediump vec3 glint = vec3(0.0);
    const uint count = min(draw_count.x, 16u);
    for (uint i = 0u; i < count; ++i) {
        const uvec4 a = draw_light[i * 3u];
        const vec3 mid = uintBitsToFloat(a.xyz);
        const vec3 to_mid = mid - p;
        const float reach = uintBitsToFloat(a.w);
        if (dot(to_mid, to_mid) >= reach * reach) continue;
        const uvec4 b = draw_light[i * 3u + 1u], c = draw_light[i * 3u + 2u];
        LIGHT_BODY(a, b, c)
    }
    diffuse += lit.rgb, shines += shine.rgb;
    CAR_ONLY(lamp_glints += glint;)
    return;
    }
#endif
    // The lights at low resolution's, and whether this pixel adds up its tile's itself (none of their texels within a
    // quarter of its depth) and so whether its 2 x 2 pixels do, sharing them as below.
    mediump vec3 low_diffuse = vec3(0.0), low_shines = vec3(0.0), low_glints = vec3(0.0);
    bool own = true, quad_own = true;
    if (low_take.x > 0.5) {
        const vec3 at = vec3(gl_FragCoord.xy * low.xy, float(v_view));
        mediump vec4 lit, towards;
        vec4 depths;
        bool on_ground = false;
#ifdef LIGHTS_LOW
        // On the ground (its map's height within a slack of the pixel's), the lights on the ground at its own place:
        // their texels fixed in the world, as fine at a grazing angle as square on.
        if (ground.x > 0.5 && emissive.w < 0.5) {
            const vec2 rel = p.xz - ground.zw;
            const float level = max(ceil(log2(max(max(abs(rel.x), abs(rel.y)) * ground.y, 1e-6))), 0.0);
            if (level < ground.x) {
                const vec4 lv = ground_level[int(level)];
                vec3 st = vec3((p.xz - lv.xy) * lv.z, level);
                if (ground_more.z < 0.0) st.y = 1.0 - st.y;
                if (abs(ground_more.z) > 1.5) st.x = 1.0 - st.x;
                // All four of its texels' heights near the pixel's (not a wall's foot, between its top and the ground).
                const vec4 h = lv.w + textureGather(u_ground_height, st, 0) * ground_more.y;
                const vec4 off = abs(p.y - h);
                if (max(max(off.x, off.y), max(off.z, off.w)) <= 0.25 + 0.002 / lv.z + ground_more.x) {
                    on_ground = true, ground_shown = ground_more.w > 0.5, ground_tint = level;
                    lit = textureLod(u_ground_lit, st, 0.0), towards = textureLod(u_ground_towards, st, 0.0);
                }
            }
        }
#endif
        if (on_ground) depths = vec4(gl_FragCoord.z);
        else {
            // (The filtered reads made with the depths' rather than after them: few pixels need others.)
            depths = textureGather(u_low_depth, at, 0); // ((0, 1), (1, 1), (1, 0), (0, 0))
            lit = texture(u_low_lit, at), towards = texture(u_low_towards, at);
        }
        const vec4 apart = abs(depths - gl_FragCoord.z);
        const float least = min(min(apart.x, apart.y), min(apart.z, apart.w));
        const bool filtered = on_ground || target.y > 0.5 || all(lessThanEqual(apart, vec4(low_slack)));
        own = !filtered && least > 0.25 * gl_FragCoord.z;
#ifdef LIGHTS_LOW
        bool unlit = false;
        own = false;
#endif
#ifdef LOW_TOP
        // The light the texels left out (u_low_depth's y, plus 1; 0: none) and how much of it the pixel takes: the
        // texels' own shares of the pixel, of those that left it out.
        highp float top = 0.0;
        mediump float share = 1.0;
#endif
        if (!own) {
            if (!filtered) {
                const ivec2 c = ivec2(floor(at.xy * low.zw - 0.5));
                ivec2 o = apart.x == least ? ivec2(0, 1) : apart.y == least ? ivec2(1, 1) : apart.z == least ? ivec2(1, 0) : ivec2(0, 0);
#ifdef LIGHTS_LOW
                // None of the four within a quarter of its depth: the nearest in depth of the sixteen beside them (the
                // road just past the hood's outline, whose four are the hood's; a fence's wire beside its post), one
                // gather at a time.
                // Before all four by more than 5% of its distance (a bridge's stay their pass leaves out,
                // ac::thin_parts_last, over the lit tower behind it): none of their light.
                unlit = all(greaterThan(vec4(gl_FragCoord.z), depths * 1.05)); // (reversed depth: nearer, more)
                float best = least;
                if (!unlit && best > 0.25 * gl_FragCoord.z) {
#define LOW_BESIDE(dx, dy)                                                                                                        \
    {                                                                                                                             \
        const vec4 d = abs(textureGatherOffset(u_low_depth, at, ivec2(dx, dy), 0) - gl_FragCoord.z);                              \
        const float m = min(min(d.x, d.y), min(d.z, d.w));                                                                        \
        if (m < best) best = m, o = ivec2(dx, dy) + (d.x == m ? ivec2(0, 1) : d.y == m ? ivec2(1, 1) : d.z == m ? ivec2(1, 0) : ivec2(0, 0)); \
    }
                    LOW_BESIDE(-2, 0)
                    LOW_BESIDE(2, 0)
                    LOW_BESIDE(0, -2)
                    LOW_BESIDE(0, 2)
#undef LOW_BESIDE
                    // Still none, and behind them all: seen past what their pass drew, no light of theirs.
                    unlit = best > 0.25 * gl_FragCoord.z && all(lessThan(vec4(gl_FragCoord.z), depths)); // (reversed depth: farther, less)
                }
#endif
                const ivec3 t = ivec3(clamp(c + o, ivec2(0), ivec2(low.zw) - 1), v_view);
                lit = texelFetch(u_low_lit, t, 0), towards = texelFetch(u_low_towards, t, 0);
#ifdef LOW_TOP
                top = texelFetch(u_low_depth, t, 0).y;
#endif
            }
#ifdef LOW_TOP
            else {
                // Gathered at the point between the four texels, so that they are the four whose shares are worked out
                // (at their corner the GPU's rounding may take the next row: rows of single pixels along a wall).
                const vec2 st = at.xy * low.zw - 0.5, st_floor = floor(st), f = st - st_floor;
                const vec4 tops = textureGather(u_low_depth, vec3((st_floor + 1.0) / low.zw, at.z), 1);
                top = max(max(tops.x, tops.y), max(tops.z, tops.w));
                share = dot(vec4((1.0 - f.x) * f.y, f.x * f.y, f.x * (1.0 - f.y), (1.0 - f.x) * (1.0 - f.y)), vec4(equal(tops, vec4(top))));
            }
#endif
#ifdef LIGHTS_LOW
            if (unlit) lit = vec4(0.0), towards = vec4(0.0);
#endif
            // (light_low.frag: each times the brightness, divided by it here once.)
            const mediump float per = 1.0 / max(dot(lit.rgb, vec3(0.2126, 0.7152, 0.0722)), 1e-4);
            const mediump float facing = dot(n, towards.xyz);
            mediump float k = (towards.w + max(facing, 0.0)) * per;
            const mediump float len2 = dot(towards.xyz, towards.xyz);
            const mediump vec3 l = len2 > 1e-8 ? towards.xyz * inversesqrt(len2) : n;
            // Under cover, the light from their one direction as far as that falls within the sky it sees; that from all
            // round as far as the sky it sees takes in (its share, as light from all over the sky would: open_sky),
            // not by their one direction, which points up where they shine from all sides of the car.
            if (covered)
                k = (towards.w * mix(kLightBounce, 1.0, open_sky) +
                     max(facing, 0.0) * mix(kLightBounce, 1.0, smoothstep(edge - 0.15, edge + 0.15, dot(l, bent)))) * per;
            low_diffuse = lit.rgb * k;
            if (lit.a > 0.0 && facing > 0.0) {
                const mediump float nh = max(dot(n, normalize(l + v)), 0.0);
                low_shines = lit.rgb * (lit.a * per * pow(nh, exponent));
                CAR_ONLY(low_glints = lit.rgb * (lit.a * per * pow(nh, glint_exp));)
            }
#ifdef LOW_TOP
            // And that light exactly here: the pools' and cones' edges and the glints of the light that matters there as
            // sharp as each pixel adding up its own. One light, straight through, in half floats past its distance: the
            // eyes are short of registers.
            if (top > 0.0 && !unlit) {
                const uint i = uint(top - 1.0) * 3u;
                const uvec4 a = light_data[i], b = light_data[i + 1u], c = light_data[i + 2u];
                const vec2 line_xy = unpackHalf2x16(c.x), line_z_range = unpackHalf2x16(c.y);
                const vec3 line = vec3(line_xy, line_z_range.x);
                vec3 from = uintBitsToFloat(a.xyz);
                const float line2 = dot(line, line);
                if ((c.z & 0x8000u) != 0u) from += line; // (LightTiles::bound_spots)
                else if (line2 > 0.0) from += line * (clamp(dot(p - from, line) / line2 + 0.5, 0.0, 1.0) - 0.5);
                const mediump vec3 to = from - p;
                const mediump float d = length(to), range = line_z_range.y;
                if (d < range) {
                    const mediump vec2 rg = unpackHalf2x16(b.x), b_outer = unpackHalf2x16(b.y), dir_xy = unpackHalf2x16(b.z), dir_z_inner = unpackHalf2x16(b.w);
                    const mediump vec4 more = unpackUnorm4x8(c.w);
                    const mediump vec3 its = to / max(d, 1e-4), dir = vec3(dir_xy, dir_z_inner.x);
                    mediump float strength = share * (1.0 - smoothstep(abs(unpackHalf2x16(c.z).x), range, d));
                    if (b_outer.y < 1.5) strength *= smoothstep(b_outer.y, dir_z_inner.y, -dot(its, dir));
                    if (more.w > 0.0) strength *= 1.0 - smoothstep(more.z * 0.5 - 0.25, more.z * 0.5 - 0.25 + more.w * 0.25, -its.y - dir.y); // a beam's flat top
                    if (covered) strength *= mix(kLightBounce, 1.0, smoothstep(edge - 0.15, edge + 0.15, dot(its, bent)));
                    const mediump vec3 color = vec3(rg, b_outer.x) * strength;
                    const mediump float faces = dot(n, its);
                    low_diffuse += color * (1.0 + (max(faces, 0.0) - 1.0) * more.x);
                    if (more.y > 0.0 && faces > 0.0) {
                        const mediump float nh = max(dot(n, normalize(its + v)), 0.0);
                        low_shines += color * (more.y * 4.0 * pow(nh, exponent));
                        CAR_ONLY(low_glints += color * (more.y * 4.0 * pow(nh, glint_exp));)
                    }
                }
            }
#endif
        }
#if defined(CUTOUT) || defined(LIGHTS_LOW)
        quad_own = own;
#else
        quad_own = quad_sum(vec4(own ? 1.0 : 0.0, 0.0, 0.0, 0.0)).x > 0.5;
#endif
        if (!quad_own) {
            diffuse += low_diffuse, shines += low_shines;
            CAR_ONLY(lamp_glints += low_glints;)
            return;
        }
    }
#ifndef LIGHTS_LOW
    const vec2 t = floor((p.xz - lights.xy) / lights.z);
    const bool inside = t.x >= 0.0 && t.y >= 0.0 && t.x < lights.w && t.y < lights.w;
    const uint side = uint(lights.w);
    const uint word = inside ? light_tiles[uint(t.y) * side + uint(t.x)] : 0u;
    const uint listed = word >> 24u, start = side * side + (word & 0xffffffu);
    const uint count = low_take.x < 0.5 && low_take.y > 0.5 ? min(listed, uint(low_take.y)) : listed;
#ifdef CUTOUT
    const bool quad = false;
#else
    // The quad's tiles alike: the sums of their numbers and of their squares tell (every pixel works out the same).
    const highp float tile = inside ? t.y * lights.w + t.x : -1.0;
    const highp vec4 tiles = quad_sum(vec4(tile, tile * tile, 0.0, 0.0));
    const bool quad = abs(tiles.x * tiles.x - 4.0 * tiles.y) < 0.5;
#endif
    const uint first = quad ? uint(int(gl_FragCoord.x) & 1) + 2u * uint(int(gl_FragCoord.y) & 1) : 0u, step = quad ? 4u : 1u;
    highp vec4 lit = vec4(0.0), shine = vec4(0.0); // their diffuse light and highlights here (rgb)
    highp vec3 glint = vec3(0.0);                  // and their glints
    for (uint i = first; i < count; i += step) {
        // Its middle and reach first (as floats): a light out of reach is passed over without the rest read.
        const uint k = light_tiles[start + i] * 3u;
        const uvec4 a = light_data[k];
        const vec3 mid = uintBitsToFloat(a.xyz);
        const vec3 to_mid = mid - p;
        const float reach = uintBitsToFloat(a.w);
        if (dot(to_mid, to_mid) >= reach * reach) continue;
        const uvec4 b = light_data[k + 1u], c = light_data[k + 2u];
        LIGHT_BODY(a, b, c)
    }
#ifndef CUTOUT
    if (quad) lit = quad_sum(lit), shine = quad_sum(shine);
    CAR_ONLY(if (quad) glint = quad_sum(vec4(glint, 0.0)).rgb;)
#endif
    if (own) diffuse += lit.rgb, shines += shine.rgb;
    else diffuse += low_diffuse, shines += low_shines;
    CAR_ONLY(lamp_glints += own ? glint : low_glints;)
#endif // LIGHTS_LOW
#endif // NO_LIGHTS
}

// The reflection's faces hold, in their alpha, how far what they show is from where they were drawn (maps.w 3: the
// reflection drawn, render::ForwardRenderer::draw_reflection): d / (d + kCubeDepth), 1 the sky (none: as far as can be).
const float kCubeDepth = 10.0;
float cube_depth_written() {
    const float d = distance(v_world, eye_at[0].xyz);
    return d / (d + kCubeDepth);
}
float cube_depth_read(float a) { return a >= 0.999 ? 1e4 : kCubeDepth * a / (1.0 - a); }

// The way to look up the reflection for a ray going `r` from where the car is now, its face drawn from another place
// (frames ago, the car moving; cube_at[f] where the car is from there): to where the ray meets what the face shows. First
// as if that were on a sphere cube_at[0].w about where it was drawn, then, for a reflection sharp enough to show it (its
// material's exponent 9 or more: blurred less than about 10 degrees), at the distance the face holds there (from its
// level 3: distance changes slowly).
#ifdef CARS
vec3 cube_start = vec3(0.0); // where the ray starts, from the player's car's middle (the cars' form)
#endif
vec3 cube_way(vec3 r, float exponent) {
#ifndef CARS
    if (window.w < 0.0) return r;
    if (window.w > 0.0) {
        // Its map is drawn from within some metres of it, so the distances it holds are near enough those seen from here.
        const vec3 o = v_world - window.xyz;
        const float b = dot(o, r), c = dot(o, o) - b * b, least = sqrt(dot(o, o)) + 0.5;
        float d = max(window.w, least);
        vec3 way = o + (sqrt(max(d * d - c, 0.0)) - b) * r;
        if (exponent < 9.0) return way;
        for (int i = 0; i < 2; ++i) {
            d = max(cube_depth_read(textureLod(u_reflection, way, 2.0).a), least);
            way = o + (sqrt(max(d * d - c, 0.0)) - b) * r;
        }
        return way;
    }
#endif
    if (cube_at[0].w <= 0.0) return r;
    const vec3 a = abs(r);
    const int f = a.x >= a.y && a.x >= a.z ? (r.x > 0.0 ? 0 : 1) : a.y >= a.z ? (r.y > 0.0 ? 2 : 3) : (r.z > 0.0 ? 4 : 5);
#ifdef CARS
    const vec3 o = cube_at[f].xyz + cube_start;
#else
    const vec3 o = cube_at[f].xyz;
#endif
    const float b = dot(o, r), c = dot(o, o) - b * b; // (the ray's nearest approach to where the face was drawn, squared)
    float d = cube_at[0].w;
    vec3 way = o + (sqrt(max(d * d - c, 0.0)) - b) * r;
    if (dot(o, o) < 1e-6 || exponent < 9.0) return way;
    d = max(cube_depth_read(textureLod(u_reflection, way, 3.0).a), sqrt(dot(o, o)) + 0.5);
    return o + (sqrt(max(d * d - c, 0.0)) - b) * r;
}

void main() {
    // The vertex colour is the sky it sees past its own model (render/sky_visibility.h: alpha how much, 1 where not
    // worked out; red, green and blue where).
#if !defined(LIGHTS_LOW) || defined(LOW_TOP) || defined(CUTOUT)
    if (lights.w > 0.0 && low_take.x > 0.5) low_slack = fwidth(gl_FragCoord.z) * low_take.y + gl_FragCoord.z * 0.02; // (before anything is discarded)
#endif
    mediump vec4 c;
    if (maps.y > 0.5) {
        const int layer = maps.z >= 0.0 ? int(maps.z) : v_view;
        vec2 at = v_uv;
        if (maps.y > 1.5) {
            const vec4 q = mirror_vp[layer] * vec4(v_world, 1.0);
            at = vec2(q.x / q.w * 0.5 + 0.5, 0.5 - q.y / q.w * 0.5);
        }
        c = texture(u_mirror, vec3(at, float(layer)));
    } else {
        c = texture(u_texture, v_uv, sun_color.w);
    }
    const mediump float open_sky = v_color.a;
    const mediump vec3 ambient_here = mix(cabin.rgb, ambient.rgb, open_sky);
    mediump float cover = 1.0; // an alpha-tested pixel's share covered
#ifdef CUTOUT
    if (target.y > 0.5) {
        if (c.a <= emission.w) discard;
    } else {
        // How far past the threshold the alpha is, in pixels (by its change across one): the edge's cover, which a
        // target of several samples takes as the share of them the pixel covers (alpha to coverage), smoothing the
        // edge of a fence or a leaf; with one sample, the threshold itself.
        cover = clamp((c.a - emission.w) / max(fwidth(c.a), 1.0 / 256.0) + 0.5, 0.0, 1.0);
        if (cover < (target.z > 0.5 ? 1.0 / 32.0 : 0.5)) discard;
    }
#endif
    mediump float shine = 1.0;                    // the specular's weight
    mediump float exponent = max(material.w, 1.0); // the specular's exponent
    mediump float mirror = fresnel.w > 0.5 ? c.a : 1.0; // the reflection's weight
    if (maps.x > 0.5) {
        const mediump vec3 m = texture(u_mask, v_uv).rgb;
        shine = m.r, exponent = max(material.w * m.g, 1.0), mirror = m.b;
    }
    if (layers.x > 3.5) {
        c.rgb *= 1.0 + layers.y * (texture(u_detail_r, v_model * vec2(scale.x, scale_v.x), sun_color.w).rgb - 0.5);
    } else if (layers.x > 1.5) {
        const mediump vec4 w = texture(u_mask, v_uv);
        const bool at_uvs = layers.x > 2.5;
        const vec2 at = at_uvs ? v_uv : v_model;
        const vec4 along = at.x * scale, across = at.y * (at_uvs ? scale_v : scale);
        const mediump vec4 d = w.r * texture(u_detail_r, vec2(along.x, across.x), sun_color.w) +
                       w.g * texture(u_detail_g, vec2(along.y, across.y), sun_color.w) +
                       w.b * texture(u_detail_b, vec2(along.z, across.z), sun_color.w) +
                       w.a * texture(u_detail_a, vec2(along.w, across.w), sun_color.w);
        c.rgb *= d.rgb * layers.y;
        shine = d.a * c.a * layers.y; // (c.a: the base's)
    } else if (layers.x > 0.5) {
        // The base's alpha keeps the base where it is 1 and shows the detail where it is 0; there the specular takes
        // the detail's alpha (1 where the base's alpha is 1).
        const mediump vec4 d = texture(u_detail_r, v_uv * scale.x, sun_color.w);
        const mediump float x = target.y > 0.5 ? 0.0 : c.a, y = d.a, y1 = d.a - 1.0;
        c.rgb *= mix(d.rgb, vec3(1.0), x) * layers.y;
        shine *= x * x * y1 * y1 - x * y * y1 + y;
    }
    // Puddles: where the water collected (the map's depth, where the road lies in a hollow, plus the pavement's own small
    // hollows) is past its level, the road a mirror of water, flat, and darker; where its film is thin (drained), damp:
    // lighter and less glossy than the wet road's own numbers; between, those numbers. Antialiased by the depth's change
    // across a pixel; far off, where the hollows' mipmaps average them away, the edge widens by as much as they vary
    // (3 mm), so the share of the road under water stays about what it is near.
    // (A wet car darker as far as it sees the sky: car.z, 0 dry; the cars' form alone.)
    mediump float pooled = 0.0, water_cap = water.x, water_spec = water.y, soak = 1.0;
    CAR_ONLY(soak -= car.z * open_sky * open_sky;)
    if (puddle_at.z > 0.0) {
        const vec2 st = (v_world.xz - puddle_at.xy) * puddle_at.z;
        const mediump vec2 pm = textureLod(u_mirror, vec3(st, 0.0), 0.0).rg;
        const vec2 rim = abs(st - 0.5);
        const mediump float inside = abs(v_world.y - puddle_at.w - pm.x) < 0.5 ? clamp((0.5 - max(rim.x, rim.y)) * 10.0, 0.0, 1.0) : 0.0;
        // The hollows' tile turned (by a 3-4-5 triangle) against the world's axes, so a road along one does not meet
        // its repeat every 16 m.
        const vec2 q = vec2(0.8 * v_world.x - 0.6 * v_world.z, 0.6 * v_world.x + 0.8 * v_world.z) * (1.0 / 16.0);
        const mediump float hollow = texture(u_mirror, vec3(q, 1.0)).r;
        const vec2 qx = dFdx(q), qy = dFdy(q);
        const mediump float apart = sqrt(max(dot(qx, qx), dot(qy, qy))) * 16.0; // metres a pixel spans
        const mediump float depth = (pm.y + hollow) * inside;
        const mediump float soft = max(fwidth(depth), 0.05) + 6.0 * clamp(apart * 2.0 - 0.1, 0.0, 1.0);
        pooled = clamp((depth - puddle_by.x) / soft + 0.5, 0.0, 1.0) * inside;
        const mediump float soaked = clamp((depth - puddle_by.y) / (4.0 * soft), 0.0, 1.0);
        const mediump float gloss = mix(puddle_by.z, 1.0, soaked);
        exponent = mix(exponent * gloss, puddle_look.y, pooled);
        water_cap = mix(water.x * gloss, puddle_look.z, pooled);
        water_spec = mix(water.y * gloss, puddle_look.w, pooled);
        soak = mix(mix(puddle_by.w, 1.0, soaked), puddle_look.x, pooled);
    }
    const mediump vec3 base = (target.w > 0.5 ? pow(max(c.rgb, vec3(0.0)), vec3(2.2)) : c.rgb) * soak;
    mediump vec3 n = normalize(v_normal);
    const mediump vec3 shape = n; // (the mesh's: where its shadows are looked up, from n with a detail normal map)
    if (layers.x > 1.5 && layers.x < 2.5 && scale_v.z > 0.5) {
        // The detail normal map: a normal in the frame of the UVs (red along u, green along v, blue out), the frame
        // from how the point and its UVs change across the pixel (no tangents in our vertices).
        const mediump vec3 t = texture(u_detail_nm, v_uv * scale_v.xy, sun_color.w).xyz * 2.0 - 1.0;
        const vec3 dp1 = dFdx(v_world), dp2 = dFdy(v_world);
        const vec2 du1 = dFdx(v_uv), du2 = dFdy(v_uv);
        const vec3 c2 = cross(dp2, n), c1 = cross(n, dp1);
        const vec3 along_u = c2 * du1.x + c1 * du2.x, along_v = c2 * du1.y + c1 * du2.y;
        const float k = inversesqrt(max(max(dot(along_u, along_u), dot(along_v, along_v)), 1e-20));
        n = normalize(along_u * (k * NM_RED * t.x) + along_v * (k * t.y) + n * t.z);
    }
    mediump vec3 v = normalize(to_eye());
    mediump float lambert = max(dot(n, sun.xyz), 0.0);
#ifdef CARS
    // How much the surface turns within a pixel (its normal's spread, squared): finer than that a glint would flicker from
    // pixel to pixel, so its lobe is widened by it (Tokuyoshi and Kaplanyan 2021).
    const vec3 turn_x = dFdx(n), turn_y = dFdy(n);
    const float turns = min(0.5 * coat_light.w * (dot(turn_x, turn_x) + dot(turn_y, turn_y)), 0.2);
    const bool lacquer = coat.x > 0.5 && coat.x < 1.5;
    // A matte skin's gloss map (txMaps green) is near 0, a glossy one's 1; water lies on both alike.
    const float gloss = lacquer ? smoothstep(0.1, 0.6, max(exponent / max(material.w, 1.0), coat.w)) : 1.0;
    const float coat_n = coat.x < 0.5 ? exponent : inversesqrt(1.0 / pow(coat.x > 1.5 && coat.x < 2.5 ? max(exponent, 1.0) : mix(exponent, coat_sharp.x, gloss), 2.0) + 1.6 * turns);
#endif
    mediump vec3 h = normalize(sun.xyz + v);
    mediump float spec = lambert > 0.0 ? pow(max(dot(n, h), 0.0), exponent) : 0.0;
    mediump float sunlit = lambert > 0.0 ? (sky_sun.w > 0.5 ? 1.0 : sunlight(shape, shape == n ? lambert : max(dot(shape, sun.xyz), 0.0))) * sun.w * v_model_light.z : 0.0;
    const mediump vec3 sun_light = sun_color.rgb * sunlit;
    mediump float specular = material.z;
    if (glare.z > 0.0) specular += min(glare.x + glare.w * pow(max(1.0 - max(dot(n, v), 0.0), 1e-3), glare.y), glare.z);
    if (water_spec > 0.0) shine = max(shine, water_spec / max(specular, 1e-3)); // (the water's highlight: specular x shine at least water.y)
    // AC's ambient light by the normal's height, in display space (in linear light the same share of what is shown).
    mediump float from_above = 0.75 + 0.25 * n.y;
    if (target.w > 0.5) from_above = pow(from_above, 2.2);
    mediump vec3 glow = emission.rgb * (emissive.y > 0.5 ? vec3(1.0) : base);
    if (emissive.x > 0.5) {
        const mediump vec4 e = texture(u_detail_a, v_uv, sun_color.w);
        glow *= emissive.x > 1.5 ? vec3(e.r) : target.w > 0.5 ? pow(max(e.rgb, vec3(0.0)), vec3(2.2)) : e.rgb;
    }
    if (emissive.z > 0.5) glow /= max(max(glow.r, max(glow.g, glow.b)) / emissive.z, 1.0);
    mediump vec3 lit = base * (ambient_here * (material.x * from_above) + sun_light * (material.y * lambert)) + glow;
#ifdef RIPPLES
    mediump vec3 lamps = vec3(0.0); // the lamps' light here, for the rain's splashes (taken after their code)
#endif
    // The lamps' glints (docs/LIGHTING.md "Lamps on cars"): their highlights as the material's mirror shows them, as
    // sharp as its reflection (an exponent n blurs it about 90 / n degrees: Blinn-Phong's lobe about as wide at 1.6 n^2)
    // up to car.x, normalized ((m + 8) / 8: the same light whatever the lobe) and added to what it mirrors (below).
    // (The exponent held first: its square past half floats' range.)
#ifdef CARS
    const mediump float glint_sharp = min(coat_n, 160.0), glint_exp = min(glint_sharp * glint_sharp * 1.6, car.x);
#else
    const mediump float glint_sharp = min(exponent, 160.0), glint_exp = min(glint_sharp * glint_sharp * 1.6, car.x);
#endif
    mediump vec3 lamp_glints = vec3(0.0); // (not `glints`: the rain landing's uniforms, below)
    if (lights.w > 0.0) {
        mediump vec3 diffuse = vec3(0.0), shines = vec3(0.0);
        add_lights(v_world, n, v, exponent, glint_exp, open_sky, diffuse, shines, lamp_glints);
        CAR_ONLY(shines *= coat_light.y;)
        lit += base * diffuse * material.y + shines * (specular * shine);
#ifdef RIPPLES
        lamps = diffuse;
#endif
    }
#ifdef RIPPLES
    // The rain landing (rain_landing), worked out after the lights' code so that nothing of it is held through it: its
    // splashes catch the lamps' light whichever way it comes (their crowns, jets and drops face every way) where the road
    // itself, met at a glance or under standing water, returns little of it, more of it seen on standing water than on
    // the film; its ripples tilt the water's surface (fainter on the film) and roughen it where finer than a pixel (the
    // reflection blurred). From where the splashes drawn about the eyes (shaders/splash.*) end.
    mediump vec2 ripple = vec2(0.0);
    mediump vec3 splashes = vec3(0.0);
    {
        // (The road's plane turned as the puddles' hollows are; its derivatives here, in uniform control flow.)
        const vec2 w = vec2(0.8 * v_world.x - 0.6 * v_world.z, 0.6 * v_world.x + 0.8 * v_world.z);
        const vec2 wx = dFdx(w), wy = dFdy(w);
        const float beyond = glints.x <= 0.0 || water_cap <= 0.0 ? 0.0 : ripples.x <= 0.0 ? 1.0
                           : clamp((length(v_world.xz - eye_at[v_view].xz) - ripples.x) / 3.0, 0.0, 1.0);
        if (beyond > 0.0) {
            vec2 tilt;
            float rough, glint;
            rain_landing(w, wx, wy, tilt, rough, glint);
            const float share = (0.4 + 0.6 * pooled) * beyond;
            splashes = lamps * min(glint * (0.6 + 0.4 * pooled) * beyond, 4.0);
            // (Turned back from the road's turned plane to the world's.)
            ripple = vec2(0.8 * tilt.x + 0.6 * tilt.y, 0.8 * tilt.y - 0.6 * tilt.x) * share;
            exponent /= 1.0 + 6.0 * rough * share;
        }
    }
#endif
    // The sun's specular: AC's weights are of display space, so it is added there (and back) in linear light too, or a
    // small weight would turn what is dark grey and burn a road towards the sun white.
    const mediump vec3 highlight = sun_light * (specular * shine * spec);
    if (target.w < 0.5) lit += highlight;
    else if (max(highlight.r, max(highlight.g, highlight.b)) > 1.0 / 512.0)
        lit = pow(pow(max(lit, vec3(0.0)), vec3(1.0 / 2.2)) + highlight, vec3(2.2));
#ifdef CARS
    // A car's lacquer, metal and glass (docs/LIGHTING.md "Car paint"): what they mirror is added in linear light, as light
    // adds up, over what is under it dimmed by as much; the sun's disc, which the reflection does not hold, as a lobe of
    // its own, normalized as the lamps' glints are.
    if (coat.x > 0.5) {
        const float glance = 1.0 - max(dot(n, v), 0.0), g2 = glance * glance;
        float share = coat.x > 1.5 && coat.x < 2.5 ? min(fresnel.x + (1.0 - fresnel.x) * pow(max(glance, 1e-3), fresnel.y), fresnel.z)
                                                   : coat.y + (1.0 - coat.y) * g2 * g2 * glance;
        if (coat.x > 2.5) share = 2.0 * share / (1.0 + share); // (a pane's two surfaces)
        else share *= lacquer ? sqrt(min(mirror, 1.0)) * (0.25 + 0.75 * gloss) : min(mirror, 1.0);
        const vec3 r = reflect(-v, n);
        if (open_sky < 0.99) {
            const float edge = sqrt(1.0 - open_sky);
            share *= smoothstep(edge - 0.15, edge + 0.15, dot(r, normalize(v_bent)));
        }
        share = min(share * coat.z, 1.0);
        vec3 seen;
        if (layers.w > 0.5) {
            if (coat_from.w > 0.5) {
                // (No further than the sphere the reflection is taken to show: a car far off mirrors what is about its edge.)
                const vec3 from = v_world - coat_from.xyz;
                cube_start = from * min(1.0, 0.7 * cube_at[0].w / max(length(from), 1e-3));
            }
            seen = textureLod(u_reflection, cube_way(r, coat_n), max(log2(layers.w / coat_n), 0.0)).rgb;
        } else {
            seen = pow(max(sky_color(r, sun.xyz, horizon.rgb, overhead.rgb, sky_sun.rgb, sky_ambient.rgb, sky_ambient.w, vec4(0.0)), vec3(0.0)), vec3(2.2));
        }
        seen *= coat_sharp.z;
        const float disc = 1.0 / (1.0 / min(coat_sharp.y, 1.6 * coat_n * coat_n * 4.0) + turns);
        if (lambert > 0.0) seen += sun_light * (coat_light.x * lambert * (disc + 8.0) * 0.125 * gloss * pow(max(dot(n, h), 0.0), disc));
        seen += min(lamp_glints * (car.y * (glint_exp + 8.0) * 0.125), vec3(32.0));
        // (Glass: its mirror whole, whatever its own colour lets through: blended, it is times its alpha below.)
        if (coat.x > 2.5) lit += seen * (share / max(c.a, 0.02));
        else lit = lit * (1.0 - share) + seen * share;
    } else
#endif
    if (fresnel.z > 0.0 || water_cap > 0.0) {
        // (Standing water's surface level, whatever the road's camber under it.)
#ifdef RIPPLES
        const mediump vec3 nw = normalize((pooled > 0.0 ? normalize(mix(n, vec3(0.0, 1.0, 0.0), pooled)) : n) + vec3(ripple.x, 0.0, ripple.y));
#else
        const mediump vec3 nw = pooled > 0.0 ? normalize(mix(n, vec3(0.0, 1.0, 0.0), pooled)) : n;
#endif
        const mediump float glance = 1.0 - max(dot(nw, v), 0.0);
        mediump float share = fresnel.z > 0.0 ? min(fresnel.x + (1.0 - fresnel.x) * pow(glance, fresnel.y), fresnel.z) : 0.0;
        const vec3 r = reflect(-v, nw);
        // The reflection is seen as far as it falls within the cone of open sky the vertex sees: a share s of a
        // cosine-weighted half sky is a cone whose half-angle's cosine is sqrt(1 - s), about where it sees it.
        mediump float sky_seen = 1.0;
        if (open_sky < 0.99) {
            const mediump float edge = sqrt(1.0 - open_sky);
            sky_seen = smoothstep(edge - 0.15, edge + 0.15, dot(r, normalize(v_bent)));
        }
        share *= mirror * sky_seen;
        const mediump float water_share = water_cap > 0.0 ? min(0.02 + 0.98 * pow(glance, 5.0), water_cap) : 0.0;
        share = max(share, water_share * sky_seen);
        // What is seen there in display space. As blurred as the material's gloss makes it: about 90 / n degrees for an
        // exponent n, the level whose texel spans that (layers.w: the map's side; drawn as the eyes are, so in linear
        // light linear). Measured in AC (docs/formats/assetto_corsa.md, "Glass and reflections"). Else the sky's.
        mediump vec3 seen;
        if (layers.w > 0.5) {
            const mediump float level = max(log2(layers.w / exponent), 0.0);
            seen = textureLod(u_reflection, cube_way(r, exponent), level).rgb;
            if (target.w > 0.5) seen = pow(max(seen, vec3(0.0)), vec3(1.0 / 2.2));
        } else {
            seen = sky_color(r, sun.xyz, horizon.rgb, overhead.rgb, sky_sun.rgb, sky_ambient.rgb, sky_ambient.w, vec4(0.0));
            // (A window that mirrors the sky alone: none of it from 8 degrees under the horizon down, as measured in AC.)
            if (layers.w < 0.0) seen *= clamp(1.0 + r.y / 0.14, 0.0, 1.0);
        }
        // Standing water passes on to what is under it only what its surface does not mirror, on the way in and out:
        // at a glance a puddle is all mirror.
        if (pooled > 0.0) lit *= 1.0 - pooled * water_share * (2.0 - water_share);
        // (The glints held where a lamp's colour past the display's would carry the sum past half floats' range.)
        mediump vec3 added = share * seen;
        CAR_ONLY(added += share * min(lamp_glints * (car.y * (glint_exp + 8.0) * 0.125), vec3(32.0));)
        // The lamps the water mirrors: their highlights by the mirrored direction, at the water's share, whatever sky
        // the point sees (a tunnel's lamps are under its roof; a direction under the horizon taken as on it).
        if (water.z > 0.5) {
            const mediump vec3 up = vec3(r.x, max(r.y, 0.0), r.z);
            const mediump vec2 o = up.xz / max(abs(up.x) + up.y + abs(up.z), 1e-4);
            // In a puddle brighter: standing water's level glassy surface gathers a lamp's image tight where the wet
            // road's grain spreads it over the broad lobe the map holds (the same light, in a third the solid angle).
            added += water_share * (1.0 + 2.0 * pooled) *
                     wet_lamp(vec2(o.x + o.y, o.x - o.y) * 0.5 + 0.5);
        }
        // AC's shares are of display space: added there (and back) in linear light too, so a dark material shows as
        // little of what is around it as AC draws (in linear light the same share would lift black leather to grey).
        // (In linear light not at all where it would add under a quarter of a level of 255.)
        if (target.w < 0.5)
            lit += added;
        else if (max(added.r, max(added.g, added.b)) > 1.0 / 1024.0)
            lit = pow(pow(max(lit, vec3(0.0)), vec3(1.0 / 2.2)) + added, vec3(2.2));
    }
#ifdef RIPPLES
    lit += splashes; // (above the water's mirror)
#endif
    if (horizon.w > 0.0) {
        // tanh(4 z / the fog's distance), z in full precision, held where half precision's exp would overflow.
        const mediump float x = min(8.0 * (fog.w > 0.5 ? length(to_eye()) : 1.0 / gl_FragCoord.w) / overhead.w, 10.0);
        const mediump float share = horizon.w * (1.0 - 2.0 / (exp(x) + 1.0));
        // AC's share is of display space: in linear light mixed there too (its power taken as 2, for speed), or the haze
        // would lift what is dark far more than AC's.
        // Towards the sun the haze shines with its light (the droplets throw it onwards): a wide lobe and a narrow one.
        const mediump float s = max(-dot(v, haze_way.xyz), 0.0), s2 = s * s, s4 = s2 * s2;
        const mediump float sunny = haze.w * s2 * (0.3 + 0.7 * s4 * s4);
        if (target.w > 0.5) {
            const mediump vec3 shown = mix(sqrt(max(lit, vec3(0.0))), mix(sqrt(max(fog.rgb, vec3(0.0))), haze.rgb, sunny), share);
            lit = shown * shown;
        } else {
            lit = mix(lit, mix(fog.rgb, haze.rgb, sunny), share);
        }
    }
    if (ground_shown) lit = mix(lit, ground_tint < 0.5 ? vec3(0.0, 0.5, 0.0) : ground_tint < 1.5 ? vec3(0.0, 0.0, 0.6) : ground_tint < 2.5 ? vec3(0.6, 0.0, 0.0) : vec3(0.5, 0.5, 0.0), 0.5);
#ifdef CARS
    // A car's highlights far past white bend to it by their brightness, from coat_light.z: cut off a channel at a time, a
    // lamp's yellow went orange at its rim. What is little past it (paint in full sun) is cut off as the rest of the scene is.
    const mediump float through = target.y > 0.5 ? c.a : 1.0;
    if (coat_light.z < 1.0) {
        const float most = max(lit.r, max(lit.g, lit.b)) * through, room = 1.0 - coat_light.z;
        if (most > 1.0) {
            const float shown = coat_light.z + room * (1.0 - exp((coat_light.z - most) / room)), past = (most - 1.0) / (most + 8.0);
            lit = mix(min(lit, vec3(1.0 / max(through, 0.02))), mix(lit * (shown / most), vec3(shown / max(through, 0.02)), past), smoothstep(1.0, 4.0, most));
        }
    } else {
        lit = min(lit, vec3(1.0 / max(through, 0.02)));
    }
#endif
    if (target.x != 1.0) lit = pow(max(lit, vec3(0.0)), vec3(target.x));
#ifdef CARS
    // (Blended, the colour times its alpha here, not by the blend: coat_of's glass mirrors past its alpha.)
    if (target.y > 0.5) lit = (coat.x > 2.5 ? lit : min(lit, vec3(1.0))) * c.a;
#endif
#ifdef CUTOUT
    o_color = vec4(lit, target.y > 0.5 ? c.a : maps.w > 2.5 ? cube_depth_written() : maps.w > 1.5 ? gl_FragCoord.z : maps.w < 0.0 ? maps.w : cover);
#else
    o_color = vec4(lit, maps.w > 2.5 ? cube_depth_written() : maps.w > 1.5 ? gl_FragCoord.z : maps.w);
#endif
}
