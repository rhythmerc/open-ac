#version 450
#extension GL_GOOGLE_include_directive : require
// Temporal antialiasing into a target and a history larger than the frame (render/temporal.h): as temporal.frag, but each
// pixel takes the new frame's samples around it, where the jitter put them, each by how near it is; and the nearer the
// nearest, the more the new frame counts. What is drawn without jitter is the new frame's, enlarged in one bilinear look (about
// half of a driver's view: a sharper filter there cost the Quest 3 more than all the rest of this).

layout(location = 0) flat in int v_layer;
layout(location = 1) in vec2 v_ndc;
layout(location = 2) in vec3 v_far;

layout(set = 2, binding = 0) uniform mediump sampler2DArray u_color;   // as temporal.frag's, smaller than the target; linear
layout(set = 2, binding = 1) uniform mediump sampler2DArray u_history;
layout(set = 2, binding = 2) uniform highp sampler2DArray u_motion;
#ifdef STEADY
layout(set = 2, binding = 3) uniform mediump sampler2DArray u_steady; // temporal_steady.glsl's second history
#endif

layout(set = 3, binding = 0) uniform TemporalFragmentUniforms {
    vec4 size;   // the target's size, and one over it
    vec4 params; // as temporal.frag's
    vec4 target; // as temporal.frag's
    vec4 drawn;  // as temporal.frag's
    vec4 jitter; // x, y: the frame's, its pixels (y down); z: TemporalOptions::share_speed; w: box_falloff
                 // (target.z: 1 for TemporalOptions::clip)
    vec4 last;   // as temporal.frag's
    vec4 steady;      // as temporal.frag's
    vec4 steady_more; // as temporal.frag's
};

// A sample d of the frame's pixels away counts exp(-kFall d^2), and so does the new frame with its nearest.
const mediump float kFall = 4.0;
// Where nothing moves the history may be this many times farther from the new frame's colours: what it holds that a frame
// has not drawn is kept there. Where it moves kFast pixels of the target a frame or more, params.y alone.
const mediump float kStill = 3.0, kFast = 4.0;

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
#include "temporal_motion.glsl"
#ifdef STEADY
#include "temporal_steady.glsl"
#endif

mediump vec4 look(ivec2 at) {
    const mediump vec4 c = texelFetch(u_color, ivec3(clamp(at, ivec2(0), ivec2(drawn.xy) - 1), v_layer), 0);
    return vec4(to_ycc(display(c.rgb)), c.a);
}

// The new frame's samples around a pixel, each counting exp(-k |d + step|^2) over the middle one's (d: from the pixel to the
// middle one, frame pixels).
mediump vec3 gathered(mediump float k, vec2 d, mediump vec4 y, mediump vec4 n, mediump vec4 s, mediump vec4 e, mediump vec4 w) {
    const mediump vec4 g = exp(-k) * exp(-2.0 * k * vec4(-d.y, d.y, d.x, -d.x)); // n s e w
    return (y.xyz + n.xyz * g.x + s.xyz * g.y + e.xyz * g.z + w.xyz * g.w) / (1.0 + g.x + g.y + g.z + g.w);
}

// The frame as it is at a place in it (its pixels).
mediump vec3 enlarged(vec2 p) { return display(textureLod(u_color, vec3(p * drawn.zw, float(v_layer)), 0.0).rgb); }

