#version 450
// Temporal antialiasing's pass (render/temporal.h): one triangle over the whole target. MULTIVIEW: both eyes in one
// draw, the eye from gl_ViewIndex.
#ifdef MULTIVIEW
#extension GL_EXT_multiview : require
#endif

layout(set = 1, binding = 0) uniform TemporalVertexUniforms {
    mat4 far_last[2]; // clip space this frame -> the last, for what is infinitely far
};

layout(location = 0) flat out int v_layer;
layout(location = 1) out vec2 v_ndc;
layout(location = 2) out vec3 v_far; // where a thing infinitely far in this pixel was the last frame (x, y, w)

void main() {
#ifdef MULTIVIEW
    v_layer = int(gl_ViewIndex);
#else
    v_layer = 0;
#endif
    const vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2) * 2.0 - 1.0; // (-1, -1), (3, -1), (-1, 3)
    gl_Position = vec4(p, 0.0, 1.0);
    v_ndc = p;
    v_far = (far_last[v_layer] * vec4(p, 0.001, 1.0)).xyw;
}
