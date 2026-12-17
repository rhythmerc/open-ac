#include "openac/transfer/wpd_device.h"

#if defined(_WIN32)

#include "openac/transfer/headset_files.h"
#include "openac/transfer/headset_log.h"

#include "openac/base/user_data.h"

#include "openac_version.h"

#include "base/file.h"

#include <SDL3/SDL.h>

#include <windows.h>
#include <objbase.h>
#include <cfgmgr32.h>
// (the GUIDs and property keys below defined here, in this file alone: MinGW's libportabledeviceguids is not linked)
#include <initguid.h>
#include <portabledeviceapi.h>
#include <portabledevice.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cwctype>
#include <functional>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace openac::transfer {

namespace {

using Clock = std::chrono::steady_clock;

template <class T>
class Com {
public:
    Com() = default;
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    Com(Com&& o) noexcept : p(std::exchange(o.p, nullptr)) {}
    Com& operator=(Com&& o) noexcept {
        reset(), p = std::exchange(o.p, nullptr);
        return *this;
    }
    ~Com() { reset(); }
    void reset() {
        if (p) p->Release();
        p = nullptr;
    }
    void** put() {
        reset();
        return reinterpret_cast<void**>(&p);
    }
    T* get() const { return p; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }

private:
    T* p = nullptr;
};

// COM on the calling thread (the link's own, or the main thread for the check), for the thread's life.
HRESULT com_on_thread() {
    thread_local const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    return hr == RPC_E_CHANGED_MODE ? S_OK : hr; // (the thread's COM already set up otherwise: usable as it is)
}

std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring out(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n);
    return out;
}

std::string utf8(const wchar_t* s, int length = -1) {
    if (!s || length == 0 || (length < 0 && !*s)) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, s, length, nullptr, 0, nullptr, nullptr);
    std::string out(size_t(std::max(n, 0)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s, length, out.data(), n, nullptr, nullptr);
    if (length < 0 && !out.empty() && out.back() == '\0') out.pop_back();
    return out;
}

std::string utf8(const std::wstring& s) { return utf8(s.c_str(), int(s.size())); }

// "0x80070005 (Access is denied.)"; Windows has no words for WPD's own codes.
std::string hr_text(HRESULT hr) {
    char code[16];
    std::snprintf(code, sizeof code, "0x%08lX", static_cast<unsigned long>(hr));
    wchar_t* words = nullptr;
    const DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                                   nullptr, DWORD(hr), 0, reinterpret_cast<wchar_t*>(&words), 0, nullptr);
    std::string text = n ? utf8(words, int(n)) : std::string();
    if (words) LocalFree(words);
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) text.pop_back();
    return text.empty() ? std::string(code) : std::string(code) + " (" + text + ")";
}

std::string ms_since(Clock::time_point start) {
    return std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count()) + " ms";
}

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool is_quest_id(const std::string& device_id) { return lower(device_id).find("vid_2833") != std::string::npos; }

Com<IPortableDeviceValues> new_values() {
    Com<IPortableDeviceValues> v;
    CoCreateInstance(CLSID_PortableDeviceValues, nullptr, CLSCTX_INPROC_SERVER, IID_IPortableDeviceValues, v.put());
    return v;
}

Com<IPortableDeviceKeyCollection> new_keys(std::initializer_list<PROPERTYKEY> keys) {
    Com<IPortableDeviceKeyCollection> k;
    if (SUCCEEDED(CoCreateInstance(CLSID_PortableDeviceKeyCollection, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_IPortableDeviceKeyCollection, k.put())))
        for (const PROPERTYKEY& key : keys) k->Add(key);
    return k;
}

std::string string_value(IPortableDeviceValues* v, const PROPERTYKEY& key) {
    wchar_t* s = nullptr;
    if (!v || FAILED(v->GetStringValue(key, &s)) || !s) return {};
    std::string out = utf8(s);
    CoTaskMemFree(s);
    return out;
}

// ---- What the PC has: its portable devices, and the Quest's USB devices.

struct Portable {
    std::wstring id;
    std::string name, manufacturer, description;
};

std::optional<std::vector<Portable>> portable_devices(HRESULT& error) {
    error = com_on_thread();
    if (FAILED(error)) return std::nullopt;
    Com<IPortableDeviceManager> m;
    error = CoCreateInstance(CLSID_PortableDeviceManager, nullptr, CLSCTX_INPROC_SERVER, IID_IPortableDeviceManager, m.put());
    if (FAILED(error)) return std::nullopt;
    m->RefreshDeviceList();
    DWORD n = 0;
    error = m->GetDevices(nullptr, &n);
    if (FAILED(error)) return std::nullopt;
    std::vector<PWSTR> ids(n);
    if (n && FAILED(error = m->GetDevices(ids.data(), &n))) return std::nullopt;
    std::vector<Portable> out;
    for (DWORD i = 0; i < n; ++i) {
        Portable p;
        p.id = ids[i];
        CoTaskMemFree(ids[i]);
        const auto text = [&](auto get) {
            DWORD length = 0;
            get(p.id.c_str(), nullptr, &length);
            if (!length) return std::string();
            std::wstring s(length, L'\0');
            if (FAILED(get(p.id.c_str(), s.data(), &length))) return std::string();
            return utf8(s.c_str());
        };
        p.name = text([&](LPCWSTR id, WCHAR* s, DWORD* l) { return m->GetDeviceFriendlyName(id, s, l); });
        p.manufacturer = text([&](LPCWSTR id, WCHAR* s, DWORD* l) { return m->GetDeviceManufacturer(id, s, l); });
        p.description = text([&](LPCWSTR id, WCHAR* s, DWORD* l) { return m->GetDeviceDescription(id, s, l); });
        out.push_back(std::move(p));
    }
    error = S_OK;
    return out;
}

