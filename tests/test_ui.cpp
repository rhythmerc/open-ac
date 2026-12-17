// RmlUi in open-ac (ui/*): paths kept inside the HUD's folders, the HUD's theme against the design tokens, and the HUD
// check package (assets/hud/packages/openac.check) placed by ui::HudHost and drawn through our SDL renderer, compared
// with stored pictures (tests/golden). Drawn with SDL's software renderer, so no GPU is needed. With
// OPENAC_WRITE_GOLDEN=1 the pictures are written instead (look at them before committing).

#include "test_framework.h"

#include "openac/base/json.h"
#include "openac/formats/ac/track.h"
#include "openac/hud/track_map.h"
#include "openac/ui/hud_host.h"
#include "openac/ui/hud_model.h"
#include "openac/ui/rml.h"

#include "base/file.h"
#include "formats/png_writer.h"

#include <RmlUi/Core.h>
#include <SDL3/SDL.h>

#include "stb_image.h"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <vector>

using namespace openac;

namespace {

const std::string kGolden = OPENAC_TEST_GOLDEN;

// The check's values: lap 4 at 1:12.348, 0.214 s up on the best, 142 km/h in third.
hud::Snapshot check_values() {
    hud::Snapshot v;
    v.lap.number = 4, v.lap.out_lap = false, v.lap.time = 72.348, v.lap.distance = 0.62;
    v.delta.known = true, v.delta.seconds = -0.214;
    v.car.speed = 142 / 3.6, v.car.gear = 3;
    return v;
}

// A software renderer on a w x h picture, for `use`; then the picture, as RGBA.
std::vector<gt3r::u32> with_renderer(int w, int h, const std::function<void(SDL_Renderer*)>& use) {
    SDL_Surface* target = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_ABGR8888);
    SDL_Renderer* r = SDL_CreateSoftwareRenderer(target);
    std::vector<gt3r::u32> px;
    if (!r) return px;
    use(r);
    SDL_RenderPresent(r);
    px.resize(size_t(w) * size_t(h));
    for (int y = 0; y < h; ++y)
        std::memcpy(px.data() + size_t(y) * size_t(w), static_cast<const Uint8*>(target->pixels) + size_t(y) * size_t(target->pitch), size_t(w) * 4);
    SDL_DestroyRenderer(r);
    SDL_DestroySurface(target);
    return px;
}

// The check package on `target`'s default layout (or `layout`), with `values`.
std::unique_ptr<ui::HudHost> check_host(SDL_Renderer* r, hud::Target target, const hud::Snapshot& values = check_values(),
                                        const std::string& layout = "") {
    auto host = std::make_unique<ui::HudHost>(r, target);
    if (!host->add_package(ui::asset("hud/packages/openac.check"), true)) return host;
    if (layout.empty()) {
        host->use_default_layout("openac.check");
    } else {
        std::vector<std::string> problems;
        if (const auto l = hud::parse_layout(layout, "openac.check", problems)) host->use_layout(*l);
    }
    host->update(values);
    return host;
}

// The check drawn over a plain scene (sky over grass and road).
std::vector<gt3r::u32> draw_check(hud::Target target, int w, int h) {
    return with_renderer(w, h, [&](SDL_Renderer* r) {
        SDL_SetRenderDrawColor(r, 0x8F, 0xA3, 0xB6, 255);
        SDL_RenderClear(r);
        SDL_SetRenderDrawColor(r, 0x4E, 0x60, 0x52, 255);
        const SDL_FRect grass{0, float(h) * 0.45f, float(w), float(h) * 0.55f}, road{float(w) * 0.3f, float(h) * 0.45f, float(w) * 0.4f, float(h) * 0.55f};
        SDL_RenderFillRect(r, &grass);
        SDL_SetRenderDrawColor(r, 0x3A, 0x3F, 0x46, 255);
        SDL_RenderFillRect(r, &road);
        auto host = check_host(r, target);
        for (const std::string& p : host->problems()) std::printf("    %s\n", p.c_str());
        CHECK(host->problems().empty());
        host->render(w, h);
    });
}

