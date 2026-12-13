#version 450
// The lights at low resolution held steady (render/forward.h, draw_lights_low; docs/LIGHTING.md "Lights at low
// resolution"): light_low.frag's light of this frame, added up at a point of each texel a new one each frame, blended
// into what the texels held the last frame where the same surface was then, so that each holds the light over all of
// its texel. A lamp's pool far down the road, its edge squeezed into a texel's height, otherwise falls on a texel or
// not as the head moves by a fraction of one, and its edges crawl. Written as light_low.frag's (the eyes read these).
// Taken this frame's alone: nothing drawn there, a moving item (its motion's depth negative: the surface was not where
// the world puts it), a surface not seen there the last frame (none of the last frame's texels about where it was of the
// same surface), outside the last frame. What the last frame held is kept within what this frame's texels of the same
// surface about it hold (a light that moved, a car's headlamps' pool, leaves no trail).
// The player's car's own lights' share of a texel's light (light_low.frag's depth's y) is held where the same point was
// about the car the last frame (to_car): their light moves with the car, and held where the surface was in the world it
// lagged behind the beam (the far road's light further from each pixel adding up its own while driving than each frame's
// alone).

layout(location = 0) flat in int v_layer;
layout(location = 1) in vec2 v_ndc;

layout(set = 2, binding = 0) uniform highp sampler2DArray u_motion;  // w: reversed depth, negative for a moving item
layout(set = 2, binding = 1) uniform highp sampler2DArray u_lit;     // this frame's (light_low.frag)
layout(set = 2, binding = 2) uniform highp sampler2DArray u_towards;
layout(set = 2, binding = 3) uniform highp sampler2DArray u_depth;
layout(set = 2, binding = 4) uniform highp sampler2DArray u_last_lit; // the last frame's (these)
layout(set = 2, binding = 5) uniform highp sampler2DArray u_last_towards;
layout(set = 2, binding = 6) uniform highp sampler2DArray u_last_depth;

layout(set = 3, binding = 0) uniform LightSteadyUniforms {
    mat4 from_clip[2]; // each view's clip space -> the world about its eye (as light_low.frag's)
    mat4 to_last[2];   // the world about each view's eye -> the last frame's clip space of that view
    vec4 params;       // x: this frame's share; y: 1 if the last frame's are there; z: 1 if to_car is
    mat4 to_car[2];    // the world about each view's eye -> the last frame's clip space of that view where the same
                       // point about the player's car was
};

layout(location = 0) out vec4 o_lit;
layout(location = 1) out vec4 o_towards;

void main() {
    const vec2 per = vec2(dFdx(v_ndc).x, dFdy(v_ndc).y); // a texel in the clip space's x and y (before any texel returns)
    const ivec2 here = ivec2(gl_FragCoord.xy), last = textureSize(u_lit, 0).xy - 1;
    const vec4 lit = texelFetch(u_lit, ivec3(here, v_layer), 0), towards = texelFetch(u_towards, ivec3(here, v_layer), 0);
    o_lit = lit, o_towards = towards;
    const vec2 depth_own = texelFetch(u_depth, ivec3(here, v_layer), 0).xy;
    const float z = depth_own.x, own = params.z > 0.5 ? depth_own.y : 0.0;
    if (params.y < 0.5 || z <= 0.0 || texelFetch(u_motion, ivec3(here, v_layer), 0).w < 0.0) return;
    // How much its depth changes a texel along each axis (the sides that change alike, else the one that changes
    // least): a texel within that of its depth (and 2% of it) is the same surface, one further is another, before or
    // behind it (the road past the hood's outline, a building past the windscreen's frame).
    vec2 slope = vec2(0.0);
    for (int axis = 0; axis < 2; ++axis) {
        const ivec2 step = axis == 0 ? ivec2(1, 0) : ivec2(0, 1);
        const float before = texelFetch(u_depth, ivec3(clamp(here - step, ivec2(0), last), v_layer), 0).x;
        const float after = texelFetch(u_depth, ivec3(clamp(here + step, ivec2(0), last), v_layer), 0).x;
        const float a = z - before, b = after - z;
        slope[axis] = before > 0.0 && after > 0.0 && abs(a - b) <= 0.25 * max(abs(a), abs(b)) ? abs(0.5 * (a + b))
                      : min(before > 0.0 ? abs(a) : 1e9, after > 0.0 ? abs(b) : 1e9);
    }
    const float slack = 0.02 * z + min(slope.x + slope.y, 0.5 * z);
    // Where the surface was in the last frame's texels (in the world; for the car's own lights' share, about the car),
    // and its depth there: the last frame's four texels about it, each as near it as bilinear filtering puts it, of
    // those of the same surface (its depth within the slack of where it was).
    const vec4 q = from_clip[v_layer] * vec4(v_ndc, z, 1.0);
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
        const vec2 f = at - vec2(corner);
        vec4 kind_lit = vec4(0.0), kind_towards = vec4(0.0);
        float weight = 0.0;
        for (int j = 0; j < 2; ++j)
            for (int i = 0; i < 2; ++i) {
                const ivec3 t = ivec3(clamp(corner + ivec2(i, j), ivec2(0), last), v_layer);
                const float d = texelFetch(u_last_depth, t, 0).x;
                const float w = (i == 0 ? 1.0 - f.x : f.x) * (j == 0 ? 1.0 - f.y : f.y) * (d > 0.0 && abs(d - was.z) <= slack ? 1.0 : 0.0);
                kind_lit += texelFetch(u_last_lit, t, 0) * w, kind_towards += texelFetch(u_last_towards, t, 0) * w, weight += w;
            }
        if (weight < 0.2) continue;
        held_lit += kind_lit * (part / weight), held_towards += kind_towards * (part / weight), held += part;
    }
    if (held < 0.5) return;
    held_lit /= held, held_towards /= held;
    // Kept within what this frame's texels of the same surface about it hold.
    vec4 lit_lo = lit, lit_hi = lit, towards_lo = towards, towards_hi = towards;
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i) {
            if (i == 0 && j == 0) continue;
            const ivec3 t = ivec3(clamp(here + ivec2(i, j), ivec2(0), last), v_layer);
            const float d = texelFetch(u_depth, t, 0).x;
            if (d <= 0.0 || abs(d - z) > slack) continue;
            const vec4 l = texelFetch(u_lit, t, 0), w = texelFetch(u_towards, t, 0);
            lit_lo = min(lit_lo, l), lit_hi = max(lit_hi, l), towards_lo = min(towards_lo, w), towards_hi = max(towards_hi, w);
        }
    held_lit = clamp(held_lit, lit_lo, lit_hi), held_towards = clamp(held_towards, towards_lo, towards_hi);
    o_lit = mix(held_lit, lit, params.x);
    o_towards = mix(held_towards, towards, params.x);
}