struct Usb {
    std::string instance, name, service, kind; // (kind: its device class, "WPD" for a portable device's)
    ULONG status = 0, problem = 0;
    bool has_problem() const { return (status & DN_HAS_PROBLEM) != 0; }
};

// The USB devices of Oculus's vendor on the bus now: the Quest, and one per interface Windows gave a driver.
std::vector<Usb> quest_usb() {
    std::vector<Usb> out;
    const ULONG flags = CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT;
    ULONG length = 0;
    if (CM_Get_Device_ID_List_SizeW(&length, L"USB", flags) != CR_SUCCESS || length == 0) return out;
    std::vector<wchar_t> list(length);
    if (CM_Get_Device_ID_ListW(L"USB", list.data(), length, flags) != CR_SUCCESS) return out;
    for (const wchar_t* p = list.data(); *p; p += wcslen(p) + 1) {
        Usb u;
        u.instance = utf8(p);
        if (!is_quest_id(u.instance)) continue;
        DEVINST node = 0;
        if (CM_Locate_DevNodeW(&node, const_cast<wchar_t*>(p), CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS) {
            CM_Get_DevNode_Status(&u.status, &u.problem, node, 0);
            const auto text = [&](ULONG property) {
                wchar_t s[512] = {};
                ULONG size = sizeof s - sizeof(wchar_t);
                return CM_Get_DevNode_Registry_PropertyW(node, property, nullptr, s, &size, 0) == CR_SUCCESS ? utf8(s)
                                                                                                           : std::string();
            };
            u.name = text(CM_DRP_FRIENDLYNAME);
            if (u.name.empty()) u.name = text(CM_DRP_DEVICEDESC);
            u.service = text(CM_DRP_SERVICE), u.kind = text(CM_DRP_CLASS);
        }
        out.push_back(std::move(u));
    }
    return out;
}

std::string usb_line(const Usb& u) {
    std::string s = u.instance + "  \"" + u.name + "\"  class " + (u.kind.empty() ? "-" : u.kind) + ", driver " +
                    (u.service.empty() ? "-" : u.service);
    if (u.has_problem()) s += ", PROBLEM code " + std::to_string(u.problem);
    else if (!(u.status & DN_STARTED)) s += ", not started";
    return s;
}

// ---- The device.

// A failure that is the device's, not the call's: it is gone or stopped answering.
bool device_level(HRESULT hr) {
    return hr == E_WPD_DEVICE_NOT_OPEN || hr == E_WPD_DEVICE_IS_HUNG || hr == HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED) ||
           hr == HRESULT_FROM_WIN32(ERROR_GEN_FAILURE) || hr == HRESULT_FROM_WIN32(ERROR_NOT_READY) ||
           hr == HRESULT_FROM_WIN32(ERROR_SEM_TIMEOUT) || hr == HRESULT_FROM_WIN32(ERROR_INVALID_HANDLE) ||
           hr == HRESULT_FROM_WIN32(ERROR_DEV_NOT_EXIST);
}

std::string parent_of(const std::string& path) {
    const size_t slash = path.rfind('/');
    return slash == 0 || slash == std::string::npos ? "/" : path.substr(0, slash);
}

std::string name_of(const std::string& path) { return path.substr(path.rfind('/') + 1); }

std::string join(const std::string& folder, const std::string& name) { return folder == "/" ? "/" + name : folder + "/" + name; }

struct Child {
    std::wstring id;
    Entry entry;
};