// How many pixels differ from the stored picture by more than `level` in any channel; -1 when there is none.
long differing(const std::string& name, const std::vector<gt3r::u32>& px, int w, int h, int level) {
    const std::string path = kGolden + "/" + name;
    if (const char* write = std::getenv("OPENAC_WRITE_GOLDEN"); write && std::strcmp(write, "1") == 0) {
        gt3r::write_host_file(path, gt3r::encode_png(gt3r::u32(w), gt3r::u32(h), px));
        std::printf("    written %s\n", path.c_str());
    }
    const auto file = gt3r::read_host_file(path);
    if (!file) return -1;
    int gw = 0, gh = 0, n = 0;
    stbi_uc* g = stbi_load_from_memory(file->data(), int(file->size()), &gw, &gh, &n, 4);
    if (!g || gw != w || gh != h) return -1;
    long off = 0;
    const auto* a = reinterpret_cast<const Uint8*>(px.data());
    for (size_t i = 0; i < size_t(w) * size_t(h) * 4; i += 4)
        for (int c = 0; c < 4; ++c)
            if (std::abs(int(a[i + size_t(c)]) - int(g[i + size_t(c)])) > level) {
                ++off;
                break;
            }
    stbi_image_free(g);
    return off;
}

// An element's middle across the target, in its pixels.
float middle_x(Rml::Element* e) {
    return e->GetAbsoluteOffset(Rml::BoxArea::Border).x + e->GetBox().GetSize(Rml::BoxArea::Border).x / 2;
}

} // namespace

TEST(ui_two_hud_hosts_at_once) {
    with_renderer(64, 36, [](SDL_Renderer* r) {
        const auto one = check_host(r, hud::Target::Headset), two = check_host(r, hud::Target::Headset);
        CHECK(one->problems().empty());
        CHECK(two->problems().empty());
    });
}

TEST(ui_paths_stay_inside_their_folders) {
    CHECK(ui::normal_path("a/./b/../c") == "a/c");
    CHECK(ui::normal_path("/x/hud/pkg/../../fonts/f.ttf") == "/x/fonts/f.ttf");
    CHECK(ui::normal_path("../a") == "../a");
    CHECK(ui::normal_path("/../a") == "/a");
    CHECK(ui::normal_path("C:\\x\\y") == "C:/x/y");
    // From the file that names it, or the folder (an image's, as RmlUi gives it: ending in '/').
    ui::System sys;
    Rml::String joined;
    sys.JoinPath(joined, "/p/pkg/modules/start.rml", "../images/disc.png");
    CHECK(joined == "/p/pkg/images/disc.png");
    sys.JoinPath(joined, "/p/pkg/modules/", "../images/disc.png");
    CHECK(joined == "/p/pkg/images/disc.png");
    ui::Files f;
    f.add_root("/data/hud/pkg/");
    CHECK(f.allowed("/data/hud/pkg/modules/a.rml"));
    CHECK(!f.allowed("/data/hud/pkg/../other/a.rml"));
    CHECK(!f.allowed("/data/hud/pkgx/a.rml"));
    CHECK(!f.allowed("/data/hud/pkg"));
    ui::Files apk;
    apk.add_root(""); // the APK's assets: relative paths
    CHECK(apk.allowed("hud/packages/openac.check/modules/lap.rml"));
    CHECK(!apk.allowed("../secret"));
    CHECK(!apk.allowed("/etc/passwd"));
}

