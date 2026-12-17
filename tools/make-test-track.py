#!/usr/bin/env python3
"""A test ground for Assetto Corsa and open-ac: a track folder of open-ac's own making (docs/TESTGROUND.md).

    tools/make-test-track.py <out folder, e.g. .../content/tracks/openac_testground>

Its pieces (the track's frame: +Y up, +Z ahead, metres):
- a straight, 20 m wide and 2 km long, x -10..10 from z -100 (its timing line at z 0);
- hill lanes beside it, each 12 m wide, rising 10 m at its grade (5, 10, 20, 30%) to a 40 m plateau and down again,
  with walls along their raised parts;
- a skidpad: a ring 12 m wide about a 40 m radius;
- a pad: a square of road 400 m across about (x -500, z 800), for driving in circles at a fixed steering angle;
- grass all round, 5 cm below the roads.
Its layouts each place the start: `straight`, `draw_distance` (the straight's, with probes.kn5: meshes with draw
distances, and the views that measure them in draw_distance/views.txt), `multilayer` (the straight's, with
multilayer.kn5: lanes of ksMultilayer_fresnel_nm, a detail normal map or a slot left out each, and a view of each
in multilayer/views.txt), and `hill_05` .. `hill_30` (on the hill of that grade: AC_START_0 halfway
up facing uphill, AC_PIT_0 at the same place facing downhill, AC_HOTLAP_START_0 at its foot facing uphill), and `pad`
(at the pad's middle, facing +Z).
"""
import math, os, struct, sys

ROAD_Y, GRASS_Y = 0.0, -0.05
HILLS = [5, 10, 20, 30]           # grades, %
HILL_RISE, PLATEAU, LANE_W = 10.0, 40.0, 12.0
HILL_X0, HILL_GAP = 60.0, 40.0    # the first lane's center, and between lanes' centers
APPROACH = 60.0                   # flat before each hill (from z 0)
ROUNDING = 12.0                   # m over which each change of grade is eased
SKIDPAD = (-150.0, 400.0, 40.0, 12.0)  # center x, z, radius, width
PAD = (-500.0, 800.0, 400.0)           # center x, z, side


# ---- pictures (DDS, DXT1: the game's own pictures' format; each level of detail halved down to 1x1): a grid every
# metre, a heavier line every ten


