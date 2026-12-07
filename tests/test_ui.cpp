// RmlUi in open-ac (ui/*): paths kept inside the HUD's folders, and documents drawn through our SDL renderer, compared
// with stored pictures (tests/golden). Drawn with SDL's software renderer, so no GPU is needed. With
// OPENAC_WRITE_GOLDEN=1 the pictures are written instead (look at them before committing).

#include "test_framework.h"

#include "openac/ui/hud_model.h"
#include "openac/ui/rml.h"
#include "openac/ui/surface.h"

#include "base/file.h"
#include "formats/png_writer.h"

#include <RmlUi/Core.h>
#include <SDL3/SDL.h>

#include "stb_image.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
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

// The document drawn over a plain scene (sky over grass and road), as RGBA, with `values` in its data model.
std::vector<gt3r::u32> draw(const std::string& document, int w, int h, const hud::Snapshot& values = check_values()) {
    SDL_Surface* target = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_ABGR8888);
    SDL_Renderer* r = SDL_CreateSoftwareRenderer(target);
    std::vector<gt3r::u32> px;
    if (!r) return px;
    SDL_SetRenderDrawColor(r, 0x8F, 0xA3, 0xB6, 255);
    SDL_RenderClear(r);
    SDL_SetRenderDrawColor(r, 0x4E, 0x60, 0x52, 255);
    const SDL_FRect grass{0, float(h) * 0.45f, float(w), float(h) * 0.55f}, road{float(w) * 0.3f, float(h) * 0.45f, float(w) * 0.4f, float(h) * 0.55f};
    SDL_RenderFillRect(r, &grass);
    SDL_SetRenderDrawColor(r, 0x3A, 0x3F, 0x46, 255);
    SDL_RenderFillRect(r, &road);
    {
        auto surface = ui::Surface::create(r, "test", w, h);
        if (surface && surface->hud()) surface->hud()->update(values);
        if (surface && surface->show(document)) surface->render();
    }
    SDL_RenderPresent(r);
    px.resize(size_t(w) * size_t(h));
    for (int y = 0; y < h; ++y)
        std::memcpy(px.data() + size_t(y) * size_t(w), static_cast<const Uint8*>(target->pixels) + size_t(y) * size_t(target->pitch), size_t(w) * 4);
    SDL_DestroyRenderer(r);
    SDL_DestroySurface(target);
    return px;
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
    CHECK(apk.allowed("hud/check/check.rml"));
    CHECK(!apk.allowed("../secret"));
    CHECK(!apk.allowed("/etc/passwd"));
}

TEST(ui_check_document_draws_as_stored) {
    const int w = 1280, h = 720;
    const auto px = draw(ui::asset("hud/check/check.rml"), w, h);
    CHECK(px.size() == size_t(w) * size_t(h));
    // Something drawn where the gear's chalk block stands (bottom middle): near-white.
    const gt3r::u32 gear = px[size_t(h - 100) * size_t(w) + size_t(w / 2 + 120)];
    std::printf("    gear block pixel %08x\n", unsigned(gear));
    const long off = differing("hud-check.png", px, w, h, 8);
    std::printf("    pixels off the stored picture: %ld\n", off);
    CHECK(off >= 0 && off <= long(w) * h / 1000);
}

// The check's centered elements on the target's middle line at any size, not at the place a fixed size would put them.
TEST(ui_check_document_centers_at_any_size) {
    for (const auto [w, h] : {std::pair{1280, 720}, std::pair{1600, 900}, std::pair{2560, 1440}}) {
        SDL_Surface* target = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_ABGR8888);
        SDL_Renderer* r = SDL_CreateSoftwareRenderer(target);
        CHECK(r != nullptr);
        if (!r) return;
        {
            auto surface = ui::Surface::create(r, "centering", w, h);
            if (surface && surface->hud()) surface->hud()->update(check_values());
            Rml::ElementDocument* doc = surface ? surface->show(ui::asset("hud/check/check.rml")) : nullptr;
            CHECK(doc != nullptr);
            if (doc) {
                surface->context()->Update();
                for (const char* id : {"time", "bar"}) {
                    Rml::Element* e = doc->GetElementById(id);
                    CHECK(e != nullptr);
                    if (!e) continue;
                    const float middle = e->GetAbsoluteOffset(Rml::BoxArea::Border).x + e->GetBox().GetSize(Rml::BoxArea::Border).x / 2;
                    std::printf("    %dx%d %s middle %.1f\n", w, h, id, double(middle));
                    CHECK(std::abs(middle - float(w) / 2) < 1.5f);
                }
            }
        }
        SDL_DestroyRenderer(r);
        SDL_DestroySurface(target);
    }
}

