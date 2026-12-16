#version 450
#extension GL_GOOGLE_include_directive : require
// Temporal antialiasing (render/temporal.h): the new frame (u_color) blended into the last ones (u_history), each pixel's
// history from where it was. Worked in display space (a target that encodes sRGB itself: the square root of what it
// decodes to, squared again as it is written). Colours in half precision, places and motion in full.

layout(location = 0) flat in int v_layer;
layout(location = 1) in vec2 v_ndc;
layout(location = 2) in vec3 v_far;

layout(set = 2, binding = 0) uniform mediump sampler2DArray u_color;   // alpha: 1 the world, 0 a moving item, 7/16 a mirror (target.y)
layout(set = 2, binding = 1) uniform mediump sampler2DArray u_history; // display space; alpha as u_color's
layout(set = 2, binding = 2) uniform highp sampler2DArray u_motion;    // x, y: the motion (normalized device coordinates, y
                                                                       // up); w: the depth (reversed: 0 nothing drawn),
                                                                       // negative for a moving item, and 1024 times
                                                                       // it for a mirror (target.y)
#ifdef STEADY
layout(set = 2, binding = 3) uniform mediump sampler2DArray u_steady; // temporal_steady.glsl's second history
#endif

layout(set = 3, binding = 0) uniform TemporalFragmentUniforms {
    vec4 size;   // the frame's size, and one over it
    vec4 params; // x: the new frame's share; y: the clamp's standard deviations; z: 1 for the sharp history; w: 1 with a
                 // history
    vec4 target; // x: 1 when the target and the frame encode sRGB; y: 1: the moving items are jittered too, all but mirrors
    vec4 drawn;  // the frame's size, and one over its texture's (it may fill only the texture's top left)
    vec4 jitter; // (temporal_upscale.frag's)
    vec4 last;   // the history's size, and one over its texture's
    vec4 steady;      // (STEADY) x: 1 for the flicker kept; y: 1 for thin features locked; z: 1 for settling; w: how much the
                      // light changed this frame (0..1)
    vec4 steady_more; // x: 1 with a second history; z: a lock's loss a frame; w: the target's size over the frame's, a side
};

#ifdef HISTORY_ONLY
layout(location = 0) out mediump vec4 o_history; // (the target written from it by temporal_sharpen.frag)
#ifdef STEADY
layout(location = 1) out mediump vec4 o_steady;
#endif
#else
layout(location = 0) out mediump vec4 o_color;
layout(location = 1) out mediump vec4 o_history;
#ifdef STEADY
layout(location = 2) out mediump vec4 o_steady;
#endif
#endif

mediump vec3 display(mediump vec3 c) { return target.x > 0.5 ? sqrt(c) : c; }

#define HISTORY_SIZE last.xy
#define HISTORY_TEXEL last.zw
#include "temporal.glsl"

mediump vec4 ycc_and_kind(mediump vec4 c) { return vec4(to_ycc(display(c.rgb)), c.a); }
#define LOOK(x, y) ycc_and_kind(textureLodOffset(u_color, vec3(in_color, float(v_layer)), 0.0, ivec2(x, y)))

#include "temporal_motion.glsl"
#ifdef STEADY
#include "temporal_steady.glsl"
#endif

