#!/usr/bin/env python3
"""The wipers' recorded clips (docs/RAIN.md "Wiper sound"), cut from two CC0 recordings on Freesound:

    tools/wiper_clips.py <439248 file> <637171 file> [--out assets/sounds/wipers]

- 439248, "Car wipers.wav" by devy32 (https://freesound.org/s/439248/): several speeds with quiet gaps. Its thocks
  (with their low end) and the hum of the sweep rising and falling over each stroke. Its steady drone (a whine of
  about 290 Hz and its third harmonic, 870 Hz, held from stroke to stroke while the wipers run on at the slow speed, at
  2.6 to 8.6 s and 30.5 to 33.1 s) is left out by taking the strokes from where it is not: the three single wipes
  after 62 s (the slow speed) and the run at the fast speed (39.4 to 52 s). What is still steady under them is taken
  down besides (`steady_tones`, `less_floor`).
- 637171, "auto int wipers until dry raw squeak windshield end" by kyles (https://freesound.org/s/637171/): from
  inside the car. Its thocks' and its sweep's upper part (over 800 Hz) laid over 439248's lower part; its squeak as the
  glass dries (33.1 s) the rubber's chirp.

Freesound's previews (its HQ mp3s) or the full files both do: each is decoded with ffmpeg and mixed to mono at 48 kHz,
and the onsets given below (seconds) are found again to the sample in what is read. Written as Ogg Vorbis (mono,
48 kHz), which the engine decodes (stb_vorbis, gt3r::open_music_memory):

    stroke-<slow|fast>-<out|back>-<take>.ogg   a stroke without its thock: the sweep from the end it leaves to the
                                               other, made 0.667 s (slow: 45 cycles a minute) or 0.462 s long (fast:
                                               65), the game's speeds, without changing its pitch (WSOLA); the game
                                               fits it to the car's own strokes by playing it a little faster or slower
    thock-<slow|fast>-<near|far>.ogg           the thock as a stroke begins: at the end the wipers park (near) or the
                                               other (far)
    thock-park.ogg                             the thock as they come to rest (after an intermittent wipe)
    chirp.ogg                                  the rubber squeaking on drying glass

The thocks and strokes keep the levels they had to one another (one gain for all, their loudest peak 0.89); the chirp
its own (its peak 0.89). Needs Python 3 with numpy and scipy, and ffmpeg (with libvorbis). Run it with `python3 -I`.
"""
import argparse, json, os, subprocess, sys

import numpy as np
from scipy import signal

RATE = 48000

# Onsets (seconds) of the thocks of the strokes taken, as found by ear and spectrogram; each found again to the sample.
# 439248: the single wipes at the slow speed (leaving park, at the far end, back at rest; the stroke out a little longer
# than back: 0.87 against 0.82 s), and the run at the fast speed (a cycle every 1.2 s; the quieter thock is followed by
# the longer stroke, so it is taken as leaving the near end).
A_SLOW = [(62.327, 63.196, 64.011), (75.124, 76.026, 76.833)]  # (near, far, park) per take
A_FAST = [(41.143, 41.748, 42.329), (47.223, 47.822, 48.407)]  # (near, far, next near) per take
A_SLOW_THOCKS = {"near": 75.124, "far": 76.026, "park": 64.011}
A_FAST_THOCKS = {"near": 41.143, "far": 41.748}
# The ranges each speed's steady floor is measured over (the wipers running, no gaps).
A_SLOW_RUNNING = [(62.33, 64.15), (69.39, 71.25), (75.12, 76.98)]
A_FAST_RUNNING = [(39.40, 52.00)]
# 637171: a cycle every 1.42 s (0.81 s out, 0.62 back; its louder thock at the far end).
B_TAKES = [(6.407, 7.210, 7.818), (9.235, 10.040, 10.658)]  # (near, far, next near)
B_THOCKS = {"near": 6.407, "far": 7.210}
B_CHIRP = (33.10, 33.58)
# Its wipers running on wet glass (for its steady background: a hiss as loud as its sweep between the thocks).
B_RUNNING = [(4.3, 30.0)]

CROSSOVER = 800.0          # Hz: 439248 under it, 637171 over it
THOCK_BEFORE = 0.005       # s of a thock's clip before its onset
THOCK_HOLD, THOCK_END = 0.06, 0.20  # its window: whole to 60 ms, gone at 200 ms (the stroke's ramp the rest)
STROKE_SECONDS = {"slow": 60 / 45 / 2, "fast": 60 / 65 / 2}
PEAK = 0.89


