#version 450
// A lightning bolt (bolt.vert): a thin bright core (at least a pixel wide, from the angle a pixel spans) in a wide soft
// glow, a little blue-violet; or the clouds' glow about where it leaves them. Written as the brighter of it and what is
// there (MAX: the ribbons' overlaps at the joints add nothing), and the target's alpha taken to 0 where it shows when
// marked (a moving item's mark: temporal antialiasing takes no history there, a bolt being there for a few frames).

layout(location = 0) in vec3 v_at;
layout(location = 1) flat in vec2 v_shape;

layout(set = 3, binding = 0) uniform BoltFragmentUniforms {
    vec4 target; // x: the power the colour is raised to as it is written; y: 1 to mark the alpha; z: the glow's half width
};

layout(location = 0) out vec4 o_color;

void main() {
    const float light = v_at.z;
    vec3 c;
    if (v_shape.y > 0.5) {
        const float r = length(v_at.xy) / max(v_shape.x, 1e-6); // (0 at the top .. 1 at the glow's edge)
        c = vec3(0.55, 0.55, 0.8) * (light * 0.5 * exp(-r * r * 3.0));
    } else {
        // How far from the channel (a capsule about the segment), as an angle, and the angle a pixel spans there.
        const float d = length(vec2(v_at.x, max(abs(v_at.y) - v_shape.x, 0.0)));
        const float pixel = max(fwidth(v_at.x), 1e-6);
        const float core = clamp(1.0 - (d - 0.6 * pixel) / pixel, 0.0, 1.0);
        const float glow_w = max(target.z, 1e-6);
        const float glow = 0.55 * exp(-d / (0.08 * glow_w)) + 0.3 * exp(-d / (0.35 * glow_w));
        c = (vec3(1.0, 0.97, 1.0) * core + vec3(0.62, 0.58, 1.0) * glow) * light;
    }
    const vec3 out_c = target.x != 1.0 ? pow(max(c, vec3(0.0)), vec3(target.x)) : c;
    const float shows = max(max(c.r, c.g), c.b);
    o_color = vec4(out_c, target.y > 0.5 && shows > 0.02 ? 0.0 : 1.0);
}
