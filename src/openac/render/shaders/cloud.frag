#version 450
// A cloud's picture into the cloud map: its shade (the picture's alpha: the cloud's own light and dark) times its
// alpha, and its alpha, each over what is there (blended: one, one minus the alpha).

layout(location = 0) in vec2 v_uv;

layout(set = 2, binding = 0) uniform sampler2D picture;

layout(location = 0) out vec4 o_color;

void main() {
    const vec4 t = texture(picture, v_uv);
    o_color = vec4(t.a * t.a, t.a, 0.0, t.a);
}
