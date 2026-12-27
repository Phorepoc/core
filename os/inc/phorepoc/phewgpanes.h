// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
//
// phewgpanes.h -- which window groups show a status pane, and where it is: what a desktop needs that puts something of its own in the pane's place.
//
// AknCapServer publishes it as a property and renews it when a window group comes, goes, moves or changes its pane. Anybody may read it:
//
//     TPheWgPanes panes;
//     if (panes.Get() == KErrNone && panes.PaneShown(wg)) { TRect r = panes.Strip(); ... }
//
// and a subscription (RProperty::Attach with the two numbers below) completes at each change. A group that is not listed never told the server about a
// status pane: a program that is not made with Avkon. It has none.
#ifndef PHEWGPANES_H
#define PHEWGPANES_H
#include <e32property.h>

const TInt32 KPheWgPanesCategory = 0x10207218;		// AknCapServer
const TUint KPheWgPanesKey = 0x50475053;

/// One window group
struct TPheWgPane
	{
	enum TFlags
		{
		EFullScreen = 1,	// its windows cover the display (with or without a pane)
		EPane = 2,			// it shows a status pane
		ETransparent = 4	// ... through which the window behind is seen
		};
	TInt32 iWindowGroupId;
	TUint32 iFlags;
	TInt32 iLayout;			// the resource id of the pane's layout, 0 = none
	};

class TPheWgPanes
	{
public:
	enum { KMaxGroups = 32, KMaxShape = 6 };

	TPheWgPanes() { Mem::FillZ(this, sizeof(*this)); }

	/// Reads the present state. KErrNotFound: a system without this property
	TInt Get()
		{
		Mem::FillZ(this, sizeof(*this));
		TPtr8 p(reinterpret_cast<TUint8*>(this), sizeof(*this));
		return RProperty::Get(TUid::Uid(KPheWgPanesCategory), KPheWgPanesKey, p);
		}
	const TPheWgPane* Find(TInt aWindowGroupId) const
		{
		for (TInt i = 0; i < iGroups; ++i)
			if (iGroup[i].iWindowGroupId == aWindowGroupId)
				return &iGroup[i];
		return NULL;
		}
	TBool PaneShown(TInt aWindowGroupId) const
		{
		const TPheWgPane* const g = Find(aWindowGroupId);
		return g && (g->iFlags & TPheWgPane::EPane);
		}
	/// The part of the pane at the display's upper edge (a layout can have other parts, the softkeys of a wide display for example); empty = none
	TRect Strip() const
		{
		TRect r;
		for (TInt i = 0; i < iShapes; ++i)
			{
			const TRect s(iShape[i][0], iShape[i][1], iShape[i][2], iShape[i][3]);
			if (s.iTl.iY == 0 && !s.IsEmpty())
				{
				if (r.IsEmpty())
					r = s;
				else
					r.BoundingRect(s);
				}
			}
		return r;
		}

	TInt32 iGroups;
	TInt32 iShapes;
	TInt32 iShape[KMaxShape][4];		// left, top, right, bottom: the pane of the first listed group that has one, on the display
	TPheWgPane iGroup[KMaxGroups];		// the group in front first
	};

#endif
