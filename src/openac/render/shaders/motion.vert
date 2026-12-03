#version 450
// Space warp's motion vectors (render/forward.h, draw_motion): both eyes in one multiview pass; each vertex where it is
// in this frame's views and where it was in the last frame's.
#extension GL_EXT_multiview : require

layout(location = 0) in vec3 a_pos;
layout(location = 2) in vec2 a_uv;

layout(set = 1, binding = 0) uniform MotionVertexUniforms {
    mat4 view_proj[2];      // world -> clip, per eye
    mat4 last_view_proj[2]; // the same the last frame
    mat4 model;             // object -> world, this frame
    mat4 last_model;        // object -> world the last frame
};

layout(location = 0) out vec4 v_now;
layout(location = 1) out vec4 v_last;
layout(location = 2) out vec2 v_uv;

void main() {
    const int view = int(gl_ViewIndex);
    v_now = view_proj[view] * (model * vec4(a_pos, 1.0));
    v_last = last_view_proj[view] * (last_model * vec4(a_pos, 1.0));
    gl_Position = v_now;
    v_uv = a_uv;
}
