#include "track_stream.h"

#include "openac/formats/ac/kn5_model.h"
#include "openac/formats/ac/picture.h"
#include "openac/render/wet.h"
#include "openac/stream/picture_blocks.h"

#include "base/texel_hash.h"

#include "render/gpu_context.h"
#include "render/gpu_model.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>

namespace openac::app {

namespace gr = gt3r::render;

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

using stream::alpha_key;

size_t texture_bytes(const gt3r::scene::Texture& t) {
    return t.block_format ? (t.blocks ? t.blocks->size() : 0) : size_t(t.width) * t.height * 4;
}

} // namespace

gt3r::scene::Texture TrackStream::read_picture(const PictureKey& k) const {
    gt3r::scene::Texture t;
    t.alpha_test = k.alpha < 0 ? -1.0f : float(k.alpha) / 65536.0f;
    const u32 most = u32(std::max(opt_.max_picture, 1));
    if (const size_t n = pack_->pictures().size(); k.picture >= n) { // (one from beside the CSP config)
        {
            std::lock_guard<std::mutex> lock(extra_mutex_);
            t.name = extra_.at(k.picture - n);
        }
        const std::shared_ptr<const gt3r::Bytes> b = opt_.csp ? opt_.csp->picture(t.name) : nullptr;
        if (!b) throw FormatError(t.name + ": cannot be read");
        ac::Picture p = ac::shrink_to(ac::decode_picture(*b), most);
        t.width = p.width, t.height = p.height;
        t.rgba = std::move(p.rgba);
        t.hash = t.rgba.hash();
        return t;
    }
    t.name = pack_->pictures()[k.picture].name;
    const stream::TrackPack::Form* f = pack_->form(k.picture, k.alpha);
    if (!f && pack_->pictures()[k.picture].size == 0) f = pack_->nearest_form(k.picture, k.alpha);
    if (f && f->kind == stream::TrackPack::Form::Astc4x4 && f->levels > 0) {
        const Bytes b = pack_->read_form(*f);
        u32 w = f->width, h = f->height, levels = f->levels;
        size_t at = 0;
        while (levels > 1 && (w > most || h > most)) {
            at += stream::astc_level_bytes(w, h);
            w = std::max(1u, w / 2), h = std::max(1u, h / 2), --levels;
        }
        if (at > b.size()) throw FormatError(t.name + ": its prepared form is cut short");
        t.width = w, t.height = h;
        if (astc_ != 0) {
            t.block_format = int(SDL_GPU_TEXTUREFORMAT_ASTC_4x4_UNORM), t.block_levels = levels;
            t.blocks = std::make_shared<const std::vector<u8>>(b.begin() + std::ptrdiff_t(at), b.end());
            t.hash = gt3r::texel_hash(reinterpret_cast<const u32*>(t.blocks->data()), t.blocks->size() / 4);
            return t;
        }
        ac::Picture p = stream::astc_picture(b.data() + at, b.size() - at, w, h);
        t.rgba = std::move(p.rgba);
        t.hash = t.rgba.hash();
        return t;
    }
    ac::Picture p = ac::shrink_to(ac::decode_picture(pack_->read_picture(k.picture)), most);
    t.width = p.width, t.height = p.height;
    t.rgba = std::move(p.rgba);
    t.hash = t.rgba.hash(); // (made here, once)
    return t;
}

TrackStream::TrackStream(std::unique_ptr<stream::TrackPack> pack, std::vector<stream::Placed> models, std::vector<sim::Surface> surfaces,
                         const Options& opt)
    : pack_(std::move(pack)), models_(std::move(models)), surfaces_(surfaces), opt_(opt), ground_(std::move(surfaces)) {
    for (int i = 0; i < std::max(1, opt_.threads); ++i) threads_.emplace_back([this] { work(); });
}

TrackStream::~TrackStream() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        quit_ = true;
    }
    work_.notify_all();
    for (std::thread& t : threads_) t.join();
}

