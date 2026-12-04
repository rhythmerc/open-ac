// The sky towards a direction (world, unit; sky.frag and forward.frag's reflections), in display space, as AC draws it
// (docs/formats/assetto_corsa.md "Weather"): 3/2 of the horizon's colour going to the colour overhead by the square root of
// the height's sine (the horizon's alone at and below it) and the sun's colour in a glow around it (a narrow lobe and a
// wide one, gone 90 degrees away), at most white; the clouds over that (`clouds`: their colour, already times their
// cover, and how much of the sky they hide); the whole going to 0.76 of the ambient light by the fog's share; then the
// sun's disc (about 0.7 degrees across), as much of it as the clouds leave.
mediump vec3 sky_color(vec3 d, vec3 to_sun, mediump vec3 horizon, mediump vec3 overhead, mediump vec3 sun,
                       mediump vec3 ambient, mediump float fog, mediump vec4 clouds) {
    const float s = max(dot(d, to_sun), 0.0); // full precision: the disc is within 1e-4 of 1
    const mediump float s2 = s * s, s4 = s2 * s2, s8 = s4 * s4, s32 = s8 * s8 * s8 * s8;
    mediump vec3 c = 1.5 * mix(horizon, overhead, sqrt(clamp(d.y, 0.0, 1.0))) + sun * (0.176 * s32 * s8 + 0.105 * s4);
    c = min(c, vec3(1.0)) * (1.0 - clouds.a) + clouds.rgb;
    c = mix(c, 0.76 * ambient, fog);
    if (s > 0.99998) c += 4.0 * (1.0 - clouds.a) * sun;
    return min(c, vec3(1.0));
}

// The clouds over the sky (sky_color's `clouds`) from the cloud map's texel: `shade`, the pictures' shade over each
// other, each times its alpha; `cover`, how much of the sky they hide. Their colour: `light.w` (CUTOFF / 2 times COLOR,
// at most 1) times the pictures' shade, plus `light.rgb` ((1 - CUTOFF) / 2 times the sun's and the ambient light's
// colours added), at most white; all times COVER.
mediump vec4 cloud_color(mediump float shade, mediump float cover, mediump vec4 light, mediump float cover_mult) {
    return cover_mult * vec4(min(light.w * shade + light.rgb * cover, vec3(cover)), cover);
}
