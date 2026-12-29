// The launcher's library and session (openac/launcher), on small content folders made here.

#include "test_framework.h"

#include "openac/formats/ac/ac_text.h"
#include "openac/formats/ac/kn5.h"
#include "openac/formats/ac/kn5_write.h"
#include "openac/formats/ac/picture.h"
#include "openac/launcher/grid.h"
#include "openac/launcher/library.h"
#include "openac/launcher/online.h"
#include "openac/launcher/session.h"
#include "openac/ui/launcher_view.h"
#include "openac/ui/pictures.h"

#include "traffic_files.h"

#include "args_file.h"
#include "launcher_lobby.h"
#include "drive.h"

#include "base/file.h"
#include "formats/png_writer.h"

#include "openac_version.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>

using namespace openac;
using namespace openac::launcher;

namespace {

void put(const std::filesystem::path& file, const std::string& text) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

// Two cars (and an empty folder), a track of one layout and a track of two, two weathers.
std::string small_content(const std::string& name) {
    const std::filesystem::path c = gt3r::test::temp_dir(name) / "game" / "content";
    put(c / "cars/zeta/zeta.kn5", "");
    put(c / "cars/zeta/ui/ui_car.json",
        "\xEF\xBB\xBF{ \"name\" : \"Alpha Z\",\n \"brand\": \"Alpha\", \"description\": \"two\nlines, \\\"class\\\"\", \"class\":\"race\", \"tags\": [\"turbo\", \"#GTE-GT3\", \"#other\"],\n"
        "\"specs\": {\"bhp\": \"350+bhp\", \"torque\": \"--Nm\", \"weight\": \"1,495kg\"}}");
    put(c / "cars/zeta/skins/00_white/ui_skin.json", "{\"skinname\": \"\"}");
    put(c / "cars/zeta/skins/01_racing_blue/ui_skin.json", "{\"skinname\": \"Le Mans\"}");
    put(c / "cars/bare/bare.kn5", "");
    std::filesystem::create_directories(c / "cars/empty");
    put(c / "tracks/one/one.kn5", "");
    put(c / "tracks/one/data/surfaces.ini", "");
    put(c / "tracks/one/ui/ui_track.json", "{\"name\": \"One\", \"length\": \"3.602\", \"pitboxes\": \"18\", \"country\": \"U.S.A.\"}");
    put(c / "tracks/two/two.kn5", "");
    for (const char* l : {"gp", "indy"}) {
        put(c / "tracks/two" / l / "data/surfaces.ini", "");
        put(c / "tracks/two/ui" / l / "ui_track.json",
            std::string("{\"name\": \"B\xFChl Ring - ") + (l[0] == 'g' ? "GP" : "Indy") + "\", \"length\": 3908, \"country\": \"Germany\"}");
    }
    put(c / "weather/1_fog/weather.ini", "[LAUNCHER]\nNAME=Fog\n");
    put(c / "weather/3_clear/weather.ini", "[FOG]\nBLEND=1\n");
    return c.generic_string(); // (with '/', as the library joins its paths, on Windows too)
}

} // namespace

TEST(launcher_ui_texts) {
    CHECK(ac::ui_json_text("{\"a\": \"name\", \"name\": \" x \"}", "name") == "x"); // the key, not a value like it
    CHECK(ac::ui_json_text("{\"length\": 3908}", "length") == "3908");
    CHECK(ac::ui_json_text("{\"name\": \"B\xFChl\"}", "name") == "B\xC3\xBChl"); // Latin-1
    CHECK(ac::ui_json_text("{\"name\": \"B\xC3\xBChl\"}", "name") == "B\xC3\xBChl");
    CHECK(ac::ui_json_text("{\"name\": \"cut", "name").empty());
    CHECK(ac::ui_json_text("{\"name\": null}", "name").empty());
}

TEST(launcher_library) {
    const Library lib = read_library(small_content("launcher-library"));
    CHECK(lib.cars.size() == 2); // the empty folder left out
    CHECK(lib.cars[0].name == "Alpha Z" && lib.cars[0].id == "zeta" && lib.cars[0].brand == "Alpha" && lib.cars[0].kind == "Race");
    CHECK(lib.cars[0].bhp == 350 && lib.cars[0].weight == 1495 && lib.cars[0].group == "gte-gt3" && lib.cars[1].group.empty());
    CHECK((skin_ids(lib.car_folder("zeta")) == std::vector<std::string>{"00_white", "01_racing_blue"}));
    CHECK(lib.cars[0].picture == lib.car_folder("zeta") + "/skins/00_white/preview.jpg");
    CHECK(lib.cars[1].name == "bare" && lib.cars[1].bhp == 0 && lib.cars[1].picture.empty());
    const std::vector<Skin> skins = car_skins(lib.car_folder("zeta"));
    CHECK(skins.size() == 2 && skins[0].name == "White" && skins[1].name == "Le Mans" && skins[1].id == "01_racing_blue");

    CHECK(lib.tracks.size() == 2);
    const Track* one = lib.track("one");
    CHECK(one && one->name == "One" && one->country == "USA" && one->layouts.size() == 1);
    CHECK(one && one->layouts[0].id.empty() && one->layouts[0].name.empty() && one->layouts[0].length == 3602 && one->layouts[0].boxes == 18);
    const Track* two = lib.track("two");
    CHECK(two && two->name == "B\xC3\xBChl Ring" && two->layouts.size() == 2);
    CHECK(two && two->layouts[0].name == "GP" && two->layouts[1].name == "Indy" && two->layouts[0].length == 3908);
    CHECK(lib.weathers.size() == 2 && lib.weathers[0].name == "Fog" && lib.weathers[1].name == "Clear");
}

TEST(launcher_library_with_catalog) {
    // Steam's catalog: a car the library has (in another case), a car and a track it lacks, ui files alone.
    const std::filesystem::path k = gt3r::test::temp_dir("launcher-catalog") / "catalog";
    put(k / "cars/ZETA/ui/ui_car.json", "{\"name\": \"Alpha Z\"}");
    put(k / "cars/kappa/ui/ui_car.json", "{\"name\": \"Kappa\"}");
    put(k / "tracks/far/ui/ui_track.json", "{\"name\": \"Far\"}");
    std::filesystem::create_directories(k / "tracks/far/data");
    const Library catalog = read_library(k.generic_string(), "", false);
    CHECK(catalog.cars.size() == 2 && catalog.tracks.size() == 1);
    CHECK(read_library(k.generic_string()).cars.empty()); // (without models, left out as ever)

    const Library lib = with_catalog(read_library(small_content("launcher-catalog-content")), catalog, {{"cars/kappa", 120}, {"tracks/far", 380}});
    CHECK(lib.cars.size() == 3 && lib.tracks.size() == 3);
    const Car* kappa = lib.car("kappa");
    CHECK(kappa && !kappa->here && kappa->bytes == 120 && lib.car_folder("kappa") == k.generic_string() + "/cars/kappa");
    const Car* zeta = lib.car("zeta");
    CHECK(zeta && zeta->here && lib.car_folder("zeta") == lib.content + "/cars/zeta");
    const Track* far = lib.track("far");
    CHECK(far && !far->here && far->bytes == 380 && far->name == "Far");
}

TEST(launcher_track_names) {
    const auto shared = [](std::vector<std::string> n) { return shared_name(n); };
    CHECK(shared({"Brands Hatch - GP", "Brands Hatch - Indy"}) == "Brands Hatch");
    CHECK(shared({"Drag 1000m", "Drag 200m"}) == "Drag"); // whole words
    CHECK(shared({"Ring - GP", "Ring - GP (GT)", "Ring - Sprint"}) == "Ring");
    CHECK(shared({"ground (hill_05)", "ground (hill_10)"}) == "ground");
    CHECK(shared({"Highlands Drift", "Highlands"}) == "Highlands");
    CHECK(shared({"North", "South"}) == "North");
    CHECK(shared({"One - GP"}) == "One - GP");
    CHECK(layout_name("Ring - GP (GT)", "Ring") == "GP (GT)");
    CHECK(layout_name("ground (hill_05)", "ground") == "hill_05");
    CHECK(layout_name("Highlands", "Highlands") == "Highlands");
    CHECK(layout_name("South", "North") == "South");
}

TEST(launcher_content_folder) {
    const std::string c = small_content("launcher-folder"), game = std::filesystem::path(c).parent_path().string();
    CHECK(content_folder(game) == c);
    CHECK(content_folder(game + "/") == c);
    CHECK(content_folder(c) == c);
    CHECK(content_folder(c + "/cars").empty());
    CHECK(content_folder("").empty());
    int cars = 0, tracks = 0;
    count_content(c, cars, tracks);
    CHECK(cars == 2 && tracks == 2);
    const auto libs = steam_libraries("\"libraryfolders\"\n{\n\"0\"\n{\n\"path\"\t\t\"/home/x/Steam\"\n}\n\"1\"\n{\n\"path\"\t\"D:\\\\Games\"\n}\n}");
    CHECK(libs.size() == 2 && libs[0] == "/home/x/Steam" && libs[1] == "D:\\Games");
}

