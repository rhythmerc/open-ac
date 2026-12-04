#version 450
#extension GL_GOOGLE_include_directive : require
// The sky's colour towards each pixel (sky.glsl), with the clouds from the cloud map (a cube: the clouds' shade in r,
// how much they hide in g; ForwardRenderer::set_clouds), written for the target as forward.frag does (decoded first
// when lit in linear light).

layout(location = 0) in vec3 v_dir;

layout(set = 3, binding = 0) uniform SkyFragmentUniforms {
    vec4 horizon;   // rgb, display space
    vec4 overhead;  // rgb, display space
    vec4 sun;       // xyz: towards the sun (world, unit)
    vec4 sun_color; // rgb: the sun's colour, display space
    vec4 target;    // x: the power the colour is raised to as it is written; w: 1 when lit in linear light
    vec4 ambient;   // rgb: the ambient light's colour, display space; w: the share of the sky the fog hides
    vec4 cloud_light; // sky.glsl cloud_color's `light`
    vec4 clouds;      // x: COVER (0: no clouds)
};

layout(set = 2, binding = 0) uniform mediump samplerCube cloud_map;

layout(location = 0) out vec4 o_color;

#include "sky.glsl"

void main() {
    const vec3 d = normalize(v_dir);
    mediump vec4 over = vec4(0.0);
    if (clouds.x > 0.0) {
        const mediump vec2 m = texture(cloud_map, d).rg;
        over = cloud_color(m.r, m.g, cloud_light, clouds.x);
    }
    mediump vec3 c = sky_color(d, sun.xyz, horizon.rgb, overhead.rgb, sun_color.rgb, ambient.rgb, ambient.w, over);
    if (target.w > 0.5) c = pow(c, vec3(2.2));
    if (target.x != 1.0) c = pow(max(c, vec3(0.0)), vec3(target.x));
    o_color = vec4(c, 1.0);
}
