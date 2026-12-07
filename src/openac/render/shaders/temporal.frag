#version 450
// Temporal antialiasing (render/temporal.h): the new frame (u_color) blended into the last ones (u_history), each pixel's
// history from where it was. Worked in display space (a target that encodes sRGB itself: the square root of what it
// decodes to, squared again as it is written). Colours in half precision, places and motion in full.

layout(location = 0) flat in int v_layer;
layout(location = 1) in vec2 v_ndc;
layout(location = 2) in vec3 v_far;

layout(set = 2, binding = 0) uniform mediump sampler2DArray u_color;   // alpha: 1 the world, 0 a moving item
layout(set = 2, binding = 1) uniform mediump sampler2DArray u_history; // display space; alpha as u_color's
layout(set = 2, binding = 2) uniform highp sampler2DArray u_motion;    // x, y: the motion (normalized device coordinates, y
                                                                       // up); w: the depth (reversed: 0 nothing drawn),
                                                                       // negative for a moving item, and 1024 times
                                                                       // it for a mirror

layout(set = 2, binding = 3) uniform mediump sampler2DArray u_color_linear; // u_color, read between its pixels

layout(set = 3, binding = 0) uniform TemporalFragmentUniforms {
    vec4 size;   // the frame's size, and one over it
    vec4 params; // x: the new frame's share; y: the clamp's standard deviations; z: 1 for the sharp history; w: 1 with a
                 // history
    vec4 target; // x: 1 when the target and the frame encode sRGB
    vec4 jitter; // x, y: where a thing at a pixel's middle is in the new frame, from it (texture coordinates)
};

layout(location = 0) out mediump vec4 o_color;
layout(location = 1) out mediump vec4 o_history;

mediump vec3 display(mediump vec3 c) { return target.x > 0.5 ? sqrt(c) : c; }

// Luma and two chromas: the colours around a pixel vary mostly in luma, so a box in these fits them closely.
mediump vec3 to_ycc(mediump vec3 c) {
    return vec3(dot(c, vec3(0.25, 0.5, 0.25)), 0.5 * (c.r - c.b), dot(c, vec3(-0.25, 0.5, -0.25)));
}
mediump vec3 from_ycc(mediump vec3 c) {
    const mediump float t = c.x - c.z;
    return vec3(t + c.y, c.x + c.z, t - c.y);
}

mediump vec4 look(ivec2 p) {
    const mediump vec4 c = texelFetch(u_color, ivec3(clamp(p, ivec2(0), ivec2(size.xy) - 1), v_layer), 0);
    return vec4(to_ycc(display(c.rgb)), c.a);
}

// The pixel's motion, from the four motion texels around it. Those of its own kind (the moving items', or the world's):
// where they are one surface, between them (`other` the same); at an outline, the nearest one's, and the farthest one's
// or the sky's in `other` (a fence and what is seen through it share their texels). With none, what is infinitely far (the
// sky), or the other kind's where that is all there is (a mark drawn on glass, a thing thinner than a texel).
// `mirror`: the texel the pixel is in is a mirror's.
vec2 motion_at(vec2 uv, bool moving, out vec2 other, out bool mirror) {
    const vec2 count = vec2(textureSize(u_motion, 0).xy);
    const vec2 corner = floor(uv * count - 0.5);
    const vec2 mid = (corner + 1.0) / count; // (amid the four: no doubt which they are)
    const float layer = float(v_layer);
    vec4 w = textureGather(u_motion, vec3(mid, layer), 3); // (0,1) (1,1) (1,0) (0,0)
    const vec2 in_it = uv * count - 0.5 - corner;
    mirror = (in_it.y >= 0.5 ? (in_it.x >= 0.5 ? w.y : w.x) : (in_it.x >= 0.5 ? w.z : w.w)) < -1.0;
    w = mix(w, w / 1024.0, lessThan(w, vec4(-1.0)));
    const vec4 d = max(moving ? -w : w, vec4(0.0));
    const float nearest = max(max(d.x, d.y), max(d.z, d.w)), farthest = min(min(d.x, d.y), min(d.z, d.w));
    const vec4 o = abs(w);
    if (farthest * 1.5 >= nearest && (nearest > 0.0 || moving || min(min(o.x, o.y), min(o.z, o.w)) > 0.0))
        return other = textureLod(u_motion, vec3(uv, layer), 0.0).xy;
    const vec2 far = v_ndc - v_far.xy / v_far.z;
    if (nearest <= 0.0) return other = far;
    const vec2 last = count - 1.0;
    const vec2 near_at = d.x == nearest ? vec2(0, 1) : d.y == nearest ? vec2(1, 1) : d.z == nearest ? vec2(1, 0) : vec2(0, 0);
    const vec2 motion = texelFetch(u_motion, ivec3(clamp(corner + near_at, vec2(0.0), last), v_layer), 0).xy;
    other = motion;
    if (moving) return motion;
    // The farthest of its kind (the moving items' texels left out), or the sky where a texel has nothing.
    const vec4 f = mix(d, vec4(1e9), lessThan(w, vec4(0.0)));
    const float most = min(min(f.x, f.y), min(f.z, f.w));
    if (most <= 0.0) {
        other = far;
    } else if (most * 1.5 < nearest) {
        const vec2 far_at = f.x == most ? vec2(0, 1) : f.y == most ? vec2(1, 1) : f.z == most ? vec2(1, 0) : vec2(0, 0);
        other = texelFetch(u_motion, ivec3(clamp(corner + far_at, vec2(0.0), last), v_layer), 0).xy;
    }
    return motion;
}

