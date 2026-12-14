#version 450
// Falling rain (render/rain_drops.h): a streak a drop, six vertices each, its place hashed from its number. No vertex
// buffer; lit by the sky, the track's lamps (the lights on the ground below it, where they are) and the player's
// headlamps. MULTIVIEW: both eyes in one draw, the eye from gl_ViewIndex.
#ifdef MULTIVIEW
#extension GL_EXT_multiview : require
#endif

layout(set = 1, binding = 0) uniform RainVertexUniforms {
    mat4 view_proj[2]; // world -> clip, per eye
    vec4 head;         // xyz: the middle of the eyes
    vec4 box;          // xyz: the box's size, metres; w: a streak's time (exposure), seconds
    vec4 offset;       // xyz: how far the rain has fallen and blown in all, modulo the box; w: a streak's longest, metres
    vec4 fall;         // xyz: the drops' velocity; w: a drop's width, metres
    vec4 viewer;       // xyz: the eyes' velocity; w: a streak's least width as seen, radians
    mat4 car;          // world -> the car's model
    vec4 car_lo;       // xyz: its box's least corner; w: 1 when there is one
    vec4 car_hi;       // xyz: its box's greatest corner; w: a near drop's alpha
    vec4 cover;        // xy: the cover grid's corner (x, z); z: a cell's side, metres (0: none); w: cells a side
    vec4 color;        // rgb: the drops' own light; w: lamps
    vec4 lamp_at[2];   // xyz: a lamp's place; w: its range
    vec4 lamp_dir[2];  // xyz: where it shines; w: the cosine of half its cone
    vec4 lamp_color[2];
    // The lights on the ground (ShadowUniforms' alike): x their levels (0: none); y one over level 0's half side; zw the
    // levels' middle (world x and z); each level's corner (xy) and one over its side (z); z of ground_more: -1 where the
    // maps' rows run against the world's z (+-2: and its columns against x); w: how much of their light this takes.
    vec4 ground;
    vec4 ground_level[6];
    vec4 ground_more;
    vec4 heights[144]; // the cover grid's heights, four a vec4 (24 x 24)
};

// The lights on the ground's colour (forward.frag's u_ground_lit), a layer a level.
layout(set = 0, binding = 0) uniform mediump sampler2DArray u_ground_lit;

layout(location = 0) out vec2 v_at;    // x: across the streak, -1 .. 1; y: along it, 0 at its tail .. 1 at the drop
layout(location = 1) out vec4 v_color; // rgb: its light; a: its alpha

// Three numbers 0 <= h < 1 from a drop's number (a 32-bit integer hash, three rounds).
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
    gl_Position = vec4(2.0, 2.0, 0.5, 1.0); // (outside the view: nothing drawn)
    v_at = vec2(0.0);
    v_color = vec4(0.0);
}

void main() {
#ifdef MULTIVIEW
    const int view = int(gl_ViewIndex);
#else
    const int view = 0;
#endif
    const uint corner = uint(gl_VertexIndex) % 6u;
    const vec3 seed = hash3(uint(gl_InstanceIndex));
    // Its place: fixed in the world, wrapped into the box about the eyes.
    const vec3 p = head.xyz + (fract((seed * box.xyz + offset.xyz - head.xyz) / box.xyz) - 0.5) * box.xyz;
    // Nothing more for a drop out of the view (most of the box), nor too near to see (its streak at most `longest`
    // and its width at most a few centimetres: a margin of 0.7 m about the view).
    {
        const vec4 c = view_proj[view] * vec4(p, 1.0);
        const mat4 m = view_proj[view]; // (a step d in the world moves clip x by its first row's dot d, at most its length)
        const float margin = 0.7 * max(length(vec3(m[0][0], m[1][0], m[2][0])), length(vec3(m[0][1], m[1][1], m[2][1])));
        if (c.w < 0.2 || any(greaterThan(abs(c.xy), vec2(c.w + margin)))) {
            hidden();
            return;
        }
    }
    // None in the car, nor under cover.
    if (car_lo.w > 0.5) {
        const vec3 q = (car * vec4(p, 1.0)).xyz;
        if (all(greaterThan(q, car_lo.xyz)) && all(lessThan(q, car_hi.xyz))) {
            hidden();
            return;
        }
    }
    float above = p.y - head.y + 1.5; // (its height over the ground: about the eyes' less 1.5 m where none is known)
    if (cover.z > 0.0) {
        const ivec2 c = ivec2(floor((p.xz - cover.xy) / cover.z));
        const int side = int(cover.w);
        if (all(greaterThanEqual(c, ivec2(0))) && all(lessThan(c, ivec2(side)))) {
            const int k = c.y * side + c.x;
            const float top = heights[k >> 2][k & 3];
            if (p.y < top) {
                hidden();
                return;
            }
            if (top > -1e29) above = p.y - top;
        }
    }
    // The streak: the way it moved relative to the eyes, at most `longest`.
    vec3 along = (fall.xyz - viewer.xyz) * box.w;
    const float length_now = length(along);
    if (length_now > offset.w) along *= offset.w / length_now;
    const vec3 to_head = head.xyz - p;
    const float distance = max(length(to_head), 0.05);
    // Across it, square to it and to the middle of the eyes (one shape for both eyes).
    vec3 side = cross(along, to_head);
    if (dot(side, side) < 1e-10) side = cross(vec3(0.0, 1.0, 0.0), to_head);
    side = normalize(side);
    const float least = distance * viewer.w, width = max(fall.w, least);
    // Fainter as it is drawn wider than it is, towards the box's sides and top, and very near.
    const vec3 from_head = abs(p - head.xyz) / (0.5 * box.xyz);
    float alpha = car_hi.w * (fall.w / width) * (1.0 - smoothstep(0.6, 1.0, max(max(from_head.x, from_head.z), from_head.y))) *
                  smoothstep(0.25, 1.0, distance);
    // Its light: the sky's, the track's lamps' as they reach the ground below it (fading above a lamp post's height),
    // and a lamp's where it is in the beam.
    vec3 light = color.rgb + ground_light(p) * (ground_more.w * (1.0 - smoothstep(4.0, 10.0, above)));
    for (int i = 0; i < int(color.w); ++i) {
        const vec3 d = p - lamp_at[i].xyz;
        const float r = length(d);
        if (r < lamp_at[i].w) {
            const float in_beam = smoothstep(lamp_dir[i].w, mix(lamp_dir[i].w, 1.0, 0.4), dot(d / max(r, 1e-3), lamp_dir[i].xyz));
            const float fade = 1.0 - r / lamp_at[i].w;
            light += lamp_color[i].rgb * (in_beam * fade * fade);
        }
    }
    // Corners: two triangles, (0, 0) (1, 0) (1, 1), (0, 0) (1, 1) (0, 1) as (across, along).
    const vec2 at = vec2(corner == 1u || corner == 2u || corner == 4u ? 1.0 : 0.0, corner == 2u || corner == 4u || corner == 5u ? 1.0 : 0.0);
    const vec3 world = p - along * (1.0 - at.y) + side * ((at.x - 0.5) * width);
    gl_Position = view_proj[view] * vec4(world, 1.0);
    v_at = vec2(at.x * 2.0 - 1.0, at.y);
    v_color = vec4(light, alpha);
}
