#pragma once
// open-ac's releases as GitHub lists them (docs/UPDATES.md): their versions, notes and files, and which file is this
// build's.

#include <compare>
#include <string>
#include <string_view>
#include <vector>

#include "openac/base/types.h"

namespace openac::update {

// A release's version: "v0.2.0", "0.2.0", "v0.3.0-beta.2". A preview's (with a "-..." part) comes before the release
// of the same numbers; previews compare by their parts, a number's by its value ("beta.10" after "beta.9").
struct Version {
    int major = 0, minor = 0, patch = 0;
    std::string pre; // after '-' ("beta.2"); "" for a release
    bool valid = false;

    static Version parse(std::string_view text);
    std::string text() const; // "0.2.0", "0.3.0-beta.2"
    std::strong_ordering operator<=>(const Version& o) const;
    bool operator==(const Version& o) const { return (*this <=> o) == 0; }
};

struct Asset {
    std::string name, url; // url: where it downloads from (GitHub's browser_download_url)
    u64 size = 0;
    std::string sha256; // lower-case hex, from GitHub's digest ("sha256:..."); "" when not given
};

struct Release {
    std::string tag; // "v0.2.0"
    Version version;
    std::string name, notes, page; // notes: its description (Markdown); page: its page on GitHub
    bool preview = false;          // marked pre-release (or a version with a "-..." part)
    std::vector<Asset> assets;
};

// What GitHub's releases list (GET /repos/<owner>/<repo>/releases) gives: the published ones whose tag is a version,
// drafts left out. Empty when it is not such a list.
std::vector<Release> parse_releases(std::string_view json);

// The builds a release carries (docs/RELEASE.md): the Quest's app, and open-ac Manager for Linux and Windows. None for
// a build that is never released (the game on a PC): nothing is offered to it.
enum class Build { None, Quest, ManagerLinux, ManagerWindows };
Build this_build(bool manager);
// The release's file for `build`, by its name; null when it has none.
const Asset* asset_for(const Release& r, Build build);

// The newest release newer than `have` that has a file for `build`; previews among them when `previews`. Null when
// there is none.
const Release* newest(const std::vector<Release>& releases, const Version& have, Build build, bool previews);

// A release's notes as lines to list: its Markdown's list items and paragraphs, headings and links' targets left out,
// at most `most`. Only its Changelog section ("Changelog", "Changes" or "What's new", any level, up to the next heading
// of that level or above) when it has one: a release's page also says how to install it and what it cannot do yet.
std::vector<std::string> note_lines(const std::string& markdown, size_t most = 12);

// The body of the notes' Changelog section, as note_lines takes it; the whole notes when they have none.
std::string changelog_of(const std::string& markdown);

} // namespace openac::update
