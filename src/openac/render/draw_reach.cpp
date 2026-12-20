#include "openac/render/draw_reach.h"

#include <algorithm>
#include <cmath>

namespace openac::render {

namespace gr = gt3r::render;

int measure_reach(const std::vector<ReachPart>& track) {
    struct Box {
        MeshSurface* surface;
        gr::Vec3 lo, hi;
    };
    std::vector<Box> near, stand_ins;
    for (const ReachPart& part : track) {
        if (!part.model || !part.surfaces) continue;
        for (size_t i = 0; i < part.model->meshes.size() && i < part.surfaces->size(); ++i) {
            const gt3r::scene::Mesh& mesh = part.model->meshes[i];
            MeshSurface& s = (*part.surfaces)[i];
            s.reach = 0, s.measured = false;
            if (s.lod_out <= 0 || mesh.vertices.empty()) continue;
            float lo[3], hi[3];
            for (int k = 0; k < 3; ++k) lo[k] = hi[k] = mesh.vertices[0].pos[k];
            for (const gt3r::scene::Vertex& v : mesh.vertices)
                for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], v.pos[k]), hi[k] = std::max(hi[k], v.pos[k]);
            for (int k = 0; k < 3; ++k) s.reach_half[k] = (hi[k] - lo[k]) * 0.5f;
            s.measured = true, s.reach = kReachShare * (s.lod_file > 0 ? s.lod_file : s.lod_out);
            // Its box in the world: the turned box's.
            const gr::Mat4 m = gr::Mat4::from(mesh.transform);
            const gr::Vec3 c = m.transform_point({(lo[0] + hi[0]) * 0.5f, (lo[1] + hi[1]) * 0.5f, (lo[2] + hi[2]) * 0.5f}) +
                               gr::Vec3{part.position[0], part.position[1], part.position[2]};
            float h[3];
            for (int r = 0; r < 3; ++r)
                h[r] = std::fabs(m.at(r, 0)) * s.reach_half[0] + std::fabs(m.at(r, 1)) * s.reach_half[1] + std::fabs(m.at(r, 2)) * s.reach_half[2];
            const gr::Vec3 half{h[0], h[1], h[2]};
            (s.lod_in > 0 ? stand_ins : near).push_back({&s, c - half, c + half});
            if (s.lod_in > 0) near.push_back(stand_ins.back()); // (a plainer one yet may stand in for it)
        }
    }
    // Whether `b`'s middle is in `a`, opened by a tenth and 2 m a side.
    const auto holds = [](const Box& a, const Box& b) {
        const gr::Vec3 m = (b.lo + b.hi) * 0.5f, open = (a.hi - a.lo) * 0.1f + gr::Vec3{2, 2, 2}, lo = a.lo - open, hi = a.hi + open;
        return m.x >= lo.x && m.x <= hi.x && m.y >= lo.y && m.y <= hi.y && m.z >= lo.z && m.z <= hi.z;
    };
    for (const Box& far : stand_ins)
        for (const Box& b : near) {
            const float ends = b.surface->lod_file > 0 ? b.surface->lod_file : b.surface->lod_out, from = far.surface->lod_in;
            if (b.surface != far.surface && ends >= 0.8f * from && ends <= 1.6f * from && (holds(far, b) || holds(b, far))) b.surface->reach = 0;
        }
    int count = 0;
    for (const Box& b : near) count += b.surface->reach > 0;
    return count;
}

float box_distance(const gr::Mat4& world, const gr::Vec3& centre, const float (&half)[3], const gr::Vec3& eye) {
    const gr::Vec3 to = eye - world.transform_point(centre);
    float sum = 0;
    for (int k = 0; k < 3; ++k) {
        // Along the box's own side (a track's meshes are turned, moved and scaled, not sheared).
        const gr::Vec3 side{world.at(0, k), world.at(1, k), world.at(2, k)};
        const float length = gr::length(side);
        if (length <= 0) continue;
        const float past = std::max(std::fabs(gr::dot(to, side)) / length - half[k] * length, 0.0f);
        sum += past * past;
    }
    return std::sqrt(sum);
}

bool in_reach(const ReachRule& rule, const gr::Mat4& world, const gr::Vec3& centre, const MeshSurface* s, const gr::Vec3& eye, float slack) {
    if (!s || s->lod_out <= 0) return true;
    const bool ours = rule.nearest && s->measured;
    const float scale = ours ? 1.0f : rule.scale;
    // (From its file's sphere's middle, or that of the mesh a piece was cut from, else its box's: MeshSurface::lod_from.)
    const gr::Vec3 from = s->lod_from ? gr::Vec3{s->lod_middle[0], s->lod_middle[1], s->lod_middle[2]} : centre;
    const float middle = gr::length(world.transform_point(from) - eye);
    if (scale * (middle + slack) < s->lod_in) return false;
    if (ours && s->reach > 0) return box_distance(world, centre, s->reach_half, eye) - slack < s->reach;
    return scale * (middle - slack) < s->lod_out;
}

} // namespace openac::render
