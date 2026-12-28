# SPDX-License-Identifier: EPL-2.0
# Copyright The Phorepoc Authors
"""fit.py FRAMES FONT OUT.npz -- the curves of Etesian's boot animation, measured from its own published frames.

FRAMES holds part0/*.jpg and part1/*.jpg (the unpacked bootanimation.zip of Etesian-design/android_vendor_etesian, 1080x2160).
The model is the one that drew them (bootanimation/make.py there): an oval glow, round rings with a lit upper edge, two drops beside the
word, all of it times a vignette; the word's shadow darkens that, its letters and their glow are added. The vignette is divided out."""
import glob
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

SRC, FONT, OUT = sys.argv[1:4]
W, H, Q = 1080, 2160, 4
CX, CY, ASPECT, RING_CY, RING_ASPECT, DX, DCY = 540, 1078, 1.3, 1072, 1.02, 520, 1080
NE, NC, ND = 90, 330, 220
Y0, Y1, X0, X1 = 1010, 1175, 200, 880


def ss(a, b, v):
    t = np.clip((v - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def hat(v, n):
    v = np.clip(v, 0, n - 1.001)
    i = v.astype(int)
    m = np.zeros((v.size, n))
    m[np.arange(v.size), i] = 1 - (v - i)
    m[np.arange(v.size), i + 1] = v - i
    return m


def design(x, y):
    e = np.hypot(x - CX, (y - CY) / ASPECT) / 16
    rr = np.hypot(x - CX, (y - RING_CY) / RING_ASPECT)
    up = -(y - RING_CY) / np.maximum(rr, 1)
    dl = np.hypot(x - CX + DX, y - DCY)
    dr = np.hypot(x - CX - DX, y - DCY)
    ul, ur = -(y - DCY) / np.maximum(dl, 1), -(y - DCY) / np.maximum(dr, 1)
    vy, vx = (y + 0.5) / H, (x + 0.5) / W
    v = ss(0, .24, vy) * ss(1, .84, vy) * (.75 + .25 * ss(0, .18, vx) * ss(1, .82, vx))
    c, hl, hr = hat(rr / 4, NC), hat(dl / 4, ND), hat(dr / 4, ND)
    return np.hstack([hat(e, NE), c, c * up[:, None]]), np.hstack([hl + hr, hl * ul[:, None] + hr * ur[:, None]]), v, (e, rr / 4, np.minimum(dl, dr) / 4)


qy, qx = np.mgrid[0:H // Q, 0:W // Q] * Q + (Q - 1) / 2
out = np.ones(qy.shape, bool)
out[Y0 // Q:Y1 // Q + 1, X0 // Q:X1 // Q + 1] = False
A, D, V, r = design(qx[out], qy[out])
emax, cmax, dmax = int(r[0].max()), int(r[1].max()), int(r[2].max())
AV, DV = A * V[:, None], D * V[:, None]
IA = np.linalg.inv(AV.T @ AV + 1e-3 * np.eye(AV.shape[1])) @ AV.T
ID = np.linalg.inv(DV.T @ DV + 1e-1 * np.eye(DV.shape[1])) @ DV.T
wy, wx = np.mgrid[Y0:Y1, X0:X1].astype(float)
WA, WD, WV, _ = design(wx.ravel(), wy.ravel())


def word(scale, cy):
    """ETESIAN as make.py sets it, cut to the window, with its glow and its shadow."""
    f = ImageFont.truetype(FONT, 200)
    _, t, _, b = f.getbbox('E')
    size = round(200 * 55 * scale / (b - t))
    f = ImageFont.truetype(FONT, size)
    _, t, _, b = f.getbbox('E')
    adv = [f.getlength(c) for c in 'ETESIAN']
    x = (W - sum(adv) - .03 * size * 6) / 2
    im = Image.new('L', (W, H), 0)
    d = ImageDraw.Draw(im)
    for c, a in zip('ETESIAN', adv):
        d.text((x, cy - (b - t) / 2 - t), c, font=f, fill=255)
        x += a + .03 * size
    box = (0, 900, W, 1290)
    im = im.crop(box)
    g = im.filter(ImageFilter.GaussianBlur(14))
    s = np.roll(np.asarray(g).astype(float), 26, 0)
    cut = (slice(Y0 - 900, Y1 - 900), slice(X0, X1))
    return [np.asarray(im)[cut] / 255., np.asarray(g)[cut] / 255., (s / s.max())[cut]]


cache = {}
res, keys, ks, err = [], [], [], []
ref = None
files = [sorted(glob.glob(os.path.join(SRC, p, '*.jpg'))) for p in ('part0', 'part1')]
for name in files[0] + files[1]:
    im = Image.open(name).convert('L')
    g = np.asarray(im.resize((W // Q, H // Q), Image.BOX)).astype(float)[out]
    a = np.asarray(im).astype(float)
    co = IA @ g
    dc = ID @ (g - AV @ co)
    ce, cc, cu = co[:NE].copy(), co[NE:NE + NC].copy(), co[NE + NC:].copy()
    ce[:9], cc[:45], cu[:45] = ce[9], cc[45], cu[45] * np.linspace(0, 1, 45)
    ce[emax:], cc[cmax:], cu[cmax:] = ce[emax - 1], cc[cmax - 1], cu[cmax - 1]
    dc[dmax:ND], dc[ND + dmax:] = 0, 0
    c = np.concatenate([ce, cc, cu, dc])
    win = a[Y0:Y1, X0:X1]
    bg = ((WA @ c[:NE + 2 * NC] + WD @ c[NE + 2 * NC:]) * WV).reshape(win.shape)
    m = win - bg > .5 * (win - bg).max()
    ys, xs = np.nonzero(m)
    w = np.ptp(xs)
    ref = ref or w
    best = None
    s0, c0 = round(w / ref / .005), Y0 + round((ys.min() + ys.max()) / 2)
    for s in (s0 - 1, s0, s0 + 1):
        for cy in (c0 - 1, c0, c0 + 1):
            t = cache.get((s, cy)) or cache.setdefault((s, cy), word(s * .005, cy))
            rest = win - bg * (1 - .75 * t[2])
            M = np.stack([t[0].ravel(), t[1].ravel()], 1)
            k, *_ = np.linalg.lstsq(M, rest.ravel(), rcond=None)
            e = np.sqrt(np.mean((rest.ravel() - M @ k) ** 2))
            if best is None or e < best[0]:
                best = (e, s * .005, cy, k)
    res.append(c)
    keys.append(best[1:3])
    ks.append(best[3])
    err.append((best[0], np.sqrt(np.mean((g - AV @ co - DV @ dc) ** 2))))
err = np.array(err)
print('frames', len(files[0]), len(files[1]), 'rms word max %.2f mean %.2f, background max %.2f mean %.2f' % (err[:, 0].max(), err[:, 0].mean(), err[:, 1].max(), err[:, 1].mean()))
print('scale', min(k[0] for k in keys), max(k[0] for k in keys), 'centre', sorted({k[1] for k in keys}), 'coef range', np.min(res), np.max(res))
np.savez_compressed(OUT, curves=np.array(res, np.float32), key=np.array(keys, np.float32), k=np.array(ks, np.float32), n0=len(files[0]))
