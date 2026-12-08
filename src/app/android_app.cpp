#include "android_app.h"

#if defined(SDL_PLATFORM_ANDROID)

#include "args_file.h"

#include "openac/base/user_data.h"

#include "base/file.h"

#include <SDL3/SDL.h>

#include <jni.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace openac::app {

std::vector<std::string> android_arguments(const std::vector<std::string>& given) {
    const std::string dir = user_data_folder();
    const bool launcher = std::find(given.begin(), given.end(), "--launcher") != given.end();
    const std::string log = dir + (launcher ? "/launcher" : "/open-ac");
    std::rename((log + ".log").c_str(), (log + ".prev.log").c_str()); // the last run's kept
    std::freopen((log + ".log").c_str(), "a", stdout); // (both at its end, so neither writes over the other)
    std::freopen((log + ".log").c_str(), "a", stderr);
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
    std::vector<std::string> args{"open-ac"};
    args.insert(args.end(), given.begin(), given.end());
    if (launcher) return args;
    if (gt3r::host_path_exists(args_file())) {
        for (const std::string& l : read_lines(args_file())) args.push_back(l);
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
        // A path that is not absolute is in the app's storage.
        for (std::string& a : args)
            if (!a.empty() && a[0] != '-' && a[0] != '/' && gt3r::host_path_exists(dir + "/" + a)) a = dir + "/" + a;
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
    const std::string root = dir + "/assettocorsa/content";
    const std::string car = first(root + "/cars"), track = first(root + "/tracks");
    if (car.empty() || track.empty()) {
        std::fprintf(stderr, "no car or no track under %s (android/README.md)\n", root.c_str());
        return {};
    }
    for (const std::string& a : saved_args()) args.push_back(a);
    args.insert(args.end(), {"--track", track, "--car", car});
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

void start_drive_activity() { call_activity("startDrive"); }
void open_launcher_activity() { call_activity("openLauncher"); }

} // namespace openac::app

#endif
