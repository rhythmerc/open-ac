#include "openac/stream/track_pack.h"

#include "openac/base/user_data.h"
#include "openac/formats/ac/kn5_model.h"
#include "openac/formats/ac/kn5_simplify.h"
#include "openac/formats/ac/kn5_write.h"
#include "openac/formats/ac/picture.h"
#include "openac/light/csp_track.h"
#include "openac/render/surface.h"
#include "openac/stream/picture_blocks.h"

#include "base/file.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <map>
#include <set>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <tuple>

namespace openac::stream {

namespace fs = std::filesystem;

namespace {

constexpr char kMagic[8] = {'O', 'A', 'C', 'T', 'R', 'A', 'C', 'K'};
constexpr size_t kHeader = 8 + 4 + 4 + 8; // magic, version, reserved, the directory's offset

using M16 = std::array<float, 16>;

u64 fnv(const u8* p, size_t n, u64 h = 0xcbf29ce484222325ull) {
    for (size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 0x100000001b3ull;
    return h;
}

// a x b (row vectors: a first).
M16 mul_rows(const M16& a, const M16& b) {
    M16 r{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            for (int k = 0; k < 4; ++k) r[size_t(i * 4 + j)] += a[size_t(i * 4 + k)] * b[size_t(k * 4 + j)];
    return r;
}

// p x m (row vectors), w = 1 for a point, 0 for a direction.
std::array<float, 3> apply(const M16& m, const float p[3], float w) {
    std::array<float, 3> r{};
    for (int c = 0; c < 3; ++c) r[size_t(c)] = p[0] * m[size_t(c)] + p[1] * m[size_t(4 + c)] + p[2] * m[size_t(8 + c)] + w * m[size_t(12 + c)];
    return r;
}

// Throws PackStopped once `opt.stop` is set.
void check_stop(const PackOptions& opt) {
    if (opt.stop && opt.stop->load(std::memory_order_relaxed)) throw PackStopped();
}

// A file's size through the engine's files (a headset's content:// paths too); 0 when it cannot be read.
u64 host_file_size(const std::string& path);

// A mesh drawn at any distance, cut for culling: its triangles (their first indices, `first` to `last`) split in two at
// the middle one along the longer side of their middles' box across the ground, again and again until a part holds at
// most kWholePart of them or is no wider than `least`. Each part's triangles are appended to `parts`.
constexpr size_t kWholePart = 1024;
void split_whole(std::vector<u32>::iterator first, std::vector<u32>::iterator last, const std::vector<std::array<float, 2>>& middles,
                 float least, std::vector<std::vector<u32>>& parts) {
    float lo[2] = {1e30f, 1e30f}, hi[2] = {-1e30f, -1e30f};
    for (auto t = first; t != last; ++t)
        for (int a = 0; a < 2; ++a) lo[a] = std::min(lo[a], middles[*t / 3][size_t(a)]), hi[a] = std::max(hi[a], middles[*t / 3][size_t(a)]);
    const size_t n = size_t(last - first);
    const int axis = hi[0] - lo[0] >= hi[1] - lo[1] ? 0 : 1;
    if (n <= kWholePart || hi[axis] - lo[axis] <= least) {
        parts.emplace_back(first, last);
        return;
    }
    const auto mid = first + std::ptrdiff_t(n / 2);
    std::nth_element(first, mid, last, [&](u32 a, u32 b) { return middles[a / 3][size_t(axis)] < middles[b / 3][size_t(axis)]; });
    split_whole(first, mid, middles, least, parts);
    split_whole(mid, last, middles, least, parts);
}

void normalize(float v[3]) {
    const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l > 0)
        for (int k = 0; k < 3; ++k) v[k] /= l;
}

struct Out {
    Bytes b;
    void u8_(u32 v) { b.push_back(u8(v)); }
    void u32_(u32 v) {
        for (int k = 0; k < 4; ++k) b.push_back(u8(v >> (8 * k)));
    }
    void u64_(u64 v) { u32_(u32(v)), u32_(u32(v >> 32)); }
    void f32(float f) {
        u32 v;
        std::memcpy(&v, &f, 4);
        u32_(v);
    }
    void str(const std::string& s) {
        u32_(u32(s.size()));
        b.insert(b.end(), s.begin(), s.end());
    }
};

class In {
public:
    explicit In(ByteSpan d) : d_(d) {}
    void need(size_t n) const {
        if (n > d_.size() - o_) throw FormatError("track pack: cut short");
    }
    u8 u8_() {
        need(1);
        return d_[o_++];
    }
    u32 u32_() {
        need(4);
        u32 v = 0;
        for (int k = 0; k < 4; ++k) v |= u32(d_[o_ + size_t(k)]) << (8 * k);
        o_ += 4;
        return v;
    }
    u64 u64_() {
        const u64 lo = u32_();
        return lo | u64(u32_()) << 32;
    }
    float f32() {
        const u32 v = u32_();
        float f;
        std::memcpy(&f, &v, 4);
        return f;
    }
    std::string str() {
        const u32 n = u32_();
        need(n);
        std::string s(reinterpret_cast<const char*>(d_.data() + o_), n);
        o_ += n;
        return s;
    }
    size_t at() const { return o_; }
    ByteSpan rest() const { return d_.subspan(o_); }

private:
    ByteSpan d_;
    size_t o_ = 0;
};

// To a place past 2 GB too (a long is 32 bits on Windows).
bool seek(std::FILE* f, u64 offset) {
#ifdef _WIN32
    return _fseeki64(f, static_cast<long long>(offset), SEEK_SET) == 0;
#else
    return fseeko(f, static_cast<off_t>(offset), SEEK_SET) == 0;
#endif
}

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// The pieces of one cell while a model is cut.
struct Gathered {
    std::vector<ac::Kn5::Node> pieces;
    std::vector<std::array<float, 3>> middles;
    std::vector<u32> meshes;
};

// The tree of a cell: a root holding the pieces.
Bytes cell_bytes(Gathered& g) {
    ac::Kn5 m;
    ac::Kn5::Node root;
    root.name = "cell";
    m.nodes.push_back(root);
    for (ac::Kn5::Node& p : g.pieces) {
        p.parent = 0;
        m.nodes.push_back(std::move(p));
    }
    Out o;
    o.u32_(u32(g.middles.size()));
    for (size_t i = 0; i < g.middles.size(); ++i) {
        for (float f : g.middles[i]) o.f32(f);
        o.u32_(g.meshes[i]);
    }
    ac::write_kn5_nodes(m, 0, o.b);
    return std::move(o.b);
}

// Whether a material's pieces are cards of foliage (alpha-tested, or a tree's): their cards, flat and often back to back,
// read to the simplifier as closed shapes of no volume, which go at no cost; a level thins them instead (thin_foliage).
bool foliage(const ac::Kn5::Material& mt) { return mt.alpha_tested || mt.blend == 2 || mt.shader == "ksTree" || mt.shader == "ksGrass"; }

} // namespace

ac::Kn5::Node thin_foliage(const ac::Kn5::Node& p, float pixel) {
    // Its cards: the triangles joined by shared vertices (a card, a crossed pair, a clump), each one element.
    const size_t n = p.vertices.size();
    std::vector<u32> up(n);
    for (size_t i = 0; i < n; ++i) up[i] = u32(i);
    auto root = [&](u32 v) {
        while (up[v] != v) v = up[v] = up[up[v]];
        return v;
    };
    for (size_t t = 0; t + 2 < p.indices.size(); t += 3)
        for (int k = 1; k < 3; ++k)
            if (p.indices[t] < n && p.indices[t + k] < n) up[root(p.indices[t + k])] = root(p.indices[t]);
    struct Card {
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
        bool kept = false;
        float scale = 1;
    };
    std::vector<Card> cards(n);
    std::vector<char> used(n, 0);
    for (const u16 i : p.indices)
        if (i < n) used[i] = 1;
    for (size_t v = 0; v < n; ++v)
        if (used[v]) {
            Card& c = cards[root(u32(v))];
            for (int a = 0; a < 3; ++a) c.lo[a] = std::min(c.lo[a], p.vertices[v].pos[a]), c.hi[a] = std::max(c.hi[a], p.vertices[v].pos[a]);
        }
    for (size_t v = 0; v < n; ++v) {
        if (!used[v] || root(u32(v)) != v) continue;
        Card& c = cards[v];
        const float size = std::max({c.hi[0] - c.lo[0], c.hi[1] - c.lo[1], c.hi[2] - c.lo[2]});
        // The share kept: as many as leave each card kFoliageCardPixels across, enlarged by the inverse root of it so
        // that they cover as much as all did; at least kFoliageLeast (enlarged at most 1/sqrt of it).
        const float across = pixel > 0 ? size / pixel : 1e30f;
        const float keep = std::clamp(across * across / (kFoliageCardPixels * kFoliageCardPixels), kFoliageLeast, 1.0f);
        // Which: by a hash of where its middle is (to the centimetre), the same in each level, so that a coarser
        // level's cards are among the finer one's.
        const int q[3] = {int(std::lround((c.lo[0] + c.hi[0]) * 50)), int(std::lround((c.lo[1] + c.hi[1]) * 50)),
                          int(std::lround((c.lo[2] + c.hi[2]) * 50))};
        u32 h = 2166136261u;
        for (const int x : q) h = (h ^ u32(x)) * 16777619u, h ^= h >> 15;
        h *= 0x2c1b3c6du, h ^= h >> 12;
        c.kept = keep >= 1 || float(h & 0xffffff) / float(0x1000000) < keep;
        c.scale = 1 / std::sqrt(keep);
    }
    ac::Kn5::Node out = p;
    out.vertices.clear(), out.indices.clear();
    std::vector<int> to(n, -1);
    for (size_t t = 0; t + 2 < p.indices.size(); t += 3) {
        if (p.indices[t] >= n || p.indices[t + 1] >= n || p.indices[t + 2] >= n) continue;
        const Card& c = cards[root(p.indices[t])];
        if (!c.kept) continue;
        for (int k = 0; k < 3; ++k) {
            const u16 v = p.indices[t + size_t(k)];
            if (to[v] < 0) {
                to[v] = int(out.vertices.size());
                ac::Kn5::Vertex x = p.vertices[v];
                for (int a = 0; a < 3; ++a) {
                    const float mid = (c.lo[a] + c.hi[a]) / 2;
                    x.pos[a] = mid + (x.pos[a] - mid) * c.scale;
                }
                out.vertices.push_back(x);
            }
            out.indices.push_back(u16(to[v]));
        }
    }
    return out;
}

namespace {

// A level of the cell (TrackPack::Level): its drawn pieces simplified for `distance`, those left with no triangles
// gone; its foliage thinned (thin_foliage) for a pixel there. `free`: their open edges moved as the rest and parts
// smaller than the change allowed gone (a far block's levels: SRP's façades, open meshes, kept nearly all their
// triangles held; freed, 2.5 km 38 to 72% fewer, 6 km 72 to 89%, 15 km 95%).
Gathered level_of(const Gathered& g, const std::vector<ac::Kn5::Material>& materials, float distance, float angle, bool free = false) {
    ac::Kn5 m;
    m.nodes.emplace_back(); // (the root: as placed)
    std::vector<size_t> from;
    std::vector<std::pair<size_t, ac::Kn5::Node>> thinned;
    for (size_t k = 0; k < g.pieces.size(); ++k) {
        const ac::Kn5::Node& p = g.pieces[k];
        if (!p.visible || !p.renderable || !p.active || p.indices.size() < 3) continue;
        if (p.material < materials.size() && foliage(materials[p.material])) {
            thinned.push_back({k, thin_foliage(p, distance * angle)});
            continue;
        }
        m.nodes.push_back(p);
        m.nodes.back().parent = 0;
        from.push_back(k);
    }
    ac::simplify_for_distance(m, distance, angle, !free);
    for (auto& [k, node] : thinned) {
        node.parent = 0;
        m.nodes.push_back(std::move(node));
        from.push_back(k);
    }
    // In the cell's order of pieces again.
    std::vector<size_t> order(from.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return from[a] < from[b]; });
    Gathered out;
    for (const size_t i : order) {
        ac::Kn5::Node& n = m.nodes[i + 1];
        if (n.indices.size() < 3) continue;
        out.pieces.push_back(std::move(n));
        out.middles.push_back(g.middles[from[i]]);
        out.meshes.push_back(g.meshes[from[i]]);
    }
    return out;
}

struct Directory {
    float cell = 256;
    std::vector<TrackPack::Source> sources;
    std::vector<TrackPack::Picture> pictures;
    std::vector<ac::Kn5::Material> materials;
    std::vector<TrackPack::Place> places;
    std::vector<TrackPack::Cell> cells;
};

Bytes directory_bytes(const Directory& dir) {
    Out d;
    d.f32(dir.cell);
    d.u32_(u32(dir.sources.size()));
    for (const auto& s : dir.sources) d.str(s.file), d.u64_(s.size), d.u64_(s.print);
    d.u32_(u32(dir.pictures.size()));
    for (const auto& p : dir.pictures) {
        d.str(p.name), d.u64_(p.offset), d.u64_(p.size);
        d.u32_(u32(p.forms.size()));
        for (const TrackPack::Form& f : p.forms)
            d.u32_(u32(f.alpha)), d.u32_(f.kind), d.u32_(f.width), d.u32_(f.height), d.u32_(f.levels), d.u64_(f.offset), d.u64_(f.size);
    }
    ac::write_kn5_materials(dir.materials, d.b);
    d.u32_(u32(dir.places.size()));
    for (const auto& p : dir.places) {
        d.u32_(p.source), d.str(p.place.name);
        for (float f : p.place.matrix) d.f32(f);
    }
    d.u32_(u32(dir.cells.size()));
    for (const auto& c : dir.cells) {
        d.u32_(c.source), d.u8_(c.whole), d.u32_(u32(c.x)), d.u32_(u32(c.z));
        for (float f : c.lo) d.f32(f);
        for (float f : c.hi) d.f32(f);
        for (float f : c.seen_lo) d.f32(f);
        for (float f : c.seen_hi) d.f32(f);
        d.u32_(u32(c.pictures.size()));
        for (u32 q : c.pictures) d.u32_(q);
        d.f32(c.reach), d.u32_(c.pieces), d.u32_(c.physical), d.u32_(c.triangles), d.u64_(c.offset), d.u64_(c.size);
        d.u32_(u32(c.levels.size()));
        for (const TrackPack::Level& l : c.levels) d.f32(l.error), d.u32_(l.triangles), d.u64_(l.offset), d.u64_(l.size);
        d.f32(c.block_from), d.u32_(c.block), d.u32_(u32(c.members.size()));
        for (u32 m : c.members) d.u32_(m);
    }
    return std::move(d.b);
}

// A pack's file while it is written (beside it, `.part`): `put` appends; `finish` writes the directory and puts the
// file in its place. Left unfinished, the part is removed.
class Writer {
public:
    explicit Writer(const std::string& path) : path_(path), part_(path + ".part") {
        if (const fs::path dir = fs::path(path).parent_path(); !dir.empty()) fs::create_directories(dir);
        f_ = std::fopen(part_.c_str(), "wb");
        if (!f_) throw std::runtime_error("cannot write " + part_);
        Bytes head(kHeader, 0);
        std::memcpy(head.data(), kMagic, 8);
        head[8] = u8(TrackPack::kVersion);
        put(head.data(), head.size());
    }
    Writer(const Writer&) = delete;
    Writer& operator=(const Writer&) = delete;
    ~Writer() {
        if (!f_) return;
        std::fclose(f_);
        std::error_code ec;
        fs::remove(part_, ec);
    }
    u64 at() const { return at_; }
    void put(const u8* p, size_t n) {
        if (n && std::fwrite(p, 1, n, f_) != n) throw std::runtime_error("cannot write " + part_);
        at_ += n;
    }
    // The pack's size.
    u64 finish(const Directory& dir) {
        const u64 directory = at_;
        const Bytes d = directory_bytes(dir);
        put(d.data(), d.size());
        Out where;
        where.u64_(directory);
        if (!seek(f_, 16) || std::fwrite(where.b.data(), 1, 8, f_) != 8) throw std::runtime_error("cannot write " + part_);
        std::FILE* f = f_;
        f_ = nullptr;
        if (std::fclose(f) != 0) throw std::runtime_error("cannot write " + part_);
        std::error_code ec;
        fs::rename(part_, path_, ec);
        if (ec) throw std::runtime_error("cannot put " + part_ + " in place: " + ec.message());
        return at_;
    }

private:
    std::string path_, part_;
    std::FILE* f_ = nullptr;
    u64 at_ = 0;
};

// The pack at `from` written again to `to`, its pictures prepared as blocks: a form for each alpha test a cell draws
// a picture with (as the streamer reads the cell, with the config of the track at `root` and without), made from the
// picture's own file.
void prepare_pictures(const std::string& root, const std::string& from, const std::string& to, const PackOptions& opt, PackBuilt& built,
                      const std::function<void(PackStage, u64, u64)>& progress) {
    const auto t0 = std::chrono::steady_clock::now();
    std::string why;
    const std::unique_ptr<TrackPack> pack = TrackPack::open(from, &why);
    if (!pack) throw std::runtime_error(why);
    // The alpha tests each picture is drawn with, as the streamer reads the cells (app/track_stream.cpp).
    std::vector<std::set<int>> wanted(pack->pictures().size());
    const auto want = [&](const TrackPack::CellModel& cm, const std::vector<bool>* take) {
        ac::Kn5ModelOptions o;
        o.texels = false, o.unread = true, o.take = take;
        std::vector<std::string> notes;
        std::vector<render::MeshSurface> surfaces;
        const gt3r::scene::Model model = ac::kn5_model(cm.model, o, notes, &surfaces);
        std::map<std::string, u32> picture_of;
        for (size_t k = 0; k < cm.model.textures.size() && k < cm.pictures.size(); ++k) picture_of[lower(cm.model.textures[k].name)] = cm.pictures[k];
        for (const gt3r::scene::Texture& t : model.textures)
            if (const auto it = picture_of.find(t.name); it != picture_of.end()) wanted[it->second].insert(alpha_key(t.alpha_test));
    };
    std::vector<std::string> config_notes; // (a drive's to say)
    const std::unique_ptr<light::CspTrack> csp = light::CspTrack::read(root, opt.csp_configs, config_notes);
    if (csp) csp->use_models(true);
    const bool changes = csp && (csp->scene_changes() > 0 || !csp->replacements().empty());
    for (size_t i = 0; i < pack->cells().size(); ++i) {
        check_stop(opt);
        TrackPack::CellModel cm = pack->read_cell(i, false);
        want(cm, nullptr);
        if (!changes) continue;
        std::vector<bool> take;
        if (const std::vector<bool> hid = csp->prepare(cm.model, pack->sources()[pack->cells()[i].source].file); !hid.empty()) {
            take = ac::active_nodes(cm.model);
            for (size_t k = 0; k < hid.size() && k < take.size(); ++k) take[k] = take[k] && !hid[k];
        }
        want(cm, take.empty() ? nullptr : &take);
    }

    Writer out(to);
    Directory dir{pack->cell_size(), pack->sources(), pack->pictures(), pack->materials(), pack->places(), pack->cells()};
    for (TrackPack::Picture& p : dir.pictures) {
        if (opt.originals && p.size > 0) {
            const Bytes b = pack->read(p.offset, p.size);
            p.offset = out.at();
            out.put(b.data(), b.size());
        } else {
            p.offset = p.size = 0;
        }
    }
    // Each picture's forms, made on several threads and written as each is done.
    const u64 pictures_wanted = u64(std::count_if(wanted.begin(), wanted.end(), [](const std::set<int>& w) { return !w.empty(); }));
    std::mutex mutex;
    std::atomic<size_t> next{0};
    size_t done = 0;
    std::vector<std::string> failed;
    std::exception_ptr error;
    const auto work = [&] {
        for (size_t i; (i = next++) < dir.pictures.size();) {
            if (wanted[i].empty()) continue;
            try {
                check_stop(opt);
                const ac::Picture picture = ac::shrink_to(ac::decode_picture(pack->read_picture(i)), opt.max_picture);
                std::vector<std::pair<int, PictureBlocks>> made;
                for (const int alpha : wanted[i]) made.emplace_back(alpha, astc_blocks(picture, alpha < 0 ? -1.0f : float(alpha) / 65536.0f));
                std::lock_guard lock(mutex);
                for (auto& [alpha, b] : made) {
                    TrackPack::Form f;
                    f.alpha = alpha, f.kind = TrackPack::Form::Astc4x4, f.width = b.width, f.height = b.height, f.levels = b.levels;
                    f.offset = out.at(), f.size = b.data.size();
                    out.put(b.data.data(), b.data.size());
                    dir.pictures[i].forms.push_back(f);
                    ++built.forms, built.form_bytes += f.size;
                }
                if (progress) progress(PackStage::Pictures, ++done, pictures_wanted);
            } catch (const FormatError& e) {
                std::lock_guard lock(mutex);
                failed.push_back(dir.pictures[i].name + ": " + e.what());
            } catch (...) {
                std::lock_guard lock(mutex);
                if (!error) error = std::current_exception();
                next = dir.pictures.size();
            }
        }
    };
    const unsigned threads = opt.threads ? opt.threads : std::max(1u, std::thread::hardware_concurrency());
    std::vector<std::thread> pool;
    for (unsigned k = 1; k < threads; ++k) pool.emplace_back(work);
    work();
    for (std::thread& t : pool) t.join();
    if (error) std::rethrow_exception(error);
    for (const std::string& f : failed) built.notes.push_back("picture " + f + ": not prepared");
    for (TrackPack::Cell& c : dir.cells) {
        check_stop(opt);
        const Bytes b = pack->read(c.offset, c.size);
        c.offset = out.at();
        out.put(b.data(), b.size());
        for (TrackPack::Level& l : c.levels) {
            const Bytes lb = pack->read(l.offset, l.size);
            l.offset = out.at();
            out.put(lb.data(), lb.size());
        }
    }
    built.bytes = out.finish(dir);
    built.form_seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

} // namespace

int alpha_key(float alpha_test) { return alpha_test < 0 ? -1 : int(std::lround(std::min(alpha_test, 1.0f) * 65536.0f)); }


u64 file_print(const std::string& path) {
    // (By the engine's files: a headset's picked folder too, its content:// paths.)
    std::unique_ptr<gt3r::File> f;
    try {
        f = gt3r::File::open(path);
    } catch (const std::exception&) {
    }
    if (!f) return 0;
    std::vector<u8> buf(65536);
    u64 h = 0xcbf29ce484222325ull;
    const size_t first = size_t(std::min<u64>(f->size(), buf.size()));
    f->read_at(0, buf.data(), first);
    h = fnv(buf.data(), first, h);
    if (f->size() >= buf.size()) {
        f->read_at(f->size() - buf.size(), buf.data(), buf.size());
        h = fnv(buf.data(), buf.size(), h);
    }
    return h;
}

namespace {
u64 host_file_size(const std::string& path) {
    try {
        if (const auto f = gt3r::File::open(path)) return f->size();
    } catch (const std::exception&) {
    }
    return ~u64(0);
}
} // namespace

std::vector<std::string> track_model_files(const std::string& root, bool absent_too) {
    std::vector<std::string> layouts = ac::track_layouts(root);
    layouts.insert(layouts.begin(), "");
    std::vector<std::string> out;
    for (const std::string& l : layouts)
        if (const auto t = ac::track_layout(root, l, absent_too))
            for (const ac::TrackLayout::Model& m : t->models)
                if (std::find(out.begin(), out.end(), m.file) == out.end()) out.push_back(m.file);
    return out;
}

std::string track_pack_path(const std::string& root) {
    const std::string data = user_data_folder();
    if (data.empty()) return {};
    std::string name = fs::path(root).filename().string();
    if (name.empty()) name = fs::path(root).parent_path().filename().string();
    return data + "/cache/tracks/" + name + ".pack";
}

std::string track_folder_pack(const std::string& root) { return root + "/open-ac.pack"; }

std::string find_track_pack(const std::string& root) {
    if (root.empty()) return {};
    if (const std::string here = track_folder_pack(root); gt3r::host_path_exists(here)) return here;
    if (const std::string cache = track_pack_path(root); !cache.empty() && gt3r::host_path_exists(cache)) return cache;
    return {};
}

PackBuilt build_track_pack(const std::string& root, const std::string& path, const PackOptions& opt,
                           const std::function<void(u64, u64)>& progress) {
    if (!progress) return build_track_pack(root, path, opt, std::function<void(PackStage, u64, u64)>());
    return build_track_pack(root, path, opt, [&](PackStage, u64 done, u64 of) { progress(done, of); });
}

PackBuilt build_track_pack(const std::string& root, const std::string& path, const PackOptions& opt,
                           const std::function<void(PackStage, u64, u64)>& progress) {
    const auto t0 = std::chrono::steady_clock::now();
    PackBuilt built;
    const std::vector<std::string> files = track_model_files(root);
    if (files.empty()) throw std::runtime_error("no models in " + root);
    u64 all = 0, done = 0;
    for (const std::string& f : files) all += host_file_size(root + "/" + f); // (a headset's content:// folder too)
    // Prepared pictures: the pack built first beside it, then written again with them.
    const std::string first = opt.astc ? path + ".first" : path;
    Writer out(first);
    const auto put = [&](const u8* p, size_t n) { out.put(p, n); };

    std::vector<TrackPack::Source> sources;
    std::vector<TrackPack::Picture> pictures;
    std::vector<ac::Kn5::Material> materials;
    std::vector<TrackPack::Place> places;
    std::vector<TrackPack::Cell> cells;
    std::map<std::pair<u64, u64>, u32> stored;   // a picture's (size, hash) -> its number
    std::map<std::string, int> names_used;        // the pack's picture names, lower case -> how many with that name
    std::map<std::string, u32> picture_number;    // a picture's number by its name in the pack
    const float cell = opt.cell > 0 ? opt.cell : 256;
    size_t next_mesh = 0; // each mesh's number in the pack, its pieces' too

    for (size_t s = 0; s < files.size(); ++s) {
        check_stop(opt);
        const std::string file = root + "/" + files[s];
        const auto bytes = gt3r::read_host_file(file);
        if (!bytes) {
            built.notes.push_back(files[s] + " cannot be read: left out");
            continue;
        }
        const ac::Kn5 m = ac::Kn5::parse(*bytes, false);
        const u32 source = u32(sources.size());
        sources.push_back({files[s], u64(bytes->size()), file_print(file)});

        // Pictures: each stored once, under a name of the pack's own.
        std::map<std::string, std::string> renamed; // the model's name, lower case -> the pack's
        for (const ac::Kn5::Texture& t : m.textures) {
            const ByteSpan data = ByteSpan(*bytes).subspan(t.offset, t.size);
            const std::pair<u64, u64> key{t.size, fnv(data.data(), data.size())};
            const std::string low = lower(t.name);
            auto found = stored.find(key);
            if (found == stored.end()) {
                std::string name = low;
                if (const int n = names_used[low]++; n > 0) name += "~" + std::to_string(n);
                found = stored.emplace(key, u32(pictures.size())).first;
                picture_number[name] = u32(pictures.size());
                pictures.push_back({name, out.at(), t.size, {}});
                put(data.data(), data.size());
                built.picture_bytes += t.size;
            } else {
                ++built.pictures_shared;
            }
            renamed[low] = pictures[found->second].name;
        }
        // Materials, their pictures by the pack's names.
        const u32 first_material = u32(materials.size());
        for (ac::Kn5::Material mt : m.materials) {
            for (auto& [slot, picture] : mt.textures)
                if (const auto r = renamed.find(lower(picture)); r != renamed.end()) picture = r->second;
            materials.push_back(std::move(mt));
        }
        for (const ac::TrackPlace& p : ac::track_places(m)) places.push_back({source, p});

        // The meshes, cut.
        const std::vector<bool> taken = ac::active_nodes(m);
        std::vector<bool> marker(m.nodes.size(), false);
        // By square; the whole ones at (min, min); the drawn-only ones drawn at any distance by square too, at (min +
        // 1 + x, z) in `always` (their cells kept whole, but each with levels of its own: a backdrop kilometres away).
        std::map<std::pair<int, int>, Gathered> gathered, always;
        const std::pair<int, int> whole_key{std::numeric_limits<int>::min(), std::numeric_limits<int>::min()};
        for (size_t i = 0; i < m.nodes.size(); ++i) {
            const ac::Kn5::Node& n = m.nodes[i];
            marker[i] = n.name.rfind("AC_", 0) == 0 || (n.parent >= 0 && marker[size_t(n.parent)]);
            if (n.kind == ac::Kn5::Node::Transform) continue;
            const bool physical = !n.name.empty() && std::isdigit(static_cast<unsigned char>(n.name[0])) && n.kind == ac::Kn5::Node::Mesh;
            const bool drawn = taken[i] && n.visible && n.renderable && !n.indices.empty() && !marker[i];
            if ((!drawn && !physical) || n.indices.empty() || n.material >= m.materials.size()) {
                ++built.left_out;
                continue;
            }
            // Its vertices in the model's frame (a skinned mesh posed as its bones stand, as kn5_model draws it).
            M16 world = m.world(n.parent);
            std::vector<M16> bones;
            if (n.kind == ac::Kn5::Node::SkinnedMesh && n.skin.size() == n.vertices.size() && n.bones.size() == n.bone_matrices.size()) {
                for (size_t b = 0; b < n.bones.size(); ++b) {
                    const int bone = m.find(n.bones[b]);
                    bones.push_back(bone < 0 ? M16{} : mul_rows(n.bone_matrices[b], m.world(bone)));
                }
                if (!bones.empty()) world = bones[0];
            }
            auto place = [&](const float* p, size_t k, float w) {
                if (bones.empty()) return apply(world, p, w);
                std::array<float, 3> r{};
                for (int j = 0; j < 4; ++j) {
                    const float weight = n.skin[k][size_t(j)], bone = n.skin[k][size_t(4 + j)];
                    if (weight == 0 || bone < 0 || size_t(bone) >= bones.size()) continue;
                    const auto q = apply(bones[size_t(bone)], p, w);
                    for (size_t c = 0; c < 3; ++c) r[c] += weight * q[c];
                }
                return r;
            };
            std::vector<ac::Kn5::Vertex> verts(n.vertices.size());
            std::array<float, 3> lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
            for (size_t k = 0; k < verts.size(); ++k) {
                const ac::Kn5::Vertex& v = n.vertices[k];
                ac::Kn5::Vertex& o = verts[k];
                const auto p = place(v.pos, k, 1), nn = place(v.normal, k, 0), tt = place(v.tangent, k, 0);
                for (int c = 0; c < 3; ++c) {
                    o.pos[c] = p[size_t(c)], o.normal[c] = nn[size_t(c)], o.tangent[c] = tt[size_t(c)];
                    lo[size_t(c)] = std::min(lo[size_t(c)], o.pos[c]), hi[size_t(c)] = std::max(hi[size_t(c)], o.pos[c]);
                }
                normalize(o.normal), normalize(o.tangent);
                o.uv[0] = v.uv[0], o.uv[1] = v.uv[1];
            }
            std::vector<u16> idx = n.indices;
            // A mirrored frame turns the winding: turned back (as kn5_model does), its front faces counter-clockwise.
            const float det = world[0] * (world[5] * world[10] - world[6] * world[9]) - world[1] * (world[4] * world[10] - world[6] * world[8]) +
                              world[2] * (world[4] * world[9] - world[5] * world[8]);
            if (det < 0 && bones.empty())
                for (size_t k = 0; k + 2 < idx.size(); k += 3) std::swap(idx[k + 1], idx[k + 2]);
            // Its draw distances are measured from its file's sphere's centre (the box's middle without one), and reach
            // its radius where that is farther (docs/STREAMING.md, "What a draw distance is measured from").
            std::array<float, 3> middle{0.5f * (lo[0] + hi[0]), 0.5f * (lo[1] + hi[1]), 0.5f * (lo[2] + hi[2])};
            float lod_out = n.lod_out;
            if (n.lod_out > 0 && n.sphere[3] > 0 && bones.empty()) {
                middle = apply(world, n.sphere.data(), 1);
                const float grow = std::sqrt(world[0] * world[0] + world[1] * world[1] + world[2] * world[2]);
                lod_out = std::max(lod_out, n.sphere[3] * grow);
            }

            ac::Kn5::Node base;
            base.kind = ac::Kn5::Node::Mesh;
            base.name = n.name;
            base.active = taken[i];
            base.casts_shadows = n.casts_shadows, base.visible = n.visible, base.transparent = n.transparent;
            base.renderable = n.renderable;
            base.material = first_material + n.material;
            base.layer = n.layer, base.lod_in = n.lod_in, base.lod_out = lod_out;
            const bool skinned = n.kind == ac::Kn5::Node::SkinnedMesh, whole = (drawn && n.lod_out <= 0) || skinned;
            const u32 mesh_number = u32(next_mesh++);
            built.triangles += idx.size() / 3;
            if (physical) built.physical_triangles += idx.size() / 3;

            // Each triangle to the square under its middle; each square's triangles a piece of their own vertices. A
            // mesh kept whole (always loaded) is cut too, but by its triangles' count (split_whole), its pieces in the
            // cell of whole meshes: the passes cull each (a backdrop kilometres across is all in every view otherwise).
            std::map<std::pair<int, int>, std::vector<u32>> by_square;
            std::vector<std::array<float, 2>> tri_middles(idx.size() / 3);
            for (size_t k = 0; k + 2 < idx.size(); k += 3) {
                const float* a = verts[idx[k]].pos;
                const float* b = verts[idx[k + 1]].pos;
                const float* c = verts[idx[k + 2]].pos;
                tri_middles[k / 3] = {(a[0] + b[0] + c[0]) / 3, (a[2] + b[2] + c[2]) / 3};
                if (!whole) by_square[{int(std::floor(tri_middles[k / 3][0] / cell)), int(std::floor(tri_middles[k / 3][1] / cell))}].push_back(u32(k));
            }
            if (whole) {
                std::vector<u32> all(idx.size() / 3);
                for (size_t t = 0; t < all.size(); ++t) all[t] = u32(3 * t);
                std::vector<std::vector<u32>> parts;
                if (skinned) parts.push_back(std::move(all));
                else split_whole(all.begin(), all.end(), tri_middles, cell, parts);
                for (size_t k = 0; k < parts.size(); ++k) {
                    std::sort(parts[k].begin(), parts[k].end()); // (the mesh's own order within a part)
                    by_square[{whole_key.first, int(k)}] = std::move(parts[k]);
                }
            }
            whole ? ++built.whole : ++built.meshes;
            // A physical mesh drawn at any distance (rocks, a backdrop's hills one can hit): its ground kept whole, as
            // a copy not drawn, and its drawing by square with levels of its own as the drawn-only ones' (its pieces'
            // numbers marked kDrawnCopy: not physical). Kept whole as both, it was drawn in full wherever one looked.
            const bool split = whole && !skinned && physical && drawn;
            for (const auto& [key, tris] : by_square) {
                // (a whole mesh's piece by the square under its middle, drawn-only and not skinned: always's)
                const bool by_square_too = whole && !skinned && (!physical || split);
                const std::pair<int, int> sq = whole ? whole_key : key;
                ac::Kn5::Node piece = base;
                std::vector<int> remap(verts.size(), -1);
                std::array<float, 3> plo{1e30f, 1e30f, 1e30f}, phi{-1e30f, -1e30f, -1e30f};
                for (const u32 t : tris)
                    for (int c = 0; c < 3; ++c) {
                        const u16 v = idx[t + size_t(c)];
                        if (remap[v] < 0) {
                            remap[v] = int(piece.vertices.size());
                            piece.vertices.push_back(verts[v]);
                            for (int a = 0; a < 3; ++a)
                                plo[size_t(a)] = std::min(plo[size_t(a)], verts[v].pos[a]), phi[size_t(a)] = std::max(phi[size_t(a)], verts[v].pos[a]);
                        }
                        piece.indices.push_back(u16(remap[v]));
                    }
                float r = 0;
                for (int a = 0; a < 3; ++a) {
                    piece.sphere[size_t(a)] = 0.5f * (plo[size_t(a)] + phi[size_t(a)]);
                    r += 0.25f * (phi[size_t(a)] - plo[size_t(a)]) * (phi[size_t(a)] - plo[size_t(a)]);
                }
                piece.sphere[3] = std::sqrt(r);
                if (split) {
                    Gathered& ground = gathered[sq];
                    ground.pieces.push_back(piece);
                    ground.pieces.back().visible = false, ground.pieces.back().renderable = false;
                    ground.middles.push_back(middle);
                    ground.meshes.push_back(mesh_number);
                }
                Gathered& g = by_square_too ? always[{int(std::floor(piece.sphere[0] / cell)), int(std::floor(piece.sphere[2] / cell))}] : gathered[sq];
                g.pieces.push_back(std::move(piece));
                g.middles.push_back(middle);
                g.meshes.push_back(split ? mesh_number | TrackPack::kDrawnCopy : mesh_number);
            }
        }
        // The squares written, with their boxes and reaches.
        std::vector<std::tuple<std::pair<int, int>, Gathered*, bool>> written; // (square, pieces, always's)
        for (auto& [sq, g] : gathered) written.emplace_back(sq, &g, false);
        for (auto& [sq, g] : always) written.emplace_back(sq, &g, true);
        // A cell written: its box, where it is seen from, its pictures and counts, then its pieces and (`levels`) its
        // levels for `distances` (at most level_keep of the last one kept each), each from its pieces as they are (a
        // simplification of a simplification moves things by both). Its number among the cells.
        const auto write_cell = [&](Gathered& g, TrackPack::Cell c, const std::vector<float>& distances, bool levels, bool free = false) {
            c.lo = {1e30f, 1e30f, 1e30f}, c.hi = {-1e30f, -1e30f, -1e30f};
            c.seen_lo = {1e30f, 1e30f, 1e30f}, c.seen_hi = {-1e30f, -1e30f, -1e30f};
            std::set<u32> used;
            for (size_t k = 0; k < g.pieces.size(); ++k) {
                const ac::Kn5::Node& p = g.pieces[k];
                for (const auto& [slot, picture] : materials[p.material].textures)
                    if (const auto q = picture_number.find(picture); q != picture_number.end()) used.insert(q->second);
                if (p.visible && p.renderable && p.active && p.lod_out > 0)
                    for (size_t a = 0; a < 3; ++a)
                        c.seen_lo[a] = std::min(c.seen_lo[a], g.middles[k][a] - p.lod_out), c.seen_hi[a] = std::max(c.seen_hi[a], g.middles[k][a] + p.lod_out);
                for (const ac::Kn5::Vertex& v : p.vertices)
                    for (int a = 0; a < 3; ++a) c.lo[size_t(a)] = std::min(c.lo[size_t(a)], v.pos[a]), c.hi[size_t(a)] = std::max(c.hi[size_t(a)], v.pos[a]);
                const bool phys = !p.name.empty() && std::isdigit(static_cast<unsigned char>(p.name[0])) && !(g.meshes[k] & TrackPack::kDrawnCopy);
                c.physical += phys;
                if (p.visible && p.renderable && p.active) c.reach = std::max(c.reach, p.lod_out);
                c.triangles += u32(p.indices.size() / 3);
            }
            c.pieces = u32(g.pieces.size());
            c.pictures.assign(used.begin(), used.end());
            built.pieces += c.pieces;
            std::vector<Gathered> made;
            if (levels) {
                u64 last = 0;
                for (const ac::Kn5::Node& p : g.pieces)
                    if (p.visible && p.renderable && p.active) last += p.indices.size() / 3;
                for (const float distance : distances) {
                    if (last < 64) break; // (too few to matter)
                    Gathered l = level_of(g, materials, distance, opt.level_angle, free);
                    u64 t = 0;
                    for (const ac::Kn5::Node& p : l.pieces) t += p.indices.size() / 3;
                    if (double(t) > opt.level_keep * double(last)) continue;
                    TrackPack::Level lv;
                    lv.error = distance * opt.level_angle, lv.triangles = u32(t);
                    c.levels.push_back(lv);
                    made.push_back(std::move(l));
                    last = t;
                }
            }
            const Bytes b = cell_bytes(g);
            c.offset = out.at(), c.size = b.size();
            put(b.data(), b.size());
            for (size_t k = 0; k < made.size(); ++k) {
                const Bytes lb = cell_bytes(made[k]);
                c.levels[k].offset = out.at(), c.levels[k].size = lb.size();
                put(lb.data(), lb.size());
                ++built.levels, built.level_triangles += c.levels[k].triangles;
            }
            cells.push_back(std::move(c));
            return u32(cells.size() - 1);
        };
        // The blocks' cells as they are written: each one's drawn pieces as from each level's `from` (level_of).
        struct Unit {
            int x = 0, z = 0;
            u32 cell = 0;
            std::vector<Gathered> parts; // by block level
        };
        std::vector<Unit> units;
        for (auto& [sq, gp, by_square] : written) {
            check_stop(opt);
            Gathered& g = *gp;
            TrackPack::Cell c;
            c.source = source;
            c.whole = by_square || sq == whole_key;
            c.x = c.whole && !by_square ? 0 : sq.first, c.z = c.whole && !by_square ? 0 : sq.second;
            // (the meshes kept whole and not by square: always as they are)
            const bool member = !opt.blocks.empty() && (!c.whole || by_square) &&
                                std::any_of(g.pieces.begin(), g.pieces.end(), [](const ac::Kn5::Node& p) { return p.visible && p.renderable && p.active; });
            Unit u;
            if (member)
                for (size_t L = 0; L < opt.blocks.size(); ++L) // (free past the nearest level: 1.5 km off and more)
                    u.parts.push_back(level_of(g, materials, opt.blocks[L].from, opt.level_angle, L > 0));
            bool has_reach = false;
            for (const ac::Kn5::Node& p : g.pieces) has_reach = has_reach || (p.visible && p.renderable && p.active && p.lod_out > 0);
            u.cell = write_cell(g, c, opt.level_distances, (!c.whole && has_reach) || by_square);
            if (member) u.x = c.x, u.z = c.z, units.push_back(std::move(u));
        }
        // The blocks, level by level: each mesh's pieces in a square joined (a piece to at most 65,536 vertices),
        // drawn only, laid out by material (joined draws: the renderer's run of one look).
        std::vector<u32> top(units.size()); // what stands for each cell so far: itself, or its block
        for (size_t i = 0; i < units.size(); ++i) top[i] = units[i].cell;
        const auto floor_div = [](int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); };
        for (size_t L = 0; L < opt.blocks.size(); ++L) {
            const PackOptions::BlockLevel& level = opt.blocks[L];
            const int per = std::max(1, int(std::lround(level.size / cell)));
            std::map<std::pair<int, int>, std::vector<size_t>> squares;
            for (size_t i = 0; i < units.size(); ++i) squares[{floor_div(units[i].x, per), floor_div(units[i].z, per)}].push_back(i);
            std::vector<float> distances;
            for (const float d : level.level_distances)
                if (d > level.from) distances.push_back(d);
            for (auto& [bsq, in] : squares) {
                check_stop(opt);
                std::vector<u32> members;
                for (const size_t i : in)
                    if (std::find(members.begin(), members.end(), top[i]) == members.end()) members.push_back(top[i]);
                if (members.size() < 2) continue; // (one: nothing to join)
                Gathered g;
                std::map<u32, size_t> open; // a mesh's piece being joined into
                for (const size_t i : in) {
                    Gathered& part = units[i].parts[L];
                    for (size_t k = 0; k < part.pieces.size(); ++k) {
                        ac::Kn5::Node& p = part.pieces[k];
                        const u32 mesh = part.meshes[k] & ~TrackPack::kDrawnCopy;
                        const auto it = open.find(mesh);
                        if (it == open.end() || g.pieces[it->second].vertices.size() + p.vertices.size() > 65536) {
                            open[mesh] = g.pieces.size();
                            g.pieces.push_back(std::move(p));
                            g.middles.push_back(part.middles[k]);
                            g.meshes.push_back(mesh | TrackPack::kDrawnCopy); // (never the ground: the members hold it)
                            continue;
                        }
                        ac::Kn5::Node& n = g.pieces[it->second];
                        const size_t base = n.vertices.size();
                        n.vertices.insert(n.vertices.end(), p.vertices.begin(), p.vertices.end());
                        for (const u16 x : p.indices) n.indices.push_back(u16(base + x));
                    }
                    part = Gathered{};
                }
                if (g.pieces.empty()) continue;
                for (ac::Kn5::Node& n : g.pieces) { // (its sphere about all of it)
                    std::array<float, 3> lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
                    for (const ac::Kn5::Vertex& v : n.vertices)
                        for (int a = 0; a < 3; ++a) lo[size_t(a)] = std::min(lo[size_t(a)], v.pos[a]), hi[size_t(a)] = std::max(hi[size_t(a)], v.pos[a]);
                    float r = 0;
                    for (int a = 0; a < 3; ++a) n.sphere[size_t(a)] = 0.5f * (lo[size_t(a)] + hi[size_t(a)]), r += 0.25f * (hi[size_t(a)] - lo[size_t(a)]) * (hi[size_t(a)] - lo[size_t(a)]);
                    n.sphere[3] = std::sqrt(r);
                }
                { // (by material)
                    std::vector<size_t> order(g.pieces.size());
                    for (size_t k = 0; k < order.size(); ++k) order[k] = k;
                    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return g.pieces[a].material < g.pieces[b].material; });
                    Gathered sorted;
                    for (const size_t k : order)
                        sorted.pieces.push_back(std::move(g.pieces[k])), sorted.middles.push_back(g.middles[k]), sorted.meshes.push_back(g.meshes[k]);
                    g = std::move(sorted);
                }
                TrackPack::Cell c;
                c.source = source, c.x = bsq.first, c.z = bsq.second;
                c.block_from = level.from, c.members = members;
                const u32 at = write_cell(g, c, distances, true, true);
                for (const u32 m : members) cells[m].block = at;
                for (const size_t i : in) top[i] = at;
                ++built.blocks;
            }
        }
        done += bytes->size();
        if (progress) progress(PackStage::Models, done, std::max(all, done));
    }

    built.bytes = out.finish({cell, sources, pictures, materials, places, cells});
    if (opt.astc) {
        try {
            prepare_pictures(root, first, path, opt, built, progress);
        } catch (...) {
            std::error_code ec;
            fs::remove(first, ec);
            throw;
        }
        std::error_code ec;
        fs::remove(first, ec);
    }

    built.sources = sources.size(), built.pictures = pictures.size(), built.materials = materials.size();
    built.cells = cells.size();
    built.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return built;
}