def decode(path):
    """The file as mono floats at RATE (a stereo file's two sides averaged)."""
    probe = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "a:0", "-show_entries", "stream=channels",
                            "-of", "json", path], check=True, capture_output=True, text=True)
    channels = int(json.loads(probe.stdout)["streams"][0]["channels"])
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-f", "f32le", "-ar", str(RATE), "-"], check=True,
                         capture_output=True).stdout
    x = np.frombuffer(raw, dtype="<f4").astype(np.float64)
    return x.reshape(-1, channels).mean(axis=1)


def encode(x, path):
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "f32le", "-ar", str(RATE), "-ac", "1", "-i", "-",
                    "-c:a", "libvorbis", "-q:a", "5", "-map_metadata", "-1", "-fflags", "+bitexact",
                    "-flags:a", "+bitexact", path], input=x.astype("<f4").tobytes(), check=True)


def band(x, lo=None, hi=None, order=2):
    """Zero-phase filtered (run forward and back, so each side of the crossover is a 4th-order Linkwitz-Riley's)."""
    if lo and hi:
        sos = signal.butter(order, [lo, hi], "bandpass", fs=RATE, output="sos")
    elif lo:
        sos = signal.butter(order, lo, "highpass", fs=RATE, output="sos")
    else:
        sos = signal.butter(order, hi, "lowpass", fs=RATE, output="sos")
    return signal.sosfiltfilt(sos, x)


def envelope(x, seconds=0.002):
    n = max(int(seconds * RATE), 1)
    return np.sqrt(np.convolve(x * x, np.ones(n) / n, "same"))


def onset(x, t, lo, hi, search=0.06):
    """Where a thock near `t` begins (s): its envelope's peak within `search`, then back to where it was 20 dB under."""
    a, b = int((t - 0.2) * RATE), int((t + 0.2) * RATE)
    env = envelope(band(x[a:b], lo, hi, order=4))
    c, w = int(0.2 * RATE), int(search * RATE)
    peak = c - w + int(np.argmax(env[c - w:c + w]))
    j = peak
    while j > peak - int(0.05 * RATE) and env[j] > 0.1 * env[peak]:
        j -= 1
    return (a + j) / RATE - 0.002