class WpdDevice : public Device {
public:
    // Opened, its storage found; null when it cannot be (`why` says).
    static std::unique_ptr<WpdDevice> open(const std::wstring& id, std::string& why) {
        if (const HRESULT hr = com_on_thread(); FAILED(hr)) return why = "COM: " + hr_text(hr), nullptr;
        auto d = std::unique_ptr<WpdDevice>(new WpdDevice);
        d->device_id_ = id;
        HRESULT hr = CoCreateInstance(CLSID_PortableDeviceFTM, nullptr, CLSCTX_INPROC_SERVER, IID_IPortableDevice, d->dev_.put());
        if (FAILED(hr))
            hr = CoCreateInstance(CLSID_PortableDevice, nullptr, CLSCTX_INPROC_SERVER, IID_IPortableDevice, d->dev_.put());
        if (FAILED(hr)) return why = "making a portable device: " + hr_text(hr), nullptr;
        Com<IPortableDeviceValues> client = new_values();
        if (!client) return why = "making its client values", nullptr;
        client->SetStringValue(WPD_CLIENT_NAME, L"open-ac");
        client->SetUnsignedIntegerValue(WPD_CLIENT_MAJOR_VERSION, 0);
        client->SetUnsignedIntegerValue(WPD_CLIENT_MINOR_VERSION, 1);
        client->SetUnsignedIntegerValue(WPD_CLIENT_REVISION, 0);
        client->SetUnsignedIntegerValue(WPD_CLIENT_SECURITY_QUALITY_OF_SERVICE, SECURITY_IMPERSONATION);
        if (FAILED(hr = d->dev_->Open(id.c_str(), client.get()))) return why = "Open: " + hr_text(hr), nullptr;
        if (FAILED(hr = d->dev_->Content(reinterpret_cast<IPortableDeviceContent**>(d->content_.put()))))
            return why = "Content: " + hr_text(hr), nullptr;
        if (FAILED(hr = d->content_->Properties(reinterpret_cast<IPortableDeviceProperties**>(d->props_.put()))))
            return why = "Properties: " + hr_text(hr), nullptr;
        d->entry_keys_ = new_keys({WPD_OBJECT_ORIGINAL_FILE_NAME, WPD_OBJECT_NAME, WPD_OBJECT_CONTENT_TYPE, WPD_OBJECT_SIZE});
        if (!d->entry_keys_) return why = "making a key collection", nullptr;
        // Its storages: the first is the shared storage ("Internal shared storage").
        const auto functional = d->children(WPD_DEVICE_OBJECT_ID);
        if (!functional) return why = "listing the device: " + d->error_, nullptr;
        Com<IPortableDeviceKeyCollection> category = new_keys({WPD_FUNCTIONAL_OBJECT_CATEGORY});
        for (const Child& c : *functional) {
            Com<IPortableDeviceValues> v;
            GUID g{};
            if (SUCCEEDED(d->props_->GetValues(c.id.c_str(), category.get(), reinterpret_cast<IPortableDeviceValues**>(v.put()))) &&
                v && SUCCEEDED(v->GetGuidValue(WPD_FUNCTIONAL_OBJECT_CATEGORY, &g)) && IsEqualGUID(g, WPD_FUNCTIONAL_CATEGORY_STORAGE)) {
                d->storage_ = c.id, d->storage_name_ = c.entry.name;
                break;
            }
        }
        if (d->storage_.empty()) return why = "no storage on it (" + std::to_string(functional->size()) + " objects at its top)", nullptr;
        return d;
    }

    std::optional<std::vector<Entry>> list(const std::string& folder) override {
        bool error = false;
        const auto id = find(folder, error);
        if (!id) return std::nullopt;
        auto kids = children(*id);
        if (!kids) { // (once more from the top: the folder kept may be gone on the headset since, or replaced)
            ids_.clear();
            if (const auto again = find(folder, error)) kids = children(*again);
            else if (!error) return std::nullopt;
        }
        if (!kids) return broke("list " + folder), std::nullopt;
        remember(folder, *kids);
        std::vector<Entry> out;
        for (Child& c : *kids) out.push_back(std::move(c.entry));
        return out;
    }

    bool make_folder(const std::string& path) override {
        bool error = false;
        const auto parent = find(parent_of(path), error);
        if (!parent) return note("make folder " + path + ": its folder is not there"), false;
        const auto kids = children(*parent);
        if (!kids) return broke("make folder " + path), false;
        remember(parent_of(path), *kids);
        for (const Child& c : *kids)
            if (c.entry.name == name_of(path)) return c.entry.folder;
        Com<IPortableDeviceValues> v = new_values();
        if (!v) return false;
        const std::wstring name = wide(name_of(path));
        v->SetStringValue(WPD_OBJECT_PARENT_ID, parent->c_str());
        v->SetStringValue(WPD_OBJECT_ORIGINAL_FILE_NAME, name.c_str());
        v->SetStringValue(WPD_OBJECT_NAME, name.c_str());
        v->SetGuidValue(WPD_OBJECT_CONTENT_TYPE, WPD_CONTENT_TYPE_FOLDER);
        PWSTR made = nullptr;
        const HRESULT hr = content_->CreateObjectWithPropertiesOnly(v.get(), &made);
        if (FAILED(hr)) return broke("make folder " + path, hr), false;
        if (made) ids_[path] = made, CoTaskMemFree(made);
        return true;
    }