std::unique_ptr<TrackPack> TrackPack::open(const std::string& path, std::string* why) {
    auto fail = [&](const std::string& w) -> std::unique_ptr<TrackPack> {
        if (why) *why = w;
        return nullptr;
    };
    std::unique_ptr<gt3r::File> file;
    try {
        file = gt3r::File::open(path);
    } catch (const std::exception&) {
    }
    if (!file) return fail("no pack at " + path);
    u8 head[kHeader];
    if (file->size() < kHeader) return fail("not a track pack");
    file->read_at(0, head, kHeader);
    if (std::memcmp(head, kMagic, 8) != 0) return fail("not a track pack");
    In h(ByteSpan(head, kHeader));
    h.need(8);
    for (int k = 0; k < 8; ++k) h.u8_();
    const u32 version = h.u32_();
    if (version < 2 || version > kVersion) return fail("a track pack of version " + std::to_string(version) + ", not " + std::to_string(kVersion));
    h.u32_();
    const u64 directory = h.u64_();
    std::unique_ptr<TrackPack> p(new TrackPack);
    p->path_ = path;
    const u64 size = file->size();
    p->file_ = std::move(file);
    if (directory < kHeader || directory >= size) return fail("a track pack cut short");
    try {
        const Bytes dir = p->read(directory, size - directory);
        In d(dir);
        p->cell_ = d.f32();
        for (u32 n = d.u32_(), i = 0; i < n; ++i) {
            Source s;
            s.file = d.str(), s.size = d.u64_(), s.print = d.u64_();
            p->sources_.push_back(std::move(s));
        }
        for (u32 n = d.u32_(), i = 0; i < n; ++i) {
            Picture pic;
            pic.name = d.str(), pic.offset = d.u64_(), pic.size = d.u64_();
            for (u32 k = version >= 3 ? d.u32_() : 0, q = 0; q < k; ++q) {
                Form f;
                f.alpha = int(d.u32_()), f.kind = d.u32_(), f.width = d.u32_(), f.height = d.u32_(), f.levels = d.u32_();
                f.offset = d.u64_(), f.size = d.u64_();
                if (f.offset + f.size > size) return fail("a track pack's picture out of place");
                pic.forms.push_back(f);
            }
            p->picture_index_.emplace(pic.name, u32(p->pictures_.size()));
            p->pictures_.push_back(std::move(pic));
        }
        // The materials, as a model has them (kn5_write.h's write_kn5_materials).
        for (u32 n = d.u32_(), i = 0; i < n; ++i) {
            ac::Kn5::Material mt;
            mt.name = d.str(), mt.shader = d.str(), mt.blend = d.u8_(), mt.alpha_tested = d.u8_() != 0, mt.depth_mode = d.u32_();
            for (u32 v = d.u32_(), k = 0; k < v; ++k) {
                const std::string key = d.str();
                float lanes[10];
                for (float& x : lanes) x = d.f32();
                mt.values[key] = {lanes[0], lanes[3], lanes[4], lanes[5]}; // (the value, then its 3 lanes)
            }
            for (u32 t = d.u32_(), k = 0; k < t; ++k) {
                const std::string slot = d.str();
                d.u32_();
                mt.textures[slot] = d.str();
            }
            p->materials_.push_back(std::move(mt));
        }
        for (u32 n = d.u32_(), i = 0; i < n; ++i) {
            Place pl;
            pl.source = d.u32_(), pl.place.name = d.str();
            for (float& x : pl.place.matrix) x = d.f32();
            p->places_.push_back(std::move(pl));
        }
        for (u32 n = d.u32_(), i = 0; i < n; ++i) {
            Cell c;
            c.source = d.u32_(), c.whole = d.u8_() != 0, c.x = int(d.u32_()), c.z = int(d.u32_());
            for (float& x : c.lo) x = d.f32();
            for (float& x : c.hi) x = d.f32();
            for (float& x : c.seen_lo) x = d.f32();
            for (float& x : c.seen_hi) x = d.f32();
            for (u32 k = d.u32_(), q = 0; q < k; ++q) c.pictures.push_back(d.u32_());
            c.reach = d.f32(), c.pieces = d.u32_(), c.physical = d.u32_(), c.triangles = d.u32_(), c.offset = d.u64_(), c.size = d.u64_();
            if (c.source >= p->sources_.size() || c.offset + c.size > size) return fail("a track pack's cell out of place");
            for (u32 k = version >= 5 ? d.u32_() : 0, q = 0; q < k; ++q) {
                Level l;
                l.error = d.f32(), l.triangles = d.u32_(), l.offset = d.u64_(), l.size = d.u64_();
                if (l.offset + l.size > size) return fail("a track pack's level out of place");
                c.levels.push_back(l);
            }
            if (version >= 6) {
                c.block_from = d.f32(), c.block = d.u32_();
                for (u32 k = d.u32_(), q = 0; q < k; ++q) c.members.push_back(d.u32_());
            }
            p->cells_.push_back(c);
        }
        // (a block's members are cells, or blocks of a nearer level, each pointing back at it: no loops)
        for (size_t i = 0; i < p->cells_.size(); ++i) {
            const Cell& c = p->cells_[i];
            bool fits = c.block == ~0u || (c.block < p->cells_.size() && p->cells_[c.block].block_from > c.block_from);
            for (const u32 m : c.members)
                fits = fits && c.is_block() && m < p->cells_.size() && p->cells_[m].block == i && p->cells_[m].block_from < c.block_from;
            if (!fits) return fail("a track pack's block out of place");
        }
    } catch (const std::exception& e) {
        return fail(std::string("a track pack that cannot be read: ") + e.what());
    }
    return p;
}

