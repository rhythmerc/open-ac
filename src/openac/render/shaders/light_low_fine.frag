#version 450
// The lights at low resolution held steady at a finer grid than they are added up at (render/forward.h,
// set_lights_low_fine; docs/LIGHTING.md "Lights at low resolution"). light_low.frag adds them up once a texel of the
// motion's, each frame at another point of it (the next of eight spread over it); light_low_steady.frag blends that
// into the same texel, which so holds the light over all of it: no finer than the texel, which far down the road at a
// grazing angle spans metres of it (a lamp's pool, the headlamps' beam's far edge squeezed into one texel's height).
// Here the texels the eyes read are `fine` times as many each way (twice the rows: where the road recedes, a texel's
// stretch of it is along the screen's height), and each frame's points land in them: each fine texel blends in the
// points this frame took near it (of the four coarse texels about it, those of its surface), by how near (a Gaussian
// half a fine texel wide), into what it held the last frame where the same surface was then. Over the frames each fine
// texel so holds the light over its own stretch.
// Taken from this frame's alone, filtered from the coarse texels about it (bilinear, those of its surface): nothing
// drawn there, a moving item (its motion's depth negative), a surface not seen the last frame, outside the last frame.
// What the last frame held is kept within what this frame's coarse texels of the same surface about it hold (a light
// that moves leaves no trail), as light_low_steady.frag's.
// Written: as light_low.frag's (the eyes read these) and the depth at the fine texel's middle, from the plane its coarse
// texel's and its neighbours' make (the middle's at an outline), and the car's own lights' share (as
// light_low_steady.frag, which holds that share where the same point was about the car).

layout(location = 0) flat in int v_layer;
layout(location = 1) in vec2 v_ndc;

layout(set = 2, binding = 0) uniform highp sampler2DArray u_motion;     // (coarse) w: reversed depth, negative for a moving item
layout(set = 2, binding = 1) uniform highp sampler2DArray u_lit;        // (coarse) this frame's (light_low.frag)
layout(set = 2, binding = 2) uniform highp sampler2DArray u_towards;
layout(set = 2, binding = 3) uniform highp sampler2DArray u_depth;
layout(set = 2, binding = 4) uniform highp sampler2DArray u_last_lit;   // (fine) the last frame's (these)
layout(set = 2, binding = 5) uniform highp sampler2DArray u_last_towards;
layout(set = 2, binding = 6) uniform highp sampler2DArray u_last_depth;

layout(set = 3, binding = 0) uniform LightFineUniforms {
    mat4 from_clip[2]; // each view's clip space -> the world about its eye (as light_low.frag's)
    mat4 to_last[2];   // the world about each view's eye -> the last frame's clip space of that view
    mat4 to_car[2];    // and where the same point about the player's car was (light_low_steady.frag's)
    vec4 params;       // x: this frame's share; y: 1 if the last frame's are there; z: 1 if to_car is
    vec4 fine;         // xy: where this frame's points are in their coarse texels, in coarse texels from the middle
                       // (light_low.frag's jitter); zw: fine texels a coarse texel, each way
};

layout(location = 0) out vec4 o_lit;
layout(location = 1) out vec4 o_towards;
layout(location = 2) out vec2 o_depth;

