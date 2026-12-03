#pragma once
// The simulation's math, in doubles: vectors, 3x3 matrices, unit quaternions. The world and the car share
// Assetto Corsa's frame: +Y up; a car faces +Z with its left at +X.

#include <cmath>

namespace openac::sim {

struct V3 {
    double x = 0, y = 0, z = 0;
    V3 operator+(const V3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    V3 operator-(const V3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    V3 operator*(double s) const { return {x * s, y * s, z * s}; }
    V3 operator/(double s) const { return {x / s, y / s, z / s}; }
    V3 operator-() const { return {-x, -y, -z}; }
    V3& operator+=(const V3& o) { return *this = *this + o; }
    V3& operator-=(const V3& o) { return *this = *this - o; }
};
inline double dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(const V3& a, const V3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double length(const V3& v) { return std::sqrt(dot(v, v)); }
inline V3 normalize(const V3& v) {
    const double l = length(v);
    return l > 0 ? v / l : v;
}

// Rows.
struct M3 {
    V3 r[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    V3 operator*(const V3& v) const { return {dot(r[0], v), dot(r[1], v), dot(r[2], v)}; }
    M3 operator*(const M3& o) const {
        M3 out;
        const M3 t = o.transposed();
        for (int i = 0; i < 3; ++i) out.r[i] = {dot(r[i], t.r[0]), dot(r[i], t.r[1]), dot(r[i], t.r[2])};
        return out;
    }
    M3 transposed() const {
        return {{{r[0].x, r[1].x, r[2].x}, {r[0].y, r[1].y, r[2].y}, {r[0].z, r[1].z, r[2].z}}};
    }
    V3 column(int c) const { return c == 0 ? V3{r[0].x, r[1].x, r[2].x} : c == 1 ? V3{r[0].y, r[1].y, r[2].y} : V3{r[0].z, r[1].z, r[2].z}; }
};
inline M3 diagonal(const V3& d) { return {{{d.x, 0, 0}, {0, d.y, 0}, {0, 0, d.z}}}; }

struct Quat {
    double w = 1, x = 0, y = 0, z = 0;
    Quat operator*(const Quat& o) const {
        return {w * o.w - x * o.x - y * o.y - z * o.z, w * o.x + x * o.w + y * o.z - z * o.y,
                w * o.y - x * o.z + y * o.w + z * o.x, w * o.z + x * o.y - y * o.x + z * o.w};
    }
    Quat normalized() const {
        const double l = std::sqrt(w * w + x * x + y * y + z * z);
        return l > 0 ? Quat{w / l, x / l, y / l, z / l} : Quat{};
    }
    // The rotation as a matrix (body to world: its columns are the body's axes in the world).
    M3 matrix() const {
        return {{{1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)},
                 {2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)},
                 {2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)}}};
    }
    static Quat axis_angle(const V3& axis, double radians) {
        const V3 a = normalize(axis);
        const double s = std::sin(radians * 0.5);
        return {std::cos(radians * 0.5), a.x * s, a.y * s, a.z * s};
    }
    // Turned by the angular velocity `w` (world, rad/s) over `dt`.
    Quat integrated(const V3& wv, double dt) const {
        const Quat d{0, wv.x, wv.y, wv.z};
        const Quat q = d * *this;
        return Quat{w + 0.5 * dt * q.w, x + 0.5 * dt * q.x, y + 0.5 * dt * q.y, z + 0.5 * dt * q.z}.normalized();
    }
};

} // namespace openac::sim
