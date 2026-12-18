#include "openac/base/folders.h"

#include "base/file.h"

namespace openac {

namespace {

std::string parent_of(const std::string& path) {
    const size_t slash = path.rfind('/');
    return slash == std::string::npos ? std::string() : path.substr(0, slash);
}
std::string name_of(const std::string& path) { return path.substr(path.rfind('/') + 1); }

} // namespace

void remove_tree(const std::string& path) {
    if (!gt3r::host_path_exists(path)) return;
    if (gt3r::host_remove(path) && !gt3r::host_path_exists(path)) return; // (a picked folder's provider removes it whole)
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(path)) {
        if (e.dir) remove_tree(path + "/" + e.name);
        else gt3r::host_remove(path + "/" + e.name);
    }
    gt3r::host_remove(path);
}

bool put_in_place(const std::string& part, const std::string& final_folder, std::string& error) {
    const std::string old = parent_of(final_folder) + "/." + name_of(final_folder) + ".old";
    const bool there = gt3r::host_path_exists(final_folder);
    if (there) {
        remove_tree(old);
        if (!gt3r::host_rename(final_folder, old)) {
            error = final_folder + " cannot be replaced";
            return false;
        }
    }
    if (!gt3r::host_rename(part, final_folder)) {
        error = "cannot be put in place";
        if (there) gt3r::host_rename(old, final_folder);
        return false;
    }
    if (there) remove_tree(old);
    return true;
}

} // namespace openac
