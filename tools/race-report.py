#!/usr/bin/env python3
"""A recorded race gone through (docs/RACE.md "Races recorded"): each car's laps, the places lap by lap, every pass (who, where
on the lap, how much faster, and on which side), and how long each car was held up behind which.

  tools/race-report.py <file.race> [--car <n>]   --car: that car's closest company second by second as well
  tools/race-report.py --quest [<folder>]        the headset's recordings copied here first (adb), the newest reported
"""
import argparse, json, math, struct, subprocess, sys
from pathlib import Path

QUEST = "/sdcard/Android/data/org.openac.app/files/races"
CAR = struct.Struct("<ffffhhhbbhbbbx")
NEAR = 25  # m: behind another by less, held up by it if it could go no faster


def read(path):
    data = Path(path).read_bytes()
    end = data.index(b"\n")
    head = json.loads(data[:end])
    if head.get("open_ac_race") != 1 or head["car_bytes"] != CAR.size:
        sys.exit(f"{path}: not a race recorded by this version")
    n, at, size = len(head["cars"]), end + 1, 4 + len(head["cars"]) * CAR.size
    times, rows = [], []
    while at + size <= len(data):
        times.append(struct.unpack_from("<f", data, at)[0])
        row = []
        for i in range(n):
            x, y, z, d, yaw, v, left, thr, brk, steer, gear, side, flags = CAR.unpack_from(data, at + 4 + i * CAR.size)
            row.append(dict(x=x, y=y, z=z, d=d, yaw=yaw / 1e4, v=v / 100, left=left / 100, thr=thr / 127, brk=brk / 127, steer=steer / 32767, gear=gear,
                            side=side, seen=flags & 1, follows=bool(flags & 2)))
        rows.append(row)
        at += size
    return head, times, rows


def clock(s):
    return f"{int(s // 60)}:{s % 60:06.3f}" if s >= 60 else f"{s:.3f}"


def crossed(times, rows, car, d):
    """s when the car had covered d metres; None if it had not."""
    for i in range(1, len(rows)):
        a, b = rows[i - 1][car]["d"], rows[i][car]["d"]
        if a < d <= b:
            return times[i - 1] + (times[i] - times[i - 1]) * (d - a) / (b - a)
    return None


def report(path, watch):
    head, times, rows = read(path)
    cars, length, laps = head["cars"], head["length_m"], head["laps"]
    if not rows:
        sys.exit(f"{path}: nothing recorded")
    name = lambda i: "YOU" if cars[i]["driver"] == "player" else f"{i}:{cars[i]['car'] or cars[i]['driver']}"
    print(f"{head['track']} {head['layout']}: {laps} laps of {length:.0f} m, {len(cars)} cars, strength {head['strength'] * 100:.0f}%, seed {head['seed']}, open-ac {head['version']}")
    print(f"{len(rows)} samples, {times[0]:.1f} to {times[-1]:.1f} s\n")

    grid = sorted(range(len(cars)), key=lambda i: -rows[0][i]["d"])
    print(f"{'':24}grid finish      time   " + "".join(f"{'lap ' + str(k + 1):>10}" for k in range(laps)))
    for i in sorted(range(len(cars)), key=lambda i: cars[i]["position"] or 99):
        at = [0.0] + [crossed(times, rows, i, length * (k + 1)) for k in range(laps)]
        lap = [clock(b - a) if a is not None and b is not None else "-" for a, b in zip(at, at[1:])]
        done = clock(cars[i]["finish_s"]) if cars[i]["finish_s"] else "-"
        print(f"{name(i):24}{grid.index(i) + 1:4} {cars[i]['position']:6} {done:>9}   " + "".join(f"{l:>10}" for l in lap))

    # Passes: two cars' order changed, and kept a second.
    print("\npasses (time, lap and m round it; speeds as they were level; + on its left):")
    start = next((k for k, t in enumerate(times) if t >= 0), 0)
    passes, keep = [], int(head["rate"])
    order = {}
    for k in range(start, len(rows)):
        for a in range(len(cars)):
            for b in range(a + 1, len(cars)):
                if not (rows[k][a]["seen"] and rows[k][b]["seen"]):
                    continue
                now = rows[k][a]["d"] > rows[k][b]["d"]
                was = order.setdefault((a, b), now)
                later = rows[min(k + keep, len(rows) - 1)]
                if now != was and (later[a]["d"] > later[b]["d"]) == now:
                    order[(a, b)] = now
                    passes.append((k, a, b) if now else (k, b, a))
    finished = [c["finish_s"] or 1e9 for c in cars]
    for k, by, of in passes:
        if times[k] > min(finished[by], finished[of]):
            continue
        p, q = rows[k][by], rows[k][of]
        print(f"  {times[k]:7.1f} s  lap {int(max(p['d'], 0) // length) + 1} at {p['d'] % length:5.0f} m  {name(by):>22} past {name(of):22}"
              f" {p['v'] * 3.6:4.0f} / {q['v'] * 3.6:4.0f} km/h  {p['left'] - q['left']:+5.1f} m  {'braking' if q['brk'] > 0.1 else 'coasting' if q['thr'] < 0.2 else 'on the throttle'}")
    first = [x for x in passes if times[x[0]] < 15]
    print(f"  ({len(first)} of {len(passes)} in the first 15 s)")

    print(f"\nheld up (within {NEAR} m behind another, s; an AI car's as its driver says):")
    for i in range(len(cars)):
        held = {}
        for k in range(start, len(rows)):
            me = rows[k][i]
            if times[k] > finished[i] or not me["seen"]:
                break
            ahead = [(rows[k][j]["d"] - me["d"], j) for j in range(len(cars)) if j != i and rows[k][j]["seen"] and 0 < rows[k][j]["d"] - me["d"] < NEAR]
            if ahead and (me["follows"] or cars[i]["driver"] != "ai"):
                j = min(ahead)[1]
                held[j] = held.get(j, 0) + 1 / head["rate"]
        if held:
            print(f"  {name(i):24}" + ", ".join(f"{s:.1f} behind {name(j)}" for j, s in sorted(held.items(), key=lambda x: -x[1])))

    if watch is not None:
        print(f"\n{name(watch)}, second by second:")
        for k in range(start, len(rows), int(head["rate"])):
            me = rows[k][watch]
            near = sorted((abs(rows[k][j]["d"] - me["d"]), rows[k][j]["d"] - me["d"], j) for j in range(len(cars)) if j != watch and rows[k][j]["seen"])[:2]
            print(f"  {times[k]:6.1f} s {me['d']:7.0f} m {me['v'] * 3.6:4.0f} km/h thr {me['thr']:.1f} brk {me['brk']:.1f} gear {me['gear']} off line {me['left']:+5.1f}  "
                  + "  ".join(f"{name(j)} {d:+.0f} m {rows[k][j]['v'] * 3.6:.0f} km/h {rows[k][j]['left']:+.1f}" for _, d, j in near))


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("file", nargs="?")
    a.add_argument("--car", type=int)
    a.add_argument("--quest", action="store_true")
    o = a.parse_args()
    if o.quest:
        to = Path(o.file or Path.home() / ".cache/open-ac-races")
        to.mkdir(parents=True, exist_ok=True)
        subprocess.run(["adb", "pull", QUEST + "/.", str(to)], check=True)
        files = sorted(to.glob("*.race"))
        if not files:
            sys.exit("no races recorded on the headset")
        o.file = files[-1]
    if not o.file:
        a.error("which race?")
    report(o.file, o.car)


if __name__ == "__main__":
    main()