// The theme is generated from the tokens (tools/hud-theme.py): each color custom property is its token's night color.
TEST(ui_theme_follows_the_tokens) {
    const auto tokens_file = gt3r::read_host_file(std::string(OPENAC_TEST_DESIGN) + "/tokens.json");
    const auto theme_file = ui::read_file(ui::asset("hud/theme/openac-theme.rcss")); // (the program's own, built in)
    CHECK(tokens_file && theme_file);
    if (!tokens_file || !theme_file) return;
    const auto tokens = json::parse(std::string_view(reinterpret_cast<const char*>(tokens_file->data()), tokens_file->size()));
    CHECK(tokens.has_value());
    if (!tokens) return;
    const std::string theme(reinterpret_cast<const char*>(theme_file->data()), theme_file->size());
    int checked = 0;
    const auto expect = [&](const std::string& property, const json::Value& token) {
        std::string value = token["$value"].as_string();
        for (char& c : value) c = char(std::tolower(static_cast<unsigned char>(c)));
        const bool found = theme.find(property + ": " + value + ";") != std::string::npos;
        if (!found) std::printf("    %s is not %s in the theme\n", property.c_str(), value.c_str());
        CHECK(found);
        ++checked;
    };
    for (const auto& [role, token] : (*tokens)["color"]["night"].as_object())
        if (role[0] != '$') expect("--oa-" + role, token);
    for (const auto& [name, token] : (*tokens)["hud"].as_object())
        if (name[0] != '$') expect("--oa-hud-" + name, token);
    CHECK(checked >= 15);
}

TEST(ui_check_package_draws_as_stored) {
    const int w = 1280, h = 720;
    for (const hud::Target target : {hud::Target::Desktop, hud::Target::Headset}) {
        const auto px = draw_check(target, w, h);
        CHECK(px.size() == size_t(w) * size_t(h));
        const std::string name = std::string("hud-check-") + hud::target_name(target) + ".png";
        const long off = differing(name, px, w, h, 8);
        std::printf("    %s: pixels off the stored picture: %ld\n", name.c_str(), off);
        CHECK(off >= 0 && off <= long(w) * h / 1000);
    }
}

// The desktop layout's centered modules on the window's middle line at any size.
TEST(ui_check_package_centers_at_any_size) {
    for (const auto [w, h] : {std::pair{1280, 720}, std::pair{1600, 900}, std::pair{2560, 1440}}) {
        with_renderer(w, h, [&](SDL_Renderer* r) {
            auto host = check_host(r, hud::Target::Desktop);
            host->render(w, h);
            for (const auto& [module, id] : {std::pair{"openac.check/lap", "time"}, std::pair{"openac.check/lap", "bar"}}) {
                Rml::Element* e = host->element(module, id);
                CHECK(e != nullptr);
                if (!e) continue;
                const float middle = middle_x(e);
                std::printf("    %dx%d %s middle %.1f\n", w, h, id, double(middle));
                CHECK(std::abs(middle - float(w) / 2) < 1.5f);
            }
        });
    }
}

// The headset's layout leaves the speed and gear out: the car's gauges show them.
TEST(ui_check_headset_layout_leaves_speed_out) {
    with_renderer(1280, 720, [&](SDL_Renderer* r) {
        auto headset = check_host(r, hud::Target::Headset);
        headset->render(1280, 720);
        CHECK(headset->instances() == 1);
        CHECK(headset->element("openac.check/lap", "time") != nullptr);
        CHECK(headset->element("openac.check/drive", "speed") == nullptr);
        auto desktop = check_host(r, hud::Target::Desktop);
        CHECK(desktop->instances() == 2);
    });
}

