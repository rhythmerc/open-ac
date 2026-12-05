#version 450
// Space warp's motion with steady edges (render/forward.h, end_motion_edges): near things' motion reaches past their
// outline where they stand well in front of what is beside them. The motion (u_motion) holds each texel's depth in w
// (reversed: the greater the nearer; 0: nothing drawn). `params.x` says which pass:
// 1: across: the nearest near-field surface (depth at least `params.w`) among those `params.y` texels either side of
//    it, or none (w 0);
// 2: down: the nearest of pass 1's (u_near) among those `params.y` texels above and below it (so the nearest in the
//    square around it), taken over its own motion when at least twice as near (the depth twice as great); into the
//    runtime's targets: the motion's w 0 and the depth written.

layout(location = 0) flat in int v_layer;

layout(set = 2, binding = 0) uniform sampler2DArray u_motion;
layout(set = 2, binding = 1) uniform sampler2DArray u_near;

layout(set = 3, binding = 0) uniform MotionEdgesUniforms {
    vec4 params;
};

layout(location = 0) out vec4 o_motion;

void main() {
    const ivec2 last = textureSize(u_motion, 0).xy - 1;
    const ivec2 p = ivec2(gl_FragCoord.xy);
    const int r = int(params.y + 0.5);
    vec4 nearest = vec4(0.0);
    if (params.x < 1.5) {
        for (int k = -r; k <= r; ++k) {
            const vec4 t = texelFetch(u_motion, ivec3(clamp(p + ivec2(k, 0), ivec2(0), last), v_layer), 0);
            if (t.w >= params.w && t.w > nearest.w) nearest = t;
        }
        o_motion = nearest;
        gl_FragDepth = nearest.w;
    } else {
        for (int k = -r; k <= r; ++k) {
            const vec4 t = texelFetch(u_near, ivec3(clamp(p + ivec2(0, k), ivec2(0), last), v_layer), 0);
            if (t.w > nearest.w) nearest = t;
        }
        vec4 chosen = texelFetch(u_motion, ivec3(p, v_layer), 0);
        if (nearest.w > 2.0 * chosen.w) chosen = nearest;
        o_motion = vec4(chosen.xyz, 0.0);
        gl_FragDepth = chosen.w;
    }
}
