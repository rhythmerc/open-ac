#include "android_app.h"

#if defined(SDL_PLATFORM_ANDROID)

#include "args_file.h"

#include "openac/base/user_data.h"
#include "openac/launcher/library.h"
#include "openac/launcher/session.h"

#include "base/file.h"
#include "platform/android_activity.h"
#include "platform/document_tree.h"

#include <SDL3/SDL.h>

#include <fcntl.h>
#include <jni.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace openac::app {

namespace {

// The open-ac folder the launcher keeps (its session's folder); "" before one is picked.
std::string library_folder() { return launcher::read_session(user_data_folder() + "/session.json").folder; }

} // namespace

std::vector<std::string> android_arguments(const std::vector<std::string>& given) {
    const std::string dir = user_data_folder();
    const bool launcher = std::find(given.begin(), given.end(), "--launcher") != given.end();
    const std::string log = dir + (launcher ? "/launcher" : "/open-ac");
    std::rename((log + ".log").c_str(), (log + ".prev.log").c_str()); // the last run's kept
    // Put over the two in one step each: freopen() closes them first, and another of the app's threads opening a file just
    // then got 1 or 2 for its own, which Android ends the app for (fdsan, 2026-12-23: seen once).
    if (const int fd = ::open((log + ".log").c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0660); fd >= 0) {
        std::fflush(stdout), std::fflush(stderr);
        ::dup2(fd, STDOUT_FILENO), ::dup2(fd, STDERR_FILENO); // (both at its end, so neither writes over the other)
        ::close(fd);
    }
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
    std::vector<std::string> args{"open-ac"};
    args.insert(args.end(), given.begin(), given.end());
    if (launcher) return args;
    if (gt3r::host_path_exists(args_file())) {
        for (const std::string& l : upgraded(read_lines(args_file()))) args.push_back(l);
        // `--env NAME=VALUE`: an environment variable, set before anything reads it (the engine's diagnostics).
        for (size_t i = 1; i + 1 < args.size();) {
            const size_t eq = args[i + 1].find('=');
            if (args[i] != "--env" || eq == std::string::npos) {
                ++i;
                continue;
            }
            const std::string name = args[i + 1].substr(0, eq), value = args[i + 1].substr(eq + 1);
            SDL_SetEnvironmentVariable(SDL_GetEnvironment(), name.c_str(), value.c_str(), true); // (what SDL_getenv reads)
            setenv(name.c_str(), value.c_str(), 1);
            args.erase(args.begin() + long(i), args.begin() + long(i) + 2);
        }
        if (std::find(args.begin(), args.end(), "--game") == args.end()) args.insert(args.end(), {"--game", app_game_folder()});
        // A path that is not absolute is in the app's storage, or in the open-ac folder's content ("cars/abarth500").
        const std::string content = launcher::content_folder(library_folder());
        for (std::string& a : args) {
            if (a.empty() || a[0] == '-' || a[0] == '/' || gt3r::platform::is_document_tree_path(a)) continue;
            if (gt3r::host_path_exists(dir + "/" + a)) a = dir + "/" + a;
            else if (!content.empty() && gt3r::host_path_exists(content + "/" + a)) a = content + "/" + a;
        }
        std::printf("arguments from %s\n", args_file().c_str());
        return args;
    }
    auto first = [](const std::string& folder) {
        std::vector<std::string> names;
        for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(folder))
            if (e.dir) names.push_back(e.name);
        std::sort(names.begin(), names.end());
        return names.empty() ? std::string() : folder + "/" + names.front();
    };
    const std::string root = launcher::content_folder(library_folder());
    const std::string car = root.empty() ? "" : first(root + "/cars"), track = root.empty() ? "" : first(root + "/tracks");
    if (car.empty() || track.empty()) {
        std::fprintf(stderr, "no car or no track in the open-ac folder (%s; android/README.md)\n", library_folder().c_str());
        return {};
    }
    for (const std::string& a : saved_args()) args.push_back(a);
    args.insert(args.end(), {"--track", track, "--car", car, "--game", app_game_folder()});
    return args;
}

// The activity's method `name`, taking and giving nothing.
static void call_activity(const char* name) {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity) return;
    jclass type = env->GetObjectClass(activity);
    if (jmethodID method = env->GetMethodID(type, name, "()V")) env->CallVoidMethod(activity, method);
    if (env->ExceptionCheck()) {
        std::fprintf(stderr, "the activity's %s failed (logcat has why)\n", name);
        env->ExceptionDescribe();
        env->ExceptionClear();
    }
    env->DeleteLocalRef(type);
    env->DeleteLocalRef(activity);
}

std::string app_game_folder() { return user_data_folder() + "/assettocorsa"; }

void start_drive_activity() { call_activity("startDrive"); }
void open_launcher_activity() { call_activity("openLauncher"); }

void pick_folder(const std::string& start) {
    gt3r::platform::with_activity_method("pickFolder", "(Ljava/lang/String;)Z", [&](JNIEnv* env, jobject act, jmethodID m) {
        jstring s = env->NewStringUTF(start.c_str());
        const bool ok = env->CallBooleanMethod(act, m, s);
        env->DeleteLocalRef(s);
        return ok;
    });
}

std::optional<FolderPick> take_folder_pick() {
    const std::string a = gt3r::platform::with_activity_method(
        "takeFolderPick", "()Ljava/lang/String;", [](JNIEnv* env, jobject act, jmethodID m) {
            return gt3r::platform::take_java_string(env, static_cast<jstring>(env->CallObjectMethod(act, m)));
        });
    if (a.empty()) return std::nullopt;
    switch (a[0]) {
    case 'T': return FolderPick{FolderPick::Picked, a.substr(1)};
    case 'C': return FolderPick{FolderPick::GivenUp, {}};
    case 'K': return FolderPick{FolderPick::NotKept, {}};
    default: return FolderPick{FolderPick::NoPicker, {}};
    }
}

std::string folder_shown(const std::string& folder) {
    const std::string tree = gt3r::platform::document_tree_of(folder);
    if (tree.empty()) return folder;
    // The tree's document id, percent-encoded after "/tree/": "primary:open-ac", "1234-ABCD:Games/open-ac".
    std::string id;
    const std::string encoded = tree.substr(tree.find("/tree/") + 6);
    for (size_t i = 0; i < encoded.size(); ++i) {
        if (encoded[i] == '%' && i + 2 < encoded.size()) {
            id += char(std::strtol(encoded.substr(i + 1, 2).c_str(), nullptr, 16));
            i += 2;
        } else {
            id += encoded[i];
        }
    }
    std::string where = id.substr(id.find(':') + 1) + folder.substr(tree.size()); // "open-ac", "Games/open-ac/content"
    while (where.size() > 1 && where.back() == '/') where.pop_back();
    if (where.empty()) return gt3r::platform::document_tree_name(tree);
    const size_t slash = where.rfind('/');
    return slash == std::string::npos ? where : where.substr(slash + 1) + " in " + where.substr(0, slash);
}

} // namespace openac::app

#endif
