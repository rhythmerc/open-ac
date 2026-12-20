#version 450
// Space warp's motion with steady edges (render/forward.h, end_motion_edges): across an edge in depth, one side's motion
// reaches past it over the other, as far as the two move apart (`params.z` texels for each texel a frame they move apart,
// at most `params.y`), so that the runtime's warp, which spreads each texel's motion over a grid, bends the side that
// reaches over rather than the one that keeps its place. Which side reaches:
// - limit.w 1, the slower side: the one moving slower against what the eyes' car carries (`held`), nearer or farther,
//   where one is at least `params.x` times as far as the other. The cabin, carried with the eyes, keeps its outline
//   against the scenery passing it; the scenery far beyond a barrier beside the car keeps its place against the barrier
//   passing below it.
// - limit.w 0, near things only: a thing within a few meters of the eyes (a depth of at least `params.w`) over what is
//   at least `params.x` times as far as it.
// The motion (u_motion) holds each texel's depth in w (reversed: the greater the nearer; 0: nothing drawn, the sky;
// marked for render/temporal.h: negative a moving item's, 1024 times it a mirror's).
// ACROSS: the first pass: among those `params.y` texels either side of each texel, the one that reaches it (judged as
//   the second pass judges, by its own depth and motion; the slowest, or the nearest near thing); else itself (near
//   things only: if it is a near thing; else none, w 0), for the rows above and below; into o_motion, and how many
//   texels across it is (and how fast it moves against the car, texels a frame) into o_across. Judging by the row's own
//   texel keeps a far reaching candidate from hiding a nearer one.
// Else the second: of the first's (u_near, its distances u_across) among those `params.y` texels above and below each
//   texel, the one that reaches it (the farther of the two distances at most its reach), taken over its own motion;
//   into the runtime's targets: the motion's w 0 and the depth written. Its motion then goes no farther than `limit.x`
//   texels a frame from the one it would have if it were carried with the eyes' car: the road beside an open car passes
//   by faster than the runtime can carry it.
// Where the slower side reaches, only as far is looked as anything could reach from (reach_of): most of a frame, the
// cabin and the sky among it, moves about as the car carries it, and nothing beside it is slower by enough to come over.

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
                 // z: above 0, the depth kept in w (for checks); w: 1 the slower side reaches, 0 near things only
    mat4 held[2]; // per view: this frame's normalized device coordinates -> the last frame's clip space, for a point
                  // carried with the car
    vec4 drawn;   // xy: the size of what this pass draws, in pixels (the second pass: the runtime's targets, which may be
                  // smaller than the motion: each pixel takes the motion's texel under its middle; 0: the motion's size);
                  // zw: per view, the most the motion of two things carried with the car differs within `params.y`
                  // texels, texels a frame (render/forward.h, carried_spread)
};

layout(location = 0) out vec4 o_motion;
#ifdef ACROSS
layout(location = 1) out vec4 o_across;
#endif

float depth_of(float w) { return w < -1.0 ? -w / 1024.0 : abs(w); }

// The motion (normalized device coordinates a frame, and depth) of a point at texel `at` (its middle, 0..1 of the picture) and
// reversed depth `depth`, were it carried with the eyes' car.
// (w 0: behind the last eyes, unknown)
vec4 carried_at(vec2 at, float depth) {
    const vec3 now = vec3(at.x * 2.0 - 1.0, 1.0 - at.y * 2.0, depth);
    const vec4 before = held[v_layer] * vec4(now, 1.0);
    if (before.w <= 0.0) return vec4(0.0);
    vec3 carried = now - before.xyz / before.w;
    carried.y *= limit.y;
    return vec4(carried, 1.0);
}

// How far, texels, anything can reach over a texel moving at `speed` against what the car carries. What takes it over moves
// slower still, so the two move apart by less than twice that and what their own places' carried motions differ by.
int reach_of(float speed) {
    return int(min(params.y, params.z * (2.002 * speed + (v_layer == 0 ? drawn.z : drawn.w))) + 1e-3);
}

