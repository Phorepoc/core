# SPDX-License-Identifier: EPL-2.0
# Copyright The Phorepoc Authors
"""make.py CURVES.npz FONT.ttf OUT.dat [WORD] -- bootanim.dat for bootframe.h: the curves of fit.py and the word set in FONT.

The word: capitals 82 pixels high, letters 0.03 of the type size apart, as in Etesian's own (Fira Sans Medium, SIL OFL 1.1)."""
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

z = np.load(sys.argv[1])
FONT, OUT = sys.argv[2:4]
WORD = sys.argv[4] if len(sys.argv) > 4 else 'PHOREPOC'
curves, key, k, n0 = z['curves'], z['key'], z['k'].copy(), int(z['n0'])
n = len(curves)


def even(v, loop):
    """The word's brightness, without the frame-to-frame wobble of the measurement."""
    p = np.pad(v, (2, 2), mode='wrap' if loop else 'edge')
    return np.convolve(p, [.06, .24, .4, .24, .06], 'valid')


for c in range(2):
    k[:n0, c], k[n0:, c] = even(k[:n0, c], True), even(k[n0:, c], False)
scale = np.concatenate([np.ones(n0), even(key[n0:, 0], False)])

f = ImageFont.truetype(FONT, 400)
_, t, _, b = f.getbbox('E')
size = round(400 * 82 / (b - t))
f = ImageFont.truetype(FONT, size)
_, t, _, b = f.getbbox('E')
cap = b - t
adv = [f.getlength(c) for c in WORD]
im = Image.new('L', (int(sum(adv) + .03 * size * (len(WORD) - 1)) + 8, cap + 8), 0)
d, x = ImageDraw.Draw(im), 4.
for c, a in zip(WORD, adv):
    d.text((x, 4 - t), c, font=f, fill=255)
    x += a + .03 * size
word = np.asarray(im)

with open(OUT, 'wb') as o:
    o.write(struct.pack('<4s6H', b'PBA1', n0, n - n0, 24, word.shape[1], word.shape[0], cap))
    for i in range(n):
        o.write(np.clip(np.round(curves[i] * 256), -32768, 32767).astype('<i2').tobytes())
        o.write(struct.pack('<4H', round(k[i, 0] * 64), round(max(k[i, 1], 0) * 64), round(scale[i] * 4096), 0))
    o.write(word.tobytes())
print(OUT, n0, n - n0, 'frames, word', word.shape[1], 'x', word.shape[0], 'capitals', cap)
