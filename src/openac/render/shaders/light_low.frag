#version 450
// The lights at low resolution (render/forward.h, draw_lights_low; docs/LIGHTING.md "Lights at low resolution"): at
// each texel of the motion pass (its depth in the motion's w), the lights of its tile added up where the depth puts
// it, for the forward shader to light each pixel's own normal by: as much of them as comes from one direction (b, as
// far as their directions agree and they are concentrated) by how squarely it faces it, the rest (a) whatever it
// faces. Written, each times the lights' brightness b there (so that filtered between texels, each counts by its
// light): the lights' colour as it reaches there (rgb; before how squarely a surface faces them) and their specular
// weight as far as they agree (a, times b); that direction times b times b (xyz) and a times b (w). Nothing drawn
// there, or no light: 0. Added up not at the texel's middle but at `jitter` from it (a fraction of a texel each way, a
// new one each frame), on the plane its depth and its neighbours' make: light_low_steady.frag adds the frames up, so
// that each texel holds the light over all of it, not at whichever point of it the head's least motion puts there.

layout(location = 0) flat in int v_layer;
layout(location = 1) in vec2 v_ndc;

layout(set = 2, binding = 0) uniform highp sampler2DArray u_motion; // w: reversed depth (0: nothing), negative for a
                                                                    // moving item, 1024 times it for a mirror
layout(std430, set = 2, binding = 1) readonly buffer LightData { uvec4 light_data[]; };
layout(std430, set = 2, binding = 2) readonly buffer LightTiles { uint light_tiles[]; };

layout(set = 3, binding = 0) uniform LightLowUniforms {
    mat4 from_clip[2]; // each view's clip space -> the world about its eye
    vec4 eye[2];       // each view's eye (world)
    vec4 lights;       // the grid: xy its corner's x and z, z a tile's side, w tiles a side
    vec4 jitter;       // xy: where in the texel, in texels from its middle (0: the middle)
};

layout(location = 0) out vec4 o_lit;
layout(location = 1) out vec4 o_towards;
layout(location = 2) out float o_depth; // the depth (decoded: what is drawn, not its kind), for the eyes to match

// The depth drawn at a texel (0: nothing).
float depth_at(ivec2 at) {
    const float z = abs(texelFetch(u_motion, ivec3(at, v_layer), 0).w);
    return z > 1.0 ? z * (1.0 / 1024.0) : z;
}

