// HUD packages (hud/package.h) and the JSON they're written in: the manifest and layouts read, a module placed on
// each target, and each rule a package must meet, with a package in memory that breaks it.

#include "test_framework.h"

#include "openac/base/json.h"
#include "openac/hud/package.h"

#include "base/file.h"
#include "formats/png_writer.h"

#include <cmath>
#include <map>

using namespace openac;
using namespace openac::hud;

namespace {

bool near(double a, double b, double within) { return std::abs(a - b) <= within; }

const char* kManifest = R"({
  "id": "example.timing", "version": "1.2.0", "hud_api": "1.0", "name": "Timing", "license": "MIT",
  "authors": ["someone"],
  "modules": [
    { "id": "lap", "name": "Lap", "document": "modules/lap.rml", "size": [400, 100], "targets": ["desktop", "headset"],
      "reads": ["lap", "delta"],
      "settings": [{ "id": "range", "type": "number", "default": 0.5, "min": 0.1, "max": 2 },
                   { "id": "style", "type": "enum", "default": "bar", "options": ["bar", "number"] }] }
  ],
  "layouts": { "desktop": "layouts/desktop.json" }
})";

const char* kLap = R"(<rml><head><link type="text/rcss" href="../styles/lap.rcss"/></head>
<body data-model="hud">
  <span>{{ lap.time | laptime }}</span>
  <div class="fill" data-if="delta.known" data-style-width="(delta.seconds | delta_fraction(settings.range)) * 50 + '%'"></div>
  <span data-class-loss="delta.seconds &gt; 0">{{ delta.seconds | signed(3) }}</span>
</body></rml>)";

// A package in memory: path -> contents.
struct Files {
    std::map<std::string, std::string> files{
        {"package.json", kManifest},
        {"modules/lap.rml", kLap},
        {"styles/lap.rcss", "span { color: #fff; font-size: 24dp; } .fill { background-color: #7fa4ff; margin: 0px; }"},
        {"layouts/desktop.json", R"({"target": "desktop", "modules": [{"module": "lap", "anchor": "top", "offset": [0, 40]}]})"},
    };
    Reader reader() const {
        return [this](const std::string& path) -> std::optional<std::string> {
            const auto it = files.find(path);
            if (it == files.end()) return std::nullopt;
            return it->second;
        };
    }
    // The problems with the package as it stands.
    std::vector<std::string> check(bool builtin = false) const {
        std::vector<std::string> problems;
        const auto p = parse_manifest(files.at("package.json"), problems);
        if (!p) return problems;
        return validate(*p, reader(), builtin);
    }
};

// Whether some problem says `what`.
bool says(const std::vector<std::string>& problems, const std::string& what) {
    for (const std::string& p : problems)
        if (p.find(what) != std::string::npos) return true;
    std::printf("    nothing says '%s' in:\n", what.c_str());
    for (const std::string& p : problems) std::printf("      %s\n", p.c_str());
    return false;
}

void replace(std::string& s, const std::string& from, const std::string& to) {
    const size_t at = s.find(from);
    CHECK(at != std::string::npos);
    if (at != std::string::npos) s.replace(at, from.size(), to);
}

} // namespace

TEST(json_reads_and_writes) {
    std::string error;
    const auto v = json::parse(R"({"a": [1, 2.5, -3e2, true, null], "b": {"c": "x\"y\u00e9\ud83d\ude00"}, "d": ""})", &error);
    CHECK(v.has_value());
    if (!v) return;
    CHECK((*v)["a"].as_array().size() == 5);
    CHECK((*v)["a"].as_array()[2].as_number() == -300);
    CHECK((*v)["a"].as_array()[3].as_bool());
    CHECK((*v)["a"].as_array()[4].is_null());
    CHECK((*v)["b"]["c"].as_string() == "x\"y\xc3\xa9\xf0\x9f\x98\x80");
    CHECK((*v)["missing"].is_null() && (*v)["missing"]["deeper"].is_null());
    const auto again = json::parse(v->write(2));
    CHECK(again && again->write() == v->write());
    CHECK(json::Value(0.1).write() == "0.1");
    CHECK(!json::parse("{\"a\": 1,}", &error));
    std::printf("    a trailing comma: %s\n", error.c_str());
    CHECK(error.find("line 1") != std::string::npos);
    CHECK(!json::parse("[1] 2"));
    CHECK(!json::parse("\"\\ud800\""));
    CHECK(!json::parse(std::string(100, '[') + std::string(100, ']')));
}

