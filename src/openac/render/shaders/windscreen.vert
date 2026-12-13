#version 450
// Rain on the car's glass (render/windscreen.h): the glass's mesh drawn again over itself, as forward.vert places it, with
// where each point is in the windscreen's own frame and in the car's, and the way it faces in the car's. MULTIVIEW: both
// eyes in one draw, the eye from gl_ViewIndex.
#ifdef MULTIVIEW
#extension GL_EXT_multiview : require
#endif

layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec3 a_normal;

layout(set = 1, binding = 0) uniform WindscreenVertexUniforms {
    mat4 view_proj[2]; // world -> clip, per eye
    mat4 model;        // object -> world
    mat4 to_glass;     // the car's frame -> the windscreen's (x across, y up along it, z out of it), metres
    mat4 to_car;       // the mesh's frame -> the car's
};

layout(location = 0) out vec3 v_glass;          // the point in the windscreen's frame
layout(location = 1) out vec3 v_world;
layout(location = 2) out mediump float v_facing; // how squarely the mesh faces as the windscreen does (0 edge on .. 1)
layout(location = 3) flat out int v_view;
layout(location = 4) out vec3 v_car;            // the point in the car's frame
layout(location = 5) out mediump vec3 v_normal; // the way it faces in the car's frame

void main() {
#ifdef MULTIVIEW
    const int view = int(gl_ViewIndex);
#else
    const int view = 0;
#endif
    vec4 world = model * vec4(a_pos, 1.0);
    gl_Position = view_proj[view] * world;
    v_world = world.xyz;
    v_car = (to_car * vec4(a_pos, 1.0)).xyz;
    v_glass = (to_glass * vec4(v_car, 1.0)).xyz;
    v_normal = (to_car * vec4(a_normal, 0.0)).xyz;
    v_facing = abs(normalize((to_glass * vec4(v_normal, 0.0)).xyz).z);
    v_view = view;
}