    bool send(const std::string& from, const std::string& to, const std::function<bool(std::uint64_t)>& sent) override {
        bool error = false;
        const auto parent = find(parent_of(to), error);
        if (!parent) return note("send " + to + ": its folder is not there"), false;
        SDL_IOStream* file = SDL_IOFromFile(from.c_str(), "rb");
        if (!file) return note("send " + to + ": cannot read " + from + " (" + SDL_GetError() + ")"), false;
        const Sint64 size = SDL_GetIOSize(file);
        Com<IPortableDeviceValues> v = new_values();
        if (!v || size < 0) return SDL_CloseIO(file), false;
        const std::wstring name = wide(name_of(to));
        v->SetStringValue(WPD_OBJECT_PARENT_ID, parent->c_str());
        v->SetStringValue(WPD_OBJECT_ORIGINAL_FILE_NAME, name.c_str());
        v->SetStringValue(WPD_OBJECT_NAME, name.c_str());
        v->SetUnsignedLargeIntegerValue(WPD_OBJECT_SIZE, ULONGLONG(size));
        v->SetGuidValue(WPD_OBJECT_CONTENT_TYPE, WPD_CONTENT_TYPE_UNSPECIFIED);
        v->SetGuidValue(WPD_OBJECT_FORMAT, WPD_OBJECT_FORMAT_UNSPECIFIED);
        Com<IStream> stream;
        DWORD optimal = 0;
        HRESULT hr = content_->CreateObjectWithPropertiesAndData(v.get(), reinterpret_cast<IStream**>(stream.put()), &optimal, nullptr);
        if (FAILED(hr) && !device_level(hr)) { // (once more as a generic file, for a device that wants a content type)
            note("send " + to + " as unspecified content", hr);
            v->SetGuidValue(WPD_OBJECT_CONTENT_TYPE, WPD_CONTENT_TYPE_GENERIC_FILE);
            hr = content_->CreateObjectWithPropertiesAndData(v.get(), reinterpret_cast<IStream**>(stream.put()), &optimal, nullptr);
        }
        if (FAILED(hr)) return SDL_CloseIO(file), broke("send " + to + " (" + std::to_string(size) + " bytes)", hr), false;
        const auto cancel = [&] {
            Com<IPortableDeviceDataStream> data;
            if (SUCCEEDED(stream->QueryInterface(IID_IPortableDeviceDataStream, data.put()))) data->Cancel();
        };
        std::vector<char> buffer(std::clamp<DWORD>(optimal ? optimal : 256 * 1024, 64 * 1024, 4 * 1024 * 1024));
        std::uint64_t done = 0;
        while (true) {
            const size_t n = SDL_ReadIO(file, buffer.data(), buffer.size());
            if (n == 0) break;
            ULONG wrote = 0;
            hr = stream->Write(buffer.data(), ULONG(n), &wrote);
            if (FAILED(hr) || wrote != n) {
                cancel(), SDL_CloseIO(file);
                return broke("send " + to + " at " + std::to_string(done) + " of " + std::to_string(size) + " bytes", FAILED(hr) ? hr : E_FAIL), false;
            }
            done += n;
            if (!sent(done)) return cancel(), SDL_CloseIO(file), false;
        }
        SDL_CloseIO(file);
        if (done != std::uint64_t(size)) return cancel(), note("send " + to + ": read " + std::to_string(done) + " of " + std::to_string(size) + " bytes from " + from), false;
        if (FAILED(hr = stream->Commit(STGC_DEFAULT))) return broke("send " + to + ": its end (Commit)", hr), false;
        Com<IPortableDeviceDataStream> data;
        PWSTR made = nullptr;
        if (SUCCEEDED(stream->QueryInterface(IID_IPortableDeviceDataStream, data.put())) && SUCCEEDED(data->GetObjectID(&made)) && made)
            ids_[to] = made, CoTaskMemFree(made);
        failures_ = 0;
        return true;
    }

    std::optional<std::string> read_text(const std::string& path) override {
        bool error = false;
        const auto id = find(path, error);
        if (!id) return std::nullopt;
        Com<IPortableDeviceResources> resources;
        HRESULT hr = content_->Transfer(reinterpret_cast<IPortableDeviceResources**>(resources.put()));
        if (FAILED(hr)) return broke("read " + path + " (Transfer)", hr), std::nullopt;
        Com<IStream> stream;
        DWORD optimal = 0;
        hr = resources->GetStream(id->c_str(), WPD_RESOURCE_DEFAULT, STGM_READ, &optimal, reinterpret_cast<IStream**>(stream.put()));
        if (FAILED(hr)) return broke("read " + path, hr), std::nullopt;
        std::string text;
        std::vector<char> buffer(std::clamp<DWORD>(optimal ? optimal : 64 * 1024, 4096, 1024 * 1024));
        while (true) {
            ULONG got = 0;
            hr = stream->Read(buffer.data(), ULONG(buffer.size()), &got);
            if (FAILED(hr)) return broke("read " + path + " at " + std::to_string(text.size()) + " bytes", hr), std::nullopt;
            text.append(buffer.data(), got);
            if (got == 0 || hr == S_FALSE) break;
        }
        return text;
    }

