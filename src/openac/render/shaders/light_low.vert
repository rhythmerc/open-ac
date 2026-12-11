#version 450
// The lights at low resolution (render/forward.h, draw_lights_low): one triangle over the whole target, each view its
// layer. MULTIVIEW: both eyes in one draw, the eye from gl_ViewIndex.
#ifdef MULTIVIEW
#extension GL_EXT_multiview : require
#endif

layout(location = 0) flat out int v_layer;
layout(location = 1) out vec2 v_ndc;

void main() {
#ifdef MULTIVIEW
    v_layer = int(gl_ViewIndex);
#else
    v_layer = 0;
#endif
    const vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2) * 2.0 - 1.0; // (-1, -1), (3, -1), (-1, 3)
    gl_Position = vec4(p, 0.0, 1.0);
    v_ndc = p;
}