TEST(launcher_session) {
    const Library lib = read_library(small_content("launcher-session"));
    Session s;
    s.car = "gone", s.skin = "gone", s.track = "two", s.layout = "gone", s.weather = "gone", s.time = 1500, s.start = "?";
    settle(s, lib);
    CHECK(s.car == "zeta" && s.skin == "00_white" && s.track == "two" && s.layout == "gp");
    CHECK(s.weather == "3_clear" && s.time == Session::kLatest && s.start == "hotlap");
    s.folder = "/a \"b\"", s.time = 615, s.start = "pits", s.layout = "indy";
    const std::string file = (gt3r::test::temp_dir("launcher-session-file") / "session.json").string();
    CHECK(write_session(file, s));
    Session r = read_session(file);
    settle(r, lib);
    CHECK(r.folder == s.folder && r.car == s.car && r.skin == s.skin && r.track == s.track && r.layout == "indy");
    CHECK(r.time == 615 && clock(r.time) == "10:15" && r.start == "pits" && start_place(r.start) == "AC_PIT_0");
    CHECK(read_session(file + ".none").weather == "3_clear");
    CHECK(r.mode == "hotlap" && r.fill == "class" && r.chosen.empty() && r.strength == 95);
    s.mode = "race", s.laps = 12, s.opponents = 3, s.place = 2, s.strength = 81, s.fill = "chosen", s.chosen = {"bare", "gone"};
    CHECK(write_session(file, s));
    r = read_session(file);
    settle(r, lib);
    CHECK(r.mode == "race" && r.laps == 12 && r.opponents == 3 && r.place == 2 && r.strength == 81 && r.fill == "chosen" && r.chosen == s.chosen);
    CHECK(r.traffic_fill == "default" && r.traffic_density == "normal" && r.traffic_cars.empty());
    // Free roam: its traffic's density, the cars the content has.
    s.mode = "freeroam", s.traffic_fill = "chosen", s.traffic_cars = {"bare", "gone"}, s.traffic_density = "heavy";
    CHECK(write_session(file, s));
    r = read_session(file);
    settle(r, lib);
    CHECK(r.mode == "freeroam" && r.traffic_fill == "chosen" && r.traffic_density == "heavy");
    CHECK(r.traffic_cars == std::vector<std::string>{"bare"});
    s.traffic_density = "?";
    settle(s, lib);
    CHECK(s.traffic_density == "normal");
    s.traffic_density = "off";
    settle(s, lib);
    CHECK(s.traffic_density == "off");
    { // A session of a count of cars (before the density alone): none is off.
        const std::string old = file + ".count";
        const std::string text = R"({"mode": "freeroam", "traffic": 0, "traffic_density": "heavy"})";
        std::ofstream(old) << text;
        CHECK(read_session(old).traffic_density == "off");
    }
    // A session file the app may not write (on the Quest, one pushed over adb) is replaced: its folder is the app's.
    // (Windows replaces no read-only file: there it is the player's choice.)
    namespace fs = std::filesystem;
#if !defined(_WIN32)
    fs::permissions(file, fs::perms::owner_read | fs::perms::group_read | fs::perms::others_read);
#endif
    s.folder = "content://x/tree/primary%3ADocuments%2Fopen-ac";
    CHECK(write_session(file, s));
    CHECK(read_session(file).folder == s.folder && !fs::exists(file + ".new"));
    Session none;
    settle(none, Library{}); // nothing to choose from
    CHECK(none.car.empty() && none.track.empty() && none.weather.empty());
}

// The host's session as its lobby's settings, and a guest's session from them: the host's track, mode and conditions,
// the guest's own car; through the summary's JSON as the service gives it back.
// The traffic's cars (traffic_cars_of): only cars on the disk, never Steam's catalog's; the everyday few, else the
// player's own Street cars, else the car driven.
TEST(launcher_traffic_cars) {
    const auto car = [](const std::string& id, const std::string& name, const std::string& kind, bool here = true) {
        Car c;
        c.id = id, c.name = name, c.kind = kind, c.here = here;
        return c;
    };
    Session s;
    s.mode = "freeroam", s.car = "gt3";
    Library lib;
    // Steam's catalog lists the everyday cars, none downloaded; mod cars of the player's own.
    for (const char* k : {"ks_toyota_ae86", "ks_mazda_miata", "ks_toyota_gt86", "ks_nissan_370z"}) lib.cars.push_back(car(k, k, "Street", false));
    lib.cars.push_back(car("zz_van", "Van", "Street")), lib.cars.push_back(car("gt3", "GT3", "Race")), lib.cars.push_back(car("a_hatch", "Hatch", "Street"));
    CHECK(traffic_cars_of(s, lib) == (std::vector<std::string>{"a_hatch", "zz_van"})); // (by name)
    // An everyday one there: the everyday ones there.
    lib.cars[1].here = true;
    CHECK(traffic_cars_of(s, lib) == std::vector<std::string>{"ks_mazda_miata"});
    // Chosen: those there; none there, as if none were chosen.
    s.traffic_fill = "chosen", s.traffic_cars = {"ks_toyota_ae86", "gt3"};
    CHECK(traffic_cars_of(s, lib) == std::vector<std::string>{"gt3"});
    s.traffic_cars = {"ks_toyota_ae86"};
    CHECK(traffic_cars_of(s, lib) == std::vector<std::string>{"ks_mazda_miata"});
    // Race cars alone: the car driven.
    Library racing;
    racing.cars.push_back(car("gt3", "GT3", "Race")), racing.cars.push_back(car("lmp", "LMP", "Race"));
    CHECK(traffic_cars_of(s, racing) == std::vector<std::string>{"gt3"});
}

TEST(launcher_lobby_settings) {
    Session h;
    h.track = "two", h.layout = "indy", h.mode = "freeroam", h.weather_look = "enhanced", h.rain = 0.35f, h.clouds = 0.6f, h.fog_km = 2.7f;
    h.wind = 22.5f, h.storm = 0.4f, h.time = 17 * 60 + 15, h.time_speed = 60, h.traffic_density = "heavy";
    const openac::net::LobbySettings l = lobby_settings_of(h, 5, "Ours");
    CHECK(l.seats == 5 && l.mode == "free_roam" && l.track == "two" && l.layout == "indy" && l.name == "Ours");
    CHECK(l.extra["ver"].as_string() == OPENAC_VERSION); // (a guest on another open-ac does not join: docs/UPDATES.md)
    openac::json::Value summary = l.extra;
    summary.set("seats", openac::json::Value(5)), summary.set("mode", "free_roam"), summary.set("track", "two"), summary.set("layout", "indy");
    const openac::net::LobbySettings back = openac::net::lobby_settings(summary, "Ours");
    Session g;
    g.car = "mine", g.skin = "red", g.track = "one", g.mode = "hotlap";
    take_lobby_settings(g, back);
    CHECK(g.car == "mine" && g.skin == "red" && g.track == "two" && g.layout == "indy" && g.mode == "freeroam");
    CHECK(std::fabs(g.rain - 0.35f) < 1e-3f && std::fabs(g.clouds - 0.6f) < 1e-3f && std::fabs(g.fog_km - 2.7f) < 0.05f);
    CHECK(std::fabs(g.wind - 22.5f) < 0.05f && std::fabs(g.storm - 0.4f) < 1e-3f && g.time == h.time && g.time_speed == 60);
    CHECK(g.traffic_density == "heavy");
    CHECK(g.traffic_fill == "default");
    h.traffic_fill = "chosen", h.traffic_cars = {"ks_toyota_ae86", "ks_mazda_miata"};
    take_lobby_settings(g, lobby_settings_of(h, 4, ""));
    CHECK(g.traffic_fill == "chosen" && g.traffic_cars == h.traffic_cars);
    h.mode = "race", h.laps = 12, h.opponents = 6;
    Session r;
    take_lobby_settings(r, lobby_settings_of(h, 2, ""));
    CHECK(r.mode == "race" && r.laps == 12 && r.opponents == 6);
    // The most a lobby says (a layout, a race, Wait for ready) fits the service's 24 fields.
    CHECK(openac::net::settings_json(lobby_settings_of(h, 8, "Ours", true)).as_object().size() <= 24);
    h.mode = "freeroam";
    CHECK(openac::net::settings_json(lobby_settings_of(h, 8, "Ours", true)).as_object().size() <= 24);
}

TEST(launcher_grid) {
    Library lib;
    const auto car = [&](const char* id, const char* group, int bhp, const char* kind = "Street") {
        Car c;
        c.id = c.name = id, c.group = group, c.kind = kind, c.bhp = bhp, c.weight = 1000;
        lib.cars.push_back(c);
    };
    car("a", "gt", 500), car("b", "gt", 510), car("c", "gt", 490), car("d", "own", 200), car("e", "", 210), car("f", "", 260), car("g", "", 400);
    car("h", "", 200, "Race");
    using Ids = std::vector<std::string>;
    CHECK((race_class(lib, "b") == Ids{"a", "c", "b"})); // the nearest first, itself last; none too far
    CHECK((race_class(lib, "d") == Ids{"e", "d"})); // alone in its group: the nearest of its kind, and no other
    CHECK(race_class(lib, "none").empty());

    // A modified car still tagged as the stock one: not the slow cars of its class, but the nearest of its kind.
    {
        Library mods;
        const auto add = [&](const char* id, const char* group, int bhp, const char* kind = "Street") {
            Car c;
            c.id = c.name = id, c.group = group, c.kind = kind, c.bhp = bhp, c.weight = 1000;
            mods.cars.push_back(c);
        };
        add("stock", "small", 125), add("swap", "small", 240), add("tuned", "small", 222), add("quattro", "small", 235);
        add("sports1", "sports", 250), add("sports2", "sports", 230), add("sports3", "sports", 400), add("racer", "gt", 240, "Race");
        CHECK((race_class(mods, "swap") == Ids{"quattro", "sports1", "sports2", "tuned", "swap"}));
        // A full class is kept to itself, all of it that is near; others fill it up to seven, the nearest first.
        for (const char* id : {"g1", "g2", "g3", "g4", "g5", "g6", "g7", "g8", "g9"}) add(id, "gt3", 1000, "Race");
        add("r1", "other", 1000, "Race");
        CHECK((race_class(mods, "g1") == Ids{"g2", "g3", "g4", "g5", "g6", "g7", "g8", "g9", "g1"}));
        CHECK(race_class(mods, "r1").size() == 8);
        // Few near: the reach widens until there are two, never past a fifth.
        add("w1", "", 3000, "Proto"), add("w2", "", 2640, "Proto"), add("w3", "", 2530, "Proto"), add("w4", "", 2400, "Proto"), add("w5", "", 1600, "Proto");
        CHECK((race_class(mods, "w1") == Ids{"w2", "w3", "w1"}));
        CHECK((race_class(mods, "w5") == Ids{"w5"}));
        add("alone", "", 9000, "Proto");
        CHECK((race_class(mods, "alone") == Ids{"alone"}));
        // Its class counts across kinds; a car without figures races its whole class and is in no other's.
        add("c1", "hyper", 5000, "Street"), add("c2", "hyper", 5200, "Race"), add("unsaid", "hyper", 0, "Race");
        CHECK((race_class(mods, "c1") == Ids{"c2", "c1"}));
        CHECK((race_class(mods, "unsaid") == Ids{"c1", "c2", "unsaid"}));
    }

    const auto skins = [](const std::string& id) { return id == "c" ? Ids{} : Ids{"1", "2", "3"}; };
    Session s;
    s.car = "b", s.skin = "2", s.mode = "race", s.opponents = 4, s.place = 3, s.fill = "car";
    CHECK((race_grid(s, lib, skins) == std::vector<GridCar>{{"b", "3"}, {"b", "1"}, {"b", "2", true}, {"b", "2"}, {"b", "3"}}));
    s.fill = "class";
    CHECK((race_grid(s, lib, skins) == std::vector<GridCar>{{"a", "1"}, {"c", ""}, {"b", "2", true}, {"b", "3"}, {"a", "2"}}));
    s.fill = "chosen", s.chosen = {"d", "gone"}; // one not there any more, and those not chosen: the player's
    const std::vector<GridCar> chosen = race_grid(s, lib, skins);
    CHECK((chosen == std::vector<GridCar>{{"d", "1"}, {"b", "3"}, {"b", "2", true}, {"b", "1"}, {"b", "2"}}));
    CHECK(start_place(s, chosen) == "AC_START_2" && start_place(s, {}) == "AC_HOTLAP_START_0");

    CHECK(grid_places(-1, 18) == 18 && grid_places(24, 18) == 18 && grid_places(12, 0) == 12 && grid_places(0, 18) == 1 && grid_places(-1, 0) == 1);
    s.opponents = 11, s.place = 12;
    fit_grid(s, 4);
    CHECK(s.opponents == 3 && s.place == 4); // the last stays the last
    s.opponents = 11, s.place = 2;
    fit_grid(s, 18);
    CHECK(s.opponents == 11 && s.place == 2);
    fit_grid(s, 1);
    CHECK(s.opponents == 0 && s.place == 1 && race_grid(s, lib, skins).size() == 1);
}

