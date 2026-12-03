// The sky towards a direction (world, unit; sky.frag and forward.frag's reflections): the horizon's colour at and below
// the horizon, the colour overhead straight up, between them by the square of the height (most of the sky stays
// near the horizon's colour); the sun's disc (about 0.7 degrees across) and a glow around it, in its colour.
mediump vec3 sky_color(vec3 d, vec3 to_sun, mediump vec3 horizon, mediump vec3 overhead, mediump vec3 sun) {
    const mediump float up = clamp(d.y, 0.0, 1.0);
    mediump vec3 c = mix(horizon, overhead, up * up);
    const float s = max(dot(d, to_sun), 0.0); // full precision: the disc is within 1e-4 of 1
    // The glow by squaring (s^128 and s^12). The disc's edge is spread over the pixel's own change of s, and where that
    // is wider than the disc (a curved or bumpy mirror far away) its light is spread with it: the sun shimmers in no
    // single pixel.
    const float s2 = s * s, s4 = s2 * s2, s8 = s4 * s4, s16 = s8 * s8, s32 = s16 * s16, s64 = s32 * s32;
    const float fw = max(fwidth(s), 1e-7), disc = 1.0 - 0.99998;
    c += sun * (0.04 * s64 * s64 + 0.015 * s8 * s4 + 4.0 * smoothstep(-fw, fw, s - 0.99998) * min(1.0, disc / fw));
    return c;
}
