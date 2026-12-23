#version 450
#extension GL_GOOGLE_include_directive : require
// The sky's colour towards each pixel (sky.glsl), with the clouds from the cloud map (a cube: the clouds' shade in r,
// how much they hide in g; ForwardRenderer::set_clouds), written for the target as forward.frag does (decoded first
// when lit in linear light).

layout(location = 0) in vec3 v_dir;

layout(set = 3, binding = 0) uniform SkyFragmentUniforms {
    vec4 horizon;   // rgb, display space; w: the exposure's curve's hue (exposed())
    vec4 overhead;  // rgb, display space; w: how far ACES's toe is let up (exposed())
    vec4 sun;       // xyz: towards the sun (world, unit)
    vec4 sun_color; // rgb: the sun's colour, display space
    vec4 target;    // x: the power the colour is raised to as it is written; yz: the exposure's gain and curve (exposed()); w: 1 when lit in linear light
    vec4 ambient;   // rgb: the ambient light's colour, display space; w: the share of the sky the fog hides
    vec4 cloud_light; // sky.glsl cloud_color's `light`
    vec4 clouds;      // x: COVER (0: no clouds)
    vec4 moon;        // xyz: towards the moon (world, unit); w: 1 when it is drawn
    vec4 moon_color;  // rgb: its disc's colour, display space
    vec4 stars;       // xyz: the axis the sky turns about; w: the stars' brightness (0: none)
    vec4 turn;        // x: the sky's turn about it, radians; y: the moonlit share of the sky's light (0: none); z: the
                      // faintest star seen in a sky as bright as its mean, magnitudes; w: the moon's glare (0: a faint glow)
    vec4 storm;       // xyz: towards a lightning flash (world, unit); w: its light (0: none)
    vec4 cloud_age;   // the procedural clouds' cache's bands (render/cloud_cache.h Ages): x the next, y how many, z a
                      // face's, w a face's side, texels
    vec4 cloud_step;  // xy: metres the clouds moved against the eyes each frame (0: none to follow); z the height and
                      // w the farthest they are read at, metres
    vec4 day;         // rgb: the sun's light in the air (light::sun_glow, display space); w: its disc and glare (0: AC's sky)
    vec4 sim;         // the simulated sky (light/atmosphere.h): x its share (0: none), y its level, z the sun's height in its table
    vec4 sim_haze;    // rgb: its haze's colour
};

layout(set = 2, binding = 0) uniform mediump samplerCube cloud_map;
layout(set = 2, binding = 1) uniform mediump sampler2D moon_map; // its near side (render/moon_picture.h), north up

layout(set = 2, binding = 2) uniform sampler3D sky_table; // light::Atmosphere's

layout(location = 0) out vec4 o_color;

#include "sky.glsl"
#include "expose.glsl"

// A number 0 <= h < 1 for each cell of a grid (a hash of its corner).
float hash(vec3 p) {
    p = fract(p * vec3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yxz + 33.33);
    return fract((p.x + p.y) * p.z);
}

