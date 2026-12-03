#version 450
// The forward renderer's fragment shader (render/forward.h). The texture times the vertex colour (and times its
// material's detail pictures, render/surface.h), lit by one sun (diffuse and Blinn-Phong specular, both dimmed by its
// shadow maps) and an ambient light, weighted by the material's own numbers, plus its emission. An opaque mesh writes
// alpha 1: its picture's alpha is a mask for other uses (a car's paint keeps its reflection weight there). Pictures hold
// display-referred colours: decoded to linear to be lit, encoded again for the target (by the target itself when it is
// sRGB).

layout(location = 0) in vec3 v_normal;
layout(location = 1) in vec2 v_uv;
layout(location = 2) in vec4 v_color;
layout(location = 3) in vec3 v_to_eye;
layout(location = 4) in vec3 v_world;
layout(location = 5) in vec3 v_model;

layout(set = 2, binding = 0) uniform sampler2D u_texture;
layout(set = 2, binding = 1) uniform sampler2D u_mask;
layout(set = 2, binding = 2) uniform sampler2D u_detail_r;
layout(set = 2, binding = 3) uniform sampler2D u_detail_g;
layout(set = 2, binding = 4) uniform sampler2D u_detail_b;
layout(set = 2, binding = 5) uniform sampler2D u_detail_a;
layout(set = 2, binding = 6) uniform sampler2DArrayShadow u_shadow; // a layer per cascade

layout(set = 3, binding = 0) uniform FragmentUniforms {
    vec4 sun;      // xyz: towards the sun (world, unit); w: its strength
    vec4 ambient;  // rgb: the ambient light
    vec4 material; // x ambient, y diffuse, z specular weights; w specular exponent
    vec4 emission; // rgb: emitted light; w: alpha test threshold (< 0: none)
    vec4 target;   // x: 1 when the target encodes sRGB itself; y: 1 when the mesh is blended (else its alpha is a mask)
    vec4 layers;   // x: 0 the texture alone, 1 times detail r at the UVs times scale.x, 2 times the four details weighed by
                   // the mask, each at the model's x and z (metres) times its scale, their alpha the specular's weight;
                   // y: gain
    vec4 scale;    // the details' multipliers (r, g, b, a)
};

layout(set = 3, binding = 1) uniform ShadowUniforms {
    mat4 shadow_vp[3]; // world -> each cascade's map (x, y -1..1, depth 0..1 from the sun's side)
    vec4 shadow_texel; // each cascade's texel, metres
    vec4 shadow;       // x: cascades (0: no shadows); y: 1 / the map's size; z, w: faded out from z to w metres away
};

layout(location = 0) out vec4 o_color;

// How much of the sun reaches this point (0..1): the first cascade that holds it, nine bilinear comparisons (PCF) a
// texel apart. The point moves along its normal by a texel or two first (more where the surface turns from the sun),
// clear of the depths its own surface left in the map.
float sunlight(vec3 n, float ndotl) {
    const int count = int(shadow.x);
    const float dist = length(v_to_eye);
    if (count == 0 || dist >= shadow.w) return 1.0;
    for (int i = 0; i < count; ++i) {
        const vec3 p = v_world + n * (shadow_texel[i] * (1.0 + 2.0 * (1.0 - ndotl)));
        const vec4 c = shadow_vp[i] * vec4(p, 1.0);
        const vec2 uv = vec2(c.x * 0.5 + 0.5, 0.5 - c.y * 0.5);
        const float edge = 2.0 * shadow.y;
        if (any(lessThan(uv, vec2(edge))) || any(greaterThan(uv, vec2(1.0 - edge))) || c.z > 1.0) continue;
        float lit = 0.0;
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x) lit += texture(u_shadow, vec4(uv + vec2(x, y) * shadow.y, float(i), c.z));
        return mix(lit / 9.0, 1.0, smoothstep(shadow.z, shadow.w, dist));
    }
    return 1.0;
}

void main() {
    vec4 c = texture(u_texture, v_uv) * v_color;
    if (c.a <= emission.w) discard;
    float shine = 1.0; // the specular's weight
    if (layers.x > 1.5) {
        const vec4 w = texture(u_mask, v_uv);
        const vec2 at = v_model.xz;
        const vec4 d = w.r * texture(u_detail_r, at * scale.x) + w.g * texture(u_detail_g, at * scale.y) +
                       w.b * texture(u_detail_b, at * scale.z) + w.a * texture(u_detail_a, at * scale.w);
        c.rgb *= d.rgb * layers.y;
        shine = d.a; // the details' alpha
    } else if (layers.x > 0.5) {
        c.rgb *= texture(u_detail_r, v_uv * scale.x).rgb * layers.y;
    }
    vec3 base = pow(max(c.rgb, vec3(0.0)), vec3(2.2));
    vec3 n = normalize(v_normal);
    if (!gl_FrontFacing) n = -n;
    vec3 v = normalize(v_to_eye);
    float lambert = max(dot(n, sun.xyz), 0.0);
    vec3 h = normalize(sun.xyz + v);
    float spec = lambert > 0.0 ? pow(max(dot(n, h), 0.0), max(material.w, 1.0)) : 0.0;
    float sunlit = lambert > 0.0 ? sunlight(n, lambert) * sun.w : 0.0;
    vec3 lit = base * (ambient.rgb * material.x + vec3(sunlit * material.y * lambert)) + vec3(sunlit * material.z * shine * spec) +
               emission.rgb;
    if (target.x < 0.5) lit = pow(max(lit, vec3(0.0)), vec3(1.0 / 2.2));
    o_color = vec4(lit, target.y > 0.5 ? c.a : 1.0);
}
