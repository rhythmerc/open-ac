#version 450
// The forward renderer's vertex shader (render/forward.h). MULTIVIEW: one draw for both eyes of a headset, the eye
// from gl_ViewIndex; else the eye in view_proj[0] and eye_pos[0].
#ifdef MULTIVIEW
#extension GL_EXT_multiview : require
#endif

layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec3 a_normal;
layout(location = 2) in vec2 a_uv;
layout(location = 3) in vec4 a_color;

layout(set = 1, binding = 0) uniform VertexUniforms {
    mat4 view_proj[2]; // world -> clip, per eye
    mat4 model;        // object -> world (rigid: normals turn with it)
    vec4 eye_pos[2];   // each eye in the world (unused here: the fragment shader has the pass's)
    // The clouds' shadows (render/clouds.h CloudShadows): xyz the eyes' place as they were mapped, w one over the map's
    // side, metres (0: none); xy how far the way to the light goes aside a metre up, zw the eyes' place in the map; x the
    // map's mean.
    vec4 cloud_eyes, cloud_way, cloud_mean;
};
layout(set = 0, binding = 0) uniform sampler2D u_cloud_light;

// How much of the sun's (or the moon's) light the clouds let through to a place: a sixth of it at least (what they scatter
// on). A vertex's: their edges are hundreds of metres soft.
float cloud_light(vec3 p) {
    if (cloud_eyes.w <= 0.0) return 1.0;
    const vec3 to = p - cloud_eyes.xyz;
    const vec2 d = (to.xz - cloud_way.xy * to.y) * cloud_eyes.w;
    return 0.15 + 0.85 * mix(textureLod(u_cloud_light, d + cloud_way.zw, 0.0).r, cloud_mean.x, smoothstep(0.7, 0.95, 2.0 * length(d)));
}

layout(location = 0) out mediump vec3 v_normal;
layout(location = 1) out vec2 v_uv;
layout(location = 2) out mediump vec4 v_color;
layout(location = 4) out vec3 v_world;
layout(location = 5) out vec3 v_model; // xy: the position in the model's own frame (metres), across the ground: x and z; z: cloud_light
layout(location = 6) out mediump vec3 v_bent;  // where the vertex sees the sky (world; render/sky_visibility.h)
layout(location = 7) flat out int v_view; // the eye drawn (0 without multiview)

void main() {
#ifdef MULTIVIEW
    const int view = int(gl_ViewIndex);
#else
    const int view = 0;
#endif
    vec4 world = model * vec4(a_pos, 1.0);
    gl_Position = view_proj[view] * world;
    v_normal = mat3(model) * a_normal;
    v_uv = a_uv;
    v_color = a_color;
    v_world = world.xyz;
    v_model = vec3(a_pos.xz, cloud_light(world.xyz));
    v_bent = mat3(model) * (a_color.rgb * 2.0 - 1.0);
    v_view = view;
}
