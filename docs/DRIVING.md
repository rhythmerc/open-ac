# Driving

`open-ac --track <track> --car <car>` puts the car on the first grid spot. With the chase camera (C switches to the
free camera and back):

| | Keyboard | Pad |
|---|---|---|
| Throttle | Up | right trigger |
| Brake | Down | left trigger |
| Steer | Left / Right (eased) | left stick |
| Handbrake | Space | A (bottom face button) |
| Reverse (toggle; taken when slow) | R | B (right face button) |
| Back to the grid spot | Backspace | Y (top face button) |

The gearbox and clutch are automatic. The window's title shows the speed, the gear, the rpm and the clutch.

For checks: `--throttle 0..1` and `--steer -1..1` hold inputs; `--report <seconds>` drives that long without a
window and prints the car's state every half second.