// The data model's values reach the modules, and a change shows at the next update: the lap's time and label, the
// delta's sign and color, the units.
TEST(ui_hud_model_binds_the_check) {
    with_renderer(1280, 720, [&](SDL_Renderer* r) {
        hud::Snapshot v = check_values();
        auto host = check_host(r, hud::Target::Desktop, v);
        host->render(1280, 720);
        const auto text = [&](const char* module, const char* id) {
            Rml::Element* e = host->element(std::string("openac.check/") + module, id);
            return e ? e->GetInnerRML() : std::string();
        };
        const auto shown = [&](const char* label) {
            Rml::Element* time = host->element("openac.check/lap", "time");
            Rml::ElementList all;
            if (time) time->QuerySelectorAll(all, ".num");
            for (Rml::Element* n : all)
                if (n->IsVisible() && n->GetInnerRML() == label) return true;
            return false;
        };
        CHECK(text("lap", "time").find("1:12.348") == 0);
        CHECK(shown("LAP 4"));
        CHECK(text("drive", "speed") == "142");
        CHECK(text("drive", "gear") == "3");
        Rml::Element* delta = host->element("openac.check/lap", "delta");
        CHECK(delta && delta->IsClassSet("gain") && delta->GetInnerRML().find("\u22120.214") != std::string::npos);

        v.lap.out_lap = true, v.lap.number = 0, v.lap.time = 0, v.delta.known = false;
        host->update(v);
        CHECK(text("lap", "time").find("\u2013:\u2013\u2013.\u2013\u2013\u2013") == 0);
        CHECK(shown("OUT LAP") && !shown("LAP 0"));

        v.lap.out_lap = false, v.lap.number = 5, v.lap.time = 3.5, v.lap.valid = false, v.lap.invalid_reason = "wheels_off";
        v.delta.known = true, v.delta.seconds = 0.5;
        v.units.speed = "mph", v.car.gear = -1;
        host->update(v);
        CHECK(shown("INVALID"));
        CHECK(host->element("openac.check/lap", "time")->IsClassSet("invalid"));
        delta = host->element("openac.check/lap", "delta");
        CHECK(delta->IsClassSet("loss") && !delta->IsClassSet("gain"));
        CHECK(text("drive", "speed") == "88");
        CHECK(text("drive", "gear") == "R");
    });
}

// A placed module's settings: the delta bar's range from the layout (the default 0.5 s, then 1 s: half as long).
TEST(ui_module_settings_from_the_layout) {
    with_renderer(1280, 720, [&](SDL_Renderer* r) {
        hud::Snapshot v = check_values();
        v.delta.seconds = -0.2;
        const auto fill_width = [&](const std::string& layout) {
            auto host = check_host(r, hud::Target::Headset, v, layout);
            host->render(1280, 720);
            Rml::Element* bar = host->element("openac.check/lap", "bar");
            Rml::ElementList fills;
            if (bar) bar->QuerySelectorAll(fills, ".gain");
            return fills.empty() ? -1.0f : fills[0]->GetBox().GetSize(Rml::BoxArea::Border).x;
        };
        const float standard = fill_width(R"({"target": "headset", "modules": [{"module": "lap", "anchor": "top"}]})");
        const float wide = fill_width(
            R"({"target": "headset", "modules": [{"module": "lap", "anchor": "top", "settings": {"delta_range": 1.0}}]})");
        std::printf("    the fill at 0.2 s: %.1f px (range 0.5 s), %.1f px (range 1 s)\n", double(standard), double(wide));
        CHECK(std::abs(standard - 0.4f * 220) < 1.5f); // 0.2 of 0.5 s: 40% of the bar's half (440 dp / 2, a dp a pixel)
        CHECK(std::abs(wide - standard / 2) < 1.5f);
    });
}

// On the headset no text may be smaller than hud::kMinHeadsetText: the check's lap module at half size breaks it
// (its 15-pixel labels at 7.5) and is taken off.
TEST(ui_headset_text_rule) {
    with_renderer(1280, 720, [&](SDL_Renderer* r) {
        auto host = check_host(r, hud::Target::Headset, check_values(),
                               R"({"target": "headset", "modules": [{"module": "lap", "anchor": "top", "scale": 0.5}]})");
        host->render(1280, 720);
        bool reported = false;
        for (const std::string& p : host->problems()) {
            std::printf("    %s\n", p.c_str());
            reported = reported || p.find("pixels tall on the headset") != std::string::npos;
        }
        CHECK(reported);
        Rml::Element* time = host->element("openac.check/lap", "time");
        CHECK(time && !time->GetOwnerDocument()->IsVisible());
    });
}

