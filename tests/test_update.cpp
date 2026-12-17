// open-ac's updater (docs/UPDATES.md): releases read from GitHub's list, versions compared, this build's file picked,
// and the updater's looks and downloads with a made-up GitHub.

#include "test_framework.h"

#include "openac/update/release.h"
#include "openac/update/updater.h"

#include <chrono>
#include <fstream>
#include <thread>

using namespace openac;
using namespace openac::update;

namespace {

// Waits (up to 5 s) for the updater's snapshot to satisfy `ok`.
template <class F> Updater::Snapshot wait_for(const Updater& u, F ok) {
    for (int i = 0; i < 500; ++i) {
        Updater::Snapshot s = u.snapshot();
        if (ok(s)) return s;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return u.snapshot();
}

std::string sha256_hex(const std::string& data) {
    const std::string file = gt3r::test::temp_path("sha256-of").string();
    std::ofstream(file, std::ios::binary) << data;
    return file_sha256(file);
}

steam::HttpResponse ok(const std::string& body) {
    steam::HttpResponse r;
    r.status = 200;
    r.body.assign(body.begin(), body.end());
    return r;
}

// GitHub's list with one release of `tag` holding the Quest's file `apk` (and the Manager's), its digest `digest`.
std::string list_of(const std::string& tag, const std::string& apk, const std::string& digest, bool preview = false) {
    const std::string v = tag.substr(1);
    return R"([{"tag_name":")" + tag + R"(","name":"open-ac )" + v + R"(","body":"- Lobbies\n- Rain","draft":false,"prerelease":)" +
           (preview ? "true" : "false") + R"(,"html_url":"https://github.com/rhythmerc/open-ac/releases/tag/)" + tag +
           R"(","assets":[{"name":"open-ac-)" + v + R"(-quest.apk","size":)" + std::to_string(apk.size()) +
           R"(,"digest":"sha256:)" + digest + R"(","browser_download_url":"https://example.invalid/)" + v +
           R"(.apk"},{"name":"open-ac-manager-)" + v + R"(-x86_64.AppImage","size":10,"browser_download_url":"https://example.invalid/m"}]},
             {"tag_name":"v0.0.9","draft":false,"prerelease":false,"assets":[]},
             {"tag_name":"v9.9.9","draft":true,"prerelease":false,"assets":[]}])";
}

// A made-up file server: `file` from byte `from` on (a Range asked), cut off after `cut` bytes when that is not 0.
struct FakeFiles {
    std::string file;
    size_t cut = 0;
    int asks = 0;
    std::vector<std::string> ranges;
    steam::HttpResponse get(const std::vector<std::string>& headers, const steam::StreamHead& head, const steam::StreamBody& body) {
        ++asks;
        size_t from = 0;
        for (const std::string& h : headers)
            if (h.rfind("Range: bytes=", 0) == 0) from = std::stoul(h.substr(13)), ranges.push_back(h);
        steam::HttpResponse r;
        if (!head(from > 0 ? 206 : 200, file.size() - from)) return r;
        const size_t end = cut ? std::min(file.size(), from + cut) : file.size();
        for (size_t at = from; at < end; at += 7)
            if (!body(ByteSpan(reinterpret_cast<const u8*>(file.data()) + at, std::min<size_t>(7, end - at)))) return r;
        if (end < file.size()) {
            r.error = "cut";
            return r;
        }
        r.status = from > 0 ? 206 : 200;
        return r;
    }
};

Updater::Options options(const std::string& folder, const std::string& list, FakeFiles& files, u64 free = u64(1) << 40) {
    Updater::Options o;
    o.have = Version::parse("0.1.0");
    o.build = Build::Quest;
    o.folder = folder;
    o.get = [list](const std::string&) { return ok(list); };
    o.get_streamed = [&files](const std::string&, const std::vector<std::string>& h, const steam::StreamHead& head, const steam::StreamBody& body) {
        return files.get(h, head, body);
    };
    o.free = [free](const std::string&) { return free; };
    return o;
}

} // namespace

TEST(update_versions_compare) {
    CHECK(Version::parse("v0.2.0").valid && Version::parse("0.2.0").text() == "0.2.0");
    CHECK(!Version::parse("v0.2").valid && !Version::parse("latest").valid && !Version::parse("v1.2.3-").valid);
    CHECK(Version::parse("v0.2.0") > Version::parse("v0.1.9"));
    CHECK(Version::parse("v0.10.0") > Version::parse("v0.9.0"));
    CHECK(Version::parse("v0.2.0") > Version::parse("v0.2.0-beta.3")); // a release after its previews
    CHECK(Version::parse("v0.2.0-beta.10") > Version::parse("v0.2.0-beta.9"));
    CHECK(Version::parse("v0.2.0-rc.1") > Version::parse("v0.2.0-beta.1"));
    CHECK(Version::parse("v0.2.0-beta.1") > Version::parse("v0.2.0-beta"));
    CHECK(Version::parse("v0.2.0+abc") == Version::parse("0.2.0"));
    CHECK(Version::parse("v0.3.0-beta.2").text() == "0.3.0-beta.2");
}

