#include "launcher.h"

#include "android_app.h"
#include "args_file.h"
#include "launcher_lobby.h"
#include "launcher_update.h"
#include "shader_builder.h"
#include "openac/launcher/online.h"
#include "drive.h"
#include "launched.h"

#include "openac/base/game_folder.h"
#include "openac/configs/service.h"
#include "openac/steam/service.h"
#include "openac/base/user_data.h"
#include "openac/formats/ac/track.h"
#include "openac/light/day.h"
#include "openac/mods/install.h"
#include "openac/stream/pack_jobs.h"
#include "launcher_jobs.h"
#include "openac/transfer/base_folder.h"
#include "openac/transfer/headset_link.h"
#include "openac/ui/launcher_view.h"
#include "openac/ui/pause_view.h"
#include "openac/ui/pictures.h"

#include "base/file.h"
#include "formats/png_writer.h"
#if defined(SDL_PLATFORM_ANDROID)
#include "platform/document_tree.h"
#endif

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <map>
#include <mutex>
#include <optional>

#include <qrcodegen.hpp>

namespace openac::app {

namespace {

using ui::LauncherView;

// Drawn this many times over a side, then halved: RmlUi's shapes and SDL's triangles have hard edges.
constexpr int kOver = 2;

std::string session_file() { return user_data_folder() + "/session.json"; }

// The player's settings as the next drive reads them (Settings' View, Picture and Wheel): the Quest's in args.txt; a PC's
// in settings.json (a new player's: PlayerSettings' own), the headset's pictures' as args.txt has them.
launcher::PlayerSettings saved_player_settings(bool headset) {
    if (headset) {
        auto s = player_settings_in(saved_args());
        // Custom aids never inherit args.txt from the previous drive.
        launcher::apply_assists(s, {});
        return s;
    }
    launcher::PlayerSettings fallback; // (the transmission: an older launcher kept it in its session)
    fallback.manual = launcher::read_session(session_file()).transmission == "manual";
    return launcher::read_settings(user_data_folder() + "/settings.json", fallback);
}
void keep_player_settings(bool headset, const launcher::PlayerSettings& s) {
    if (headset) save_args(with_player_settings(saved_args(), s));
    else if (!user_data_folder().empty() && !launcher::write_settings(user_data_folder() + "/settings.json", s))
        std::fprintf(stderr, "settings.json cannot be written\n");
}
std::string error_file() { return user_data_folder() + "/drive-error.txt"; }

// The folder dialog's answer, from whichever thread SDL gives it on.
struct FolderAnswer {
    std::mutex m;
    std::optional<std::string> path;
};
FolderAnswer& folder_answer() {
    static FolderAnswer a;
    return a;
}
// The file dialog's answer for a mod's archive (docs/MODS.md).
FolderAnswer& mod_answer() {
    static FolderAnswer a;
    return a;
}

constexpr bool is_android() {
#if defined(SDL_PLATFORM_ANDROID)
    return true;
#else
    return false;
#endif
}

// Where Add a mod's picker opens: the Downloads folder, where mods most likely are. A PC's from SDL (the XDG user
// folder on Linux, FOLDERID_Downloads on Windows), else ~/Downloads; the headset's as its documents provider names
// it (the picker's EXTRA_INITIAL_URI, which SDL's Java sets from the dialog's default location).
std::string downloads_folder() {
#if defined(SDL_PLATFORM_ANDROID)
    return "content://com.android.externalstorage.documents/document/primary%3ADownload";
#else
    if (const char* d = SDL_GetUserFolder(SDL_FOLDER_DOWNLOADS); d && *d) return d;
    if (const char* home = SDL_getenv("HOME"); home && *home) {
        std::error_code e;
        if (std::filesystem::is_directory(std::string(home) + "/Downloads", e)) return std::string(home) + "/Downloads/";
    }
    return {};
#endif
}

// An archive's file name from its path, or from a picked document's address (content://...%2FDownload%2Fpack.7z).
std::string archive_name(const std::string& path) {
    std::string p;
    for (size_t i = 0; i < path.size(); ++i) {
        if (path[i] == '%' && i + 2 < path.size() && std::isxdigit(static_cast<unsigned char>(path[i + 1])) && std::isxdigit(static_cast<unsigned char>(path[i + 2])))
            p += char(std::stoi(path.substr(i + 1, 2), nullptr, 16)), i += 2;
        else p += path[i];
    }
    const size_t cut = p.find_last_of("/\\:");
    return cut == std::string::npos ? p : p.substr(cut + 1);
}

// Packing made up for a picture (LauncherOptions::pack_state): the chosen track as asked; of the others, every third
// wants its pack and every fifth is packed. The figures are LA Canyons' (docs/STREAMING.md).
LauncherView::Packing made_up_packing(const std::string& state, const std::string& chosen, const launcher::Library& l) {
    LauncherView::Packing p;
    p.models_go = true, p.free = state == "short" ? 3'200'000'000ull : 15'200'000'000ull; // (short: too little room to pack)
    stream::PackNeed big;
    big.wants = big.packable = true, big.over_bytes = big.over_triangles = true;
    big.bytes = 3'100'000'000ull, big.triangles = 11'800'000, big.ground = 7400, big.models = 21;
    big.model_bytes = 1'300'000'000ull, big.pack_bytes = 2'500'000'000ull, big.work_bytes = 5'000'000'000ull, big.quest_seconds = 413; // (Los Angeles Canyons')
    for (size_t i = 0; i < l.tracks.size(); ++i) {
        stream::TrackPacking t;
        if (l.tracks[i].id == chosen) {
            t.state = state == "packed" ? stream::TrackPacking::State::Packed : stream::TrackPacking::State::Wants;
            if (state == "fits") t.state = stream::TrackPacking::State::Fits;
        } else if (i % 3 == 1) t.state = stream::TrackPacking::State::Wants;
        else if (i % 5 == 4) t.state = stream::TrackPacking::State::Packed;
        if (t.state == stream::TrackPacking::State::Wants) t.need = big;
        if (t.state == stream::TrackPacking::State::Packed) t.pack_bytes = 2'100'000'000ull;
        p.tracks[l.tracks[i].id] = t;
    }
    return p;
}

// Jobs made up for a picture (LauncherOptions::jobs_state, pack_state): see launcher.h.
std::vector<launcher::Job> made_up_jobs(const std::string& state, const std::string& pack_state, const std::string& chosen, const launcher::Library& l) {
    using launcher::Job;
    std::vector<Job> jobs;
    std::vector<std::string> others; // the tracks that want packing, but the chosen one
    for (size_t i = 0; i < l.tracks.size(); ++i)
        if (i % 3 == 1 && l.tracks[i].id != chosen) others.push_back(l.tracks[i].id);
    const auto pack = [&](const std::string& id, Job::State st) {
        Job j;
        j.kind = Job::Kind::Pack, j.id = id, j.state = st;
        if (st == Job::State::Going) j.step = int(stream::PackStep::Pictures), j.done = 61, j.of = 161, j.share = 0.38f;
        if (st == Job::State::Done) j.packed.pack_bytes = 2'100'000'000ull, j.packed.removed_bytes = 1'300'000'000ull, j.packed.removed = {"a.kn5"};
        if (st == Job::State::Failed) j.why = "not enough room: 2.7 GB needed, 1.9 GB free";
        return j;
    };
    const auto install = [&](const std::string& name, Job::State st) {
        Job j;
        j.kind = Job::Kind::Install, j.id = "/home/player/Downloads/" + name, j.name = name, j.state = st;
        if (st == Job::State::Going) j.done = 420'000'000, j.of = 1'010'000'000, j.share = 0.42f;
        if (st == Job::State::Failed) j.why = "not a zip, 7z or RAR archive open-ac can read";
        if (st == Job::State::Done) {
            j.installed.added = {"tracks/" + (l.tracks.empty() ? std::string("la_canyons") : l.tracks.back().id), "cars/ks_alfa_giulia_qv/skins/chp_unit_118",
                                 "cars/ks_alfa_giulia_qv/skins/chp_unit_182"};
            j.installed.left = {"Install Guide - Main.pdf", "Layout Guide - LA Canyons.pdf"};
        }
        return j;
    };
    // The chosen track's own job, as pack_state asks.
    if (pack_state == "going") jobs.push_back(pack(chosen, Job::State::Going));
    if (pack_state == "failed") jobs.push_back(pack(chosen, Job::State::Failed));
    if (state == "packing" || state == "mixed") {
        if (others.size() > 0 && pack_state != "going") jobs.push_back(pack(others[0], Job::State::Going));
        if (others.size() > 1) jobs.push_back(pack(others[1], Job::State::Waiting));
    }
    if (state == "installing") jobs.push_back(install("LA_Canyons_1.2_Main_(200202).7z", Job::State::Going));
    const auto lods = [&](const std::string& name, Job::State st) {
        Job j;
        j.kind = Job::Kind::Lods, j.id = "/cars/" + name, j.name = name, j.state = st;
        if (st == Job::State::Going) j.share = 0.41f;
        if (st == Job::State::Done) j.before = 712'626, j.after = 349'944;
        return j;
    };
    if (state == "lods") {
        jobs.push_back(lods("Honda CR-V", Job::State::Going));
        Job shaders;
        shaders.kind = Job::Kind::Shaders;
        jobs.push_back(shaders);
        jobs.push_back(lods("Miata K24", Job::State::Done));
        jobs.back().before = jobs.back().after = 0, jobs.back().levels = 3;
        jobs.push_back(lods("Honda CR-V Turbo", Job::State::Done));
    }
    if (state == "many") {
        for (size_t i = 0; i < others.size() && i < 7; ++i) jobs.push_back(pack(others[i], i == 0 ? Job::State::Going : Job::State::Waiting));
        jobs.push_back(install("spa_2024_fixed.rar", Job::State::Failed));
        jobs.push_back(install("pacific_coast_v1.4.7z", Job::State::Waiting));
        jobs.push_back(install("LA_Canyons_1.2_Main_(200202).7z", Job::State::Done));
        jobs.push_back(install("nissan_s14_drift_pack.zip", Job::State::Done));
    }
    if (state == "mixed" || state == "done") {
        jobs.push_back(install("spa_2024_fixed.rar", Job::State::Failed));
        if (others.size() > 2) jobs.push_back(pack(others[2], Job::State::Done));
        jobs.push_back(install("LA_Canyons_1.2_Main_(200202).7z", Job::State::Done));
    }
    return jobs;
}

void save_session(const launcher::Session& s) {
    if (user_data_folder().empty()) return;
    gt3r::host_make_dir(user_data_folder());
    if (!launcher::write_session(session_file(), s)) std::fprintf(stderr, "%s cannot be written\n", session_file().c_str());
}

std::string value_of(const std::vector<std::string>& lines, const std::string& key) {
    for (size_t i = 0; i + 1 < lines.size(); ++i)
        if (lines[i] == key) return lines[i + 1];
    return {};
}

#if defined(SDL_PLATFORM_ANDROID)

// args.txt's lines without a lobby's (an earlier drive's), then `online`'s (LauncherLobby::take_drive_args).
std::vector<std::string> with_online(const std::vector<std::string>& lines, const std::vector<std::string>& online) {
    std::vector<std::string> out;
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string& a = lines[i];
        if (a == "--host") continue;
        if (a == "--lobby-id") {
            i += 2;
            continue;
        }
        if (a == "--join" || a == "--players" || a == "--name" || a == "--lobby-url") {
            ++i;
            continue;
        }
        out.push_back(a);
    }
    out.insert(out.end(), online.begin(), online.end());
    return out;
}

