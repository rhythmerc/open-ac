#version 450
// The forward renderer's vertex shader (render/forward.h). MULTIVIEW: one draw for both eyes of a headset, the eye
// from gl_ViewIndex; else the eye in view_proj[0] and eye_pos[0].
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
    vec4 eye_pos[2];   // each eye in the world (unused here: the fragment shader has the pass's)
};

layout(location = 0) out mediump vec3 v_normal;
layout(location = 1) out vec2 v_uv;
layout(location = 2) out mediump vec4 v_color;
layout(location = 4) out vec3 v_world;
layout(location = 5) out vec2 v_model; // the position in the model's own frame (metres), across the ground: x and z
layout(location = 6) out mediump vec3 v_bent;  // where the vertex sees the sky (world; render/sky_visibility.h)
layout(location = 7) flat out int v_view; // the eye drawn (0 without multiview)

void main() {
#ifdef MULTIVIEW
    const int view = int(gl_ViewIndex);
#else
    const int view = 0;
#endif
    vec4 world = model * vec4(a_pos, 1.0);
    gl_Position = view_proj[view] * world;
    v_normal = mat3(model) * a_normal;
    v_uv = a_uv;
    v_color = a_color;
    v_world = world.xyz;
    v_model = a_pos.xz;
    v_bent = mat3(model) * (a_color.rgb * 2.0 - 1.0);
    v_view = view;
}