namespace {

// A player's folder (<user data>/hud) for a test, in the system's temporary folder: `files` (path -> text) in it.
std::string player_folder(const std::string& name, const std::map<std::string, std::string>& files) {
    const std::filesystem::path root = std::filesystem::temp_directory_path() / ("openac-test-" + name);
    std::filesystem::remove_all(root);
    for (const auto& [path, text] : files) {
        std::filesystem::create_directories((root / path).parent_path());
        std::ofstream(root / path, std::ios::binary) << text;
    }
    return root.string();
}

// A player's own package: one module with the lap's time.
const std::map<std::string, std::string> kMine{
    {"packages/player.mine/package.json", R"({"id": "player.mine", "version": "1.0.0", "hud_api": "1.0", "name": "Mine",
      "modules": [{"id": "time", "document": "time.rml", "size": [300, 60], "targets": ["desktop", "headset"], "reads": ["lap"]}]})"},
    {"packages/player.mine/time.rml",
     R"(<rml><head></head><body data-model="hud"><span id="t" style="font-size: 40dp;">{{ lap.time | laptime }}</span></body></rml>)"},
};

} // namespace

// The player's layout in place of the package's: the game's modules and their own package's, where they put them.
TEST(ui_players_layout) {
    auto files = kMine;
    files["layouts/desktop.json"] = R"({"target": "desktop", "modules": [
        {"module": "openac.check/lap", "anchor": "bottom-left", "offset": [24, -24], "settings": {"delta_range": 2}},
        {"module": "player.mine/time", "anchor": "top-right", "offset": [-24, 24]}]})";
    const std::string folder = player_folder("players-layout", files);
    with_renderer(1280, 720, [&](SDL_Renderer* r) {
        auto host = ui::HudHost::for_player(r, hud::Target::Desktop, folder, "openac.check");
        CHECK(host != nullptr);
        if (!host) return;
        host->update(check_values());
        host->render(1280, 720);
        for (const std::string& p : host->problems()) std::printf("    %s\n", p.c_str());
        CHECK(host->problems().empty() && host->players_layout() && host->instances() == 2);
        CHECK(host->element("openac.check/drive", "speed") == nullptr);
        Rml::Element* t = host->element("player.mine/time", "t");
        CHECK(t && t->GetInnerRML() == "1:12.348");
        // Its module's right edge 24 reference pixels (16 at 720) in from the window's.
        Rml::ElementDocument* doc = t ? t->GetOwnerDocument() : nullptr;
        const float right = doc ? doc->GetAbsoluteOffset(Rml::BoxArea::Border).x + doc->GetBox().GetSize(Rml::BoxArea::Border).x : 0;
        std::printf("    the player's module's right edge: %.1f\n", double(right));
        CHECK(std::abs(right - (1280 - 16)) < 1.5f);
    });
}

// A layout that can't be used, or a package that isn't right, falls back to the package's layout with the reasons.
TEST(ui_players_layout_falls_back) {
    const auto fallback = [](const std::string& name, const std::map<std::string, std::string>& files, const char* reason) {
        const std::string folder = player_folder(name, files);
        with_renderer(1280, 720, [&](SDL_Renderer* r) {
            auto host = ui::HudHost::for_player(r, hud::Target::Headset, folder, "openac.check");
            CHECK(host && !host->players_layout() && host->instances() == 1);
            bool said = false;
            if (host)
                for (const std::string& p : host->problems()) said = said || p.find(reason) != std::string::npos;
            if (!said) std::printf("    %s: nothing says '%s'\n", name.c_str(), reason);
            CHECK(said);
        });
    };
    fallback("bare-name", {{"layouts/headset.json", R"({"target": "headset", "modules": [{"module": "lap"}]})"}},
             "name it as <package>/<module>");
    fallback("climbing", {{"layouts/headset.json", R"({"target": "headset", "modules": [{"module": "../../x/lap"}]})"}},
             "no such package id");
    fallback("other-target", {{"layouts/headset.json", R"({"target": "desktop", "modules": [{"module": "openac.check/lap"}]})"}},
             "it says it is for the desktop");
    fallback("not-there", {{"layouts/headset.json", R"({"target": "headset", "modules": [{"module": "player.none/x"}]})"}},
             "player.none");
    auto renamed = kMine;
    renamed["layouts/headset.json"] = R"({"target": "headset", "modules": [{"module": "player.other/time"}]})";
    renamed["packages/player.other/package.json"] = renamed["packages/player.mine/package.json"];
    renamed["packages/player.other/time.rml"] = renamed["packages/player.mine/time.rml"];
    fallback("renamed", renamed, "is not 'player.other'");
    // The game's id is the game's: a player's package can't take it.
    auto taken = kMine;
    taken["packages/player.mine/package.json"].replace(taken["packages/player.mine/package.json"].find("player.mine"), 11, "openac.mine");
    taken["layouts/headset.json"] = R"({"target": "headset", "modules": [{"module": "player.mine/time"}]})";
    fallback("taken", taken, "'openac.'");
    // A setting it doesn't have: placed, with its defaults, and said.
    const std::string folder = player_folder("setting", {{"layouts/headset.json",
        R"({"target": "headset", "modules": [{"module": "openac.check/lap", "anchor": "top", "settings": {"delta_range": "wide"}}]})"}});
    with_renderer(1280, 720, [&](SDL_Renderer* r) {
        auto host = ui::HudHost::for_player(r, hud::Target::Headset, folder, "openac.check");
        CHECK(host && host->players_layout() && host->problems().size() == 1);
    });
}