def rgb565(c):
    r, g, b = c
    return ((r * 31 + 127) // 255) << 11 | ((g * 63 + 127) // 255) << 5 | ((b * 31 + 127) // 255)


def unpack565(v):
    return ((v >> 11) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31)


def dxt1_block(pixels):
    """16 (r, g, b): the block's two end colors (the brightest and darkest) and each pixel's nearest of the four."""
    lo = min(pixels, key=sum)
    hi = max(pixels, key=sum)
    c0, c1 = rgb565(hi), rgb565(lo)
    if c0 == c1:
        return struct.pack("<HHI", c0, c1, 0)
    if c0 < c1:
        c0, c1 = c1, c0
    e0, e1 = unpack565(c0), unpack565(c1)
    palette = [e0, e1, tuple((2 * a + b) // 3 for a, b in zip(e0, e1)), tuple((a + 2 * b) // 3 for a, b in zip(e0, e1))]
    bits = 0
    for i, p in enumerate(pixels):
        k = min(range(4), key=lambda k: sum((p[j] - palette[k][j]) ** 2 for j in range(3)))
        bits |= k << (2 * i)
    return struct.pack("<HHI", c0, c1, bits)


def dds(size, pixel):
    level = [[pixel(x, y) for x in range(size)] for y in range(size)]
    levels = []
    while True:
        n = len(level)
        blocks = []
        for by in range(0, max(n, 4), 4):
            for bx in range(0, max(n, 4), 4):
                blocks.append(dxt1_block([level[min(by + j, n - 1)][min(bx + i, n - 1)] for j in range(4) for i in range(4)]))
        levels.append(b"".join(blocks))
        if n == 1:
            break
        h = n // 2
        level = [[tuple(sum(level[2 * y + j][2 * x + i][c] for i in (0, 1) for j in (0, 1)) // 4 for c in range(3))
                  for x in range(h)] for y in range(h)]
    header = struct.pack("<7I", 124, 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000 | 0x80000, size, size, len(levels[0]), 0,
                         len(levels))
    header += b"\0" * 44
    header += struct.pack("<8I", 32, 0x4, int.from_bytes(b"DXT1", "little"), 0, 0, 0, 0, 0)
    header += struct.pack("<5I", 0x1000 | 0x8 | 0x400000, 0, 0, 0, 0)
    return b"DDS " + header + b"".join(levels)


def dds_rgba(size, pixel):
    """Uncompressed 32-bit texels (B, G, R, A in memory), each level of detail halved down to 1x1: pixel(x, y) gives
    (r, g, b, a). For pictures whose alpha matters (a multilayer mask's fourth weight)."""
    level = [[pixel(x, y) for x in range(size)] for y in range(size)]
    levels = []
    while True:
        n = len(level)
        levels.append(b"".join(struct.pack("<4B", p[2], p[1], p[0], p[3]) for row in level for p in row))
        if n == 1:
            break
        h = n // 2
        level = [[tuple(sum(level[2 * y + j][2 * x + i][c] for i in (0, 1) for j in (0, 1)) // 4 for c in range(4))
                  for x in range(h)] for y in range(h)]
    header = struct.pack("<7I", 124, 0x1 | 0x2 | 0x4 | 0x8 | 0x1000 | 0x20000, size, size, size * 4, 0, len(levels))
    header += b"\0" * 44
    header += struct.pack("<8I", 32, 0x40 | 0x1, 0, 32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000)
    header += struct.pack("<5I", 0x1000 | 0x8 | 0x400000, 0, 0, 0, 0)
    return b"DDS " + header + b"".join(levels)


def grid(base, line, heavy):
    # 256 pixels for 10 m: a thin line each metre, a heavy one at 0.
    def pixel(x, y):
        if x < 4 or y < 4:
            return heavy
        if x % 25 < 2 or y % 25 < 2:
            return line
        return base
    return dds(256, pixel)


PICTURES = {
    "road.dds": grid((70, 70, 74), (95, 95, 100), (230, 230, 230)),
    "grass.dds": grid((60, 110, 50), (70, 125, 58), (90, 150, 70)),
    "wall.dds": grid((200, 200, 200), (180, 180, 180), (200, 40, 40)),
    "skidpad.dds": grid((60, 70, 110), (80, 90, 130), (230, 230, 230)),
    "probe.dds": grid((210, 40, 40), (230, 90, 90), (250, 250, 250)),
}


# ---- the model


def s(text):
    b = text.encode()
    return struct.pack("<I", len(b)) + b


def material(name, picture):
    values = [("ksAmbient", 0.45), ("ksDiffuse", 0.55), ("ksSpecular", 0.05), ("ksSpecularEXP", 10.0),
              ("ksEmissive", 0.0), ("ksAlphaRef", 0.0)]
    out = s(name) + s("ksPerPixel") + struct.pack("<BBI", 0, 0, 0)
    out += struct.pack("<I", len(values))
    for n, v in values:
        out += s(n) + struct.pack("<f", v) + struct.pack("<2f", v, v) + struct.pack("<3f", v, v, v) + struct.pack("<4f", v, v, v, v)
    out += struct.pack("<I", 1) + s("txDiffuse") + struct.pack("<I", 0) + s(picture)
    return out


def shaded(name, shader, values, textures):
    """A material of `shader`: values {name: a number, or a pair (u, v) written as the game's files do (the number 0,
    the pair in its 2-lane form)}; textures {slot: picture}."""
    out = s(name) + s(shader) + struct.pack("<BBI", 0, 0, 0)
    out += struct.pack("<I", len(values))
    for n, v in values.items():
        if isinstance(v, tuple):
            out += s(n) + struct.pack("<f", 0.0) + struct.pack("<2f", *v) + struct.pack("<3f", 0, 0, 0) + struct.pack("<4f", 0, 0, 0, 0)
        else:
            out += s(n) + struct.pack("<f", v) + struct.pack("<2f", v, v) + struct.pack("<3f", v, v, v) + struct.pack("<4f", v, v, v, v)
    out += struct.pack("<I", len(textures))
    for i, (slot, picture) in enumerate(textures.items()):
        out += s(slot) + struct.pack("<I", i) + s(picture)
    return out


def transform(name, matrix, children=b"", count=0):
    return struct.pack("<I", 1) + s(name) + struct.pack("<IB", count, 1) + struct.pack("<16f", *matrix) + children


def mesh(name, verts, tris, mat, drawn=True, lod=(0.0, 0.0), sphere=None, tangent=(1, 0, 0)):
    """verts: [(position, normal, uv)]; tris: [(a, b, c)]. lod: its draw distances (lodIn, lodOut; 0, 0 none); sphere:
    the bounding sphere written in its place ((x, y, z), r; else the box's middle and the farthest corner from it);
    tangent: every vertex's."""
    assert len(verts) < 65536
    out = struct.pack("<I", 2) + s(name) + struct.pack("<IB", 0, 1)
    out += struct.pack("<BBB", 1, 1, 0)  # casts shadows, visible, not transparent (as the game's own, drawn or not)
    out += struct.pack("<I", len(verts))
    for p, n, uv in verts:
        out += struct.pack("<3f3f2f3f", *p, *n, *uv, *tangent)
    out += struct.pack("<I", 3 * len(tris))
    for t in tris:
        out += struct.pack("<3H", *t)
    out += struct.pack("<IIff", mat, 0, *lod)
    lo = [min(v[0][i] for v in verts) for i in range(3)]
    hi = [max(v[0][i] for v in verts) for i in range(3)]
    c = [(a + b) / 2 for a, b in zip(lo, hi)]
    r = max(math.dist(c, v[0]) for v in verts)
    if sphere:
        c, r = sphere
    out += struct.pack("<4fB", *c, r, 1 if drawn else 0)
    return out


def kn5(nodes, materials=(), pictures=()):
    out = b"sc6969" + struct.pack("<I", 5)
    out += struct.pack("<I", len(pictures))
    for name, data in pictures:
        out += struct.pack("<I", 1) + s(name) + struct.pack("<I", len(data)) + data
    out += struct.pack("<I", len(materials)) + b"".join(materials)
    return out + transform("root", IDENTITY, b"".join(nodes), len(nodes))


IDENTITY = (1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1)


def place(position, facing):
    """A transform at `position` whose +Z is `facing` (its +X to the left of it, level)."""
    f = [c / math.hypot(*facing) for c in facing]
    x = [f[2], 0.0, -f[0]]  # up × f
    n = math.hypot(*x)
    x = [c / n for c in x]
    y = [f[1] * x[2] - f[2] * x[1], f[2] * x[0] - f[0] * x[2], f[0] * x[1] - f[1] * x[0]]
    return (*x, 0, *y, 0, *f, 0, *position, 1)


# ---- surfaces as strips


def strip(rows, uv_scale=10.0, facing=lambda p: (0.0, 1.0, 0.0)):
    """A surface from rows across it (each a list of points, all rows the same count): vertices and triangles, its
    normals from the rows' neighbours, its UVs the distance across and along / uv_scale. Each triangle faces (its
    corners in the game's order: (b - a) x (c - a) its normal) the way `facing` gives at its first corner."""
    verts, tris = [], []
    along = 0.0
    for i, row in enumerate(rows):
        if i:
            along += math.dist(rows[i - 1][len(row) // 2], rows[i][len(row) // 2])
        a, b = rows[max(i - 1, 0)], rows[min(i + 1, len(rows) - 1)]
        across = 0.0
        for j, p in enumerate(row):
            if j:
                across += math.dist(row[j - 1], p)
            d1 = [b[j][k] - a[j][k] for k in range(3)]
            d2 = [row[min(j + 1, len(row) - 1)][k] - row[max(j - 1, 0)][k] for k in range(3)]
            n = [d1[1] * d2[2] - d1[2] * d2[1], d1[2] * d2[0] - d1[0] * d2[2], d1[0] * d2[1] - d1[1] * d2[0]]
            if sum(n[k] * facing(p)[k] for k in range(3)) < 0:
                n = [-c for c in n]
            m = math.hypot(*n) or 1
            verts.append((p, [c / m for c in n], (across / uv_scale, along / uv_scale)))
    w = len(rows[0])
    for i in range(len(rows) - 1):
        for j in range(w - 1):
            a, b, c, d = i * w + j, i * w + j + 1, (i + 1) * w + j, (i + 1) * w + j + 1
            for t in ((a, b, c), (b, d, c)):
                p0, p1, p2 = (verts[k][0] for k in t)
                e1 = [p1[k] - p0[k] for k in range(3)]
                e2 = [p2[k] - p0[k] for k in range(3)]
                n = (e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0])
                f = facing(p0)
                tris.append(t if sum(n[k] * f[k] for k in range(3)) >= 0 else (t[0], t[2], t[1]))
    return verts, tris


def hill_height(z, grade):
    """The hill's height at z (from its foot at APPROACH): up at `grade`, a plateau, down again; each change of grade
    eased over ROUNDING (a parabola)."""
    g = grade / 100.0
    run = HILL_RISE / g
    knots = [APPROACH, APPROACH + run, APPROACH + run + PLATEAU, APPROACH + 2 * run + PLATEAU]
    slopes = [0.0, g, 0.0, -g, 0.0]
    # The slope as a function of z (each step eased), integrated.
    def slope(zz):
        v = 0.0
        for k, at in enumerate(knots):
            t = min(max((zz - (at - ROUNDING / 2)) / ROUNDING, 0.0), 1.0)
            v += (slopes[k + 1] - slopes[k]) * t
        return v
    h, zz, step = 0.0, -100.0, 0.25
    while zz < z:
        h += slope(zz + step / 2) * min(step, z - zz)
        zz += step
    return h


def hill_end(grade):
    return APPROACH + 2 * HILL_RISE / (grade / 100.0) + PLATEAU + 60.0


def write_ai_line(path, points, width, speed_kmh=50.0):
    """A layout's line (ai/fast_lane.ai, docs/formats/assetto_corsa.md): the points, then each point's 18 values. Their
    meanings are not checked: these are the values a straight on Magione's line carries (a speed, km/h; 1; 0; 0; a
    radius of 10 km; half the road's width either side; 0, 1, 0, 1, 0; the distance to the next point; the way on, a
    unit vector; 0; the way on's rise), then a u32 0."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    out = struct.pack("<4I", 7, len(points), 0, 0)
    along = 0.0
    for k, p in enumerate(points):
        if k:
            along += math.dist(points[k - 1], p)
        out += struct.pack("<4fI", *p, along, k)
    out += struct.pack("<I", len(points))
    for k, p in enumerate(points):
        a, b = (p, points[k + 1]) if k + 1 < len(points) else (points[k - 1], p)
        d = [b[i] - a[i] for i in range(3)]
        n = math.hypot(*d) or 1.0
        f = [c / n for c in d]
        out += struct.pack("<18f", speed_kmh, 1.0, 0.0, 0.0, 10000.0, width / 2, width / 2, 0.0, 1.0, 0.0, 1.0, 0.0,
                           n, *f, 0.0, f[1])
    open(path, "wb").write(out + struct.pack("<I", 0))


# ---- draw distances: probes, and the views that tell the rules apart (docs/TESTGROUND.md, "Draw distances")

PROBE_H = 6.0


def panel(a, b, step=10.0):
    """A wall PROBE_H tall standing on the grass from (x, z) a to b, seen from both sides: vertices and triangles."""
    n = max(1, round(math.dist(a, b) / step))
    rows = [[(a[0] + (b[0] - a[0]) * k / n, GRASS_Y + PROBE_H, a[1] + (b[1] - a[1]) * k / n),
             (a[0] + (b[0] - a[0]) * k / n, GRASS_Y, a[1] + (b[1] - a[1]) * k / n)] for k in range(n + 1)]
    side = (b[1] - a[1], 0.0, a[0] - b[0])
    v, t = strip(rows, facing=lambda p: side)
    back = [(p, [-c for c in nn], uv) for p, nn, uv in v]
    return v + back, t + [(x + len(v), z + len(v), y + len(v)) for x, y, z in t]


def look(name, eye, at):
    """A view (name x y z heading pitch, radians, as ac-sweep.py and open-ac --sweep read) from eye toward at."""
    d = [q - p for p, q in zip(eye, at)]
    return (name, *eye, math.atan2(d[0], d[2]), math.atan2(d[1], math.hypot(d[0], d[2])))


def probes():
    """The probes' meshes and the views. Each probe tells two rules for the distance apart: from the middle of the
    mesh's box, from the bounding sphere the file stores, from that sphere's surface, from the box's nearest point, in
    3D or across the ground, from the camera or from the car (at the straight's start, about 1 km from every probe)."""
    meshes, views = [], []
    eye = 1.5
    def m(name, verts_tris, lod, sphere=None):
        meshes.append(mesh(name, *verts_tris, 0, lod=lod, sphere=sphere))
    # long: 1 km along z, drawn to 300 m. From 20 m off its near end its middle is 500 m away, its sphere's surface
    # and the box's nearest point within 20 m.
    m("probe_long", panel((-400.0, -800.0), (-400.0, 200.0)), (0.0, 300.0))
    views.append(look("long_end", (-380.0, eye, -830.0), (-400.0, 3.0, -760.0)))
    # wide: 800 m along z, drawn to 300 m, seen square on from 350 m: the middle and the nearest point 350 m away,
    # inside the sphere (radius 400) its surface.
    m("probe_wide", panel((-400.0, 1000.0), (-400.0, 1800.0)), (0.0, 300.0))
    views.append(look("wide_side", (-750.0, eye, 1400.0), (-400.0, 3.0, 1400.0)))
    # stored: 20 m long, drawn to 300 m, its stored sphere 1 km ahead of it: seen from 100 m.
    m("probe_stored", panel((-710.0, -590.0), (-690.0, -590.0)), (0.0, 300.0), sphere=((-700.0, 3.0, 410.0), 15.0))
    views.append(look("stored_100", (-700.0, eye, -690.0), (-700.0, 3.0, -590.0)))
    # high: 20 m long, drawn to 300 m, seen from 280 m up and 200 m across: 342 m in 3D.
    m("probe_high", panel((-1010.0, -600.0), (-990.0, -600.0)), (0.0, 300.0))
    views.append(look("high_200_280", (-1000.0, 280.0, -800.0), (-1000.0, 3.0, -600.0)))
    # near: 20 m long, drawn from 100 m to 1 km: seen from 60 and 160 m.
    m("probe_near", panel((-1010.0, 400.0), (-990.0, 400.0)), (100.0, 1000.0))
    for d in (60, 160):
        views.append(look(f"near_{d:03d}", (-1000.0, eye, 400.0 - d), (-1000.0, 3.0, 400.0)))
    # edge: 20 m long, drawn to 300 m: seen from its middle's distance in steps about 300 m.
    m("probe_edge", panel((-1010.0, 1200.0), (-990.0, 1200.0)), (0.0, 300.0))
    for d in (150, 250, 290, 310, 350, 450, 600):
        views.append(look(f"edge_{d:03d}", (-1000.0, 3.0, 1200.0 - d), (-1000.0, 3.0, 1200.0)))
    # The rule the first views fit (the stored sphere's surface; inside it, nearer than lodIn 0) against the box's
    # nearest point: beside the long wall's middle, inside its sphere; the wide wall from 450 m, 50 m outside its own.
    views.append(look("long_side_100", (-500.0, eye, -300.0), (-400.0, 3.0, -300.0)))
    views.append(look("wide_side_450", (-850.0, eye, 1400.0), (-400.0, 3.0, 1400.0)))
    # The edge finer: the sphere's surface at 300 m falls 310.4 m from its middle.
    for d in (305, 309, 312, 315, 320):
        views.append(look(f"edge_{d:03d}", (-1000.0, 3.0, 1200.0 - d), (-1000.0, 3.0, 1200.0)))
    # Stored spheres moved along the view: 150 m beyond the wall (250 m away, drawn) and 400 m (500 m, not).
    m("probe_stored150", panel((-1310.0, -300.0), (-1290.0, -300.0)), (0.0, 300.0), sphere=((-1300.0, 3.0, -150.0), 10.0))
    views.append(look("stored150_100", (-1300.0, eye, -400.0), (-1300.0, 3.0, -300.0)))
    m("probe_stored400", panel((-1460.0, -300.0), (-1440.0, -300.0)), (0.0, 300.0), sphere=((-1450.0, 3.0, 100.0), 10.0))
    views.append(look("stored400_100", (-1450.0, eye, -400.0), (-1450.0, 3.0, -300.0)))
    # A stored radius larger than the wall (200 m) seen from 100 m: inside the sphere.
    m("probe_big_r", panel((-1310.0, 800.0), (-1290.0, 800.0)), (0.0, 300.0), sphere=((-1300.0, 3.0, 800.0), 200.0))
    views.append(look("big_r_100", (-1300.0, eye, 700.0), (-1300.0, 3.0, 800.0)))
    # A small wall stored with a 100 m radius, about its middle, seen from the edge's distances and further: where it is
    # cut against the edge's tells whether the radius counts (across the straight, nothing else in its views).
    m("probe_r100", panel((990.0, 1200.0), (1010.0, 1200.0)), (0.0, 300.0), sphere=((1000.0, 2.95, 1200.0), 100.0))
    for d in (390, 430, 470, 490, 510, 530, 570):
        views.append(look(f"r100_{d:03d}", (1000.0, 3.0, 1200.0 - d), (1000.0, 3.0, 1200.0)))
    # The edge's again, alone on its line (x 600) for the views from far that other FOVs want.
    m("probe_fov", panel((590.0, 1800.0), (610.0, 1800.0)), (0.0, 300.0))
    # Walls 100, 200 and 400 m long, drawn to 300 m, each on a line of its own: how a mesh's size enters the rule.
    m("probe_w100", panel((350.0, -900.0), (250.0, -900.0)), (0.0, 300.0))
    m("probe_w200", panel((1400.0, -900.0), (1200.0, -900.0)), (0.0, 300.0))
    m("probe_w400", panel((1000.0, 1950.0), (1400.0, 1950.0)), (0.0, 300.0))
    # A 20 m wall whose file gives it a 600 m radius about its middle: whether the radius that lengthens the reach is
    # the file's or the geometry's.
    m("probe_big_stored", panel((-1460.0, 1900.0), (-1440.0, 1900.0)), (0.0, 300.0), sphere=((-1450.0, 2.95, 1900.0), 600.0))
    return meshes, views


# ---- the multilayer lanes: ksMultilayer_fresnel_nm's detail normal map and its missing slots (docs/formats/assetto_corsa.md)

ML_X0, ML_GAP, ML_W, ML_Z0, ML_LEN = -40.0, 14.0, 10.0, 0.0, 60.0  # the first lane's center, between centers, its width


def ml_normal(nx, ny):
    """A tangent-space normal's texel: x along u, y along v, z out (each lane * 127.5 + 127.5)."""
    nz = math.sqrt(max(0.0, 1 - nx * nx - ny * ny))
    return tuple(int(round(c * 127.5 + 127.5)) for c in (nx, ny, nz)) + (255,)


ML_TILT = math.sin(math.radians(35))
ML_TILTS = ((ML_TILT, 0), (-ML_TILT, 0), (0, ML_TILT), (0, -ML_TILT))  # +u, -u, +v, -v
ML_PICTURES = {
    "ml_white.dds": dds_rgba(64, lambda x, y: (255, 255, 255, 255)),
    "ml_mask_r.dds": dds_rgba(64, lambda x, y: (255, 0, 0, 0)),
    "ml_mask_g.dds": dds_rgba(64, lambda x, y: (0, 255, 0, 0)),
    "ml_grey.dds": dds_rgba(64, lambda x, y: (160, 160, 160, 128)),
    "ml_red.dds": dds_rgba(64, lambda x, y: (200, 60, 60, 128)),
    "ml_nm_flat.dds": dds_rgba(64, lambda x, y: ml_normal(0, 0)),
    # Four stripes across u, tilted 35 degrees: towards +u, -u, +v (the picture's down), -v.
    "ml_nm_quad.dds": dds_rgba(64, lambda x, y: ml_normal(*ML_TILTS[x // 16])),
}
# Each lane: (name, the detail normal map or None, detailNMMult (u, v) or None, mask, the details given).
ML_LANES = [
    ("flat", "ml_nm_flat.dds", (1, 1), "ml_mask_r.dds", "RGBA"),
    ("nm_1_1", "ml_nm_quad.dds", (1, 1), "ml_mask_r.dds", "RGBA"),
    ("nm_2_8", "ml_nm_quad.dds", (2, 8), "ml_mask_r.dds", "RGBA"),
    ("nm_8_2", "ml_nm_quad.dds", (8, 2), "ml_mask_r.dds", "RGBA"),
    ("nm_0_0", "ml_nm_quad.dds", (0, 0), "ml_mask_r.dds", "RGBA"),
    ("no_nm", None, None, "ml_mask_r.dds", "RGBA"),
    ("only_r", None, None, "ml_mask_r.dds", "R"),
    ("missing_g", None, None, "ml_mask_g.dds", "R"),
]


def multilayer():
    """The lanes' meshes and materials, and a view down onto each (name x y z heading pitch)."""
    meshes, mats, views = [], [], []
    for i, (name, nm, nm_mult, mask, given) in enumerate(ML_LANES):
        xc = ML_X0 - i * ML_GAP
        values = {"ksAmbient": 0.2, "ksDiffuse": 0.25, "ksSpecular": 0.0, "ksSpecularEXP": 10.0, "ksEmissive": 0.0,
                  "ksAlphaRef": 0.0, "multR": 1.0, "multG": 1.0, "multB": 1.0, "multA": 1.0, "magicMult": 1.0,
                  "fresnelC": 0.0, "fresnelEXP": 0.0, "fresnelMaxLevel": 0.0, "tarmacSpecularMultiplier": 0.0}
        if nm_mult is not None:
            values["detailNMMult"] = tuple(float(v) for v in nm_mult)
        textures = {"txDiffuse": "ml_white.dds", "txMask": mask}
        for c in given:
            textures["txDetail" + c] = "ml_grey.dds" if c == "R" else "ml_red.dds"
        if nm:
            textures["txDetailNM"] = nm
        mats.append(shaded("ml_" + name, "ksMultilayer_fresnel_nm", values, textures))
        # u across the lane (0 at its +x edge, 1 at its -x edge), v along it (0 .. 6 over its 60 m).
        rows = [[(xc + ML_W / 2, ROAD_Y, z), (xc - ML_W / 2, ROAD_Y, z)] for z in (ML_Z0, ML_Z0 + ML_LEN)]
        meshes.append(mesh("ml_" + name, *strip(rows), i, tangent=(-1, 0, 0)))  # (u grows towards -x)
        views.append((f"ml_{name}", xc, ROAD_Y + 9.0, ML_Z0 - 4.0, 0.0, -math.radians(40)))
    return meshes, mats, views


def build(out):
    os.makedirs(out, exist_ok=True)
    name = os.path.basename(os.path.normpath(out))
    pics = list(PICTURES.items())
    mats = [material("road", "road.dds"), material("grass", "grass.dds"), material("wall", "wall.dds"),
            material("skidpad", "skidpad.dds")]
    ROAD, GRASS, WALL, SKID = range(4)
    nodes = []
    # The straight, in 50 m pieces.
    for k in range(42):
        z0, z1 = -100 + 50 * k, -100 + 50 * (k + 1)
        rows = [[(x, ROAD_Y, z) for x in (10.0, 0.0, -10.0)] for z in (z0, z1)]
        nodes.append(mesh(f"1ROAD_straight{k:02d}", *strip(rows), ROAD))
    # The hills, each its own lane, and walls along their raised parts.
    for i, grade in enumerate(HILLS):
        xc = HILL_X0 + i * HILL_GAP
        zs = [-20.0 + 0.5 * k for k in range(int((hill_end(grade) + 20) / 0.5) + 1)]
        hs = [hill_height(z, grade) for z in zs]
        rows = [[(xc + LANE_W / 2, ROAD_Y + h, z), (xc, ROAD_Y + h, z), (xc - LANE_W / 2, ROAD_Y + h, z)]
                for z, h in zip(zs, hs)]
        nodes.append(mesh(f"1ROAD_hill{grade:02d}", *strip(rows), ROAD))
        for side in (1, -1):
            x = xc + side * LANE_W / 2
            wall = [[(x, ROAD_Y + h + 1.2, z), (x, GRASS_Y, z)] for z, h in zip(zs, hs) if h > 0.05]
            if len(wall) > 1:
                v, t = strip(wall, facing=lambda p, xc=xc: (xc - p[0], 0.0, 0.0))
                nodes.append(mesh(f"1WALL_hill{grade:02d}{'L' if side > 0 else 'R'}", v, t, WALL, drawn=False))
                nodes.append(mesh(f"wall_hill{grade:02d}{'L' if side > 0 else 'R'}", v, t, WALL))
    # The skidpad.
    cx, cz, r, w = SKIDPAD
    rows = [[(cx + (r + d) * math.cos(a), ROAD_Y, cz + (r + d) * math.sin(a)) for d in (w / 2, 0.0, -w / 2)]
            for a in (2 * math.pi * k / 180 for k in range(181))]
    nodes.append(mesh("1ROAD_skidpad", *strip(rows), SKID))
    # The pad, in 50 m rows.
    px, pz, side = PAD
    xs = [px + side / 2 - 50.0 * k for k in range(int(side / 50) + 1)]
    for k in range(int(side / 50)):
        z0 = pz - side / 2 + 50.0 * k
        rows = [[(x, ROAD_Y, z) for x in xs] for z in (z0, z0 + 50.0)]
        nodes.append(mesh(f"1ROAD_pad{k:02d}", *strip(rows), ROAD))
    # The grass: a 3 km square in 100 m pieces.
    for gx in range(-15, 15):
        for gz in range(-10, 20):
            rows = [[(100.0 * (gx + 1), GRASS_Y, z), (100.0 * gx, GRASS_Y, z)] for z in (100.0 * gz, 100.0 * (gz + 1))]
            nodes.append(mesh(f"1GRASS_{gx + 15:02d}{gz + 10:02d}", *strip(rows), GRASS))
    # The timing line across the straight.
    nodes.append(transform("AC_TIME_0_L", place((10, ROAD_Y, 0), (0, 0, 1))))
    nodes.append(transform("AC_TIME_0_R", place((-10, ROAD_Y, 0), (0, 0, 1))))
    open(os.path.join(out, name + ".kn5"), "wb").write(kn5(nodes, mats, pics))

    # The layouts: each its start places in a small model of its own.
    def layout(lname, start, pit, hotlap, line, width, models=()):
        spawn = f"spawn_{lname}.kn5"
        # (With a material and a mesh: a model of places alone stops the game as it draws its first reflections.
        # The mesh a small square under the grass at the start.)
        sx, _, sz = start[0]
        marker = strip([[(sx + 0.5, GRASS_Y - 1, z), (sx - 0.5, GRASS_Y - 1, z)] for z in (sz - 0.5, sz + 0.5)])
        open(os.path.join(out, spawn), "wb").write(kn5([
            transform("AC_START_0", place(*start)), transform("AC_PIT_0", place(*pit)),
            transform("AC_HOTLAP_START_0", place(*hotlap)), mesh("marker", *marker, 0)],
            [material("marker", "grass.dds")], [("grass.dds", PICTURES["grass.dds"])]))
        open(os.path.join(out, f"models_{lname}.ini"), "w").write(
            f"[MODEL_0]\nFILE={name}.kn5\nPOSITION=0,0,0\nROTATION=0,0,0\n\n"
            f"[MODEL_1]\nFILE={spawn}\nPOSITION=0,0,0\nROTATION=0,0,0\n" +
            "".join(f"\n[MODEL_{2 + i}]\nFILE={f}\nPOSITION=0,0,0\nROTATION=0,0,0\n" for i, f in enumerate(models)))
        write_ai_line(os.path.join(out, lname, "ai", "fast_lane.ai"), line, width)
        data = os.path.join(out, lname, "data")
        os.makedirs(data, exist_ok=True)
        open(os.path.join(data, "lighting.ini"), "w").write("[LIGHTING]\nSUN_PITCH_ANGLE=35\nSUN_HEADING_ANGLE=0\n")
        # A camera for the replays and the start, 25 m to the side of the start and 6 m up, looking at it.
        (sx, sy, sz), _ = start
        eye = (sx - 25.0, sy + 6.0, sz)
        look = [sx - eye[0], sy - eye[1], sz - eye[2]]
        n = math.hypot(*look)
        look = [c / n for c in look]
        up = [-look[1] * look[0], 1 - look[1] * look[1], -look[1] * look[2]]
        n = math.hypot(*up)
        up = [c / n for c in up]
        def camera(fixed):
            return ("[HEADER]\nVERSION=3\nSET_NAME=Set 1\nCAMERA_COUNT=1\n\n[CAMERA_0]\nNAME=1\n"
                    f"POSITION={eye[0]:g} ,{eye[1]:g} ,{eye[2]:g}\nFORWARD={look[0]:g} ,{look[1]:g} ,{look[2]:g}\n"
                    f"UP={up[0]:g} ,{up[1]:g} ,{up[2]:g}\nMIN_FOV=30\nMAX_FOV=60\nIN_POINT=-1\nOUT_POINT=1\n"
                    "SHADOW_SPLIT0=10\nSHADOW_SPLIT1=40\nSHADOW_SPLIT2=180\nNEAR_PLANE=0.5\nFAR_PLANE=5000\n"
                    "MIN_EXPOSURE=0.45\nMAX_EXPOSURE=0.55\nDOF_FACTOR=0\nDOF_RANGE=10000\nDOF_FOCUS=0\nDOF_MANUAL=0\n"
                    f"SPLINE=\nSPLINE_ROTATION=0\nFOV_GAMMA=1\nSPLINE_ANIMATION_LENGTH=15\nIS_FIXED={fixed}\n")
        open(os.path.join(data, "cameras.ini"), "w").write(camera(0))
        open(os.path.join(data, "cameras_start.ini"), "w").write(camera(1))
        open(os.path.join(data, "crew.ini"), "w").write("[HEADER]\nSIDE=-1\n")
        # The map: the ground's square, 3 km, drawn at a pixel a metre and a half.
        open(os.path.join(data, "map.ini"), "w").write(
            "[PARAMETERS]\nWIDTH=3000\nHEIGHT=3000\nMARGIN=20\nSCALE_FACTOR=1.5\nMAX_SIZE=1600\n"
            "X_OFFSET=1500\nZ_OFFSET=1000\nDRAWING_SIZE=10\n")
        ui = os.path.join(out, "ui", lname)
        os.makedirs(ui, exist_ok=True)
        open(os.path.join(ui, "ui_track.json"), "w").write(
            '{"name": "open-ac test ground (%s)", "description": "open-ac\'s test track", "tags": [], '
            '"country": "", "city": "", "length": "2000", "width": "20", "pitboxes": "1", "run": "clockwise"}\n' % lname)

    layout("straight", ((0, ROAD_Y, -50), (0, 0, 1)), ((0, ROAD_Y, -50), (0, 0, 1)), ((0, ROAD_Y, -90), (0, 0, 1)),
           [(0.0, ROAD_Y, float(z)) for z in range(-90, 1900, 2)], 20.0)
    # Draw distances: the straight's start, and the probes in a model of their own (their views in the layout's folder).
    meshes, views = probes()
    open(os.path.join(out, "probes.kn5"), "wb").write(
        kn5(meshes, [material("probe", "probe.dds")], [("probe.dds", PICTURES["probe.dds"])]))
    layout("draw_distance", ((0, ROAD_Y, -50), (0, 0, 1)), ((0, ROAD_Y, -50), (0, 0, 1)), ((0, ROAD_Y, -90), (0, 0, 1)),
           [(0.0, ROAD_Y, float(z)) for z in range(-90, 1900, 2)], 20.0, models=["probes.kn5"])
    open(os.path.join(out, "draw_distance", "views.txt"), "w").write("".join("%s %.4f %.4f %.4f %.6f %.6f\n" % v for v in views))
    # The multilayer lanes: the straight's start, the lanes in a model of their own (their views in the layout's folder).
    meshes, ml_mats, views = multilayer()
    open(os.path.join(out, "multilayer.kn5"), "wb").write(kn5(meshes, ml_mats, list(ML_PICTURES.items())))
    layout("multilayer", ((0, ROAD_Y, -50), (0, 0, 1)), ((0, ROAD_Y, -50), (0, 0, 1)), ((0, ROAD_Y, -90), (0, 0, 1)),
           [(0.0, ROAD_Y, float(z)) for z in range(-90, 1900, 2)], 20.0, models=["multilayer.kn5"])
    open(os.path.join(out, "multilayer", "views.txt"), "w").write("".join("%s %.4f %.4f %.4f %.6f %.6f\n" % v for v in views))
    layout("pad", ((px, ROAD_Y, pz), (0, 0, 1)), ((px, ROAD_Y, pz), (0, 0, 1)), ((px, ROAD_Y, pz - side / 2 + 20), (0, 0, 1)),
           [(px, ROAD_Y, float(z)) for z in range(int(pz - side / 2 + 10), int(pz + side / 2 - 10), 2)], side)
    for i, grade in enumerate(HILLS):
        xc = HILL_X0 + i * HILL_GAP
        g = grade / 100.0
        zm = APPROACH + HILL_RISE / g / 2  # halfway up
        y = ROAD_Y + hill_height(zm, grade)
        layout(f"hill_{grade:02d}", ((xc, y, zm), (0, g, 1)), ((xc, y, zm), (0, -g, -1)),
               ((xc, ROAD_Y, APPROACH - 40), (0, 0, 1)),
               [(xc, ROAD_Y + hill_height(float(z), grade), float(z)) for z in range(int(APPROACH) - 40, int(hill_end(grade)), 2)],
               LANE_W)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    build(sys.argv[1])
