#version 450
// Procedural clouds (render/clouds.h, render/cloud_cache.h) towards each texel of a face of the cloud cache: marched
// through the layer of cloud between two shells around the earth (so they reach down to the horizon as they would), a
// few steps, each lit by the light (the sun, or the moon) through two steps towards it, its light scattered many times
// as three octaves of the once-scattered (Hillaire, SIGGRAPH 2016), plus the sky's light from above and less below;
// far ones go into the horizon's haze. Written as the sky takes it (sky.glsl's `clouds`): their light, display space,
// already times how much of the sky they hide, and that share in alpha. Drawn with sky.vert (its direction). With
// TEMPORAL (CloudSky::temporal), each refresh marched at its own place within the texel and mixed here with the last
// refreshes' result, moved with the clouds.

layout(location = 0) in vec3 v_dir;

layout(set = 2, binding = 0) uniform sampler2D weather_map; // r where clouds gather, g their kind's stray, ba where the heaps are read (CloudTextures::kStrayUp)
layout(set = 2, binding = 1) uniform sampler3D shape_noise; // r their heaps, gba Worley's billows
#ifdef TEMPORAL
// The cache as the last refreshes left it (render/cloud_cache.h, CloudSky::temporal): a copy, so it is read while the
// cache is drawn.
layout(set = 2, binding = 2) uniform samplerCube history_map;
#endif

layout(set = 3, binding = 0) uniform CloudMarchUniforms {
    vec4 weather;   // x coverage, y kind (0 stratus .. 1 cumulus), z extinction a metre of density 1, w steps
    vec4 layer;     // x its floor, y its thickness (metres above the eyes), z the earth's radius, w the farthest marched
    vec4 map;       // xy: where the map is read for the eyes (metres, wrapped), z: 1 / its period
    vec4 shape;     // xy: the same for the heaps, z: 1 / their period
    vec4 detail;    // xy: the same for the detail, z: 1 / its period, w: how far it wears the heaps
    vec4 to_light;  // xyz: towards the light (unit)
    vec4 light;     // rgb: its colour as it lights them
    vec4 ambient_top;    // rgb: the sky's light on the layer's top
    vec4 ambient_bottom; // rgb: and on its floor
    vec4 haze;      // rgb: the horizon's colour far clouds go into, w: 1 / the distance that takes them most of the way
    vec4 frame;     // x: the steps' start this refresh (0..1), y: a texel's angle (radians), z: the heaps' texels a side,
                    // w: the map's
#ifdef TEMPORAL
    vec4 temporal;  // xy: this refresh's place within the texel (texels, -0.5..0.5); z: the height (metres above the
                    // eyes) the history is moved at; w: the new march's share (1: the history not read)
    vec4 shift;     // xy: metres the clouds have moved against the eyes since this band's last refresh (x, z)
#endif
};

layout(location = 0) out vec4 o_color;

float remap(float x, float a, float b, float c, float d) { return c + (x - a) / (b - a) * (d - c); }

// How much cloud there may be at a height h (0 the layer's floor, 1 its top) for a kind (render/clouds.cpp profile).
float profile(float h, float kind) {
    if (h <= 0.0 || h >= 1.0) return 0.0;
    const float top = 0.2 + 0.8 * kind;
    return smoothstep(0.0, 0.04 + 0.11 * kind, h) * (1.0 - smoothstep(top * (0.4 + 0.2 * kind), top, h));
}

// The cloud's density at p (metres from the eyes; p.y the height above the ground), h its height in the layer, seen
// over `span` metres (a texel's width there: the noise read at the level of that detail); with `fine`, its edges worn
// by the detail (render/clouds.cpp cloud_density without it).
float density(vec3 p, float h, float span, bool fine) {
    const vec4 m = textureLod(weather_map, (p.xz + map.xy) * map.z, log2(max(span * frame.w * map.z, 1e-3)));
    const float cover = clamp(weather.x * (0.35 + 1.3 * m.r) + 0.6 * smoothstep(0.7, 1.0, weather.x), 0.0, 1.4);
    const float shaped = profile(h, clamp(weather.y + (m.g - 0.5) * 0.6, 0.0, 1.0));
    if (shaped <= 0.0) return 0.0;
    // (read from higher or lower and from aside, strayed over the map, or the same few clouds stand in a grid: render/clouds.h)
    const float aside = (m.a - 0.5) * 900.0;
    const float texels = span * frame.z; // (the heaps' texels it spans, times their period)
    const float heaps = textureLod(shape_noise, vec3(p.x + shape.x + aside, p.y + (m.b - 0.5) * 7000.0, p.z + shape.y - aside) * shape.z, log2(max(texels * shape.z, 1e-3))).r;
    float d = clamp(remap(heaps * shaped, 1.0 - cover, 1.0, 0.0, 1.0), 0.0, 1.0);
    if (fine && d > 0.0) {
        const vec3 n = textureLod(shape_noise, vec3(p.x + detail.x, p.y, p.z + detail.y) * detail.z, log2(max(texels * detail.z, 1e-3))).gba;
        const float billows = dot(n, vec3(0.625, 0.25, 0.125));
        // Wisps at the floor, billows higher up.
        const float wear = mix(1.0 - billows, billows, clamp(h * 4.0, 0.0, 1.0));
        d = clamp(remap(d, wear * detail.w, 1.0, 0.0, 1.0), 0.0, 1.0);
    }
    return d;
}

// From the eyes (on the ground) along a direction going up by dy: how far to the shell `height` above the ground, and
// how high above it a point t along is. (Each written so no two large numbers are taken from each other.)
float to_shell(float dy, float height) {
    const float c = height * (2.0 * layer.z + height), b = layer.z * dy;
    return c / (sqrt(b * b + c) + b);
}
float height_at(float t, float dy) {
    const float q = t * (2.0 * layer.z * dy + t);
    return q / (sqrt(layer.z * layer.z + q) + layer.z);
}