namespace {

// A made-up circuit for the map: a long loop with a kink in one side, 3.2 km round, its start on the right.
std::shared_ptr<const hud::TrackMap> made_up_map() {
    ac::AiLine line;
    const int n = 800;
    float distance = 0;
    for (int i = 0; i <= n; ++i) {
        const double t = 6.283185307179586 * i / n;
        ac::AiLine::Point p;
        p.position = {float(420 * std::cos(t) + 90 * std::cos(2 * t)), 0, float(260 * std::sin(t) + 70 * std::sin(3 * t))};
        if (i > 0) distance += std::hypot(p.position[0] - line.points.back().position[0], p.position[2] - line.points.back().position[2]);
        p.distance = distance;
        line.points.push_back(p);
    }
    hud::Gate start;
    start.left = {510 - 0, -12}, start.right = {510, 12};
    return hud::make_track_map(line, 0, start);
}

// The essentials' values: the mockups' lap 4 at Magione.
hud::Snapshot essentials_values() {
    hud::Snapshot v = check_values();
    static const auto map = made_up_map();
    v.track.map = map, v.track.mapped = map != nullptr, v.track.position = 0.62;
    v.session.track = "Magione", v.session.car = "Abarth 500 EsseEsse";
    v.timing.best = 101.902, v.timing.last = 102.517;
    v.timing.sectors = {{34.512, -0.12, "faster"}, {33.981, 0.04, "slower"}, {3.855, 0, "current"}};
    v.car.rpm = 6240, v.car.shift_rpm = 7000, v.car.limit_rpm = 7300, v.car.shift_lights = 0.7;
    v.inputs.throttle = 0.86, v.inputs.brake = 0, v.inputs.clutch = 0;
    return v;
}

// The essentials on `target`, with `values`, on `layout` (else the package's own) in a picture of the plain scene.
void draw_essentials(SDL_Renderer* r, hud::Target target, const hud::Snapshot& values, int w, int h, const std::string& layout = "") {
    auto host = std::make_unique<ui::HudHost>(r, target);
    CHECK(host->add_package(ui::asset("hud/packages/openac.essentials"), true));
    if (layout.empty()) {
        CHECK(host->use_default_layout("openac.essentials"));
    } else {
        std::vector<std::string> problems;
        const auto l = hud::parse_layout(layout, "openac.essentials", problems);
        CHECK(l.has_value());
        if (l) CHECK(host->use_layout(*l));
    }
    host->update(values);
    host->render(w, h);
    for (const std::string& p : host->problems()) std::printf("    %s\n", p.c_str());
    CHECK(host->problems().empty());
}

void scene(SDL_Renderer* r, int w, int h) {
    SDL_SetRenderDrawColor(r, 0x8F, 0xA3, 0xB6, 255);
    SDL_RenderClear(r);
    SDL_SetRenderDrawColor(r, 0x4E, 0x60, 0x52, 255);
    const SDL_FRect grass{0, float(h) * 0.45f, float(w), float(h) * 0.55f}, road{float(w) * 0.3f, float(h) * 0.45f, float(w) * 0.4f, float(h) * 0.55f};
    SDL_RenderFillRect(r, &grass);
    SDL_SetRenderDrawColor(r, 0x3A, 0x3F, 0x46, 255);
    SDL_RenderFillRect(r, &road);
}

void expect_stored(const std::string& name, const std::vector<gt3r::u32>& px, int w, int h) {
    const long off = differing(name, px, w, h, 8);
    std::printf("    %s: pixels off the stored picture: %ld\n", name.c_str(), off);
    CHECK(off >= 0 && off <= long(w) * h / 1000);
}

} // namespace