void main() {
    const vec2 per = vec2(dFdx(v_ndc).x, dFdy(v_ndc).y); // a fine texel in the clip space's x and y (before any return)
    const ivec2 here = ivec2(gl_FragCoord.xy), last = textureSize(u_last_lit, 0).xy - 1;
    const ivec2 factor = ivec2(fine.zw);
    const ivec2 coarse = here / factor, coarse_last = textureSize(u_lit, 0).xy - 1;
    // The fine texel's middle from its coarse texel's, in coarse texels.
    const vec2 u = (vec2(here) + 0.5) / vec2(factor) - (vec2(coarse) + 0.5);
    o_lit = vec4(0.0), o_towards = vec4(0.0), o_depth = vec2(0.0);
    const vec2 depth_own = texelFetch(u_depth, ivec3(coarse, v_layer), 0).xy;
    const float z = depth_own.x, own = params.z > 0.5 ? depth_own.y : 0.0;
    if (z <= 0.0) return;
    // The coarse depth's change a texel along each axis (light_low.frag's): where its two sides change alike, else the
    // side that changes least if that is little, else none; and the slack within which a texel is the same surface.
    vec2 slope = vec2(0.0), change = vec2(0.0);
    for (int axis = 0; axis < 2; ++axis) {
        const ivec2 step = axis == 0 ? ivec2(1, 0) : ivec2(0, 1);
        const float before = texelFetch(u_depth, ivec3(clamp(coarse - step, ivec2(0), coarse_last), v_layer), 0).x;
        const float after = texelFetch(u_depth, ivec3(clamp(coarse + step, ivec2(0), coarse_last), v_layer), 0).x;
        const float a = z - before, b = after - z;
        if (before > 0.0 && after > 0.0 && abs(a - b) <= 0.25 * max(abs(a), abs(b))) slope[axis] = 0.5 * (a + b);
        else {
            const float d = before > 0.0 && (after <= 0.0 || abs(a) < abs(b)) ? a : after > 0.0 ? b : 0.0;
            slope[axis] = abs(d) < 0.1 * z ? d : 0.0;
        }
        change[axis] = before > 0.0 && after > 0.0 && abs(a - b) <= 0.25 * max(abs(a), abs(b)) ? abs(0.5 * (a + b))
                       : min(before > 0.0 ? abs(a) : 1e9, after > 0.0 ? abs(b) : 1e9);
    }
    const float slack = 0.02 * z + min(change.x + change.y, 0.5 * z);
    const float here_z = max(z + dot(u, slope), 0.5 * z);
    o_depth = vec2(here_z, depth_own.y);
    const bool moving = texelFetch(u_motion, ivec3(coarse, v_layer), 0).w < 0.0;
    // The four coarse texels about the fine texel's middle (its own, and those beside it on its side), of its surface:
    // bilinear weights for this frame's alone, and how near each one's point this frame is, for the blend.
    const ivec2 side = ivec2(factor.x > 1 ? (u.x < 0.0 ? -1 : 1) : 0, factor.y > 1 ? (u.y < 0.0 ? -1 : 1) : 0);
    const vec2 f = abs(u) * vec2(greaterThan(factor, ivec2(1)));
    highp vec4 lit = vec4(0.0), towards = vec4(0.0), near_lit = vec4(0.0), near_towards = vec4(0.0);
    highp float weight = 0.0, near = 0.0;
    vec4 lit_lo = vec4(1e9), lit_hi = vec4(-1e9), towards_lo = vec4(1e9), towards_hi = vec4(-1e9);
    for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 2; ++i) {
            if ((i == 1 && side.x == 0) || (j == 1 && side.y == 0)) continue;
            const ivec2 o = ivec2(i, j) * side;
            const ivec3 t = ivec3(clamp(coarse + o, ivec2(0), coarse_last), v_layer);
            const float d = texelFetch(u_depth, t, 0).x;
            if (d <= 0.0 || abs(d - (z + dot(vec2(o), slope))) > slack) continue;
            const vec4 l = texelFetch(u_lit, t, 0), w = texelFetch(u_towards, t, 0);
            const float b = (i == 0 ? 1.0 - f.x : f.x) * (j == 0 ? 1.0 - f.y : f.y);
            lit += l * b, towards += w * b, weight += b;
            // Its point this frame, from the fine texel's middle, in fine texels (a moving item's at its middle).
            const vec2 apart = (vec2(o) + (moving ? vec2(0.0) : fine.xy) - u) * vec2(factor);
            const float g = exp2(-2.885 * dot(apart, apart)); // (exp(-x^2 / (2 * 0.5^2)))
            near_lit += l * g, near_towards += w * g, near += g;
        }
    if (weight <= 0.0) return;
    lit /= weight, towards /= weight;
    o_lit = lit, o_towards = towards;
    if (params.y < 0.5 || moving) return;
    // Where the surface was in the last frame's fine texels (in the world; the car's own lights' share about the car),
    // and its depth there (light_low_steady.frag's).
    const vec4 q = from_clip[v_layer] * vec4(v_ndc, here_z, 1.0);
    vec4 held_lit = vec4(0.0), held_towards = vec4(0.0);
    float held = 0.0;
    for (int kind = 0; kind < 2; ++kind) {
        const float part = kind == 0 ? 1.0 - own : own;
        if (part < 0.01) continue;
        const vec4 c = (kind == 0 ? to_last[v_layer] : to_car[v_layer]) * vec4(q.xyz / q.w, 1.0);
        if (c.w <= 0.0) continue;
        const vec3 was = c.xyz / c.w;
        const vec2 at = gl_FragCoord.xy + (was.xy - v_ndc) / per - 0.5; // (texel middles at whole numbers)
        if (any(lessThan(at, vec2(-0.5))) || any(greaterThan(at, vec2(last) + 0.5))) continue;
        const ivec2 corner = ivec2(floor(at));
        const vec2 g = at - vec2(corner);
        vec4 kind_lit = vec4(0.0), kind_towards = vec4(0.0);
        float weight = 0.0;
        for (int j = 0; j < 2; ++j)
            for (int i = 0; i < 2; ++i) {
                const ivec3 t = ivec3(clamp(corner + ivec2(i, j), ivec2(0), last), v_layer);
                const float d = texelFetch(u_last_depth, t, 0).x;
                const float w = (i == 0 ? 1.0 - g.x : g.x) * (j == 0 ? 1.0 - g.y : g.y) * (d > 0.0 && abs(d - was.z) <= slack ? 1.0 : 0.0);
                kind_lit += texelFetch(u_last_lit, t, 0) * w, kind_towards += texelFetch(u_last_towards, t, 0) * w, weight += w;
            }
        if (weight < 0.2) continue;
        held_lit += kind_lit * (part / weight), held_towards += kind_towards * (part / weight), held += part;
    }
    if (held < 0.5) return;
    held_lit /= held, held_towards /= held;
    // Kept within what this frame's coarse texels of the same surface about it hold.
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i) {
            const ivec3 t = ivec3(clamp(coarse + ivec2(i, j), ivec2(0), coarse_last), v_layer);
            const float d = texelFetch(u_depth, t, 0).x;
            if (d <= 0.0 || abs(d - z) > slack) continue;
            const vec4 l = texelFetch(u_lit, t, 0), w = texelFetch(u_towards, t, 0);
            lit_lo = min(lit_lo, l), lit_hi = max(lit_hi, l), towards_lo = min(towards_lo, w), towards_hi = max(towards_hi, w);
        }
    held_lit = clamp(held_lit, lit_lo, lit_hi), held_towards = clamp(held_towards, towards_lo, towards_hi);
    // This frame's points near it, their share as many times the coarse blend's as there are fine texels a coarse one
    // (each takes a point about that often), by how near they are.
    const float share = near > 1e-3 ? min(params.x * float(factor.x * factor.y) * min(near, 1.0), 1.0) : 0.0;
    const vec4 now_lit = near > 1e-3 ? near_lit / near : lit, now_towards = near > 1e-3 ? near_towards / near : towards;
    o_lit = mix(held_lit, now_lit, share);
    o_towards = mix(held_towards, now_towards, share);
}
