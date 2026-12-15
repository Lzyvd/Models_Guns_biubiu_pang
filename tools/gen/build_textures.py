"""Procedural textures for the gun simulator.

  wood_albedo.jpg / wood_nrm.jpg   plank table top, 512 x 256 mm, tileable
  grip{0..3}_albedo.jpg / _nrm.png grip panels (walnut, brown plastic, black polymer, ivory)
  decals.png                       roll marks / engraving atlas (normal + cavity)
  flash.png, smoke.png             effect sprites

Normal maps store (nx, ny) in RG with +x = image right, +y = image down.
"""
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter
from scipy import ndimage

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_gun as g

TAU = 2.0 * math.pi


def spectral_noise(h, w, sx, sy, seed):
    """Periodic gaussian-filtered noise (unit variance).  sx / sy = feature size in pixels."""
    rng = np.random.default_rng(seed)
    f = np.fft.rfft2(rng.standard_normal((h, w)))
    fy = np.fft.fftfreq(h)[:, None] * h
    fx = np.fft.rfftfreq(w)[None, :] * w
    g = np.exp(-0.5 * ((fx / (w / sx)) ** 2 + (fy / (h / sy)) ** 2))
    n = np.fft.irfft2(f * g, s=(h, w))
    return (n - n.mean()) / (n.std() + 1e-9)


def smoothstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def normal_from_height(hgt, strength):
    """Returns nx, ny (image space, +y down) from a height field."""
    dx = (np.roll(hgt, -1, axis=1) - np.roll(hgt, 1, axis=1)) * 0.5
    dy = (np.roll(hgt, -1, axis=0) - np.roll(hgt, 1, axis=0)) * 0.5
    nx = -dx * strength
    ny = -dy * strength
    l = np.sqrt(nx * nx + ny * ny + 1.0)
    return nx / l, ny / l


def save_rgb(path, arr, quality=92):
    Image.fromarray(np.clip(arr * 255.0 + 0.5, 0, 255).astype(np.uint8)).save(path, quality=quality, subsampling=0)


def save_rgba(path, arr):
    Image.fromarray(np.clip(arr * 255.0 + 0.5, 0, 255).astype(np.uint8)).save(path, optimize=True)


def srgb_to_lin(c):
    c = np.asarray(c, np.float64)
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


def lin_to_srgb(c):
    c = np.clip(c, 0.0, None)
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * np.power(c, 1.0 / 2.4) - 0.055)


# ---------------------------------------------------------------------------
# Wood table
# ---------------------------------------------------------------------------
def noise1d(n, harmonics, seed):
    """Periodic 1-D noise in [-1, 1] built from a few random harmonics."""
    rng = np.random.default_rng(seed)
    x = np.arange(n) / n
    out = np.zeros(n)
    for h in range(1, harmonics + 1):
        out += rng.normal() / h ** 0.8 * np.sin(TAU * (h * x + rng.uniform()))
    return out / (np.abs(out).max() + 1e-9)


