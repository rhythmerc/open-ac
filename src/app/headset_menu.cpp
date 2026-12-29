#include "openac/launcher/session.h"
#include "headset_menu.h"
#include "headset.h"

#include "openac/base/game_folder.h"
#include "openac/formats/ac/ac_text.h"
#include "openac/formats/ac/track.h"

#include "base/file.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_impl_sdlrenderer3.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <initializer_list>
#include <iterator>

namespace openac::app {

namespace fs = std::filesystem;

namespace {

// What is drawn of the resolution, a side: the shares that games' upscalers commonly go by these names.
struct Upscaling {
    const char* name;
    float scale;
};
constexpr Upscaling kUpscaling[] = {{"Native", 1.0f}, {"Quality", 0.67f}, {"Balanced", 0.58f}, {"Performance", 0.5f}};

std::string read_text(const std::string& path) {
    const auto bytes = gt3r::read_host_file(path);
    return bytes ? std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size()) : std::string();
}

std::vector<std::string> folders_in(const std::string& dir) {
    std::vector<std::string> out;
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(dir))
        if (e.dir && !e.name.empty() && e.name[0] != '.') out.push_back(e.name);
    std::sort(out.begin(), out.end());
    return out;
}

// The time of day as race.ini's sun angle says it (16 degrees an hour, 0 at 13:00), in quarters of an hour.
// A label and a row of buttons, the one of `value` lit: each beside the last when it fits, else on the next line, so a
// row never runs past its column. True when one was pressed.
bool choices(const char* label, std::initializer_list<std::pair<const char*, int>> options, int& value) {
    ImGui::PushID(label);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    const ImGuiStyle& style = ImGui::GetStyle();
    bool pressed = false;
    for (const auto& [name, n] : options) {
        ImGui::SameLine();
        if (ImGui::GetContentRegionAvail().x < ImGui::CalcTextSize(name).x + style.FramePadding.x * 2) ImGui::NewLine();
        const bool on = value == n;
        if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_CheckMark));
        if (ImGui::Button(name) && !on) value = n, pressed = true;
        if (on) ImGui::PopStyleColor();
    }
    ImGui::PopID();
    return pressed;
}

// A label, then its slider the rest of the line (`slider` draws it), or the whole next line when the label leaves it
// less than a third of the column.
template <class Slider>
void labeled(const char* label, Slider slider) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine();
    if (ImGui::GetContentRegionAvail().x < ImGui::GetCurrentWindow()->WorkRect.GetWidth() / 3) ImGui::NewLine();
    ImGui::SetNextItemWidth(-1);
    slider();
}

// Dim text wrapped at the column's edge.
void note(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

void cue(const char* label, const char* id, float* v, const char* tip) {
    labeled(label, [&] { ImGui::SliderFloat(id, v, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp); });
    ImGui::SetItemTooltip("%s", tip);
}

// The page's columns: `shares` of its width, side by side, each `height` high.
struct Columns {
    std::vector<float> widths;
    size_t at = 0;
    float height = 0;
    Columns(std::initializer_list<float> shares, float h) : height(h) {
        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        float sum = 0;
        for (const float s : shares) sum += s;
        const float room = ImGui::GetContentRegionAvail().x - spacing * float(shares.size() - 1);
        for (const float s : shares) widths.push_back(std::floor(room * s / sum));
    }
    void begin(const char* id) {
        if (at > 0) ImGui::SameLine();
        ImGui::BeginChild(id, ImVec2(at + 1 == widths.size() ? 0.0f : widths[at], height));
        ++at;
    }
};

int quarter_hours(float hours) { return int(std::lround(hours * 4.0f)) % (24 * 4); }

} // namespace

HeadsetMenu::HeadsetMenu(SDL_Renderer* renderer, const DriveOptions& current)
    : renderer_(renderer), current_(current), chosen_(current) {
    content_ = fs::path(current.track).parent_path().parent_path().string();
    set_current(current);
    for (const std::string& f : folders_in(content_ + "/cars")) {
        const std::string folder = content_ + "/cars/" + f;
        cars_.push_back({folder, "", name_of_car(folder)});
    }
    for (const std::string& f : folders_in(content_ + "/tracks")) {
        const std::string folder = content_ + "/tracks/" + f;
        const std::vector<std::string> layouts = ac::track_layouts(folder);
        if (layouts.empty()) tracks_.push_back({folder, "", name_of_track(folder, "")});
        for (const std::string& l : layouts) tracks_.push_back({folder, l, name_of_track(folder, l)});
    }
    weather_ = game_folder(current.game, current.track) + "/content/weather";
    for (const std::string& f : folders_in(weather_))
        if (gt3r::host_path_exists(weather_ + "/" + f + "/weather.ini")) weathers_.push_back({f, "", name_of_weather(f)});
    list_skins();

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.ScaleAllSizes(1.6f);
    style.WindowRounding = 10, style.FrameRounding = 6, style.ScrollbarSize = 26;
    ImFontConfig font;
    font.SizePixels = 26;
    io.Fonts->AddFontDefaultVector(&font);
    style.FontSizeBase = 26;
    ImGui_ImplSDLRenderer3_Init(renderer_);
}

HeadsetMenu::~HeadsetMenu() {
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui::DestroyContext();
}

void HeadsetMenu::set_current(const DriveOptions& d) {
    current_ = d;
    if (current_.layout.empty()) {
        const std::vector<std::string> layouts = ac::track_layouts(current_.track);
        if (!layouts.empty()) current_.layout = layouts.front();
    }
    chosen_ = current_;
}

std::string HeadsetMenu::name_of_car(const std::string& folder) const {
    const std::string name = ac::ui_json_name(read_text(folder + "/ui/ui_car.json"));
    return name.empty() ? fs::path(folder).filename().string() : name;
}

std::string HeadsetMenu::name_of_track(const std::string& folder, const std::string& layout) const {
    const std::string ui = folder + "/ui/" + (layout.empty() ? "" : layout + "/") + "ui_track.json";
    const std::string name = ac::ui_json_name(read_text(ui));
    if (!name.empty()) return name;
    return fs::path(folder).filename().string() + (layout.empty() ? "" : " (" + layout + ")");
}

std::string HeadsetMenu::name_of_weather(const std::string& name) const {
    const auto n = ac::AcIni::parse(read_text(weather_ + "/" + name + "/weather.ini")).get("LAUNCHER", "NAME");
    return n && !n->empty() ? *n : name;
}

void HeadsetMenu::list_skins() {
    if (skins_of_ == chosen_.car) return;
    skins_of_ = chosen_.car;
    skins_.clear();
    for (const std::string& s : folders_in(chosen_.car + "/skins")) skins_.push_back({s, "", s});
}

HeadsetMenu::Live HeadsetMenu::everything_shown() {
    Live l;
    l.space_warp = l.space_warp_running = l.space_warp_edges = true;
    l.taa = l.taa_available = l.dynamic_available = l.dynamic_resolution = true;
    l.taa_auto = l.taa_auto_off = l.dynamic_upscale = l.taa_clip = true;
    l.taa_share_speed = 8, l.taa_box_falloff = 2, l.taa_sharpen = 0.5f;
    l.taa_sharpen_by_size = l.can_sharpen = l.draw_choice = true;
    l.dynamic_size = 0.85f, l.dynamic_hold = 80;
    l.mirrors = l.mirror_perspective = l.mirror_stereo = true;
    l.reflection_size = 512, l.reflection_faces = 6, l.msaa = 4;
    l.wheel_degrees = 900, l.car_wheel_degrees = 540;
    l.refresh_hz = 90, l.refresh_rates = {72, 80, 90, 120};
    l.eye_scale = 1.5f, l.eye_scale_now = 1.5f, l.eye_width = 3168, l.eye_height = 3264, l.render_scale = 0.67f;
    l.splash_open = true, l.drawn_shelter = false; // (its toggle's longer label)
    l.pad_steering_open = true;
    return l;
}

void HeadsetMenu::fit(const char* where, bool height) {
    const ImGuiWindow* w = ImGui::GetCurrentWindow();
    const float across = w->DC.CursorMaxPos.x - w->WorkRect.Max.x;
    const float down = height ? w->DC.CursorMaxPos.y - w->InnerClipRect.Max.y : 0.0f;
    char line[96];
    if (across > 1) std::snprintf(line, sizeof line, "%s: %d px past its side", where, int(std::ceil(across))), cut_off_.push_back(line);
    if (down > 1) std::snprintf(line, sizeof line, "%s: %d px past its bottom", where, int(std::ceil(down))), cut_off_.push_back(line);
}

// The drive: its car and skin, track and layout, weather, time of day and lighting (on Restart).
void HeadsetMenu::draw_drive(float height) {
    const float row = ImGui::GetFrameHeightWithSpacing();
    auto list = [&](const char* id, const std::vector<Entry>& entries, float h, auto selected, auto choose) {
        ImGui::BeginChild(id, ImVec2(0, std::max(h, row)), ImGuiChildFlags_Borders);
        if (entries.empty()) ImGui::TextDisabled("none here");
        for (size_t i = 0; i < entries.size(); ++i) {
            const Entry& e = entries[i];
            const bool on = selected(e);
            ImGui::PushID(int(i));
            if (ImGui::Selectable(e.name.c_str(), on)) choose(e);
            if (on && scroll_to_) ImGui::SetScrollHereY(0.3f);
            ImGui::PopID();
        }
        fit(id);
        ImGui::EndChild();
    };
    const float slack = 2; // (the lists fill their columns: no scrollbar of the column's own for a rounding)
    Columns c({1.35f, 1.35f, 1.0f}, height);
    c.begin("car");
    ImGui::TextDisabled("Car");
    list_skins();
    list("cars", cars_, ImGui::GetContentRegionAvail().y - (skins_.size() > 1 ? row : 0) - slack,
         [&](const Entry& e) { return e.folder == chosen_.car; }, [&](const Entry& e) { chosen_.car = e.folder, chosen_.skin.clear(); });
    if (skins_.size() > 1) {
        ImGui::SetNextItemWidth(-1);
        const std::string shown = chosen_.skin.empty() ? skins_.front().name : chosen_.skin;
        if (ImGui::BeginCombo("##skin", shown.c_str())) {
            for (const Entry& s : skins_)
                if (ImGui::Selectable(s.name.c_str(), s.folder == shown)) chosen_.skin = s.folder;
            ImGui::EndCombo();
        }
    }
    fit("Car");
    ImGui::EndChild();

    c.begin("track");
    ImGui::TextDisabled("Track");
    list("tracks", tracks_, ImGui::GetContentRegionAvail().y - slack,
         [&](const Entry& e) { return e.folder == chosen_.track && e.layout == chosen_.layout; },
         [&](const Entry& e) { chosen_.track = e.folder, chosen_.layout = e.layout; });
    fit("Track");
    ImGui::EndChild();

    c.begin("weather");
    ImGui::TextDisabled("Weather");
    const float below = ImGui::GetTextLineHeightWithSpacing() + row; // the time
    list("weathers", weathers_, ImGui::GetContentRegionAvail().y - below - slack,
         [&](const Entry& e) { return !chosen_.made && e.folder == chosen_.weather; },
         [&](const Entry& e) { chosen_.weather = e.folder, chosen_.made.reset(), chosen_.fog_km.reset(), chosen_.wind.reset(), chosen_.storm.reset(); }); // (a weather by name: not the made one)
    ImGui::TextDisabled("Time of day");
    int t = quarter_hours(chosen_.hours);
    char label[32];
    std::snprintf(label, sizeof label, "%d:%02d", t / 4, t % 4 * 15);
    ImGui::SetNextItemWidth(-1);
    if (ImGui::SliderInt("##time", &t, 0, 24 * 4 - 1, label)) chosen_.hours = float(t) / 4.0f;
    fit("Weather");
    ImGui::EndChild();
}