TEST(launcher_picture_fitting) {
    // 4 x 2, its left half red and its right half clear.
    ac::Picture p;
    p.width = 4, p.height = 2;
    for (int i = 0; i < 8; ++i) p.rgba.push_back(i % 4 < 2 ? 0xFF0000FFu : 0x0000FF00u);
    ui::PictureWanted w;
    w.width = 2, w.height = 2;
    ui::Pixels c = ui::fit_picture(p, w); // covered: the middle 2 x 2
    CHECK(c.width == 2 && c.height == 2 && c.rgba[0] == 255 && c.rgba[3] == 255 && c.rgba[4] == 0 && c.rgba[5] == 0 && c.rgba[7] == 0);
    w.cover = false;
    c = ui::fit_picture(p, w); // inside: all of it, 2 x 1
    CHECK(c.width == 2 && c.height == 1 && c.rgba[0] == 255 && c.rgba[7] == 0);
    w.cover = true, w.width = 80, w.height = 40;
    c = ui::fit_picture(p, w); // never larger than the file
    CHECK(c.width == 4 && c.height == 2);
    w.screen = true, w.ground = {20, 27, 39};
    c = ui::fit_picture(p, w); // the ground where it is clear, opaque
    CHECK(c.rgba[12] == 20 && c.rgba[13] == 27 && c.rgba[14] == 39 && c.rgba[15] == 255 && c.rgba[0] == 255);

    const auto dir = gt3r::test::temp_dir("launcher-pictures");
    put(dir / "bad.png", "not a picture");
    const std::vector<gt3r::u8> png = gt3r::encode_png(4, 2, p.rgba);
    put(dir / "good.png", std::string(png.begin(), png.end()));
    ui::Pictures pictures;
    for (const char* name : {"good.png", "bad.png", "none.png"}) {
        ui::PictureWanted want;
        want.path = (dir / name).string(), want.width = 4, want.height = 2;
        std::shared_ptr<const ui::Pixels> got;
        for (int i = 0; i < 2000 && !got; ++i)
            if (got = pictures.get(want); !got) SDL_Delay(1);
        CHECK(got && (got->width == 4) == (std::string(name) == "good.png"));
    }
    CHECK(!pictures.reading() && pictures.arrivals() == 3);
}

namespace {

// The view at 1280 x 800, used as a player would: points are the window's.
struct Used {
    SDL_Surface* target = SDL_CreateSurface(1280, 800, SDL_PIXELFORMAT_ABGR8888);
    SDL_Renderer* r = SDL_CreateSoftwareRenderer(target);
    std::unique_ptr<ui::LauncherView> view;
    int drives = 0;
    std::string folder;
    std::vector<std::string> tracks_asked, retried; // CSP's configs

    explicit Used(const std::string& content, bool headset = false, float dp = 1, bool manager = false) {
        ui::LauncherView::Actions a;
        a.drive = [this] { ++drives; };
        a.use_folder = [this](const std::string& f) { folder = f; };
        a.configs_track = [this](const std::string& t) { tracks_asked.push_back(t); };
        a.configs_try_again = [this](const std::string& k) { retried.push_back(k); };
        view = ui::LauncherView::create(r, 1280, 800, dp, headset, a, manager);
        if (view) view->set_library(read_library(content), {}), settle();
    }
    ~Used() {
        view.reset();
        SDL_DestroyRenderer(r);
        SDL_DestroySurface(target);
    }
    void settle() {
        for (int i = 0; i < 3 || (view->reading() && i < 2000); ++i) {
            view->update(), view->render();
            if (i > 2) SDL_Delay(1);
        }
    }
    void click(float x, float y) {
        for (const Uint32 type : {SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_MOUSE_BUTTON_UP}) {
            SDL_Event e{};
            e.type = type, e.button.button = SDL_BUTTON_LEFT, e.button.x = x, e.button.y = y;
            view->event(e, 1);
        }
        settle();
    }
    void move(float x, float y) { // the pointer there, no button
        SDL_Event e{};
        e.type = SDL_EVENT_MOUSE_MOTION, e.motion.x = x, e.motion.y = y;
        view->event(e, 1);
        settle();
    }
    void finger(Uint32 type, float x, float y, int ms = 0) {
        SDL_Event e{};
        e.tfinger.timestamp = Uint64(ms) * 1'000'000;
        e.type = type, e.tfinger.fingerID = 1, e.tfinger.x = x / 1280, e.tfinger.y = y / 800;
        view->event(e, 1);
        view->update();
    }
    void type(const char* text) {
        SDL_Event e{};
        e.type = SDL_EVENT_TEXT_INPUT, e.text.text = text;
        view->event(e, 1);
        settle();
    }
};

} // namespace

TEST(launcher_used) {
    Used u(small_content("launcher-used"));
    CHECK(u.view != nullptr);
    if (!u.view) return;
    const Session& s = u.view->session();
    CHECK(u.view->screen() == ui::LauncherView::Screen::Car && s.car == "zeta" && s.skin == "00_white");
    u.click(118, 630); // the second skin, under the picture (no car is shown: no figures above)
    u.click(900, 260); // the second card
    CHECK(s.car == "bare" && s.skin.empty());
    u.click(680, 260); // the first again
    CHECK(s.car == "zeta" && s.skin == "00_white");
    u.click(680, 104), u.type("bare"); // the search: one card left, the first
    u.click(680, 260);
    CHECK(s.car == "bare");
    u.click(520, 725); // the session's bar: Track
    CHECK(u.view->screen() == ui::LauncherView::Screen::Track && s.track == "two");
    // The Layout stepper under the picture, round the track's layouts both ways.
    const std::string first = s.layout;
    u.click(507, 513); // its right arrow
    CHECK(s.layout != first && !s.layout.empty());
    u.click(507, 513);
    CHECK(s.layout == first);
    u.click(169, 513); // its left
    CHECK(s.layout != first);
    u.click(169, 513);
    CHECK(s.layout == first);
    // From one part of a card to the next (y 260: its words' top edge) is still the card.
    u.finger(SDL_EVENT_FINGER_DOWN, 900, 260), u.finger(SDL_EVENT_FINGER_UP, 901, 261);
    u.settle();
    CHECK(s.track == "one" && s.layout.empty());
    u.click(850, 725); // Mode
    CHECK(u.view->screen() == ui::LauncherView::Screen::Mode);
    u.click(455, 572); // the day's strip, near its end
    CHECK(s.time > 22 * 60 && s.time <= Session::kLatest && s.time % Session::kStep == 0);
    u.click(1135, 725); // Drive
    CHECK(u.drives == 1);
    CHECK(u.view->grid().empty());
    u.view->set_notice("Why not");
    u.click(1190, 36); // Content folder
    CHECK(u.view->screen() == ui::LauncherView::Screen::Folder);
    u.view->set_folder("/nowhere"), u.settle();
    for (float y = 400; y < 700; y += 20) u.click(130, y);
    CHECK(u.folder.empty()); // nothing to use there
    const std::string other = small_content("launcher-used-other");
    u.view->set_folder(std::filesystem::path(other).parent_path().string()), u.settle();
    for (float y = 400; y < 700; y += 20) u.click(130, y);
    CHECK(u.folder == other);
    u.view->set_library({}, {}), u.settle(); // nothing to drive: where is it?
    CHECK(u.view->screen() == ui::LauncherView::Screen::Folder);
}

