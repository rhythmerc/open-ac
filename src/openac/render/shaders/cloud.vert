#version 450
// A cloud's quad into a face of the cloud map (render/forward.h ForwardRenderer::set_clouds): its corners one unit away
// from the eyes, the face's view at the origin.

layout(set = 1, binding = 0) uniform CloudVertexUniforms {
    mat4 view_proj;
    vec4 centre; // xyz: towards the quad's middle
    vec4 right;  // xyz: half its width, towards its picture's right
    vec4 up;     // xyz: half its height, towards its picture's top
};

layout(location = 0) out vec2 v_uv;

void main() {
    const int k = gl_VertexIndex < 3 ? gl_VertexIndex : 6 - gl_VertexIndex; // two triangles: 0 1 2, 3 2 1
    const vec2 p = vec2(k & 1, k >> 1) * 2.0 - 1.0;
    gl_Position = view_proj * vec4(centre.xyz + p.x * right.xyz + p.y * up.xyz, 1.0);
    v_uv = vec2(p.x + 1.0, 1.0 - p.y) * 0.5;
}
