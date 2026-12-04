#version 450
// Space warp's motion with steady edges (render/forward.h, end_motion_edges): each texel the motion and depth of the
// nearest surface (the greatest depth: reversed depth) of the motion drawn at twice the size (whose w holds each texel's
// depth; 0: nothing drawn) among the four texels it covers and those half a texel around them: a near surface's motion
// reaches a texel past its outline, so a texel blended with its neighbours still has it at the outline.

layout(location = 0) flat in int v_layer;

layout(set = 2, binding = 0) uniform sampler2DArray u_motion;

layout(location = 0) out vec4 o_motion;

void main() {
    const ivec2 p = ivec2(gl_FragCoord.xy) * 2;
    const ivec2 last = textureSize(u_motion, 0).xy - 1;
    vec4 nearest = vec4(0.0);
    for (int y = -1; y <= 2; ++y)
        for (int x = -1; x <= 2; ++x) {
            const vec4 t = texelFetch(u_motion, ivec3(clamp(p + ivec2(x, y), ivec2(0), last), v_layer), 0);
            if (t.w > nearest.w) nearest = t;
        }
    o_motion = vec4(nearest.xyz, 0.0);
    gl_FragDepth = nearest.w;
}
