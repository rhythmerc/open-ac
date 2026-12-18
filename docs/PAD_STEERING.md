# Stick steering

A stick or the keys steer through an assist (`src/openac/sim/pad_steering.h`), so that a thumb's few centimetres of
travel turn the front wheels the way hands on a wheel would. Its method is [Advanced Gamepad
Assist](https://github.com/adam10603/AC-Advanced-Gamepad-Assist)'s, a Custom Shaders Patch gamepad script for Assetto
Corsa by Adam D. (MIT License; its notice in THIRD-PARTY-NOTICES.md and `third_party/advanced-gamepad-assist/LICENSE`),
read in its own source (`assist.lua` `calcCorrectedSteering`, `AGALib.lua` `SmoothTowards` and `clampEased`, at
3590757, 2024-12-14) and written anew for our car, its constants kept. The motion wheel and a real wheel are not
assisted: they are the angle itself.

Before 2026-12-17 the assist measured everything from the way the front axle was going. With the rear sliding, a stick
held into a turn could turn the front wheels out of it (the front axle's way past the stick's share of the peak slip
angle), so a sliding car could not be brought round a corner; and a centered stick pointed the front tires along the
front axle's way (no grip from them), a full and sudden catch.

## How it steers

Angles are in degrees, + left in the car's body frame (+x left, +z ahead); the steering + right (Controls').

1. **The stick.** Nothing over its first 8%, then from zero to full, to the power 1.4 (finer near the middle). Then
   smoothed toward it, part in proportion and part steady (a time constant of about 0.15 s at the rate 0.5), at a rate
   that may change with speed (`rate_at_speed`), and quicker back to the middle when the rate is under 0.5. Its size is
   smoothed apart (`size`).
2. **Slow.** Below 2 m/s of the front axle (for a 2.5 m wheelbase, in proportion to the car's), the stick spans the full
   lock. From 6 m/s, the assist below; between, a blend.
3. **The limit** the stick spans, from straight ahead of the car:
   - Turning in: the front tires' slip angle of peak grip (TyreSpec `friction_limit_angle`, exact for our tire model)
     times `target_slip` (0.95), past the front axle's way into the turn: a full stick works the front tires near their
     peak. When the car oversteers the front axle's way swings out of the turn and the limit shrinks with it, eased,
     by at most 40% to 75% of the target (`limit_reduction` 0 to 10, 5: 57.5%; 10% less with the brake full): a stick
     held into a turn keeps the wheels turned into it.
   - Countersteering (the stick against the rear axle's slide), faded in between 4.5 and 10 degrees of the rear axle's
     slip and between 10 and 20 m/s, and out more slowly as the axles' ways come together: the rear axle's way plus
     `target x (countersteer x k x 0.7 + 0.1)` (k from 2/3 to 1 as the rear's slip grows to 30 degrees, less so with a
     larger `countersteer`): a full countersteer points the wheels just past where the rear is going.
   - The limit is smoothed (about 45 ms), and becomes the full lock as the car goes backwards.
4. **The self-steer**, of the lock: the rear axle's slip angle over 72 degrees to the power `1 + (1 - log10(10 x
   (0.9 x self_steer + 0.1)))` (1.36 at 0.37), times 72, the other way (10 degrees of rear slip give about 5 of
   countersteer, 30 about 22), at most `self_steer_max` (90: the lock) with an eased cap; plus the yaw rate (rad/s)
   times `damping x 0.15 x 30 / lock`. Smoothed (about 75 ms).
   - `predict` (s, off by default): less also the front axle's swing to come from the yaw's acceleration (its
     acceleration times `predict`, smoothed over 50 ms): Gran Turismo 4's pad slip aid (from GT4 Revisited's
     description), as a choice to compare with the damping.
5. **The steering:** `stick x limit + self_steer x (1 - size)`: the self-steer gives way as the stick leaves its middle.

`from_strength` is Advanced Gamepad Assist's one slider (0 to 1, 0.5 its defaults): the rate at speed `(1 - s) x 0.2 -
0.1`, the self-steer and damping `0.5 s + 0.12`, its most 90, the limit's reduction `3 s + 3.5`, the countersteer `(1 -
s) x 0.2 + 0.1`, the target `0.95 - 0.04 (s - 0.5)`.

Left out from Advanced Gamepad Assist: its calibration of the game's steering curve (ours is linear) and its learning of
the front tires' peak slip angle (ours is the tire's own), its keyboard's own smoothing, throttle and brake help,
clutch and shifting. Its self-steer's fade with the front wheels off the ground is not in effect in its code
(`math.max(1.0, grounded)`), nor in ours.

## What it does on the test car (tests/test_sim.cpp `sim_pad_steering_*`)

- Parked: half the lock in 0.10 s, 99% of it in 0.46 s.
- 80 km/h, full right 3 s: 7.5 degrees of front slip (the peak 8), against 29.7 with the stick as the steering.
- The rear's grip at 0.8, 100 km/h, full right held 2 s: the slide reaches 41 degrees, the wheels stay at least 0.11 of
  the lock into the turn.
- The same, full right 0.8 s then the stick centered: caught by the self-steer alone in about 4 s, the slide at most 48
  degrees (the wheels held straight: a spin, 68). The stick full against it until the car stops rotating (0.5 s), then
  centered: at most 21 degrees, nothing the other way.
- 120 km/h, the stick at 0.3 then let go: the wheels come back to straight, past it by 0.007 of the lock once (0.002
  with `predict` 0.4).

Against the assist before 2026-12-17 (the same car and runs, 100 km/h):
- The rear's grip at 0.9 (a car that slides when pushed and comes back by itself), full right held 3 s: the old turned
  the wheels 20 degrees out of the turn with the stick held in, the slide reaching 28 degrees, then snapped them
  straight; the new holds them 2 to 7 degrees into it, the slide at most 14 degrees, the speed kept (99 km/h, 94 with
  the old). Let go after 0.8 s: alike (13 and 14 degrees at most).
- The rear's grip at 0.8 (a car that spins with the wheels straight): held in, the old caught it by itself (its wheels
  turned out of the turn, 30 degrees, whatever the stick asked) and the new spins (the stick is obeyed: countersteer).
  Let go after 0.8 s: the old caught it at 20 degrees, snapping its wheels from 14 degrees to straight in a frame; the
  new in about 4 s at 48 (the strength slider at 1: 34).

## The player's setting

**Stick Steering Assist** in the Assists (the launcher's header sheet, Settings › Assists, the pause screen's Assists tab):
the one slider as a percent, 0 to 100 in steps of 10, 50 by default (Advanced Gamepad Assist's defaults, approved by
feel in the headset 2026-12-17). Kept with the player's settings (a PC's settings.json `stick_assist`; the Quest's
args.txt `--stick-assist <n>`, none at 50); `--stick-assist <0..100>` for a drive. Changed from the pause screen it holds
from the next frame. At 50 the drive's own options stand as given (`--pad-steering`, the debug panel's); otherwise it
sets those the slider sets over them.

## Tuning

The headset's debug panel, Wheel › **Stick steering**: each setting, the one slider over them, Reset, and Log (the
values into open-ac.log as `--pad-steering ...`). `--pad-steering name=number,...` gives them to a drive (names:
`dead_zone gamma rate rate_at_speed target countersteer limit self_steer damping self_max predict return`, and
`strength`, which sets those the one slider sets where it stands among them). Not saved.
