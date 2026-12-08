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
    vec4 jitter; // x, y: the frame's, its pixels (y down)
    vec4 last;   // as temporal.frag's
};

// A sample d of the frame's pixels away counts exp(-kFall d^2), and so does the new frame with its nearest.
const mediump float kFall = 4.0;
// Where nothing moves the history may be this many times farther from the new frame's colours: what it holds that a frame
// has not drawn is kept there. Where it moves kFast pixels of the target a frame or more, params.y alone.
const mediump float kStill = 3.0, kFast = 4.0;

layout(location = 0) out mediump vec4 o_color;
layout(location = 1) out mediump vec4 o_history;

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
        const mediump vec3 mean = (y.xyz + n.xyz + s.xyz + e.xyz + w.xyz) * 0.2;
        const mediump vec3 dy = y.xyz - mean, dn = n.xyz - mean, ds = s.xyz - mean, de = e.xyz - mean, dw = w.xyz - mean;
        const mediump vec3 reach = params.y * sqrt((dy * dy + dn * dn + ds * ds + de * de + dw * dw) * 0.2);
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
                    const mediump vec3 wide = reach * mix(kStill, 1.0, min(length((uv - was) * size.xy) / kFast, 1.0));
                    out_ycc = mix(clamp(to_ycc(old.rgb), mean - wide, mean + wide), fresh, params.x * exp(-kFall * dot(d, d)));
                }
            }
        }
        c = max(from_ycc(out_ycc), vec3(0.0));
    }
    o_history = vec4(c, own_kind);
    o_color = vec4(target.x > 0.5 ? c * c : c, 1.0);
}
