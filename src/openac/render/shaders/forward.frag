#version 450
// The forward renderer's fragment shader (render/forward.h): the texture times the vertex colour, lit by one sun and
// an ambient term. Textures hold display-referred colours: decoded to linear here, encoded again by the sRGB target.

layout(location = 0) in vec3 v_normal;
layout(location = 1) in vec2 v_uv;
layout(location = 2) in vec4 v_color;

layout(set = 2, binding = 0) uniform sampler2D u_texture;

layout(set = 3, binding = 0) uniform FragmentUniforms {
    vec4 sun;      // xyz: towards the sun (world, unit); w: its strength
    vec4 ambient;  // rgb
    vec4 material; // x: alpha test threshold (< 0: none); y: 1 when the target decodes sRGB itself
};

layout(location = 0) out vec4 o_color;

void main() {
    vec4 c = texture(u_texture, v_uv) * v_color;
    if (c.a <= material.x) discard;
    vec3 base = material.y > 0.5 ? pow(c.rgb, vec3(2.2)) : c.rgb;
    float lambert = max(dot(normalize(v_normal), sun.xyz), 0.0) * sun.w;
    vec3 lit = base * (ambient.rgb + vec3(lambert));
    o_color = vec4(lit, c.a);
}
