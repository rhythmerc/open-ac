#version 450
// The puddles' map (render/forward.h draw_puddles; docs/RAIN.md "Puddles"), its two layers.
//
// Layer 0, over a square of the world about the eyes: at each texel, how deep water would collect there against the
// road around it, in millimetres, and the road's height there. From the roads' top surface seen straight down
// (u_height: their depth, 0 where none), each texel's height against the road on two rings about it (1.5 and 3.5 m),
// taken in opposite pairs: the mean of a pair less the texel's height is 0 on any plane (a crossfall, a grade), above 0
// in a hollow (a dip, a sag) and below it on a crest. A pair with one end off the road counts as level (nothing known
// beyond the road's edge holds water), and so does one across a step (more than 20 mm off its line). Less on a steep grade, which drains its film
// faster: 1 mm per 1% past 2%. Plus a wide unevenness fixed in the world, up to 3 mm either way over 6 m. A texel off
// the road takes its road neighbours' mean height (so a road's edge filters smoothly) and holds nothing, or is none.
//
// Layer 1, made once (height.w 1): the pavement's small hollows, which a mesh does not hold, in millimetres about 0,
// over a tile of kFinePeriod metres repeated over the world: gradient noise in four octaves, 2 m to 0.25 m. Its highest
// parts, past the water's level, are the puddles within a lane.

layout(set = 2, binding = 0) uniform highp sampler2D u_height;

layout(set = 3, binding = 0) uniform PuddleMapUniforms {
    vec4 at;     // xy: the map's corner (world x and z); z: a texel's side, metres; w: the map's side, texels
    vec4 height; // x: the height at depth 0 (world y); y: the metres from depth 0 to 1; z: the height the map's own
                 // heights are from (world y); w: 1 to make layer 1 instead
};

const float kFinePeriod = 16.0; // layer 1's tile, metres (forward.frag reads it so)

layout(location = 0) out vec4 o_map; // layer 0: r the road's height (from height.z), 1e4 none; g the water's depth, mm;
                                     // layer 1: r the hollows' depth, mm; the rest 0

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

// Gradient noise that repeats every `cells` cells, about -0.7..0.7.
float gradient_noise(vec2 x, int cells) {
    const ivec2 i = ivec2(floor(x));
    const vec2 f = fract(x), u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    float corner[4];
    for (int k = 0; k < 4; ++k) {
        const ivec2 o = ivec2(k & 1, k >> 1);
        const ivec2 c = (i + o) % cells;
        const float a = hash(c + ivec2(cells * 7919, 0)) * 6.2831853;
        corner[k] = dot(vec2(cos(a), sin(a)), f - vec2(o));
    }
    return mix(mix(corner[0], corner[1], u.x), mix(corner[2], corner[3], u.x), u.y);
}

// Layer 1 at a texel: four octaves over the tile (8 to 64 cells: 2 m to 0.25 m; the finer weak, so a puddle's edge is
// smooth), standard deviation about 2.8 mm.
float hollows(ivec2 t) {
    const vec2 q = (vec2(t) + 0.5) / at.w; // 0..1 over the tile
    return 12.0 * (gradient_noise(q * 8.0, 8) + 0.5 * gradient_noise(q * 16.0 + 0.37, 16) +
                   0.22 * gradient_noise(q * 32.0 + 0.71, 32) + 0.06 * gradient_noise(q * 64.0 + 0.13, 64));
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
    if (height.w > 0.5) {
        o_map = vec4(hollows(t), 0.0, 0.0, 0.0);
        return;
    }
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
    // The opposite pairs of this road (within half a metre of its height: not a deck over it or a road under it), each
    // its mean less the texel's height; a pair with an end off it, level, and one that bends by more than 20 mm: a step
    // (a kerb's face, a strip of road laid over another), not a hollow.
    float sum = 0.0, n = 0.0;
    for (int i = 0; i < 4; ++i) {
        const bool a1 = in1[i] && abs(h1[i] - y) < 0.5, b1 = in1[i + 4] && abs(h1[i + 4] - y) < 0.5;
        const bool a2 = in2[i] && abs(h2[i] - y) < 0.5, b2 = in2[i + 4] && abs(h2[i + 4] - y) < 0.5;
        const float m1 = 0.5 * (h1[i] + h1[i + 4]) - y, m2 = 0.5 * (h2[i] + h2[i + 4]) - y;
        if (a1 && b1 && abs(m1) < 0.02) sum += m1;
        if (a2 && b2 && abs(m2) < 0.02) sum += m2;
        n += float(a1 || b1) + float(a2 || b2);
    }
    float depth = on && n > 0.5 ? clamp(sum / n * 1000.0, -50.0, 50.0) : 0.0;
    // The grade, from the heights a metre either side where both are road.
    float hx0, hx1, hz0, hz1;
    const int d = max(int(round(1.0 / at.z)), 1);
    if (on && road_at(t + ivec2(d, 0), hx1) && road_at(t - ivec2(d, 0), hx0) && road_at(t + ivec2(0, d), hz1) && road_at(t - ivec2(0, d), hz0)) {
        const float grade = length(vec2(hx1 - hx0, hz1 - hz0)) / (2.0 * float(d) * at.z);
        depth -= 100.0 * clamp(grade - 0.02, 0.0, 0.2); // (a deck beside it: no more than a 22% grade)
    }
    // The pavement's unevenness, fixed in the world (the texel's middle).
    const vec2 p = at.xy + (vec2(t) + 0.5) * at.z;
    if (on) depth += (noise(p / 6.0) - 0.5) * 6.0;
    o_map = vec4(y - height.z, depth, 0.0, 0.0);
}