// The stars towards `d` (in the turning sky's frame), `up` how high it is (the world's, 0 at the horizon), `limit` the
// faintest seen there overhead, magnitudes (light::star_limit): the sky cut into cells 1/200 across, one star in a cell in
// fifty, somewhere well inside it: 16,000, as many as the sky has to magnitude 7. Their magnitudes fall as the sky's do,
// three times as many for each one fainter (N to m: 10^(m / 2)), the few past magnitude 0 held there, as bright as
// the display goes; each 2.5 times as bright as the next. The fainter are lost first: near the limit; towards the horizon, through five times the air and into
// the glow there. Each a soft dot a pixel across, the bright no wider (`pixel`: a pixel's size there), bluish to
// yellowish. Display space.
mediump vec3 stars_at(vec3 d, float up, float pixel, float limit) {
    const float kCells = 200.0;
    const vec3 cell = floor(d * kCells);
    if (hash(cell) < 0.98) return vec3(0.0);
    const float y = clamp(up, 0.0, 1.0), air = inversesqrt(1.0 - 0.96 * (1.0 - y * y));
    const float m = max(7.0 + 0.602 * log2(max(hash(cell + 71.0), 1e-5)), 0.0) + 0.3 * (air - 1.0);
    const mediump float seen = smoothstep(0.0, 0.8, limit - 0.7 * (1.0 - smoothstep(0.0, 0.57, y)) - m); // (sin 35 degrees)
    if (seen <= 0.0) return vec3(0.0);
    const vec3 place = normalize((cell + 0.25 + 0.5 * vec3(hash(cell + 17.0), hash(cell + 31.0), hash(cell + 47.0))) / kCells);
    const float away = length(d - place) / max(pixel, 1e-5);
    const mediump float bright = pow(exp2(-1.3288 * m), 1.0 / 2.7); // (10^(-0.4 m), the faint lifted a little: a display's 2.2)
    const mediump float warm = hash(cell + 89.0);
    return seen * bright * exp(-2.0 * away * away) * mix(vec3(0.82, 0.91, 1.0), vec3(1.0, 0.88, 0.72), warm * warm);
}

// Where to read the procedural clouds' cache towards `d`: where what is there now was when its band was last refreshed
// (render/cloud_cache.h Ages; the clouds at the cache's height, moved by the frames since times the step, as the
// temporal march reads its history), so a band refreshed a few frames ago shows them where they are now rather than
// jumping on as it is refreshed.
vec3 cloud_read(vec3 d) {
    if (cloud_step.x == 0.0 && cloud_step.y == 0.0) return d;
    // Its face and row (the cube's faces as cube_face has them: +x -x +y -y +z -z; rows from the top).
    const vec3 a = abs(d);
    int face;
    float t;
    if (a.x >= a.y && a.x >= a.z) face = d.x > 0.0 ? 0 : 1, t = -d.y / a.x;
    else if (a.y >= a.z) face = d.y > 0.0 ? 2 : 3, t = d.y > 0.0 ? d.z / a.y : -d.z / a.y;
    else face = d.z > 0.0 ? 4 : 5, t = -d.y / a.z;
    const float row = clamp(floor((t + 1.0) * 0.5 * cloud_age.z), 0.0, cloud_age.z - 1.0);
    const float band = float(face) * cloud_age.z + row;
    const float ago = floor(mod(cloud_age.x - 1.0 - band + cloud_age.y, cloud_age.y) / 6.0);
    // (the shell at the height over a round earth, as cloud_march.frag's to_shell)
    const float r = 6371000.0, h = cloud_step.z, c = h * (2.0 * r + h), b = r * d.y;
    const float s = min(c / (sqrt(b * b + c) + b), cloud_step.w);
    return normalize(d * s + vec3(cloud_step.x, 0.0, cloud_step.y) * ago);
}

// `v` turned by `a` radians about the unit axis `k`.
vec3 turned(vec3 v, vec3 k, float a) {
    return v * cos(a) + cross(k, v) * sin(a) + k * dot(k, v) * (1.0 - cos(a));
}

// The sky simulated towards `d` (light::Atmosphere::sky), in linear light: its table's, and its haze's light by how near the
// sun it is (Henyey and Greenstein's phase, g 0.8).
vec3 simulated(vec3 d) {
    const float up = clamp(d.y, 0.0, 1.0), flat_d = max(length(d.xz), 1e-4), flat_s = max(length(sun.xz), 1e-4);
    const float around = clamp(dot(d.xz, sun.xz) / (flat_d * flat_s), -1.0, 1.0);
    const vec2 at = vec2(sqrt(0.5 - 0.5 * around), sqrt(up));
    const vec4 t = textureLod(sky_table, vec3((at * 31.0 + 0.5) / 32.0, sim.z), 0.0);
    const float toward = up * sun.y + sqrt(max((1.0 - up * up) * (1.0 - sun.y * sun.y), 0.0)) * around;
    const float p = inversesqrt(1.64 - 1.6 * toward);
    return (t.rgb + sim_haze.rgb * (t.a * 0.02865 * p * p * p)) * sim.y;
}