void TrackStream::work() {
    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            // A cell's read whenever; a picture's while those read and not yet uploaded are under the most.
            std::deque<Job>::iterator next;
            work_.wait(lock, [&] {
                if (quit_) return true;
                next = std::find_if(jobs_.begin(), jobs_.end(), [&](const Job& j) { return !j.picture || decoded_ < opt_.decoded_bytes; });
                return next != jobs_.end();
            });
            if (quit_) return;
            job = *next;
            jobs_.erase(next);
            ++busy_;
        }
        Done d;
        d.job = job;
        try {
            if (job.picture) {
                d.texture = read_picture(job.key);
                d.bytes = texture_bytes(d.texture);
            } else {
                auto c = std::make_unique<Cell>();
                c->index = job.cell, c->level = job.level;
                stream::TrackPack::CellModel cm = pack_->read_cell(job.cell, false, job.level);
                const auto collision = [&] {
                    auto g = std::make_shared<sim::TrackCollision>(surfaces_);
                    const stream::Placed* placed = nullptr;
                    for (const stream::Placed& m : models_)
                        if (m.source == pack_->cells()[job.cell].source) placed = &m;
                    std::vector<std::string> notes;
                    g->add_model(cm.model, placed ? placed->offset : sim::V3{}, notes, &cm.meshes);
                    g->build();
                    return g;
                };
                if (job.collision) {
                    c->collision = collision();
                    d.cell = std::move(c);
                    goto done;
                }
                ac::Kn5ModelOptions o;
                o.texels = false, o.unread = true;
                std::vector<bool> take; // (CSP's model replacements: what they hide)
                if (opt_.csp)
                    if (const std::vector<bool> hid = opt_.csp->prepare(cm.model, pack_->sources()[pack_->cells()[job.cell].source].file); !hid.empty()) {
                        take = ac::active_nodes(cm.model);
                        for (size_t i = 0; i < hid.size() && i < take.size(); ++i) take[i] = take[i] && !hid[i];
                        o.take = &take;
                    }
                std::vector<std::string> notes;
                c->model = ac::kn5_model(cm.model, o, notes, &c->surfaces);
                if (shade_)
                    for (const stream::Placed& m : models_)
                        if (m.source == pack_->cells()[job.cell].source) {
                            shade_->paint(c->model, {float(m.offset.x), float(m.offset.y), float(m.offset.z)}, 1);
                            break;
                        }
                if (opt_.csp) opt_.csp->mark(cm.model, c->model, c->surfaces), c->lamps = opt_.csp->lamps_of(cm.model);
                for (size_t i = 0; i < c->model.meshes.size() && i < c->surfaces.size(); ++i)
                    if (const int node = c->model.meshes[i].node; node >= 0 && size_t(node) < cm.middles.size()) {
                        c->surfaces[i].lod_from = opt_.choice.mesh_middles;
                        for (size_t k = 0; k < 3; ++k) c->surfaces[i].lod_middle[k] = cm.middles[size_t(node)][k];
                        if (size_t(node) < cm.meshes.size()) c->surfaces[i].order = (cm.meshes[size_t(node)] & 0x7fffffffu) + 1;
                    }
                std::map<std::string, u32> picture_of;
                for (size_t i = 0; i < cm.model.textures.size() && i < cm.pictures.size(); ++i) picture_of[lower(cm.model.textures[i].name)] = cm.pictures[i];
                for (const gt3r::scene::Texture& t : c->model.textures) {
                    const auto it = picture_of.find(t.name);
                    u32 picture = it == picture_of.end() ? ~0u : it->second;
                    if (picture == ~0u && opt_.csp && opt_.csp->picture(t.name)) {
                        std::lock_guard<std::mutex> lock(extra_mutex_);
                        const auto e = std::find(extra_.begin(), extra_.end(), t.name);
                        picture = u32(pack_->pictures().size() + size_t(e - extra_.begin()));
                        if (e == extra_.end()) extra_.push_back(t.name);
                    }
                    c->pictures.push_back({picture, alpha_key(t.alpha_test)});
                }
                for (const gt3r::scene::Mesh& m : c->model.meshes) c->mesh_bytes += m.vertices.size() * sizeof(gt3r::scene::Vertex) + m.indices.size() * 4;
                if (job.level == 0 && pack_->cells()[job.cell].physical > 0) {
                    // (kept only for a car's ground: a grid of each cell seen would be gigabytes on a large track)
                    auto g = collision();
                    sim::V3 offset{};
                    for (const stream::Placed& m : models_)
                        if (m.source == pack_->cells()[job.cell].source) offset = m.offset;
                    // What rain does to each mesh from the cell's own ground under it (render/wet.h).
                    const float at[3] = {float(offset.x), float(offset.y), float(offset.z)};
                    for (size_t i = 0; i < c->model.meshes.size() && i < c->surfaces.size(); ++i)
                        if (render::MeshSurface& s = c->surfaces[i]; !s.grass && !c->model.meshes[i].primitives.empty())
                            s.wet = render::wet_kind_on_ground(c->model.meshes[i], at, *g, s.wet);
                    if (job.ground) c->collision = std::move(g);
                }
                d.cell = std::move(c);
            }
        done:;
        } catch (const std::exception& e) {
            d.error = e.what();
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            decoded_ += d.bytes;
            done_.push_back(std::move(d));
            --busy_;
        }
        done_cv_.notify_all();
    }
}