void main() {
    const vec2 uv = gl_FragCoord.xy * size.zw, in_color = gl_FragCoord.xy * drawn.zw;
    const mediump vec4 own = texelFetch(u_color, ivec3(ivec2(gl_FragCoord.xy), v_layer), 0);
    mediump vec3 c = display(own.rgb);
    // What is drawn without jitter is the new frame's: the moving items, or their mirrors alone (no share of 2, 4 or 8
    // samples is 7/16). A pixel partly of each kind (an edge's samples, glass over the world) is the moving item's from
    // about 3/4 on.
    const bool unjittered = target.y > 0.5 ? abs(own.a - 0.4375) < 0.01 : own.a < 0.28;
#ifdef STEADY
    // (Unless the history is used: settled, as temporal_upscale.frag has it.)
    mediump vec4 steady_out = vec4(vec2(to_ycc(c).x), 0.0, 1.0);
#endif
    if (params.w > 0.5 && !unjittered) {
        const mediump vec4 y = vec4(to_ycc(c), own.a);
#ifdef STEADY
        steady_out.a = 1.0;
#endif
        // (Read, not taken from the quad's derivatives: those cost the Quest 3 more than the two reads they save.)
        const mediump vec4 n = LOOK(0, -1), s = LOOK(0, 1), e = LOOK(1, 0), w = LOOK(-1, 0);
        const mediump vec3 mean = (y.xyz + n.xyz + s.xyz + e.xyz + w.xyz) * 0.2;
        // (Differences from the mean: the squares' own difference is lost in half precision.)
        const mediump vec3 dy = y.xyz - mean, dn = n.xyz - mean, ds = s.xyz - mean, de = e.xyz - mean, dw = w.xyz - mean;
        const mediump vec3 reach = params.y * sqrt((dy * dy + dn * dn + ds * ds + de * de + dw * dw) * 0.2);
        if (max(reach.x, max(reach.y, reach.z)) > kFlat) {
            // The moving item's motion where a pixel beside it is one (its outline's history moves with it).
            const mediump float least = min(y.a, min(min(n.a, s.a), min(e.a, w.a))), most = max(y.a, max(max(n.a, s.a), max(e.a, w.a)));
            vec2 other;
            bool mirror;
            const vec2 motion = motion_at(uv, least < 0.28, other, mirror);
            vec2 was = before(uv, motion);
            const vec2 apart = (other - motion) * 0.5 * size.xy;
            if (dot(apart, apart) > 1.0) {
                // Two surfaces in a motion texel, a pixel or more apart: the one whose history is more like the new frame here.
                const vec2 was_other = before(uv, other);
                const mediump vec3 a = history_bilinear(was).rgb - c,
                                   b = history_bilinear(was_other).rgb - c;
                if (dot(b, b) < dot(a, a)) was = was_other;
            }
            bool used = false;
            mediump vec4 old = vec4(0.0);
            if (!mirror && all(greaterThanEqual(was, vec2(0.0))) && all(lessThanEqual(was, vec2(1.0)))) {
                old = history_at(was);
                // Not where it was of a kind no pixel here is (the road coming out from behind a mirror).
                used = old.a > least - 0.4 && old.a < most + 0.4;
            }
#ifdef STEADY
            const Steady st = steady_begin(was, used, y.x, length((uv - was) * vec2(3840.0, 2160.0)));
#endif
            if (used) {
                mediump vec3 held = clamp(to_ycc(old.rgb), mean - reach, mean + reach);
                mediump float share = params.x;
#ifdef STEADY
                held = steady_keep(st, to_ycc(old.rgb), held);
                if (steady.z > 0.5) share = share / max(share + st.settled * (1.0 - share), 1e-3);
#endif
                c = max(from_ycc(mix(held, y.xyz, share)), vec3(0.0));
            }
#ifdef STEADY
            mediump float thin = 0.0;
            if (steady.y > 0.5) {
                mediump float l[9];
                l[0] = y.x, l[2] = n.x, l[4] = w.x, l[5] = e.x, l[7] = s.x;
                l[1] = LOOK(-1, -1).x, l[3] = LOOK(1, -1).x, l[6] = LOOK(-1, 1).x, l[8] = LOOK(1, 1).x;
                thin = thin_feature(l);
            }
            steady_out = steady_end(st, y.x, thin, 1.0);
            if (mirror) steady_out.a = 1.0;
#endif
        }
    }
#ifndef HISTORY_ONLY
    o_color = vec4(target.x > 0.5 ? c * c : c, 1.0);
#endif
    o_history = vec4(c, own.a);
#ifdef STEADY
    o_steady = steady_out;
#endif
}
