#version 450
// The puddles' map (render/forward.h draw_puddles; docs/RAIN.md "Puddles"): over a square of the world about the eyes,
// at each texel, how deep water would stand there against the road around it, in millimetres, and the road's height
// there. From the roads' top surface seen straight down (u_height: their depth, 0 where none), each texel's height
// against the mean of the road's heights on two rings about it (1.5 and 3.5 m): a dip, the low side of a crossfall at
// the road's edge and the road against a raised kerb lie below their surroundings and hold water; a crest, the crown and
// the high side lie above them and drain. Plus the pavement's own unevenness, which a mesh does not hold: value noise
// fixed in the world, up to 4 mm either way over 6 m and 1.5 mm over 2.2 m. Less on a steep grade, which drains its film
// faster: 1 mm per 1% past 2%. A texel off the road takes its road neighbours' mean height (so a road's edge filters
// smoothly), or none.

layout(set = 2, binding = 0) uniform highp sampler2D u_height;

layout(set = 3, binding = 0) uniform PuddleMapUniforms {
    vec4 at;     // xy: the map's corner (world x and z); z: a texel's side, metres; w: the map's side, texels
    vec4 height; // x: the height at depth 0 (world y); y: the metres from depth 0 to 1; z: the height the map's own
                 // heights are from (world y)
};

layout(location = 0) out vec4 o_map; // r: the road's height (from height.z), 1e4 none; g: the water's depth, mm; b, a: 0

uint pcg(uint v) {
    const uint state = v * 747796405u + 2891336453u;
    const uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

float hash(ivec2 p) { return float(pcg(uint(p.x) + pcg(uint(p.y)))) * (1.0 / 4294967295.0); }

// Value noise, 0..1, smooth between whole coordinates.
float noise(vec2 x) {
    const ivec2 i = ivec2(floor(x));
    vec2 f = fract(x);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + ivec2(1, 0)), f.x), mix(hash(i + ivec2(0, 1)), hash(i + ivec2(1, 1)), f.x), f.y);
}

// The road's height at a texel (world y), or none (depth 0: nothing drawn there).
bool road_at(ivec2 t, out float y) {
    const int side = int(at.w);
    if (t.x < 0 || t.y < 0 || t.x >= side || t.y >= side) return false;
    const float d = texelFetch(u_height, t, 0).r;
    y = height.x + d * height.y;
    return d > 0.0;
}

void main() {
    const ivec2 t = ivec2(gl_FragCoord.xy);
    float y = 0.0;
    const bool on = road_at(t, y);
    // The road's heights on two rings about the texel, eight each.
    const float k = 0.70710678;
    const vec2 ring[8] = vec2[8](vec2(1.0, 0.0), vec2(k, k), vec2(0.0, 1.0), vec2(-k, k), vec2(-1.0, 0.0), vec2(-k, -k),
                                 vec2(0.0, -1.0), vec2(k, -k));
    const float r1 = 1.5 / at.z, r2 = 3.5 / at.z;
    float h1[8], h2[8];
    bool in1[8], in2[8];
    float near_sum = 0.0, near_n = 0.0;
    for (int i = 0; i < 8; ++i) {
        in1[i] = road_at(t + ivec2(round(ring[i] * r1)), h1[i]);
        in2[i] = road_at(t + ivec2(round(ring[i] * r2)), h2[i]);
        if (in1[i]) near_sum += h1[i], near_n += 1.0;
    }
    if (!on) {
        if (near_n < 0.5) {
            o_map = vec4(1e4, 0.0, 0.0, 0.0);
            return;
        }
        y = near_sum / near_n; // (a road's edge: its neighbours' height, the water as on flat ground)
    }
    // Their mean, of those of this road (within half a metre of its height: not a deck over it or a road under it).
    float sum = 0.0, n = 0.0;
    for (int i = 0; i < 8; ++i) {
        if (in1[i] && abs(h1[i] - y) < 0.5) sum += h1[i], n += 1.0;
        if (in2[i] && abs(h2[i] - y) < 0.5) sum += h2[i], n += 1.0;
    }
    float depth = n > 0.5 ? clamp((sum / n - y) * 1000.0, -50.0, 50.0) : 0.0;
    // The grade, from the heights a metre either side where both are road.
    float hx0, hx1, hz0, hz1;
    const int d = max(int(round(1.0 / at.z)), 1);
    if (on && road_at(t + ivec2(d, 0), hx1) && road_at(t - ivec2(d, 0), hx0) && road_at(t + ivec2(0, d), hz1) && road_at(t - ivec2(0, d), hz0)) {
        const float grade = length(vec2(hx1 - hx0, hz1 - hz0)) / (2.0 * float(d) * at.z);
        depth -= 100.0 * clamp(grade - 0.02, 0.0, 0.2); // (a deck beside it: no more than a 22% grade)
    }
    // The pavement's unevenness, fixed in the world (the texel's middle).
    const vec2 p = at.xy + (vec2(t) + 0.5) * at.z;
    depth += (noise(p / 6.0) - 0.5) * 8.0 + (noise(p / 2.2 + 17.3) - 0.5) * 3.0;
    o_map = vec4(y - height.z, depth, 0.0, 0.0);
}
