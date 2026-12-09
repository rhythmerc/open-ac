#include "openac/transfer/kmtp_device.h"

#if defined(OPENAC_KMTP)

#include <gio/gio.h>
#include <gio/gunixfdlist.h>

#include <fcntl.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <fstream>
#include <map>
#include <thread>

namespace openac::transfer {

namespace {

// kmtpd's interfaces (kio-extras, mtp/shared/org.kde.kmtp.*.xml).
constexpr const char* kService = "org.kde.kmtpd5";
constexpr const char* kDaemon = "/modules/kmtpd";
constexpr const char* kStorage = "org.kde.kmtp.Storage";
constexpr int kCallMs = 10 * 60 * 1000; // (a large folder's listing takes long)
// kmtpd remembers where a path led for a minute, the paths in a renamed folder too: see Device::rename below.
constexpr auto kPathsKept = std::chrono::seconds(61);

GDBusConnection* bus() {
    static GDBusConnection* const b = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr); // (kept for the run)
    return b;
}

// A call's answer, null when it failed. NO_AUTO_START: kmtpd is never started by a call from here.
struct Reply {
    GVariant* v = nullptr;
    Reply(GVariant* v) : v(v) {}
    Reply(const Reply&) = delete;
    ~Reply() {
        if (v) g_variant_unref(v);
    }
    explicit operator bool() const { return v != nullptr; }
};

Reply call(const std::string& object, const char* interface, const char* method, GVariant* args, const char* reply_type,
           GUnixFDList* fds = nullptr) {
    if (!bus()) {
        if (args) g_variant_unref(g_variant_ref_sink(args));
        return nullptr;
    }
    GError* error = nullptr;
    GVariant* r = g_dbus_connection_call_with_unix_fd_list_sync(bus(), kService, object.c_str(), interface, method, args,
                                                                reply_type ? G_VARIANT_TYPE(reply_type) : nullptr,
                                                                G_DBUS_CALL_FLAGS_NO_AUTO_START,
                                                                kCallMs, fds, nullptr, nullptr, &error);
    if (error) g_error_free(error);
    return r;
}

Reply property(const std::string& object, const char* interface, const char* name) {
    return call(object, "org.freedesktop.DBus.Properties", "Get", g_variant_new("(ss)", interface, name), "(v)");
}

std::string string_property(const std::string& object, const char* interface, const char* name) {
    const Reply r = property(object, interface, name);
    if (!r) return {};
    GVariant* v = nullptr;
    g_variant_get(r.v, "(v)", &v);
    std::string out = g_variant_is_of_type(v, G_VARIANT_TYPE_STRING) ? g_variant_get_string(v, nullptr) : "";
    g_variant_unref(v);
    return out;
}

std::optional<std::uint64_t> number_property(const std::string& object, const char* interface, const char* name) {
    const Reply r = property(object, interface, name);
    if (!r) return std::nullopt;
    GVariant* v = nullptr;
    g_variant_get(r.v, "(v)", &v);
    std::optional<std::uint64_t> out;
    if (g_variant_is_of_type(v, G_VARIANT_TYPE_UINT64)) out = g_variant_get_uint64(v);
    g_variant_unref(v);
    return out;
}

std::vector<std::string> objects(const std::string& object, const char* interface, const char* method) {
    std::vector<std::string> out;
    const Reply r = call(object, interface, method, nullptr, "(ao)");
    if (!r) return out;
    GVariantIter* it = nullptr;
    const char* path = nullptr;
    g_variant_get(r.v, "(ao)", &it);
    while (g_variant_iter_next(it, "&o", &path)) out.push_back(path);
    g_variant_iter_free(it);
    return out;
}

// The USB vendor of the device kmtpd names by Solid's udi: its sysfs path after "/org/kde/solid/udev".
std::string usb_vendor(const std::string& udi) {
    const std::string prefix = "/org/kde/solid/udev";
    if (udi.rfind(prefix, 0) != 0) return {};
    for (std::string dir = udi.substr(prefix.size()); dir.size() > 12; dir = dir.substr(0, dir.rfind('/'))) {
        std::string vendor;
        if (std::ifstream(dir + "/idVendor") >> vendor) return vendor;
    }
    return {};
}

int number_reply(const Reply& r, int failed) {
    if (!r) return failed;
    gint32 n = failed;
    g_variant_get(r.v, "(i)", &n);
    return n;
}

class KmtpDevice : public Device {
public:
    KmtpDevice(std::string device, std::string storage) : device_(std::move(device)), storage_(std::move(storage)) {}

