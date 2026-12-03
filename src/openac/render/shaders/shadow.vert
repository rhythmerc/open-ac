#version 450
// The sun's shadow maps (render/forward.h): a mesh's depth seen from the sun, into one cascade's layer.

layout(location = 0) in vec3 a_pos;
layout(location = 2) in vec2 a_uv;

layout(set = 1, binding = 0) uniform ShadowVertexUniforms {
    mat4 light_vp; // world -> the cascade's map
    mat4 model;    // object -> world
};

layout(location = 0) out vec2 v_uv;

void main() {
    gl_Position = light_vp * (model * vec4(a_pos, 1.0));
    v_uv = a_uv;
}
