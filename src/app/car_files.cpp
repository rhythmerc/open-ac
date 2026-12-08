#include "car_files.h"

#include "base/file.h"

#include <algorithm>
#include <cctype>

namespace openac::app {

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

} // namespace

std::string base_name(std::string p) {
    while (p.size() > 1 && (p.back() == '/' || p.back() == '\\')) p.pop_back();
    const size_t cut = p.find_last_of("/\\");
    return cut == std::string::npos ? p : p.substr(cut + 1);
}

std::vector<ac::CarLod> car_levels(const std::string& folder, const std::map<std::string, std::string>* data) {
    std::vector<std::string> models; // (named in another case in some cars' data)
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(folder))
        if (!e.dir && e.name.size() > 4 && lower(e.name).compare(e.name.size() - 4, 4, ".kn5") == 0 && lower(e.name) != "collider.kn5")
            models.push_back(e.name);
    std::vector<ac::CarLod> out;
    if (data)
        if (const auto ini = data->find("lods.ini"); ini != data->end())
            for (ac::CarLod l : ac::read_car_lods(ini->second))
                for (const std::string& m : models)
                    if (lower(m) == lower(l.file)) {
                        l.file = folder + "/" + m;
                        out.push_back(l);
                        break;
                    }
    if (!out.empty()) return out;
    // Its folder's name, else the first that is not named as a lower level.
    const std::string own = lower(base_name(folder)) + ".kn5";
    const std::string* best = nullptr;
    for (const std::string& m : models)
        if (lower(m) == own) best = &m;
    for (const std::string& m : models)
        if (!best && lower(m).find("_lod") == std::string::npos) best = &m;
    if (best) out.push_back({folder + "/" + *best, 0, 1e9f});
    return out;
}

std::string car_model_file(const std::string& folder, const std::map<std::string, std::string>* data) {
    const std::vector<ac::CarLod> levels = car_levels(folder, data);
    return levels.empty() ? std::string() : levels.front().file;
}

std::map<std::string, Bytes> skin_pictures(const std::string& car, std::string skin, std::string& chosen) {
    std::map<std::string, Bytes> out;
    const std::string dir = car + "/skins";
    if (skin.empty()) {
        std::vector<std::string> names;
        for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(dir))
            if (e.dir) names.push_back(e.name);
        std::sort(names.begin(), names.end());
        if (!names.empty()) skin = names.front();
    }
    chosen = skin;
    if (skin.empty()) return out;
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(dir + "/" + skin)) {
        if (e.dir) continue;
        std::string low = e.name;
        for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (auto bytes = gt3r::read_host_file(dir + "/" + skin + "/" + e.name)) out[low] = std::move(*bytes);
    }
    return out;
}

} // namespace openac::app
