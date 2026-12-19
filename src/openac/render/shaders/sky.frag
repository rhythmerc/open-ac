#version 450
#extension GL_GOOGLE_include_directive : require
// The sky's colour towards each pixel (sky.glsl), with the clouds from the cloud map (a cube: the clouds' shade in r,
// how much they hide in g; ForwardRenderer::set_clouds), written for the target as forward.frag does (decoded first
// when lit in linear light).

layout(location = 0) in vec3 v_dir;

layout(set = 3, binding = 0) uniform SkyFragmentUniforms {
    vec4 horizon;   // rgb, display space
    vec4 overhead;  // rgb, display space
    vec4 sun;       // xyz: towards the sun (world, unit)
    vec4 sun_color; // rgb: the sun's colour, display space
    vec4 target;    // x: the power the colour is raised to as it is written; w: 1 when lit in linear light
    vec4 ambient;   // rgb: the ambient light's colour, display space; w: the share of the sky the fog hides
    vec4 cloud_light; // sky.glsl cloud_color's `light`
    vec4 clouds;      // x: COVER (0: no clouds)
    vec4 moon;        // xyz: towards the moon (world, unit); w: 1 when it is drawn
    vec4 moon_color;  // rgb: its disc's colour, display space
    vec4 stars;       // xyz: the axis the sky turns about; w: the stars' brightness (0: none)
    vec4 turn;        // x: the sky's turn about it, radians; y: the moonlit share of the sky's light (0: none)
    vec4 storm;       // xyz: towards a lightning flash (world, unit); w: its light (0: none)
    vec4 cloud_age;   // the procedural clouds' cache's bands (render/cloud_cache.h Ages): x the next, y how many, z a
                      // face's, w a face's side, texels
    vec4 cloud_step;  // xy: metres the clouds moved against the eyes each frame (0: none to follow); z the height and
                      // w the farthest they are read at, metres
};

layout(set = 2, binding = 0) uniform mediump samplerCube cloud_map;

layout(location = 0) out vec4 o_color;

#include "sky.glsl"

// A number 0 <= h < 1 for each cell of a grid (a hash of its corner).
float hash(vec3 p) {
    p = fract(p * vec3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yxz + 33.33);
    return fract((p.x + p.y) * p.z);
}

// The stars towards `d` (in the turning sky's frame), `up` how high it is (the world's, 0 at the horizon): the sky cut
// into cells 1/200 across, one star in a cell in fifty, somewhere well inside it, its brightness a number of its own to
// the 6th power (a few bright, many faint); each a soft dot, the faint about a pixel across and the brightest about two
// (`pixel`: a pixel's size there). Towards the horizon a city's glow drowns them, the faint first: from about 35
// degrees up all are seen; lower, fewer of the faint, and those left dimmer, down to the brightest few at the horizon.
mediump float stars_at(vec3 d, float up, float pixel) {
    const float kCells = 200.0;
    const vec3 cell = floor(d * kCells);
    if (hash(cell) < 0.98) return 0.0;
    const mediump float clear = smoothstep(0.0, 0.57, up); // (sin 35 degrees)
    const mediump float rank = hash(cell + 71.0);           // (its brightness's own number: the faint low)
    const mediump float seen = smoothstep(1.0 - clear, 1.0 - clear + 0.15, rank) * (0.35 + 0.65 * clear);
    if (seen <= 0.0) return 0.0;
    const vec3 place = normalize((cell + 0.25 + 0.5 * vec3(hash(cell + 17.0), hash(cell + 31.0), hash(cell + 47.0))) / kCells);
    const float away = length(d - place) / max(pixel, 1e-5);
    const mediump float bright = pow(rank, 6.0);
    const mediump float spread = mix(2.4, 0.8, bright); // (a Gaussian's: half its width's square's inverse, pixels)
    return seen * (0.45 + 1.2 * bright) * exp(-away * away * spread);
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

void main() {
    const vec3 d = normalize(v_dir);
    mediump vec4 over = vec4(0.0);
    if (clouds.x > 0.0) {
        const mediump vec4 m = texture(cloud_map, clouds.y > 0.0 ? cloud_read(d) : d);
        over = clouds.y > 0.0 ? m : cloud_color(m.r, m.g, cloud_light, clouds.x); // (y: procedural, the texel as it is)
    }
    // The moonlight the air scatters (light::moon_glow, in linear light; the colours are display space's).
    mediump float lit = 1.0;
    if (turn.y > 0.0) {
        const float toward = dot(d, moon.xyz);
        const mediump float glow = 0.605 * (1.06 + toward * toward) + 3.73 * exp2(-4.757 * sqrt(max(2.0 - 2.0 * toward, 0.0)));
        lit = pow(1.0 + turn.y * (glow - 1.0), 1.0 / 2.2);
    }
    mediump vec3 c = sky_color(d, sun.xyz, horizon.rgb * lit, overhead.rgb * lit, sun_color.rgb, ambient.rgb, ambient.w, over);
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
            night += stars.w * stars_at(turned(d, stars.xyz, -turn.x), d.y, length(fwidth(d))) * vec3(0.9, 0.95, 1.0);
        if (moon.w > 0.0) {
            // Its disc 1.2 degrees across (more than twice the real one's, to be seen), its edge a pixel soft.
            const float away = length(d - moon.xyz), pixel = max(length(fwidth(d)), 1e-5);
            const mediump float glow = max(1.0 - away * 6.0, 0.0);
            night += moon_color.rgb * (clamp((0.0105 - away) / pixel + 0.5, 0.0, 1.0) + 0.03 * glow * glow * glow);
        }
        c += night * (1.0 - over.a) * (1.0 - ambient.w);
        // A dark sky's gradients dithered (half a level either way), or they show as rings.
        c += (hash(vec3(gl_FragCoord.xy, 7.0)) - 0.5) / 255.0;
    }
    if (target.w > 0.5) c = pow(c, vec3(2.2));
    if (target.x != 1.0) c = pow(max(c, vec3(0.0)), vec3(target.x));
    o_color = vec4(c, 1.0);
}
