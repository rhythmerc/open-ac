// Temporal antialiasing's steadiness (temporal.frag and temporal_upscale.frag with STEADY; render/temporal.h): a second
// history beside the colors, of the target's size, reprojected with them (RGBA8):
//   r, g: the luma of the last frame and of the one before (display space);
//   b:    the pixel's lock (a thin feature's), halved (0..2);
//   a:    how settled the pixel's history is (0: just revealed; a third more each frame, to 1).
// After the upscaler of AMD's FidelityFX Super Resolution 3.1 (MIT; THIRD-PARTY-NOTICES.md), its methods and constants:
// - a pixel whose luma flickers (more like the frame before last than the last, on the same side of both) keeps its history
//   where the clamp would take it away, while it is settled and moves slowly (its luma instability);
// - so does a thin feature: a luma ridge a pixel wide among its 3 x 3 (none of its four 2 x 2 corners alike), locked while it
//   lasts, unlocked by a change in the light (its locks);
// - and a pixel just revealed counts the new frame in full, its samples gathered wider and its colors' box tight, until it has
//   settled (its accumulation).
// The includer has u_steady and `steady`, `steady_more` as temporal.frag has them.

// The lock's most, and what it must pass to count (two detections at least).
const mediump float kLockMax = 2.0, kLockThreshold = 1.0;
// A pixel moving this many pixels of a 3840 x 2160 picture a frame, or more, takes neither lock nor flicker into account.
const float kSlow4k = 20.0;

struct Steady {
    mediump vec4 last;      // the second history where the pixel was (or as revealed)
    mediump float settled;  // this frame's (0..1)
    bool revealed;          // the color history not used here
    mediump float keep;     // how much of the history the clamp leaves where it would move it (0..1)
};

// A thin feature's strength from the 3 x 3 lumas around (l[0] the middle; then by rows, top left first, skipping it): FSR's
// thin feature confidence.
mediump float thin_feature(mediump float l[9]) {
    mediump float lo = l[0], hi = l[0];
    for (int i = 1; i < 9; ++i) lo = min(lo, l[i]), hi = max(hi, l[i]);
    if (hi - lo < 1e-4) return 0.0;
    // Neighbors whose luma is like the middle's (bit i), and the range of those that are not.
    uint alike = 1u;
    mediump float other_lo = 2.0, other_hi = -1.0;
    for (int i = 1; i < 9; ++i) {
        if (abs(l[i] - l[0]) / (hi - lo) < 0.9) {
            alike |= 1u << uint(i);
        } else {
            other_lo = min(other_lo, l[i]), other_hi = max(other_hi, l[i]);
        }
    }
    if (!(l[0] > other_hi || l[0] < other_lo)) return 0.0; // not a ridge
    // 1 2 3 / 4 0 5 / 6 7 8: a 2 x 2 corner all alike is a surface, not a line.
    const uint corners[4] = uint[4](0x17u, 0x2Du, 0xD1u, 0x1A1u);
    for (int i = 0; i < 4; ++i)
        if ((alike & corners[i]) == corners[i]) return 0.0;
    return 1.0 - lo / max(hi, 1e-4);
}

// The second history at `was` (uv of the last frame's target), `used`: the color history is used there (on screen, of a kind
// seen here). `luma`: this frame's at the pixel. `fast`: the pixel's motion in pixels of a 3840 x 2160 picture a frame.
Steady steady_begin(vec2 was, bool used, mediump float luma, float fast) {
    Steady s;
    s.last = vec4(luma, luma, 0.0, 0.0);
    if (used && steady_more.x > 0.5) s.last = textureLod(u_steady, vec3(was * (HISTORY_SIZE * HISTORY_TEXEL), float(v_layer)), 0.0);
    s.last.b *= kLockMax;
    // (A change in the light settles everything again; a revealed pixel starts below nothing: two frames at none.)
    mediump float settled = used ? mix(s.last.a, 0.0, steady.w) : 0.0;
    settled *= float(settled > 0.01);
    s.last.a = settled;
    s.settled = settled;
    s.revealed = !used;
    // The lock: none where revealed; less by a change in the light; a little less every frame (over the jitter's places).
    mediump float lock = used ? s.last.b : 0.0;
    lock = max(0.0, lock - steady.w * kLockMax);
    lock = max(0.0, lock - steady_more.z * (1.0 - steady.w));
    s.last.b = lock;
    // The flicker: only where settled; against the last frame and the one before.
    mediump float flicker = 0.0;
    if (steady.x > 0.5 && settled > 0.9) {
        const mediump float d0 = luma - s.last.r;
        const mediump float alike0 = min(luma, s.last.r) / max(max(luma, s.last.r), 1e-4);
        mediump float most = alike0;
        if (alike0 < 1.0 && sign(luma - s.last.g) == sign(d0))
            most = max(most, min(luma, s.last.g) / max(max(luma, s.last.g), 1e-4));
        flicker = float(most > alike0) * (1.0 - clamp(fast / kSlow4k, 0.0, 1.0)) * (1.0 - steady.w);
    }
    const mediump float locked = steady.y > 0.5 ? clamp(lock - kLockThreshold, 0.0, 1.0) * (kLockMax - kLockThreshold) : 0.0;
    s.keep = clamp(max(flicker, locked) * settled, 0.0, 1.0);
    return s;
}

// The history brought within the colors around (`fitted`, from `held`): as much of where it was kept as steadiness asks.
mediump vec3 steady_keep(Steady s, mediump vec3 held, mediump vec3 fitted) { return mix(fitted, held, s.keep); }

// The second history to write: this frame's luma shifted in, the lock with a new thin feature's strength added (`thin`, of
// the frame's sample nearest the pixel, counted by how near: `near`), settled a third more.
mediump vec4 steady_end(Steady s, mediump float luma, mediump float thin, mediump float near) {
    mediump float lock = s.last.b;
    if (steady.y > 0.5) lock = min(lock + thin * near, kLockMax);
    return vec4(luma, s.last.r, lock / kLockMax, s.revealed ? 0.0 : clamp(s.settled + 1.0 / 3.0, 0.0, 1.0));
}
