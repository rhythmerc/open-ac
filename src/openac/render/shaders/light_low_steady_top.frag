#version 450
// The lights at low resolution held steady, a light left out for the eyes (set_lights_low_top; else
// light_low_steady.frag) (render/forward.h, draw_lights_low; docs/LIGHTING.md "Lights at low
// resolution"): light_low.frag's light of this frame, added up at a point of each texel a new one each frame, blended
// into what the texels held the last frame where the same surface was then, so that each holds the light over all of
// its texel. A lamp's pool far down the road, its edge squeezed into a texel's height, otherwise falls on a texel or
// not as the head moves by a fraction of one, and its edges crawl. Written as light_low.frag's (the eyes read these).
// Taken this frame's alone: nothing drawn there, a moving item (its motion's depth negative: the surface was not where
// the world puts it), a surface not seen there the last frame (none of the last frame's texels about where it was of the
// same surface), outside the last frame. What the last frame held is kept within what this frame's texels of the same
// surface about it hold (a light that moved, a car's headlamps' pool, leaves no trail). Only texels that left out the
// same light (light_low.frag's key) count, as what they hold is the rest of the lights without it.
// First, the light a texel left out for the eyes is put back (all its lights taken, none left out) where a texel beside
// it, of about its depth, left out another: so that the four texels about any pixel left out one light at most, which
// the pixel adds up itself (forward.frag add_lights). Also run with params.y 0 (no history) to do only that.

layout(location = 0) flat in int v_layer;
layout(location = 1) in vec2 v_ndc;

layout(set = 2, binding = 0) uniform highp sampler2DArray u_motion;  // w: reversed depth, negative for a moving item
layout(set = 2, binding = 1) uniform highp sampler2DArray u_lit;     // this frame's (light_low.frag), without the light
layout(set = 2, binding = 2) uniform highp sampler2DArray u_towards; // left out
layout(set = 2, binding = 3) uniform highp usampler2DArray u_depth;  // this frame's key (light_low.frag o_key)
layout(set = 2, binding = 4) uniform highp sampler2DArray u_last_lit; // the last frame's (these)
layout(set = 2, binding = 5) uniform highp sampler2DArray u_last_towards;
layout(set = 2, binding = 6) uniform highp usampler2DArray u_last_depth;
layout(set = 2, binding = 7) uniform highp sampler2DArray u_all_lit; // this frame's, all the lights (light_low.frag)
layout(set = 2, binding = 8) uniform highp sampler2DArray u_all_towards;

layout(set = 3, binding = 0) uniform LightSteadyUniforms {
    mat4 from_clip[2]; // each view's clip space -> the world about its eye (as light_low.frag's)
    mat4 to_last[2];   // the world about each view's eye -> the last frame's clip space of that view
    vec4 params;       // x: this frame's share; y: 1 if the last frame's are there
};

layout(location = 0) out vec4 o_lit;
layout(location = 1) out vec4 o_towards;
layout(location = 2) out uvec2 o_key; // as light_low.frag's; the light left out 0 where it was put back
// For the eyes (forward.frag LOW_TOP): the depth and the light left out, plus 1 (0: none), as floats, so that the
// eyes gather the depths as without a light left out and the lights from the same texture.
layout(location = 3) out vec2 o_eye;

float depth_of(uint key) { return unpackHalf2x16(key).y; }