def build_wood(outdir, scale=1):
    """Four flat-sawn planks, 64 mm wide each.  Growth rings are drawn as contour lines of the
    distance to a wandering pith line, which gives the nested 'cathedral' arches of a plain-sawn
    board; each ring is a sawtooth (wide pale earlywood, narrow dark latewood line)."""
    W, H = 4096, 2048
    npl = 4
    ph = H // npl
    rows = [(i * ph, (i + 1) * ph) for i in range(npl)]
    alb = np.zeros((H, W, 3), np.float64)
    rough = np.zeros((H, W), np.float64)
    height = np.zeros((H, W), np.float64)
    xs = np.arange(W)[None, :].astype(np.float64)
    light = srgb_to_lin(np.array([0.72, 0.515, 0.31]))
    dark = srgb_to_lin(np.array([0.43, 0.245, 0.12]))
    for k, (r0, r1) in enumerate(rows):
        h = r1 - r0
        t = np.arange(h)[:, None].astype(np.float64)
        seed = 100 + k * 17
        warp = spectral_noise(h, W, 900, h * 2.5, seed)
        warp2 = spectral_noise(h, W, 220, 60, seed + 1)
        s = xs / W
        t0 = h * (0.5 + 0.36 * noise1d(W, 3, seed + 6)[None, :])
        c = h * (0.26 + 0.16 * noise1d(W, 4, seed + 7)[None, :])
        r = np.sqrt((t - t0) ** 2 + c ** 2)
        ring_w = 21.0 + 7.0 * noise1d(W, 2, seed + 8)[None, :]
        rmax = float(np.sqrt(h * h + (0.9 * h) ** 2)) + 60.0
        rgrid = np.linspace(0.0, rmax, 2048)
        spacing = np.interp(r, rgrid, noise1d(2048, 14, seed + 9))
        phase = r / ring_w + 0.55 * spacing + warp * 0.42 + warp2 * 0.045
        fr = phase - np.floor(phase)
        ring_id = np.floor(phase)
        rnd = np.modf(np.sin(ring_id * 12.9898 + seed) * 43758.5453)[0]
        contr = 0.62 + 0.38 * np.abs(rnd)
        late = smoothstep(0.42, 0.90, fr) ** 1.6 * (1.0 - smoothstep(0.955, 1.0, fr)) * contr
        fibre = spectral_noise(h, W, 70, 1.2, seed + 2)
        fibre2 = spectral_noise(h, W, 16, 0.9, seed + 3)
        pores = smoothstep(1.35, 2.1, spectral_noise(h, W, 18, 0.9, seed + 4))
        tone = spectral_noise(h, W, 600, h * 1.4, seed + 5)
        # small pin knot with the grain flowing around it
        kx = W * (0.17 + 0.23 * k)
        ky = h * (0.30 + 0.17 * ((k * 5) % 4))
        dk = np.sqrt(((xs - kx) * 0.36) ** 2 + (t - ky) ** 2)
        wk = np.exp(-(dk / 46.0) ** 2)
        kring = 0.5 + 0.5 * np.cos(TAU * dk / 7.0)
        late = late * (1.0 - wk) + wk * (0.30 + 0.70 * kring ** 2)
        core = np.exp(-(dk / 10.0) ** 2)
        col = light[None, None, :] * (1.0 - 0.54 * late[..., None]) + dark[None, None, :] * (0.54 * late[..., None])
        col *= (1.0 + 0.075 * fibre + 0.05 * fibre2 + 0.08 * tone)[..., None]
        col *= (1.0 - 0.30 * pores)[..., None]
        col = col * (1.0 - 0.70 * core[..., None]) + srgb_to_lin(np.array([0.20, 0.11, 0.06]))[None, None, :] * (0.70 * core[..., None])
        tint = np.array([1.0 + 0.06 * np.sin(k * 2.1), 1.0 + 0.045 * np.sin(k * 1.3 + 1.0), 1.0 - 0.06 * np.sin(k * 0.9 + 2.0)])
        col *= tint[None, None, :] * (0.93 + 0.045 * ((k * 3) % 4))
        # butt joint
        jx = int(W * (0.61 + 0.21 * k)) % W
        dj = np.abs(((xs - jx + W / 2) % W) - W / 2)
        joint = np.exp(-(dj / 1.6) ** 2) * np.ones_like(t)
        col *= (1.0 - 0.85 * joint)[..., None]
        alb[r0:r1] = col
        rough[r0:r1] = 0.40 - 0.08 * late + 0.22 * pores + 0.5 * joint + 0.02 * fibre
        height[r0:r1] = -0.26 * late + 0.10 * fibre + 0.05 * fibre2 - 0.55 * pores - 1.6 * joint - 0.5 * core
    # gaps between planks: dark groove with a soft bevel on both sides
    yy = np.arange(H)[:, None].astype(np.float64)
    gap = np.zeros((H, 1))
    bevel = np.zeros((H, 1))
    for i in range(1, npl):
        d = np.abs(yy - i * ph)
        gap = np.maximum(gap, np.exp(-(d / 1.5) ** 2))
        bevel = np.maximum(bevel, np.exp(-(d / 7.0) ** 2))
    gap = gap * np.ones((1, W))
    bevel = bevel * np.ones((1, W))
    alb *= (1.0 - 0.9 * gap)[..., None]
    rough = rough * (1.0 - gap) + 0.7 * gap
    height -= 3.0 * gap + 1.1 * bevel
    # a few fine scratches and dents
    rng = np.random.default_rng(7)
    scr = np.zeros((H, W))
    for _ in range(46):
        x0, y0 = rng.uniform(0, W), rng.uniform(0, H)
        ang = rng.uniform(-0.5, 0.5) + (0 if rng.random() < 0.7 else 1.57)
        ln = rng.uniform(60, 420)
        n = int(ln)
        tt = np.linspace(0, 1, n)
        px = (x0 + np.cos(ang) * ln * tt + 3.0 * np.sin(tt * 9)).astype(int) % W
        py = (y0 + np.sin(ang) * ln * tt).astype(int) % H
        scr[py, px] = np.maximum(scr[py, px], 0.35 + 0.65 * np.sin(tt * math.pi))
    scr = ndimage.gaussian_filter(scr, 0.7)
    alb *= (1.0 - 0.16 * scr)[..., None]
    rough += 0.12 * scr
    height -= 0.5 * scr
    nx, ny = normal_from_height(height, 0.9)
    a8 = lin_to_srgb(alb)
    nrm = np.stack([nx * 0.5 + 0.5, ny * 0.5 + 0.5, np.clip(rough * 0.5, 0, 1)], axis=-1)
    save_rgb(os.path.join(outdir, 'wood_albedo.jpg'), a8, 91)
    save_rgb(os.path.join(outdir, 'wood_nrm.jpg'), nrm, 95)
    # half-resolution copies for the low quality preset
    for nm in ('wood_albedo.jpg', 'wood_nrm.jpg'):
        im = Image.open(os.path.join(outdir, nm))
        im.resize((im.width // 2, im.height // 2), Image.LANCZOS).save(os.path.join(outdir, nm[:-4] + '_lo.jpg'), quality=90, subsampling=0)
    return a8, nrm


# ---------------------------------------------------------------------------
# Grip panels
# ---------------------------------------------------------------------------
GRIP_X0, GRIP_Z1, GRIP_W, GRIP_H = -6.0, -18.0, 70.0, 88.0      # texture rectangle in gun (x, z) mm
GRIP_PX = 1024


def grip_mask_field(tw, th):
    """Returns (inside mask, signed distance to the panel edge in mm, u, v) on the texture grid."""
    xs = GRIP_X0 + (np.arange(tw)[None, :] + 0.5) / tw * GRIP_W
    zs = GRIP_Z1 - (np.arange(th)[:, None] + 0.5) / th * GRIP_H
    tf = 1.5
    poly = [(g.fstrap_x(-20.0) - tf, -20.0), (g.housing_front_x(-27.5) + tf, -27.5),
            (g.housing_front_x(-103.0) + tf, -103.0), (g.fstrap_x(-103.0) - tf, -103.0)]
    poly = g.fillet(poly, [2.6, 3.2, 3.4, 3.0], 8)[0]
    # signed distance to the polygon (positive inside)
    d = np.full((th, tw), 1e9)
    inside = np.zeros((th, tw), bool)
    n = len(poly)
    P = np.stack([np.broadcast_to(xs, (th, tw)), np.broadcast_to(zs, (th, tw))], axis=-1)
    for i in range(n):
        a, b = poly[i], poly[(i + 1) % n]
        ab = b - a
        tpar = np.clip(((P[..., 0] - a[0]) * ab[0] + (P[..., 1] - a[1]) * ab[1]) / (ab @ ab), 0, 1)
        q = a[None, None, :] + tpar[..., None] * ab[None, None, :]
        d = np.minimum(d, np.linalg.norm(P - q, axis=-1))
        c = ((P[..., 1] - a[1]) * ab[0] - (P[..., 0] - a[0]) * ab[1]) > 0
        inside ^= c
    return inside, np.where(inside, d, -d), xs, zs


def build_grips(outdir):
    tw, th = GRIP_PX, int(round(GRIP_PX * GRIP_H / GRIP_W))
    inside, dist, xs, zs = grip_mask_field(tw, th)
    # grip plane coordinates (s across, t along the grip axis)
    s_ax = np.array([-g.COS, g.SIN])       # perpendicular to the grip axis, pointing rearward
    t_ax = np.array([-g.SIN, -g.COS])      # down the grip
    ref = np.array([55.5, -39.5])
    X = np.stack([np.broadcast_to(xs, (th, tw)), np.broadcast_to(zs, (th, tw))], axis=-1) - ref
    gs = X @ s_ax
    gt = X @ t_ax
    border = 2.6
    chk = smoothstep(border, border + 0.5, dist)
    # double diamond zones around the screws
    diamond = np.zeros((th, tw))
    for (sx, sz) in g.GRIP_SCREWS:
        d = np.stack([np.broadcast_to(xs, (th, tw)) - sx, np.broadcast_to(zs, (th, tw)) - sz], axis=-1)
        a = np.abs(d @ s_ax) / 8.2
        b = np.abs(d @ t_ax) / 11.0
        diamond = np.maximum(diamond, smoothstep(1.0, 0.94, a + b))
    screws = np.zeros((th, tw))
    for (sx, sz) in g.GRIP_SCREWS:
        screws = np.maximum(screws, np.exp(-(((xs - sx) ** 2 + (zs - sz) ** 2) / (3.1 ** 2)) ** 3))
    pitch = 1.32
    ang = math.radians(31.0)
    u1 = (gs * math.sin(ang) + gt * math.cos(ang)) / pitch
    u2 = (gs * math.sin(ang) - gt * math.cos(ang)) / pitch
    tri1 = 1.0 - np.abs((u1 % 1.0) * 2.0 - 1.0)
    tri2 = 1.0 - np.abs((u2 % 1.0) * 2.0 - 1.0)
    pyr = np.minimum(tri1, tri2)                      # 0 in grooves, 1 at pyramid tips
    px_mm = tw / GRIP_W
    grain = spectral_noise(th, tw, 220, 3.0, 11)
    grain2 = spectral_noise(th, tw, 60, 1.2, 12)
    figure = spectral_noise(th, tw, 400, 60, 13)
    pores = smoothstep(1.5, 2.3, spectral_noise(th, tw, 10, 1.0, 14))
    out = {}

    # 0: checkered walnut, double diamond
    wood = srgb_to_lin(np.array([0.40, 0.215, 0.105]))
    wood_d = srgb_to_lin(np.array([0.20, 0.095, 0.045]))
    wood_l = srgb_to_lin(np.array([0.52, 0.30, 0.15]))
    ringv = 0.5 + 0.5 * np.sin(gt * 0.55 + figure * 3.2 + grain * 0.4)
    w = wood[None, None, :] * (1.0 - 0.55 * ringv[..., None]) + wood_d[None, None, :] * (0.55 * ringv[..., None])
    w = w * (1.0 - 0.25 * (figure > 0.6)[..., None] * smoothstep(0.6, 1.2, figure)[..., None]) + wood_l[None, None, :] * 0.25 * smoothstep(0.6, 1.2, figure)[..., None]
    w *= (1.0 + 0.07 * grain + 0.04 * grain2 - 0.25 * pores)[..., None]
    hgt = chk * (1.0 - diamond) * pyr * 0.55 + 0.04 * grain - 0.10 * pores
    wear = chk * (1.0 - diamond) * smoothstep(0.75, 1.0, pyr) * 0.35
    out[0] = (w * (1.0 + 0.25 * wear[..., None]), hgt, 0.50 - 0.10 * wear + 0.12 * pores + 0.10 * (1.0 - chk * (1.0 - diamond)) * (1.0 - pyr),
              1.0 - 0.45 * chk * (1.0 - diamond) * (1.0 - pyr))

    # 1: brown plastic (A1), double diamond
    base = srgb_to_lin(np.array([0.36, 0.20, 0.115]))
    mott = spectral_noise(th, tw, 30, 30, 21)
    p = base[None, None, :] * (1.0 + 0.06 * mott + 0.03 * grain2)[..., None]
    out[1] = (p * (1.0 + 0.18 * wear[..., None]), hgt, 0.46 - 0.08 * wear + 0.08 * (1.0 - chk * (1.0 - diamond)) * (1.0 - pyr),
              1.0 - 0.42 * chk * (1.0 - diamond) * (1.0 - pyr))

    # 2: black polymer, full checkering
    base = srgb_to_lin(np.array([0.105, 0.105, 0.11]))
    mott = spectral_noise(th, tw, 18, 18, 31)
    full = smoothstep(border, border + 0.5, dist) * (1.0 - screws)
    hgt2 = full * pyr * 0.5
    p = base[None, None, :] * (1.0 + 0.10 * mott)[..., None]
    out[2] = (p * (1.0 + 0.5 * full * smoothstep(0.8, 1.0, pyr))[..., None], hgt2, 0.62 - 0.12 * full * smoothstep(0.8, 1.0, pyr), 1.0 - 0.4 * full * (1.0 - pyr))

    # 3: ivory, smooth with faint grain
    base = srgb_to_lin(np.array([0.89, 0.845, 0.72]))
    lines = spectral_noise(th, tw, 500, 6, 41)
    lines2 = spectral_noise(th, tw, 90, 2.5, 42)
    p = base[None, None, :] * (1.0 + 0.035 * lines + 0.02 * lines2)[..., None]
    p = p * (1.0 - 0.10 * smoothstep(0.5, 2.5, lines)[..., None])
    hgt3 = 0.03 * lines2 - 0.02 * smoothstep(0.5, 2.5, lines)
    out[3] = (p, hgt3, 0.30 + 0.05 * smoothstep(0.5, 2.5, lines), np.ones((th, tw)))

    for i, (alb, hgt, rg, ao) in out.items():
        nxs, nys = normal_from_height(hgt, px_mm * 0.42)
        a8 = lin_to_srgb(alb)
        save_rgb(os.path.join(outdir, f'grip{i}_albedo.jpg'), a8, 92)
        nrm = np.stack([nxs * 0.5 + 0.5, nys * 0.5 + 0.5, np.clip(rg * 0.5, 0, 1), np.clip(ao, 0, 1)], axis=-1)
        save_rgba(os.path.join(outdir, f'grip{i}_nrm.png'), nrm)
        if i == 0:
            Image.fromarray((a8 * 255).astype(np.uint8)).resize((tw // 2, th // 2), Image.LANCZOS).save(os.path.join(outdir, 'grip0_albedo_lo.jpg'), quality=90)
            Image.fromarray((nrm * 255).astype(np.uint8)).resize((tw // 2, th // 2), Image.LANCZOS).save(os.path.join(outdir, 'grip0_nrm_lo.png'))
    return out


# ---------------------------------------------------------------------------
# Decal atlas (engraved markings)
# ---------------------------------------------------------------------------
DECAL_PPM = 16.0
DECAL_W, DECAL_H = 2048, 1024
# name, gun rect (x0, z0, x1, z1), tiles [(variant, text, tx, ty, tw, th)], side (-1 right, +1 left)
DECALS = [
    ('slide_right', (97.0, 4.6, 161.0, 12.6), [(0, 'MODEL OF 1911 U.S. ARMY', 0, 0, 1024, 128), (1, 'M1911A1 U.S. ARMY', 0, 128, 1024, 128)], -1),
    ('slide_left', (100.0, 4.6, 164.0, 12.6), [(0, 'No. 246810', 0, 256, 1024, 128)], 1),
    ('frame_left', (30.0, -19.5, 66.0, -10.5), [(0, 'UNITED STATES PROPERTY', 0, 384, 1024, 256), (1, 'M1911A1 U.S. ARMY', 0, 640, 1024, 256)], 1),
    ('proof', (84.0, -8.4, 92.0, -0.4), [(0, 'P', 1024, 0, 128, 128)], -1),
]


def find_font(size):
    for p in ('/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf', '/usr/share/fonts/truetype/lato/Lato-Black.ttf',
              '/usr/share/fonts/truetype/lato/Lato-Bold.ttf', '/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf',
              '/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf'):
        if os.path.exists(p):
            return ImageFont.truetype(p, size)
    return ImageFont.load_default()


def text_mask(tw, th, lines, px_mm):
    im = Image.new('L', (tw, th), 0)
    d = ImageDraw.Draw(im)
    y = 0
    for (txt, height_mm) in lines:
        size = max(8, int(height_mm * px_mm))
        font = find_font(size)
        bb = d.textbbox((0, 0), txt, font=font)
        w = bb[2] - bb[0]
        if w > tw - 16:
            size = int(size * (tw - 16) / w)
            font = find_font(size)
            bb = d.textbbox((0, 0), txt, font=font)
            w = bb[2] - bb[0]
        x = (tw - w) // 2 - bb[0]
        line_h = bb[3] - bb[1]
        yy = y + (int(height_mm * px_mm * 1.25) - line_h) // 2 - bb[1]
        d.text((x, yy), txt, fill=255, font=font)
        y += int(height_mm * px_mm * 1.25)
    return np.asarray(im).astype(np.float64) / 255.0


def build_decals(outdir):
    atlas_h = np.zeros((DECAL_H, DECAL_W), np.float64)
    meta = []
    for (name, rect, tiles, side) in DECALS:
        for (vi, txt, tx, ty, tw, th) in tiles:
            px_mm = tw / (rect[2] - rect[0])
            if name == 'proof':
                lines = [(txt, 4.2)]
            elif name.startswith('slide'):
                lines = [(txt, 3.1)]
            else:
                lines = [(txt, 2.7)]
            m = text_mask(tw, th, lines, px_mm)
            m = ndimage.gaussian_filter(m, 0.8)
            atlas_h[ty:ty + th, tx:tx + tw] = np.maximum(atlas_h[ty:ty + th, tx:tx + tw], m)
            meta.append((name, vi, rect, tx / DECAL_W, ty / DECAL_H, tw / DECAL_W, th / DECAL_H, side))
    nx, ny = normal_from_height(-atlas_h, 2.2)
    cav = 1.0 - 0.55 * ndimage.gaussian_filter(atlas_h, 1.2)
    arr = np.stack([nx * 0.5 + 0.5, ny * 0.5 + 0.5, cav, np.ones_like(cav)], axis=-1)
    save_rgba(os.path.join(outdir, 'decals.png'), arr)
    return meta


# ---------------------------------------------------------------------------
# Sprites
# ---------------------------------------------------------------------------
def build_sprites(outdir):
    n = 512
    y, x = np.mgrid[0:n, 0:n].astype(np.float64)
    u = (x - n / 2) / (n / 2)
    v = (y - n / 2) / (n / 2)
    r = np.sqrt(u * u + v * v)
    th = np.arctan2(v, u)
    ang_n = spectral_noise(n, n, 40, 40, 5)
    # muzzle flash seen from the side: elongated along +x (u), origin at the left
    uu = u + 0.78
    rr = np.sqrt((uu / 1.75) ** 2 + (v / 0.42) ** 2)
    body = np.exp(-(rr ** 2) * 2.6)
    spikes = np.zeros_like(r)
    for k, (fr, ph, amp) in enumerate([(3, 0.3, 0.5), (5, 1.1, 0.35), (7, 2.0, 0.25), (11, 0.7, 0.16)]):
        spikes += amp * np.clip(np.cos(th * fr + ph + ang_n * 0.6), 0, 1) ** 6
    core = np.exp(-(np.sqrt((uu / 0.5) ** 2 + (v / 0.22) ** 2) ** 2) * 2.2)
    fade = smoothstep(1.0, 0.72, np.abs(u)) * smoothstep(1.0, 0.72, np.abs(v))
    inten = np.clip((body * (0.55 + 0.9 * spikes) + core * 1.2) * fade, 0, 1.5)
    col = np.stack([np.clip(inten * 1.25, 0, 1), np.clip(inten ** 1.25 * 0.95, 0, 1), np.clip(inten ** 2.2 * 0.75, 0, 1)], axis=-1)
    save_rgba(os.path.join(outdir, 'flash.png'), np.concatenate([col, np.clip(inten, 0, 1)[..., None]], axis=-1))

    n = 256
    y, x = np.mgrid[0:n, 0:n].astype(np.float64)
    u = (x - n / 2) / (n / 2)
    v = (y - n / 2) / (n / 2)
    r = np.sqrt(u * u + v * v)
    cloud = spectral_noise(n, n, 46, 46, 8) * 0.5 + spectral_noise(n, n, 16, 16, 9) * 0.3
    a = smoothstep(1.0, 0.15, r + cloud * 0.22) * (0.75 + 0.25 * cloud)
    shade = 0.82 + 0.18 * spectral_noise(n, n, 60, 60, 10)
    save_rgba(os.path.join(outdir, 'smoke.png'), np.stack([shade, shade, shade, np.clip(a, 0, 1)], axis=-1))


def main():
    outdir = sys.argv[1]
    os.makedirs(outdir, exist_ok=True)
    which = sys.argv[2].split(',') if len(sys.argv) > 2 else ['wood', 'grips', 'decals', 'sprites']
    if 'wood' in which:
        build_wood(outdir)
    if 'grips' in which:
        build_grips(outdir)
    if 'decals' in which:
        meta = build_decals(outdir)
        with open(os.path.join(outdir, 'decals.txt'), 'w') as f:
            for (name, vi, rect, u0, v0, uw, vh, side) in meta:
                f.write(f'{name} {vi} {rect[0]} {rect[1]} {rect[2]} {rect[3]} {u0:.6f} {v0:.6f} {uw:.6f} {vh:.6f} {side}\n')
    if 'sprites' in which:
        build_sprites(outdir)


if __name__ == '__main__':
    main()