// AC's sky (sky.glsl) with the sun as an eye or a lens shows it: its glow in the air short of white (each channel bent from
// 0.7 towards 1), so the sky keeps its blue and its clouds their shapes about it; its glare over the sky and the clouds, as
// much as the clouds let it through; the cloud before it glowing; and its disc (0.7 degrees across). Display space.
mediump vec3 sunny_sky(vec3 d, mediump vec3 at_horizon, mediump vec3 up, mediump vec4 over) {
    const mediump float s = max(dot(d, sun.xyz), 0.0), s2 = s * s, s4 = s2 * s2, s8 = s4 * s4, s32 = s8 * s8 * s8 * s8;
    mediump vec3 c = 1.5 * mix(at_horizon, up, sqrt(clamp(d.y, 0.0, 1.0))) + day.rgb * (0.2 * s4 + 0.25 * s32 * s8);
    if (sim.x > 0.0) c = mix(c, pow(simulated(d), vec3(1.0 / 2.2)), sim.x);
    c = mix(c, 1.0 - 0.3 * exp((0.7 - c) / 0.3), greaterThan(c, vec3(0.7)));
    c = c * (1.0 - over.a) + over.rgb;
    c = mix(c, 0.76 * ambient.rgb, ambient.w);
    const float away = length(d - sun.xyz), pixel = max(length(fwidth(d)), 1e-5);
    const mediump float through = 1.0 - over.a, r = away * 60.0, fade = max(1.0 - away, 0.0);
    const mediump float seen = clouds.y > 0.0 ? 1.0 - textureLod(cloud_map, cloud_read(sun.xyz), 0.0).a : through;
    const mediump float glare = (3.0 / (1.0 + r * r) + 0.45 * fade * fade * fade * inversesqrt(1.0 + 0.04 * r * r)) * seen;
    const mediump float veil = 2.6 * over.a * sqrt(through) * (0.9 * exp2(-14.0 * away) + 0.2 * exp2(-4.0 * away));
    const mediump float clear = day.w * (1.0 - ambient.w);
    c = 1.0 - (1.0 - min(c, vec3(1.0))) * (1.0 - min(day.rgb * ((glare + veil) * clear), vec3(1.0)));
    const mediump float disc = clamp((0.0062 - away) / pixel + 0.5, 0.0, 1.0) * through * clear;
    return max(c, mix(day.rgb, vec3(1.0), 0.7) * disc);
}

