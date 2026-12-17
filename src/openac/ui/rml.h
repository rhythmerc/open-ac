#pragma once
// RmlUi in open-ac (docs/HUD.md "Drawing"): its render interface on SDL's 2D renderer, its file interface (reads only
// under the folders it is given), its clock and log, and the HUD's fonts. One RmlUi for the process: start() before
// any context, stop() after the last.

#include <RmlUi/Core/FileInterface.h>
#include <RmlUi/Core/RenderInterface.h>
#include <RmlUi/Core/SystemInterface.h>

#include "base/file.h"

#include <optional>
#include <string>
#include <vector>

struct SDL_Renderer;
struct SDL_Window;
struct SDL_Cursor;

namespace openac::ui {

// The app's own files (fonts, the built-in HUD packages): $OPENAC_ASSETS, else `assets` beside the program, else the
// ones built into it (kBuiltInAssets; a release's, OPENAC_EMBED_ASSETS), else the source tree's (a build on a PC); on
// Android the APK's assets (paths relative to them: an empty folder).
std::string assets_dir();
// The folder the built-in assets are read from: a name for paths alone, found on no disk (read_file reads them).
inline constexpr const char* kBuiltInAssets = "openac-built-in";
// A file's bytes: under kBuiltInAssets the program's own (when it has them), any other the disk's. Every reader of the
// assets reads through it.
std::optional<gt3r::Bytes> read_file(const std::string& path);
// `dir` joined with `path` ("a/b" + "c" -> "a/b/c"; an empty dir: the path as it is).
std::string asset(const std::string& path);

// The path with "." and ".." resolved and '\' as '/'; a ".." past the start of a relative path is kept.
std::string normal_path(const std::string& path);

// RmlUi's drawing through an SDL_Renderer: textured triangles (SDL_RenderGeometryRaw), premultiplied alpha, a clip
// rectangle for the scissor, and transforms applied to the vertices. RmlUi's advanced features (clip masks, layers,
// filters, shaders) are not drawn. SDL's software renderer copies textured triangles without blending them under
// premultiplied alpha (its triangle blitter has no case for it): there, textures and colors go back to straight alpha
// and blend as such, the same picture within rounding.
class SdlRenderer final : public Rml::RenderInterface {
public:
    explicit SdlRenderer(SDL_Renderer* renderer);
    ~SdlRenderer() override;

    // Around a context's Render(): the renderer set up for it (no scale or viewport, premultiplied blending), then put
    // back as it was.
    void begin();
    void end();

    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices) override;
    void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation, Rml::TextureHandle texture) override;
    void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override;
    Rml::TextureHandle LoadTexture(Rml::Vector2i& dimensions, const Rml::String& source) override;
    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i dimensions) override;
    void ReleaseTexture(Rml::TextureHandle texture) override;
    void EnableScissorRegion(bool enable) override;
    void SetScissorRegion(Rml::Rectanglei region) override;
    void SetTransform(const Rml::Matrix4f* transform) override;

private:
    SDL_Renderer* r_;
    bool straight_ = false; // straight alpha (the software renderer)
    bool scissor_ = false, transformed_ = false;
    Rml::Rectanglei region_;
    float transform_[16] = {};
    // Saved by begin(), put back by end().
    float scale_x_ = 1, scale_y_ = 1;
    int blend_ = 0;
    bool had_viewport_ = false, had_clip_ = false;
    int viewport_[4] = {}, clip_[4] = {};
    // Scratch for each draw.
    std::vector<float> xy_, uv_, rgba_;
};

// Files RmlUi reads: only under the folders added (their paths normalized; a document's ".." cannot climb out).
class Files final : public Rml::FileInterface {
public:
    void add_root(const std::string& dir);
    bool allowed(const std::string& path) const;

    Rml::FileHandle Open(const Rml::String& path) override;
    void Close(Rml::FileHandle file) override;
    size_t Read(void* buffer, size_t size, Rml::FileHandle file) override;
    bool Seek(Rml::FileHandle file, long offset, int origin) override;
    size_t Tell(Rml::FileHandle file) override;
    size_t Length(Rml::FileHandle file) override;
    bool LoadFile(const Rml::String& path, Rml::String& out) override;

private:
    std::vector<std::string> roots_;
};

class System final : public Rml::SystemInterface {
public:
    double GetElapsedTime() override;
    bool LogMessage(Rml::Log::Type type, const Rml::String& message) override;
    void JoinPath(Rml::String& out, const Rml::String& document, const Rml::String& path) override;
    // In a window with the mouse and text fields (set_window): the pointer's shape, the clipboard, and text input (on
    // the Quest the headset's keyboard) while a field has the focus.
    void SetMouseCursor(const Rml::String& name) override;
    void SetClipboardText(const Rml::String& text) override;
    void GetClipboardText(Rml::String& text) override;
    void ActivateKeyboard(Rml::Vector2f caret, float line_height) override;
    void DeactivateKeyboard() override;
    SDL_Window* window = nullptr;

private:
    SDL_Cursor* cursor_ = nullptr;
};

// RmlUi started with the interfaces above (the assets folder readable) and the fonts loaded: "Archivo HUD" (300, 600,
// 800), "Archivo Item" (600), "Archivo Word" (300, 800) and "Inter HUD" (400, 500, 600, 700). False (logged) when it cannot be; true again if already started.
bool start();
void stop();
Files& files();
// The window documents are used in with the mouse and keys (the launcher's); null before it goes.
void set_window(SDL_Window* window);

} // namespace openac::ui
