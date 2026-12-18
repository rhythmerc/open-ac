#version 450
// The headset's loading screen (src/app/loading_screen.h): a dark blue floor under the player, paler into the distance, and
// the night beyond it. They meet in a soft horizon, the floor the brighter side, with a little haze standing over it. Low
// mist drifts on the floor, in place there (metres, each eye's own view of it), so it lies flat and at a depth. Over the
// whole target; the colours are sRGB values. Leaving, it clears off the drive drawn under it, the haze last.

layout(set = 3, binding = 0) uniform LoadingUniforms {
    vec4 state; // seconds; 1: the target takes linear light; how far faded in, 0..1; how far cleared away, 0..1
};

layout(location = 0) in vec3 v_dir;
layout(location = 1) flat in vec3 v_eye;
layout(location = 0) out vec4 out_color;

const float kDown = 1.2; // the floor under the seated space's middle, m
const vec3 kZenith = vec3(0.0, 4.0, 14.0) / 255.0, kSky = vec3(1.0, 10.0, 33.0) / 255.0;
const vec3 kFeet = vec3(0.0, 9.0, 32.0) / 255.0, kFar = vec3(8.0, 41.0, 116.0) / 255.0;

// 0..1, even in any small neighbourhood of pixels (interleaved gradient noise).
float noise(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }

float lattice(vec2 p) {
    p = fract(p * vec2(0.1031, 0.1030));
    p += dot(p, p.yx + 33.33);
    return fract((p.x + p.y) * p.x * 7.13);
}
// Smooth swells about 1 across, 0..1.
float swells(vec2 p) {
    const vec2 i = floor(p), f = p - i, s = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    return mix(mix(lattice(i), lattice(i + vec2(1, 0)), s.x), mix(lattice(i + vec2(0, 1)), lattice(i + vec2(1, 1)), s.x), s.y);
}

void main() {
    const vec3 d = normalize(v_dir);
    const float t = state.x;
    const float up = asin(clamp(d.y, -1.0, 1.0)); // above level, radians
    // The floor: where this ray meets it.
    const float away = (v_eye.y + kDown) / max(-d.y, 0.004) * length(d.xz); // m
    const vec2 at = v_eye.xz + normalize(d.xz + vec2(1e-6)) * away;
    const float mist = swells(at * 0.55 + vec2(t * 0.05, t * 0.03)) * 0.6 + swells(at * 1.3 - vec2(t * 0.06, -t * 0.04) + 17.0) * 0.4;
    const float seen = exp(-away / 9.0); // (the mist's shapes melt together with distance)
    vec3 floor_color = mix(kFeet, kFar, 1.0 - exp(-away / 7.5));
    floor_color *= 1.0 + 0.55 * (mist - 0.5) * seen;
    // The night, and the haze over the horizon.
    const float above = max(up, 0.0);
    vec3 sky_color = mix(kSky, kZenith, smoothstep(0.0, 0.9, above));
    sky_color = mix(sky_color, kFar, 0.58 * exp(-above / 0.085));
    const float haze = exp(-abs(up) / 0.16);
    vec3 c = mix(floor_color, sky_color, smoothstep(-0.030, 0.034, up)) * state.z;
    // So dark a gradient shows its steps in 8 bits: half a step of noise each way.
    c = max(c + (noise(gl_FragCoord.xy) - 0.5) / 255.0, 0.0);
    float cover = 1.0 - smoothstep(0.0, 1.0, state.w * 1.5 - 0.5 * haze);
    if (state.y > 0.5) {
        c = mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c));
        cover = 1.0 - pow(1.0 - cover, 2.2); // (as even to the eye as it would be blended in sRGB)
    }
    out_color = vec4(c, cover);
}
