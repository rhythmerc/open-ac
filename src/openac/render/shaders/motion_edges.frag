#version 450
// Space warp's motion with steady edges (render/forward.h, end_motion_edges): a near thing's motion reaches past its
// outline over the scenery beside it, as far as the two move apart: `params.z` texels for each texel a frame they move
// apart, at most `params.y`. The motion (u_motion) holds each texel's depth in w (reversed: the greater the nearer;
// 0: nothing drawn); near things are those with a depth of at least `params.w` (within a few metres of the eyes).
// ACROSS: the first pass: the nearest near thing among those `params.y` texels either side of each texel, or none (w
//   0), into o_motion, and how many texels across it is into o_across.
// Else the second: of the first's (u_near, its distances u_across) among those `params.y` texels above and below each
//   texel, the nearest one nearer than its own that is near enough to reach it (the farther of the two distances, at
//   most its reach), taken over its own motion; into the runtime's targets: the motion's w 0 and the depth written.

layout(location = 0) flat in int v_layer;

layout(set = 2, binding = 0) uniform sampler2DArray u_motion;
#ifndef ACROSS
layout(set = 2, binding = 1) uniform sampler2DArray u_near;
layout(set = 2, binding = 2) uniform sampler2DArray u_across;
#endif

layout(set = 3, binding = 0) uniform MotionEdgesUniforms {
    vec4 params; // y: the most texels; z: texels for each texel a frame of motion apart; w: the near things' depth
};

layout(location = 0) out vec4 o_motion;
#ifdef ACROSS
layout(location = 1) out vec4 o_across;
#endif

void main() {
    const ivec2 size = textureSize(u_motion, 0).xy;
    const ivec2 last = size - 1;
    const ivec2 p = ivec2(gl_FragCoord.xy);
    const int r = int(params.y + 0.5);
#ifdef ACROSS
    vec4 nearest = vec4(0.0);
    int at = 0;
    for (int k = -r; k <= r; ++k) {
        const vec4 t = texelFetch(u_motion, ivec3(clamp(p + ivec2(k, 0), ivec2(0), last), v_layer), 0);
        if (t.w >= params.w && t.w > nearest.w) nearest = t, at = abs(k);
    }
    o_motion = nearest;
    o_across = vec4(float(at), 0.0, 0.0, 0.0);
#else
    const vec4 own = texelFetch(u_motion, ivec3(p, v_layer), 0);
    const vec2 texels = vec2(size) * 0.5; // texels for each unit of normalized device coordinates
    vec4 chosen = own;
    for (int k = -r; k <= r; ++k) {
        const ivec3 q = ivec3(clamp(p + ivec2(0, k), ivec2(0), last), v_layer);
        const vec4 t = texelFetch(u_near, q, 0);
        if (t.w <= own.w || t.w <= chosen.w) continue;
        const float away = max(float(abs(k)), texelFetch(u_across, q, 0).x);
        const float apart = length((t.xy - own.xy) * texels);
        if (away <= min(params.y, params.z * apart)) chosen = t;
    }
    o_motion = vec4(chosen.xyz, 0.0);
    gl_FragDepth = chosen.w;
#endif
}
