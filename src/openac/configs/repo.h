#pragma once
// Custom Shaders Patch's configs project (github.com/ac-custom-shaders-patch/acc-extension-config; docs/CSP_CONFIGS.md):
// its files as git lists them, which of them open-ac keeps, and what a held copy lacks. Fetched at run time into the
// player's own folder, never shipped: the configs are their authors' (credited in the launcher's Settings).
//
// The set: every file under config/ but the models (.kn5), about 1,000 files and 4 MB: every track's and car's config,
// and the shared ones they include. A track's extras: the models its config names (light poles, signs), up to 220 MB,
// fetched when the track is chosen.

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openac/base/types.h"

namespace openac::configs {

// A file of the project as git has it: its path, its blob's id (SHA-1, hex) and its size.
struct Entry {
    std::string path, sha;
    u64 size = 0;
};

// The project's files at one commit (config/ and textures/ only).
struct Tree {
    std::string commit;
    std::vector<Entry> files; // by path
    const Entry* find(std::string_view path) const; // without case
};

// The commit of GitHub's answer to /repos/<repo>/branches/<branch>; "" when it has none.
std::string branch_commit(std::string_view json);
// GitHub's answer to /repos/<repo>/git/trees/<commit>?recursive=1, its files under config/ and textures/.
std::optional<Tree> parse_tree(std::string_view json, const std::string& commit);

// What a folder holds: the commit its set came from, and each file it has with its blob's id.
struct Held {
    std::string commit;
    std::map<std::string, std::string> files; // path -> sha
    std::map<std::string, u64> lfs;           // a file kept in Git LFS -> its size (git lists its pointer's)
};

// Kept as JSON (held.json, tree.json in the folder).
std::string write_held(const Held& held);
Held read_held(std::string_view json);
std::string write_tree(const Tree& tree);
std::optional<Tree> read_tree(std::string_view json);

// In the set (fetched whole): under config/ and not a model.
bool in_set(std::string_view path);

// Git's id of a blob holding `data`: SHA-1 of "blob <size>\0" and the data, hex.
std::string blob_sha(ByteSpan data);
// A Git LFS pointer's size ("size <n>" in a file starting "version https://git-lfs..."); none when it is not one.
std::optional<u64> lfs_size(ByteSpan data);

// The files to fetch to bring `held` to `tree`: the set's, and the extras it holds, missing or changed; and the files it
// holds that `tree` no longer has (to remove).
struct Plan {
    std::vector<Entry> fetch;
    std::vector<std::string> remove;
    u64 bytes = 0;
    std::vector<std::string> tracks, cars; // whose configs change (their ids), for the update's line
};
Plan plan_update(const Tree& tree, const Held& held);

// A track's config in the tree: config/tracks/<id>.ini (without case); none when it has none.
const Entry* track_config(const Tree& tree, std::string_view id);
// The extras a track's config text names: each value ending in .kn5 that is a file beside the configs
// (config/tracks/<name>), as their entries; held ones with the same id left out.
std::vector<Entry> track_extras(const Tree& tree, std::string_view config_text, const Held& held);

// How many tracks and cars have a config in the tree (config/tracks/*.ini; config/cars/**.ini but the shared ones).
int count_tracks(const Tree& tree);
int count_cars(const Tree& tree);

// `path` in a URL: each byte but letters, digits, "-._~/" as %XX.
std::string url_path(std::string_view path);

} // namespace openac::configs
