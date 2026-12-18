#version 450
// The headset's loading screen (src/app/loading_screen.h): one triangle over the whole target, each pixel's direction from
// its eye and where that eye is. MULTIVIEW: both eyes in one draw, the eye from gl_ViewIndex.
#ifdef MULTIVIEW
#extension GL_EXT_multiview : require
#endif

layout(set = 1, binding = 0) uniform LoadingVertexUniforms {
    mat4 from_clip[2]; // clip -> the seated space less the eye's position, per eye
    vec4 eye[2];       // the eye there, m
};

layout(location = 0) out vec3 v_dir;
layout(location = 1) flat out vec3 v_eye;

void main() {
#ifdef MULTIVIEW
    const int view = int(gl_ViewIndex);
#else
    const int view = 0;
#endif
    const vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2) * 2.0 - 1.0; // (-1, -1), (3, -1), (-1, 3)
    gl_Position = vec4(p, 0.0, 1.0);
    const vec4 far = from_clip[view] * vec4(p, 0.001, 1.0);
    v_dir = far.xyz / far.w;
    v_eye = eye[view].xyz;
}
