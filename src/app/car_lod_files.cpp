#include "app/car_lod_files.h"

#include "app/car_files.h"
#include "openac/formats/ac/ac_text.h"
#include "openac/formats/ac/kn5_simplify.h"
#include "openac/formats/ac/kn5_write.h"
#include "openac/sim/car_spec.h"
#include "openac/stream/pack_jobs.h"
#include "openac/stream/track_cost.h"

#include "base/file.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace openac::app {

namespace {

// A made model beside the one it is made from, as Content Manager keeps the levels it makes: `<model>_openac_lod_<what>.kn5`
// (its "_lod" keeping it from being taken for the car's model), and a `.key` beside it naming the model's size and time and
// how it was made. It stands while the key matches.
struct Kept {
    std::string path, key; // key "": the model is not there
    std::string key_path() const { return path + ".key"; }
    bool fresh() const {
        if (key.empty()) return false;
        const auto said = gt3r::read_host_file(key_path());
        return said && std::string(said->begin(), said->end()) == key && gt3r::host_path_exists(path);
    }
    std::optional<ac::Kn5> read() const {
        if (!fresh()) return std::nullopt;
        if (const auto bytes = gt3r::read_host_file(path)) try {
                return ac::Kn5::parse(*bytes, false);
            } catch (const std::exception&) {
            }
        return std::nullopt;
    }
    bool write(const ac::Kn5& made) const {
        if (key.empty()) return false;
        gt3r::host_remove(key_path()); // (cut short: no key, made again)
        return gt3r::write_host_file(path, ac::write_kn5(made)) &&
               gt3r::write_host_file(key_path(), gt3r::ByteSpan(reinterpret_cast<const gt3r::u8*>(key.data()), key.size()));
    }
};

Kept kept_beside(const std::string& file, const std::string& what, const char* how) {
    const std::string name = base_name(file), folder = file.substr(0, file.size() - name.size());
    Kept k;
    k.path = folder + name.substr(0, name.size() > 4 ? name.size() - 4 : name.size()) + "_openac_lod_" + what + ".kn5";
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(folder.substr(0, folder.size() - 1)))
        if (e.name == name) {
            char text[256];
            std::snprintf(text, sizeof text, "%s %llu %lld %s", name.c_str(), (unsigned long long)e.size, (long long)e.mtime, how);
            k.key = text;
        }
    return k;
}

Kept level_kept(const std::string& file, float distance, float angle) {
    char what[32], how[64];
    std::snprintf(what, sizeof what, "%.0fm", double(distance));
    std::snprintf(how, sizeof how, "%.6f %.2f v%d", double(angle), double(distance), ac::kDistanceSimplifyVersion);
    return kept_beside(file, what, how);
}

Kept light_kept(const std::string& file) {
    char how[64];
    std::snprintf(how, sizeof how, "%zu %.6f v%d", kMostTriangles, double(kMostMoved), ac::kEyeSimplifyVersion);
    return kept_beside(file, "main", how);
}

// A made model's nodes and materials, without its pictures (the model's own are used).
ac::Kn5 without_pictures(const ac::Kn5& main) {
    ac::Kn5 made;
    made.version = main.version, made.materials = main.materials, made.nodes = main.nodes;
    return made;
}

// The distances (metres) of the lower levels a drive of `options` draws of a single model.
std::vector<float> made_distances(const OtherCarsOptions& options) {
    std::vector<float> out;
    if (options.made_levels <= 0) return out;
    const int first = std::clamp(options.nearest_level, 0, 3); // (level 0 is the model itself)
    for (int i = std::max(first, 1); i <= 3; ++i) out.push_back(kMadeFrom[i - 1] * std::max(options.detail, 0.05f));
    return out;
}

struct Models {
    std::string file; // the nearest level's
    bool single = false;
    std::optional<std::map<std::string, std::string>> data;
};
Models models_of(const std::string& car) {
    Models m;
    m.data = sim::car_data_files(car);
    const std::vector<ac::CarLod> levels = car_levels(car, m.data ? &*m.data : nullptr);
    if (!levels.empty()) m.file = levels.front().file, m.single = levels.size() == 1;
    return m;
}

} // namespace

ac::Kn5 made_level(const std::string& file, const ac::Kn5& main, float distance, float angle, int& kept) {
    const Kept k = level_kept(file, distance, angle);
    if (auto m = k.read()) {
        ++kept;
        return std::move(*m);
    }
    ac::Kn5 made = without_pictures(main);
    ac::simplify_for_distance(made, distance, angle);
    k.write(made);
    return made;
}

std::optional<ac::Kn5> light_model(const std::string& file) { return light_kept(file).read(); }

LodsWanted lods_wanted(const std::string& car, const OtherCarsOptions& options) {
    LodsWanted w;
    const Models m = models_of(car);
    if (m.file.empty()) return w;
    const stream::ModelCost cost = stream::model_cost(m.file);
    if (!cost.readable) return w;
    w.main = cost.triangles > kMostTriangles && !light_kept(m.file).fresh();
    if (m.single)
        for (const float d : made_distances(options)) w.levels = w.levels || !level_kept(m.file, d, options.made_levels).fresh();
    return w;
}

LodsBuilt build_lods(const std::string& car, const OtherCarsOptions& options, const std::function<void(float)>& progress, const std::atomic<bool>& stop) {
    LodsBuilt out;
    const LodsWanted wanted = lods_wanted(car, options);
    if (!wanted.any()) return out;
    const auto going = [&] {
        if (stop) throw stream::PackStopped();
    };
    const Models m = models_of(car);
    const auto bytes = gt3r::read_host_file(m.file);
    if (!bytes) throw std::runtime_error(base_name(m.file) + " cannot be read");
    going();
    const ac::Kn5 main = ac::Kn5::parse(*bytes, false);
    const std::vector<float> distances = wanted.levels && m.single ? made_distances(options) : std::vector<float>{};
    const float main_share = !wanted.main ? 0.0f : distances.empty() ? 1.0f : 0.7f;
    if (wanted.main) {
        going();
        ac::EyeSimplify o;
        if (m.data)
            if (const auto ini = m.data->find("car.ini"); ini != m.data->end())
                if (const auto e = ac::AcIni::parse(ini->second).vec3("GRAPHICS", "DRIVEREYES")) o.eye = {float((*e)[0]), float((*e)[1]), float((*e)[2])};
        o.budget = kMostTriangles, o.most_angle = kMostMoved;
        // Its faces turned from the driver kept: it is seen from outside too, and casts its shadow.
        o.all_faces.assign(main.nodes.size(), true);
        o.stop = &stop;
        o.progress = [&](float share) { progress(share * main_share); };
        ac::Kn5 light = without_pictures(main);
        const ac::EyeSimplified done = ac::simplify_for_eye(light, std::vector<bool>(main.nodes.size(), true), o);
        going();
        if (!light_kept(m.file).write(light)) throw std::runtime_error("the car's folder cannot be written to");
        out.before = done.before, out.after = done.after;
    }
    for (size_t i = 0; i < distances.size(); ++i) {
        going();
        progress(main_share + (1 - main_share) * float(i) / float(distances.size()));
        const Kept k = level_kept(m.file, distances[i], options.made_levels);
        if (k.fresh()) continue;
        ac::Kn5 made = without_pictures(main);
        ac::simplify_for_distance(made, distances[i], options.made_levels);
        if (!k.write(made)) throw std::runtime_error("the car's folder cannot be written to");
        ++out.levels;
    }
    progress(1);
    return out;
}

} // namespace openac::app
