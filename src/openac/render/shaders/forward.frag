#version 450
// The forward renderer's fragment shader (render/forward.h). The texture times the vertex colour, lit by one sun
// (diffuse and Blinn-Phong specular) and an ambient light, weighted by the material's own numbers, plus its
// emission. An opaque mesh writes alpha 1: its picture's alpha is a mask for other uses (a car's paint keeps its
// reflection weight there). Pictures hold display-referred colours: decoded to linear to be lit, encoded again for the target (by
// the target itself when it is sRGB).

layout(location = 0) in vec3 v_normal;
layout(location = 1) in vec2 v_uv;
layout(location = 2) in vec4 v_color;
layout(location = 3) in vec3 v_to_eye;

layout(set = 2, binding = 0) uniform sampler2D u_texture;

layout(set = 3, binding = 0) uniform FragmentUniforms {
    vec4 sun;      // xyz: towards the sun (world, unit); w: its strength
    vec4 ambient;  // rgb: the ambient light
    vec4 material; // x ambient, y diffuse, z specular weights; w specular exponent
    vec4 emission; // rgb: emitted light; w: alpha test threshold (< 0: none)
    vec4 target;   // x: 1 when the target encodes sRGB itself; y: 1 when the mesh is blended (else its alpha is a mask)
};

layout(location = 0) out vec4 o_color;

void main() {
    vec4 c = texture(u_texture, v_uv) * v_color;
    if (c.a <= emission.w) discard;
    vec3 base = pow(c.rgb, vec3(2.2));
    vec3 n = normalize(v_normal);
    if (!gl_FrontFacing) n = -n;
    vec3 v = normalize(v_to_eye);
    float lambert = max(dot(n, sun.xyz), 0.0);
    vec3 h = normalize(sun.xyz + v);
    float spec = lambert > 0.0 ? pow(max(dot(n, h), 0.0), max(material.w, 1.0)) : 0.0;
    vec3 lit = base * (ambient.rgb * material.x + vec3(sun.w * material.y * lambert)) + vec3(sun.w * material.z * spec) + emission.rgb;
    if (target.x < 0.5) lit = pow(max(lit, vec3(0.0)), vec3(1.0 / 2.2));
    o_color = vec4(lit, target.y > 0.5 ? c.a : 1.0);
}
