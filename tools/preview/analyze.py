#!/usr/bin/env python3
"""Checks an ID render (debug view 5) against the projected bounding boxes printed by the preview tool.

usage: analyze.py id_render.png items.log
"""
import sys
import numpy as np
from PIL import Image

img = np.asarray(Image.open(sys.argv[1]).convert('RGB')).astype(int)
H, W, _ = img.shape
items = []
for line in open(sys.argv[2]):
    if not line.startswith('ITEM'):
        continue
    p = line.split()
    idx = int(p[1])
    rgb = (int(p[2]), int(p[3]), int(p[4]))
    label = p[5]
    x0, y0, x1, y1 = (float(v) for v in p[7:11])
    items.append((idx, rgb, label, x0, y0, x1, y1))

print(f'image {W}x{H}, {len(items)} items')
gun = np.zeros((H, W), bool)
total = 0
for idx, rgb, label, x0, y0, x1, y1 in items:
    m = (np.abs(img[:, :, 0] - rgb[0]) <= 2) & (np.abs(img[:, :, 1] - rgb[1]) <= 2) & (np.abs(img[:, :, 2] - rgb[2]) <= 2)
    n = int(m.sum())
    if label == 'table':
        print(f'{idx:3d} {label:22s} area {n:8d} px (background)')
        continue
    gun |= m
    total += n
    if n == 0:
        print(f'{idx:3d} {label:22s} NOT VISIBLE   expected bbox {x0:.0f},{y0:.0f}..{x1:.0f},{y1:.0f}')
        continue
    ys, xs = np.where(m)
    bx0, bx1, by0, by1 = xs.min(), xs.max(), ys.min(), ys.max()
    fill = n / max(1, (bx1 - bx0 + 1) * (by1 - by0 + 1))
    ok = 'ok ' if (bx0 >= x0 - 3 and bx1 <= x1 + 3 and by0 >= y0 - 3 and by1 <= y1 + 3) else 'OUT'
    print(f'{idx:3d} {label:22s} area {n:7d} px  bbox {bx0:4d},{by0:4d}..{bx1:4d},{by1:4d}  expected {x0:5.0f},{y0:5.0f}..{x1:5.0f},{y1:5.0f} {ok} fill {fill:.2f}')
ys, xs = np.where(gun)
print(f'gun silhouette: {int(gun.sum())} px, bbox x {xs.min()}..{xs.max()} y {ys.min()}..{ys.max()}')
# holes: background pixels fully enclosed by the silhouette
from scipy import ndimage
filled = ndimage.binary_fill_holes(gun)
holes = filled & ~gun
print(f'enclosed holes: {int(holes.sum())} px')
if holes.sum():
    lab, n = ndimage.label(holes)
    for i in range(1, n + 1):
        hy, hx = np.where(lab == i)
        if len(hy) > 6:
            print(f'   hole {i}: {len(hy)} px at x {hx.min()}..{hx.max()} y {hy.min()}..{hy.max()}')