// A folder's own name, also in the open-ac folder's paths ("content://...", which std::filesystem would change).
std::string last_name(std::string path) {
    while (path.size() > 1 && path.back() == '/') path.pop_back();
    return path.substr(path.rfind('/') + 1);
}

// The drive args.txt describes, which the headset's settings panel may have changed since the launcher wrote it.
void take_args(launcher::Session& s, const std::vector<std::string>& args) {
    if (const std::string car = value_of(args, "--car"); !car.empty()) s.car = last_name(car), s.skin = value_of(args, "--skin");
    if (const std::string track = value_of(args, "--track"); !track.empty()) s.track = last_name(track), s.layout = value_of(args, "--layout");
    if (const std::string w = value_of(args, "--weather"); !w.empty()) s.weather = w;
    if (const std::string a = value_of(args, "--sun-angle"); !a.empty()) s.time = int(std::lround(light::hours_at(float(std::atof(a.c_str()))) * 60));
    // The pause screen's time of day and the clock's pace left there (in quarters of an hour, as the launcher's strip), and
    // free roam's traffic density (no traffic: off).
    int hour = 0, minute = 0;
    if (std::sscanf(value_of(args, "--time").c_str(), "%d:%d", &hour, &minute) == 2)
        s.time = std::clamp(int(std::lround((hour * 60 + minute) / 15.0)) * 15, 0, launcher::Session::kLatest);
    if (std::find(args.begin(), args.end(), "--free-roam") != args.end()) {
        const std::string pace = value_of(args, "--time-speed");
        s.time_speed = 0;
        for (const int p : launcher::Session::kTimeSpeeds)
            if (!pace.empty() && p == std::atoi(pace.c_str())) s.time_speed = p;
        const std::string density = value_of(args, "--traffic-density");
        s.traffic_density = std::find(args.begin(), args.end(), "--traffic") == args.end() ? "off" : density.empty() ? "normal" : density;
    }
    // The debug panel's Weather (the look's clouds) left there: the launcher's Vanilla | Enhanced.
    if (const auto w = light::weather_look_named(value_of(args, "--weather-look"))) s.weather_look = light::name_of(*w);
    // The pause screen's Weather tab left there: under the Enhanced weather its rain (none without a --rain state), then
    // the cover while dry (overcast in rain: the session's own kept for when it stops), the fog, the storm and the wind.
    if (value_of(args, "--weather-look") == "enhanced") {
        s.rain = 0; // (the last --rain with a state: a look's own --rain on|off may come before it)
        for (size_t i = 0; i + 1 < args.size(); ++i)
            if (args[i] == "--rain")
                if (const auto rain = light::rain_named(args[i + 1].c_str())) s.rain = std::clamp(rain->intensity, 0.0f, launcher::Session::kMostRain);
        if (const std::string c = value_of(args, "--cloud-cover"); !c.empty() && s.rain <= 0) s.clouds = std::clamp(float(std::atof(c.c_str())), 0.0f, 1.0f);
        if (const std::string f = value_of(args, "--fog-km"); !f.empty())
            s.fog_km = std::clamp(float(std::atof(f.c_str())), light::kThickestFog, light::kClearestFog);
    }
    if (const std::string w = value_of(args, "--storm"); !w.empty()) s.storm = std::clamp(float(std::atof(w.c_str())), 0.0f, 1.0f);
    if (const std::string w = value_of(args, "--wind"); !w.empty()) s.wind = std::clamp(float(std::atof(w.c_str())), 0.0f, launcher::Session::kMostWind);
}

// The session's weather, time pace and rain over what args.txt had (DriveOptions as the launcher's arguments give them).
void use_session_weather(const launcher::Session& s, DriveOptions& d) {
    d.weather = s.weather, d.time_speed = float(s.time_speed);
    d.rain.forced.reset(), d.fog_km.reset(), d.wind.reset(), d.storm.reset(), d.clouds.weather.coverage.reset();
    if (s.weather_look == "vanilla") {
        use_weather_look(light::WeatherLook::Vanilla, d.look, d.clouds, d.rain, d.made);
        return;
    }
    if (s.rain > 0) d.rain.forced = light::RainState{s.rain, 1, s.rain}, d.look.rain = true; // (as --rain <intensity>)
    d.clouds.weather.coverage = s.clouds, d.fog_km = s.fog_km, d.wind = s.wind;
    if (s.rain > 0 && s.storm > 0) d.storm = s.storm;
    use_weather_look(light::WeatherLook::Enhanced, d.look, d.clouds, d.rain, d.made);
}

#endif

// The grid's other cars, from its front.
std::vector<OtherCar> opponents_in(const std::vector<launcher::GridCar>& grid, const launcher::Library& library) {
    std::vector<OtherCar> out;
    for (const launcher::GridCar& g : grid)
        if (!g.player) out.push_back({library.car_folder(g.car), g.skin});
    return out;
}

// Free roam's traffic (none in another mode): as many as its density wants, as the chosen cars or (none chosen) the drive's defaults;
// `lanes` the lanes' file if not the layout's own.
TrafficOptions traffic_of(const launcher::Session& s, const launcher::Library& library, const std::string& lanes = "") {
    TrafficOptions t;
    if (s.mode != "freeroam" || s.traffic_density == "off") return t;
    t.cars = TrafficOptions::kAll, t.lanes = lanes, t.density = s.traffic_density;
    // (always the cars the launcher showed, by their folders: the drive's own choice can only look beside the track)
    for (const std::string& c : launcher::traffic_cars_of(s, library)) t.kinds.push_back(library.car_folder(c));
    return t;
}