def steady_tones(x, ranges):
    """Tones held through `ranges` (s): narrow peaks of the spectrum's quieter moments (its 30th percentile over
    windows of 170 ms) standing 10 dB over the 200 Hz about them, and held: their 70th percentile within 4 dB of the
    30th. A drone (439248's 290 Hz: 24 dB over, 1.7 dB between), not the sweep's hum, which rises and falls (its
    100 Hz: 7 to 10 dB between)."""
    from scipy.ndimage import median_filter
    levels = []
    for a, b in ranges:
        f, _, z = signal.stft(x[int(a * RATE):int(b * RATE)], fs=RATE, nperseg=8192, noverlap=8192 - 1024, boundary=None)
        levels.append(10 * np.log10(np.abs(z) ** 2 + 1e-16))
    level = np.concatenate(levels, axis=1)
    q30, q70 = np.percentile(level, 30, axis=1), np.percentile(level, 70, axis=1)
    k = int(200 / (f[1] - f[0])) | 1
    stands = q30 - median_filter(q30, size=k)
    peaks, _ = signal.find_peaks(stands, height=10, distance=k // 2)
    return [float(f[p]) for p in peaks if 40 <= f[p] <= 4000 and q70[p] - q30[p] <= 4]


def notch(x, tones):
    for hz in tones:
        b, a = signal.iirnotch(hz, 30, fs=RATE)
        x = signal.filtfilt(b, a, x)
    return x


def less_floor(x, ranges, top=1000.0, most=0.5):
    """What stays under the running wipers all the time (each frequency's 10th percentile over `ranges`) taken down,
    by at most `most` (-6 dB), under `top` Hz: power subtraction, its gains smoothed over 5 frames."""
    n, hop = 4096, 512
    ref = np.concatenate([x[int(a * RATE):int(b * RATE)] for a, b in ranges])
    f, _, zr = signal.stft(ref, fs=RATE, nperseg=n, noverlap=n - hop)
    floor = np.percentile(np.abs(zr) ** 2, 10, axis=1)
    f, _, z = signal.stft(x, fs=RATE, nperseg=n, noverlap=n - hop)
    p = np.abs(z) ** 2 + 1e-20
    g = np.sqrt(np.clip((p - floor[:, None]) / p, most * most, 1))
    g = signal.medfilt2d(g, (1, 5))
    blend = np.clip((f - top) / (0.3 * top), 0, 1)[:, None]  # (whole again from 1.3 times `top`)
    g = g * (1 - blend) + blend
    _, y = signal.istft(z * g, fs=RATE, nperseg=n, noverlap=n - hop)
    return y[:len(x)]


def wsola(x, length):
    """`x` made `length` samples long without changing its pitch: windows of 2048 (43 ms, two periods of the hum's
    lowest) overlapped by half, each taken within 10 ms of where it falls to continue the last most alike."""
    n, hop, tol = 2048, 1024, 480
    alpha = len(x) / length
    pad = np.concatenate([x, np.zeros(n + 2 * tol + int(hop * alpha) + 1)])
    w = signal.windows.hann(n, sym=False)
    out = np.zeros(length + n)
    wsum = np.zeros(length + n)
    prev = 0
    for k in range(length // hop + 1):
        nominal = int(round(k * hop * alpha))
        if k == 0:
            at = 0
        else:
            want = pad[prev + hop:prev + hop + n]
            lo, hi = max(nominal - tol, 0), nominal + tol
            best, at = -np.inf, nominal
            for c in range(lo, hi + 1, 4):
                s = float(np.dot(want, pad[c:c + n]))
                if s > best:
                    best, at = s, c
        out[k * hop:k * hop + n] += w * pad[at:at + n]
        wsum[k * hop:k * hop + n] += w
        prev = at
    return out[:length] / np.maximum(wsum[:length], 1e-3)


def fade(x, inn, out):
    x = x.copy()
    if inn:
        i = int(inn * RATE)
        x[:i] *= 0.5 - 0.5 * np.cos(np.pi * np.arange(i) / i)
    if out:
        o = int(out * RATE)
        x[-o:] *= 0.5 + 0.5 * np.cos(np.pi * np.arange(o) / o)
    return x


def thock_window(count):
    """A thock's share over a stroke's first `count` samples from its onset: whole to THOCK_HOLD, raised cosine to 0 at
    THOCK_END. The stroke's share is the rest."""
    t = np.arange(count) / RATE
    u = np.clip((t - THOCK_HOLD) / (THOCK_END - THOCK_HOLD), 0, 1)
    return 0.5 + 0.5 * np.cos(np.pi * u)


def cut(x, start, end):
    return x[int(round(start * RATE)):int(round(end * RATE))]


def thock(low, high, a_on, b_on, gain):
    n = int((THOCK_BEFORE + THOCK_END) * RATE)
    lo = cut(low, a_on - THOCK_BEFORE, a_on - THOCK_BEFORE + n / RATE)
    hi = cut(high, b_on - THOCK_BEFORE, b_on - THOCK_BEFORE + n / RATE)
    pre = int(THOCK_BEFORE * RATE)
    w = np.concatenate([np.ones(pre), thock_window(n - pre)])
    return fade((lo + gain * hi) * w, 0.003, 0)


def stroke(low, high, a, b, gain, seconds):
    """439248's sweep from onset a[0] to a[1] (below the crossover) and 637171's from b[0] to b[1] (above), each without
    its thock and made `seconds` long."""
    target = int(round(seconds * RATE))
    parts = []
    for x, (s, e) in ((low, a), (high, b)):
        seg = cut(x, s, e - 0.003)
        seg = seg * (1 - thock_window(len(seg)))
        parts.append(wsola(seg, target))
    return fade(parts[0] + gain * parts[1], 0, 0.008)


def stats(x):
    return float(np.sqrt(np.mean(x * x))), float(np.max(np.abs(x)))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("a", help="439248 (devy32's car wipers at various speeds)")
    ap.add_argument("b", help="637171 (kyles' intermittent wipers until dry)")
    ap.add_argument("--out", default=os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                                                  "assets", "sounds", "wipers"))
    args = ap.parse_args()
    a, b = decode(args.a), decode(args.b)

    # 439248: the onsets found again, then its drone and floor taken down, per speed, over the parts used.
    def refine(times):
        return tuple(onset(a, t, 30, 4000) for t in times)
    slow = [refine(t) for t in A_SLOW]
    fast = [refine(t) for t in A_FAST]
    a_th = {("slow", k): onset(a, t, 30, 4000) for k, t in A_SLOW_THOCKS.items()}
    a_th.update({("fast", k): onset(a, t, 30, 4000) for k, t in A_FAST_THOCKS.items()})
    b_takes = [tuple(onset(b, t, 800, 8000) for t in take) for take in B_TAKES]
    b_th = {k: onset(b, t, 800, 8000) for k, t in B_THOCKS.items()}

    a = band(a, lo=35)  # (the room's rumble under 35 Hz)
    clean = {}
    for name, running in (("slow", A_SLOW_RUNNING), ("fast", A_FAST_RUNNING)):
        tones = steady_tones(a, running)
        print(f"439248 {name}: steady tones notched: {', '.join(f'{t:.0f} Hz' for t in tones) or 'none'}")
        clean[name] = less_floor(notch(a, tones), running)
    drone = steady_tones(a, [(2.6, 8.6)])
    print(f"(439248's slow run at 2.6 to 8.6 s, not used: steady tones {', '.join(f'{t:.0f} Hz' for t in drone)})")
    low = {k: band(v, hi=CROSSOVER) for k, v in clean.items()}
    high = band(less_floor(b, B_RUNNING, top=RATE, most=0.3), lo=CROSSOVER)

    # 637171's upper part at the level it has to its own 300 to 800 Hz, set on 439248's 300 to 800 Hz (the thocks').
    def mid(x, t):
        return float(np.sum(band(cut(x, t - 0.005, t + 0.2), 300, 800, order=4) ** 2))
    ea = np.mean([mid(clean[s], t) for (s, _), t in a_th.items()])
    eb = np.mean([mid(b, t) for t in b_th.values()])
    gain = float(np.sqrt(ea / eb))
    print(f"637171's part over {CROSSOVER:.0f} Hz: x{gain:.2f} ({20 * np.log10(gain):+.1f} dB)")

    clips = {}
    for (speed, end), t in a_th.items():
        clips[f"thock-{speed}-{end}" if end != "park" else "thock-park"] = thock(low[speed], high, t, b_th["near" if end == "park" else end], gain)
    for speed, takes in (("slow", slow), ("fast", fast)):
        for i, take in enumerate(takes):
            bt = b_takes[i % len(b_takes)]
            clips[f"stroke-{speed}-out-{i + 1}"] = stroke(low[speed], high, (take[0], take[1]), (bt[0], bt[1]), gain, STROKE_SECONDS[speed])
            clips[f"stroke-{speed}-back-{i + 1}"] = stroke(low[speed], high, (take[1], take[2]), (bt[1], bt[2]), gain, STROKE_SECONDS[speed])
    scale = PEAK / max(np.max(np.abs(c)) for c in clips.values())
    clips = {k: v * scale for k, v in clips.items()}
    chirp = fade(band(cut(b, *B_CHIRP), lo=180, order=4), 0.01, 0.06)
    clips["chirp"] = chirp * PEAK / np.max(np.abs(chirp))

    os.makedirs(args.out, exist_ok=True)
    total = 0
    print(f"{'clip':22} {'seconds':>7} {'rms':>7} {'peak':>6}  from")
    where = {f"thock-{s}-{e}": f"439248 {t:.3f} s" for (s, e), t in a_th.items()}
    where["thock-park"] = where.pop("thock-slow-park")
    for speed, takes in (("slow", slow), ("fast", fast)):
        for i, take in enumerate(takes):
            where[f"stroke-{speed}-out-{i + 1}"] = f"439248 {take[0]:.3f}-{take[1]:.3f} s"
            where[f"stroke-{speed}-back-{i + 1}"] = f"439248 {take[1]:.3f}-{take[2]:.3f} s"
    where["chirp"] = f"637171 {B_CHIRP[0]:.2f}-{B_CHIRP[1]:.2f} s"
    for name in sorted(clips):
        path = os.path.join(args.out, name + ".ogg")
        encode(clips[name], path)
        total += os.path.getsize(path)
        r, p = stats(clips[name])
        print(f"{name:22} {len(clips[name]) / RATE:7.3f} {r:7.4f} {p:6.3f}  {where.get(name, '')}")
    print(f"{len(clips)} clips, {total / 1024:.0f} KB")


if __name__ == "__main__":
    sys.exit(main())
