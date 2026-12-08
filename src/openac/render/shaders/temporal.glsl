// Temporal antialiasing's shared parts (temporal.frag, temporal_mirror.frag): the includer has u_history, v_layer, `size` and
// `params` as temporal.frag has them. Where the history fills only a part of its texture (temporal.frag's `last`), that is
// HISTORY_SIZE, and HISTORY_TEXEL one over the texture's size. (A look past that part, at its edge, finds an older frame's:
// kept within the new one's colours like the rest.)
#ifndef HISTORY_SIZE
#define HISTORY_SIZE size.xy
#define HISTORY_TEXEL size.zw
#endif

// Luma and two chromas: the colours around a pixel vary mostly in luma, so a box in these fits them closely.
mediump vec3 to_ycc(mediump vec3 c) {
    return vec3(dot(c, vec3(0.25, 0.5, 0.25)), 0.5 * (c.r - c.b), dot(c, vec3(-0.25, 0.5, -0.25)));
}
mediump vec3 from_ycc(mediump vec3 c) {
    const mediump float t = c.x - c.z;
    return vec3(t + c.y, c.x + c.z, t - c.y);
}

mediump vec4 history_bilinear(vec2 uv) { return textureLod(u_history, vec3(uv * (HISTORY_SIZE * HISTORY_TEXEL), float(v_layer)), 0.0); }

// The history at uv: bilinear, or Catmull-Rom's 4 x 4 in five bilinear looks (its corners, a small share, left out).
mediump vec4 history_at(vec2 uv) {
    const float layer = float(v_layer);
    if (params.z < 0.5) return history_bilinear(uv);
    const vec2 p = uv * HISTORY_SIZE, c = floor(p - 0.5) + 0.5, f = p - c;
    const vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    const vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    const vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    const vec2 w3 = f * f * (-0.5 + 0.5 * f);
    const vec2 w12 = w1 + w2;
    const vec2 at0 = (c - 1.0) * HISTORY_TEXEL, at3 = (c + 2.0) * HISTORY_TEXEL, at12 = (c + w2 / w12) * HISTORY_TEXEL;
    const mediump vec4 middle = textureLod(u_history, vec3(at12, layer), 0.0);
    const mediump float m = w12.x * w12.y, l = w0.x * w12.y, r = w3.x * w12.y, t = w12.x * w0.y, b = w12.x * w3.y;
    mediump vec3 sum = middle.rgb * m;
    sum += textureLod(u_history, vec3(at0.x, at12.y, layer), 0.0).rgb * l;
    sum += textureLod(u_history, vec3(at3.x, at12.y, layer), 0.0).rgb * r;
    sum += textureLod(u_history, vec3(at12.x, at0.y, layer), 0.0).rgb * t;
    sum += textureLod(u_history, vec3(at12.x, at3.y, layer), 0.0).rgb * b;
    return vec4(max(sum / (m + l + r + t + b), vec3(0.0)), middle.a);
}

// The history could change a pixel by less than this (display space): not looked up.
const mediump float kFlat = 0.006;