void main() {
    o_lit = vec4(0.0), o_towards = vec4(0.0);
    const vec2 per = vec2(dFdx(v_ndc).x, dFdy(v_ndc).y); // a texel in the clip space's x and y (before any texel returns)
    const ivec2 here = ivec2(gl_FragCoord.xy), last = textureSize(u_motion, 0).xy - 1;
    float z = depth_at(here);
    const bool drawn = z > 0.0;
    // Nothing drawn here: lit as the nearest thing drawn in a texel beside it, at its depth, so that a thing thinner than
    // a texel against the sky (a fence's wire, a pole, a leaf), which the motion pass draws in few texels or none,
    // finds a texel at its depth around each of its pixels.
    if (z <= 0.0)
        for (int j = -1; j <= 1; ++j)
            for (int i = -1; i <= 1; ++i) z = max(z, depth_at(clamp(here + ivec2(i, j), ivec2(0), last)));
    o_depth = z;
    if (z <= 0.0 || lights.w <= 0.0) return;
    // The depth at `jitter` from the middle: its change a texel along each axis from the texels beside it, where its two
    // sides change alike (a plane's reversed depth changes evenly across the screen, however steeply it is seen), else
    // (an outline) the side that changes least if that is little, else none (the middle's depth).
    vec2 slope = vec2(0.0);
    if (drawn && (jitter.x != 0.0 || jitter.y != 0.0))
        for (int axis = 0; axis < 2; ++axis) {
            const ivec2 step = axis == 0 ? ivec2(1, 0) : ivec2(0, 1);
            const float before = depth_at(clamp(here - step, ivec2(0), last)), after = depth_at(clamp(here + step, ivec2(0), last));
            const float a = z - before, b = after - z;
            if (before > 0.0 && after > 0.0 && abs(a - b) <= 0.25 * max(abs(a), abs(b))) slope[axis] = 0.5 * (a + b);
            else {
                const float d = before > 0.0 && (after <= 0.0 || abs(a) < abs(b)) ? a : after > 0.0 ? b : 0.0;
                slope[axis] = abs(d) < 0.1 * z ? d : 0.0;
            }
        }
    const vec2 off = drawn ? jitter.xy : vec2(0.0);
    const vec4 q = from_clip[v_layer] * vec4(v_ndc + off * per, max(z + dot(off, slope), 0.5 * z), 1.0);
    const vec3 p = q.xyz / q.w + eye[v_layer].xyz;
    const vec2 t = floor((p.xz - lights.xy) / lights.z);
    if (t.x < 0.0 || t.y < 0.0 || t.x >= lights.w || t.y >= lights.w) return;
    const uint side = uint(lights.w);
    const uint word = light_tiles[uint(t.y) * side + uint(t.x)];
    const uint count = word >> 24u, start = side * side + (word & 0xffffffu);
    highp vec4 lit = vec4(0.0), towards = vec4(0.0);
    // (As forward.frag's add_lights; written out in the loop, not in a function of its own: the Quest 3's driver makes
    // no pipeline of a shader calling one with out parameters in its loop.)
    for (uint i = 0u; i < count; ++i) {
        // Its middle and reach first (as floats): a light out of reach is passed over without the rest read.
        const uint k = light_tiles[start + i] * 3u;
        const uvec4 a = light_data[k];
        const vec3 mid = uintBitsToFloat(a.xyz);
        const vec3 to_mid = mid - p;
        const float reach = uintBitsToFloat(a.w);
        if (dot(to_mid, to_mid) >= reach * reach) continue;
        const uvec4 b = light_data[k + 1u], c = light_data[k + 2u];
        const mediump vec2 rg = unpackHalf2x16(b.x), b_outer = unpackHalf2x16(b.y), dir_xy = unpackHalf2x16(b.z), dir_z_inner = unpackHalf2x16(b.w);
        const vec2 line_xy = unpackHalf2x16(c.x), line_z_range = unpackHalf2x16(c.y);
        const mediump float full = unpackHalf2x16(c.z).x;
        const mediump vec4 more = unpackUnorm4x8(c.w);
        const mediump vec3 color = vec3(rg, b_outer.x), dir = vec3(dir_xy, dir_z_inner.x);
        const vec3 line = vec3(line_xy, line_z_range.x);
        const float range = line_z_range.y;
        vec3 from = mid;
        const float len2 = dot(line, line);
        if (len2 > 0.0) from += line * (clamp(dot(p - mid, line) / len2 + 0.5, 0.0, 1.0) - 0.5);
        const vec3 to = from - p;
        const float d = length(to);
        if (d >= range) continue;
        const mediump vec3 l = to / max(d, 1e-4);
        mediump float strength = 1.0 - smoothstep(full, range, d);
        if (b_outer.y < 1.5) strength *= smoothstep(b_outer.y, dir_z_inner.y, -dot(l, dir));
        if (more.w > 0.0) strength *= 1.0 - smoothstep(more.z * 0.5 - 0.25, more.z * 0.5 - 0.25 + more.w * 0.25, -l.y - dir.y); // a beam's flat top
        const mediump float bright = strength * dot(color, vec3(0.2126, 0.7152, 0.0722));
        lit += vec4(color * strength, more.y * 4.0 * bright);
        towards += vec4(l * bright, more.x * bright);
    }
    // Worked out here once a texel rather than at each of the eyes' pixels (forward.frag add_lights).
    const float bright = dot(lit.rgb, vec3(0.2126, 0.7152, 0.0722));
    if (bright <= 1e-6) return;
    const float along = length(towards.xyz);
    const float agree = min(along / bright, 1.0), concentrated = min(towards.w / bright, 1.0);
    const float b = concentrated * agree, a = 1.0 - concentrated * (0.5 + 0.5 * agree);
    o_lit = vec4(lit.rgb, agree * lit.a);
    o_towards = vec4(towards.xyz * (b * bright / max(along, 1e-6)), a * bright);
}