void TrackStream::take_done() {
    std::vector<Done> done;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        done.swap(done_);
    }
    for (Done& d : done) {
        if (!d.error.empty()) std::fprintf(stderr, "track stream: %s\n", d.error.c_str());
        if (d.job.picture) {
            const auto it = pictures_.find(d.job.key);
            if (it == pictures_.end() || !d.error.empty()) decoded_gone(d.bytes);
            if (it == pictures_.end()) continue; // no longer wanted
            if (d.error.empty()) it->second.texture = std::move(d.texture), it->second.bytes = d.bytes;
            it->second.ready = true;
            continue;
        }
        const auto it = cells_.find(key(d.job.cell, d.job.level));
        if (it == cells_.end()) continue; // let go meanwhile
        Cell& c = *it->second;
        if (!d.job.collision) c.read = true;
        if (!d.cell) continue;
        if (!d.job.collision) {
            c.model = std::move(d.cell->model), c.surfaces = std::move(d.cell->surfaces), c.pictures = std::move(d.cell->pictures);
            c.lamps = std::move(d.cell->lamps), c.mesh_bytes = d.cell->mesh_bytes;
        }
        if (d.cell->collision && !c.collision) {
            c.collision = std::move(d.cell->collision);
            const stream::TrackPack::Cell& pc = pack_->cells()[c.index];
            ground_.add(int(c.index), c.collision, sim::V3{pc.lo[0], pc.lo[1], pc.lo[2]} + c.offset,
                        sim::V3{pc.hi[0], pc.hi[1], pc.hi[2]} + c.offset);
        }
    }
    // The pictures of cells read, nearest cell first: held from now, each asked for once.
    for (const stream::Wanted& w : wanted_) {
        const auto found = cells_.find(key(w.cell, w.level));
        if (found == cells_.end()) continue;
        Cell& c = *found->second;
        if (!c.read || c.pictures_asked || c.model.meshes.empty()) continue;
        c.pictures_asked = true;
        std::set<PictureKey> once(c.pictures.begin(), c.pictures.end());
        for (const PictureKey& k : once) {
            if (k.picture == ~0u) continue;
            Picture& p = pictures_[k];
            if (p.refs++ == 0 && !p.asked) {
                p.asked = true;
                std::lock_guard<std::mutex> lock(mutex_);
                jobs_.push_back({true, 0, k, k.alpha < 0 ? -1.0f : float(k.alpha) / 65536.0f});
                work_.notify_one();
            }
        }
    }
}

