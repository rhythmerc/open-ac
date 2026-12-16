#include "openac/ui/rml.h"

#include "openac/ui/hud_map.h"

#include "base/file.h"

#include <RmlUi/Core.h>
#include <SDL3/SDL.h>

#include "stb_image.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

namespace openac::ui {

namespace {

struct Geometry {
    std::vector<Rml::Vertex> vertices;
    std::vector<int> indices;
};

struct OpenFile {
    gt3r::Bytes data;
    size_t at = 0;
};

bool is_dir(const std::string& path) {
    SDL_PathInfo info;
    return SDL_GetPathInfo(path.c_str(), &info) && info.type == SDL_PATHTYPE_DIRECTORY;
}

} // namespace

#ifdef OPENAC_EMBED_ASSETS
struct BuiltInAsset {
    const char* path;
    const unsigned char* data;
    std::size_t size;
};
const BuiltInAsset* built_in_assets(std::size_t& count); // (cmake/embed_assets.cmake's)
#endif

std::optional<gt3r::Bytes> read_file(const std::string& path) {
#ifdef OPENAC_EMBED_ASSETS
    const std::string p = normal_path(path);
    const std::string root = std::string(kBuiltInAssets) + "/";
    if (p.compare(0, root.size(), root) == 0) {
        std::size_t count = 0;
        const BuiltInAsset* all = built_in_assets(count);
        const std::string rest = p.substr(root.size());
        for (std::size_t i = 0; i < count; ++i)
            if (rest == all[i].path) return gt3r::Bytes(all[i].data, all[i].data + all[i].size);
        return std::nullopt;
    }
#endif
    return gt3r::read_host_file(path);
}

std::string assets_dir() {
#if defined(SDL_PLATFORM_ANDROID)
    return {};
#else
    if (const char* env = std::getenv("OPENAC_ASSETS"); env && *env) return normal_path(env);
    if (const char* base = SDL_GetBasePath()) {
        const std::string beside = normal_path(std::string(base) + "/assets");
        if (is_dir(beside)) return beside;
    }
#if defined(OPENAC_EMBED_ASSETS)
    return kBuiltInAssets;
#elif defined(OPENAC_SOURCE_ASSETS)
    return OPENAC_SOURCE_ASSETS;
#else
    return "assets";
#endif
#endif
}

std::string asset(const std::string& path) {
    const std::string dir = assets_dir();
    return dir.empty() ? path : dir + "/" + path;
}

std::string normal_path(const std::string& path) {
    std::string p = path;
    std::replace(p.begin(), p.end(), '\\', '/');
    const bool absolute = !p.empty() && p[0] == '/';
    std::vector<std::string> parts;
    size_t at = 0;
    while (at <= p.size()) {
        size_t end = p.find('/', at);
        if (end == std::string::npos) end = p.size();
        const std::string part = p.substr(at, end - at);
        if (part == "..") {
            if (!parts.empty() && parts.back() != "..") parts.pop_back();
            else if (!absolute) parts.push_back(part);
        } else if (!part.empty() && part != ".") {
            parts.push_back(part);
        }
        at = end + 1;
    }
    std::string out = absolute ? "/" : "";
    for (size_t i = 0; i < parts.size(); ++i) out += (i ? "/" : "") + parts[i];
    return out;
}

// ---- SdlRenderer

SdlRenderer::SdlRenderer(SDL_Renderer* renderer) : r_(renderer) {
    const char* name = SDL_GetRendererName(renderer);
    straight_ = name && std::strcmp(name, SDL_SOFTWARE_RENDERER) == 0;
}

SdlRenderer::~SdlRenderer() = default;

void SdlRenderer::begin() {
    SDL_GetRenderScale(r_, &scale_x_, &scale_y_);
    SDL_SetRenderScale(r_, 1, 1);
    SDL_BlendMode blend = SDL_BLENDMODE_NONE;
    SDL_GetRenderDrawBlendMode(r_, &blend);
    blend_ = int(blend);
    SDL_SetRenderDrawBlendMode(r_, straight_ ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_BLEND_PREMULTIPLIED);
    SDL_Rect v{}, c{};
    had_viewport_ = SDL_RenderViewportSet(r_), had_clip_ = SDL_RenderClipEnabled(r_);
    if (had_viewport_) SDL_GetRenderViewport(r_, &v);
    if (had_clip_) SDL_GetRenderClipRect(r_, &c);
    viewport_[0] = v.x, viewport_[1] = v.y, viewport_[2] = v.w, viewport_[3] = v.h;
    clip_[0] = c.x, clip_[1] = c.y, clip_[2] = c.w, clip_[3] = c.h;
    SDL_SetRenderViewport(r_, nullptr);
    SDL_SetRenderClipRect(r_, nullptr);
    scissor_ = false, transformed_ = false;
}

void SdlRenderer::end() {
    const SDL_Rect v{viewport_[0], viewport_[1], viewport_[2], viewport_[3]}, c{clip_[0], clip_[1], clip_[2], clip_[3]};
    SDL_SetRenderViewport(r_, had_viewport_ ? &v : nullptr);
    SDL_SetRenderClipRect(r_, had_clip_ ? &c : nullptr);
    SDL_SetRenderDrawBlendMode(r_, SDL_BlendMode(blend_));
    SDL_SetRenderScale(r_, scale_x_, scale_y_);
}

Rml::CompiledGeometryHandle SdlRenderer::CompileGeometry(Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices) {
    auto* g = new Geometry{{vertices.begin(), vertices.end()}, {indices.begin(), indices.end()}};
    return reinterpret_cast<Rml::CompiledGeometryHandle>(g);
}

void SdlRenderer::RenderGeometry(Rml::CompiledGeometryHandle handle, Rml::Vector2f translation, Rml::TextureHandle texture) {
    const auto* g = reinterpret_cast<const Geometry*>(handle);
    const size_t n = g->vertices.size();
    xy_.resize(n * 2), uv_.resize(n * 2), rgba_.resize(n * 4);
    const float* m = transform_;
    for (size_t i = 0; i < n; ++i) {
        const Rml::Vertex& v = g->vertices[i];
        float x = v.position.x + translation.x, y = v.position.y + translation.y;
        if (transformed_) {
            // Column-major: x' = m0 x + m4 y + m12, y' = m1 x + m5 y + m13, w = m3 x + m7 y + m15.
            const float w = m[3] * x + m[7] * y + m[15], tx = m[0] * x + m[4] * y + m[12], ty = m[1] * x + m[5] * y + m[13];
            x = w != 0 ? tx / w : tx, y = w != 0 ? ty / w : ty;
        }
        xy_[i * 2] = x, xy_[i * 2 + 1] = y;
        uv_[i * 2] = v.tex_coord.x, uv_[i * 2 + 1] = v.tex_coord.y;
        const float a = v.colour.alpha / 255.0f, un = straight_ && a > 0 ? 1 / a : 1;
        rgba_[i * 4] = std::min(v.colour.red / 255.0f * un, 1.0f), rgba_[i * 4 + 1] = std::min(v.colour.green / 255.0f * un, 1.0f);
        rgba_[i * 4 + 2] = std::min(v.colour.blue / 255.0f * un, 1.0f), rgba_[i * 4 + 3] = a;
    }
    auto* tex = reinterpret_cast<SDL_Texture*>(texture);
    SDL_RenderGeometryRaw(r_, tex, xy_.data(), 2 * sizeof(float), reinterpret_cast<const SDL_FColor*>(rgba_.data()),
                          4 * sizeof(float), tex ? uv_.data() : nullptr, 2 * sizeof(float), int(n), g->indices.data(),
                          int(g->indices.size()), sizeof(int));
}

void SdlRenderer::ReleaseGeometry(Rml::CompiledGeometryHandle geometry) { delete reinterpret_cast<Geometry*>(geometry); }

Rml::TextureHandle SdlRenderer::LoadTexture(Rml::Vector2i& dimensions, const Rml::String& source) {
    Rml::String bytes;
    if (!files().LoadFile(source, bytes)) return 0;
    int w = 0, h = 0, n = 0;
    stbi_uc* px = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()), int(bytes.size()), &w, &h, &n, 4);
    if (!px) {
        Rml::Log::Message(Rml::Log::LT_WARNING, "cannot read the picture %s", source.c_str());
        return 0;
    }
    for (size_t i = 0; i < size_t(w) * size_t(h); ++i) { // straight alpha to premultiplied
        stbi_uc* p = px + i * 4;
        p[0] = stbi_uc((p[0] * p[3] + 127) / 255), p[1] = stbi_uc((p[1] * p[3] + 127) / 255), p[2] = stbi_uc((p[2] * p[3] + 127) / 255);
    }
    const Rml::TextureHandle t = GenerateTexture({reinterpret_cast<const Rml::byte*>(px), size_t(w) * size_t(h) * 4}, {w, h});
    stbi_image_free(px);
    if (t) dimensions = {w, h};
    return t;
}

