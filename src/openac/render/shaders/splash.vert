#version 450
// Rain landing (render/rain_drops.h SplashLayout): each instance a slot of one of the rectangles about the
// eyes (the near square, the rings' pinwheels) that, once its ring's period, puts a splash somewhere new in it, from its
// number and the period's; six vertices each, no vertex buffer. On firm ground under standing water in the near square a
// share of them ring out as ripples (a flat quad on the ground, a ring growing and fading); the rest throw up a crown
// (an upright quad turned towards the middle of the eyes, rising and falling), the rings' larger. MULTIVIEW: both eyes
// in one draw, the eye from gl_ViewIndex.
#ifdef MULTIVIEW
#extension GL_EXT_multiview : require
#endif

layout(set = 1, binding = 0) uniform SplashVertexUniforms {
    mat4 view_proj[2]; // world -> clip, per eye
    vec4 head;         // xyz: the middle of the eyes; w: the time, seconds (modulo many periods)
    vec4 motion;       // xyz: the eyes' velocity, m/s (a slot's rectangle is where they were as its splash landed); w: sections
    vec4 timing;       // x: a crown's alpha out of the headlamps' beams, times (full in them); z: a crown's life; w: a ripple's
    vec4 look;         // x: the share of splashes on firm ground that ripple; y: their size; z: their alpha; w: least angle
    vec4 color;        // rgb: their own light; w: lamps
    vec4 crown;        // x, y: a near crown's height and width at its fullest, metres; z: the knee its light eases past; w: a ripple's alpha, times
    vec4 lamp_at[2];   // xyz: a lamp's place; w: its range
    vec4 lamp_dir[2];  // xyz: where it shines; w: the cosine of half its cone
    vec4 lamp_color[2];
    vec4 ground_at[3];   // a ring's ground grid: xy its corner (x, z); z: a cell's side, metres (0: none); w: cells a side
    vec4 ring_edges[3];  // a ring's fades (the larger distance across the ground): x..y in (x = y: none), z..w out
    vec4 ring_look[3];   // x: its splashes' size, times the near ones'; y: a slot's period; z: 1 its splashes ripple; w: its crowns' alpha, times
    vec4 section_at[9];  // a rectangle's corner (x, z from the eyes) and its size
    vec4 section_of[9];  // x: its first slot; y: its slots; z: its ring
    // The lights on the ground (ShadowUniforms' alike): x their levels (0: none); y one over level 0's half side; zw the
    // levels' middle (world x and z); each level's corner (xy) and one over its side (z); z of ground_more: -1 where the
    // maps' rows run against the world's z (+-2: and its columns against x); w: how much of their light this takes.
    vec4 ground;
    vec4 ground_level[6];
    vec4 ground_more;
};

// The rings' ground grids, a cell each (16 x 16 a grid): the ground's height at its middle, its slope along x and along
// z, its kind (0 none, 1 soft ground, 2 firm: the road, kerbs, the pit lane).
layout(std430, set = 0, binding = 1) readonly buffer SplashGround {
    vec4 cells_of[];
};

// The lights on the ground's colour (forward.frag's u_ground_lit), a layer a level.
layout(set = 0, binding = 0) uniform mediump sampler2DArray u_ground_lit;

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

