// The sky towards a direction (world, unit; sky.frag and forward.frag's reflections), in display space, as AC draws it
// (docs/formats/assetto_corsa.md "Weather"): 3/2 of the horizon's colour going to the colour overhead by the square root of
// the height's sine (the horizon's alone at and below it) and the sun's colour in a glow around it (a narrow lobe and a
// wide one, gone 90 degrees away), the whole going to 0.76 of the ambient light by the fog's share; then the sun's
// disc (about 0.7 degrees across).
mediump vec3 sky_color(vec3 d, vec3 to_sun, mediump vec3 horizon, mediump vec3 overhead, mediump vec3 sun,
                       mediump vec3 ambient, mediump float fog) {
    const float s = max(dot(d, to_sun), 0.0); // full precision: the disc is within 1e-4 of 1
    const mediump float s2 = s * s, s4 = s2 * s2, s8 = s4 * s4, s32 = s8 * s8 * s8 * s8;
    mediump vec3 c = 1.5 * mix(horizon, overhead, sqrt(clamp(d.y, 0.0, 1.0))) + sun * (0.176 * s32 * s8 + 0.105 * s4);
    c = mix(c, 0.76 * ambient, fog);
    if (s > 0.99998) c += 4.0 * sun;
    return min(c, vec3(1.0));
}
