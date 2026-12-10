#!/usr/bin/env python3
# Copyright The Phorepoc Authors
# SPDX-License-Identifier: EPL-1.0
# usage: editor_indicators.py <FiraSans-Regular.ttf>
# writes core os/data/icons/status/qgn_stat_{case_*,t9*,query}.svg: text indicators as outlined Fira Sans paths (SIL OFL)
import os
from fontTools.ttLib import TTFont
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
K = 0.5   # half font units: small numbers (and none of the repository lint's reserved ones)
import sys
D = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'data', 'icons', 'status')
f = TTFont(sys.argv[1])   # FiraSans-Regular.ttf (etesian-theme fonts/)
gs = f.getGlyphSet(); cmap = f.getBestCmap()
upm=f['head'].unitsPerEm; asc=f['hhea'].ascent
HDR='<?xml version="1.0" encoding="UTF-8"?>\n<!-- Copyright The Phorepoc Authors. SPDX-License-Identifier: EPL-1.0; glyph outlines from Fira Sans (SIL OFL 1.1) -->\n'
def text_svg(t):
    x=0; parts=[]
    for ch in t:
        g=cmap[ord(ch)]; p=SVGPathPen(gs); gs[g].draw(TransformPen(p,(K,0,0,K,0,0)))
        d=p.getCommands()
        if d: parts.append('<path transform="translate(%g,0)" d="%s"/>'%(x*K,d))
        x+=gs[g].width
    cap = getattr(f['OS/2'], 'sCapHeight', 0) or round(0.7 * upm)
    pad = upm * K / 25; H = cap * K + 2 * pad   # cropped to the cap height: the text fills the indicator box
    # font units are y-up: flip into a viewBox that holds cap height + descender
    body='<g transform="translate(%g,%g) scale(1,-1)">%s</g>'%(pad, round(cap*K + pad), ''.join(parts))
    W=x*K+2*pad
    return HDR+'<svg baseProfile="tiny" version="1.1" width="%dpx" height="%dpx" viewBox="0 0 %d %d" xmlns="http://www.w3.org/2000/svg">\n<rect fill="none" width="%d" height="%d"/>\n%s\n</svg>\n'%(round(W*32/H),32,W,H,W,H,body)
M={'abc':['case_small','case_small_full','case_small_select'],'Abc':['case_text','case_text_full','case_text_select'],
   'ABC':['case_capital','case_capital_full','case_capital_select'],'123':['case_numeric','case_numeric_full','case_numeric_select'],
   'T9':['t9','t9_auto']}
for t,ns in M.items():
    s=text_svg(t)
    for n in ns: open(os.path.join(D,'qgn_stat_'+n+'.svg'),'w',newline='\n').write(s)
PEN=HDR+('<svg baseProfile="tiny" version="1.1" width="32px" height="32px" viewBox="0 0 32 32" xmlns="http://www.w3.org/2000/svg">\n'
 '<rect fill="none" width="32" height="32"/>\n<path d="M22.5,4.5 L27.5,9.5 L12,25 L5,27 L7,20 Z M8.6,21.2 L7.8,24.2 L10.8,23.4 Z" fill-rule="evenodd"/>\n</svg>\n')
open(os.path.join(D,'qgn_stat_query.svg'),'w',newline='\n').write(PEN)
SH=HDR+('<svg baseProfile="tiny" version="1.1" width="32px" height="32px" viewBox="0 0 32 32" xmlns="http://www.w3.org/2000/svg">\n'
 '<rect fill="none" width="32" height="32"/>\n<path fill-rule="evenodd" d="M16,4 L29,17 L22,17 L22,28 L10,28 L10,17 L3,17 Z M16,7.4 L7.8,15.4 L12,15.4 L12,26 L20,26 L20,15.4 L24.2,15.4 Z"/>\n</svg>\n')
open(os.path.join(D,'qgn_stat_case_shift.svg'),'w',newline='\n').write(SH)
print(sorted(x for x in os.listdir(D) if 'case' in x or 't9' in x or 'query' in x))