void TrackStream::unref(const PictureKey& k) {
    const auto it = pictures_.find(k);
    if (it == pictures_.end() || --it->second.refs > 0) return;
    if (it->second.asked && !it->second.ready) {
        // Still to be read: its job taken back if it has not begun (else its result is dropped when it comes).
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto j = jobs_.begin(); j != jobs_.end(); ++j)
            if (j->picture && !(j->key < k) && !(k < j->key)) {
                jobs_.erase(j);
                break;
            }
    }
    const size_t bytes = it->second.bytes;
    if (it->second.holder) held_bytes_ -= bytes;
    else if (it->second.ready) decoded_gone(bytes);
    pictures_.erase(it);
}

void TrackStream::decoded_gone(size_t bytes) {
    if (!bytes) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        decoded_ -= std::min(decoded_, bytes);
    }
    work_.notify_all();
}

void TrackStream::drop(Cell& c) {
    if (c.level == 0) ground_.remove(int(c.index));
    if (c.pictures_asked) {
        std::set<PictureKey> once(c.pictures.begin(), c.pictures.end());
        for (const PictureKey& k : once)
            if (k.picture != ~0u) unref(k);
        c.pictures_asked = false;
    }
    if (!c.read) {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto j = jobs_.begin(); j != jobs_.end(); ++j)
            if (!j->picture && j->cell == c.index && j->level == c.level) {
                jobs_.erase(j);
                break;
            }
    }
}

void TrackStream::want(const sim::V3& eyes, const std::vector<sim::V3>& cars) {
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - began_).count();
    take_done();
    wanted_ = stream::wanted_cells(*pack_, models_, eyes, cars, opt_.choice);
    std::vector<Job> ground_jobs, drawn_jobs;
    for (stream::Wanted& w : wanted_) {
        const stream::TrackPack::Cell& pc = pack_->cells()[w.cell];
        // Which level is drawn now: going coarser only once the coarser one's error is well under a pixel (a fifth to
        // spare), so a cell at the edge of two does not swap back and forth.
        int shown = -1;
        for (size_t l = 0; l <= pc.levels.size(); ++l)
            if (const auto f = cells_.find(key(w.cell, int(l))); f != cells_.end() && f->second->gpu) shown = int(l);
        if (!w.ground && shown >= 0 && w.level > shown)
            w.level = std::max(shown, stream::level_for(pc, 0.8 * double(w.distance) * double(opt_.choice.pixel)));
        std::unique_ptr<Cell>& slot = cells_[key(w.cell, w.level)];
        if (!slot) {
            slot = std::make_unique<Cell>();
            slot->index = w.cell, slot->level = w.level;
            for (const stream::Placed& m : models_)
                if (m.source == pc.source) slot->offset = m.offset;
        }
        slot->wanted = now;
        if (!slot->asked) {
            slot->asked = true, slot->ground_asked = w.ground;
            (w.ground ? ground_jobs : drawn_jobs).push_back({false, w.cell, {}, -1, w.level, w.ground});
        } else if (w.ground && !slot->ground_asked) { // (read for its drawing: its collision now)
            slot->ground_asked = true;
            ground_jobs.push_back({false, w.cell, {}, -1, w.level, true, true});
        }
        // Until it is drawn, the level drawn before stays (upload lets it go as this one goes in).
        if (!slot->gpu && shown >= 0 && shown != w.level) cells_[key(w.cell, shown)]->wanted = now;
    }
    // A block wanted and not drawn yet keeps what it stands for drawn meanwhile (its members on the GPU, else theirs);
    // one drawn and no longer wanted stays while something wanted under it is not drawn yet (show_blocks).
    wanted_cells_.clear();
    for (const stream::Wanted& w : wanted_) wanted_cells_.insert(w.cell);
    std::function<void(size_t)> keep_below = [&](size_t b) {
        for (const u32 m : pack_->cells()[b].members) {
            if (!on_gpu(m)) {
                if (pack_->cells()[m].is_block()) keep_below(m);
                continue;
            }
            for (size_t l = 0; l <= pack_->cells()[m].levels.size(); ++l)
                if (const auto f = cells_.find(key(m, int(l))); f != cells_.end() && f->second->gpu) f->second->wanted = now;
        }
    };
    for (const stream::Wanted& w : wanted_)
        if (pack_->cells()[w.cell].is_block() && !on_gpu(w.cell)) keep_below(w.cell);
    for (auto& [k, c] : cells_)
        if (pack_->cells()[c->index].is_block() && c->gpu && !wanted_cells_.count(c->index) && uncovered(c->index)) c->wanted = now;
    if (!ground_jobs.empty() || !drawn_jobs.empty()) {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto j = ground_jobs.rbegin(); j != ground_jobs.rend(); ++j) jobs_.push_front(*j); // (ahead of everything)
        for (const Job& j : drawn_jobs) jobs_.push_back(j);
    }
    work_.notify_all();
    // Cells unwanted for a while let go; a drawn one's item is taken out by the next upload.
    for (auto it = cells_.begin(); it != cells_.end();) {
        Cell& c = *it->second;
        if (now - c.wanted <= opt_.linger) {
            ++it;
            continue;
        }
        drop(c);
        if (c.gpu) leaving_.push_back(c.index), gone_.push_back(std::move(it->second));
        it = cells_.erase(it);
    }
}