bool TrackPack::fresh(const std::string& root, std::string* why) const {
    auto no = [&](const std::string& text) {
        if (why) *why = text;
        return false;
    };
    // Every model named and there is one of the pack's; every one of the pack's is named, and is the same or is not
    // there. (A model named and never there, as some tracks' layouts name, is neither.)
    const std::vector<std::string> files = track_model_files(root, true);
    for (const std::string& f : files)
        if (source_of(f) < 0 && gt3r::host_path_exists(root + "/" + f)) return no(f + " is not in the pack");
    for (const Source& s : sources_) {
        if (std::find(files.begin(), files.end(), s.file) == files.end()) return no(s.file + " is no longer named by a layout");
        const std::string file = root + "/" + s.file;
        if (!gt3r::host_path_exists(file)) continue; // (a track sent with its pack and without its models: the pack stands for them)
        if (const u64 size = host_file_size(file); size != s.size)
            return no(s.file + ": " + std::to_string(size) + " bytes, not " + std::to_string(s.size));
        if (file_print(file) != s.print) return no(s.file + " has changed");
    }
    return true;
}

int TrackPack::source_of(const std::string& file) const {
    for (size_t i = 0; i < sources_.size(); ++i)
        if (sources_[i].file == file) return int(i);
    return -1;
}