void main() {
    const vec3 d = normalize(v_dir);
    mediump vec4 over = vec4(0.0);
    if (clouds.x > 0.0) {
        const mediump vec4 m = texture(cloud_map, clouds.y > 0.0 ? cloud_read(d) : d);
        over = clouds.y > 0.0 ? m : cloud_color(m.r, m.g, cloud_light, clouds.x); // (y: procedural, the texel as it is)
    }
    // The moonlight the air scatters (light::moon_glow, in linear light; the colours are display space's).
    mediump float lit = 1.0;
    float faintest = turn.z; // (the faintest star there, by how bright the sky is: light::star_limit)
    if (turn.y > 0.0) {
        const float toward = dot(d, moon.xyz);
        const mediump float glow = 0.605 * (1.06 + toward * toward) + 3.73 * exp2(-4.757 * sqrt(max(2.0 - 2.0 * toward, 0.0)));
        const mediump float level = 1.0 + turn.y * (glow - 1.0);
        lit = pow(level, 1.0 / 2.2), faintest -= 0.2886 * log2(level);
    }
    mediump vec3 c;
    if (day.w > 0.0 || sim.x > 0.0) c = sunny_sky(d, horizon.rgb * lit, overhead.rgb * lit, over);
    else c = sky_color(d, sun.xyz, horizon.rgb * lit, overhead.rgb * lit, sun_color.rgb, ambient.rgb, ambient.w, over);
    // Lightning (Lighting::Sky's flash; uniforms alone, read here rather than baked into the clouds' cube): the clouds
    // lit from within, most the way it struck (a bolt's: where it leaves them), the clear sky a little. The bolt itself
    // is drawn after (shaders/bolt.vert).
    if (storm.w > 0.0) {
        const mediump float toward = max(dot(d, storm.xyz), 0.0);
        const mediump float near = toward * toward * toward * toward;
        c += vec3(0.8, 0.85, 1.0) * storm.w * (0.12 + 0.88 * near) * (0.3 + 0.7 * over.a);
    }
    // The night's (light::day_light): the stars, carried with the sky's turn, and the moon's disc (about half a
    // degree across) with a faint glow around it; behind the clouds and the fog.
    if (stars.w > 0.0 || moon.w > 0.0) {
        mediump vec3 night = vec3(0.0);
        if (stars.w > 0.0 && d.y > -0.05)
            night += stars.w * stars_at(turned(d, stars.xyz, -turn.x), d.y, length(fwidth(d)), faintest);
        if (moon.w > 0.0) {
            // Its disc 1.2 degrees across (more than twice the real one's, to be seen), its edge a pixel soft.
            const float away = length(d - moon.xyz), pixel = max(length(fwidth(d)), 1e-5);
            const mediump float disc = clamp((0.0105 - away) / pixel + 0.5, 0.0, 1.0);
            // Its near side, its north to the sky's north pole (the sky turns westwards about the south one, `stars`), so it
            // leans over as it rises and sets. The picture's half side is 1.04 of its radius; 128 texels across.
            const vec3 east = normalize(cross(stars.xyz, moon.xyz)), north = cross(east, moon.xyz);
            const vec2 at = 0.5 + vec2(dot(d, east), -dot(d, north)) * (0.5 / (0.0105 * 1.04));
            const mediump vec3 face = moon_color.rgb * textureLod(moon_map, at, log2(max(pixel * 4100.0, 1.0))).rgb;
            if (turn.w > 0.0) {
                // Its glare, as an eye or a lens spreads a bright light (by the square of the angle: its root here, in
                // display space), over the clouds too, as much as the moon itself comes through them.
                const mediump float through = 1.0 - over.a, r = away * 95.0, fade = max(1.0 - away * 2.0, 0.0);
                const mediump float seen = clouds.y > 0.0 ? 1.0 - textureLod(cloud_map, cloud_read(moon.xyz), 0.0).a : through;
                const mediump float glare = (1.0 - disc) * 0.35 * inversesqrt(1.0 + r * r) * fade * fade * seen;
                // And its light thrown on by the cloud before it: most where the cloud is neither thin nor thick.
                const mediump float veil = 2.6 * over.a * sqrt(through) * (0.4 * exp2(-20.0 * away) + 0.12 * exp2(-6.0 * away));
                c += moon_color.rgb * ((glare + veil) * turn.w * (1.0 - ambient.w));
            } else {
                const mediump float glow = max(1.0 - away * 6.0, 0.0);
                night += moon_color.rgb * (0.03 * glow * glow * glow);
            }
            // Its light and the sky's before it added as light (the square root standing for the display's power), so in a
            // bright evening's sky it keeps its colour.
            const mediump vec3 shown = face * (disc * (1.0 - over.a) * (1.0 - ambient.w));
            c = sqrt(c * c + shown * shown);
        }
        c += night * (1.0 - over.a) * (1.0 - ambient.w);
        // A dark sky's gradients dithered (half a level either way), or they show as rings.
        c += (hash(vec3(gl_FragCoord.xy, 7.0)) - 0.5) / 255.0;
    }
    if (sim.x > 0.0 && stars.w <= 0.0 && moon.w <= 0.0) c += (hash(vec3(gl_FragCoord.xy, 7.0)) - 0.5) / 255.0; // (its gradients too)
    if (target.w > 0.5) c = pow(max(c, vec3(0.0)), vec3(2.2));
    c = exposed(c, target.y, target.z, horizon.w, overhead.w);
    if (target.x != 1.0) c = pow(max(c, vec3(0.0)), vec3(target.x));
    o_color = vec4(c, 1.0);
}
