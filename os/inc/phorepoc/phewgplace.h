// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phewgplace.h -- OURS: a place on the screen for a window group, set by a window manager.
//
// A window group normally has no place: its windows are laid out on the whole screen. With a rectangle set
//  - the group's windows start at the rectangle's top left corner and are cut at its edges,
//  - what the group does not cover shows the groups behind it, and a touch there goes to them,
//  - a press on the group brings it to the front (of the groups with its priority).
// The program is not told: its screen has the size it had. A group without a rectangle behaves as before.
//
// Place and Reset need the capability SwEvent: they decide which program gets the touches at a point of the screen, for other programs' windows as
// well. That is what sending events to other programs needs, and a task switcher or desktop has it already. Rect needs no capability.
#ifndef PHOREPOC_PHEWGPLACE_H
#define PHOREPOC_PHEWGPLACE_H

#include <w32std.h>

enum TPheWgPlaceMessage
	{
	EPheWgPlaceSet = 0x5048,	// 0: window group identifier, 1: TPckgC<TRect>, an empty one = no place
	EPheWgPlaceGet = 0x5049		// 0: window group identifier, 1: TPckg<TRect>, the screen when the group has no place
	};

class PheWgPlace : public RWsSession
	{
public:
	static TInt Place(RWsSession& aWs, TInt aWindowGroupId, const TRect& aRect)
		{
		aWs.Flush();
		const TPckgC<TRect> rect(aRect);
		return static_cast<PheWgPlace&>(aWs).SendReceive(EPheWgPlaceSet, TIpcArgs(aWindowGroupId, &rect));
		}
	static TInt Reset(RWsSession& aWs, TInt aWindowGroupId)
		{
		return Place(aWs, aWindowGroupId, TRect());
		}
	static TInt Rect(RWsSession& aWs, TInt aWindowGroupId, TRect& aRect)
		{
		TPckg<TRect> rect(aRect);
		return static_cast<PheWgPlace&>(aWs).SendReceive(EPheWgPlaceGet, TIpcArgs(aWindowGroupId, &rect));
		}
	};

#endif
