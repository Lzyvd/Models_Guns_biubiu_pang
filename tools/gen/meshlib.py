"""Small procedural-modelling toolkit used by the gun / prop generators.

Everything is plain numpy.  2D profiles are built in (u, v), extruded along a
third axis with rounded rims, revolved, lofted, and combined with robust CSG
(manifold3d).  Normals are produced with a crease-angle filter.
"""
import math
import numpy as np
import manifold3d as m3d
import mapbox_earcut as earcut
import shapely.geometry as sgeom
import shapely.ops as sops

TAU = 2.0 * math.pi


class Q:
    """Tessellation preset."""

    def __init__(self, name):
        self.name = name
        if name == 'low':
            self.arc, self.rim, self.cyl, self.helix, self.fine = 3, 2, 20, 8, 2
        elif name == 'mid':
            self.arc, self.rim, self.cyl, self.helix, self.fine = 6, 3, 40, 12, 4
        else:
            self.arc, self.rim, self.cyl, self.helix, self.fine = 10, 5, 72, 16, 6


# --------------------------------------------------------------------------
# Mesh container
# --------------------------------------------------------------------------
class Mesh:
    def __init__(self, V=None, F=None):
        self.V = np.zeros((0, 3), np.float64) if V is None else np.asarray(V, np.float64).reshape(-1, 3).copy()
        self.F = np.zeros((0, 3), np.int64) if F is None else np.asarray(F, np.int64).reshape(-1, 3).copy()

    def copy(self):
        return Mesh(self.V, self.F)

    def __add__(self, o):
        if o is None:
            return self.copy()
        V = np.vstack([self.V, o.V])
        F = np.vstack([self.F, o.F + len(self.V)])
        return Mesh(V, F)

    def translate(self, x=0.0, y=0.0, z=0.0):
        self.V = self.V + np.array([x, y, z], np.float64)
        return self

    def scale(self, sx=1.0, sy=1.0, sz=1.0):
        self.V = self.V * np.array([sx, sy, sz], np.float64)
        if sx * sy * sz < 0:
            self.F = self.F[:, ::-1].copy()
        return self

    def mirror_y(self):
        return self.scale(1.0, -1.0, 1.0)

    def rotate(self, axis, deg, origin=(0.0, 0.0, 0.0)):
        c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
        if axis == 'x':
            R = np.array([[1, 0, 0], [0, c, -s], [0, s, c]])
        elif axis == 'y':
            R = np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])
        else:
            R = np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])
        o = np.array(origin, np.float64)
        self.V = (self.V - o) @ R.T + o
        return self

    def bounds(self):
        return self.V.min(axis=0), self.V.max(axis=0)

    def volume(self):
        a, b, c = self.V[self.F[:, 0]], self.V[self.F[:, 1]], self.V[self.F[:, 2]]
        return float(np.einsum('ij,ij->i', a, np.cross(b, c)).sum() / 6.0)

    def orient(self):
        """Make the mesh outward facing (positive signed volume)."""
        if self.volume() < 0:
            self.F = self.F[:, ::-1].copy()
        return self

    def manifold(self):
        if len(self.F) == 0:
            return m3d.Manifold()
        # weld coincident vertices and drop degenerate triangles (collapsed inset rings etc.)
        key = np.round(self.V * 20000.0).astype(np.int64)
        _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
        inv = inv.reshape(-1)
        F = inv[self.F]
        F = F[(F[:, 0] != F[:, 1]) & (F[:, 1] != F[:, 2]) & (F[:, 0] != F[:, 2])]
        return m3d.Manifold(m3d.Mesh(vert_properties=self.V[first].astype(np.float32),
                                     tri_verts=F.astype(np.uint32)))

    @staticmethod
    def from_manifold(man):
        if man.is_empty():
            return Mesh()
        m = man.to_mesh()
        return Mesh(np.asarray(m.vert_properties, np.float64)[:, :3], np.asarray(m.tri_verts, np.int64))

    def union(self, *others):
        man = self.manifold()
        for o in others:
            man = man + o.manifold()
        return Mesh.from_manifold(man)

    def diff(self, *others):
        man = self.manifold()
        for o in others:
            man = man - o.manifold()
        return Mesh.from_manifold(man)

    def intersect(self, other):
        return Mesh.from_manifold(self.manifold() ^ other.manifold())


