#version 450
// Rain on the windscreen (render/windscreen.h): the glass's mesh drawn again over itself, as forward.vert places it, with
// where each point is in the glass's own frame. MULTIVIEW: both eyes in one draw, the eye from gl_ViewIndex.
#ifdef MULTIVIEW
#extension GL_EXT_multiview : require
#endif

layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec3 a_normal;

layout(set = 1, binding = 0) uniform WindscreenVertexUniforms {
    mat4 view_proj[2]; // world -> clip, per eye
    mat4 model;        // object -> world
    mat4 to_glass;     // the mesh's frame (the car's) -> the glass's (x across, y up along it, z out of it), metres
};

layout(location = 0) out vec3 v_glass;          // the point in the glass's frame
layout(location = 1) out vec3 v_world;
layout(location = 2) out mediump float v_facing; // how squarely the mesh faces as the glass does (0 edge on .. 1)
layout(location = 3) flat out int v_view;

void main() {
#ifdef MULTIVIEW
    const int view = int(gl_ViewIndex);
#else
    const int view = 0;
#endif
    vec4 world = model * vec4(a_pos, 1.0);
    gl_Position = view_proj[view] * world;
    v_world = world.xyz;
    v_glass = (to_glass * vec4(a_pos, 1.0)).xyz;
    v_facing = abs((to_glass * vec4(a_normal, 0.0)).z);
    v_view = view;
}
