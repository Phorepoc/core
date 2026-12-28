// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phewgzoom.h -- OURS: a window group that is shown enlarged (phorepoc/phewgplace.h, PheWgPlace::Enlarge), between the window server, its render stages
// and ALFRED.
//
// In the window server such a group keeps the coordinates of a program without a place: its screen's upper left corner is 0,0 and one unit is one of
// the program's pixels. Only what leaves the window server is mapped: ALFRED draws the group's windows with the scale, the render stage gives the
// surfaces their place on the display, and a pointer position is mapped back.
#ifndef PHOREPOC_PHEWGZOOM_H
#define PHOREPOC_PHEWGZOOM_H

#include <e32std.h>

const TInt KPhZoomOne = 0x10000;		// scale 1, in 1/65536
const TInt KPhZoomMost = 8 * KPhZoomOne;

struct TPhZoom
	{
	TPoint iAt;			// where the program's 0,0 is on the display
	TInt iScale;

	// a rectangle of the program on the display, never too small
	TRect Out(const TRect& aRect) const
		{
		return TRect(iAt.iX + Down(aRect.iTl.iX), iAt.iY + Down(aRect.iTl.iY), iAt.iX - Down(-aRect.iBr.iX), iAt.iY - Down(-aRect.iBr.iY));
		}
	// a point of the display in the program
	TPoint In(const TPoint& aPoint) const
		{
		return TPoint(Back(aPoint.iX - iAt.iX), Back(aPoint.iY - iAt.iY));
		}
private:
	TInt Down(TInt a) const { return (TInt)(((TInt64)a * iScale) >> 16); }
	TInt Back(TInt a) const
		{
		const TInt64 n = (TInt64)a << 16;
		return (TInt)(n >= 0 ? n / iScale : -((-n + iScale - 1) / iScale));
		}
	};

// The scale goes the same way to ALFRED as a group's rectangle, before it: MWsWindowTreeObserver::NodeExtentChanged with TRect(at, TPoint(scale, mark)).
// A rectangle of a window never ends there. Scale KPhZoomOne = no longer enlarged
const TInt KPhZoomMark = KMinTInt;

// The render stage that places the surfaces, from ResolveObjectInterface(ETypeId). The surfaces of the group's windows are reported again afterwards
// (ElementAdded) and get their new places then
class MPhGroupZoom
	{
public:
	enum { ETypeId = 0xE7017C04 };
	virtual void GroupZoom(TInt aGroupId, const TPhZoom& aZoom) = 0;
	};

#endif
