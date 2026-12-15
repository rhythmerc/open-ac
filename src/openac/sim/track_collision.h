#pragma once
// What a car touches on a track: the models' physical meshes (docs/formats/assetto_corsa.md "Track surfaces"), their
// triangles in the world, kept in a grid over X and Z for ray casts. A mesh is physical when its name is digits and
// then a surface's key (the longest key that fits) or WALL, or digits and then a name holding one further on.

#include "openac/sim/math.h"

#include <optional>
#include <string>
#include <vector>

namespace openac::ac {
struct Kn5;
}

namespace openac::sim {

struct Surface {
    std::string key;
    float friction = 1;     // multiplies the tires' grip
    float damping = 0;      // slows a car rolling on it
    bool valid_track = true, pitlane = false;
    bool wall = false;
    std::string sound; // its WAV without the extension ("grass"): the common bank's event:/surfaces/<sound>; none empty
    // Its vibration (VIBRATION_GAIN, VIBRATION_LENGTH; docs/formats/assetto_corsa.md): a size, and taken as the
    // spacing in meters of what the tires run over (0: none).
    float vibration_gain = 0, vibration_length = 0;
};

// The [SURFACE_n] sections of a surfaces.ini; a key already in `into` is replaced.
void read_surfaces(const std::string& ini_text, std::vector<Surface>& into);

struct RayHit {
    double distance = 0;
    V3 point, normal; // the normal faces the ray's origin
    int surface = -1;
    int mesh = -1; // which of the track's physical meshes it is on (-1: none known)
};

// What the car's wheels and body cast their rays against.
class Ground {
public:
    virtual ~Ground() = default;
    // The nearest hit along `dir` (unit) within `max`.
    virtual std::optional<RayHit> cast(const V3& origin, const V3& dir, double max) const = 0;
    // Whether nothing at all is in a box, so that no ray in it would hit (false: perhaps).
    virtual bool nothing_in(const V3& /*lo*/, const V3& /*hi*/) const { return false; }
    virtual const Surface& surface(int index) const = 0;
};

// A level plane at height y with one surface: for tests.
class FlatGround : public Ground {
public:
    explicit FlatGround(double y = 0, Surface s = {"ROAD"}) : y_(y), s_(std::move(s)) {}
    std::optional<RayHit> cast(const V3& origin, const V3& dir, double max) const override;
    const Surface& surface(int) const override { return s_; }

private:
    double y_;
    Surface s_;
};

// The surfaces a track's collision numbers its triangles by: `surfaces`, then WALL (a physical mesh whose name names
// WALL, or nothing else that fits). Any ground over such triangles takes its table from here, so the numbers agree.
std::vector<Surface> with_wall(std::vector<Surface> surfaces);
// `table`'s surface `index`; a number past it (or below 0), its last: WALL.
inline const Surface& surface_in(const std::vector<Surface>& table, int index) {
    return index >= 0 && size_t(index) < table.size() ? table[size_t(index)] : table.back();
}

class TrackCollision : public Ground {
public:
    explicit TrackCollision(std::vector<Surface> surfaces);
    // A model's physical meshes, the model placed at `offset`. `notes` gets the names that look physical but match
    // no surface. `numbers`, when given, holds each node's mesh number (RayHit::mesh) in place of counting them: the
    // pieces of one mesh cut apart keep one number (openac/stream/track_pack.h).
    void add_model(const ac::Kn5& model, const V3& offset, std::vector<std::string>& notes,
                   const std::vector<unsigned>* numbers = nullptr);
    void add_triangle(const V3& a, const V3& b, const V3& c, int surface, int mesh = -1);
    // Another's triangles (built from the same surfaces).
    void merge(const TrackCollision& other);
    // After the last triangle: its grid in squares of `cell`, or of the triangles' middle size across where larger (to
    // 64 m).
    void build(double cell = 4.0);

    // Casts take the cells under the ray's span over X and Z: meant for short rays or steep ones.
    std::optional<RayHit> cast(const V3& origin, const V3& dir, double max) const override;
    bool nothing_in(const V3& lo, const V3& hi) const override;
    const Surface& surface(int index) const override { return surface_in(surfaces_, index); }
    size_t triangles() const { return tris_.size(); }
    int surface_of_name(const std::string& mesh_name) const; // -1: not physical

private:
    struct Tri {
        V3 a, e1, e2;
        int surface, mesh;
    };
    int meshes_ = 0; // how many add_model and merge have given numbers
    std::vector<Surface> surfaces_;
    std::vector<Tri> tris_;
    // The grid: each cell's triangles side by side in `near_`, with the box each is in (a little larger), so that a cast looks at
    // few triangles themselves. The cells are in an open table (a power of two long), found from their key on.
    struct Near {
        float lo[3], hi[3];
        unsigned tri;
        bool meets(const float* from, const float* to) const { // (no branch between the six: cheaper than guessing which fails)
            return int(lo[0] <= to[0]) & int(hi[0] >= from[0]) & int(lo[1] <= to[1]) & int(hi[1] >= from[1]) & int(lo[2] <= to[2]) & int(hi[2] >= from[2]);
        }
    };
    struct Cell {
        long long key = 0;
        unsigned first = 0, count = 0; // no triangles: an empty place in the table
    };
    double cell_ = 4.0;
    std::vector<Near> near_;
    std::vector<Cell> cells_;
    static long long key(long long cx, long long cz) { return (cx << 32) ^ (cz & 0xffffffffLL); }
    static size_t place(long long key) { return size_t((static_cast<unsigned long long>(key) * 0x9E3779B97F4A7C15ull) >> 20); }
    const Cell* cell(long long key) const;
};

} // namespace openac::sim
