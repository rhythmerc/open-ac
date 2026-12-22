// The eyes' exposure (light/exposure.h): linear light `c` times `gain` (0: as it is), then bent short of white by a curve.
// `curve`: how far, 0 .. 1 (it goes with the day), and 2 times which (light::ExposureTuning::Curve):
// - 0, soft: as it is up to 0.6, bent from there, white at 4: a bright sky keeps its colours and its clouds.
// - 1, white held: the same with its white where the gain takes the display's own: what was white stays white, and
//   nothing is bent where the picture is not brightened.
// - 2, ACES: the film-like curve of the Academy Color Encoding System over the whole picture, as Stephen Hill fitted it
//   (BakingLab, MIT: THIRD-PARTY-NOTICES.md), its light scaled so that a middle grey (0.18) stays as it is.
// The first two go by the brightest channel for the most part (the hue kept), in part each channel alone (the very bright
// going pale).
mediump vec3 exposed(mediump vec3 c, mediump float gain, mediump float curve) {
    if (gain <= 0.0) return c;
    c *= gain;
    if (curve > 3.5) {
        // (In full precision: its smallest numbers are below half precision's.)
        const highp vec3 v = 1.465 * (max(c, vec3(0.0)) * mat3(0.59719, 0.35458, 0.04823, 0.07600, 0.90834, 0.01566, 0.02840, 0.13383, 0.83777));
        const highp vec3 film = (v * (v + 0.0245786) - 0.000090537) / (v * (0.983729 * v + 0.4329510) + 0.238081);
        const highp vec3 shown = film * mat3(1.60475, -0.53108, -0.07367, -0.10208, 1.10813, -0.00605, -0.00327, -0.07276, 1.07602);
        return mix(c, clamp(shown, 0.0, 1.0), curve - 4.0);
    }
    const mediump float top = max(c.r, max(c.g, c.b));
    if (top <= 0.6) return c;
    // Reinhard's curve over the rest, its white at w: t (1 + t / w^2) / (1 + t), w = (white - 0.6) / 0.4.
    const bool held = curve > 1.5;
    const mediump float w = held ? (max(gain, 1.0) - 0.6) * 2.5 : 8.5;
    const mediump vec4 t = max(vec4(c, top) - 0.6, vec4(0.0)) * 2.5;
    const mediump vec4 bent = min(vec4(c, top), vec4(0.6)) + 0.4 * min(t * (1.0 + t / (w * w)) / (1.0 + t), vec4(1.0));
    return mix(c, 0.6 * c * (bent.a / top) + 0.4 * bent.rgb, held ? curve - 2.0 : curve);
}