void main() {
    const ivec2 size = textureSize(u_motion, 0).xy;
    const ivec2 last = size - 1;
    // Where this pixel is (0..1 of the picture), and the motion's texel there. (Distances below are the motion's texels.)
    const vec2 here = gl_FragCoord.xy / (drawn.x > 0.0 ? drawn.xy : vec2(size));
    const ivec2 p = min(ivec2(here * vec2(size)), last);
    const int r = int(params.y + 0.5);
    vec4 own = texelFetch(u_motion, ivec3(p, v_layer), 0);
    own.w = depth_of(own.w);
    const vec2 texels = vec2(size) * 0.5; // texels for each unit of normalized device coordinates
#ifdef ACROSS
    vec4 nearest = vec4(0.0);
    int at = 0;
    float slowest = 0.0;
    if (limit.w > 0.5) {
        const float own_speed = length((own.xy - carried_at((vec2(p) + 0.5) / vec2(size), own.w).xy) * texels);
        nearest = own, slowest = own_speed;
        const int n = reach_of(own_speed);
        for (int k = -n; k <= n; ++k) {
            if (k == 0) continue;
            const ivec2 q = clamp(p + ivec2(k, 0), ivec2(0), last);
            vec4 t = texelFetch(u_motion, ivec3(q, v_layer), 0);
            t.w = depth_of(t.w);
            if (t.w < own.w * params.x && own.w < t.w * params.x) continue; // no edge between them
            const float speed = length((t.xy - carried_at((vec2(q) + 0.5) / vec2(size), t.w).xy) * texels);
            if (speed >= slowest) continue;
            if (float(abs(k)) <= min(params.y, params.z * length((t.xy - own.xy) * texels))) nearest = t, at = abs(k), slowest = speed;
        }
    } else {
        for (int k = -r; k <= r; ++k) {
            vec4 t = texelFetch(u_motion, ivec3(clamp(p + ivec2(k, 0), ivec2(0), last), v_layer), 0);
            t.w = depth_of(t.w);
            if (t.w < params.w || t.w < own.w * params.x || t.w <= nearest.w) continue;
            if (float(abs(k)) <= min(params.y, params.z * length((t.xy - own.xy) * texels))) nearest = t, at = abs(k);
        }
        if (nearest.w == 0.0 && own.w >= params.w) nearest = own;
    }
    o_motion = nearest;
    o_across = vec4(float(at), slowest, 0.0, 0.0);
#else
    vec4 chosen = own;
    if (limit.w > 0.5) {
        float slowest = length((own.xy - carried_at(here, own.w).xy) * texels);
        const int n = reach_of(slowest);
        for (int k = -n; k <= n && n > 0; ++k) {
            const ivec3 q = ivec3(clamp(p + ivec2(0, k), ivec2(0), last), v_layer);
            const vec2 across = texelFetch(u_across, q, 0).xy;
            if (across.y >= slowest) continue;
            const vec4 t = texelFetch(u_near, q, 0);
            if (t.w < own.w * params.x && own.w < t.w * params.x) continue;
            const float away = max(float(abs(k)), across.x);
            if (away <= min(params.y, params.z * length((t.xy - own.xy) * texels))) chosen = t, slowest = across.y;
        }
    } else {
        for (int k = -r; k <= r; ++k) {
            const ivec3 q = ivec3(clamp(p + ivec2(0, k), ivec2(0), last), v_layer);
            const vec4 t = texelFetch(u_near, q, 0);
            if (t.w < own.w * params.x || t.w <= chosen.w) continue;
            const float away = max(float(abs(k)), texelFetch(u_across, q, 0).x);
            const float apart = length((t.xy - own.xy) * texels);
            if (away <= min(params.y, params.z * apart)) chosen = t;
        }
    }
    if (limit.x > 0.0 && chosen.w > 0.0) {
        const vec4 carried = carried_at(here, chosen.w);
        const vec3 apart = chosen.xyz - carried.xyz;
        if (carried.w > 0.0) chosen.xyz = carried.xyz + apart * min(1.0, limit.x / max(length(apart.xy * texels), 1e-6));
    }
    o_motion = vec4(chosen.xyz, limit.z > 0.0 ? chosen.w : 0.0);
    gl_FragDepth = chosen.w;
#endif
}
