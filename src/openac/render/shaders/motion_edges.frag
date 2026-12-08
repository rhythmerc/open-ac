#version 450
// Space warp's motion with steady edges (render/forward.h, end_motion_edges): a near thing's motion reaches past its
// outline over the scenery beside it, as far as the two move apart: `params.z` texels for each texel a frame they move
// apart, at most `params.y`, and only over what is at least `params.x` times as far as it. The motion (u_motion) holds
// each texel's depth in w (reversed: the greater the nearer; 0: nothing drawn; marked for
// render/temporal.h: negative a moving item's, 1024 times it a mirror's); near things are those with a depth of
// at least `params.w` (within a few meters of the eyes).
// ACROSS: the first pass: among those `params.y` texels either side of each texel, the nearest near thing that reaches
//   it (judged as the second pass judges, by its own depth and motion); else itself if it is a near thing (what the
//   rows above and below may need of it); else none (w 0); into o_motion, and how many texels across it is into
//   o_across. Judging by the row's own texel keeps a far reaching near thing from hiding a near one.
// Else the second: of the first's (u_near, its distances u_across) among those `params.y` texels above and below each
//   texel, the nearest one that reaches it (far enough in front of it, and near enough: the farther of the two
//   distances at most its reach), taken over its own motion; into the runtime's targets: the motion's w 0 and the
//   depth written. Its motion then goes no farther than `limit.x` texels a frame from the one it would have if it were
//   carried with the eyes' car (`held`): the road beside an open car passes by faster than the runtime can carry it.

layout(location = 0) flat in int v_layer;

layout(set = 2, binding = 0) uniform sampler2DArray u_motion;
#ifndef ACROSS
layout(set = 2, binding = 1) uniform sampler2DArray u_near;
layout(set = 2, binding = 2) uniform sampler2DArray u_across;
#endif

layout(set = 3, binding = 0) uniform MotionEdgesUniforms {
    vec4 params; // x: how many times as far what it reaches over must be; y: the most texels; z: texels for each
                 // texel a frame of motion apart; w: the near things' depth
    vec4 limit;  // x: the most texels a frame from what the car carries (0: any); y: the motion's y sign (motion.frag);
                 // z: above 0, the depth kept in w (for checks)
    mat4 held[2]; // per view: this frame's normalized device coordinates -> the last frame's clip space, for a point
                  // carried with the car
};

layout(location = 0) out vec4 o_motion;
#ifdef ACROSS
layout(location = 1) out vec4 o_across;
#endif

float depth_of(float w) { return w < -1.0 ? -w / 1024.0 : abs(w); }

void main() {
    const ivec2 size = textureSize(u_motion, 0).xy;
    const ivec2 last = size - 1;
    const ivec2 p = ivec2(gl_FragCoord.xy);
    const int r = int(params.y + 0.5);
    vec4 own = texelFetch(u_motion, ivec3(p, v_layer), 0);
    own.w = depth_of(own.w);
    const vec2 texels = vec2(size) * 0.5; // texels for each unit of normalized device coordinates
#ifdef ACROSS
    vec4 nearest = vec4(0.0);
    int at = 0;
    for (int k = -r; k <= r; ++k) {
        vec4 t = texelFetch(u_motion, ivec3(clamp(p + ivec2(k, 0), ivec2(0), last), v_layer), 0);
        t.w = depth_of(t.w);
        if (t.w < params.w || t.w < own.w * params.x || t.w <= nearest.w) continue;
        if (float(abs(k)) <= min(params.y, params.z * length((t.xy - own.xy) * texels))) nearest = t, at = abs(k);
    }
    if (nearest.w == 0.0 && own.w >= params.w) nearest = own;
    o_motion = nearest;
    o_across = vec4(float(at), 0.0, 0.0, 0.0);
#else
    vec4 chosen = own;
    for (int k = -r; k <= r; ++k) {
        const ivec3 q = ivec3(clamp(p + ivec2(0, k), ivec2(0), last), v_layer);
        const vec4 t = texelFetch(u_near, q, 0);
        if (t.w < own.w * params.x || t.w <= chosen.w) continue;
        const float away = max(float(abs(k)), texelFetch(u_across, q, 0).x);
        const float apart = length((t.xy - own.xy) * texels);
        if (away <= min(params.y, params.z * apart)) chosen = t;
    }
    if (limit.x > 0.0 && chosen.w > 0.0) {
        const vec2 at = gl_FragCoord.xy / vec2(size);
        const vec3 now = vec3(at.x * 2.0 - 1.0, 1.0 - at.y * 2.0, chosen.w);
        const vec4 before = held[v_layer] * vec4(now, 1.0);
        if (before.w > 0.0) {
            vec3 carried = now - before.xyz / before.w;
            carried.y *= limit.y;
            const vec3 apart = chosen.xyz - carried;
            chosen.xyz = carried + apart * min(1.0, limit.x / max(length(apart.xy * texels), 1e-6));
        }
    }
    o_motion = vec4(chosen.xyz, limit.z > 0.0 ? chosen.w : 0.0);
    gl_FragDepth = chosen.w;
#endif
}