void TrackStream::wait(const sim::V3& eyes, const std::vector<sim::V3>& cars) {
    want(eyes, cars);
    for (;;) {
        take_done();
        bool all = true;
        for (const stream::Wanted& w : wanted_)
            if (w.ground)
                if (const auto c = cells_.find(key(w.cell, w.level)); c != cells_.end()) all = all && c->second->read;
        if (all) return;
        std::unique_lock<std::mutex> lock(mutex_);
        done_cv_.wait(lock, [&] { return !done_.empty(); });
    }
}

bool TrackStream::settle(gr::GpuContext& gpu, std::vector<render::ForwardRenderer::Item>& items, const sim::V3& eyes,
                         const std::vector<sim::V3>& cars, sim::V3* lo, sim::V3* hi) {
    want(eyes, cars);
    bool changed = false;
    sim::V3 box_lo{1e30, 1e30, 1e30}, box_hi{-1e30, -1e30, -1e30};
    for (;;) {
        take_done();
        sim::V3 a, b;
        if (upload(gpu, items, &a, &b, ~size_t(0))) {
            box_lo = {std::min(box_lo.x, a.x), std::min(box_lo.y, a.y), std::min(box_lo.z, a.z)};
            box_hi = {std::max(box_hi.x, b.x), std::max(box_hi.y, b.y), std::max(box_hi.z, b.z)};
            changed = true;
        }
        bool all = true;
        for (const stream::Wanted& w : wanted_)
            if (w.ground || w.distance <= opt_.near)
                if (const auto c = cells_.find(key(w.cell, w.level)); c != cells_.end())
                    all = all && c->second->read && (c->second->gpu || c->second->model.meshes.empty());
        if (all) break;
        gpu.meanwhile();
        std::unique_lock<std::mutex> lock(mutex_);
        done_cv_.wait_for(lock, std::chrono::milliseconds(gpu.has_meanwhile() ? 5 : 50), [&] { return !done_.empty(); });
    }
    if (changed && lo) *lo = box_lo;
    if (changed && hi) *hi = box_hi;
    return changed;
}

