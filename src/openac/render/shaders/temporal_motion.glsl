// Temporal antialiasing's motion of a pixel (temporal.frag, temporal_upscale.frag): the includer has u_motion, v_layer, v_ndc,
// v_far and `target` as temporal.frag has them.

// The pixel's motion, from the four motion texels around it. Those of its own kind (the moving items', or the world's):
// where they are one surface, between them (`other` the same); at an outline, the nearest one's, and the farthest one's
// or the sky's in `other` (a fence and what is seen through it share their texels). With none, what is infinitely far (the
// sky), or the other kind's where that is all there is (a mark drawn on glass, a thing thinner than a texel).
// `mirror`: the texel the pixel is in is a mirror's.
vec2 motion_at(vec2 uv, bool moving, out vec2 other, out bool mirror) {
    const vec2 count = vec2(textureSize(u_motion, 0).xy);
    const vec2 corner = floor(uv * count - 0.5);
    const vec2 mid = (corner + 1.0) / count; // (amid the four: no doubt which they are)
    const float layer = float(v_layer);
    vec4 w = textureGather(u_motion, vec3(mid, layer), 3); // (0,1) (1,1) (1,0) (0,0)
    mirror = false;
    if (target.y > 0.5) {
        const vec2 in_it = uv * count - 0.5 - corner;
        mirror = (in_it.y >= 0.5 ? (in_it.x >= 0.5 ? w.y : w.x) : (in_it.x >= 0.5 ? w.z : w.w)) < -1.0;
        w = mix(w, w / 1024.0, lessThan(w, vec4(-1.0)));
    }
    const vec4 d = max(moving ? -w : w, vec4(0.0));
    const float nearest = max(max(d.x, d.y), max(d.z, d.w)), farthest = min(min(d.x, d.y), min(d.z, d.w));
    const vec4 o = abs(w);
    if (farthest * 1.5 >= nearest && (nearest > 0.0 || moving || min(min(o.x, o.y), min(o.z, o.w)) > 0.0))
        return other = textureLod(u_motion, vec3(uv, layer), 0.0).xy;
    const vec2 far = v_ndc - v_far.xy / v_far.z;
    if (nearest <= 0.0) return other = far;
    const vec2 last = count - 1.0;
    const vec2 near_at = d.x == nearest ? vec2(0, 1) : d.y == nearest ? vec2(1, 1) : d.z == nearest ? vec2(1, 0) : vec2(0, 0);
    const vec2 motion = texelFetch(u_motion, ivec3(clamp(corner + near_at, vec2(0.0), last), v_layer), 0).xy;
    other = motion;
    if (moving) return motion;
    // The farthest of its kind (the moving items' texels left out), or the sky where a texel has nothing.
    const vec4 f = mix(d, vec4(1e9), lessThan(w, vec4(0.0)));
    const float most = min(min(f.x, f.y), min(f.z, f.w));
    if (most <= 0.0) {
        other = far;
    } else if (most * 1.5 < nearest) {
        const vec2 far_at = f.x == most ? vec2(0, 1) : f.y == most ? vec2(1, 1) : f.z == most ? vec2(1, 0) : vec2(0, 0);
        other = texelFetch(u_motion, ivec3(clamp(corner + far_at, vec2(0.0), last), v_layer), 0).xy;
    }
    return motion;
}

vec2 before(vec2 uv, vec2 motion) { return uv - vec2(motion.x, -motion.y) * 0.5; }
