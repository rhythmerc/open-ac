#version 450
// Falling rain (render/rain_drops.h): a streak's light added, fading across it and towards its ends; the target's alpha
// taken towards 0 (a moving item's mark: temporal antialiasing takes no history there) as far as it shows.

layout(location = 0) in vec2 v_at;
layout(location = 1) in vec4 v_color;

layout(set = 3, binding = 0) uniform RainFragmentUniforms {
    vec4 target; // x: the power the colour is raised to as it is written; y: 1 to mark the alpha; w: the exposure's gain
};

layout(location = 0) out vec4 o_color;

void main() {
    const float across = 1.0 - v_at.x * v_at.x, along = v_at.y * (2.0 - v_at.y); // (brightest at the drop)
    const float a = v_color.a * across * along * smoothstep(0.0, 0.15, v_at.y);
    const vec3 seen = v_color.rgb * target.w;
    const vec3 light = target.x != 1.0 ? pow(max(seen, vec3(0.0)), vec3(target.x)) : seen;
    o_color = vec4(light * a, target.y > 0.5 ? min(a * 6.0, 1.0) : 0.0);
}