TEST(hud_package_manifest_and_layout) {
    std::vector<std::string> problems;
    const auto p = parse_manifest(kManifest, problems);
    CHECK(p.has_value() && problems.empty());
    if (!p) return;
    CHECK(p->id == "example.timing" && p->api_major == 1 && p->api_minor == 0);
    const Module* m = p->module("lap");
    CHECK(m && m->width == 400 && m->height == 100 && m->for_target(Target::Headset));
    CHECK(m->setting("range") && m->setting("range")->value.as_number() == 0.5);
    CHECK(p->layout(Target::Desktop) == "layouts/desktop.json" && p->layout(Target::Headset).empty());

    const auto l = parse_layout(R"({"target": "headset", "modules": [
        {"module": "lap", "anchor": "bottom-right", "offset": [-20, -10], "scale": 1.5, "settings": {"range": 1}},
        {"module": "other.pkg/speed"}]})", "example.timing", problems);
    CHECK(l && l->target == Target::Headset && l->modules.size() == 2);
    CHECK(l->modules[0].package == "example.timing" && l->modules[0].anchor == Anchor::BottomRight && l->modules[0].scale == 1.5);
    CHECK(l->modules[1].package == "other.pkg" && l->modules[1].module == "speed" && l->modules[1].anchor == Anchor::TopLeft);

    problems.clear();
    CHECK(!parse_manifest(R"({"id": "Bad Id", "version": "1", "hud_api": "one", "modules": []})", problems));
    CHECK(says(problems, "'id'") && says(problems, "'hud_api'") && says(problems, "no 'modules'"));
    problems.clear();
    CHECK(!parse_layout(R"({"target": "wall", "modules": [{"module": "lap", "anchor": "middle", "scale": 9}]})", "x", problems));
    CHECK(says(problems, "'target'") && says(problems, "no anchor") && says(problems, "'scale'"));
}

TEST(hud_package_placement) {
    Placement p;
    // The desktop's reference is 1920 x 1080, scaled to the window's height: 1280 x 720 is two thirds of it.
    p.anchor = Anchor::Top, p.y = 48, p.scale = 1.5;
    Box b = place(p, 400, 100, Target::Desktop, 1280, 720);
    CHECK(near(b.scale, 1.0, 1e-9) && near(b.x, 640 - 200, 1e-9) && near(b.y, 32, 1e-9));
    // A wider window: the same height, so the same size, still centered.
    b = place(p, 400, 100, Target::Desktop, 2560, 720);
    CHECK(near(b.scale, 1.0, 1e-9) && near(b.x, 1280 - 200, 1e-9));
    // The bottom-right corner, 20 in and 10 up, on the headset's layer.
    p = {};
    p.anchor = Anchor::BottomRight, p.x = -20, p.y = -10;
    b = place(p, 300, 80, Target::Headset, 1280, 720);
    CHECK(near(b.scale, 1, 1e-9) && near(b.x, 1280 - 20 - 300, 1e-9) && near(b.y, 720 - 10 - 80, 1e-9));
    p.anchor = Anchor::Center, p.x = p.y = 0, p.scale = 2;
    b = place(p, 300, 80, Target::Headset, 1280, 720);
    CHECK(near(b.x, 640 - 300, 1e-9) && near(b.y, 360 - 80, 1e-9));
}

TEST(hud_package_paths) {
    CHECK(package_path_ok("modules/lap.rml"));
    CHECK(!package_path_ok("../lap.rml"));
    CHECK(!package_path_ok("modules/../../x"));
    CHECK(!package_path_ok("/etc/passwd"));
    CHECK(!package_path_ok("C:/x.rml"));
    CHECK(!package_path_ok("a\\b.rml"));
    CHECK(!package_path_ok(""));
}

