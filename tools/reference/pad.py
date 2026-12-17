"""A virtual controller for the reference harness (docs/REFERENCE.md): a Linux uinput device of five axes and sixteen
buttons, which a game under Wine sees as a joystick. Its axes take exact values, so a test's inputs reach the game as
written (no keyboard's ramps). Needs write access to /dev/uinput (the `input` group).

    with Pad() as pad:
        pad.set(steer=0.1, gas=1)   # steer -1..1 (+ right), the pedals 0..1
        pad.press(Pad.GEAR_UP)
        pad.button(Pad.gear_button(3), True)  # an H-pattern shifter's third gear, held
"""
import fcntl, os, struct, time

EV_SYN, EV_KEY, EV_ABS = 0, 1, 3
ABS_X, ABS_Y, ABS_Z, ABS_RX, ABS_RY = 0, 1, 2, 3, 4
BTN_TRIGGER = 0x120  # the joystick buttons: BTN_TRIGGER .. +15
UI_SET_EVBIT, UI_SET_KEYBIT, UI_SET_ABSBIT = 0x40045564, 0x40045565, 0x40045567
UI_DEV_SETUP, UI_ABS_SETUP, UI_DEV_CREATE, UI_DEV_DESTROY = 0x405C5503, 0x401C5504, 0x5501, 0x5502
BUS_USB = 3
NAME = "open-ac reference pad"
VENDOR, PRODUCT = 0x1209, 0x0AC1  # (pid.codes' open-source vendor; a product number of ours)
LOW, HIGH = -32767, 32767         # every axis's range: a pedal's -1..1 is 0..1 (controls.ini MIN=-1, MAX=1)


class Pad:
    STEER, GAS, BRAKE, CLUTCH, HANDBRAKE = ABS_X, ABS_Y, ABS_Z, ABS_RX, ABS_RY
    GEAR_UP, GEAR_DOWN = 0, 1  # button numbers (controls.ini BUTTON=)
    BUTTONS = 16

    @staticmethod
    def gear_button(gear):
        """An H-pattern shifter's button for a gear: 1..7, or -1 reverse (controls.ini [SHIFTER] GEAR_n)."""
        return 9 if gear < 0 else 1 + gear

    def __init__(self):
        self.fd = None

    def __enter__(self):
        fd = os.open("/dev/uinput", os.O_WRONLY | os.O_NONBLOCK)
        fcntl.ioctl(fd, UI_SET_EVBIT, EV_KEY)
        fcntl.ioctl(fd, UI_SET_EVBIT, EV_ABS)
        for b in range(self.BUTTONS):
            fcntl.ioctl(fd, UI_SET_KEYBIT, BTN_TRIGGER + b)
        for axis in (ABS_X, ABS_Y, ABS_Z, ABS_RX, ABS_RY):
            fcntl.ioctl(fd, UI_SET_ABSBIT, axis)
            # struct uinput_abs_setup: u16 code (padded), input_absinfo: value, minimum, maximum, fuzz, flat, resolution
            fcntl.ioctl(fd, UI_ABS_SETUP, struct.pack("HxxIiiiii", axis, 0, LOW, HIGH, 0, 0, 0))
        # struct uinput_setup: input_id (bustype, vendor, product, version), char name[80], u32 ff_effects_max
        fcntl.ioctl(fd, UI_DEV_SETUP, struct.pack("HHHH80sI", BUS_USB, VENDOR, PRODUCT, 1, NAME.encode(), 0))
        fcntl.ioctl(fd, UI_DEV_CREATE)
        self.fd = fd
        time.sleep(0.5)  # (udev and whoever watches it see it)
        self.set(steer=0, gas=0, brake=0, clutch=0, handbrake=0)
        return self

    def __exit__(self, *_):
        if self.fd is not None:
            fcntl.ioctl(self.fd, UI_DEV_DESTROY)
            os.close(self.fd)
            self.fd = None

    def _event(self, kind, code, value):
        os.write(self.fd, struct.pack("llHHi", 0, 0, kind, code, value))

    def set(self, steer=None, gas=None, brake=None, clutch=None, handbrake=None):
        """Steer -1..1 (+ right); the pedals and the handbrake 0..1. None: as it was."""
        for axis, v, pedal in ((ABS_X, steer, False), (ABS_Y, gas, True), (ABS_Z, brake, True), (ABS_RX, clutch, True),
                               (ABS_RY, handbrake, True)):
            if v is None:
                continue
            v = max(0.0, min(1.0, v)) * 2 - 1 if pedal else max(-1.0, min(1.0, v))
            self._event(EV_ABS, axis, round(v * HIGH))
        self._event(EV_SYN, 0, 0)

    def button(self, number, down):
        self._event(EV_KEY, BTN_TRIGGER + number, 1 if down else 0)
        self._event(EV_SYN, 0, 0)

    def press(self, number, hold=0.08):
        self.button(number, True)
        time.sleep(hold)
        self.button(number, False)