void TrackStream::take_out(std::vector<render::ForwardRenderer::Item>& items, const std::function<void(const sim::V3&, const sim::V3&)>& grow) {
    for (const std::unique_ptr<Cell>& g : gone_) {
        const size_t at = g->item;
        if (at == ~size_t(0) || at < base_ || at >= items.size()) continue;
        const size_t last = items.size() - 1;
        if (at != last) {
            items[at] = items[last];
            drawn_[at - base_] = drawn_[last - base_];
            if (const auto c = cells_.find(drawn_[at - base_]); c != cells_.end()) c->second->item = at;
            for (const std::unique_ptr<Cell>& h : gone_)
                if (h->item == last) h->item = at;
        }
        items.pop_back();
        drawn_.pop_back();
        const stream::TrackPack::Cell& pc = pack_->cells()[g->index];
        grow(sim::V3{pc.lo[0], pc.lo[1], pc.lo[2]} + g->offset, sim::V3{pc.hi[0], pc.hi[1], pc.hi[2]} + g->offset);
        held_bytes_ -= g->mesh_bytes;
    }
    gone_.clear();
    leaving_.clear();
}

void TrackStream::add_before(std::vector<render::ForwardRenderer::Item>& items, const std::function<void()>& add) {
    if (base_ == ~size_t(0) || base_ > items.size()) return add();
    std::vector<render::ForwardRenderer::Item> ours(items.begin() + std::ptrdiff_t(base_), items.end());
    items.resize(base_);
    add();
    const size_t moved = items.size() - base_;
    items.insert(items.end(), ours.begin(), ours.end());
    base_ += moved;
    for (auto& [key, c] : cells_)
        if (c->item != ~size_t(0)) c->item += moved;
    for (const std::unique_ptr<Cell>& g : gone_)
        if (g->item != ~size_t(0)) g->item += moved;
}