# --------------------------------------------------------------------------
# 2D helpers
# --------------------------------------------------------------------------
def poly_area(p):
    p = np.asarray(p, np.float64)
    x, y = p[:, 0], p[:, 1]
    return 0.5 * float(np.sum(x * np.roll(y, -1) - np.roll(x, -1) * y))


def fillet(pts, radii=0.0, segs=6):
    """Round the corners of a closed polygon.

    Returns (poly, tags).  tags is a dict with per-vertex arrays:
      rad  - fillet radius the vertex belongs to (0 = sharp)
      cvx  - whether the corner is convex
      apex - the original corner point
      w    - mitre vector of the original corner (unit inset direction scaled)
    """
    pts = np.asarray(pts, np.float64)
    n = len(pts)
    if np.isscalar(radii):
        radii = [float(radii)] * n
    ccw = poly_area(pts) > 0
    out, rad, cvx, apex, wv = [], [], [], [], []
    for i in range(n):
        P, A, B = pts[i], pts[i - 1], pts[(i + 1) % n]
        r = float(radii[i])
        u = A - P
        lu = np.linalg.norm(u)
        u = u / lu
        v = B - P
        lv = np.linalg.norm(v)
        v = v / lv
        ang = math.acos(float(np.clip(u @ v, -1.0, 1.0)))
        d0, d1 = -u, v
        if ccw:
            n0 = np.array([-d0[1], d0[0]])
            n1 = np.array([-d1[1], d1[0]])
        else:
            n0 = np.array([d0[1], -d0[0]])
            n1 = np.array([d1[1], -d1[0]])
        w = (n0 + n1) / max(1e-6, 1.0 + float(n0 @ n1))
        is_cvx = ((d0[0] * d1[1] - d0[1] * d1[0]) > 0) == ccw
        if r <= 1e-6 or ang > math.pi - 1e-3:
            out.append(P); rad.append(0.0); cvx.append(is_cvx); apex.append(P); wv.append(w)
            continue
        t = r / math.tan(ang / 2.0)
        tmax = 0.48 * min(lu, lv)
        if t > tmax:
            t = tmax
            r = t * math.tan(ang / 2.0)
        bis = (u + v)
        bis = bis / np.linalg.norm(bis)
        C = P + bis * (r / math.sin(ang / 2.0))
        T1, T2 = P + u * t, P + v * t
        a1 = math.atan2(T1[1] - C[1], T1[0] - C[0])
        a2 = math.atan2(T2[1] - C[1], T2[0] - C[0])
        da = a2 - a1
        while da > math.pi:
            da -= TAU
        while da < -math.pi:
            da += TAU
        ns = max(2, int(round(segs * abs(da) / (math.pi / 2.0))))
        for k in range(ns + 1):
            a = a1 + da * k / ns
            out.append(C + r * np.array([math.cos(a), math.sin(a)]))
            rad.append(r); cvx.append(is_cvx); apex.append(P); wv.append(w)
    return np.array(out), dict(rad=np.array(rad), cvx=np.array(cvx),
                               apex=np.array(apex), w=np.array(wv))


def inset(poly, tags, d):
    """Inward mitre offset that collapses convex arcs narrower than d."""
    n = len(poly)
    prev = np.roll(poly, 1, axis=0)
    nxt = np.roll(poly, -1, axis=0)
    e0 = poly - prev
    e1 = nxt - poly
    l0 = np.linalg.norm(e0, axis=1, keepdims=True)
    l1 = np.linalg.norm(e1, axis=1, keepdims=True)
    e0 = e0 / np.maximum(l0, 1e-9)
    e1 = e1 / np.maximum(l1, 1e-9)
    n0 = np.stack([-e0[:, 1], e0[:, 0]], axis=1)
    n1 = np.stack([-e1[:, 1], e1[:, 0]], axis=1)
    denom = np.maximum(1e-6, 1.0 + np.sum(n0 * n1, axis=1, keepdims=True))
    w = (n0 + n1) / denom
    res = poly + w * d
    if tags is not None:
        cvx = np.asarray(tags['cvx'], bool)
        rad = np.asarray(tags['rad'], np.float64)
        collapse = cvx & (rad > 0) & (rad < d * 1.02)
        res[collapse] = np.asarray(tags['apex'])[collapse] + np.asarray(tags['w'])[collapse] * d
    return res


