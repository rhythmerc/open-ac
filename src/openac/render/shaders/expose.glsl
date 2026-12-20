// The eyes' exposure (light/exposure.h): linear light `c` times `gain` (0: as it is), bent by `curve` (0 .. 1) short of
// white from 0.6 up, white at 4, so a bright sky keeps its colours and its clouds: by its brightest channel for the most
// part (the hue kept), in part each channel alone (the very bright going pale).
mediump vec3 exposed(mediump vec3 c, mediump float gain, mediump float curve) {
    if (gain <= 0.0) return c;
    c *= gain;
    const mediump float top = max(c.r, max(c.g, c.b));
    if (top <= 0.6) return c;
    // Reinhard's curve over the rest, its white at 4: t (1 + t / w^2) / (1 + t), w = (4 - 0.6) / 0.4.
    const mediump vec4 t = max(vec4(c, top) - 0.6, vec4(0.0)) * 2.5;
    const mediump vec4 bent = min(vec4(c, top), vec4(0.6)) + 0.4 * min(t * (1.0 + t * 0.013841) / (1.0 + t), vec4(1.0));
    return mix(c, 0.6 * c * (bent.a / top) + 0.4 * bent.rgb, curve);
}
