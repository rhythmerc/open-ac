// The eyes' exposure (light/exposure.h): linear light `c` times `gain` (0: as it is), then bent short of white by a curve.
// `curve`: how far, 0 .. 1 (it goes with the day), and 2 times which (light::ExposureTuning::Curve):
// - 0, soft: as it is up to 0.6, bent from there, white at 4: a bright sky keeps its colours and its clouds.
// - 1, white held: the same with its white where the gain takes the display's own: what was white stays white, and
//   nothing is bent where the picture is not brightened.
// - 2, ACES: the film-like curve of the Academy Color Encoding System over the whole picture, as Stephen Hill fitted it
//   (BakingLab, MIT: THIRD-PARTY-NOTICES.md), its light scaled so that a middle grey (0.18) stays as it is.
// - below 0, ACES without its toe, for the night: what is under a middle grey (by its brightest channel) as it is, ACES's from
//   twice that up. -1 to -2: how far it is bent; -3 to -4: from ACES whole to it, as dusk goes.
// - 3 and up, AgX: Troy Sobotka's film-like curve, over the whole picture, the very bright going pale before it is cut off;
//   as three.js has it (MIT: THIRD-PARTY-NOTICES.md), its light scaled the same. Each one up is 0.2 more of the punch
//   (light::ExposureTuning::punch): the shown colours to a power, their saturation with it; 1 is AgX's known "Punchy" look.
// ACES bends each channel alone, so a bright red goes orange (its green goes on up where the red has stopped): `hue`, 0 .. 1
// (light::ExposureTuning::hue), is how far its colour goes back to the light's own hue, its brightest and its least channel kept
// and the third between them where it was. `toe`, 0 .. 3 (light::ExposureTuning::toe_let_up): how far
// ACES's toe is let up, two of its own constants raised, a middle grey staying where it was. (Its own uniform: packed in one with the
// hue, taking them apart cost 0.3 ms on the Quest.)
// The first two go by the brightest channel for the most part (the hue kept), in part each channel alone (the very bright
// going pale).
//
// kCurves: which of them this drive can need (render::ShaderSwitches::curves), the others' code left out: 1 << which each,
// 32 ACES without its toe (with 4); 0: none, the light as it is.
layout(constant_id = 5) const int kCurves = 63;
mediump vec3 exposed(mediump vec3 c, mediump float gain, mediump float curve, mediump float hue, mediump float toe) {
    if (kCurves == 0 || gain <= 0.0) return c;
    c *= gain;
    if ((kCurves & 8) != 0 && curve > 5.5) {
        const highp float step_of = floor((curve - 6.0) * 0.5), punch = 0.2 * step_of;
        // (Linear light's Rec. 709 to AgX's own colours; then its logarithm, 10 stops under the middle grey to 6.5 over.)
        const highp vec3 v = exp2(-0.29864 + punch * (0.94146 - 0.124875 * punch)) *
                             (max(c, vec3(0.0)) * mat3(0.54481, 0.37380, 0.08139, 0.14044, 0.75415, 0.10541, 0.08882, 0.17886, 0.73232));
        const highp vec3 x = clamp((log2(max(v, vec3(1e-10))) + 12.47393) / 16.5, 0.0, 1.0), x2 = x * x, x4 = x2 * x2;
        highp vec3 film = 15.5 * x4 * x2 - 40.14 * x4 * x + 31.96 * x4 - 6.868 * x2 * x + 0.4298 * x2 + 0.1191 * x - 0.00232;
        film = pow(max(film, vec3(1e-6)), vec3(1.0 + 0.35 * punch));
        film = mix(vec3(dot(film, vec3(0.2126, 0.7152, 0.0722))), film, 1.0 + 0.4 * min(punch, 1.0));
        film *= mat3(1.12710, -0.11061, -0.01649, -0.14133, 1.15782, -0.01649, -0.14133, -0.11061, 1.25194);
        film = pow(max(film, vec3(1e-6)), vec3(2.2));
        film *= mat3(1.6605, -0.5876, -0.0728, -0.1246, 1.1329, -0.0083, -0.0182, -0.1006, 1.1187);
        return mix(c, clamp(film, 0.0, 1.0), curve - 6.0 - 2.0 * step_of);
    }
    if ((kCurves & 4) != 0 && (curve > 3.5 || curve < -0.5)) {
        mediump float far = curve - 4.0;
        if ((kCurves & 32) != 0 && curve < 0.0) {
            const mediump float high = smoothstep(0.18, 0.36, max(c.r, max(c.g, c.b)));
            far = curve < -2.5 ? mix(1.0, high, -3.0 - curve) : high * (-1.0 - curve);
            if (far <= 0.0) return c;
        }
        // (In half precision: at most 0.2 of 255 from full; its squares past its largest number from some 180 up, long white by then.)
        const mediump vec3 was = clamp(c, vec3(0.0), vec3(64.0));
        const mediump vec3 v = 1.465 * (was * mat3(0.59719, 0.35458, 0.04823, 0.07600, 0.90834, 0.01566, 0.02840, 0.13383, 0.83777));
        const mediump vec3 film = (v * (v + (0.0245786 + 0.13 * toe)) - 0.000090537) / (v * (0.983729 * v + 0.4329510) + (0.238081 + 0.19 * toe));
        mediump vec3 shown = clamp(film * mat3(1.60475, -0.53108, -0.07367, -0.10208, 1.10813, -0.00605, -0.00327, -0.07276, 1.07602), 0.0, 1.0);
        const mediump float low = min(was.r, min(was.g, was.b)), range = max(was.r, max(was.g, was.b)) - low;
        const mediump float least = min(shown.r, min(shown.g, shown.b)), most = max(shown.r, max(shown.g, shown.b));
        // (Not in the all but black: under 6e-5 half precision may take the range for 0, and a pixel went bright yellow.)
        if (range > 1e-4) shown = mix(shown, least + (most - least) * vec3((was - low) / range), hue);
        return mix(c, shown, far);
    }
    if ((kCurves & 3) == 0) return c;
    const mediump float top = max(c.r, max(c.g, c.b));
    if (top <= 0.6) return c;
    // Reinhard's curve over the rest, its white at w: t (1 + t / w^2) / (1 + t), w = (white - 0.6) / 0.4.
    const bool held = (kCurves & 2) != 0 && curve > 1.5;
    const mediump float w = held ? (max(gain, 1.0) - 0.6) * 2.5 : 8.5;
    const mediump vec4 t = max(vec4(c, top) - 0.6, vec4(0.0)) * 2.5;
    const mediump vec4 bent = min(vec4(c, top), vec4(0.6)) + 0.4 * min(t * (1.0 + t / (w * w)) / (1.0 + t), vec4(1.0));
    return mix(c, 0.6 * c * (bent.a / top) + 0.4 * bent.rgb, held ? curve - 2.0 : curve);
}
