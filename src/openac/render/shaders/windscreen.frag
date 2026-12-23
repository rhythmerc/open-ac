#version 450
#extension GL_GOOGLE_include_directive : require
// Rain on the car's glass (render/windscreen.h): which drop, if any, covers this point of the glass, and how it looks.
// On the windscreen, each slot of its grid (moving up and across it with the air's flow and a turn's force) holds the
// last drop the rain gave it, unless a wiper has passed over that drop since. The other glass (the side, rear and
// quarter windows, a roof) placed by the way it faces in the car's frame, projected along the car's axis it faces most,
// each kind with its own drops and motion, unwiped: a layer of drops running (the larger smoothly, the smaller sticking
// and slipping) and a layer clinging (pinned; sticking and slipping on as the air pushes them). A drop is a small lens:
// the world about the car (the reflection map) seen through it bent and upside down, darker towards its rim, with a
// glint of the sky. Blended over the glass; the target's alpha taken towards 0 as far as it shows (a moving item's mark).

#include "expose.glsl"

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
    vec4 other_flow[3];  // the side, rear and roof glass: xy how far the running drops' slots have moved along its axes,
                         // metres; z the way, radians from its second axis towards its first; w their streak (0..1)
    vec4 other_drops[3]; // x their clock; y the share of slots filled; z the drops' size; w the share of them running
    vec4 other_cling[3]; // xy how far the clinging drops' slots have moved, metres; z how far the running drops' slots
                         // have gone to stick and slip by, w the clinging ones', in slots (modulo the flow's wrap)
    vec4 screen_cling;   // the windscreen's: xy how far its clinging drops' slots have moved, metres; zw as other_cling's
    vec4 screen_drops;   // x the share of the windscreen's drops running; y how far a running drop wanders across its
                         // way (of its slot); z, w a drop's life drying, seconds: z plus w times its size (0..1)
    vec4 other_box[3];   // each kind's extent on its two axes (lo xy, hi zw)
    vec4 past[36];       // [glass * 9 + k] (0 the windscreen, 1 + each kind): how far the running (xy) and clinging (zw)
                         // drops' slots have moved since its clock was k / 8 of a drop back, metres
    vec4 dried[9];       // [(glass * 9 + k) / 4][its remainder]: how long the glass has dried since then, seconds
    vec4 slipping;       // how far the clinging drops lag as they stick and slip (0 while still: each drop in its own
                         // slot, so that alone is looked at): x the windscreen's, yzw each kind's
    vec4 film;           // the water's film over the glass in heavy rain (0 none .. 1 the most): x the windscreen's (as
                         // far as it has come back since a wiper passed), yzw each kind's
    vec4 exposure;       // x: its gain (0: none), y: its curve, z: its hue, w: its toe (expose.glsl)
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

// wiped_ago smoothed between the cells' middles (bilinear, the cells at the glass's edge held past it): the film's edge
// where a wiper passed soft rather than stepping cell by cell.
float wiped_cell(ivec2 c) {
    const int k = clamp(c.y, 0, 23) * 48 + clamp(c.x, 0, 47), word = k >> 2;
    return float((wiped[word >> 2][word & 3] >> uint(8 * (k & 3))) & 255u) * (1.0 / 255.0);
}
float wiped_smooth(vec2 at) {
    const vec2 t = (at - extent.xy) / (extent.zw - extent.xy);
    if (any(lessThan(t, vec2(0.0))) || any(greaterThanEqual(t, vec2(1.0)))) return 0.0; // (off the windscreen: none)
    const vec2 g = t * vec2(48.0, 24.0) - 0.5, f = fract(g);
    const ivec2 c = ivec2(floor(g));
    return mix(mix(wiped_cell(c), wiped_cell(c + ivec2(1, 0)), f.x), mix(wiped_cell(c + ivec2(0, 1)), wiped_cell(c + ivec2(1, 1)), f.x), f.y);
}

