#version 450
// Space warp's motion with steady edges (render/forward.h, end_motion_edges): one triangle over the whole target, each
// view its layer of the motion drawn at twice the size. MULTIVIEW: both eyes in one draw, the eye from gl_ViewIndex.
#ifdef MULTIVIEW
#extension GL_EXT_multiview : require
#endif

layout(location = 0) flat out int v_layer;

void main() {
#ifdef MULTIVIEW
    v_layer = int(gl_ViewIndex);
#else
    v_layer = 0;
#endif
    const vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2) * 2.0 - 1.0; // (-1, -1), (3, -1), (-1, 3)
    gl_Position = vec4(p, 0.0, 1.0);
}