// The history at uv: bilinear, or Catmull-Rom's 4 x 4 in five bilinear looks (its corners, a small share, left out).
mediump vec4 history_at(vec2 uv) {
    const float layer = float(v_layer);
    if (params.z < 0.5) return textureLod(u_history, vec3(uv, layer), 0.0);
    const vec2 p = uv * size.xy, c = floor(p - 0.5) + 0.5, f = p - c;
    const vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    const vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    const vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    const vec2 w3 = f * f * (-0.5 + 0.5 * f);
    const vec2 w12 = w1 + w2;
    const vec2 at0 = (c - 1.0) * size.zw, at3 = (c + 2.0) * size.zw, at12 = (c + w2 / w12) * size.zw;
    const mediump vec4 middle = textureLod(u_history, vec3(at12, layer), 0.0);
    const mediump float m = w12.x * w12.y, l = w0.x * w12.y, r = w3.x * w12.y, t = w12.x * w0.y, b = w12.x * w3.y;
    mediump vec3 sum = middle.rgb * m;
    sum += textureLod(u_history, vec3(at0.x, at12.y, layer), 0.0).rgb * l;
    sum += textureLod(u_history, vec3(at3.x, at12.y, layer), 0.0).rgb * r;
    sum += textureLod(u_history, vec3(at12.x, at0.y, layer), 0.0).rgb * t;
    sum += textureLod(u_history, vec3(at12.x, at3.y, layer), 0.0).rgb * b;
    return vec4(max(sum / (m + l + r + t + b), vec3(0.0)), middle.a);
}

vec2 before(vec2 uv, vec2 motion) { return uv - vec2(motion.x, -motion.y) * 0.5; }

void main() {
    const ivec2 p = ivec2(gl_FragCoord.xy);
    const vec2 uv = gl_FragCoord.xy * size.zw;
    const mediump vec4 own = texelFetch(u_color, ivec3(p, v_layer), 0);
    mediump vec3 c = display(own.rgb);
    if (params.w > 0.5) {
        const mediump vec3 y = to_ycc(c);
        const mediump vec4 n = look(p + ivec2(0, -1)), s = look(p + ivec2(0, 1)), e = look(p + ivec2(1, 0)), w = look(p + ivec2(-1, 0));
        // The moving item's, too, where only a pixel beside it is (its outline's history moves with it). A pixel partly
        // of each kind (an edge's samples, glass over the world) is the moving item's from about 3/4 on.
        const mediump float least = min(own.a, min(min(n.a, s.a), min(e.a, w.a))), most = max(own.a, max(max(n.a, s.a), max(e.a, w.a)));
        vec2 other;
        bool mirror;
        const vec2 motion = motion_at(uv, least < 0.28, other, mirror);
        vec2 was = before(uv, motion);
        const vec2 apart = (other - motion) * 0.5 * size.xy;
        if (dot(apart, apart) > 1.0) {
            // Two surfaces in a motion texel, a pixel or more apart: the one whose history is more like the new frame here.
            const vec2 was_other = before(uv, other);
            const mediump vec3 a = textureLod(u_history, vec3(was, float(v_layer)), 0.0).rgb - c,
                               b = textureLod(u_history, vec3(was_other, float(v_layer)), 0.0).rgb - c;
            if (dot(b, b) < dot(a, a)) was = was_other;
        }
        if (mirror) {
            // Its picture moves otherwise than its glass, so no history; the new frame without its jitter.
            c = display(textureLod(u_color_linear, vec3(uv + jitter.xy, float(v_layer)), 0.0).rgb);
        } else if (all(greaterThanEqual(was, vec2(0.0))) && all(lessThanEqual(was, vec2(1.0)))) {
            const mediump vec4 old = history_at(was);
            // Not where it was of a kind no pixel here is (the road coming out from behind a mirror).
            if (old.a > least - 0.4 && old.a < most + 0.4) {
                const mediump vec3 mean = (y + n.xyz + s.xyz + e.xyz + w.xyz) * 0.2;
                // (Differences from the mean: the squares' own difference is lost in half precision.)
                const mediump vec3 dy = y - mean, dn = n.xyz - mean, ds = s.xyz - mean, de = e.xyz - mean, dw = w.xyz - mean;
                const mediump vec3 reach = params.y * sqrt((dy * dy + dn * dn + ds * ds + de * de + dw * dw) * 0.2);
                const mediump vec3 held = clamp(to_ycc(old.rgb), mean - reach, mean + reach);
                c = max(from_ycc(mix(held, y, params.x)), vec3(0.0));
            }
        }
    }
    o_color = vec4(target.x > 0.5 ? c * c : c, 1.0);
    o_history = vec4(c, own.a);
}
