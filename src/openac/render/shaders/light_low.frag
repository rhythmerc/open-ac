#version 450
// The lights at low resolution (render/forward.h, draw_lights_low; docs/LIGHTING.md "Lights at low resolution"): at
// each texel of the motion pass (its depth in the motion's w), the lights of its tile added up where the depth puts
// it, for the forward shader to light each pixel's own normal by: as much of them as comes from one direction (b, as
// far as their directions agree and they are concentrated) by how squarely it faces it, the rest (a) whatever it
// faces. Written, each times the lights' brightness b there (so that filtered between texels, each counts by its
// light): the lights' colour as it reaches there (rgb; before how squarely a surface faces them) and their specular
// weight as far as they agree (a, times b); that direction times b times b (xyz) and a times b (w). Nothing drawn
// there, or no light: 0. Added up not at the texel's middle but at `jitter` from it (a fraction of a texel each way, a
// new one each frame), on the plane its depth and its neighbours' make: light_low_steady.frag adds the frames up, so
// that each texel holds the light over all of it, not at whichever point of it the head's least motion puts there.
// With TOP (ForwardRenderer::set_lights_low_top), each texel also leaves its brightest light out for the eyes to add up
// themselves (o_key); without, the depth alone (o_depth).

layout(location = 0) flat in int v_layer;
layout(location = 1) in vec2 v_ndc;

layout(set = 2, binding = 0) uniform highp sampler2DArray u_motion; // w: reversed depth (0: nothing), negative for a
                                                                    // moving item, 1024 times it for a mirror
#ifdef TOP
layout(set = 2, binding = 1) uniform highp usampler2DArray u_last_key; // the last frame's o_key (before light_low_steady_top.frag)
layout(std430, set = 2, binding = 2) readonly buffer LightData { uvec4 light_data[]; };
layout(std430, set = 2, binding = 3) readonly buffer LightTiles { uint light_tiles[]; };
#else
layout(std430, set = 2, binding = 1) readonly buffer LightData { uvec4 light_data[]; };
layout(std430, set = 2, binding = 2) readonly buffer LightTiles { uint light_tiles[]; };
#endif

layout(set = 3, binding = 0) uniform LightLowUniforms {
    mat4 from_clip[2]; // each view's clip space -> the world about its eye
    vec4 eye[2];       // each view's eye (world)
    vec4 lights;       // the grid: xy its corner's x and z, z a tile's side, w tiles a side
    vec4 jitter;       // xy: where in the texel, in texels from its middle (0: the middle); z: the share of the light
                       // the brightest must give to be left out for the eyes (0: none left out)
    mat4 to_last[2];         // the world about each eye -> the last frame's clip space of that view
    vec4 history;            // x: 1 if u_last_key is there; y: GROUND's layer of u_motion; z: 1 to add up only the
                             // texels within the eyes' sides (GROUND: to_last's columns their planes), w their margin
};

// GROUND: the lights on the ground (render/forward.h set_ground_lights), one level a draw: the motion drawn straight down
// over it, a layer a level, history's y the layer.
#ifdef GROUND
#define SOURCE_LAYER int(history.y)
#else
#define SOURCE_LAYER v_layer
#endif

layout(location = 0) out vec4 o_lit;
layout(location = 1) out vec4 o_towards;
#ifndef TOP
// x: the depth (decoded: what is drawn, not its kind), for the eyes to match; y: the share of the light that is the
// player's car's own (its headlamps: the lights marked kept), which moves with the car (light_low_steady.frag).
layout(location = 2) out vec2 o_depth;
#else
// x: the depth (decoded: what is drawn, not its kind), for the eyes to match, as a half float in the high 16 bits; in
// the low 16, the light left out of o_lit and o_towards, plus 1 (0: none), which the eyes add up exactly at each pixel
// (forward.frag add_lights): the brightest here where it gives at least `jitter.z` of all the light. y: that light's
// own mark (from where it is: the grid's numbers change as lights come and go), for light_low_steady.frag to blend
// only what left out the same light.
layout(location = 2) out uvec2 o_key;
// All the lights, that one too, as o_lit and o_towards: light_low_steady.frag takes these where a texel beside it left
// out another light (a pixel between the two adds up one).
layout(location = 3) out vec4 o_all_lit;
layout(location = 4) out vec4 o_all_towards;

