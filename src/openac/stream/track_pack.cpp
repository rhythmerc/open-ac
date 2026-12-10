#include "openac/stream/track_pack.h"

#include "openac/base/user_data.h"
#include "openac/formats/ac/kn5_model.h"
#include "openac/formats/ac/kn5_write.h"

#include "base/file.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>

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

} // namespace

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
    const auto t0 = std::chrono::steady_clock::now();
    PackBuilt built;
    const std::vector<std::string> files = track_model_files(root);
    if (files.empty()) throw std::runtime_error("no models in " + root);
    u64 all = 0, done = 0;
    for (const std::string& f : files) {
        std::error_code ec;
        const auto size = fs::file_size(root + "/" + f, ec);
        if (!ec) all += size;
    }
    const std::string part = path + ".part";
    if (const fs::path dir = fs::path(path).parent_path(); !dir.empty()) fs::create_directories(dir);
    std::FILE* out = std::fopen(part.c_str(), "wb");
    if (!out) throw std::runtime_error("cannot write " + part);
    u64 at = 0;
    auto put = [&](const u8* p, size_t n) {
        if (n && std::fwrite(p, 1, n, out) != n) {
            std::fclose(out);
            throw std::runtime_error("cannot write " + part);
        }
        at += n;
    };
    {
        Bytes head(kHeader, 0);
        std::memcpy(head.data(), kMagic, 8);
        head[8] = u8(TrackPack::kVersion);
        put(head.data(), head.size());
    }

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
                pictures.push_back({name, at, t.size});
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
        std::map<std::pair<int, int>, Gathered> gathered; // by square; the whole ones at (min, min)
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
            const std::array<float, 3> middle{0.5f * (lo[0] + hi[0]), 0.5f * (lo[1] + hi[1]), 0.5f * (lo[2] + hi[2])};

            ac::Kn5::Node base;
            base.kind = ac::Kn5::Node::Mesh;
            base.name = n.name;
            base.active = taken[i];
            base.casts_shadows = n.casts_shadows, base.visible = n.visible, base.transparent = n.transparent;
            base.renderable = n.renderable;
            base.material = first_material + n.material;
            base.layer = n.layer, base.lod_in = n.lod_in, base.lod_out = n.lod_out;
            const bool whole = (drawn && n.lod_out <= 0) || n.kind == ac::Kn5::Node::SkinnedMesh;
            const u32 mesh_number = u32(next_mesh++);
            built.triangles += idx.size() / 3;
            if (physical) built.physical_triangles += idx.size() / 3;

            // Each triangle to the square under its middle; each square's triangles a piece of their own vertices.
            std::map<std::pair<int, int>, std::vector<u32>> by_square;
            for (size_t k = 0; k + 2 < idx.size(); k += 3) {
                std::pair<int, int> sq = whole_key;
                if (!whole) {
                    const float* a = verts[idx[k]].pos;
                    const float* b = verts[idx[k + 1]].pos;
                    const float* c = verts[idx[k + 2]].pos;
                    sq = {int(std::floor((a[0] + b[0] + c[0]) / (3 * cell))), int(std::floor((a[2] + b[2] + c[2]) / (3 * cell)))};
                }
                by_square[sq].push_back(u32(k));
            }
            whole ? ++built.whole : ++built.meshes;
            for (const auto& [sq, tris] : by_square) {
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
                Gathered& g = gathered[sq];
                g.pieces.push_back(std::move(piece));
                g.middles.push_back(middle);
                g.meshes.push_back(mesh_number);
            }
        }
        // The squares written, with their boxes and reaches.
        for (auto& [sq, g] : gathered) {
            TrackPack::Cell c;
            c.source = source;
            c.whole = sq == whole_key;
            c.x = c.whole ? 0 : sq.first, c.z = c.whole ? 0 : sq.second;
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
                const bool phys = !p.name.empty() && std::isdigit(static_cast<unsigned char>(p.name[0]));
                c.physical += phys;
                if (p.visible && p.renderable && p.active) c.reach = std::max(c.reach, p.lod_out);
                c.triangles += u32(p.indices.size() / 3);
            }
            c.pieces = u32(g.pieces.size());
            c.pictures.assign(used.begin(), used.end());
            built.pieces += c.pieces;
            const Bytes b = cell_bytes(g);
            c.offset = at, c.size = b.size();
            put(b.data(), b.size());
            cells.push_back(c);
        }
        done += bytes->size();
        if (progress) progress(done, all);
    }

    // The directory, then its place in the header.
    Out d;
    d.f32(cell);
    d.u32_(u32(sources.size()));
    for (const auto& s : sources) d.str(s.file), d.u64_(s.size), d.u64_(s.print);
    d.u32_(u32(pictures.size()));
    for (const auto& p : pictures) d.str(p.name), d.u64_(p.offset), d.u64_(p.size);
    ac::write_kn5_materials(materials, d.b);
    d.u32_(u32(places.size()));
    for (const auto& p : places) {
        d.u32_(p.source), d.str(p.place.name);
        for (float f : p.place.matrix) d.f32(f);
    }
    d.u32_(u32(cells.size()));
    for (const auto& c : cells) {
        d.u32_(c.source), d.u8_(c.whole), d.u32_(u32(c.x)), d.u32_(u32(c.z));
        for (float f : c.lo) d.f32(f);
        for (float f : c.hi) d.f32(f);
        for (float f : c.seen_lo) d.f32(f);
        for (float f : c.seen_hi) d.f32(f);
        d.u32_(u32(c.pictures.size()));
        for (u32 q : c.pictures) d.u32_(q);
        d.f32(c.reach), d.u32_(c.pieces), d.u32_(c.physical), d.u32_(c.triangles), d.u64_(c.offset), d.u64_(c.size);
    }
    const u64 directory = at;
    put(d.b.data(), d.b.size());
    Out where;
    where.u64_(directory);
    if (!seek(out, 16) || std::fwrite(where.b.data(), 1, 8, out) != 8) {
        std::fclose(out);
        throw std::runtime_error("cannot write " + part);
    }
    if (std::fclose(out) != 0) throw std::runtime_error("cannot write " + part);
    std::error_code ec;
    fs::rename(part, path, ec);
    if (ec) throw std::runtime_error("cannot put " + part + " in place: " + ec.message());

    built.sources = sources.size(), built.pictures = pictures.size(), built.materials = materials.size();
    built.cells = cells.size(), built.bytes = at;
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
    if (const u32 v = h.u32_(); v != kVersion) return fail("a track pack of version " + std::to_string(v) + ", not " + std::to_string(kVersion));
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
            p->cells_.push_back(c);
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

Bytes TrackPack::read_picture(size_t picture) const { return read(pictures_.at(picture).offset, pictures_.at(picture).size); }

TrackPack::CellModel TrackPack::read_cell(size_t index, bool with_pictures) const {
    const Cell& c = cells_.at(index);
    const Bytes b = read(c.offset, c.size);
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