// The headset's picture: its frames, the resolution and antialiasing, and what is shown.
void HeadsetMenu::draw_display(float height, Live& live) {
    Columns c({1.0f, 1.0f, 1.0f}, height);
    c.begin("frames");
    ImGui::TextDisabled("Frames");
    if (live.refresh_rates.size() > 1) {
        char shown[16];
        std::snprintf(shown, sizeof shown, "%d Hz", live.refresh_hz);
        labeled("Refresh", [&] {
            if (ImGui::BeginCombo("##refresh", shown)) {
                for (const float rate : live.refresh_rates) {
                    const int hz = int(std::lround(rate));
                    char name[16];
                    std::snprintf(name, sizeof name, "%d Hz", hz);
                    if (ImGui::Selectable(name, live.refresh_hz == hz)) live.refresh_hz = hz;
                }
                ImGui::EndCombo();
            }
        });
    }
    int mode = live.space_warp ? 2 : live.half_rate ? 1 : 0;
    const int was = mode;
    ImGui::RadioButton("Every refresh", &mode, 0);
    ImGui::SetItemTooltip("A frame drawn for each of the display's refreshes");
    ImGui::RadioButton("Half, timewarp", &mode, 1);
    ImGui::SetItemTooltip("Half the frames drawn, each shown twice: the second time the headset turns it to where the "
                          "head is then. Moving things show twice at speed; nothing bends");
    if (mode == 1) {
        ImGui::Indent();
        note("For the head's movement too: the headset's Settings, Experimental, Positional time warp");
        ImGui::Unindent();
    }
    ImGui::RadioButton("Half, space warp", &mode, 2);
    ImGui::SetItemTooltip("Half the frames drawn, the headset making the ones between from their motion and depth");
    if (mode != was) live.space_warp = mode == 2, live.half_rate = mode == 1;
    if (live.space_warp && !live.space_warp_running) {
        ImGui::SameLine();
        ImGui::TextDisabled("(none here)");
    }
    ImGui::BeginDisabled(!live.space_warp);
    ImGui::Indent();
    ImGui::Checkbox("Head only", &live.warp_head_only);
    ImGui::SetItemTooltip("Only the head's movement made between frames (from depth): the scenery passing the car is not "
                          "carried on, so it bends less and shows twice at speed");
    ImGui::BeginDisabled(live.warp_head_only);
    ImGui::Checkbox("Steady edges", &live.space_warp_edges);
    ImGui::SetItemTooltip("Edges keep their shape on the side moving slower: the mirrors and pillars against the "
                          "scenery passing them, the scenery beyond a barrier against the barrier passing below it");
    ImGui::BeginDisabled(!live.space_warp_edges);
    ImGui::Checkbox("Near things only", &live.space_warp_near_only);
    ImGui::SetItemTooltip("The earlier rule: only what is within 3 m (the car, a barrier beside it) keeps its edges, "
                          "and bends what is behind it");
    labeled("Margin", [&] { ImGui::SliderInt("##margin", &live.space_warp_margin, 1, 8, "%d", ImGuiSliderFlags_AlwaysClamp); });
    ImGui::SetItemTooltip("The farthest an edge's slower side reaches past it, in texels of the motion picture");
    labeled("Reach", [&] { ImGui::SliderFloat("##reach", &live.space_warp_reach, 0.0f, 1.5f, "%.2f", ImGuiSliderFlags_AlwaysClamp); });
    ImGui::SetItemTooltip("Texels past the edge for each texel a frame its two sides move apart: higher holds the "
                          "mirrors at speed, lower keeps slow scenery (ahead) smooth");
    int limit = live.space_warp_limit > 0 ? int(std::lround(live.space_warp_limit)) : 65;
    labeled("Limit", [&] {
        if (ImGui::SliderInt("##limit", &limit, 4, 65, limit > 64 ? "None" : "%d", ImGuiSliderFlags_AlwaysClamp))
            live.space_warp_limit = limit > 64 ? 0.0f : float(limit);
    });
    ImGui::SetItemTooltip("The farthest the scenery is moved past the car, texels a frame: lower holds the car's outline "
                          "beside a fast road, higher moves that road more smoothly");
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    ImGui::Unindent();
    ImGui::EndDisabled();
    fit("Frames");
    ImGui::EndChild();

    c.begin("resolution");
    ImGui::TextDisabled("Resolution");
    int percent = int(std::lround(live.eye_scale * 100));
    char res[48];
    std::snprintf(res, sizeof res, "%d%%%%", percent); // (a format for the slider: its value written in)
    if (live.eye_width > 0 && live.eye_scale_now > 0) {
        const float k = live.eye_scale / live.eye_scale_now;
        std::snprintf(res, sizeof res, "%d%%%%  %dx%d", percent, int(std::lround(float(live.eye_width) * k)),
                      int(std::lround(float(live.eye_height) * k)));
    }
    ImGui::SetNextItemWidth(-1);
    if (ImGui::SliderInt("##resolution", &percent, 70, 150, res, ImGuiSliderFlags_AlwaysClamp)) live.eye_scale = float(percent / 5 * 5) / 100.0f;
    ImGui::SetItemTooltip("Each eye's picture, of the headset's own size (on Restart); Upscaling draws a part of it");
    ImGui::BeginDisabled(!live.dynamic_available);
    ImGui::Checkbox("Dynamic res", &live.dynamic_resolution);
    ImGui::SetItemTooltip("Draws smaller while the frame rate would drop, and goes back up to the resolution above when "
                          "there is room");
    if (live.dynamic_available && live.dynamic_resolution && live.dynamic_size > 0) {
        ImGui::SameLine();
        ImGui::TextDisabled("now %d%%", int(std::lround(live.dynamic_size * 100)));
    }
    ImGui::BeginDisabled(!live.dynamic_resolution);
    choices("Least", {{"50%", 50}, {"60%", 60}, {"70%", 70}, {"80%", 80}, {"90%", 90}}, live.dynamic_least);
    ImGui::SetItemTooltip("The least dynamic resolution goes to, of the resolution above, a side (the pause screen's "
                          "Minimum Resolution); below it frames are let go late");
    choices("Hold", {{"Off", 0}, {"100%", 100}, {"90%", 90}, {"80%", 80}, {"70%", 70}, {"60%", 60}, {"50%", 50}}, live.dynamic_hold);
    ImGui::SetItemTooltip("Holds dynamic resolution at that much of the resolution above, a side (with Upscale, the part of "
                          "TAA's picture drawn), whatever the load (for comparisons; \"now\" counts the headset's own size)");
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    char other[16]; // (--render-scale's, when it is none of them)
    std::snprintf(other, sizeof other, "%.2fx", double(live.render_scale));
    const char* preset = other;
    for (const Upscaling& u : kUpscaling)
        if (std::fabs(live.render_scale - u.scale) < 0.005f) preset = u.name;
    labeled("Upscaling", [&] {
        if (ImGui::BeginCombo("##upscaling", preset)) {
            for (const Upscaling& u : kUpscaling)
                if (ImGui::Selectable(u.name, preset == u.name)) live.render_scale = u.scale;
            ImGui::EndCombo();
        }
    });
    ImGui::SetItemTooltip("How much of the resolution is drawn, TAA making up the rest from the last frames: Native all "
                          "of it, Quality 67%% a side, Balanced 58%%, Performance 50%%. Changing it takes a moment");
    if (live.eye_width > 0)
        ImGui::TextDisabled("Draws %dx%d", int(std::lround(float(live.eye_width) * live.render_scale)) & ~1,
                            int(std::lround(float(live.eye_height) * live.render_scale)) & ~1);
    if (choices("MSAA", {{"Off", 1}, {"2x", 2}, {"4x", 4}}, live.msaa) && live.msaa == 1) live.taa_car = true;
    ImGui::SetItemTooltip("Samples a pixel: smoother edges. Changing it takes a moment. Without it, TAA takes in the car "
                          "too, whose edges nothing else smooths");
    ImGui::BeginDisabled(!live.taa_available);
    ImGui::Checkbox("TAA", &live.taa);
    ImGui::SetItemTooltip("Temporal antialiasing: each frame blended into the last ones, for steadier fine detail");
    ImGui::BeginDisabled(!live.taa);
    ImGui::Indent();
    ImGui::BeginDisabled(!live.dynamic_available || !live.dynamic_resolution);
    ImGui::Checkbox("Auto", &live.taa_auto);
    ImGui::SetItemTooltip("With dynamic resolution: 2x MSAA in TAA's place while the resolution would be below 75%% with TAA, "
                          "and TAA again once it would hold 80%%");
    if (live.taa_auto && live.taa_auto_off) {
        ImGui::SameLine();
        ImGui::TextDisabled("now 2x MSAA");
    }
    ImGui::Checkbox("Upscale", &live.dynamic_upscale);
    ImGui::SetItemTooltip("With dynamic resolution: TAA enlarges the smaller picture to the resolution above, from the last "
                          "frames, where the headset would stretch it (a comparison: costs TAA's pass at full size)");
    ImGui::BeginDisabled(!live.dynamic_upscale);
    ImGui::Indent();
    labeled("Moving", [&] {
        ImGui::SliderFloat("##taamoving", &live.taa_share_speed, 0.0f, 32.0f, live.taa_share_speed > 0 ? "%.0f px" : "Off",
                           ImGuiSliderFlags_AlwaysClamp);
    });
    ImGui::SetItemTooltip("Enlarging: the new frame counts in full where the picture moves this many pixels a frame, not only "
                          "beside its samples (less blur in motion, less detail)");
    labeled("Near box", [&] {
        ImGui::SliderFloat("##taabox", &live.taa_box_falloff, 0.0f, 3.0f, live.taa_box_falloff > 0 ? "%.1f" : "Off",
                           ImGuiSliderFlags_AlwaysClamp);
    });
    ImGui::SetItemTooltip("Enlarging: the colors the last frames are kept within, the nearer samples counting more (fewer "
                          "trails, less steady)");
    ImGui::Checkbox("Clip", &live.taa_clip);
    ImGui::SetItemTooltip("Enlarging: the last frames' colors moved towards the new ones' until within them, their hue kept "
                          "(else clamped)");
    ImGui::Unindent();
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    ImGui::BeginDisabled(!live.can_sharpen);
    labeled("Sharpen by", [&] { ImGui::Combo("##sharpenby", &live.compositor_sharpen, "RCAS\0Headset\0Headset, best\0"); });
    ImGui::SetItemTooltip("A comparison: the picture sharpened by RCAS (below), or by the headset as it shows it, RCAS left out. "
                          "The headset's has no strength to set");
    ImGui::EndDisabled();
    ImGui::BeginDisabled(live.compositor_sharpen > 0);
    labeled("RCAS", [&] {
        ImGui::SliderFloat("##taarcas", &live.taa_sharpen, 0.0f, 1.0f, live.taa_sharpen > 0 ? "%.2f" : "Off", ImGuiSliderFlags_AlwaysClamp);
    });
    ImGui::SetItemTooltip("The picture sharpened after TAA (FSR's RCAS; the pause screen's Sharpen)");
    ImGui::EndDisabled();
    ImGui::Indent();
    ImGui::Checkbox("By size", &live.taa_sharpen_by_size);
    ImGui::SetItemTooltip("RCAS this strong from 1.5 times the drawn size, less below, none drawn whole; off: this strong at "
                          "every size. The headset's: only while the eyes are drawn smaller; off: always");
    ImGui::Unindent();
    labeled("Blend", [&] { ImGui::SliderFloat("##taablend", &live.taa_blend, 0.04f, 0.5f, "%.2f", ImGuiSliderFlags_AlwaysClamp); });
    ImGui::SetItemTooltip("The new frame's share: lower is steadier, higher smears less");
    labeled("Clamp", [&] { ImGui::SliderFloat("##taaclamp", &live.taa_clamp, 0.5f, 3.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp); });
    ImGui::SetItemTooltip("How far the last frames' colors may be from the new one's: lower leaves fewer trails, higher "
                          "is steadier");
    ImGui::Checkbox("Sharp", &live.taa_sharp);
    ImGui::SetItemTooltip("Less blur while things move; costs more GPU time");
    int sharper = int(std::lround(-live.texture_bias * 4));
    char level[24];
    std::snprintf(level, sizeof level, sharper ? "+%.2f" : "Normal", double(sharper) / 4);
    labeled("Textures", [&] {
        if (ImGui::SliderInt("##textures", &sharper, 0, 6, level, ImGuiSliderFlags_AlwaysClamp)) live.texture_bias = -float(sharper) / 4;
    });
    ImGui::SetItemTooltip("Sharper textures around the car, in mip levels, against TAA's blur; costs more GPU time");
    ImGui::Checkbox("Car too", &live.taa_car);
    ImGui::SetItemTooltip("The car's cabin and outline as well as what is around it: smoother, softer, costs more GPU time");
    ImGui::Unindent();
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    fit("Resolution");
    ImGui::EndChild();

    c.begin("view");
    ImGui::TextDisabled("View");
    ImGui::Checkbox("HUD", &live.hud);
    ImGui::SetItemTooltip("The HUD's modules over the dashboard");
    ImGui::SameLine();
    ImGui::Checkbox("Grass", &live.grass);
    ImGui::SetItemTooltip("The track's cards of grass and bushes; costs more GPU time (2.1 ms at Magione, 0.6 at Brands Hatch)");
    ImGui::BeginDisabled(!live.draw_choice);
    ImGui::Checkbox("Own draw distances", &live.draw_nearest);
    ImGui::SetItemTooltip("The track's pieces drawn by the way to their nearest point; off: AC's rule, to their middle, as from its "
                          "cockpit. Not on a streamed track");
    ImGui::EndDisabled();
    ImGui::Checkbox("Full grid LOD", &live.grid_lod);
    ImGui::SetItemTooltip("The other cars' detail levels at half their distances with 24 cars, less with fewer, as they are with 12");
    ImGui::Checkbox("Shaders by drive", &live.specialized);
    ImGui::SetItemTooltip("The eyes' shaders made without what this drive can never have (rain, haze, shadows, reflection; display or "
                          "linear light), made again when that changes; off: every part read at each draw, as compiled");
    ImGui::BeginDisabled(!live.can_anisotropy);
    choices("Aniso", {{"Off", 1}, {"2x", 2}, {"4x", 4}, {"8x", 8}, {"16x", 16}}, live.anisotropy);
    ImGui::SetItemTooltip("Anisotropic filtering of the world's textures: sharper at a slant (the road ahead), more GPU time; "
                          "Off: trilinear only. Changing it takes a moment (--anisotropy, 4x by default; not kept)");
    ImGui::EndDisabled();
    ImGui::Checkbox("Debug HUD", &live.numbers);
    ImGui::SetItemTooltip("Speed, gear, rpm and frame times over the dashboard");
    ImGui::Checkbox("Record races", &live.record_races);
    ImGui::SetItemTooltip("Each race kept as it was driven, the last 10 (races/ in the app's storage; --record-races)");
    ImGui::Checkbox("Mirrors", &live.mirrors);
    ImGui::SetItemTooltip("The car's mirrors show what is behind (a small picture drawn each frame)");
    ImGui::BeginDisabled(!live.mirrors);
    ImGui::Indent();
    ImGui::Checkbox("Perspective", &live.mirror_perspective);
    ImGui::SetItemTooltip("Each mirror reflects what your eyes would see in it, the car included");
    ImGui::Checkbox("Stereo", &live.mirror_stereo);
    ImGui::SetItemTooltip("A picture for each eye: the mirrors show depth");
    ImGui::Checkbox("Mirror MSAA", &live.mirror_msaa);
    ImGui::SetItemTooltip("Smoother edges in the mirrors (four samples a pixel)");
    ImGui::BeginDisabled(!live.taa || !live.taa_available);
    ImGui::Checkbox("Mirror TAA", &live.taa_mirrors);
    ImGui::SetItemTooltip("Steadier fine detail in the mirrors (with TAA on)");
    ImGui::EndDisabled();
    ImGui::Unindent();
    ImGui::EndDisabled();
    choices("Reflections", {{"Sky", 0}, {"64", 64}, {"128", 128}, {"256", 256}, {"512", 512}}, live.reflection_size);
    ImGui::SetItemTooltip("The reflection map's side, texels: what glass, paint and shiny track surfaces show around the "
                          "car. Sky: the sky alone");
    ImGui::BeginDisabled(live.reflection_size <= 0);
    ImGui::Indent();
    labeled("Updates", [&] {
        ImGui::SliderInt("##reflfaces", &live.reflection_faces, 1, 6, live.reflection_faces >= 6 ? "Every frame" : "%d/6 a frame",
                         ImGuiSliderFlags_AlwaysClamp);
    });
    ImGui::SetItemTooltip("How many of the map's six faces are drawn again each frame: 6 the whole map every frame "
                          "(steadiest at speed, costs the most GPU time)");
    ImGui::Unindent();
    ImGui::EndDisabled();
    fit("View");
    ImGui::EndChild();
}