// The essentials on their own layouts, as stored.
TEST(ui_essentials_draw_as_stored) {
    const int w = 1280, h = 720;
    for (const hud::Target target : {hud::Target::Desktop, hud::Target::Headset}) {
        const auto px = with_renderer(w, h, [&](SDL_Renderer* r) { scene(r, w, h), draw_essentials(r, target, essentials_values(), w, h); });
        expect_stored(std::string("hud-essentials-") + hud::target_name(target) + ".png", px, w, h);
    }
}

// The headset's panel as it starts: the essentials, and under them the debug HUD's numbers (openac.debug, loaded as the
// app loads it), the frame's times measured.
TEST(ui_debug_numbers_as_stored) {
    const int w = 1280, h = 720;
    const auto px = with_renderer(w, h, [&](SDL_Renderer* r) {
        scene(r, w, h), draw_essentials(r, hud::Target::Headset, essentials_values(), w, h);
        hud::Snapshot v = essentials_values();
        v.inputs.clutch = 0.4;
        v.frame.known = true, v.frame.rate = 72, v.frame.update = 2.31, v.frame.record = 3.87, v.frame.panel = 0.42;
        ui::HudHost host(r, hud::Target::Headset);
        CHECK(host.require("openac.debug") && host.use_default_layout("openac.debug"));
        host.update(v);
        host.render(w, h);
        for (const std::string& p : host.problems()) std::printf("    %s\n", p.c_str());
        CHECK(host.problems().empty());
    });
    expect_stored("hud-debug-headset.png", px, w, h);
}

// The lap and drive modules' other states: the out lap, a lap that stopped counting, a new best, the shift point and
// the limiter, a locked wheel; in miles an hour.
TEST(ui_essentials_states_as_stored) {
    const int w = 1280, h = 720;
    const auto px = with_renderer(w, h, [&](SDL_Renderer* r) {
        scene(r, w, h);
        hud::Snapshot out = essentials_values();
        out.lap.out_lap = true, out.lap.number = 0, out.lap.time = 0, out.delta.known = false, out.timing.sectors.assign(3, {});
        out.car.shift_lights = 1, out.car.gear = 2;
        draw_essentials(r, hud::Target::Desktop, out, w, h,
                        R"({"target": "desktop", "modules": [{"module": "lap", "anchor": "top-left", "offset": [24, 24]},
                            {"module": "drive", "anchor": "bottom-left", "offset": [24, -24]},
                            {"module": "times", "anchor": "left", "offset": [24, 0]}]})");
        hud::Snapshot invalid = essentials_values();
        invalid.lap.valid = false, invalid.lap.invalid_reason = "wheels_off", invalid.lap.number = 6, invalid.lap.time = 21.077;
        invalid.timing.last_valid = false, invalid.car.limiter = true, invalid.car.shift_lights = 1, invalid.car.gear = -1;
        invalid.units.speed = "mph", invalid.inputs.brake = 0.72, invalid.inputs.lock = true, invalid.inputs.throttle = 0;
        invalid.inputs.clutch = 0.4;
        draw_essentials(r, hud::Target::Desktop, invalid, w, h,
                        R"({"target": "desktop", "modules": [{"module": "lap", "anchor": "top-right", "offset": [-24, 24]},
                            {"module": "drive", "anchor": "bottom-right", "offset": [-120, -24]},
                            {"module": "pedals", "anchor": "bottom-right", "offset": [-24, -24]}]})");
        hud::Snapshot best = essentials_values();
        best.timing.new_best = true, best.timing.best = 101.688, best.timing.best_gain = -0.214, best.lap.number = 5, best.lap.time = 2.1;
        draw_essentials(r, hud::Target::Desktop, best, w, h,
                        R"({"target": "desktop", "modules": [{"module": "lap", "anchor": "center", "offset": [0, -60]}]})");
    });
    expect_stored("hud-essentials-states.png", px, w, h);
}

