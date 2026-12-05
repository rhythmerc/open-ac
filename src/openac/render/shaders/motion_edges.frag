#version 450
// Space warp's motion with steady edges (render/forward.h, end_motion_edges): each texel the motion and depth of the
// nearest surface (the greatest depth: reversed depth) among some of the source's texels, whose w holds each texel's
// depth (0: nothing drawn). `params.x` says which:
// 0: of the motion drawn at twice the size, the four texels it covers and those half a texel around them (a near
//    surface's motion reaches a texel past its outline);
// 1, 2: of a picture of its own size, those `params.y` texels either side of it across (1) or down (2), the two in
//    turn the nearest in a square around each texel: a wider margin.
// `params.z` 1: the last pass, into the runtime's targets: the motion's w 0 and the depth written; else w the depth.

layout(location = 0) flat in int v_layer;

layout(set = 2, binding = 0) uniform sampler2DArray u_motion;

layout(set = 3, binding = 0) uniform MotionEdgesUniforms {
    vec4 params;
};

layout(location = 0) out vec4 o_motion;

void main() {
    const ivec2 last = textureSize(u_motion, 0).xy - 1;
    vec4 nearest = vec4(0.0);
    if (params.x < 0.5) {
        const ivec2 p = ivec2(gl_FragCoord.xy) * 2;
        for (int y = -1; y <= 2; ++y)
            for (int x = -1; x <= 2; ++x) {
                const vec4 t = texelFetch(u_motion, ivec3(clamp(p + ivec2(x, y), ivec2(0), last), v_layer), 0);
                if (t.w > nearest.w) nearest = t;
            }
    } else {
        const ivec2 p = ivec2(gl_FragCoord.xy);
        const ivec2 step = params.x < 1.5 ? ivec2(1, 0) : ivec2(0, 1);
        const int r = int(params.y + 0.5);
        for (int k = -r; k <= r; ++k) {
            const vec4 t = texelFetch(u_motion, ivec3(clamp(p + step * k, ivec2(0), last), v_layer), 0);
            if (t.w > nearest.w) nearest = t;
        }
    }
    const bool final_pass = params.z > 0.5;
    o_motion = vec4(nearest.xyz, final_pass ? 0.0 : nearest.w);
    gl_FragDepth = nearest.w;
}
