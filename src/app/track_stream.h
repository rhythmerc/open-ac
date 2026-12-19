#pragma once
// A streamed track (docs/STREAMING.md "The streamer"): the cells of its pack read on threads as the eyes and the cars
// come near them; a cell's ground goes in as soon as it is read, its meshes are drawn once every picture they use is
// on the GPU. Each picture is read and uploaded once, and held while any cell drawing it is. Cells no longer wanted
// are let go after a while. All but the reading on the thread that steps and draws the drive (between physics steps).

#include "openac/light/csp_track.h"
#include "openac/light/track_shade.h"
#include "openac/render/forward.h"
#include "openac/render/surface.h"
#include "openac/stream/cell_choice.h"
#include "openac/stream/streamed_ground.h"
#include "openac/stream/track_pack.h"

#include "scene/model.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_map>
#include <vector>

namespace gt3r::render {
class GpuContext;
class GpuModel;
} // namespace gt3r::render

namespace openac::app {

class TrackStream {
public:
    struct Options {
        stream::CellChoice choice;
        int threads = 2;
        double linger = 3;                    // s a cell stays after it is no longer wanted
        size_t upload_bytes = size_t(48) << 20; // the most of meshes and pictures uploaded a frame (one always)
        int max_picture = 4096;               // pictures larger are halved until they fit (a pack's prepared forms:
                                              // their levels this size and smaller)
        size_t decoded_bytes = size_t(256) << 20; // the most of pictures read and not yet uploaded (more wait to be read)
        float near = 300;                     // settle: the cells drawn first, metres from the eyes
        const light::CspTrack* csp = nullptr; // the track's CSP config: its adjusted meshes marked (kept while streamed)
    };
    TrackStream(std::unique_ptr<stream::TrackPack> pack, std::vector<stream::Placed> models, std::vector<sim::Surface> surfaces,
                const Options& opt);
    ~TrackStream();
    TrackStream(const TrackStream&) = delete;
    TrackStream& operator=(const TrackStream&) = delete;

    const stream::TrackPack& pack() const { return *pack_; }
    const stream::StreamedGround& ground() const { return ground_; }

    // The track's shade (light/track_shade.h; kept while streamed), worked into each cell as it is read: before any is.
    void set_shade(const light::TrackShade* shade) { shade_ = shade; }

    // The cells wanted for the eyes and cars where they are now: reads asked for, finished ones taken (their ground in at
    // once), cells unwanted for `linger` s let go.
    void want(const sim::V3& eyes, const std::vector<sim::V3>& cars);
    // The eyes' render::Views::lod_scale: how far their draw distances reach.
    void set_lod_scale(float scale) { opt_.choice.lod_scale = scale; }
    // The angle a pixel of the eyes' spans (stream::CellChoice::pixel): which of the cells' made levels are drawn.
    void set_pixel(float radians) { opt_.choice.pixel = radians; }
    // settle()'s reach (Options::near): how far from the eyes the cells it waits for lie.
    void set_near(float metres) { opt_.near = metres; }
    float near() const { return opt_.near; }
    // Then until the ground under the cars is in (a start, a car put back): the rest comes as it is read.
    void wait(const sim::V3& eyes, const std::vector<sim::V3>& cars);
    // With the GPU: reading and uploading (no budget) until the wanted cells within Options::near of the eyes are
    // drawn (a start's first picture). Returns upload's box as it does.
    bool settle(gt3r::render::GpuContext& gpu, std::vector<render::ForwardRenderer::Item>& items, const sim::V3& eyes,
                const std::vector<sim::V3>& cars, sim::V3* lo = nullptr, sim::V3* hi = nullptr);

    // Pictures and then cells onto the GPU within the frame's budget (a cell once all its pictures are there), their
    // items added at the end of `items`; the items of cells let go taken out (the last moved into their places). Nothing
    // else may add items after the first call. Returns whether `items` changed, and the box in the world that did.
    bool upload(gt3r::render::GpuContext& gpu, std::vector<render::ForwardRenderer::Item>& items, sim::V3* lo = nullptr,
                sim::V3* hi = nullptr, size_t budget = 0); // budget 0: Options::upload_bytes
    // Items added after the first upload() (a player's car come in a drive together): `add` appends them, and they are
    // put before the streamed items, which move along after them.
    void add_before(std::vector<render::ForwardRenderer::Item>& items, const std::function<void()>& add);
    // The GPU's things let go (the device going, or a new upload of every item): cells are read again when next drawn.
    void release_gpu();
    // The CSP config's lights of the cells drawn, each list with its cell's place.
    void lamps(std::vector<std::pair<const std::vector<light::CspTrack::Lamp>*, sim::V3>>& out) const;

