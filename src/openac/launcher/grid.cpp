#include "openac/launcher/grid.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace openac::launcher {

int grid_places(int starts, int boxes) {
    if (starts < 0) return std::max(boxes, 1);
    return std::max(boxes > 0 ? std::min(starts, boxes) : starts, 1);
}

std::vector<std::string> race_class(const Library& library, const std::string& car) {
    const Car* own = library.car(car);
    if (!own) return {};
    std::vector<std::string> out;
    if (!own->group.empty()) {
        for (const Car& c : library.cars)
            if (c.group == own->group) out.push_back(c.id);
        if (out.size() > 1) return out;
        out.clear();
    }
    const auto power = [](const Car& c) { return c.bhp > 0 && c.weight > 0 ? std::log(double(c.bhp) / c.weight) : 0.0; };
    std::vector<const Car*> near;
    for (const Car& c : library.cars)
        if (c.id == car || (power(*own) != 0 && power(c) != 0 && c.kind == own->kind && std::abs(power(c) - power(*own)) < std::log(1.5)))
            near.push_back(&c);
    std::stable_sort(near.begin(), near.end(), [&](const Car* a, const Car* b) {
        if ((a == own) != (b == own)) return a == own;
        return std::abs(power(*a) - power(*own)) < std::abs(power(*b) - power(*own));
    });
    if (near.size() > 8) near.resize(8);
    for (const Car& c : library.cars)
        if (std::find(near.begin(), near.end(), &c) != near.end()) out.push_back(c.id);
    return out;
}

std::vector<GridCar> race_grid(const Session& s, const Library& library,
                               const std::function<std::vector<std::string>(const std::string&)>& skins) {
    const int opponents = std::max(s.opponents, 0), place = std::clamp(s.place, 1, opponents + 1);
    const std::vector<std::string> same = s.fill == "class" ? race_class(library, s.car) : std::vector<std::string>();
    const size_t own = size_t(std::find(same.begin(), same.end(), s.car) - same.begin());
    // Each car's skins, and how many of them are taken: the player's first.
    struct Wardrobe {
        std::vector<std::string> skins;
        size_t next = 0;
    };
    std::map<std::string, Wardrobe> wardrobes;
    const auto dress = [&](const std::string& car) {
        const auto [it, fresh] = wardrobes.try_emplace(car);
        Wardrobe& w = it->second;
        if (fresh) {
            w.skins = skins(car);
            if (car == s.car)
                if (const auto at = std::find(w.skins.begin(), w.skins.end(), s.skin); at != w.skins.end()) {
                    std::rotate(w.skins.begin(), at, w.skins.end());
                    w.next = 1;
                }
        }
        return w.skins.empty() ? std::string() : w.skins[w.next++ % w.skins.size()];
    };
    std::vector<GridCar> grid;
    for (int i = 0; i < opponents; ++i) {
        std::string car = s.car;
        if (!same.empty()) car = same[(own + 1 + size_t(i)) % same.size()];
        else if (s.fill == "chosen" && size_t(i) < s.chosen.size() && library.car(s.chosen[size_t(i)])) car = s.chosen[size_t(i)];
        grid.push_back({car, dress(car), false});
    }
    grid.insert(grid.begin() + (place - 1), {s.car, s.skin, true});
    return grid;
}

void fit_grid(Session& s, int places) {
    const int most = std::max(places - 1, 0);
    const bool last = s.place > s.opponents; // (the back of the grid stays the back)
    s.opponents = std::clamp(s.opponents, std::min(1, most), most);
    s.place = last ? s.opponents + 1 : std::clamp(s.place, 1, s.opponents + 1);
}

std::string start_place(const Session& s, const std::vector<GridCar>& grid) {
    for (size_t i = 0; i < grid.size(); ++i)
        if (grid[i].player) return "AC_START_" + std::to_string(i);
    return start_place(s.start);
}

} // namespace openac::launcher
