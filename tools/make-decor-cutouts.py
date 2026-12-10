#!/usr/bin/env python3
"""Girls for the decor from pictures on a plain white background (the welcome page's): cut out of the
white, the artist's signature left out, and drawn in the same rose as the other girls in decor/ (their
lightness matched to theirs, then each lightness given the colour it has there), so the Vita turns them
to the accent the same way (src/app/decor.c). Made at most 460 px tall, WebP with transparency.

    python tools/make-decor-cutouts.py <picture> <name> [box ...]

A box is x0,y0,x1,y1 in the picture's pixels:
    x0,y0,x1,y1    whitened before cutting (a signature on the empty background)
    c<x0,y0,x1,y1> the picture cropped to it first (a signature drawn over the figure: cut off instead)
    +<x0,y0,x1,y1> always part of the figure (where it runs off the edge with no outline)

A picture that already has transparency (a cutout made by hand) is used as it is cut: only its loose
pieces (a signature beside the figure) are dropped, and these boxes apply:
    i<x0,y0,x1,y1> painted over from what's round it (a mark drawn on the figure)
    -<x0,y0,x1,y1> made transparent

Needs numpy, opencv-python and Pillow.
"""
import glob
import os
import sys

import cv2
import numpy as np
from PIL import Image

here = os.path.dirname(os.path.abspath(__file__))
decor = os.path.join(here, '..', 'decor')
KEEP = ('bikini', 'corset', 'croptop', 'sonico', 'suit', 'tearju', 'yoruichi')  # (the rose originals)


def cut_out(im, boxes):
    """The figure's alpha: the white that reaches the edge (or a large flat white gap) is background."""
    force = []
    for b in boxes:
        if b[0] == 'c':
            x0, y0, x1, y1 = map(int, b[1:].split(','))
            im = im[y0:y1, x0:x1].copy()
    for b in boxes:
        if b[0] == 'c':
            continue
        if b[0] == '+':
            force.append(list(map(int, b[1:].split(','))))
            continue
        x0, y0, x1, y1 = map(int, b.split(','))
        im[y0:y1, x0:x1] = 255
    h, w = im.shape[:2]
    f = im.astype(np.int16)
    mn, mx = f.min(2), f.max(2)
    bgc = ((mn > 226) & (mx - mn < 9)).astype(np.uint8)  # (near white, no colour)
    fig0 = 1 - bgc
    for x0, y0, x1, y1 in force:
        fig0[y0:y1, x0:x1] = 1
    # (the line art thickened, so the white can't get in through a gap in an outline)
    k = cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (19, 19))
    free = (1 - cv2.dilate(fig0, k)).astype(np.uint8)
    for x0, y0, x1, y1 in force:
        free[y0:y1, x0:x1] = 0
    n, lab, st, _ = cv2.connectedComponentsWithStats(free, 4)
    bg = np.zeros_like(free)
    for i in range(1, n):
        x, y, ww, hh, a = st[i]
        if x == 0 or y == 0 or x + ww == w or y + hh == h:
            bg[lab == i] = 1
        elif a > 0.002 * w * h:  # (a gap between an arm and the head: only flat paper white, not a highlight)
            v = f[lab == i].astype(np.float32)
            if v.min(1).mean() > 249 and (v.max(1) - v.min(1)).mean() < 3 and v.std() < 1.2:
                bg[lab == i] = 1
    for kk in (k, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (3, 3))):  # (back out to the line art)
        bg = cv2.dilate(bg, kk) & bgc
        for x0, y0, x1, y1 in force:
            bg[y0:y1, x0:x1] = 0
    fig = (1 - bg).astype(np.uint8)
    n, lab, st, _ = cv2.connectedComponentsWithStats(fig, 8)  # (only the big pieces: no stray marks)
    keep = np.zeros_like(fig)
    big = max(st[1:, 4])
    for i in range(1, n):
        if st[i, 4] > 0.02 * big:
            keep[lab == i] = 1
    alpha = (cv2.GaussianBlur(keep.astype(np.float32), (3, 3), 0.8) * 255).astype(np.uint8)
    ys, xs = np.where(keep)
    return im[ys.min():ys.max() + 1, xs.min():xs.max() + 1], alpha[ys.min():ys.max() + 1, xs.min():xs.max() + 1]


