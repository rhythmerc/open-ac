#version 450
// Rain landing (render/rain_drops.h RainSplashes): each instance a slot that, once a period, puts a splash somewhere new
// on the ground about the eyes, from its number and the period's; six vertices each, no vertex buffer. On firm ground
// under standing water a share of them ring out as ripples (a flat quad on the ground, a ring growing and fading);
// the rest throw up a crown (an upright quad turned towards the middle of the eyes, rising and falling). MULTIVIEW: both
// eyes in one draw, the eye from gl_ViewIndex.
#ifdef MULTIVIEW
#extension GL_EXT_multiview : require
#endif

layout(set = 1, binding = 0) uniform SplashVertexUniforms {
    mat4 view_proj[2]; // world -> clip, per eye
    vec4 head;         // xyz: the middle of the eyes; w: the time, seconds (modulo many periods)
    vec4 timing;       // x: the square about the eyes they land in, metres; y: a slot's period; z: a crown's life; w: a ripple's
    vec4 look;         // x: the share of splashes on firm ground that ripple; y: their size; z: their alpha; w: least angle
    vec4 ground_at;    // xy: the ground grid's corner (x, z); z: a cell's side, metres (0: none); w: cells a side
    vec4 color;        // rgb: their own light; w: lamps
    vec4 lamp_at[2];   // xyz: a lamp's place; w: its range
    vec4 lamp_dir[2];  // xyz: where it shines; w: the cosine of half its cone
    vec4 lamp_color[2];
    vec4 ground[256];  // a cell each (16 x 16): the ground's height at its middle, its slope along x and along z, its kind
                       // (0 none, 1 soft ground, 2 firm: the road, kerbs, the pit lane)
};

layout(location = 0) out vec2 v_at;    // across the quad, -1 .. 1 each way (a crown: y 0 at its foot .. 1 at its top)
layout(location = 1) out vec4 v_shape; // x: 1 a ripple, 0 a crown; y: a ripple's ring's radius (of the quad's half), z: its width; w: its age
layout(location = 2) out vec4 v_color; // rgb: its light; a: its alpha

uint mix_bits(uint x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}
vec3 hash3(uint i) {
    const uint a = mix_bits(i * 3u + 0x9e3779b9u), b = mix_bits(a ^ 0x85ebca6bu), c = mix_bits(b ^ 0xc2b2ae35u);
    return vec3(uvec3(a, b, c) >> 8) * (1.0 / 16777216.0);
}

void hidden() {
    gl_Position = vec4(2.0, 2.0, 0.5, 1.0);
    v_at = vec2(0.0);
    v_shape = vec4(0.0);
    v_color = vec4(0.0);
}