// Online (docs/LAUNCHER.md "Online"): the host opens a lobby with its session's settings and starts it once someone is in;
// a guest types a code, joins, takes the host's track and mode (locked), keeps its car, and has its own session back on
// leaving.
TEST(launcher_online) {
    using Screen = ui::LauncherView::Screen;
    using Lobby = ui::LauncherView::Lobby;
    Used u(small_content("launcher-online"));
    CHECK(u.view != nullptr);
    if (!u.view) return;
    std::vector<std::string> asked;
    std::optional<openac::net::LobbySettings> opened;
    std::string joined;
    // (the view's actions are given when it is made: a second view with these)
    ui::LauncherView::Actions a;
    a.open_lobby = [&](const openac::net::LobbySettings& s) { asked.push_back("open"), opened = s; };
    a.start_lobby = [&] { asked.push_back("start"); };
    a.join_lobby = [&](const std::string& code) { asked.push_back("join"), joined = code; };
    a.end_lobby = [&] { asked.push_back("end"); };
    std::optional<openac::net::LobbySettings> sent;
    a.lobby_settings = [&](const openac::net::LobbySettings& st) { sent = st; };
    std::vector<openac::net::PlayerStatus> statuses;
    a.lobby_status = [&](const openac::net::PlayerStatus& st) { statuses.push_back(st); };
    a.join_drive = [&] { asked.push_back("join_drive"); };
    u.view.reset(), u.view = ui::LauncherView::create(u.r, 1280, 800, 1, false, a, false);
    CHECK(u.view != nullptr);
    if (!u.view) return;
    u.view->set_library(read_library(small_content("launcher-online")), {}), u.settle();
    Lobby none;
    none.players = {{"Me", "", false, true}};
    u.view->set_lobby(none);
    const Session& s = u.view->session();
    const std::string own_track = s.track, own_car = s.car;

    u.view->go_online("host"), u.settle();
    CHECK(u.view->screen() == Screen::Lobby && u.view->online() == "host");
    CHECK(s.mode == "freeroam"); // (no hot laps together)
    u.click(1135, 725); // Open lobby
    CHECK(asked.size() == 1 && asked[0] == "open" && opened && opened->track == own_track && opened->mode == "free_roam");
    CHECK(opened && opened->name == "Me's lobby");
    Lobby l;
    l.state = Lobby::State::Open, l.host = true, l.code = "K7MQ2D", l.settings = *opened, l.players = {{"Me", "", true, true}};
    u.view->set_lobby(l), u.settle();
    u.click(1135, 725); // Start, alone: not yet
    CHECK(asked.size() == 1);
    l.players.push_back({"Them", "", false, false});
    u.view->set_lobby(l), u.settle();
    // Wait for ready, by its stepper's arrows: Start waits for Them, not ready.
    u.click(1197, 360);
    CHECK(sent && openac::launcher::lobby_waits(*sent));
    u.click(1135, 725);
    CHECK(asked.size() == 1);
    u.click(1063, 360); // (back off)
    CHECK(sent && !openac::launcher::lobby_waits(*sent));
    u.click(1135, 725);
    CHECK(asked.size() == 2 && asked[1] == "start");
    // The host's own status: in the lobby, never "ready" (a guest's word).
    CHECK(!statuses.empty() && statuses.back().where == "lobby" && !statuses.back().ready);
    u.view->go_online("solo"), u.settle(); // (not while in a lobby)
    CHECK(u.view->online() == "host");
    u.view->set_lobby(none), u.settle(); // closed
    asked.clear();

    sent.reset();
    u.view->go_online("join"), u.settle();
    CHECK(u.view->screen() == Screen::Join);
    for (const SDL_Keycode k : {SDLK_K, SDLK_7, SDLK_M, SDLK_Q, SDLK_2, SDLK_D, SDLK_RETURN}) {
        SDL_Event e{};
        e.type = SDL_EVENT_KEY_DOWN, e.key.key = k;
        u.view->event(e, 1);
    }
    u.settle();
    CHECK(asked.size() == 1 && asked[0] == "join" && joined == "K7MQ2D");
    Session host_session = s;
    host_session.track = own_track == "one" ? "two" : "one", host_session.mode = "race", host_session.laps = 7;
    l = {}, l.state = Lobby::State::Joined, l.code = "K7MQ2D", l.settings = launcher::lobby_settings_of(host_session, 4, "Their lobby");
    l.players = {{"Them", "", true, false}, {"Me", "", false, true}};
    u.view->set_lobby(l), u.settle();
    CHECK(u.view->screen() == Screen::Lobby);
    CHECK(s.track == host_session.track && s.mode == "race" && s.laps == 7 && s.car == own_car);
    // Ours to the others: in the lobby, not ready, our car; Ready said once pressed.
    CHECK(!statuses.empty() && statuses.back().where == "lobby" && !statuses.back().ready && statuses.back().car == own_car);
    u.click(1135, 725); // Ready
    CHECK(statuses.back().ready);
    u.click(1135, 725); // Not ready
    CHECK(!statuses.back().ready);
    // The others driving without us (a free roam's): Join drive.
    l.settings.mode = "free_roam", l.state = Lobby::State::Playing;
    u.view->set_lobby(l), u.settle();
    u.click(1135, 725);
    CHECK(asked.back() == "join_drive");
    u.click(850, 725); // Mode: locked
    const std::string mode = s.mode;
    u.view->show(Screen::Mode), u.settle();
    u.click(330, 104); // a mode card: nothing changes
    CHECK(s.mode == mode);
    CHECK(!sent); // (a guest sends none)
    u.view->set_lobby(none), u.settle(); // left
    CHECK(s.track == own_track && s.car == own_car);
}

// The launcher's lobby through the service (OPENAC_TEST_LOBBY_URL; one run locally: rhythmerc/lobby-service,
// `XELEENET_TOKEN_KEY=dev xeleenet -stun 127.0.0.1:3478`): opened by a host, joined by its code, the host's settings
// changed and seen by the guest, then started: both handed their drive's arguments, the lobby handed over.
TEST(launcher_lobby_through_the_service) {
    using Lobby = ui::LauncherView::Lobby;
    const char* url = std::getenv("OPENAC_TEST_LOBBY_URL");
    if (!url || !*url) SKIP("no lobby service (OPENAC_TEST_LOBBY_URL)");
    // Each player's key in a file, as an install's (back from a drive, the same player); the host's return file beside.
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "openac-test-launcher-lobby";
    std::filesystem::remove_all(dir), std::filesystem::create_directories(dir);
    const std::string key = (dir / "identity.key").string(), back_file = (dir / "lobby-return.json").string();
    auto host = std::make_unique<app::LauncherLobby>(url, "HOST", key);
    app::LauncherLobby guest(url, "GUEST", (dir / "guest.key").string());
    host->keep_return_in(back_file);
    const auto until = [&](const std::function<bool()>& done, int seconds) {
        for (int i = 0; i < seconds * 100 && !done(); ++i) {
            if (host) host->poll();
            guest.poll(), SDL_Delay(10);
        }
        return done();
    };
    Session s;
    s.track = "one", s.mode = "freeroam", s.time = 600;
    host->open(lobby_settings_of(s, 4, "Tests"));
    CHECK(host->lobby().state == Lobby::State::Opening);
    CHECK(until([&] { return host->lobby().state == Lobby::State::Open; }, 10));
    const std::string code = host->lobby().code;
    CHECK(code.size() == 6);
    guest.join(code);
    CHECK(until([&] { return guest.lobby().state == Lobby::State::Joined && host->lobby().players.size() == 2; }, 15));
    CHECK(guest.lobby().settings.track == "one" && guest.lobby().settings.name == "Tests" && guest.lobby().players.size() == 2);
    CHECK(guest.lobby().settings.extra["ver"].as_string() == OPENAC_VERSION); // (the host's version, through the service)
    CHECK(host->lobby().players.size() == 2 && host->lobby().players[0].you && host->lobby().players[1].name == "GUEST");
    s.track = "two", s.time = 900;
    host->set_settings(lobby_settings_of(s, 4, "Tests", true));
    CHECK(until([&] { return guest.lobby().settings.track == "two"; }, 10)); // (a guest looks every 3 s)
    CHECK(lobby_waits(guest.lobby().settings));
    Session g;
    take_lobby_settings(g, guest.lobby().settings);
    CHECK(g.time == 900);
    // What each says of itself: the guest ready in its car, the host told at once; the host's car to the guest.
    net::PlayerStatus ready;
    ready.said = true, ready.ready = true, ready.car = "car_b", ready.car_name = "Car B";
    guest.set_status(ready);
    net::PlayerStatus host_car;
    host_car.said = true, host_car.car = "car_a", host_car.car_name = "Car A";
    host->set_status(host_car);
    CHECK(until([&] {
        const auto& h = host->lobby().players;
        const auto& gp = guest.lobby().players;
        return h.size() == 2 && h[1].status.ready && h[1].status.car == "car_b" && gp.size() == 2 && gp[0].status.car_name == "Car A";
    }, 10));
    std::vector<std::string> host_args, guest_args;
    const auto started = [&] {
        host_args.clear(), guest_args.clear();
        return until([&] {
            if (host_args.empty()) host_args = host->take_drive_args();
            if (guest_args.empty()) guest_args = guest.take_drive_args();
            return !host_args.empty() && !guest_args.empty();
        }, 10);
    };
    host->start();
    CHECK(started());
    CHECK(host_args.size() >= 6 && host_args[0] == "--host" && host_args[1] == "--lobby-id" && host_args[3] == code);
    CHECK(guest_args.size() >= 2 && guest_args[0] == "--join" && guest_args[1] == code);
    CHECK(std::find(guest_args.begin(), guest_args.end(), "GUEST") != guest_args.end());
    CHECK(std::filesystem::exists(back_file)); // (kept while it drives)
    // Back from the drive (none ran here): the host's lobby taken back, open again; the guest in it again, not ready.
    host->drive_ended(), guest.drive_ended();
    CHECK(until([&] { return host->lobby().state == Lobby::State::Open && guest.lobby().state == Lobby::State::Joined; }, 20));
    CHECK(host->lobby().code == code && guest.lobby().code == code && host->lobby().players.size() == 2);
    // Started again; the guest back from its drive while the host's goes on: Join drive takes it in again.
    host->start();
    CHECK(started());
    guest.drive_ended();
    CHECK(until([&] { return guest.lobby().state == Lobby::State::Playing; }, 20));
    CHECK(guest.take_drive_args().empty()); // (not before it asks)
    guest.join_drive();
    guest_args = guest.take_drive_args();
    CHECK(guest_args.size() >= 2 && guest_args[0] == "--join" && guest_args[1] == code);
    // A launcher that wasn't there while the host drove (the Quest's): back into the lobby from the file.
    host.reset();
    auto again = std::make_unique<app::LauncherLobby>(url, "HOST", key);
    again->keep_return_in(back_file);
    CHECK(again->come_back());
    CHECK(until([&] { again->poll(); return again->lobby().state == Lobby::State::Open; }, 20));
    CHECK(again->lobby().code == code);
    again->end();
    CHECK(!std::filesystem::exists(back_file));
    // A code nobody has.
    app::LauncherLobby lost(url, "LOST", "");
    lost.join("ZZZZZZ");
    CHECK(until([&] { lost.poll(); return lost.lobby().state == Lobby::State::Failed; }, 10));
    CHECK(lost.lobby().error == "No lobby with that code");
    again.reset();
    std::filesystem::remove_all(dir);
}