Rml::TextureHandle SdlRenderer::GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i dimensions) {
    SDL_Texture* t = SDL_CreateTexture(r_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, dimensions.x, dimensions.y);
    if (!t) return 0;
    if (straight_) {
        std::vector<Rml::byte> px(source.begin(), source.end());
        for (size_t i = 0; i + 3 < px.size(); i += 4)
            if (const int a = px[i + 3]; a > 0 && a < 255)
                for (int c = 0; c < 3; ++c) px[i + size_t(c)] = Rml::byte(std::min(255, (px[i + size_t(c)] * 255 + a / 2) / a));
        SDL_UpdateTexture(t, nullptr, px.data(), dimensions.x * 4);
    } else {
        SDL_UpdateTexture(t, nullptr, source.data(), dimensions.x * 4);
    }
    SDL_SetTextureBlendMode(t, straight_ ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_BLEND_PREMULTIPLIED);
    SDL_SetTextureScaleMode(t, SDL_SCALEMODE_LINEAR);
    return reinterpret_cast<Rml::TextureHandle>(t);
}

void SdlRenderer::ReleaseTexture(Rml::TextureHandle texture) { SDL_DestroyTexture(reinterpret_cast<SDL_Texture*>(texture)); }

void SdlRenderer::EnableScissorRegion(bool enable) {
    scissor_ = enable;
    if (!enable) {
        SDL_SetRenderClipRect(r_, nullptr);
        return;
    }
    const SDL_Rect rect{region_.Left(), region_.Top(), region_.Width(), region_.Height()};
    SDL_SetRenderClipRect(r_, &rect);
}

