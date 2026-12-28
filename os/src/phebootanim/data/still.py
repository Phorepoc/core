# SPDX-License-Identifier: EPL-2.0
# Copyright The Phorepoc Authors
"""still.py FONT.ttf OUT.svg [WORD] -- the word of the start-up animation as a standing picture (shown while the system shuts down): the same size, place and spacing."""
import sys

from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.ttLib import TTFont

FONT, OUT = sys.argv[1:3]
WORD = sys.argv[3] if len(sys.argv) > 3 else 'PHOREPOC'
f = TTFont(FONT)
glyphs, cmap, em = f.getGlyphSet(), f.getBestCmap(), f['head'].unitsPerEm
k = 55 / 3 / f['OS/2'].sCapHeight													# capitals 55 of 1080 units high, on a picture 360 wide
gap = .03 * em
names = [cmap[ord(c)] for c in WORD]
x = 180 - k * (sum(glyphs[n].width for n in names) + gap * (len(names) - 1)) / 2
y = 320 + 55 / 6
pen = SVGPathPen(glyphs, ntos=lambda v: ('%.2f' % v).rstrip('0').rstrip('.'))
for n in names:
    glyphs[n].draw(TransformPen(pen, (k, 0, 0, -k, x, y)))
    x += k * (glyphs[n].width + gap)
open(OUT, 'w', encoding='utf-8', newline='\n').write('''<?xml version="1.0" encoding="UTF-8"?>
<!-- Copyright The Phorepoc Authors
     SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
     Letters: Fira Sans Medium (SIL OFL 1.1), as outlines -->
<svg xmlns="http://www.w3.org/2000/svg" version="1.1" baseProfile="tiny" width="360" height="640" viewBox="0 0 360 640">
<rect x="0" y="0" width="360" height="640" fill="#000000"/>
<path fill="#c8c8c8" d="%s"/>
</svg>
''' % pen.getCommands())