// Henyey-Greenstein's phase, times 4 pi (1 for light scattered evenly).
float phase(float c, float g) {
    const float g2 = g * g;
    return (1.0 - g2) / pow(max(1.0 + g2 - 2.0 * g * c, 1e-4), 1.5);
}

// The clouds towards d (unit): their light, already times how much of the sky they hide, and that share.
vec4 march(vec3 d) {
    if (d.y < -0.03 || weather.x <= 0.0) return vec4(0.0);
    const float t0 = to_shell(d.y, layer.x);
    if (t0 >= layer.w) return vec4(0.0);
    // At most 6 km into the layer (low down, the way through it is tens of km: its first few hide the rest, and the
    // steps stay a few hundred metres apart).
    const float t1 = min(min(to_shell(d.y, layer.x + layer.y), layer.w), t0 + 6000.0);
    const float dt = (t1 - t0) / weather.w;
    // Each texel's steps a share of a step along (a pattern of its own), so the steps' layers do not show as bands.
    // That pattern moves each refresh, and the cache keeps a running mean of them.
    const float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))) + frame.x);
    float t = t0 + dt * jitter;
    // The light's phase for each octave: forward scattering, less in each, and a little thrown back.
    const float c = dot(d, to_light.xyz);
    // (and by night the rim of light about the moon: to_light.w)
    const float ph0 = mix(phase(c, -0.15), phase(c, 0.6), 0.6) + (to_light.w > 0.0 ? to_light.w * phase(c, 0.88) : 0.0), ph1 = mix(phase(c, -0.1), phase(c, 0.3), 0.6), ph2 = 1.0;
    vec3 lit = vec3(0.0);
    float through = 1.0, first = t1;
    // Coarse steps until one lands in cloud; then back half a step and on in fine ones (120 m at most), so a cloud's
    // face is lit where it is (its first few hundred metres hide the rest), coarse again after four without cloud.
    const float coarse = dt, fine = min(dt, 120.0);
    float step = coarse;
    int empty = 0;
    for (int i = 0; i < 28 && t < t1; ++i) {
        vec3 p = d * t;
        p.y = height_at(t, d.y);
        const float h = (p.y - layer.x) / layer.y;
        const float span = t * frame.y;
        const float dens = density(p, h, span, true);
        if (dens <= 0.0) {
            if (step < coarse && ++empty >= 4) step = coarse;
            t += step;
            continue;
        }
        if (step == coarse && fine < coarse) {
            t = max(t - 0.5 * coarse, t0), step = fine, empty = 0;
            continue;
        }
        empty = 0;
        first = min(first, t);
        // Towards the light: two steps, 150 and 600 m along (the second standing for 900 m).
        float depth = 0.0;
        const vec3 q1 = p + to_light.xyz * 150.0, q2 = p + to_light.xyz * 600.0;
        depth += density(q1, (q1.y - layer.x) / layer.y, max(span, 150.0), false) * 300.0;
        depth += density(q2, (q2.y - layer.x) / layer.y, max(span, 600.0), false) * 900.0;
        depth *= weather.z;
        // Scattered many times: each octave less of the light, through less of the depth, less forward.
        const float sun = ph0 * exp(-depth) + 0.6 * ph1 * exp(-0.3 * depth) + 0.4 * ph2 * exp(-0.1 * depth);
        // The sky's light, less where cloud stands over the point (the way to the light standing for the way up): a
        // heap's shaded core and a sheet's thick places darker, its thin ones lighter.
        const float open_sky = 0.35 + 0.65 * exp(-0.25 * depth);
        const vec3 light_here = light.rgb * sun + mix(ambient_bottom.rgb, ambient_top.rgb, clamp(h, 0.0, 1.0)) * open_sky;
        const float kept = exp(-dens * weather.z * step);
        lit += through * light_here * (1.0 - kept);
        through *= kept;
        if (through < 0.02) break;
        t += step;
    }
    const float hidden = 1.0 - through;
    // Their colour rolled off from 0.6 towards 1 in each channel, so a sunlit face comes near white (and whiter, as
    // film goes) without going flat past it, and its shading stays.
    const vec3 colour = lit / max(hidden, 1e-4);
    lit = mix(colour, 1.0 - 0.4 * exp((0.6 - colour) / 0.4), greaterThan(colour, vec3(0.6))) * hidden;
    // Far away, into the haze of the horizon.
    const float near = exp(-first * haze.w);
    return vec4(mix(haze.rgb * hidden, lit, near), hidden);
}

void main() {
#ifdef TEMPORAL
    // Marched from this refresh's place within the texel (v_dir goes one texel's way along x and y by its
    // derivatives); the last refreshes' result read where what is now at the texel's middle was then: the clouds at
    // the layer's height, moved by the shift (render/clouds.h cloud_history_dir). Kilometres away, they are moved by a
    // direction alone, and the cache is in the world's directions: the head's turn does not move them.
    const vec4 now = march(normalize(v_dir + dFdx(v_dir) * temporal.x + dFdy(v_dir) * temporal.y));
    if (temporal.w >= 1.0) {
        o_color = now;
        return;
    }
    const vec3 middle = normalize(v_dir);
    const float t = min(to_shell(middle.y, temporal.z), layer.w);
    const vec4 was = texture(history_map, normalize(middle * t + vec3(shift.x, 0.0, shift.y)));
    o_color = mix(was, now, temporal.w);
#else
    o_color = march(normalize(v_dir));
#endif
}