def circle(r, segs, cx=0.0, cy=0.0):
    a = np.arange(segs) / segs * TAU
    return np.stack([cx + r * np.cos(a), cy + r * np.sin(a)], axis=1)


def rect(x0, y0, x1, y1, r=0.0, segs=6):
    p, _ = fillet([(x0, y0), (x1, y0), (x1, y1), (x0, y1)], r, segs)
    return p


def _tri_with_holes(outer, holes):
    verts = np.vstack([outer] + list(holes)) if holes else outer
    ends = np.cumsum([len(outer)] + [len(h) for h in holes]).astype(np.uint32)
    idx = earcut.triangulate_float64(np.ascontiguousarray(verts, np.float64), ends)
    return verts, idx.reshape(-1, 3)


# --------------------------------------------------------------------------
# Extrusion with rounded rims
# --------------------------------------------------------------------------
def extrude(poly, a, b, axis='y', rim=0.0, segs=3, holes=(), rim_a=None, rim_b=None,
            poly_tags=None, hole_tags=None):
    """Extrude a 2D polygon between a and b along `axis` with rounded rims.

    axis 'y': poly is given as (x, z).  axis 'x': poly is (y, z).  axis 'z': poly is (x, y).
    """
    if a > b:
        a, b = b, a
    if rim_a is None:
        rim_a = rim
    if rim_b is None:
        rim_b = rim
    ccw = poly_area(poly) > 0
    if not ccw:
        poly = poly[::-1].copy()
        if poly_tags is not None:
            poly_tags = {k: v[::-1].copy() for k, v in poly_tags.items()}
    if poly_tags is None:
        poly_tags = dict(rad=np.zeros(len(poly)), cvx=np.ones(len(poly)), apex=poly.copy(), w=np.zeros_like(poly))
    loops = [(poly, poly_tags)]
    holes = list(holes) if holes else []
    for i, h in enumerate(holes):
        ht = None if hole_tags is None else hole_tags[i]
        if poly_area(h) > 0:
            h = h[::-1].copy()
            if ht is not None:
                ht = {k: v[::-1].copy() for k, v in ht.items()}
        if ht is None:
            ht = dict(rad=np.zeros(len(h)), cvx=np.ones(len(h)), apex=h.copy(), w=np.zeros_like(h))
        loops.append((h, ht))

    V = []
    F = []

    def ring_specs():
        """(inset, w) rings ordered from the bottom cap to the top cap."""
        out = []
        if rim_a > 1e-6:
            for k in range(segs + 1):            # bottom cap (phi = 0) -> wall (phi = 90)
                ph = (k / segs) * (math.pi / 2.0)
                out.append((rim_a * (1.0 - math.sin(ph)), a + rim_a * (1.0 - math.cos(ph))))
        else:
            out.append((0.0, a))
        if rim_b > 1e-6:
            for k in range(segs, -1, -1):        # wall (phi = 90) -> top cap (phi = 0)
                ph = (k / segs) * (math.pi / 2.0)
                out.append((rim_b * (1.0 - math.sin(ph)), b - rim_b * (1.0 - math.cos(ph))))
        else:
            out.append((0.0, b))
        return out

    caps = {False: [], True: []}
    cap_polys = {False: [], True: []}
    for li, (loop, tags) in enumerate(loops):
        rg = ring_specs()
        base = len(V)
        n = len(loop)
        first = last = None
        for ri, (d, w) in enumerate(rg):
            p = loop if d <= 1e-9 else inset(loop, tags, d)
            for q in p:
                V.append((q[0], q[1], w))
            if ri == 0:
                first = p
            last = p
        for k in range(len(rg) - 1):
            l0, l1 = base + k * n, base + (k + 1) * n
            for i in range(n):
                j = (i + 1) % n
                F.append((l0 + i, l0 + j, l1 + j))
                F.append((l0 + i, l1 + j, l1 + i))
        caps[False].append(base)
        caps[True].append(base + (len(rg) - 1) * n)
        cap_polys[False].append(first)
        cap_polys[True].append(last)
    # caps (reuse the ring vertices of the first / last ring)
    for top in (False, True):
        verts = np.vstack(cap_polys[top])
        ends = np.cumsum([len(p) for p in cap_polys[top]]).astype(np.uint32)
        tris = earcut.triangulate_float64(np.ascontiguousarray(verts, np.float64), ends).reshape(-1, 3)
        idx = np.concatenate([np.arange(len(p), dtype=np.int64) + b for b, p in zip(caps[top], cap_polys[top])])
        # canonical frame is right handed (u, v, w): top cap CCW, bottom cap CW
        for t in tris:
            p0, p1, p2 = verts[t[0]], verts[t[1]], verts[t[2]]
            ar = (p1[0] - p0[0]) * (p2[1] - p0[1]) - (p1[1] - p0[1]) * (p2[0] - p0[0])
            if abs(ar) < 1e-12:
                continue
            if (ar > 0) != top:
                F.append((idx[t[0]], idx[t[2]], idx[t[1]]))
            else:
                F.append((idx[t[0]], idx[t[1]], idx[t[2]]))
    V = np.array(V, np.float64)
    F = np.array(F, np.int64)
    # canonical (u, v, w) -> requested axis
    if axis == 'x':
        V = V[:, [2, 0, 1]]          # (u,v,w) = (y,z,x), right handed
    elif axis == 'y':
        V = V[:, [0, 2, 1]]          # (u,v,w) = (x,z,y), left handed -> flip winding
        F = F[:, ::-1].copy()
    return Mesh(V, F)


