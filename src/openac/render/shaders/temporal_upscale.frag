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

layout(set = 3, binding = 0) uniform TemporalFragmentUniforms {
    vec4 size;   // the target's size, and one over it
    vec4 params; // as temporal.frag's
    vec4 target; // as temporal.frag's
    vec4 drawn;  // as temporal.frag's
    vec4 jitter; // x, y: the frame's, its pixels (y down); z: TemporalOptions::share_speed; w: box_falloff
                 // (target.z: 1 for TemporalOptions::clip)
    vec4 last;   // as temporal.frag's
};

// A sample d of the frame's pixels away counts exp(-kFall d^2), and so does the new frame with its nearest.
const mediump float kFall = 4.0;
// Where nothing moves the history may be this many times farther from the new frame's colours: what it holds that a frame
// has not drawn is kept there. Where it moves kFast pixels of the target a frame or more, params.y alone.
const mediump float kStill = 3.0, kFast = 4.0;

#ifdef HISTORY_ONLY
layout(location = 0) out mediump vec4 o_history; // (the target written from it by temporal_sharpen.frag)
#else
layout(location = 0) out mediump vec4 o_color;
layout(location = 1) out mediump vec4 o_history;
#endif

mediump vec3 display(mediump vec3 c) { return target.x > 0.5 ? sqrt(c) : c; }

#define HISTORY_SIZE last.xy
#define HISTORY_TEXEL last.zw
#include "temporal.glsl"
#include "temporal_motion.glsl"

mediump vec4 look(ivec2 at) {
    const mediump vec4 c = texelFetch(u_color, ivec3(clamp(at, ivec2(0), ivec2(drawn.xy) - 1), v_layer), 0);
    return vec4(to_ycc(display(c.rgb)), c.a);
}

// The frame as it is at a place in it (its pixels).
mediump vec3 enlarged(vec2 p) { return display(textureLod(u_color, vec3(p * drawn.zw, float(v_layer)), 0.0).rgb); }

void main() {
    const vec2 uv = gl_FragCoord.xy * size.zw;
    const vec2 at = uv * drawn.xy, p = at + jitter.xy;
    const mediump float kind = texelFetch(u_color, ivec3(ivec2(at), v_layer), 0).a;
    const bool steady = target.y > 0.5 ? abs(kind - 0.4375) < 0.01 : kind < 0.28;
    mediump vec3 c;
    mediump float own_kind = kind;
    if (steady) {
        c = enlarged(at);
    } else {
        const ivec2 i = ivec2(floor(p));
        const vec2 d = vec2(i) + 0.5 - p; // the nearest sample from here
        const mediump vec4 y = look(i), n = look(i + ivec2(0, -1)), s = look(i + ivec2(0, 1)), e = look(i + ivec2(1, 0)), w = look(i + ivec2(-1, 0));
        // exp(-kFall |d + step|^2) over the middle one's.
        const mediump vec4 g = exp(-kFall) * exp(-2.0 * kFall * vec4(-d.y, d.y, d.x, -d.x)); // n s e w
        const mediump vec3 fresh = (y.xyz + n.xyz * g.x + s.xyz * g.y + e.xyz * g.z + w.xyz * g.w) / (1.0 + g.x + g.y + g.z + g.w);
        // The colours around: the five alike, or the nearer counting more (exp(-jitter.w |d + step|^2) over the middle one's).
        const mediump vec4 b = jitter.w > 0.0 ? exp(-jitter.w) * exp(-2.0 * jitter.w * vec4(-d.y, d.y, d.x, -d.x)) : vec4(1.0);
        const mediump float all_b = 1.0 / (1.0 + b.x + b.y + b.z + b.w);
        const mediump vec3 mean = (y.xyz + n.xyz * b.x + s.xyz * b.y + e.xyz * b.z + w.xyz * b.w) * all_b;
        const mediump vec3 dy = y.xyz - mean, dn = n.xyz - mean, ds = s.xyz - mean, de = e.xyz - mean, dw = w.xyz - mean;
        const mediump vec3 reach = params.y * sqrt((dy * dy + dn * dn * b.x + ds * ds * b.y + de * de * b.z + dw * dw * b.w) * all_b);
        mediump vec3 out_ycc = fresh;
        own_kind = y.a;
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
            if (mirror) {
                // (Seen through a window, whose alpha hides its own: drawn without jitter.)
                out_ycc = to_ycc(enlarged(at));
            } else if (all(greaterThanEqual(was, vec2(0.0))) && all(lessThanEqual(was, vec2(1.0)))) {
                const mediump vec4 old = history_at(was);
                if (old.a > least - 0.4 && old.a < most + 0.4) {
                    const float speed = length((uv - was) * size.xy); // target pixels a frame
                    const mediump vec3 wide = reach * mix(kStill, 1.0, min(speed / kFast, 1.0));
                    mediump vec3 held = to_ycc(old.rgb);
                    if (target.z > 0.5) {
                        // Towards the mean along the line from it, until within (Karis 2014): its hue kept.
                        const mediump vec3 off = held - mean, apart = abs(off) / max(wide, vec3(kFlat));
                        const mediump float most_apart = max(apart.x, max(apart.y, apart.z));
                        if (most_apart > 1.0) held = mean + off / most_apart;
                    } else {
                        held = clamp(held, mean - wide, mean + wide);
                    }
                    // The new frame's share: by its nearest sample, and as it moves more of it everywhere (the history,
                    // resampled each frame, blurs as it moves: Yang et al. 2009).
                    const mediump float near = exp(-kFall * dot(d, d));
                    const mediump float moving = jitter.z > 0.0 ? min(speed / jitter.z, 1.0) : 0.0;
                    out_ycc = mix(held, fresh, params.x * mix(near, 1.0, moving));
                }
            }
        }
        c = max(from_ycc(out_ycc), vec3(0.0));
    }
    o_history = vec4(c, own_kind);
#ifndef HISTORY_ONLY
    o_color = vec4(target.x > 0.5 ? c * c : c, 1.0);
#endif
}
