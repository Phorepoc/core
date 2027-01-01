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
// Screen gives the program that owns a group a screen of another size: its screen device and its current screen mode answer that size from then on, and
// its window groups that listen for it get EEventScreenDeviceChanged. No other program is told, and the place is not changed. The number of the
// screen mode stays. A program that sets its screen mode itself has the size of that mode again.
//
// Enlarge shows a group larger than it is: the program keeps its screen, its windows are drawn at the scale (text and lines too, not a bitmap of them), its
// surfaces follow, and a touch arrives in the program's own coordinates. The rectangle is the place on the display; the program's part of it is the
// rectangle's size divided by the scale. Place or Reset end it. It needs ALFRED; with the classic drawing it is KErrNotSupported.
//
// Avkon has its layouts for fixed sizes only: such a program keeps its layout on a screen of another size and is cut or leaves a part empty. A program
// that lays itself out for any size says so with TakesAnySize, once after it connected; Info tells a window manager. Listeners for the list of window
// groups (RWindowGroup::EnableGroupListChangeEvents) get their event when a program says it and when a program sets another screen mode.
//
// Place, Reset, Enlarge and Screen need the capability SwEvent: they decide which program gets the touches at a point of the screen, for other programs' windows as
// well. That is what sending events to other programs needs, and a task switcher or desktop has it already. Rect, Info and TakesAnySize need no capability.
#ifndef PHOREPOC_PHEWGPLACE_H
#define PHOREPOC_PHEWGPLACE_H

#include <w32std.h>

enum TPheWgPlaceMessage
	{
	EPheWgPlaceSet = 0x5048,	// 0: window group identifier, 1: TPckgC<TRect>, an empty one = no place
	EPheWgPlaceScreen = 0x504B,	// 0: window group identifier, 1: TPckgC<TSize>, an empty one = the size of the screen mode (0x504A is phewheel.h)
	EPheWgPlaceGet = 0x5049,	// 0: window group identifier, 1: TPckg<TRect>, the screen when the group has no place
	EPheWgPlaceAnySize = 0x504C,	// the calling program lays itself out for any size of its screen
	EPheWgPlaceInfo = 0x504D,	// 0: window group identifier, 1: TPckg<TInfo>
	EPheWgPlaceEnlarge = 0x504E	// 0: window group identifier, 1: TPckgC<TRect>, 2: the scale in 1/65536, KPheWgPlaceOne .. 8 * KPheWgPlaceOne
	};

const TInt KPheWgPlaceOne = 0x10000;		// scale 1

class PheWgPlace : public RWsSession
	{
public:
	struct TInfo
		{
		TSize iScreen;			// the size that the program's screen device answers
		TBool iAnySize;			// the program said TakesAnySize
		TInt iShows = -1;		// 1: something of the group can be seen, 0: nothing (no window, hidden or covered); -1: the window server is older than this answer
		};
	static TInt TakesAnySize(RWsSession& aWs)
		{
		aWs.Flush();
		return static_cast<PheWgPlace&>(aWs).SendReceive(EPheWgPlaceAnySize, TIpcArgs());
		}
	static TInt Info(RWsSession& aWs, TInt aWindowGroupId, TInfo& aInfo)
		{
		TPckg<TInfo> info(aInfo);
		return static_cast<PheWgPlace&>(aWs).SendReceive(EPheWgPlaceInfo, TIpcArgs(aWindowGroupId, &info));
		}
	static TInt Place(RWsSession& aWs, TInt aWindowGroupId, const TRect& aRect)
		{
		aWs.Flush();
		const TPckgC<TRect> rect(aRect);
		return static_cast<PheWgPlace&>(aWs).SendReceive(EPheWgPlaceSet, TIpcArgs(aWindowGroupId, &rect));
		}
	static TInt Enlarge(RWsSession& aWs, TInt aWindowGroupId, const TRect& aRect, TInt aScale)
		{
		aWs.Flush();
		const TPckgC<TRect> rect(aRect);
		return static_cast<PheWgPlace&>(aWs).SendReceive(EPheWgPlaceEnlarge, TIpcArgs(aWindowGroupId, &rect, aScale));
		}
	static TInt Reset(RWsSession& aWs, TInt aWindowGroupId)
		{
		return Place(aWs, aWindowGroupId, TRect());
		}
	static TInt Screen(RWsSession& aWs, TInt aWindowGroupId, const TSize& aSize)
		{
		aWs.Flush();
		const TPckgC<TSize> size(aSize);
		return static_cast<PheWgPlace&>(aWs).SendReceive(EPheWgPlaceScreen, TIpcArgs(aWindowGroupId, &size));
		}
	static TInt Rect(RWsSession& aWs, TInt aWindowGroupId, TRect& aRect)
		{
		TPckg<TRect> rect(aRect);
		return static_cast<PheWgPlace&>(aWs).SendReceive(EPheWgPlaceGet, TIpcArgs(aWindowGroupId, &rect));
		}
	};

#endif
