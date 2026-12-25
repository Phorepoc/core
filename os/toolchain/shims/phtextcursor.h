// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// The text cursor in two tones, white beside black, as a mouse pointer has: it stands out on every background. The standard display stage of the
// 2010 release draws it black, which cannot be seen in a dark theme (ALFRED draws a black and white pattern for the same reason). The
// colour an editor gives is no help: it is an XOR mask, white (the text engine's default) for "invert what is under it", or, in Notepad,
// cursor colour XOR paper colour, and a stage cannot read its target back. No single colour does for all: the paper of a theme can be dark,
// white or anything between. Used by the standard display stage and by phecomp.
//
// The stage draws the cursor's rectangle in PH_TEXT_CURSOR_COLOR; PhDrawTextCursorEdge() then adds the black half with the same context.
#ifndef PHTEXTCURSOR_H
#define PHTEXTCURSOR_H
#include <gdi.h>
#include <w32std.h>

#define PH_TEXT_CURSOR_COLOR TRgb(0xFF, 0xFF, 0xFF)

template <class TGc> inline void PhDrawTextCursorEdge(TGc& aGc, TInt aType, const TRect& aRect)
	{
	TRect r(aRect);
	if (aType == TTextCursor::ETypeRectangle)
		{
		if (r.Width() < 2)
			aGc.SetBrushColor(TRgb(0x20, 0x60, 0xFF));		// no room for two: a blue that shows on dark and on white
		else
			{
			r.iTl.iX += r.Width() / 2;
			aGc.SetBrushColor(TRgb(0, 0, 0));
			}
		}
	else
		{
		r.Shrink(1, 1);		// hollow: a black frame inside the white one
		aGc.SetPenColor(TRgb(0, 0, 0));
		}
	if (!r.IsEmpty())
		aGc.DrawRect(r);
	}

#endif
