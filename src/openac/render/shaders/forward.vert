#version 450
// The forward renderer's vertex shader (render/forward.h). MULTIVIEW: one draw for both eyes of a headset, the eye
// from gl_ViewIndex; else the eye from the uniforms (`eye`).
#ifdef MULTIVIEW
#extension GL_EXT_multiview : require
#endif

layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec3 a_normal;
layout(location = 2) in vec2 a_uv;
layout(location = 3) in vec4 a_color;

layout(set = 1, binding = 0) uniform VertexUniforms {
    mat4 view_proj[2]; // world -> clip, per eye
    mat4 model;        // object -> world (rigid: normals turn with it)
    vec4 eye;          // x: the eye drawn without MULTIVIEW
};

layout(location = 0) out vec3 v_normal;
layout(location = 1) out vec2 v_uv;
layout(location = 2) out vec4 v_color;

void main() {
#ifdef MULTIVIEW
    const int view = int(gl_ViewIndex);
#else
    const int view = int(eye.x);
#endif
    gl_Position = view_proj[view] * (model * vec4(a_pos, 1.0));
    v_normal = mat3(model) * a_normal;
    v_uv = a_uv;
    v_color = a_color;
}
