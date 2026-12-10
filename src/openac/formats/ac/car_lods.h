#pragma once
// A car's detail levels (`data/lods.ini`) as models to draw another car with: the cars on the grid beside the player's,
// seen from outside. docs/formats/assetto_corsa.md "Cars", docs/RACE.md.

#include "openac/formats/ac/kn5.h"
#include "openac/render/surface.h"
#include "scene/model.h"

#include <array>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace openac::ac {

// A level's model file and the distances it is drawn at, metres.
struct CarLod {
    std::string file;
    float in = 0, out = 0;
};
// The [LOD_n] sections, nearest first; those naming no file or no distance are left out.
std::vector<CarLod> read_car_lods(std::string_view lods_ini);

// One level of a car seen from outside, at rest, in the car's frame.
struct OutsideModel {
    gt3r::scene::Model model; // its textures named, their texels not read (`dress`)
    std::vector<render::MeshSurface> surfaces;
    // With `turning`, its wheels (what is under WHEEL_LF, RF, LR, RR) apart from it, all four in one model: each one's meshes
    // (nonzero, by mesh) and the middle it turns about. Empty when it has none of its own.
    gt3r::scene::Model wheels;
    std::vector<render::MeshSurface> wheel_surfaces;
    std::array<std::vector<char>, 4> wheel_meshes;
    std::array<std::array<float, 3>, 4> wheel_middles{};
    // With `lamps`: per mesh of `model`, the lamps (their places in `lamps`) that light it; empty, none.
    std::vector<std::vector<int>> lamps_of;
};
// `level`'s model without what only the driver sees (COCKPIT_HR and STEER_HR, where their plain stand-ins COCKPIT_LR and
// STEER_LR are there to show instead) and the broken glass, its meshes of one material joined into one. The lower levels
// hold no pictures: `main` is the first level's, whose pictures they name. `extra`: pictures `main` need not have (a
// skin's, by lower-case name). `lamps`: the nodes of the car's lamps (CarLamp::node), whose meshes are joined only with
// others the same lamps light.
OutsideModel outside_model(const Kn5& level, const Kn5& main, const std::map<std::string, Bytes>* extra, std::vector<std::string>& notes,
                           bool turning = false, const std::vector<std::string>* lamps = nullptr);

// The meshes of one material and the same shadow and draw distances joined into one, a draw each. `groups` (a number a node of
// `from`): only those of one group.
void join_meshes(const Kn5& from, gt3r::scene::Model& model, std::vector<render::MeshSurface>& surfaces, const std::vector<int>* groups = nullptr);

// A car's pictures, each read once for all its levels and skins: the skin's own, else the car's.
class CarPictures {
public:
    CarPictures(const Kn5& main, u32 max_picture) : main_(main), max_(max_picture) {}
    // The skin (its folder's pictures, by lower-case name) the next models are dressed in; kept by the caller.
    void wear(const std::map<std::string, Bytes>& skin) { skin_ = &skin, worn_.clear(); }
    // The model's textures given their texels.
    void dress(gt3r::scene::Model& model, std::vector<std::string>& notes);
    size_t bytes() const { return bytes_; } // read so far, with their mip levels

private:
    const Kn5& main_;
    const std::map<std::string, Bytes>* skin_ = nullptr;
    u32 max_;
    size_t bytes_ = 0;
    std::map<std::string, gt3r::scene::Texture> own_, worn_; // read: the car's, the skin's
};

} // namespace openac::ac