    bool rename(const std::string& path, const std::string& name) override {
        bool error = false;
        const auto id = find(path, error);
        if (!id) return note("rename " + path + ": not there"), false;
        if (const auto there = list(parent_of(path));
            there && std::any_of(there->begin(), there->end(), [&](const Entry& e) { return e.name == name; }))
            return note("rename " + path + ": " + name + " is there already"), false;
        Com<IPortableDeviceValues> v = new_values();
        if (!v) return false;
        const std::wstring w = wide(name);
        v->SetStringValue(WPD_OBJECT_ORIGINAL_FILE_NAME, w.c_str());
        Com<IPortableDeviceValues> results;
        HRESULT hr = props_->SetValues(id->c_str(), v.get(), reinterpret_cast<IPortableDeviceValues**>(results.put()));
        HRESULT each = S_OK;
        if (results && SUCCEEDED(results->GetErrorValue(WPD_OBJECT_ORIGINAL_FILE_NAME, &each)) && FAILED(each)) hr = each;
        if (FAILED(hr)) return broke("rename " + path + " to " + name, hr), false;
        const std::wstring kept = *id;
        forget(path);
        ids_[join(parent_of(path), name)] = kept;
        return true;
    }

    bool remove(const std::string& path) override {
        bool error = false;
        const auto id = find(path, error);
        if (!id) return note("remove " + path + ": not there"), false;
        const bool ok = remove_id(*id, path);
        forget(path);
        if (!ok) ids_.clear(), check_gone();
        return ok;
    }

    std::optional<Room> room() override {
        if (!room_keys_) room_keys_ = new_keys({WPD_STORAGE_CAPACITY, WPD_STORAGE_FREE_SPACE_IN_BYTES});
        Com<IPortableDeviceValues> v;
        const HRESULT hr = props_->GetValues(storage_.c_str(), room_keys_.get(), reinterpret_cast<IPortableDeviceValues**>(v.put()));
        ULONGLONG capacity = 0, free = 0;
        if (FAILED(hr) || !v || FAILED(v->GetUnsignedLargeIntegerValue(WPD_STORAGE_CAPACITY, &capacity)) ||
            FAILED(v->GetUnsignedLargeIntegerValue(WPD_STORAGE_FREE_SPACE_IN_BYTES, &free)))
            return broke("room", FAILED(hr) ? hr : E_FAIL), std::nullopt;
        return Room{capacity, free};
    }

    bool connected() const override { return connected_; }

    // For the check: what the last failure was, and the storage's name.
    const std::string& error() const { return error_; }
    const std::string& storage_name() const { return storage_name_; }

    // What a folder holds, by object (the check's listing of the device's top).
    std::optional<std::vector<Child>> children(const std::wstring& parent) {
        Com<IEnumPortableDeviceObjectIDs> e;
        HRESULT hr = content_->EnumObjects(0, parent.c_str(), nullptr, reinterpret_cast<IEnumPortableDeviceObjectIDs**>(e.put()));
        if (FAILED(hr)) return note("EnumObjects", hr), std::nullopt;
        std::vector<Child> out;
        while (true) {
            PWSTR batch[64] = {};
            ULONG got = 0;
            hr = e->Next(64, batch, &got);
            if (FAILED(hr)) return note("EnumObjects' Next", hr), std::nullopt;
            for (ULONG i = 0; i < got; ++i) {
                Child c;
                c.id = batch[i];
                CoTaskMemFree(batch[i]);
                Com<IPortableDeviceValues> v;
                props_->GetValues(c.id.c_str(), entry_keys_.get(), reinterpret_cast<IPortableDeviceValues**>(v.put()));
                c.entry.name = string_value(v.get(), WPD_OBJECT_ORIGINAL_FILE_NAME);
                if (c.entry.name.empty()) c.entry.name = string_value(v.get(), WPD_OBJECT_NAME);
                GUID kind{};
                if (v && SUCCEEDED(v->GetGuidValue(WPD_OBJECT_CONTENT_TYPE, &kind)))
                    c.entry.folder = IsEqualGUID(kind, WPD_CONTENT_TYPE_FOLDER) || IsEqualGUID(kind, WPD_CONTENT_TYPE_FUNCTIONAL_OBJECT);
                ULONGLONG size = 0;
                if (v && SUCCEEDED(v->GetUnsignedLargeIntegerValue(WPD_OBJECT_SIZE, &size))) c.entry.size = size;
                if (c.entry.name.empty()) c.entry.name = utf8(c.id); // (a nameless object: never one of ours)
                out.push_back(std::move(c));
            }
            if (hr != S_OK || got == 0) break; // (S_FALSE: the last of them)
        }
        failures_ = 0;
        return out;
    }

private:
    WpdDevice() = default;

    // A path's object: through the folders down to it, each one's listing kept (object ids last while the device is open).
    std::optional<std::wstring> resolve(const std::string& path, bool& error) {
        if (path.empty() || path == "/") return storage_;
        if (const auto it = ids_.find(path); it != ids_.end()) return it->second;
        const std::string folder = parent_of(path);
        const auto parent = resolve(folder, error);
        if (!parent) return std::nullopt;
        const auto kids = children(*parent);
        if (!kids) return error = true, std::nullopt;
        remember(folder, *kids);
        if (const auto it = ids_.find(path); it != ids_.end()) return it->second;
        return std::nullopt;
    }