// open-ac-manager: the Headset screen with a library, the folder's without; Content folder there and back.
TEST(launcher_as_manager) {
    using Screen = ui::LauncherView::Screen;
    Used u(small_content("launcher-manager"), false, 1, true);
    CHECK(u.view != nullptr);
    if (!u.view) return;
    CHECK(u.view->screen() == Screen::Headset);
    u.view->set_headset({}, true), u.settle(); // none plugged in
    CHECK(u.view->screen() == Screen::Headset);
    u.click(1190, 36); // Content folder
    CHECK(u.view->screen() == Screen::Folder);
    u.click(1200, 36); // the header's Headset, back
    CHECK(u.view->screen() == Screen::Headset);
    u.view->set_library({}, {}), u.settle(); // nothing to send: where is it?
    CHECK(u.view->screen() == Screen::Folder);
}

// The headset's folder chosen and empty; its cars there without Assetto Corsa's base files, and their arrival.
TEST(launcher_waits_for_csp_configs) {
    Used u(small_content("launcher-csp"));
    CHECK(u.view != nullptr);
    if (!u.view) return;
    using Job = configs::Service::Job;
    const std::string track = u.view->session().track;
    // The first set coming: Drive waits, and the chosen track's extras are asked for.
    configs::Service::Snapshot c;
    c.queue.push_back({"configs", 4'400'000, 1'000'000, 885, 200, Job::State::Going, ""});
    u.view->set_configs(c), u.settle();
    CHECK(!u.view->can_drive());
    CHECK(u.tracks_asked == std::vector<std::string>{track});
    // The hint shows only while Drive is highlighted: unhighlighted, its link is not there to press.
    u.move(600, 300), u.click(1028, 638);
    CHECK(!u.view->can_drive());
    // Highlighted, up onto the hint (its padding keeps the highlight on the way), Drive without them.
    u.move(1135, 725), u.move(1028, 660), u.move(1028, 638), u.click(1028, 638);
    CHECK(u.view->can_drive());
    // Arrived; then the track's extras coming: it waits again until they are there.
    c.queue.clear(), c.commit = "c1", c.set = configs::Service::Set::Current;
    c.queue.push_back({"tracks/" + track, 31'000'000, 0, 3, 0, Job::State::Waiting, ""});
    u.view->set_configs(c), u.settle();
    CHECK(u.view->can_drive()); // (still without them: the same car and track)
    u.click(520, 725), u.click(900, 260); // another track
    CHECK(u.view->session().track != track && u.tracks_asked.size() == 2);
    u.click(680, 260); // back to the first: asked again, and waited for
    CHECK(u.view->session().track == track && u.tracks_asked.size() == 3);
    // Failed: Drive goes, and Try again asks for them again.
    c.queue[0].state = Job::State::Failed, c.queue[0].why = "no answer";
    u.view->set_configs(c), u.settle();
    CHECK(u.view->can_drive());
    c.queue.clear();
    u.view->set_configs(c), u.settle();
    CHECK(u.view->can_drive());
}

TEST(launcher_headset_setup) {
    const std::string content = small_content("launcher-setup");
    Used u(content, true);
    CHECK(u.view != nullptr);
    if (!u.view) return;
    using Screen = ui::LauncherView::Screen;
    CHECK(u.view->screen() == Screen::Car); // (the base files there unless told)
    Session kept;
    kept.folder = content;
    u.view->set_library({}, kept), u.settle();
    CHECK(u.view->screen() == Screen::Empty); // a folder kept with nothing in it
    u.view->set_library({}, {}), u.settle();
    CHECK(u.view->screen() == Screen::Folder); // none kept
    u.view->set_base_files(false);
    u.view->set_library(read_library(content), kept), u.settle();
    CHECK(u.view->screen() == Screen::GameFiles);
    u.view->show(Screen::Car), u.settle();
    u.click(1180, 735); // Drive's place: Finish on your PC
    CHECK(u.drives == 0 && u.view->screen() == Screen::GameFiles);
    u.view->set_base_files(true), u.settle(); // they arrived
    CHECK(u.view->screen() == Screen::Car);
    u.click(1180, 735);
    CHECK(u.drives == 1);
}

// A new player on the headset (docs/LAUNCHER.md "First start on the headset"): the folder first, then Steam or a PC for
// the game's files, not asked for when they are there.
TEST(launcher_setup_order) {
    using Account = openac::steam::Service::Account;
    using Screen = ui::LauncherView::Screen;
    const std::string content = small_content("launcher-order");
    Used u(content, true);
    if (!u.view) return;
    int sign_ins = 0, stops = 0, looks = 0;
    ui::LauncherView::Actions a;
    a.sign_in = [&] { ++sign_ins; };
    a.stop_signing_in = [&] { ++stops; };
    a.look_again = [&] { ++looks; };
    Session chosen;
    chosen.folder = content;
    openac::steam::Service::Snapshot out, signing;
    signing.account = Account::SigningIn;
    const auto start = [&](bool base) {
        u.view.reset(), u.view = ui::LauncherView::create(u.r, 1280, 800, 1, true, a, false);
        u.view->set_base_files(base), u.view->set_library({}, {});
        u.view->set_steam(out, {}, 0), u.settle();
        sign_ins = stops = looks = 0;
    };
    // Without the game's files: the folder, then the sign-in with its code asked for, whatever the folder holds.
    for (const bool empty : {true, false}) {
        start(false);
        CHECK(u.view->screen() == Screen::Folder && sign_ins == 0);
        u.view->set_library(empty ? Library{} : read_library(content), chosen), u.settle();
        CHECK(u.view->screen() == Screen::SignIn && sign_ins == 1);
        // From a PC instead: what it has to send, the folder not asked for again.
        u.view->set_steam(signing, {}, 0), u.settle();
        u.click(260, 584); // Transfer files from a PC
        CHECK(u.view->screen() == (empty ? Screen::Empty : Screen::GameFiles) && stops == 1);
        // Look again (the files put there by hand): still without them, the same screen.
        u.view->set_library(empty ? Library{} : read_library(content), chosen), u.settle();
        CHECK(u.view->screen() == (empty ? Screen::Empty : Screen::GameFiles));
    }
    // They arrive while the code is up: it is given up.
    start(false);
    u.view->set_library(read_library(content), chosen);
    u.view->set_steam(signing, {}, 0), u.settle();
    CHECK(u.view->screen() == Screen::SignIn);
    u.view->set_base_files(true), u.settle();
    CHECK(u.view->screen() == Screen::Car && stops == 1);
    // There from the start: no sign-in, with cars and tracks or without.
    start(true);
    CHECK(u.view->screen() == Screen::Folder);
    u.view->set_library(read_library(content), chosen), u.settle();
    CHECK(u.view->screen() == Screen::Car && sign_ins == 0);
    start(true);
    u.view->set_library({}, chosen), u.settle();
    CHECK(u.view->screen() == Screen::Empty && sign_ins == 0);
}

TEST(launcher_race_used) {
    Used u(small_content("launcher-race"));
    if (!u.view) return;
    const Session& s = u.view->session();
    const auto& grid = u.view->grid();
    u.click(520, 725), u.click(900, 260), u.click(850, 725); // the track of 18 pit boxes, then Mode
    u.click(310, 118);                                       // Race
    CHECK(s.mode == "race" && grid.size() == 12 && grid.back().player && grid.back().car == "zeta");
    CHECK(start_place(s, grid) == "AC_START_11");
    u.click(771, 212); // a lap more
    CHECK(s.laps == 6);
    u.click(907, 212); // an opponent more: the last stays the last
    CHECK(s.opponents == 12 && grid.size() == 13 && grid.back().player);
    u.click(1211, 212), u.click(1077, 212), u.click(1077, 212); // strength: 95% and a point more, then two less
    CHECK(s.strength == 94 && s.opponents == 12);
    u.click(790, 323); // the third place: you start there
    CHECK(s.place == 3 && grid[2].player && grid.size() == 13 && !grid.back().player);
    u.click(905, 127); // Same car
    CHECK(s.fill == "car" && grid[0].car == "zeta" && grid[0].skin == "01_racing_blue" && grid[1].skin == "00_white");
    u.click(1153, 127); // Choose cars: from the grid as it stood
    CHECK(s.fill == "chosen" && s.chosen.size() == 12 && grid[4].car == "zeta");
    u.click(790, 375); // the fifth place, then the second car of the list
    u.click(1060, 180);
    CHECK(s.chosen[3] == "bare" && grid[4].car == "bare" && grid[2].player);
    u.click(125, 118); // Hot lap
    CHECK(s.mode == "hotlap" && grid.empty() && start_place(s, grid) == "AC_HOTLAP_START_0");
    u.click(494, 118); // Free roam: no lanes on this layout, so no traffic to set
    CHECK(s.mode == "freeroam" && grid.empty() && s.traffic_density == "normal");
    u.click(1115, 534); // the panel is the hot lap's places to start instead: Grid
    CHECK(s.start == "grid" && start_place(s, grid) == "AC_START_0");
    u.click(1135, 725); // Drive
    CHECK(u.drives == 1);
}