TEST(update_releases_and_this_builds_file) {
    const auto rs = parse_releases(list_of("v0.2.0", "apk", "AB12"));
    CHECK(rs.size() == 2); // (the draft left out)
    CHECK(rs[0].tag == "v0.2.0" && rs[0].notes == "- Lobbies\n- Rain" && !rs[0].preview);
    CHECK(rs[0].assets.size() == 2 && rs[0].assets[0].sha256 == "ab12" && rs[0].assets[0].size == 3);
    const Asset* quest = asset_for(rs[0], Build::Quest);
    CHECK(quest && quest->name == "open-ac-0.2.0-quest.apk");
    const Asset* linux = asset_for(rs[0], Build::ManagerLinux);
    CHECK(linux && linux->name == "open-ac-manager-0.2.0-x86_64.AppImage");
    CHECK(!asset_for(rs[0], Build::ManagerWindows) && !asset_for(rs[0], Build::None));
    // The Quest's prefix is the Manager's too: an "open-ac-manager-..." file is never the Quest's.
    Release r;
    r.assets.push_back({"open-ac-manager-0.2.0-quest.apk", "u", 1, ""});
    CHECK(!asset_for(r, Build::Quest));

    const Version have = Version::parse("0.1.0");
    CHECK(newest(rs, have, Build::Quest, false) == &rs[0]);
    CHECK(!newest(rs, Version::parse("0.2.0"), Build::Quest, false));
    CHECK(!newest(rs, have, Build::ManagerWindows, false));
    const auto pre = parse_releases(list_of("v0.3.0-beta.1", "apk", "", true));
    CHECK(pre[0].preview && !newest(pre, have, Build::Quest, false) && newest(pre, have, Build::Quest, true) == &pre[0]);
}

TEST(update_note_lines) {
    const auto l = note_lines("## What's new\r\n\r\n- **Lobbies**: host one, or join with its `code`\n- Sharper [TAA](https://x.y/z)\n"
                              "  in the headset\n\n1. Rain\n\nThanks to everyone.\n<!-- hidden -->\n");
    CHECK(l.size() == 4);
    CHECK(l[0] == "Lobbies: host one, or join with its code");
    CHECK(l[1] == "Sharper TAA in the headset");
    CHECK(l[2] == "Rain" && l[3] == "Thanks to everyone.");
    CHECK(note_lines("- a\n- b\n- c", 2).size() == 2);
}

TEST(update_note_lines_only_the_changelog) {
    // A release's page as v0.1.1's: a title, its changes, then how to install it and what it lacks.
    const std::string page = "# open-ac Alpha v0.1.1\r\n\r\n## Changelog\r\n\r\n* Fix the headset on Windows\r\n"
                             "* Traffic: .ai files\r\n\r\n## Installation\r\n\r\n### Quest 3\r\n\r\n1. Open the browser\r\n"
                             "* **Steam login:** sign in\r\n\r\n## Known limitations\r\n\r\n* No encrypted mods\r\n";
    const auto l = note_lines(page);
    CHECK(l.size() == 2);
    CHECK(l[0] == "Fix the headset on Windows" && l[1] == "Traffic: .ai files");
    // Its own subheadings stay in it; the next heading of its level ends it; the heading's case and a colon do not matter.
    const auto sub = note_lines("Intro\n### CHANGELOG:\n#### Cars\n- a\n#### Tracks\n- b\n## Other\n- c\n");
    CHECK(sub.size() == 2 && sub[0] == "a" && sub[1] == "b");
    // At the end of the notes; empty; and notes without one, whole.
    CHECK(note_lines("- x\n## Changes\n- y").size() == 1 && note_lines("- x\n## Changes\n- y")[0] == "y");
    CHECK(note_lines("## Changelog\n## Installation\n- z").empty());
    CHECK(note_lines("## Installation\n- z\n## Known limitations\n- w").size() == 2);
    // "#hashtag" and code-ish lines are no headings.
    CHECK(changelog_of("#changelog\n- a") == "#changelog\n- a");
}

TEST(update_looks_downloads_and_checks_the_file) {
    const std::string folder = gt3r::test::temp_dir("update-get").string();
    FakeFiles files{"the new open-ac, an APK"};
    Updater u(options(folder, list_of("v0.2.0", files.file, sha256_hex(files.file)), files));
    auto s = wait_for(u, [](const auto& s) { return s.look == Updater::Look::Found; });
    CHECK(s.look == Updater::Look::Found && s.release && s.release->tag == "v0.2.0" && s.asset.name == "open-ac-0.2.0-quest.apk");
    CHECK(s.get == Updater::Get::None && s.total == files.file.size());
    u.download();
    s = wait_for(u, [](const auto& s) { return s.get == Updater::Get::Done; });
    CHECK(s.get == Updater::Get::Done && s.done == files.file.size());
    std::ifstream f(s.file, std::ios::binary);
    CHECK(std::string(std::istreambuf_iterator<char>(f), {}) == files.file);
}

