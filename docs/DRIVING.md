# Driving

`open-ac --track <track> --car <car>` puts the car on the first grid spot. C switches the camera: behind the car, the
driver's seat (`--cockpit` starts there; the car's `DRIVEREYES`, tipped by its `ON_BOARD_PITCH_ANGLE`), free (WASD,
Q/E down and up, the mouse held to look, Shift faster). The keys drive unless the camera is free.

| | Keyboard | Pad | Quest controllers |
|---|---|---|---|
| Throttle | Up | right trigger | right trigger |
| Brake | Down | left trigger | left trigger |
| Steer | Left / Right (eased) | left stick | left stick, or both grips held: turn the controllers like the wheel |
| Handbrake | Space | A (bottom face button) | A |
| Reverse (toggle; taken when slow) | R | B (right face button) | B |
| Back to the grid spot | Backspace | Y (top face button) | Y |
| The seat recentered on the head | | X, left stick click | X, left stick click |

The gearbox and clutch are automatic. The window's title shows the speed, the gear, the rpm and the clutch. The
steering wheel in the car turns with the input, by the car's `STEER_LOCK` each way at full lock.

## In a headset

`open-ac --track <track> --car <car> --xr` (a VR build; the Quest app, android/README.md): the driver's seat, the
head's own movement on top of it, centered on the head when the drive starts. The car's whole motion moves the seat
(its pitch and roll too). Holding both grips turns the controllers into the steering wheel: lock to lock is the
car's own (twice its `STEER_LOCK`), so the wheel in the car turns with the hands. A panel over the dashboard shows
the speed, gear, rpm and clutch, and the frame rate and times (`--no-hud` leaves it out).

The headset's picture: `--msaa 1|2|4|8` (2 by default), `--eye-scale 0.7..1.3` of its recommended size, `--refresh`,
`--foveation 0..3` (fewer pixels shaded towards the edges, where the headset has it) and `--space-warp` (frames at half
the refresh, the headset making the ones between from each frame's motion and depth).

For checks: `--throttle 0..1` and `--steer -1..1` hold inputs; `--report <seconds>` drives that long without a
window and prints the car's state every half second.
