"""Procedural M1911 / M1911A1 model generator.

Outputs one .gmsh file per animated / swappable part into the output directory
and a small `gun.meta` text file with the pivots and attachment points the app
needs.  All meshes are authored in gun coordinates (millimetres):

    +x  muzzle direction        +y  shooter's left        +z  up
    origin: rear bottom edge of the slide, on the centre plane.
"""
import math
import os
import sys
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import meshlib as ml
from meshlib import Mesh, Part, Q, fillet, extrude, extrude_fillet, lathe, cyl, loft, helix_tube, thick_path, path_fillet, rect, circle

# ---------------------------------------------------------------------------
# Dimensions
# ---------------------------------------------------------------------------
RAKE = math.radians(18.0)
TAN, SIN, COS = math.tan(RAKE), math.sin(RAKE), math.cos(RAKE)
Z_BOTTOM = -109.0
FRAME_HW = 9.65
SLIDE_LEN = 186.0
SLIDE_HW = 11.65
BORE_Z = 14.6
SLIDE_TOP = BORE_Z + SLIDE_HW
BREECH_X = 57.0
MUZZLE_X = 187.6
SLIDE_TRAVEL = 56.0
DUST_FRONT = 172.0
DUST_BOTTOM = -9.8
PLUG_Z = -0.4
HAMMER_PIVOT = (4.5, -8.5)
HAMMER_COCK_DEG = 50.0
TRIGGER_TRAVEL = 3.2
GRIP_OUT = 15.95


def fstrap_x(z):
    """x of the front strap surface at height z."""
    return 55.5 + (z + 39.5) * TAN


def bstrap_x(z):
    return fstrap_x(z) - 53.6


def housing_front_x(z):
    return bstrap_x(z) + 13.35


def grip_pt(s, t):
    """Point in the grip plane: s = distance behind the front strap, t = distance down the grip axis."""
    return (55.5 - t * SIN - s * COS, -39.5 - t * COS + s * SIN)


