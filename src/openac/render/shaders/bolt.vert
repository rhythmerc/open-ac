#version 450
// A lightning bolt (render/forward.h BoltLook, light/bolt.h): each segment of its channel a ribbon, six vertices an
// instance, no vertex buffer; and one more instance, a soft glow where the channel leaves the clouds. Its points are
// ways from the eyes (unit), drawn at infinity (w 0): the same in both eyes and steady as the head moves (a bolt is
// kilometres off), at the far depth so that only the sky shows it. The ribbon is built on the sphere of ways: as wide
// as its glow (radians) about the segment, so that the fragment knows how far it is from the channel as an angle.
// MULTIVIEW: both eyes in one draw, the eye from gl_ViewIndex.
#ifdef MULTIVIEW
#extension GL_EXT_multiview : require
#endif

layout(set = 1, binding = 0) uniform BoltVertexUniforms {
    mat4 view_proj[2];  // world -> clip, per eye
    vec4 look;          // x: the main channel's light; y: the branches'; z: the glow's half width, radians; w: segments
    vec4 top;           // xyz: the way to where it leaves the clouds; w: that glow's radius, radians
    vec4 parts;         // x: the main channel's segments (the first; the branches' after); y: the clouds' glow's light
    vec4 seg[2 * 184];  // each segment's two ends: xyz a way, w its light there (0..1); the main channel's first
};

layout(location = 0) out vec3 v_at;          // x: across, y: along from its middle (radians); z: its light
layout(location = 1) flat out vec2 v_shape;  // x: half its length (radians; the clouds' glow: its radius); y: 1 for that

void main() {
#ifdef MULTIVIEW
    const int view = int(gl_ViewIndex);
#else
    const int view = 0;
#endif
    const int i = gl_InstanceIndex, segments = int(look.w);
    const int corner = gl_VertexIndex; // 0..5: two triangles
    const float sx = (corner == 1 || corner == 2 || corner == 4) ? 1.0 : -1.0;
    const float sy = (corner == 2 || corner == 4 || corner == 5) ? 1.0 : -1.0;
    vec3 a, b;
    float la, lb, w, glow;
    if (i >= segments) { // the clouds' glow about the channel's top
        a = b = normalize(top.xyz), la = lb = parts.y, w = top.w, glow = 1.0;
    } else {
        a = normalize(seg[2 * i].xyz), b = normalize(seg[2 * i + 1].xyz);
        const float lit = i < int(parts.x) ? look.x : look.y;
        la = seg[2 * i].w * lit, lb = seg[2 * i + 1].w * lit, w = look.z, glow = 0.0;
    }
    const vec3 mid = normalize(a + b);
    vec3 along = b - a;
    const float len = length(along);
    along = len > 1e-7 ? along / len : normalize(cross(mid, abs(mid.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
    const vec3 across = normalize(cross(mid, along));
    const float half_len = 0.5 * len, y = sy * (half_len + w), x = sx * w;
    const vec3 p = mid + along * y + across * x;
    const vec4 c = view_proj[view] * vec4(p, 0.0);
    gl_Position = vec4(c.xy, 0.0, c.w); // (the far depth: reversed)
    const float light = i >= segments ? la : mix(la, lb, clamp(0.5 + y / max(len, 1e-7), 0.0, 1.0));
    v_at = vec3(x, y, light);
    v_shape = vec2(glow > 0.5 ? w : half_len, glow);
}
