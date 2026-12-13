#version 450
// Rain on the car's glass (render/windscreen.h): which drop, if any, covers this point of the glass, and how it looks.
// On the windscreen, each slot of its grid (moving up and across it with the air's flow and a turn's force) holds the
// last drop the rain gave it, unless a wiper has passed over that drop since. The other glass (the side, rear and
// quarter windows, a roof) placed by the way it faces in the car's frame, projected along the car's axis it faces most,
// each kind with its own drops and motion, unwiped. A drop is a small lens: the world about the car (the reflection map)
// seen through it bent and upside down, darker towards its rim, with a glint of the sky. Blended over the glass; the
// target's alpha taken towards 0 as far as it shows (a moving item's mark).

layout(location = 0) in vec3 v_glass;
layout(location = 1) in vec3 v_world;
layout(location = 2) in mediump float v_facing;
layout(location = 3) flat in int v_view;
layout(location = 4) in vec3 v_car;
layout(location = 5) in mediump vec3 v_normal;

layout(set = 2, binding = 0) uniform mediump samplerCube u_world; // the reflection map

layout(set = 3, binding = 0) uniform WindscreenFragmentUniforms {
    vec4 eye[2];       // xyz: each eye in the world
    vec4 frame;        // x: a slot's side, metres; y: the flow, metres; z: the clock (drops given a slot); w: the share of slots filled
    vec4 look;         // x: the streak (0..1); y: the drops' size; z: the power the colour is raised to as written; w: 1 to mark the alpha
    vec4 extent;       // xy: the glass's least corner in its frame; zw: its greatest
    vec4 sky;          // rgb: the glint's colour; w: 1 when the reflection map is there (else the sky's colour stands in)
    vec4 axis_x;       // xyz: the glass's across, in the world; w: the slots' flow wrap (slots)
    vec4 axis_y;       // xyz: its up along it; w: the drops' flow across it, metres
    vec4 axis_z;       // xyz: out of it; w: the way they are blown, radians from its up towards its across
    uvec4 wiped[72];   // how long ago each wiped cell was last wiped (48 x 24), in the drops' clock: 0 .. 1 in a byte
                       // (255: a whole drop or more ago), sixteen a uvec4 (a uniform block holds 4 KiB at most)
    vec4 car_x;        // xyz: the car's across, in the world; w: the eyes' place along the car (its z)
    vec4 car_y;        // xyz: its up; w: 1 with drops on the other glass (else the windscreen's alone)
    vec4 car_z;        // xyz: its ahead; w: the clock from which the other glass's drops show
    vec4 other_flow[3];  // the side, rear and roof glass: xy how far the drops have moved along its axes, metres; z the
                         // way, radians from its second axis towards its first; w the streak (0..1)
    vec4 other_drops[3]; // x their clock; y the share of slots filled; z the drops' size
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
// Four numbers 0..1 from one hash, a byte each (integer multiplies are slow on a mobile GPU: one hash, not four; a byte
// is as fine as a drop's place, size and time need), each nudged by half a step.
vec4 hash4(uint i) {
    const uint a = mix_bits(i + 0x9e3779b9u);
    return (vec4(uvec4(a, a >> 8, a >> 16, a >> 24) & 255u) + 0.5) * (1.0 / 256.0);
}

// How long ago the wiped cell under `at` was last wiped, in the drops' clock (0 .. 1: 1 a drop or more ago).
float wiped_ago(vec2 at) {
    const vec2 t = (at - extent.xy) / (extent.zw - extent.xy);
    if (any(lessThan(t, vec2(0.0))) || any(greaterThanEqual(t, vec2(1.0)))) return 0.0; // (off the windscreen: none)
    const ivec2 c = ivec2(t * vec2(48.0, 24.0));
    const int k = c.y * 48 + c.x, word = k >> 2;
    return float((wiped[word >> 2][word & 3] >> uint(8 * (k & 3))) & 255u) * (1.0 / 255.0);
}

// A layer of slots `scale` times frame.x across (its rows a whole number of the flow's wrap), each row moved across by
// its own amount and each drop anywhere in its slot that keeps it whole: no rows nor columns to be seen. Returns
// whether a drop covers q0 (in the first layer's slots; the layer moved by `offset` of them), and where in it.
// `clock`, `fill` and `size` the glass's drops; on the windscreen (`wipes`) a drop shows unless wiped since it landed
// (`flow` where its slots have moved), elsewhere if it landed after `since`.
bool drop_in(vec2 q0, vec2 offset, float scale, uint salt, float stretch, vec2 dir, float clock, float fill, float size,
             bool wipes, vec2 flow, float since, out vec2 lens) {
    const float rows = max(1.0, floor(axis_x.w / scale + 0.5)), wrap = rows, s_scale = axis_x.w / rows;
    const vec2 q = (q0 + offset) / s_scale;
    // A drop's tail reaches back into the slot behind it: here from the one ahead (the way it moves), up or down it
    // and, drifting across, across.
    const int back = dir.x > 0.05 ? 1 : dir.x < -0.05 ? -1 : 0, ahead = dir.y < 0.0 ? -1 : 1;
    for (int k = 0; k < 4; ++k) { // this slot, the one ahead of it and the one its tail comes from across (drawn out past its own)
        if (k >= 2 && back == 0) break;
        const int sy = int(floor(q.y)) + ahead * (k & 1);
        const uint row = uint(int(mod(float(sy), wrap)));
        const float shift = hash4(row * 977u + salt).x; // (each row's own sideways offset)
        const int sx = int(floor(q.x + shift)) + (k >= 2 ? back : 0);
        const uint column = uint(int(mod(float(sx), wrap)));
        const uint id = (column * 4099u + row * 131u + 65536u * 4099u) ^ salt;
        const vec4 h = hash4(id);
        const float given_n = floor(clock - h.x); // its last drop given at given_n + h.x on the clock
        const vec4 d = hash4(id ^ (uint(int(given_n) & 0xffffff) * 2654435761u));
        if (d.x > fill * 0.336) continue; // (two layers, 1 + 1 / 0.71^2 the slots: about as many drops as one held)
        const float r = min((0.07 + 0.26 * d.w * d.w) * size / s_scale, 0.45); // (many small, a few large; in this layer's slots)
        const float m = r;
        // Its tail at most as long as reaches the slot behind it (those looked at), not cut off at its edge.
        const float drawn_out = min(stretch, (1.0 + m) / r);
        const vec2 centre = vec2(float(sx) - shift, float(sy)) + m + d.yz * (1.0 - 2.0 * m);
        // Its tail behind it, the way it is blown (dir): along that way and across it.
        const vec2 rel = q - centre, side_of = vec2(dir.y, -dir.x);
        float along = dot(rel, dir);
        along = along > 0.0 ? along : along / drawn_out;
        const vec2 at = vec2(dot(rel, side_of), along) / r;
        if (dot(at, at) >= 1.0) continue;
        // Wiped since it landed (or there before the drive)?
        if (wipes) {
            const vec2 on_glass = (centre * s_scale - offset) * frame.x + flow;
            if (wiped_ago(on_glass) <= clock - (given_n + h.x)) continue; // (the drop given less than a drop's time ago)
        } else if (since >= given_n + h.x) continue;
        lens = at.x * side_of + at.y * dir; // (back on the glass's axes)
        return true;
    }
    return false;
}

void main() {
    const float slot = frame.x;
    // Which glass: the windscreen where it faces as its plane does and lies on it; else by the way it faces in the
    // car's frame (projected along the car's axis it faces most).
    vec2 at = v_glass.xy, flow = vec2(axis_y.w, frame.y);
    float way = axis_z.w, streak = look.x, clock = frame.z, fill = frame.w, size = look.y;
    vec3 across = axis_x.xyz, up = axis_y.xyz;
    bool wipes = true;
    uint salt = 0u;
    float fade = 1.0;
    if (car_y.w < 0.5) {
        fade = smoothstep(0.6, 0.85, v_facing); // (the windscreen's alone: its mesh's other glass left clear)
    } else if (v_facing < 0.72 || abs(v_glass.z) > 0.15) {
        wipes = false;
        const vec3 n = abs(v_normal);
        int kind = -1; // (glass facing ahead: the windscreen's drops)
        if (n.x >= n.y && n.x >= n.z) {
            kind = 0, at = v_car.zy, across = car_z.xyz, up = car_y.xyz, salt = v_car.x > 0.0 ? 0x2c1b3c6du : 0x297a2d39u;
        } else if (n.y >= n.z) {
            kind = 2, at = v_car.xz, across = car_x.xyz, up = car_z.xyz, salt = 0x6c8e9cf5u;
        } else {
            at = v_car.xy, across = car_x.xyz, up = car_y.xyz, salt = 0x1b873593u;
            if (v_car.z < car_x.w) kind = 1, salt = 0x4cf5ad43u;
        }
        if (kind >= 0) {
            flow = other_flow[kind].xy, way = other_flow[kind].z, streak = other_flow[kind].w;
            clock = other_drops[kind].x, fill = other_drops[kind].y, size = other_drops[kind].z;
        }
    }
    const float stretch = 1.0 + 3.0 * streak;
    const vec2 q = (at - flow) / slot; // in slots, moving with the flow
    const vec2 dir = vec2(sin(way), cos(way)); // the way the drops are blown on the glass
    const float since = car_z.w;
    float cover = 0.0;
    vec2 lens = vec2(0.0); // where in its drop (-1..1 each way) the point is
    if (drop_in(q, vec2(0.0), 1.0, salt, stretch, dir, clock, fill, size, wipes, flow, since, lens) ||
        drop_in(q, vec2(0.37, 0.61), 0.71, 0x5bd1e995u ^ salt, stretch, dir, clock, fill, size, wipes, flow, since, lens)) cover = 1.0;
    if (cover <= 0.0) {
        o_color = vec4(0.0); // (blended: nothing changes; cheaper than a discard on a tiler)
        return;
    }
    const float rr = dot(lens, lens);
    const float edge = 1.0 - smoothstep(0.75, 1.0, rr);
    // Through it: the way the eye looks, bent away from where on the drop it is (a lens turns the world upside down).
    const vec3 view = normalize(v_world - eye[v_view].xyz);
    const vec3 bent = normalize(view - (across * lens.x + up * lens.y) * 0.9);
    vec3 seen = sky.w > 0.5 ? textureLod(u_world, bent, 2.0).rgb : sky.rgb * 0.6;
    seen *= mix(1.0, 0.3, smoothstep(0.35, 1.0, rr)); // darker to its rim
    const vec2 g = lens - vec2(-0.3, 0.4);
    seen += sky.rgb * (0.5 * exp(-dot(g, g) * 30.0)); // a glint of the sky
    const float a = 0.9 * edge * fade;
    const vec3 light = look.z != 1.0 ? pow(max(seen, vec3(0.0)), vec3(look.z)) : seen;
    o_color = vec4(light, a);
}