Bytes TrackPack::read(u64 offset, u64 size) const {
    Bytes b(size);
    try {
        file_->read_at(offset, b.data(), size_t(size));
    } catch (const std::exception&) {
        throw std::runtime_error("cannot read " + path_);
    }
    return b;
}

TrackPack::~TrackPack() = default;

Bytes TrackPack::read_picture(size_t picture) const {
    const Picture& p = pictures_.at(picture);
    if (p.size == 0) throw FormatError(p.name + ": its file is not in the pack, only its prepared forms");
    return read(p.offset, p.size);
}

const TrackPack::Form* TrackPack::form(size_t picture, int alpha) const {
    if (picture >= pictures_.size()) return nullptr;
    for (const Form& f : pictures_[picture].forms)
        if (f.alpha == alpha) return &f;
    return nullptr;
}

const TrackPack::Form* TrackPack::nearest_form(size_t picture, int alpha) const {
    if (picture >= pictures_.size()) return nullptr;
    const auto off = [&](const Form& f) { // (a form without a test and one with: farther than any two thresholds)
        return (f.alpha < 0) != (alpha < 0) ? 1 << 20 : std::abs(f.alpha - alpha);
    };
    const Form* best = nullptr;
    for (const Form& f : pictures_[picture].forms)
        if (!best || off(f) < off(*best)) best = &f;
    return best;
}

