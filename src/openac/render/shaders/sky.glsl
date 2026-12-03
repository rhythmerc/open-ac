// The sky towards a direction (world, unit; sky.frag and forward.frag's reflections): the horizon's colour at and below
// the horizon, the colour overhead straight up, between them by the square of the height (most of the sky stays
// near the horizon's colour); the sun's disc (about 0.7 degrees across) and a glow around it, in its colour.
mediump vec3 sky_color(vec3 d, vec3 to_sun, mediump vec3 horizon, mediump vec3 overhead, mediump vec3 sun) {
    const mediump float up = clamp(d.y, 0.0, 1.0);
    mediump vec3 c = mix(horizon, overhead, up * up);
    const float s = max(dot(d, to_sun), 0.0); // full precision: the disc is within 1e-4 of 1
    c += sun * (0.04 * pow(s, 128.0) + 0.015 * pow(s, 12.0) + (s > 0.99998 ? 4.0 : 0.0));
    return c;
}