def extrude_fillet(pts, radii, a, b, axis='y', rim=0.0, segs=3, arc=6, holes=None, hole_radii=None, **kw):
    """fillet() + extrude() convenience."""
    poly, tags = fillet(pts, radii, arc)
    ht = None
    hs = None
    if holes:
        hs = []
        ht = []
        for i, h in enumerate(holes):
            rr = 0.0 if hole_radii is None else hole_radii[i]
            hp, t = fillet(h, rr, arc)
            hs.append(hp)
            ht.append(t)
    return extrude(poly, a, b, axis=axis, rim=rim, segs=segs, poly_tags=tags, holes=hs, hole_tags=ht, **kw)


def box(x0, y0, z0, x1, y1, z1, rim=0.0, segs=2, axis='y'):
    return extrude(rect(x0, z0, x1, z1), y0, y1, axis=axis, rim=rim, segs=segs)


# --------------------------------------------------------------------------
# Lathe / loft / sweep
# --------------------------------------------------------------------------
def lathe(profile, axis='x', segs=48, cx=0.0, cy=0.0):
    """Revolve (r, h) profile around `axis` passing through (cx, cy) in the other two coords.

    axis 'x': (cx, cy) = (y, z).  axis 'y': (cx, cy) = (x, z).  axis 'z': (cx, cy) = (x, y).
    """
    prof = np.asarray(profile, np.float64)
    V = []
    F = []
    ring_idx = []
    for (r, h) in prof:
        if r <= 1e-7:
            V.append((0.0, 0.0, h))
            ring_idx.append((len(V) - 1, 1))
        else:
            base = len(V)
            for k in range(segs):
                a = k / segs * TAU
                V.append((r * math.cos(a), r * math.sin(a), h))
            ring_idx.append((base, segs))
    for i in range(len(prof) - 1):
        (b0, n0), (b1, n1) = ring_idx[i], ring_idx[i + 1]
        if n0 == 1 and n1 == 1:
            continue
        for k in range(segs):
            j = (k + 1) % segs
            if n0 == 1:
                F.append((b0, b1 + j, b1 + k))
            elif n1 == 1:
                F.append((b0 + k, b0 + j, b1))
            else:
                F.append((b0 + k, b0 + j, b1 + j))
                F.append((b0 + k, b1 + j, b1 + k))
    V = np.array(V, np.float64)
    F = np.array(F, np.int64)
    if axis == 'x':
        V = np.stack([V[:, 2], V[:, 0] + cx, V[:, 1] + cy], axis=1)
    elif axis == 'y':
        V = np.stack([V[:, 0] + cx, V[:, 2], V[:, 1] + cy], axis=1)
    else:
        V = np.stack([V[:, 0] + cx, V[:, 1] + cy, V[:, 2]], axis=1)
    return Mesh(V, F).orient()


def cyl(r, a, b, axis='x', segs=48, chamfer=0.0, cx=0.0, cy=0.0):
    if chamfer > 0:
        c = chamfer
        prof = [(0, a), (r - c, a), (r, a + c), (r, b - c), (r - c, b), (0, b)]
    else:
        prof = [(0, a), (r, a), (r, b), (0, b)]
    return lathe(prof, axis=axis, segs=segs, cx=cx, cy=cy)


