#pragma once
// The launcher (docs/LAUNCHER.md): ui::LauncherView in a window of its own on a PC, or in a panel of the headset's home
// on the Quest. On a PC each drive is this program again, with the session's arguments and --launched: the launcher
// shows how it starts, hides while it runs and comes back when it ends. On the Quest the drive is the app's immersive
// activity (android_app.h), described by args.txt.

#include <optional>
#include <string>
#include <vector>

namespace openac::app {

struct LauncherOptions {
    std::string program;             // this program's path, as it was started
    std::vector<std::string> drive;  // arguments every drive is given
    std::string folder;              // the game's folder (or its content folder) instead of the one kept or found
    // open-ac-manager (src/manager): the Headset screen alone, with the folder it sends from; no drive, no CSP configs,
    // no mods. Its window is "open-ac Manager"; the folder is the one the launcher keeps.
    bool manager = false;
    // For checks: a picture of a screen ("car", "track", "mode", "folder", "starting", "reading", "empty", "game-files",
    // "headset", "sign-in", "settings", "mod", "lobby", "join")
    // written; its window is never shown.
    std::string shot, screen = "car";
    std::vector<std::pair<int, int>> clicks; // clicked there first, in turn
    std::optional<std::pair<int, int>> hover; // the pointer there last (what it highlights)
    struct Wheel {
        int x = 0, y = 0;
        float lines = 0;
    };
    std::optional<Wheel> wheel; // the mouse's wheel turned there, after the clicks (lines down)
    int width = 1280, height = 800; // the picture's size
    bool headset = false;           // as the Quest's panel has it
    bool no_base_files = false;     // as a headset without Assetto Corsa's base files has it
    // A PC's headset on the cable, made up for the picture: "none", "access" (file access off), "unreachable",
    // "reading", "connected", "base-missing", "no-install", "no-app", "base-sending", "sending", "cable-out", "no-room".
    // With --screen headset and nothing given: "connected".
    std::string headset_state;
    // The headset's Steam made up for the picture: "signed-out", "signing-in", "connecting", "signed-in", "expired",
    // "offline", "reading" (its library being read), "downloading" (a car going, one waiting, one failed). Its catalog
    // is the one kept in the user's folder. With --panel and nothing given: "signed-in", as the Quest always has Steam
    // (its header shown); "none": no Steam.
    std::string steam_state;
    // CSP's configs made up for the picture: "first" (the set coming), "checking", "current", "updates", "offline",
    // "failed" (the set's download), "extras" (the chosen track's going), "extras-failed".
    std::string csp_state;
    // Jobs made up for the picture (docs/LAUNCHER.md "Jobs"): "packing" (another track packing, one waiting),
    // "installing" (a mod's archive going), "mixed" (a pack going and one waiting, an install failed, a pack and an
    // install done), "lods" (a car's going, the shaders waiting, two done), "done" (only finished ones), "many" (more than the sheet holds).
    std::string jobs_state;
    // The chosen track as packing has it, made up for the picture (the headset's): "wants", "packed", "going",
    // "failed"; the other tracks some wanting their pack, some packed.
    std::string pack_state;
    // A sheet over the screen for the picture: "jobs", "confirm" (the pack's), "update".
    std::string sheet;
    // open-ac's update made up for the picture (docs/UPDATES.md): "offered", "going", "ready", "allow", "room",
    // "failed", "new"; Settings' "current", "checking", "offline".
    std::string update_state;
    float shaders_share = -1; // the headset's shaders being built, made up for the picture: percent (below 0: not)
    // A lobby made up for the picture (docs/LAUNCHER.md "Online"): the host's "host" (before it is open), "opening",
    // "open" (four players in), "open-alone"; a guest's "typing" (five characters in), "joining", "failed", "joined",
    // "newer" and "older" (the host's open-ac another version: docs/UPDATES.md "Lobbies").
    std::string lobby_state;
};

int run_launcher(const LauncherOptions& options);

// The Quest: why a drive that the launcher started ended without one, kept for the launcher's next start.
void leave_drive_error(const std::string& why);

} // namespace openac::app