// A light's own mark, from where it is (its middle's bits; never 0).
uint mark_of(uvec3 at) { return max((at.x * 73856093u) ^ (at.y * 19349663u) ^ (at.z * 83492791u), 1u); }
#endif

// Lights' sums (lit, towards) as written (o_lit, o_towards): worked out here once a texel rather than at each of the
// eyes' pixels (forward.frag add_lights).
#define ENCODE(LIT, TOWARDS, OUT_LIT, OUT_TOWARDS)                                                                     \
    {                                                                                                                  \
        const float bright = dot(LIT.rgb, vec3(0.2126, 0.7152, 0.0722));                                              \
        if (bright > 1e-6) {                                                                                           \
            const float along = length(TOWARDS.xyz);                                                                   \
            const float agree = min(along / bright, 1.0), concentrated = min(TOWARDS.w / bright, 1.0);                 \
            const float b = concentrated * agree, a = 1.0 - concentrated * (0.5 + 0.5 * agree);                        \
            OUT_LIT = vec4(LIT.rgb, agree * LIT.a);                                                                    \
            OUT_TOWARDS = vec4(TOWARDS.xyz * (b * bright / max(along, 1e-6)), a * bright);                             \
        }                                                                                                              \
    }

// The depth drawn at a texel (0: nothing).
float depth_at(ivec2 at) {
    const float z = abs(texelFetch(u_motion, ivec3(at, SOURCE_LAYER), 0).w);
    return z > 1.0 ? z * (1.0 / 1024.0) : z;
}