// On the headset (its theme on) the check leaves the speed and gear out; on a screen it shows them.
TEST(ui_check_document_leaves_speed_out_on_headset) {
    SDL_Surface* target = SDL_CreateSurface(1280, 720, SDL_PIXELFORMAT_ABGR8888);
    SDL_Renderer* r = SDL_CreateSoftwareRenderer(target);
    CHECK(r != nullptr);
    if (!r) return;
    {
        auto surface = ui::Surface::create(r, "theme", 1280, 720);
        if (surface && surface->hud()) surface->hud()->update(check_values());
        Rml::ElementDocument* doc = surface ? surface->show(ui::asset("hud/check/check.rml")) : nullptr;
        CHECK(doc != nullptr);
        if (doc) {
            surface->context()->Update();
            CHECK(doc->GetElementById("drive")->IsVisible());
            surface->set_theme("headset", true);
            surface->context()->Update();
            CHECK(!doc->GetElementById("drive")->IsVisible());
            CHECK(doc->GetElementById("time")->IsVisible());
        }
    }
    SDL_DestroyRenderer(r);
    SDL_DestroySurface(target);
}

// The data model's values reach the document, and a change shows at the next update: the lap's time and label, the
// delta's sign and color, the units.
TEST(ui_hud_model_binds_the_check) {
    SDL_Surface* target = SDL_CreateSurface(1280, 720, SDL_PIXELFORMAT_ABGR8888);
    SDL_Renderer* r = SDL_CreateSoftwareRenderer(target);
    CHECK(r != nullptr);
    if (!r) return;
    {
        auto surface = ui::Surface::create(r, "binding", 1280, 720);
        ui::HudModel* model = surface ? surface->hud() : nullptr;
        CHECK(model != nullptr);
        if (!model) return;
        hud::Snapshot v = check_values();
        model->update(v);
        Rml::ElementDocument* doc = surface->show(ui::asset("hud/check/check.rml"));
        CHECK(doc != nullptr);
        if (!doc) return;
        const auto text = [&](const char* id) {
            surface->context()->Update();
            Rml::Element* e = doc->GetElementById(id);
            return e ? e->GetInnerRML() : std::string();
        };
        const auto shown = [&](const char* text_of) {
            surface->context()->Update();
            Rml::ElementList all;
            doc->QuerySelectorAll(all, "#lap .num");
            for (Rml::Element* n : all)
                if (n->IsVisible() && n->GetInnerRML() == text_of) return true;
            return false;
        };
        CHECK(text("time").find("1:12.348") == 0);
        CHECK(shown("LAP 4"));
        CHECK(text("speed") == "142");
        CHECK(text("gear") == "3");
        Rml::ElementList deltas;
        doc->QuerySelectorAll(deltas, ".delta");
        CHECK(deltas.size() == 1 && deltas[0]->IsClassSet("gain") && deltas[0]->GetInnerRML().find("\u22120.214") != std::string::npos);

        v.lap.out_lap = true, v.lap.number = 0, v.lap.time = 0, v.delta.known = false;
        model->update(v);
        CHECK(text("time").find("\u2013:\u2013\u2013.\u2013\u2013\u2013") == 0);
        CHECK(shown("OUT LAP") && !shown("LAP 0"));

        v.lap.out_lap = false, v.lap.number = 5, v.lap.time = 3.5, v.lap.valid = false, v.lap.invalid_reason = "wheels_off";
        v.delta.known = true, v.delta.seconds = 0.5;
        v.units.speed = "mph", v.car.gear = -1;
        model->update(v);
        CHECK(shown("INVALID"));
        CHECK(doc->GetElementById("time")->IsClassSet("invalid"));
        CHECK(deltas[0]->IsClassSet("loss") && !deltas[0]->IsClassSet("gain"));
        CHECK(text("speed") == "88");
        CHECK(text("gear") == "R");
    }
    SDL_DestroyRenderer(r);
    SDL_DestroySurface(target);
}
