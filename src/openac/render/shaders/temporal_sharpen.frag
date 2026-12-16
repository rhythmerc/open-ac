#version 450
// Temporal antialiasing's sharpening (render/temporal.h, TemporalOptions::sharpen): the target written from the history the
// pass before it wrote (display space), each pixel sharpened against the four beside it as far as it can be before any of
// its colors would leave the range those four span, and less where it stands out from them alone (noise). After the
// robust contrast-adaptive sharpening of AMD's FidelityFX Super Resolution (MIT; THIRD-PARTY-NOTICES.md), its limits.

layout(location = 0) flat in int v_layer;
layout(location = 1) in vec2 v_ndc;
layout(location = 2) in vec3 v_far;

layout(set = 2, binding = 0) uniform mediump sampler2DArray u_history; // temporal antialiasing's, this frame's

layout(set = 3, binding = 0) uniform TemporalSharpenUniforms {
    vec4 params; // x: the strength (0..1); y: 1 when the target encodes sRGB itself; z, w: the part written, pixels
};

layout(location = 0) out mediump vec4 o_color;

// The lobe's most (a fourth less a sixteenth: no ringing past the four's range).
const mediump float kLimit = 0.25 - 1.0 / 16.0;

mediump vec3 at(ivec2 p) { return texelFetch(u_history, ivec3(clamp(p, ivec2(0), ivec2(params.zw) - 1), v_layer), 0).rgb; }

void main() {
    const ivec2 p = ivec2(gl_FragCoord.xy);
    const mediump vec3 c = at(p), n = at(p + ivec2(0, -1)), s = at(p + ivec2(0, 1)), e = at(p + ivec2(1, 0)), w = at(p + ivec2(-1, 0));
    const mediump vec3 lo = min(min(n, s), min(e, w)), hi = max(max(n, s), max(e, w));
    // How far each color may go down before reaching 0 or up before reaching 1, as a share of the four.
    const mediump vec3 down = lo / max(4.0 * hi, vec3(1e-4));
    const mediump vec3 up = (1.0 - hi) / min(4.0 * lo - 4.0, vec3(-1e-4));
    const mediump vec3 lobes = max(-down, up);
    mediump float lobe = max(-kLimit, min(max(lobes.r, max(lobes.g, lobes.b)), 0.0)) * params.x;
    // Noise: the middle standing out from the four (luma, twice over), sharpened half as much.
    const mediump vec3 to_luma = vec3(0.5, 1.0, 0.5);
    const mediump float lc = dot(c, to_luma), ln = dot(n, to_luma), ls = dot(s, to_luma), le = dot(e, to_luma), lw = dot(w, to_luma);
    const mediump float range = max(max(max(ln, ls), max(le, lw)), lc) - min(min(min(ln, ls), min(le, lw)), lc);
    lobe *= 1.0 - 0.5 * clamp(abs(0.25 * (ln + ls + le + lw) - lc) / max(range, 1e-4), 0.0, 1.0);
    const mediump vec3 sharp = clamp((lobe * (n + s + e + w) + c) / (4.0 * lobe + 1.0), 0.0, 1.0);
    o_color = vec4(params.y > 0.5 ? sharp * sharp : sharp, 1.0);
}