    // As resolve, once more from the top when a kept object failed (removed or replaced on the headset since).
    std::optional<std::wstring> find(const std::string& path, bool& error) {
        error = false;
        auto id = resolve(path, error);
        if (!id && error) {
            ids_.clear(), error = false;
            id = resolve(path, error);
            if (error) note("find " + path), check_gone();
        }
        return id;
    }

    void remember(const std::string& folder, const std::vector<Child>& kids) {
        const std::string in = folder == "/" ? "/" : folder + "/";
        for (auto it = ids_.lower_bound(in); it != ids_.end() && it->first.compare(0, in.size(), in) == 0;)
            it = it->first.find('/', in.size()) == std::string::npos ? ids_.erase(it) : std::next(it);
        for (const Child& c : kids) ids_[join(folder, c.entry.name)] = c.id;
    }

    void forget(const std::string& path) {
        ids_.erase(path);
        const std::string in = path + "/";
        for (auto it = ids_.lower_bound(in); it != ids_.end() && it->first.compare(0, in.size(), in) == 0;) it = ids_.erase(it);
    }

    bool remove_id(const std::wstring& id, const std::string& path) {
        Com<IPortableDevicePropVariantCollection> list;
        HRESULT hr = CoCreateInstance(CLSID_PortableDevicePropVariantCollection, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_IPortableDevicePropVariantCollection, list.put());
        if (FAILED(hr)) return note("remove " + path + ": a collection", hr), false;
        PROPVARIANT pv;
        PropVariantInit(&pv);
        pv.vt = VT_LPWSTR, pv.pwszVal = const_cast<wchar_t*>(id.c_str()); // (Add copies it)
        list->Add(&pv);
        hr = content_->Delete(PORTABLE_DEVICE_DELETE_WITH_RECURSION, list.get(), nullptr);
        if (hr == S_OK) return true; // (S_FALSE: some of it is still there)
        // Without the device's own recursion: what is in it first, then it alone.
        const HRESULT first = hr;
        if (const auto kids = children(id); kids && !kids->empty()) {
            for (const Child& c : *kids)
                if (!remove_id(c.id, path + "/" + c.entry.name)) return false;
        }
        hr = content_->Delete(PORTABLE_DEVICE_DELETE_NO_RECURSION, list.get(), nullptr);
        if (hr != S_OK) return note("remove " + path + " (with what is in it: " + hr_text(first) + ")", hr), false;
        return true;
    }

    void note(const std::string& what, HRESULT hr) { last_hr_ = hr, note(what + ": " + hr_text(hr)); }
    void note(const std::string& what) {
        error_ = what;
        log_line("wpd: " + what);
    }
    // A call that failed: the kept objects dropped (one of them may be why), and the device looked for.
    // (and after three in a row, or one the device itself gave: it is dropped, then opened again if it is still there)
    void broke(const std::string& what, HRESULT hr) {
        note(what, hr), ids_.clear(), check_gone();
        if (connected_ && (device_level(hr) || ++failures_ >= 3)) {
            log_line("wpd: dropping the device (" + std::string(device_level(hr) ? "it stopped answering" : "three failures in a row") + ")");
            connected_ = false;
        }
    }
    void broke(const std::string& what) { broke(what + ": " + error_, last_hr_); }

    void check_gone() {
        HRESULT error = S_OK;
        const auto devices = portable_devices(error);
        if (!devices) return; // (can't tell)
        const bool there = std::any_of(devices->begin(), devices->end(), [&](const Portable& p) { return p.id == device_id_; });
        if (!there && connected_) log_line("wpd: the headset is gone from the portable devices");
        connected_ = there;
    }

    Com<IPortableDevice> dev_;
    Com<IPortableDeviceContent> content_;
    Com<IPortableDeviceProperties> props_;
    Com<IPortableDeviceKeyCollection> entry_keys_, room_keys_;
    std::wstring device_id_, storage_;
    std::string storage_name_, error_;
    std::map<std::string, std::wstring> ids_; // path -> object
    bool connected_ = true;
    int failures_ = 0;  // calls failed since one went through
    HRESULT last_hr_ = S_OK;
};

// ---- The finder.

class WpdFinder : public Finder {
public:
    Plug look(std::string& name) override {
        HRESULT error = S_OK;
        const auto devices = portable_devices(error);
        std::string seen;
        Plug plug = Plug::None;
        if (!devices) {
            seen = "the portable devices cannot be listed: " + hr_text(error);
        } else {
            for (const Portable& p : *devices)
                if (is_quest_id(utf8(p.id))) {
                    id_ = p.id, name = !p.name.empty() ? p.name : !p.description.empty() ? p.description : "Quest";
                    seen = "a Quest's portable device: \"" + name + "\" " + utf8(p.id);
                    plug = Plug::Connected;
                    break;
                }
        }
        if (plug != Plug::Connected) {
            const std::vector<Usb> usb = quest_usb();
            if (!usb.empty()) {
                plug = Plug::AccessOff, name = "Quest";
                seen += std::string(seen.empty() ? "" : "; ") + "a Quest on USB without a portable device (file access off?):";
                for (const Usb& u : usb) seen += "\n    " + usb_line(u);
            } else if (seen.empty()) {
                seen = "no Quest (" + std::to_string(devices->size()) + " other portable devices)";
            }
        }
        if (seen != last_) log_line("wpd: " + seen), last_ = seen;
        return plug;
    }