bool TrackStream::upload(gr::GpuContext& gpu, std::vector<render::ForwardRenderer::Item>& items, sim::V3* lo, sim::V3* hi, size_t budget) {
    if (base_ == ~size_t(0)) base_ = items.size();
    if (budget == 0) budget = opt_.upload_bytes;
    if (astc_ < 0)
        astc_ = SDL_GPUTextureSupportsFormat(gpu.device(), SDL_GPU_TEXTUREFORMAT_ASTC_4x4_UNORM, SDL_GPU_TEXTURETYPE_2D,
                                             SDL_GPU_TEXTUREUSAGE_SAMPLER) ? 1 : 0;
    bool changed = false;
    sim::V3 box_lo{1e30, 1e30, 1e30}, box_hi{-1e30, -1e30, -1e30};
    auto grow = [&](const sim::V3& a, const sim::V3& b) {
        box_lo = {std::min(box_lo.x, a.x), std::min(box_lo.y, a.y), std::min(box_lo.z, a.z)};
        box_hi = {std::max(box_hi.x, b.x), std::max(box_hi.y, b.y), std::max(box_hi.z, b.z)};
        changed = true;
    };
    take_out(items, grow);
    std::vector<size_t> came; // cells drawn now: their other levels go
    // Pictures read, then cells whose pictures are all on the GPU, within the budget (one of either always).
    size_t spent = 0;
    for (auto& [key, p] : pictures_) {
        if (!p.ready || p.holder || p.texture.width == 0) continue;
        const size_t read = p.bytes;
        if (spent > 0 && spent + read > budget) break;
        if (p.texture.block_format && astc_ == 0) {
            // Read before the GPU was known, and it cannot sample them: read back.
            try {
                ac::Picture q = stream::astc_picture(p.texture.blocks->data(), p.texture.blocks->size(), p.texture.width, p.texture.height);
                p.texture.block_format = 0, p.texture.block_levels = 0, p.texture.blocks.reset();
                p.texture.rgba = std::move(q.rgba);
                p.texture.hash = p.texture.rgba.hash();
                p.bytes = texture_bytes(p.texture);
            } catch (const std::exception& e) {
                std::fprintf(stderr, "track stream: %s: %s\n", p.texture.name.c_str(), e.what());
                p.texture.width = 0;
                decoded_gone(read);
                continue;
            }
        }
        gt3r::scene::Model m;
        m.textures.push_back(p.texture);
        p.holder = std::make_unique<gr::GpuModel>(gpu, m, gr::GpuModel::Layout::Joined);
        p.texture.rgba = {}, p.texture.blocks.reset(); // (on the GPU now: its size, form and hash are kept)
        spent += p.bytes, held_bytes_ += p.bytes;
        decoded_gone(read);
    }
    for (const stream::Wanted& w : wanted_) { // (nearest first)
        const auto found = cells_.find(key(w.cell, w.level));
        if (found == cells_.end()) continue;
        Cell& c = *found->second;
        if (!c.read || c.gpu || c.model.meshes.empty() || !c.pictures_asked) continue;
        bool all = true;
        for (const PictureKey& k : c.pictures) {
            if (k.picture == ~0u) continue;
            const auto p = pictures_.find(k);
            all = all && p != pictures_.end() && (p->second.holder || (p->second.ready && p->second.texture.width == 0));
        }
        if (!all) continue;
        if (spent > 0 && spent + c.mesh_bytes > budget) break;
        for (size_t t = 0; t < c.model.textures.size() && t < c.pictures.size(); ++t) {
            gt3r::scene::Texture& tex = c.model.textures[t];
            const auto p = pictures_.find(c.pictures[t]);
            if (p == pictures_.end() || !p->second.holder) continue;
            tex.by_hash = true, tex.hash = p->second.texture.hash;
            tex.width = p->second.texture.width, tex.height = p->second.texture.height;
            tex.block_format = p->second.texture.block_format, tex.block_levels = p->second.texture.block_levels;
        }
        c.gpu = std::make_unique<gr::GpuModel>(gpu, c.model, gr::GpuModel::Layout::Joined);
        const gr::Vec3 mlo{c.model.bounds_min[0], c.model.bounds_min[1], c.model.bounds_min[2]};
        const gr::Vec3 mhi{c.model.bounds_max[0], c.model.bounds_max[1], c.model.bounds_max[2]};
        c.model = gt3r::scene::Model{};
        c.item = items.size();
        render::ForwardRenderer::Item item;
        item.model = c.gpu.get();
        item.placement = gr::translate({float(c.offset.x), float(c.offset.y), float(c.offset.z)});
        item.surfaces = &c.surfaces;
        item.box_lo = mlo, item.box_hi = mhi;
        items.push_back(item);
        drawn_.push_back(key(c.index, c.level));
        came.push_back(key(c.index, c.level));
        spent += c.mesh_bytes, held_bytes_ += c.mesh_bytes;
        grow(sim::V3{mlo.x, mlo.y, mlo.z} + c.offset, sim::V3{mhi.x, mhi.y, mhi.z} + c.offset);
    }
    // A cell drawn at another level now: the one drawn before let go at once (not drawn with it a frame).
    for (const size_t k : came) {
        const size_t cell = k / 8;
        for (size_t l = 0; l <= pack_->cells()[cell].levels.size(); ++l) {
            const auto other = cells_.find(key(cell, int(l)));
            if (other == cells_.end() || other->first == k) continue;
            drop(*other->second);
            if (other->second->gpu) gone_.push_back(std::move(other->second));
            cells_.erase(other);
        }
    }
    take_out(items, grow);
    show_blocks(items);
    if (changed && lo) *lo = box_lo;
    if (changed && hi) *hi = box_hi;
    return changed;
}

bool TrackStream::on_gpu(size_t cell) const {
    for (size_t l = 0; l <= pack_->cells()[cell].levels.size(); ++l)
        if (const auto f = cells_.find(key(cell, int(l))); f != cells_.end() && f->second->gpu) return true;
    return false;
}