TEST(update_download_goes_on_where_it_stopped) {
    const std::string folder = gt3r::test::temp_dir("update-resume").string();
    FakeFiles files{"0123456789abcdefghijklmnopqrstuvwxyz"};
    files.cut = 15;
    {
        Updater u(options(folder, list_of("v0.2.0", files.file, sha256_hex(files.file)), files));
        wait_for(u, [](const auto& s) { return s.look == Updater::Look::Found; });
        u.download();
        const auto s = wait_for(u, [](const auto& s) { return s.get == Updater::Get::Failed; });
        CHECK(s.get == Updater::Get::Failed && s.why == "the connection dropped" && s.done == 15);
    }
    // A new start (the Quest's launcher ends while driving): the part kept, the download asked for from byte 15.
    files.cut = 0;
    Updater u(options(folder, list_of("v0.2.0", files.file, sha256_hex(files.file)), files));
    auto s = wait_for(u, [](const auto& s) { return s.look == Updater::Look::Found; });
    CHECK(s.done == 15 && s.get == Updater::Get::None);
    u.download();
    s = wait_for(u, [](const auto& s) { return s.get == Updater::Get::Done; });
    CHECK(s.get == Updater::Get::Done && files.ranges.size() == 1 && files.ranges[0] == "Range: bytes=15-");
    std::ifstream f(s.file, std::ios::binary);
    CHECK(std::string(std::istreambuf_iterator<char>(f), {}) == files.file);
}

TEST(update_refuses_a_damaged_file_and_wants_room) {
    const std::string folder = gt3r::test::temp_dir("update-bad").string();
    FakeFiles files{"not what GitHub said"};
    {
        Updater u(options(folder, list_of("v0.2.0", files.file, sha256_hex("something else")), files));
        wait_for(u, [](const auto& s) { return s.look == Updater::Look::Found; });
        u.download();
        const auto s = wait_for(u, [](const auto& s) { return s.get == Updater::Get::Failed; });
        CHECK(s.get == Updater::Get::Failed && s.why == "the file came damaged" && s.file.empty());
    }
    Updater u(options(folder, list_of("v0.2.0", files.file, ""), files, 30)); // 30 bytes free: the Quest wants twice the file
    wait_for(u, [](const auto& s) { return s.look == Updater::Look::Found; });
    u.download();
    const auto s = wait_for(u, [](const auto& s) { return s.get == Updater::Get::NoRoom; });
    CHECK(s.get == Updater::Get::NoRoom && s.needed == 2 * files.file.size() && s.free == 30);
}

TEST(update_channel_kept_and_what_is_new_once) {
    const std::string folder = gt3r::test::temp_dir("update-channel").string();
    FakeFiles files{"apk"};
    {
        Updater u(options(folder, list_of("v0.3.0-beta.1", files.file, sha256_hex(files.file), true), files));
        auto s = wait_for(u, [](const auto& s) { return s.look == Updater::Look::Found; });
        CHECK(s.channel == Updater::Channel::Previews && s.release && s.release->tag == "v0.3.0-beta.1"); // previews by default
        u.set_channel(Updater::Channel::Releases);
        s = wait_for(u, [](const auto& s) { return s.look == Updater::Look::Current; });
        CHECK(s.look == Updater::Look::Current && !s.release); // a preview, not looked for
        u.set_channel(Updater::Channel::Previews);
        s = wait_for(u, [](const auto& s) { return s.look == Updater::Look::Found; });
        CHECK(s.release && s.release->tag == "v0.3.0-beta.1");
        u.download();
        s = wait_for(u, [](const auto& s) { return s.get == Updater::Get::Done; });
        CHECK(s.get == Updater::Get::Done);
    }
    // Started on 0.3.0-beta.1, as the update made it: its notes once, its file gone; the channel as it was left.
    auto o = options(folder, list_of("v0.3.0-beta.1", files.file, "", true), files);
    o.have = Version::parse("0.3.0-beta.1");
    Updater u(o);
    auto s = u.snapshot();
    CHECK(s.channel == Updater::Channel::Previews && s.updated && s.updated->tag == "v0.3.0-beta.1" && s.updated->notes == "- Lobbies\n- Rain");
    CHECK(!std::filesystem::exists(std::filesystem::path(folder) / "open-ac-0.3.0-beta.1-quest.apk"));
    u.seen_new();
    CHECK(!u.snapshot().updated);
    Updater again(o);
    CHECK(!again.snapshot().updated);
}

TEST(update_offline_and_off) {
    const std::string folder = gt3r::test::temp_dir("update-offline").string();
    FakeFiles files{"apk"};
    auto o = options(folder, "", files);
    o.get = [](const std::string&) {
        steam::HttpResponse r;
        r.error = "api.github.com: no answer";
        return r;
    };
    Updater u(o);
    auto s = wait_for(u, [](const auto& s) { return s.look == Updater::Look::Offline; });
    CHECK(s.look == Updater::Look::Offline && s.problem == "api.github.com: no answer");
    u.set_channel(Updater::Channel::Off);
    u.look();
    s = u.snapshot();
    CHECK(s.channel == Updater::Channel::Off && s.look == Updater::Look::Unknown);
}
