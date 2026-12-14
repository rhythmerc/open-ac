#version 450
// The lamps a wet road mirrors (render/wet_lamps.h; docs/RAIN.md "Lamps on a wet road"): at each texel, the direction
// it stands for (the upper half of the sphere folded as an octahedron's onto the square), the point of the road's
// plane under the eyes whose mirror direction that is (along it from the eyes mirrored through the plane), and there
// each lamp's highlight on water towards the eyes: Blinn-Phong at the water's exponent, normalized ((n + 8) / 8 pi),
// times the light reaching the point (its color, in full within its reach and falling off as the inverse square past
// it, a spot's by its cone or its glare, times how squarely the road faces it). Display space; the eyes take a share
// of it by the water's fresnel (forward.frag).

#define WET_LAMPS 48 // render::kWetLamps

layout(set = 3, binding = 0) uniform WetLampsUniforms {
    vec4 eye;   // x: the share of a spot's light its lens shows outside its cone, seen from in front (its glare); y, z
                // 0 (the lamps are given from the eyes); w: how far the road's plane is under them, metres
    vec4 gloss; // x: the water's exponent; y: the lobe's gain; z: lamps listed; w: one over the map's side, texels
    vec4 lamp[WET_LAMPS * 4]; // each (render::WetLamp): its place (less the eyes') and its reach squared; its color
                              // and 1 for a spot; the spot's direction and the cosine of its outer edge; its inner
                              // edge's, a beam's flat top and that top's softness (0: none)
};

layout(location = 0) out vec4 o_color;

void main() {
    const vec2 uv = gl_FragCoord.xy * gloss.w;
    const float a = 2.0 * uv.x - 1.0, b = 2.0 * uv.y - 1.0;
    const vec2 pd = vec2(a + b, a - b) * 0.5;
    const vec3 r = normalize(vec3(pd.x, max(1.0 - abs(pd.x) - abs(pd.y), 0.0), pd.y));
    vec3 sum = vec3(0.0);
    const float h = eye.w;
    if (r.y > 1e-4 && h > 0.0) {
        // The eyes at the origin, mirrored through the plane h under them; the point where the ray from there meets it.
        const vec3 p = vec3(r.x, 0.0, r.z) * (h / r.y) - vec3(0.0, h, 0.0);
        const vec3 v = normalize(-p);
        const int count = int(gloss.z);
        for (int i = 0; i < count; ++i) {
            const vec4 at = lamp[i * 4], color = lamp[i * 4 + 1];
            const vec3 to = at.xyz - p;
            const float d2 = dot(to, to);
            const vec3 l = to * inversesqrt(d2);
            if (l.y <= 0.0) continue;
            const float lobe = pow(max(normalize(l + v).y, 0.0), gloss.x);
            if (lobe < 1e-4) continue;
            float k = min(at.w / d2, 1.0) * l.y * lobe;
            if (color.w > 0.5) {
                const vec4 dir = lamp[i * 4 + 2], cone = lamp[i * 4 + 3];
                const float along = -dot(l, dir.xyz);
                float in_cone = smoothstep(dir.w, cone.x, along);
                if (cone.z > 0.0) in_cone *= 1.0 - smoothstep(cone.y, cone.y + cone.z, -l.y - dir.y);
                k *= max(in_cone, eye.x * smoothstep(-0.1, 0.3, along)); // (its glare: render::wet_lamp_glare)
            }
            sum += color.rgb * k;
        }
    }
    o_color = vec4(sum * gloss.y, 1.0);
}