void SdlRenderer::SetScissorRegion(Rml::Rectanglei region) {
    region_ = region;
    if (scissor_) EnableScissorRegion(true);
}

void SdlRenderer::SetTransform(const Rml::Matrix4f* transform) {
    transformed_ = transform != nullptr;
    if (transform) std::memcpy(transform_, transform->data(), sizeof transform_);
}

// ---- Files

void Files::add_root(const std::string& dir) {
    const std::string n = normal_path(dir);
    if (std::find(roots_.begin(), roots_.end(), n) == roots_.end()) roots_.push_back(n);
}

bool Files::allowed(const std::string& path) const {
    const std::string p = normal_path(path);
    for (const std::string& root : roots_) {
        if (root.empty()) {
            if (!p.empty() && p[0] != '/' && p.compare(0, 2, "..") != 0) return true;
        } else if (p.size() > root.size() && p.compare(0, root.size(), root) == 0 && p[root.size()] == '/') {
            return true;
        }
    }
    return false;
}

Rml::FileHandle Files::Open(const Rml::String& path) {
    if (!allowed(path)) {
        Rml::Log::Message(Rml::Log::LT_WARNING, "not read (outside the HUD's folders): %s", path.c_str());
        return 0;
    }
    auto data = read_file(normal_path(path));
    if (!data) return 0;
    return reinterpret_cast<Rml::FileHandle>(new OpenFile{std::move(*data), 0});
}

void Files::Close(Rml::FileHandle file) { delete reinterpret_cast<OpenFile*>(file); }

size_t Files::Read(void* buffer, size_t size, Rml::FileHandle file) {
    auto* f = reinterpret_cast<OpenFile*>(file);
    const size_t n = std::min(size, f->data.size() - f->at);
    std::memcpy(buffer, f->data.data() + f->at, n);
    f->at += n;
    return n;
}

bool Files::Seek(Rml::FileHandle file, long offset, int origin) {
    auto* f = reinterpret_cast<OpenFile*>(file);
    const long base = origin == SEEK_SET ? 0 : origin == SEEK_CUR ? long(f->at) : long(f->data.size());
    const long to = base + offset;
    if (to < 0 || size_t(to) > f->data.size()) return false;
    f->at = size_t(to);
    return true;
}

size_t Files::Tell(Rml::FileHandle file) { return reinterpret_cast<OpenFile*>(file)->at; }

size_t Files::Length(Rml::FileHandle file) { return reinterpret_cast<OpenFile*>(file)->data.size(); }

bool Files::LoadFile(const Rml::String& path, Rml::String& out) {
    if (!allowed(path)) {
        Rml::Log::Message(Rml::Log::LT_WARNING, "not read (outside the HUD's folders): %s", path.c_str());
        return false;
    }
    auto data = read_file(normal_path(path));
    if (!data) return false;
    out.assign(reinterpret_cast<const char*>(data->data()), data->size());
    return true;
}

