#version 450
// The headset's loading screen (src/app/loading_screen.h): a dark blue floor and the night over it, both melting into a
// band of haze at the horizon, all the way round, which drifts slowly. Over the whole target with sky.vert; the colours
// are sRGB values. Leaving, it clears off the drive drawn under it, the haze last.

layout(set = 3, binding = 0) uniform LoadingUniforms {
    vec4 state; // seconds; 1: the target takes linear light; how far faded in, 0..1; how far cleared away, 0..1
};

layout(location = 0) in vec3 v_dir;
layout(location = 0) out vec4 out_color;

const vec3 kNight = vec3(0.0, 5.0, 15.0) / 255.0;
const vec3 kFloor = vec3(0.0, 10.0, 36.0) / 255.0;
const vec3 kHaze = vec3(7.0, 34.0, 98.0) / 255.0;

// 0..1, even in any small neighbourhood of pixels (interleaved gradient noise).
float noise(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }

void main() {
    const vec3 d = normalize(v_dir);
    const float t = state.x;
    // Broad, slow swells round the horizon, -1..1.
    const float swell = (sin(d.x * 2.6 + d.z * 1.7 + t * 0.23) + sin(d.z * 4.1 - d.x * 1.9 - t * 0.17 + 1.3) + sin((d.x - d.z) * 5.7 + d.y * 6.0 + t * 0.29 + 4.0)) / 3.0;
    const float up = asin(clamp(d.y, -1.0, 1.0)); // above level, radians
    // How thick the haze is: full at the horizon, with no edge there, thinning far down the floor and sooner up the sky.
    const float above = smoothstep(-0.10, 0.10, up);
    const float reach = mix(0.46, 0.17 * (1.0 + 0.28 * swell), above);
    const float haze = exp(-(sqrt(up * up + 0.0036) - 0.06) / reach);
    vec3 c = mix(mix(kFloor, kNight, above), kHaze * (1.0 + 0.10 * swell), haze) * state.z;
    // So dark a gradient shows its steps in 8 bits: half a step of noise each way.
    c = max(c + (noise(gl_FragCoord.xy) - 0.5) / 255.0, 0.0);
    float cover = 1.0 - smoothstep(0.0, 1.0, state.w * 1.5 - 0.5 * haze * (1.0 + 0.2 * swell));
    if (state.y > 0.5) {
        c = mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c));
        cover = 1.0 - pow(1.0 - cover, 2.2); // (as even to the eye as it would be blended in sRGB)
    }
    out_color = vec4(c, cover);
}