# ---------------------------------------------------------------------------
# Slide
# ---------------------------------------------------------------------------
def tomb(hw, z0, zc, n_arc, hw_low=None, z_low=None):
    pts = []
    if hw_low is not None:
        # lower lobe (recoil spring tunnel): half round bottom centred on (0, z_low)
        n2 = max(6, n_arc // 2)
        for k in range(n2 + 1):
            a = math.pi + math.pi * k / n2
            pts.append((hw_low * math.cos(a), z_low + hw_low * math.sin(a)))
        pts.append((hw_low, z0))
        pts.append((hw, z0))
    else:
        pts.append((-hw, z0))
        pts.append((hw, z0))
    for k in range(n_arc + 1):
        a = math.pi * k / n_arc
        pts.append((hw * math.cos(a), zc + hw * math.sin(a)))
    return np.array(pts)


def loft3(rings, cap0=True, cap1=True):
    """rings: list of (n,3) arrays with identical n.  Caps are planar in (y, z)."""
    n = len(rings[0])
    V = np.vstack(rings)
    F = []
    for s in range(len(rings) - 1):
        b0, b1 = s * n, (s + 1) * n
        for i in range(n):
            j = (i + 1) % n
            F.append((b0 + i, b0 + j, b1 + j))
            F.append((b0 + i, b1 + j, b1 + i))
    for (s, on) in ((0, cap0), (len(rings) - 1, cap1)):
        if not on:
            continue
        p = rings[s][:, 1:3]
        base = s * n
        _, tris = ml._tri_with_holes(p, [])
        for t in tris:
            p0, p1, p2 = p[t[0]], p[t[1]], p[t[2]]
            ar = (p1[0] - p0[0]) * (p2[1] - p0[1]) - (p1[1] - p0[1]) * (p2[0] - p0[0])
            if (ar > 0) != (s == len(rings) - 1):
                F.append((base + t[0], base + t[2], base + t[1]))
            else:
                F.append((base + t[0], base + t[1], base + t[2]))
    return Mesh(V, np.array(F, np.int64))


def build_slide(q):
    n_arc = q.cyl // 2
    # the slide rail rides 0.15 mm below the top of the frame so that no see-through seam
    # (showing the recoil spring) opens between the two parts
    sec = tomb(SLIDE_HW, -0.15, BORE_Z, n_arc)

    def ring(x, ins=0.0, shear=0.0):
        p = ml.inset(sec, None, ins) if ins > 1e-9 else sec
        xs = x + shear * np.clip(p[:, 1] / SLIDE_TOP, 0.0, 1.0)
        return np.stack([xs, p[:, 0], p[:, 1]], axis=1)

    rings = []
    rr = 0.7
    for k in range(q.rim + 1):
        ph = (k / q.rim) * (math.pi / 2.0)
        rings.append(ring(rr * (1.0 - math.cos(ph)), rr * (1.0 - math.sin(ph)), 4.0))
    fr = 1.1
    for k in range(q.rim + 1):
        ph = (k / q.rim) * (math.pi / 2.0)
        rings.append(ring(SLIDE_LEN - fr * (1.0 - math.cos(ph)), fr * (1.0 - math.sin(ph))))
    body = loft3(rings).orient()

    # lower nose lobe around the recoil spring plug
    n2 = max(8, q.cyl // 3)
    lobe_pts = [(-6.6, 3.0)]
    for k in range(n2 + 1):
        a = math.pi + math.pi * k / n2
        lobe_pts.append((6.6 * math.cos(a), PLUG_Z + 6.6 * math.sin(a)))
    lobe_pts.append((6.6, 3.0))
    lobe = extrude(np.array(lobe_pts), DUST_FRONT + 0.3, SLIDE_LEN - 0.05, axis='x', rim=0.5, segs=max(2, q.rim - 1))
    body = body.union(lobe)

    # sights
    rs = extrude_fillet([(21.5, 24.0), (21.5, 29.9), (27.0, 30.15), (38.5, 26.9), (39.2, 24.0)],
                        [0, 0.7, 2.0, 1.0, 0], -6.5, 6.5, axis='y', rim=0.5, segs=2, arc=q.arc)
    fs = extrude_fillet([(173.6, 25.2), (173.6, 27.6), (176.0, 29.35), (179.3, 29.35), (181.4, 27.0), (181.4, 25.2)],
                        [0, 1.0, 1.2, 1.2, 0.8, 0], -1.1, 1.1, axis='y', rim=0.3, segs=2, arc=q.arc)
    body = body.union(rs, fs)

    # barrel bushing (keyhole shaped flange) and recoil spring plug
    c1, c2 = circle(9.0, q.cyl, 0.0, BORE_Z), circle(7.3, q.cyl, 0.0, PLUG_Z)
    pts = np.vstack([c1, c2])
    hull = ml.sgeom.MultiPoint([tuple(p) for p in pts]).convex_hull
    bush_poly = np.array(hull.exterior.coords[:-1])
    bushing = extrude(bush_poly, SLIDE_LEN - 0.6, SLIDE_LEN + 0.75, axis='x', rim=0.35, segs=2)
    plug_prof = [(0.0, SLIDE_LEN - 0.5), (5.7, SLIDE_LEN - 0.5), (5.7, SLIDE_LEN + 0.5)]
    nd = q.fine + 3
    for k in range(1, nd + 1):
        ph = (k / nd) * (math.pi / 2.0)
        plug_prof.append((5.7 * math.cos(ph), SLIDE_LEN + 0.5 + 1.05 * math.sin(ph)))
    plug = lathe(plug_prof, axis='x', segs=q.cyl, cx=0.0, cy=PLUG_Z)
    body = body.union(bushing, plug)

    # hollow interior + barrel channel
    cav = ml.box(BREECH_X, -7.8, -6.0, SLIDE_LEN - 1.2, 7.8, 21.4)
    chan = cyl(7.55, BREECH_X + 0.5, SLIDE_LEN + 3.0, axis='x', segs=q.cyl, cy=BORE_Z)
    body = body.diff(cav, chan)

    # ejection port (right side, wraps over the top)
    port = extrude_fillet([(BREECH_X, 12.4), (90.0, 12.4), (90.0, 40.0), (BREECH_X, 40.0)],
                          [2.6, 2.6, 0, 0], -20.0, 3.4, axis='y', arc=q.arc)
    body = body.diff(port)

    # cocking serrations (both sides), slightly raked
    cut = []
    pitch, wid, depth = 1.5, 0.95, 0.55
    for i in range(19):
        x0 = 8.5 + i * pitch
        poly = [(x0, 0.9), (x0 + wid, 0.9), (x0 + wid + 2.0, 16.6), (x0 + 2.0, 16.6)]
        cut.append(extrude(np.array(poly), SLIDE_HW - depth, SLIDE_HW + 2.0, axis='y'))
        cut.append(extrude(np.array(poly), -SLIDE_HW - 2.0, -SLIDE_HW + depth, axis='y'))
    body = body.diff(*cut)
    return body


# ---------------------------------------------------------------------------
# Barrel / spring
# ---------------------------------------------------------------------------
def build_barrel(q):
    prof = [(0.0, BREECH_X), (9.25, BREECH_X), (9.25, 74.5), (7.35, 76.6), (7.35, MUZZLE_X - 1.0),
            (6.95, MUZZLE_X), (5.73, MUZZLE_X), (5.73, MUZZLE_X - 0.4), (0.0, MUZZLE_X - 0.4)]
    outer = lathe(prof, axis='x', segs=q.cyl, cy=BORE_Z)
    bore = lathe([(5.73, MUZZLE_X - 0.4), (5.73, MUZZLE_X - 18.0), (0.0, MUZZLE_X - 18.0)], axis='x', segs=q.cyl, cy=BORE_Z)
    bore.F = bore.F[:, ::-1].copy()
    return outer, bore


def build_spring(q):
    rod = cyl(3.0, 73.0, 183.0, axis='x', segs=max(12, q.cyl // 2), chamfer=0.5, cy=PLUG_Z)
    head = cyl(4.6, 73.0, 76.0, axis='x', segs=max(12, q.cyl // 2), chamfer=0.3, cy=PLUG_Z)
    spring = helix_tube(76.0, 183.5, 4.35, 0.62, 23, segs=q.helix, sides=max(6, q.helix // 2 + 2), cz=PLUG_Z)
    return rod + head, spring


# ---------------------------------------------------------------------------
# Frame and controls
# ---------------------------------------------------------------------------
def build_frame(q):
    pts = [
        (2.0, 0.0, 0.0),
        (DUST_FRONT, 0.0, 0.0),
        (DUST_FRONT, DUST_BOTTOM, 1.6),
        (98.5, DUST_BOTTOM, 0.8),
        (98.5, -14.6, 0.8),
        (fstrap_x(-14.6), -14.6, 0.0),
        (fstrap_x(Z_BOTTOM), Z_BOTTOM, 2.2),
        (housing_front_x(Z_BOTTOM), Z_BOTTOM, 0.0),
        (housing_front_x(-60.0), -60.0, 0.0),
        (9.6, -14.0, 0.0),
        (2.0, -9.5, 0.0),
    ]
    radii = [p[2] for p in pts]
    body = extrude_fillet([(p[0], p[1]) for p in pts], radii, -FRAME_HW, FRAME_HW, axis='y', rim=0.7,
                          segs=max(2, q.rim - 1), arc=q.arc)

    # trigger guard: band swept along a filleted centre line
    jx = fstrap_x(-37.35) - 1.84
    path = path_fillet([(96.85, -7.0), (96.85, -37.35), (jx, -37.35), (jx + 13.0 * SIN, -37.35 + 13.0 * COS)],
                       [0, 8.35, 5.5, 0], q.arc)
    band = thick_path(path, 2.15, res=max(3, q.arc // 2))
    guard = extrude(band, -5.6, 5.6, axis='y', rim=1.25, segs=max(2, q.rim))
    frame = body.union(guard)

    # magazine well mouth (shallow dark recess seen from below in the preview)
    well = extrude([(fstrap_x(Z_BOTTOM) - 4.4, Z_BOTTOM - 1.0), (fstrap_x(Z_BOTTOM) - 39.4, Z_BOTTOM - 1.0),
                    (fstrap_x(Z_BOTTOM - 30.0) - 39.4, Z_BOTTOM + 30.0), (fstrap_x(Z_BOTTOM - 30.0) - 4.4, Z_BOTTOM + 30.0)],
                   -7.2, 7.2, axis='y')
    frame = frame.diff(well)

    # pins visible on both sides
    pins = []
    for (px, pz, pr) in [(HAMMER_PIVOT[0], HAMMER_PIVOT[1], 2.4), (10.5, -21.5, 1.6),
                         (housing_front_x(-73.0) + 6.6, -73.0, 1.6), (bstrap_x(-52.0) + 9.5, -52.0, 1.6),
                         (72.0, -5.0, 3.0), (60.3, -21.0, 3.3)]:
        pins.append(cyl(pr, -FRAME_HW - 0.18, -FRAME_HW + 0.6, axis='y', segs=max(12, q.cyl // 2), chamfer=0.18, cx=px, cy=pz))
        if abs(px - 72.0) > 0.1:
            pins.append(cyl(pr, FRAME_HW - 0.6, FRAME_HW + 0.18, axis='y', segs=max(12, q.cyl // 2), chamfer=0.18, cx=px, cy=pz))
    frame = frame.union(*pins)
    return frame


def build_trigger(q, short):
    if short:
        pts = [(77.6, -11.5, 0), (76.2, -18.0, 3), (76.7, -23.6, 3), (78.2, -27.6, 1.2), (75.0, -28.8, 1.0),
               (72.3, -24.0, 4), (71.4, -18.0, 3), (71.0, -11.5, 0)]
    else:
        pts = [(77.6, -11.5, 0), (76.0, -20.0, 4), (76.4, -27.5, 4), (78.3, -32.6, 1.2), (74.8, -33.8, 1.0),
               (72.0, -28.0, 5), (71.4, -20.0, 4), (71.0, -11.5, 0)]
    trig = extrude_fillet([(p[0], p[1]) for p in pts], [p[2] for p in pts], -3.2, 3.2, axis='y', rim=0.6,
                          segs=max(2, q.rim - 1), arc=q.arc)
    # vertical grooves on the finger face
    cut = []
    for i in range(9 if not short else 6):
        zz = -15.5 - i * 1.9
        cut.append(ml.box(75.2, -4.0, zz, 80.0, 4.0, zz + 0.7))
    return trig.diff(*cut)


def build_hammer(q, wide):
    px, pz = HAMMER_PIVOT
    if wide:
        tip = (-12.2, 21.6)
        tipb = (-12.6, 19.0)
        spur_hw = 5.3
    else:
        tip = (-15.6, 22.0)
        tipb = (-16.1, 19.4)
        spur_hw = 4.3
    body = extrude_fillet([(1.6, -12.8), (8.6, -10.6), (8.0, -2.0), (0.5, 1.0), (3.2, 21.4), (4.6, 24.2), (-2.5, 24.6),
                           (-7.0, 22.0), (-5.0, 14.0), (-3.4, 5.0), (-2.6, -6.0)],
                          [3.0, 3.0, 0, 1.0, 0.5, 1.5, 2.5, 3.0, 3.0, 4.0, 2.0], -3.6, 3.6, axis='y', rim=0.5,
                          segs=max(2, q.rim - 1), arc=q.arc)
    spur = extrude_fillet([(-1.5, 20.0), (-1.5, 24.8), tip, tipb, (-7.0, 18.2), (-6.0, 15.0)],
                          [0, 1.0, 1.1, 1.1, 2.0, 0], -spur_hw, spur_hw, axis='y', rim=0.6, segs=max(2, q.rim - 1), arc=q.arc)
    ham = body.union(spur)
    # grip grooves on top of the spur
    cut = []
    x = tip[0] + 1.2
    i = 0
    while x < -2.5:
        zt = 24.8 + (x + 1.5) * (tip[1] - 24.8) / (tip[0] + 1.5)
        cut.append(ml.box(x, -spur_hw - 1, zt - 0.38, x + 0.55, spur_hw + 1, zt + 2.0))
        x += 1.25
        i += 1
    ham = ham.diff(*cut)
    return ham


def build_grip_safety(q):
    pts = [
        (housing_front_x(-60.0) + 0.7, -60.6, 0),
        (10.2, -13.6, 0),
        (5.0, -10.2, 3.0),
        (-11.2, -6.4, 1.6),
        (-12.4, -9.0, 1.6),
        (-7.2, -15.0, 6.0),
        (-3.6, -24.0, 10.0),
        (-3.2, -38.0, 12.0),
        (bstrap_x(-60.0), -60.0, 8.0),
        (bstrap_x(-60.0) + 4.0, -61.2, 0),
    ]
    gs = extrude_fillet([(p[0], p[1]) for p in pts], [p[2] for p in pts], -7.4, 7.4, axis='y', rim=0.9,
                        segs=max(2, q.rim - 1), arc=q.arc)
    return gs


def build_msh(q, arched):
    xb0, xb1 = bstrap_x(Z_BOTTOM), bstrap_x(-60.0)
    xf0, xf1 = housing_front_x(Z_BOTTOM) + 0.6, housing_front_x(-60.0) + 0.6
    hw = FRAME_HW + 0.12
    if arched:
        pts = [(xf0, Z_BOTTOM, 0), (xf1, -60.0, 0), (xb1, -60.0, 2.0), (xb1 - 3.6, -74.0, 40.0),
               (xb0 - 4.2, -98.0, 30.0), (xb0 - 3.6, Z_BOTTOM + 2.0, 4.0), (xb0 + 3.0, Z_BOTTOM, 2.0)]
    else:
        pts = [(xf0, Z_BOTTOM, 0), (xf1, -60.0, 0), (xb1, -60.0, 0), (xb0, Z_BOTTOM, 1.6)]
    msh = extrude_fillet([(p[0], p[1]) for p in pts], [p[2] for p in pts], -hw, hw, axis='y', rim=0.7,
                         segs=max(2, q.rim - 1), arc=q.arc)
    # vertical grooves on the back strap
    cut = []
    n = 15
    for i in range(n):
        t = (i + 0.5) / n
        zc = -62.5 - t * 43.0
        if arched:
            xc = bstrap_x(zc) - 3.9 * math.sin(math.pi * min(1.0, max(0.0, (-60.0 - zc) / 49.0))) ** 0.8
        else:
            xc = bstrap_x(zc)
        cut.append(ml.box(xc - 0.45, -hw - 1, zc - 0.55, xc + 6.0, hw + 1, zc + 0.55))
    msh = msh.diff(*cut)
    if not arched:
        # lanyard loop
        lp = path_fillet([(xb0 + 7.5, Z_BOTTOM + 1.0), (xb0 + 7.5, Z_BOTTOM - 6.2), (xb0 + 1.2, Z_BOTTOM - 6.2),
                          (xb0 + 1.2, Z_BOTTOM + 3.5)], [0, 2.6, 2.6, 0], q.arc)
        band = thick_path(lp, 1.05, res=max(3, q.arc // 2))
        loop = extrude(band, -4.6, 4.6, axis='y', rim=0.6, segs=2)
        msh = msh.union(loop)
    return msh


def build_slide_stop(q):
    boss = cyl(3.7, FRAME_HW - 0.5, FRAME_HW + 2.3, axis='y', segs=max(16, q.cyl // 2), chamfer=0.4, cx=72.0, cy=-5.0)
    bar = extrude_fillet([(70.0, -7.4), (99.0, -7.0), (99.0, -3.0), (70.0, -2.4)], [1.5, 0, 0, 1.5], FRAME_HW - 0.5,
                         FRAME_HW + 1.3, axis='y', rim=0.4, segs=2, arc=q.arc)
    pad = extrude_fillet([(96.5, -9.0), (109.5, -8.6), (110.5, -5.0), (109.0, -1.6), (96.5, -1.8)],
                         [1.2, 1.5, 1.5, 1.5, 1.2], FRAME_HW - 0.5, FRAME_HW + 2.9, axis='y', rim=0.6, segs=max(2, q.rim - 1), arc=q.arc)
    return boss.union(bar, pad)


def build_thumb_safety(q):
    plate = extrude_fillet([(6.0, -17.2), (29.5, -16.0), (31.0, -12.4), (27.0, -9.4), (7.0, -9.4)],
                           [2.5, 2.0, 1.5, 2.0, 2.5], FRAME_HW - 0.5, FRAME_HW + 1.5, axis='y', rim=0.5, segs=2, arc=q.arc)
    ledge = extrude_fillet([(21.0, -16.0), (30.2, -15.2), (30.8, -12.0), (27.6, -10.2), (21.0, -10.4)],
                           [1.0, 1.2, 1.2, 1.2, 1.0], FRAME_HW, FRAME_HW + 4.9, axis='y', rim=0.9, segs=max(2, q.rim - 1), arc=q.arc)
    pin = cyl(2.0, FRAME_HW - 0.5, FRAME_HW + 1.9, axis='y', segs=max(12, q.cyl // 2), chamfer=0.3, cx=9.0, cy=-13.2)
    return plate.union(ledge, pin)


def build_mag_release(q):
    return cyl(3.9, FRAME_HW - 0.5, FRAME_HW + 2.3, axis='y', segs=max(16, q.cyl // 2), chamfer=0.45, cx=60.3, cy=-21.0)


# ---------------------------------------------------------------------------
# Grips
# ---------------------------------------------------------------------------
GRIP_SCREWS = [grip_pt(19.0, 7.0), grip_pt(19.0, 54.0)]


def build_grip(q):
    tf = 1.5
    pts = [
        (fstrap_x(-20.0) - tf, -20.0, 2.6),
        (housing_front_x(-27.5) + tf, -27.5, 3.2),
        (housing_front_x(-103.0) + tf, -103.0, 3.4),
        (fstrap_x(-103.0) - tf, -103.0, 3.0),
    ]
    panel = extrude_fillet([(p[0], p[1]) for p in pts], [p[2] for p in pts], FRAME_HW - 0.3, GRIP_OUT, axis='y',
                           rim=0.0, rim_b=3.2, segs=max(4, q.rim + 3), arc=q.arc)
    screws = []
    for i, (sx, sz) in enumerate(GRIP_SCREWS):
        head = lathe([(0.0, GRIP_OUT - 1.0), (2.9, GRIP_OUT - 1.0), (2.9, GRIP_OUT + 0.15), (2.45, GRIP_OUT + 0.5), (0.0, GRIP_OUT + 0.62)],
                     axis='y', segs=max(16, q.cyl // 2), cx=sx, cy=sz)
        slot = ml.box(-4.0, GRIP_OUT + 0.15, -0.32, 4.0, GRIP_OUT + 1.0, 0.32)
        slot.rotate('y', 28.0 if i == 0 else -52.0, origin=(0.0, 0.0, 0.0))
        slot.translate(sx, 0.0, sz)
        screws.append(head.diff(slot))
    return panel, screws[0] + screws[1]


# ---------------------------------------------------------------------------
# Magazine and cartridges
# ---------------------------------------------------------------------------
MAG_TOP = -2.0


def mag_wall(z, front):
    return fstrap_x(z) - (3.79 if front else 40.06)


def build_cartridge(q, fired=False):
    seg = max(16, q.cyl)
    case = [(0.0, 0.0), (5.55, 0.0), (6.1, 0.5), (6.1, 1.25), (5.3, 1.5), (5.3, 2.55), (6.05, 3.3), (6.0, 22.8)]
    if fired:
        case += [(5.62, 22.8), (5.62, 4.2), (0.0, 4.2)]
        brass = lathe(case, axis='x', segs=seg)
        inner = lathe([(5.62, 22.8), (5.62, 4.2), (0.0, 4.2)], axis='x', segs=seg)
        inner.F = inner.F[:, ::-1].copy()
        primer = lathe([(0.0, -0.06), (2.6, -0.06), (2.75, 0.1), (2.75, 0.5), (0.0, 0.5)], axis='x', segs=max(12, seg // 2))
        return brass, inner, primer, None
    case += [(5.73, 22.8), (5.73, 22.0), (0.0, 22.0)]
    brass = lathe(case, axis='x', segs=seg)
    nb = q.fine + 4
    bul = [(0.0, 22.0), (5.73, 22.0)]
    for k in range(nb + 1):
        a = (k / nb) * (math.pi / 2.0)
        bul.append((5.73 * math.cos(a), 22.8 + 9.6 * math.sin(a)))
    bullet = lathe(bul, axis='x', segs=seg)
    primer = lathe([(0.0, -0.06), (2.6, -0.06), (2.75, 0.1), (2.75, 0.5), (0.0, 0.5)], axis='x', segs=max(12, seg // 2))
    return brass, None, primer, bullet


def build_magazine(q, loaded):
    zb = Z_BOTTOM
    body = extrude([(mag_wall(zb, True), zb), (mag_wall(zb, False), zb), (mag_wall(MAG_TOP, False), MAG_TOP),
                    (mag_wall(MAG_TOP, True), MAG_TOP)], -6.9, 6.9, axis='y', rim=0.9, segs=max(2, q.rim - 1))
    top = mag_wall(MAG_TOP, True)
    chan = ml.box(top - 36.0, -6.25, -23.0, top + 2.0, 6.25, 5.0)
    body = body.diff(chan)
    lips = []
    for s in (-1.0, 1.0):
        lips.append(ml.box(top - 36.0, min(s * 3.7, s * 6.9), -4.6, top - 12.5, max(s * 3.7, s * 6.9), MAG_TOP + 0.6))
    body = body.union(*lips)
    # witness holes on the right side
    cut = []
    for i in range(5):
        zz = -22.0 - i * 17.0
        xc = mag_wall(zz, False) + 6.0
        cut.append(cyl(1.5, -8.0, -6.2, axis='y', segs=12, cx=xc, cy=zz))
    body = body.diff(*cut)
    plate = extrude_fillet([(mag_wall(zb, False) - 1.3, zb - 2.4), (mag_wall(zb, True) + 1.5, zb - 2.4),
                            (mag_wall(zb, True) + 1.5, zb + 0.05), (mag_wall(zb, False) - 1.3, zb + 0.05)],
                           [1.4, 1.4, 0.3, 0.3], -7.8, 7.8, axis='y', rim=0.7, segs=max(2, q.rim - 1), arc=q.arc)
    m = body.union(plate)
    extra = None
    if loaded:
        brass, _, primer, bullet = build_cartridge(q)
        rounds = []
        for (yy, zz) in ((1.3, -7.3), (-1.3, -19.0)):
            x0 = mag_wall(zz, False) + 1.3
            for mm in (brass, primer, bullet):
                c = mm.copy().translate(x0, yy, zz)
                rounds.append((mm is brass, mm is primer, c))
        extra = rounds
    else:
        extra = extrude_fillet([(mag_wall(-14.0, False) + 0.6, -14.0), (mag_wall(-9.5, False) + 0.6, -5.2),
                                (mag_wall(-5.2, True) - 2.0, -5.2), (mag_wall(-14.0, True) - 2.0, -14.0)],
                               [0, 1.5, 1.5, 0], -6.1, 6.1, axis='y', rim=0.4, segs=2, arc=q.arc)
    return m, extra


# ---------------------------------------------------------------------------
# Laser module (trigger-guard / dust-cover mounted)
# ---------------------------------------------------------------------------
LASER_APERTURE = (153.6, 0.0, -17.2)


def build_laser(q):
    body = extrude_fillet([(103.0, -9.7), (152.0, -9.7), (152.0, -24.2), (103.0, -24.2)], [0.4, 1.2, 2.2, 2.2],
                          -9.9, 9.9, axis='y', rim=1.0, segs=max(2, q.rim - 1), arc=q.arc)
    emit = cyl(3.1, 150.0, 153.2, axis='x', segs=max(16, q.cyl // 2), chamfer=0.4, cy=LASER_APERTURE[2])
    screws = []
    for sx in (112.0, 143.0):
        screws.append(cyl(1.7, -9.9 - 0.25, -9.0, axis='y', segs=max(12, q.cyl // 2), chamfer=0.2, cx=sx, cy=-16.8))
    body = body.union(emit, *screws)
    lens = cyl(2.2, 152.6, 153.35, axis='x', segs=max(16, q.cyl // 2), cy=LASER_APERTURE[2])
    pad = extrude_fillet([(100.6, -21.0), (103.4, -21.0), (103.4, -13.2), (100.6, -13.2)], [1.0, 0, 0, 1.0],
                         -4.4, 4.4, axis='y', rim=0.5, segs=2, arc=q.arc)
    return body, lens, pad


# ---------------------------------------------------------------------------
# Assembly / export
# ---------------------------------------------------------------------------
def build_all(qname):
    q = Q(qname)
    out = {}
    stats = {}

    def emit(name, fn):
        p = Part(name)
        fn(p)
        out[name] = p
        stats[name] = p.tris()

    emit('slide', lambda p: p.add('steel', build_slide(q)))

    def barrel(p):
        o, b = build_barrel(q)
        p.add('barrel', o)
        p.add('bore', b)
    emit('barrel', barrel)

    def spring(p):
        rod, sp = build_spring(q)
        p.add('spring', rod)
        p.add('spring', sp)
    emit('spring', spring)

    emit('frame', lambda p: p.add('steel', build_frame(q)))
    emit('trigger_long', lambda p: p.add('steel', build_trigger(q, False)))
    emit('trigger_short', lambda p: p.add('steel', build_trigger(q, True)))
    emit('hammer_spur', lambda p: p.add('steel', build_hammer(q, False)))
    emit('hammer_a1', lambda p: p.add('steel', build_hammer(q, True)))
    emit('grip_safety', lambda p: p.add('steel', build_grip_safety(q)))
    emit('msh_flat', lambda p: p.add('steel', build_msh(q, False)))
    emit('msh_arched', lambda p: p.add('steel', build_msh(q, True)))
    emit('slide_stop', lambda p: p.add('steel', build_slide_stop(q)))
    emit('thumb_safety', lambda p: p.add('steel', build_thumb_safety(q)))
    emit('mag_release', lambda p: p.add('steel', build_mag_release(q)))

    def grip(p):
        panel, screws = build_grip(q)
        p.add('grip', panel)
        p.add('grip', panel.copy().mirror_y())
        p.add('grip_screw', screws)
        p.add('grip_screw', screws.copy().mirror_y())
    emit('grip', grip)

    def mag_loaded(p):
        m, rounds = build_magazine(q, True)
        p.add('mag', m)
        for (is_b, is_p, mm) in rounds:
            p.add('brass' if is_b else ('primer' if is_p else 'copper'), mm)
    emit('mag_loaded', mag_loaded)

    def mag_empty(p):
        m, fol = build_magazine(q, False)
        p.add('mag', m)
        p.add('mag', fol)
    emit('mag_empty', mag_empty)

    def cartridge(p):
        brass, _, primer, bullet = build_cartridge(q)
        p.add('brass', brass)
        p.add('primer', primer)
        p.add('copper', bullet)
    emit('cartridge', cartridge)

    def casing(p):
        brass, inner, primer, _ = build_cartridge(q, True)
        p.add('brass', brass)
        p.add('bore', inner)
        p.add('primer', primer)
    emit('casing', casing)

    def laser(p):
        body, lens, pad = build_laser(q)
        p.add('laser_body', body)
        p.add('laser_lens', lens)
        p.add('rubber', pad)
    emit('laser', laser)
    return out, stats


META = [
    ('slide_travel', SLIDE_TRAVEL),
    ('hammer_pivot', HAMMER_PIVOT[0], 0.0, HAMMER_PIVOT[1]),
    ('hammer_cock_deg', HAMMER_COCK_DEG),
    ('trigger_travel', TRIGGER_TRAVEL),
    ('muzzle', MUZZLE_X, 0.0, BORE_Z),
    ('eject_port', 73.0, -SLIDE_HW, 20.0),
    ('breech', BREECH_X, 0.0, BORE_Z),
    ('mag_axis', -SIN, 0.0, -COS),
    ('mag_ref', 55.5, 0.0, -39.5),
    ('mag_seat', fstrap_x(Z_BOTTOM) - 21.9, 0.0, Z_BOTTOM),
    ('mag_out_dist', 128.0),
    ('laser', LASER_APERTURE[0], LASER_APERTURE[1], LASER_APERTURE[2]),
    ('spring_x0', 76.0),
    ('spring_x1', 183.5),
    ('grip_half_width', GRIP_OUT + 0.6),
    ('bbox_min', -17.0, -GRIP_OUT - 0.6, Z_BOTTOM - 2.4),
    ('bbox_max', MUZZLE_X, GRIP_OUT + 0.6, 30.2),
]


def main():
    outdir = sys.argv[1]
    lods = sys.argv[2].split(',') if len(sys.argv) > 2 else ['low', 'mid', 'high']
    os.makedirs(outdir, exist_ok=True)
    for lod in lods:
        d = os.path.join(outdir, lod)
        os.makedirs(d, exist_ok=True)
        parts, stats = build_all(lod)
        total = 0
        for name, p in parts.items():
            total += p.export(os.path.join(d, name + '.gmsh'))
        print(f'[{lod}] total triangles: {total}')
        for k, v in stats.items():
            print(f'    {k:16s} {v}')
    with open(os.path.join(outdir, 'gun.meta'), 'w') as f:
        for m in META:
            f.write(' '.join(str(x) for x in m) + '\n')


if __name__ == '__main__':
    main()