TrackPack::CellModel TrackPack::read_cell(size_t index, bool with_pictures, int level) const {
    const Cell& c = cells_.at(index);
    if (level < 0 || size_t(level) > c.levels.size()) throw std::out_of_range("track pack: no such level of a cell");
    const Bytes b = level == 0 ? read(c.offset, c.size) : read(c.levels[size_t(level) - 1].offset, c.levels[size_t(level) - 1].size);
    In in(b);
    CellModel out;
    const u32 n = in.u32_();
    out.middles.push_back({}); // the root's
    out.meshes.push_back(~0u);
    for (u32 i = 0; i < n; ++i) {
        const float x = in.f32(), y = in.f32(), z = in.f32();
        out.middles.push_back({x, y, z});
        out.meshes.push_back(in.u32_());
    }
    // The pieces read against the whole table, then given only the materials and pictures they use.
    ac::Kn5& m = out.model;
    m.version = 6;
    m.materials.resize(materials_.size()); // (placeholders: parse_nodes checks numbers against the count)
    ac::Kn5::parse_nodes(in.rest(), m);
    if (out.middles.size() != m.nodes.size()) throw FormatError("track pack: a cell's middles do not match its pieces");
    std::map<u32, u32> used;
    for (ac::Kn5::Node& node : m.nodes) {
        if (node.kind == ac::Kn5::Node::Transform) continue;
        const auto [it, added] = used.emplace(node.material, u32(used.size()));
        node.material = it->second;
    }
    std::vector<ac::Kn5::Material> mats(used.size());
    for (const auto& [from, to] : used) mats[to] = materials_[from];
    m.materials = std::move(mats);
    std::set<std::string> named;
    for (const ac::Kn5::Material& mt : m.materials)
        for (const auto& [slot, picture] : mt.textures)
            if (const auto it = picture_index_.find(picture); it != picture_index_.end() && named.insert(picture).second) {
                ac::Kn5::Texture t;
                t.name = picture;
                t.size = pictures_[it->second].size;
                if (with_pictures) t.data = read_picture(it->second);
                m.textures.push_back(std::move(t));
                out.pictures.push_back(it->second);
            }
    return out;
}

} // namespace openac::stream