// ---- System

double System::GetElapsedTime() { return double(SDL_GetTicksNS()) / 1e9; }

bool System::LogMessage(Rml::Log::Type type, const Rml::String& message) {
    if (type == Rml::Log::LT_ERROR || type == Rml::Log::LT_ASSERT || type == Rml::Log::LT_WARNING)
        std::fprintf(stderr, "rmlui: %s\n", message.c_str());
    return true;
}

void System::JoinPath(Rml::String& out, const Rml::String& document, const Rml::String& path) {
    if (!path.empty() && (path[0] == '/' || path.find(':') != Rml::String::npos)) {
        out = normal_path(path);
        return;
    }
    // From the document's folder: `document` a file, or a folder ending in '/' (as RmlUi gives an image's).
    if (!document.empty() && (document.back() == '/' || document.back() == '\\')) {
        out = normal_path(document + path);
        return;
    }
    const std::string doc = normal_path(document);
    const size_t cut = doc.find_last_of('/');
    out = normal_path(cut == std::string::npos ? path : doc.substr(0, cut) + "/" + path);
}

void System::SetMouseCursor(const Rml::String& name) {
    if (!window) return;
    SDL_Cursor* c = SDL_CreateSystemCursor(name == "pointer" ? SDL_SYSTEM_CURSOR_POINTER : name == "text" ? SDL_SYSTEM_CURSOR_TEXT : SDL_SYSTEM_CURSOR_DEFAULT);
    if (!c) return;
    SDL_SetCursor(c);
    if (cursor_) SDL_DestroyCursor(cursor_);
    cursor_ = c;
}

void System::SetClipboardText(const Rml::String& text) { SDL_SetClipboardText(text.c_str()); }

void System::GetClipboardText(Rml::String& text) {
    char* t = SDL_GetClipboardText();
    text = t ? t : "";
    SDL_free(t);
}

void System::ActivateKeyboard(Rml::Vector2f, float) {
    if (window && !SDL_TextInputActive(window)) SDL_StartTextInput(window);
}

void System::DeactivateKeyboard() {
    if (window) SDL_StopTextInput(window);
}

// ---- RmlUi for the process

namespace {

struct Started {
    Files files;
    System system;
    bool on = false;
};

Started& started() {
    static Started s;
    return s;
}

} // namespace

Files& files() { return started().files; }
void set_window(SDL_Window* window) { started().system.window = window; }

bool start() {
    Started& s = started();
    if (s.on) return true;
    s.files.add_root(assets_dir());
    Rml::SetFileInterface(&s.files);
    Rml::SetSystemInterface(&s.system);
    if (!Rml::Initialise()) {
        std::fprintf(stderr, "RmlUi did not start\n");
        return false;
    }
    s.on = true;
    HudMapElement::register_element();
    struct Face {
        const char *file, *family;
        int weight;
    };
    static const Face faces[] = {{"fonts/ArchivoHUD-Light.ttf", "Archivo HUD", 300}, {"fonts/ArchivoHUD-SemiBold.ttf", "Archivo HUD", 600},
                                 {"fonts/ArchivoHUD-ExtraBold.ttf", "Archivo HUD", 800}, {"fonts/ArchivoItem-SemiBold.ttf", "Archivo Item", 600},
                                 {"fonts/ArchivoWord-Light.ttf", "Archivo Word", 300}, {"fonts/ArchivoWord-ExtraBold.ttf", "Archivo Word", 800},
                                 {"fonts/InterHUD-Regular.ttf", "Inter HUD", 400}, {"fonts/InterHUD-Medium.ttf", "Inter HUD", 500},
                                 {"fonts/InterHUD-SemiBold.ttf", "Inter HUD", 600}, {"fonts/InterHUD-Bold.ttf", "Inter HUD", 700}};
    bool fonts = true;
    for (const Face& f : faces)
        fonts &= Rml::LoadFontFace(asset(f.file), f.family, Rml::Style::FontStyle::Normal, Rml::Style::FontWeight(f.weight),
                                   f.weight == 400);
    if (!fonts) std::fprintf(stderr, "the HUD's fonts are not all there (%s/fonts)\n", assets_dir().c_str());
    return true;
}

void stop() {
    Started& s = started();
    if (!s.on) return;
    Rml::Shutdown();
    s.on = false;
}

} // namespace openac::ui
