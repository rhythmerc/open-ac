#version 450
// Space warp's motion for each eye from the one drawn once between them (render/forward.h, reproject_motion): along the
// eye's sight through this texel, from `params.x` (the eyes' reversed depth of the nearest the world is looked for) out,
// the first point where the centre's picture shows something at or nearer than it (one step a texel of the centre's
// picture), and shows something about as near where the sight is at that thing's depth exactly; where that is much nearer
// than the step before, a thing in front of the sight that it passes behind, it goes on. That thing's point now and the last frame (its depth and motion in the centre's picture, back through the centre's
// views) seen by this eye now and the last frame: its motion and depth. Where nothing is met, the farthest thing seen on
// the way (what the centre does not see past something in front of it: what lies behind), unless the sight's own way
// shows the sky; then, or where nothing at all is seen, the sky (0). What is carried with the eyes is drawn before it, in both views: this
// triangle lies at the far distance, so that no texel of theirs is looked up (and no depth is written, which would have each
// one worked out first).
// The motion (u_centre and o_motion) holds each texel's depth in w (reversed: the greater the nearer; 0 nothing drawn;
// negative a moving item's, 1024 times it a mirror's: motion.frag).

layout(location = 0) flat in int v_layer;

layout(set = 2, binding = 0) uniform sampler2D u_centre;

layout(set = 3, binding = 0) uniform MotionCentreUniforms {
    mat4 to_centre[2];   // per eye: its normalized device coordinates (x, y, depth, 1) -> the centre's clip space
    mat4 eye_now[2];     // per eye: the world (about the eyes' middle) -> its clip space
    mat4 eye_last[2];    // the same, the last frame
    mat4 centre_from[2]; // the centre's normalized device coordinates -> that world: [0] now, [1] the last frame's
    vec4 params;         // x: the depth to begin at; y: the most steps; z: y's sign (motion.frag)
    vec4 size;           // xy: the centre's picture, texels; zw: this pass's
};

layout(location = 0) out vec4 o_motion;

float depth_of(float w) { return w < -1.0 ? -w / 1024.0 : abs(w); }

void main() {
    const int v = v_layer;
    const vec2 at = gl_FragCoord.xy / size.zw;
    const vec2 ndc = vec2(at.x * 2.0 - 1.0, 1.0 - at.y * 2.0);
    // The sight's points in the centre's clip space: a + depth * b (linear in the eye's depth).
    const vec4 a = to_centre[v] * vec4(ndc, 0.0, 1.0), b = to_centre[v][2];
    const float start = params.x;
    const vec4 c0 = a + start * b;
    const vec2 near_at = c0.xy / c0.w, far_at = a.xy / max(a.w, 1e-6);
    const int steps = clamp(int(ceil(length((near_at - far_at) * 0.5 * size.xy))), 1, int(params.y));
    vec4 found = vec4(0.0), farthest = vec4(0.0);
    vec2 found_at = vec2(0.0), farthest_at = vec2(0.0);
    bool hit = false, seen = false, open = false; // open: the last step (the sight's own way) shows the sky
    float last = 0.0; // the step before's depth in the centre's picture
    for (int i = 0; i <= steps; ++i) {
        const vec4 c = a + start * (1.0 - float(i) / float(steps)) * b;
        if (c.w <= 0.0) continue;
        const vec3 q = c.xyz / c.w;
        const vec2 t = vec2(q.x * 0.5 + 0.5, 0.5 - q.y * 0.5);
        if (any(lessThan(t, vec2(0.0))) || any(greaterThan(t, vec2(1.0)))) {
            last = q.z;
            continue;
        }
        const vec4 s = textureLod(u_centre, t, 0.0);
        const float d = depth_of(s.w);
        if (i == steps) open = d <= 0.0;
        if (d > 0.0) farthest = s, farthest_at = t, seen = true;
        // Met: something at or nearer than this point, and not far nearer than the step before (else in front of the
        // sight, passed behind). The first step takes anything nearer.
        if (d > 0.0 && d >= q.z && (i == 0 || d <= last * 1.5)) {
            // Where the sight is at that depth exactly (the step's texel may be beside the thing: a post's edge): met if
            // that texel shows something about as near.
            const float k = (a.z - d * a.w) / (d * b.w - b.z);
            const vec4 ce = a + clamp(k, 0.0, start) * b;
            const vec2 te = ce.w > 0.0 ? vec2(ce.x / ce.w * 0.5 + 0.5, 0.5 - ce.y / ce.w * 0.5) : t;
            const vec4 se = textureLod(u_centre, clamp(te, vec2(0.0), vec2(1.0)), 0.0);
            if (i == 0 || depth_of(se.w) >= d * 0.8) {
                found = depth_of(se.w) > 0.0 ? se : s, found_at = depth_of(se.w) > 0.0 ? te : t, hit = true;
                break;
            }
        }
        last = q.z;
    }
    if (!hit && seen && !open) found = farthest, found_at = farthest_at, hit = true;
    if (!hit) {
        o_motion = vec4(0.0);
        return;
    }
    // The point now and the last frame, from the centre's texel (its middle) and depth.
    const vec2 tc = (floor(found_at * size.xy) + 0.5) / size.xy;
    const vec3 now_c = vec3(tc.x * 2.0 - 1.0, 1.0 - tc.y * 2.0, depth_of(found.w));
    vec3 moved = found.xyz;
    moved.y *= params.z;
    const vec4 now = centre_from[0] * vec4(now_c, 1.0), before = centre_from[1] * vec4(now_c - moved, 1.0);
    const vec4 e_now = eye_now[v] * now, e_last = eye_last[v] * before;
    if (e_now.w <= 0.0 || e_last.w <= 0.0) {
        o_motion = vec4(0.0);
        return;
    }
    vec3 motion = e_now.xyz / e_now.w - e_last.xyz / e_last.w;
    motion.y *= params.z;
    const float depth = clamp(e_now.z / e_now.w, 0.0, 1.0);
    const float mark = found.w < -1.0 ? -1024.0 : found.w < 0.0 ? -1.0 : 1.0;
    o_motion = vec4(motion, depth * mark);
}
