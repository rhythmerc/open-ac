#pragma once
// A track's pack (docs/STREAMING.md "The pack"): all of its models' meshes cut into squares of the ground, read a square
// at a time. Built once from the track's models, kept in the app's cache.

#include "openac/formats/ac/kn5.h"
#include "openac/formats/ac/track.h"

#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace gt3r {
class File;
}

namespace openac::stream {

struct PackOptions {
    float cell = 256; // m: the side of the squares the meshes are cut into
    // Pictures also prepared for a GPU as ASTC 4x4 blocks (a headset's: TrackPack::Form), first halved until neither
    // side is over `max_picture`.
    bool astc = false;
    u32 max_picture = 2048;
    // The pictures' own files kept too (false with `astc`: a pack for a headset, whose GPU samples the blocks).
    bool originals = true;
    // CSP's configs project's folder (docs/CSP_CONFIGS.md), "" none: for the config of a track without its own. The
    // config's changes to materials change the alpha tests its pictures are drawn with; they are prepared for both.
    std::string csp_configs;
    // Threads preparing pictures (0: one for each of the machine's).
    unsigned threads = 0;
    // Each cell's drawn pieces also simplified for these distances (m, nearest first; TrackPack::Level), none moving by
    // more than `level_angle` (radians) as seen from there: a pixel of a headset's (about 20 a degree). A level kept
    // where it holds at most `level_keep` of the last one kept's triangles (else the next is made from the same).
    std::vector<float> level_distances = {400, 1000, 2500};
    float level_angle = 0.05f * 3.14159265f / 180;
    float level_keep = 0.75f;
    // Blocks (TrackPack::Cell::block_from), smallest first: squares of `size` metres of a model's cells, drawn from
    // `from` metres off as one, with levels of their own for `level_distances` (those past `from`). Each level's
    // members are the level below's in its square: its blocks, and its cells in none. Empty: no blocks. (Shibaura's
    // far draws, modelled: one level of 2048 m from 1024 m 10,600, these 7,500.)
    struct BlockLevel {
        float size = 0, from = 0;
        std::vector<float> level_distances;
    };
    // (The nearer's levels stop at 1 km: past 1.5 km the farther ones stand for them.)
    std::vector<BlockLevel> blocks = {{1024, 512, {1000}}, {4096, 1536, {2500, 6000, 15000}}};
    // Set from another thread to stop a build: it ends at the next model, cell or picture with PackStopped, its files
    // removed.
    const std::atomic<bool>* stop = nullptr;
};

// A build stopped by PackOptions::stop.
struct PackStopped : std::runtime_error {
    PackStopped() : std::runtime_error("stopped") {}
};

// How far a build is: its models cut (`done` and `of` their bytes), then (a headset's) its pictures prepared (`done` of
// `of` pictures).
enum class PackStage { Models, Pictures };

// The key of an alpha test (scene::Texture::alpha_test) among a picture's forms: in 1/65536ths, -1 none.
int alpha_key(float alpha_test);

// What a build did.
struct PackBuilt {
    size_t sources = 0;
    size_t pictures = 0, pictures_shared = 0; // stored, and those found again in another model (stored once)
    u64 picture_bytes = 0;                    // stored
    size_t materials = 0;
    size_t meshes = 0, whole = 0, left_out = 0; // meshes cut, kept whole, neither drawn nor physical
    size_t cells = 0, pieces = 0;
    size_t levels = 0; u64 level_triangles = 0; // made levels, and their triangles in all
    size_t blocks = 0; // TrackPack::Cell::block_from
    size_t forms = 0;     // pictures prepared as blocks (one for each alpha test a picture is drawn with)
    u64 form_bytes = 0;
    double form_seconds = 0;
    u64 triangles = 0, physical_triangles = 0;
    u64 bytes = 0; // the pack's size
    double seconds = 0;
    std::vector<std::string> notes;
};

// The model files of every layout of the track at `root` (as models*.ini name them), each once, in the order found
// (`absent_too`: ac::track_layout's).
std::vector<std::string> track_model_files(const std::string& root, bool absent_too = false);

// Builds the pack of the track at `root` (every layout's models) into `path` (written beside it and then put in its
// place). `progress` gets the bytes of models read so far and in all. Throws std::runtime_error (FormatError for a model
// that cannot be read).
PackBuilt build_track_pack(const std::string& root, const std::string& path, const PackOptions& opt = {},
                           const std::function<void(u64 done, u64 of)>& progress = {});
// The same, telling which stage it is in.
PackBuilt build_track_pack(const std::string& root, const std::string& path, const PackOptions& opt,
                           const std::function<void(PackStage, u64 done, u64 of)>& progress);

// A piece of foliage (cards of leaves, alpha-tested) for a made level drawn where a pixel spans `pixel` metres: fewer
// cards, each larger, covering as much (stochastic simplification: Cook, Halstead, Planck and Ryu, "Stochastic
// Simplification of Aggregate Detail", SIGGRAPH 2007). Its cards are its triangles joined by shared vertices; of those
// under kFoliageCardPixels across there, a share is kept that leaves each that wide once enlarged about its middle by the
// inverse root of the share (at least kFoliageLeast kept), chosen by where each one is (a coarser level's among a finer
// one's). The rest as they are.
constexpr float kFoliageCardPixels = 12, kFoliageLeast = 0.1f;
ac::Kn5::Node thin_foliage(const ac::Kn5::Node& piece, float pixel);

// Where the pack of the track at `root` is kept: <user data>/cache/tracks/<its folder's name>.pack; "" without a user
// data folder.
std::string track_pack_path(const std::string& root);
// A track's pack sent with it, in its own folder (a headset's: open-ac's tracks are the player's files there).
std::string track_folder_pack(const std::string& root);
// The track's pack there is: its folder's, else the app's cache's (track_pack_path); empty: none.
std::string find_track_pack(const std::string& root);

class TrackPack {
public:
    // (2, without forms, and 3, its meshes drawn at any distance each one piece, are read too)
    // (4, without levels, too)
    static constexpr u32 kVersion = 6;
    static constexpr u32 kDrawnCopy = 0x80000000u; // CellModel::meshes
    ~TrackPack();