bool TrackStream::uncovered(size_t block) const {
    for (const u32 m : pack_->cells()[block].members) {
        if (wanted_cells_.count(m) && !on_gpu(m)) return true;
        if (pack_->cells()[m].is_block() && uncovered(m)) return true;
    }
    return false;
}

void TrackStream::show_blocks(std::vector<render::ForwardRenderer::Item>& items) {
    auto set = [&](Cell& c, bool hidden) {
        c.hidden = hidden;
        if (c.item != ~size_t(0) && c.item < items.size()) items[c.item].hidden = hidden;
    };
    for (auto& [k, c] : cells_)
        if (c->gpu) set(*c, false);
    std::vector<size_t> drawn; // the blocks drawn: wanted, or standing for something wanted not drawn yet
    for (auto& [k, c] : cells_) {
        if (!pack_->cells()[c->index].is_block() || !c->gpu) continue;
        const bool is = wanted_cells_.count(c->index) > 0 || uncovered(c->index);
        set(*c, !is);
        if (is) drawn.push_back(c->index);
    }
    // Everything under a block drawn hidden, at any depth.
    std::function<void(size_t)> hide_below = [&](size_t b) {
        for (const u32 m : pack_->cells()[b].members) {
            for (size_t l = 0; l <= pack_->cells()[m].levels.size(); ++l)
                if (const auto f = cells_.find(key(m, int(l))); f != cells_.end() && f->second->gpu) set(*f->second, true);
            if (pack_->cells()[m].is_block()) hide_below(m);
        }
    };
    for (const size_t b : drawn) hide_below(b);
}

void TrackStream::lamps(std::vector<std::pair<const std::vector<light::CspTrack::Lamp>*, sim::V3>>& out) const {
    for (const auto& [index, c] : cells_)
        if (c->gpu && !c->hidden && !c->lamps.empty()) out.push_back({&c->lamps, c->offset});
}

void TrackStream::release_gpu() {
    gone_.clear();
    leaving_.clear();
    drawn_.clear();
    base_ = ~size_t(0);
    held_bytes_ = 0;
    for (auto& [key, p] : pictures_) {
        if (!p.holder) continue;
        p.holder.reset();
        p.asked = p.ready = false; // (read again)
        std::lock_guard<std::mutex> lock(mutex_);
        jobs_.push_back({true, 0, key, key.alpha < 0 ? -1.0f : float(key.alpha) / 65536.0f});
        p.asked = true;
    }
    work_.notify_all();
    for (auto& [index, cell] : cells_) {
        Cell& c = *cell;
        c.item = ~size_t(0);
        if (!c.gpu) continue;
        // Its meshes left main memory when they were uploaded: read again (its ground stays until then).
        c.gpu.reset();
        drop(c);
        c.read = false, c.asked = true;
        std::lock_guard<std::mutex> lock(mutex_);
        jobs_.push_back({false, c.index, {}, -1, c.level});
    }
    work_.notify_all();
}

TrackStream::Stats TrackStream::stats() const {
    Stats s;
    for (const auto& [index, c] : cells_) {
        ++s.cells;
        s.drawn += c->gpu != nullptr;
        s.levels += c->gpu != nullptr && c->level > 0;
        s.grounds += c->level == 0 && ground_.has(int(c->index));
        s.reading += c->asked && !c->read;
    }
    for (const auto& [key, p] : pictures_) ++s.pictures, s.pictures_held += p.holder != nullptr;
    for (const stream::Wanted& w : wanted_)
        if (w.ground || w.distance <= opt_.near)
            if (const auto c = cells_.find(key(w.cell, w.level)); c != cells_.end() && !c->second->gpu && !(c->second->read && c->second->model.meshes.empty()))
                ++s.near_missing;
    s.gpu_mb = double(held_bytes_) / 1e6;
    return s;
}

} // namespace openac::app
