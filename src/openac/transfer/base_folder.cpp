#include "openac/transfer/base_folder.h"

#include "openac/base/folders.h"
#include "openac/base/game_folder.h"
#include "openac/transfer/headset_files.h"

#include "base/file.h"

#include <set>

namespace openac::transfer {

std::string base_folder_of(const std::string& content) {
    if (content.empty()) return {};
    std::string beside = content + "/base";
    if (has_base_files(beside)) return beside;
    const std::string in = "/content";
    if (content.size() <= in.size() || content.compare(content.size() - in.size(), in.size(), in) != 0) return {};
    beside = content.substr(0, content.size() - in.size()) + "/base";
    return has_base_files(beside) ? beside : "";
}

bool copy_base_files(const std::string& from, const std::string& game, std::string& error) {
    const Item item = base_files_item(from);
    if (item.files.empty()) {
        error = from + " lacks some of the base files";
        return false;
    }
    const size_t slash = game.rfind('/') + 1; // (Steam's download of them has a folder of its own, ".<name>.part")
    const std::string part = game.substr(0, slash) + "." + game.substr(slash) + ".copy.part";
    remove_tree(part);
    std::set<std::string> made;
    for (const File& f : item.files) {
        const std::string to = part + "/" + f.path, folder = to.substr(0, to.rfind('/'));
        if ((made.insert(folder).second && !gt3r::host_make_dir(folder)) || !gt3r::host_copy_file(f.from, to)) {
            error = f.path + " cannot be copied";
            remove_tree(part);
            return false;
        }
    }
    // (a folder without files in it makes no folder there: what is put in place is whole, or nothing is)
    if (!has_base_files(part)) {
        error = from + " lacks some of the base files";
        remove_tree(part);
        return false;
    }
    if (put_in_place(part, game, error)) return true;
    remove_tree(part);
    return false;
}

} // namespace openac::transfer
