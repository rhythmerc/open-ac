#version 450
#extension GL_GOOGLE_include_directive : require
// The sky's colour towards each pixel (sky.glsl), written for the target as forward.frag does.

layout(location = 0) in vec3 v_dir;

layout(set = 3, binding = 0) uniform SkyFragmentUniforms {
    vec4 horizon;  // rgb
    vec4 overhead; // rgb
    vec4 sun;      // xyz: towards the sun (world, unit)
    vec4 sun_color; // rgb: the sun's light
    vec4 target;   // x: the power the colour is raised to as it is written
};

layout(location = 0) out vec4 o_color;

#include "sky.glsl"

void main() {
    mediump vec3 c = sky_color(normalize(v_dir), sun.xyz, horizon.rgb, overhead.rgb, sun_color.rgb);
    if (target.x != 1.0) c = pow(max(c, vec3(0.0)), vec3(target.x));
    o_color = vec4(c, 1.0);
}
