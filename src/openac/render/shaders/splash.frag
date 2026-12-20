#version 450
// Rain landing (render/rain_drops.h SplashLayout): a ripple's ring (and a fainter one inside it, following), or a crown's
// rim of water and the drops thrown off its top; their light added, the target's alpha taken towards 0 as far as it
// shows (a moving item's mark: temporal antialiasing takes no history there).

layout(location = 0) in vec2 v_at;
layout(location = 1) in vec4 v_shape;
layout(location = 2) in vec4 v_color;

layout(set = 3, binding = 0) uniform SplashFragmentUniforms {
    vec4 target; // x: the power the colour is raised to as it is written; y: 1 to mark the alpha; w: the exposure's gain
};

layout(location = 0) out vec4 o_color;

void main() {
    float a;
    if (v_shape.x > 0.5) {
        const float r = length(v_at), ring = v_shape.y, width = v_shape.z * ring;
        const float outer = (r - ring) / width, inner = (r - ring * 0.55) / (width * 0.8);
        a = exp(-outer * outer) + 0.45 * smoothstep(0.25, 0.5, v_shape.w) * exp(-inner * inner);
        a *= step(r, 1.0);
    } else {
        // The rim: two walls leaning out as they rise, brightest low; drops off the top (three, by the side).
        const float x = abs(v_at.x), y = v_at.y;
        const float wall = (x - (0.45 + 0.4 * y)) / 0.16;
        a = exp(-wall * wall) * (1.0 - 0.6 * y);
        const vec2 d0 = (vec2(x, y) - vec2(0.9, 0.92)) / vec2(0.12, 0.1), d1 = (vec2(v_at.x, y) - vec2(0.0, 0.97)) / vec2(0.1, 0.08);
        a += 0.8 * exp(-dot(d0, d0)) + 0.5 * exp(-dot(d1, d1));
        a += 0.6 * exp(-y * y / 0.01) * (1.0 - x * x); // where it struck
    }
    a = clamp(a, 0.0, 1.0) * v_color.a;
    const vec3 seen = v_color.rgb * target.w;
    const vec3 light = target.x != 1.0 ? pow(max(seen, vec3(0.0)), vec3(target.x)) : seen;
    o_color = vec4(light * a, target.y > 0.5 ? min(a * 6.0, 1.0) : 0.0);
}
