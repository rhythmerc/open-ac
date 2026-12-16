// The headset's debug panel (src/app/headset_menu.h): every option it shows fits its column, on every page.
#include "test_framework.h"

#include "args_file.h"
#include "headset.h"
#include "headset_menu.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>

using namespace openac::app;

namespace {

// Each page drawn on the headset's panel canvas (1280x720), its options all shown; what was cut off printed.
std::vector<std::string> cut_off_on(HeadsetMenu::Tab tab, HeadsetMenu::Live live) {
    SDL_Surface* canvas = SDL_CreateSurface(1280, 720, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer* r = canvas ? SDL_CreateSoftwareRenderer(canvas) : nullptr;
    std::vector<std::string> cut{"no renderer"};
    if (r) {
        HeadsetMenu menu(r, DriveOptions{});
        menu.show(tab);
        for (int i = 0; i < 3; ++i) menu.draw(1280, 720, 1.0 / 72, {}, live, "", false); // (the first frames lay it out)
        cut = menu.cut_off();
    }
    for (const std::string& c : cut) std::printf("  cut off (page %d): %s\n", int(tab), c.c_str());
    if (r) SDL_DestroyRenderer(r);
    SDL_DestroySurface(canvas);
    return cut;
}

} // namespace

TEST(debug_panel_options_all_fit) {
    for (int t = 0; t < HeadsetMenu::kTabs; ++t) CHECK(cut_off_on(HeadsetMenu::Tab(t), HeadsetMenu::everything_shown()).empty());
    HeadsetMenu::Live half = HeadsetMenu::everything_shown(); // (half rate's own note)
    half.space_warp = false, half.half_rate = true;
    CHECK(cut_off_on(HeadsetMenu::Tab::Display, half).empty());
}

// The measure itself: a row wider than its column is caught.
TEST(debug_panel_cut_off_is_measured) {
    SDL_Surface* canvas = SDL_CreateSurface(1280, 720, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer* r = SDL_CreateSoftwareRenderer(canvas);
    CHECK(r != nullptr);
    if (!r) return;
    {
        HeadsetMenu menu(r, DriveOptions{});
        menu.show(HeadsetMenu::Tab::Display);
        HeadsetMenu::Live live = HeadsetMenu::everything_shown();
        for (int i = 0; i < 3; ++i) menu.draw(1280, 720, 1.0 / 72, {}, live, "", false);
        CHECK(menu.cut_off().empty());
        // Squeezed to a third of its width: the panel's columns can no longer hold their rows.
        for (int i = 0; i < 3; ++i) menu.draw(520, 720, 1.0 / 72, {}, live, "", false);
        CHECK(!menu.cut_off().empty());
    }
    SDL_DestroyRenderer(r);
    SDL_DestroySurface(canvas);
}

// The headset's settings in args.txt (src/app/args_file.h): TAA's sharpening kept, the least dynamic resolution 70% by default.
TEST(headset_args_keep_taa_sharpening) {
    const HeadsetOptions plain;
    CHECK(plain.taa_sharpen == 1 && plain.taa_sharpen_by_size && plain.dynamic_least == 70);
    const auto at = [](const std::vector<std::string>& l, const std::string& key) -> std::string {
        for (size_t i = 0; i + 1 < l.size(); ++i)
            if (l[i] == key) return l[i + 1];
        return "";
    };
    std::vector<std::string> lines = with_headset({"--xr", "--taa-sharpen", "0.3", "--taa-sharpen-fixed"}, plain);
    CHECK(at(lines, "--taa-sharpen") == "1" && at(lines, "--dynamic-least") == "70");
    CHECK(std::count(lines.begin(), lines.end(), "--taa-sharpen") == 1);
    CHECK(std::count(lines.begin(), lines.end(), "--taa-sharpen-fixed") == 0);
    HeadsetOptions fixed;
    fixed.taa_sharpen = 0.5f, fixed.taa_sharpen_by_size = false;
    lines = with_headset(lines, fixed);
    CHECK(at(lines, "--taa-sharpen") == "0.5" && std::count(lines.begin(), lines.end(), "--taa-sharpen-fixed") == 1);
}

// The pause screen's Sharpen in the headset is TAA's (RCAS): on, as it is by default (by size, at 1), or off.
TEST(headset_pause_sharpen_is_taa_sharpening) {
    HeadsetOptions o;
    const openac::launcher::PlayerSettings on = player_settings(o);
    CHECK(on.sharpen);
    openac::launcher::PlayerSettings off = on;
    off.sharpen = false;
    use_settings(o, on, off);
    CHECK(o.taa_sharpen == 0 && !player_settings(o).sharpen);
    o.taa_sharpen_by_size = false;
    use_settings(o, off, on);
    CHECK(o.taa_sharpen == 1 && o.taa_sharpen_by_size);
}