// A package that meets the rules, and one that breaks each.
TEST(hud_package_rules) {
    Files ok;
    const auto problems = ok.check();
    for (const std::string& p : problems) std::printf("    %s\n", p.c_str());
    CHECK(problems.empty());

    {   // The reserved id prefix.
        Files f;
        replace(f.files["package.json"], "example.timing", "openac.timing");
        CHECK(says(f.check(), "'openac.'"));
        CHECK(f.check(true).empty());
    }
    {   // A newer HUD API than the game's.
        Files f;
        replace(f.files["package.json"], "\"hud_api\": \"1.0\"", "\"hud_api\": \"1.9\"");
        CHECK(says(f.check(), "HUD API 1.9"));
        replace(f.files["package.json"], "\"hud_api\": \"1.9\"", "\"hud_api\": \"2.0\"");
        CHECK(says(f.check(), "HUD API 2.0"));
    }
    {   // Scripts and event handlers.
        Files f;
        replace(f.files["modules/lap.rml"], "<body", "<script>alert(1)</script><body onload=\"x()\"");
        const auto p = f.check();
        CHECK(says(p, "scripts aren't allowed") && says(p, "event handlers"));
        Files g;
        replace(g.files["modules/lap.rml"], "<span>", "<span data-event-click=\"x\">");
        CHECK(says(g.check(), "event bindings"));
    }
    {   // Files outside the package.
        Files f;
        replace(f.files["modules/lap.rml"], "../styles/lap.rcss", "../../outside.rcss");
        CHECK(says(f.check(), "outside the package"));
        Files g;
        replace(g.files["package.json"], "modules/lap.rml", "/abs/lap.rml");
        CHECK(says(g.check(), "outside the package"));
        Files h;
        h.files["styles/lap.rcss"] += " .x { decorator: image(../../../etc/secret.png); }";
        CHECK(says(h.check(), "outside the package"));
    }
    {   // Rendering the HUD doesn't have.
        for (const char* css : {".x { box-shadow: #000 0 0 4dp; }", ".x { filter: blur(2px); }", ".x { backdrop-filter: blur(2px); }",
                                ".x { mask-image: horizontal-gradient(#fff #000); }", ".x { decorator: linear-gradient(90deg, #fff, #000); }"}) {
            Files f;
            f.files["styles/lap.rcss"] += css;
            CHECK(says(f.check(), "styles/lap.rcss"));
        }
        Files inline_style;
        replace(inline_style.files["modules/lap.rml"], "<span>", "<span style=\"box-shadow: #000 0 0 4dp;\">");
        CHECK(says(inline_style.check(), "box-shadow"));
    }
    {   // Lengths in dp, which the host scales with the module; 0px is no length.
        Files f;
        f.files["styles/lap.rcss"] += " .x { width: 120px; }";
        CHECK(says(f.check(), "length in px"));
        Files g;
        replace(g.files["modules/lap.rml"], "<span>", "<span style=\"font-size: 1.5px\">");
        CHECK(says(g.check(), "length in px"));
    }
    {   // Bindings: only the HUD API's names, the module's reads and settings, known transforms.
        Files f;
        replace(f.files["modules/lap.rml"], "lap.time | laptime", "standings.leader | laptime");
        CHECK(says(f.check(), "'standings' is not in the HUD API"));
        Files g;
        replace(g.files["modules/lap.rml"], "lap.time | laptime", "lap.fuel | laptime");
        CHECK(says(g.check(), "'lap' has no 'fuel'"));
        Files h;
        replace(h.files["modules/lap.rml"], "lap.time | laptime", "car.speed | speed");
        CHECK(says(h.check(), "'car' is not in the module's reads"));
        Files i;
        replace(i.files["modules/lap.rml"], "settings.range", "settings.width");
        CHECK(says(i.check(), "no setting 'width'"));
        Files j;
        replace(j.files["modules/lap.rml"], "| laptime", "| shout");
        CHECK(says(j.check(), "no transform 'shout'"));
        Files k;
        replace(k.files["modules/lap.rml"], "data-model=\"hud\"", "data-model=\"other\"");
        CHECK(says(k.check(), "the data model is 'hud'"));
        // A data-for's names stand for what it walks.
        Files sectors;
        replace(sectors.files["package.json"], "\"reads\": [\"lap\", \"delta\"]", "\"reads\": [\"lap\", \"delta\", \"timing\"]");
        replace(sectors.files["modules/lap.rml"], "<span>{{ lap.time",
                "<div data-for=\"s, i : timing.sectors\"><span data-class-faster=\"s.state == 'faster'\">{{ i }} {{ s.time | laptime }}</span></div><span>{{ lap.time");
        CHECK(sectors.check().empty());
        replace(sectors.files["modules/lap.rml"], "s.time", "s.speed");
        CHECK(says(sectors.check(), "a sector has no 'speed'"));
    }
    {   // More elements than a module may have.
        Files f;
        std::string many;
        for (int i = 0; i < kMaxElements + 1; ++i) many += "<div></div>";
        replace(f.files["modules/lap.rml"], "</body>", many + "</body>");
        CHECK(says(f.check(), "elements, more than 300"));
    }
    {   // Flashing: a blink that goes on and off 4 times a second, against one at 2.
        Files f;
        f.files["styles/lap.rcss"] += " .warn { animation: 0.125s linear infinite alternate blink; }";
        CHECK(says(f.check(), "more than 3 times a second"));
        Files g;
        g.files["styles/lap.rcss"] += " .warn { animation: 0.25s linear infinite alternate blink; }";
        CHECK(g.check().empty());
    }
    {   // Images at most 1024 x 1024: a PNG of 2048 x 16.
        Files f;
        const gt3r::Bytes png = gt3r::encode_png(2048, 16, std::vector<gt3r::u32>(2048 * 16, 0xFFFFFFFFu));
        f.files["images/big.png"] = std::string(reinterpret_cast<const char*>(png.data()), png.size());
        f.files["styles/lap.rcss"] += " .logo { decorator: image(../images/big.png); }";
        CHECK(says(f.check(), "larger than 1024x1024"));
    }
    {   // Fonts: static TTF or OTF, at most 4; a variable font is refused.
        Files f;
        std::string font = std::string("\0\1\0\0\0\1\0\0\0\0\0\0", 12) + "fvar" + std::string(12, '\0');
        f.files["fonts/a.ttf"] = font;
        replace(f.files["package.json"], "\"layouts\"", "\"fonts\": [\"fonts/a.ttf\"], \"layouts\"");
        CHECK(says(f.check(), "is variable"));
        Files g;
        replace(g.files["package.json"], "\"layouts\"",
                "\"fonts\": [\"fonts/1.ttf\", \"fonts/2.ttf\", \"fonts/3.ttf\", \"fonts/4.ttf\", \"fonts/5.ttf\"], \"layouts\"");
        CHECK(says(g.check(), "5 fonts, more than 4"));
    }
    {   // Its layouts: modules it has, for that target, with settings it declares.
        Files f;
        f.files["layouts/desktop.json"] =
            R"({"target": "desktop", "modules": [{"module": "speed"}, {"module": "lap", "settings": {"range": "wide", "size": 2}}]})";
        const auto p = f.check();
        CHECK(says(p, "no module 'speed'") && says(p, "setting 'range' is the wrong type") && says(p, "no setting 'size'"));
        Files g;
        replace(g.files["package.json"], "\"targets\": [\"desktop\", \"headset\"]", "\"targets\": [\"headset\"]");
        CHECK(says(g.check(), "lap' is not for the desktop"));
    }
    {   // Size: at most 8 MB in all.
        Files f;
        f.files["images/huge.png"] = std::string(kMaxPackageBytes, 'x');
        replace(f.files["modules/lap.rml"], "<span>", "<img src=\"../images/huge.png\"/><span>");
        CHECK(says(f.check(), "more than 8 MB"));
    }
}

// The game's own packages meet the rules (as the game checks them when it loads them).
TEST(hud_builtin_packages_meet_the_rules) {
    const std::string root = std::string(OPENAC_TEST_DESIGN) + "/../assets/hud/packages/";
    const auto reader = [&](const std::string& folder) {
        return Reader([folder](const std::string& path) -> std::optional<std::string> {
            const auto bytes = gt3r::read_host_file(folder + "/" + path);
            if (!bytes) return std::nullopt;
            return std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size());
        });
    };
    for (const char* id : {"openac.check", "openac.essentials", "openac.debug"}) {
        const Reader read = reader(root + id);
        std::vector<std::string> problems;
        const auto manifest = read("package.json");
        CHECK(manifest.has_value());
        if (!manifest) continue;
        const auto p = parse_manifest(*manifest, problems);
        CHECK(p.has_value());
        if (p) problems = validate(*p, read, true);
        for (const std::string& why : problems) std::printf("    %s: %s\n", id, why.c_str());
        CHECK(problems.empty());
    }
}
