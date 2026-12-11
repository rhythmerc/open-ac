#include "openac/formats/ac/ambient_shadows.h"

#include "base/file.h"
#include "openac/formats/ac/ac_text.h"
#include "openac/formats/ac/picture.h"

#include <cmath>
#include <exception>

namespace openac::ac {

namespace gs = gt3r::scene;
namespace gr = gt3r::render;

namespace {

// A quad flat at y 0 from -hx to hx and -hz to hz, its picture's left at -x and top at +z (as Content Manager places
// the pictures it bakes, which AC draws as its own).
void add_quad(gs::Model& m, float hx, float hz, int texture) {
    gs::Mesh mesh;
    mesh.name = m.textures[size_t(texture)].name;
    auto at = [&](float x, float z) {
        gs::Vertex v;
        v.pos[0] = x, v.pos[2] = z, v.normal[1] = 1;
        v.uv[0] = (x + hx) / (2 * hx), v.uv[1] = (hz - z) / (2 * hz);
        return v;
    };
    mesh.vertices = {at(-hx, -hz), at(-hx, hz), at(hx, -hz), at(hx, hz)};
    mesh.indices = {0, 1, 2, 2, 1, 3}; // counter-clockwise from above
    gs::Primitive p;
    p.index_count = 6;
    p.texture = texture;
    p.flags = gs::kAlphaBlend;
    p.material.valid = true; // unlit and black: only its alpha shows
    for (int k = 0; k < 3; ++k) p.material.ambient[k] = p.material.diffuse[k] = 0;
    mesh.primitives.push_back(p);
    for (int k = 0; k < 3; ++k) {
        m.bounds_min[k] = std::min(m.bounds_min[k], k == 1 ? 0.0f : -(k == 0 ? hx : hz));
        m.bounds_max[k] = std::max(m.bounds_max[k], k == 1 ? 0.0f : (k == 0 ? hx : hz));
    }
    m.meshes.push_back(std::move(mesh));
}

int add_picture(gs::Model& m, const std::string& path, const std::string& name, std::vector<std::string>& notes) {
    const auto file = gt3r::read_host_file(path);
    if (!file) return -1;
    try {
        const Picture p = decode_picture(*file);
        gs::Texture t;
        t.name = name, t.width = p.width, t.height = p.height, t.clamp_u = t.clamp_v = true;
        std::vector<u32> px(p.rgba.size());
        for (size_t i = 0; i < px.size(); ++i) px[i] = (p.rgba[i] & 0xffu) << 24; // black, its alpha the red
        t.rgba = std::move(px);
        m.textures.push_back(std::move(t));
        return int(m.textures.size()) - 1;
    } catch (const std::exception& e) {
        notes.push_back(name + ": " + e.what());
        return -1;
    }
}

} // namespace

AmbientShadows read_ambient_shadows(const std::string& folder, const std::map<std::string, std::string>* data,
                                    std::vector<std::string>& notes) {
    AmbientShadows s;
    for (int k = 0; k < 3; ++k) s.model.bounds_min[k] = 1e9f, s.model.bounds_max[k] = -1e9f;
    if (data)
        if (const auto ini = data->find("ambient_shadows.ini"); ini != data->end()) {
            const AcIni a = AcIni::parse(ini->second);
            s.width = a.number("SETTINGS", "WIDTH", 1), s.length = a.number("SETTINGS", "LENGTH", 1);
        }
    if (const int t = add_picture(s.model, folder + "/body_shadow.png", "body_shadow.png", notes); t >= 0)
        s.body = int(s.model.meshes.size()), add_quad(s.model, s.width, s.length, t);
    for (int c = 0; c < 4; ++c) {
        const std::string name = "tyre_" + std::to_string(c) + "_shadow.png";
        if (const int t = add_picture(s.model, folder + "/" + name, name, notes); t >= 0)
            s.tyres[size_t(c)] = int(s.model.meshes.size()), add_quad(s.model, 0.3f, 0.3f, t);
    }
    if (s.model.meshes.empty())
        for (int k = 0; k < 3; ++k) s.model.bounds_min[k] = s.model.bounds_max[k] = 0;
    return s;
}

GroundPlane ground_under(const std::array<gr::Vec3, 4>& middles, const std::array<float, 4>& below) {
    // Least squares of y = y0 + ax x + az z over the four contacts.
    double sx = 0, sz = 0, sy = 0, sxx = 0, szz = 0, sxz = 0, sxy = 0, szy = 0;
    for (size_t i = 0; i < 4; ++i) {
        const double x = middles[i].x, z = middles[i].z, y = double(middles[i].y) - below[i];
        sx += x, sz += z, sy += y, sxx += x * x, szz += z * z, sxz += x * z, sxy += x * y, szy += z * y;
    }
    const double mx = sx / 4, mz = sz / 4, my = sy / 4;
    const double cxx = sxx / 4 - mx * mx, czz = szz / 4 - mz * mz, cxz = sxz / 4 - mx * mz, cxy = sxy / 4 - mx * my,
                 czy = szy / 4 - mz * my;
    const double det = cxx * czz - cxz * cxz;
    GroundPlane g;
    if (std::fabs(det) > 1e-9) g.ax = float((cxy * czz - czy * cxz) / det), g.az = float((czy * cxx - cxy * cxz) / det);
    g.y0 = float(my - g.ax * mx - g.az * mz);
    return g;
}

gr::Mat4 GroundPlane::matrix(float lift) const {
    gr::Mat4 m;
    m.at(1, 0) = ax, m.at(1, 2) = az, m.at(1, 3) = y0 + lift;
    return m;
}

gr::Mat4 tyre_shadow_at(const GroundPlane& g, const gr::Vec3& middle, float steer) {
    return g.matrix(kShadowLift) * gr::translate({middle.x, 0, middle.z}) * gr::rotate_y(steer);
}

} // namespace openac::ac