    std::unique_ptr<Device> open() override {
        std::string why;
        const auto start = Clock::now();
        auto d = WpdDevice::open(id_, why);
        if (!d && why != open_failed_) log_line("wpd: the Quest cannot be opened: " + why);
        open_failed_ = d ? std::string() : why;
        if (d) log_line("wpd: opened in " + ms_since(start) + ", storage \"" + d->storage_name() + "\"");
        return d;
    }

private:
    std::wstring id_;
    std::string last_, open_failed_;
};

std::string windows_version() {
    using Get = LONG(WINAPI*)(OSVERSIONINFOW*);
    OSVERSIONINFOW v{};
    v.dwOSVersionInfoSize = sizeof v;
    if (const HMODULE nt = GetModuleHandleW(L"ntdll.dll"))
        if (const auto get = reinterpret_cast<Get>(reinterpret_cast<void*>(GetProcAddress(nt, "RtlGetVersion"))); get && get(&v) == 0)
            return std::to_string(v.dwMajorVersion) + "." + std::to_string(v.dwMinorVersion) + " build " + std::to_string(v.dwBuildNumber);
    return "(unknown)";
}

std::string bytes_text(std::uint64_t n) {
    char s[32];
    std::snprintf(s, sizeof s, "%.2f GB", double(n) / 1e9);
    return s;
}

} // namespace

std::unique_ptr<Finder> wpd_finder() { return std::make_unique<WpdFinder>(); }