// How far a drop that sticks and slips lags behind its slots, in slots along the way they move, as they move on steadily
// (`travel` slots so far): pinned (contact-angle hysteresis holds it) for the first `stick` of each slot they move, then
// slipping quickly to catch them up; `phase` (0..1) its own. At most `stick` (under a slot: the drop is found in its
// slot or the one behind it, as its tail is). Mean speed the slots'; slipping at 1 / (1 - stick) of it.
float slip_lag(float travel, float phase, float stick) {
    const float u = fract(travel + phase);
    return min(u, stick * (1.0 - smoothstep(stick, 1.0, u)));
}

// A layer of slots `scale` times frame.x across (its rows a whole number of the flow's wrap), each row moved across by
// its own amount and each drop anywhere in its slot that keeps it whole: no rows nor columns to be seen. Returns
// whether a drop covers q0 (in the first layer's slots; the layer moved by `offset` of them), and where in it.
// `clock`, `fill` (the share of its slots holding one) and `size` the layer's drops; on the windscreen (`wipes`) a drop
// shows unless wiped since it landed (`flow` where its slots have moved), elsewhere if it landed after `since`. The
// drops smaller than `jerky` (0..1 of their sizes' range) stick and slip as their slots go `travel` (in the first
// layer's slots; slip_lag); the others move with their slots. `glass` (0 the windscreen, 1 + each kind) and `second`
// (the clinging layer) find the drop's past: where it landed (a drop that came onto the glass from off `box`, past an
// edge, is not drawn) and how far it has dried (shrinking until gone). `wander`: how far a drop wanders across its way
// as it goes (a running drop following the glass's flaws; `along` how far along its way this point is, metres).
bool drop_in(vec2 q0, vec2 offset, float scale, uint salt, float stretch, vec2 dir, float clock, float fill, float size,
             float jerky, float slip, float travel, bool wipes, vec2 flow, float since, int glass, bool second, vec4 box,
             float wander, float along, out vec2 lens) {
    const float rows = max(1.0, floor(axis_x.w / scale + 0.5)), wrap = rows, s_scale = axis_x.w / rows;
    const vec2 q = (q0 + offset) / s_scale;
    const float gone = travel / s_scale; // (in this layer's slots: a whole number of them in the wrap)
    // A drop's tail reaches back into the slot behind it: here from the one ahead (the way it moves), up or down it
    // and, drifting across, across.
    const int back = dir.x > 0.05 ? 1 : dir.x < -0.05 ? -1 : 0, ahead = dir.y < 0.0 ? -1 : 1;
    // Drops neither drawn out nor lagging lie whole in their own slots: this slot alone.
    const bool reaches = stretch > 1.0 || jerky > 0.0 && slip > 0.0;
    for (int k = 0; k < 4; ++k) { // this slot, the one ahead of it and the one its tail comes from across (drawn out past its own)
        if (k >= 2 && back == 0 || k >= 1 && !reaches) break;
        const int sy = int(floor(q.y)) + ahead * (k & 1);
        const uint row = uint(int(mod(float(sy), wrap)));
        const float shift = hash4(row * 977u + salt).x; // (each row's own sideways offset)
        const int sx = int(floor(q.x + shift)) + (k >= 2 ? back : 0);
        const uint column = uint(int(mod(float(sx), wrap)));
        const uint id = (column * 4099u + row * 131u + 65536u * 4099u) ^ salt;
        const vec4 h = hash4(id);
        const float given_n = floor(clock - h.x); // its last drop given at given_n + h.x on the clock
        const vec4 d = hash4(id ^ (uint(int(given_n) & 0xffffff) * 2654435761u));
        if (d.x > fill) continue;
        const float r = min((0.07 + 0.26 * d.w * d.w) * size / s_scale, 0.45); // (many small, a few large; in this layer's slots)
        const float m = r;
        // Sticking and slipping: each drop its own phase, each slot (the glass there) its own hold.
        const float lag = d.w < jerky ? slip * slip_lag(gone, fract(h.y + d.y), 0.6 + 0.3 * h.z) : 0.0;
        // Its tail at most as long as reaches the slot behind it (those looked at), not cut off at its edge.
        const float drawn_out = min(stretch, (1.0 + m - lag) / r);
        vec2 place = d.yz;
        if (wander > 0.0) place.x = clamp(place.x + wander * abs(dir.y) * sin(along * 125.66 + 6.283 * h.w), 0.0, 1.0);
        const vec2 centre = vec2(float(sx) - shift, float(sy)) + m + place * (1.0 - 2.0 * m) - lag * dir;
        // Its tail behind it, the way it is blown (dir): along that way and across it.
        const vec2 rel = q - centre, side_of = vec2(dir.y, -dir.x);
        float along = dot(rel, dir);
        along = along > 0.0 ? along : along / drawn_out;
        const vec2 at = vec2(dot(rel, side_of), along) / r;
        if (dot(at, at) >= 1.0) continue;
        // Its past, from when it landed (less than a drop of the clock ago): how long the glass has dried since (it
        // shrinks as d^2 falls at a steady rate, gone after its life, the larger lasting longer) and how far its slot
        // has moved since (it landed where its slot was then: off the glass, it came on past an edge, and is not drawn).
        const float landed = given_n + h.x;
        const float x = clamp(clock - landed, 0.0, 1.0) * 8.0;
        const int i0 = min(int(x), 7), b = glass * 9 + i0, b1 = b + 1;
        const float t = x - float(i0);
        const float dry = mix(dried[b >> 2][b & 3], dried[b1 >> 2][b1 & 3], t);
        const float left = 1.0 - dry / (screen_drops.z + screen_drops.w * d.w);
        if (dot(at, at) >= left) continue;
        const vec4 p = mix(past[b], past[b1], t);
        const vec2 on_glass = (centre * s_scale - offset) * frame.x + flow;
        const vec2 from = on_glass - (second ? p.zw : p.xy);
        if (any(lessThan(from, box.xy)) || any(greaterThan(from, box.zw))) continue;
        // Wiped since it landed (or there before the drive)?
        if (wipes) {
            if (wiped_ago(on_glass) <= clock - landed) continue; // (the drop given less than a drop's time ago)
        } else if (since >= landed) continue;
        lens = (at.x * side_of + at.y * dir) * inversesqrt(max(left, 1e-3)); // (back on the glass's axes, -1..1 of what is left)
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
    // Two layers on every glass: the first (half as many slots as the second) the drops running, `running` of them,
    // larger; the smaller half of them sticking and slipping. The second the drops clinging, smaller: all sticking and
    // slipping (still while their slots are), not drawn out.
    vec2 flow2 = screen_cling.xy;
    float running = screen_drops.x, travel1 = screen_cling.z, travel2 = screen_cling.w, slip2 = slipping.x;
    int glass = 0;
    vec4 box = extent;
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
        box = vec4(-1e9, -1e9, 1e9, 1e9); // (glass facing ahead, the windscreen's drops: no edges kept)
        if (kind >= 0) {
            flow = other_flow[kind].xy, way = other_flow[kind].z, streak = other_flow[kind].w;
            clock = other_drops[kind].x, fill = other_drops[kind].y, size = other_drops[kind].z, running = other_drops[kind].w;
            flow2 = other_cling[kind].xy, travel1 = other_cling[kind].z, travel2 = other_cling[kind].w;
            glass = kind + 1, box = other_box[kind], slip2 = slipping[kind + 1];
        }
    }
    // (1 + 1 / 0.71^2 the slots: about as many drops as one layer would hold at `fill`.)
    const float fill1 = fill * running, fill2 = fill * (1.0 - running) * 0.504, size1 = size * 1.25, size2 = size * 0.65;
    const float stretch = 1.0 + 3.0 * streak, stretch2 = 1.0;
    const vec2 q = (at - flow) / slot, q2 = (at - flow2) / slot; // in slots, moving with each layer's flow
    const vec2 dir = vec2(sin(way), cos(way)); // the way the drops are blown on the glass
    const float since = car_z.w;
    // The film of water heavy rain leaves on the glass between the drops (on the windscreen coming back over a third of
    // a drop's time after a wiper passes: under half a second in a downpour; its edge there soft and wavering, not the
    // wiped grid's cells): the world behind it smeared, wavering. Its waves held by the glass, swaying as the rain's clock
    // goes (moving with the drops, they swept across the side glass at the car's speed).
    float sheet = glass == 0 ? film.x : glass == 1 ? film.y : glass == 2 ? film.z : film.w;
    const vec3 view = normalize(v_world - eye[v_view].xyz);
    vec3 under = vec3(0.0);
    float under_a = 0.0;
    if (sheet > 0.004) {
        const vec2 w = at / slot * vec2(0.35, 0.09) + 0.6 * vec2(sin(clock * 0.9), cos(clock * 0.7));
        // (two waves each way at angles to each other: no bands)
        const float ripple = 0.6 * sin(w.x + 1.7 * sin(w.y * 2.3 + w.x * 0.5)) + 0.4 * sin(2.7 * w.x - 1.9 * w.y + 1.3 * sin(0.7 * w.x));
        const float waver = 0.6 * sin(w.y * 3.1 + 2.0 * sin(w.x * 1.3)) + 0.4 * sin(1.7 * w.y + 2.2 * w.x);
        if (wipes) {
            const vec2 cell = (extent.zw - extent.xy) / vec2(48.0, 24.0);
            sheet *= min(wiped_smooth(at + vec2(ripple, waver) * cell * 0.35) * 3.0, 1.0);
        }
        const vec3 smeared = normalize(view + (across * ripple + up * waver) * (0.2 * sheet));
        under = (sky.w > 0.5 ? textureLod(u_world, smeared, 4.0).rgb : sky.rgb * 0.6) * 0.8;
        under_a = sheet * (0.6 + 0.1 * ripple) * fade;
    }
    float cover = 0.0;
    vec2 lens = vec2(0.0); // where in its drop (-1..1 each way) the point is
    if (drop_in(q, vec2(0.0), 1.0, salt, stretch, dir, clock, fill1, size1, 0.5, 1.0, travel1, wipes, flow, since, glass,
                false, box, screen_drops.y, dot(at, dir), lens) ||
        drop_in(q2, vec2(0.37, 0.61), 0.71, 0x5bd1e995u ^ salt, stretch2, dir, clock, fill2, size2, 1.0, slip2, travel2,
                wipes, flow2, since, glass, true, box, 0.0, 0.0, lens)) cover = 1.0;
    if (cover <= 0.0) {
        // (blended: nothing changes, or the film alone; cheaper than a discard on a tiler)
        under = exposed(under, exposure.x, exposure.y, exposure.z, exposure.w);
        o_color = vec4(look.z != 1.0 ? pow(max(under, vec3(0.0)), vec3(look.z)) : under, under_a);
        return;
    }
    const float rr = dot(lens, lens);
    const float edge = 1.0 - smoothstep(0.75, 1.0, rr);
    // Through it: the way the eye looks, bent away from where on the drop it is (a lens turns the world upside down).
    const vec3 bent = normalize(view - (across * lens.x + up * lens.y) * 0.9);
    vec3 seen = sky.w > 0.5 ? textureLod(u_world, bent, 2.0).rgb : sky.rgb * 0.6;
    seen *= mix(1.0, 0.3, smoothstep(0.35, 1.0, rr)); // darker to its rim
    const vec2 g = lens - vec2(-0.3, 0.4);
    seen += sky.rgb * (0.5 * exp(-dot(g, g) * 30.0)); // a glint of the sky
    // Over the film (premultiplied between them, then as the blend takes it).
    const float drop_a = 0.9 * edge * fade, a = drop_a + under_a * (1.0 - drop_a);
    seen = a > 0.0 ? (seen * drop_a + under * under_a * (1.0 - drop_a)) / a : seen;
    seen = exposed(seen, exposure.x, exposure.y, exposure.z, exposure.w);
    const vec3 light = look.z != 1.0 ? pow(max(seen, vec3(0.0)), vec3(look.z)) : seen;
    o_color = vec4(light, a);
}