def loft(sections, cap0=True, cap1=True):
    """sections: list of (w, poly Nx2) with identical vertex counts, w along the 3rd axis."""
    V = []
    F = []
    n = len(sections[0][1])
    for (w, p) in sections:
        for q in p:
            V.append((q[0], q[1], w))
    for s in range(len(sections) - 1):
        b0, b1 = s * n, (s + 1) * n
        for i in range(n):
            j = (i + 1) % n
            F.append((b0 + i, b0 + j, b1 + j))
            F.append((b0 + i, b1 + j, b1 + i))
    for (s, on) in ((0, cap0), (len(sections) - 1, cap1)):
        if not on:
            continue
        base = s * n
        p = sections[s][1]
        _, tris = _tri_with_holes(p, [])
        for t in tris:
            p0, p1, p2 = p[t[0]], p[t[1]], p[t[2]]
            ar = (p1[0] - p0[0]) * (p2[1] - p0[1]) - (p1[1] - p0[1]) * (p2[0] - p0[0])
            if (ar > 0) != (s == len(sections) - 1):
                F.append((base + t[0], base + t[2], base + t[1]))
            else:
                F.append((base + t[0], base + t[1], base + t[2]))
    return Mesh(np.array(V), np.array(F, np.int64))


def helix_tube(x0, x1, radius, wire, turns, segs=12, sides=8, cy=0.0, cz=0.0):
    """Coil spring along +x."""
    V = []
    F = []
    total = int(turns * segs)
    for i in range(total + 1):
        th = i / segs * TAU
        x = x0 + (x1 - x0) * i / total
        c = np.array([x, cy + radius * math.cos(th), cz + radius * math.sin(th)])
        t = np.array([(x1 - x0) / (turns * TAU), -radius * math.sin(th), radius * math.cos(th)])
        t /= np.linalg.norm(t)
        nrm = np.array([0.0, math.cos(th), math.sin(th)])
        bn = np.cross(t, nrm)
        for k in range(sides):
            ph = k / sides * TAU
            V.append(c + wire * (math.cos(ph) * nrm + math.sin(ph) * bn))
    for i in range(total):
        b0, b1 = i * sides, (i + 1) * sides
        for k in range(sides):
            j = (k + 1) % sides
            F.append((b0 + k, b0 + j, b1 + j))
            F.append((b0 + k, b1 + j, b1 + k))
    for (b, rev) in ((0, True), (total * sides, False)):
        for k in range(1, sides - 1):
            if rev:
                F.append((b, b + k + 1, b + k))
            else:
                F.append((b, b + k, b + k + 1))
    return Mesh(np.array(V), np.array(F, np.int64)).orient()


def thick_path(path, half_width, res=8, cap='flat'):
    """Offset an open polyline into a band polygon (round joins)."""
    ls = sgeom.LineString([tuple(p) for p in path])
    g = ls.buffer(half_width, cap_style=cap, join_style='round', resolution=res)
    if g.geom_type != 'Polygon':
        g = max(g.geoms, key=lambda q: q.area)
    return np.array(g.exterior.coords[:-1], np.float64)


def path_fillet(pts, radii, segs=6):
    """Fillet an open polyline (keeps the end points)."""
    pts = [np.asarray(p, np.float64) for p in pts]
    n = len(pts)
    if np.isscalar(radii):
        radii = [float(radii)] * n
    out = [pts[0]]
    for i in range(1, n - 1):
        P, A, B = pts[i], pts[i - 1], pts[i + 1]
        r = float(radii[i])
        u = A - P
        lu = np.linalg.norm(u)
        u /= lu
        v = B - P
        lv = np.linalg.norm(v)
        v /= lv
        ang = math.acos(float(np.clip(u @ v, -1.0, 1.0)))
        if r <= 1e-6 or ang > math.pi - 1e-3:
            out.append(P)
            continue
        t = min(r / math.tan(ang / 2.0), 0.48 * lu, 0.48 * lv)
        r = t * math.tan(ang / 2.0)
        bis = (u + v) / np.linalg.norm(u + v)
        C = P + bis * (r / math.sin(ang / 2.0))
        T1, T2 = P + u * t, P + v * t
        a1 = math.atan2(T1[1] - C[1], T1[0] - C[0])
        a2 = math.atan2(T2[1] - C[1], T2[0] - C[0])
        da = a2 - a1
        while da > math.pi:
            da -= TAU
        while da < -math.pi:
            da += TAU
        ns = max(2, int(round(segs * abs(da) / (math.pi / 2.0))))
        for k in range(ns + 1):
            a = a1 + da * k / ns
            out.append(C + r * np.array([math.cos(a), math.sin(a)]))
    out.append(pts[-1])
    return np.array(out)