    struct Source {
        std::string file; // in the track's folder
        u64 size = 0;
        u64 print = 0; // a hash of its first and last 64 KiB
    };
    // A picture prepared for a GPU: its mip chain's blocks, as drawn with one alpha test (alpha_key's; a picture drawn
    // with two has a form for each).
    struct Form {
        enum Kind : u32 { Astc4x4 = 1 };
        int alpha = -1;
        u32 kind = Astc4x4;
        u32 width = 0, height = 0, levels = 0; // the first level's size; levels down to 1 x 1
        u64 offset = 0, size = 0;
    };
    struct Picture {
        std::string name; // the pack's own (the model's, lower case; another model's picture of the same name: "name~n")
        u64 offset = 0, size = 0; // its file (size 0: not kept, its forms only)
        std::vector<Form> forms;
    };
    struct Place {
        u32 source = 0;
        ac::TrackPlace place; // in its model's frame
    };
    // A cell's drawn pieces simplified (docs/STREAMING.md "Made levels"): pieces of the same meshes, fewer triangles,
    // none moved by more than `error` metres; drawn where that is under a pixel. No physical pieces of their own.
    struct Level {
        float error = 0;
        u32 triangles = 0;
        u64 offset = 0, size = 0;
    };
    // The pieces of one model in one square of the ground (x*cell .. (x+1)*cell, likewise z, in the model's frame), or
    // its meshes kept whole (drawn at any distance, skinned): those are always loaded. Since version 5 the whole ones
    // drawn only (not physical, not skinned) are by square too (x, z the square under each piece's middle), each such
    // cell with levels of its own; the rest one cell (x, z 0).
    struct Cell {
        u32 source = 0;
        bool whole = false;
        int x = 0, z = 0;
        std::array<float, 3> lo{}, hi{}; // its pieces' box, in the model's frame
        // Where its drawn pieces can be seen from: the box of the spheres about each one's mesh's middle as wide as its
        // draw distance (lo above hi: none can).
        std::array<float, 3> seen_lo{}, seen_hi{};
        std::vector<u32> pictures;       // the pack's pictures its materials use
        float reach = 0;                 // the farthest of its drawn pieces' draw distances (lod_out)
        u32 pieces = 0, physical = 0;    // pieces, and of them physical
        u32 triangles = 0;
        u64 offset = 0, size = 0;
        std::vector<Level> levels; // coarser each (larger error); none: the cell as it is at any distance
        // Since version 6, a block (block_from > 0): its members' drawn pieces from that distance, those cut from one
        // mesh joined into one piece (its name, material, draw distance and middle kept), so a far square of many
        // cells is drawn in a draw a mesh and material, not one a cell. Wanted in their place where the eyes are
        // block_from or more from its square, its cells' squares together (stream::wanted_cells); never itself
        // physical. Its members: cells, or smaller blocks (and cells in none). `block`: a member's block.
        float block_from = 0;
        std::vector<u32> members;
        u32 block = ~0u;
        bool is_block() const { return block_from > 0; }
    };
    // A cell read: a model of its own whose root holds the pieces, each a mesh in the source model's frame (its node's
    // transforms applied), with only the materials they use; its pictures named, their data read when asked.
    struct CellModel {
        ac::Kn5 model;
        // Per node of `model` (the root's too): the middle of the box of the whole mesh the piece was cut from, in the
        // model's frame; what its draw distance is measured from.
        std::vector<std::array<float, 3>> middles;
        // Per node: the number of the mesh it was cut from, the same for each piece of it in the pack (~0: the root);
        // with kDrawnCopy, a physical mesh's drawn copy (its name still a physical one's, but not the ground: its
        // ground is a copy not drawn, kept whole).
        std::vector<u32> meshes;
        std::vector<u32> pictures; // the pack's pictures, in the order of model.textures
    };

