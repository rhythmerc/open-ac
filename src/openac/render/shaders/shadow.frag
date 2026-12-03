#version 450
// The sun's shadow maps (render/forward.h): depth alone. CUTOUT: alpha-tested materials (leaves, fences) leave no depth
// where their picture's alpha is at or below the threshold.

#ifdef CUTOUT
layout(location = 0) in vec2 v_uv;

layout(set = 2, binding = 0) uniform sampler2D u_texture;

layout(set = 3, binding = 0) uniform ShadowFragmentUniforms {
    vec4 alpha_ref; // x: the threshold
};
#endif

void main() {
#ifdef CUTOUT
    if (texture(u_texture, v_uv).a <= alpha_ref.x) discard;
#endif
}