namespace {

// A race at Magione: lap 3 of 5, the player fourth of twelve and gaining, a car on their left.
hud::Snapshot race_values() {
    hud::Snapshot v = essentials_values();
    v.session.kind = "race";
    v.lap.number = 3, v.lap.time = 41.207;
    hud::RaceValues& r = v.race;
    r.active = true, r.phase = "racing", r.position = 4, r.cars = 12, r.lap = 3, r.laps = 5, r.change = 2, r.alongside = -1;
    const char* cars[] = {"Lotus Exige 240R", "BMW M3 E30", "Ferrari 458 Italia", "Abarth 500 EsseEsse", "Mazda MX-5 ND",
                          "Alfa Romeo GTA", "BMW Z4 E89", "Toyota GT86", "Ford Mustang 2015", "Audi TT RS", "Lotus Elise SC", "Fiat 500"};
    const double gaps[] = {0, 1.284, 0.611, 0.402, 0.733, 2.017, 1.420, 0.398, 3.106, 1.892, 0, 0};
    for (int i = 0; i < 12; ++i) {
        hud::StandingValues s;
        s.position = i + 1, s.car = cars[i], s.interval = gaps[i], s.lap = i < 10 ? 3 : 2, s.laps_down = i == 10 ? 1 : 0;
        s.me = i == 3, s.near = i == 0 || std::abs(i - 3) <= 2, s.gap_before = false;
        r.standings.push_back(s);
    }
    v.track.others = {0.66, 0.70, 0.64, 0.55, 0.52, 0.40, 0.37, 0.30, 0.22, 0.65, 0.12};
    v.track.leader = 1;
    return v;
}

} // namespace

// The race's modules on the essentials' layouts: racing; then the lights with three lit, and the finish.
TEST(ui_race_draws_as_stored) {
    const int w = 1280, h = 720;
    for (const hud::Target target : {hud::Target::Desktop, hud::Target::Headset}) {
        const auto px = with_renderer(w, h, [&](SDL_Renderer* r) { scene(r, w, h), draw_essentials(r, target, race_values(), w, h); });
        expect_stored(std::string("hud-race-") + hud::target_name(target) + ".png", px, w, h);
    }
    const auto px = with_renderer(w, h, [&](SDL_Renderer* r) {
        scene(r, w, h);
        hud::Snapshot grid = race_values();
        grid.race.phase = "lights", grid.race.lights = 3, grid.race.change = 0, grid.race.alongside = 0, grid.lap.time = 0;
        draw_essentials(r, hud::Target::Desktop, grid, w, h,
                        R"({"target": "desktop", "modules": [{"module": "start", "anchor": "top", "offset": [0, 40]},
                            {"module": "position", "anchor": "top-left", "offset": [24, 24]}]})");
        hud::Snapshot done = race_values();
        done.race.phase = "finished", done.race.finished = done.race.finish_shown = true, done.race.position = 3;
        done.race.winner_gap = 2.317, done.race.alongside = 0;
        draw_essentials(r, hud::Target::Desktop, done, w, h,
                        R"({"target": "desktop", "modules": [{"module": "start", "anchor": "center", "offset": [0, 40]},
                            {"module": "standings", "anchor": "bottom-right", "offset": [-24, -24], "settings": {"rows": "all"}}]})");
    });
    expect_stored("hud-race-states.png", px, w, h);
}