    struct Stats {
        size_t cells = 0, drawn = 0, grounds = 0; // read (or being read), drawn, with ground in
        size_t levels = 0;                        // of those drawn, made levels
        size_t pictures = 0, pictures_held = 0;   // wanted by cells, on the GPU
        size_t reading = 0;                       // reads asked for and not yet taken
        size_t near_missing = 0;                  // wanted within Options::near of the eyes (or a car's ground), not drawn
        double gpu_mb = 0;                        // meshes' and pictures' bytes uploaded and held (pictures as RGBA without
                                                  // their mips, or the prepared forms' blocks with theirs)
    };
    Stats stats() const;

private:
    struct PictureKey {
        u32 picture;
        int alpha; // its alpha_test times 65536, -1: none
        bool operator<(const PictureKey& o) const { return picture != o.picture ? picture < o.picture : alpha < o.alpha; }
    };
    struct Picture {
        int refs = 0;
        bool asked = false, ready = false;
        gt3r::scene::Texture texture;                   // read, not yet uploaded (its texels or blocks), else its size and hash
        size_t bytes = 0;                               // its texels' or blocks'
        std::unique_ptr<gt3r::render::GpuModel> holder; // on the GPU: a model of no meshes holding it
    };
    // A cell at one of its levels (each read, held and drawn on its own): the key of cells_ and drawn_.
    static size_t key(size_t cell, int level) { return cell * 8 + size_t(level); }
    struct Cell {
        size_t index = 0; // in the pack
        int level = 0;    // 0: as it is; n: its levels[n - 1] (no ground of its own)
        sim::V3 offset;
        double wanted = 0; // when it last was
        bool asked = false, read = false;
        bool ground_asked = false; // its collision asked for (wanted as a car's ground once)
        // Read:
        gt3r::scene::Model model; // its meshes (gone once uploaded), its textures by size and hash
        std::vector<render::MeshSurface> surfaces;
        std::vector<PictureKey> pictures; // per texture of the model
        bool pictures_asked = false;
        std::shared_ptr<const sim::TrackCollision> collision;
        size_t mesh_bytes = 0;
        std::vector<light::CspTrack::Lamp> lamps; // the CSP config's lights of its meshes (Options::csp)
        // Drawn:
        std::unique_ptr<gt3r::render::GpuModel> gpu;
        size_t item = ~size_t(0);
        bool hidden = false; // drawn, but a block stands for it, or it for its block's members (show_blocks)
    };
    struct Job {
        bool picture = false;
        size_t cell = 0;    // in the pack
        PictureKey key{};   // a picture's
        float alpha = -1;
        int level = 0;      // a cell's
        bool ground = false;    // its collision kept (a car's ground), not only its meshes' wet looks made from it
        bool collision = false; // its collision alone, for a cell read already
    };
    struct Done {
        Job job;
        std::unique_ptr<Cell> cell;
        gt3r::scene::Texture texture;
        size_t bytes = 0;
        std::string error;
    };

    void work();
    void take_done();
    // The items of cells let go (gone_) taken out of `items`: the last streamed one moved into each one's place.
    void take_out(std::vector<render::ForwardRenderer::Item>& items, const std::function<void(const sim::V3&, const sim::V3&)>& grow);
    void drop(Cell& c);           // its picture holds let go, its GPU model gone (its item taken out by upload)
    void unref(const PictureKey& k);
    void decoded_gone(size_t bytes); // pictures read and not uploaded: these bytes less
    // A picture read: its prepared form's blocks (as they are, or read back where the GPU cannot sample them), else its
    // file's texels.
    gt3r::scene::Texture read_picture(const PictureKey& key) const;

    std::unique_ptr<stream::TrackPack> pack_;
    std::vector<stream::Placed> models_;
    std::vector<sim::Surface> surfaces_;
    const light::TrackShade* shade_ = nullptr;
    Options opt_;
    stream::StreamedGround ground_;
    std::unordered_map<size_t, std::unique_ptr<Cell>> cells_; // by key(): the pack's cell and its level
    std::vector<stream::Wanted> wanted_; // the last want's, nearest first: the order pictures are asked for and uploaded
    std::set<size_t> wanted_cells_;      // its cells
    // Whether any level of the pack's cell is on the GPU.
    bool on_gpu(size_t cell) const;
    // A block (stream::TrackPack::Cell::block_from) and its members never drawn together: a block on the GPU is drawn
    // while it is wanted, or while a member wanted is not on the GPU yet; its members on the GPU are hidden while it is
    // drawn.
    void show_blocks(std::vector<render::ForwardRenderer::Item>& items);
    // Whether something wanted under a block (at any depth) is not on the GPU yet.
    bool uncovered(size_t block) const;
    std::map<PictureKey, Picture> pictures_;
    std::vector<size_t> drawn_;     // per streamed item (in order after base_): its cell's key()
    size_t base_ = ~size_t(0);      // the first streamed item's place in the items
    std::vector<size_t> leaving_;   // cells let go whose items are still to be taken out
    std::vector<std::unique_ptr<Cell>> gone_; // those cells, kept until then
    bool changed_ = false;
    sim::V3 changed_lo_, changed_hi_;
    size_t held_bytes_ = 0;
    std::chrono::steady_clock::time_point began_ = std::chrono::steady_clock::now();

    // Pictures from beside the CSP config (Options::csp, CspTrack::picture), by name: their keys' numbers after the pack's.
    mutable std::mutex extra_mutex_;
    std::vector<std::string> extra_;

    std::mutex mutex_;
    std::condition_variable work_, done_cv_;
    std::deque<Job> jobs_;
    std::vector<Done> done_;
    size_t busy_ = 0;
    size_t decoded_ = 0; // bytes of pictures read and not yet uploaded (or dropped)
    // Whether the GPU samples ASTC 4x4 (known at the first upload; -1 not yet: blocks are read as they are, and read
    // back there if it cannot).
    std::atomic<int> astc_{-1};
    bool quit_ = false;
    std::vector<std::thread> threads_;
};

} // namespace openac::app