std::string wpd_report() {
    std::string r;
    const auto line = [&](const std::string& s) { r += s + "\n"; };
    line(std::string("open-ac headset check: open-ac ") + OPENAC_VERSION + ", Windows " + windows_version());
    if (const HRESULT hr = com_on_thread(); FAILED(hr)) line("COM: " + hr_text(hr));

    line("\n== The Quest on USB (vendor 2833)");
    const std::vector<Usb> usb = quest_usb();
    if (usb.empty()) line("none: Windows sees no Quest on its USB ports (the cable, the port, or the headset asleep?)");
    for (const Usb& u : usb) line("  " + usb_line(u));

    line("\n== Portable devices");
    HRESULT error = S_OK;
    const auto devices = portable_devices(error);
    if (!devices) line("cannot be listed: " + hr_text(error));
    else if (devices->empty()) line("none");
    std::vector<Portable> quests;
    for (const Portable& p : devices.value_or(std::vector<Portable>{})) {
        line("  \"" + p.name + "\"  maker \"" + p.manufacturer + "\"  description \"" + p.description + "\"\n    " + utf8(p.id));
        if (is_quest_id(utf8(p.id))) quests.push_back(p);
    }
    if (devices && quests.empty())
        line(usb.empty() ? "no Quest among them" : "no Quest among them: the Quest is on USB without file access (put the headset on, "
                                                   "and in its \"USB Detected\" notification choose Allow), or Windows gave its "
                                                   "file access no driver (see PROBLEM above)");

    for (const Portable& q : quests) {
        line("\n== " + q.name);
        auto start = Clock::now();
        std::string why;
        const auto d = WpdDevice::open(q.id, why);
        if (!d) {
            line("open: FAILED (" + ms_since(start) + "): " + why);
            continue;
        }
        line("open: ok (" + ms_since(start) + "), storage \"" + d->storage_name() + "\"");
        if (const auto room = d->room()) line("room: " + bytes_text(room->free) + " free of " + bytes_text(room->capacity));
        else line("room: FAILED: " + d->error());

        const auto show = [&](const std::string& folder, bool names) {
            const auto t = Clock::now();
            const auto entries = d->list(folder);
            if (!entries) {
                line("list " + folder + ": not there (" + ms_since(t) + ")" + (d->error().empty() ? "" : ", last error: " + d->error()));
                return;
            }
            std::string s = "list " + folder + ": " + std::to_string(entries->size()) + " (" + ms_since(t) + ")";
            if (names) {
                for (size_t i = 0; i < entries->size() && i < 40; ++i) s += (i ? ", " : ": ") + (*entries)[i].name + ((*entries)[i].folder ? "/" : "");
                if (entries->size() > 40) s += ", ...";
            }
            line(s);
        };
        show("/", true);
        show("/Documents", true);
        show(kLibrary, true);
        show(std::string(kLibrary) + "/cars", false);
        show(std::string(kLibrary) + "/tracks", false);
        show("/Android/data", false);
        show(kAppFiles, true);
        show(std::string(kAppFiles) + "/" + kBaseFolder, true);
        start = Clock::now();
        if (const auto session = d->read_text(std::string(kAppFiles) + "/session.json"))
            line("read session.json: " + std::to_string(session->size()) + " bytes (" + ms_since(start) + "), library \"" +
                 library_in_session(*session) + "\"");
        else line("read session.json: not there or FAILED (" + ms_since(start) + ")");
        start = Clock::now();
        const Contents c = read_contents(*d);
        line("read as the manager does (" + ms_since(start) + "): app " + (c.app ? "yes" : "no") + ", base files " +
             (c.base_files ? "yes" : "no") + ", library " + c.library + ", " + std::to_string(c.cars.size()) + " cars, " +
             std::to_string(c.tracks.size()) + " tracks, " + std::to_string(c.unfinished.size()) + " unfinished");

        // A small folder sent as a car is: made, files into it, renamed, read back, removed.
        line("\n-- sending a test folder (removed after)");
        const std::string pc = user_data_folder() + "/headset-check";
        gt3r::host_make_dir(pc);
        std::string big(4 * 1024 * 1024, '\0');
        for (size_t i = 0; i < big.size(); ++i) big[i] = char((i * 2654435761u) >> 24);
        const std::string text = "open-ac headset check\n";
        const auto write = [&](const std::string& name, const std::string& data) {
            if (SDL_IOStream* f = SDL_IOFromFile((pc + "/" + name).c_str(), "wb")) SDL_WriteIO(f, data.data(), data.size()), SDL_CloseIO(f);
        };
        write("data.bin", big), write("empty.txt", ""), write("text.txt", text);
        const std::string top = d->list("/Documents") ? "/Documents" : "/Download";
        const std::string folder = top + "/.open-ac-check", part = folder + "/.item.part";
        const auto step = [&](const std::string& what, const std::function<bool()>& f) {
            const auto t = Clock::now();
            const bool ok = f();
            line(what + ": " + (ok ? "ok" : "FAILED") + " (" + ms_since(t) + ")" + (ok ? "" : ": " + d->error()));
            return ok;
        };
        if (d->list(folder)) step("remove one left from before", [&] { return d->remove(folder); });
        if (step("make " + folder, [&] { return d->make_folder(folder); }) &&
            step("make " + part, [&] { return d->make_folder(part); }) &&
            step("make " + part + "/sub", [&] { return d->make_folder(part + "/sub"); })) {
            const auto t = Clock::now();
            const bool ok = d->send(pc + "/data.bin", part + "/sub/data.bin", [](std::uint64_t) { return true; });
            const double s = std::chrono::duration<double>(Clock::now() - t).count();
            char speed[64];
            std::snprintf(speed, sizeof speed, "%.1f MB/s", s > 0 ? double(big.size()) / 1e6 / s : 0.0);
            line("send 4 MB: " + std::string(ok ? "ok" : "FAILED") + " (" + ms_since(t) + ", " + speed + ")" + (ok ? "" : ": " + d->error()));
            step("send an empty file", [&] { return d->send(pc + "/empty.txt", part + "/empty.txt", [](std::uint64_t) { return true; }); });
            step("send a text file", [&] { return d->send(pc + "/text.txt", part + "/text.txt", [](std::uint64_t) { return true; }); });
            step("read it back", [&] { return d->read_text(part + "/text.txt") == text; });
            step("list it with the sizes sent", [&] {
                const auto e = d->list(part + "/sub");
                return e && e->size() == 1 && e->front().name == "data.bin" && e->front().size == big.size();
            });
            step("rename a file", [&] { return d->rename(part + "/text.txt", "renamed.txt"); });
            step("rename the folder into place", [&] { return d->rename(part, "item"); });
            const auto names = [&](const std::string& f) {
                std::vector<std::string> out;
                if (const auto e = d->list(f))
                    for (const Entry& x : *e) out.push_back(x.name);
                std::sort(out.begin(), out.end());
                return out;
            };
            step("listed renamed (the device's own listing)", [&] {
                return names(folder) == std::vector<std::string>{"item"} &&
                       names(folder + "/item") == std::vector<std::string>{"empty.txt", "renamed.txt", "sub"};
            });
            step("a file in a renamed folder read", [&] { return d->read_text(folder + "/item/renamed.txt") == text; });
        }
        step("remove the test folder", [&] { return d->remove(folder); });
        step("gone after", [&] {
            const auto e = d->list(top);
            return e && std::none_of(e->begin(), e->end(), [](const Entry& x) { return x.name == ".open-ac-check"; });
        });
        for (const char* f : {"data.bin", "empty.txt", "text.txt"}) gt3r::host_remove(pc + "/" + f);
        gt3r::host_remove(pc);
    }
    line("\nThe manager's own log: " + log_file());
    return r;
}

} // namespace openac::transfer

#else

namespace openac::transfer {

std::unique_ptr<Finder> wpd_finder() { return nullptr; }
std::string wpd_report() { return "The headset check looks at Windows' portable devices: run it on Windows.\n"; }

} // namespace openac::transfer

#endif
