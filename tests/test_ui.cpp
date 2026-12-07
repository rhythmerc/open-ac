// RmlUi in open-ac (ui/*): paths kept inside the HUD's folders, the HUD's theme against the design tokens, and the HUD
// check package (assets/hud/packages/openac.check) placed by ui::HudHost and drawn through our SDL renderer, compared
// with stored pictures (tests/golden). Drawn with SDL's software renderer, so no GPU is needed. With
// OPENAC_WRITE_GOLDEN=1 the pictures are written instead (look at them before committing).

#include "test_framework.h"

#include "openac/base/json.h"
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
#include <functional>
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

TEST(ui_paths_stay_inside_their_folders) {
    CHECK(ui::normal_path("a/./b/../c") == "a/c");
    CHECK(ui::normal_path("/x/hud/pkg/../../fonts/f.ttf") == "/x/fonts/f.ttf");
    CHECK(ui::normal_path("../a") == "../a");
    CHECK(ui::normal_path("/../a") == "/a");
    CHECK(ui::normal_path("C:\\x\\y") == "C:/x/y");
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
    const auto theme_file = gt3r::read_host_file(ui::asset("hud/theme/openac-theme.rcss"));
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