def lum(rgb):
    return rgb[..., 0] * 0.299 + rgb[..., 1] * 0.587 + rgb[..., 2] * 0.114


def rose_palette():
    """From the rose girls: how their lightness is spread, and the colour each lightness has."""
    px = []
    for name in KEEP:
        a = np.asarray(Image.open(os.path.join(decor, name + '.webp')).convert('RGBA')).reshape(-1, 4).astype(np.float32)
        px.append(a[a[:, 3] > 250, :3])
    px = np.concatenate(px)
    L = lum(px)
    cdf = np.sort(L)
    lut = np.zeros((256, 3), np.float32)
    have = np.zeros(256, bool)
    bins = np.clip(L.astype(int), 0, 255)
    for b in range(256):
        m = bins == b
        if m.sum() > 20:
            lut[b] = px[m].mean(0)
            have[b] = True
    idx = np.where(have)[0]
    for c in range(3):  # (the gaps between the lightnesses they have, filled in smoothly)
        lut[:, c] = np.interp(np.arange(256), idx, lut[idx, c])
    lut = cv2.GaussianBlur(lut.reshape(256, 1, 3), (1, 41), 0, borderType=cv2.BORDER_REPLICATE).reshape(256, 3)  # (smooth: no speckle in the skin)
    return cdf, lut


def already_cut(im, boxes):
    """A hand-made cutout: its own alpha, a mark painted over, the loose pieces dropped."""
    bgr, alpha = im[:, :, :3].copy(), im[:, :, 3].copy()
    for b in boxes:
        x0, y0, x1, y1 = map(int, b[1:].split(','))
        if b[0] == 'i':
            m = np.zeros(alpha.shape, np.uint8)
            m[y0:y1, x0:x1] = 255
            bgr = cv2.inpaint(bgr, m, 6, cv2.INPAINT_TELEA)
        elif b[0] == '-':
            alpha[y0:y1, x0:x1] = 0
    n, lab, st, _ = cv2.connectedComponentsWithStats((alpha > 24).astype(np.uint8), 8)
    if n > 1:
        big = max(st[1:, 4])
        for i in range(1, n):
            if st[i, 4] < 0.05 * big:
                alpha[lab == i] = 0
    ys, xs = np.where(alpha > 24)
    return bgr[ys.min():ys.max() + 1, xs.min():xs.max() + 1], alpha[ys.min():ys.max() + 1, xs.min():xs.max() + 1]


def main():
    src, name, boxes = sys.argv[1], sys.argv[2], sys.argv[3:]
    im = cv2.imread(src, cv2.IMREAD_UNCHANGED)
    if im.ndim == 3 and im.shape[2] == 4 and im[:, :, 3].min() < 255:
        bgr, alpha = already_cut(im, boxes)
    else:
        bgr, alpha = cut_out(cv2.imread(src, cv2.IMREAD_COLOR), boxes)
    rgb = bgr[:, :, ::-1].astype(np.float32)
    cdf, lut = rose_palette()
    L = lum(rgb)
    inside = alpha > 128
    # (lightness matched to the rose girls': the same spread of darks and lights)
    order = np.sort(L[inside])
    q = np.searchsorted(order, L.ravel()).reshape(L.shape) / max(1, len(order) - 1)
    L2 = np.interp(q, np.linspace(0, 1, len(cdf)), cdf)
    L2 = 0.6 * L2 + 0.4 * L  # (some of its own light kept: faces and skin don't go flat or blotchy)
    out = lut[np.clip(L2, 0, 255).astype(int)]
    rgba = np.dstack([np.clip(out, 0, 255).astype(np.uint8), alpha])
    im = Image.fromarray(rgba, 'RGBA')
    h = 460
    if im.height > h:
        im = im.resize((round(im.width * h / im.height), h), Image.LANCZOS)
    p = os.path.join(decor, name + '.webp')
    im.save(p, 'WEBP', quality=88, method=6)
    print(name, im.size, os.path.getsize(p))


if __name__ == '__main__':
    main()