    std::optional<std::vector<Entry>> list(const std::string& folder) override {
        wait_for_renamed(folder);
        const Reply r = call(storage_, kStorage, "getFilesAndFolders", g_variant_new("(s)", folder.c_str()), "(a(uuustxs)i)");
        if (!r) return gone();
        GVariantIter* it = nullptr;
        gint32 exists = 1;
        g_variant_get(r.v, "(a(uuustxs)i)", &it, &exists);
        std::vector<Entry> out;
        guint32 id, parent, storage;
        const char *name, *type;
        guint64 size;
        gint64 time;
        while (g_variant_iter_next(it, "(uuu&stx&s)", &id, &parent, &storage, &name, &size, &time, &type))
            out.push_back({name, std::string(type) == "inode/directory", size});
        g_variant_iter_free(it);
        if (exists != 0) return std::nullopt;
        return out;
    }

    bool make_folder(const std::string& path) override {
        wait_for_renamed(path);
        // The new folder's id; -1: a folder there already, -2: a file; 0: failed. Its interface says "i", kmtpd 26.08
        // answers "u" (the same 32 bits).
        const Reply reply = call(storage_, kStorage, "createFolder", g_variant_new("(s)", path.c_str()), nullptr);
        std::int32_t r = 0;
        if (reply && g_variant_is_of_type(reply.v, G_VARIANT_TYPE("(i)"))) g_variant_get(reply.v, "(i)", &r);
        else if (reply && g_variant_is_of_type(reply.v, G_VARIANT_TYPE("(u)"))) {
            guint32 u = 0;
            g_variant_get(reply.v, "(u)", &u);
            r = std::int32_t(u);
        }
        return r > 0 || r == -1 || (gone(), false);
    }

    bool send(const std::string& from, const std::string& to, const std::function<bool(std::uint64_t)>& sent) override {
        wait_for_renamed(to);
        const int fd = open(from.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) return false;
        bool stopped = false;
        const int result = copy(fd, "sendFileFromFileDescriptor", to, [&](std::uint64_t n) {
            if (!stopped && !sent(n)) stopped = true; // (kmtpd cannot stop a file: it goes on to its end)
        });
        close(fd);
        return result == 0 && !stopped;
    }

    std::optional<std::string> read_text(const std::string& path) override {
        wait_for_renamed(path);
        std::FILE* file = std::tmpfile();
        if (!file) return std::nullopt;
        std::optional<std::string> out;
        if (copy(fileno(file), "getFileToFileDescriptor", path, [](std::uint64_t) {}) == 0) {
            std::string text;
            char part[4096];
            std::rewind(file);
            for (size_t n; (n = std::fread(part, 1, sizeof part, file)) > 0;) text.append(part, n);
            out = std::move(text);
        }
        std::fclose(file);
        return out;
    }

    bool rename(const std::string& path, const std::string& name) override {
        wait_for_renamed(path);
        const int r = number_reply(call(storage_, kStorage, "setFileName", g_variant_new("(ss)", path.c_str(), name.c_str()), "(i)"), 1);
        if (r != 0) return gone(), false;
        // kmtpd keeps the paths it found in the folder renamed, leading to their files in their new place: none of them
        // is used until it has forgotten them.
        renamed_[path] = std::chrono::steady_clock::now();
        return true;
    }

    bool remove(const std::string& path) override {
        wait_for_renamed(path);
        return number_reply(call(storage_, kStorage, "deleteObject", g_variant_new("(s)", path.c_str()), "(i)"), 1) == 0 ||
               (gone(), false);
    }

    std::optional<Room> room() override {
        const auto free = number_property(storage_, kStorage, "freeSpaceInBytes");
        const auto capacity = number_property(storage_, kStorage, "maxCapacity");
        if (!free || !capacity) return gone(), std::nullopt;
        return Room{*capacity, *free};
    }