void main() {
    const vec2 per = vec2(dFdx(v_ndc).x, dFdy(v_ndc).y); // a texel in the clip space's x and y (before any texel returns)
    const ivec2 here = ivec2(gl_FragCoord.xy), last = textureSize(u_lit, 0).xy - 1;
    const uvec2 key = texelFetch(u_depth, ivec3(here, v_layer), 0).xy;
    const float z = depth_of(key.x);
    o_lit = texelFetch(u_lit, ivec3(here, v_layer), 0), o_towards = texelFetch(u_towards, ivec3(here, v_layer), 0), o_key = key;
    o_eye = vec2(z, float(key.x & 0xffffu));
    if (z <= 0.0) return;
    // How much its depth changes a texel along each axis (the sides that change alike, else the one that changes
    // least): a texel within that of its depth (and 2% of it) is the same surface, one further is another, before or
    // behind it (the road past the hood's outline, a building past the windscreen's frame).
    vec2 slope = vec2(0.0);
    uint mark = key.y;
    for (int axis = 0; axis < 2; ++axis) {
        const ivec2 step = axis == 0 ? ivec2(1, 0) : ivec2(0, 1);
        const uvec2 kb = texelFetch(u_depth, ivec3(clamp(here - step, ivec2(0), last), v_layer), 0).xy;
        const uvec2 ka = texelFetch(u_depth, ivec3(clamp(here + step, ivec2(0), last), v_layer), 0).xy;
        const float before = depth_of(kb.x), after = depth_of(ka.x);
        const float a = z - before, b = after - z;
        slope[axis] = before > 0.0 && after > 0.0 && abs(a - b) <= 0.25 * max(abs(a), abs(b)) ? abs(0.5 * (a + b))
                      : min(before > 0.0 ? abs(a) : 1e9, after > 0.0 ? abs(b) : 1e9);
        // (Beside it, within a quarter of its depth, as the eyes might take both, another light left out: put back.)
        if ((kb.y != 0u && kb.y != key.y && abs(a) < 0.25 * z) || (ka.y != 0u && ka.y != key.y && abs(b) < 0.25 * z)) mark = 0u;
    }
    for (int d = 0; d < 4; ++d) { // (and the four corners: one beside both, with none left out, does not tell)
        const uvec2 k = texelFetch(u_depth, ivec3(clamp(here + ivec2((d & 1) * 2 - 1, (d >> 1) * 2 - 1), ivec2(0), last), v_layer), 0).xy;
        if (k.y != 0u && k.y != key.y && abs(depth_of(k.x) - z) < 0.25 * z) mark = 0u;
    }
    const bool all = mark == 0u; // (all the lights here: none left out, or put back)
    if (all && key.y != 0u) {
        o_lit = texelFetch(u_all_lit, ivec3(here, v_layer), 0), o_towards = texelFetch(u_all_towards, ivec3(here, v_layer), 0);
        o_key = uvec2(key.x & 0xffff0000u, 0u), o_eye.y = 0.0;
    }
    const vec4 lit = o_lit, towards = o_towards;
    if (params.y < 0.5 || texelFetch(u_motion, ivec3(here, v_layer), 0).w < 0.0) return;
    const float slack = 0.02 * z + min(slope.x + slope.y, 0.5 * z);
    // Where the surface was in the last frame's texels, and its depth there.
    const vec4 q = from_clip[v_layer] * vec4(v_ndc, z, 1.0);
    const vec4 c = to_last[v_layer] * vec4(q.xyz / q.w, 1.0);
    if (c.w <= 0.0) return;
    const vec3 was = c.xyz / c.w;
    const vec2 at = gl_FragCoord.xy + (was.xy - v_ndc) / per - 0.5; // (texel middles at whole numbers)
    if (any(lessThan(at, vec2(-0.5))) || any(greaterThan(at, vec2(last) + 0.5))) return;
    // The last frame's four texels about it, each as near it as bilinear filtering puts it, of those of the same
    // surface (its depth within the slack of where it was) that left out the same light.
    const ivec2 corner = ivec2(floor(at));
    const vec2 f = at - vec2(corner);
    vec4 held_lit = vec4(0.0), held_towards = vec4(0.0);
    float weight = 0.0;
    for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 2; ++i) {
            const ivec3 t = ivec3(clamp(corner + ivec2(i, j), ivec2(0), last), v_layer);
            const uvec2 k = texelFetch(u_last_depth, t, 0).xy;
            const float d = depth_of(k.x);
            const float w = (i == 0 ? 1.0 - f.x : f.x) * (j == 0 ? 1.0 - f.y : f.y) *
                            (d > 0.0 && abs(d - was.z) <= slack && k.y == mark ? 1.0 : 0.0);
            held_lit += texelFetch(u_last_lit, t, 0) * w, held_towards += texelFetch(u_last_towards, t, 0) * w, weight += w;
        }
    if (weight < 0.2) return;
    held_lit /= weight, held_towards /= weight;
    // Kept within what this frame's texels of the same surface about it hold: all their lights where this holds all,
    // else the rest of those that left out the same light.
    vec4 lit_lo = lit, lit_hi = lit, towards_lo = towards, towards_hi = towards;
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i) {
            if (i == 0 && j == 0) continue;
            const ivec3 t = ivec3(clamp(here + ivec2(i, j), ivec2(0), last), v_layer);
            const uvec2 k = texelFetch(u_depth, t, 0).xy;
            const float d = depth_of(k.x);
            if (d <= 0.0 || abs(d - z) > slack || (!all && k.y != mark)) continue;
            const bool whole = all && k.y != 0u;
            const vec4 l = whole ? texelFetch(u_all_lit, t, 0) : texelFetch(u_lit, t, 0);
            const vec4 w = whole ? texelFetch(u_all_towards, t, 0) : texelFetch(u_towards, t, 0);
            lit_lo = min(lit_lo, l), lit_hi = max(lit_hi, l), towards_lo = min(towards_lo, w), towards_hi = max(towards_hi, w);
        }
    held_lit = clamp(held_lit, lit_lo, lit_hi), held_towards = clamp(held_towards, towards_lo, towards_hi);
    o_lit = mix(held_lit, lit, params.x);
    o_towards = mix(held_towards, towards, params.x);
}