void main() {
#ifdef MULTIVIEW
    const int view = int(gl_ViewIndex);
#else
    const int view = 0;
#endif
    const uint corner = uint(gl_VertexIndex) % 6u;
    const uint id = uint(gl_InstanceIndex);
    // Where this slot is in its period, and which period (each its own splash).
    const vec3 slot = hash3(id);
    const float cycles = head.w / timing.y + slot.x;
    const float age_s = fract(cycles) * timing.y;
    const vec3 s = hash3(id * 7919u + uint(floor(cycles)) * 104729u);
    // Its place: fixed in the world for its life, in the square about the eyes.
    const float side_m = timing.x;
    vec3 p = vec3(head.x + (fract(s.x - head.x / side_m) - 0.5) * side_m, 0.0, head.z + (fract(s.y - head.z / side_m) - 0.5) * side_m);
    // The ground there.
    if (ground_at.z <= 0.0) {
        hidden();
        return;
    }
    const int cells = int(ground_at.w);
    const ivec2 c = ivec2(floor((p.xz - ground_at.xy) / ground_at.z));
    if (any(lessThan(c, ivec2(0))) || any(greaterThanEqual(c, ivec2(cells)))) {
        hidden();
        return;
    }
    const vec4 g = ground[c.y * cells + c.x];
    if (g.w < 0.5) {
        hidden();
        return;
    }
    const vec2 middle = ground_at.xy + (vec2(c) + 0.5) * ground_at.z;
    p.y = g.x + g.y * (p.x - middle.x) + g.z * (p.z - middle.y);
    const bool ripple = g.w > 1.5 && s.z < look.x;
    const float life = ripple ? timing.w : timing.z;
    if (age_s >= life) {
        hidden();
        return;
    }
    const float age = age_s / life;
    // Out of the view (with a margin of 0.3 m): nothing more.
    {
        const vec4 cp = view_proj[view] * vec4(p, 1.0);
        const mat4 m = view_proj[view];
        const float margin = 0.3 * max(length(vec3(m[0][0], m[1][0], m[2][0])), length(vec3(m[0][1], m[1][1], m[2][1])));
        if (cp.w < 0.2 || any(greaterThan(abs(cp.xy), vec2(cp.w + margin)))) {
            hidden();
            return;
        }
    }
    const vec3 to_head = head.xyz - p;
    const float distance = max(length(to_head), 0.05);
    // Fainter towards the square's sides and far off.
    const vec2 from_head = abs(p.xz - head.xz) / (0.5 * side_m);
    float alpha = look.z * (1.0 - smoothstep(0.7, 1.0, max(from_head.x, from_head.y))) * (g.w > 1.5 ? 1.0 : 0.45);
    // Its size: the drop's (a spread, larger in heavier rain).
    const float size = look.y * mix(0.6, 1.4, fract(s.z * 7.13 + s.x));
    vec2 at = vec2(corner == 1u || corner == 2u || corner == 4u ? 1.0 : 0.0, corner == 2u || corner == 4u || corner == 5u ? 1.0 : 0.0);
    vec3 world;
    if (ripple) {
        // On the ground's plane: a ring from 6 mm out to 3 to 7 cm, fading as it grows, fainter than a crown (a shallow
        // wave catching the sky).
        const vec3 ax = normalize(vec3(1.0, g.y, 0.0)), az = normalize(vec3(0.0, g.z, 1.0));
        const float radius = 0.006 + 0.05 * size * sqrt(age), half_side = radius * 1.25 + 0.008;
        const vec2 q = at * 2.0 - 1.0;
        world = p + vec3(0.0, 0.012, 0.0) + (ax * q.x + az * q.y) * half_side;
        // Too small to see as a ring at its distance (under about 3 pixels across): fainter, not finer.
        const float seen = half_side / (distance * look.w);
        alpha *= 0.45 * (1.0 - age) * (1.0 - age) * smoothstep(1.5, 4.0, seen);
        v_at = q;
        v_shape = vec4(1.0, radius / half_side, max(0.14, 1.5 / max(seen, 1e-3)), age);
    } else {
        // Upright, turned towards the middle of the eyes: a crown 2 to 5 cm high rising and falling back over its life,
        // widening as it does.
        const vec3 up = vec3(0.0, 1.0, 0.0);
        vec3 across = cross(up, to_head);
        across = dot(across, across) < 1e-8 ? vec3(1.0, 0.0, 0.0) : normalize(across);
        const float rise = sin(3.14159265 * min(age * 1.2, 1.0));
        const float least = distance * look.w;
        const float high = max(0.035 * size * rise, least), wide = max(0.03 * size * (0.6 + 0.8 * age), 2.0 * least);
        world = p + vec3(0.0, 0.004, 0.0) + across * ((at.x - 0.5) * wide) + up * (at.y * high);
        alpha *= (1.0 - age * age) * min(0.035 * size * rise / high, 1.0) * min(0.03 * size / wide * 2.0, 1.0);
        v_at = vec2(at.x * 2.0 - 1.0, at.y);
        v_shape = vec4(0.0, 0.0, 0.0, age);
    }
    // Its light: the sky's, and a lamp's where it is in the beam.
    vec3 light = color.rgb;
    for (int i = 0; i < int(color.w); ++i) {
        const vec3 d = p - lamp_at[i].xyz;
        const float r = length(d);
        if (r < lamp_at[i].w) {
            const float in_beam = smoothstep(lamp_dir[i].w, mix(lamp_dir[i].w, 1.0, 0.4), dot(d / max(r, 1e-3), lamp_dir[i].xyz));
            const float fade = 1.0 - r / lamp_at[i].w;
            light += lamp_color[i].rgb * (in_beam * fade * fade);
        }
    }
    gl_Position = view_proj[view] * vec4(world, 1.0);
    v_color = vec4(light, alpha);
}