    bool connected() const override { return connected_; }

private:
    // A copy's start, then its copyProgress signals and copyFinished's result (both the storage's: one copy at a time).
    template <class Progress>
    int copy(int fd, const char* method, const std::string& path, const Progress& progress) {
        struct Wait {
            const Progress& progress;
            std::optional<int> result;
            std::chrono::steady_clock::time_point heard = std::chrono::steady_clock::now();
        } wait{progress};
        GMainContext* context = g_main_context_new();
        g_main_context_push_thread_default(context);
        const guint subscription = g_dbus_connection_signal_subscribe(
            bus(), kService, kStorage, nullptr, storage_.c_str(), nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
            [](GDBusConnection*, const char*, const char*, const char*, const char* signal, GVariant* args, gpointer data) {
                Wait& w = *static_cast<Wait*>(data);
                w.heard = std::chrono::steady_clock::now();
                if (std::string(signal) == "copyProgress" && g_variant_is_of_type(args, G_VARIANT_TYPE("(tt)"))) {
                    guint64 done, total;
                    g_variant_get(args, "(tt)", &done, &total);
                    w.progress(done);
                } else if (std::string(signal) == "copyFinished" && g_variant_is_of_type(args, G_VARIANT_TYPE("(i)"))) {
                    gint32 r;
                    g_variant_get(args, "(i)", &r);
                    w.result = r;
                }
            },
            &wait, nullptr);
        GUnixFDList* fds = g_unix_fd_list_new();
        g_unix_fd_list_append(fds, fd, nullptr);
        int result = number_reply(call(storage_, kStorage, method, g_variant_new("(hs)", 0, path.c_str()), "(i)", fds), 1);
        g_object_unref(fds);
        if (result == 0) {
            // Its signals; when none has come for half a minute, the device may be gone.
            GSource* tick = g_timeout_source_new(500);
            g_source_set_callback(tick, [](gpointer) { return gboolean(G_SOURCE_CONTINUE); }, nullptr, nullptr);
            g_source_attach(tick, context);
            while (!wait.result) {
                g_main_context_iteration(context, TRUE);
                if (std::chrono::steady_clock::now() - wait.heard > std::chrono::seconds(30)) {
                    wait.heard = std::chrono::steady_clock::now();
                    if (gone(), !connected_) break;
                }
            }
            g_source_destroy(tick);
            g_source_unref(tick);
            result = wait.result.value_or(1);
        } else {
            gone();
        }
        g_dbus_connection_signal_unsubscribe(bus(), subscription);
        g_main_context_pop_thread_default(context);
        g_main_context_unref(context);
        return result;
    }

    // After a failure: whether kmtpd still has the device.
    std::nullopt_t gone() {
        bool there = false;
        for (const std::string& d : objects(kDaemon, "org.kde.kmtp.Daemon", "listDevices")) there |= d == device_;
        connected_ = there;
        return std::nullopt;
    }

    void wait_for_renamed(const std::string& path) {
        for (auto it = renamed_.begin(); it != renamed_.end();) {
            const auto since = std::chrono::steady_clock::now() - it->second;
            if (since >= kPathsKept) {
                it = renamed_.erase(it);
                continue;
            }
            if (path.size() > it->first.size() && path.compare(0, it->first.size(), it->first) == 0 && path[it->first.size()] == '/')
                std::this_thread::sleep_for(kPathsKept - since);
            ++it;
        }
    }

    std::string device_, storage_;
    bool connected_ = true;
    std::map<std::string, std::chrono::steady_clock::time_point> renamed_;
};

} // namespace

std::vector<KmtpQuest> kmtp_quests() {
    std::vector<KmtpQuest> out;
    if (!bus()) return out;
    for (const std::string& d : objects(kDaemon, "org.kde.kmtp.Daemon", "listDevices"))
        if (usb_vendor(string_property(d, "org.kde.kmtp.Device", "udi")) == "2833")
            out.push_back({d, string_property(d, "org.kde.kmtp.Device", "friendlyName")});
    return out;
}

std::unique_ptr<Device> open_kmtp(const KmtpQuest& quest) {
    const std::vector<std::string> storages = objects(quest.object, "org.kde.kmtp.Device", "listStorages");
    if (storages.empty()) return nullptr;
    return std::make_unique<KmtpDevice>(quest.object, storages.front());
}

} // namespace openac::transfer

#else

namespace openac::transfer {

std::vector<KmtpQuest> kmtp_quests() { return {}; }
std::unique_ptr<Device> open_kmtp(const KmtpQuest&) { return nullptr; }

} // namespace openac::transfer

#endif
