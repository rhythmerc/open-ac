#version 450
// Space warp's motion vectors (render/forward.h, draw_motion): each pixel's movement since the last frame in normalized
// device coordinates, this frame's minus the last's. y is given in the target's own direction (`params.x`: 1, or -1
// for y down the image). CUTOUT: alpha-tested and blended materials leave nothing where their picture's alpha is at or
// below the threshold (`params.y`), unless (`params.w` above 0) it differs by `params.w` or more within the texel, in
// itself or times the color's brightness: detail drawn on glass.

layout(location = 0) in vec4 v_now;
layout(location = 1) in vec4 v_last;
layout(location = 2) in vec2 v_uv;

layout(set = 3, binding = 0) uniform MotionFragmentUniforms {
    vec4 params; // x: y's sign; y: the alpha threshold (CUTOUT); z: what the depth is written into w times (0: not at all; for
                 // render/temporal.h a moving item's -1, a mirror's -1024); w: the detail
                 // that counts (CUTOUT; 0: none)
    vec4 detail; // x: the bias to the eyes' mip level (CUTOUT; the log of their pixels for each of the target's, negated)
};

#ifdef CUTOUT
layout(set = 2, binding = 0) uniform sampler2D u_texture;
#endif

layout(location = 0) out vec4 o_motion;

void main() {
#ifdef CUTOUT
    const vec2 dx = dFdx(v_uv), dy = dFdy(v_uv);
    // (At the eyes' detail: a fence's wires, which this target's own would blur into its holes, where the eyes see them.)
    if (texture(u_texture, v_uv, detail.x).a <= params.y) {
        if (params.w <= 0.0) discard;
        // Nine looks over the texel, each at a third of its size.
        vec2 lo = vec2(1e9), hi = vec2(-1e9);
        for (int j = -1; j <= 1; ++j)
            for (int i = -1; i <= 1; ++i) {
                const vec4 t = textureGrad(u_texture, v_uv + (dx * float(i) + dy * float(j)) / 3.0, dx / 3.0, dy / 3.0);
                const vec2 s = vec2(t.a, dot(t.rgb, vec3(0.299, 0.587, 0.114)) * t.a);
                lo = min(lo, s), hi = max(hi, s);
            }
        if (max(hi.x - lo.x, hi.y - lo.y) < params.w) discard;
    }
#endif
    vec3 motion = v_now.xyz / v_now.w - v_last.xyz / v_last.w;
    motion.y *= params.x;
    o_motion = vec4(motion, gl_FragCoord.z * params.z);
}