// The Mode screen's left side: the mode's cards, the weather (Vanilla | Enhanced, its rulers) and the time of day.
TEST(launcher_mode_weather_used) {
    Used u(small_content("launcher-mode-weather"));
    if (!u.view) return;
    const Session& s = u.view->session();
    u.click(850, 725); // Mode
    CHECK(u.view->screen() == ui::LauncherView::Screen::Mode && s.mode == "hotlap" && s.weather_look == "enhanced");
    // Each card chooses its mode, anywhere on it (its name, its line).
    u.click(310, 131);
    CHECK(s.mode == "race");
    u.click(540, 106);
    CHECK(s.mode == "freeroam");
    u.click(60, 131);
    CHECK(s.mode == "hotlap");
    // The Enhanced weather's rulers: rain near the far end (100 is a downpour, 0.7), the clouds then held overcast.
    u.click(455, 268);
    CHECK(s.rain > 0.6f && s.rain <= Session::kMostRain && s.clouds == 0.35f);
    // A storm in the clouds' place while it rains: halfway, 50%.
    u.click(197 + 0.5f * (462 - 197), 332);
    CHECK(s.clouds == 0.35f && s.storm > 0.47f && s.storm < 0.53f);
    u.click(197, 268); // no rain: the clouds' own again, and their ruler
    CHECK(s.rain == 0);
    u.click(330, 332);
    CHECK(s.clouds > 0.45f && s.clouds < 0.55f);
    // The fog snaps to the game's visibilities near them: Light Fog's 2.7 km.
    u.click(197 + 0.469f * (462 - 197), 384);
    CHECK(s.fog_km == 2.7f);
    // The wind near the ground, halfway along its ruler: 30 km/h.
    u.click(197 + 0.5f * (462 - 197), 436);
    CHECK(s.wind >= 28 && s.wind <= 32);
    // The clock's pace: Still, 1x, 10x, 60x, 600x.
    u.click(383, 629);
    CHECK(s.time_speed == 60);
    u.click(445, 629);
    CHECK(s.time_speed == 600);
    u.click(219, 629);
    CHECK(s.time_speed == 0);
    // Vanilla: the game's weathers by name, in their rows; Enhanced again.
    u.click(425, 214);
    CHECK(s.weather_look == "vanilla");
    u.click(110, 270); // the first row's first: the fog
    CHECK(s.weather == "1_fog");
    u.click(534, 214);
    CHECK(s.weather_look == "enhanced" && s.weather == "1_fog");
    u.click(1135, 725); // Drive
    CHECK(u.drives == 1);
}

// The Mode screen in each of its states fits: on the headset's panel (1024 x 640 dp, its header shown, as Steam always
// is there) with room for the Quest's wider text and some to spare under its left side; on a PC's window as it is.
TEST(launcher_mode_fits) {
    const std::string content = small_content("launcher-mode-fits");
    std::filesystem::remove_all(content + "/weather");
    // The game's weathers' names, its longest sky's three in a row.
    const char* const weathers[][2] = {{"1_heavy_fog", "Heavy Fog"}, {"2_light_fog", "Light Fog"}, {"3_clear", "Clear"}, {"4_mid_clear", "Mid Clear"},
                                       {"5_light_clouds", "Light Clouds"}, {"6_mid_clouds", "Mid Clouds"}, {"7_heavy_clouds", "Heavy Clouds"}};
    for (const auto& [id, name] : weathers) put(std::filesystem::path(content) / "weather" / id / "weather.ini", std::string("[LAUNCHER]\nNAME=") + name + "\n");
    // Traffic lanes on One; none on Two's GP, the racing line alone on its Indy.
    const gt3r::Bytes aip = traffic_files::zip_of({{"fast_lane1.ai", traffic_files::lane_file(40)}}, false);
    put(std::filesystem::path(content) / "tracks/one/ai/fast_lane.aip", std::string(aip.begin(), aip.end()));
    const gt3r::Bytes line = traffic_files::racing_line(40);
    put(std::filesystem::path(content) / "tracks/two/indy/ai/fast_lane.ai", std::string(line.begin(), line.end()));
    Session vanilla;
    vanilla.car = "zeta", vanilla.track = "one", vanilla.weather_look = "vanilla", vanilla.weather = "7_heavy_clouds", vanilla.time = 21 * 60 + 30;
    Session raining = vanilla, dry = vanilla, race = vanilla, roam = vanilla, lanes = vanilla, alone = vanilla;
    raining.weather_look = "enhanced", raining.rain = 0.5f, raining.storm = 1, raining.fog_km = 2.7f, raining.time_speed = 600;
    dry.weather_look = "enhanced", dry.clouds = 1, dry.fog_km = 12;
    race.mode = "race", race.time_speed = 60;
    roam.mode = "freeroam", roam.track = "two", roam.layout = "gp";
    lanes.mode = "freeroam", lanes.weather_look = "enhanced", lanes.traffic_density = "heavy";
    alone.mode = "freeroam", alone.track = "two", alone.layout = "indy";
    steam::Service::Snapshot steam;
    steam.account = steam::Service::Account::SignedIn, steam.name = "racer_one";
    for (const bool headset : {true, false}) {
        Used u(content, headset, headset ? 1.25f : 1);
        if (!u.view) return;
        if (headset) u.view->set_steam(steam, {}, 0);
        for (const Session& s : {vanilla, raining, dry, race, roam, lanes, alone}) {
            u.view->set_library(read_library(content), s), u.view->show(ui::LauncherView::Screen::Mode), u.settle();
            using V = ui::LauncherView;
            const std::vector<std::string> cut = headset ? u.view->cut_off(V::kWiderText, V::kSpare) : u.view->cut_off();
            for (const std::string& c : cut) std::printf("  %s, %s %s: %s\n", headset ? "panel" : "PC", s.mode.c_str(), s.weather_look.c_str(), c.c_str());
            CHECK(cut.empty());
        }
    }
    // The measure itself: on a smaller panel (800 x 500 dp) the left side no longer fits.
    Used narrow(content, true, 1.6f);
    if (!narrow.view) return;
    narrow.view->set_library(read_library(content), vanilla), narrow.view->show(ui::LauncherView::Screen::Mode), narrow.settle();
    CHECK(!narrow.view->cut_off().empty());
}

TEST(launcher_weather_session) {
    const Library lib = read_library(small_content("launcher-weather-session"));
    Session s;
    s.weather_look = "?", s.rain = 2, s.clouds = -1, s.fog_km = 40, s.time_speed = 7;
    settle(s, lib);
    CHECK(s.weather_look == "enhanced" && s.rain == Session::kMostRain && s.clouds == 0 && s.fog_km == 12 && s.time_speed == 0);
    s.weather_look = "vanilla", s.rain = 0.5f, s.clouds = 0.45f, s.fog_km = 2.7f, s.time_speed = 60;
    const std::string file = (gt3r::test::temp_dir("launcher-weather-session-file") / "session.json").string();
    CHECK(write_session(file, s));
    Session r = read_session(file);
    settle(r, lib);
    CHECK(r.weather_look == "vanilla" && r.rain == 0.5f && r.clouds == 0.45f && r.fog_km == 2.7f && r.time_speed == 60);
    CHECK(read_session(file + ".none").weather_look == "enhanced");
    // The bar's line, as the screen has it.
    s.weather_look = "enhanced", s.time = 22 * 60 + 30;
    CHECK(weather_line(s, "Clear") == "Rain 71%, fog 2.7 km, 22:30, 60\xC3\x97");
    s.rain = 0, s.time_speed = 0;
    CHECK(weather_line(s, "Clear") == "Clouds 45%, fog 2.7 km, 22:30");
    s.fog_km = 8;
    CHECK(weather_line(s, "Clear") == "Clouds 45%, 22:30");
    s.weather_look = "vanilla";
    CHECK(weather_line(s, "Clear") == "Clear, 22:30");
    // The fog's ruler: even in the logarithm, the game's visibilities taken near theirs, kilometres as shown.
    CHECK(fog_on_ruler(0) == 12 && fog_on_ruler(100) == 0.5f && std::fabs(fog_ruler(0.5f) - 100) < 1e-3f && fog_ruler(12) == 0);
    for (const float km : {8.0f, 2.7f, 0.9f}) CHECK(fog_on_ruler(int(std::lround(fog_ruler(km)))) == km);
    CHECK(kilometres_shown(12) == "12" && kilometres_shown(8) == "8" && kilometres_shown(2.7f) == "2.7" && kilometres_shown(0.94f) == "0.9");
    CHECK(pace_shown(0) == "Still" && pace_shown(600) == "600\xC3\x97");
}

// The headset's pointer is a finger that is never quite still.
TEST(launcher_press_or_scroll) {
    const std::string content = small_content("launcher-press");
    for (int i = 10; i < 50; ++i) {
        const std::string id = "car" + std::to_string(i);
        put(std::filesystem::path(content) / "cars" / id / (id + ".kn5"), "");
    }
    Used u(content);
    if (!u.view) return;
    const Session& s = u.view->session();
    const auto press = [&](std::vector<SDL_FPoint> to, int step) {
        int ms = 1000;
        u.finger(SDL_EVENT_FINGER_DOWN, to.front().x, to.front().y, ms);
        for (const SDL_FPoint& p : to) u.finger(SDL_EVENT_FINGER_MOTION, p.x, p.y, ms += step);
        u.finger(SDL_EVENT_FINGER_UP, to.back().x, to.back().y, ms + step);
        u.settle();
        // Until a scroll's glide ends (RmlUi's, on the real clock: a press during it only stops it).
        for (int i = 0; i < 400 && u.view->update(); ++i) SDL_Delay(5);
    };
    press({{900, 260}}, 20);
    const std::string there = s.car;
    press({{680, 260}}, 20);
    const std::string first = s.car;
    CHECK(there != first);
    press({{900, 260}, {903, 280}, {898, 268}}, 40); // a jolt as the trigger is pulled
    CHECK(s.car == there);
    press({{680, 260}}, 20);
    CHECK(s.car == first); // and the list has not moved
    press({{900, 560}, {900, 520}, {900, 400}, {900, 220}}, 100); // a scroll chooses nothing
    CHECK(s.car == first);
    press({{680, 260}}, 20);
    CHECK(s.car != first); // another row is there now
}