// The track's lights reaching the ground below `p` (render/forward.h set_ground_lights: the lights on the ground's
// maps about the eyes, a layer a level, each level twice the last's side), their colour; none where there are none.
vec3 ground_light(vec3 p) {
    if (ground.x < 0.5) return vec3(0.0);
    const vec2 rel = p.xz - ground.zw;
    const float level = max(ceil(log2(max(max(abs(rel.x), abs(rel.y)) * ground.y, 1e-6))), 0.0);
    if (level >= ground.x) return vec3(0.0);
    const vec4 lv = ground_level[int(level)];
    vec3 st = vec3((p.xz - lv.xy) * lv.z, level);
    if (ground_more.z < 0.0) st.y = 1.0 - st.y;
    if (abs(ground_more.z) > 1.5) st.x = 1.0 - st.x;
    return textureLod(u_ground_lit, st, 0.0).rgb;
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
    // Its rectangle and its ring.
    int section = 0;
    const int sections = int(motion.w);
    while (section + 1 < sections && float(id) >= section_of[section].x + section_of[section].y) ++section;
    const int ring = int(section_of[section].z);
    const uint key = id - uint(section_of[section].x) + uint(section) * 1000003u;
    // Where this slot is in its period, and which period (each its own splash).
    const float period = ring_look[ring].y;
    const vec3 slot = hash3(key);
    const float cycles = head.w / period + slot.x;
    const float age_s = fract(cycles) * period;
    const bool ripples = ring_look[ring].z > 0.5;
    if (!ripples && age_s >= timing.z) {
        hidden();
        return;
    }
    const vec3 s = hash3(key * 7919u + uint(floor(cycles)) * 104729u);
    // Its place: fixed in the world for its life, in its rectangle about where the eyes were as it landed.
    const vec2 lo = head.xz - motion.xz * age_s + section_at[section].xy, extent = section_at[section].zw;
    vec3 p = vec3(0.0);
    p.xz = lo + fract(s.xy - lo / extent) * extent;
    // How much its ring shows there (from the eyes now): in and out over its fades.
    const float out_m = max(abs(p.x - head.x), abs(p.z - head.z));
    const vec4 edges = ring_edges[ring];
    const float shown = (edges.y > edges.x ? smoothstep(edges.x, edges.y, out_m) : 1.0) * (1.0 - smoothstep(edges.z, edges.w, out_m));
    if (shown <= 0.0) {
        hidden();
        return;
    }
    const mat4 m = view_proj[view];
    const float margin = 0.3 * max(length(vec3(m[0][0], m[1][0], m[2][0])), length(vec3(m[0][1], m[1][1], m[2][1])));
    // Out of the view wherever the ground is within 6 m of 1.5 m below the eyes: nothing more (before reading it).
    {
        const vec4 cp = m * vec4(p.x, head.y - 1.5, p.z, 1.0), dy = 6.0 * abs(m[1]);
        if (cp.w + dy.w < 0.2 || any(greaterThan(abs(cp.xy) - cp.w, dy.xy + dy.w + margin))) {
            hidden();
            return;
        }
    }
    // The ground there.
    const vec4 at = ground_at[ring];
    if (at.z <= 0.0) {
        hidden();
        return;
    }
    const int cells = int(at.w);
    const ivec2 c = ivec2(floor((p.xz - at.xy) / at.z));
    if (any(lessThan(c, ivec2(0))) || any(greaterThanEqual(c, ivec2(cells)))) {
        hidden();
        return;
    }
    const vec4 g = cells_of[(ring * cells + c.y) * cells + c.x];
    if (g.w < 0.5) {
        hidden();
        return;
    }
    const vec2 middle = at.xy + (vec2(c) + 0.5) * at.z;
    p.y = g.x + g.y * (p.x - middle.x) + g.z * (p.z - middle.y);
    const bool ripple = ripples && g.w > 1.5 && s.z < look.x;
    const float life = ripple ? timing.w : timing.z;
    if (age_s >= life) {
        hidden();
        return;
    }
    const float age = age_s / life;
    // Out of the view (with a margin of 0.3 m): nothing more.
    {
        const vec4 cp = m * vec4(p, 1.0);
        if (cp.w < 0.2 || any(greaterThan(abs(cp.xy), vec2(cp.w + margin)))) {
            hidden();
            return;
        }
    }
    const vec3 to_head = head.xyz - p;
    const float distance = max(length(to_head), 0.05);
    // Fainter on soft ground and over its ring's fades.
    float alpha = look.z * shown * (g.w > 1.5 ? 1.0 : 0.45);
    // Its size: the drop's (a spread, larger in heavier rain), its ring's larger.
    const float size = look.y * ring_look[ring].x * mix(0.6, 1.4, fract(s.z * 7.13 + s.x));
    vec2 q = vec2(corner == 1u || corner == 2u || corner == 4u ? 1.0 : 0.0, corner == 2u || corner == 4u || corner == 5u ? 1.0 : 0.0);
    vec3 world;
    if (ripple) {
        // On the ground's plane: a ring from 6 mm out to 3 to 7 cm, fading as it grows, fainter than a crown (a shallow
        // wave catching the sky).
        const vec3 ax = normalize(vec3(1.0, g.y, 0.0)), az = normalize(vec3(0.0, g.z, 1.0));
        const float radius = 0.006 + 0.05 * size * sqrt(age), half_side = radius * 1.25 + 0.008;
        const vec2 quad = q * 2.0 - 1.0;
        world = p + vec3(0.0, 0.012, 0.0) + (ax * quad.x + az * quad.y) * half_side;
        // Too small to see as a ring at its distance (under about 3 pixels across): fainter, not finer.
        const float seen = half_side / (distance * look.w);
        alpha *= 0.45 * (1.0 - age) * (1.0 - age) * smoothstep(1.5, 4.0, seen);
        alpha *= crown.w;
        v_at = quad;
        v_shape = vec4(1.0, radius / half_side, max(0.14, 1.5 / max(seen, 1e-3)), age);
    } else {
        // Upright, turned towards the middle of the eyes: a crown 2 to 5 cm high rising and falling back over its life,
        // widening as it does.
        const vec3 up = vec3(0.0, 1.0, 0.0);
        vec3 across = cross(up, to_head);
        across = dot(across, across) < 1e-8 ? vec3(1.0, 0.0, 0.0) : normalize(across);
        const float rise = sin(3.14159265 * min(age * 1.2, 1.0));
        const float least = distance * look.w;
        const float high = max(crown.x * size * rise, least), wide = max(crown.y * size * (0.6 + 0.8 * age), 2.0 * least);
        world = p + vec3(0.0, 0.004, 0.0) + across * ((q.x - 0.5) * wide) + up * (q.y * high);
        alpha *= (1.0 - age * age) * min(crown.x * size * rise / high, 1.0) * min(crown.y * size / wide * 2.0, 1.0);
        v_at = vec2(q.x * 2.0 - 1.0, q.y);
        v_shape = vec4(0.0, 0.0, 0.0, age);
    }
    // Its light: the sky's, the track's lamps' on the ground there, and a lamp's where it is in the beam.
    vec3 light = color.rgb + ground_light(p) * ground_more.w;
    float beamed = 0.0; // how far it is in a beam: a crown there fully opaque, out of them timing.x as opaque
    for (int i = 0; i < int(color.w); ++i) {
        const vec3 d = p - lamp_at[i].xyz;
        const float r = length(d);
        if (r < lamp_at[i].w) {
            const float in_beam = smoothstep(lamp_dir[i].w, mix(lamp_dir[i].w, 1.0, 0.4), dot(d / max(r, 1e-3), lamp_dir[i].xyz));
            const float fade = 1.0 - r / lamp_at[i].w;
            light += lamp_color[i].rgb * (in_beam * fade * fade);
            beamed = max(beamed, in_beam * fade);
        }
    }
    if (!ripple) {
        // A crown is clear water: in a lamp it glints, it does not glow white. Its light eased off past a knee (a crown in
        // a beam brighter by less than the beam), and a ring's crowns, drawn larger to be seen far off, as much fainter
        // as they are drawn larger (as much light in all as a near one's; ring_look's w).
        const float peak = max(light.r, max(light.g, light.b));
        light *= 1.0 / (1.0 + peak / crown.z);
        alpha *= ring_look[ring].w * mix(timing.x, 1.0, beamed);
    }
    gl_Position = view_proj[view] * vec4(world, 1.0);
    v_color = vec4(light, alpha);
}
