#include "openac/ui/strokes.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace openac::ui {

using Rml::Vector2f;

namespace {

int vertex(Rml::Mesh& m, Vector2f p, Colour c) {
    Rml::Vertex v;
    v.position = p, v.colour = c, v.tex_coord = {0, 0};
    m.vertices.push_back(v);
    return int(m.vertices.size()) - 1;
}

void quad(Rml::Mesh& m, int a, int b, int c, int d) { // a b along one edge, c d along the other, same order
    m.indices.insert(m.indices.end(), {a, b, d, a, d, c});
}

} // namespace

Vector2f unit(Vector2f v) {
    const float len = std::sqrt(v.x * v.x + v.y * v.y);
    return len > 1e-6f ? v / len : Vector2f(0, 0);
}

void stroke(Rml::Mesh& m, const std::vector<Vector2f>& pts, bool closed, float width, float feather, Colour c) {
    const size_t n = pts.size();
    if (n < 2) return;
    const Colour clear(0, 0, 0, 0);
    std::vector<std::array<int, 4>> rows; // outer left, left, right, outer right
    Vector2f last_dir(1, 0);
    for (size_t i = 0; i < n; ++i) {
        const bool has_prev = closed || i > 0, has_next = closed || i + 1 < n;
        Vector2f in = has_prev ? unit(pts[i] - pts[(i + n - 1) % n]) : Vector2f(0, 0);
        Vector2f out = has_next ? unit(pts[(i + 1) % n] - pts[i]) : Vector2f(0, 0);
        if (in.x == 0 && in.y == 0) in = out.x == 0 && out.y == 0 ? last_dir : out;
        if (out.x == 0 && out.y == 0) out = in;
        last_dir = out;
        const Vector2f n_in(-in.y, in.x), n_out(-out.y, out.x);
        Vector2f miter = unit(n_in + n_out);
        if (miter.x == 0 && miter.y == 0) miter = n_in;
        const float scale = 1 / std::max(miter.x * n_in.x + miter.y * n_in.y, 0.5f); // at most twice as long
        const float half = width / 2 * scale, outer = (width / 2 + feather) * scale;
        rows.push_back({vertex(m, pts[i] + miter * outer, clear), vertex(m, pts[i] + miter * half, c),
                        vertex(m, pts[i] - miter * half, c), vertex(m, pts[i] - miter * outer, clear)});
    }
    const size_t segments = closed ? n : n - 1;
    for (size_t i = 0; i < segments; ++i) {
        const auto &a = rows[i], &b = rows[(i + 1) % n];
        quad(m, a[0], b[0], a[1], b[1]);
        quad(m, a[1], b[1], a[2], b[2]);
        quad(m, a[2], b[2], a[3], b[3]);
    }
}

void disc(Rml::Mesh& m, Vector2f at, float radius, float feather, Colour c) {
    const int segments = 28;
    const int middle = vertex(m, at, c);
    const Colour clear(0, 0, 0, 0);
    int first_in = -1, first_out = -1, prev_in = -1, prev_out = -1;
    for (int k = 0; k <= segments; ++k) {
        int in, out;
        if (k == segments) {
            in = first_in, out = first_out;
        } else {
            const float a = 6.2831853f * float(k) / float(segments);
            const Vector2f d(std::cos(a), std::sin(a));
            in = vertex(m, at + d * radius, c), out = vertex(m, at + d * (radius + feather), clear);
            if (k == 0) first_in = in, first_out = out;
        }
        if (prev_in >= 0) {
            m.indices.insert(m.indices.end(), {middle, prev_in, in});
            quad(m, prev_in, in, prev_out, out);
        }
        prev_in = in, prev_out = out;
    }
}

void bar(Rml::Mesh& m, Vector2f at, Vector2f u, float along, float across, float feather, Colour c) {
    stroke(m, {at - u * (along / 2), at + u * (along / 2)}, false, across, feather, c);
    // (a stroke's ends are square but not feathered: the bar's ends are short)
}

} // namespace openac::ui