TEST(args_file_headlamps) {
    using H = light::Look::Headlamps;
    // Each of the three kept and read back, under a preset (high beams keep Enhanced, as its own line after it) and
    // in a custom look; a line for the headlamps alone read over the preset's.
    for (const light::Look base : {light::Look::enhanced(), light::Look::vanilla(), [] {
             light::Look l = light::Look::enhanced();
             l.linear = false;
             return l;
         }()})
        for (const H h : {H::Off, H::On, H::High}) {
            app::DriveOptions d;
            d.look = base, d.look.headlamps = h;
            const std::vector<std::string> lines = app::with_drive({"--headlamps", "on", "--xr"}, d, false);
            app::DriveOptions back;
            back.look = light::Look::vanilla();
            app::read_look(lines, back);
            CHECK(back.look == d.look);
            CHECK(std::count(lines.begin(), lines.end(), "--xr") == 1 && std::count(lines.begin(), lines.end(), "--headlamps") <= 1);
        }
    app::DriveOptions d;
    app::read_look({"--preset", "enhanced", "--headlamps", "high"}, d);
    CHECK(d.look.headlamps == H::High && std::string(d.look.name()) == "enhanced");
    app::read_look({"--headlamps", "dazzling"}, d); // (not a state: left as it was)
    CHECK(d.look.headlamps == H::High);
}

// The header's Assists (docs/LAUNCHER.md): a sheet of the player's Transmission, ABS and traction control, each choice
// told as the player's settings (for every car); a press beside it closes it, and Settings has the same as a tab.
// Free roam on the racing line alone (docs/LAUNCHER.md): a warning where the lanes' credit goes, none with the traffic
// off, and gone once a traffic mod's lanes have arrived; the headset's one-line Start from steps round the places.
TEST(launcher_traffic_warning) {
    const std::string content = small_content("launcher-traffic-warning");
    const auto lanes = [&](const char* to, const gt3r::Bytes& b) { put(std::filesystem::path(content) / to, std::string(b.begin(), b.end())); };
    lanes("tracks/one/ai/fast_lane.ai", traffic_files::racing_line(40));
    Session s;
    s.car = "zeta", s.track = "one", s.mode = "freeroam", s.start = "pits";
    Used u(content, true, 1.25f);
    int adds = 0;
    ui::LauncherView::Actions a;
    a.add_mod = [&] { ++adds; };
    u.view.reset(), u.view = ui::LauncherView::create(u.r, 1280, 800, 1.25f, true, a, false);
    CHECK(u.view != nullptr);
    if (!u.view) return;
    steam::Service::Snapshot steam;
    steam.account = steam::Service::Account::SignedIn, steam.name = "racer_one";
    u.view->set_steam(steam, {}, 0); // (the header shown)
    const auto warned = [&] { // its Details, and there Add a mod, which closes them
        const int before = adds;
        u.click(1187, 510), u.click(388, 490);
        return adds == before + 1;
    };
    u.view->set_library(read_library(content), s), u.view->show(ui::LauncherView::Screen::Mode), u.settle();
    CHECK(warned());
    u.click(1193, 580); // Start from, its right
    CHECK(u.view->session().start == "grid");
    u.click(1193, 580);
    CHECK(u.view->session().start == "hotlap");
    u.click(941, 580), u.click(941, 580);
    CHECK(u.view->session().start == "pits");
    u.click(610, 258); // Density: Off
    CHECK(u.view->session().traffic_density == "off" && !warned());
    u.click(1150, 158); // Choose cars: nothing with no traffic
    CHECK(u.view->session().traffic_fill == "default");
    u.click(798, 258); // Normal
    CHECK(u.view->session().traffic_density == "normal" && warned());
    u.click(1150, 158);
    CHECK(u.view->session().traffic_fill == "chosen");
    u.click(1042, 158);
    CHECK(u.view->session().traffic_fill == "default");
    lanes("traffic/one/fast_lane.aip", traffic_files::zip_of({{"fast_lane1.ai", traffic_files::lane_file(40)}}, false));
    u.view->refresh_library(read_library(content)), u.settle();
    CHECK(!warned());
}

TEST(launcher_assists_sheet) {
    Used u(small_content("launcher-assists"));
    CHECK(u.view != nullptr);
    if (!u.view) return;
    std::vector<openac::launcher::PlayerSettings> told;
    ui::LauncherView::Actions a;
    a.settings = [&](const openac::launcher::PlayerSettings& s) { told.push_back(s); };
    u.view.reset(), u.view = ui::LauncherView::create(u.r, 1280, 800, 1, false, a, false);
    CHECK(u.view != nullptr);
    if (!u.view) return;
    u.view->set_library(read_library(small_content("launcher-assists")), {}), u.settle();
    u.click(985, 36);   // Assists
    u.click(1183, 110); // Transmission: Manual
    u.click(1055, 181); // ABS: Off
    u.click(1208, 251); // Traction control: On
    CHECK(told.size() == 3);
    if (told.size() == 3)
        CHECK(told[2].manual && told[2].aids.abs == openac::sim::Aid::Off && told[2].aids.traction_control == openac::sim::Aid::On);
    u.click(300, 500);  // beside it: closed
    u.click(1183, 110); // (the car list under it now)
    CHECK(told.size() == 3);
}

// open-ac's update in the launcher (docs/UPDATES.md): the header's item opens the sheet, whose foot asks for what its state
// offers (Update, Cancel, Install, Retry); the version's news closed once seen; Settings' channel stepped.
TEST(launcher_update) {
    using Update = ui::LauncherView::Update;
    Used u(small_content("launcher-update"));
    CHECK(u.view != nullptr);
    if (!u.view) return;
    std::vector<std::string> asked;
    ui::LauncherView::Actions a;
    a.update_look = [&] { asked.push_back("look"); };
    a.update_download = [&] { asked.push_back("download"); };
    a.update_cancel = [&] { asked.push_back("cancel"); };
    a.update_install = [&] { asked.push_back("install"); };
    a.update_seen = [&] { asked.push_back("seen"); };
    a.update_channel = [&](const std::string& c) { asked.push_back("channel " + c); };
    u.view.reset(), u.view = ui::LauncherView::create(u.r, 1280, 800, 1, false, a, false);
    CHECK(u.view != nullptr);
    if (!u.view) return;
    Update up;
    up.on = true, up.have = "0.1.0", up.version = "0.2.0", up.size = 84u << 20, up.look = Update::Look::Found, up.state = Update::State::Offered;
    up.notes = {"Lobbies", "Rain", "Traffic online", "Wet grip", "Fixes"}; // (five: the sheet as tall as in the pictures)
    u.view->set_update(up);
    u.view->set_library(read_library(small_content("launcher-update")), {}), u.settle();
    u.click(767, 36); // the header's "Update 0.2.0"
    u.click(1170, 440); // the sheet's Update
    CHECK(asked.size() == 1 && asked[0] == "download");
    up.state = Update::State::Going, up.done = 31u << 20;
    u.view->set_update(up), u.settle();
    u.click(1182, 438); // Cancel
    CHECK(asked.size() == 2 && asked[1] == "cancel");
    up.state = Update::State::Ready;
    u.view->set_update(up), u.settle();
    u.click(1176, 440); // Install
    CHECK(asked.size() == 3 && asked[2] == "install");
    up.state = Update::State::Failed, up.why = "the connection dropped";
    u.view->set_update(up), u.settle();
    u.click(1178, 440); // Retry
    CHECK(asked.size() == 4 && asked[3] == "download");
    u.click(1072, 440); // Later: closed
    u.click(1178, 440); // (nothing there now)
    CHECK(asked.size() == 4);
    up = {}, up.on = true, up.have = "0.2.0", up.version = "0.2.0", up.notes = {"Lobbies", "Rain", "Traffic online", "Wet grip", "Fixes"}, up.state = Update::State::New, up.look = Update::Look::Current;
    u.view->set_update(up), u.settle();
    u.click(787, 36); // "New in 0.2.0"
    u.click(1186, 438); // Close: seen
    CHECK(asked.size() == 5 && asked[4] == "seen");
    up.state = Update::State::None;
    u.view->set_update(up), u.view->show(ui::LauncherView::Screen::Settings), u.view->show_settings_tab("general"), u.settle();
    u.click(1135, 293); // Check now
    CHECK(asked.size() == 6 && asked[5] == "look");
    u.click(471, 384); // the channel's right arrow: previews to off
    CHECK(asked.size() == 7 && asked[6] == "channel off");
}

// A guest of a host on another open-ac (docs/UPDATES.md "Lobbies"): a newer one's Join becomes Update (the sheet once
// the release is found); an older one's can't be joined.
TEST(launcher_update_lobby_on_another_version) {
    using Lobby = ui::LauncherView::Lobby;
    using Update = ui::LauncherView::Update;
    Used u(small_content("launcher-update-lobby"));
    CHECK(u.view != nullptr);
    if (!u.view) return;
    std::vector<std::string> asked;
    ui::LauncherView::Actions a;
    a.update_look = [&] { asked.push_back("look"); };
    a.join_lobby = [&](const std::string&) { asked.push_back("join"); };
    u.view.reset(), u.view = ui::LauncherView::create(u.r, 1280, 800, 1, false, a, false);
    CHECK(u.view != nullptr);
    if (!u.view) return;
    u.view->set_library(read_library(small_content("launcher-update-lobby")), {}), u.settle();
    Update up;
    up.on = true, up.have = OPENAC_VERSION;
    u.view->set_update(up);
    Lobby none;
    none.players = {{"Me", "", false, true}};
    u.view->set_lobby(none), u.view->go_online("join"), u.settle();
    for (const SDL_Keycode k : {SDLK_K, SDLK_7, SDLK_M, SDLK_Q, SDLK_2, SDLK_D}) {
        SDL_Event e{};
        e.type = SDL_EVENT_KEY_DOWN, e.key.key = k;
        u.view->event(e, 1);
    }
    Lobby l = none;
    l.state = Lobby::State::Failed, l.code = "K7MQ2D", l.other_version = true, l.host_version = "0.0.1";
    u.view->set_lobby(l), u.settle();
    u.click(1135, 725); // Join: not on an older open-ac
    CHECK(asked.empty());
    l.host_version = "99.0.0";
    u.view->set_lobby(l), u.settle();
    u.click(1135, 725); // Update: looked for
    CHECK(asked.size() == 1 && asked[0] == "look");
}