// The time of day and the light (docs/LIGHTING.md).
void HeadsetMenu::draw_light(float height, Live& live) {
    Columns c({1, 1, 1}, height);
    c.begin("time");
    ImGui::TextDisabled("Time");
    {
        const int minutes = int(live.hours * 60) % (24 * 60);
        char label[32];
        std::snprintf(label, sizeof label, "%d:%02d", minutes / 60, minutes % 60);
        labeled("Time", [&] { live.time_moved = ImGui::SliderFloat("##hours", &live.hours, 0.0f, 23.99f, label, ImGuiSliderFlags_AlwaysClamp); });
        ImGui::SetItemTooltip("The time of day: the sun, the sky and the light follow (from 8:00 to 18:00 as AC draws them)");
        int speed = int(live.time_speed);
        choices("Clock", {{"Still", 0}, {"1x", 1}, {"60x", 60}, {"600x", 600}, {"3600x", 3600}}, speed);
        live.time_speed = float(speed);
        ImGui::SetItemTooltip("How fast the day goes by: the day's seconds a second (60x: a minute a second)");
    }
    // Rain (docs/RAIN.md): its switches are the look's, as the rest of the light's.
    ImGui::Spacing();
    ImGui::TextDisabled("Rain");
    // The splashes' look by hand and the shelter's source, in their own window (draw_splash_tuning), from the heading's line.
    ImGui::SameLine();
    if (ImGui::SmallButton("Rain tuning")) splash_open_ = !splash_open_;
    ImGui::SetItemTooltip("The shelter's source, and sliders for the splashes' look (in the headlamps, their opacity, the far rings), for tuning by eye: not saved");
    ImGui::BeginDisabled(live.look.clouds != light::Look::Clouds::Procedural);
    ImGui::Checkbox("Rain", &live.look.rain);
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Rain from the Enhanced weather's clouds: a dimmer light and a wet road, the tyres' grip less, its sound");
    ImGui::SameLine();
    ImGui::BeginDisabled(!live.look.raining() || !live.look.wet || !live.look.puddles);
    ImGui::Checkbox("Ripples", &live.look.ripples);
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("The rain landing on the road farther off: ripples in the water's mirror, splashes in the lamps' light");
    ImGui::SameLine();
    ImGui::Checkbox("Cars", &live.look.car_wet);
    ImGui::SetItemTooltip("The cars wet: paint, glass and chrome mirroring more and more sharply, tyres and trim darker and glossier");
    ImGui::BeginDisabled(!live.look.raining());
    labeled("Force", [&] {
        ImGui::SliderFloat("##rainforce", &live.rain_force, -0.05f, 0.7f, live.rain_force < 0 ? "Weather's" : "%.2f", ImGuiSliderFlags_AlwaysClamp);
    });
    ImGui::SetItemTooltip("Rain this hard now, the road wet through (0.1 drizzle, 0.3 light, 0.5 heavy); at the left, the weather's");
    ImGui::Checkbox("Wet", &live.look.wet);
    ImGui::SetItemTooltip("The track darker and glossier as it gets wet, the road mirroring what is around");
    ImGui::SameLine();
    ImGui::Checkbox("Drops", &live.look.rain_drops);
    ImGui::SetItemTooltip("Falling rain: streaks about the eyes");
    ImGui::SameLine();
    ImGui::Checkbox("Splashes", &live.look.splashes);
    ImGui::SetItemTooltip("Rain landing about the eyes: crowns on the road, ripples on standing water");
    ImGui::Checkbox("Sound", &live.rain_sound);
    ImGui::SetItemTooltip("Its sound: the rain around, on the roof from inside, the tyres' spray");
    ImGui::SameLine();
    ImGui::Checkbox("Wiper sound", &live.wiper_sound);
    ImGui::SetItemTooltip("The wipers' sound: a thock each stroke, the blade on the glass");
    ImGui::Checkbox("Windscreen", &live.look.windscreen);
    ImGui::SetItemTooltip("Drops on the car's windscreen, blown up it at speed, cleared by its wipers");
    ImGui::SameLine();
    ImGui::Checkbox("Side glass", &live.look.side_glass);
    ImGui::SetItemTooltip("Drops on the car's side, rear and quarter windows too, dragged back along them at speed");
    ImGui::Checkbox("Spray", &live.look.spray);
    ImGui::SetItemTooltip("The haze the cars ahead throw up off a wet road");
    ImGui::SameLine();
    {
        static const char* modes[] = {"Auto", "Off", "Slow", "Fast"};
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6);
        ImGui::Combo("Wipers", &live.wipers, modes, 4);
        ImGui::SetItemTooltip("The wipers: as hard as it rains, or held at a speed");
    }
    ImGui::EndDisabled();
    fit("Time");
    ImGui::EndChild();

    c.begin("look");
    ImGui::TextDisabled("Look");
    {
        const std::string name = live.look.name();
        int preset = name == "vanilla" ? 0 : name == "enhanced" ? 1 : 2;
        const int was = preset;
        choices("Preset", {{"Vanilla", 0}, {"Enhanced", 1}}, preset);
        ImGui::SetItemTooltip("Vanilla: the picture as AC draws it. Enhanced: every enhancement below on");
        if (preset != was) live.look = preset == 1 ? light::Look::enhanced() : light::Look::vanilla();
        if (name == "custom") ImGui::TextDisabled("(custom)");
    }
    ImGui::Checkbox("Linear light", &live.look.linear);
    ImGui::SetItemTooltip("Lit in linear light, as light adds up, instead of as AC draws");
    ImGui::SameLine();
    ImGui::Checkbox("Glints", &live.look.car_glints);
    ImGui::SetItemTooltip("Lamps and headlamps glint on the cars' paint, glass and chrome as sharp as their reflections");
    ImGui::BeginDisabled(!live.has_csp_config);
    ImGui::Checkbox("CSP configs", &live.look.csp_configs);
    ImGui::EndDisabled();
    ImGui::SetItemTooltip(live.has_csp_config ? "The track's Custom Shaders Patch config: lamps, signs and windows glow by the time of day"
                                              : "This track has no Custom Shaders Patch config");
    ImGui::SameLine();
    ImGui::BeginDisabled(!live.look.raining() || !live.look.wet);
    ImGui::Checkbox("Puddles", &live.look.puddles);
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("In the rain, water standing in the road's dips and low edges, a mirror; its drained parts damp");
    {
        int headlamps = int(live.look.headlamps);
        choices("Headlamps", {{"Off", 0}, {"On", 1}, {"High", 2}}, headlamps);
        live.look.headlamps = light::Look::Headlamps(headlamps);
        ImGui::SetItemTooltip("Each car's headlamps light what is ahead of it; High: yours on high beam (Y steps them in a drive)");
    }
    {
        int clouds = int(live.look.clouds);
        choices("Weather", {{"Vanilla", 0}, {"Enhanced", 1}}, clouds);
        live.look.clouds = light::Look::Clouds(clouds);
        ImGui::SetItemTooltip("Vanilla: the game's cloud pictures. Enhanced: our own procedural clouds drifting in the wind, and the rain they let fall");
    }
    labeled("Lights", [&] {
        ImGui::SliderInt("##lightsper", &live.lights_per_tile, 0, 16, live.lights_per_tile == 0 ? "None" : "%d a tile", ImGuiSliderFlags_AlwaysClamp);
    });
    ImGui::SetItemTooltip("The most lamps and headlamps that light one 16 m square (for measuring their cost; 16 as made)");
    ImGui::Checkbox("Ground lights", &live.ground_lights);
    ImGui::SetItemTooltip("Lamps and headlamps on the ground added up in maps fixed in the world about the car: steady and fine far down the road");
    ImGui::SameLine();
    ImGui::Checkbox("Show", &live.ground_show);
    ImGui::SetItemTooltip("Tints the pixels that take them, by the map's level: green nearest, then blue, red, yellow");
    ImGui::Checkbox("Lights at low resolution", &live.lights_low);
    ImGui::SetItemTooltip("Lamps and headlamps added up at space warp's smaller picture, each pixel lighting its own surface by them: far cheaper");
    ImGui::BeginDisabled(!live.lights_low);
    ImGui::Indent();
    {
        constexpr float scales[] = {1, 1.5f, 2, 3};
        constexpr int n = int(std::size(scales));
        int step = 0;
        for (int k = 0; k < n; ++k)
            if (std::fabs(scales[k] - live.lights_scale) < std::fabs(scales[step] - live.lights_scale)) step = k;
        char shown[24];
        std::snprintf(shown, sizeof shown, scales[step] == 1 ? "x1 (as made)" : "x%g", double(scales[step]));
        labeled("Detail", [&] {
            if (ImGui::SliderInt("##lightsscale", &step, 0, n - 1, shown, ImGuiSliderFlags_AlwaysClamp)) live.lights_scale = scales[step];
        });
    }
    ImGui::SetItemTooltip("That picture's size a side, times space warp's: sharper lamp pools and cones, the lights' cost times the size "
                          "squared (space warp's motion drawn at that size too)");
    ImGui::Checkbox("Twice the rows", &live.lights_fine);
    ImGui::SetItemTooltip("Each frame's light held steady at a grid of twice the rows (light_low_fine.frag): finer down the road, "
                          "about half a millisecond on the Quest 3");
    ImGui::Unindent();
    ImGui::EndDisabled();
    // (Kept by a restart: the drive menu's next drive takes it.)
    chosen_.look = current_.look = live.look;
    chosen_.light_levels = current_.light_levels = live.light_levels;
    fit("Look");
    ImGui::EndChild();

    // How strong the light is, for tuning by eye (docs/LIGHTING.md "Levels by hand", "Cabins").
    c.begin("levels");
    ImGui::TextDisabled("Levels");
    ImGui::BeginDisabled(!live.look.linear);
    ImGui::Checkbox("Cabin bounce", &live.look.cabin_bounce);
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("The sun's light thrown back into the cars' cabins by the road about them (in linear light)");
    ImGui::SameLine();
    ImGui::Checkbox("Shade", &live.look.sky_shade);
    ImGui::SetItemTooltip("The shade by day as blue as the sky that lights it, as bright as before (in linear light)");
    ImGui::Checkbox("Sun glare", &live.look.sun_glare);
    ImGui::SetItemTooltip("The sun's disc and its glare, clouds before it lit through, the sky about it no longer flat white");
    ImGui::SameLine();
    ImGui::Checkbox("Shadow LOD", &live.light_shadows);
    ImGui::SetItemTooltip("The cars' shadows drawn from simpler meshes: ours within 3 mm, the others' plainest level; off: from the "
                          "meshes drawn");
    ImGui::Checkbox("Sun haze", &live.look.sun_haze);
    ImGui::SetItemTooltip("Far things go into a bright, warm haze towards the sun, the weather's own away from it");
    ImGui::SameLine();
    ImGui::Checkbox("Cloud shade", &live.look.cloud_shade);
    ImGui::SetItemTooltip("The clouds' shadows where each falls on the track; off: all of it darker as one passes the car");
    ImGui::Checkbox("Real sky", &live.look.simulated_sky);
    ImGui::SetItemTooltip("The day's sky from the sunlight the air scatters, as bright as the weather's");
    ImGui::SameLine();
    ImGui::Checkbox("Moonlit sky", &live.look.moonlit_sky);
    ImGui::SetItemTooltip("The night sky and the moonlight brighter the higher the moon is, the sky brighter about it");
    ImGui::Checkbox("Moon shadows", &live.moon_shadows);
    ImGui::SetItemTooltip("Shadows cast by the moon by night (its shadow maps drawn as the sun's); off: none, its light everywhere");
    ImGui::SameLine();
    ImGui::BeginDisabled(!live.lights_low);
    // (The lights at low resolution's, in the Look column above: here for the room.)
    ImGui::Checkbox("Lean", &live.low_forms);
    ImGui::SetItemTooltip("The lamps' shader at low resolution without what a mesh does not use: the lights on the ground only for "
                          "the ground, no search for a texel at a pixel's depth; off: every mesh in the whole form, as before");
    ImGui::EndDisabled();
    {
        // The levels as chosen go to the log too, as the options that give them.
        bool chosen = false;
        float moon = live.light_levels.moon * 100;
        labeled("Moonlight", [&] {
            if (ImGui::SliderFloat("##moonlight", &moon, 0, 200, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) live.light_levels.moon = moon / 100;
        });
        chosen |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SetItemTooltip("The moon's light at night on the road, the cars and the clouds (100%% as made)");
        float night_sky = live.light_levels.night_sky * 100;
        labeled("Night sky", [&] {
            if (ImGui::SliderFloat("##night-sky", &night_sky, 0, 200, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) live.light_levels.night_sky = night_sky / 100;
        });
        chosen |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SetItemTooltip("The night sky's own brightness: the sky, its clouds and the far haze, not the stars, the moon or its light (100%% as made)");
        float stars = live.light_levels.stars * 100;
        labeled("Stars", [&] {
            if (ImGui::SliderFloat("##stars", &stars, 0, 200, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) live.light_levels.stars = stars / 100;
        });
        chosen |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SetItemTooltip("The stars' brightness (100%% as made)");
        float moon_glow = live.light_levels.moon_glow * 100;
        labeled("Moon glow", [&] {
            if (ImGui::SliderFloat("##moon-glow", &moon_glow, 0, 200, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) live.light_levels.moon_glow = moon_glow / 100;
        });
        chosen |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SetItemTooltip("The moon's glare, and its light within the clouds before it (100%% as made; with Moonlit sky)");
        if (chosen)
            std::printf("light levels: --moonlight %.2f --night-sky %.2f --stars %.2f --moon-glow %.2f\n", double(live.light_levels.moon),
                        double(live.light_levels.night_sky), double(live.light_levels.stars), double(live.light_levels.moon_glow));
    }
    fit("Levels");
    ImGui::EndChild();
}

// The eyes' exposure following the light ahead (docs/LIGHTING.md "Exposure").
void HeadsetMenu::draw_exposure(float height, Live& live) {
    Columns c({1, 1}, height);
    light::ExposureTuning& e = live.light_levels.exposure;
    bool chosen = false;
    const auto slider = [&](const char* name, const char* id, float& value, float least, float most, const char* shown, const char* tip) {
        labeled(name, [&] { ImGui::SliderFloat(id, &value, least, most, shown, ImGuiSliderFlags_AlwaysClamp); });
        chosen |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SetItemTooltip("%s", tip);
    };
    // The day's or the night's, each its own curve, aim and limits; what both share in the other column.
    if (exposure_side_ < 0) exposure_side_ = live.night > 0.5f ? 1 : 0;
    c.begin("exposure");
    choices("For", {{"Day", 0}, {"Night", 1}}, exposure_side_);
    ImGui::SetItemTooltip("Whose settings these are; dusk goes from the one to the other");
    const bool night = exposure_side_ == 1;
    light::ExposureTuning::Night& n = e.night;
    ImGui::BeginDisabled(!live.look.linear);
    ImGui::Checkbox("Follow the light", night ? &live.look.night_exposure : &live.look.exposure);
    ImGui::SetItemTooltip("%s", night ? "The picture darker in lit places, a little brighter where nothing is lit (in linear light)"
                                      : "The picture brighter where the world ahead is dark, the bright sky bent short of white (in linear light)");
    ImGui::EndDisabled();
    const bool follows = live.night > 0.5f ? live.look.night_exposure : live.look.exposure;
    if (follows && live.exposure_met) ImGui::Text("%s %.1f, exposure %+.2f stops", live.exposure_by_eyes ? "Eyes see" : "Light ahead", double(live.exposure_light), double(live.exposure_stops));
    else ImGui::TextDisabled("Not following");
    // (The player's Tonemapping's until chosen here; choosing that again goes back to following it.)
    using Curve = light::ExposureTuning::Curve;
    const light::ExposureTuning made = light::ExposureTuning{}.toned(live.look.filmic), now = e.toned(live.look.filmic);
    const Curve as_set = night ? made.night.curve : made.curve;
    int curve = int(night ? now.night.curve : now.curve);
    if (night ? choices("Curve", {{"Off", -1}, {"Soft", 0}, {"White held", 1}, {"ACES", 2}, {"No toe", 4}, {"AgX", 3}}, curve)
              : choices("Curve", {{"Soft", 0}, {"White held", 1}, {"ACES", 2}, {"AgX", 3}}, curve))
        (night ? n.curve : e.curve) = Curve(curve) == as_set ? Curve::Set : Curve(curve), chosen = true;
    if (night) ImGui::SetItemTooltip("With Follow or without. No toe: ACES with the dark left as it is. White held does nothing unless the picture is brightened");
    ImGui::BeginDisabled(Curve(curve) != Curve::Agx);
    slider("Punch", "##exposure-punch", e.punch, 0, 2, "%.1f", "AgX's contrast and saturation, day and night (0: its own, soft; 1: its Punchy look; more past it)");
    e.punch = std::round(e.punch * 5) / 5; // (by 0.2, as the shader takes it)
    ImGui::EndDisabled();
    slider("Strength", "##exposure-strength", night ? n.strength : e.strength, 0, 1, "%.2f", "How much of the difference it makes up (0: none, the bend alone; 1: every place as bright)");
    slider("Even at", "##exposure-target", night ? n.target : e.target, night ? -13.0f : -8.0f, night ? -3.0f : -1.0f, "%.1f", "The light drawn as it is: darker places go brighter, brighter ones darker");
    slider("Brightest", "##exposure-lightest", night ? n.lightest : e.lightest, 0, 3, "+%.2f stops", "The most it brightens (+1: twice the light)");
    slider("Darkest", "##exposure-darkest", night ? n.darkest : e.darkest, 0, 3, "-%.2f stops", "The most it darkens");
    slider("Takes", "##exposure-seconds", night ? n.seconds : e.seconds, 0.1f, 5, "%.1f s", "How long it takes to follow (half that into the light)");
    fit("Exposure");
    ImGui::EndChild();
    c.begin("exposure-both");
    ImGui::TextDisabled("Day and night");
    int by = e.by_head ? 1 : 0, from = e.by_eyes ? 1 : 0;
    if (choices("Meters", {{"Map", 0}, {"Eyes", 1}}, from)) e.by_eyes = from == 1, chosen = true;
    ImGui::SetItemTooltip("Eyes: what is seen, the cabin too, about the way the head looks (needs TAA, else the map)");
    ImGui::BeginDisabled(e.by_eyes);
    if (choices("Follows", {{"Car", 0}, {"Head", 1}}, by)) e.by_head = by == 1, chosen = true;
    ImGui::EndDisabled();
    slider("Window", "##exposure-window", e.window, 5, 90, "%.0f deg", "How far about the way ahead it looks: smaller, the middle alone");
    float hue = e.hue * 100;
    slider("ACES hue", "##exposure-hue", hue, 0, 100, "%.0f%%", "How far a bright colour keeps its own hue under ACES (0: as ACES has it, reds going orange; 100: all of it)");
    e.hue = hue / 100;
    float shade = e.shade * 100;
    slider("ACES shade", "##exposure-shade", shade, 0, 100, "%.0f%%", "How far ACES lets its darkest up where the light ahead is dark, a forest or a shaded hill (0: never, they go to black)");
    e.shade = shade / 100;
    ImGui::BeginDisabled(!live.look.linear);
    ImGui::Checkbox("Hard sun", &live.look.hard_sun);
    ImGui::SetItemTooltip("The day's sun a third stronger, its shade a third deeper (in linear light)");
    ImGui::EndDisabled();
    // The shade's light (light::LightLevels), here beside what follows it: the day's one while the exposure follows, another without.
    bool ambient_chosen = false;
    float& ambient = live.look.exposure ? live.light_levels.ambient_exposed : live.light_levels.ambient;
    ImGui::BeginDisabled(!live.look.linear);
    labeled("Ambient", [&] { ImGui::SliderFloat("##ambient", &ambient, 0.05f, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp); });
    ambient_chosen |= ImGui::IsItemDeactivatedAfterEdit();
    ImGui::SetItemTooltip("The light in the shade by day, of the weather's (as made 0.50 while the exposure follows, 0.15 without: each its own)");
    float night_ambient = live.light_levels.night_ambient * 100;
    labeled("Night ambient", [&] {
        if (ImGui::SliderFloat("##night-ambient", &night_ambient, 0, 400, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) live.light_levels.night_ambient = night_ambient / 100;
    });
    ambient_chosen |= ImGui::IsItemDeactivatedAfterEdit();
    ImGui::SetItemTooltip("The night's own light where neither the moon nor a lamp reaches (100%% as made)");
    ImGui::EndDisabled();
    if (ambient_chosen) std::printf("light levels: --linear-ambient %.2f --night-ambient %.2f\n", double(ambient), double(live.light_levels.night_ambient));
    if (ImGui::Button("As made")) {
        const light::LightLevels made;
        e = {}, chosen = true;
        live.light_levels.ambient = made.ambient, live.light_levels.ambient_exposed = made.ambient_exposed, live.light_levels.night_ambient = made.night_ambient;
    }
    ImGui::SetItemTooltip("Every value here back, the day's and the night's; not the two Follows nor Hard sun");
    const light::ExposureTuning used = e.toned(live.look.filmic);
    if (chosen)
        std::printf("exposure: --exposure-tuning %.2f,%.2f,%.2f,%.2f,%.0f,%.2f --exposure-by %s --exposure-curve %s --exposure-punch %.1f --aces-hue %.2f --aces-shade %.2f --night-exposure-tuning %.2f,%.2f,%.2f,%.2f,%.2f --night-curve %s\n",
                    double(e.strength), double(e.target), double(e.darkest), double(e.lightest), double(e.window), double(e.seconds), e.by_eyes ? "eyes" : e.by_head ? "head" : "car",
                    light::ExposureTuning::kCurveNames[int(used.curve)], double(e.punch), double(e.hue), double(e.shade), double(n.strength), double(n.target), double(n.darkest), double(n.lightest), double(n.seconds),
                    used.night.curve == Curve::None ? "off" : light::ExposureTuning::kCurveNames[int(used.night.curve)]);
    // (As the light's page: kept by a restart.)
    chosen_.look = current_.look = live.look;
    chosen_.light_levels = current_.light_levels = live.light_levels;
    fit("Day and night");
    ImGui::EndChild();
}

// The motion wheel and what the controllers carry.
void HeadsetMenu::draw_wheel(float height, Live& live) {
    Columns c({1.0f, 1.0f}, height);
    c.begin("wheel");
    ImGui::TextDisabled("Wheel");
    labeled("Turn", [&] { ImGui::SliderInt("##wheel", &live.wheel_degrees, 90, 900, "%d\xC2\xB0", ImGuiSliderFlags_AlwaysClamp); });
    ImGui::SetItemTooltip("The motion wheel's turn from full left to full right");
    if (live.car_wheel_degrees > 0 && live.car_wheel_degrees < live.wheel_degrees)
        ImGui::TextDisabled("This car: %d\xC2\xB0 max", live.car_wheel_degrees);
    // (The motion wheel's alone: Motion's profile.)
    feel::HapticProfile& wheel = live.haptics.motion;
    ImGui::Checkbox("Lock cue", &wheel.lock_cue);
    ImGui::SetItemTooltip("The controllers click as the hands reach the wheel's lock and push back past it");
    ImGui::BeginDisabled(!wheel.lock_cue);
    ImGui::Indent();
    labeled("Strength", [&] { ImGui::SliderFloat("##lockstrength", &wheel.lock_strength, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp); });
    ImGui::Unindent();
    ImGui::EndDisabled();
    ImGui::Checkbox("Steering push", &wheel.steer_push);
    ImGui::SetItemTooltip("The controllers carry the car's steering force: stronger as the front tires work, lighter as "
                          "they reach their grip");
    ImGui::BeginDisabled(!wheel.steer_push);
    ImGui::Indent();
    labeled("Strength", [&] { ImGui::SliderFloat("##pushstrength", &wheel.steer_push_strength, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp); });
    labeled("Frequency", [&] { ImGui::SliderFloat("##pushhz", &live.steer_push_hz, 55.0f, 200.0f, "%.0f Hz", ImGuiSliderFlags_AlwaysClamp); });
    ImGui::SetItemTooltip("The push's frequency: lower reads as a push, higher as a buzz");
    ImGui::Checkbox("Car's own level", &wheel.push_car_level);
    ImGui::SetItemTooltip("Full at the most this car makes within its grip at its speed (measured once a car), not at 8 N m for every car");
    ImGui::Checkbox("Light past grip", &wheel.push_light);
    ImGui::SetItemTooltip("Lighter as the front tires pass their grip (from 0.8 of it to 1.2)");
    ImGui::BeginDisabled(!wheel.push_light);
    labeled("Lighter by", [&] { ImGui::SliderFloat("##pushlight", &wheel.push_light_strength, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp); });
    ImGui::EndDisabled();
    ImGui::Unindent();
    ImGui::EndDisabled();
    ImGui::BeginDisabled(!wheel.lock_cue && !wheel.steer_push);
    labeled("Other hand", [&] { ImGui::SliderFloat("##otherhand", &live.other_hand, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp); });
    ImGui::SetItemTooltip("How much of the lock's and the push's resistance the hand away from the turn feels");
    ImGui::EndDisabled();
    if (ImGui::Button("Vibration test")) vibration_open_ = !vibration_open_;
    ImGui::SetItemTooltip("Tones, sweeps and clicks on the controllers, to feel how they answer");
    ImGui::SameLine();
    if (ImGui::Button("Stick steering")) pad_steering_open_ = !pad_steering_open_;
    ImGui::SetItemTooltip("The thumbstick's steering assist (Advanced Gamepad Assist's), by hand: not saved");
    fit("Wheel");
    ImGui::EndChild();

    c.begin("cues");
    ImGui::TextDisabled("Cues");
    // Motion's (the grips on the wheel) or Stick's (the stick steering): the one in use first.
    if (!cue_profile_) cue_profile_ = live.steering;
    const auto profile = [&](const char* label, feel::Steering which) {
        if (ImGui::RadioButton(label, *cue_profile_ == which)) cue_profile_ = which;
        if (live.steering == which) ImGui::SetItemTooltip("In use: the last driven with");
    };
    profile(live.steering == feel::Steering::Motion ? "Motion (in use)" : "Motion", feel::Steering::Motion);
    ImGui::SameLine();
    profile(live.steering == feel::Steering::Stick ? "Stick (in use)" : "Stick", feel::Steering::Stick);
    feel::HapticProfile& p = live.haptics[*cue_profile_];
    ImGui::Checkbox("Tire cues", &p.tire_cues);
    ImGui::SetItemTooltip("The controllers tell the tires at their limits, on each tire's side: a faint cue as the limit "
                          "nears, strong past it");
    ImGui::BeginDisabled(!p.tire_cues);
    ImGui::Indent();
    cue("Lock-up", "##lockup", &p.lockup_cue, "A low judder as a tire brakes past its grip");
    cue("Wheelspin", "##spin", &p.spin_cue, "A higher buzz as a tire spins past its grip, quicker as it spins up");
    cue("Rear sliding", "##slide", &p.slide_cue, "A high rough texture as a rear tire slides past its grip");
    ImGui::Unindent();
    ImGui::EndDisabled();
    ImGui::Checkbox("Road", &p.road_feel);
    ImGui::SetItemTooltip("The controllers carry the road under each front wheel: bumps and kerbs, and the texture of "
                          "rough surfaces");
    ImGui::BeginDisabled(!p.road_feel);
    ImGui::Indent();
    cue("Bumps", "##bumps", &p.bump_cue, "Each front wheel's quick movements: bumps and raised kerbs");
    cue("Surfaces", "##surfaces", &p.surface_cue, "The track's own texture for kerbs, drains and rough ground");
    ImGui::Unindent();
    ImGui::EndDisabled();
    ImGui::Checkbox("Impacts", &p.impacts);
    ImGui::SetItemTooltip("The controllers carry the body's hits and scrapes against walls and the ground, on the side "
                          "they come from");
    ImGui::BeginDisabled(!p.impacts);
    ImGui::Indent();
    cue("Hits", "##hits", &p.hit_cue, "A knock sized by how hard the body hits; a hard one thumps after");
    cue("Scrapes", "##scrapes", &p.scrape_cue, "A grind while the body slides along a wall or the ground");
    ImGui::Unindent();
    ImGui::EndDisabled();
    ImGui::Checkbox("Shift kick", &p.shift_kick);
    ImGui::SetItemTooltip("A knock on both hands as each gear goes in, firmer under throttle");
    ImGui::BeginDisabled(!p.shift_kick);
    ImGui::Indent();
    cue("Strength", "##shift", &p.shift_cue, "The kick at full throttle; half that with the throttle shut");
    ImGui::Unindent();
    ImGui::EndDisabled();
    ImGui::Checkbox("ABS pulse", &p.abs_pulse);
    ImGui::SetItemTooltip("Regular knocks on the brake's hand (the left) while the ABS lets the brakes go");
    ImGui::BeginDisabled(!p.abs_pulse);
    ImGui::Indent();
    cue("Strength", "##abs", &p.abs_cue, "The knocks with the ABS at work a third of the time or more");
    ImGui::Unindent();
    ImGui::EndDisabled();
    fit("Cues");
    ImGui::EndChild();
}

void HeadsetMenu::reset_live(Tab tab, Live& live) {
    const int t = int(tab);
    const auto h = quest_defaults();
    const DriveOptions d;
    if (t == 0) {
        live.hours = d.hours; live.time_moved = true; live.time_speed = d.time_speed;
    } else if (t == 1) {
        live.hud = h.hud;
        live.numbers = h.debug_hud;
        live.mirrors = h.mirrors;
        live.mirror_perspective = h.mirror_perspective;
        live.mirror_stereo = h.mirror_stereo;
        live.space_warp = h.space_warp;
        live.half_rate = h.half_rate;
        live.warp_head_only = h.warp_head_only;
        live.space_warp_edges = h.space_warp_edges;
        live.space_warp_near_only = h.space_warp_near_only;
        live.space_warp_margin = h.space_warp_margin;
        live.space_warp_reach = h.space_warp_reach;
        live.space_warp_limit = h.space_warp_limit;
        live.taa = h.taa;
        live.taa_blend = h.taa_blend;
        live.taa_clamp = h.taa_clamp;
        live.taa_sharp = h.taa_sharp;
        live.taa_share_speed = h.taa_share_speed;
        live.taa_box_falloff = h.taa_box_falloff;
        live.taa_clip = h.taa_clip;
        live.taa_sharpen = h.taa_sharpen;
        live.taa_sharpen_by_size = h.taa_sharpen_by_size;
        live.compositor_sharpen = h.compositor_sharpen;
        live.texture_bias = h.texture_bias;
        live.taa_auto = h.taa_auto;
        live.taa_car = h.taa_car;
        live.taa_mirrors = h.taa_mirrors;
        live.grass = h.grass;
        live.draw_nearest = h.draw_nearest;
        live.specialized = h.specialized;
        live.anisotropy = h.anisotropy;
        live.msaa = h.msaa;
        live.reflection_size = h.reflection_size;
        live.reflection_faces = h.reflection_faces;
        live.render_scale = h.render_scale;
        live.dynamic_resolution = h.dynamic_resolution;
        live.dynamic_upscale = h.dynamic_upscale;
        live.dynamic_hold = h.dynamic_hold;
        live.dynamic_least = h.dynamic_least;
        live.eye_scale = h.eye_scale;
        live.refresh_hz = h.refresh_hz;
        live.record_races = h.record_races;
        live.mirror_msaa = h.mirror_msaa > 1;
        live.grid_lod = d.other_cars.full_grid < 1;
    } else if (t == 2) {
        live.hours=d.hours; live.time_moved=true; live.time_speed=d.time_speed;
        live.moon_shadows = h.moon_shadows;
        live.light_shadows = h.light_shadows;
        live.lights_per_tile = h.lights_per_tile;
        live.lights_low = h.lights_low;
        live.low_forms = h.low_forms;
        live.ground_lights = h.ground_lights;
        live.ground_show = h.ground_show;
        live.lights_scale = h.lights_scale;
        live.lights_fine = h.lights_low_fine[0] > 1 || h.lights_low_fine[1] > 1;
        live.look = d.look;
        live.rain_force = -1; live.rain_sound = d.rain.sound;
        live.wipers = int(d.rain.wipers); live.wiper_sound = d.rain.wiper_sound;
        live.drawn_shelter = d.rain.drawn_shelter;
        live.light_levels.moon = d.light_levels.moon; live.light_levels.night_sky = d.light_levels.night_sky;
        live.light_levels.stars = d.light_levels.stars; live.light_levels.moon_glow = d.light_levels.moon_glow;
    } else if (t == 3) {
        live.light_levels.exposure = d.light_levels.exposure;
        live.light_levels.ambient = d.light_levels.ambient;
        live.light_levels.ambient_exposed = d.light_levels.ambient_exposed;
        live.light_levels.night_ambient = d.light_levels.night_ambient;
        live.look.exposure = d.look.exposure; live.look.night_exposure = d.look.night_exposure;
        live.look.hard_sun = d.look.hard_sun; live.look.filmic = d.look.filmic;
    } else {
        live.wheel_degrees = h.wheel_degrees;
        live.haptics = h.haptics;
        live.steer_push_hz = h.steer_push_hz;
        live.other_hand = h.other_hand;
    }
}

void HeadsetMenu::reset_all(Live& live) {
    for (int t = 0; t < kTabs; ++t) reset_live(Tab(t), live);
    const DriveOptions d;
    live.fade_sky = quest_defaults().fade_sky;
    live.splash = d.rain.splash;
    live.splash_reach = d.rain.splash_reach;
    live.drawn_shelter = d.rain.drawn_shelter;
    live.pad_steering = d.pad_steering;
    live.vibration = Live::Vibration{};
    live.vibration.stop = true;
    live.reset_all_requested = true;
}

HeadsetMenu::Action HeadsetMenu::draw(int w, int h, double dt, const Pointer& pointer, Live& live, const std::string& status,
                                      bool busy) {
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(float(w), float(h));
    io.DeltaTime = float(std::clamp(dt, 1e-4, 0.1));
    if (pointer.on) io.AddMousePosEvent(pointer.u * float(w), pointer.v * float(h));
    else io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    io.AddMouseButtonEvent(0, pointer.on && pointer.pressed);
    // The pads (the controllers' own among them): the left stick moves between controls, A presses, B backs out; the
    // right stick scrolls what the pointer is on.
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    bool pads = false, keys[6] = {};
    float scroll = 0;
    for (int i = 0; i < count; ++i) {
        SDL_Gamepad* p = SDL_GetGamepadFromID(ids[i]);
        if (!p) continue;
        pads = true;
        const auto axis = [&](SDL_GamepadAxis a) { return float(SDL_GetGamepadAxis(p, a)) / 32767.0f; };
        const float x = axis(SDL_GAMEPAD_AXIS_LEFTX), y = axis(SDL_GAMEPAD_AXIS_LEFTY);
        keys[0] |= x < -0.6f, keys[1] |= x > 0.6f, keys[2] |= y < -0.6f, keys[3] |= y > 0.6f;
        keys[4] |= SDL_GetGamepadButton(p, SDL_GAMEPAD_BUTTON_SOUTH);
        keys[5] |= SDL_GetGamepadButton(p, SDL_GAMEPAD_BUTTON_EAST);
        const float r = axis(SDL_GAMEPAD_AXIS_RIGHTY);
        if (std::fabs(r) > std::fabs(scroll)) scroll = r;
    }
    SDL_free(ids);
    if (pads) io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    else io.BackendFlags &= ~ImGuiBackendFlags_HasGamepad;
    io.AddKeyEvent(ImGuiKey_GamepadDpadLeft, keys[0]);
    io.AddKeyEvent(ImGuiKey_GamepadDpadRight, keys[1]);
    io.AddKeyEvent(ImGuiKey_GamepadDpadUp, keys[2]);
    io.AddKeyEvent(ImGuiKey_GamepadDpadDown, keys[3]);
    io.AddKeyEvent(ImGuiKey_GamepadFaceDown, keys[4]);
    io.AddKeyEvent(ImGuiKey_GamepadFaceRight, keys[5]);
    if (pointer.on && std::fabs(scroll) > 0.2f) io.AddMouseWheelEvent(0, -scroll * float(io.DeltaTime) * 12.0f);

    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui::NewFrame();
    Action action = Action::None;
    bool reset_requested = false;
    const ImVec2 size(std::min(float(w) - 40, 1200.0f), std::min(float(h) - 40, 660.0f));
    ImGui::SetNextWindowPos(ImVec2(float(w) * 0.5f, float(h) * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.92f);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    if (ImGui::Begin("open-ac", nullptr, flags)) {
        auto find = [](const std::vector<Entry>& list, const std::string& folder, const std::string& layout) -> std::string {
            for (const Entry& e : list)
                if (e.folder == folder && e.layout == layout) return e.name;
            return fs::path(folder).filename().string();
        };
        const int q = quarter_hours(current_.hours);
        char now[96];
        std::snprintf(now, sizeof now, ", %d:%02d", q / 4, q % 4 * 15);
        ImGui::TextDisabled("Driving");
        ImGui::SameLine();
        ImGui::TextUnformatted((find(cars_, current_.car, "") + " at " + find(tracks_, current_.track, current_.layout) + ", " +
                                find(weathers_, current_.weather, "") + now)
                                   .c_str());
        ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - 120 - ImGui::GetStyle().ItemSpacing.x - 120);
        if (ImGui::Button("Fades", ImVec2(120, 0))) fades_open_ = !fades_open_;
        ImGui::SameLine();
        if (ImGui::Button("Back", ImVec2(120, 0))) action = Action::Back;
        ImGui::Separator();

        const float footer = ImGui::GetFrameHeight() * 1.6f + ImGui::GetStyle().ItemSpacing.y * 3;
        cut_off_.clear();
        // Its pages: each the panel's whole width, in columns that scroll up and down and are measured across (fit).
        const ImVec2 tab_padding(28, 12); // (tabs big enough to point at: the bar's height and each tab's)
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, tab_padding);
        const bool tabs = ImGui::BeginTabBar("pages");
        ImGui::PopStyleVar();
        if (tabs) {
            static const char* const kNames[kTabs] = {"Drive", "Display", "Light", "Exposure", "Wheel"};
            for (int t = 0; t < kTabs; ++t) {
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, tab_padding);
                const bool open = ImGui::BeginTabItem(kNames[t], nullptr, show_ == t ? ImGuiTabItemFlags_SetSelected : 0);
                ImGui::PopStyleVar();
                if (!open) continue;
                const float page_h = std::max(ImGui::GetContentRegionAvail().y - footer, ImGui::GetFrameHeight());
                if (t == 0) draw_drive(page_h);
                else if (t == 1) draw_display(page_h, live);
                else if (t == 2) draw_light(page_h, live);
                else if (t == 3) draw_exposure(page_h, live);
                else draw_wheel(page_h, live);
                ImGui::EndTabItem();
            }
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12, 12));
            reset_requested = ImGui::TabItemButton("Reset to default", ImGuiTabItemFlags_Trailing | ImGuiTabItemFlags_NoTooltip);
            ImGui::PopStyleVar();
            ImGui::EndTabBar();
        }
        show_ = -1;
        scroll_to_ = false;

        ImGui::Separator();
        const bool changed = chosen_.car != current_.car || chosen_.skin != current_.skin || chosen_.track != current_.track ||
                             chosen_.layout != current_.layout || chosen_.weather != current_.weather || chosen_.made != current_.made ||
                             chosen_.hours != current_.hours ||
                             std::fabs(live.eye_scale - live.eye_scale_now) > 1e-3f;
        const ImVec2 button(220, ImGui::GetFrameHeight() * 1.6f);
        ImGui::BeginDisabled(busy);
        if (changed) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.48f, 0.30f, 1.0f));
        if (ImGui::Button("Restart", button)) action = Action::Restart;
        if (changed) ImGui::PopStyleColor();
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Reset car", button)) action = Action::ResetCar;
        ImGui::SameLine();
        if (ImGui::Button("Recenter", button)) action = Action::Recenter;
        ImGui::SameLine();
        ImGui::BeginDisabled(busy);
        if (ImGui::Button("Launcher", button)) action = Action::Leave;
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        if (!status.empty()) ImGui::TextUnformatted(status.c_str());
        else if (changed) ImGui::TextDisabled("Restart to drive these");
        fit("panel", true);
    }
    ImGui::End();
    if (cut_off_ != cut_logged_) { // (once for each change: a new option that does not fit shows at once)
        cut_logged_ = cut_off_;
        for (const std::string& c : cut_off_) std::printf("debug panel: cut off: %s\n", c.c_str());
    }
    if (vibration_open_) draw_vibration(w, h, live.vibration);
    if (live.splash_open) splash_open_ = true;
    if (splash_open_) draw_splash_tuning(w, h, live);
    if (live.fades_open) fades_open_ = true;
    if (fades_open_) draw_fades(w, h, live, action);
    if (live.pad_steering_open) pad_steering_open_ = true;
    if (pad_steering_open_) draw_pad_steering(w, h, live);
    if (reset_requested) {
        reset_all(live);
        const launcher::Session d;
        chosen_.weather = d.weather;
        chosen_.hours = float(d.time) / 60; chosen_.time_speed = float(d.time_speed);
        chosen_.look = live.look; chosen_.made = light::MadeWeather{d.clouds};
        chosen_.rain.forced.reset(); chosen_.fog_km = d.fog_km; chosen_.wind = d.wind; chosen_.storm = d.storm;
        chosen_.clouds.weather.coverage = d.clouds;
        chosen_.rain.splash = live.splash; chosen_.rain.splash_reach = live.splash_reach;
        chosen_.rain.sound = live.rain_sound; chosen_.rain.wipers = light::RainOptions::Wipers(live.wipers);
        chosen_.rain.wiper_sound = live.wiper_sound; chosen_.rain.drawn_shelter = live.drawn_shelter;
        chosen_.light_levels = live.light_levels; chosen_.pad_steering = live.pad_steering;
        pad_strength_ = 0.5f;
    }
    ImGui::Render();
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer_);
    if (action == Action::Back) scroll_to_ = true;
    return action;
}

