#pragma once
// Temporal antialiasing: each frame drawn a part of a pixel off the last (its jitter), and blended into the frames
// before it, each pixel's history taken from where it was (ForwardRenderer::draw_motion). An experiment, made for a
// mobile GPU drawing in tiles:
// - The frame is drawn (and its samples resolved on the tile) into a texture of this class's (color()), and one pass over
//   it writes the target and the next frame's history together.
// - The moving items (the car, its cabin and mirrors: about half of what a driver sees) are left out: drawn without the
//   jitter, their pixels are the new frame's after one look. The frame says which pixels are theirs in its alpha (nothing
//   else uses it).
// - No motion at the frame's own size: space warp's small picture of it (about a fifth of the frame a side), each texel
//   with its depth. Where a texel holds two surfaces (a fence and what is behind it), a pixel takes the one whose history
//   is more like the new frame.
// - The history is kept within the colours around the pixel in the new frame (their mean, `clamp` standard deviations
//   either way, over five pixels): not looked up where they are all but the same (the sky), and not used where it was a
//   moving item's (the road coming out from behind a mirror). It holds display-space colours in 10 bits, with the kind
//   in its alpha.
//
// The target and the history may be larger than the frame (color()'s `out_w`): each of their pixels then takes the samples the
// jitter put near it, over 16 places or more within the frame's pixel, and what the frames hold between them shows. That needs
// the jitter over the whole pixel (spread 1) and the pictures read sharper (enlarged_bias). The moving items are only enlarged.
//
// A frame: color(), jittered() views, the frame drawn with them into it (with ForwardRenderer::mark_moving), the motion
// drawn with the views as they are, resolve().

#include "openac/render/forward.h"

#include <algorithm>

namespace openac::render {

struct TemporalOptions {
    float blend = 0.3f; // the new frame's share (the history's: the rest)
    float clamp = 1.25f; // how far from the new frame's colours the history may be, standard deviations
    float spread = 0.5f; // the jitter's reach, of a pixel (1: the whole pixel; its samples cover part of it already)
    float texture_bias = 0;     // the pictures' mip levels while it is on (ForwardRenderer::mark_moving)
    bool sharp = true;  // the history read with a Catmull-Rom filter (five looks), else bilinear (one: blurs as it moves)
    bool moving = false; // the moving items too (the car: its cabin and outline, which without MSAA nothing else smooths),
                         // all but its mirrors' glass
    bool mirrors = true; // the mirrors' pictures too (Mirror::temporal)
    // Enlarging (a target larger than the frame), each a comparison from the literature (docs/PLAN.md, "Temporal upscaling"):
    float share_speed = 0; // where the picture moves this many target pixels a frame, the new frame counts its whole share in
                           // every pixel, not only beside its nearest sample (slower, in step; 0: by that sample alone)
    float box_falloff = 0; // the colours the history is kept within: each of the five samples counting exp(-box_falloff d^2)
                           // by its distance d from the pixel, frame pixels (0: all alike)
    bool clip = false;     // the history brought towards their mean until within them (else luma and chromas clamped each alone)
    // After the upscaler of AMD's FidelityFX Super Resolution 3.1, each a comparison (docs/PLAN.md, "Temporal upscaling"):
    float sharpen = 0;         // the target sharpened from the history (temporal_sharpen.frag), at its strongest (0..1): with
                               // sharpen_by_size, reached where the target is 1.5 times the frame a side, none at the frame's own
                               // size; else at every size (sharpen_strength)
    bool sharpen_by_size = true;
    bool keep_flicker = false; // where a pixel's luma flickers, the history kept past the clamp (temporal_steady.glsl)
    bool lock_thin = false;    // so too where a thin feature has been seen, while it lasts (its locks)
    bool settle = false;       // a pixel just revealed: the new frame in full, gathered wider, the clamp tight, until settled
    bool steady() const { return keep_flicker || lock_thin || settle; } // (the second history: temporal_steady.glsl)
};

// A picture meant for w x h, drawn at `scale` times that a side: what is drawn, and what is shown.
struct FrameSize {
    int w = 0, h = 0;             // drawn
    int shown_w = 0, shown_h = 0; // the target's: no smaller than w x h
    bool enlarged() const { return shown_w != w || shown_h != h; }
    bool operator==(const FrameSize&) const = default;
};
// `share` of each side of both, even numbers (1: as it is). `upscale`: of what is drawn alone, what is shown kept whole (with
// temporal antialiasing, which enlarges the part to it).
FrameSize part_of(const FrameSize& whole, float share, bool upscale = false);
// Limits the next render pass begun on `cmd` to its targets' top left w x h. False where this build or the device cannot.
bool render_part(SDL_GPUCommandBuffer* cmd, int w, int h);

class TemporalAA {
public:
    // `color`: the format of the targets resolve() writes, and of color(); `srgb`: it encodes sRGB itself; `views`: 2 for
    // a headset's eyes in one multiview pass.
    TemporalAA(gr::GpuContext& ctx, SDL_GPUTextureFormat color, bool srgb, int views);
    ~TemporalAA();
    TemporalAA(const TemporalAA&) = delete;
    TemporalAA& operator=(const TemporalAA&) = delete;
    bool valid() const { return pipeline_[0][0] && pipeline_[1][0] && linear_ && point_; }

