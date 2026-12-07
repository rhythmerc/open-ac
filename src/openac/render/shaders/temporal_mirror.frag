#version 450
#extension GL_GOOGLE_include_directive : require
// Temporal antialiasing of a mirror's picture (ForwardRenderer::resolve_mirror): the picture as drawn (u_raw, display space)
// blended into the last ones (u_history). What it shows stands still in the world but for the moving items, so each
// texel's depth says where it was, through the mirror as it was. The moving items (the car itself) are drawn without
// jitter and take no history.

layout(location = 0) flat in int v_layer;
layout(location = 1) in vec2 v_ndc;

layout(set = 2, binding = 0) uniform highp sampler2DArray u_raw; // alpha: the depth (reversed; 0 the sky), below 0 a moving item
layout(set = 2, binding = 1) uniform mediump sampler2DArray u_history; // alpha: 1 the world, 0 a moving item

layout(set = 3, binding = 0) uniform MirrorTemporalUniforms {
    vec4 size;   // the picture's size, and one over it
    vec4 params; // x: the new frame's share; y: the clamp's standard deviations; z: 1 for the sharp history; w: 1 with a
                 // history
    mat4 last[2]; // clip space this frame -> the last, a layer each
};

layout(location = 0) out mediump vec4 o_color;

#include "temporal.glsl"

#define LOOK(x, y) textureLodOffset(u_raw, vec3(uv, float(v_layer)), 0.0, ivec2(x, y))

void main() {
    const vec2 uv = gl_FragCoord.xy * size.zw;
    const vec4 own = LOOK(0, 0);
    mediump vec3 c = clamp(own.rgb, 0.0, 1.0);
    const bool world = own.a >= 0.0;
    if (params.w > 0.5 && world) {
        const vec4 n = LOOK(0, -1), s = LOOK(0, 1), e = LOOK(1, 0), w = LOOK(-1, 0);
        const mediump vec3 y = to_ycc(c), yn = to_ycc(clamp(n.rgb, 0.0, 1.0)), ys = to_ycc(clamp(s.rgb, 0.0, 1.0)),
                           ye = to_ycc(clamp(e.rgb, 0.0, 1.0)), yw = to_ycc(clamp(w.rgb, 0.0, 1.0));
        const mediump vec3 mean = (y + yn + ys + ye + yw) * 0.2;
        const mediump vec3 dy = y - mean, dn = yn - mean, ds = ys - mean, de = ye - mean, dw = yw - mean;
        const mediump vec3 reach = params.y * sqrt((dy * dy + dn * dn + ds * ds + de * de + dw * dw) * 0.2);
        if (max(reach.x, max(reach.y, reach.z)) > kFlat) {
            // The nearest of the five: an outline's history moves with what it is the outline of.
            const float depth = max(own.a, max(max(n.a, s.a), max(e.a, w.a)));
            const vec4 q = last[v_layer] * vec4(v_ndc, depth, 1.0);
            const vec2 was = vec2(0.5 + 0.5 * q.x / q.w, 0.5 - 0.5 * q.y / q.w);
            if (q.w > 0.0 && all(greaterThanEqual(was, vec2(0.0))) && all(lessThanEqual(was, vec2(1.0)))) {
                const mediump vec4 old = history_at(was);
                if (old.a > 0.5) c = max(from_ycc(mix(clamp(to_ycc(old.rgb), mean - reach, mean + reach), y, params.x)), vec3(0.0));
            }
        }
    }
    o_color = vec4(c, world ? 1.0 : 0.0);
}