// A guest lacking the host's car and track, which Steam's catalog has (not downloaded): the host's row a stand-in with
// a Download link, the main button Get track; each pressed gets it, and the track's share is told to the others.
TEST(launcher_online_gets_what_it_lacks) {
    using Lobby = ui::LauncherView::Lobby;
    Used u(small_content("launcher-online-gets"), true);
    if (!u.view) return;
    std::vector<std::pair<openac::steam::Service::Kind, std::string>> got;
    std::vector<openac::net::PlayerStatus> statuses;
    ui::LauncherView::Actions a;
    a.download = [&](openac::steam::Service::Kind k, const std::string& id) { got.push_back({k, id}); };
    a.lobby_status = [&](const openac::net::PlayerStatus& st) { statuses.push_back(st); };
    u.view.reset(), u.view = ui::LauncherView::create(u.r, 1280, 800, 1, true, a, false);
    if (!u.view) return;
    u.view->set_library(read_library(small_content("launcher-online-gets")), {}), u.settle();
    launcher::Library catalog;
    catalog.content = small_content("launcher-online-catalog");
    launcher::Car far_car;
    far_car.id = "far_car", far_car.name = "Far Car", far_car.bytes = 900'000'000;
    catalog.cars.push_back(far_car);
    launcher::Track far_track;
    far_track.id = "far_track", far_track.name = "Far Track", far_track.bytes = 1'400'000'000;
    far_track.layouts.push_back({});
    catalog.tracks.push_back(far_track);
    openac::steam::Service::Snapshot steam;
    steam.account = openac::steam::Service::Account::SignedIn, steam.name = "racer", steam.catalog = true, steam.reading = 1;
    steam.catalog_folder = catalog.content, steam.owned = {{"cars/far_car", far_car.bytes}, {"tracks/far_track", far_track.bytes}};
    u.view->set_steam(steam, catalog, 100'000'000'000ull), u.settle();

    u.view->go_online("join"), u.settle();
    Session host_session = u.view->session();
    host_session.track = "far_track", host_session.layout = "", host_session.mode = "freeroam";
    Lobby l;
    l.state = Lobby::State::Joined, l.code = "K7MQ2D", l.settings = launcher::lobby_settings_of(host_session, 4, "Their lobby");
    Lobby::Player host{"Them", "", true, false};
    host.status.said = true, host.status.where = "lobby", host.status.car = "far_car", host.status.car_name = "Far Car";
    l.players = {host, {"Me", "", false, true}};
    u.view->set_lobby(l), u.settle();
    CHECK(!statuses.empty() && !statuses.back().track && statuses.back().got == -1);
    u.click(300, 244); // the host's row: Download · 900 MB
    CHECK(got.size() == 1 && got[0].first == openac::steam::Service::Kind::Car && got[0].second == "far_car");
    u.click(1167, 725); // Get track
    CHECK(got.size() == 2 && got[1].first == openac::steam::Service::Kind::Track && got[1].second == "far_track");
    // The track under way: Installing, its share told to the others; pressed, nothing more.
    using D = openac::steam::Service::Download;
    steam.queue.push_back(D{openac::steam::Service::Kind::Track, "far_track", far_track.bytes, 560'000'000, D::State::Going, ""});
    u.view->set_steam(steam, catalog, 100'000'000'000ull), u.settle();
    CHECK(statuses.back().got == 40 && !statuses.back().track);
    u.click(1167, 725);
    CHECK(got.size() == 2);
    if (const char* at = SDL_getenv("OPENAC_TEST_SHOT")) { u.view->render(); SDL_Surface* p = SDL_RenderReadPixels(u.r, nullptr); if (p) SDL_SaveBMP(p, at), SDL_DestroySurface(p); }
}

// A Steam account without the game (docs/STEAM.md "In the launcher"): the sign-in screen waits for Steam's answer, then
// says so, with another account and Check again; an account that owns it moves on. A login kept from before, found
// without it, brings the sign-in screen back when there is nothing to drive.
TEST(launcher_steam_not_owned) {
    using Account = openac::steam::Service::Account;
    using Screen = ui::LauncherView::Screen;
    Used u(small_content("launcher-not-owned"), true);
    if (!u.view) return;
    int sign_ins = 0, sign_outs = 0, checks = 0;
    ui::LauncherView::Actions a;
    a.sign_in = [&] { ++sign_ins; };
    a.sign_out = [&] { ++sign_outs; };
    a.check_again = [&] { ++checks; };
    u.view.reset(), u.view = ui::LauncherView::create(u.r, 1280, 800, 1, true, a, false);
    if (!u.view) return;
    Session chosen; // the folder chosen and empty
    chosen.folder = gt3r::test::temp_dir("launcher-not-owned-empty").generic_string();
    u.view->set_base_files(false);
    u.view->set_library({}, chosen), u.settle();
    openac::steam::Service::Snapshot steam;
    u.view->set_steam(steam, {}, 0), u.settle();
    CHECK(u.view->screen() == Screen::SignIn && sign_ins == 1);
    steam.account = Account::Connecting, steam.name = "racer_one";
    u.view->set_steam(steam, {}, 0), u.settle();
    CHECK(u.view->screen() == Screen::SignIn); // (checking)
    steam.account = Account::NotOwned;
    u.view->set_steam(steam, {}, 0), u.settle();
    CHECK(u.view->screen() == Screen::SignIn);
    u.click(1038, 523); // Check again
    CHECK(checks == 1 && sign_outs == 0);
    u.click(1038, 441); // Use another account: signed out, a new code
    CHECK(sign_outs == 1 && sign_ins == 2 && u.view->screen() == Screen::SignIn);
    steam.account = Account::SignedIn;
    u.view->set_steam(steam, {}, 0), u.settle();
    CHECK(u.view->screen() == Screen::Car); // (its catalog being read)

    // A kept login: the reading stage, then the sign-in screen once found without it.
    u.view.reset(), u.view = ui::LauncherView::create(u.r, 1280, 800, 1, true, a, false);
    if (!u.view) return;
    u.view->set_base_files(false);
    u.view->set_library({}, chosen), u.settle();
    steam.account = Account::Connecting;
    u.view->set_steam(steam, {}, 0), u.settle();
    CHECK(u.view->screen() != Screen::SignIn);
    steam.account = Account::NotOwned;
    u.view->set_steam(steam, {}, 0), u.settle();
    CHECK(u.view->screen() == Screen::SignIn);

    // With cars and tracks to drive, the account's state is Settings' alone.
    u.view.reset(); // (one launcher at a time)
    Used kept(small_content("launcher-not-owned"), true);
    if (!kept.view) return;
    Session here;
    here.folder = small_content("launcher-not-owned");
    kept.view->set_library(read_library(here.folder), here), kept.settle();
    steam.account = Account::Connecting;
    kept.view->set_steam(steam, {}, 0), kept.settle();
    const Screen before = kept.view->screen();
    steam.account = Account::NotOwned;
    kept.view->set_steam(steam, {}, 0), kept.settle();
    CHECK(kept.view->screen() == before && before != Screen::SignIn);
}

// A track's layouts without a place to start at (SRP's main layout: no pit box, grid spot nor hot lap start in its
// models) left out of its layouts, and the chosen one moved off them; the places read from the models alone.
TEST(launcher_leaves_out_layouts_without_starts) {
    const std::filesystem::path c = std::filesystem::path(small_content("launcher-startless"));
    const auto model = [](const char* place) {
        ac::Kn5 m;
        ac::Kn5::Node root;
        root.name = "root";
        m.nodes.push_back(root);
        if (place) {
            ac::Kn5::Node n;
            n.name = place, n.parent = 0, n.matrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 5, 0, 5, 1};
            m.nodes.push_back(n);
        }
        const gt3r::Bytes b = ac::write_kn5(m);
        return std::string(reinterpret_cast<const char*>(b.data()), b.size());
    };
    put(c / "tracks/three/road.kn5", model("AC_TIME_0_L")); // (a timing line: no place to start at)
    put(c / "tracks/three/pits.kn5", model("AC_PIT_0"));
    put(c / "tracks/three/models_bare.ini", "[MODEL_0]\nFILE=road.kn5\n");
    put(c / "tracks/three/models_full.ini", "[MODEL_0]\nFILE=road.kn5\n[MODEL_1]\nFILE=pits.kn5\n");
    for (const char* l : {"bare", "full"}) {
        put(c / "tracks/three" / l / "data/surfaces.ini", "");
        put(c / "tracks/three/ui" / l / "ui_track.json", std::string("{\"name\": \"Three ") + l + "\", \"pitboxes\": \"170\"}");
    }
    CHECK((ui::layouts_without_starts((c / "tracks/three").generic_string(), {"bare", "full"}) == std::set<std::string>{"bare"}));
    // Every layout without: none left out (a drive at the origin rather than none).
    CHECK((ui::layouts_without_starts((c / "tracks/two").generic_string(), {"gp", "indy"}) == std::set<std::string>{"gp", "indy"}));

    Used u(c.generic_string());
    if (!u.view) return;
    launcher::Session s = u.view->session();
    s.track = "three", s.layout = "bare";
    u.view->set_library(read_library(c.generic_string()), s), u.settle();
    CHECK(u.view->session().layout == "full");
    // Two's layouts all without: both kept.
    s.track = "two", s.layout = "gp";
    u.view->set_library(read_library(c.generic_string()), s), u.settle();
    CHECK(u.view->session().layout == "gp");
}

TEST(custom_preferences_independent_cars) {
    const auto file = (gt3r::test::temp_dir("custom-car-preferences") / "prefs.json").string();
    SavedPreferences p;
    CHECK(car_assists(p, "w17") == CarAssists{});
    p.cars["w17"] = {openac::sim::Aid::On, 2, 35};
    p.cars["c42"] = {openac::sim::Aid::Factory, 6, 80};
    p.downloaded_only = true;
    CHECK(write_preferences(file, p));
    auto again = read_preferences(file);
    CHECK(again.downloaded_only);
    CHECK(car_assists(again, "w17") == p.cars["w17"]);
    CHECK(car_assists(again, "c42") == p.cars["c42"]);
    CHECK(car_assists(again, "new_car") == CarAssists{});
    again.cars["w17"] = {};
    CHECK(write_preferences(file, again));
    auto reset = read_preferences(file);
    CHECK(car_assists(reset, "w17") == CarAssists{});
    CHECK(car_assists(reset, "c42") == p.cars["c42"]);
    CHECK(reset.downloaded_only);
}