void main() {
    const vec2 uv = gl_FragCoord.xy * size.zw;
    const vec2 at = uv * drawn.xy, p = at + jitter.xy;
    const mediump float kind = texelFetch(u_color, ivec3(ivec2(at), v_layer), 0).a;
    const bool unjittered = target.y > 0.5 ? abs(kind - 0.4375) < 0.01 : kind < 0.28;
    mediump vec3 c;
    mediump float own_kind = kind;
#ifdef STEADY
    // (Unless the history is used: settled. A pixel revealed from behind the car or a mirror is caught by its kind, and the
    // second history is read bilinearly: theirs never unsettles the world's beside them.)
    mediump vec4 steady_out = vec4(0.0);
#endif
    if (unjittered) {
        c = enlarged(at);
#ifdef STEADY
        steady_out = vec4(vec2(to_ycc(c).x), 0.0, 1.0);
#endif
    } else {
        const ivec2 i = ivec2(floor(p));
        const vec2 d = vec2(i) + 0.5 - p; // the nearest sample from here
        const mediump vec4 y = look(i), n = look(i + ivec2(0, -1)), s = look(i + ivec2(0, 1)), e = look(i + ivec2(1, 0)), w = look(i + ivec2(-1, 0));
        mediump vec3 fresh = gathered(kFall, d, y, n, s, e, w);
        // The colours around: the five alike, or the nearer counting more (exp(-jitter.w |d + step|^2) over the middle one's).
        const mediump vec4 b = jitter.w > 0.0 ? exp(-jitter.w) * exp(-2.0 * jitter.w * vec4(-d.y, d.y, d.x, -d.x)) : vec4(1.0);
        const mediump float all_b = 1.0 / (1.0 + b.x + b.y + b.z + b.w);
        const mediump vec3 mean = (y.xyz + n.xyz * b.x + s.xyz * b.y + e.xyz * b.z + w.xyz * b.w) * all_b;
        const mediump vec3 dy = y.xyz - mean, dn = n.xyz - mean, ds = s.xyz - mean, de = e.xyz - mean, dw = w.xyz - mean;
        const mediump vec3 reach = params.y * sqrt((dy * dy + dn * dn * b.x + ds * ds * b.y + de * de * b.z + dw * dw * b.w) * all_b);
        mediump vec3 out_ycc = fresh;
        own_kind = y.a;
#ifdef STEADY
        steady_out = vec4(vec2(fresh.x), 0.0, params.w > 0.5 ? 1.0 : 0.0);
#endif
        if (params.w > 0.5 && max(reach.x, max(reach.y, reach.z)) > kFlat) {
            const mediump float least = min(y.a, min(min(n.a, s.a), min(e.a, w.a))), most = max(y.a, max(max(n.a, s.a), max(e.a, w.a)));
            vec2 other;
            bool mirror;
            const vec2 motion = motion_at(uv, least < 0.28, other, mirror);
            vec2 was = before(uv, motion);
            const vec2 apart = (other - motion) * 0.5 * size.xy;
            if (dot(apart, apart) > 1.0) {
                const vec2 was_other = before(uv, other);
                const mediump vec3 have = from_ycc(fresh);
                const mediump vec3 a = history_bilinear(was).rgb - have,
                                   b = history_bilinear(was_other).rgb - have;
                if (dot(b, b) < dot(a, a)) was = was_other;
            }
            bool used = false;
            mediump vec4 old = vec4(0.0);
            if (mirror) {
                // (Seen through a window, whose alpha hides its own: drawn without jitter.)
                out_ycc = to_ycc(enlarged(at));
            } else if (all(greaterThanEqual(was, vec2(0.0))) && all(lessThanEqual(was, vec2(1.0)))) {
                old = history_at(was);
                used = old.a > least - 0.4 && old.a < most + 0.4;
            }
#ifdef STEADY
            const mediump float luma_now = fresh.x;
            const Steady st = steady_begin(was, used, luma_now, length((uv - was) * vec2(3840.0, 2160.0)));
            // Settling: a pixel just revealed takes the new frame's samples wider (as a frame of the target's size would
            // have them), until a fifth settled.
            if (steady.z > 0.5 && !mirror) {
                const mediump float sharpness = min(clamp(st.settled * 5.0, 0.0, 1.0), 1.0 - steady.w);
                if (sharpness < 1.0) fresh = gathered(kFall * mix(1.0 / (steady_more.w * steady_more.w), 1.0, sharpness), d, y, n, s, e, w);
                if (!used) out_ycc = fresh;
            }
#endif
            if (used) {
                const float speed = length((uv - was) * size.xy); // target pixels a frame
                mediump float tight = min(speed / kFast, 1.0);
#ifdef STEADY
                if (steady.z > 0.5) tight = max(tight, max(1.0 - st.settled, steady.w)); // (tight until settled)
#endif
                const mediump vec3 wide = reach * mix(kStill, 1.0, tight);
                mediump vec3 held = to_ycc(old.rgb);
                if (target.z > 0.5) {
                    // Towards the mean along the line from it, until within (Karis 2014): its hue kept.
                    const mediump vec3 off = held - mean, apart = abs(off) / max(wide, vec3(kFlat));
                    const mediump float most_apart = max(apart.x, max(apart.y, apart.z));
                    if (most_apart > 1.0) held = mean + off / most_apart;
                } else {
                    held = clamp(held, mean - wide, mean + wide);
                }
#ifdef STEADY
                held = steady_keep(st, to_ycc(old.rgb), held);
#endif
                // The new frame's share: by its nearest sample, and as it moves more of it everywhere (the history,
                // resampled each frame, blurs as it moves: Yang et al. 2009).
                const mediump float near = exp(-kFall * dot(d, d));
                const mediump float moving = jitter.z > 0.0 ? min(speed / jitter.z, 1.0) : 0.0;
                mediump float share = params.x * mix(near, 1.0, moving);
#ifdef STEADY
                // (Settling: the history counting as much as it has settled, beside the new frame's samples.)
                if (steady.z > 0.5) share = share / max(share + st.settled * (1.0 - share), 1e-3);
#endif
                out_ycc = mix(held, fresh, share);
            }
#ifdef STEADY
            // A thin feature at the new frame's sample nearest the pixel, counted by how near.
            mediump float thin = 0.0;
            if (steady.y > 0.5) {
                mediump float l[9];
                l[0] = y.x, l[2] = n.x, l[4] = w.x, l[5] = e.x, l[7] = s.x;
                l[1] = look(i + ivec2(-1, -1)).x, l[3] = look(i + ivec2(1, -1)).x;
                l[6] = look(i + ivec2(-1, 1)).x, l[8] = look(i + ivec2(1, 1)).x;
                thin = thin_feature(l);
            }
            steady_out = steady_end(st, luma_now, thin, exp(-kFall * dot(d, d)));
            if (mirror) steady_out.a = 1.0;
#endif
        }
        c = max(from_ycc(out_ycc), vec3(0.0));
    }
    o_history = vec4(c, own_kind);
#ifndef HISTORY_ONLY
    o_color = vec4(target.x > 0.5 ? c * c : c, 1.0);
#endif
#ifdef STEADY
    o_steady = steady_out;
#endif
}
