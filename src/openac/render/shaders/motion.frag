#version 450
// Space warp's motion vectors (render/forward.h, draw_motion): each pixel's movement since the last frame in normalized
// device coordinates, this frame's minus the last's. y is given in the target's own direction (`params.x`: 1, or -1
// for y down the image). CUTOUT: alpha-tested materials leave nothing where their picture's alpha is at or below the
// threshold.

layout(location = 0) in vec4 v_now;
layout(location = 1) in vec4 v_last;
layout(location = 2) in vec2 v_uv;

layout(set = 3, binding = 0) uniform MotionFragmentUniforms {
    vec4 params; // x: y's sign; y: the alpha threshold (CUTOUT); z: 1 for the depth in w (else 0)
};

#ifdef CUTOUT
layout(set = 2, binding = 0) uniform sampler2D u_texture;
#endif

layout(location = 0) out vec4 o_motion;

void main() {
#ifdef CUTOUT
    if (texture(u_texture, v_uv).a <= params.y) discard;
#endif
    vec3 motion = v_now.xyz / v_now.w - v_last.xyz / v_last.w;
    motion.y *= params.x;
    o_motion = vec4(motion, params.z > 0.5 ? gl_FragCoord.z : 0.0);
}