# --------------------------------------------------------------------------
# Normals / export
# --------------------------------------------------------------------------
def compute_normals(V, F, crease_deg=35.0):
    """Split vertices by crease angle.  Returns (V', F', N') with one normal per corner."""
    V = np.asarray(V, np.float64)
    F = np.asarray(F, np.int64)
    nf = len(F)
    a, b, c = V[F[:, 0]], V[F[:, 1]], V[F[:, 2]]
    fn = np.cross(b - a, c - a)
    area = np.linalg.norm(fn, axis=1)
    keep = area > 1e-12
    F = F[keep]
    fn = fn[keep]
    area = area[keep]
    nf = len(F)
    fnu = fn / area[:, None]
    corners = F.reshape(-1)
    cv = V[corners]
    key = np.round(cv * 2000.0).astype(np.int64)          # 0.5 micron grid
    _, wv = np.unique(key, axis=0, return_inverse=True)
    wv = wv.reshape(-1)
    cf = np.repeat(np.arange(nf), 3)
    order = np.argsort(wv, kind='stable')
    swv = wv[order]
    scf = cf[order]
    uniq, starts, counts = np.unique(swv, return_index=True, return_counts=True)
    k2 = counts * counts
    total = int(k2.sum())
    rep = np.repeat(starts, k2)
    off = np.arange(total) - np.repeat(np.cumsum(k2) - k2, k2)
    kk = np.repeat(counts, k2)
    i = rep + off % kk
    j = rep + off // kk
    fi, fj = scf[i], scf[j]
    cosc = math.cos(math.radians(crease_deg))
    ok = np.einsum('ij,ij->i', fnu[fi], fnu[fj]) >= cosc
    acc = np.zeros((nf * 3, 3), np.float64)
    np.add.at(acc, i[ok], fn[fj[ok]])
    nrm = acc / np.maximum(np.linalg.norm(acc, axis=1, keepdims=True), 1e-20)
    nrm_orig = np.empty_like(nrm)
    nrm_orig[order] = nrm          # back to the original corner order
    nrm = nrm_orig
    outV = cv
    outF = np.arange(nf * 3, dtype=np.int64).reshape(-1, 3)
    # weld identical (pos, normal) pairs
    nkey = np.round(nrm * 512.0).astype(np.int64)
    full = np.hstack([key, nkey])
    _, first, inv = np.unique(full, axis=0, return_index=True, return_inverse=True)
    inv = inv.reshape(-1)
    outV = outV[first]
    outN = nrm[first]
    outF = inv[outF]
    return outV, outF, outN


def _gmsh_write(path, parts):
    """parts: list of (material, Mesh with V/F/N already split)."""
    import struct
    with open(path, 'wb') as f:
        f.write(b'GMSH')
        f.write(struct.pack('<II', 1, len(parts)))
        for (mat, m) in parts:
            f.write(mat.encode('utf-8')[:31].ljust(32, b'\0'))
            f.write(struct.pack('<II', len(m.V), len(m.F) * 3))
            f.write(m.V.astype('<f4').tobytes())
            f.write(m.N.astype('<f4').tobytes())
            f.write(m.F.astype('<u4').tobytes())


class Part:
    """A named mesh with per-material sub-meshes, ready for export."""

    def __init__(self, name):
        self.name = name
        self.subs = {}

    def add(self, mat, mesh, crease=35.0):
        if mesh is None or len(mesh.F) == 0:
            return
        V, F, N = compute_normals(mesh.V, mesh.F, crease)
        m = Mesh(V, F)
        m.N = N
        self.subs.setdefault(mat, []).append(m)

    def tris(self):
        return int(sum(len(m.F) for ms in self.subs.values() for m in ms))

    def export(self, path):
        parts = []
        for mat, ms in self.subs.items():
            m = Mesh()
            N = []
            for x in ms:
                m = m + x
                N.append(x.N)
            m.N = np.vstack(N)
            parts.append((mat, m))
        _gmsh_write(path, parts)
        return self.tris()
