#version 450
#extension GL_GOOGLE_include_directive : require
// The sky's colour towards each pixel (sky.glsl), written for the target as forward.frag does (decoded first when lit
// in linear light).

layout(location = 0) in vec3 v_dir;

layout(set = 3, binding = 0) uniform SkyFragmentUniforms {
    vec4 horizon;   // rgb, display space
    vec4 overhead;  // rgb, display space
    vec4 sun;       // xyz: towards the sun (world, unit)
    vec4 sun_color; // rgb: the sun's colour, display space
    vec4 target;    // x: the power the colour is raised to as it is written; w: 1 when lit in linear light
    vec4 ambient;   // rgb: the ambient light's colour, display space; w: the share of the sky the fog hides
};

layout(location = 0) out vec4 o_color;

#include "sky.glsl"

void main() {
    mediump vec3 c = sky_color(normalize(v_dir), sun.xyz, horizon.rgb, overhead.rgb, sun_color.rgb, ambient.rgb, ambient.w);
    if (target.w > 0.5) c = pow(c, vec3(2.2));
    if (target.x != 1.0) c = pow(max(c, vec3(0.0)), vec3(target.x));
    o_color = vec4(c, 1.0);
}