void main() {
    o_lit = vec4(0.0), o_towards = vec4(0.0);
#ifdef TOP
    o_all_lit = vec4(0.0), o_all_towards = vec4(0.0);
#endif
    const vec2 per = vec2(dFdx(v_ndc).x, dFdy(v_ndc).y); // a texel in the clip space's x and y (before any texel returns)
    const ivec2 here = ivec2(gl_FragCoord.xy), last = textureSize(u_motion, 0).xy - 1;
    float z = depth_at(here);
    const bool drawn = z > 0.0;
    // Nothing drawn here: lit as the nearest thing drawn in a texel beside it, at its depth, so that a thing thinner than
    // a texel against the sky (a fence's wire, a pole, a leaf), which the motion pass draws in few texels or none,
    // finds a texel at its depth around each of its pixels.
    if (z <= 0.0)
        for (int j = -1; j <= 1; ++j)
            for (int i = -1; i <= 1; ++i) z = max(z, depth_at(clamp(here + ivec2(i, j), ivec2(0), last)));
#ifdef TOP
    o_key = uvec2(packHalf2x16(vec2(0.0, z)), 0u);
#else
    o_depth = vec2(z, 0.0);
#endif
    if (z <= 0.0 || lights.w <= 0.0) return;
    // The depth at `jitter` from the middle: its change a texel along each axis from the texels beside it, where its two
    // sides change alike (a plane's reversed depth changes evenly across the screen, however steeply it is seen), else
    // (an outline) the side that changes least if that is little, else none (the middle's depth).
    // Not on a moving item (its motion's depth negative), which light_low_steady.frag does not blend over frames: there
    // the point would only change each frame.
    const bool jittered = drawn && texelFetch(u_motion, ivec3(here, SOURCE_LAYER), 0).w > 0.0 && (jitter.x != 0.0 || jitter.y != 0.0);
    vec2 slope = vec2(0.0);
    if (jittered)
        for (int axis = 0; axis < 2; ++axis) {
            const ivec2 step = axis == 0 ? ivec2(1, 0) : ivec2(0, 1);
            const float before = depth_at(clamp(here - step, ivec2(0), last)), after = depth_at(clamp(here + step, ivec2(0), last));
            const float a = z - before, b = after - z;
            if (before > 0.0 && after > 0.0 && abs(a - b) <= 0.25 * max(abs(a), abs(b))) slope[axis] = 0.5 * (a + b);
            else {
                const float d = before > 0.0 && (after <= 0.0 || abs(a) < abs(b)) ? a : after > 0.0 ? b : 0.0;
                slope[axis] = abs(d) < 0.1 * z ? d : 0.0;
            }
        }
    const vec2 off = jittered ? jitter.xy : vec2(0.0);
    const vec4 q = from_clip[v_layer] * vec4(v_ndc + off * per, max(z + dot(off, slope), 0.5 * z), 1.0);
    const vec3 p = q.xyz / q.w + eye[v_layer].xyz;
#ifdef GROUND
    // Only where the eyes may read it this frame (ForwardRenderer::set_ground_cull: history.z 1): within either eye's
    // four sides (to_last's columns, about the level's reference point), history.w's margin.
    if (history.z > 0.5) {
        const vec4 r = vec4(q.xyz / q.w, 1.0);
        if (any(lessThan(r * to_last[0], vec4(-history.w))) && any(lessThan(r * to_last[1], vec4(-history.w)))) return;
    }
#endif
    const vec2 t = floor((p.xz - lights.xy) / lights.z);
    if (t.x < 0.0 || t.y < 0.0 || t.x >= lights.w || t.y >= lights.w) return;
    const uint side = uint(lights.w);
    const uint word = light_tiles[uint(t.y) * side + uint(t.x)];
    const uint count = word >> 24u, start = side * side + (word & 0xffffffu);
    highp vec4 lit = vec4(0.0), towards = vec4(0.0);
#ifndef TOP
    highp float own = 0.0, all_bright = 0.0;
#endif
#ifdef TOP
    highp vec4 top_lit = vec4(0.0), top_towards = vec4(0.0); // the brightest light's own
    highp float top = 0.0, total = 0.0;
    uint top_light = 0u;
    uvec3 top_at = uvec3(0u);
    // The light left out the last frame where this surface was then (its texel nearest, at about its depth): kept while
    // it gives at least half as much as the brightest, so that where two give about as much the one left out does not
    // change from frame to frame (the eyes adding up one exactly, the other from these texels, a little apart).
    uint was_mark = 0u;
    if (jitter.z > 0.0 && history.x > 0.5 && texelFetch(u_motion, ivec3(here, SOURCE_LAYER), 0).w >= 0.0) {
        const vec4 m = from_clip[v_layer] * vec4(v_ndc, z, 1.0);
        const vec4 c = to_last[v_layer] * vec4(m.xyz / m.w, 1.0);
        if (c.w > 0.0) {
            const vec3 was = c.xyz / c.w;
            const ivec2 at = ivec2(floor(gl_FragCoord.xy + (was.xy - v_ndc) / per));
            if (all(greaterThanEqual(at, ivec2(0))) && all(lessThanEqual(at, last))) {
                const uvec2 k = texelFetch(u_last_key, ivec3(at, v_layer), 0).xy;
                if (abs(unpackHalf2x16(k.x).y - was.z) < 0.05 * was.z) was_mark = k.y;
            }
        }
    }
    highp float was_bright = 0.0;
    uint was_light = 0u, top_mark = 0u;
    highp vec4 was_lit = vec4(0.0), was_towards = vec4(0.0);
#endif
    // (As forward.frag's add_lights; written out in the loop, not in a function of its own: the Quest 3's driver makes
    // no pipeline of a shader calling one with out parameters in its loop.)
    for (uint i = 0u; i < count; ++i) {
        // Its middle and reach first (as floats): a light out of reach is passed over without the rest read.
        const uint k = light_tiles[start + i] * 3u;
        const uvec4 a = light_data[k];
        const vec3 mid = uintBitsToFloat(a.xyz);
        const vec3 to_mid = mid - p;
        const float reach = uintBitsToFloat(a.w);
        if (dot(to_mid, to_mid) >= reach * reach) continue;
        const uvec4 b = light_data[k + 1u], c = light_data[k + 2u];
        const mediump vec2 rg = unpackHalf2x16(b.x), b_outer = unpackHalf2x16(b.y), dir_xy = unpackHalf2x16(b.z), dir_z_inner = unpackHalf2x16(b.w);
        const vec2 line_xy = unpackHalf2x16(c.x), line_z_range = unpackHalf2x16(c.y);
        const mediump float full = abs(unpackHalf2x16(c.z).x);
        const mediump vec4 more = unpackUnorm4x8(c.w);
        const mediump vec3 color = vec3(rg, b_outer.x), dir = vec3(dir_xy, dir_z_inner.x);
        const vec3 line = vec3(line_xy, line_z_range.x);
        const float range = line_z_range.y;
        vec3 from = mid;
        const float len2 = dot(line, line);
        if ((c.z & 0x8000u) != 0u) from += line; // (a spot's apex from its bounding sphere's middle: LightTiles::bound_spots)
        else if (len2 > 0.0) from += line * (clamp(dot(p - mid, line) / len2 + 0.5, 0.0, 1.0) - 0.5);
        const vec3 to = from - p;
        const float d = length(to);
        if (d >= range) continue;
        const mediump vec3 l = to / max(d, 1e-4);
        mediump float strength = 1.0 - smoothstep(full, range, d);
        if (b_outer.y < 1.5) strength *= smoothstep(b_outer.y, dir_z_inner.y, -dot(l, dir));
        if (more.w > 0.0) strength *= 1.0 - smoothstep(more.z * 0.5 - 0.25, more.z * 0.5 - 0.25 + more.w * 0.25, -l.y - dir.y); // a beam's flat top
        const mediump float bright = strength * dot(color, vec3(0.2126, 0.7152, 0.0722));
        const vec4 its_lit = vec4(color * strength, more.y * 4.0 * bright), its_towards = vec4(l * bright, more.x * bright);
        lit += its_lit, towards += its_towards;
#ifndef TOP
        all_bright += bright;
        if (unpackHalf2x16(c.z).y > 0.5) own += bright;
#endif
#ifdef TOP
        total += bright;
        if (bright > top) top = bright, top_light = light_tiles[start + i] + 1u, top_lit = its_lit, top_towards = its_towards, top_at = a.xyz;
        if (was_mark != 0u && mark_of(a.xyz) == was_mark)
            was_bright = bright, was_light = light_tiles[start + i] + 1u, was_lit = its_lit, was_towards = its_towards;
#endif
    }
#ifndef TOP
    ENCODE(lit, towards, o_lit, o_towards)
    if (all_bright > 1e-6) o_depth.y = own / all_bright;
#else
    if (was_light != 0u && was_light != top_light && was_bright >= 0.5 * top)
        top = was_bright, top_light = was_light, top_lit = was_lit, top_towards = was_towards, top_at = uvec3(0u), top_mark = was_mark;
    // The brightest left out where it gives at least that share of the light; not past what 16 bits hold.
    if (top_light > 0xffffu || top < jitter.z * total || jitter.z <= 0.0 || texelFetch(u_motion, ivec3(here, SOURCE_LAYER), 0).w < 0.0) top_light = 0u;
    ENCODE(lit, towards, o_all_lit, o_all_towards)
    o_lit = o_all_lit, o_towards = o_all_towards;
    if (top_light > 0u) {
        lit = max(lit - top_lit, vec4(0.0)), towards -= top_towards, towards.w = max(towards.w, 0.0);
        o_key = uvec2(o_key.x | top_light, top_mark != 0u ? top_mark : mark_of(top_at));
        o_lit = vec4(0.0), o_towards = vec4(0.0);
        ENCODE(lit, towards, o_lit, o_towards)
    }
#endif
}
