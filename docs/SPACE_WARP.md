# Steadier space warp: motion vectors for a cockpit at speed

*Draft.* How open-ac shapes the motion vectors it gives Meta's Application SpaceWarp (AppSW) on the Quest 3, so that
the frames the headset makes between ours keep the car's own edges and details solid at racing speeds. Everything here
was measured in open-ac or seen on the headset; where the runtime's behavior is our reading of what it does, it says
so.

## The setting

A driving simulator in a headset puts two very different kinds of motion side by side on the screen. The car's cabin
(dashboard, pillars, mirrors, steering wheel) rides with the eyes and barely moves in the picture; the world outside
streams past, fastest at the sides. A door mirror sits about a meter from the eyes, with the roadside a few meters beyond it.

With AppSW the app draws 36 frames a second and the runtime makes the frame between each pair, for 72 on the display.
For each frame the app also draws each pixel's motion since the last frame and its depth, and the runtime moves the
last picture along that motion to make the frame between. On the Quest 3 the motion and depth pictures are 420x440 an
eye (the size the runtime recommends; Meta's notes say larger ones gain nothing), against eye pictures of 2184x2288:
one motion texel covers about five pixels each way.

The numbers that matter, measured with the Abarth 500 at the Nordschleife with the head turned 40 degrees toward the
right mirror, in motion texels per frame at 36 a second:

| Speed | Scenery beside the mirror | Road ahead, above the dashboard |
|---|---|---|
| 100 km/h | 10 | 1.1 |
| 150 km/h | 15 | 1.0 |
| 200 km/h | 19 | 0.8 |

The scenery next to the mirror moves ten to twenty texels a frame; the road straight ahead hardly moves at all.

## The artifact

At speed, the edges of the near objects bend in the in-between frames. On the headset the mirror's outline itself
distorts, rather than the scenery around it: the side where the scenery moves away pulls the mirror's edge outward,
and the side where it moves toward the mirror pushes into the glass. The runtime's motion overlay
(`debug.oculus.MVOverlay`) shows the scenery's motion reaching into the mirror in straight-edged triangles, farther
the faster the car goes.

Our reading: the runtime warps over a coarse grid at the motion picture's resolution, interpolating the motion
between its points, so any triangle that spans a mirror texel and a scenery texel stretches or folds the mirror pixels
inside it. Correct motion vectors at the outline are not enough; at one texel to five pixels, the outline itself sits
inside the interpolation.

## Measuring it

Judging this by eye in the headset is hard, so open-ac draws the same motion pass on the desktop
(`--shot-motion <png>`, the shot's frame) and we measured it:

- **The headset's scale.** A window and field of view that make a desktop motion texel the angular size of the
  headset's (420 texels across; 1680x1360 at 81 degrees high), and the speed scaled by 60/36, so that one desktop frame
  at 1/60 s moves the scenery as far in texels as a headset frame at 1/36 s.
- **What lands where.** The cabin is the texels with no motion; each other texel is moved half its motion (the frame
  between) and counted if it lands inside the cabin, and how deep. The runtime's warp is not documented in this
  detail, so both ways of moving it are counted: pushed forward along its motion, and fetched from half its motion
  back.
- **The rule's own check.** Each texel's expected treatment under the rule below, against what the shader did.

## Steady edges

The idea is to let a near thing's motion (and depth) reach past its outline over what lies beside it (now: one
side of any edge in depth, the slower; see [The slower side](#the-slower-side)), so the warp's
interpolation happens out in the scenery instead of across the near thing's edge. The scenery at the seam is then
moved with the near thing for a few texels: it updates at 36 a second there rather than 72. That is the cost, and the
rules below are about spending it only where it buys something.

**A fixed margin is not enough, and too much.** A one-texel margin around every near edge solved the mirror at medium
speeds on the headset. At high speed the mirror bent again; four texels held it, but applied to every edge it made
distant motion visibly less smooth.

**Only near things reach** (the first rule; `--warp-near-only` now). A texel could only be taken over by something
within 3 m of the eyes (reversed depth: `near_plane / 3 m`). That kept the margin to the cabin's own edges and left the
world's edges against each other alone, which restored the distant motion. It is wrong at a barrier beside the car:
see [The slower side](#the-slower-side).

**As far as the motions differ.** With every near edge held four texels, the road just above the dashboard, where it
hardly moves on the screen, visibly updated at half rate. The margin a near thing needs grows with how fast what is
behind it moves relative to it, so the reach is proportional to their difference:

```
a candidate t reaches texel p when  distance(p, t) <= min(Margin, Reach * |motion(t) - motion(p)|)
```

with the distance in texels (the larger of across and down) and the motion in texels per frame. Both sides of the
mirror bend without it, so it reaches both ways, not only on the side the scenery moves toward.

**Only over what is well behind it.** Turning the steering wheel, the gauges seen through its spokes distorted: the
rim, a near thing moving over the gauges, another near thing, carried the gauges' detail along with the spokes. A near
thing now reaches only over what is at least 1.5 times as far as it is (the gauges sit only a little behind the rim;
the road and the scenery beside the mirror sit many times farther). Where both sides are sharp detail, the
warp's own sharing of the seam is the lesser artifact.

The chosen candidate is the nearest one that reaches (now the slowest); the texel takes its motion and its depth.

### Two passes, and how to pick in the first

A search over the full (2 Margin + 1)² window is exact but costs 81 reads a texel at Margin 4 and 289 at 8. Open-ac
splits it: across, then down, each at the runtime's size. The first pass leaves one candidate for each texel's row and
how far across it was; the second looks up and down at those.

What the first pass keeps matters. Keeping the nearest near thing in the row (by depth alone) loses good candidates:
with Margin 8 around the Abarth's mirror, the door frame (nearer than the mirror, up to eight texels away) was kept,
then rejected for being too far, and the mirror two texels away was never seen. The shader agreed with the rule on
only 70 to 78% of texels there, and Margin 8 held *less* than Margin 4. The first pass now judges each candidate as the
second would, with the row's own texel standing in for the texel being decided, and falls back to the row texel
itself when it is a near thing (what the rows above and below may need). Agreement went to 98 to 100%.

With the slower side reaching ([The slower side](#the-slower-side)), neither pass looks farther than anything could reach
from (`reach_of` in `motion_edges.frag`). What takes a texel over moves slower against the car than the texel does, so the two
move apart by less than twice the texel's own speed and what the car's motion itself differs by between them
(`render::carried_spread`, one number an eye a frame: none with the head still in the car). The cabin, the sky and the
road far ahead then look at nothing: with the head still, 88 to 89% of the texels at 160 and 180 km/h, and at most 6 to 7
reads a texel where there were 53. The motion that comes out is the same, bit for bit, in all seven places and head
movements compared.

### Results

With Reach 0.4 and Margin 4, at the three speeds (texels landing inside the cabin when pushed along half their motion;
deepest in parentheses):

| Speed | Off | Reach 0.2 | Reach 0.3 | Reach 0.4 | Reach 0.6 |
|---|---|---|---|---|---|
| 100 km/h | 75 (4.5) | 25 (2.3) | 4 (1.5) | 0 | 0 |
| 150 km/h | 113 (7.6) | 31 (4.0) | 3 (2.3) | 0 | 0 |
| 200 km/h | 156 (8.7) | 29 (5.8) | 0 | 0 | 0 |

Fetched from half their motion back instead, 28, 76 and 140 texels still reach into the mirror at Reach 0.4, all
from beyond Margin 4 (the scenery moves 7 to 10 texels in half a frame at 150 to 200 km/h); Margin 8 brings that to 7,
24 and 56. Above the dashboard, Reach 0.4 holds the road a median of one texel high (at most six at 200 km/h), and
Reach 1.0 two (at most eight). On the headset, Reach 0.4 with Margin 4 held the mirrors and left no visible band above
the dashboard; Margin 8 is the next thing to try there.

### A limit beside an open car

Driven in the Ferrari 312/67 at speed, black triangles stood out of the mirrors and tires at both sides. From its low,
open seat the road beside the car moves up to 60 texels a frame (250 km/h, the head turned 30 degrees; the true frame
between from a run at half the speed), where the Abarth's mirror had 19 beside it. Warped on the motion picture's own
grid, Margin 4 holds the outlines and leaves a wide smear of stretched road behind the mirror. Warped on a grid of every
eighth texel, the margin falls between the grid's points and the mirror's black rim is pulled out into the triangles
seen on the headset: the runtime's grid seems to be coarser than its motion picture (not documented).

A wider margin only moves the seam (Margin 8 scored worse). So the scenery is moved no farther than Limit texels a frame past
the car (`--warp-limit`, 12): its motion less the motion that point would have if the car carried it, cut to that
length. The head's own movement stays whole, and scenery slower than that (what is ahead, the treeline) is not touched.
The road right beside the car then falls short of its place in the in-between frames, which at that speed is a blur
of texture either way. It is applied in the second pass, from each texel's depth, so temporal antialiasing, which reads the first
picture, keeps the true motion.

| Ferrari, RMS error beside the cabin | The grid of every texel | Of every eighth |
|---|---|---|
| No limit | 28.4 | 32.8 |
| 16 | 28.0 | 29.0 |
| 12 | 28.3 | 28.9 |
| 8 | 28.5 | 28.8 |

It costs accuracy where fast scenery has shapes: beside the X-Bow at 200 km/h (a striped kerb) the error goes from 34 to 37.

### The slower side

On the Shutoko Revival Project's elevated roads, a low concrete barrier runs beside the car, 2 to 3 m from the eyes.
In the warped frames, the buildings just above it were badly bent. The barrier counted as a near thing, so its
motion reached over the scenery above it. That motion was up to 47 texels a frame along the road, against about one
for the buildings. A flown camera beside a barrier past Daishi PA at 20 m/s on the desktop (about 43 km/h at the
headset's 36 frames a second; the true frame between from a run at half the speed) showed it on a grid of every eighth
texel. The lower rows of windows were sheared into slanted bands.

At the mirror, the side that keeps its place is the mirror, which the car carries. At the barrier it is the scenery.
In both, the side that moves slower is the one whose shape shows: the barrier slides along its own top edge, so moving
that edge with the scenery's motion leaves the barrier's outline where it was. So the rule is now: across an edge in
depth of at least 1.5 times (either side nearer), **the side moving slower, against what the car carries, reaches
over the other**, as far as Reach and Margin allow. Both passes judge by that speed: the first keeps the slowest
candidate in the row that reaches, and passes on its speed with its distance.

| RMS error, grid of every eighth texel | Scenery above the barrier | The barrier's top |
|---|---|---|
| Not moved | 13.0 | 16.1 |
| Near things only | 20.6 | 21.3 |
| The slower side | 6.1 | 17.5 |

In the car, the cabin is carried and is the slower side, as before. Beside the Abarth's mirror at 150 km/h and the
Ferrari 312/67's at 250 km/h (head turned 30 degrees), the two rules' motion differs on 0.1 and 0.3% of texels, none
of them within 14 px of the cabin's outline, and the error there is the same.

## The rest of the motion picture

**Blended meshes.** Glass is blended, and one motion and depth a pixel means a blended mesh either takes the pixel or
leaves it to what is behind. Leaving all of them out let the details printed on glass bend with the scenery behind
them: the dotted band along a windshield's edges, the M4's head-up display. Taking all of them in froze the scenery
seen through the Abarth's side windows (alpha 0.5 to 0.7 in their picture). A blended mesh now counts only where it
shows something of its own:

- past its own alpha threshold, where the material has one (a windshield drawn with a cutoff: what is drawn is the
  band), 0.5 at least: the Abarth Assetto Corse's windshield has a threshold of 0.05, which its dust (0.13) passes, and
  all that is seen through it was held with the car;
- else where its picture hides more than it shows (alpha 0.6), or where its alpha, or its brightness times its alpha, differs by
  0.25 or more within the motion texel (nine looks over the texel, each a third of its size).

Even glass, tinted up to that, has no detail and stays out; figures, dots and markings are in. The 0.6 was 0.9 until the
X-Bow: its smoked deflector (0.68 all over) took the motion of the road behind it, and its outline broke up at speed.
The banners across the top of many GT cars' windshields (0.83) are steady with it too. Of the 171 stock cars looked through, the
other large panes between 0.6 and 0.9 are lamps, and the outside of windows (the Gallardo's: 0.7).

**Seen from their front only.** The motion is drawn with back faces culled, as the picture is. Without it the outside of
a car's windows counted from the seat, where the picture does not show it.

**Spinning wheels.** A wheel's and a brake disc's turning is left out of their motion: they move with the car as if
their turn held still. A fast turn's motion points any way, and with it the Tatuus's open wheels broke apart in the
in-between frames.

**The steering wheel** moves with its turn. Its rim moves two to five texels a frame in a mild turn (a quarter of the lock
a second), right beside a dashboard that stands still and is too near for steady edges (the 1.5 above), and the two bend
into each other. With the turn left out, as the wheels' is, both keep their shape, but the steering wheel then turns 36 times a
second: tried on the headset (2026-12-08) and the worse of the two.

**The sky.** The sky is not drawn into the motion pass: its pixels have no motion and the far depth. With the head
turning, the treeline drags against the sky in the in-between frames; giving the sky the eyes' own turn as its motion
is open.

**Camera cuts.** When the car is put back on its place, the eyes are somewhere else from one frame to the next, and
motion across that jump makes in-between frames of nothing in particular. Meta's guide to space warp has an app turn
the runtime's frame making off for such a frame; a frame without the space warp layer is shown as it is (as at the
full frame rate). The frame after a reset goes without its motion and depth (`HeadsetScene::cut`,
`Drive::resets`), and its views and meshes' places become the last ones the next frame's motion is from
(`ForwardRenderer::restart_motion`), so that frame's motion is that since the cut.

## The world drawn once, between the eyes

Drawing the motion pass for both eyes bins every triangle of the scene twice, and on the Quest's Adreno binning goes at
about a triangle a clock a view whatever the vertices weigh: with a grid of ten cars at night in the rain (0.91M
triangles), binning was 3.15 ms of the pass's 4.8. Halving the bytes read (positions alone, 16-bit indices) did not
change it; one view instead of two took it to 1.85 ms.

So the world's motion and depth are drawn once (`ForwardRenderer::draw_motion_centre`, `--motion-centre on|off`, on by
default), into a picture of their own: a view as the first eye's, moved to the middle of the two, its sides opened
by what half the eyes' distance apart shows of a thing 0.8 m away (and a margin), at the eyes' texels a degree. The
car the eyes sit in is too near for that, and is still drawn into each eye's motion, first: the rest is
then worked out only where the car is not.

Each eye's texel then follows its own line of sight through the centre's picture (`ForwardRenderer::reproject_motion`,
`motion_from_centre.frag`): from 0.8 m out to the far distance, a step a texel of the centre's picture (seven or so at
the motion's size), it takes the first point where the centre shows something at or nearer than the line, and about as
near where the line is at that thing's depth exactly, and goes on past things much nearer than the step before (in
front of the line, which passes behind them). Its point, moved back by the centre's own motion there, gives the
eye's motion now and before. Where the line meets nothing, it takes the farthest thing it passed (what the centre does
not see behind something in front of it), unless its own end shows sky; then it is sky.

On the desktop, at 256x208 against both eyes drawn whole: motion within 0.015 texels at the median, 0.1 at the
99th percentile; about 200 texels of the 53,000 an eye differ between sky and something, single texels both ways along the
skyline. On the Quest (fixed eyes, the grid above), the motion part went from 5.54 ms to 3.87: the centre's picture
2.5 ms (binning 1.68), each eye's from it with the car drawn in 1.57 (binning the car 0.62).

Its matrices are taken about the eyes' middle, not the world's: 8 km from a map's middle (the Shutoko Revival Project
at Shibaura) 32-bit floats inverted the world's own too loosely, and a texel in ten was off by over 0.1 texels (half an
eye's pixel) of the motion drawn for each eye; now by 0.017. Nearer the middle of a track it made no difference.

## Far foliage left out of the motion

`--motion-foliage <m>` (`ForwardRenderer::set_motion_cutout_reach`; off by default, to try in the headset): the world's
alpha-tested meshes (foliage's cards; not the cars') farther than that from the eyes are left out of the motion pass,
and their pixels take the motion and depth of what is behind them, the ground they stand on. Foliage is half a busy
track's triangles, binned again by the motion pass. Pacific Coast on the Quest (eyes 1.0, made levels with the foliage
thinned): the motion pass 7.3 and 6.5 ms at two busy places, 5.3 and 4.7 ms past 30 m, 5.5 and 4.3 ms past 80 m.
Whether the in-between frames show it (a bush's top moved as the slope behind it) is for the headset.

## Half rate without space warp, and space warp from the head alone

Two other ways to draw half the frames, to compare with space warp where its bends show (fine detail, such as the
Shutoko Revival Project's), in the panel's Display page, Frames:

- **Half, timewarp** (`--half-rate`, `xr::Settings::half_rate`): each refresh in two sends the last frame's layers again
  (`Session::begin_frame`), and the next frame is drawn meanwhile for the refresh after it, which `end_frame` waits for
  and sends it to. `xrWaitFrame` paces the frames evenly at half the refresh, a frame has two refreshes on the CPU and
  the GPU as with space warp, and the compositor turns the repeat to where the head is then. (Drawn after the repeat,
  for its own refresh, a frame had one refresh, and missed where space warp's did not.) The poses are predicted a
  refresh further ahead than at the full rate. Nothing bends; what moves past the
  car shows twice at speed. The compositor moves it with the head's position too only with the headset's own
  Settings, Experimental, Positional time warp (Horizon OS v83, from the two eyes' pictures, not the app's depth),
  which the app can neither turn on nor read. Meta documents no swap interval for OpenXR (VrApi had one); a frame
  that simply misses is shown again with rotation alone, and frames that miss now and then judder. Qualyx runs this
  way at 36/72 and asks for the same setting.
- **Head only** (`--warp-head-only`, under Half, space warp): space warp's vectors all zero, its depth kept (the
  steady-edges pass with what the car carries the identity and a limit of 1e-4 texels). The runtime then makes the
  frames between from the head's motion and the depth alone, as Meta's own advice for things that should not be
  carried on has it; the scenery passing the car shows twice at speed, as with timewarp, but the head's movement is
  made from the app's own depth.

Dynamic resolution and the late-frame count take a frame's budget as two refreshes in either
(`Session::refreshes_per_frame`). Dynamic resolution forgets what it learned (`DynamicResolution::restart`), all but
the size, when frames are shown another way: space warp or half rate turned on or off, or another refresh rate (another
budget); the frames missed in the second after are the change's own, not taken for a full GPU. Which feels better at 36/72, 40/80, 45/90 is for trying in the headset.

## Open

- The warp itself is not documented in the detail needed to know which of the two ways of moving a texel the runtime
  is closer to; the overlay's triangles suggest a grid. A test pattern of known motions, recorded through the runtime,
  would settle it and set Margin from it.
- The mirrors' pictures move with the mirror, not with what they show. Motion from what they reflect (each pixel's
  reflected point, through the mirror, then and now) may keep their reflections steadier.
- The two passes' cost on the headset has not been measured on its own.
- A thin near thing passing across the view (a pole, a sign's post) is now the faster side, so the scenery behind
  it keeps the seam and the post's own edges bend; untested on the headset.
- The 1.5 depth ratio, the 3 m near field and the detail threshold were set from these cars; they want checking on
  more cars (open cockpits, cars with their mirrors on the A-pillar, wings in view).

## Trying it

On the desktop: `--shot-motion <png>` with `--shot`, and `--warp-edges --warp-margin <1..8> --warp-reach <k>`. On the
headset: the panel's Space warp settings (Steady edges, Near things only, Margin, Reach, Limit; `--warp-near-only`). `--shot-motion <path>.f32` writes the motion and depth as floats, and
`--steer-rate`, `--head-yaw` and `--glide` set up a turning wheel, a turned head and a speed. The code: `ForwardRenderer::draw_motion`,
`begin_motion_edges` and `end_motion_edges` (`src/openac/render/forward.cpp`), and the shaders `motion.frag` and
`motion_edges.frag`.
