#version 450
// The sky (render/forward.h): one triangle over the whole target at the far depth (0: reversed depth), so it is seen
// only where no mesh was drawn. Each pixel's direction from the eye, through the near plane. MULTIVIEW: both eyes in
// one draw, the eye from gl_ViewIndex.
#ifdef MULTIVIEW
#extension GL_EXT_multiview : require
#endif

layout(set = 1, binding = 0) uniform SkyVertexUniforms {
    mat4 inverse_view_proj[2]; // clip -> world, per eye
    vec4 eye_pos[2];
};

layout(location = 0) out vec3 v_dir;

void main() {
#ifdef MULTIVIEW
    const int view = int(gl_ViewIndex);
#else
    const int view = 0;
#endif
    const vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2) * 2.0 - 1.0; // (-1, -1), (3, -1), (-1, 3)
    gl_Position = vec4(p, 0.0, 1.0);
    const vec4 near = inverse_view_proj[view] * vec4(p, 1.0, 1.0);
    v_dir = near.xyz / near.w - eye_pos[view].xyz;
}