    // The next frame's views, w x h pixels each, moved by its part of a pixel.
    Views jittered(const Views& views, int w, int h, const TemporalOptions& options);
    // What the frame is drawn into: w x h, a layer a view. Null when it cannot be made. A new size starts again.
    // `out_w` x `out_h`: the target's size and the history's (0: the frame's; else no smaller).
    SDL_GPUTexture* color(int w, int h, int out_w = 0, int out_h = 0);
    // This frame fills only the top left of color() and of the target: `part` of each side (after color(), each frame; it is
    // all of them again with the next color()). The history carries over from one size to another.
    void use_part(const FrameSize& part);
    // There is a last frame to blend into (else resolve() needs no motion).
    bool has_history() const { return history_valid_; }
    // The history is of no use any more (a camera cut, a new scene, frames drawn without this).
    void restart() { history_valid_ = false; }
    // The light changed at once by `amount` (0..1: lightning, the headlamps switched): the next resolve() settles every pixel
    // again and unlocks its thin features (TemporalOptions::steady()).
    void light_changed(float amount) { light_change_ = std::max(light_change_, std::clamp(amount, 0.0f, 1.0f)); }
    // color() blended into the history and written to `target` (out_w x out_h as color()'s). `motion`: ForwardRenderer::
    // motion_texture() of this frame (may be null without history); `views`, `last_views`: this frame's and the last's,
    // without their jitter.
    bool resolve(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* motion, const Views& views, const Views& last_views,
                 SDL_GPUTexture* target, const TemporalOptions& options);

private:
    gr::GpuContext& ctx_;
    SDL_GPUTextureFormat format_, history_format_;
    bool srgb_;
    int views_;
    // A target of the frame's size, a larger one; each plain, with the second history (1), writing the history alone (2), both.
    SDL_GPUGraphicsPipeline* pipeline_[2][4] = {};
    SDL_GPUGraphicsPipeline* sharpen_ = nullptr; // temporal_sharpen.frag
    SDL_GPUSampler* linear_ = nullptr;
    SDL_GPUSampler* point_ = nullptr;
    SDL_GPUTexture* color_ = nullptr;
    SDL_GPUTexture* history_[2] = {}; // the last frame's and this one's, in turn
    SDL_GPUTexture* steady_[2] = {};  // the second history's, as history_ (made when first asked for)
    bool steady_valid_ = false;       // steady_[last_] holds the last frame's
    float light_change_ = 0;          // light_changed() since the last resolve()
    SDL_GPUTexture* still_ = nullptr; // 1 x 1, bound as the motion when there is none
    int w_ = 0, h_ = 0, out_w_ = 0, out_h_ = 0;
    int part_w_ = 0, part_h_ = 0, part_out_w_ = 0, part_out_h_ = 0; // this frame's part of them (use_part)
    int last_out_w_ = 0, last_out_h_ = 0;                           // the last frame's of the history
    int last_ = 0; // history_'s last frame
    bool history_valid_ = false;
    unsigned step_ = 0;
    float jitter_[2] = {}; // this frame's, pixels (x right, y up)
    bool enlarges() const { return part_out_w_ != part_w_ || part_out_h_ != part_h_; } // (this frame's part)
    bool make_steady();
    void release_targets();
};

// Below 1, `temporal` antialiasing enlarges the frame to w x h again; without it, and above 1, the frame is shown as large as
// it is drawn. Neither side is more than `most_w` x `most_h`, the shape kept.
FrameSize frame_size(int w, int h, float scale, bool temporal, int most_w, int most_h);
// TemporalOptions::texture_bias of a frame drawn `w` wide and shown `shown_w`: `bias`, or when enlarged what the target's
// size asks for and a little more, at least a level.
float enlarged_bias(float bias, int w, int shown_w);
// TemporalOptions::sharpen's strength for a frame drawn `w` wide and shown `shown_w`: `by_size`, none at its own size and all of
// it from 1.5 times; else all of it at any size.
float sharpen_strength(float sharpen, int w, int shown_w, bool by_size = true);
// The jitter's places for it: 8, or when enlarged about 8 for each pixel of the target (16 to 128).
unsigned temporal_places(int w, int shown_w);
// The n-th of the jitter's `places` within a pixel (-0.5..0.5 each way; Halton's sequence in 2 and 3).
void temporal_jitter(unsigned n, float& x, float& y, unsigned places = 8);
// `views` moved by (x, y) of a pixel (x right, y up), of pictures of w x h.
Views moved_by(const Views& views, int w, int h, float x, float y);
// The new frame's share this frame, of options.blend: a frame drawn far off the pixel's middle (by x, y) counts less, one
// near it more.
float temporal_share(const TemporalOptions& options, float x, float y);
// Clip space this frame -> clip space the last for what stands still in the world, at any depth.
gr::Mat4 still_reprojection(const gr::Mat4& view_proj, const gr::Vec3& eye, const gr::Mat4& last_view_proj);
// Clip space this frame -> clip space the last for what is infinitely far (the sky: only the eyes' turn moves it), for
// any depth; worked out with each view's eye at the origin.
gr::Mat4 far_reprojection(const gr::Mat4& view_proj, const gr::Vec3& eye, const gr::Mat4& last_view_proj, const gr::Vec3& last_eye);

} // namespace openac::render