// This program as a drive of `s`.
class DriveProcess {
public:
    ~DriveProcess() { end(); }
    // `online`: the lobby's (LauncherLobby::take_drive_args), after the rest.
    bool start(const LauncherOptions& o, const launcher::Library& library, const launcher::Session& s, const std::vector<launcher::GridCar>& grid,
               const std::vector<std::string>& online = {}) {
        end();
        stage_.clear(), last_line_.clear(), partial_.clear();
        std::vector<std::string> args{program(o.program), "--launched", "--track", library.track_folder(s.track), "--car", library.car_folder(s.car)};
        const auto add = [&](const char* key, const std::string& value) {
            if (!value.empty()) args.push_back(key), args.push_back(value);
        };
        add("--layout", s.layout), add("--skin", s.skin), add("--weather", s.weather);
        add("--time", launcher::clock(s.time)), add("--place", launcher::start_place(s, grid));
        // The weather: by name under the game's cloud pictures, or made from the launcher's settings (overcast while it
        // rains); the clock's pace.
        const auto number = [](float v) {
            char text[32];
            std::snprintf(text, sizeof text, "%g", double(v));
            return std::string(text);
        };
        if (s.weather_look == "vanilla") add("--weather-look", "vanilla");
        else {
            add("--weather-look", "enhanced"), add("--cloud-cover", number(light::cover_with_rain(s.clouds, s.rain))), add("--fog-km", number(s.fog_km));
            add("--wind", number(s.wind));
            if (s.rain > 0) add("--rain", number(s.rain));
            if (s.rain > 0 && s.storm > 0) add("--storm", number(s.storm));
        }
        if (s.time_speed > 0) add("--time-speed", std::to_string(s.time_speed));
        if (!grid.empty()) add("--race", std::to_string(s.laps));
        if (s.mode == "freeroam") args.push_back("--free-roam");
        if (const TrafficOptions t = traffic_of(s, library); t.cars > 0) {
            args.push_back("--traffic");
            std::string kinds;
            for (const std::string& k : t.kinds) kinds += (kinds.empty() ? "" : ",") + k;
            add("--traffic-cars", kinds);
            if (t.density != "normal") add("--traffic-density", t.density);
        }
        for (const OtherCar& c : opponents_in(grid, library)) add("--opponent", opponent_arg(c));
        args.insert(args.end(), o.drive.begin(), o.drive.end());
        args.insert(args.end(), online.begin(), online.end());
        std::vector<const char*> argv;
        for (const std::string& a : args) argv.push_back(a.c_str());
        argv.push_back(nullptr);
        const SDL_PropertiesID p = SDL_CreateProperties();
        SDL_SetPointerProperty(p, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, const_cast<char**>(argv.data()));
        SDL_SetNumberProperty(p, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
        SDL_SetBooleanProperty(p, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
        process_ = SDL_CreateProcessWithProperties(p);
        SDL_DestroyProperties(p);
        if (!process_) last_line_ = SDL_GetError();
        return process_ != nullptr;
    }
    bool running() const { return process_ != nullptr; }
    // What it printed taken in (and printed here); true while it runs, then `code` its exit code.
    bool poll(int& code) {
        if (!process_) return false;
        const bool over = SDL_WaitProcess(process_, false, &code); // (before the last of its output is read)
        if (SDL_IOStream* out = SDL_GetProcessOutput(process_)) {
            char buffer[4096];
            while (const size_t n = SDL_ReadIO(out, buffer, sizeof buffer)) take({buffer, n});
        }
        if (over) {
            if (!partial_.empty()) take("\n");
            SDL_DestroyProcess(process_), process_ = nullptr;
        }
        return !over;
    }
    void end() {
        if (!process_) return;
        SDL_KillProcess(process_, true);
        SDL_WaitProcess(process_, true, nullptr);
        SDL_DestroyProcess(process_), process_ = nullptr;
    }
    const std::string& stage() const { return stage_; }         // the last it told (launched.h)
    const std::string& last_line() const { return last_line_; } // the last it printed besides

private:
    static std::string program(const std::string& as_started) {
        std::error_code e;
        const std::filesystem::path self = std::filesystem::read_symlink("/proc/self/exe", e);
        if (!e) return self.string();
        const char* base = SDL_GetBasePath();
        return (std::filesystem::path(base ? base : ".") / std::filesystem::path(as_started).filename()).string();
    }
    void take(const std::string& text) {
        for (const char c : text) {
            if (c != '\n') {
                partial_ += c;
                continue;
            }
            if (partial_.compare(0, std::char_traits<char>::length(kLaunchedMark), kLaunchedMark) == 0) {
                stage_ = partial_.substr(std::char_traits<char>::length(kLaunchedMark));
            } else {
                std::printf("%s\n", partial_.c_str());
                if (!partial_.empty()) last_line_ = partial_;
            }
            partial_.clear();
        }
    }
    SDL_Process* process_ = nullptr;
    std::string stage_, last_line_, partial_;
};

LauncherView::Screen screen_of(const std::string& name) {
    return name == "headset" ? LauncherView::Screen::Headset : name == "track" ? LauncherView::Screen::Track : name == "mode" ? LauncherView::Screen::Mode : name == "folder" ? LauncherView::Screen::Folder
           : name == "starting" ? LauncherView::Screen::Starting : name == "reading" ? LauncherView::Screen::Reading
           : name == "empty"    ? LauncherView::Screen::Empty
           : name == "game-files" ? LauncherView::Screen::GameFiles
           : name == "sign-in"    ? LauncherView::Screen::SignIn
           : name.starts_with("settings") ? LauncherView::Screen::Settings
           : name == "lobby"      ? LauncherView::Screen::Lobby
           : name == "join"       ? LauncherView::Screen::Join
                                  : LauncherView::Screen::Car;
}

// The folder with the game in it: as asked, as kept, where Steam has it. The Quest's is the open-ac folder the player
// picked (android_app.h), kept; "" before that.
std::string game_folder(const LauncherOptions& o, const launcher::Session& kept) {
    if (!o.folder.empty()) return o.folder;
    if (!launcher::content_folder(kept.folder).empty()) return kept.folder;
#if defined(SDL_PLATFORM_ANDROID)
    return {};
#else
    return launcher::find_install();
#endif
}

// What the folder's screen shows of a folder: its path; on the Quest the open-ac folder's name.
std::string shown(const std::string& folder) {
#if defined(SDL_PLATFORM_ANDROID)
    return folder_shown(folder);
#else
    return folder;
#endif
}

#if defined(SDL_PLATFORM_ANDROID)
// A folder named open-ac just chosen with neither cars/ nor tracks/ in it (the one the picker offers, made empty): both
// made, ready for a PC to fill over USB.
void ready_folder(const std::string& tree) {
    if (gt3r::platform::document_tree_name(tree) != "open-ac") return;
    if (gt3r::host_path_exists(tree + "/cars") || gt3r::host_path_exists(tree + "/tracks")) return;
    gt3r::host_make_dir(tree + "/cars"), gt3r::host_make_dir(tree + "/tracks");
}
#endif

launcher::Library library_in(const std::string& folder) {
    const std::string content = launcher::content_folder(folder);
    if (content.empty()) return {};
#if defined(SDL_PLATFORM_ANDROID)
    // Kept out of the headset's gallery: the skins' pictures are not the player's photos.
    if (!gt3r::host_path_exists(content + "/.nomedia")) gt3r::write_host_file(content + "/.nomedia", {});
#endif
    const Uint64 t0 = SDL_GetTicksNS();
#if defined(SDL_PLATFORM_ANDROID)
    launcher::Library l = launcher::read_library(content, app_game_folder() + "/content");
#else
    launcher::Library l = launcher::read_library(content);
#endif
    std::printf("%s: %zu cars, %zu tracks, read in %.0f ms\n", content.c_str(), l.cars.size(), l.tracks.size(), double(SDL_GetTicksNS() - t0) / 1e6);
    return l;
}

#if defined(SDL_PLATFORM_ANDROID)
// Whether the base files in the open-ac folder's base/ could not be copied (set on the reading's thread).
std::atomic<bool> base_not_copied{false};
#endif

// The library read to go on from: on the headset, the game's files first, when the app lacks them and the player put
// them in the open-ac folder's base/ by hand (android/README.md).
launcher::Library library_to_start(const std::string& folder) {
#if defined(SDL_PLATFORM_ANDROID)
    const std::string game = app_game_folder();
    if (!has_base_files(game))
        if (const std::string base = transfer::base_folder_of(launcher::content_folder(folder)); !base.empty()) {
            const Uint64 t0 = SDL_GetTicksNS();
            std::string error;
            if (transfer::copy_base_files(base, game, error)) std::printf("the base files copied from %s in %.0f ms\n", base.c_str(), double(SDL_GetTicksNS() - t0) / 1e6);
            else std::fprintf(stderr, "the base files in %s: %s\n", base.c_str(), error.c_str()), base_not_copied = true;
        }
#endif
    return library_in(folder);
}

// Steam's (docs/STEAM.md): its login, catalog and queue.
std::string steam_folder() { return user_data_folder() + "/steam"; }

// Steam's catalog as a library: its ui files and pictures alone.
launcher::Library catalog_in(const std::string& folder) { return folder.empty() ? launcher::Library{} : launcher::read_library(folder, "", false); }

// The bytes free where the user's files are (0: not known).
std::uint64_t free_bytes() {
    std::error_code e;
    const std::filesystem::space_info s = std::filesystem::space(user_data_folder(), e);
    return e ? 0 : s.available;
}

// The sign-in's code as a picture in `folder`, its name new each time (pictures are kept by name); "" for none.
std::string write_code(const std::string& folder, const std::string& text, unsigned n) {
    if (text.empty()) return "";
    const qrcodegen::QrCode qr = qrcodegen::QrCode::encodeText(text.c_str(), qrcodegen::QrCode::Ecc::MEDIUM);
    const int size = qr.getSize(), scale = 12, side = size * scale;
    std::vector<u32> pixels(size_t(side) * side);
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x) pixels[size_t(y) * side + x] = qr.getModule(x / scale, y / scale) ? 0xff000000u : 0xffffffffu;
    const std::string path = folder + "/code-" + std::to_string(n) + ".png";
    gt3r::host_make_dir(folder);
    return gt3r::write_host_file(path, gt3r::encode_png(u32(side), u32(side), pixels)) ? path : "";
}

// Steam made up for a picture (LauncherOptions::steam_state): racer_one with the catalog kept in the user's folder,
// each car 120 MB and each track 380 MB; "downloading": the first two cars the library lacks, and a third failed.
steam::Service::Snapshot made_up_steam(const std::string& state, const launcher::Library& library, const launcher::Library& catalog) {
    using Account = steam::Service::Account;
    steam::Service::Snapshot s;
    s.account = state == "signing-in" ? Account::SigningIn : state == "connecting" ? Account::Connecting : state == "expired" ? Account::Expired
                : state == "offline"  ? Account::Offline   : state == "signed-out" ? Account::SignedOut : state == "not-owned" ? Account::NotOwned
                                                                                                        : Account::SignedIn;
    if (s.account != Account::SignedOut && s.account != Account::SigningIn) s.name = "racer_one";
    if (s.account == Account::Offline) s.problem = "Steam is not answering";
    s.catalog = s.account == Account::SignedIn && !catalog.content.empty() && state != "reading", s.catalog_folder = catalog.content;
    s.reading = state == "reading" ? 0.45 : 1;
    if (s.account == Account::NotOwned) return s; // (no catalog)
    s.dlc_owned = 11, s.dlc_total = 13;
    for (const launcher::Car& c : catalog.cars) s.owned["cars/" + c.id] = 120'000'000;
    for (const launcher::Track& t : catalog.tracks) s.owned["tracks/" + t.id] = 380'000'000;
    if (state == "downloading") {
        std::vector<std::string> missing;
        for (const launcher::Car& c : catalog.cars)
            if (!library.car(c.id) && missing.size() < 3) missing.push_back(c.id);
        using D = steam::Service::Download;
        for (size_t i = 0; i < missing.size(); ++i) {
            D d{steam::Service::Kind::Car, missing[i], 120'000'000, i == 0 ? u64(57'000'000) : 0, i == 0 ? D::State::Going : i == 1 ? D::State::Waiting : D::State::Failed, ""};
            if (i == 2) d.why = "Steam's servers did not answer";
            s.queue.push_back(d);
        }
        s.bytes_per_second = 3'700'000;
    }
    return s;
}

// CSP's configs made up for a picture (LauncherOptions::csp_state): 350 tracks and 408 cars held, `track`'s extras.
configs::Service::Snapshot made_up_configs(const std::string& state, const std::string& track, const launcher::Library& library) {
    using Set = configs::Service::Set;
    using Job = configs::Service::Job;
    configs::Service::Snapshot c;
    const bool none = state == "first" || state == "failed";
    if (!none) c.commit = "2b786743f0", c.tracks = 350, c.cars = 408, c.extras_bytes = 214'000'000, c.extras_left_bytes = 562'000'000;
    c.set = state == "checking" ? Set::Checking : state == "offline" ? Set::Offline : state == "updates" ? Set::Updates : none ? Set::Missing : Set::Current;
    if (state == "offline") c.problem = "Can't reach GitHub";
    if (state == "updates") {
        c.update_files = 37, c.update_bytes = 1'200'000;
        for (const launcher::Track& t : library.tracks)
            if (c.update_tracks.size() < 3) c.update_tracks.push_back(t.id);
        c.update_tracks.push_back("imola");
        c.update_cars = {"ks_porsche_911_gt3_r_2016"};
    }
    if (none) {
        Job j{"configs", 4'370'000, state == "failed" ? 0u : 1'900'000u, 885, state == "failed" ? 0 : 412, state == "failed" ? Job::State::Failed : Job::State::Going, ""};
        if (state == "failed") j.why = "Can't reach GitHub";
        c.queue.push_back(j), c.update_bytes = 4'370'000, c.update_files = 885;
    }
    if (state == "extras" || state == "extras-failed") {
        Job j{"tracks/" + track, 31'000'000, 12'000'000, 3, 1, state == "extras" ? Job::State::Going : Job::State::Failed, ""};
        if (state == "extras-failed") j.why = "GitHub answered 503", j.done = 0;
        c.queue.push_back(j);
    }
    return c;
}

// The install Assetto Corsa's base files go to the headset from: the one holding `content`, "" when it lacks them.
std::string install_of(const std::string& content) {
    const std::string game = std::filesystem::path(content).parent_path().generic_string();
    return !content.empty() && has_base_files(game) ? game : "";
}

// What this PC's library sends to a headset.
std::vector<transfer::PcItem> pc_items(const launcher::Library& l) {
    std::vector<transfer::PcItem> items;
    for (const launcher::Car& c : l.cars) items.push_back({transfer::Kind::Car, c.id, l.car_folder(c.id)});
    for (const launcher::Track& t : l.tracks) items.push_back({transfer::Kind::Track, t.id, l.track_folder(t.id)});
    return items;
}

// A headset on the cable made up for a picture (LauncherOptions::headset_state): a third of the library's cars and half
// its tracks on it, a car and a track of its own, sizes drawn at random.
transfer::Snapshot made_up_headset(const std::string& state, const launcher::Library& l) {
    using namespace transfer;
    Snapshot h;
    h.plug = state == "none" || state == "cable-out" ? Plug::None
             : state == "access"                      ? Plug::AccessOff
             : state == "unreachable"                 ? Plug::Unreachable
                                                      : Plug::Connected;
    h.name = h.plug == Plug::None ? "" : "Quest 3";
    h.read = h.plug == Plug::Connected && state != "reading";
    h.contents.app = state != "no-app";
    h.contents.base_files = state != "base-missing" && state != "base-sending" && state != "no-app" && state != "no-install";
    h.contents.library = kLibrary;
    std::uint64_t seed = 1;
    const auto size = [&](std::uint64_t least, std::uint64_t span) {
        seed = seed * 6364136223846793005ull + 1442695040888963407ull;
        return least + (seed >> 33) % span;
    };
    std::vector<std::string> only_here;
    for (size_t i = 0; i < l.cars.size(); ++i) {
        h.sizes[key_of(Kind::Car, l.cars[i].id)] = size(150'000'000, 900'000'000);
        (i % 3 == 0 ? h.contents.cars : only_here).push_back(l.cars[i].id);
    }
    for (size_t i = 0; i < l.tracks.size(); ++i) {
        h.sizes[key_of(Kind::Track, l.tracks[i].id)] = size(400'000'000, 1'600'000'000);
        if (i % 2 == 0) h.contents.tracks.push_back(l.tracks[i].id);
    }
    h.contents.cars.push_back("their_mod_car"), h.contents.tracks.push_back("their_mod_track");
    h.sizes["cars/their_mod_car"] = 640'000'000, h.sizes["tracks/their_mod_track"] = 2'200'000'000;
    std::sort(h.contents.cars.begin(), h.contents.cars.end()), std::sort(h.contents.tracks.begin(), h.contents.tracks.end());
    h.sizes[kBaseFolder] = 69'000'000;
    h.room = {110'200'000'000, 24'800'000'000};
    const auto queue = [&](size_t cars) {
        for (size_t i = 0; i < cars && i < only_here.size(); ++i)
            h.queue.push_back({Kind::Car, only_here[i], h.sizes[key_of(Kind::Car, only_here[i])]});
    };
    if (state == "sending") {
        queue(3), h.batch = 4, h.arrived = 1;
        if (!h.queue.empty()) h.done = h.queue[0].bytes * 62 / 100, h.seconds_left = 4;
    } else if (state == "base-sending") {
        h.queue.push_back({Kind::BaseFiles, kBaseFolder, 69'000'000}), queue(2), h.batch = 3;
        h.done = 27'600'000, h.seconds_left = 1;
    } else if (state == "cable-out") {
        queue(4), h.batch = 7, h.arrived = 3, h.failure = Failure::CableOut;
    } else if (state == "no-room") {
        h.failure = Failure::NoRoom, h.short_by = 2'100'000'000;
    }
    for (const Queued& q : h.queue) h.arriving += q.bytes;
    h.arriving -= std::min(h.arriving, h.done);
    return h;
}

// A lobby made up for a picture (LauncherOptions::lobby_state), shown on `screen` (lobby, join, car, track, mode). The
// others say where they are: ready, installing the track, without it, driving; one's car we lack (a stand-in).
void made_up_lobby(LauncherView& view, const std::string& state, const launcher::Session& s, const std::string& screen) {
    using Lobby = LauncherView::Lobby;
    const bool other = state == "newer" || state == "older"; // (a host on another open-ac: docs/UPDATES.md)
    const bool guest = state == "typing" || state == "joining" || state == "failed" || state == "joined" || state == "ready" || state == "playing" || other;
    view.go_online(guest ? "join" : "host");
    const auto key = [&](SDL_Keycode k) {
        SDL_Event e{};
        e.type = SDL_EVENT_KEY_DOWN, e.key.key = k;
        view.event(e, 1);
    };
    if (state == "typing" || state == "joining" || state == "failed" || other)
        for (const SDL_Keycode k : {SDLK_K, SDLK_7, SDLK_M, SDLK_Q, SDLK_2}) key(k);
    if (state == "joining" || state == "failed" || other) key(SDLK_D);
    if (state == "waiting") view.press_online("ol_wait");
    const auto said = [](const char* where, bool ready, const char* car, const char* car_name, bool track = true, int got = -1) {
        net::PlayerStatus st;
        st.said = true, st.where = where, st.ready = ready, st.car = car, st.car_name = car_name, st.track = track, st.got = got;
        return st;
    };
    const bool driving = state == "playing";
    const Lobby::Player marlo{"MARLO", "", true, false, said(driving ? "driving" : "lobby", false, "ks_mazda_mx5_nd", "Mazda MX-5 ND")};
    const Lobby::Player pixel{"PIXEL", "", false, false, said("lobby", true, "bmw_1m", "BMW 1M")};
    const Lobby::Player koopa{"KOOPA", "", false, false, said(driving ? "driving" : "lobby", false, "ks_toyota_ae86", "Toyota AE86", false, driving ? -1 : 40)};
    const Lobby::Player daisy{"DAISY", "", false, false, said(driving ? "driving" : "lobby", state != "back", "made_up_gt3", "Porsche 911 GT3 R", state != "waiting")};
    Lobby l;
    l.host = !guest, l.code = "K7MQ2D";
    l.settings = launcher::lobby_settings_of(s, 4, guest ? "MARLO's lobby" : "", state == "joined" || state == "ready");
    if (state == "host" || state == "typing") l.state = Lobby::State::None, l.players = {{"MARLO", "", false, true}};
    else if (state == "opening") l.state = Lobby::State::Opening, l.players = {{"MARLO", "", true, true}};
    else if (state == "open-alone") l.state = Lobby::State::Open, l.players = {{"MARLO", "", true, true}};
    else if (state == "open" || state == "waiting" || state == "back") {
        l.state = Lobby::State::Open, l.players = {{"MARLO", "", true, true}, pixel, koopa, daisy};
        if (state == "back") l.players[1].status.ready = l.players[2].status.ready = false, l.players[2].status.got = -1;
    } else if (state == "joining") l.state = Lobby::State::Joining, l.players = {{"PIXEL", "", false, true}};
    else if (state == "failed") l.state = Lobby::State::Failed, l.error = "No lobby with that code", l.players = {{"PIXEL", "", false, true}};
    else if (other) {
        l.state = Lobby::State::Failed, l.other_version = true, l.players = {{"PIXEL", "", false, true}};
        l.host_version = state == "newer" ? "9.0.0" : "0.0.9";
    }
    else l.state = driving ? Lobby::State::Playing : Lobby::State::Joined, l.players = {marlo, {"PIXEL", "", false, true}, koopa, daisy};
    if (state == "host" || state == "typing") l.code.clear();
    view.set_lobby(l);
    if (state == "ready") view.press_online("ol_go");
    view.show(screen_of(screen));
}

int write_shot(const LauncherOptions& o) {
    const int w = o.width, h = o.height;
    // (SDL's software renderer leaves gaps between large triangles: a window's renderer, the window never shown)
    SDL_Window* window = SDL_Init(SDL_INIT_VIDEO) ? SDL_CreateWindow("open-ac", 64, 64, SDL_WINDOW_HIDDEN) : nullptr;
    SDL_Renderer* r = window ? SDL_CreateRenderer(window, nullptr) : nullptr;
    SDL_Texture* picture = r ? SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, w * kOver, h * kOver) : nullptr;
    if (!picture) {
        std::fprintf(stderr, "no renderer: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Surface* target = nullptr;
    {
        launcher::Session s = launcher::read_session(session_file());
        const std::string folder = game_folder(o, s);
        auto view = LauncherView::create(r, w * kOver, h * kOver, o.headset ? 1.25f * kOver : float(kOver), o.headset, {}, o.manager);
        if (!view) return 1;
        // A race's results as a drive left them (race-results.json in the player's folder).
        std::unique_ptr<ui::PauseView> results;
        if (o.screen == "results") {
            const std::optional<race::Kept> kept = take_race_results();
            if (!kept) {
                std::fprintf(stderr, "no race's results kept\n");
                return 1;
            }
            results = ui::PauseView::create(r, {o.headset, false, kept->car, kept->track, true}, {});
            if (!results) return 1;
            results->open(nullptr, {}), results->race(kept->result), results->show(ui::PauseView::Screen::Results);
        }
        view->set_base_files(!o.no_base_files);
        view->set_player_settings(saved_player_settings(o.headset));
        const launcher::Library library = library_in(folder);
        view->set_library(library, s), view->set_folder(folder, shown(folder));
        // (the Quest's launcher always has Steam: its panel's picture too, unless told otherwise)
        const std::string steam_state = !o.steam_state.empty() ? o.steam_state : o.headset ? "signed-in" : "";
        if (!steam_state.empty() && steam_state != "none") {
            const launcher::Library catalog = catalog_in(steam_folder() + "/catalog");
            view->set_steam(made_up_steam(steam_state, library, catalog), catalog, 61'000'000'000ull);
            if (steam_state == "signing-in") view->set_sign_in_code(write_code(steam_folder(), "https://s.team/q/1/1234567890123456789", 0));
        }
        if (!o.csp_state.empty()) view->set_configs(made_up_configs(o.csp_state, s.track, library));
        if (!o.pack_state.empty()) view->set_packing(made_up_packing(o.pack_state, s.track, library));
        if (!o.jobs_state.empty() || !o.pack_state.empty() || o.shaders_share >= 0) {
            std::vector<launcher::Job> made = made_up_jobs(o.jobs_state, o.pack_state, s.track, library);
            if (o.shaders_share >= 0) {
                launcher::Job j;
                j.kind = launcher::Job::Kind::Shaders, j.state = launcher::Job::State::Going, j.share = o.shaders_share / 100;
                made.push_back(j);
            }
            view->set_jobs(made);
        }
        if (o.sheet == "jobs") view->show_jobs(true);
        if (o.sheet == "assists") view->show_assists(true);
        if (o.sheet == "traffic") view->show_traffic_details();
        if (o.sheet == "confirm") view->show_pack_confirm();
        if (!o.update_state.empty()) view->set_update(LauncherUpdate::made_up(o.update_state, o.manager));
        if (o.sheet == "update") view->show_update(true);
        if (!o.headset_state.empty() || o.screen == "headset" || o.manager) {
            const std::string state = o.headset_state.empty() ? "connected" : o.headset_state;
            view->set_headset(made_up_headset(state, library), state != "no-install");
        }
        if (!o.manager || o.screen == "folder" || o.screen == "headset" || o.screen == "reading") view->show(screen_of(o.screen));
        if (o.screen.starts_with("settings-")) view->show_settings_tab(o.screen.substr(9)); // (settings-picture, -wheel, -general)
        if (!o.lobby_state.empty()) made_up_lobby(*view, o.lobby_state, s, o.screen);
        view->set_progress(o.shaders_share >= 0 ? "Building shaders" : "Reading the track and the car", o.shaders_share >= 0 ? o.shaders_share / 100 : 0.6f);
        size_t clicked = 0;
        bool hovered = !o.hover, wheeled = !o.wheel;
        for (int still = 0; still < 3 || clicked < o.clicks.size() || !hovered || !wheeled;) { // until everything asked for is in
            view->update();
            if (clicked == o.clicks.size() && !wheeled && still >= 3) {
                SDL_Event e{};
                e.type = SDL_EVENT_MOUSE_MOTION, e.motion.x = float(o.wheel->x), e.motion.y = float(o.wheel->y);
                view->event(e, float(kOver));
                e = {};
                e.type = SDL_EVENT_MOUSE_WHEEL, e.wheel.y = -o.wheel->lines, e.wheel.mouse_x = float(o.wheel->x), e.wheel.mouse_y = float(o.wheel->y);
                view->event(e, float(kOver));
                wheeled = true, still = 0;
            }
            if (clicked == o.clicks.size() && !hovered && still >= 3) {
                SDL_Event e{};
                e.type = SDL_EVENT_MOUSE_MOTION, e.motion.x = float(o.hover->first), e.motion.y = float(o.hover->second);
                view->event(e, float(kOver));
                hovered = true, still = 0;
            }
            if (clicked < o.clicks.size() && still >= 3) {
                for (const Uint32 type : {SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_MOUSE_BUTTON_UP}) {
                    SDL_Event e{};
                    e.type = type, e.button.button = SDL_BUTTON_LEFT, e.button.x = float(o.clicks[clicked].first), e.button.y = float(o.clicks[clicked].second);
                    view->event(e, float(kOver));
                }
                ++clicked, still = 0;
            }
            SDL_SetRenderTarget(r, picture);
            SDL_SetRenderDrawColor(r, 10, 15, 24, 255);
            SDL_RenderClear(r);
            if (results) results->render(w * kOver, h * kOver);
            else view->render();
            still = view->reading() && !results ? 0 : still + 1;
            SDL_Delay(5);
        }
        // What does not fit (the Mode screen's; the panel's measured with the room it keeps for the Quest's text).
        for (const std::string& c : o.headset ? view->cut_off(LauncherView::kWiderText, LauncherView::kSpare) : view->cut_off())
            std::printf("does not fit: %s\n", c.c_str());
        SDL_Surface* read = SDL_RenderReadPixels(r, nullptr);
        target = read ? SDL_ConvertSurface(read, SDL_PIXELFORMAT_ABGR8888) : nullptr;
        SDL_DestroySurface(read);
        SDL_SetRenderTarget(r, nullptr);
    }
    SDL_DestroyTexture(picture);
    SDL_DestroyRenderer(r);
    SDL_DestroyWindow(window);
    if (!target) {
        std::fprintf(stderr, "the picture cannot be read back: %s\n", SDL_GetError());
        return 1;
    }
    std::vector<gt3r::u32> px(size_t(w) * size_t(h));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            for (int c = 0; c < 4; ++c) {
                int sum = 0;
                for (int k = 0; k < kOver * kOver; ++k)
                    sum += static_cast<const Uint8*>(target->pixels)[(y * kOver + k / kOver) * target->pitch + (x * kOver + k % kOver) * 4 + c];
                px[size_t(y) * size_t(w) + size_t(x)] |= gt3r::u32((sum + kOver * kOver / 2) / (kOver * kOver)) << (8 * c);
            }
    SDL_DestroySurface(target);
    const bool ok = gt3r::write_host_file(o.shot, gt3r::encode_png(gt3r::u32(w), gt3r::u32(h), px));
    std::printf(ok ? "written %s\n" : "cannot write %s\n", o.shot.c_str());
    return ok ? 0 : 1;
}

} // namespace

void leave_drive_error(const std::string& why) {
    gt3r::write_host_file(error_file(), gt3r::ByteSpan(reinterpret_cast<const gt3r::u8*>(why.data()), why.size()));
}

int run_launcher(const LauncherOptions& o) {
    if (!o.shot.empty()) {
        const int status = write_shot(o);
        ui::pictures().stop(), ui::stop();
        return status;
    }
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0"); // (fingers are handled as such: they scroll)
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
#if defined(SDL_PLATFORM_ANDROID)
    const bool headset = true;
#else
    const bool headset = o.headset; // (--panel: the headset's launcher, Steam included, in a PC's window)
#endif
    const float scale0 = std::max(SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay()), 1.0f);
    // (OpenGL ES from the start on the Quest: its renderer would make the window again)
#if defined(SDL_PLATFORM_ANDROID)
    const SDL_WindowFlags api = SDL_WINDOW_OPENGL;
#else
    const SDL_WindowFlags api = 0;
#endif
    SDL_Window* window = SDL_CreateWindow(o.manager ? "open-ac Manager" : "open-ac", int(1280 * scale0), int(800 * scale0),
                                          SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | api);
    SDL_Renderer* r = window ? SDL_CreateRenderer(window, nullptr) : nullptr;
    if (!r) {
        std::fprintf(stderr, "no window: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_SetWindowMinimumSize(window, int(960 * scale0), int(600 * scale0));
    SDL_SetRenderVSync(r, 1);
    ui::set_window(window);

    bool quit = false, left = false;
    {
        launcher::Session session = launcher::read_session(session_file());
#if defined(SDL_PLATFORM_ANDROID)
        // Session is authoritative. args.txt includes the last DRIVE, not necessarily the last launcher selection.
        if (!gt3r::host_path_exists(session_file())) take_args(session, saved_args());
#endif
        session.folder = game_folder(o, session);
        launcher::Library library;
        // The library is read on a thread of its own, the reading screen up meanwhile (on the Quest each file is a
        // call to Android's documents provider). `adopt`: a folder just chosen, used when it has cars and tracks.
        std::future<launcher::Library> reading;
        bool adopt = false;
        Uint64 reading_since = 0;

        std::unique_ptr<LauncherView> view;
        DriveProcess drive;
        Uint64 stage_since = 0;
        std::string stage;
        // The headset on the cable (a PC's, when a route to one is built in): sending goes on while the player drives.
        std::unique_ptr<transfer::HeadsetLink> link;
        unsigned link_seen = ~0u;
        Uint64 link_shown = 0;
        std::string install;
#if !defined(SDL_PLATFORM_ANDROID)
        if (auto finder = transfer::desktop_finder(); finder && !headset) link = std::make_unique<transfer::HeadsetLink>(std::move(finder));
#endif
        // (the manager is its Headset screen: without a route to a headset in this build, one never plugged in)
        const bool link_none = o.manager && !link;
        // Steam, the headset's alone: the catalog read again when it changes, the code drawn while signing in, the
        // library read again as downloads arrive.
        std::unique_ptr<steam::Service> steam;
        if (headset) steam = std::make_unique<steam::Service>(steam::Service::Options{steam_folder()});
        // CSP's configs (docs/CSP_CONFIGS.md), a PC's and the headset's: checked as it starts, the set fetched when
        // there is none; a track's extras when it is chosen.
        std::unique_ptr<configs::Service> csp;
        if (const std::string f = configs::default_folder(); !f.empty() && !o.manager) {
            configs::Service::Options co;
            co.folder = f;
            csp = std::make_unique<configs::Service>(std::move(co));
        }
        unsigned csp_seen = ~0u;
        Uint64 csp_shown = 0;
        steam::Service::Snapshot steam_was;
        launcher::Library catalog;
        std::future<launcher::Library> catalog_reading, refreshing;
        unsigned steam_seen = ~0u, codes = 0, catalog_read_for = 0;
        Uint64 steam_shown = 0;
        std::string code_text, code_picture;
        const auto tell_link = [&] {
            if (link) install = install_of(library.content), link->set_library(pc_items(library), install), link_seen = ~0u;
        };
        const auto show = [&](bool on) {
            if (on) SDL_ShowWindow(window), SDL_RaiseWindow(window);
            else SDL_HideWindow(window);
        };
        // Online (docs/LAUNCHER.md "Online"): the lobby, ours as the others see it (--name, else the machine's user's, else
        // Steam's name on the headset).
        std::string player = value_of(o.drive, "--name");
        const bool named = !player.empty();
        if (player.empty())
            for (const char* env : {"USER", "USERNAME"})
                if (const char* u = std::getenv(env); u && *u && player.empty()) player = u;
        LauncherLobby lobby(value_of(o.drive, "--lobby-url"), player.empty() ? "Player" : player);
        // open-ac's update (docs/UPDATES.md): the Quest's app and open-ac Manager.
        LauncherUpdate update(o.manager);
        LauncherView::Actions actions;
        // The heavy jobs (docs/LAUNCHER.md "Jobs"): a mod's archive installed, a track packed, a car's LODs and the headset
        // drive's shaders built, one at a time; the library's tracks scanned for whether they want their pack (the
        // headset's: into the track's own folder).
        LauncherJobs jobs(headset, is_android() || value_of(o.drive, "--light-car") == "on", headset && is_android());
        // The headset drive's shaders, built while the player chooses (a PC's drivers keep their own: there only into a
        // --shader-cache named, for checks). A drive asked for sooner than they or its cars' LODs are there waits for them
        // (its arguments, the lobby's, here).
        std::optional<std::vector<std::string>> waiting_drive;
        if (headset) {
            const std::vector<std::string> args = saved_args();
            const std::string msaa = value_of(args, "--msaa"), named_cache = value_of(o.drive, "--shader-cache");
            jobs.shaders(is_android() ? shader_cache_file() : named_cache == "off" ? "" : named_cache, msaa.empty() ? 2 : std::atoi(msaa.c_str()),
                         value_of(args, "--tonemapping") != "neutral");
        }
        // The session's car and the others on its grid, by their folders; each looked at for the LODs it lacks as it comes.
        std::string own_car;
        std::vector<std::string> grid_cars;
        const auto take_cars = [&] {
            const launcher::Session s = view->session();
            const launcher::Car* own = library.car(s.car);
            own_car = own && own->here ? library.car_folder(s.car) : "", grid_cars.clear();
            for (const launcher::GridCar& g : view->grid())
                if (const launcher::Car* c = library.car(g.car); c && c->here && !g.player)
                    if (const std::string f = library.car_folder(g.car); std::find(grid_cars.begin(), grid_cars.end(), f) == grid_cars.end()) grid_cars.push_back(f);
        };
        const auto want_lods = [&] {
            const std::string was = own_car;
            const std::vector<std::string> were = grid_cars;
            take_cars();
            if (own_car != was)
                if (const launcher::Car* c = library.car(view->session().car)) jobs.want_lods(own_car, c->name, true);
            if (grid_cars == were) return;
            for (const launcher::GridCar& g : view->grid())
                if (const launcher::Car* c = library.car(g.car); c && c->here && !g.player) jobs.want_lods(library.car_folder(g.car), c->name, false);
        };
        // A drive of the session; `online`, the lobby's arguments when it starts one (a guest's session is the host's).
        const auto start_drive = [&](const std::vector<std::string>& online) {
            want_lods();
            jobs.drop_other_lods(own_car, grid_cars);
            if (const auto hold = jobs.hold(own_car, grid_cars)) {
                waiting_drive = online;
                view->set_progress(hold->line, hold->share), view->show(LauncherView::Screen::Starting);
                return;
            }
            launcher::Session s = view->session();
            s.folder = session.folder;
            if (online.empty() || view->online() == "host") session = s, save_session(s); // (a guest's isn't its own to keep)
#if defined(SDL_PLATFORM_ANDROID)
            DriveOptions d;
            const std::vector<std::string> args = saved_args();
            d.track = library.track_folder(s.track), d.layout = s.layout, d.car = library.car_folder(s.car), d.skin = s.skin;
            d.game = app_game_folder();
            d.weather = s.weather, d.hours = float(s.time) / 60, d.place = launcher::start_place(s, view->grid());
            d.race_laps = view->grid().empty() ? 0 : s.laps, d.opponents = opponents_in(view->grid(), library), d.strength = s.strength / 100.0;
            d.free_roam = s.mode == "freeroam", d.traffic = traffic_of(s, library, value_of(args, "--traffic-lanes"));
            launcher::PlayerSettings player = player_settings_in(args);
            const auto a = launcher::car_assists(launcher::read_preferences(launcher::preferences_file()), s.car);
            launcher::apply_assists(player, a);
            d.manual = player.manual, d.aids = player.aids, d.stick_assist = player.stick_assist;
            read_look(args, d);
            use_session_weather(s, d);
            if (save_args(with_online(with_drive(args, d, true), online))) left = true;
            else view->set_notice("The drive's settings cannot be written.");
#else
            stage.clear(), stage_since = SDL_GetTicksNS();
            if (drive.start(o, library, s, view->grid(), online)) view->show(LauncherView::Screen::Starting);
            else view->set_notice("The drive did not start: " + drive.last_line());
#endif
        };
        actions.drive = [&] { start_drive({}); };
        actions.open_lobby = [&](const net::LobbySettings& s) { lobby.open(s), view->set_lobby(lobby.lobby()); };
        actions.lobby_settings = [&](const net::LobbySettings& s) { lobby.set_settings(s); };
        actions.join_lobby = [&](const std::string& code) { lobby.join(code), view->set_lobby(lobby.lobby()); };
        actions.end_lobby = [&] { lobby.end(), view->set_lobby(lobby.lobby()); };
        actions.start_lobby = [&] { lobby.start(), view->set_lobby(lobby.lobby()); };
        actions.lobby_status = [&](const net::PlayerStatus& st) { lobby.set_status(st); };
        actions.join_drive = [&] { lobby.join_drive(); }; // (its drive starts from the lobby's news, as at a start)
        // A lobby the drive took, kept to come back to (the Quest's launcher is gone while the headset drives).
        lobby.keep_return_in(user_data_folder() + "/lobby-return.json");
#if defined(SDL_PLATFORM_ANDROID)
        lobby.come_back(); // (back from the headset's drive: into its lobby again)
#endif
        actions.cancel = [&] { waiting_drive.reset(), drive.end(), view->leave_starting(); };
        actions.update_look = [&] { update.look(); };
        actions.update_download = [&] { update.download(); };
        actions.update_cancel = [&] { update.cancel(); };
        actions.update_seen = [&] { update.seen(), view->set_update(update.view()); };
        actions.update_channel = [&](const std::string& c) { update.set_channel(c); };
        actions.update_install = [&] {
            bool restart = false;
            update.install(restart);
            if (restart) quit = true; // (the new program started in this one's place)
            view->set_update(update.view());
        };
        // A race's results, when its drive was left for them (launched.h): over the launcher until Restart (the same
        // race again) or Exit.
        std::unique_ptr<ui::PauseView> results;
        bool results_done = false, results_again = false;
        const auto show_results = [&] {
            const std::optional<race::Kept> kept = take_race_results();
            if (!kept) return;
            ui::PauseView::Actions a;
            a.restart = [&] { results_done = results_again = true; };
            a.exit = [&] { results_done = true; };
            ui::PauseView::Options po{headset, false, kept->car, kept->track, true};
            // (a race together: no Retry, Continue to the lobby, which is open again behind it)
            if (view->online() != "solo") po.online = ui::PauseView::Options::Online{view->online() == "host", true, "", {}};
            results = ui::PauseView::create(r, po, std::move(a));
            if (!results) return;
            results->open(nullptr, {});
            results->race(kept->result);
            results->show(ui::PauseView::Screen::Results);
        };
        actions.choose_folder = [&] {
#if defined(SDL_PLATFORM_ANDROID)
            pick_folder(session.folder);
            return;
#endif
            SDL_ShowOpenFolderDialog(
                [](void*, const char* const* paths, int) {
                    if (!paths || !paths[0]) return; // (given up, or no dialog: the field can be typed in)
                    std::lock_guard lock(folder_answer().m);
                    folder_answer().path = paths[0];
                },
                nullptr, window, session.folder.empty() ? nullptr : session.folder.c_str(), false);
        };
        const auto read_library_in = [&](const std::string& folder, bool adopting) {
            if (reading.valid()) reading.wait();
            reading = std::async(std::launch::async, library_to_start, folder);
            adopt = adopting, reading_since = SDL_GetTicksNS();
            if (view) view->set_progress("", 0), view->show(LauncherView::Screen::Reading);
        };
        actions.use_folder = [&](const std::string& content) { read_library_in(content, true); };
        actions.look_again = [&] { read_library_in(session.folder, false); };
        actions.send = [&](transfer::Kind kind, const std::string& id) {
            if (link) link->send(kind, id);
        };
        actions.unqueue = [&](transfer::Kind kind, const std::string& id) {
            if (link) link->unqueue(kind, id);
        };
        actions.try_again = [&] {
            if (link) link->try_again();
        };
        actions.sign_in = [&] {
            if (steam) steam->sign_in();
        };
        actions.stop_signing_in = [&] {
            if (steam) steam->stop_signing_in();
        };
        actions.sign_out = [&] {
            if (steam) steam->sign_out();
        };
        actions.check_again = [&] {
            if (steam) steam->check_again();
        };
        actions.download = [&](steam::Service::Kind kind, const std::string& id) {
            if (steam && !library.content.empty()) steam->download(kind, id, library.content);
        };
        actions.cancel_download = [&](steam::Service::Kind kind, const std::string& id) {
            if (steam) steam->cancel(kind, id);
        };
        actions.try_download_again = [&](steam::Service::Kind kind, const std::string& id) {
            if (steam) steam->try_again(kind, id);
        };
        actions.configs_check = [&] {
            if (csp) csp->check();
        };
        actions.configs_update = [&] {
            if (csp) csp->update();
        };
        actions.configs_all_extras = [&] {
            if (csp) csp->want_all_extras();
        };
        actions.configs_cancel = [&](const std::string& key) {
            if (csp) csp->cancel(key);
        };
        actions.configs_try_again = [&](const std::string& key) {
            if (csp) csp->try_again(key);
        };
        actions.configs_track = [&](const std::string& track) {
            if (csp) csp->want_track(track);
        };
        unsigned jobs_seen = ~0u;
        Uint64 jobs_shown = 0;
        std::map<std::string, launcher::Job::State> jobs_were; // (an install or a pack done: the library read again)
        bool jobs_refresh = false;
        const auto tell_packing = [&] {
            if (!jobs.packs()) return;
            LauncherView::Packing p;
            p.tracks = jobs.tracks(), p.models_go = jobs.models_go(), p.free = free_bytes();
            view->set_packing(p);
        };
        actions.pack = [&](const std::string& track) {
            if (library.track(track)) jobs.pack(track, library.track_folder(track));
        };
        actions.cancel_job = [&](const std::string& key) { jobs.cancel(key); };
        actions.retry_job = [&](const std::string& key) { jobs.retry(key); };
        actions.dismiss_job = [&](const std::string& key) { jobs.dismiss(key); };
        actions.clear_jobs = [&] { jobs.clear_finished(); };
        actions.settings = [&](const launcher::PlayerSettings& s) { keep_player_settings(headset, s); };
        if (headset) {
            actions.reset_settings = [&](const std::string& key, const launcher::PlayerSettings& current) {
                if (key == "reset_assists") {
                    auto to = current; launcher::apply_assists(to, {});
                    if (view) {
                        const auto car = view->session().car;
                        auto prefs = launcher::read_preferences(launcher::preferences_file());
                        prefs.pad_by_car.erase(car); prefs.cars[car] = {};
                        launcher::write_preferences(launcher::preferences_file(), prefs);
                    }
                    return to;
                }
                const auto args = reset_quest_args(saved_args(), key, current);
                save_args(args);
                auto to = player_settings_in(args);
                launcher::apply_assists(to, launcher::assists_of(current));
                return to;
            };
            actions.load_car_assists = [](const std::string& car) {
                return launcher::car_assists(launcher::read_preferences(launcher::preferences_file()), car);
            };
            actions.save_car_assists = [](const std::string& car, const launcher::CarAssists& a) {
                auto prefs = launcher::read_preferences(launcher::preferences_file());
                if (launcher::car_assists(prefs, car).stick_assist != a.stick_assist) {
                    prefs.pad_by_car.erase(car);
                    launcher::write_preferences(launcher::preferences_file(), prefs);
                }
                launcher::remember_car_assists(car, a);
            };
            actions.downloaded_filter = [](bool only) {
                const auto file = launcher::preferences_file();
                auto p = launcher::read_preferences(file);
                p.downloaded_only = only;
                if (!launcher::write_preferences(file, p)) std::fprintf(stderr, "Cannot save downloaded filter\n");
            };
        }
        // A mod's archive: picked in the system's dialog (any file on the Quest, whose picker knows types, not
        // extensions), opened in the Downloads folder; then queued in Jobs, installed into the library's folder.
        actions.add_mod = [&] {
#if defined(SDL_PLATFORM_ANDROID)
            const SDL_DialogFileFilter* filters = nullptr;
            const int filter_count = 0;
#else
            static const SDL_DialogFileFilter archives[] = {{"Mods (zip, 7z, rar; traffic: aip, json)", "zip;7z;rar;aip;json"}, {"All files", "*"}};
            const SDL_DialogFileFilter* filters = archives;
            const int filter_count = 2;
#endif
            static std::string downloads;
            downloads = downloads_folder();
            SDL_ShowOpenFileDialog(
                [](void*, const char* const* paths, int) {
                    if (!paths || !paths[0]) return; // (given up)
                    std::lock_guard lock(mod_answer().m);
                    mod_answer().path = paths[0];
                },
                nullptr, window, filters, filter_count, downloads.empty() ? nullptr : downloads.c_str(), false);
        };
#if defined(SDL_PLATFORM_ANDROID)
        // Assetto Corsa's base files in the app's storage: looked for again every few seconds until they are there
        // (a PC sends them while the launcher is open).
        bool base_files = has_base_files(app_game_folder());
        Uint64 base_files_looked = SDL_GetTicksNS();
#endif
        if (!session.folder.empty()) read_library_in(session.folder, false);

        int w = 0, h = 0;
        float dp = 0;
        SDL_Texture* frame = nullptr;
        int idle = 0;
        while (!quit && !left) {
            // The window's size in pixels, and what is drawn for it.
            int nw = 0, nh = 0;
            SDL_GetWindowSizeInPixels(window, &nw, &nh);
            const float ndp = std::max(SDL_GetWindowDisplayScale(window), 0.5f);
            if (nw > 0 && nh > 0 && (nw != w || nh != h || ndp != dp || !view)) {
                w = nw, h = nh, dp = ndp;
                if (frame) SDL_DestroyTexture(frame);
                frame = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, w * kOver, h * kOver);
                if (!frame) {
                    std::fprintf(stderr, "no picture of %dx%d: %s\n", w * kOver, h * kOver, SDL_GetError());
                    break;
                }
                SDL_SetTextureScaleMode(frame, SDL_SCALEMODE_LINEAR);
                SDL_SetTextureBlendMode(frame, SDL_BLENDMODE_NONE);
                if (view) {
                    view->resize(w * kOver, h * kOver, dp * kOver);
                } else {
                    std::printf("the window %dx%d, %.2f to the design's pixel, %s\n", w, h, double(dp), SDL_GetRendererName(r));
                    view = LauncherView::create(r, w * kOver, h * kOver, dp * kOver, headset, actions, o.manager);
                    if (!view) break;
                    view->set_player_settings(saved_player_settings(headset));
                    if (headset) view->set_downloaded_filter(launcher::read_preferences(launcher::preferences_file()).downloaded_only);
                    if (link_none) view->set_headset({}, false);
#if defined(SDL_PLATFORM_ANDROID)
                    view->set_base_files(base_files);
#else
                    view->set_base_files(!o.no_base_files);
#endif
                    view->set_library(library, session), view->set_folder(session.folder, shown(session.folder));
                    view->set_lobby(lobby.lobby()); // (ours, before any)
                    if (reading.valid()) view->set_progress("", 0), view->show(LauncherView::Screen::Reading);
                    if (const auto why = gt3r::read_host_file(error_file())) {
                        view->set_notice(std::string(why->begin(), why->end()));
                        gt3r::host_remove(error_file());
                    }
                    show_results();
                }
            }
            if (!view) {
                SDL_WaitEventTimeout(nullptr, 20);
                for (SDL_Event e; SDL_PollEvent(&e);) quit |= e.type == SDL_EVENT_QUIT;
                continue;
            }
            // Waiting when nothing moves.
            if (idle > 2) SDL_WaitEventTimeout(nullptr, drive.running() || waiting_drive || view->reading() || reading.valid() ? 15 : 100);
            for (SDL_Event e; SDL_PollEvent(&e);) {
                if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) quit = true;
                if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE && view->screen() == LauncherView::Screen::Starting) actions.cancel();
                if ((e.type == SDL_EVENT_WINDOW_EXPOSED || e.type == SDL_EVENT_RENDER_TARGETS_RESET)) idle = 0;
                if (results) results->event(e, SDL_GetWindowPixelDensity(window));
                else view->event(e, SDL_GetWindowPixelDensity(window) * kOver);
            }
            if (results_done) {
                results.reset(), results_done = false, idle = 0;
                if (std::exchange(results_again, false)) actions.drive();
                if (left) break;
            }
            {
                std::lock_guard lock(folder_answer().m);
                if (folder_answer().path) view->set_folder(*folder_answer().path, shown(*folder_answer().path)), folder_answer().path.reset();
            }
            // A mod's archive picked: queued in Jobs, Jobs opened.
            std::optional<std::string> mod_picked;
            {
                std::lock_guard lock(mod_answer().m);
                mod_picked = std::exchange(mod_answer().path, std::nullopt);
            }
            if (mod_picked) {
                const std::string content = !library.content.empty() ? library.content : session.folder;
                std::printf("installing %s into %s\n", mod_picked->c_str(), content.c_str());
                jobs.install(*mod_picked, archive_name(*mod_picked), content);
                view->show_jobs(true), idle = 0;
            }
            // The jobs' news: four times a second while one goes, at once otherwise; an install or a pack done reads
            // the library again (what arrived, a track's models gone).
            if (jobs.changes() != jobs_seen && SDL_GetTicksNS() - jobs_shown > 250'000'000) {
                jobs_seen = jobs.changes(), jobs_shown = SDL_GetTicksNS();
                const std::vector<launcher::Job> now = jobs.jobs();
                for (const launcher::Job& j : now) {
                    const auto was = jobs_were.find(j.key());
                    const bool brings = j.kind == launcher::Job::Kind::Install || j.kind == launcher::Job::Kind::Pack;
                    if (brings && j.state == launcher::Job::State::Done && (was == jobs_were.end() || was->second != launcher::Job::State::Done)) jobs_refresh = true;
                    if (j.kind == launcher::Job::Kind::Install && j.state == launcher::Job::State::Failed && was != jobs_were.end() &&
                        was->second != launcher::Job::State::Failed && !j.installed.added.empty())
                        jobs_refresh = true; // (what it wrote before it failed)
                }
                jobs_were.clear();
                for (const launcher::Job& j : now) jobs_were[j.key()] = j.state;
                view->set_jobs(now), tell_packing();
                idle = 0;
            }
#if defined(SDL_PLATFORM_ANDROID)
            // The picker's answer: a folder with cars and tracks in it is used straight away.
            if (const auto pick = take_folder_pick()) {
                idle = 0;
                if (pick->kind == FolderPick::Picked) {
                    std::printf("the open-ac folder: %s\n", pick->tree.c_str());
                    view->set_folder(pick->tree, shown(pick->tree));
                    ready_folder(pick->tree);
                    read_library_in(pick->tree, true);
                } else if (pick->kind == FolderPick::NotKept) {
                    view->set_notice("open-ac cannot keep using that folder: choose one in the headset's storage.");
                } else if (pick->kind == FolderPick::NoPicker) {
                    view->set_notice("The headset has no folder picker.");
                }
            }
#endif
#if defined(SDL_PLATFORM_ANDROID)
            if (!base_files && SDL_GetTicksNS() - base_files_looked > 3'000'000'000) {
                base_files_looked = SDL_GetTicksNS();
                if ((base_files = has_base_files(app_game_folder()))) view->set_base_files(true), idle = 0;
            }
#endif
            if (reading.valid()) {
                if (reading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                    launcher::Library l = reading.get();
                    idle = 0;
#if defined(SDL_PLATFORM_ANDROID)
                    // (before the library: the screen it goes on to depends on them; Steam is asked for them, if need be, now)
                    base_files = has_base_files(app_game_folder()), view->set_base_files(base_files), steam_seen = ~0u;
                    if (base_not_copied.exchange(false)) view->set_notice("The game's files in the base folder could not be copied. Is there room?");
#endif
                    if (!adopt) {
                        library = std::move(l);
                        view->set_library(library, session);
                        if (o.screen != "car" && !library.empty() && !o.manager) view->show(screen_of(o.screen));
                    } else if (!l.empty()) {
                        launcher::Session s = view->session();
                        s.folder = l.content, library = std::move(l);
                        view->set_library(library, s);
                        session = view->session();
                        save_session(session);
                    } else if (headset && !l.content.empty()) {
                        // Kept with nothing in it yet: the headset's Empty screen says how to fill it.
                        launcher::Session s = view->session();
                        s.folder = l.content, library = std::move(l);
                        view->set_library(library, s);
                        session = view->session();
                        save_session(session);
                    } else {
                        if (headset) view->set_notice("No cars and tracks folders there: choose the open-ac folder in Documents.");
                        view->show(LauncherView::Screen::Folder); // (it says what the folder lacks)
                    }
                    tell_link();
                    jobs.scan(library), tell_packing();
                } else {
                    // How long it takes is not known: the meter comes ever closer to the end.
                    view->set_progress("", 1 - std::exp(-float(double(SDL_GetTicksNS() - reading_since) / 1e9) / 1.5f));
                }
            }
            if (drive.running()) {
                int code = 0;
                const bool on = drive.poll(code);
                if (drive.stage() != stage) {
                    stage = drive.stage(), stage_since = SDL_GetTicksNS();
                    if (stage == "ready") show(false);
                }
                if (!on) {
                    if (view->online() != "solo") lobby.drive_ended(), view->set_lobby(lobby.lobby());
                    view->leave_starting();
                    show_results();
                    if (stage == "ready") show(true);
                    if (code != 0) view->set_notice((stage == "ready" ? "The drive stopped: " : "The drive did not start: ") + drive.last_line());
                } else if (stage != "ready") {
                    // How long each stage takes is not known: each comes ever closer to its share.
                    const float t = 1 - std::exp(-float(double(SDL_GetTicksNS() - stage_since) / 1e9) / 4);
                    const bool starting = stage == "starting";
                    view->set_progress(starting ? "Starting the drive" : "Reading the track and the car", starting ? 0.8f + 0.2f * t : 0.75f * t);
                }
            }
            if (!library.empty() && !reading.valid()) want_lods();
            // A drive waiting for its LODs and the shaders: how far they are, then the drive.
            if (waiting_drive) {
                if (const auto hold = jobs.hold(own_car, grid_cars)) view->set_progress(hold->line, hold->share);
                else {
                    const std::vector<std::string> online = std::move(*waiting_drive);
                    waiting_drive.reset(), idle = 0, start_drive(online);
                }
            }
            // The update's news.
            if (update.poll()) view->set_update(update.view()), idle = 0;
            // The lobby's news; started, the drive with it.
            if (lobby.poll()) {
                view->set_lobby(lobby.lobby());
                if (const std::vector<std::string> online = lobby.take_drive_args(); !online.empty()) start_drive(online);
            }
            // Steam's news: four times a second while something downloads or the library is read, at once otherwise.
            const bool steam_busy = !steam_was.queue.empty() || steam_was.account == steam::Service::Account::Connecting ||
                                    (steam_was.account == steam::Service::Account::SignedIn && !steam_was.catalog);
            if (steam && (steam->changes() != steam_seen || (steam_busy && SDL_GetTicksNS() - steam_shown > 250'000'000))) {
                steam_seen = steam->changes(), steam_shown = SDL_GetTicksNS();
                steam::Service::Snapshot now = steam->snapshot();
                const std::string catalog_folder = now.catalog ? now.catalog_folder : "";
                // (read again each time Steam has read it again: what the account owns may have changed)
                if ((catalog_folder != catalog.content || now.catalog_read != catalog_read_for) && !catalog_reading.valid())
                    catalog_reading = std::async(std::launch::async, catalog_in, catalog_folder), catalog_read_for = now.catalog_read;
                if (now.code != code_text) {
                    if (!code_picture.empty()) gt3r::host_remove(code_picture);
                    code_text = now.code, code_picture = write_code(steam_folder(), code_text, ++codes);
                    view->set_sign_in_code(code_picture);
                }
                if (now.arrived != steam_was.arrived && !session.folder.empty() && !refreshing.valid())
                    refreshing = std::async(std::launch::async, library_in, session.folder);
#if defined(SDL_PLATFORM_ANDROID)
                // The game's files, from Steam once signed in when no PC sent them.
                const bool base_queued = std::any_of(now.queue.begin(), now.queue.end(), [](const auto& d) { return d.kind == steam::Service::Kind::BaseFiles; });
                if (!base_files && !reading.valid() && now.account == steam::Service::Account::SignedIn && now.catalog && !base_queued && now.arrived == steam_was.arrived)
                    steam->download(steam::Service::Kind::BaseFiles, "", app_game_folder());
#endif
                view->set_steam(now, catalog, free_bytes());
                if (!named && now.account == steam::Service::Account::SignedIn && !now.name.empty() && now.name != lobby.name())
                    lobby.set_name(now.name), view->set_lobby(lobby.lobby());
                steam_was = std::move(now);
                idle = 0;
            }
            // The configs' news: four times a second while something comes, at once otherwise.
            if (csp && csp->changes() != csp_seen && SDL_GetTicksNS() - csp_shown > 250'000'000) {
                csp_seen = csp->changes(), csp_shown = SDL_GetTicksNS();
                view->set_configs(csp->snapshot());
                idle = 0;
            }
            if (catalog_reading.valid() && catalog_reading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                catalog = catalog_reading.get(), steam_seen = ~0u; // (shown with the next news)
            }
            if (jobs_refresh && !refreshing.valid() && !session.folder.empty())
                refreshing = std::async(std::launch::async, library_in, session.folder), jobs_refresh = false;
            if (refreshing.valid() && refreshing.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                library = refreshing.get(), view->refresh_library(library), idle = 0;
                jobs.scan(library);
#if defined(SDL_PLATFORM_ANDROID)
                if ((base_files = has_base_files(app_game_folder()))) view->set_base_files(true);
#endif
            }
            // The headset's news, ten times a second at most.
            if (link && link->changes() != link_seen && SDL_GetTicksNS() - link_shown > 100'000'000) {
                link_seen = link->changes(), link_shown = SDL_GetTicksNS();
                view->set_headset(link->snapshot(), !install.empty());
                idle = 0;
            }
            if (view->update() || results) idle = 0;
            // Persist selection and all session controls on the frame they change, not just Drive/normal exit.
            if (!reading.valid() && !library.empty() && (view->online() == "solo" || view->online() == "host")) {
                auto s = view->session(); s.folder = session.folder;
                if (!(s == session)) { session = s; save_session(session); }
            }
            if (idle++ > 2 || (SDL_GetWindowFlags(window) & SDL_WINDOW_HIDDEN)) continue;
            if (results) {
                SDL_SetRenderTarget(r, nullptr);
                SDL_SetRenderDrawColor(r, 10, 15, 24, 255);
                SDL_RenderClear(r);
                results->render(w, h);
                SDL_RenderPresent(r);
                continue;
            }
            SDL_SetRenderTarget(r, frame);
            SDL_SetRenderDrawColor(r, 10, 15, 24, 255);
            SDL_RenderClear(r);
            view->render();
            SDL_SetRenderTarget(r, nullptr);
            SDL_RenderTexture(r, frame, nullptr, nullptr);
            SDL_RenderPresent(r);
        }
        if (view && !left && !library.empty() && (view->online() == "solo" || view->online() == "host")) {
            launcher::Session s = view->session();
            s.folder = session.folder;
            save_session(s);
        }
        if (catalog_reading.valid()) catalog_reading.wait();
        if (refreshing.valid()) refreshing.wait();
        if (!code_picture.empty()) gt3r::host_remove(code_picture);
        steam.reset(); // (a download going pauses; the queue goes on next time)
        results.reset(), view.reset();
        if (frame) SDL_DestroyTexture(frame);
    }
    ui::pictures().stop();
    ui::set_window(nullptr);
    ui::stop();
    SDL_DestroyRenderer(r);
    SDL_DestroyWindow(window);
#if defined(SDL_PLATFORM_ANDROID)
    if (left) start_drive_activity();
#endif
    SDL_Quit();
    return 0;
}

} // namespace openac::app
