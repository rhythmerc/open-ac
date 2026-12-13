#version 450
// Rain on the windscreen (render/windscreen.h): which drop, if any, covers this point of the glass, and how it looks.
// Each slot of the glass's grid (moving up it with the air's flow) holds the last drop the rain gave it, unless a wiper
// has passed over that drop since; a drop is a small lens: the world about the car (the reflection map) seen through it
// bent and upside down, darker towards its rim, with a glint of the sky. Blended over the glass; the target's alpha taken
// towards 0 as far as it shows (a moving item's mark).

layout(location = 0) in vec3 v_glass;
layout(location = 1) in vec3 v_world;
layout(location = 2) in mediump float v_facing;
layout(location = 3) flat in int v_view;

layout(set = 2, binding = 0) uniform mediump samplerCube u_world; // the reflection map

layout(set = 3, binding = 0) uniform WindscreenFragmentUniforms {
    vec4 eye[2];       // xyz: each eye in the world
    vec4 frame;        // x: a slot's side, metres; y: the flow, metres; z: the clock (drops given a slot); w: the share of slots filled
    vec4 look;         // x: the streak (0..1); y: the drops' size; z: the power the colour is raised to as written; w: 1 to mark the alpha
    vec4 extent;       // xy: the glass's least corner in its frame; zw: its greatest
    vec4 sky;          // rgb: the glint's colour; w: 1 when the reflection map is there (else the sky's colour stands in)
    vec4 axis_x;       // xyz: the glass's across, in the world; w: the slots' flow wrap (slots)
    vec4 axis_y;       // xyz: its up along it
    vec4 axis_z;       // xyz: out of it
    vec4 wiped[288];   // the clock at each wiped cell's last wipe (48 x 24, four a vec4)
};

layout(location = 0) out vec4 o_color;

uint mix_bits(uint x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}
vec4 hash4(uint i) {
    const uint a = mix_bits(i * 4u + 0x9e3779b9u), b = mix_bits(a ^ 0x85ebca6bu), c = mix_bits(b ^ 0xc2b2ae35u), d = mix_bits(c ^ 0x27d4eb2fu);
    return vec4(uvec4(a, b, c, d) >> 8) * (1.0 / 16777216.0);
}

float wiped_at(vec2 at) {
    const vec2 t = (at - extent.xy) / (extent.zw - extent.xy);
    if (any(lessThan(t, vec2(0.0))) || any(greaterThanEqual(t, vec2(1.0)))) return 1e30; // (off the windscreen: none)
    const ivec2 c = ivec2(t * vec2(48.0, 24.0));
    const int k = c.y * 48 + c.x;
    return wiped[k >> 2][k & 3];
}

void main() {
    const float slot = frame.x, wrap = axis_x.w;
    const float stretch = 1.0 + 3.0 * look.x;
    const vec2 q = vec2(v_glass.x, v_glass.y - frame.y) / slot; // in slots, moving with the flow
    const ivec2 here = ivec2(floor(q));
    float cover = 0.0;
    vec2 lens = vec2(0.0); // where in its drop (-1..1 each way) the point is
    for (int k = 0; k < 2; ++k) { // this slot and the one below it (a drop drawn out upwards reaches past its own)
        const ivec2 s = here - ivec2(0, k);
        const uint row = uint(int(mod(float(s.y), wrap)));
        const uint id = uint(s.x + 65536) * 4099u + row * 131u;
        const vec4 h = hash4(id);
        const float given_n = floor(frame.z - h.x); // its last drop given at given_n + h.x on the clock
        const vec4 d = hash4(id ^ (uint(int(given_n) & 0xffffff) * 2654435761u));
        if (d.x > frame.w) continue;
        const vec2 centre = vec2(s) + 0.5 + (d.yz - 0.5) * 0.45;
        const float r = (0.07 + 0.26 * d.w * d.w) * look.y; // (many small, a few large)
        vec2 rel = q - centre;
        rel.y = rel.y > 0.0 ? rel.y : rel.y / stretch; // (its tail below it, as the air drags it up)
        const vec2 at = rel / r;
        if (dot(at, at) >= 1.0) continue;
        // Wiped since it landed?
        const vec2 on_glass = vec2(centre.x * slot, centre.y * slot + frame.y);
        if (wiped_at(on_glass) >= given_n + h.x) continue;
        cover = 1.0, lens = at;
        break;
    }
    if (cover <= 0.0) {
        o_color = vec4(0.0); // (blended: nothing changes; cheaper than a discard on a tiler)
        return;
    }
    const float rr = dot(lens, lens);
    const float edge = 1.0 - smoothstep(0.75, 1.0, rr);
    // Through it: the way the eye looks, bent away from where on the drop it is (a lens turns the world upside down).
    const vec3 view = normalize(v_world - eye[v_view].xyz);
    const vec3 bent = normalize(view - (axis_x.xyz * lens.x + axis_y.xyz * lens.y) * 0.9);
    vec3 seen = sky.w > 0.5 ? textureLod(u_world, bent, 2.0).rgb : sky.rgb * 0.6;
    seen *= mix(1.0, 0.3, smoothstep(0.35, 1.0, rr)); // darker to its rim
    const vec2 g = lens - vec2(-0.3, 0.4);
    seen += sky.rgb * (0.5 * exp(-dot(g, g) * 30.0)); // a glint of the sky
    const float a = 0.9 * edge * smoothstep(0.6, 0.85, v_facing);
    const vec3 light = look.z != 1.0 ? pow(max(seen, vec3(0.0)), vec3(look.z)) : seen;
    o_color = vec4(light, a);
}