    // Null (and `why`) when the file is not a pack of this version.
    static std::unique_ptr<TrackPack> open(const std::string& path, std::string* why = nullptr);

    // Built from the track's models as they are now (each the same size and print; the same files). A model absent from
    // the track's folder is taken as the pack's (a track sent with its pack alone, as to a headset).
    bool fresh(const std::string& root, std::string* why = nullptr) const; // why: the first model that is not

    float cell_size() const { return cell_; }
    const std::vector<Source>& sources() const { return sources_; }
    const std::vector<Picture>& pictures() const { return pictures_; }
    const std::vector<ac::Kn5::Material>& materials() const { return materials_; }
    const std::vector<Place>& places() const { return places_; }
    const std::vector<Cell>& cells() const { return cells_; }
    int source_of(const std::string& file) const; // -1: none

    // Safe from several threads at once. Throws on a read error. `level`: 0 the cell's pieces, n its levels[n - 1].
    CellModel read_cell(size_t cell, bool pictures, int level = 0) const;
    Bytes read_picture(size_t picture) const;
    // The picture's form for this alpha test (alpha_key), null when it has none.
    const Form* form(size_t picture, int alpha) const;
    // The one to draw where there is none for this alpha test and the picture's file is not kept (a config changed
    // since the pack was built): one of the same kind (alpha-tested or not) first, the nearest threshold's. Null: no forms.
    const Form* nearest_form(size_t picture, int alpha) const;
    Bytes read_form(const Form& f) const { return read(f.offset, f.size); }

    // The pack's bytes there. Throws on a read error.
    Bytes read(u64 offset, u64 size) const;

private:
    std::string path_;
    std::unique_ptr<gt3r::File> file_; // open while the pack is (a headset's content:// path too)
    float cell_ = 256;
    std::vector<Source> sources_;
    std::vector<Picture> pictures_;
    std::map<std::string, u32> picture_index_; // by name
    std::vector<ac::Kn5::Material> materials_;
    std::vector<Place> places_;
    std::vector<Cell> cells_;
};

// A file's print: a hash of its first and last 64 KiB (TrackPack::Source::print); 0 when it cannot be read.
u64 file_print(const std::string& path);

} // namespace openac::stream