void HeadsetMenu::draw_vibration(int w, int h, Live::Vibration& v) {
    ImGui::SetNextWindowPos(ImVec2(float(w) * 0.5f, float(h) * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(float(w) * 0.42f, 0), ImGuiCond_Appearing);
    if (!ImGui::Begin("Vibration test", &vibration_open_, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    ImGui::TextDisabled("Signal");
    ImGui::RadioButton("Tone", &v.signal, 0);
    ImGui::SameLine();
    ImGui::RadioButton("Sweep", &v.signal, 1);
    ImGui::SameLine();
    ImGui::RadioButton("Clicks", &v.signal, 2);
    ImGui::TextDisabled("Hands");
    ImGui::RadioButton("Left", &v.hands, 1);
    ImGui::SameLine();
    ImGui::RadioButton("Right", &v.hands, 2);
    ImGui::SameLine();
    ImGui::RadioButton("Both", &v.hands, 3);
    const auto slider = [](const char* label, const char* id, float* value, float lo, float hi, const char* format, ImGuiSliderFlags flags) {
        ImGui::TextUnformatted(label);
        ImGui::SameLine(160);
        ImGui::SetNextItemWidth(-1);
        ImGui::SliderFloat(id, value, lo, hi, format, flags | ImGuiSliderFlags_AlwaysClamp);
    };
    slider(v.signal == 1 ? "From" : "Frequency", "##hz", &v.hz, 10, 1000, "%.0f Hz", ImGuiSliderFlags_Logarithmic);
    if (v.signal == 1) slider("To", "##to", &v.to_hz, 10, 1000, "%.0f Hz", ImGuiSliderFlags_Logarithmic);
    if (v.signal == 2 && v.way != 1) {
        slider("Cycles", "##cycles", &v.cycles, 0.5f, 8, "%.1f", 0);
        ImGui::Checkbox("Struck", &v.struck);
        ImGui::SetItemTooltip("Full strength at once, ringing down over its cycles (else swelling and fading)");
    }
    if (v.signal == 2 && v.way == 1) slider("Sharpness", "##sharp", &v.sharpness, 0, 1, "%.2f", 0);
    slider("Amplitude", "##amp", &v.amplitude, 0, 1, "%.2f", 0);
    slider("Seconds", "##sec", &v.seconds, 0.5f, 20, "%.1f s", 0);
    if (v.way == 0) slider("Queued", "##ahead", &v.ahead_ms, 5, 120, "%.0f ms ahead", 0);
    ImGui::TextDisabled("As");
    ImGui::RadioButton("Waveform", &v.way, 0);
    ImGui::SetItemTooltip("The samples themselves, queued a little ahead");
    ImGui::SameLine();
    ImGui::RadioButton("Parametric", &v.way, 1);
    ImGui::SetItemTooltip("Amplitude and frequency every 10 ms, streamed; clicks as the runtime's own");
    ImGui::SameLine();
    ImGui::RadioButton("Plain", &v.way, 2);
    ImGui::SetItemTooltip("An amplitude (and a frequency, which Meta's runtime ignores) renewed each frame, as any runtime "
                          "takes");
    const ImVec2 button(160, ImGui::GetFrameHeight() * 1.4f);
    if (ImGui::Button(v.playing ? "Again" : "Play", button)) v.play = true;
    ImGui::SameLine();
    ImGui::BeginDisabled(!v.playing);
    if (ImGui::Button("Stop", button)) v.stop = true;
    ImGui::EndDisabled();
    for (int hand = 0; hand < 2; ++hand) {
        const char* side = hand ? "Right" : "Left";
        if (v.rate[hand] > 0) ImGui::Text("%s: waveforms, %.0f samples a second", side, double(v.rate[hand]));
        else ImGui::TextDisabled("%s: plain vibration only (or not yet played)", side);
    }
    for (int hand = 0; hand < 2; ++hand) {
        const Live::Vibration::Parametric& p = v.parametric[hand];
        const char* side = hand ? "Right" : "Left";
        if (p.refused) ImGui::Text("%s: the runtime refused a parametric frame (see the log)", side);
        else if (p.available)
            ImGui::Text("%s: parametric, %.0f..%.0f Hz, a frame every %.0f ms, the first %.0f ms", side, double(p.min_hz),
                        double(p.max_hz), double(p.ideal_ms), double(p.first_ms));
    }
    if (v.taken < 0.999f) ImGui::TextDisabled("The runtime took %.0f%% of the samples given", double(v.taken) * 100);
    ImGui::End();
}

// The splashes' look by hand, for tuning by eye (render::SplashTuning; docs/RAIN.md "Splashes"): each slider from the next
// frame; not saved.
void HeadsetMenu::draw_fades(int w, int h, Live& live, Action& action) {
    ImGui::SetNextWindowPos(ImVec2(float(w) * 0.5f, float(h) * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::Begin("Fades", &fades_open_, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextDisabled("Leaving, the sky");
        if (ImGui::RadioButton("One with the fog", live.fade_sky)) live.fade_sky = true;
        ImGui::SetItemTooltip("The sky takes the fog's color, and both go to black together (--fade-sky on, the default)");
        ImGui::SameLine();
        if (ImGui::RadioButton("Dark gaps", !live.fade_sky)) live.fade_sky = false;
        ImGui::SetItemTooltip("The sky goes dark sooner than the fog: gaps of it between what the fog has taken (--fade-sky off)");
        ImGui::Separator();
        const ImVec2 button(200, ImGui::GetFrameHeight() * 1.6f);
        if (ImGui::Button("Play exit", button)) action = Action::PlayExit;
        ImGui::SameLine();
        if (ImGui::Button("Play entrance", button)) action = Action::PlayEntrance;
        ImGui::SameLine();
        if (ImGui::Button("Play both", button)) action = Action::PlayBoth;
    }
    ImGui::End();
}

void HeadsetMenu::draw_splash_tuning(int w, int h, Live& live) {
    ImGui::SetNextWindowPos(ImVec2(float(w) * 0.98f, float(h) * 0.5f), ImGuiCond_Appearing, ImVec2(1.0f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(float(w) * 0.36f, 0), ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, float(h) * 0.92f));
    if (!ImGui::Begin("Rain tuning", &splash_open_, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    render::SplashTuning& t = live.splash;
    const auto slider = [&](const char* label, const char* id, float* v, float lo, float hi, const char* format, const char* tip) {
        labeled(label, [&] { ImGui::SliderFloat(id, v, lo, hi, format, ImGuiSliderFlags_AlwaysClamp); });
        ImGui::SetItemTooltip("%s", tip);
    };
    ImGui::TextDisabled("Headlamps");
    ImGui::SameLine(); // (beside the heading: the window is as tall as it goes)
    if (ImGui::SmallButton(live.drawn_shelter ? "Drawn shelter: on" : "Drawn shelter: off")) live.drawn_shelter = !live.drawn_shelter;
    ImGui::SetItemTooltip("Shelter from the rain also under what is drawn, seen from above (a tunnel's ceiling with no collision); off: under the track's collision alone (--drawn-shelter)");
    slider("Beam light", "##splashbeam", &t.beam, 0, 1.5f, "%.2f", "Your headlamps' light on the splashes, times (1 as made)");
    slider("Beam range", "##splashbeamrange", &t.beam_range, 0.25f, 2, "%.2fx",
           "The headlamps' reach for the splashes, times: their light falls as (1 - distance / reach) squared (1 as made)");
    slider("Knee", "##splashknee", &t.knee, 0.25f, 5, "%.2f",
           "A crown's light eased off past this: times 1 / (1 + its brightest channel / knee). Lower: dimmer in bright light (0.8 as made)");
    ImGui::TextDisabled("Opacity and size");
    slider("Crowns", "##crownalpha", &t.crown_alpha, 0, 2, "%.2f", "The crowns' opacity in the headlamps' beams, times (1 as made)");
    slider("Crowns unlit", "##crownunlit", &t.crown_unlit, 0, 1.5f, "%.2f", "The crowns' opacity out of the headlamps' beams, times (0.74 as made)");
    slider("Ripples", "##ripplealpha", &t.ripple_alpha, 0, 2, "%.2f", "The ripples' opacity, times (1 as made)");
    slider("Crown height", "##crownhigh", &t.crown_height, 0.01f, 0.1f, "%.3f m", "A near crown's height at its fullest, before its spread (0.022 as made)");
    slider("Crown width", "##crownwide", &t.crown_width, 0.01f, 0.1f, "%.3f m", "A near crown's width, before its spread (0.03 as made)");
    ImGui::TextDisabled("Far off");
    slider("Ring 2 size", "##ring2size", &t.ring_size[0], 1, 4, "%.2fx", "The splashes 9 to 18 m out, times the near ones' size (2 as made)");
    slider("Ring 3 size", "##ring3size", &t.ring_size[1], 1, 8, "%.2fx", "The splashes 18 to 36 m out, times the near ones' size (4 as made)");
    slider("Far fainter", "##ringfainter", &t.ring_fainter, 0, 2, "%.2f",
           "A ring's crowns' opacity over their size to this power: 1 as much light in all as a near one's (as made), 0 as opaque, 2 fainter still");
    slider("Reach", "##splashreach", &live.splash_reach, 9, 36, "%.0f m", "How far out the drops land (36 as made; 9: the near square alone)");
    slider("Ring fade", "##ringfade", &t.fade, 0.3f, 0.95f, "%.2f", "Each ring fades in from this share of its inner edge, the one within out (0.7 as made)");
    slider("Outer fade", "##outerfade", &t.outer_fade, 0.3f, 0.95f, "%.2f", "The last ring fades out from this share of the reach (0.7 as made)");
    ImGui::TextDisabled("Away from the headlamps");
    slider("Lamp light", "##splashlamps", &t.ground_light, 0, 1.5f, "%.2f",
           "The share of the track's lamps' light on the ground they take (1 as made; the falling drops take 0.7)");
    slider("Sky light", "##splashsky", &t.haze_light, 0, 1.5f, "%.2f", "The share of the haze's colour they take: their light away from lamps (1 as made)");
    if (ImGui::Button("Reset")) t = {}, live.splash_reach = light::RainOptions{}.splash_reach;
    ImGui::SetItemTooltip("Back to the splashes as made");
    ImGui::SameLine();
    if (ImGui::Button("Log"))
        std::printf("splash tuning: --splash-tuning %s --splash-reach %g\n", render::splash_tuning_text(t).c_str(), double(live.splash_reach));
    ImGui::SetItemTooltip("The values above into open-ac.log, as arguments (\"splash tuning: --splash-tuning ...\")");
    // (Kept by a restart: the drive menu's next drive takes them.)
    chosen_.rain.splash = current_.rain.splash = live.splash;
    chosen_.rain.splash_reach = current_.rain.splash_reach = live.splash_reach;
    fit("Rain tuning");
    ImGui::End();
}

// The stick's steering assist by hand (sim::PadSteeringOptions; docs/PAD_STEERING.md): Advanced Gamepad Assist's
// settings, its one slider over them, and Gran Turismo 4's look-ahead; each from the next frame, not saved.
void HeadsetMenu::draw_pad_steering(int w, int h, Live& live) {
    ImGui::SetNextWindowPos(ImVec2(float(w) * 0.02f, float(h) * 0.5f), ImGuiCond_Appearing, ImVec2(0.0f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(float(w) * 0.4f, 0), ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, float(h) * 0.92f));
    if (!ImGui::Begin("Stick steering", &pad_steering_open_, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    sim::PadSteeringOptions& o = live.pad_steering;
    const auto slider = [&](const char* label, const char* id, double* v, float lo, float hi, const char* format, const char* tip) {
        float f = float(*v);
        labeled(label, [&] {
            if (ImGui::SliderFloat(id, &f, lo, hi, format, ImGuiSliderFlags_AlwaysClamp)) *v = f;
        });
        ImGui::SetItemTooltip("%s", tip);
    };
    labeled("Strength", [&] {
        if (ImGui::SliderFloat("##padstrength", &pad_strength_, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp))
            o = sim::PadSteeringOptions::from_strength(pad_strength_, o);
    });
    ImGui::SetItemTooltip("Advanced Gamepad Assist's one slider: sets the rate at speed, self-steer, damping, the limit, the "
                          "countersteer and the target together (0.5 its defaults); higher steadier, lower looser");
    ImGui::TextDisabled("Stick");
    slider("Rate", "##padrate", &o.steering_rate, 0.05f, 1.5f, "%.2f", "How quickly the steering follows the stick (0.5)");
    slider("Rate at speed", "##padratespeed", &o.rate_at_speed, -0.5f, 0.5f, "%+.2f", "Slower (-) or quicker (+) with speed (0)");
    slider("Dead zone", "##paddead", &o.dead_zone, 0, 0.3f, "%.2f", "The stick's travel that reads nothing (0.08)");
    slider("Gamma", "##padgamma", &o.gamma, 1, 3, "%.2f", "Finer near the middle, higher (1.4)");
    ImGui::TextDisabled("Limit");
    slider("Target slip", "##padtarget", &o.target_slip, 0.7f, 1.3f, "%.2f",
           "Full stick: this share of the front tires' slip angle of peak grip (0.95)");
    slider("Limit drop", "##padlimit", &o.limit_reduction, 0, 10, "%.1f",
           "How far the steering may wind back as the car oversteers with the stick held in: 0 least (40% of the target), 10 most (75%) (5)");
    slider("Countersteer", "##padcounter", &o.countersteer, 0, 1, "%.2f",
           "How far a countersteer may go past the rear's way: higher quicker, and easier to overcorrect (0.2)");
    ImGui::TextDisabled("Self-steer");
    slider("Response", "##padself", &o.self_steer, 0, 1, "%.2f", "How hard the wheels turn into a slide by themselves (0.37)");
    slider("Max angle", "##padselfmax", &o.self_steer_max, 0, 90, "%.0f\xC2\xB0", "The most they turn by themselves (90: the lock)");
    slider("Damping", "##paddamping", &o.damping, 0, 1, "%.2f", "Against the car's rotation: steadier, too much numb (0.37)");
    slider("Look-ahead", "##padpredict", &o.predict, 0, 1, o.predict > 0 ? "%.2f s" : "Off",
           "Against the rotation to come, from its acceleration (Gran Turismo 4's slip aid; off)");
    if (ImGui::Button("Reset")) o = {}, pad_strength_ = 0.5f;
    ImGui::SetItemTooltip("Back to Advanced Gamepad Assist's defaults");
    ImGui::SameLine();
    if (ImGui::Button("Log")) std::printf("pad steering: --pad-steering %s\n", sim::pad_steering_text(o).c_str());
    ImGui::SetItemTooltip("The values above into open-ac.log, as arguments (\"pad steering: --pad-steering ...\")");
    // (Kept by a restart: the drive menu's next drive takes them.)
    chosen_.pad_steering = current_.pad_steering = o;
    fit("Stick steering");
    ImGui::End();
}

} // namespace openac::app
